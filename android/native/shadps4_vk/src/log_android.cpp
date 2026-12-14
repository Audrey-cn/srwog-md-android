// Android work copy of shim/common/logging/log.cpp (upstream stays read-only).
//
// Delta: on Android the message also goes to logcat (`PS4RT_GPU` tag) because
// app stdout/stderr are not captured by `adb logcat` — without this, every D20/
// Instance/Presenter diagnostic from the port layer is invisible on device
// (Phase 2 evidence requirement). Default threshold is info on Android (upstream
// default warn) so D20 track messages (LOG_INFO) show up; PS4RT_GPU_LOG still
// overrides (upstream behaviour preserved).
// Evidence: upstream shim/common/logging/log.cpp:25-47 (fprintf(stderr) only).
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>

#include "common/logging/log.h"

#if defined(__ANDROID__)
#include <android/log.h>
#endif

namespace Common::Log {
static Level threshold() {
    static const Level level = [] {
        const char* v = std::getenv("PS4RT_GPU_LOG");
        if (!v) {
#if defined(__ANDROID__)
            return Level::info; // Phase 2: D20/Instance diagnostics must be visible
#else
            return Level::warn;
#endif
        }
        static const char* names[] = {"trace", "debug", "info", "warning", "error", "critical"};
        for (int i = 0; i < 6; ++i) {
            if (!std::strcmp(v, names[i])) return Level(i);
        }
        return Level::warn;
    }();
    return level;
}
bool ShouldLog(Level level) { return level >= threshold(); }
void Write(std::string_view log_class, Level level, const char* file, int line, const char* function,
           std::string&& message) {
    static std::mutex mutex;
    static const char* names[] = {"Trace", "Debug", "Info", "Warning", "Error", "Critical"};
    const char* base = std::strrchr(file, '/');
    std::scoped_lock lock{mutex};
    std::fprintf(stderr, "GPU [%.*s] <%s> %s:%d %s: %s\n", int(log_class.size()), log_class.data(),
                 names[int(level)], base ? base + 1 : file, line, function, message.c_str());
#if defined(__ANDROID__)
    int prio = ANDROID_LOG_INFO;
    switch (level) {
    case Level::trace:
    case Level::debug:
        prio = ANDROID_LOG_DEBUG;
        break;
    case Level::info:
        prio = ANDROID_LOG_INFO;
        break;
    case Level::warn:
        prio = ANDROID_LOG_WARN;
        break;
    case Level::err:
        prio = ANDROID_LOG_ERROR;
        break;
    case Level::critical:
        prio = ANDROID_LOG_FATAL;
        break;
    default:
        break;
    }
    __android_log_print(prio, "PS4RT_GPU", "[%.*s] %s:%d %s: %s", int(log_class.size()),
                        log_class.data(), base ? base + 1 : file, line, function, message.c_str());
#endif
}
} // namespace Common::Log
