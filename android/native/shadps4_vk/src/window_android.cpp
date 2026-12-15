// Android work copy of upstream shim/window.cpp (upstream tree stays read-only —
// AGENTS.md §1: copy to a work copy and note it here).
//
// Source: upstream/SRWOGMDRecomp/gpu/shim/window.cpp @8fae-era (same tree as
// libadrenotools pin era; file is under the SRWOGMDRecomp v1.2.4 tag).
// Deltas vs upstream (platform layer only, no game logic):
//   * LaunchDisplay/ApplyDisplayLimits: the Win32 HMONITOR + Ps4RtDisplay::Inspect
//     path (upstream window.cpp:17-47) is Windows-only (shim/ps4rt_display.h is
//     HMONITOR/MONITORINFOEXW). Android uses SDL_GetPrimaryDisplay + the desktop
//     mode for display_max_*; exclusive-mode tables are not enumerated.
//     TODO(evidence): M1d — Android display-mode enumeration if exclusive modes
//     are ever wanted on a phone.
//   * Window creation: driver "android" is accepted (upstream only accepts
//     "windows", window.cpp:104-109); window_info.type = WindowSystemType::Windows
//     means "has an SDL window" for our vk_platform_android.cpp (see its header
//     comment); render_surface stays null because the Android surface comes from
//     SDL_PROP_WINDOW_ANDROID_WINDOW_POINTER in CreateSurface.
//   * After ApplyDisplayMode the window is forced borderless-fullscreen — a phone
//     app always renders fullscreen (M1a precedent: full-screen vk-clear run).
//     Ps4RtSettings::display_mode is kept in sync so PollEvents does not re-apply
//     a mismatched mode every frame.
// Everything else (event pump, text input, size tracking, overlay hooks) is
// upstream behaviour verbatim; overlay calls resolve to the M1 no-op stubs.
//
// Deltas vs upstream (M1d lifecycle, 2026-12-14):
//   * SDL_EVENT_WILL/DID_ENTER_BACKGROUND/FOREGROUND (+ WINDOW_HIDDEN/SHOWN/
//     MINIMIZED/RESTORED) gate a "backgrounded" atomic that m1c_host.cpp uses to
//     pause Present() while the SurfaceView BufferQueue is dead (HOME -> the guest
//     thread kept flipping into a lost VkSurfaceKHR -> vk_swapchain.cpp:230 assert).
//     The gate is set from an SDL_AddEventWatch callback first (SDL_events.h: the
//     lifecycle events "must be handled in a callback set with SDL_AddEventWatch";
//     Android_OnPause may block the pump before PollEvents runs) and from
//     PollEvents as belt-and-braces.

#include "ps4rt_speed.h"
#include "ps4rt_exploration_leader.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include <SDL3/SDL.h>

#include "common/assert.h"
#include "common/logging/log.h"
#include "sdl_window.h"
#include "ps4rt_overlay.h"
#include "ps4rt_graphics.h"
#include "ps4rt_display_scale.h"
#include "../../aot_direct_touch.h"
#include "ps4rt_settings.h"
#include "ps4rt_ultrawide.h"

extern "C" void runtime_pad_refresh_keyboard(void);
extern "C" void runtime_pad_devices_changed(void);
extern "C" void runtime_pad_mouse_wheel(float y);

// M1d Stage1 (20261214): sync-safe swapchain teardown while the ANativeWindow is still
// alive (WILL_ENTER_BACKGROUND = onPause synchronous phase). Implemented in m1c_host.cpp
// (bounded try_lock on g_presenter_mutex + WaitGpuIdle + DropSwapchainSurface).
extern "C" void m1c_on_will_enter_background(void);
// M2b (20261214): AAudio stream pause/resume on the lifecycle (ps4_null_audioout.c).
extern "C" void ps4_audioout_aaudio_pause(void);
extern "C" void ps4_audioout_aaudio_resume(void);

// M1d: lifecycle gate (see file header). Readers: m1c_host.cpp (guest flip path +
// SDL pump). Writers: SDL event watch (JNI thread) and PollEvents (pump thread).
static std::atomic<bool> g_lifecycle_background{false};

extern "C" int ps4_android_lifecycle_is_background(void) {
    return g_lifecycle_background.load(std::memory_order_acquire) ? 1 : 0;
}

// M1d surface-freshness gate (m1_vk_clear.c:54-59 M1a evidence, AGENTS.md §1.5):
// SDL updates SDL_PROP_WINDOW_ANDROID_WINDOW_POINTER only in onNativeSurfaceCreated;
// reading it between surfaceDestroyed and the next Created yields a STALE ANativeWindow
// and createAndroidSurfaceKHR crashes in libgui (FORTIFY destroyed-mutex / SIGSEGV at
// 0x98). Writers: ONLY ps4_android_mark_surface_fresh/stale from MainActivity's
// SurfaceHolder.Callback (framework-serialized UI thread; see those functions). SDL
// window events must not write this flag: the same-size surface recycle delivers none of
// SHOWN/EXPOSED/PIXEL_SIZE_CHANGED (SDL_windowevents.c:126-137 suppression +
// onNativeSurfaceCreated pushes nothing - build15 black-resume proof), and late-queued
// events can re-close the gate after the fresh surface exists. Reader:
// vk_swapchain_android.cpp Create() surface rebuild. Starts true: the creation-time
// surface is fresh; only a destroy cycle creates the stale-pointer window.
static std::atomic<bool> g_surface_fresh{true};

