// M1c Phase 3B host (2026-12-14): the shadPS4 Liverpool/Presenter wired into the portable
// runtime's GPU/VideoOut seam. Replaces ps4_null_gpu.c in libmain.so.
//
// Contracts honoured here (docs/13 §3, evidence-first — AGENTS.md §1.5):
//   1. SubmitGfx/SubmitAsc dcb/ccb/ACB spans point at HOST memory:
//      span<const u32>(HostPtr(guest_addr), dword_count) — liverpool.cpp:725/1343 treat
//      dcb.data() as addresses, so a guest value would SIGSEGV the whole chain.
//   2. SetGuestArena(base, size) is called from ps4_gnm_metal_init(ctx) with the SAME
//      GuestContext::mem_base the runtime mmap'd (ps4_gnmdriver_init calls it on the first
//      submit; every seam entry also re-asserts it), so GuestBase()!=0 and
//      IsValidGpuMapping/HostPtr are live before the first command buffer is parsed.
//   3. VideoOut cpu_address stays a guest VA (RegisterVideoOutSurface/PrepareFrame only put
//      it into texture-cache descriptors; reads go through TryWriteBacking/CopySparseMemory).
//   4. GCN spans only come from AmdGpu::GetParams (already HostPtr'd) — no new
//      Address<u32*>() span paths are created here.
//   5. page tracking is still a no-op (AddressSpace::Protect), so page_manager_android's
//      host->guest conversion is dormant.
//
// M1C_TRACE observability (AGENTS.md §7.4.2): structured logcat lines for the first 10
// command submits, PM4 draw-opcode counts, VO surface registrations, first SubmitFlip,
// arena binding and EOP/compute interrupt wake-ups. Set M1C_TRACE=1 for periodic
// (every 600) summaries; the first-N events always log.

#include <android/log.h>
#include <jni.h>
#include "shadps4_vk/include/android_shader_cache.h"

#include <array>
#include <atomic>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <mutex>
#include <span>
#include <thread>
#include <unordered_set>

#include <SDL3/SDL.h>

#include "m1c_host.h"
#include "android_gpu_tier.h"
#include "android_present_worker.h"

#include "ps4rt_emulator_android.h"
#include "ps4rt_display_scale.h"
#include "ps4rt_settings.h"

#include "sdl_window.h"

#include "core/libraries/videoout/buffer.h"
#include "core/memory.h"
#include "core/platform.h"
#include "video_core/amdgpu/liverpool.h"
#include "video_core/amdgpu/pm4_opcodes.h"
#include "video_core/renderer_vulkan/vk_display_registry.h"
#include "video_core/renderer_vulkan/vk_presenter.h"
#include "video_core/renderer_vulkan/vk_rasterizer.h"

#include "ps4_gnm_metal.h"
#include "ps4_gnmdriver.h"
#include "ps4_metal_screen.h"
// M4 Stage2 (20261214): ps4_vblank_speed() drives the 2x frame-drop + [SPEED] proof log.
#include "ps4_vblank_clock.h"
#include "ps4_present_queue.h"

extern "C" void ps4_vk_pipeline_cache_flush(void);
extern "C" void ps4_vk_pipeline_cache_stats(uint64_t *driver_ns, uint32_t *built,
                                            uint64_t *compile_ns, uint32_t *compiles);

// Provided by android_entry.c: starts ps4_main on its own 64 MB thread and pumps
// `pump(arg)` on the calling (SDL main) thread until the guest returns.
extern "C" int android_run_pumped(const char *base, void (*pump)(void *), void *arg);

// M1d lifecycle (window_android.cpp): 1 while the app is backgrounded (HOME / activity
// paused) and the SurfaceView BufferQueue - hence the VkSurfaceKHR - is dead.
extern "C" int ps4_android_lifecycle_is_background(void);
// M1d stall forensics (ps4_videoout.c): vblank tick + videoout flip progress.
extern "C" uint64_t ps4_videoout_debug_vblanks(void);
extern "C" uint64_t ps4_videoout_debug_flipcount(void);
// M5 scene detection (ps4_h264_mediacodec.c): 1 while H.264/HEVC video is actively decoding.
extern "C" int ps4_h264_is_video_active(void) __attribute__((weak));

