/*
 * M0 null GPU / VideoOut backend for Android.
 *
 * The real renderer (shadPS4-derived Vulkan/PM4) is M1 work; this file is the seam it will
 * replace. It implements exactly the symbols the portable runtime calls:
 *
 *   ps4_metal_screen_*      the presenter used by libSceVideoOut
 *   ps4_gnm_metal_*         the command processor used by libSceGnmDriver
 *   ps4_gnm_read_display_cpu
 *
 * Behaviour in M0:
 *   - command buffers and compute packets are accepted and counted; no PM4 state is decoded
 *     and no draw is issued;
 *   - a flip completes at once, so sceVideoOutSubmitFlip's completion and the flip label are
 *     released (ps4_videoout.c does that when ps4_gnm_metal_present returns 0);
 *   - presentation is a no-op (the window stays black); vblank pacing stays in
 *     ps4_videoout.c's own 60 Hz thread, so guest timing works;
 *   - ps4_gnm_read_display_cpu reports that it cannot detile, so VideoOut hands the raw guest
 *     buffer to the (null) presenter instead.
 *
 * M1: android/native/vk_* will implement ps4_gnm_metal_* on Vulkan (PM4 decode -> VkCommandBuffer)
 * and ps4_metal_screen_* as the Vulkan swapchain presenter. Keep these signatures.
 */
#include "ps4_metal_screen.h"
#include "ps4_gnm_metal.h"
#include "ps4_gnmdriver.h"

#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>

static atomic_uint g_cmd_submits;
static atomic_uint g_compute_packets;
static atomic_uint g_present_calls;
static atomic_uint g_flips;

int ps4_metal_screen_init(int width, int height, const char *title) {
    fprintf(stderr, "[gnm-null] screen init %dx%d (%s): M0 present is a no-op\n",
            width, height, title ? title : "PS4Recomp");
    return 0;
}

int ps4_metal_screen_present_frame(const void *pixels, size_t pitch, int width, int height) {
    (void)pixels; (void)pitch; (void)width; (void)height;
    const unsigned n = atomic_fetch_add(&g_present_calls, 1) + 1;
    if (n == 1 || (n % 600) == 0) {
        fprintf(stderr, "[gnm-null] presented %u frames (no draw)\n", n);
    }
    return 0;
}

void ps4_metal_screen_set_gamma(float gamma) { (void)gamma; }
void ps4_metal_screen_set_guest_flip_rate(int flip_rate) { (void)flip_rate; }
void ps4_metal_screen_set_guest_flip_mode(int flip_mode) { (void)flip_mode; }
void ps4_metal_screen_set_hold_depth(int display_buffers) { (void)display_buffers; }
void ps4_metal_screen_destroy(void) {}

int ps4_gnm_metal_init(GuestContext *ctx) { (void)ctx; return 0; }


/* ------------------------------------------------------------------ */
/* Lightweight PM4 Type-3 scanner (M0 only)                            */
/*                                                                    */
/* The real Metal/Vulkan command processor is M1 work. The guest still */
/* blocks on EOP/RELEASE_MEM/EOS labels during boot, so M0 must at     */
/* least perform the memory writes those packets describe. Packet      */
/* layouts follow ps4_gnm_metal.mm (HandleEventWriteEop/ReleaseMem/    */
/* Eos/WriteData/DecodeIndirectBuffer) and shadPS4 pm4_cmds.h.         */
/* ------------------------------------------------------------------ */
enum {
    PM4_WRITE_DATA = 0x37,
    PM4_INDIRECT_BUFFER = 0x3F,
    PM4_EVENT_WRITE_EOP = 0x47,
    PM4_EVENT_WRITE_EOS = 0x48,
    PM4_RELEASE_MEM = 0x49,
};

static atomic_bool g_logged_first_eop;
static atomic_bool g_logged_first_release;
static atomic_bool g_logged_first_eos;
static atomic_bool g_logged_bad_label;

static uint32_t *null_guest_u32(GuestContext *ctx, uint64_t addr, uint64_t dwords) {
    if (!ctx || !ctx->mem_base || addr == 0 || dwords == 0) return NULL;
    if (addr >= ctx->mem_size || dwords > (ctx->mem_size - addr) / 4) {
        if (!atomic_exchange(&g_logged_bad_label, true))
            fprintf(stderr, "[gnm-null] label address 0x%llx out of guest range; ignoring\n",
                    (unsigned long long)addr);
        return NULL;
    }
    return (uint32_t *)(ctx->mem_base + addr);
}

