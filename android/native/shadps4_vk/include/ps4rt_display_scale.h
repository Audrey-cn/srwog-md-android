// SPDX-License-Identifier: GPL-2.0-or-later
//
// M2 Stage2 display scaling (2026-12-14) - Android work-copy side, NOT a shadow of
// shim/ps4rt_graphics.h. A same-named shadow would be included twice in one TU:
// shim/ps4rt_settings.h's `#include "ps4rt_graphics.h"` resolves relative to shim/ and
// picks the upstream copy, while the work copies pick the shadow -> redefinition errors
// (build19). This separate header keeps the upstream ps4rt_graphics.h untouched and the
// new API lives in the same namespace so the work copies read naturally.
//
// Why this exists: upstream Ps4RtGraphics::StretchWindow() is `mode == Windowed &&
// requested`; Android forces Borderless (window_android.cpp), so every Android present
// took the letterbox Fit blit (black side bars on 2400x1080 - build15 pixel sampling).
// The M2 user decision (2026-12-14) is default full-bleed stretch ("宁可轻微横向拉伸
// 也不要左右大黑边"), with a reserved 3-way for the future settings-menu one-click
// switch: Stretch / SmartStretch (<=12% aspect distortion) / Fit16x9.
//
// Consumers: shadps4_vk/src/vk_presenter_android.cpp (blit dispatch) and
// shadps4_vk/src/window_android.cpp (PS4RT_DISPLAY_SCALE env init).
// TODO(evidence): persist DisplayScaleMode to ps4rt.ini together with the menu landing.
#pragma once

#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <mutex>
#include <string_view>

namespace Ps4RtGraphics {

/// Reserved 3-way display scaling (live on the next frame).
enum DisplayScale : int { Stretch = 0, SmartStretch = 1, Fit16x9 = 2, DisplayScaleCount };
inline constexpr std::array<std::string_view, DisplayScaleCount> DisplayScaleKeys = {
    "stretch", "smart", "fit16x9"};
inline constexpr std::array<const char*, DisplayScaleCount> DisplayScaleNames = {
    "Stretch", "SmartStretch", "Fit16x9"};
/// Cap on aspect distortion for SmartStretch (0.12 = 12%, the M2 Stage2 spec).
inline constexpr float MaxStretchDistortion = 0.12f;

namespace detail {
template <typename T, std::size_t N>
constexpr int ScaleIndexOf(const std::array<T, N>& values, const T& value, int fallback) {
    for (std::size_t i = 0; i < N; ++i) {
        if (values[i] == value) return int(i);
    }
    return fallback;
}
} // namespace detail

inline int ParseDisplayScale(std::string_view text) {
    return detail::ScaleIndexOf(DisplayScaleKeys, text, Stretch);
}

/// Live display scale; written by window_android.cpp's PS4RT_DISPLAY_SCALE env hook
/// (stretch|smart|fit16x9) and later by the settings menu.
inline std::atomic<int> DisplayScaleMode{Stretch};

/// M6 Wave 1: lightweight single-pass CAS strength fused into pp_pass (0.0 = off,
/// 0.20..0.30 = mild sharpening to compensate 720p -> 2400x1080 softness without halos).
inline std::atomic<float> AndroidCasStrength{0.0f};

/// Which present blit the current display scale asks for (the presenter work copy's
/// single dispatch point).
enum BlitKind : int { BlitStretch = 0, BlitSmartStretch = 1, BlitFit = 2 };
inline BlitKind SelectDisplayBlit(int scale) {
    switch (scale) {
    case SmartStretch:
        return BlitSmartStretch;
    case Fit16x9:
        return BlitFit;
    case Stretch:
    default:
        return BlitStretch;
    }
}

/// Geometry of the last successful presentation, using the exact integer blit destination.
struct PresentedTouchViewport {
    int left{}, top{}, right{}, bottom{}, width{}, height{};

    bool Valid() const {
        return width > 0 && height > 0 && left >= 0 && top >= 0 &&
               right > left && bottom > top && right <= width && bottom <= height;
    }
    bool operator==(const PresentedTouchViewport& other) const {
        return left == other.left && top == other.top && right == other.right &&
               bottom == other.bottom && width == other.width && height == other.height;
    }

    bool Unproject(float nx, float ny, int window_width, int window_height,
                   float& gx, float& gy) const {
        if (!Valid() || window_width != width || window_height != height ||
            !std::isfinite(nx) || !std::isfinite(ny)) return false;
        const float x = nx * width;
        const float y = ny * height;
        if (x < left || x >= right || y < top || y >= bottom) return false;
        gx = (x - left) / (right - left);
        gy = (y - top) / (bottom - top);
        return true;
    }
};

struct PresentedTouchState {
    PresentedTouchViewport viewport{};
    std::uint64_t revision{};
};

inline std::mutex PresentedTouchMutex;
inline PresentedTouchState PresentedTouchSnapshot;

inline void PublishPresentedTouchViewport(PresentedTouchViewport viewport) {
    std::scoped_lock lock{PresentedTouchMutex};
    if (!(PresentedTouchSnapshot.viewport == viewport)) {
        PresentedTouchSnapshot.viewport = viewport;
        ++PresentedTouchSnapshot.revision;
    }
}

inline void InvalidatePresentedTouchViewport() {
    PublishPresentedTouchViewport({});
}

inline PresentedTouchState ReadPresentedTouchViewport() {
    std::scoped_lock lock{PresentedTouchMutex};
    return PresentedTouchSnapshot;
}

} // namespace Ps4RtGraphics
