// POSIX/arm64 replacement for shadps4/common/signal_context.cpp (upstream file is
// Windows-only: <windows.h> + EXCEPTION_POINTERS::ContextRecord::Rip).
//
// Contract: Core::Signals handlers receive the `ucontext` pointer that
// shim/ps4rtgpu.cpp:349 passes to DispatchAccessViolation(ucontext, address),
// i.e. `ucontext_t*` from a POSIX SIGSEGV handler.
//
// _XOPEN_SOURCE must be set before any libc header: macOS <ucontext.h> #errors
// without it (ucontext.h:51).
//
// Evidence grade: 有依据推断 — caller shim/ps4rtgpu.cpp:349 (upstream) passes a
// ucontext; register layout from <ucontext.h>/mach/_structs.h (Xcode SDK).
// TODO(evidence): IncrementRip/GetXmmPointer have zero callers in this tree
// (grep across shadps4/) and stay stubs until a consumer appears (M1c+).

#if defined(__APPLE__) && !defined(_XOPEN_SOURCE)
#define _XOPEN_SOURCE 700
#endif

#include "common/arch.h"
#include "common/signal_context.h"

#include <cstdint>
#include <ucontext.h>

namespace Common {

void* GetXmmPointer(void* ctx, u8 index) {
    (void)ctx;
    (void)index;
    return nullptr;
}

void* GetRip(void* ctx) {
    if (!ctx) {
        return nullptr;
    }
    auto* uc = static_cast<ucontext_t*>(ctx);
#if defined(__APPLE__) && defined(ARCH_ARM64)
    // Darwin arm64: mcontext is a pointer and pc may be opaque -> accessor macro.
    return reinterpret_cast<void*>(
        __darwin_arm_thread_state64_get_pc(uc->uc_mcontext->__ss));
#elif defined(ARCH_ARM64)
    return reinterpret_cast<void*>(static_cast<uintptr_t>(uc->uc_mcontext.pc));
#elif defined(ARCH_X86_64)
    return reinterpret_cast<void*>(static_cast<uintptr_t>(uc->uc_mcontext.gregs[REG_RIP]));
#else
    return nullptr;
#endif
}

void IncrementRip(void* ctx, u64 length) {
    (void)ctx;
    (void)length;
    // No callers in this tree (see file header TODO).
}

bool IsWriteError(void* ctx) {
    if (!ctx) {
        return false;
    }
    // ARM64: the ESR (which tells read vs write) is not carried by ucontext; the
    // kernel's siginfo carries si_code but not the access type directly.
    // Conservative: return false -> page_manager routes to ReadMemory, which is
    // safe (M1a/M1b path); OnWriteFault is only reached once M1c threads the real
    // ESR through ps4rtgpu_handle_fault.
    // TODO(evidence): M1c — pass ESR_EL1 ISS.WnR from the fault handler.
    return false;
}

} // namespace Common