namespace {

constexpr const char *kTag = "M1C_TRACE";

std::unique_ptr<Frontend::WindowSDL> g_window;
std::unique_ptr<AmdGpu::Liverpool> g_liverpool;
std::unique_ptr<Vulkan::Presenter> g_presenter;
std::mutex g_presenter_mutex;      // serialises Presenter use (main thread blank frames vs guest flips)
std::atomic<bool> g_host_ready{false};
std::atomic<bool> g_window_open{true};
std::atomic<bool> g_first_flip{false};
std::atomic<int> g_guest_flip_rate{-1};
std::atomic<int> g_guest_flip_mode{-1};
std::atomic<uint64_t> g_submits{0};
std::atomic<uint64_t> g_draw_packets{0};
std::atomic<uint64_t> g_flips{0};
std::atomic<uint64_t> g_vo_surfaces{0};
std::atomic<uint64_t> g_compute_submits{0};
std::atomic<uint64_t> g_eop_wakes{0};
std::atomic<uint64_t> g_arena_binds{0};
std::atomic<uint64_t> g_texture_uploads{0};
std::atomic<bool> g_gpu_mapped{false};
std::atomic<uint64_t> g_cpu_invalidates{0};
// M5 scene state for adaptive Android touch overlay:
//   0 = SCENE_HIDDEN (logos / black / CG movies / title screen / light 2D menus)
//   1 = SCENE_GAMEPLAY_MAP (tactical map / in-stage gameplay)
//   2 = SCENE_BATTLE_3D (heavy 3D battle cutscene -> hairline recessed seam)
std::atomic<int> g_scene_state{0};
std::chrono::steady_clock::time_point g_host_boot_t0{};
bool g_trace = false;
std::mutex g_vo_mutex;
std::unordered_set<uint64_t> g_vo_registered;

void tlog(const char *fmt, ...) {
    char buf[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    __android_log_print(ANDROID_LOG_INFO, kTag, "%s", buf);
    fprintf(stderr, "[M1C_TRACE] %s\n", buf);
}

#define M1C_ALWAYS(...) tlog(__VA_ARGS__)
#define M1C_VERBOSE(...)                                                                           \
    do {                                                                                           \
        if (g_trace) tlog(__VA_ARGS__);                                                            \
    } while (0)

/* Register the full guest arena in Rasterizer::mapped_ranges once so IsMapped() and
 * InvalidateMemory() work for CPU-written video/font buffers (libSceVideodec etc.). */
void ensure_gpu_mapped() {
    if (!g_presenter) return;
    const uint64_t sz = Core::MemoryManager::GuestSize();
    if (sz == 0) return;
    if (!g_gpu_mapped.exchange(true, std::memory_order_acq_rel)) {
        g_presenter->GetRasterizer().MapMemory(0, sz);
        M1C_ALWAYS("Rasterizer::MapMemory(0, 0x%llx) registered", (unsigned long long)sz);
    }
}

/* Arena binding (docs/13 §3 #2). Idempotent; called from every seam entry so the
 * first command buffer can never be parsed with GuestBase()==0. */
void ensure_arena(GuestContext *ctx) {
    if (!ctx || !ctx->mem_base) return;
    const auto base = reinterpret_cast<uint64_t>(ctx->mem_base);
    if (Core::MemoryManager::GuestBase() != base || Core::MemoryManager::GuestSize() != ctx->mem_size) {
        Core::MemoryManager::SetGuestArena(base, ctx->mem_size);
        const uint64_t n = g_arena_binds.fetch_add(1) + 1;
        M1C_ALWAYS("SetGuestArena #%llu base=0x%llx size=%llu (GuestContext::mem_base)",
                   (unsigned long long)n, (unsigned long long)base,
                   (unsigned long long)ctx->mem_size);
    }
    ensure_gpu_mapped();
}

bool guest_range_ok(uint64_t addr, uint64_t bytes) {
    if (addr == 0) return false;
    if (addr >= Core::MemoryManager::GuestSize()) return false;
    return bytes <= Core::MemoryManager::GuestSize() - addr;
}

// Draw opcodes from video_core/amdgpu/pm4_opcodes.h (upstream header — not invented).
bool is_draw_opcode(uint32_t op) {
    switch (static_cast<AmdGpu::PM4ItOpcode>(op)) {
    case AmdGpu::PM4ItOpcode::DrawIndirect:
    case AmdGpu::PM4ItOpcode::DrawIndexIndirect:
    case AmdGpu::PM4ItOpcode::DrawIndex2:
    case AmdGpu::PM4ItOpcode::DrawIndirectMulti:
    case AmdGpu::PM4ItOpcode::DrawIndexAuto:
    case AmdGpu::PM4ItOpcode::DrawIndexMultiAuto:
    case AmdGpu::PM4ItOpcode::DrawIndexOffset2:
    case AmdGpu::PM4ItOpcode::DrawIndexIndirectMulti:
    case AmdGpu::PM4ItOpcode::DrawIndexIndirectCountMulti:
        return true;
    default:
        return false;
    }
}

// Walk a host-side PM4 span and count draw packets (M1C_TRACE; no state is decoded here —
// Liverpool does that). Nested IBs are followed one level so a draw-only nested buffer
// still counts.
uint64_t count_draw_packets(const uint32_t *words, uint32_t dw, int depth = 0) {
    if (!words || dw == 0 || depth > 2) return 0;
    uint64_t draws = 0;
    uint32_t pc = 0;
    while (pc < dw) {
        const uint32_t header = words[pc];
        if (header == 0 || (header >> 30) != 3) {
            pc++;
            continue;
        }
        const uint32_t opcode = (header >> 8) & 0xFF;
        const uint32_t payload = ((header >> 16) & 0x3FFF) + 1;
        if (pc + 1 + payload > dw) break;
        if (is_draw_opcode(opcode)) draws++;
        if (static_cast<AmdGpu::PM4ItOpcode>(opcode) == AmdGpu::PM4ItOpcode::IndirectBuffer &&
            payload >= 3 && depth < 2) {
            const uint32_t *p = &words[pc + 1];
            const uint64_t ib_addr = (uint64_t)(p[0] & ~3u) | ((uint64_t)(p[1] & 0xFFFFu) << 32);
            const uint32_t ib_dw = p[2] & 0xFFFFFu;
            if (ib_dw && guest_range_ok(ib_addr, (uint64_t)ib_dw * 4)) {
                draws += count_draw_packets(
                    reinterpret_cast<const uint32_t *>(Core::MemoryManager::HostPtr(ib_addr)), ib_dw,
                    depth + 1);
            }
        }
        pc += 1 + payload;
    }
    return draws;
}

Libraries::VideoOut::BufferAttributeGroup make_group(uint32_t width, uint32_t height,
                                                     uint32_t pitch_px, uint32_t tiling_mode,
                                                     uint32_t pixel_format) {
    using Libraries::VideoOut::BufferAttribute;
    using Libraries::VideoOut::BufferAttributeGroup;
    using Libraries::VideoOut::PixelFormat;
    using Libraries::VideoOut::TilingMode;
    BufferAttributeGroup group{};
    group.is_occupied = true;
    group.attrib = BufferAttribute{
        .pixel_format = static_cast<PixelFormat>(pixel_format),
        .tiling_mode = static_cast<TilingMode>(tiling_mode),
        .aspect_ratio = 0, // shadPS4 accepts only 0 (driver.cpp ChangeBufferAttribute)
        .width = width,
        .height = height,
        .pitch_in_pixel = pitch_px ? pitch_px : width,
        .option = 0,
        .reserved0 = 0,
        .reserved1 = 0,
    };
    return group;
}

// RegisterBuffers-time equivalent (shadPS4 driver.cpp:236 + :242): the rasterizer's
// display-buffer fast paths and the texture cache's vo_surface publish suppression both
// key off this. Memoised per guest address. Must run on Liverpool's GPU worker thread
// (via SendCommand) so texture_cache / draw_scheduler are never mutated concurrently.
void register_vo_surface_gpu_thread(uint64_t guest_addr,
                                    const Libraries::VideoOut::BufferAttributeGroup &group,
                                    uint32_t width, uint32_t height, uint32_t pitch_px,
                                    uint32_t tiling_mode, uint32_t pixel_format) {
    {
        std::lock_guard lk(g_vo_mutex);
        if (!g_vo_registered.insert(guest_addr).second) return;
    }
    if (!g_presenter) return;
    Vulkan::DisplayRegistry::AddDisplayBuffer(guest_addr);
    g_presenter->RegisterVideoOutSurface(group, guest_addr);
    const uint64_t n = g_vo_surfaces.fetch_add(1) + 1;
    M1C_ALWAYS("RegisterVideoOutSurface #%llu guest=0x%llx %ux%u pitch %u fmt 0x%x tmode %u",
               (unsigned long long)n, (unsigned long long)guest_addr, width, height, pitch_px,
               pixel_format, tiling_mode);
}

struct PendingPresentation {
    Vulkan::Frame* frame;
    int rate;
    int mode;
    void (*done)(void*);
    void* arg;
};

// g_presenter_mutex serializes producers and teardown. The worker never takes
// it; its single outstanding job borrows the presenter until Drain returns.
using PresentWorker = AndroidFrames::PresentWorker<PendingPresentation>;
std::unique_ptr<PresentWorker> g_present_worker;
std::mutex g_flip_mutex;

void drain_presentation() {
    if (g_present_worker) g_present_worker->Drain();
}

void present_frame(const PendingPresentation& job, bool async) {
    void (*submitted)() = nullptr;
    if (async) submitted = [] { g_present_worker->Submitted(); };
    g_presenter->Present(job.frame, false, true, submitted);

    // One timeline across sync/async switches. Only the current presenter
    // touches it, and a late frame cannot trigger a catch-up burst.
    static ps4_flip_pacer pacer{};
    if (job.rate >= 0 && job.mode == PS4_FLIP_MODE_VSYNC && ps4_vblank_speed() == 1) {
        pacer.late_now = true;
        const auto plan = ps4_flip_pacer_plan(&pacer, PS4_PRESENT_VSYNC, job.rate, job.mode,
            ps4_display_info{0.0, true}, ps4_vblank_now_ns());
        if (plan.not_before_ns) ps4_vblank_wait_until_ns(plan.not_before_ns);
    } else {
        pacer.has_last = false;
    }
    if (job.done) job.done(job.arg);
}

// SDL main-thread pump: window events, plus blank frames until the guest's first real flip
// keeps the swapchain alive (Presenter is mutex-guarded against guest-thread flips).
void m1c_pump(void *) {
    if (!g_window) return;
    if (!g_window->IsOpen()) {
        g_window_open.store(false);
        return;
    }
    if (!g_window->PollEvents()) {
        g_window_open.store(false);
        return;
    }
    // M1d: while backgrounded the swapchain surface is dead; skip blank presents.
    // The swapchain work copy self-heals the surface on the first present after resume.
    if (ps4_android_lifecycle_is_background()) return;
    if (g_first_flip.load(std::memory_order_acquire)) return;
    if (!g_host_ready.load(std::memory_order_acquire)) return;
    std::lock_guard lk(g_presenter_mutex);
    if (g_first_flip.load(std::memory_order_acquire) || !g_host_ready.load()) return;
    drain_presentation();
    if (Vulkan::Frame *frame = g_presenter->PrepareBlankFrame(/*present_thread=*/true)) {
        g_presenter->Present(frame);
    }
}

// Keep a short local history even when Android rotates logcat. The heartbeat
// thread handles file I/O, never the render thread or the onPause callback.
using History = std::array<std::array<char, 448>, 48>;
History g_history{};
std::mutex g_history_mutex;
size_t g_history_count{};
std::string g_history_path, g_shader_log;
struct CompilerSample {
    uint64_t driver_ns{}, spirv_ns{};
    uint32_t graphics{}, spirv{};
    void Read() {
        ps4_vk_pipeline_cache_stats(&driver_ns, &graphics, &spirv_ns, &spirv);
    }
};
CompilerSample g_previous;
std::atomic<bool> g_cache_snapshot{};

void save_frame_history() {
    static size_t saved = 0;
    size_t count;
    History snapshot;
    {
        std::lock_guard lk(g_history_mutex);
        count = g_history_count;
        if (count == saved) return;
        snapshot = g_history;
    }
    const auto tmp = g_history_path + ".tmp";
    if (FILE* fp = std::fopen(tmp.c_str(), "w")) {
        for (size_t i = count - std::min(count, snapshot.size()); i < count; ++i) {
            std::fprintf(fp, "%s\n", snapshot[i % snapshot.size()].data());
        }
        const bool ok = !std::ferror(fp);
        if (std::fclose(fp) == 0 && ok && std::rename(tmp.c_str(), g_history_path.c_str()) == 0)
            saved = count;
    }
}

// M1d observability (AGENTS.md §7.4.2): a heartbeat that names which pipeline froze when
// the guest stops flipping (HOME-cycle stall forensics). Logs only on change or when the
// flip counter is idle for >2 s while the host is ready.
void m1c_heartbeat() {
    struct Snap {
        uint64_t flips, submits, draws, compute, eop, uploads, invalidates, vblanks, vo_flips;
    };
    Snap last{};
    int idle_rounds = 0;
    while (g_host_ready.load(std::memory_order_acquire) && g_window_open.load()) {
        SDL_Delay(2000);
        if (ps4_android_lifecycle_is_background()) save_frame_history();
        if (g_cache_snapshot.exchange(false)) {
            if (!AndroidShaders::Log(g_shader_log, "pause", AndroidShaders::startup))
                M1C_ALWAYS("cache diagnostics: pause write failed");
        }
        Snap s{g_flips.load(),        g_submits.load(),
               g_draw_packets.load(), g_compute_submits.load(),
               g_eop_wakes.load(),    g_texture_uploads.load(),
               g_cpu_invalidates.load(), ps4_videoout_debug_vblanks(),
               ps4_videoout_debug_flipcount()};
        // Progress = the game's own GPU/flip counters only. vblanks/vo_flips are context:
        // the vblank thread ticks forever and would mask a game-side stall.
        const bool changed = memcmp(&s, &last, offsetof(Snap, vblanks)) != 0;
        if (changed) {
            idle_rounds = 0;
            last = s;
        } else {
            idle_rounds++;
        }
        // A paused display intentionally stops delivering flips.
        if (ps4_android_lifecycle_is_background()) {
            idle_rounds = 0;
            continue;
        }
        // Report a stall once the counters have been idle for >= 6 s (3 rounds).
        if (idle_rounds == 3) {
            M1C_ALWAYS("STALL flips=%llu submits=%llu draws=%llu compute=%llu eop=%llu "
                       "uploads=%llu inv=%llu vblanks=%llu vo_flips=%llu bg=%d (idle 6s+)",
                       (unsigned long long)s.flips, (unsigned long long)s.submits,
                       (unsigned long long)s.draws, (unsigned long long)s.compute,
                       (unsigned long long)s.eop, (unsigned long long)s.uploads,
                       (unsigned long long)s.invalidates, (unsigned long long)s.vblanks,
                       (unsigned long long)s.vo_flips, ps4_android_lifecycle_is_background());
        } else if (idle_rounds > 3 && (idle_rounds % 15) == 0) {
            M1C_ALWAYS("STALL still idle %llus (flips=%llu submits=%llu vblanks=%llu "
                       "vo_flips=%llu)",
                       (unsigned long long)idle_rounds * 2ull, (unsigned long long)s.flips,
                       (unsigned long long)s.submits, (unsigned long long)s.vblanks,
                       (unsigned long long)s.vo_flips);
        }
    }
}

} // namespace

extern "C" JNIEXPORT jlong JNICALL
Java_dev_wie_ps4recomp_MainActivity_nativeShaderWarmup(JNIEnv*, jclass) {
    return AndroidShaders::startup.progress.load(std::memory_order_relaxed);
}

// Totals since the previous sample, including work on compiler threads.
// These durations can overlap frame execution and are not GPU stall times.
extern "C" void m1c_note_present_window(const char* stats) {
    std::lock_guard lk(g_history_mutex);
    CompilerSample now;
    now.Read();
    auto& row = g_history[g_history_count++ % g_history.size()];
    std::snprintf(row.data(), row.size(),
                  "[PRESENT] flip=%llu scene=%d mult=%u rate=%d %s "
                  "spv=%u emit_ms=%.3f gfx=%u driver_ms=%.3f time=%lld",
                  (unsigned long long)g_flips.load(), g_scene_state.load(), ps4_vblank_speed(),
                  g_guest_flip_rate.load(), stats, now.spirv - g_previous.spirv,
                  (now.spirv_ns - g_previous.spirv_ns) / 1e6, now.graphics - g_previous.graphics,
                  (now.driver_ns - g_previous.driver_ns) / 1e6, (long long)std::time(nullptr));
    g_previous = now;
    __android_log_print(ANDROID_LOG_INFO, kTag, "%s", row.data());
}

extern "C" void m1c_note_texture_upload(void) { g_texture_uploads.fetch_add(1); }
extern "C" uint64_t m1c_current_flip(void) { return g_flips.load(std::memory_order_relaxed); }
extern "C" int ps4_android_get_scene_state(void) {
    return g_scene_state.load(std::memory_order_relaxed);
}

// Strong override of the weak runtime hook (ps4_videodec.c / ps4_vdeccore.c / ps4_font.c /
// ps4_direct_mem.c). Without host-side write-watch faults on Android, CPU-written textures
// such as MediaCodec NV12 video frames must explicitly invalidate the GPU texture/buffer cache
// on Liverpool's worker thread so every decoded frame re-uploads cleanly.
extern "C" void ps4_gnm_notify_cpu_write(uint64_t addr, uint64_t size) {
    if (!g_host_ready.load(std::memory_order_acquire) || !g_liverpool || !g_presenter) return;
    if (size == 0 || !guest_range_ok(addr, size)) return;
    ensure_gpu_mapped();
    const uint64_t n = g_cpu_invalidates.fetch_add(1) + 1;
    if (n <= 5 || (n % 300) == 0) {
        M1C_ALWAYS("notify_cpu_write #%llu addr=0x%llx size=0x%llx",
                   (unsigned long long)n, (unsigned long long)addr, (unsigned long long)size);
    }
    if (std::this_thread::get_id() == g_liverpool->GetGpuCommandProcessorThread()) {
        g_presenter->GetRasterizer().InvalidateMemory(addr, size);
    } else {
        g_liverpool->SendCommand<true>([addr, size] {
            if (g_presenter) {
                g_presenter->GetRasterizer().InvalidateMemory(addr, size);
            }
        });
    }
}

/* ------------------------------------------------------------------ */
/* Runtime entry: window + GPU + pumped guest loop                     */
/* ------------------------------------------------------------------ */

extern "C" int m1c_guest_main(int argc, char **argv, const char *base) {
    (void)argc;
    (void)argv;
    if (!base || !*base) {
        M1C_ALWAYS("FAIL no base directory");
        return 1;
    }

    g_host_boot_t0 = std::chrono::steady_clock::now();
    // Mirrors m1b_smoke's environment contract (window_android/path_util.cpp:92-96).
    if (!std::getenv("PS4RT_UPSCALER")) setenv("PS4RT_UPSCALER", "none", 0);
    // M5/M6: optional external perf config (${base}/render_scale.txt) for clean same-APK A/B
    // testing (scale=720|900|1080, cas=0|0.25, anisotropy=0|2|4|8|16, rcas=0|1, fsr1=0|1,
    // vsync=0|1, vtx_throttle=0|1).
    {
        char cfg_path[4096];
        snprintf(cfg_path, sizeof cfg_path, "%s/render_scale.txt", base);
        if (FILE *fp = std::fopen(cfg_path, "r")) {
            char line[128];
            while (std::fgets(line, sizeof line, fp)) {
                char *p = line;
                while (*p == ' ' || *p == '\t') ++p;
                if (*p == '\0' || *p == '#' || *p == '\n' || *p == '\r') continue;
                char *nl = std::strpbrk(p, "\r\n");
                if (nl) *nl = '\0';
                if (std::strncmp(p, "scale=", 6) == 0) {
                    setenv("PS4RT_RENDER_SCALE", p + 6, 1);
                } else if (std::strncmp(p, "cas=", 4) == 0) {
                    setenv("PS4RT_CAS", p + 4, 1);
                } else if (std::strncmp(p, "anisotropy=", 11) == 0) {
                    setenv("PS4RT_ANISOTROPY", p + 11, 1);
                } else if (std::strncmp(p, "rcas=", 5) == 0) {
                    setenv("PS4RT_RCAS", p + 5, 1);
                } else if (std::strncmp(p, "fsr1=", 5) == 0) {
                    setenv("PS4RT_FSR1", p + 5, 1);
                } else if (std::strncmp(p, "vsync=", 6) == 0) {
                    setenv("PS4RT_VSYNC", p + 6, 1);
                } else if (std::strcmp(p, "shader_warmup=0") == 0 ||
                           std::strcmp(p, "shader_warmup=1") == 0) {
                    setenv("PS4RT_SHADER_WARMUP", p + 14, 1);
                } else if (std::strncmp(p, "async_present=", 14) == 0) {
                    setenv("PS4RT_ASYNC_PRESENT", p + 14, 1);
                } else if (std::strncmp(p, "vtx_throttle=", 13) == 0) {
                    setenv("PS4RT_VTX_THROTTLE", p + 13, 1);
                } else if (p[0] >= '0' && p[0] <= '9') {
                    setenv("PS4RT_RENDER_SCALE", p, 1);
                }
            }
            std::fclose(fp);
        }
    }
    // M6 Wave 1 Item 6: GPU tier adaptive defaults (overridable by render_scale.txt / env):
    //   * Adreno 725 (marble): 720p + CAS 0.25 + 8x AF
    //   * Adreno 8xx (K90):    1080p + CAS 0 + 8x AF
    const auto gpu_tier = Vulkan::DetectAndroidGpuTier();
    if (!std::getenv("PS4RT_RENDER_SCALE")) {
        char buf[16];
        snprintf(buf, sizeof buf, "%d", gpu_tier.default_scale_h);
        setenv("PS4RT_RENDER_SCALE", buf, 0);
    }
    if (!std::getenv("PS4RT_CAS")) {
        char buf[16];
        snprintf(buf, sizeof buf, "%.2f", gpu_tier.default_cas);
        setenv("PS4RT_CAS", buf, 0);
    }
    if (!std::getenv("PS4RT_ANISOTROPY")) {
        char buf[16];
        snprintf(buf, sizeof buf, "%d", gpu_tier.default_af);
        setenv("PS4RT_ANISOTROPY", buf, 0);
    }
    // Load Ps4RtSettings so rcas/fsr1/anisotropy/upscaler initialize cleanly.
    // Keep vsync=true (Fifo) by default: Turnip Mailbox renders black on marble SurfaceFlinger.
    Ps4RtSettings::Load();
    Ps4RtSettings::Get().vsync = true;
    if (const char *vs = std::getenv("PS4RT_VSYNC"); vs && vs[0]) {
        Ps4RtSettings::Get().vsync = (std::atoi(vs) != 0);
    }
    if (const char *cas_env = std::getenv("PS4RT_CAS"); cas_env && cas_env[0]) {
        const float v = static_cast<float>(std::atof(cas_env));
        Ps4RtGraphics::AndroidCasStrength.store(std::clamp(v, 0.0f, 1.0f),
                                                std::memory_order_relaxed);
    }
    M1C_ALWAYS("M6 GPU tier=%s dev='%s' (0x%x:0x%x af_cap=%d/%.1fx) -> "
               "scale=%s cas=%.2f af=%d rcas=%d fsr1=%d vsync=%d",
               gpu_tier.tier_name.c_str(), gpu_tier.device_name.c_str(), gpu_tier.vendor_id,
               gpu_tier.device_id, gpu_tier.af_supported ? 1 : 0, gpu_tier.max_af,
               std::getenv("PS4RT_RENDER_SCALE") ? std::getenv("PS4RT_RENDER_SCALE") : "1080",
               Ps4RtGraphics::AndroidCasStrength.load(std::memory_order_relaxed),
               Ps4RtSettings::Get().startup_anisotropy,
               int(Ps4RtSettings::Get().rcas.load()), int(Ps4RtSettings::Get().fsr1.load()),
               int(Ps4RtSettings::Get().vsync.load()));
    if (!std::getenv("PS4RT_GPU_USER_DIR")) {
        if (char *pref = SDL_GetPrefPath("ps4rt", "gpu")) {
            setenv("PS4RT_GPU_USER_DIR", pref, 0);
            SDL_free(pref);
        }
    }
    g_trace = getenv("M1C_TRACE") && getenv("M1C_TRACE")[0] == '1';
    M1C_ALWAYS("start base=%s trace=%d", base, g_trace ? 1 : 0);

    g_window = std::make_unique<Frontend::WindowSDL>(1080, 2400, "Moon Dwellers M1c");
    const auto ready_deadline = std::chrono::steady_clock::now() + std::chrono::seconds(15);
    while (g_window->IsOpen()) {
        void *native = SDL_GetPointerProperty(SDL_GetWindowProperties(g_window->GetSDLWindow()),
                                              SDL_PROP_WINDOW_ANDROID_WINDOW_POINTER, nullptr);
        int w = 0, h = 0;
        SDL_GetWindowSizeInPixels(g_window->GetSDLWindow(), &w, &h);
        if (native && w > 0 && h > 0) break;
        if (!g_window->PollEvents()) break;
        if (std::chrono::steady_clock::now() > ready_deadline) {
            M1C_ALWAYS("FAIL no ANativeWindow after 15s");
            return 2;
        }
        SDL_Delay(50);
    }
    if (!g_window->IsOpen()) {
        M1C_ALWAYS("FAIL window closed before ready");
        return 3;
    }
    M1C_ALWAYS("window ready");

    // ElfInfo must precede Presenter (pipeline-cache keys use GameSerial; elf_info.h:107).
    m1c_fill_elf_info();

    g_liverpool = std::make_unique<AmdGpu::Liverpool>();
    g_presenter = std::make_unique<Vulkan::Presenter>(*g_window, g_liverpool.get());
    M1C_ALWAYS("presenter constructed; caps %s",
               Vulkan::ProbeDeviceCapabilities() ? "OK (BCn=1, dynamic_rendering=1)"
                                                 : "PROBE FAILED");

    // EOP / compute-REL_MEM interrupts wake the guest's equeue waits: Liverpool signals
    // Platform::IrqC on its own worker thread, the runtime waits through
    // ps4_gnm_signal_interrupt(PS4_GNM_EVENT_*) (ps4_gnmdriver.c:955).
    static int eop_uid = 0, cmp_uid[7] = {0, 0, 0, 0, 0, 0, 0};
    Platform::IrqC::Instance()->Register(
        Platform::InterruptId::GfxEop,
        [](Platform::InterruptId) {
            g_eop_wakes.fetch_add(1);
            M1C_VERBOSE("IrqC GfxEop -> ps4_gnm_signal_interrupt(GFX_EOP) wakes=%llu",
                        (unsigned long long)g_eop_wakes.load());
            ps4_gnm_signal_interrupt(PS4_GNM_EVENT_GFX_EOP);
        },
        &eop_uid);
    for (u32 pipe = 0; pipe < 7; pipe++) {
        Platform::IrqC::Instance()->Register(
            static_cast<Platform::InterruptId>(pipe),
            [pipe](Platform::InterruptId) {
                M1C_VERBOSE("IrqC Compute%u RelMem -> signal interrupt", pipe);
                ps4_gnm_signal_interrupt(PS4_GNM_EVENT_COMPUTE0_RELMEM + pipe);
            },
            &cmp_uid[pipe]);
    }
    // Enable only the measured Turnip path by default. The optional config
    // switch allows comparison without changing render scale or VSync.
    const char* async = std::getenv("PS4RT_ASYNC_PRESENT");
    if (async ? std::atoi(async) != 0 : gpu_tier.async_present) {
        g_present_worker = std::make_unique<PresentWorker>(
            [](const PendingPresentation& job) { present_frame(job, true); });
    }
    g_history_path = std::string(base) + "/frame-times.log";
    g_shader_log = std::string(base) + "/shader-cache.log";
    if (!AndroidShaders::Log(g_shader_log, "start", AndroidShaders::startup))
        M1C_ALWAYS("cache diagnostics: startup write failed");
    g_previous.Read();
    g_host_ready.store(true);
    M1C_ALWAYS("GPU host ready; starting guest (%s)", base);
    std::thread(m1c_heartbeat).detach(); // M1d stall watchdog (AGENTS.md §7.4.2)

    const int rc = android_run_pumped(base, m1c_pump, nullptr);

    M1C_ALWAYS("guest exited rc=%d submits=%llu draws=%llu flips=%llu vo=%llu compute=%llu "
               "eop_wakes=%llu arena_binds=%llu uploads=%llu",
               rc, (unsigned long long)g_submits.load(), (unsigned long long)g_draw_packets.load(),
               (unsigned long long)g_flips.load(), (unsigned long long)g_vo_surfaces.load(),
               (unsigned long long)g_compute_submits.load(),
               (unsigned long long)g_eop_wakes.load(), (unsigned long long)g_arena_binds.load(),
               (unsigned long long)g_texture_uploads.load());

    g_host_ready.store(false);
    std::lock_guard flip_lock(g_flip_mutex);
    std::lock_guard presenter_lock(g_presenter_mutex);
    drain_presentation();
    g_present_worker.reset();
    g_presenter.reset();
    g_liverpool.reset();
    g_window.reset();
    return rc;
}

/* ------------------------------------------------------------------ */
/* Seam: ps4_gnm_metal_* (ps4_gnm_metal.h)                             */
/* ------------------------------------------------------------------ */

extern "C" int ps4_gnm_metal_init(GuestContext *ctx) {
    ensure_arena(ctx);
    M1C_VERBOSE("ps4_gnm_metal_init ctx=%p mem_base=%p", (void *)ctx,
                ctx ? (void *)ctx->mem_base : nullptr);
    return 0;
}

extern "C" int32_t ps4_gnm_metal_process_command_buffers(GuestContext *ctx, uint32_t count,
                                                          const uint64_t *dcb_gpu_addrs,
                                                          const uint32_t *dcb_sizes_in_bytes,
                                                          const uint64_t *ccb_gpu_addrs,
                                                          const uint32_t *ccb_sizes_in_bytes) {
    ensure_arena(ctx);
    if (!g_host_ready.load(std::memory_order_acquire) || !g_liverpool) {
        M1C_ALWAYS("submit while GPU host not ready: count=%u (dropped)", count);
        return 0;
    }
    uint64_t draws = 0;
    for (uint32_t i = 0; i < count; i++) {
        const uint64_t dcb_addr = dcb_gpu_addrs ? dcb_gpu_addrs[i] : 0;
        const uint32_t dcb_bytes = dcb_sizes_in_bytes ? dcb_sizes_in_bytes[i] : 0;
        const uint64_t ccb_addr = ccb_gpu_addrs ? ccb_gpu_addrs[i] : 0;
        const uint32_t ccb_bytes = ccb_sizes_in_bytes ? ccb_sizes_in_bytes[i] : 0;
        std::span<const u32> dcb{};
        std::span<const u32> ccb{};
        if (dcb_bytes && guest_range_ok(dcb_addr, dcb_bytes)) {
            // docs/13 §3 #1: HOST span, never the guest value.
            dcb = {reinterpret_cast<const u32*>(Core::MemoryManager::HostPtr(dcb_addr)), dcb_bytes / 4};
            draws += count_draw_packets(dcb.data(), static_cast<uint32_t>(dcb.size()));
        } else if (dcb_bytes) {
            M1C_ALWAYS("DCB[%u] addr=0x%llx size=%u OUT OF ARENA - skipped", i,
                       (unsigned long long)dcb_addr, dcb_bytes);
        }
        if (ccb_bytes && guest_range_ok(ccb_addr, ccb_bytes)) {
            ccb = {reinterpret_cast<const u32*>(Core::MemoryManager::HostPtr(ccb_addr)), ccb_bytes / 4};
        }
        g_liverpool->SubmitGfx(dcb, ccb);
        const uint64_t n = g_submits.fetch_add(1) + 1;
        if (n <= 10 || (n % 600) == 0) {
            M1C_ALWAYS("SubmitGfx #%llu i=%u dcb=0x%llx/%uB ccb=0x%llx/%uB draws=%llu",
                       (unsigned long long)n, i, (unsigned long long)dcb_addr, dcb_bytes,
                       (unsigned long long)ccb_addr, ccb_bytes, (unsigned long long)draws);
        }
    }
    if (draws) g_draw_packets.fetch_add(draws);
    return 0;
}

extern "C" int32_t ps4_gnm_metal_process_compute_packets(GuestContext *ctx, const uint32_t *words,
                                                          uint32_t size_dw, uint32_t pipe_id,
                                                          uint32_t queue_slot, uint32_t *read_ptr,
                                                          uint32_t ring_size_dw,
                                                          uint32_t read_base_dw) {
    ensure_arena(ctx);
    // `words` is already a HOST pointer (ps4_gnmdriver.c:724 builds ctx->mem_base + addr).
    if (g_host_ready.load(std::memory_order_acquire) && g_liverpool && words && size_dw) {
        const u32 vqid = queue_slot + 1; // runtime queue_slot is 0-based; Liverpool is 1-based
        if (vqid < AmdGpu::Liverpool::NumTotalQueues) {
            g_liverpool->SubmitAsc(vqid, {words, size_dw});
            const uint64_t n = g_compute_submits.fetch_add(1) + 1;
            if (n <= 10 || (n % 600) == 0) {
                M1C_ALWAYS("SubmitAsc #%llu vqid=%u pipe=%u dw=%u", (unsigned long long)n, vqid,
                           pipe_id, size_dw);
            }
        } else {
            M1C_ALWAYS("compute vqid=%u out of range (slot=%u) - ignored", vqid, queue_slot);
        }
    }
    // Consume the ring segment like the null backend so producer accounting stays honest.
    if (read_ptr && ring_size_dw) *read_ptr = (read_base_dw + size_dw) % ring_size_dw;
    return 0;
}

extern "C" void ps4_gnm_metal_reset_compute_queue(uint32_t queue_slot) {
    M1C_VERBOSE("reset_compute_queue slot=%u", queue_slot);
}

extern "C" void ps4_vk_scene_metrics_flip(uint32_t *out_depth_draws,
                                          uint32_t *out_mrt_draws,
                                          uint32_t *out_battle_ps_draws);

extern "C" int ps4_gnm_metal_present(GuestContext *ctx, uint64_t addr, uint32_t width,
                                      uint32_t height, uint32_t pitch, uint32_t tiling_mode,
                                      uint32_t pixel_format, void (*on_reached)(void *),
                                      void (*on_done)(void *), void *arg) {
    std::lock_guard flip_lock(g_flip_mutex);
    ensure_arena(ctx);
    if (!g_host_ready.load(std::memory_order_acquire) || !g_presenter || !g_window ||
        !g_window->IsOpen() || !guest_range_ok(addr, 1)) {
        M1C_ALWAYS("flip rejected (host_ready=%d addr=0x%llx %ux%u) -> CPU present path",
                   g_host_ready.load() ? 1 : 0, (unsigned long long)addr, width, height);
        return 0;
    }

    const auto flip_enter_t = std::chrono::steady_clock::now();
    // Backpressure before touching the next flip, including fast-forward,
    // background handling and frame statistics. No queued frames to drop.
    {
        std::lock_guard lk(g_presenter_mutex);
        drain_presentation();
    }
    const auto prior_wait = std::chrono::steady_clock::now() - flip_enter_t;
    const bool first = !g_first_flip.exchange(true);
    const uint64_t n = g_flips.fetch_add(1) + 1;

    // M6 calibrated scene classifier (lock-free, Schmitt-trigger hysteresis per flip, CUSA04712):
    //   * videodec active OR draws < 45               -> 0 (Logos / Black / CG / Title)
    //   * dd==0 && md==0 (UI tables/previews, 365-1057 draws) -> 1 (1x, never triggers battle skip)
    //   * !videodec && dd>=28 && md>=28 && (battle_ps>=4 || dd>=55 || draws>=460)
    //     -> 2 (3D Battle Cutscene, incl. 1v1 135..209 draws & multi-unit 509..624)
    {
        static uint64_t s_prev_draws = 0;
        static int s_cand_state = 0;
        static int s_cand_frames = 0;
        uint32_t frame_dd = 0, frame_md = 0, frame_bps = 0;
        ps4_vk_scene_metrics_flip(&frame_dd, &frame_md, &frame_bps);
        const uint64_t total_draws = g_draw_packets.load(std::memory_order_relaxed);
        const uint64_t frame_draws = (total_draws >= s_prev_draws) ? (total_draws - s_prev_draws) : 0;
        s_prev_draws = total_draws;
        const bool vdec = ps4_h264_is_video_active && (ps4_h264_is_video_active() != 0);
        const int cur = g_scene_state.load(std::memory_order_relaxed);
        const bool battle_enter =
            (frame_dd >= 28 && frame_md >= 28 &&
             (frame_bps >= 4 || frame_dd >= 55 || frame_draws >= 460));
        const bool battle_stay =
            (frame_dd >= 20 && frame_md >= 20 &&
             (frame_bps >= 2 || frame_dd >= 42 || frame_draws >= 360));
        int raw;
        if (vdec || frame_draws < 45) {
            raw = 0;
        } else if (cur == 2) {
            raw = battle_stay ? 2 : 1;
        } else {
            raw = battle_enter ? 2 : 1;
        }
        if (raw == cur) {
            s_cand_frames = 0;
        } else if (raw == s_cand_state) {
            s_cand_frames++;
            const int need = (raw == 0 && vdec) ? 5
                           : (raw == 0)         ? 30
                           : (cur == 0)         ? 8
                           : (raw == 2)         ? 6
                                                : 14;
            if (s_cand_frames >= need) {
                g_scene_state.store(raw, std::memory_order_relaxed);
                s_cand_frames = 0;
                uint64_t drv_ns = 0, cmp_ns = 0;
                uint32_t built = 0, cmps = 0;
                ps4_vk_pipeline_cache_stats(&drv_ns, &built, &cmp_ns, &cmps);
                const double boot_s = std::chrono::duration<double>(
                    std::chrono::steady_clock::now() - g_host_boot_t0).count();
                M1C_ALWAYS("SCENE %d -> %d (draws=%llu dd=%u md=%u bps=%u vdec=%d flip=%llu t=%.2fs "
                           "pipelines=%u drv=%.1fms spirv=%u/%.1fms)",
                           cur, raw, (unsigned long long)frame_draws, frame_dd, frame_md, frame_bps,
                           vdec ? 1 : 0, (unsigned long long)n, boot_s, built, drv_ns / 1e6, cmps,
                           cmp_ns / 1e6);
            }
        } else {
            s_cand_state = raw;
            s_cand_frames = 1;
        }
    }
    if (first || n <= 10 || n == 60 || n == 180 || (n % 300) == 0) {
        if (first) {
            const double boot_s = std::chrono::duration<double>(
                std::chrono::steady_clock::now() - g_host_boot_t0).count();
            uint64_t drv_ns = 0, cmp_ns = 0;
            uint32_t built = 0, cmps = 0;
            ps4_vk_pipeline_cache_stats(&drv_ns, &built, &cmp_ns, &cmps);
            M1C_ALWAYS("M6_STARTUP first_flip_t=%.3fs pipelines=%u drv=%.1fms spirv=%u/%.1fms",
                       boot_s, built, drv_ns / 1e6, cmps, cmp_ns / 1e6);
        }
        if (first || n == 60) {
            const auto &cb0 = g_liverpool->regs.color_buffers[0];
            M1C_ALWAYS("cb0 diag flip #%llu addr=0x%llx fmt=%u num=%u comp_swap=%u",
                       (unsigned long long)n, (unsigned long long)cb0.Address(),
                       (unsigned)cb0.info.format, (unsigned)cb0.info.number_type,
                       (unsigned)cb0.info.comp_swap);
        }
        M1C_ALWAYS("%s flip #%llu guest=0x%llx %ux%u pitch %u fmt 0x%x tmode %u uploads=%llu",
                   first ? "FIRST" : "", (unsigned long long)n, (unsigned long long)addr, width,
                   height, pitch, pixel_format, tiling_mode,
                   (unsigned long long)g_texture_uploads.load());
    }

    // M1d lifecycle: backgrounded = the Android surface is dead (HOME -> SurfaceView
    // BufferQueue destroyed). Emulate a PAUSED DISPLAY instead of completing the flip
    // instantly: the game's render/pacing handshake (a completion-counter spin in
    // guest fn_0x8bcc40 + game-mutex/condvar handshakes, per the SIGUSR2 thread map,
    // artifacts 20261214-m1d) desyncs when flips complete ahead of the vsync clock and
    // wedges permanently after resume. Block the guest's flip thread here - exactly a
    // vsync that does not arrive while the display is paused - then fall through to the
    // normal present path, whose swapchain work copy self-heals the dead surface.
    if (ps4_android_lifecycle_is_background()) {
        static std::atomic<uint64_t> s_paused_flips{0};
        const uint64_t pn = s_paused_flips.fetch_add(1) + 1;
        if (pn <= 5 || (pn % 300) == 0) {
            M1C_ALWAYS("flip #%llu PAUSED (backgrounded) - holding at the seam for foreground",
                       (unsigned long long)n);
        }
        // Drop the swapchain surface NOW, while the ANativeWindow is still alive
        // (onPause -> this seam is reached within a frame; surfaceDestroyed comes at
        // onStop). A zombie VkSurfaceKHR destroyed after window death corrupts the
        // driver heap (Scudo corrupted-chunk abort, tombstone 20261214-m1d).
        {
            std::lock_guard lk(g_presenter_mutex);
            g_presenter->DropSwapchainSurface();
        }
        while (ps4_android_lifecycle_is_background() && g_window_open.load() && g_host_ready.load()) {
            SDL_Delay(50);
        }
        if (!g_window_open.load() || !g_host_ready.load()) {
            M1C_ALWAYS("flip #%llu abandoned (window closed while backgrounded)",
                       (unsigned long long)n);
            return 0;
        }
        M1C_ALWAYS("flip #%llu resumed after background (normal present path)",
                   (unsigned long long)n);
    }

    // M4 Stage2 (20261214) 2x fast-forward:
    //   * frame drop (隔帧呈现): at speed > 1 with no free presentation frame the display is
    //     behind (a 60 Hz screen can only show half of the 2x frames; marble's 120 Hz shows
    //     nearly all of them). Complete the flip WITHOUT presenting instead of blocking the
    //     guest at GetRenderFrame's free_cv - the block would drag the speed back to 1x.
    //     The drop skips only presentation; flip labels/events advance normally.
    //   * [SPEED] proof line every 120 flips: window fps over flip progress
    //     (artifacts/logs/20261214-speed-2x-proof.txt).
    static std::atomic<uint64_t> s_speed_drops{0};
    static std::atomic<uint64_t> s_prof_wait_us{0}, s_prof_prep_us{0}, s_prof_pres_us{0},
        s_prof_guest_us{0};
    static std::chrono::steady_clock::time_point s_prev_flip_end = std::chrono::steady_clock::now();
    s_prof_wait_us.fetch_add(std::chrono::duration_cast<std::chrono::microseconds>(prior_wait).count(),
                             std::memory_order_relaxed);
    if (n > 1) {
        s_prof_guest_us.fetch_add(
            (uint64_t)std::chrono::duration_cast<std::chrono::microseconds>(flip_enter_t -
                                                                            s_prev_flip_end)
                .count(),
            std::memory_order_relaxed);
    }
    if ((n % 120) == 0) {
        using namespace std::chrono;
        static steady_clock::time_point last_t = steady_clock::now();
        static uint64_t last_n = 0, last_guest_ns = 0, last_tsc = 0;
        const uint64_t guest_ns = ps4_vblank_now_ns();
        const uint64_t tsc = recomp_rdtsc();
        const steady_clock::time_point now = steady_clock::now();
        const double dt = duration<double>(now - last_t).count();
        if (!last_n) {
            // The first sample establishes the clock baseline. Drop the warm-up
            // totals too, or the first 120-flip average includes two windows.
            s_prof_guest_us.exchange(0);
            s_prof_wait_us.exchange(0);
            s_prof_prep_us.exchange(0);
            s_prof_pres_us.exchange(0);
        } else if (dt > 0.0) {
            const uint64_t wcnt = n - last_n;
            const double avg_guest = s_prof_guest_us.exchange(0) / (1000.0 * wcnt);
            const double avg_wait = s_prof_wait_us.exchange(0) / (1000.0 * wcnt);
            const double avg_prep = s_prof_prep_us.exchange(0) / (1000.0 * wcnt);
            const double avg_pres = s_prof_pres_us.exchange(0) / (1000.0 * wcnt);
            M1C_ALWAYS("[SPEED] mult=%u flips=%llu window=%llu in %.3fs = %.1f fps "
                       "(vblanks=%llu drops=%llu) [ms guest=%.1f wait=%.1f prep=%.1f pres=%.1f] "
                       "clock=%.3fx tsc=%.3fx",
                       ps4_vblank_speed(), (unsigned long long)n, (unsigned long long)wcnt, dt,
                       (double)wcnt / dt, (unsigned long long)ps4_videoout_debug_vblanks(),
                       (unsigned long long)s_speed_drops.load(), avg_guest, avg_wait, avg_prep,
                       avg_pres, (guest_ns - last_guest_ns) / (1e9 * dt),
                       (tsc - last_tsc) / (RECOMP_TSC_FREQ * dt));
        }
        last_t = now;
        last_n = n;
        last_guest_ns = guest_ns;
        last_tsc = tsc;
    }
    if (n > 8 && ps4_vblank_speed() > 1 && (((n & 1u) == 1u) || !g_presenter->HasFreeFrame())) {
        // M5 2x odd-flip pacing (隔帧呈现): MUST flush Liverpool + Rasterizer draw_scheduler so
        // the GPU still executes all guest commands & EOP signals (otherwise guest waits on EOP
        // forever!). Only PrepareFrame + Swapchain Present are skipped on odd flips.
        {
            std::lock_guard lk(g_presenter_mutex);
            g_liverpool->WaitGpuIdle();
            g_liverpool->SendCommand<true>([&] {
                g_presenter->GetRasterizer().Flush();
            });
        }
        const uint64_t d = s_speed_drops.fetch_add(1) + 1;
        if (d <= 5 || (d % 300) == 0) {
            M1C_ALWAYS("[SPEED] flip #%llu skipped present (2x pacing, flushed) drops=%llu mult=%u",
                       (unsigned long long)n, (unsigned long long)d, ps4_vblank_speed());
        }
        s_prev_flip_end = std::chrono::steady_clock::now();
        if (on_reached) on_reached(arg);
        if (on_done) on_done(arg);
        return 1;
    }

    // Ordering & Vulkan external-synchronisation contract (upstream videoout/driver.cpp:396
    // + vk_presenter.cpp:418-464): PrepareFrame mutates texture_cache and records barriers
    // into draw_scheduler.CommandBuffer(). Calling it from the guest thread while Liverpool's
    // worker is recording SubmitGfx DCBs causes concurrent mutation of the same Mesa Turnip
    // VkCommandBuffer (dual SIGSEGV inside libvulkan_freedreno.so at flip #4).
    // Wait for prior DCBs to finish, then execute RegisterVideoOutSurface + PrepareFrame on
    // Liverpool's GPU worker thread via SendCommand<true> (which also drains DrawPipe).
    //
    // Hold the lifecycle mutex through handoff. Teardown must acquire it
    // and drain the worker before dropping the surface. Neither the worker
    // nor the SendCommand lambda takes this mutex.
    Vulkan::Frame *frame = nullptr;
    {
        std::lock_guard lk(g_presenter_mutex);
        const auto t0 = std::chrono::steady_clock::now();
        g_liverpool->WaitGpuIdle();
        const auto t1 = std::chrono::steady_clock::now();

        const auto group = make_group(width, height, pitch, tiling_mode, pixel_format);
        g_liverpool->SendCommand<true>([&] {
            register_vo_surface_gpu_thread(addr, group, width, height, pitch, tiling_mode,
                                           pixel_format);
            frame = g_presenter->PrepareFrame(group, addr);
        });
        const auto t2 = std::chrono::steady_clock::now();

        if (frame) {
            const PendingPresentation job{frame, g_guest_flip_rate.load(), g_guest_flip_mode.load(),
                                          on_done, arg};
            // The command processor has reached this flip. Lock the label
            // before returning to the guest, release only via the completion.
            if (on_reached) on_reached(arg);
            if (g_present_worker && job.rate >= 0 && job.mode == PS4_FLIP_MODE_VSYNC &&
                ps4_vblank_speed() == 1 && !ps4_android_lifecycle_is_background()) {
                g_present_worker->Submit(job);
            } else {
                present_frame(job, false);
            }
        }
        const auto t3 = std::chrono::steady_clock::now();
        s_prof_wait_us.fetch_add(
            (uint64_t)std::chrono::duration_cast<std::chrono::microseconds>(t1 - t0).count(),
            std::memory_order_relaxed);
        s_prof_prep_us.fetch_add(
            (uint64_t)std::chrono::duration_cast<std::chrono::microseconds>(t2 - t1).count(),
            std::memory_order_relaxed);
        s_prof_pres_us.fetch_add(
            (uint64_t)std::chrono::duration_cast<std::chrono::microseconds>(t3 - t2).count(),
            std::memory_order_relaxed);
    }
    if (!frame) {
        s_prev_flip_end = std::chrono::steady_clock::now();
        // PrepareFrame failed (swapchain/device issue): fall back to the CPU present path
        // instead of completing a flip nobody displayed.
        g_first_flip.store(false);
        M1C_ALWAYS("PrepareFrame returned null for guest=0x%llx -> CPU present path",
                   (unsigned long long)addr);
        return 0;
    }

    s_prev_flip_end = std::chrono::steady_clock::now();
    return 1;
}

extern "C" void ps4_gnm_metal_flip_label_released(void) { M1C_VERBOSE("flip label released"); }

// M1d Stage1 (20261214): called from window_android.cpp's SDL event watch on
// SDL_EVENT_WILL_ENTER_BACKGROUND, i.e. DURING onPause while the ANativeWindow is still
// alive (surfaceDestroyed only comes ~1s later at onStop). Tears the swapchain surface
// down NOW in the only order libvulkan accepts (DropSurface: waitIdle -> destroySwapchain
// -> destroySurfaceKHR, VUID-vkDestroySurfaceKHR-surface-01266), so no later destroy path
// ever sees a surface that outlived its window (Scudo corrupted-chunk in
// DropSurface->destroySwapchainKHR, tombstone 20261214-m1d build14).
// Bounded: if a guest flip currently holds g_presenter_mutex we wait briefly for it
// (one frame), then give up and let the flip-seam fallback in ps4_gnm_metal_present drop
// it instead - both paths are pre-surfaceDestroyed because flips run at 33fps - rather
// than risk an ANR inside onPause. DropSurface is idempotent if both paths run.
extern "C" void m1c_on_will_enter_background(void) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(500);
    std::unique_lock<std::mutex> lk(g_presenter_mutex, std::try_to_lock);
    while (!lk.owns_lock() && std::chrono::steady_clock::now() < deadline) {
        SDL_Delay(10);
        lk.try_lock();
    }
    if (!lk.owns_lock() || (g_present_worker && !g_present_worker->DrainUntil(deadline))) {
        M1C_ALWAYS("bg-drop: presenter busy, leaving the drop to the flip-seam fallback");
        return;
    }
    if (!g_presenter) {
        return;
    }
    if (g_liverpool) {
        g_liverpool->WaitGpuIdle();
    }
    g_presenter->DropSwapchainSurface();
    ps4_vk_pipeline_cache_flush();
    g_cache_snapshot.store(true);
    M1C_ALWAYS("bg-drop: swapchain surface dropped + pipeline cache flushed at WILL_ENTER_BACKGROUND");
}

