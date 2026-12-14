// Shared declaration of Core::Emulator for the Android port (ps4rtgpu.cpp is not
// compiled — see shadps4_vk/CMakeLists.txt). ElfInfo grants this class friend
// access (elf_info.h:18). Method body: src/elf_info_stub_android.cpp (copied from
// upstream shim/ps4rtgpu.cpp:86-95).
#pragma once
#include "common/elf_info.h"
#include "ps4rtgpu.h"

namespace Core {
class Emulator {
public:
    static void FillElfInfo(const Ps4RtGpuConfig& config);
};
} // namespace Core

#ifdef __cplusplus
extern "C" {
#endif
/// Ground-truth ElfInfo for CUSA04712 (values read from sce_sys/param.sfo and the
/// eboot ProcParam — see src/elf_info_stub_android.cpp for the evidence trail).
/// Safe to call more than once; called by m1b_smoke now and by the M1c GPU entry.
void m1c_fill_elf_info(void);
#ifdef __cplusplus
}
#endif
