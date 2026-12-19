// SPDX-License-Identifier: GPL-2.0-or-later
// Startup only. Always use the renderer's dispatch, never the system Vulkan loader.
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>
#include <stdio.h>
#include <stdarg.h>
#include <stddef.h>
#include <string.h>

#ifdef GUARD_TEST
static void publish(const char *text, int fatal);
#else
#include <jni.h>
#include <unistd.h>
extern void *SDL_GetAndroidJNIEnv(void);
extern void *SDL_GetAndroidActivity(void);
static void publish(const char *text, int fatal) {
    JNIEnv *env = SDL_GetAndroidJNIEnv();
    jobject activity = env ? SDL_GetAndroidActivity() : NULL;
    if (activity) {
        jclass type = (*env)->GetObjectClass(env, activity);
        jmethodID report = (*env)->GetMethodID(env, type, "onVulkanStartup", "(Ljava/lang/String;Z)V");
        if (report) {
            jstring line = (*env)->NewStringUTF(env, text);
            if (line) {
                (*env)->CallVoidMethod(env, activity, report, line, (jboolean)fatal);
                (*env)->DeleteLocalRef(env, line);
            }
        }
        if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
        (*env)->DeleteLocalRef(env, type);
        (*env)->DeleteLocalRef(env, activity);
    }
    // The failed constructor cannot unwind a live renderer. Java holds the SDL
    // thread until the player closes the error UI, then requests a clean process.
    if (fatal) _exit(73);
}
#endif

static void report(int fatal, const char *format, ...) {
    char text[320];
    va_list args;
    va_start(args, format);
    vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    publish(text, fatal);
}

// One pinned Vulkan-Hpp dispatch ABI, verified by the offline runtime builder.
#define ENTRY(name, offset) ((PFN_vk##name)dispatch[(offset) / sizeof(void *)])

typedef struct {
    VkPhysicalDeviceFeatures2 core;
    VkPhysicalDeviceVulkan11Features v11;
    VkPhysicalDeviceVulkan12Features v12;
    VkPhysicalDeviceVulkan13Features v13;
} Support;

typedef struct {
    VkBool32 *field;
    VkBool32 original;
} Change;

typedef struct {
    Change fields[192];
    unsigned count;
} Changes;

static void set_flag(Changes *changes, VkBool32 *field, VkBool32 value) {
    if (*field == value || changes->count >= 192) return;
    changes->fields[changes->count++] = (Change){field, *field};
    *field = value;
}

// The audited renderer owns writable, stack-local feature structures. Scope all
// edits to vkCreateDevice, including the retry, and leave unknown pNext nodes alone.
static void intersect(Changes *changes, void *requested, const void *supported, size_t bytes) {
    for (size_t i = 0; i < bytes; i += sizeof(VkBool32)) {
        VkBool32 *want = (VkBool32 *)((char *)requested + i);
        const VkBool32 *have = (const VkBool32 *)((const char *)supported + i);
        if (*want && !*have) set_flag(changes, want, VK_FALSE);
    }
}

#define FILTER(T, member, first, last) \
    intersect(edits, &((T *)p)->first, &support->member.first, \
              offsetof(T,last) + sizeof(VkBool32) - offsetof(T,first))

static int adjust(VkDeviceCreateInfo *info, const Support *support, Changes *edits,
                  VkPhysicalDeviceTimelineSemaphoreFeatures *timeline, int retry) {
    int found = 0;
    if (retry && info->pEnabledFeatures)
        intersect(edits, (void *)info->pEnabledFeatures, &support->core.features,
                  sizeof(VkPhysicalDeviceFeatures));
    for (VkBaseOutStructure *p = (void *)info->pNext; p; p = p->pNext) {
        switch (p->sType) {
        case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2:
            if (retry) intersect(edits, &((VkPhysicalDeviceFeatures2 *)p)->features,
                                 &support->core.features, sizeof(VkPhysicalDeviceFeatures));
            break;
        case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES:
            if (retry) FILTER(VkPhysicalDeviceVulkan11Features, v11, storageBuffer16BitAccess, shaderDrawParameters);
            break;
        case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES:
            if (retry) FILTER(VkPhysicalDeviceVulkan12Features, v12, samplerMirrorClampToEdge, subgroupBroadcastDynamicId);
            set_flag(edits, &((VkPhysicalDeviceVulkan12Features *)p)->timelineSemaphore, VK_TRUE);
            found = 1;
            break;
        case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES:
            if (retry) FILTER(VkPhysicalDeviceVulkan13Features, v13, robustImageAccess, maintenance4);
            break;
        case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_TIMELINE_SEMAPHORE_FEATURES:
            set_flag(edits, &((VkPhysicalDeviceTimelineSemaphoreFeatures *)p)->timelineSemaphore, VK_TRUE);
            found = 1;
            break;
        default: break;
        }
    }
    if (!found) {
        timeline->pNext = (void *)info->pNext;
        info->pNext = timeline;
    }
    return found;
}

