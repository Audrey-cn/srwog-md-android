// Test with the NDK against an Android Vulkan device. No game data required.
#define GUARD_TEST
#include "../native/vulkan_startup_guard.c"
#include <assert.h>
#include <dlfcn.h>
static unsigned fatalities, attempts;
static char last[320];
static PFN_vkVoidFunction table[200];
static void publish(const char *text, int fatal) {
    puts(text);
    snprintf(last,sizeof(last),"%s",text);
    fatalities += fatal;
}
static int timeline = 1;
static void features(VkPhysicalDevice dev, VkPhysicalDeviceFeatures2 *f) {
    (void)dev;
    VkPhysicalDeviceVulkan11Features *eleven = f->pNext;
    VkPhysicalDeviceVulkan12Features *twelve = eleven->pNext;
    VkPhysicalDeviceVulkan13Features *thirteen = twelve->pNext;
    twelve->timelineSemaphore = timeline;
    thirteen->synchronization2 = thirteen->dynamicRendering = 1;
}
static VkResult semaphore(VkDevice dev,const VkSemaphoreCreateInfo *ci,
                          const VkAllocationCallbacks *alloc,VkSemaphore *out) {
    (void)dev; (void)ci; (void)alloc;
    *out = (VkSemaphore)1;
    return VK_SUCCESS;
}
static PFN_vkVoidFunction resolve(VkDevice dev,const char *name) {
    (void)dev;
    return strcmp(name,"vkCreateSemaphore") ? NULL : (PFN_vkVoidFunction)semaphore;
}
static VkResult make(VkPhysicalDevice dev,const VkDeviceCreateInfo *info,
                     const VkAllocationCallbacks *alloc,VkDevice *out) {
    (void)dev; (void)alloc;
    attempts++;
    VkPhysicalDeviceVulkan12Features *v = (void *)info->pNext;
    assert(v->timelineSemaphore);
    if (v->shaderFloat16) return VK_ERROR_FEATURE_NOT_PRESENT;
    *out = (VkDevice)1;
    return VK_SUCCESS;
}
static VkResult oom(VkPhysicalDevice dev,const VkDeviceCreateInfo *info,
                    const VkAllocationCallbacks *alloc,VkDevice *out) {
    (void)dev; (void)info; (void)alloc; (void)out; attempts++;
    return VK_ERROR_OUT_OF_DEVICE_MEMORY;
}
static void failures(void) {
    VkDevice dev = NULL;
    VkPhysicalDevice gpu = (VkPhysicalDevice)1;
    VkPhysicalDeviceVulkan12Features v = {.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES,
                                             .shaderFloat16=1};
    VkDeviceCreateInfo ci = {.sType=VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .pNext=&v};
    assert(guard_device(gpu,&ci,NULL,&dev,table)==VK_ERROR_INITIALIZATION_FAILED);
    table[0x58/8]=(PFN_vkVoidFunction)make;
    table[0x490/8]=(PFN_vkVoidFunction)features;
    table[0x50/8]=(PFN_vkVoidFunction)resolve;
    timeline=0;
    assert(guard_device(gpu,&ci,NULL,&dev,table)==VK_ERROR_FEATURE_NOT_PRESENT);
    assert(!attempts && !dev);
    timeline=1;
    assert(guard_device(gpu,&ci,NULL,&dev,table)==VK_SUCCESS);
    assert(attempts==2 && dev && v.shaderFloat16 && !v.timelineSemaphore);
    VkSemaphore sem=NULL;
    assert(guard_semaphore(dev,NULL,NULL,&sem,table)==VK_SUCCESS && sem);
    assert(guard_resolve(dev,"vkGetDeviceProcAddr",resolve)==(PFN_vkVoidFunction)resolve);
    assert(guard_resolve_create(dev,"vkCreateSemaphore",NULL,table)==(PFN_vkVoidFunction)semaphore);
    assert(guard_semaphore(NULL,NULL,NULL,&sem,table)==VK_ERROR_INITIALIZATION_FAILED);
    table[0x50/8]=NULL;
    table[0x140/8]=NULL;
    assert(guard_semaphore(dev,NULL,NULL,&sem,table)==VK_ERROR_INITIALIZATION_FAILED);
    table[0x50/8]=(PFN_vkVoidFunction)resolve;
    table[0x58/8]=(PFN_vkVoidFunction)oom;
    assert(guard_device(gpu,&ci,NULL,&dev,table)==VK_ERROR_OUT_OF_DEVICE_MEMORY);
    assert(fatalities==5 && attempts==3);
    puts("PASS: rejected incomplete dispatch, recovered feature mismatch, handled OOM and missing timeline");
}