extern "C" int ps4_android_surface_fresh(void) {
    return g_surface_fresh.load(std::memory_order_acquire) ? 1 : 0;
}

// M1d Stage1: authoritative surface-freshness writers (see the file header). Called ONLY
// from MainActivity's SurfaceHolder.Callback (android_entry.c JNI bridge) - the Android
// framework guarantees the surface is valid at surfaceCreated and dead after
// surfaceDestroyed, and both callbacks are serialized on the UI thread in that order.
// SDL window events are NOT trustworthy here (proven 20261214-m1d): onNativeSurfaceCreated
// pushes no event at all, and SDL_SendWindowEvent suppresses RESIZED/PIXEL_SIZE_CHANGED
// on an unchanged size (SDL_windowevents.c:126-137) - a same-resolution HOME round-trip
// therefore delivers NO event to re-open a gate keyed on them (black resume, build15).
extern "C" void ps4_android_mark_surface_fresh(void) {
    Ps4RtGraphics::InvalidatePresentedTouchViewport();
    g_surface_fresh.store(true, std::memory_order_release);
    std::printf("Lifecycle: surface fresh (SurfaceHolder.surfaceCreated)\n");
}

extern "C" void ps4_android_mark_surface_stale(void) {
    g_surface_fresh.store(false, std::memory_order_release);
    Ps4RtGraphics::InvalidatePresentedTouchViewport();
    std::printf("Lifecycle: surface stale (SurfaceHolder.surfaceDestroyed)\n");
}

static void note_lifecycle_event(Uint32 type) {
    // Only the APP lifecycle events drive g_lifecycle_background (the present-pause /
    // flip-seam gate). WINDOW_HIDDEN/MINIMIZED/RESTORED/SHOWN deliberately do NOT touch
    // either flag: SDL's queue can deliver them late (belt-and-braces PollEvents re-dequeue
    // after the pause-time block), and a stale MINIMIZED re-closing the fresh gate after
    // surfaceCreated re-created it is exactly the black-resume race. The SurfaceHolder
    // callbacks own g_surface_fresh completely.
    switch (type) {
    case SDL_EVENT_WILL_ENTER_BACKGROUND:
        // onPause synchronous phase - the ANativeWindow is still alive. Drop the swapchain
        // surface NOW (m1c_on_will_enter_background) instead of ~1s later when
        // surfaceDestroyed has already killed the window: a surface destroyed after its
        // window death corrupts the driver heap (Scudo corrupted-chunk, build14) and a
        // surface destroyed under a live swapchain violates VUID-...-01266 (handled
        // inside DropSurface's destroy order).
        if (!g_lifecycle_background.exchange(true, std::memory_order_acq_rel)) {
            std::printf("Lifecycle: backgrounded (Present paused)\n");
        }
        Ps4RtGraphics::InvalidatePresentedTouchViewport();
        m1c_on_will_enter_background();
        ps4_audioout_aaudio_pause(); // M2b: pause the speaker stream on background
        break;
    case SDL_EVENT_DID_ENTER_BACKGROUND:
        if (!g_lifecycle_background.exchange(true, std::memory_order_acq_rel)) {
            std::printf("Lifecycle: backgrounded (Present paused)\n");
        }
        // Idempotent belt-and-braces (WILL_ENTER_BACKGROUND normally already dropped).
        m1c_on_will_enter_background();
        ps4_audioout_aaudio_pause();
        break;
    case SDL_EVENT_WILL_ENTER_FOREGROUND:
    case SDL_EVENT_DID_ENTER_FOREGROUND:
        if (g_lifecycle_background.exchange(false, std::memory_order_acq_rel)) {
            std::printf("Lifecycle: foregrounded (waiting for fresh surface)\n");
        }
        ps4_audioout_aaudio_resume(); // M2b: restart the speaker stream on foreground
        break;
    default:
        break;
    }
}