static VkResult fail(const char *stage, VkResult code) {
    report(1, "%s failed, VkResult=%d", stage, (int)code);
    return code;
}

#ifdef GUARD_TEST
#include <stdlib.h>
static void *extension_alloc(size_t n) { return malloc(n); }
static void extension_free(void *p) { free(p); }
#else
extern void *cache_alloc(size_t);
extern void cache_free(void *);
#define extension_alloc cache_alloc
#define extension_free cache_free
#endif

// Some Android Vulkan transports abort the whole VM when an unadvertised
// optional feature struct crosses the boundary, even for a read-only query.
static const char *extension_for(VkStructureType type) {
    switch ((int)type) {
#define OPTIONAL(id, name) case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_##id: return "VK_" #name
    OPTIONAL(EXTENDED_DYNAMIC_STATE_3_FEATURES_EXT, EXT_extended_dynamic_state3);
    OPTIONAL(SHADER_ATOMIC_FLOAT_2_FEATURES_EXT, EXT_shader_atomic_float2);
    OPTIONAL(SHADER_ATOMIC_FLOAT_FEATURES_EXT, EXT_shader_atomic_float);
    OPTIONAL(ROBUSTNESS_2_FEATURES_EXT, EXT_robustness2);
    OPTIONAL(SHADER_CLOCK_FEATURES_KHR, KHR_shader_clock);
    OPTIONAL(PIPELINE_EXECUTABLE_PROPERTIES_FEATURES_KHR, KHR_pipeline_executable_properties);
    OPTIONAL(IMAGE_2D_VIEW_OF_3D_FEATURES_EXT, EXT_image_2d_view_of_3d);
    OPTIONAL(WORKGROUP_MEMORY_EXPLICIT_LAYOUT_FEATURES_KHR, KHR_workgroup_memory_explicit_layout);
    OPTIONAL(COMPUTE_SHADER_DERIVATIVES_FEATURES_NV, KHR_compute_shader_derivatives);
    OPTIONAL(PRIMITIVE_TOPOLOGY_LIST_RESTART_FEATURES_EXT, EXT_primitive_topology_list_restart);
    OPTIONAL(MAINTENANCE_5_FEATURES_KHR, KHR_maintenance5);
    OPTIONAL(VERTEX_INPUT_DYNAMIC_STATE_FEATURES_EXT, EXT_vertex_input_dynamic_state);
    OPTIONAL(VERTEX_ATTRIBUTE_DIVISOR_FEATURES_KHR, EXT_vertex_attribute_divisor);
    OPTIONAL(DEPTH_CLIP_ENABLE_FEATURES_EXT, EXT_depth_clip_enable);
    OPTIONAL(PROVOKING_VERTEX_FEATURES_EXT, EXT_provoking_vertex);
    OPTIONAL(ATTACHMENT_FEEDBACK_LOOP_DYNAMIC_STATE_FEATURES_EXT, EXT_attachment_feedback_loop_dynamic_state);
    OPTIONAL(FRAGMENT_SHADER_BARYCENTRIC_FEATURES_KHR, KHR_fragment_shader_barycentric);
#undef OPTIONAL
    // Newer than the NDK r28 headers.
    case 1000483000: return "VK_KHR_pipeline_binary";
    case 1000574000: return "VK_KHR_maintenance8";
    default: return NULL;
    }
}

typedef struct {
    void *parent[32], *node[32];
    unsigned count;
} Removed;

static int same_name(const char *a, const char *b) {
    while (*a && *a == *b) { ++a; ++b; }
    return !*a && !*b;
}

// Access the common layout via bytes: the concrete Vulkan structs declare
// pNext with different pointer types and cannot alias a VkBaseOutStructure.
static void *chain_next(const void *node) {
    void *next;
    __builtin_memcpy(&next,(const char *)node+offsetof(VkBaseOutStructure,pNext),sizeof(next));
    return next;
}

static void chain_link(void *node,void *next) {
    __builtin_memcpy((char *)node+offsetof(VkBaseOutStructure,pNext),&next,sizeof(next));
}

