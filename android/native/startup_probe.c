// SPDX-License-Identifier: GPL-2.0-or-later
// Runs in :gpu_probe only. Do not load SDL, the guest or a custom ICD here.
#include <jni.h>
#define VK_USE_PLATFORM_ANDROID_KHR
#include <android/native_window_jni.h>
#include <vulkan/vulkan.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

static int has_swapchain(VkPhysicalDevice gpu) {
    uint32_t n = 0;
    if (vkEnumerateDeviceExtensionProperties(gpu, NULL, &n, NULL) || !n) return 0;
    VkExtensionProperties *list = calloc(n, sizeof(*list));
    if (!list) return 0;
    int ok = 0;
    if (vkEnumerateDeviceExtensionProperties(gpu, NULL, &n, list) == VK_SUCCESS)
        for (uint32_t i = 0; i < n; ++i)
            if (!strcmp(list[i].extensionName, VK_KHR_SWAPCHAIN_EXTENSION_NAME)) ok = 1;
    free(list);
    return ok;
}

// Use one loader and one instance for the entire disposable Android surface.
static int surface_format(VkInstance instance, VkPhysicalDevice gpu, ANativeWindow *window) {
    if (!window) return 0;
    VkAndroidSurfaceCreateInfoKHR info = {.sType = VK_STRUCTURE_TYPE_ANDROID_SURFACE_CREATE_INFO_KHR,
        .window = window};
    VkSurfaceKHR surface;
    VkResult rc = vkCreateAndroidSurfaceKHR(instance, &info, NULL, &surface);
    if (rc != VK_SUCCESS) return rc;
    uint32_t count = 0;
    int format = 0;
    rc = vkGetPhysicalDeviceSurfaceFormatsKHR(gpu, surface, &count, NULL);
    if (rc == VK_SUCCESS && count) {
        VkSurfaceFormatKHR *list = calloc(count, sizeof(*list));
        if (list) {
            rc = vkGetPhysicalDeviceSurfaceFormatsKHR(gpu, surface, &count, list);
            if (rc == VK_SUCCESS) {
                for (uint32_t i = 0; i < count; ++i) {
                    if (list[i].format == VK_FORMAT_UNDEFINED ||
                        list[i].format == VK_FORMAT_R8G8B8A8_UNORM ||
                        list[i].format == VK_FORMAT_B8G8R8A8_UNORM) {
                        format = list[i].format == VK_FORMAT_UNDEFINED
                            ? VK_FORMAT_R8G8B8A8_UNORM : list[i].format;
                        break;
                    }
                }
            }
            free(list);
        }
    }
    vkDestroySurfaceKHR(instance, surface, NULL);
    return rc == VK_SUCCESS ? format : (int)rc;
}

JNIEXPORT jstring JNICALL Java_dev_wie_ps4recomp_GpuProbe_inspect(JNIEnv *env, jclass cls, jobject target) {
    (void)cls;
    char result[768];
    uint32_t loader = VK_API_VERSION_1_0;
    PFN_vkEnumerateInstanceVersion enumerate = (PFN_vkEnumerateInstanceVersion)
        vkGetInstanceProcAddr(NULL, "vkEnumerateInstanceVersion");
    if (enumerate && enumerate(&loader) != VK_SUCCESS) loader = VK_API_VERSION_1_0;
    VkApplicationInfo app = {.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO,
        .pApplicationName = "Startup GPU check",
        .apiVersion = loader >= VK_API_VERSION_1_3 ? VK_API_VERSION_1_3 : loader};
    const char *extensions[] = {VK_KHR_SURFACE_EXTENSION_NAME, VK_KHR_ANDROID_SURFACE_EXTENSION_NAME};
    VkInstanceCreateInfo ci = {.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO,
        .pApplicationInfo = &app, .enabledExtensionCount = 2, .ppEnabledExtensionNames = extensions};
    VkInstance instance = VK_NULL_HANDLE;
    VkResult rc = vkCreateInstance(&ci, NULL, &instance);
    if (rc != VK_SUCCESS) {
        snprintf(result, sizeof result, "vkCreateInstance=%d", rc);
        return (*env)->NewStringUTF(env, result);
    }
    uint32_t n = 1;
    VkPhysicalDevice gpu;
    rc = vkEnumeratePhysicalDevices(instance, &n, &gpu);
    if ((rc != VK_SUCCESS && rc != VK_INCOMPLETE) || !n) {
        snprintf(result, sizeof result, "vkEnumeratePhysicalDevices=%d count=%u", rc, n);
    } else {
        VkPhysicalDeviceProperties p;
        vkGetPhysicalDeviceProperties(gpu, &p);
        VkPhysicalDeviceVulkan13Features core = {
            .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
        VkPhysicalDeviceFeatures2 features = {
            .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, .pNext = &core};
        PFN_vkGetPhysicalDeviceFeatures2 get = (PFN_vkGetPhysicalDeviceFeatures2)
            vkGetInstanceProcAddr(instance, "vkGetPhysicalDeviceFeatures2");
        if (get && loader >= VK_API_VERSION_1_3 && p.apiVersion >= VK_API_VERSION_1_3)
            get(gpu, &features);
        else
            vkGetPhysicalDeviceFeatures(gpu, &features.features);
        // The device name is UTF-8, while NewStringUTF expects modified UTF-8.
        p.deviceName[sizeof p.deviceName - 1] = 0;
        for (char *c = p.deviceName; *c; ++c)
            if (*c < 32 || *c > 126 || *c == '|') *c = ' ';
        ANativeWindow *window = ANativeWindow_fromSurface(env, target);
        int format = surface_format(instance, gpu, window);
        if (window) ANativeWindow_release(window);
        snprintf(result, sizeof result, "%s|%x|%x|%u|%u|%u|%u|%u|%u|%d|%d",
            p.deviceName, p.vendorID, p.deviceID, p.driverVersion, loader, p.apiVersion,
            features.features.textureCompressionBC, core.dynamicRendering,
            core.synchronization2, has_swapchain(gpu), format);
    }
    vkDestroyInstance(instance, NULL);
    return (*env)->NewStringUTF(env, result);
}