extern "C" void ps4_gnm_metal_destroy(void) {
    M1C_ALWAYS("ps4_gnm_metal_destroy");
    g_host_ready.store(false);
}

extern "C" void ps4_gnm_metal_wait_gpu_idle(void) {
    // Liverpool owns its worker; a full idle wait is not needed for M1c (the guest's own
    // label waits provide the ordering). Kept as a no-op like the null backend.
}

extern "C" void ps4_gnm_metal_flip_wait_stats(uint64_t *suspends, uint64_t *timeouts,
                                              uint64_t *wakes) {
    if (suspends) *suspends = 0;
    if (timeouts) *timeouts = 0;
    if (wakes) *wakes = 0;
}

extern "C" int32_t ps4_gnm_metal_debug_stall_gpu(void) { return -1; }
extern "C" int32_t ps4_gnm_metal_debug_release_gpu(void) { return -1; }

extern "C" int ps4_gnm_read_display_cpu(GuestContext *ctx, uint64_t addr, uint32_t width,
                                         uint32_t height, uint32_t pitch, uint32_t tiling_mode,
                                         uint32_t pixel_format, uint8_t *out_bgra) {
    (void)ctx;
    (void)addr;
    (void)width;
    (void)height;
    (void)pitch;
    (void)tiling_mode;
    (void)pixel_format;
    (void)out_bgra;
    return 0; // no CPU detile: the GPU flip path presents straight from the render target
}

