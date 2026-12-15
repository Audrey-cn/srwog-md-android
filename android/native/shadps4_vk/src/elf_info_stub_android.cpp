// See include/ps4rt_emulator_android.h. Body copied verbatim from upstream
// shim/ps4rtgpu.cpp:86-95 (FillElfInfo).
#include "ps4rt_emulator_android.h"

namespace Core {
void Emulator::FillElfInfo(const Ps4RtGpuConfig& config) {
    auto& info = Common::ElfInfo::Instance();
    info.initialized = true;
    info.game_serial = config.serial ? config.serial : "UNKNOWN";
    info.title = config.title ? config.title : "";
    info.app_ver = config.app_version ? config.app_version : ""; // upstream ps4rtgpu.cpp omits this
    info.sdk_ver = config.sdk_version;
    info.psf_attributes.raw = config.psf_attributes;
}
} // namespace Core

// Phase 3A-3 (总工程师): real values for CUSA04712 — all three sources are
// 已证实 (parsed 2026-12-13 from the merged PKG, scripts in agent log):
//   sce_sys/param.sfo TITLE_ID   = "CUSA04712"
//   sce_sys/param.sfo TITLE      = "超級機器人大戰OG The Moon Dwellers"
//   sce_sys/param.sfo APP_VER    = "01.01"     (v1.01 update PKG, matches merged dir)
//   sce_sys/param.sfo SYSTEM_VER = 50364416 = 0x03008000, and PUBTOOLINFO
//     "sdk_ver=03008000" — the compiled SDK (two independent sfo fields agree)
//   sce_sys/param.sfo ATTRIBUTE  = 64          (psf_attributes bitfield)
// eboot ProcParam (+0x10) reads 0x03008041 = 0x03008000 | 0x41; our runtime's
// ps4_compiled_sdk_version() (pkg/runtime .../ps4_kernel_sys.c:78) returns that
// raw word for guest syscalls. ElfInfo.sdk_ver feeds FW_* comparisons only
// (gnmdriver.cpp:2182/2870), where both values classify identically as FW_300 —
// we use the sfo-labeled sdk_ver 0x03008000.
// TODO(evidence): if a FW_* branch ever behaves oddly, re-check against the
// runtime's +0x10 raw word (0x03008041).
extern "C" void m1c_fill_elf_info(void) {
    Ps4RtGpuConfig config{};
    config.title = "\u8d85\u7d1a\u6a5f\u5668\u4eba\u5927\u6230OG The Moon Dwellers";
    config.serial = "CUSA04712";
    config.app_version = "01.01";
    config.sdk_version = 0x03008000u;
    config.psf_attributes = 64;
    Core::Emulator::FillElfInfo(config);
}
