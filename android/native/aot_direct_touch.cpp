#include "aot_direct_touch.h"

#include <android/log.h>
#include <math.h>
#include <stdint.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>

#include "core/memory.h"
#include "ps4rt_display_scale.h"

extern "C" {
extern void ps4_android_input_pulse_buttons(uint32_t mask, uint32_t duration_ms);
extern int ps4_android_get_scene_state(void);
}

namespace {

constexpr const char* kTag = "AOT_DIRECT_TOUCH";

// Verified CUSA04712 (SRW OG: The Moon Dwellers) AOT guest memory addresses.
constexpr uint64_t kAddrViewProj        = 0x01047090ULL; // float[16] col-major (static ELF .bss)
constexpr uint64_t kAddrMapCursorX      = 0x1037b320ULL; // float (tile N + 0.5f)
constexpr uint64_t kAddrMapCursorY      = 0x1037b324ULL; // float (ground elevation)
constexpr uint64_t kAddrMapCursorZ      = 0x1037b328ULL; // float (tile M + 0.5f)

constexpr uint64_t kAddrIntermVtable    = 0x19a3d690ULL; // == 0x00e675f8 when Intermission loaded
constexpr uint64_t kIntermVtableSig     = 0x00e675f8ULL;
constexpr uint64_t kAddrIntermSubState  = 0x19a3d6a8ULL; // == 0 at root menu
constexpr uint64_t kAddrIntermRow       = 0x19a3d6acULL; // i32 [0..6]

constexpr uint64_t kAddrTactMenuRootPtr = 0x19a87838ULL; // heap ptr -> tactical menu object
constexpr uint64_t kUnitMenuVtableSig   = 0x00e69798ULL;

constexpr uint32_t kPadUp   = 0x0010u;
constexpr uint32_t kPadDown = 0x0040u;

std::atomic<bool> g_suppressed{false};

inline uint64_t now_us() {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000ULL + (uint64_t)(ts.tv_nsec / 1000L);
}

bool guest_pages_resident(uint64_t gaddr, size_t len, uint8_t** out_host) {
    uint8_t* base = reinterpret_cast<uint8_t*>(Core::MemoryManager::GuestBase());
    const uint64_t gsize = Core::MemoryManager::GuestSize();
    if (!base || gsize < 0x20000000ULL) return false;
    if (gaddr < 0x100000ULL || len == 0 || gaddr > gsize || len > gsize - gaddr) return false;

    const long page_sz = sysconf(_SC_PAGESIZE);
    if (page_sz <= 0) return false;
    const uintptr_t ptr = reinterpret_cast<uintptr_t>(base + gaddr);
    const uintptr_t aligned = ptr & ~static_cast<uintptr_t>(page_sz - 1);
    const size_t span = static_cast<size_t>((ptr + len) - aligned);
    const size_t npages = (span + static_cast<size_t>(page_sz) - 1) / static_cast<size_t>(page_sz);
    if (npages == 0 || npages > 8) return false;

    unsigned char vec[8];
    if (mincore(reinterpret_cast<void*>(aligned), npages * static_cast<size_t>(page_sz), vec) != 0) {
        return false;
    }
    for (size_t i = 0; i < npages; ++i) {
        if ((vec[i] & 1u) == 0) return false;
    }
    *out_host = base + gaddr;
    return true;
}

template <typename T>
bool read_guest(uint64_t gaddr, T* out) {
    uint8_t* p = nullptr;
    if (!guest_pages_resident(gaddr, sizeof(T), &p)) return false;
    std::memcpy(out, p, sizeof(T));
    return true;
}

template <typename T>
bool write_guest(uint64_t gaddr, const T& val) {
    uint8_t* p = nullptr;
    if (!guest_pages_resident(gaddr, sizeof(T), &p)) return false;
    std::memcpy(p, &val, sizeof(T));
    return true;
}

bool read_guest_floats(uint64_t gaddr, float* out, size_t count) {
    uint8_t* p = nullptr;
    if (!guest_pages_resident(gaddr, sizeof(float) * count, &p)) return false;
    std::memcpy(out, p, sizeof(float) * count);
    return true;
}

// Convert normalized swapchain tap (0..1, 0..1) into PS4 16:9 game space (gx, gy) in [0..1],
// matching vk_presenter_android.cpp SelectDisplayBlit exactly for Stretch / SmartStretch / Fit16x9.
bool swapchain_to_game_uv(float norm_x, float norm_y, int win_w, int win_h, float* out_gx, float* out_gy) {
    if (win_w <= 0 || win_h <= 0) return false;
    const float fw = static_cast<float>(win_w);
    const float fh = static_cast<float>(win_h);
    const float px = norm_x * fw;
    const float py = norm_y * fh;

    const int mode = Ps4RtGraphics::DisplayScaleMode.load(std::memory_order_relaxed);
    float vx = 0.0f, vy = 0.0f, vw = fw, vh = fh;
    const float game_aspect = 16.0f / 9.0f;
    const float win_aspect = fw / fh;

    if (mode == Ps4RtGraphics::Fit16x9) {
        if (win_aspect > game_aspect) {
            vw = fh * game_aspect;
            vx = (fw - vw) * 0.5f;
        } else {
            vh = fw / game_aspect;
            vy = (fh - vh) * 0.5f;
        }
    } else if (mode == Ps4RtGraphics::SmartStretch) {
        constexpr float kMaxStretch = 1.12f;
        if (win_aspect > game_aspect) {
            vw = std::min(fw, fh * game_aspect * kMaxStretch);
            vx = (fw - vw) * 0.5f;
        } else {
            vh = std::min(fh, (fw / game_aspect) * kMaxStretch);
            vy = (fh - vh) * 0.5f;
        }
    }

    if (vw <= 1.0f || vh <= 1.0f) return false;
    const float gx = (px - vx) / vw;
    const float gy = (py - vy) / vh;
    if (gx < 0.0f || gx > 1.0f || gy < 0.0f || gy > 1.0f) return false;
    *out_gx = gx;
    *out_gy = gy;
    return true;
}

inline bool is_half_tile(float v) {
    if (!std::isfinite(v) || std::fabs(v) > 256.0f) return false;
    const float snapped = std::floor(v) + 0.5f;
    return std::fabs(v - snapped) < 0.08f;
}

} // namespace