// The input chain is stack-local and zero-initialized by this renderer. Keep
// the original order (including adjacent removals) for the caller's reads.
static void filter_optional(Removed *removed, void *parent, uint32_t count,
                            const VkExtensionProperties *available, const char *const *enabled) {
    void *node;
    while ((node=chain_next(parent))) {
        VkStructureType type;
        __builtin_memcpy(&type,node,sizeof(type));
        const char *name = extension_for(type);
        uint32_t i = 0;
        if (name) {
            for (; i<count; ++i)
                if (same_name(name,available ? available[i].extensionName : enabled[i])) break;
        }
        if (name && i==count && removed->count < 32) {
            removed->parent[removed->count] = parent;
            removed->node[removed->count++] = node;
            chain_link(parent,chain_next(node));
        } else parent = node;
    }
}

static void restore_optional(Removed *removed) {
    while (removed->count) {
        unsigned i = --removed->count;
        chain_link(removed->parent[i],removed->node[i]);
    }
}

void guard_features(VkPhysicalDevice gpu, VkPhysicalDeviceFeatures2 *features,
                    PFN_vkVoidFunction *dispatch) {
    if (!gpu || !features || !dispatch) { fail("feature query input",VK_ERROR_INITIALIZATION_FAILED); return; }
    PFN_vkGetPhysicalDeviceFeatures2 query = ENTRY(GetPhysicalDeviceFeatures2,0x490);
    PFN_vkEnumerateDeviceExtensionProperties enumerate = ENTRY(EnumerateDeviceExtensionProperties,0x70);
    if (!query || !enumerate) { fail("feature query dispatch",VK_ERROR_INITIALIZATION_FAILED); return; }
    uint32_t count = 0;
    VkResult result = enumerate(gpu,NULL,&count,NULL);
    if (result != VK_SUCCESS) { fail("device extensions",result); return; }
    if (!count || count > 1024) { fail("extension count",VK_ERROR_INITIALIZATION_FAILED); return; }
    VkExtensionProperties *extensions = extension_alloc(count * sizeof(*extensions));
    if (!extensions) { fail("device extensions",VK_ERROR_OUT_OF_HOST_MEMORY); return; }
    result = enumerate(gpu,NULL,&count,extensions);
    if (result != VK_SUCCESS) {
        extension_free(extensions);
        fail("device extensions",result);
        return;
    }
    int push = 0;
    for (uint32_t i=0; i<count; ++i)
        push |= same_name(extensions[i].extensionName,VK_KHR_PUSH_DESCRIPTOR_EXTENSION_NAME);
    if (!push) {
        extension_free(extensions);
        // The pinned renderer requires this extension by name (vk_instance.cpp:318).
        fail("required VK_KHR_push_descriptor",VK_ERROR_EXTENSION_NOT_PRESENT);
        return;
    }
    Removed removed = {0};
    filter_optional(&removed,(void *)features,count,extensions,NULL);
    extension_free(extensions);
    report(0,"optional feature queries omitted=%u",removed.count);
    query(gpu,features);
    restore_optional(&removed);
}

