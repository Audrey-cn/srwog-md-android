// Per-TU shim, force-included ONLY into shim/ps4rt_performance_probe.cpp
// (set_source_files_properties COMPILE_OPTIONS in shadps4_vk/CMakeLists.txt).
//
// Why not in ps4_posix_compat.h: fmt/chrono.h:301 declares its own
// `inline auto localtime_s(...)` portability function, so a global function-like
// `localtime_s` macro breaks every TU that includes fmt/chrono.h (build10).
//
//   localtime_s(&tm, &time) — MS CRT order; POSIX is localtime_r(time, &tm)
//   _wgetenv(L"...")       — no wide environment on POSIX; NULL lets the caller's
//                             `!requested` guard (performance_probe.cpp:557) take
//                             its "capture disabled" path
#pragma once
#include <time.h>
#include <wchar.h>

// Parse fmt/chrono.h BEFORE defining the localtime_s macro: that header declares
// its own portability function `inline auto localtime_s(...) -> null<>`
// (fmt/chrono.h:301), which a macro would corrupt. pragma once then keeps later
// fmt includes from re-entering it (build11).
#include <fmt/chrono.h>

static inline int ps4_shim_localtime_s(struct tm* tm_out, const time_t* time_in) {
    return localtime_r(time_in, tm_out) ? 0 : 1;
}
#define localtime_s(tm_ptr, time_ptr) ps4_shim_localtime_s((tm_ptr), (time_ptr))

static inline wchar_t* ps4_shim_wgetenv(const wchar_t* name) {
    (void)name;
    return NULL;
}
#define _wgetenv(name) ps4_shim_wgetenv(name)
