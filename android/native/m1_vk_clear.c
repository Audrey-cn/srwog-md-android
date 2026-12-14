/*
 * M1a: minimal SDL3 + Vulkan clear-screen loop (K90 bring-up).
 *
 * Standalone presentation path used until M1c wires the shadPS4 core into the
 * ps4_gnm_metal.h seam. It validates the whole swapchain lifecycle on-device:
 * SDL_Vulkan_CreateSurface, instance/device/swapchain, FIFO present, background/restore,
 * resize, and a clean exit.
 *
 * Swapchain loss policy follows SDL3's own test/testvulkan.c: the VkSurfaceKHR is created
 * once and never recreated; only the swapchain and the objects built from its images
 * (views, render pass, framebuffers) are rebuilt on OUT_OF_DATE / SUBOPTIMAL / SURFACE_LOST.
 * (Recreating the Android surface via vkCreateAndroidSurfaceKHR crashed the loader in testing.)
 */
#include "m1_vk_clear.h"

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>
#include <vulkan/vulkan.h>

#if defined(__ANDROID__)
#include <android/log.h>
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "M1VK", __VA_ARGS__)
#else
#define LOGI(...) fprintf(stderr, __VA_ARGS__)
#endif

static VkInstance g_instance;
static VkPhysicalDevice g_phys;
static VkDevice g_dev;
static VkQueue g_queue;
static uint32_t g_qfam;
static VkSurfaceKHR g_surface;

static VkSwapchainKHR g_swap;
static VkExtent2D g_extent;
static VkFormat g_format;
static uint32_t g_image_count;
static VkImage *g_images;
static VkImageView *g_views;
static VkRenderPass g_rp;
static VkFramebuffer *g_fbs;

static bool g_need_surface = false; // surface lost; recreate when SDL has a native window
static VkCommandPool g_pool;
static VkCommandBuffer g_cmd;
static VkSemaphore g_image_avail, g_render_done;
static VkFence g_inflight;

/* Android destroys the ANativeWindow when the task/surface goes away. SDL updates the
 * SDL_PROP_WINDOW_ANDROID_WINDOW_POINTER property only in onNativeSurfaceCreated, so reading it
 * during surfaceDestroyed->Created yields a stale pointer and vkCreateAndroidSurfaceKHR
 * SIGSEGVs at 0x98 (seen during recents-dismiss). Recreate the surface only after a window
 * event that follows the new surface (pixel size / shown / exposed). */
static bool g_surface_event = false;

static int native_window_ready(SDL_Window *window) {
    if (!g_surface_event) return 0;
    int w = 0, h = 0;
    SDL_GetWindowSizeInPixels(window, &w, &h);
    return w > 0 && h > 0;
}

static void swapchain_destroy(void) {
    if (g_dev) {
        for (uint32_t i = 0; i < g_image_count; i++) {
            if (g_fbs && g_fbs[i]) vkDestroyFramebuffer(g_dev, g_fbs[i], NULL);
            if (g_views && g_views[i]) vkDestroyImageView(g_dev, g_views[i], NULL);
        }
        if (g_rp) vkDestroyRenderPass(g_dev, g_rp, NULL);
        if (g_swap) vkDestroySwapchainKHR(g_dev, g_swap, NULL);
    }
    free(g_fbs); g_fbs = NULL;
    free(g_views); g_views = NULL;
    free(g_images); g_images = NULL;
    g_rp = VK_NULL_HANDLE;
    g_swap = VK_NULL_HANDLE;
    g_image_count = 0;
}

