// SPDX-License-Identifier: GPL-2.0-or-later
// Only for the pinned Android renderer. Normal queues continue to use its sparse
// arenas. Devices without sparse binding use ordinary VMA buffers per touched
// range, not a fully backed 4 GiB address space. All offsets refer to this ABI.
#include <stdint.h>
#define SLOT(base, offset, T) (*(T *)((unsigned char *)(base) + (offset)))
#define DENSE_TAG 0x444e5345u
#define DENSE_UNIT (1ull << 20)
#define DENSE_LIMIT (512ull << 20)
#define BLOCK_SHIFT(cache) SLOT(cache,0x1b40,uint32_t)
#define DENSE_MODE(cache) SLOT(cache,0x1a8c,uint32_t)
#define RUNTIME(cache) SLOT(cache,0x1810,void *)

// First 80 bytes have the original Buffer layout. The mapping belongs to a
// single BufferCache and occupies its otherwise unused sparse page slots.
typedef struct DenseRun {
    uint64_t base, size;
    unsigned char payload[40];
    uint64_t gpu;
    unsigned char tail[16];
    struct DenseRun *next;
    unsigned char resident[];
} DenseRun;
_Static_assert(offsetof(DenseRun,next)==80 && offsetof(DenseRun,gpu)==56,"Buffer ABI");
typedef struct { DenseRun *live, *retired; uint64_t allocated; } DenseMap;
#define MAPPING(c) ((DenseMap *)((unsigned char *)(c)+0x1988))
typedef struct {
    void *buffer;
    uint64_t offset, size;
    uint64_t *data;
    uint64_t flags;
} Stage;
extern void *cache_alloc(size_t);
extern void cache_free(void *);
extern void buffer_init(void *,void *,uint64_t,uint64_t,unsigned,const char *,uint64_t);
extern void buffer_release(void *);
extern Stage stage_get(void *,uint64_t,unsigned,uint64_t,unsigned);
extern void stage_flush(void *,uint64_t,uint64_t);
extern void buffer_copy(void *,void *,void *,const VkBufferCopy *,uint64_t);
extern void *sparse_get(void *,uint64_t,uint64_t);
extern void sparse_resident(void *,void *,uint64_t,uint64_t);
extern void sparse_dma(void *);
extern void sync_range(void *,void *,uint64_t,uint32_t,unsigned,unsigned);
extern void semaphore_release(void *);
extern int renderer_create(void *);

static void invalid_state(const char *detail) {
    report(1, "renderer: %s", detail);
}

int guard_renderer(void *instance) {
    int ok = renderer_create(instance);
    if (!(ok & 1) || !SLOT(instance,0x30,VkDevice))
        invalid_state("device setup stopped before vkCreateDevice; check device extensions and queues");
    return ok;
}

void guard_queues(VkPhysicalDevice gpu,uint32_t *count,VkQueueFamilyProperties *queues,
                  PFN_vkGetPhysicalDeviceQueueFamilyProperties query) {
    if (!query || !queues || !count || !*count) {
        invalid_state("queue family discovery unavailable");
        return;
    }
    query(gpu,count,queues);
    uint32_t graphics=0, sparse=0;
    for (uint32_t i=0;i<*count;i++) {
        if (!queues[i].queueCount) continue;
        graphics |= queues[i].queueFlags & VK_QUEUE_GRAPHICS_BIT;
        sparse |= queues[i].queueFlags & VK_QUEUE_SPARSE_BINDING_BIT;
    }
    report(0,"queues=%u graphics=%u sparse=%u",*count,!!graphics,!!sparse);
    if (!graphics) invalid_state("no graphics queue");
}