extern "C" void ps4_android_set_direct_touch_suppressed(bool suppressed) {
    g_suppressed.store(suppressed, std::memory_order_relaxed);
}

extern "C" bool ps4_android_direct_touch_on_tap(float norm_x, float norm_y, int win_w, int win_h) {
    if (g_suppressed.load(std::memory_order_relaxed)) return false;
    // Active only in SCENE_GAMEPLAY_MAP (1): never in movies/title (0) or 3D battle cutscenes (2).
    if (ps4_android_get_scene_state() != 1) return false;

    // Edge safe-zone & NaN guard: avoid top badges, bottom guide strip, left back-swipe, right radial anchor.
    if (!std::isfinite(norm_x) || !std::isfinite(norm_y) ||
        norm_x < 0.025f || norm_x > 0.945f || norm_y < 0.065f || norm_y > 0.915f) {
        return false;
    }

    const uint64_t t0 = now_us();
    float gx = 0.0f, gy = 0.0f;
    if (!swapchain_to_game_uv(norm_x, norm_y, win_w, win_h, &gx, &gy)) {
        return false;
    }

    // -------------------------------------------------------------------------
    // Branch A: Intermission Root Menu (7 rows on left)
    // -------------------------------------------------------------------------
    uint64_t interm_vt = 0;
    uint32_t interm_sub = 0;
    if (read_guest(kAddrIntermVtable, &interm_vt) && interm_vt == kIntermVtableSig &&
        read_guest(kAddrIntermSubState, &interm_sub) && interm_sub == 0u) {
        if (gx >= 0.030f && gx <= 0.270f) {
            const float y0 = 191.0f / 1080.0f;
            const float dy = 75.0f / 1080.0f;
            const int row = static_cast<int>(std::floor((gy - y0) / dy));
            if (row >= 0 && row <= 6) {
                int32_t cur = -1;
                if (read_guest(kAddrIntermRow, &cur) && cur >= 0 && cur <= 6) {
                    if (cur == row) {
                        __android_log_print(ANDROID_LOG_INFO, kTag,
                                            "INTERMISSION_CONFIRM row=%d dt=%.2fms",
                                            row, (now_us() - t0) * 0.001);
                        return false; // Already highlighted -> let normal CIRCLE confirm
                    }
                    const int32_t pre = (row > 0) ? (row - 1) : 1;
                    const uint32_t dir = (row > 0) ? kPadDown : kPadUp;
                    if (write_guest(kAddrIntermRow, pre)) {
                        ps4_android_input_pulse_buttons(dir, 50);
                        __android_log_print(ANDROID_LOG_INFO, kTag,
                                            "INTERMISSION_JUMP %d->%d dt=%.2fms",
                                            cur, row, (now_us() - t0) * 0.001);
                        return true;
                    }
                }
            }
        }
        return false; // Intermission open: never fall through to map teleport
    }

    // -------------------------------------------------------------------------
    // Branch B & C: Tactical Map COMMAND Menus (Empty-Tile 7-item / Unit 3-5-item)
    // -------------------------------------------------------------------------
    uint64_t menu_obj = 0;
    if (read_guest(kAddrTactMenuRootPtr, &menu_obj) &&
        menu_obj >= 0x20000000ULL && menu_obj < 0x80000000ULL && (menu_obj & 7ULL) == 0ULL) {
        uint64_t obj_head = 0;
        if (read_guest(menu_obj, &obj_head)) {
            // Branch B: Empty-tile 7-item COMMAND
            uint32_t f120 = 0, f128 = 0;
            int32_t cur7 = -1;
            if (obj_head == 0ULL &&
                read_guest(menu_obj + 0x128ULL, &f128) && f128 == 1u &&
                read_guest(menu_obj + 0x120ULL, &f120) && (f120 & 0xffu) == 1u &&
                read_guest(menu_obj + 0x124ULL, &cur7) && cur7 >= 0 && cur7 <= 6) {
                if (gx >= 0.735f && gx <= 0.955f) {
                    const float y0 = 128.0f / 1080.0f;
                    const float dy = 69.0f / 1080.0f;
                    const int row = static_cast<int>(std::floor((gy - y0) / dy));
                    if (row >= 0 && row <= 6) {
                        if (cur7 == row) {
                            __android_log_print(ANDROID_LOG_INFO, kTag,
                                                "CMD7_CONFIRM row=%d dt=%.2fms",
                                                row, (now_us() - t0) * 0.001);
                            return false;
                        }
                        const int32_t pre = (row > 0) ? (row - 1) : 1;
                        const uint32_t dir = (row > 0) ? kPadDown : kPadUp;
                        if (write_guest(menu_obj + 0x124ULL, pre)) {
                            ps4_android_input_pulse_buttons(dir, 50);
                            __android_log_print(ANDROID_LOG_INFO, kTag,
                                                "CMD7_JUMP %d->%d dt=%.2fms",
                                                cur7, row, (now_us() - t0) * 0.001);
                            return true;
                        }
                    }
                }
                return false; // Menu open: do not teleport cursor behind menu
            }

            // Branch C: Unit COMMAND menu (3..5 items) — safe short DPAD step queue via verified row reader
            int32_t cur_u = -1;
            if (obj_head == kUnitMenuVtableSig &&
                read_guest(menu_obj + 0x6c28ULL, &cur_u) && cur_u >= 0 && cur_u <= 5) {
                if (gx >= 0.735f && gx <= 0.955f) {
                    const float y0 = 128.0f / 1080.0f;
                    const float dy = 69.0f / 1080.0f;
                    const int row = static_cast<int>(std::floor((gy - y0) / dy));
                    if (row >= 0 && row <= 5) {
                        if (cur_u == row) {
                            __android_log_print(ANDROID_LOG_INFO, kTag,
                                                "UNIT_CMD_CONFIRM row=%d dt=%.2fms",
                                                row, (now_us() - t0) * 0.001);
                            return false;
                        }
                        const int delta = row - cur_u;
                        const int steps = delta > 0 ? delta : -delta;
                        if (steps >= 1 && steps <= 4) {
                            ps4_android_input_pulse_repeat(delta > 0 ? kPadDown : kPadUp, steps, 32, 32);
                            __android_log_print(ANDROID_LOG_INFO, kTag,
                                                "UNIT_CMD_STEP %d->%d (steps=%d) dt=%.2fms",
                                                cur_u, row, steps, (now_us() - t0) * 0.001);
                            return true;
                        }
                    }
                }
                return false; // Unit menu open: do not teleport cursor behind menu
            }
        }
    }

    // -------------------------------------------------------------------------
    // Branch D: Tactical Map Neutral -> 3D Ground-Plane Ray Intersect & Teleport
    // -------------------------------------------------------------------------
    // Bottom dialogue-box safe zone: never intercept taps meant to advance in-map dialogue.
    if (gy >= 0.72f) {
        return false;
    }

    float cx = 0.0f, cy = 0.0f, cz = 0.0f;
    if (!read_guest(kAddrMapCursorX, &cx) ||
        !read_guest(kAddrMapCursorY, &cy) ||
        !read_guest(kAddrMapCursorZ, &cz)) {
        return false;
    }
    if (!is_half_tile(cx) || !is_half_tile(cz) || !std::isfinite(cy) || std::fabs(cy) > 128.0f) {
        return false;
    }

    // Cutscene-lock detector: if an in-map cutscene snapped the cursor right back to
    // the exact tile we tried to teleport away from within 2.5s, pass CIRCLE through.
    static uint64_t s_last_tp_us = 0;
    static float s_last_from_x = 1e9f, s_last_from_z = 1e9f;
    if (s_last_tp_us != 0 && (t0 - s_last_tp_us) < 2500000ULL &&
        std::fabs(cx - s_last_from_x) < 0.05f && std::fabs(cz - s_last_from_z) < 0.05f) {
        s_last_tp_us = 0;
        __android_log_print(ANDROID_LOG_INFO, kTag,
                            "MAP_CUTSCENE_LOCK (%.1f,%.1f) -> pass CIRCLE", cx, cz);
        return false;
    }

    float vp[16];
    if (!read_guest_floats(kAddrViewProj, vp, 16)) return false;
    for (int i = 0; i < 16; ++i) {
        if (!std::isfinite(vp[i])) return false;
    }

    const float ndc_x = gx * 2.0f - 1.0f;
    const float ndc_y = 1.0f - gy * 2.0f;

    // Column-major VP: clip = col0*wx + col1*cy + col2*wz + col3
    const float a00 = vp[0] - ndc_x * vp[3];
    const float a01 = vp[8] - ndc_x * vp[11];
    const float b0  = ndc_x * (vp[7] * cy + vp[15]) - (vp[4] * cy + vp[12]);

    const float a10 = vp[1] - ndc_y * vp[3];
    const float a11 = vp[9] - ndc_y * vp[11];
    const float b1  = ndc_y * (vp[7] * cy + vp[15]) - (vp[5] * cy + vp[13]);

    const float det = a00 * a11 - a01 * a10;
    if (std::fabs(det) < 1e-4f) return false;

    const float wx = (b0 * a11 - a01 * b1) / det;
    const float wz = (a00 * b1 - b0 * a10) / det;
    const float cw = vp[3] * wx + vp[7] * cy + vp[11] * wz + vp[15];
    if (!std::isfinite(wx) || !std::isfinite(wz) || cw <= 1.0f ||
        std::fabs(wx) > 256.0f || std::fabs(wz) > 256.0f) {
        return false;
    }

    const float tx = std::floor(wx) + 0.5f;
    const float tz = std::floor(wz) + 0.5f;

    // Tapping the tile where the cursor already sits -> fall through to CIRCLE (select unit / open menu).
    if (std::fabs(tx - cx) < 0.15f && std::fabs(tz - cz) < 0.15f) {
        __android_log_print(ANDROID_LOG_INFO, kTag,
                            "MAP_SAME_TILE (%.1f,%.1f) -> pass CIRCLE dt=%.2fms",
                            tx, tz, (now_us() - t0) * 0.001);
        return false;
    }

    if (write_guest(kAddrMapCursorX, tx) && write_guest(kAddrMapCursorZ, tz)) {
        s_last_tp_us = t0;
        s_last_from_x = cx;
        s_last_from_z = cz;
        __android_log_print(ANDROID_LOG_INFO, kTag,
                            "MAP_TELEPORT uv=(%.3f,%.3f) (%.1f,%.1f)->(%.1f,%.1f) dt=%.2fms",
                            gx, gy, cx, cz, tx, tz, (now_us() - t0) * 0.001);
        return true;
    }
    return false;
}
