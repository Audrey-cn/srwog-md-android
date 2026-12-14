// Android/host (arm64) compatibility shim for the x86 intrinsics headers that the
// shadPS4 core includes unconditionally (vk_bind_helper.h, vk_draw_pipe.h, rdtsc.h).
// Evidence: on Apple/NDK arm64, clang's own <x86intrin.h> pulls ia32intrin.h which
// fails with "use of undeclared identifier '__builtin_ia32_readeflags_u32'" etc.
// On x86_64 we forward to the real header so no behaviour changes there.
#pragma once

#if defined(__x86_64__) || defined(_M_X64) || defined(__i386__)
#include_next <x86intrin.h>
#else

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// TSC substitute: generic timer counter (same source rdtsc.h uses for ARCH_ARM64).
static inline unsigned long long __rdtsc(void) {
#if defined(__aarch64__)
    unsigned long long val;
    __asm__ __volatile__("isb\n\t"
                         "mrs %0, cntvct_el0\n\t"
                         "isb"
                         : "=r"(val)::"memory");
    return val;
#else
    return 0;
#endif
}

static inline void _mm_lfence(void) { __asm__ __volatile__("dmb ish" ::: "memory"); }
static inline void _mm_mfence(void) { __asm__ __volatile__("dmb ish" ::: "memory"); }
static inline void _mm_sfence(void) { __asm__ __volatile__("dmb ish" ::: "memory"); }
static inline void _mm_pause(void) { __asm__ __volatile__("yield" ::: "memory"); }

#ifdef __cplusplus
}
#endif

// vk_bind_helper.h / vk_draw_pipe.h / vk_scheduler.cpp call this builtin directly.
// "pause" on arm64 maps to YIELD (spin-loop hint), matching the x86 semantics used here.
#define __builtin_ia32_pause() __asm__ __volatile__("yield" ::: "memory")

#endif // x86
