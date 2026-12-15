// arm64 shim: clang's <immintrin.h> hard-errors with
//   #error "This header is only meant to be used on x86 and x64 architecture"
// on non-x86 targets. bit_array.h includes it under __AVX2__ (never set on arm64),
// but we keep a safe forward for any stray include.
#pragma once
#if defined(__x86_64__) || defined(_M_X64) || defined(__i386__)
#include_next <immintrin.h>
#else
/* nothing on arm64: no AVX code is compiled for this target */
#endif
