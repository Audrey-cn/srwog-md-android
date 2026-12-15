// arm64 shim: xbyak is an x86 JIT assembler. flatten_extended_userdata_pass.cpp
// includes <xbyak/xbyak.h> at file scope but guards ALL xbyak/Xbyak usage behind
// #ifdef ARCH_X86_64 (upstream flatten_extended_userdata_pass.cpp:27..868), so on
// arm64 an empty header is sufficient and no x86 codegen is compiled.
#pragma once
#if defined(__x86_64__) || defined(_M_X64)
#include_next <xbyak/xbyak.h>
#else
/* arm64: nothing */
#endif