static bool null_write_label(GuestContext *ctx, uint64_t addr, uint32_t data_sel,
                             uint32_t lo, uint32_t hi) {
    if (data_sel == 1) {
        uint32_t *dst = null_guest_u32(ctx, addr & ~3ULL, 1);
        if (!dst) return false;
        __atomic_store_n(dst, lo, __ATOMIC_RELEASE);
        return true;
    }
    if (data_sel == 2 || data_sel == 3 || data_sel == 4) {
        uint32_t *dst = null_guest_u32(ctx, addr & ~7ULL, 2);
        if (!dst) return false;
        uint64_t value = (data_sel == 2) ? ((uint64_t)lo | ((uint64_t)hi << 32)) : 0;
        __atomic_store_n((uint64_t *)dst, value, __ATOMIC_RELEASE);
        return true;
    }
    return false;
}

static void null_scan_pm4(GuestContext *ctx, const uint32_t *words, uint32_t dw, int depth);

static void null_scan_indirect(GuestContext *ctx, const uint32_t *p, uint32_t payload_dw, int depth) {
    if (payload_dw < 3 || depth >= 4) return;
    uint64_t addr = ((uint64_t)p[0] & ~3ULL) | ((uint64_t)(p[1] & 0xFFFFu) << 32);
    uint32_t ib_dw = p[2] & 0xFFFFFu;
    if (!ib_dw) return;
    uint32_t *ib = null_guest_u32(ctx, addr, ib_dw);
    if (ib) null_scan_pm4(ctx, ib, ib_dw, depth + 1);
}

static void null_scan_pm4(GuestContext *ctx, const uint32_t *words, uint32_t dw, int depth) {
    uint32_t pc = 0;
    while (pc < dw) {
        uint32_t header = words[pc];
        if (header == 0 || (header >> 30) != 3) {
            pc++;
            continue;
        }
        uint32_t opcode = (header >> 8) & 0xFF;
        uint32_t payload_dw = ((header >> 16) & 0x3FFF) + 1;
        if (pc + 1 + payload_dw > dw) break;
        const uint32_t *p = &words[pc + 1];
        switch (opcode) {
        case PM4_EVENT_WRITE_EOP:
            if (payload_dw >= 4) {
                uint64_t addr = (uint64_t)p[1] | ((uint64_t)(p[2] & 0xFFFFu) << 32);
                uint32_t int_sel = (p[2] >> 24) & 3u;
                uint32_t data_sel = (p[2] >> 29) & 7u;
                uint32_t hi = payload_dw >= 5 ? p[4] : 0;
                bool wrote = null_write_label(ctx, addr, data_sel, p[3], hi);
                if (!atomic_exchange(&g_logged_first_eop, true)) {
                    fprintf(stderr, "[gnm-null] first EVENT_WRITE_EOP: addr=0x%llx data_sel=%u int_sel=%u data=0x%08x%08x wrote=%d\n",
                            (unsigned long long)addr, data_sel, int_sel, hi, p[3], wrote ? 1 : 0);
                }
                if (int_sel) ps4_gnm_signal_interrupt(PS4_GNM_EVENT_GFX_EOP);
            }
            break;
        case PM4_RELEASE_MEM:
            if (payload_dw >= 5) {
                uint32_t int_sel = (p[1] >> 24) & 7u;
                uint32_t data_sel = (p[1] >> 29) & 7u;
                uint64_t addr = (uint64_t)p[2] | ((uint64_t)p[3] << 32);
                uint32_t hi = payload_dw >= 6 ? p[5] : 0;
                bool wrote = null_write_label(ctx, addr, data_sel, p[4], hi);
                if (!atomic_exchange(&g_logged_first_release, true)) {
                    fprintf(stderr, "[gnm-null] first RELEASE_MEM: addr=0x%llx data_sel=%u int_sel=%u wrote=%d\n",
                            (unsigned long long)addr, data_sel, int_sel, wrote ? 1 : 0);
                }
                if (int_sel) ps4_gnm_signal_interrupt(PS4_GNM_EVENT_GFX_EOP);
            }
            break;
        case PM4_EVENT_WRITE_EOS:
            if (payload_dw >= 4 && ((p[2] >> 29) & 7u) == 2) {
                uint64_t addr = (uint64_t)p[1] | ((uint64_t)(p[2] & 0xFFFFu) << 32);
                uint32_t sel = payload_dw >= 5 ? 2u : 1u;
                uint32_t hi = payload_dw >= 5 ? p[4] : 0;
                bool wrote = null_write_label(ctx, addr, sel, p[3], hi);
                if (!atomic_exchange(&g_logged_first_eos, true)) {
                    fprintf(stderr, "[gnm-null] first EVENT_WRITE_EOS: addr=0x%llx wrote=%d\n",
                            (unsigned long long)addr, wrote ? 1 : 0);
                }
            }
            break;
        case PM4_WRITE_DATA:
            if (payload_dw >= 4) {
                uint32_t dst_sel = (p[0] >> 8) & 0xF;
                if (dst_sel == 1 || dst_sel == 2 || dst_sel == 5) {
                    uint64_t addr = (uint64_t)p[1] | ((uint64_t)p[2] << 32);
                    uint32_t ndw = payload_dw - 3;
                    bool one = ((p[0] >> 16) & 1u) != 0;
                    uint32_t *dst = null_guest_u32(ctx, addr & ~3ULL, one ? 1 : ndw);
                    if (dst) {
                        for (uint32_t i = 0; i < (one ? 1u : ndw); i++)
                            __atomic_store_n(dst + (one ? 0 : i), p[3 + (one ? i : i)], __ATOMIC_RELEASE);
                    }
                }
            }
            break;
        case PM4_INDIRECT_BUFFER:
            null_scan_indirect(ctx, p, payload_dw, depth);
            break;
        default:
            break;
        }
        pc += 1 + payload_dw;
    }
}

