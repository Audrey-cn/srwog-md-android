#include "aot_direct_touch.h"

#include <android/log.h>
#include <math.h>
#include <stdint.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

#include <array>
#include <atomic>
#include <cstdlib>
#include <mutex>

#include "recomp_context.h"
#include "ps4rt_display_scale.h"

extern "C" {
extern void ps4_android_input_pulse_buttons(uint32_t mask, uint32_t duration_ms);
extern int ps4_android_get_scene_state(void);
extern int ps4_android_lifecycle_is_background(void);
extern int ps4_android_surface_fresh(void);
extern void __real_shim_scePadReadState(GuestContext* context);
extern void __real_shim_scePadRead(GuestContext* context);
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
constexpr uint32_t kPadCircle = 0x2000u;

std::atomic<bool> g_suppressed{false};

struct PendingTap {
    float gx, gy;
    uint64_t at_us;
    uint64_t viewport_revision;
};
std::mutex g_taps_mutex;
std::array<PendingTap, 8> g_taps{};
size_t g_tap_first = 0;
size_t g_tap_count = 0;
std::atomic<bool> g_has_tap{false};

template <typename... Args>
void touch_diag(const char* fmt, Args... args) {
    static const bool enabled = [] {
        const char* value = std::getenv("PS4RT_DIRECT_TOUCH_DIAG");
        return value && std::strcmp(value, "1") == 0;
    }();
    if (enabled) __android_log_print(ANDROID_LOG_INFO, kTag, fmt, args...);
}

struct VmLock {
    explicit VmLock(pthread_mutex_t& mutex) : mutex_(mutex), locked(pthread_mutex_lock(&mutex) == 0) {}
    ~VmLock() { if (locked) pthread_mutex_unlock(&mutex_); }
    VmLock(const VmLock&) = delete;
    VmLock& operator=(const VmLock&) = delete;
    pthread_mutex_t& mutex_;
    const bool locked;
};

inline uint64_t now_us() {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000ULL + (uint64_t)(ts.tv_nsec / 1000L);
}

// Only used at the root guest input import, with its VM mutex held. The runtime image
// below the dynamic heap is the initial RW arena; mutable mappings use tracked extents.
struct CursorPoint { float x, y, z; };
static_assert(sizeof(CursorPoint) == 3 * sizeof(float));

class GuestAccess {
public:
    explicit GuestAccess(GuestContext& context) : context_(context) {}

    template <typename T>
    bool Read(uint64_t addr, T* out) const {
        auto* src = Range(addr, sizeof(T), PROT_READ);
        if (!src) return false;
        std::memcpy(out, src, sizeof(T));
        return true;
    }

    template <typename T>
    bool Write(uint64_t addr, const T& value) const {
        auto* dst = Range(addr, sizeof(T), PROT_WRITE);
        if (!dst) return false;
        std::memcpy(dst, &value, sizeof(T));
        return true;
    }

    bool CommitCursor(const CursorPoint& original, const CursorPoint& replacement) const {
        // The supported ARM64 host can CAS the aligned cursor record as one unit.
        // Include and preserve the fourth word; it is not part of the cursor.
        using Word = __uint128_t;
        static_assert(__atomic_always_lock_free(sizeof(Word), nullptr),
                      "The Android AOT cursor must support a single lock-free commit");
        static_assert(kAddrMapCursorX % sizeof(Word) == 0);
        auto* addr = reinterpret_cast<Word*>(Range(kAddrMapCursorX, sizeof(Word), PROT_READ | PROT_WRITE));
        if (!addr) return false;
        Word expected = __atomic_load_n(addr, __ATOMIC_RELAXED);
        std::array<float, 3> current{};
        std::memcpy(current.data(), &expected, sizeof(CursorPoint));
        if (current[0] != original.x || current[1] != original.y || current[2] != original.z) return false;
        Word desired = expected;
        std::memcpy(&desired, &replacement, sizeof(replacement));
        return __atomic_compare_exchange_n(addr, &expected, desired, false,
                                           __ATOMIC_RELEASE, __ATOMIC_RELAXED);
    }

private:
    uint8_t* Range(uint64_t addr, size_t len, int prot) const {
        if (!context_.mem_base || context_.mem_size < 0x20000000ULL ||
            addr < 0x100000ULL || addr >= context_.mem_size ||
            len > context_.mem_size - addr) return nullptr;
        bool permitted = false;
        bool tracked = false;
        for (const GuestVMExtent* extent = context_.vm_extents; extent; extent = extent->next) {
            if (addr < extent->addr) {
                // A range must not cross into the next extent.
                if (len > extent->addr - addr) return nullptr;
                break;
            }
            if (addr - extent->addr >= extent->size) continue;
            tracked = true;
            permitted = !extent->is_free && !extent->is_reserved &&
                        len <= extent->size - (addr - extent->addr) &&
                        (extent->prot & prot) == prot;
            break;
        }
        if (!tracked) permitted = addr < context_.heap_ptr && len <= context_.heap_ptr - addr;
        if (!permitted) return nullptr;

        // Keep the original no-fault-in rule for game-specific tap probes.
        static const long page_size = sysconf(_SC_PAGESIZE);
        if (page_size <= 0) return nullptr;
        const auto ptr = reinterpret_cast<uintptr_t>(context_.mem_base + addr);
        const auto page_start = ptr & ~static_cast<uintptr_t>(page_size - 1);
        const size_t span = (ptr - page_start) + len;
        const size_t pages = (span + static_cast<size_t>(page_size) - 1) / static_cast<size_t>(page_size);
        unsigned char residence[2]{};
        if (pages == 0 || pages > sizeof(residence) ||
            mincore(reinterpret_cast<void*>(page_start), pages * page_size, residence) != 0) return nullptr;
        for (size_t i = 0; i < pages; ++i) if ((residence[i] & 1u) == 0) return nullptr;
        return context_.mem_base + addr;
    }

    GuestContext& context_;
};

inline bool is_half_tile(float v) {
    if (!std::isfinite(v) || std::fabs(v) > 256.0f) return false;
    const float snapped = std::floor(v) + 0.5f;
    return std::fabs(v - snapped) < 0.08f;
}

bool ResolveTap(const GuestAccess& guest, float gx, float gy, uint64_t t0) {
    // -------------------------------------------------------------------------
    // Branch A: Intermission Root Menu (7 rows on left)
    // -------------------------------------------------------------------------
    uint64_t interm_vt = 0;
    uint32_t interm_sub = 0;
    if (guest.Read(kAddrIntermVtable, &interm_vt) && interm_vt == kIntermVtableSig &&
        guest.Read(kAddrIntermSubState, &interm_sub) && interm_sub == 0u) {
        if (gx >= 0.030f && gx <= 0.270f) {
            const float y0 = 191.0f / 1080.0f;
            const float dy = 75.0f / 1080.0f;
            const int row = static_cast<int>(std::floor((gy - y0) / dy));
            if (row >= 0 && row <= 6) {
                int32_t cur = -1;
                if (guest.Read(kAddrIntermRow, &cur) && cur >= 0 && cur <= 6) {
                    if (cur == row) {
                        touch_diag("INTERMISSION_CONFIRM row=%d dt=%.2fms",
                                            row, (now_us() - t0) * 0.001);
                        return false; // Already highlighted -> let normal CIRCLE confirm
                    }
                    const int32_t pre = (row > 0) ? (row - 1) : 1;
                    const uint32_t dir = (row > 0) ? kPadDown : kPadUp;
                    if (guest.Write(kAddrIntermRow, pre)) {
                        ps4_android_input_pulse_buttons(dir, 50);
                        touch_diag("INTERMISSION_JUMP %d->%d dt=%.2fms",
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
    if (guest.Read(kAddrTactMenuRootPtr, &menu_obj) &&
        menu_obj >= 0x20000000ULL && menu_obj < 0x80000000ULL && (menu_obj & 7ULL) == 0ULL) {
        uint64_t obj_head = 0;
        if (guest.Read(menu_obj, &obj_head)) {
            // Branch B: Empty-tile 7-item COMMAND
            uint32_t f120 = 0, f128 = 0;
            int32_t cur7 = -1;
            if (obj_head == 0ULL &&
                guest.Read(menu_obj + 0x128ULL, &f128) && f128 == 1u &&
                guest.Read(menu_obj + 0x120ULL, &f120) && (f120 & 0xffu) == 1u &&
                guest.Read(menu_obj + 0x124ULL, &cur7) && cur7 >= 0 && cur7 <= 6) {
                if (gx >= 0.735f && gx <= 0.955f) {
                    const float y0 = 128.0f / 1080.0f;
                    const float dy = 69.0f / 1080.0f;
                    const int row = static_cast<int>(std::floor((gy - y0) / dy));
                    if (row >= 0 && row <= 6) {
                        if (cur7 == row) {
                            touch_diag("CMD7_CONFIRM row=%d dt=%.2fms",
                                                row, (now_us() - t0) * 0.001);
                            return false;
                        }
                        const int32_t pre = (row > 0) ? (row - 1) : 1;
                        const uint32_t dir = (row > 0) ? kPadDown : kPadUp;
                        if (guest.Write(menu_obj + 0x124ULL, pre)) {
                            ps4_android_input_pulse_buttons(dir, 50);
                            touch_diag("CMD7_JUMP %d->%d dt=%.2fms",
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
                guest.Read(menu_obj + 0x6c28ULL, &cur_u) && cur_u >= 0 && cur_u <= 5) {
                if (gx >= 0.735f && gx <= 0.955f) {
                    const float y0 = 128.0f / 1080.0f;
                    const float dy = 69.0f / 1080.0f;
                    const int row = static_cast<int>(std::floor((gy - y0) / dy));
                    if (row >= 0 && row <= 5) {
                        if (cur_u == row) {
                            touch_diag("UNIT_CMD_CONFIRM row=%d dt=%.2fms",
                                                row, (now_us() - t0) * 0.001);
                            return false;
                        }
                        const int delta = row - cur_u;
                        const int steps = delta > 0 ? delta : -delta;
                        if (steps >= 1 && steps <= 4) {
                            ps4_android_input_pulse_repeat(delta > 0 ? kPadDown : kPadUp, steps, 32, 32);
                            touch_diag("UNIT_CMD_STEP %d->%d (steps=%d) dt=%.2fms",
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

    CursorPoint cursor{};
    static_assert(kAddrMapCursorY == kAddrMapCursorX + sizeof(float));
    static_assert(kAddrMapCursorZ == kAddrMapCursorX + 2 * sizeof(float));
    if (!guest.Read(kAddrMapCursorX, &cursor)) return false;
    const float cx = cursor.x, cy = cursor.y, cz = cursor.z;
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
        touch_diag("MAP_CUTSCENE_LOCK (%.1f,%.1f) -> pass CIRCLE", cx, cz);
        return false;
    }

    float vp[16];
    if (!guest.Read(kAddrViewProj, &vp)) return false;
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
        touch_diag("MAP_SAME_TILE (%.1f,%.1f) -> pass CIRCLE dt=%.2fms",
                            tx, tz, (now_us() - t0) * 0.001);
        return false;
    }

    // Both coordinates are updated at one guest input boundary (no SDL-side
    // partial write and no guest gameplay step in between). Preserve the elevation.
    if (guest.CommitCursor(cursor, CursorPoint{tx, cy, tz})) {
        s_last_tp_us = t0;
        s_last_from_x = cx;
        s_last_from_z = cz;
        touch_diag("MAP_TELEPORT uv=(%.3f,%.3f) (%.1f,%.1f)->(%.1f,%.1f) dt=%.2fms",
                            gx, gy, cx, cz, tx, tz, (now_us() - t0) * 0.001);
        return true;
    }
    // The record changed before commit; discard this stale spatial command rather than
    // converting it into a potentially unrelated confirm at the current selection.
    return true;
}

void ConsumeTap(GuestContext* context) {
    // The root process owns gameplay; worker pad polls must not mutate its cursor.
    if (!context || context->process_ctx != context || !g_has_tap.load(std::memory_order_acquire)) return;
    std::scoped_lock tap_lock{g_taps_mutex};
    if (g_tap_count == 0) return;
    const auto tap = g_taps[g_tap_first];
    g_tap_first = (g_tap_first + 1) % g_taps.size();
    --g_tap_count;
    g_has_tap.store(g_tap_count != 0, std::memory_order_release);
    const uint64_t now = now_us();
    if (g_suppressed.load(std::memory_order_acquire) || ps4_android_lifecycle_is_background() ||
        !ps4_android_surface_fresh() || !context->mem_base || now < tap.at_us ||
        now - tap.at_us > 200000ULL ||
        tap.viewport_revision != Ps4RtGraphics::ReadPresentedTouchViewport().revision ||
        ps4_android_get_scene_state() != 1) return;

    VmLock vm_lock{context->vm_mutex};
    if (!vm_lock.locked) return;
    if (!ResolveTap(GuestAccess{*context}, tap.gx, tap.gy, now)) {
        ps4_android_input_pulse_buttons(kPadCircle, 110);
    }
}

} // namespace

extern "C" bool ps4_android_direct_touch_on_tap(float norm_x, float norm_y, int win_w, int win_h) {
    // Preserve the original HUD safe zone before unprojecting the actual blit.
    if (!std::isfinite(norm_x) || !std::isfinite(norm_y) ||
        norm_x < 0.025f || norm_x > 0.945f || norm_y < 0.065f || norm_y > 0.915f) return false;
    if (ps4_android_get_scene_state() != 1) return false;
    std::scoped_lock lock{g_taps_mutex};
    if (g_suppressed.load(std::memory_order_acquire) || ps4_android_lifecycle_is_background() ||
        !ps4_android_surface_fresh()) return false;
    const auto presented = Ps4RtGraphics::ReadPresentedTouchViewport();
    PendingTap tap{};
    if (!presented.viewport.Unproject(norm_x, norm_y, win_w, win_h, tap.gx, tap.gy)) return false;
    if (g_tap_count == g_taps.size()) return true; // never turn a saturated direct tap into confirm
    tap.at_us = now_us();
    tap.viewport_revision = presented.revision;
    g_taps[(g_tap_first + g_tap_count++) % g_taps.size()] = tap;
    g_has_tap.store(true, std::memory_order_release);
    return true;
}

extern "C" void ps4_android_cancel_pending_direct_touch(void) {
    std::scoped_lock lock{g_taps_mutex};
    g_tap_count = 0;
    g_has_tap.store(false, std::memory_order_release);
}

extern "C" void ps4_android_set_direct_touch_suppressed(bool suppressed) {
    g_suppressed.store(suppressed, std::memory_order_release);
    if (suppressed) ps4_android_cancel_pending_direct_touch();
}

// The generated AOT import veneers take the linker address of each shim, making these wraps
// intercept the guest-facing calls while leaving both libScePad implementations untouched.
extern "C" void __wrap_shim_scePadReadState(GuestContext* context) {
    ConsumeTap(context);
    __real_shim_scePadReadState(context);
}

extern "C" void __wrap_shim_scePadRead(GuestContext* context) {
    ConsumeTap(context);
    __real_shim_scePadRead(context);
}
