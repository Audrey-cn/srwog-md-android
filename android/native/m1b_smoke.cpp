// M1b Phase 2 smoke on the debug device (D20: Redmi Note 12 Turbo / marble).
//
// Proves, in one run, the whole Phase 1④ + D20 chain end to end:
//   SDL window -> window-ready gate (M1a lesson: ANativeWindow only after the
//   first PIXEL_SIZE_CHANGED/SHOWN) -> Vulkan::Instance via the dual-track
//   loader (Turnip on marble) -> Vulkan::Presenter constructor (swapchain +
//   rasterizer + pipeline warm-up) -> blank frames presented in a loop.
// Evidence contract (asserted by the Phase 2 checklist):
//   logcat contains "D20 track 2 (Turnip)" + the GPU name + Instance feature log,
//   and `M1B_SMOKE: presented <N> frames` keeps incrementing with 0 crashes.
//
// Logic preservation: this entry only drives the port's own Presenter API
// (vk_presenter.h PrepareBlankFrame/Present — upstream blank/loading-frame path);
// no game logic is touched. PS4RT_UPSCALER=none keeps M1 on the original-render
// path (upscaler stubs are link-only, vk_temporal_upscaler.cpp:129).

#include <SDL3/SDL.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "m1b_smoke.h"

#include "ps4rt_emulator_android.h"

#include "sdl_window.h"

namespace Vulkan {
bool ProbeDeviceCapabilities(); // vk_platform_android.cpp (D20 evidence helper)
}
#include "video_core/amdgpu/liverpool.h"
#include "video_core/renderer_vulkan/vk_presenter.h"

namespace {

// M1a: the Android surface must not be touched before the window reports a live
// ANativeWindow and a non-zero pixel size (m1_vk_clear.c event gate).
bool WindowReady(SDL_Window* window) {
    if (!window) return false;
    void* native = SDL_GetPointerProperty(SDL_GetWindowProperties(window),
                                          SDL_PROP_WINDOW_ANDROID_WINDOW_POINTER, nullptr);
    int w = 0, h = 0;
    SDL_GetWindowSizeInPixels(window, &w, &h);
    return native != nullptr && w > 0 && h > 0;
}

} // namespace

extern "C" int m1b_smoke_main(int argc, char** argv) {
    int run_seconds = 60;
    for (int i = 1; i + 1 < argc; i++) {
        if (std::strcmp(argv[i], "--smoke-secs") == 0) {
            run_seconds = std::atoi(argv[i + 1]);
        }
    }
    if (!std::getenv("PS4RT_UPSCALER")) {
        setenv("PS4RT_UPSCALER", "none", 0); // M1: original rendering (D18 + upscaler stubs)
    }
    // shadPS4's path_util falls back to current_path()/PORTABLE_DIR when
    // PS4RT_GPU_USER_DIR is unset (path_util.cpp:92-96); an app's cwd is "/", so
    // create_directories("/user") throws filesystem_error(read-only) — crash seen
    // on marble 2026-12-13 22:34. Point it at the app-private files dir instead.
    if (!std::getenv("PS4RT_GPU_USER_DIR")) {
        if (char* pref = SDL_GetPrefPath("ps4rt", "gpu")) {
            setenv("PS4RT_GPU_USER_DIR", pref, 0);
            SDL_Log("M1B_SMOKE: PS4RT_GPU_USER_DIR=%s", pref);
            SDL_free(pref);
        }
    }
    SDL_Log("M1B_SMOKE: start secs=%d\n", run_seconds);

    Frontend::WindowSDL window(1080, 2400, "M1b smoke");
    const auto ready_deadline =
        std::chrono::steady_clock::now() + std::chrono::seconds(15);
    while (window.IsOpen() && !WindowReady(window.GetSDLWindow())) {
        if (!window.PollEvents()) break;
        if (std::chrono::steady_clock::now() > ready_deadline) {
            SDL_Log("M1B_SMOKE: FAIL no ANativeWindow after 15s\n");
            return 2;
        }
        SDL_Delay(50);
    }
    if (!window.IsOpen()) {
        SDL_Log("M1B_SMOKE: FAIL window closed before ready\n");
        return 3;
    }
    SDL_Log("M1B_SMOKE: window ready %dx%d\n", window.GetWidth(), window.GetHeight());

    // ElfInfo must be initialized before Presenter (pipeline-cache keys use
    // GameSerial — elf_info.h:107 ASSERT(initialized)). Ground truth for CUSA04712
    // from sce_sys/param.sfo (Phase 3A-3, evidence in elf_info_stub_android.cpp).
    m1c_fill_elf_info();

    // Liverpool owns the PM4 submission thread; Presenter binds itself to it
    // (vk_rasterizer.cpp:75 BindRasterizer — liverpool must be non-null).
    AmdGpu::Liverpool liverpool;
    Vulkan::Presenter presenter(window, &liverpool);
    SDL_Log("M1B_SMOKE: presenter constructed");
    // Phase 2 checklist: BCn + dynamic_rendering + apiVersion of the SELECTED loader.
    const bool caps_ok = Vulkan::ProbeDeviceCapabilities();
    SDL_Log("M1B_SMOKE: cap-probe %s", caps_ok ? "OK (BCn=1, dynamic_rendering=1)" : "FAILED");

    const auto start = std::chrono::steady_clock::now();
    unsigned long long presented = 0;
    while (window.IsOpen()) {
        const auto elapsed = std::chrono::steady_clock::now() - start;
        if (std::chrono::duration_cast<std::chrono::seconds>(elapsed).count() >= run_seconds) {
            break;
        }
        if (!window.PollEvents()) break;
        if (Vulkan::Frame* frame = presenter.PrepareBlankFrame(/*present_thread=*/true)) {
            presenter.Present(frame);
            presented++;
        }
        if (presented % 120 == 0 && presented > 0) {
            SDL_Log("M1B_SMOKE: presented %llu frames\n",
                        static_cast<unsigned long long>(presented));
                    }
        SDL_Delay(16); // ~60 Hz pump; the swapchain paces real presents
    }

    const auto total = std::chrono::duration_cast<std::chrono::milliseconds>(
                           std::chrono::steady_clock::now() - start)
                           .count();
    SDL_Log("M1B_SMOKE: presented %llu frames in %lld ms; exit clean\n",
                static_cast<unsigned long long>(presented),
                static_cast<long long>(total));
        return presented > 0 ? 0 : 4;
}
