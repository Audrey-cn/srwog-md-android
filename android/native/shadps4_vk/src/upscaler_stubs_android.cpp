// Android stubs for the three upscaler providers whose implementations are
// deliberately not compiled (总工程师 M1 裁剪: DLSS is NVIDIA/Windows-only,
// FsrSdk24 is the signed AMD Windows Vulkan provider, Fsr4Upscaler lives in
// video_core/fsr411 + vk_fsr4.cpp which are in EXCLUDE_PATTERNS).
//
// Behaviour mirrors "provider not installed", which upstream itself produces on
// machines without the DLLs (vk_temporal_upscaler.cpp:120-123 formats exactly this
// message for a null Dlss):
//   Dlss::Get()            -> nullptr  (all call sites guard with `if (dlss)`)
//   Fsr4Upscaler::Record   -> false with a permanent Problem + Fatal()
//                             (vk_fsr4.h:55: missing assets/device features are permanent)
//   FsrSdk24::Available    -> false with Problem()
// Runtime evidence: with PS4RT_UPSCALER=none the temporal upscaler disables itself
// (vk_temporal_upscaler.cpp:129-131), so these paths stay cold on M1.
// TODO(evidence): Android-native upscaler (FSR 3 portable / driver scaling) is M1d+
// scope, not M1.

#include <memory>
#include <string>

#include "video_core/renderer_vulkan/vk_dlss.h"
#include "video_core/renderer_vulkan/vk_fsr4.h"
#include "video_core/renderer_vulkan/vk_fsr_sdk24.h"

namespace Vulkan {

// --- DLSS -------------------------------------------------------------------
Dlss* Dlss::Get() {
    return nullptr;
}

void Dlss::AppendInstanceExtensions(std::vector<const char*>& enabled) {
    (void)enabled;
}

void Dlss::AppendDeviceExtensions(vk::Instance instance, vk::PhysicalDevice physical,
                                  std::vector<const char*>& enabled) {
    (void)instance;
    (void)physical;
    (void)enabled;
}

void Dlss::Initialize(vk::Instance instance, vk::PhysicalDevice physical, vk::Device device) {
    (void)instance;
    (void)physical;
    (void)device;
}

void Dlss::Shutdown() {}

bool Dlss::Available() const {
    return false;
}

std::string Dlss::Problem() const {
    return "DLSS is not available on Android";
}

int Dlss::QualityForScale(float scale) {
    (void)scale;
    return 0;
}

bool Dlss::HasFeature(const FeatureDesc& desc) const {
    (void)desc;
    return false;
}

bool Dlss::CreateFeature(vk::CommandBuffer command, const FeatureDesc& desc) {
    (void)command;
    (void)desc;
    return false;
}

bool Dlss::Evaluate(vk::CommandBuffer command, const Frame& frame) {
    (void)command;
    (void)frame;
    return false;
}

void Dlss::ReleaseFeature() {}

// --- FSR 4 (fsr411 excluded) ------------------------------------------------
struct Fsr4Upscaler::Impl {}; // unique_ptr member needs a complete type (vk_fsr4.h:64-65)

Fsr4Upscaler::Fsr4Upscaler(const Instance& instance, Scheduler& scheduler) {
    (void)instance;
    (void)scheduler;
}

Fsr4Upscaler::~Fsr4Upscaler() = default;

bool Fsr4Upscaler::Record(const Frame& frame) {
    (void)frame;
    return false;
}

const char* Fsr4Upscaler::Problem() const noexcept {
    return "FSR 4 is not built for Android (fsr411 excluded from M1)";
}

bool Fsr4Upscaler::Fatal() const noexcept {
    return true; // permanent: missing assets/device features (vk_fsr4.h:55)
}

// --- FSR SDK 2.4 (signed AMD provider, Windows Vulkan only) -----------------
struct FsrSdk24::Impl {
    bool available = false;
    std::string problem = "FSR SDK 2.4 is not available on Android";
    std::string provider;
};

FsrSdk24::FsrSdk24(const Instance& instance, Scheduler& scheduler,
                   const std::filesystem::path& directory) {
    (void)instance;
    (void)scheduler;
    (void)directory;
    impl = std::make_unique<Impl>();
}

FsrSdk24::~FsrSdk24() = default;

bool FsrSdk24::Available() const {
    return false;
}

bool FsrSdk24::Record(const Fsr4Upscaler::Frame& frame) {
    (void)frame;
    return false;
}

const std::string& FsrSdk24::Problem() const {
    return impl->problem;
}

const std::string& FsrSdk24::Provider() const {
    return impl->provider;
}

} // namespace Vulkan