/* ------------------------------------------------------------------ */
/* Seam: ps4_metal_screen_* (ps4_metal_screen.h)                       */
/* ------------------------------------------------------------------ */

extern "C" int ps4_metal_screen_init(int width, int height, const char *title) {
    M1C_ALWAYS("screen init %dx%d (%s): window/presenter already own the surface", width, height,
               title ? title : "PS4Recomp");
    return 0;
}

extern "C" int ps4_metal_screen_present_frame(const void *pixels, size_t pitch, int width,
                                               int height) {
    // Only reachable when ps4_gnm_metal_present returned 0 (GPU path down). A raw guest
    // buffer cannot be blitted without an upload path — surface it instead of hiding it.
    static std::atomic<uint64_t> s_cpu_presents{0};
    const uint64_t n = s_cpu_presents.fetch_add(1) + 1;
    M1C_ALWAYS("CPU present_frame #%llu pixels=%p pitch=%zu %dx%d (GPU flip path unavailable)",
               (unsigned long long)n, pixels, pitch, width, height);
    return 0;
}

extern "C" void ps4_metal_screen_set_gamma(float gamma) { (void)gamma; }
extern "C" void ps4_metal_screen_set_guest_flip_rate(int flip_rate) {
    if (g_guest_flip_rate.exchange(flip_rate) != flip_rate)
        M1C_ALWAYS("VideoOut requested flip rate=%d", flip_rate);
}
extern "C" void ps4_metal_screen_set_guest_flip_mode(int flip_mode) {
    if (g_guest_flip_mode.exchange(flip_mode) != flip_mode)
        M1C_ALWAYS("VideoOut requested flip mode=%d", flip_mode);
}
extern "C" void ps4_metal_screen_set_hold_depth(int display_buffers) { (void)display_buffers; }
extern "C" void ps4_metal_screen_destroy(void) {
    // recomp_free_runtime destroys VideoOut and its equeues immediately after
    // this hook. No worker callback may retain their guest pointers past it.
    g_host_ready.store(false);
    std::lock_guard flip_lock(g_flip_mutex);
    std::lock_guard presenter_lock(g_presenter_mutex);
    drain_presentation();
    M1C_ALWAYS("screen destroy");
}