namespace Frontend {

namespace {

// M1d: lifecycle event watch (runs on the pushing thread - the Android JNI thread
// during onPause/onResume). Atomic gates here, plus the WILL_ENTER_BACKGROUND
// swapchain teardown (m1c_on_will_enter_background - bounded, never blocks onPause
// past its budget). The Present pause/rebuild is driven by m1c_host.cpp through
// ps4_android_lifecycle_is_background() and the swapchain rebuild gate through
// ps4_android_surface_fresh().
bool SDLCALL LifecycleEventWatch(void *, SDL_Event *event) {
    note_lifecycle_event(event->type);
    return true;
}

SDL_DisplayID LaunchDisplay() {
    // Android: no per-monitor selection (upstream matches PS4RT_DISPLAY_DEVICE
    // against Win32 HMONITOR device strings).
    return SDL_GetPrimaryDisplay();
}

void ApplyDisplayLimits(SDL_DisplayID display) {
    // Android: only record the desktop bounds; mode tables stay at their defaults
    // (see file header TODO). window.cpp's upstream logic that force-falls back to
    // Windowed when the monitor has no matching mode is intentionally not ported —
    // a phone display has exactly one mode.
    const SDL_DisplayMode* desktop = SDL_GetDesktopDisplayMode(display);
    auto& settings = Ps4RtSettings::Get();
    if (desktop) {
        settings.display_max_width = desktop->w;
        settings.display_max_height = desktop->h;
    }
}
} // namespace

WindowSDL::WindowSDL(s32 width_, s32 height_, const char* title) : width{width_}, height{height_} {
    if (!SDL_InitSubSystem(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) {
        UNREACHABLE_MSG("Failed to initialize SDL video: {}", SDL_GetError());
    }
    SDL_AddEventWatch(LifecycleEventWatch, nullptr); // M1d: background/foreground gate
    runtime_pad_refresh_keyboard();
    SDL_PropertiesID props = SDL_CreateProperties();
    SDL_SetStringProperty(props, SDL_PROP_WINDOW_CREATE_TITLE_STRING, title);
    const auto display = LaunchDisplay();
    ApplyDisplayLimits(display);
    SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_X_NUMBER,
                          SDL_WINDOWPOS_CENTERED_DISPLAY(display));
    SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_Y_NUMBER,
                          SDL_WINDOWPOS_CENTERED_DISPLAY(display));
    const int output =
        std::clamp(Ps4RtSettings::Get().output_res.load(), 0, Ps4RtSettings::OutputCount - 1);
    SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_WIDTH_NUMBER,
                          Ps4RtSettings::OutputWidths[output]);
    SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_HEIGHT_NUMBER,
                          Ps4RtSettings::OutputHeights[output]);
    SDL_SetBooleanProperty(props, SDL_PROP_WINDOW_CREATE_RESIZABLE_BOOLEAN, true);
    SDL_SetBooleanProperty(props, SDL_PROP_WINDOW_CREATE_VULKAN_BOOLEAN, true);
    base_title = title;
    window = SDL_CreateWindowWithProperties(props);
    SDL_DestroyProperties(props);
    ASSERT_MSG(window, "Failed to create window: {}", SDL_GetError());

    const char* driver = SDL_GetCurrentVideoDriver();
    const SDL_PropertiesID wp = SDL_GetWindowProperties(window);
    if (driver && (!std::strcmp(driver, "android") || !std::strcmp(driver, "windows"))) {
        // "Windows" enum value = "has an SDL window" (vk_platform_android.cpp).
        window_info.type = WindowSystemType::Windows;
        window_info.render_surface = nullptr; // Android surface via SDL property
    } else {
        UNREACHABLE_MSG("Unsupported SDL video driver {}", driver ? driver : "(none)");
    }

    ApplyDisplayMode(Ps4RtSettings::Get().display_mode);
    // Android: always borderless fullscreen (phone app).
    if (!SDL_SetWindowFullscreen(window, true)) {
        LOG_WARNING(Frontend, "Fullscreen request refused: {}", SDL_GetError());
    }
    display_mode = Ps4RtGraphics::Borderless;
    Ps4RtSettings::Get().display_mode = Ps4RtGraphics::Borderless;
    // M2 Stage2 (user decision 2026-12-14): default full-bleed stretch on the 2400x1080
    // phone ("宁可轻微横向拉伸也不要左右大黑边"). The 3-way scale is reserved for the
    // settings menu; PS4RT_DISPLAY_SCALE=stretch|smart|fit16x9 overrides it live.
    {
        const char* scale_env = std::getenv("PS4RT_DISPLAY_SCALE");
        int scale = Ps4RtGraphics::Stretch;
        if (scale_env && *scale_env) {
            scale = Ps4RtGraphics::ParseDisplayScale(scale_env);
        }
        Ps4RtGraphics::DisplayScaleMode.store(scale);
        Ps4RtSettings::Get().window_stretch = true;
        std::printf("Display scale: %s (PS4RT_DISPLAY_SCALE override, default Stretch)\n",
                    Ps4RtGraphics::DisplayScaleNames[scale]);
    }
    ApplyWindowSize();

    int w = 0, h = 0;
    SDL_GetWindowSizeInPixels(window, &w, &h);
    width = w;
    height = h;
    LOG_INFO(Frontend, "Window {}x{} on {}", w, h, driver ? driver : "(none)");
}

void WindowSDL::ApplyDisplayMode(int mode) {
    ApplyDisplayLimits(SDL_GetDisplayForWindow(window));
    mode = Ps4RtSettings::Get().display_mode;
    display_mode = mode;
    if (mode == Ps4RtGraphics::Windowed) {
        SDL_SetWindowFullscreen(window, false);
    } else {
        // Borderless/fullscreen: no exclusive mode table on Android (file header).
        if (!SDL_SetWindowFullscreenMode(window, nullptr)) {
            LOG_WARNING(Frontend, "Fullscreen mode: {}", SDL_GetError());
        }
        if (!SDL_SetWindowFullscreen(window, true)) {
            LOG_WARNING(Frontend, "Fullscreen request refused: {}", SDL_GetError());
            display_mode = Ps4RtSettings::Get().display_mode = Ps4RtGraphics::Windowed;
            SDL_SetWindowFullscreen(window, false);
        }
    }
    fullscreen_output = Ps4RtSettings::Get().output_res;
    SDL_SyncWindow(window);
    std::printf("Window: %s\n", Ps4RtGraphics::DisplayModeNames[display_mode]);
}

