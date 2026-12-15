// arm64 shim for shadps4/common/decoder.h.
//
// The real header pulls <Zydis/Zydis.h> (we deliberately do not vendor Zydis —
// 总工程师 M1b 拍板: COMMON_SOURCES 删除 decoder.cpp). Its only consumer in the
// compiled set is flatten_extended_userdata_pass.cpp, whose Zydis/x86 bodies are
// guarded by #ifdef ARCH_X86_64 (upstream file:27 and :869-#else-branch), so the
// non-x86 build needs no declarations at all.
#pragma once
#if defined(__x86_64__) || defined(_M_X64)
#include_next <common/decoder.h>
#else
/* arm64: Common::Decoder is not used outside the ARCH_X86_64 region */
#endif
