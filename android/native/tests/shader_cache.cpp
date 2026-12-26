// SPDX-License-Identifier: GPL-2.0-or-later
// Host test: c++ -std=c++17 android/native/tests/shader_cache.cpp -o /tmp/shader-cache-test
#include "../shadps4_vk/include/android_pipeline_header.h"
#include "../shadps4_vk/include/android_shader_cache.h"

#include <cassert>
#include <stdlib.h>
#include <unistd.h>
#include <fstream>
#include <sstream>
#include <string>

using namespace AndroidShaders;

template <typename T>
bool accepts(const T& header, const DiskHeader& device, const char* payload = "ABC") {
    std::string data(reinterpret_cast<const char*>(&header), sizeof(header));
    data += payload;
    std::istringstream input(data);
    DiskHeader result{};
    if (!ReadHeader(input, data.size(), device, 18, result)) return false;
    assert(result.data_size == 3 && result.data_xxh3 == 42);
    assert(input.get() == 'A');
    return true;
}

int main() {
    DiskHeader current{0x43504B56u, 2, 4, 5, 6, 18, 1, {9}, 3, 42};
    LegacyHeader old{0x43504B56u, 1, 4, 5, 6, {9}, 3, 42};
    assert(accepts(current, current));
    assert(accepts(old, current));
    assert(!accepts(old, current, "AB"));
    assert(!accepts(current, current, "ABCD"));
    auto other = current;
    other.is_turnip = 0;
    assert(!accepts(current, other) && !accepts(old, other));
    other = current;
    other.driver_id++;
    assert(!accepts(current, other) && !accepts(old, other));
    other = current;
    other.uuid[15]++;
    assert(!accepts(current, other) && !accepts(old, other));
    other = current;
    other.driver_version++;
    assert(!accepts(current, other) && !accepts(old, other));
    other = current;
    other.device_id++;
    assert(!accepts(current, other) && !accepts(old, other));
    old.version = 3;
    assert(!accepts(old, current));
    old.magic = 0;
    old.version = 1;
    assert(!accepts(old, current));

    char path[] = "/tmp/ps4-cache-XXXXXX";
    assert(mkdtemp(path));
    const fs::path root(path);
    Startup boot;
    boot.directory = root / "records";
    boot.driver = root / "driver.bin";
    const auto empty = Inspect(boot.directory, boot.driver);
    assert(empty.complete && !empty.keys && !empty.spv && !empty.driver_bytes);
    fs::create_directory(boot.directory);
    for (auto name : {"a.spv", "a.meta", "g.key", "c.key", "a.capture", "b.key.tmp"})
        std::ofstream(boot.directory / name) << "123";
    std::ofstream(boot.driver) << "12345";
    auto counts = Inspect(boot.directory, boot.driver);
    assert(counts.complete && counts.keys == 2 && counts.spv == 1 && counts.meta == 1);
    assert(counts.bytes == 12 && counts.driver_bytes == 5);
    boot.mode = "startup";
    boot.Report(2, 2);
    assert(boot.progress == (int64_t{2} << 32 | 2));
    boot.ready = 1;
    auto log = root / "shader-cache.log";
    assert(Log(log, "start", boot));
    std::string line;
    std::getline(std::ifstream(log), line);
    assert(line.find("scanned=2 ready=1") != std::string::npos);
    fs::resize_file(log, 65536);
    std::ofstream(boot.directory / "more.key") << "new";
    assert(Log(log, "pause", boot));
    assert(fs::file_size(root / "shader-cache.log.old") == 65536);
    std::getline(std::ifstream(log), line);
    assert(line.find("keys=3 spv=1") != std::string::npos);
    fs::remove_all(root);
}
