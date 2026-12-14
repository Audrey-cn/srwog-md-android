/*
 * M1 Vulkan renderer integration point.
 *
 * This file is intentionally NOT part of the M0 build. The M0 build uses ps4_null_gpu.c, which
 * implements the same host-side seam. M1 replaces it with:
 *
 *   - a Vulkan device/swapchain (SDL_Vulkan_CreateSurface, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT)
 *   - a PM4 decoder for the GCN command streams (shadPS4's src/video_core/command_processor.cpp
 *     and renderer_vulkan are the reference; the GCN shader compiler is already vendored under
 *     pkg/thirdparty and 3rdparty/gcn-recompiler)
 *   - ps4_gnm_metal_* above a VkCommandBuffer instead of Metal
 *   - ps4_metal_screen_* as the swapchain presenter (or delete it and call the VideoOut path
 *     directly)
 *
 * The guest-visible behaviour must match ps4_null_gpu.c: a flip completes and releases its
 * label, vblank pacing stays in ps4_videoout.c, and the CPU fallback path
 * (ps4_gnm_read_display_cpu) may keep returning 0 until a detile shader exists.
 */
#ifndef PS4RECOMP_VK_RENDERER_H
#define PS4RECOMP_VK_RENDERER_H

#include "recomp_runtime.h"
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Returns 0 when the Vulkan device and swapchain are ready. */
int ps4_vk_renderer_init(GuestContext *ctx, void *native_window);

/* Same contract as ps4_gnm_metal_process_command_buffers. */
int32_t ps4_vk_process_command_buffers(GuestContext *ctx, uint32_t count,
                                       const uint64_t *dcb_gpu_addrs,
                                       const uint32_t *dcb_sizes_in_bytes,
                                       const uint64_t *ccb_gpu_addrs,
                                       const uint32_t *ccb_sizes_in_bytes);

/* Same contract as ps4_gnm_metal_process_compute_packets. */
int32_t ps4_vk_process_compute_packets(GuestContext *ctx, const uint32_t *words, uint32_t size_dw,
                                       uint32_t pipe_id, uint32_t queue_slot, uint32_t *read_ptr,
                                       uint32_t ring_size_dw, uint32_t read_base_dw);

/* Detile a display buffer into out_bgra; returns 1 on success. */
int ps4_vk_read_display_cpu(GuestContext *ctx, uint64_t addr, uint32_t width, uint32_t height,
                            uint32_t pitch, uint32_t tiling_mode, uint32_t pixel_format,
                            uint8_t *out_bgra);

void ps4_vk_renderer_destroy(void);

#ifdef __cplusplus
}
#endif

#endif /* PS4RECOMP_VK_RENDERER_H */
