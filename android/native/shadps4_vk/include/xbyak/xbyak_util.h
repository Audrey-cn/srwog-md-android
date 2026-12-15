// arm64 shim, see xbyak.h in this directory.
#pragma once
#if defined(__x86_64__) || defined(_M_X64)
#include_next <xbyak/xbyak_util.h>
#else
/* arm64: nothing */
#endif
