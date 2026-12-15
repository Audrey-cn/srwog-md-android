// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <algorithm>
#include <array>
#include <cstdint>

// Wall time between completed host presents, including guest work and pacing.
// These are CPU timestamps, not hardware scanout or GPU timestamps.
namespace AndroidFrames {
struct Window {
    static constexpr unsigned Count = 120;
    std::array<uint64_t, Count> intervals{};
    uint64_t previous{}, elapsed{}, acquire{}, compose{}, submit{}, present{}, gpu_wait{}, queue_lock{};
    unsigned frames{}, draws{};

    bool Add(uint64_t now, uint64_t acquire_ns, uint64_t compose_ns, uint64_t submit_ns,
             uint64_t present_ns, bool composite, uint64_t gpu_wait_ns = 0,
             uint64_t queue_lock_ns = 0) {
        if (!previous || now <= previous || now - previous >= 2000000000ULL) {
            *this = {};
            previous = now;
            return false;
        }
        const auto interval = now - previous;
        previous = now;
        intervals[frames++] = interval;
        elapsed += interval;
        acquire += acquire_ns;
        compose += compose_ns;
        submit += submit_ns;
        present += present_ns;
        gpu_wait += gpu_wait_ns;
        queue_lock += queue_lock_ns;
        draws += composite;
        return frames == Count;
    }

    uint64_t P95() {
        auto it = intervals.begin() + Count * 95 / 100 - 1;
        std::nth_element(intervals.begin(), it, intervals.end());
        return *it;
    }

    void Next() {
        const auto anchor = previous;
        *this = {};
        previous = anchor;
    }
};
} // namespace AndroidFrames
