// SPDX-FileCopyrightText: Copyright 2024-2026 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Android work copy of upstream video_core/renderer_vulkan/vk_swapchain.cpp (upstream tree
// stays read-only — AGENTS.md §1: copy to a work copy and note it here).
//
// Source: upstream/SRWOGMDRecomp/gpu/shadps4/video_core/renderer_vulkan/vk_swapchain.cpp
// @bccd6d5-era (SRWOGMDRecomp v1.2.4 tree).
// Deltas vs upstream (M1d lifecycle, platform layer only — no game logic):
//   * Android HOME/background destroys the SurfaceView BufferQueue and the VkSurfaceKHR goes
//     permanently eErrorSurfaceLostKHR (was vk_swapchain.cpp:230 ASSERT crash:
//     "SetSurfaceProperties: Assertion Failed! ErrorSurfaceLostKHR"). The surface is now
//     rebuilt from the window's current ANativeWindow inside Create(), and every surface-lost
//     query/acquire/present path is non-fatal: Presenter's existing error paths
//     (vk_presenter.cpp:720 "Skipping frame!" / :941 Recreate) retry next frame instead of
//     aborting. "needs_recreation" doubles as the failure flag because the upstream header
//     (private method signatures, class layout) is not shadowed.
//   * SetSurfaceProperties()/FindPresentFormat(): capability/format queries on a lost surface
//     log + flag instead of ASSERT_MSG.
//   * AcquireNextImage()/Present(): null-swapchain guards (Create() can now bail early) and
//     eErrorSurfaceLostKHR joins eErrorOutOfDateKHR/eSuboptimalKHR as a recreate trigger.
//   * createSwapchainKHR failure is non-fatal (retry next frame) instead of ASSERT_MSG.
//   * DropSurface() is the ONLY teardown path (destructor, AcquireNextImage/Present
//     stale-surface branches, Create() rebuild, WILL_ENTER_BACKGROUND hook) and always
//     runs waitIdle -> Destroy() (destroySwapchainKHR + swapchain={}) ->
//     destroySurfaceKHR + surface={} (VUID-vkDestroySurfaceKHR-surface-01266). The
//     earlier inline destroySurfaceKHR-under-live-swapchain in the stale branches left
//     dangling surface state inside libvulkan and crashed later in destroySwapchainKHR
//     (Scudo corrupted-chunk abort, tombstone 20261214-m1d build14).
// Everything else is upstream behaviour verbatim.

#include <algorithm>
#include <cstdio>
#include <limits>
#include <SDL3/SDL.h>
#include "common/assert.h"
#include "common/logging/log.h"
#include "core/emulator_settings.h"
#include "ps4rt_settings.h"
#include "imgui/renderer/imgui_core.h"
#include "sdl_window.h"
#include "video_core/renderer_vulkan/vk_instance.h"
#include "video_core/renderer_vulkan/vk_swapchain.h"

// M1d: window_android.cpp surface-freshness gate (M1a policy, see its file header).
extern "C" int ps4_android_surface_fresh(void);

