// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <cstdint>
#include <cstring>
#include <istream>

namespace AndroidShaders {
struct LegacyHeader {
    uint32_t magic, version, vendor_id, device_id, driver_version;
    uint8_t uuid[16];
    uint64_t data_size, data_xxh3;
};
struct DiskHeader {
    uint32_t magic, version, vendor_id, device_id, driver_version, driver_id, is_turnip;
    uint8_t uuid[16];
    uint64_t data_size, data_xxh3;
};
static_assert(sizeof(LegacyHeader) == 56 && sizeof(DiskHeader) == 64);

// v1 did not distinguish system Vulkan from bundled Turnip. Only allow it
// on the Turnip path with a Mesa Turnip driver. Both versions must match the
// current Vulkan identity and UUID. The caller verifies the payload checksum.
inline bool ReadHeader(std::istream& in, uint64_t length, const DiskHeader& expected,
                       uint32_t turnip_id, DiskHeader& hdr) {
    uint32_t prefix[2]{};
    if (!in.read(reinterpret_cast<char*>(prefix), sizeof(prefix)) || prefix[0] != 0x43504B56u)
        return false;
    in.seekg(0);
    uint64_t header_bytes = sizeof(DiskHeader);
    if (prefix[1] == 1 && expected.is_turnip == 1 && expected.driver_id == turnip_id) {
        LegacyHeader old{};
        if (!in.read(reinterpret_cast<char*>(&old), sizeof(old))) return false;
        header_bytes = sizeof(old);
        hdr = {old.magic, old.version, old.vendor_id, old.device_id, old.driver_version,
               expected.driver_id, expected.is_turnip, {}, old.data_size, old.data_xxh3};
        std::memcpy(hdr.uuid, old.uuid, sizeof(hdr.uuid));
    } else if (prefix[1] == 2) {
        if (!in.read(reinterpret_cast<char*>(&hdr), sizeof(hdr))) return false;
    } else {
        return false;
    }
    return length > header_bytes && hdr.data_size == length - header_bytes &&
           hdr.vendor_id == expected.vendor_id && hdr.device_id == expected.device_id &&
           hdr.driver_version == expected.driver_version && hdr.driver_id == expected.driver_id &&
           hdr.is_turnip == expected.is_turnip &&
           std::memcmp(hdr.uuid, expected.uuid, sizeof(hdr.uuid)) == 0;
}
} // namespace AndroidShaders
