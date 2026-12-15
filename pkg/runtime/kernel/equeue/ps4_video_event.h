// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef PS4_VIDEO_EVENT_H
#define PS4_VIDEO_EVENT_H

#include <stdint.h>

// VideoOut stores a timestamp fragment and a saturating count of *unread*
// events below the latest vblank sequence number or flip argument.
static inline uint64_t ps4_video_event_pack(uint64_t payload, uint64_t tsc, uint64_t delta) {
    return (payload << 16) | ((delta > 15 ? 15 : delta) << 12) | (tsc & 0xfff);
}

static inline uint32_t ps4_video_event_count(uint64_t data) {
    return (data >> 12) & 0xf;
}

// EV_CLEAR zeros pending on delivery. Each subscriber has its own accumulator.
static inline uint64_t ps4_video_event_merge(uint64_t pending, uint64_t incoming) {
    return ps4_video_event_pack(incoming >> 16, incoming,
                                ps4_video_event_count(pending) + ps4_video_event_count(incoming));
}

#endif