namespace Vulkan {

static constexpr vk::SurfaceFormatKHR SURFACE_FORMAT_HDR = {
    .format = vk::Format::eA2B10G10R10UnormPack32,
    .colorSpace = vk::ColorSpaceKHR::eHdr10St2084EXT,
};

Swapchain::Swapchain(const Instance& instance_, const Frontend::WindowSDL& window_)
    : instance{instance_}, window{window_}, surface{CreateSurface(instance.GetInstance(), window)} {
    FindPresentFormat();
    FindPresentMode();

    Create(window.GetWidth(), window.GetHeight());
    ImGui::Core::Initialize(instance, window, image_count, surface_format.format);
}

Swapchain::~Swapchain() {
    // M1d VUID-vkDestroySurfaceKHR-surface-01266: every teardown path goes through
    // DropSurface() so the swapchain is always destroyed BEFORE its surface. The old
    // Destroy()+destroySurfaceKHR() sequence here and the inline destroySurfaceKHR in
    // AcquireNextImage/Present destroyed the surface under a live swapchain; libvulkan
    // kept dangling surface state and later destroySwapchainKHR() corrupted the Scudo
    // heap (corrupted-chunk abort in DropSurface, tombstone 20261214-m1d build14).
    DropSurface();
}

void Swapchain::DropSurface() {
    // M1d: run at background while the ANativeWindow is still alive (onPause precedes
    // surfaceDestroyed). A VkSurfaceKHR that outlives its window corrupts the driver's
    // heap on a later destroy (Scudo corrupted-chunk abort, tombstone 20261214-m1d),
    // and every query against it is a FORTIFY destroyed-mutex abort. Create() rebuilds
    // the surface + swapchain from the fresh window after resume.
    //
    // Strict teardown order (VUID-vkDestroySurfaceKHR-surface-01266), no other destroy
    // path may interleave: waitIdle -> Destroy() (destroySwapchainKHR + swapchain={})
    // -> destroySurfaceKHR + surface={}.
    if (const auto result = instance.GetDevice().waitIdle(); result != vk::Result::eSuccess) {
        LOG_WARNING(Render_Vulkan, "DropSurface: waitIdle failed: {}", vk::to_string(result));
    }
    Destroy();
    if (surface) {
        LOG_INFO(Render_Vulkan, "M1d DropSurface: dropping VkSurfaceKHR before window death");
        instance.GetInstance().destroySurfaceKHR(surface);
        surface = vk::SurfaceKHR{};
    }
    needs_recreation = true;
}

void Swapchain::Create(u32 width_, u32 height_) {
    width = width_;
    height = height_;
    needs_recreation = false;

    Destroy();

    SetSurfaceProperties();
    if (needs_recreation) {
        // Android M1d: the surface is lost (HOME/background destroyed the SurfaceView
        // BufferQueue). Rebuild it from the window's current ANativeWindow and retry once;
        // if the new window is not ready yet, keep needs_recreation and let the caller's
        // next-frame retry heal it (vk_presenter.cpp:720/:941).
        //
        // M1a gate (m1_vk_clear.c:54-59 evidence): the SDL ANativeWindow property is
        // STALE between surfaceDestroyed and the next onNativeSurfaceCreated - touching
        // it (vkCreateAndroidSurfaceKHR) crashes inside libgui (FORTIFY destroyed-mutex).
        // Only rebuild after a window event that follows the fresh surface.
        if (!ps4_android_surface_fresh()) {
            LOG_WARNING(Render_Vulkan,
                        "Surface rebuild waiting for a fresh-surface window event (M1a gate)");
            return;
        }
        LOG_INFO(Render_Vulkan, "Surface lost - rebuilding from the SDL window (M1d)");
        // Destroy() already ran above (swapchain={}), so destroying the surface here is
        // VUID-order-safe. DropSurface() is deliberately NOT used in this rebuild path:
        // it would re-set needs_recreation and abort the rebuild below.
        if (surface) {
            instance.GetInstance().destroySurfaceKHR(surface);
            surface = vk::SurfaceKHR{};
        }
        // CreateSurface UNREACHABLE()s when the SDL window has no ANativeWindow yet
        // (vk_platform_android.cpp:365) - the new window appears asynchronously after
        // onResume, so poll readiness here and retry next frame instead.
        void* native_window = SDL_GetPointerProperty(
            SDL_GetWindowProperties(window.GetSDLWindow()),
            SDL_PROP_WINDOW_ANDROID_WINDOW_POINTER, nullptr);
        if (!native_window) {
            LOG_ERROR(Render_Vulkan, "Surface rebuild pending: no ANativeWindow yet");
            return;
        }
        surface = CreateSurface(instance.GetInstance(), window);
        if (!surface) {
            LOG_ERROR(Render_Vulkan, "Surface rebuild pending: CreateSurface failed");
            return;
        }
        FindPresentFormat();
        FindPresentMode();
        SetSurfaceProperties();
        if (needs_recreation) {
            LOG_ERROR(Render_Vulkan, "Surface rebuild failed to query capabilities; retry later");
            return;
        }
    }

    const std::array queue_family_indices = {
        instance.GetGraphicsQueueFamilyIndex(),
        instance.GetPresentQueueFamilyIndex(),
    };

    const bool exclusive = queue_family_indices[0] == queue_family_indices[1];
    const u32 queue_family_indices_count = exclusive ? 1u : 2u;
    const vk::SharingMode sharing_mode =
        exclusive ? vk::SharingMode::eExclusive : vk::SharingMode::eConcurrent;
    const auto format = needs_hdr ? SURFACE_FORMAT_HDR : surface_format;
    const vk::SwapchainCreateInfoKHR swapchain_info = {
        .surface = surface,
        .minImageCount = image_count,
        .imageFormat = format.format,
        .imageColorSpace = format.colorSpace,
        .imageExtent = extent,
        .imageArrayLayers = 1,
        .imageUsage = vk::ImageUsageFlagBits::eColorAttachment |
                      vk::ImageUsageFlagBits::eTransferSrc | vk::ImageUsageFlagBits::eTransferDst,
        .imageSharingMode = sharing_mode,
        .queueFamilyIndexCount = queue_family_indices_count,
        .pQueueFamilyIndices = queue_family_indices.data(),
        .preTransform = transform,
        .compositeAlpha = composite_alpha,
        .presentMode = present_mode,
        .clipped = true,
        .oldSwapchain = nullptr,
    };

    auto [swapchain_result, chain] = instance.GetDevice().createSwapchainKHR(swapchain_info);
    if (swapchain_result != vk::Result::eSuccess) {
        // Non-fatal on Android (surface can die between the capabilities query and creation
        // while the activity is being paused): retry on the next frame instead of aborting.
        LOG_ERROR(Render_Vulkan, "Failed to create swapchain: {} (will retry)",
                  vk::to_string(swapchain_result));
        needs_recreation = true;
        return;
    }
    swapchain = chain;

    SetupImages();
    RefreshSemaphores();
}

void Swapchain::Recreate(u32 width_, u32 height_) {
    LOG_DEBUG(Render_Vulkan, "Recreate the swapchain: width={} height={} HDR={}", width_, height_,
              needs_hdr);
    Create(width_, height_);
}

void Swapchain::SetHDR(bool hdr) {
    if (needs_hdr == hdr) {
        return;
    }

    auto result = instance.GetDevice().waitIdle();
    if (result != vk::Result::eSuccess) {
        LOG_WARNING(ImGui, "Failed to wait for Vulkan device idle on mode change: {}",
                    vk::to_string(result));
    }

    needs_hdr = hdr;
    Recreate(width, height);
    ImGui::Core::OnSurfaceFormatChange(needs_hdr ? SURFACE_FORMAT_HDR.format
                                                 : surface_format.format);
}

bool Swapchain::AcquireNextImage() {
    if (!swapchain) {
        // M1d: Create() bailed (surface lost / rebuild pending) - let the caller retry.
        needs_recreation = true;
        return false;
    }
    if (!ps4_android_surface_fresh()) {
        // M1d: the ANativeWindow behind the surface is stale/dying (HOME background);
        // a driver call here can abort inside libgui. Tear down through DropSurface()
        // ONLY - it destroys the swapchain BEFORE the surface (VUID-vkDestroySurfaceKHR-
        // surface-01266). The previous inline destroySurfaceKHR() under a live swapchain
        // left libvulkan dangling surface state that later corrupted the Scudo heap in
        // destroySwapchainKHR (tombstone 20261214-m1d build14). Caller retries after the
        // fresh-surface window event.
        DropSurface();
        return false;
    }
    vk::Device device = instance.GetDevice();
    vk::Result result =
        device.acquireNextImageKHR(swapchain, std::numeric_limits<u64>::max(),
                                   image_acquired[frame_index], VK_NULL_HANDLE, &image_index);

    switch (result) {
    case vk::Result::eSuccess:
        break;
    case vk::Result::eSuboptimalKHR:
    case vk::Result::eErrorSurfaceLostKHR:
    case vk::Result::eErrorOutOfDateKHR:
    case vk::Result::eErrorUnknown:
        needs_recreation = true;
        break;
    default:
        LOG_CRITICAL(Render_Vulkan, "Swapchain acquire returned unknown result {}",
                     vk::to_string(result));
        UNREACHABLE();
        break;
    }

    return !needs_recreation;
}

extern "C" void ps4_vk_note_present_success();

bool Swapchain::Present() {
    if (!swapchain) {
        // M1d: Create() bailed (surface lost / rebuild pending).
        needs_recreation = true;
        return false;
    }
    if (!ps4_android_surface_fresh()) {
        // M1d: stale/dying ANativeWindow (see AcquireNextImage) - vkQueuePresentKHR
        // would queueBuffer into a destroyed Surface (FORTIFY destroyed-mutex abort).
        // Teardown via DropSurface() only: swapchain BEFORE surface
        // (VUID-vkDestroySurfaceKHR-surface-01266), never the old inline
        // destroySurfaceKHR under a live swapchain.
        DropSurface();
        return false;
    }
    const vk::PresentInfoKHR present_info = {
        .waitSemaphoreCount = 1,
        .pWaitSemaphores = &present_ready[image_index],
        .swapchainCount = 1,
        .pSwapchains = &swapchain,
        .pImageIndices = &image_index,
    };

    auto result = instance.GetPresentQueue().presentKHR(present_info);
    if (result == vk::Result::eErrorOutOfDateKHR || result == vk::Result::eSuboptimalKHR ||
        result == vk::Result::eErrorSurfaceLostKHR) {
        // M1d: eErrorSurfaceLostKHR = the Android surface died (background); recreate
        // rebuilds the surface + swapchain instead of asserting.
        needs_recreation = true;
    } else {
        ASSERT_MSG(result == vk::Result::eSuccess, "Swapchain presentation failed: {}",
                   vk::to_string(result));
        ps4_vk_note_present_success();
    }

    frame_index = (frame_index + 1) % image_count;

    return !needs_recreation;
}

void Swapchain::FindPresentFormat() {
    if (!surface) {
        needs_recreation = true;
        return;
    }
    const auto [formats_result, formats] =
        instance.GetPhysicalDevice().getSurfaceFormatsKHR(surface);
    if (formats_result != vk::Result::eSuccess) {
        // M1d: surface lost mid-query (Android background) - flag instead of asserting.
        LOG_ERROR(Render_Vulkan, "Failed to query surface formats: {} (surface lost)",
                  vk::to_string(formats_result));
        needs_recreation = true;
        return;
    }

    // Check if the device supports HDR formats. Here we care of Rec.2020 PQ only as it is expected
    // game output. Other variants as e.g. linear Rec.2020 will require additional color space
    // rotation
    supports_hdr =
        std::find_if(formats.begin(), formats.end(), [](const vk::SurfaceFormatKHR& format) {
            return format == SURFACE_FORMAT_HDR;
        }) != formats.end();
    // Also make sure that user allowed us to use HDR
    supports_hdr &= EmulatorSettings.IsHdrAllowed();

    // If there is a single undefined surface format, the device doesn't care, so we'll just use
    // RGBA sRGB.
    if (formats[0].format == vk::Format::eUndefined) {
        surface_format.format = vk::Format::eR8G8B8A8Unorm;
        surface_format.colorSpace = vk::ColorSpaceKHR::eSrgbNonlinear;
        return;
    }

    // Try to find a suitable format.
    for (const vk::SurfaceFormatKHR& sformat : formats) {
        vk::Format format = sformat.format;
        if (format != vk::Format::eR8G8B8A8Unorm && format != vk::Format::eB8G8R8A8Unorm) {
            continue;
        }

        surface_format.format = format;
        surface_format.colorSpace = sformat.colorSpace;
        return;
    }

    UNREACHABLE_MSG("Unable to find required swapchain format!");
}

void Swapchain::FindPresentMode() {
    const auto [modes_result, modes] =
        instance.GetPhysicalDevice().getSurfacePresentModesKHR(surface);
    if (modes_result != vk::Result::eSuccess) {
        LOG_ERROR(Render, "Failed to query available present modes, falling back to Fifo as "
                          "guaranteed supported option.");
        present_mode = vk::PresentModeKHR::eFifo;
        return;
    }

    // ps4rt: VSync on is Fifo (no tearing, waits for the display); off is Mailbox when the
    // driver has it, else Immediate (tearing allowed), else Fifo.
    vsync = Ps4RtSettings::Get().vsync;
    const auto has = [&](vk::PresentModeKHR mode) { return std::ranges::find(modes, mode) != modes.cend(); };
    present_mode = vsync ? vk::PresentModeKHR::eFifo
                   : has(vk::PresentModeKHR::eMailbox) ? vk::PresentModeKHR::eMailbox
                   : has(vk::PresentModeKHR::eImmediate) ? vk::PresentModeKHR::eImmediate
                                                         : vk::PresentModeKHR::eFifo;
    std::printf("Swapchain: VSync %s (%s)\n", vsync ? "on" : "off", vk::to_string(present_mode).c_str());
}

void Swapchain::UpdateVsync() {
    if (Ps4RtSettings::Get().vsync == vsync) {
        return;
    }
    if (const auto result = instance.GetDevice().waitIdle(); result != vk::Result::eSuccess) {
        LOG_WARNING(Render_Vulkan, "Failed to wait for the device before a VSync change: {}",
                    vk::to_string(result));
    }
    FindPresentMode();
    Recreate(width, height);
}

void Swapchain::SetSurfaceProperties() {
    if (!surface) {
        // M1d: Create() bailed before a surface existed (rebuild pending).
        needs_recreation = true;
        return;
    }
    const auto [capabilities_result, capabilities] =
        instance.GetPhysicalDevice().getSurfaceCapabilitiesKHR(surface);
    if (capabilities_result != vk::Result::eSuccess) {
        // M1d: the vk_swapchain.cpp:230 ASSERT crash ("ErrorSurfaceLostKHR") becomes a
        // rebuild trigger: Create() rebuilds the surface and retries once.
        LOG_ERROR(Render_Vulkan, "Failed to query surface capabilities: {} (surface lost)",
                  vk::to_string(capabilities_result));
        needs_recreation = true;
        return;
    }

    extent = capabilities.currentExtent;
    if (capabilities.currentExtent.width == std::numeric_limits<u32>::max()) {
        extent.width = std::max(capabilities.minImageExtent.width,
                                std::min(capabilities.maxImageExtent.width, width));
        extent.height = std::max(capabilities.minImageExtent.height,
                                 std::min(capabilities.maxImageExtent.height, height));
    }

    // Select number of images in swap chain, we prefer one buffer in the background to work on
    image_count = capabilities.minImageCount + 1;
    if (capabilities.maxImageCount > 0) {
        image_count = std::min(image_count, capabilities.maxImageCount);
    }

    // Prefer identity transform if possible
    transform = vk::SurfaceTransformFlagBitsKHR::eIdentity;
    if (!(capabilities.supportedTransforms & transform)) {
        transform = capabilities.currentTransform;
    }

    // Opaque is not supported everywhere.
    composite_alpha = vk::CompositeAlphaFlagBitsKHR::eOpaque;
    if (!(capabilities.supportedCompositeAlpha & vk::CompositeAlphaFlagBitsKHR::eOpaque)) {
        composite_alpha = vk::CompositeAlphaFlagBitsKHR::eInherit;
    }
}

void Swapchain::Destroy() {
    vk::Device device = instance.GetDevice();
    const auto wait_result = device.waitIdle();
    if (wait_result != vk::Result::eSuccess) {
        LOG_WARNING(Render_Vulkan, "Failed to wait for device to become idle: {}",
                    vk::to_string(wait_result));
    }

    for (auto& image_view : images_view) {
        device.destroyImageView(image_view);
    }
    images_view.clear();

    if (swapchain) {
        device.destroySwapchainKHR(swapchain);
        // M1d: null the handle immediately - a stale non-null swapchain after destroy is
        // what let AcquireNextImage/Present run against a dead chain (and made the
        // destroy-order VUID trivial to violate).
        swapchain = vk::SwapchainKHR{};
    }
    // Swapchain image handles are owned by the chain: drop them with it so Image()/
    // ImageView() can never hand out a dead handle between Destroy() and SetupImages().
    images.clear();

    for (const auto& sem : image_acquired) {
        device.destroySemaphore(sem);
    }
    for (const auto& sem : present_ready) {
        device.destroySemaphore(sem);
    }

    image_acquired.clear();
    present_ready.clear();
}

void Swapchain::RefreshSemaphores() {
    const vk::Device device = instance.GetDevice();
    image_acquired.resize(image_count);
    present_ready.resize(image_count);

    for (vk::Semaphore& semaphore : image_acquired) {
        auto [semaphore_result, sem] = device.createSemaphore({});
        ASSERT_MSG(semaphore_result == vk::Result::eSuccess,
                   "Failed to create image acquired semaphore: {}",
                   vk::to_string(semaphore_result));
        semaphore = sem;
    }
    for (vk::Semaphore& semaphore : present_ready) {
        auto [semaphore_result, sem] = device.createSemaphore({});
        ASSERT_MSG(semaphore_result == vk::Result::eSuccess,
                   "Failed to create present ready semaphore: {}", vk::to_string(semaphore_result));
        semaphore = sem;
    }

    for (u32 i = 0; i < image_count; ++i) {
        SetObjectName(device, image_acquired[i], "Swapchain Semaphore: image_acquired {}", i);
        SetObjectName(device, present_ready[i], "Swapchain Semaphore: present_ready {}", i);
    }
}

void Swapchain::SetupImages() {
    vk::Device device = instance.GetDevice();
    auto [images_result, imgs] = device.getSwapchainImagesKHR(swapchain);
    ASSERT_MSG(images_result == vk::Result::eSuccess, "Failed to create swapchain images: {}",
               vk::to_string(images_result));
    images = std::move(imgs);
    image_count = static_cast<u32>(images.size());
    images_view.resize(image_count);
    for (u32 i = 0; i < image_count; ++i) {
        if (images_view[i]) {
            device.destroyImageView(images_view[i]);
        }
        auto [im_view_result, im_view] = device.createImageView(vk::ImageViewCreateInfo{
            .image = images[i],
            .viewType = vk::ImageViewType::e2D,
            .format = needs_hdr ? SURFACE_FORMAT_HDR.format : surface_format.format,
            .subresourceRange =
                {
                    .aspectMask = vk::ImageAspectFlagBits::eColor,
                    .levelCount = 1,
                    .layerCount = 1,
                },
        });
        ASSERT_MSG(im_view_result == vk::Result::eSuccess, "Failed to create image view: {}",
                   vk::to_string(im_view_result));
        images_view[i] = im_view;
    }

    for (u32 i = 0; i < image_count; ++i) {
        SetObjectName(device, images[i], "Swapchain Image {}", i);
        SetObjectName(device, images_view[i], "Swapchain ImageView {}", i);
    }
}

} // namespace Vulkan