// Keep the block shift and BDA page table size unchanged. Only the temporary
// requirements query changes, so the ICD never sees an invalid sparse buffer.
void guard_requirements(VkDevice device,const VkDeviceBufferMemoryRequirements *request,
                        VkMemoryRequirements2 *out,PFN_vkVoidFunction *dispatch,void *cache) {
    if (!dispatch || !ENTRY(GetPhysicalDeviceFeatures2,0x490) ||
        !ENTRY(GetDeviceBufferMemoryRequirements,0x5f0)) {
        invalid_state("buffer requirements dispatch unavailable");
        return;
    }
    void *instance=SLOT(cache,0,void *);
    VkPhysicalDevice gpu=SLOT(instance,0x18,VkPhysicalDevice);
    VkPhysicalDeviceFeatures2 features={.sType=VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
    ENTRY(GetPhysicalDeviceFeatures2,0x490)(gpu,&features);
    VkDeviceBufferMemoryRequirements info=*request;
    VkBufferCreateInfo buffer=*request->pCreateInfo;
    if (!features.features.sparseBinding || !features.features.sparseResidencyBuffer) {
        DENSE_MODE(cache)=DENSE_TAG;
        memset(MAPPING(cache),0,sizeof(DenseMap));
        buffer.flags &= ~(VK_BUFFER_CREATE_SPARSE_BINDING_BIT|VK_BUFFER_CREATE_SPARSE_RESIDENCY_BIT);
        buffer.size=DENSE_UNIT;
        info.pCreateInfo=&buffer;
        report(0,"buffer cache=dense (no sparse residency)");
    }
    ENTRY(GetDeviceBufferMemoryRequirements,0x5f0)(device,&info,out);
    if (DENSE_MODE(cache)==DENSE_TAG) {
        const VkMemoryRequirements *req=&out->memoryRequirements;
        report(0,"dense requirements: alignment=%llu types=%x",
               (unsigned long long)req->alignment, req->memoryTypeBits);
        if (!req->alignment || (req->alignment & (req->alignment-1)) ||
            req->alignment>DENSE_UNIT || !req->memoryTypeBits || req->size<buffer.size)
            invalid_state("invalid dense buffer requirements");
    }
}

// The first compute pipeline follows the cache memory query. Preserve the
// real result, even when the renderer would exit before presenting a frame.
VkResult guard_fault_pipeline(VkDevice device,VkPipelineCache cache,uint32_t count,
                             const VkComputePipelineCreateInfo *info,
                             const VkAllocationCallbacks *alloc,VkPipeline *out,
                             PFN_vkCreateComputePipelines create) {
    if (!create || !device || !info || !out || count!=1)
        return fail("fault pipeline dispatch",VK_ERROR_INITIALIZATION_FAILED);
    report(0,"fault pipeline: creating");
    VkResult result=create(device,cache,count,info,alloc,out);
    if (result!=VK_SUCCESS || !*out)
        return fail("fault pipeline",result==VK_SUCCESS ? VK_ERROR_INITIALIZATION_FAILED : result);
    report(0,"fault pipeline: ready");
    return result;
}

static void update_table(void *cache,DenseRun *run,uint64_t begin,uint64_t end) {
    uint32_t shift=BLOCK_SHIFT(cache);
    uint64_t bytes=(end-begin)*8;
    Stage stage=stage_get(SLOT(cache,0x1818,void *),bytes,1,0,0);
    if (!stage.data || !stage.buffer || stage.size < bytes) {
        invalid_state("dense address table upload unavailable");
        return;
    }
    for (uint64_t i=begin;i<end;i++)
        stage.data[i-begin]=run->resident[i] ? run->gpu+(i<<shift) : 0;
    stage_flush(stage.buffer,stage.offset,bytes);
    VkBufferCopy region={stage.offset,((run->base>>shift)+begin)*8,bytes};
    buffer_copy(RUNTIME(cache),stage.buffer,SLOT(cache,0x1980,void *),&region,1);
}

void *guard_arena(void *cache,uint64_t first,uint64_t last) {
    if (DENSE_MODE(cache)!=DENSE_TAG) return sparse_get(cache,first,last);
    DenseMap *map=MAPPING(cache);
    uint32_t shift=BLOCK_SHIFT(cache);
    if (shift<14 || shift>20 || first>last || last>=(1ull<<(35-shift))) {
        invalid_state("invalid dense buffer range");
        return NULL;
    }
    uint64_t begin=(first<<shift)&~(DENSE_UNIT-1);
    uint64_t end=(((last+1)<<shift)+DENSE_UNIT-1)&~(DENSE_UNIT-1);
    DenseRun **link=&map->live;
    uint64_t lower=0;
    while (*link && (*link)->base+(*link)->size<=begin) {
        lower=(*link)->base+(*link)->size;
        link=&(*link)->next;
    }
    DenseRun *old=*link;
    if (old && old->base<=begin && end<=old->base+old->size) return old;
    if (old && old->base<begin) begin=old->base;
    DenseRun *after=old;
    while (after && after->base<end) {
        if (end<after->base+after->size) end=after->base+after->size;
        after=after->next;
    }
    uint64_t size=end-begin;
    // Keep old storage alive while queued GPU transfers may still reference it.
    if (size>DENSE_LIMIT-map->allocated) {
        invalid_state("dense buffer budget exceeded (512 MiB)");
        return NULL;
    }
    // Grow an overlapping run geometrically in the direction of expansion.
    // Never reserve through another run, the address limit or the total budget.
    // Old buffers stay valid for submitted GPU work until normal teardown.
    if (old!=after) {
        uint64_t capacity=DENSE_UNIT;
        while (capacity<size) capacity*=2;
        uint64_t spare=capacity-size, budget=DENSE_LIMIT-map->allocated-size;
        if (spare>budget) spare=budget;
        if (begin<old->base) {
            begin-=spare<begin-lower ? spare : begin-lower;
        } else {
            uint64_t upper=after ? after->base : (1ull<<35);
            end+=spare<upper-end ? spare : upper-end;
        }
        size=end-begin;
    }
    DenseRun *run=cache_alloc(sizeof(*run)+(size>>shift));
    if (!run) { invalid_state("dense buffer allocation failed"); return NULL; }
    memset(run,0,sizeof(*run)+(size>>shift));
    buffer_init(run,SLOT(cache,0,void *),begin,size,0,"Dense arena",11);
    if (!run->gpu || !SLOT(run,0x30,VkBuffer)) {
        invalid_state("dense buffer has no GPU address");
        return NULL;
    }
    if (!map->allocated) report(0,"first dense arena: ready");
    map->allocated+=size;
    int merged=0;
    while (old && old->base<end) {
        VkBufferCopy region={0,old->base-begin,old->size};
        buffer_copy(RUNTIME(cache),old,run,&region,1);
        memcpy(run->resident+(region.dstOffset>>shift),old->resident,old->size>>shift);
        DenseRun *next=old->next;
        old->next=map->retired;
        map->retired=old;
        old=next;
        merged=1;
    }
    run->next=old;
    *link=run;
    if (merged) update_table(cache,run,0,size>>shift);
    return run;
}

void guard_resident(void *cache,void *arena,uint64_t first,uint64_t last) {
    if (DENSE_MODE(cache)!=DENSE_TAG) { sparse_resident(cache,arena,first,last); return; }
    DenseRun *run=arena;
    uint32_t shift=BLOCK_SHIFT(cache);
    uint64_t begin=first-(run->base>>shift),end=last+1-(run->base>>shift);
    if (begin>=end || end>(run->size>>shift)) { invalid_state("dense residency range"); return; }
    while (begin<end && run->resident[begin]) begin++;
    if (begin==end) return;
    memset(run->resident+begin,1,end-begin);
    update_table(cache,run,begin,end);
}

void guard_dma(void *cache) {
    if (DENSE_MODE(cache)!=DENSE_TAG) { sparse_dma(cache); return; }
    uint32_t shift=BLOCK_SHIFT(cache);
    for (DenseRun *r=MAPPING(cache)->live;r;r=r->next) {
        uint64_t n=r->size>>shift,i=0;
        while (i<n) {
            while (i<n && !r->resident[i]) i++;
            uint64_t first=i;
            while (i<n && r->resident[i]) i++;
            if (i>first) sync_range(cache,r,r->base+(first<<shift),(uint32_t)((i-first)<<shift),0,0);
        }
    }
}

void guard_release(void *semaphore,void *cache) {
    if (DENSE_MODE(cache)==DENSE_TAG) {
        DenseMap *map=MAPPING(cache);
        for (unsigned i=0;i<2;i++) {
            DenseRun *run=i ? map->retired : map->live;
            while (run) {
                DenseRun *next=run->next;
                buffer_release((char *)run+0x28);
                cache_free(run);
                run=next;
            }
        }
        memset(map,0,sizeof(*map));
    }
    semaphore_release(semaphore);
}
