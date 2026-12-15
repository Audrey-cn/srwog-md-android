// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <string>

namespace Vulkan {
struct AndroidGpuTierInfo {
    std::string device_name;
    std::string tier_name;
    uint32_t vendor_id = 0;
    uint32_t device_id = 0;
    int default_scale_h = 720;
    float default_cas = 0.25f;
    int default_af = 8;
    bool async_present = false;
    bool af_supported = false;
    float max_af = 1.0f;
};
bool ProbeDeviceCapabilities(); // vk_platform_android.cpp (D20 evidence helper)
AndroidGpuTierInfo DetectAndroidGpuTier();
} // namespace Vulkan