WindowSDL::~WindowSDL() {
    SDL_RemoveEventWatch(LifecycleEventWatch, nullptr); // M1d (SDL3 renamed SDL_DelEventWatch)
    SDL_DestroyWindow(window);
}

void WindowSDL::ApplyWindowSize() {
    const int output =
        std::clamp(Ps4RtSettings::Get().output_res.load(), 0, Ps4RtSettings::OutputCount - 1);
    if (!size_selection.Changed(display_mode, output)) return;
    const int wanted_w = Ps4RtSettings::OutputWidths[output];
    const int wanted_h = Ps4RtSettings::OutputHeights[output];
    if (!Ps4RtWindow::ResizeClientPixels(window, wanted_w, wanted_h)) {
        LOG_WARNING(Frontend, "Window size request failed: {}", SDL_GetError());
    }
    int w = 0, h = 0;
    SDL_GetWindowSizeInPixels(window, &w, &h);
    width = w;
    height = h;
    std::printf("Window: requested client %dx%d pixels, actual %dx%d\n", wanted_w, wanted_h, w,
                h);
}

void WindowSDL::BeginTextInput(const std::string& initial, const std::string& prompt) {
    std::scoped_lock lock{text_mutex};
    text = initial;
    text_prompt = prompt;
    text_state = 0;
    text_requested = true;
}

int WindowSDL::PollTextInput(std::string& out) {
    std::scoped_lock lock{text_mutex};
    out = text;
    return text_state;
}

void WindowSDL::UpdateTextTitle() {
    const std::string title =
        text_active ? base_title + " — " + text_prompt + ": " + text + "_  (Enter = OK, Esc = cancel)"
                    : base_title;
    SDL_SetWindowTitle(window, title.c_str());
    Ps4RtOverlay::SetTextEntry(text_active, text_prompt, text);
}

extern "C" void ps4_android_input_set_buttons(uint32_t mask, int down);
extern "C" void ps4_android_input_pulse_buttons(uint32_t mask, uint32_t duration_ms);

// M3 手势灵敏度倍率：设置卡三档 (0=低 1=中 2=高) 通过 ps4_android_set_gesture_sensitivity
// 写入；作用于捏合/横扫/单指拖曳的步距阈值（越大越迟钝）。
float ps4rt_gesture_step_mult = 1.0f;

