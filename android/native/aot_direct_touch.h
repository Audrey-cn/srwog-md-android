#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Suppress Blueprint C Layer 2 direct touch while native overlays (radial wheel,
 * edge anchor, status badges) or a physical gamepad are active. */
void ps4_android_set_direct_touch_suppressed(bool suppressed);

/* Invoked by window_android.cpp TouchUp on a single-finger short non-dragged tap.
 * norm_x, norm_y are normalized [0..1] swapchain coordinates (0,0 = top-left).
 * Returns true when the tap was queued for the guest input boundary. */
bool ps4_android_direct_touch_on_tap(float norm_x, float norm_y, int win_w, int win_h);

/* Drop a queued tap when SDL cancels a gesture or loses focus. */
void ps4_android_cancel_pending_direct_touch(void);

/* Multi-step non-blocking button pulse queue (ps4_null_input.c) for small menu hops. */
void ps4_android_input_pulse_repeat(uint32_t mask, int count, uint32_t on_ms, uint32_t gap_ms);

#ifdef __cplusplus
}
#endif
