// C++ shim namespace wrappers for the three libkernel functions that video_core
// references as Libraries::Kernel::* (pm4_cmds.h:346-354 GetGpuPerfCounter,
// liverpool.cpp:77 NeoMode counter pairs, image_info.cpp:84/147 alt_tile).
//
// The values come from OUR runtime's C implementations — the same ones the guest
// HLE dispatch uses (M0 evidence: hle_report unresolved:0) — so guest-visible and
// GPU-side reporting cannot drift apart:
//   sceKernelGetTscFrequency -> pkg/runtime/modules/libkernel/ps4_kernel_time.c:71
//                               (returns RECOMP_TSC_FREQ, shared with RDTSC)
//   sceKernelReadTsc         -> ps4_kernel_time.c:80 (recomp_rdtsc())
//   sceKernelIsNeoMode       -> pkg/runtime/modules/libkernel/ps4_kernel_sys.c:61
// Upstream PC build answers these from shim/ps4rtgpu.cpp:173-178 (runtime_* hooks,
// NeoMode hardcoded 0 = base PS4) — same base-PS4 semantics.
// Evidence grade: A (our runtime source + upstream shim file:line).
#include "common/types.h"

// C linkage implementations live in pkg/runtime (linked into the same .so).
extern "C" {
uint64_t sceKernelGetTscFrequency();
uint64_t sceKernelReadTsc();
int32_t sceKernelIsNeoMode();
}

namespace Libraries::Kernel {

u64 PS4_SYSV_ABI sceKernelGetTscFrequency() {
    return ::sceKernelGetTscFrequency();
}

u64 PS4_SYSV_ABI sceKernelReadTsc() {
    return ::sceKernelReadTsc();
}

s32 PS4_SYSV_ABI sceKernelIsNeoMode() {
    return ::sceKernelIsNeoMode();
}

} // namespace Libraries::Kernel
