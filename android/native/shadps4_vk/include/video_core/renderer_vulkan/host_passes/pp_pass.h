// SPDX-FileCopyrightText: Copyright 2024-2026 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later
// Android extends the host pass with a viewport draw for display composition.
#pragma once

#include "common/types.h"
#include "video_core/renderer_vulkan/vk_common.h"

namespace Vulkan {
struct Frame;
}

namespace Vulkan::HostPasses {
class PostProcessingPass {
public:
    ~PostProcessingPass();
    struct Settings {
        float gamma = 1.0f;
        u32 hdr = 0;
        u32 srgb_input = 0;
    };

    void Create(vk::Device device, vk::Format surface_format);
    void Render(vk::CommandBuffer cmdbuf, vk::ImageView input, vk::Extent2D input_size,
                Frame& output, Settings settings);
    // The caller owns both layout transitions. Sample an already processed frame.
    void Composite(vk::CommandBuffer cmd, vk::ImageView input, vk::ImageView output,
                   vk::Extent2D extent, vk::Rect2D viewport);

private:
    void Draw(vk::CommandBuffer cmd, vk::ImageView input, vk::Extent2D input_size,
              vk::ImageView output, vk::Extent2D extent, vk::Rect2D viewport,
              const Settings* processing);
    vk::UniquePipeline pipeline{};
    vk::UniquePipelineLayout pipeline_layout{};
    vk::UniqueDescriptorSetLayout desc_set_layout{};
    vk::UniqueSampler sampler{};
};
} // namespace Vulkan::HostPasses