VkResult guard_device(VkPhysicalDevice physical, const VkDeviceCreateInfo *requested,
                      const VkAllocationCallbacks *alloc, VkDevice *out, PFN_vkVoidFunction *dispatch) {
    if (!physical || !requested || !out || !dispatch || !ENTRY(CreateDevice,0x58) ||
        !ENTRY(GetDeviceProcAddr,0x50) || !ENTRY(GetPhysicalDeviceFeatures2,0x490))
        return fail("device dispatch", VK_ERROR_INITIALIZATION_FAILED);

    VkPhysicalDeviceProperties props = {0};
    if (ENTRY(GetPhysicalDeviceProperties,0x30)) ENTRY(GetPhysicalDeviceProperties,0x30)(physical, &props);
    Support support = {0};
    support.core.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
    support.core.pNext = &support.v11;
    support.v11.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES;
    support.v11.pNext = &support.v12;
    support.v12.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES;
    support.v12.pNext = &support.v13;
    support.v13.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES;
    ENTRY(GetPhysicalDeviceFeatures2,0x490)(physical, &support.core);
    report(0, "GPU=%x:%x Vulkan=%u.%u.%u driver=%u timeline=%u dynamic=%u sync2=%u BC=%u sparseBinding=%u sparseBuffer=%u",
           props.vendorID, props.deviceID, VK_API_VERSION_MAJOR(props.apiVersion),
           VK_API_VERSION_MINOR(props.apiVersion), VK_API_VERSION_PATCH(props.apiVersion),
           props.driverVersion, support.v12.timelineSemaphore, support.v13.dynamicRendering,
           support.v13.synchronization2, support.core.features.textureCompressionBC,
           support.core.features.sparseBinding, support.core.features.sparseResidencyBuffer);
    if (!support.v12.timelineSemaphore) return fail("timelineSemaphore", VK_ERROR_FEATURE_NOT_PRESENT);
    if (!support.v13.dynamicRendering || !support.v13.synchronization2)
        return fail("dynamicRendering/synchronization2", VK_ERROR_FEATURE_NOT_PRESENT);

    VkDeviceCreateInfo info = *requested;
    Removed removed = {0};
    filter_optional(&removed,(void *)&info,info.enabledExtensionCount,NULL,info.ppEnabledExtensionNames);
    Changes edits = {0};
    VkPhysicalDeviceTimelineSemaphoreFeatures timeline = {
        .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_TIMELINE_SEMAPHORE_FEATURES, .timelineSemaphore = VK_TRUE};
    int found = adjust(&info, &support, &edits, &timeline, 0);
    unsigned initial = edits.count;
    VkResult result = ENTRY(CreateDevice,0x58)(physical, &info, alloc, out);
    if (result == VK_ERROR_FEATURE_NOT_PRESENT) {
        adjust(&info, &support, &edits, &timeline, 1);
        if (edits.count > initial) {
            report(0, "vkCreateDevice=%d retry filtered=%u", (int)result, edits.count - initial);
            *out = VK_NULL_HANDLE;
            result = ENTRY(CreateDevice,0x58)(physical, &info, alloc, out);
        }
    }
    restore_optional(&removed);
    while (edits.count) {
        Change c = edits.fields[--edits.count];
        *c.field = c.original;
    }
    if (result != VK_SUCCESS || !*out)
        return fail("vkCreateDevice", result == VK_SUCCESS ? VK_ERROR_INITIALIZATION_FAILED : result);
    PFN_vkGetDeviceProcAddr resolve = ENTRY(GetDeviceProcAddr,0x50);
    // Vulkan-Hpp resolves vkGetDeviceProcAddr through itself during device init.
    // Some loaders return NULL for that lookup. Preserve the working resolver.
    if (!resolve(*out, "vkCreateSemaphore") && !ENTRY(CreateSemaphore,0x140))
        return fail("vkCreateSemaphore dispatch", VK_ERROR_INITIALIZATION_FAILED);
    report(0, "vkCreateDevice=0 timeline=%s", !found ? "added" : initial ? "enabled" : "ready");
    return result;
}

PFN_vkVoidFunction guard_resolve(VkDevice device, const char *name, PFN_vkGetDeviceProcAddr resolver) {
    PFN_vkVoidFunction fn = resolver ? resolver(device, name) : NULL;
    if (!fn && resolver) fn = (PFN_vkVoidFunction)resolver;
    return fn;
}

VkResult guard_semaphore(VkDevice device, const VkSemaphoreCreateInfo *info,
                         const VkAllocationCallbacks *alloc, VkSemaphore *out,
                         PFN_vkVoidFunction *dispatch) {
    if (!device || !dispatch || !out) {
        report(1,"timeline missing: device=%d dispatch=%d output=%d", !device, !dispatch, !out);
        return VK_ERROR_INITIALIZATION_FAILED;
    }
    PFN_vkCreateSemaphore create = ENTRY(CreateSemaphore,0x140);
    if (!create && ENTRY(GetDeviceProcAddr,0x50)) {
        create = (PFN_vkCreateSemaphore)ENTRY(GetDeviceProcAddr,0x50)(device, "vkCreateSemaphore");
        if (create) dispatch[0x140/sizeof(void *)] = (PFN_vkVoidFunction)create;
    }
    if (!create) return fail("timeline dispatch", VK_ERROR_INITIALIZATION_FAILED);
    VkResult result = create(device, info, alloc, out);
    if (result != VK_SUCCESS || !*out)
        return fail("vkCreateSemaphore", result == VK_SUCCESS ? VK_ERROR_INITIALIZATION_FAILED : result);
    report(0, "vkCreateSemaphore timeline=0");
    return result;
}

PFN_vkVoidFunction guard_resolve_create(VkDevice device, const char *name,
                                        PFN_vkGetDeviceProcAddr resolver,
                                        PFN_vkVoidFunction *dispatch) {
    PFN_vkVoidFunction fn = resolver ? resolver(device, name) : NULL;
    if (!fn && dispatch) fn = dispatch[0x140 / sizeof(void *)];
    return fn;
}

#if !defined(GUARD_TEST) || defined(TEST_DENSE)
#include "vulkan_dense_cache.h"
#endif