// Creates the swapchain and everything derived from its images. Returns 1 on success;
// 0 when the window has no usable size yet (caller retries).
static int swapchain_create(SDL_Window *window) {
    VkSurfaceCapabilitiesKHR caps;
    if (vkGetPhysicalDeviceSurfaceCapabilitiesKHR(g_phys, g_surface, &caps) != VK_SUCCESS) return 0;

    uint32_t n = 0;
    vkGetPhysicalDeviceSurfaceFormatsKHR(g_phys, g_surface, &n, NULL);
    if (n == 0) return 0;
    VkSurfaceFormatKHR *fmts = calloc(n, sizeof(*fmts));
    if (!fmts) return 0;
    vkGetPhysicalDeviceSurfaceFormatsKHR(g_phys, g_surface, &n, fmts);
    VkSurfaceFormatKHR chosen = fmts[0];
    for (uint32_t i = 0; i < n; i++) {
        if (fmts[i].format == VK_FORMAT_B8G8R8A8_UNORM || fmts[i].format == VK_FORMAT_R8G8B8A8_UNORM) {
            chosen = fmts[i];
            break;
        }
    }
    free(fmts);

    if (caps.currentExtent.width != 0xFFFFFFFFu) {
        g_extent = caps.currentExtent;
    } else {
        int w = 0, h = 0;
        SDL_GetWindowSizeInPixels(window, &w, &h);
        g_extent.width = (uint32_t)w;
        g_extent.height = (uint32_t)h;
    }
    if (g_extent.width == 0 || g_extent.height == 0) return 0;

    g_format = chosen.format;
    uint32_t want = caps.minImageCount < 2 ? 2 : caps.minImageCount;
    if (caps.maxImageCount && want > caps.maxImageCount) want = caps.maxImageCount;

    VkSwapchainCreateInfoKHR ci = {
        .sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR,
        .surface = g_surface,
        .minImageCount = want,
        .imageFormat = chosen.format,
        .imageColorSpace = chosen.colorSpace,
        .imageExtent = g_extent,
        .imageArrayLayers = 1,
        .imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT,
        .imageSharingMode = VK_SHARING_MODE_EXCLUSIVE,
        .preTransform = caps.currentTransform,
        .compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR,
        .presentMode = VK_PRESENT_MODE_FIFO_KHR, // vsync pacing (60/120 Hz per display)
        .clipped = VK_TRUE,
    };
    VkResult r = vkCreateSwapchainKHR(g_dev, &ci, NULL, &g_swap);
    if (r != VK_SUCCESS) {
        LOGI("vkCreateSwapchainKHR failed r=%d", r);
        return 0;
    }
    vkGetSwapchainImagesKHR(g_dev, g_swap, &g_image_count, NULL);
    g_images = calloc(g_image_count, sizeof(*g_images));
    vkGetSwapchainImagesKHR(g_dev, g_swap, &g_image_count, g_images);
    g_views = calloc(g_image_count, sizeof(*g_views));
    for (uint32_t i = 0; i < g_image_count; i++) {
        VkImageViewCreateInfo vci = {.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
                                     .image = g_images[i],
                                     .viewType = VK_IMAGE_VIEW_TYPE_2D,
                                     .format = g_format,
                                     .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
        vkCreateImageView(g_dev, &vci, NULL, &g_views[i]);
    }

    VkAttachmentDescription att = {.format = g_format,
                                   .samples = VK_SAMPLE_COUNT_1_BIT,
                                   .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR,
                                   .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
                                   .stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE,
                                   .stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE,
                                   .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
                                   .finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR};
    VkAttachmentReference ref = {0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    VkSubpassDescription sub = {.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS,
                                .colorAttachmentCount = 1, .pColorAttachments = &ref};
    VkRenderPassCreateInfo rpci = {.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO,
                                   .attachmentCount = 1, .pAttachments = &att,
                                   .subpassCount = 1, .pSubpasses = &sub};
    vkCreateRenderPass(g_dev, &rpci, NULL, &g_rp);

    g_fbs = calloc(g_image_count, sizeof(*g_fbs));
    for (uint32_t i = 0; i < g_image_count; i++) {
        VkFramebufferCreateInfo fci = {.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO,
                                       .renderPass = g_rp,
                                       .attachmentCount = 1,
                                       .pAttachments = &g_views[i],
                                       .width = g_extent.width,
                                       .height = g_extent.height,
                                       .layers = 1};
        vkCreateFramebuffer(g_dev, &fci, NULL, &g_fbs[i]);
    }
    LOGI("swapchain %ux%u fmt=%u images=%u (FIFO)", g_extent.width, g_extent.height, g_format, g_image_count);
    return 1;
}

int m1_vk_clear_main(int argc, char **argv) {
    (void)argc; (void)argv;
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        LOGI("SDL_Init failed: %s", SDL_GetError());
        return 1;
    }
    SDL_Window *window = SDL_CreateWindow("月之民 M1a Vulkan", 1280, 720,
                                          SDL_WINDOW_VULKAN | SDL_WINDOW_RESIZABLE |
                                              SDL_WINDOW_HIGH_PIXEL_DENSITY);
    if (!window) {
        LOGI("SDL_CreateWindow failed: %s", SDL_GetError());
        return 1;
    }

    uint32_t next = 0;
    const char *const *exts = SDL_Vulkan_GetInstanceExtensions(&next);
    if (!exts || !next) {
        LOGI("SDL_Vulkan_GetInstanceExtensions failed: %s", SDL_GetError());
        return 1;
    }
    VkApplicationInfo app = {.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO,
                             .pApplicationName = "m1-vk-clear",
                             .apiVersion = VK_API_VERSION_1_1};
    VkInstanceCreateInfo ici = {.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO,
                                .pApplicationInfo = &app,
                                .enabledExtensionCount = next,
                                .ppEnabledExtensionNames = exts};
    if (vkCreateInstance(&ici, NULL, &g_instance) != VK_SUCCESS) {
        LOGI("vkCreateInstance failed (exts=%u)", next);
        return 1;
    }
    for (int i = 0; i < 500 && !native_window_ready(window); i++) SDL_Delay(10);
    if (!SDL_Vulkan_CreateSurface(window, g_instance, NULL, &g_surface)) {
        LOGI("SDL_Vulkan_CreateSurface failed: %s", SDL_GetError());
        return 1;
    }

    uint32_t ndev = 0;
    vkEnumeratePhysicalDevices(g_instance, &ndev, NULL);
    VkPhysicalDevice *devs = calloc(ndev ? ndev : 1, sizeof(*devs));
    vkEnumeratePhysicalDevices(g_instance, &ndev, devs);
    g_phys = devs[0];
    for (uint32_t i = 0; i < ndev; i++) {
        VkPhysicalDeviceProperties p;
        vkGetPhysicalDeviceProperties(devs[i], &p);
        if (strstr(p.deviceName, "Adreno")) g_phys = devs[i];
    }
    free(devs);
    VkPhysicalDeviceProperties props;
    vkGetPhysicalDeviceProperties(g_phys, &props);
    VkPhysicalDeviceFeatures feats;
    vkGetPhysicalDeviceFeatures(g_phys, &feats);
    LOGI("device=%s api=%u.%u.%u textureCompressionBC=%d", props.deviceName,
         VK_VERSION_MAJOR(props.apiVersion), VK_VERSION_MINOR(props.apiVersion),
         VK_VERSION_PATCH(props.apiVersion), (int)feats.textureCompressionBC);

    uint32_t nq = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(g_phys, &nq, NULL);
    VkQueueFamilyProperties *qprops = calloc(nq, sizeof(*qprops));
    vkGetPhysicalDeviceQueueFamilyProperties(g_phys, &nq, qprops);
    g_qfam = UINT32_MAX;
    for (uint32_t i = 0; i < nq; i++) {
        VkBool32 present = VK_FALSE;
        vkGetPhysicalDeviceSurfaceSupportKHR(g_phys, i, g_surface, &present);
        if ((qprops[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) && present) { g_qfam = i; break; }
    }
    free(qprops);
    if (g_qfam == UINT32_MAX) { LOGI("no graphics+present queue"); return 1; }

    float prio = 1.0f;
    VkDeviceQueueCreateInfo qci = {.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,
                                   .queueFamilyIndex = g_qfam, .queueCount = 1, .pQueuePriorities = &prio};
    const char *devexts[] = {VK_KHR_SWAPCHAIN_EXTENSION_NAME};
    VkDeviceCreateInfo dci = {.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,
                              .queueCreateInfoCount = 1, .pQueueCreateInfos = &qci,
                              .enabledExtensionCount = 1, .ppEnabledExtensionNames = devexts};
    if (vkCreateDevice(g_phys, &dci, NULL, &g_dev) != VK_SUCCESS) { LOGI("vkCreateDevice failed"); return 1; }
    vkGetDeviceQueue(g_dev, g_qfam, 0, &g_queue);

    VkCommandPoolCreateInfo pci = {.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
                                   .flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT,
                                   .queueFamilyIndex = g_qfam};
    vkCreateCommandPool(g_dev, &pci, NULL, &g_pool);
    VkCommandBufferAllocateInfo cai = {.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
                                       .commandPool = g_pool,
                                       .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY,
                                       .commandBufferCount = 1};
    vkAllocateCommandBuffers(g_dev, &cai, &g_cmd);
    VkSemaphoreCreateInfo sci = {.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
    vkCreateSemaphore(g_dev, &sci, NULL, &g_image_avail);
    vkCreateSemaphore(g_dev, &sci, NULL, &g_render_done);
    VkFenceCreateInfo fci = {.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO,
                             .flags = VK_FENCE_CREATE_SIGNALED_BIT};
    vkCreateFence(g_dev, &fci, NULL, &g_inflight);

    LOGI("clear loop start (FIFO vsync)");
    uint64_t frames = 0, rendered_total = 0;
    uint64_t t0 = SDL_GetTicks();
    bool running = true, minimized = false;
    while (running) {
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            if (ev.type == SDL_EVENT_QUIT || ev.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) running = false;
            if (ev.type == SDL_EVENT_WINDOW_MINIMIZED) minimized = true;
            if (ev.type == SDL_EVENT_WINDOW_RESTORED || ev.type == SDL_EVENT_WINDOW_MAXIMIZED) minimized = false;
            if (ev.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED ||
                ev.type == SDL_EVENT_WINDOW_RESTORED || ev.type == SDL_EVENT_WINDOW_MAXIMIZED ||
                ev.type == SDL_EVENT_WINDOW_SHOWN || ev.type == SDL_EVENT_WINDOW_EXPOSED) {
                g_surface_event = true;
                swapchain_destroy();
            }
        }
        if (minimized) { SDL_Delay(16); continue; }
        if (g_need_surface) {
            if (!native_window_ready(window)) { SDL_Delay(10); continue; }
            if (!SDL_Vulkan_CreateSurface(window, g_instance, NULL, &g_surface)) {
                SDL_Delay(50);
                continue;
            }
            g_surface_event = false;
            g_need_surface = false;
        }
        if (!g_swap && !swapchain_create(window)) { SDL_Delay(50); continue; }

        uint32_t idx = 0;
        VkResult ar = vkAcquireNextImageKHR(g_dev, g_swap, 1000000000ull, g_image_avail, NULL, &idx);
        if (ar == VK_TIMEOUT || ar == VK_NOT_READY) continue;
        if (ar != VK_SUCCESS) {
            LOGI("acquire r=%d on frame %llu; recreating surface+swapchain", ar, (unsigned long long)rendered_total);
            swapchain_destroy();
            if (g_surface) { vkDestroySurfaceKHR(g_instance, g_surface, NULL); g_surface = VK_NULL_HANDLE; }
            g_need_surface = true;
            continue;
        }

        vkWaitForFences(g_dev, 1, &g_inflight, VK_TRUE, UINT64_MAX);
        vkResetFences(g_dev, 1, &g_inflight);

        vkResetCommandBuffer(g_cmd, 0);
        VkCommandBufferBeginInfo bi = {.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
                                       .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT};
        vkBeginCommandBuffer(g_cmd, &bi);
        VkClearValue clear = {.color = {{0.05f, 0.08f, 0.20f, 1.0f}}}; // deep blue
        VkRenderPassBeginInfo rpbi = {.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO,
                                      .renderPass = g_rp,
                                      .framebuffer = g_fbs[idx],
                                      .renderArea = {{0, 0}, g_extent},
                                      .clearValueCount = 1,
                                      .pClearValues = &clear};
        vkCmdBeginRenderPass(g_cmd, &rpbi, VK_SUBPASS_CONTENTS_INLINE);
        vkCmdEndRenderPass(g_cmd);
        vkEndCommandBuffer(g_cmd);

        VkPipelineStageFlags wait = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        VkSubmitInfo si = {.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO,
                           .waitSemaphoreCount = 1, .pWaitSemaphores = &g_image_avail,
                           .pWaitDstStageMask = &wait,
                           .commandBufferCount = 1, .pCommandBuffers = &g_cmd,
                           .signalSemaphoreCount = 1, .pSignalSemaphores = &g_render_done};
        vkQueueSubmit(g_queue, 1, &si, g_inflight);
        VkPresentInfoKHR pi = {.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR,
                               .waitSemaphoreCount = 1, .pWaitSemaphores = &g_render_done,
                               .swapchainCount = 1, .pSwapchains = &g_swap,
                               .pImageIndices = &idx};
        VkResult pr = vkQueuePresentKHR(g_queue, &pi);
        if (pr == VK_ERROR_SURFACE_LOST_KHR) {
            LOGI("present SURFACE_LOST on frame %llu; recreating surface", (unsigned long long)rendered_total);
            swapchain_destroy();
            if (g_surface) { vkDestroySurfaceKHR(g_instance, g_surface, NULL); g_surface = VK_NULL_HANDLE; }
            g_need_surface = true;
            continue;
        }
        if (pr != VK_SUCCESS) {
            LOGI("present r=%d on frame %llu; rebuilding swapchain", pr, (unsigned long long)rendered_total);
            swapchain_destroy();
            continue;
        }
        frames++;
        rendered_total++;
        uint64_t dt = SDL_GetTicks() - t0;
        if (dt >= 1000) {
            LOGI("fps=%llu frames=%llu", (unsigned long long)(frames * 1000 / dt),
                 (unsigned long long)rendered_total);
            frames = 0;
            t0 = SDL_GetTicks();
        }
    }

    vkDeviceWaitIdle(g_dev);
    swapchain_destroy();
    vkDestroyFence(g_dev, g_inflight, NULL);
    vkDestroySemaphore(g_dev, g_image_avail, NULL);
    vkDestroySemaphore(g_dev, g_render_done, NULL);
    vkDestroyCommandPool(g_dev, g_pool, NULL);
    vkDestroyDevice(g_dev, NULL);
    vkDestroySurfaceKHR(g_instance, g_surface, NULL);
    vkDestroyInstance(g_instance, NULL);
    SDL_DestroyWindow(window);
    SDL_Quit();
    LOGI("clean exit after %llu frames", (unsigned long long)rendered_total);
    return 0;
}