// ===========================================================================
// M2a intuitive gesture layer (2026-12-14, user spec) - replaces the M1c 4-zone
// touch. Full-screen gestures, no on-screen D-pad:
//   * single-finger tap (<250ms, <slop)      -> CIRCLE  confirm / dialogue next
//   * two-finger tap (simultaneous, no drag)  -> CROSS   cancel / back
//   * single-finger drag                      -> UP/DOWN/LEFT/RIGHT pulses every
//     48dp of dominant-axis travel (finger direction = cursor direction)
//   * single-finger hold >400ms               -> CIRCLE auto-repeat = fast-forward
//     (dialogue skip / battle-animation speed-up)
//
// Button evidence (A grade, 2026-12-14 marble recon + live A/B):
//   * the game's own guide: "O:決定  X:返回" (SELECT-SCENARIO / SELECT-MODE screens)
//   * KEYCODE_Z (CIRCLE only) confirmed START -> SELECT-SCENARIO on device
//   * live A/B on dialogue: 5 rapid CIRCLE presses advanced several lines;
//     5 rapid CROSS presses advanced ZERO lines (X is dead in dialogue - the earlier
//     "X advances" impression was the box's AUTO-advance timer). The hold-based
//     fast-forward therefore repeats CIRCLE, not CROSS (evidence-driven correction
//     of the initial hold-CROSS design).
// CUSA04712 HK/zh confirm = O (CIRCLE), cancel = X (CROSS): strict separation,
// never both in one pulse (the old mapping pressed 0x2000|0x4000 together).
// ===========================================================================
namespace {
namespace PadMap {
constexpr uint32_t kL3 = 0x0002u, kR3 = 0x0004u, kOptions = 0x0008u;
constexpr uint32_t kUp = 0x0010u, kRight = 0x0020u, kDown = 0x0040u, kLeft = 0x0080u;
constexpr uint32_t kL2 = 0x0100u, kR2 = 0x0200u, kL1 = 0x0400u, kR1 = 0x0800u;
constexpr uint32_t kTriangle = 0x1000u, kCircle = 0x2000u, kCross = 0x4000u, kSquare = 0x8000u;
} // namespace PadMap

constexpr int kMaxTouches = 8;
constexpr float kTapSlopPx = 40.0f;
constexpr uint64_t kTapUs = 250 * 1000ull;
constexpr uint64_t kLongPressUs = 400 * 1000ull;
constexpr uint64_t kRepeatUs = 150 * 1000ull;
constexpr uint32_t kPulseMs = 110;
constexpr float kStepDp = 48.0f;

struct TouchPoint {
    int64_t id = -1;
    bool active = false;
    bool dragged = false;
    bool long_press = false;
    float sx = 0, sy = 0;    // start (normalized)
    float lx = 0, ly = 0;    // last (normalized)
    float acc_x = 0, acc_y = 0; // px accumulated since the last direction step
    uint64_t down_us = 0;
    uint64_t repeat_us = 0;
};
TouchPoint g_touches[kMaxTouches];
int g_active_count = 0;
int g_group_taps = 0;          // taps in the current simultaneous-touch group
bool g_group_dragged = false;  // any drag in the group cancels the tap decision

// M3 (2026-12-14) Blueprint C 双指手势：
//   * 双指捏合/展开 -> 战棋大地图镜头缩放 (L2 / R2)
//   * 双指左右轻扫 -> 切换未行动机体 / 菜单左右翻页 (L1 / R1)
// 以两指间距与两指中点水平位移累计，跨过阈值各发一个脉冲（与单指拖曳 48dp 步距同思路）。
float g_pinch_prev_dist = -1.0f;   // 上一次两指间距（归一化），<0 = 未初始化
float g_pinch_acc = 0.0f;          // 累计间距变化（px）
float g_swipe_prev_cx = 0.0f;      // 上一次两指中点 x（归一化）
float g_swipe_acc_x = 0.0f;        // 累计中点水平位移（px）
bool g_two_finger = false;         // 本组当前是否恰好两指（避免 3 指误触发）
constexpr float kPinchStepPx = 46.0f;   // 每累计 46px 间距变化 -> 一次 L2/R2
constexpr float kSwipeStepPx = 60.0f;   // 每累计 60px 中点平移 -> 一次 L1/R1

// 两指几何：返回当前所有激活点的个数/间距/中点。
int TwoFingerGeometry(float* dist, float* cx, float* cy) {
    const TouchPoint* pts[2] = {nullptr, nullptr};
    int n = 0;
    for (const auto& t : g_touches) {
        if (t.active && n < 2) pts[n++] = &t;
    }
    if (n != 2) return n;
    *dist = std::hypot(pts[0]->lx - pts[1]->lx, pts[0]->ly - pts[1]->ly);
    *cx = (pts[0]->lx + pts[1]->lx) * 0.5f;
    *cy = (pts[0]->ly + pts[1]->ly) * 0.5f;
    return 2;
}

void TwoFingerReset() {
    g_pinch_prev_dist = -1.0f;
    g_pinch_acc = 0.0f;
    g_swipe_acc_x = 0.0f;
    g_two_finger = false;
}

uint64_t TouchNowUs() {
    return (uint64_t)std::chrono::duration_cast<std::chrono::microseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

TouchPoint* TouchSlot(int64_t id, bool alloc) {
    for (auto& t : g_touches) {
        if (t.active && t.id == id) return &t;
    }
    if (!alloc) return nullptr;
    for (auto& t : g_touches) {
        if (!t.active) {
            t = TouchPoint{};
            t.id = id;
            return &t;
        }
    }
    return nullptr;
}

void TouchDown(int64_t id, float x, float y) {
    if (g_active_count == 0) {
        g_group_taps = 0;
        g_group_dragged = false;
        TwoFingerReset();
    }
    TouchPoint* t = TouchSlot(id, true);
    if (!t) return;
    t->active = true;
    t->dragged = false;
    t->long_press = false;
    t->sx = t->lx = x;
    t->sy = t->ly = y;
    t->acc_x = t->acc_y = 0.0f;
    t->down_us = TouchNowUs();
    t->repeat_us = t->down_us + kLongPressUs;
    ++g_active_count;
}

void TouchMotion(int64_t id, float x, float y, float win_w, float win_h, float dp_scale) {
    TouchPoint* t = TouchSlot(id, false);
    if (!t || !t->active) return;
    const float dx_px = (x - t->lx) * win_w;
    const float dy_px = (y - t->ly) * win_h;
    t->lx = x;
    t->ly = y;

    // M3 双指手势优先：捏合缩放 (L2/R2) 与双指横扫 (L1/R1)。两指时不再走单指方向步进。
    {
        float dist = 0, cx = 0, cy = 0;
        const int n = TwoFingerGeometry(&dist, &cx, &cy);
        if (n == 2) {
            g_two_finger = true;
            // 双指手势一旦参与就不再是「轻点」：标记拖动，避免 TouchUp 误判成
            // g_group_taps>=2 -> 双指轻点 = 取消 (CROSS)。
            t->dragged = true;
            g_group_dragged = true;
            if (g_pinch_prev_dist < 0.0f) {
                g_pinch_prev_dist = dist;
                g_swipe_prev_cx = cx;
                return;
            }
            // 捏合/展开：间距增 = R2（放大），间距减 = L2（缩小）
            g_pinch_acc += (dist - g_pinch_prev_dist) * win_w;
            g_pinch_prev_dist = dist;
            const float pstep = kPinchStepPx * (dp_scale > 0.1f ? dp_scale : 2.75f) *
                               ps4rt_gesture_step_mult;
            while (std::fabs(g_pinch_acc) >= pstep) {
                const bool zoom_in = g_pinch_acc > 0;
                g_pinch_acc += zoom_in ? -pstep : pstep;
                ps4_android_input_pulse_buttons(zoom_in ? PadMap::kR2 : PadMap::kL2, kPulseMs);
            }
            // 双指横扫：两指中点平移 = L1/R1（切换未行动机体 / 菜单翻页）
            g_swipe_acc_x += (cx - g_swipe_prev_cx) * win_w;
            g_swipe_prev_cx = cx;
            const float sstep = kSwipeStepPx * (dp_scale > 0.1f ? dp_scale : 2.75f) *
                               ps4rt_gesture_step_mult;
            while (std::fabs(g_swipe_acc_x) >= sstep) {
                const bool next = g_swipe_acc_x > 0;
                g_swipe_acc_x += next ? -sstep : sstep;
                ps4_android_input_pulse_buttons(next ? PadMap::kR1 : PadMap::kL1, kPulseMs);
            }
            return; // 双指期间不做单指方向步进/长按快进
        }
        if (n > 2) {
            TwoFingerReset();
            return;
        }
    }

    const float moved_px = std::hypot((x - t->sx) * win_w, (y - t->sy) * win_h);
    if (moved_px > kTapSlopPx) {
        t->dragged = true;
        g_group_dragged = true;
    }
    if (t->long_press || !t->dragged) return; // hold = fast-forward only; taps never emit directions
    // "手指往哪划，光标往哪走": every kStepDp of dominant-axis travel pulses one step.
    const float step = kStepDp * (dp_scale > 0.1f ? dp_scale : 2.75f) *
                       ps4rt_gesture_step_mult;
    t->acc_x += dx_px;
    t->acc_y += dy_px;
    while (std::fabs(t->acc_x) >= step || std::fabs(t->acc_y) >= step) {
        if (std::fabs(t->acc_x) >= std::fabs(t->acc_y)) {
            const bool right = t->acc_x > 0;
            t->acc_x += right ? -step : step;
            ps4_android_input_pulse_buttons(right ? PadMap::kRight : PadMap::kLeft, kPulseMs);
        } else {
            const bool down = t->acc_y > 0;
            t->acc_y += down ? -step : step;
            ps4_android_input_pulse_buttons(down ? PadMap::kDown : PadMap::kUp, kPulseMs);
        }
    }
}

void TouchCancelAll() {
    for (auto& touch : g_touches) touch = TouchPoint{};
    g_active_count = 0;
    g_group_taps = 0;
    g_group_dragged = false;
    TwoFingerReset();
    ps4_android_cancel_pending_direct_touch();
}

void TouchUp(int64_t id, int win_w, int win_h) {
    TouchPoint* t = TouchSlot(id, false);
    if (!t || !t->active) return;
    t->active = false;
    --g_active_count;
    const uint64_t held_us = TouchNowUs() - t->down_us;
    const bool is_tap = !t->dragged && !t->long_press && held_us <= kTapUs;
    const float tap_x = t->lx;
    const float tap_y = t->ly;
    if (is_tap) ++g_group_taps;
    if (g_active_count == 0) {
        // Group finished: one decision for the simultaneous-touch group.
        if (!g_group_dragged) {
            if (g_group_taps >= 2) {
                ps4_android_input_pulse_buttons(PadMap::kCross, kPulseMs); // 双指轻点 = 取消/返回
            } else if (g_group_taps == 1) {
                if (!ps4_android_direct_touch_on_tap(tap_x, tap_y, win_w, win_h)) {
                    ps4_android_input_pulse_buttons(PadMap::kCircle, kPulseMs); // 单指轻点 = 确认/次へ
                }
            }
        }
        g_group_taps = 0;
        g_group_dragged = false;
        TwoFingerReset();
    }
}

// Called every pump tick: arms the >400ms hold and emits the fast-forward repeats
// (a stationary finger produces no SDL motion events, so the timer lives here).
// Repeats CIRCLE (the proven dialogue-advance key - see the header note), ~5/s.
void TouchTick() {
    const uint64_t now = TouchNowUs();
    for (auto& t : g_touches) {
        if (!t.active) continue;
        if (!t.dragged && !t.long_press && now - t.down_us >= kLongPressUs) {
            t.long_press = true;
            t.repeat_us = now + kRepeatUs;
            ps4_android_input_pulse_buttons(PadMap::kCircle, kPulseMs); // first fast-forward tick
        }
        if (t.long_press && now >= t.repeat_us) {
            t.repeat_us = now + kRepeatUs;
            ps4_android_input_pulse_buttons(PadMap::kCircle, kPulseMs);
        }
    }
}

// SDL gamepad (positional mapping, ps4_pad_map.h "position" layout) -> ScePad bits so a
// physical BT/USB pad actually drives the guest (the old path only fed keyboard/touch).
uint32_t GamepadButtonMask(SDL_GamepadButton b) {
    switch (b) {
    case SDL_GAMEPAD_BUTTON_SOUTH: return PadMap::kCross;     // bottom
    case SDL_GAMEPAD_BUTTON_EAST: return PadMap::kCircle;     // right
    case SDL_GAMEPAD_BUTTON_WEST: return PadMap::kSquare;     // left
    case SDL_GAMEPAD_BUTTON_NORTH: return PadMap::kTriangle;  // top
    case SDL_GAMEPAD_BUTTON_DPAD_UP: return PadMap::kUp;
    case SDL_GAMEPAD_BUTTON_DPAD_DOWN: return PadMap::kDown;
    case SDL_GAMEPAD_BUTTON_DPAD_LEFT: return PadMap::kLeft;
    case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: return PadMap::kRight;
    case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER: return PadMap::kL1;
    case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: return PadMap::kR1;
    case SDL_GAMEPAD_BUTTON_LEFT_STICK: return PadMap::kL3;
    case SDL_GAMEPAD_BUTTON_RIGHT_STICK: return PadMap::kR3;
    case SDL_GAMEPAD_BUTTON_START: return PadMap::kOptions;
    case SDL_GAMEPAD_BUTTON_TOUCHPAD: return PadMap::kOptions; // PS pad touch click = extra options
    default: return 0u;
    }
}
} // namespace

// ---------------------------------------------------------------------------
// M3 (2026-12-14) JNI 桥（android_entry.c -> MainActivity 设置卡）：
//   * 画面比例三档实时热切换 -> Ps4RtGraphics::DisplayScaleMode
//     (ps4rt_display_scale.h: Stretch=0 / SmartStretch=1 / Fit16x9=2)，"live on the
//     next frame"，vk_presenter_android.cpp SelectDisplayBlit 逐帧消费。
//   * 手势灵敏度 -> 缩放双指捏合/横扫与单指拖曳的步距阈值。
// ---------------------------------------------------------------------------
extern "C" void ps4_android_set_display_scale(int scale) {
    if (scale < 0 || scale >= Ps4RtGraphics::DisplayScaleCount) return;
    Ps4RtGraphics::DisplayScaleMode.store(scale);
    LOG_INFO(Render, "DisplayScaleMode -> {} ({})", scale,
             Ps4RtGraphics::DisplayScaleKeys[size_t(scale)]);
}

extern "C" void ps4_android_set_gesture_sensitivity(int level) {
    // 0=低 1=中 2=高：倍率作用于捏合/横扫/拖曳步距（越大越迟钝=步距越大）。
    ps4rt_gesture_step_mult = level <= 0 ? 1.35f : (level == 1 ? 1.0f : 0.72f);
    LOG_INFO(Render, "gesture sensitivity level={} step_mult={}", level, ps4rt_gesture_step_mult);
}

bool WindowSDL::PollEvents() {
    {
        std::scoped_lock lock{text_mutex};
        if (text_requested) {
            text_requested = false;
            text_active = true;
            SDL_StartTextInput(window);
            UpdateTextTitle();
        }
    }
    if (!text_active) {
        Ps4RtOverlay::UpdateTextInput(window);
    }
    if (const int mode = Ps4RtSettings::Get().display_mode; mode != display_mode ||
            (mode == Ps4RtGraphics::Fullscreen &&
             Ps4RtSettings::Get().output_res != fullscreen_output)) {
        ApplyDisplayMode(mode);
    }
    ApplyWindowSize();
    Ps4RtOverlay::UpdateCursor(window);
    SDL_Event event;
    const auto map_sdl_key_to_ps4 = [](SDL_Keycode k) -> uint32_t {
        switch (k) {
        case SDLK_RETURN:
        case SDLK_KP_ENTER: return 0x0008u | 0x2000u | 0x4000u; // OPTIONS + CIRCLE + CROSS
        case SDLK_SPACE:    return 0x2000u | 0x4000u;           // CIRCLE + CROSS
        case SDLK_Z:        return 0x2000u;                     // CIRCLE
        case SDLK_X:        return 0x4000u;                     // CROSS
        case SDLK_A:        return 0x8000u;                     // SQUARE
        case SDLK_S:        return 0x1000u;                     // TRIANGLE
        case SDLK_TAB:
        case SDLK_ESCAPE:   return 0x0008u;                     // OPTIONS
        case SDLK_UP:       return 0x0010u;                     // UP
        case SDLK_RIGHT:    return 0x0020u;                     // RIGHT
        case SDLK_DOWN:     return 0x0040u;                     // DOWN
        case SDLK_LEFT:     return 0x0080u;                     // LEFT
        default:            return 0u;
        }
    };
    while (SDL_PollEvent(&event)) {
        if (event.type == SDL_EVENT_KEY_DOWN || event.type == SDL_EVENT_KEY_UP) {
            if (const uint32_t m = map_sdl_key_to_ps4(event.key.key)) {
                if (event.type == SDL_EVENT_KEY_DOWN) {
                    ps4_android_input_set_buttons(m, 1);
                    ps4_android_input_pulse_buttons(m, 150);
                } else {
                    ps4_android_input_set_buttons(m, 0);
                }
            }
        } else if (event.type == SDL_EVENT_FINGER_DOWN) {
            // M2a gesture layer (see the TouchPoint block above): tap/drag/hold/multi-tap.
            TouchDown(event.tfinger.fingerID, event.tfinger.x, event.tfinger.y);
        } else if (event.type == SDL_EVENT_FINGER_MOTION) {
            int ww = 1, wh = 1;
            SDL_GetWindowSizeInPixels(window, &ww, &wh);
            TouchMotion(event.tfinger.fingerID, event.tfinger.x, event.tfinger.y, (float)ww,
                        (float)wh, SDL_GetWindowDisplayScale(window));
        } else if (event.type == SDL_EVENT_FINGER_CANCELED ||
                   event.type == SDL_EVENT_WINDOW_FOCUS_LOST ||
                   event.type == SDL_EVENT_WILL_ENTER_BACKGROUND ||
                   event.type == SDL_EVENT_DID_ENTER_BACKGROUND) {
            TouchCancelAll();
        } else if (event.type == SDL_EVENT_FINGER_UP) {
            int ww = width, wh = height;
            SDL_GetWindowSizeInPixels(window, &ww, &wh);
            TouchUp(event.tfinger.fingerID, ww, wh);
        }
        // M2a physical gamepad -> guest pad (was un-wired: only keyboard/touch injected).
        if (event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN || event.type == SDL_EVENT_GAMEPAD_BUTTON_UP) {
            if (const uint32_t m = GamepadButtonMask((SDL_GamepadButton)event.gbutton.button)) {
                ps4_android_input_set_buttons(m, event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN);
            }
        } else if (event.type == SDL_EVENT_GAMEPAD_AXIS_MOTION) {
            const float v = event.gaxis.value / 32767.0f; // -1..1
            if (event.gaxis.axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER)
                ps4_android_input_set_buttons(PadMap::kL2, v > 0.5f);
            else if (event.gaxis.axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER)
                ps4_android_input_set_buttons(PadMap::kR2, v > 0.5f);
        }
        if (event.type == SDL_EVENT_GAMEPAD_ADDED || event.type == SDL_EVENT_GAMEPAD_REMOVED)
            runtime_pad_devices_changed();
        Ps4RtSpeed::Handle(event, text_active || Ps4RtOverlay::CapturesInput());
        const bool leader_captured =
            text_active || Ps4RtOverlay::CapturesInput() ||
            !(SDL_GetWindowFlags(window) & SDL_WINDOW_INPUT_FOCUS);
        if (leader_captured || event.type == SDL_EVENT_WINDOW_FOCUS_LOST)
            Ps4RtLeader::Cycle(0, true);
        else if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat) {
            if (event.key.key == SDLK_O)
                Ps4RtLeader::Cycle(-1, false);
            else if (event.key.key == SDLK_P)
                Ps4RtLeader::Cycle(1, false);
        }
        if (text_active && (event.type == SDL_EVENT_TEXT_INPUT ||
                            event.type == SDL_EVENT_KEY_DOWN)) {
            std::scoped_lock lock{text_mutex};
            if (event.type == SDL_EVENT_TEXT_INPUT) {
                text += event.text.text;
            } else if (event.key.key == SDLK_BACKSPACE && !text.empty()) {
                size_t cut = text.size() - 1;
                while (cut > 0 && (static_cast<unsigned char>(text[cut]) & 0xC0) == 0x80) --cut;
                text.erase(cut);
            } else if (event.key.key == SDLK_RETURN || event.key.key == SDLK_KP_ENTER ||
                       event.key.key == SDLK_ESCAPE) {
                text_state = event.key.key == SDLK_ESCAPE ? 2 : 1;
                text_active = false;
                SDL_StopTextInput(window);
            }
            UpdateTextTitle();
            continue;
        }
        if (text_active && event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN &&
            (event.gbutton.button == SDL_GAMEPAD_BUTTON_SOUTH ||
             event.gbutton.button == SDL_GAMEPAD_BUTTON_EAST)) {
            std::scoped_lock lock{text_mutex};
            text_state = event.gbutton.button == SDL_GAMEPAD_BUTTON_SOUTH ? 1 : 2;
            text_active = false;
            SDL_StopTextInput(window);
            UpdateTextTitle();
            continue;
        }
        if (Ps4RtOverlay::HandleEvent(event)) {
            continue;
        }
        note_lifecycle_event(event.type); // M1d: belt-and-braces on LifecycleEventWatch
        switch (event.type) {
        case SDL_EVENT_WINDOW_DISPLAY_CHANGED:
        case SDL_EVENT_DISPLAY_CURRENT_MODE_CHANGED:
        case SDL_EVENT_DISPLAY_DESKTOP_MODE_CHANGED:
            ApplyDisplayLimits(SDL_GetDisplayForWindow(window));
            break;
        case SDL_EVENT_KEYMAP_CHANGED:
            runtime_pad_refresh_keyboard();
            break;
        case SDL_EVENT_MOUSE_WHEEL:
            runtime_pad_mouse_wheel(event.wheel.y);
            break;
        case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
        case SDL_EVENT_WINDOW_RESIZED: {
            int w = 0, h = 0;
            SDL_GetWindowSizeInPixels(window, &w, &h);
            width = w;
            height = h;
            break;
        }
        case SDL_EVENT_QUIT:
        case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
            is_open = false;
            break;
        default:
            break;
        }
    }
    TouchTick(); // M2a: long-press fast-forward repeats (no SDL events while a finger rests)
    if (Ps4RtOverlay::CapturesInput()) Ps4RtSpeed::Reset();
    Ps4RtOverlay::UpdateCursor(window);
    return is_open;
}

} // namespace Frontend
