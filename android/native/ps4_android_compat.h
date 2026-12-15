// Android compatibility shims for Darwin-only APIs used by the runtime.
// Included for C/C++ translation units via CMake -include (see CMakeLists.txt).
#pragma once
#if defined(__ANDROID__)
#include <pthread.h>
#include <sys/time.h>
#include <sys/uio.h>
#include <time.h>
#include <unistd.h>

static inline int ps4_android_main_np(void) {
    return gettid() == getpid() ? 1 : 0;
}

static inline int ps4_android_getname_np(pthread_t t, char *name, size_t len) {
    (void)t;
    if (name && len) name[0] = 0;
    return 0;
}

static inline int ps4_android_cond_timedwait_relative_np(pthread_cond_t *cond, pthread_mutex_t *mutex,
                                                         const struct timespec *rel) {
    struct timespec abs;
    clock_gettime(CLOCK_REALTIME, &abs);
    abs.tv_sec += rel->tv_sec;
    abs.tv_nsec += rel->tv_nsec;
    if (abs.tv_nsec >= 1000000000L) {
        abs.tv_sec++;
        abs.tv_nsec -= 1000000000L;
    }
    return pthread_cond_timedwait(cond, mutex, &abs);
}

#define pthread_main_np ps4_android_main_np
#define pthread_getname_np ps4_android_getname_np
#define pthread_cond_timedwait_relative_np ps4_android_cond_timedwait_relative_np
#endif
