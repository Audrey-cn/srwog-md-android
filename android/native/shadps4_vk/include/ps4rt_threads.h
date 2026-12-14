// POSIX replacement for shim/ps4rt_threads.h (upstream is Win32-only:
// GetProcessAffinityMask / GetCurrentThread / THREAD_PRIORITY_IDLE).
// Platform layer only — no game logic.
//
// Available(): std::thread::hardware_concurrency() — same fallback the upstream
// header uses when the affinity mask is unavailable (shim/ps4rt_threads.h:19-23).
// MakeBackground(): no-op for M1b; Android SCHED_IDLE/low-priority scheduling is a
// M1d performance item.
// TODO(evidence): M1d — setpriority(SCHED_BATCH/IDLE) on Android helper threads.
#pragma once

#include <algorithm>
#include <thread>

namespace Ps4RtThreads {

inline unsigned Available() {
    return std::max(1u, std::thread::hardware_concurrency());
}

inline void MakeBackground() {
    // intentionally empty on POSIX/Android (see TODO above)
}

} // namespace Ps4RtThreads
