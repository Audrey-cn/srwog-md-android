// POSIX replacement for shadps4/common/thread.cpp (upstream file is Win32-only:
// SetThreadPriority / CreateWaitableTimerExW / SetThreadDescription / power
// throttling, thread.cpp:28-137). Platform layer only — no game logic.
//
// Semantics mapping (AGENTS.md §1.5.1: upstream Windows behaviour preserved where
// POSIX has an equivalent; deviations logged here):
//   SetCurrentThreadRealtime  -> best-effort SCHED_FIFO; falls back silently when
//                                unprivileged (Android apps normally get EPERM).
//                                TODO(evidence): M1d — verify on K90 whether the app
//                                cgroup allows RT scheduling.
//   SetCurrentThreadPriority  -> setpriority() nice values; process-wide on some
//                                libcs, per-tid on Linux/bionic.
//   AccurateSleep             -> nanosleep loop; EINTR restarts unless interruptible
//                                (Windows: WaitForSingleObjectEx(alertable)).
//   SetCurrentThreadName      -> pthread_setname_np (16-byte limit on Linux, errors
//                                ignored); SetThreadName(other) is a no-op on macOS.
//   GetCurrentThreadName      -> pthread_getname_np.

#include <cerrno>
#include <chrono>
#include <cstring>
#include <string>
#include <thread>

#include <pthread.h>
#include <sched.h>
#include <sys/resource.h>
#include <time.h>
#include <unistd.h>

#include "common/logging/log.h"
#include "common/thread.h"

namespace Common {

void SetCurrentThreadRealtime(const std::chrono::nanoseconds period_ns) {
    (void)period_ns;
    sched_param param{.sched_priority = 40};
    // Unprivileged (expected on stock Android): falls through silently and the
    // presentation thread stays at normal priority. Not fatal for M1a/M1b.
    // TODO(evidence): M1d — probe whether the K90 app cgroup allows SCHED_FIFO.
    (void)pthread_setschedparam(pthread_self(), SCHED_FIFO, &param);
}

void SetCurrentThreadPriority(ThreadPriority new_priority) {
    int nice_value = 0;
    switch (new_priority) {
    case ThreadPriority::Low:
        nice_value = 10;
        break;
    case ThreadPriority::Normal:
        nice_value = 0;
        break;
    case ThreadPriority::High:
        nice_value = -5;
        break;
    case ThreadPriority::VeryHigh:
        nice_value = -10;
        break;
    case ThreadPriority::Critical:
        nice_value = -15;
        break;
    default:
        nice_value = 0;
        break;
    }
    // pid 0 = calling thread on Linux/bionic (setpriority operates on the tid).
    (void)setpriority(PRIO_PROCESS, 0, nice_value);
}

bool AccurateSleep(const std::chrono::nanoseconds duration, std::chrono::nanoseconds* remaining,
                   const bool interruptible) {
    const auto begin_sleep = std::chrono::steady_clock::now();

    if (duration.count() <= 0) {
        sched_yield();
        if (remaining) {
            *remaining = std::chrono::nanoseconds(0);
        }
        return true;
    }

    timespec req{static_cast<time_t>(duration.count() / 1'000'000'000),
                 static_cast<long>(duration.count() % 1'000'000'000)};
    timespec rem{};

    while (nanosleep(&req, &rem) != 0) {
        if (errno != EINTR) {
            break;
        }
        if (interruptible) {
            if (remaining) {
                const auto slept = std::chrono::steady_clock::now() - begin_sleep;
                const auto slept_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(slept);
                *remaining = duration > slept_ns ? duration - slept_ns
                                                 : std::chrono::nanoseconds(0);
            }
            return false;
        }
        req = rem;
    }

    if (remaining) {
        *remaining = std::chrono::nanoseconds(0);
    }
    return true;
}

void SetCurrentThreadName(const char* name) {
    if (!name) {
        return;
    }
#if defined(__APPLE__)
    (void)pthread_setname_np(name); // 63-char limit, errors ignored
#else
    (void)pthread_setname_np(pthread_self(), name); // 16-char limit on Linux
#endif
}

void SetThreadName(void* thread, const char* name) {
    if (!thread || !name) {
        return;
    }
#if defined(__APPLE__)
    // macOS can only name the calling thread; other-thread naming is unsupported.
    (void)thread;
    (void)name;
#else
    (void)pthread_setname_np(reinterpret_cast<pthread_t>(thread), name);
#endif
}

AccurateTimer::AccurateTimer(std::chrono::nanoseconds target_interval)
    : target_interval(target_interval) {}

void AccurateTimer::Start() {
    const auto begin_sleep = std::chrono::steady_clock::now();
    if (total_wait.count() > 0) {
        AccurateSleep(total_wait, nullptr, false);
    }
    start_time = std::chrono::steady_clock::now();
    total_wait -= std::chrono::duration_cast<std::chrono::nanoseconds>(start_time - begin_sleep);
}

void AccurateTimer::End() {
    auto now = std::chrono::steady_clock::now();
    total_wait +=
        target_interval - std::chrono::duration_cast<std::chrono::nanoseconds>(now - start_time);
}

std::string GetCurrentThreadName() {
    char buffer[256] = {};
#if defined(__APPLE__)
    if (pthread_getname_np(pthread_self(), buffer, sizeof(buffer)) != 0 || buffer[0] == '\0') {
        return "<unknown name>";
    }
#else
    if (pthread_getname_np(pthread_self(), buffer, sizeof(buffer)) != 0 || buffer[0] == '\0') {
        return "<unknown name>";
    }
#endif
    return std::string{buffer};
}

} // namespace Common
