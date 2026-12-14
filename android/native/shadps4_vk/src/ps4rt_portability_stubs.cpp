// Android stubs for ps4rt port-layer pieces that are Windows-only in upstream shim/.
//
// Ps4RtHud — real implementation needs shim/ps4rt_hud_hook.h (VirtualAlloc-style
//   code hooks, Win32 PAGE_*/VirtualQuery, ps4rt_hud_hook.h:24-94) plus generated
//   hud_runtime_model.h. Not ported for M1: Active()=false makes every HUD branch
//   in vk_rasterizer.cpp take its original path (e.g. vk_rasterizer.cpp:367,
//   :1254 — `Ps4RtHud::Active() && ...` short-circuits to false).
//   TODO(evidence): M1d+ — Android HUD/overlay needs a product decision.
//
// Ps4RtPng — real implementation decodes/encodes PNG via FFmpeg avcodec
//   (shim/ps4rt_png.cpp:8-155); FFmpeg is not vendored for M1 (upstream links
//   PkgConfig::FFMPEG, CMakeLists.txt:244). Load/Save return false (no pictures);
//   M1 screenshots use adb screencap (M1a/M1c evidence path).
//   TODO(evidence): M1d — if in-game save pictures are needed, vendor a minimal
//   PNG decoder (stb_image) instead of FFmpeg.
#include "ps4rt_hud_runtime.h"
#include "ps4rt_png.h"

namespace Ps4RtHud {

bool Active() {
    return false;
}

} // namespace Ps4RtHud

namespace Ps4RtPng {

bool LoadRgba(const char* path, Image& out) {
    (void)path;
    (void)out;
    return false;
}

bool SaveRgba(const char* path, int width, int height, const unsigned char* data, bool bgra) {
    (void)path;
    (void)width;
    (void)height;
    (void)data;
    (void)bgra;
    return false;
}

} // namespace Ps4RtPng

// --- Ps4RtPerfStats (shim/ps4rt_perf_stats.cpp is PDH/Windows, file:50-90) -------
#include "ps4rt_perf_stats.h"
namespace Ps4RtPerfStats {
Sample Latest() {
    return Sample{}; // fps=0, gpu/cpu_percent=-1 (Sample defaults) — HUD overlay is
                     // stubbed anyway (Visible()=false), so this is display-only.
}
} // namespace Ps4RtPerfStats

// --- Ps4RtButtonPrompts (shim/ps4rt_button_prompts.cpp is Win32 GDI, file:166-233) ---
#include "ps4rt_button_prompts.h"
namespace Ps4RtButtonPrompts {
void OnTextureRefresh(uint32_t width, uint32_t height, uint32_t pixel_format,
                      uint64_t guest_address, uint64_t guest_size,
                      VideoCore::TextureCache& tc) {
    (void)width;
    (void)height;
    (void)pixel_format;
    (void)guest_address;
    (void)guest_size;
    (void)tc; // no prompt-atlas restyle on Android M1 (input glyphs stay original)
}
void ApplyIfNeeded(VideoCore::TextureCache& tc) {
    (void)tc;
}
} // namespace Ps4RtButtonPrompts

// --- so5 diagnostic trace (SRWOGMDRecomp/src/diagnostic_trace.c is
//     QueryPerformanceCounter/Windows, file:4-23). performance_probe.cpp links
//     against these four entry points; the capture pipeline stays off.
#include <cstdint>
#include <cstring>
#include "diagnostic_trace.h" // SRWOGMDRecomp/src (add include dir in CMakeLists)
extern "C" {
void so5_diag_enable(int enabled) {
    (void)enabled;
}
void so5_diag_totals(uint64_t totals[5]) {
    if (totals) std::memset(totals, 0, sizeof(uint64_t) * 5);
}
size_t so5_diag_snapshot(So5DiagThread* out, size_t capacity, unsigned* dropped) {
    (void)out;
    (void)capacity;
    if (dropped) *dropped = 0;
    return 0;
}
const char* so5_diag_phase_name(unsigned phase) {
    (void)phase;
    return "off";
}
} // extern "C"

// --- runtime pad hooks (window_android.cpp calls them; runtime_pad.c is part of
//     the PS4Recomp C runtime which does not export these three PC-only hooks).
//     Input is not wired until M1d; no-ops keep the SDL event pump honest.
extern "C" {
void runtime_pad_refresh_keyboard(void) {}
void runtime_pad_devices_changed(void) {}
void runtime_pad_mouse_wheel(float y) {
    (void)y;
}
} // extern "C"

// --- Ps4RtLeader (shim/ps4rt_exploration_leader.cpp is QueryPerformanceCounter/
//     VirtualQuery Windows code, file:147-148/373). The leader is a PC overlay
//     feature; Cycle() no-ops so the window event pump compiles and runs.
#include "ps4rt_exploration_leader.h"
namespace Ps4RtLeader {
void Cycle(int direction, bool captured) {
    (void)direction;
    (void)captured;
}
} // namespace Ps4RtLeader
