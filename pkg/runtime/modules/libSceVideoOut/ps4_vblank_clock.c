// SPDX-License-Identifier: GPL-2.0-or-later
// Guest vblank timeline (see ps4_vblank_clock.h).
#include "ps4_vblank_clock.h"

#if defined(__APPLE__)
#include <mach/mach.h>
#include <mach/mach_time.h>
#include <mach/thread_policy.h>
#endif
#include <pthread.h>
#include <stdatomic.h>
#include <time.h>
#if !defined(__APPLE__)
#include <errno.h>
#include <sched.h>
#include <string.h>
#endif

#if defined(__APPLE__)
// libsystem caches the timebase: no system call
static mach_timebase_info_data_t timebase(void) {
    mach_timebase_info_data_t tb;
    mach_timebase_info(&tb);
    return tb;
}

static uint64_t host_now_ns(void) {
    const mach_timebase_info_data_t tb = timebase();
    return (uint64_t)((unsigned __int128)mach_absolute_time() * tb.numer / tb.denom);
}
#else
// Android/Linux: CLOCK_MONOTONIC already counts nanoseconds, so the timebase is 1:1.
static uint64_t host_now_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}
#endif

// ---------------------------------------------------------------------------
// 2x fast-forward warp (20261214): guest time advances `g_speed` wall seconds per
// guest second. guest_ns = g_warp_guest_ns + (wall_ns - g_warp_wall_ns) * g_speed,
// re-anchored on every rate switch so the guest timeline stays continuous and
// monotonic (no jump at 1<->2). The lock only guards the anchor pair; the rate is
// an atomic so hot readers of ps4_vblank_speed() stay lock-free.
// ---------------------------------------------------------------------------
static pthread_mutex_t g_warp_mu = PTHREAD_MUTEX_INITIALIZER;
static uint64_t g_warp_guest_ns = 0; // guest time at g_warp_wall_ns
static uint64_t g_warp_wall_ns = 0;  // host time of the last (re)anchor; 0 = uninitialised
static _Atomic uint32_t g_speed = 1;

static void warp_anchor_locked(uint64_t wall) {
    if (!g_warp_wall_ns) {
        g_warp_wall_ns = wall;
        g_warp_guest_ns = wall; // guest time starts equal to wall time
        return;
    }
    const uint32_t s = atomic_load_explicit(&g_speed, memory_order_relaxed);
    g_warp_guest_ns += (wall - g_warp_wall_ns) * (s ? s : 1u);
    g_warp_wall_ns = wall;
}

void ps4_vblank_set_speed(uint32_t mult) {
    if (mult < 1) mult = 1;
    if (mult > 2) mult = 2;
    pthread_mutex_lock(&g_warp_mu);
    warp_anchor_locked(host_now_ns());
    atomic_store_explicit(&g_speed, mult, memory_order_relaxed);
    pthread_mutex_unlock(&g_warp_mu);
}

uint32_t ps4_vblank_speed(void) {
    return atomic_load_explicit(&g_speed, memory_order_relaxed);
}

uint64_t ps4_vblank_now_ns(void) {
    pthread_mutex_lock(&g_warp_mu);
    const uint64_t wall = host_now_ns();
    warp_anchor_locked(wall);
    const uint32_t s = atomic_load_explicit(&g_speed, memory_order_relaxed);
    const uint64_t guest = g_warp_guest_ns + (wall - g_warp_wall_ns) * (s ? s : 1u);
    pthread_mutex_unlock(&g_warp_mu);
    return guest;
}

uint64_t ps4_vblank_epoch_ns(void) {
    static _Atomic uint64_t epoch;
    uint64_t e = atomic_load_explicit(&epoch, memory_order_acquire);
    if (e) return e;
    uint64_t expected = 0;
    const uint64_t now = ps4_vblank_now_ns();
    return atomic_compare_exchange_strong(&epoch, &expected, now) ? now : expected;
}

// Guest deadline -> wall deadline under the current warp. Returns 0 when the
// deadline already passed on the guest timeline (caller returns at once).
static uint64_t wall_deadline_for(uint64_t guest_t_ns) {
    pthread_mutex_lock(&g_warp_mu);
    const uint64_t wall = host_now_ns();
    warp_anchor_locked(wall);
    uint64_t wall_t;
    if (guest_t_ns <= g_warp_guest_ns) {
        wall_t = 0;
    } else {
        const uint32_t s = atomic_load_explicit(&g_speed, memory_order_relaxed);
        wall_t = g_warp_wall_ns + (guest_t_ns - g_warp_guest_ns) / (s ? s : 1u);
    }
    pthread_mutex_unlock(&g_warp_mu);
    return wall_t;
}

// Sleeps until the host monotonic time t_ns (already wall time). No spinning.
static void host_wait_until_ns(uint64_t t_ns) {
#if defined(__APPLE__)
    const mach_timebase_info_data_t tb = timebase();
    // rounded up: once mach time reaches it, host_now_ns() >= t_ns
    const uint64_t deadline = (uint64_t)(((unsigned __int128)t_ns * tb.denom + tb.numer - 1) / tb.numer);
    // mach_wait_until returns early when the thread is interrupted: sleep again
    while (mach_absolute_time() < deadline) mach_wait_until(deadline);
#else
    struct timespec ts = {(time_t)(t_ns / 1000000000ull), (long)(t_ns % 1000000000ull)};
    // TIMER_ABSTIME sleeps until the absolute monotonic deadline; EINTR is retried.
    int rc;
    do { rc = clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &ts, NULL); } while (rc == EINTR);
#endif
}

void ps4_vblank_wait_until_ns(uint64_t t_ns) {
    // A rate switch mid-sleep can wake this early or late; callers already absorb both
    // (the vblank thread counts missed ticks, an early wake just re-arms the deadline).
    const uint64_t wall_t = wall_deadline_for(t_ns);
    if (!wall_t) return;
    host_wait_until_ns(wall_t);
}

bool ps4_vblank_thread_realtime(void) {
#if defined(__APPLE__)
    const mach_timebase_info_data_t tb = timebase();
    const uint64_t period_ns = 1000000000ull / PS4_VBLANK_HZ;
    // the work between two ticks (a vblank post, a frame's present encoding) is far below this:
    // up to 4 ms of CPU within the first 8 ms after the wake-up, preemptible
    thread_time_constraint_policy_data_t p = {
        .period = (uint32_t)(period_ns * tb.denom / tb.numer),
        .computation = (uint32_t)(4000000ull * tb.denom / tb.numer),
        .constraint = (uint32_t)(8000000ull * tb.denom / tb.numer),
        .preemptible = 1,
    };
    return thread_policy_set(pthread_mach_thread_np(pthread_self()), THREAD_TIME_CONSTRAINT_POLICY,
                             (thread_policy_t)&p, THREAD_TIME_CONSTRAINT_POLICY_COUNT) == KERN_SUCCESS;
#else
    // Android has no time-constraint policies. Ask for FIFO priority 1; apps usually lack the
    // capability, in which case the caller's periodic deadline sleep still paces the thread.
    struct sched_param sp;
    memset(&sp, 0, sizeof sp);
    sp.sched_priority = 1;
    return pthread_setschedparam(pthread_self(), SCHED_FIFO, &sp) == 0;
#endif
}
