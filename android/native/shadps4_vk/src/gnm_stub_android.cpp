// sceGnmGetGpuCoreClockFrequency — upstream definition lives in
// shadps4/core/libraries/gnmdriver/gnmdriver.cpp:945-949, which we do not compile
// (gnmdriver is the PS4 GNM driver library, outside the video_core/shader_recompiler
// scope of shadps4_vk). Value copied verbatim from upstream so the perf-counter
// conversion in pm4_cmds.h:346-354 (GetGpuPerfCounter) keeps upstream semantics:
//   base PS4    -> 800'000'000
//   Neo (Pro)   -> 911'000'000
// sceKernelIsNeoMode() returns 0 (base PS4) from shim/ps4rtgpu.cpp:178, so the
// effective value here is 800 MHz — same as upstream PC build.
// Evidence: 上游 file:line（已证实，源码原文）。

#include "common/logging/log.h"

namespace Libraries::GnmDriver {

u32 PS4_SYSV_ABI sceGnmGetGpuCoreClockFrequency() {
    LOG_TRACE(Lib_GnmDriver, "called (android stub, mirrors upstream gnmdriver.cpp:945)");
    // On console this uses an ioctl check, but we assume it is equal to just checking for neo mode.
    return 800'000'000;
}

} // namespace Libraries::GnmDriver
