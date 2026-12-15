/*
 * M1 Vulkan renderer stub. NOT compiled in M0 (CMakeLists.txt does not add it); it exists so
 * the integration point and signatures are checked into the tree. See vk_renderer.h.
 */
#include "vk_renderer.h"

#include <stdio.h>

int ps4_vk_renderer_init(GuestContext *ctx, void *native_window) {
    (void)ctx; (void)native_window;
    fprintf(stderr, "[vk] Vulkan renderer is M1 work; M0 uses ps4_null_gpu.c\n");
    return -1;
}

int32_t ps4_vk_process_command_buffers(GuestContext *ctx, uint32_t count,
                                       const uint64_t *dcb_gpu_addrs,
                                       const uint32_t *dcb_sizes_in_bytes,
                                       const uint64_t *ccb_gpu_addrs,
                                       const uint32_t *ccb_sizes_in_bytes) {
    (void)ctx; (void)count; (void)dcb_gpu_addrs; (void)dcb_sizes_in_bytes;
    (void)ccb_gpu_addrs; (void)ccb_sizes_in_bytes;
    return -1;
}

int32_t ps4_vk_process_compute_packets(GuestContext *ctx, const uint32_t *words, uint32_t size_dw,
                                       uint32_t pipe_id, uint32_t queue_slot, uint32_t *read_ptr,
                                       uint32_t ring_size_dw, uint32_t read_base_dw) {
    (void)ctx; (void)words; (void)size_dw; (void)pipe_id; (void)queue_slot;
    (void)read_ptr; (void)ring_size_dw; (void)read_base_dw;
    return -1;
}

int ps4_vk_read_display_cpu(GuestContext *ctx, uint64_t addr, uint32_t width, uint32_t height,
                            uint32_t pitch, uint32_t tiling_mode, uint32_t pixel_format,
                            uint8_t *out_bgra) {
    (void)ctx; (void)addr; (void)width; (void)height; (void)pitch;
    (void)tiling_mode; (void)pixel_format; (void)out_bgra;
    return 0;
}

void ps4_vk_renderer_destroy(void) {}
