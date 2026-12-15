// arm64 shim: shadps4/video_core/page_manager.cpp includes <windows.h> unguarded
// (upstream page_manager.cpp:19) but uses no Win32 API in the non-_WIN32 paths.
// Every other windows.h include in the compiled set is already guarded by _WIN32.
#pragma once
#if defined(_WIN32)
#include_next <windows.h>
#else
/* POSIX build: nothing needed */
#endif
