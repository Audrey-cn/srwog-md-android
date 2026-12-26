// SPDX-License-Identifier: GPL-2.0-or-later
// Android ARM64 integration test. Use a real Vulkan device without game assets.
// Substitute host-visible Vulkan allocations and synchronous copies for VMA
// and the renderer command scheduler. Exercise the actual dense range manager.
#define GUARD_TEST
#define TEST_DENSE
#include "../native/vulkan_startup_guard.c"
#include <assert.h>
#include <stdlib.h>
#include <dlfcn.h>
static int extension_path;
static VkDevice device;
static VkPhysicalDevice physical;
static VkPhysicalDeviceMemoryProperties props;
static PFN_vkGetDeviceProcAddr get_proc;
static unsigned errors, copies, refs, dma, sparse, destroyed;
static uint64_t addresses[2048], staging[2048];
static unsigned char cache[0x1b50] __attribute__((aligned(16)));
static unsigned char instance[0x80] __attribute__((aligned(16)));
#define FN(name) ((PFN_vk##name)get_proc(device,"vk" #name))
static void publish(const char *s,int fatal) { puts(s); errors+=fatal; }
void *cache_alloc(size_t n) { return malloc(n); }
void cache_free(void *p) { free(p); }
void buffer_init(void *obj,void *ins,uint64_t base,uint64_t size,unsigned mode,const char *name,uint64_t len) {
    assert(!mode && ins==instance && strlen(name)==len);
    DenseRun *r=obj;
    r->base=base; r->size=size;
    VkBufferCreateInfo ci={.sType=VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,.size=size,
        .usage=VK_BUFFER_USAGE_TRANSFER_SRC_BIT|VK_BUFFER_USAGE_TRANSFER_DST_BIT|VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT};
    VkBuffer buffer;
    assert(FN(CreateBuffer)(device,&ci,NULL,&buffer)==VK_SUCCESS);
    VkMemoryRequirements req;
    FN(GetBufferMemoryRequirements)(device,buffer,&req);
    uint32_t i=0;
    VkMemoryPropertyFlags flags=VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    for(;i<props.memoryTypeCount;i++)
        if ((req.memoryTypeBits&(1u<<i)) && (props.memoryTypes[i].propertyFlags&flags)==flags) break;
    assert(i<props.memoryTypeCount);
    VkMemoryAllocateFlagsInfo af={.sType=VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO,.flags=VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT};
    VkMemoryAllocateInfo ai={.sType=VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,.pNext=&af,.allocationSize=req.size,.memoryTypeIndex=i};
    VkDeviceMemory mem;
    assert(!FN(AllocateMemory)(device,&ai,NULL,&mem));
    assert(!FN(BindBufferMemory)(device,buffer,mem,0));
    VkBufferDeviceAddressInfo bi={.sType=VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO,.buffer=buffer};
    r->gpu=extension_path ? FN(GetBufferDeviceAddressKHR)(device,&bi) : FN(GetBufferDeviceAddress)(device,&bi);
    assert(r->gpu);
    SLOT(obj,0x30,VkBuffer)=buffer;
    SLOT(obj,0x48,VkDeviceMemory)=mem;
    assert(!FN(MapMemory)(device,mem,0,size,0,&SLOT(obj,16,void *)));
    refs++;
}
void buffer_release(void *p) {
    VkDeviceMemory mem=SLOT(p,0x20,VkDeviceMemory);
    FN(UnmapMemory)(device,mem);
    FN(DestroyBuffer)(device,SLOT(p,8,VkBuffer),NULL);
    FN(FreeMemory)(device,mem,NULL);
    refs--;
}
Stage stage_get(void *p,uint64_t n,unsigned type,uint64_t off,unsigned flags) {
    assert(!p && n<=sizeof(staging) && type==1 && !off && !flags);
    return (Stage){staging,0,n,staging,0};
}
void stage_flush(void *p,uint64_t off,uint64_t n) { assert(p==staging && !off && n); }
void buffer_copy(void *runtime,void *from,void *to,const VkBufferCopy *region,uint64_t n) {
    assert(!runtime && n==1);
    if (from==staging) {
        assert(to==addresses && region->dstOffset+region->size<=sizeof(addresses));
        memcpy((char *)to+region->dstOffset,from,region->size);
    } else {
        memcpy(SLOT(to,16,char *)+region->dstOffset,SLOT(from,16,char *)+region->srcOffset,region->size);
        copies++;
    }
}
void *sparse_get(void *c,uint64_t a,uint64_t b) { assert(c==cache && a==b); sparse++;return c; }
void sparse_resident(void *c,void *r,uint64_t a,uint64_t b) { assert(c==r && a==b); sparse++; }
void sparse_dma(void *c) { assert(c==cache); sparse++; }
void sync_range(void *c,void *r,uint64_t addr,uint32_t n,unsigned a,unsigned b) {
    assert(c==cache && r==MAPPING(c)->live && !a && !b);
    assert((addr==16384 && n==16384) || (addr==63*16384 && n==66*16384));
    dma++;
}
void semaphore_release(void *s) { assert(s==cache);destroyed++; }
int renderer_create(void *p) { return SLOT(p,0x30,VkDevice)!=NULL; }
int main(void) {
    void *loader=dlopen("libvulkan.so",RTLD_NOW);
    assert(loader);
    PFN_vkGetInstanceProcAddr gpa=(PFN_vkGetInstanceProcAddr)dlsym(loader,"vkGetInstanceProcAddr");
    VkApplicationInfo app={.sType=VK_STRUCTURE_TYPE_APPLICATION_INFO,.apiVersion=VK_API_VERSION_1_3};
    VkInstanceCreateInfo ic={.sType=VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO,.pApplicationInfo=&app};
    VkInstance inst=NULL;
    assert(!((PFN_vkCreateInstance)gpa(NULL,"vkCreateInstance"))(&ic,NULL,&inst));
    uint32_t count=1;
    assert(((PFN_vkEnumeratePhysicalDevices)gpa(inst,"vkEnumeratePhysicalDevices"))(inst,&count,&physical)>=0 && physical);
    ((PFN_vkGetPhysicalDeviceMemoryProperties)gpa(inst,"vkGetPhysicalDeviceMemoryProperties"))(physical,&props);
    get_proc=(PFN_vkGetDeviceProcAddr)gpa(inst,"vkGetDeviceProcAddr");
    count=16;
    VkQueueFamilyProperties queues[16];
    guard_queues(physical,&count,queues,(PFN_vkGetPhysicalDeviceQueueFamilyProperties)gpa(inst,"vkGetPhysicalDeviceQueueFamilyProperties"));
    assert(count && (queues[0].queueFlags&VK_QUEUE_GRAPHICS_BIT) && !(queues[0].queueFlags&VK_QUEUE_SPARSE_BINDING_BIT));
    float priority=1;
    VkDeviceQueueCreateInfo q={.sType=VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,.queueCount=1,.pQueuePriorities=&priority};
    VkPhysicalDeviceVulkan12Features v12={.sType=VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES,.bufferDeviceAddress=1};
    VkDeviceCreateInfo ci={.sType=VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,.queueCreateInfoCount=1,.pQueueCreateInfos=&q,.pNext=&v12};
    PFN_vkVoidFunction table[200]={0};
    table[0x30/8]=gpa(inst,"vkGetPhysicalDeviceProperties");
    table[0x490/8]=gpa(inst,"vkGetPhysicalDeviceFeatures2");
    table[0x50/8]=gpa(inst,"vkGetDeviceProcAddr");
    table[0x58/8]=gpa(inst,"vkCreateDevice");
    VkPhysicalDeviceProperties properties;
    ((PFN_vkGetPhysicalDeviceProperties)table[0x30/8])(physical,&properties);
    extension_path=properties.apiVersion<VK_API_VERSION_1_3;
    printf("Dense test: %s\n",properties.deviceName);
    if (extension_path) {
        // Test the range manager in isolation on pre-1.3 devices offering KHR BDA.
        // This does not qualify the device for the renderer or its startup guard.
        VkPhysicalDeviceBufferDeviceAddressFeatures bda={
            .sType=VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_BUFFER_DEVICE_ADDRESS_FEATURES};
        VkPhysicalDeviceFeatures2 caps={.sType=VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2,.pNext=&bda};
        ((PFN_vkGetPhysicalDeviceFeatures2)table[0x490/8])(physical,&caps);
        const char *ext=VK_KHR_BUFFER_DEVICE_ADDRESS_EXTENSION_NAME;
        ci.enabledExtensionCount=1;
        ci.ppEnabledExtensionNames=&ext;
        ci.pNext=&bda;
        if (!bda.bufferDeviceAddress) {
            puts("SKIP: no KHR buffer device address");
            ((PFN_vkDestroyInstance)gpa(inst,"vkDestroyInstance"))(inst,NULL);
            return 77;
        }
        assert(!((PFN_vkCreateDevice)table[0x58/8])(physical,&ci,NULL,&device));
        assert(FN(GetBufferDeviceAddressKHR));
        puts("KHR address path: isolated dense test only");
    } else {
        assert(!guard_device(physical,&ci,NULL,&device,table));
        table[0x5f0/8]=get_proc(device,"vkGetDeviceBufferMemoryRequirements");
        assert(table[0x5f0/8]);
    }
    SLOT(instance,0x18,VkPhysicalDevice)=physical;
    SLOT(instance,0x30,VkDevice)=device;
    SLOT(cache,0,void *)=instance;
    BLOCK_SHIFT(cache)=14;
    SLOT(cache,0x1980,void *)=addresses;
    assert(guard_renderer(instance));
    guard_resident(cache,guard_arena(cache,1,1),1,1);
    guard_dma(cache);
    assert(sparse==3);
    VkBufferCreateInfo buffer={.sType=VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,.size=1ull<<32,.flags=3,.usage=VK_BUFFER_USAGE_STORAGE_BUFFER_BIT};
    VkDeviceBufferMemoryRequirements request={.sType=VK_STRUCTURE_TYPE_DEVICE_BUFFER_MEMORY_REQUIREMENTS,.pCreateInfo=&buffer};
    VkMemoryRequirements2 req={.sType=VK_STRUCTURE_TYPE_MEMORY_REQUIREMENTS_2};
    if (extension_path) DENSE_MODE(cache)=DENSE_TAG;
    else {
        guard_requirements(device,&request,&req,table,cache);
        assert(DENSE_MODE(cache)==DENSE_TAG && buffer.flags==3 && req.memoryRequirements.size==DENSE_UNIT);
    }
    DenseRun *left=guard_arena(cache,1,1);
    guard_resident(cache,left,1,1);
    assert(guard_arena(cache,2,10)==left && addresses[1]==left->gpu+16384);
    SLOT(left,16,char *)[16384]=55;
    DenseRun *right=guard_arena(cache,128,128);
    guard_resident(cache,right,128,128);
    SLOT(right,16,char *)[0]=72;
    DenseRun *joined=guard_arena(cache,63,128);
    assert(copies==2 && refs==3 && SLOT(joined,16,char *)[16384]==55 && SLOT(joined,16,char *)[2*DENSE_UNIT]==72);
    assert(addresses[1]==joined->gpu+16384 && !addresses[48] && addresses[128]==joined->gpu+2*DENSE_UNIT);
    guard_resident(cache,joined,63,128);
    guard_dma(cache);
    assert(dma==2 && !errors && sparse==3);
    assert(!guard_arena(cache,0,65535) && errors==1);
    guard_release(cache,cache);
    assert(!refs && destroyed==1);
    copies=0;
    for (unsigned i=1; i<=32; i++) {
        DenseRun *r=guard_arena(cache,0,i*64-1);
        assert(r);
        guard_resident(cache,r,0,i*64-1);
        char *bytes=SLOT(r,16,char *);
        if (i>1) assert(bytes[(i-2)*DENSE_UNIT]==i-1);
        bytes[(i-1)*DENSE_UNIT]=(char)i;
        assert(addresses[i*64-1]==r->gpu+((i*64-1)<<14));
    }
    assert(MAPPING(cache)->allocated<=63*DENSE_UNIT && copies<=5 && errors==1);
    printf("PASS: repeated growth to 32 MiB, %llu MiB allocated, %u copies\n",
        (unsigned long long)(MAPPING(cache)->allocated/DENSE_UNIT), copies);
    guard_release(cache,cache);
    assert(!refs && destroyed==2);
    FN(DestroyDevice)(device,NULL);
    ((PFN_vkDestroyInstance)gpa(inst,"vkDestroyInstance"))(inst,NULL);
    puts("PASS: dense Vulkan buffers, merge, address remap, DMA, budget and release");
}
