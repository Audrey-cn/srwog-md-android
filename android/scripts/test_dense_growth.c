// Exercise the same dense mapping code without a GPU or any guest files.
#define GUARD_TEST
#define TEST_DENSE
#include "../native/vulkan_startup_guard.c"
#include <assert.h>
#include <stdlib.h>
static unsigned char cache[0x1b50] __attribute__((aligned(16)));
static uint64_t staging[32768];
static unsigned errors, live, copies;
static void publish(const char *text, int fatal) { if (fatal) { puts(text); errors++; } }
void *cache_alloc(size_t size) { return malloc(size); }
void cache_free(void *p) { free(p); }
void buffer_init(void *p,void *ins,uint64_t base,uint64_t size,unsigned mode,const char *name,uint64_t len) {
    DenseRun *r=p;
    r->base=base; r->size=size; r->gpu=(uint64_t)(++live)<<32;
    SLOT(p,0x30,VkBuffer)=(VkBuffer)p;
}
void buffer_release(void *p) { assert(live); live--; }
Stage stage_get(void *p,uint64_t n,unsigned type,uint64_t off,unsigned flags) {
    assert(n<=sizeof(staging));
    return (Stage){staging,0,n,staging,0};
}
void stage_flush(void *p,uint64_t off,uint64_t n) { assert(p==staging); }
void buffer_copy(void *runtime,void *from,void *to,const VkBufferCopy *region,uint64_t n) {
    if (from==staging) return;
    DenseRun *a=from,*b=to;
    assert(n==1 && region->size==a->size && region->dstOffset+a->size<=b->size);
    assert(b->base+region->dstOffset==a->base);
    copies++;
}
void semaphore_release(void *s) { assert(!live); }
void *sparse_get(void *c,uint64_t a,uint64_t b) { abort(); }
void sparse_resident(void *c,void *r,uint64_t a,uint64_t b) { abort(); }
void sparse_dma(void *c) { abort(); }
void sync_range(void *c,void *r,uint64_t addr,uint32_t n,unsigned a,unsigned b) { abort(); }
int renderer_create(void *p) { abort(); }
int main(void) {
    BLOCK_SHIFT(cache)=14;
    DENSE_MODE(cache)=DENSE_TAG;
    for (int reverse=0;reverse<2;reverse++) {
        copies=0;
        for (unsigned i=1;i<=32;i++) {
            uint64_t first=reverse ? (32-i)*64 : 0, last=first+i*64-1;
            DenseRun *r=guard_arena(cache,first,last);
            if (!r) { fprintf(stderr,"Rejected %u MiB at %llu MiB allocated\n",i,
                    (unsigned long long)(MAPPING(cache)->allocated/DENSE_UNIT)); return 1; }
            guard_resident(cache,r,first,last);
            assert(r->resident[first-(r->base>>14)] && r->resident[last-(r->base>>14)]);
        }
        assert(!errors && copies<=5 && MAPPING(cache)->allocated<=63*DENSE_UNIT);
        printf("PASS: 32 MiB %s, %u copies, %llu MiB allocated\n", reverse?"backward":"forward",
               copies,(unsigned long long)(MAPPING(cache)->allocated/DENSE_UNIT));
        guard_release(cache,cache);
    }
    DenseRun *other=guard_arena(cache,192,192);
    guard_arena(cache,0,63);
    DenseRun *left=guard_arena(cache,0,128);
    assert(left && left->next==other && left->size==3*DENSE_UNIT);
    assert(!guard_arena(cache,0,65535) && errors==1);
    guard_release(cache,cache);
}
