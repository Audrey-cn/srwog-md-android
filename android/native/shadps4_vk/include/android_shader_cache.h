// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <ctime>
#include <filesystem>

namespace AndroidShaders {
namespace fs = std::filesystem;

// Only progress is read by Java during construction. All other fields are
// published before starting the guest and its diagnostics thread.
struct Startup {
    std::atomic<int64_t> progress{0};
    fs::path directory, driver;
    const char* mode = "disabled";
    uint64_t seed_bytes{};
    int64_t elapsed_ms{};
    uint32_t scanned{}, ready{}, seed_version{};

    void Report(uint32_t done, uint32_t total) {
        scanned = total;
        progress.store((int64_t{total} << 32) | done, std::memory_order_relaxed);
    }
};
inline Startup startup;

struct Counts {
    uint64_t bytes{}, driver_bytes{};
    uint32_t keys{}, spv{}, meta{};
    bool complete = true;
};

// Count only published records. A missing driver file is normal on first use.
inline Counts Inspect(const fs::path& directory, const fs::path& driver) {
    Counts c;
    std::error_code ec;
    for (fs::directory_iterator it(directory, ec), end; !ec && it != end; it.increment(ec)) {
        const auto ext = it->path().extension();
        if (ext != ".spv" && ext != ".meta" && ext != ".key") continue;
        if (!it->is_regular_file(ec)) {
            if (ec) break;
            continue;
        }
        const auto n = it->file_size(ec);
        if (ec) break;
        c.bytes += n;
        c.keys += ext == ".key";
        c.spv += ext == ".spv";
        c.meta += ext == ".meta";
    }
    if (ec && ec != std::errc::no_such_file_or_directory) c.complete = false;
    const auto n = fs::file_size(driver, ec);
    if (!ec) c.driver_bytes = n;
    else if (ec != std::errc::no_such_file_or_directory) c.complete = false;
    return c;
}

inline bool Log(const fs::path& file, const char* event, const Startup& boot) {
    const auto c = Inspect(boot.directory, boot.driver);
    std::error_code ec;
    const auto size = fs::file_size(file, ec);
    if (!ec && size >= 65536) {
        fs::rename(file, file.string() + ".old", ec);
        if (ec) return false;
    }
    FILE* f = std::fopen(file.c_str(), "a");
    if (!f) return false;
    const int written = std::fprintf(f,
        "time=%lld event=%s mode=%s scanned=%u ready=%u warmup_ms=%lld seed_version=%u seed_bytes=%llu "
        "keys=%u spv=%u meta=%u record_bytes=%llu driver_bytes=%llu complete_scan=%d\n",
        (long long)std::time(nullptr), event, boot.mode, boot.scanned, boot.ready,
        (long long)boot.elapsed_ms, boot.seed_version, (unsigned long long)boot.seed_bytes, c.keys, c.spv, c.meta,
        (unsigned long long)c.bytes, (unsigned long long)c.driver_bytes, int(c.complete));
    return std::fclose(f) == 0 && written > 0;
}
} // namespace AndroidShaders