static void optional_chain(void) {
    VkPhysicalDeviceShaderAtomicFloat2FeaturesEXT atomic = {
        .sType=VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_ATOMIC_FLOAT_2_FEATURES_EXT};
    VkPhysicalDeviceExtendedDynamicState3FeaturesEXT eds3 = {
        .sType=VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTENDED_DYNAMIC_STATE_3_FEATURES_EXT, .pNext=&atomic};
    VkPhysicalDeviceVulkan13Features v13 = {
        .sType=VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES, .pNext=&eds3};
    VkPhysicalDeviceFeatures2 core = {.sType=VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, .pNext=&v13};
    Removed removed = {0};
    filter_optional(&removed,(void *)&core,0,NULL,NULL);
    assert(removed.count==2 && core.pNext==&v13 && !v13.pNext);
    restore_optional(&removed);
    assert(v13.pNext==&eds3 && eds3.pNext==&atomic && !atomic.pNext);
    VkExtensionProperties advertised[]={{.extensionName=VK_EXT_SHADER_ATOMIC_FLOAT_2_EXTENSION_NAME}};
    filter_optional(&removed,(void *)&core,1,advertised,NULL);
    assert(removed.count==1 && v13.pNext==&atomic);
    restore_optional(&removed);
    const char *enabled[]={VK_EXT_EXTENDED_DYNAMIC_STATE_3_EXTENSION_NAME, VK_EXT_SHADER_ATOMIC_FLOAT_2_EXTENSION_NAME};
    filter_optional(&removed,(void *)&core,2,NULL,enabled);
    assert(!removed.count && v13.pNext==&eds3 && eds3.pNext==&atomic);
    puts("PASS: optional feature query and device chains restored");
}

int main(void) {
    optional_chain();
    failures();
    memset(table,0,sizeof(table));
    void *loader=dlopen("libvulkan.so",RTLD_NOW);
    assert(loader);
    PFN_vkGetInstanceProcAddr gpa=(PFN_vkGetInstanceProcAddr)dlsym(loader,"vkGetInstanceProcAddr");
    assert(gpa);
    VkApplicationInfo app={.sType=VK_STRUCTURE_TYPE_APPLICATION_INFO,.apiVersion=VK_API_VERSION_1_3};
    VkInstanceCreateInfo ci={.sType=VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO,.pApplicationInfo=&app};
    VkInstance instance=NULL;
    assert(((PFN_vkCreateInstance)gpa(NULL,"vkCreateInstance"))(&ci,NULL,&instance)==VK_SUCCESS);
    uint32_t count=1;
    VkPhysicalDevice gpu=NULL;
    VkResult enumeration=((PFN_vkEnumeratePhysicalDevices)gpa(instance,"vkEnumeratePhysicalDevices"))(instance,&count,&gpu);
    assert(enumeration>=0 && gpu);
    table[0x30/8]=gpa(instance,"vkGetPhysicalDeviceProperties");
    table[0x490/8]=gpa(instance,"vkGetPhysicalDeviceFeatures2");
    table[0x50/8]=gpa(instance,"vkGetDeviceProcAddr");
    table[0x58/8]=gpa(instance,"vkCreateDevice");
    float priority=1;
    VkDeviceQueueCreateInfo queue={.sType=VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,
        .queueFamilyIndex=0,.queueCount=1,.pQueuePriorities=&priority};
    VkDeviceCreateInfo device_ci={.sType=VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,.queueCreateInfoCount=1,
        .pQueueCreateInfos=&queue};
    VkDevice device=NULL;
    VkResult result=guard_device(gpu,&device_ci,NULL,&device,table);
    if (result==VK_ERROR_FEATURE_NOT_PRESENT) {
        assert(!device && fatalities==6);
        ((PFN_vkDestroyInstance)gpa(instance,"vkDestroyInstance"))(instance,NULL);
        puts("SKIP: guard rejected unsupported device, no live timeline test");
        return 77;
    }
    assert(result==VK_SUCCESS);
    VkSemaphoreTypeCreateInfo type={.sType=VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO,
        .semaphoreType=VK_SEMAPHORE_TYPE_TIMELINE};
    VkSemaphoreCreateInfo sem_ci={.sType=VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO,.pNext=&type};
    VkSemaphore sem=NULL;
    assert(guard_semaphore(device,&sem_ci,NULL,&sem,table)==VK_SUCCESS);
    uint64_t value=42;
    assert(((PFN_vkGetSemaphoreCounterValue)gpa(instance,"vkGetSemaphoreCounterValue"))(device,sem,&value)==VK_SUCCESS && value==0);
    ((PFN_vkDestroySemaphore)gpa(instance,"vkDestroySemaphore"))(device,sem,NULL);
    ((PFN_vkDestroyDevice)gpa(instance,"vkDestroyDevice"))(device,NULL);
    ((PFN_vkDestroyInstance)gpa(instance,"vkDestroyInstance"))(instance,NULL);
    assert(fatalities==5);
    puts("PASS: Vulkan device and timeline semaphore created and released");
}
