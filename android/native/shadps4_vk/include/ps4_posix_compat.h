// Force-included (-include) into every shadps4_core TU.
//
// Why: shadps4 calls gettid() directly (vk_rasterizer.cpp:559, vk_draw_pipe.h:283,
// liverpool.cpp:107) without including the header that declares it. Linux/Windows
// builds get it transitively; macOS has no gettid() at all.
//   - Android (bionic): <unistd.h> declares pid_t gettid(void) (API 21+).
//   - macOS host: pthread_threadid_np() gives the same kernel thread id.
// gettid values are only compared for equality (GPU-thread identity), so any
// stable per-thread id is behaviourally equivalent.
#pragma once

#if defined(__APPLE__)
#include <pthread.h>
#include <stdint.h>
#include <sys/types.h>
static inline pid_t ps4_shim_gettid(void) {
    uint64_t tid = 0;
    pthread_threadid_np(NULL, &tid);
    return (pid_t)tid;
}
#define gettid() ps4_shim_gettid()
#elif defined(__ANDROID__)
#include <unistd.h>
#endif

// vk_scheduler.cpp:292 calls __builtin_ia32_pause() without including <x86intrin.h>
// (unlike vk_bind_helper.h / vk_draw_pipe.h which do). Same YIELD mapping as
// x86intrin.h in this directory; identical redefinition is harmless if both load.
#if !defined(__x86_64__) && !defined(_M_X64) && !defined(__i386__)
#ifndef __builtin_ia32_pause
#define __builtin_ia32_pause() __asm__ __volatile__("yield" ::: "memory")
#endif
#endif

// --- std::atomic_ref polyfill (NDK r28 libc++ ships NO atomic_ref: __cpp_lib_atomic_ref
// is commented out in <version>:354 and there is no __atomic/atomic_ref.h). Only the
// texture_cache.h/.cpp call sites exist (6 uses: load + fetch_or on u32). Guarded by the
// feature-test macro so Apple/desktop libc++ (which has it) is untouched.
#if defined(__cplusplus)
#include <atomic>
#include <cstddef>
#if !defined(__cpp_lib_atomic_ref)
namespace std {
template <typename T>
class atomic_ref {
public:
    static constexpr size_t required_alignment = alignof(T);

    explicit atomic_ref(T& ref) noexcept : ptr_(&ref) {}

    T load(std::memory_order order = std::memory_order_seq_cst) const noexcept {
        return __atomic_load_n(ptr_, static_cast<int>(order));
    }
    void store(T value, std::memory_order order = std::memory_order_seq_cst) const noexcept {
        __atomic_store_n(ptr_, value, static_cast<int>(order));
    }
    T fetch_or(T value, std::memory_order order = std::memory_order_seq_cst) const noexcept {
        return __atomic_fetch_or(ptr_, value, static_cast<int>(order));
    }
    T fetch_and(T value, std::memory_order order = std::memory_order_seq_cst) const noexcept {
        return __atomic_fetch_and(ptr_, value, static_cast<int>(order));
    }
    T operator=(T value) const noexcept {
        store(value);
        return value;
    }
    operator T() const noexcept {
        return load();
    }

private:
    T* ptr_;
};
} // namespace std
#endif // !__cpp_lib_atomic_ref
#endif // __cplusplus