static const uint32_t *null_cmd_words(GuestContext *ctx, uint64_t addr, uint32_t bytes) {
    if (!ctx || !ctx->mem_base || addr == 0 || bytes < 4) return NULL;
    uint64_t dw = bytes / 4;
    return null_guest_u32(ctx, addr, dw);
}

int32_t ps4_gnm_metal_process_command_buffers(GuestContext *ctx, uint32_t count,
                                              const uint64_t *dcb_gpu_addrs,
                                              const uint32_t *dcb_sizes_in_bytes,
                                              const uint64_t *ccb_gpu_addrs,
                                              const uint32_t *ccb_sizes_in_bytes) {
    for (uint32_t i = 0; i < count; i++) {
        const uint32_t *dcb = null_cmd_words(ctx, dcb_gpu_addrs ? dcb_gpu_addrs[i] : 0,
                                             dcb_sizes_in_bytes ? dcb_sizes_in_bytes[i] : 0);
        if (dcb) null_scan_pm4(ctx, dcb, (dcb_sizes_in_bytes[i] / 4), 0);
        const uint32_t *ccb = null_cmd_words(ctx, ccb_gpu_addrs ? ccb_gpu_addrs[i] : 0,
                                             ccb_sizes_in_bytes ? ccb_sizes_in_bytes[i] : 0);
        if (ccb) null_scan_pm4(ctx, ccb, (ccb_sizes_in_bytes[i] / 4), 0);
    }
    const unsigned n = atomic_fetch_add(&g_cmd_submits, 1) + 1;
    if (n == 1 || (n % 600) == 0) {
        fprintf(stderr, "[gnm-null] accepted %u submissions (%u DCB, %u CCB) without drawing\n",
                n, count, count);
    }
    return 0;
}

int32_t ps4_gnm_metal_process_compute_packets(GuestContext *ctx, const uint32_t *words,
                                               uint32_t size_dw, uint32_t pipe_id,
                                               uint32_t queue_slot, uint32_t *read_ptr,
                                               uint32_t ring_size_dw, uint32_t read_base_dw) {
    (void)ctx; (void)words; (void)pipe_id; (void)queue_slot;
    atomic_fetch_add(&g_compute_packets, 1);
    /* The ring is consumed without decoding: advance the read pointer so the producer's
       accounting stays consistent even though no compute work ran. */
    if (read_ptr && ring_size_dw) *read_ptr = (read_base_dw + size_dw) % ring_size_dw;
    return 0;
}

void ps4_gnm_metal_reset_compute_queue(uint32_t queue_slot) { (void)queue_slot; }

int ps4_gnm_metal_present(GuestContext *ctx, uint64_t addr, uint32_t width, uint32_t height,
                          uint32_t pitch, uint32_t tiling_mode, uint32_t pixel_format,
                          void (*on_reached)(void *), void (*on_done)(void *), void *arg) {
    (void)ctx; (void)addr; (void)width; (void)height; (void)pitch;
    (void)tiling_mode; (void)pixel_format; (void)on_done; (void)arg;
    atomic_fetch_add(&g_flips, 1);
    /* No GPU render target exists: return 0 so ps4_videoout.c completes the flip through its
       CPU path (lock_flip_label + finish_flip). on_reached/on_done therefore stay uncalled here;
       calling on_reached as well would set the label twice. */
    (void)on_reached;
    return 0;
}

void ps4_gnm_metal_flip_label_released(void) {}
void ps4_gnm_metal_destroy(void) {}
void ps4_gnm_metal_wait_gpu_idle(void) {}

int ps4_gnm_read_display_cpu(GuestContext *ctx, uint64_t addr, uint32_t width, uint32_t height,
                             uint32_t pitch, uint32_t tiling_mode, uint32_t pixel_format,
                             uint8_t *out_bgra) {
    (void)ctx; (void)addr; (void)width; (void)height; (void)pitch;
    (void)tiling_mode; (void)pixel_format; (void)out_bgra;
    return 0; /* cannot detile: the caller presents the raw guest buffer (a no-op) */
}
