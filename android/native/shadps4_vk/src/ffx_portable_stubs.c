/* Android stubs for the ffx-vulkan-portable C API (third_party/fsr-vulkan).
 *
 * The real library is a large AMD FSR 3.1.4 Vulkan backend (fsr-vulkan/CMakeLists.txt
 * pulls find_package(Vulkan) + generated shader bundles); it is NOT built for M1
 * (总工程师 裁剪: title screen does not need upscaling; D18 keeps BCn direct-read).
 *
 * Contract chosen so vk_temporal_upscaler.cpp takes its existing "provider failed"
 * paths instead of crashing:
 *   ValidateUpscaleCreateInfo   -> non-zero issue mask (bit 0)
 *       => caller PrintIssues()+return false (vk_temporal_upscaler.cpp:545-548)
 *   ValidateUpscaleDispatchInfo -> non-zero issue mask (bit 0)
 *       => caller skips the dispatch (vk_temporal_upscaler.cpp:1275, 2015)
 *   UpscaleContextCreate        -> FFX_VK_PORTABLE_ERROR_UNSUPPORTED, *context = NULL
 *   UpscaleContextRecordDispatch-> FFX_VK_PORTABLE_ERROR_UNSUPPORTED
 *   UpscaleContextDestroy       -> OK (NULL-safe, per header contract)
 *   UpscaleContextGetMemoryUsage-> zeroes the struct, OK
 *   ValidationIssueName         -> stable string for any bit
 * Runtime is expected to run with PS4RT_UPSCALER=none on M1 (see
 * vk_temporal_upscaler.cpp:129), so these stay cold.
 * TODO(evidence): M1d+ — decide whether to vendor-build fsr-vulkan for Android.
 */
#include <string.h>

#include "ffx_vk_portable.h"

uint64_t ffxVkPortableValidateUpscaleCreateInfo(const FfxVkPortableUpscaleCreateInfo* createInfo) {
    (void)createInfo;
    return 1ull << 0; /* bit 0: any issue -> caller aborts creation gracefully */
}

uint64_t ffxVkPortableValidateUpscaleDispatchInfo(const FfxVkPortableUpscaleCreateInfo* createInfo,
                                                  const FfxVkPortableUpscaleDispatchInfo* dispatchInfo) {
    (void)createInfo;
    (void)dispatchInfo;
    return 1ull << 0;
}

FfxVkPortableResult ffxVkPortableUpscaleContextCreate(const FfxVkPortableDeviceInfo* deviceInfo,
                                                      const FfxVkPortableUpscaleCreateInfo* createInfo,
                                                      FfxVkPortableUpscaleContext** context) {
    (void)deviceInfo;
    (void)createInfo;
    if (context) {
        *context = NULL; /* header contract: set to NULL before creation is attempted */
    }
    return FFX_VK_PORTABLE_ERROR_UNSUPPORTED;
}

FfxVkPortableResult ffxVkPortableUpscaleContextGetMemoryUsage(FfxVkPortableUpscaleContext* context,
                                                              FfxVkPortableMemoryUsage* usage) {
    (void)context;
    if (usage) {
        memset(usage, 0, sizeof(*usage));
    }
    return FFX_VK_PORTABLE_OK;
}

FfxVkPortableResult ffxVkPortableUpscaleContextRecordDispatch(
    FfxVkPortableUpscaleContext* context, const FfxVkPortableUpscaleDispatchInfo* dispatchInfo) {
    (void)context;
    (void)dispatchInfo;
    return FFX_VK_PORTABLE_ERROR_UNSUPPORTED;
}

FfxVkPortableResult ffxVkPortableUpscaleContextDestroy(FfxVkPortableUpscaleContext* context) {
    (void)context; /* NULL accepted per header */
    return FFX_VK_PORTABLE_OK;
}

const char* ffxVkPortableValidationIssueName(uint64_t singleIssueBit) {
    (void)singleIssueBit;
    return "unsupported on Android (fsr-vulkan not built for M1)";
}
