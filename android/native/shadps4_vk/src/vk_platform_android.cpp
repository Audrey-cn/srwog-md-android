// Android replacement for shadps4/video_core/renderer_vulkan/vk_platform.cpp.
//
// The upstream file is Win32-only (#define VK_USE_PLATFORM_WIN32_KHR, HWND surface,
// Windows loader import library — upstream vk_platform.cpp:8-16, :66-80, :209-215).
// This port keeps the same three exported functions (vk_platform.h) and the same
// behaviour where POSIX has an equivalent.
//
// D20 (logs/decisions.md, 2026-12-13): rootless dual-track Vulkan loading via
// bylaws/libadrenotools + Mesa Turnip — the renderer stays Vulkan 1.3+ (never
// downgraded to a 1.1 RenderPass path):
//   Track 1 (system): stock libvulkan.so when it reports apiVersion >= 1.3
//                     (K90 class flagships).
//   Track 2 (Turnip): stock < 1.3 AND Adreno GPU (ro.hardware.egl contains
//                     "adreno" — verified live on marble: adreno/taro, SDK 35),
//                     or PS4_USE_TURNIP=1 forces it. Loads the packaged
//                     libvulkan_freedreno.so through adrenotools_open_libvulkan.
//   Surface:          NEVER mix loaders (Turnip pitfall #1): with the Turnip
//                     track, the surface is created by Turnip's own
//                     vkCreateAndroidSurfaceKHR through our dispatcher (the
//                     ANativeWindow comes from the M1a-proven SDL window
//                     property, only valid while the window is alive — the
//                     event-gated rebuild policy stays in vk_swapchain).
//                     The system track keeps SDL_Vulkan_CreateSurface (same
//                     system loader, M1a-proven 120 Hz lifecycle evidence).
//   Paths (pitfall #2): driver + hooks live in nativeLibraryDir (jniLibs,
//                     useLegacyPackaging=true in build.gradle), tmp = cacheDir.
//   Memory (pitfall #3): Phase 2 logcat records dumpsys meminfo on 8 GB marble.
//
// Other deviations (AGENTS.md §1.5.4, no decision number needed — upstream
// equivalent unavailable on Android):
//   * LayerSettingsCreateInfoEXT chain only when VK_EXT_layer_settings exists
//     (Khronos validation layer is normally absent on retail devices).
//     TODO(evidence): M1c — re-add layer settings once validation is installed.

// Android surface extension (mirrors upstream's VK_USE_PLATFORM_WIN32_KHR at
// vk_platform.cpp:8) — must be set before any Vulkan header is pulled in.
#ifndef VK_USE_PLATFORM_ANDROID_KHR
#define VK_USE_PLATFORM_ANDROID_KHR
#endif

#include <cctype>
#include <cstdlib>
#include <dlfcn.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <string_view>
#include <vector>

#include <SDL3/SDL.h>
#include <SDL3/SDL_system.h>
#include <SDL3/SDL_vulkan.h>

#include <fmt/ranges.h>

#include "common/assert.h"
#include "common/logging/log.h"
#include "core/emulator_settings.h"
#include "sdl_window.h"
#include "video_core/renderer_vulkan/vk_platform.h"

#if defined(__ANDROID__)
#include "android_gpu_tier.h"
#include <android/native_window.h>
#include <jni.h>
#include <sys/stat.h>
#include <sys/system_properties.h>

#include <android_linker_ns.h>

#include <adrenotools/driver.h>
#endif

namespace Vulkan {

static const char* const VALIDATION_LAYER_NAME = "VK_LAYER_KHRONOS_validation";
static const char* const CRASH_DIAGNOSTIC_LAYER_NAME = "VK_LAYER_LUNARG_crash_diagnostic";

// vk_common.h uses VK_NO_PROTOTYPES; the entry point comes from the selected
// track (system libvulkan.so or adrenotools/Turnip) — 总工程师 D20 Phase 1④.
using GetInstanceProcAddrFn = PFN_vkGetInstanceProcAddr;

struct VulkanLoader {
    void* handle = nullptr;
    GetInstanceProcAddrFn gpa = nullptr;
    bool turnip = false;
};

#if defined(__ANDROID__)
// Activity-derived directories (Turnip pitfall #2: nothing from /sdcard or
// /data/local/tmp). JNI via SDL's env/activity; exceptions are cleared, failures
// return empty strings so the caller falls back to the system track.
enum class JniDirKind { Cache, NativeLib, Files };

static std::string JniActivityPath(JniDirKind kind) {
    auto* env = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
    auto* activity = static_cast<jobject>(SDL_GetAndroidActivity());
    if (!env || !activity) {
        return {};
    }
    std::string out;
    jclass cls = env->GetObjectClass(activity);
    if (kind == JniDirKind::Cache || kind == JniDirKind::Files) {
        const char* method_name = (kind == JniDirKind::Cache) ? "getCacheDir" : "getFilesDir";
        jmethodID get_dir = env->GetMethodID(cls, method_name, "()Ljava/io/File;");
        if (get_dir && !env->ExceptionCheck()) {
            jobject file = env->CallObjectMethod(activity, get_dir);
            if (file && !env->ExceptionCheck()) {
                jclass fcls = env->GetObjectClass(file);
                jmethodID abs = env->GetMethodID(fcls, "getAbsolutePath", "()Ljava/lang/String;");
                auto* jpath = static_cast<jstring>(env->CallObjectMethod(file, abs));
                if (jpath && !env->ExceptionCheck()) {
                    const char* utf = env->GetStringUTFChars(jpath, nullptr);
                    if (utf) {
                        out = utf;
                        env->ReleaseStringUTFChars(jpath, utf);
                    }
                }
                env->DeleteLocalRef(fcls);
                env->DeleteLocalRef(file);
            }
        }
    } else {
        jmethodID get_ai = env->GetMethodID(cls, "getApplicationInfo",
                                            "()Landroid/content/pm/ApplicationInfo;");
        if (get_ai && !env->ExceptionCheck()) {
            jobject ai = env->CallObjectMethod(activity, get_ai);
            if (ai && !env->ExceptionCheck()) {
                jclass acls = env->GetObjectClass(ai);
                jfieldID dir = env->GetFieldID(acls, "nativeLibraryDir", "Ljava/lang/String;");
                if (dir) {
                    auto* jpath = static_cast<jstring>(env->GetObjectField(ai, dir));
                    if (jpath) {
                        const char* utf = env->GetStringUTFChars(jpath, nullptr);
                        if (utf) {
                            out = utf;
                            env->ReleaseStringUTFChars(jpath, utf);
                        }
                        env->DeleteLocalRef(jpath);
                    }
                }
                env->DeleteLocalRef(acls);
                env->DeleteLocalRef(ai);
            }
        }
    }
    if (env->ExceptionCheck()) {
        env->ExceptionClear();
        out.clear();
    }
    env->DeleteLocalRef(cls);
    return out;
}

// Watchdog sentinel (Layer 2 crash-safe auto-fallback): records the active Vulkan
// track with pending=1 before pipeline creation, and clears pending=0 once 300
// frames have presented cleanly. If the process crashes while pending=1 (e.g. a
// vendor Vulkan driver SIGSEGV during story shader compile), the next launch
// automatically flips to the alternate track and deletes stale VkPipelineCache.
static std::string g_watchdog_state_path;
static std::string g_watchdog_active_track;
static std::atomic<uint32_t> g_watchdog_presents{0};
static std::atomic<bool> g_watchdog_marked_stable{false};

struct WatchdogState {
    std::string track;
    int pending = 0;
};

static WatchdogState ReadWatchdogState(const std::string& path) {
    WatchdogState st{};
    if (path.empty()) return st;
    std::ifstream in(path);
    if (!in) return st;
    std::string line;
    if (std::getline(in, line)) {
        char trk[32] = {};
        int pend = 0;
        if (std::sscanf(line.c_str(), "track=%31s pending=%d", trk, &pend) == 2) {
            st.track = trk;
            st.pending = pend;
        }
    }
    return st;
}

static void WriteWatchdogState(const std::string& path, const std::string& track, int pending) {
    if (path.empty()) return;
    const std::string tmp = path + ".tmp";
    {
        std::ofstream out(tmp, std::ios::trunc);
        if (!out) return;
        out << "track=" << track << " pending=" << pending << "\n";
        out.flush();
        if (!out) return;
    }
    std::rename(tmp.c_str(), path.c_str());
}

// Copy an external user-supplied Turnip driver from files/custom_driver/ (or
// external app files dir) into app cacheDir so adrenotools can dlopen it cleanly.
static bool StageCustomTurnipDriver(const std::string& files_dir, const std::string& cache_dir,
                                    std::string* out_dir) {
    if (cache_dir.empty()) return false;
    const std::array<std::string, 2> candidates = {
        files_dir.empty() ? std::string{} : (files_dir + "/custom_driver/libvulkan_freedreno.so"),
        "/sdcard/Android/data/dev.wie.ps4recomp/files/custom_driver/libvulkan_freedreno.so",
    };
    for (const auto& src_path : candidates) {
        if (src_path.empty()) continue;
        struct stat st {};
        if (stat(src_path.c_str(), &st) != 0 || st.st_size < 65536) continue;

        const std::string stage_dir = cache_dir + "/custom_turnip";
        mkdir(stage_dir.c_str(), 0700);
        const std::string dst_path = stage_dir + "/libvulkan_freedreno.so";

        struct stat dst_st {};
        bool need_copy = (stat(dst_path.c_str(), &dst_st) != 0 || dst_st.st_size != st.st_size ||
                          dst_st.st_mtime < st.st_mtime);
        if (need_copy) {
            std::ifstream in(src_path, std::ios::binary);
            std::ofstream out(dst_path, std::ios::binary | std::ios::trunc);
            if (!in || !out) continue;
            out << in.rdbuf();
            out.flush();
            if (!out) continue;
            chmod(dst_path.c_str(), 0700);
        }
        *out_dir = stage_dir + "/";
        LOG_INFO(Render_Vulkan, "D20: staged external custom Turnip driver from {} ({} bytes)",
                 src_path, static_cast<long long>(st.st_size));
        return true;
    }
    return false;
}

// Qualcomm Adreno detection: ro.hardware.egl / ro.hardware.vulkan contain
// "adreno" (live evidence on marble 2026-12-13: both = "adreno", ro.board.platform
// = "taro"; adb getprop, 已证实).
static int ExtractAdrenoSeries(std::string_view name);

static bool SystemIsAdreno() {
    char value[PROP_VALUE_MAX] = {};
    const char* keys[] = {"ro.hardware.egl", "ro.hardware.vulkan", "ro.hardware.chipname"};
    for (const char* key : keys) {
        if (__system_property_get(key, value) <= 0) {
            continue;
        }
        std::string lowered(value);
        std::transform(lowered.begin(), lowered.end(), lowered.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (lowered.find("adreno") != std::string::npos) {
            return true;
        }
    }
    return false;
}
#endif // __ANDROID__


// Probe physical device apiVersion + deviceName through any Vulkan loader
// (used for both system libvulkan.so and Turnip health verification).
static uint32_t ProbeLoaderDevice(GetInstanceProcAddrFn gpa, std::string* out_name = nullptr) {
    if (!gpa) return 0;
    auto create_fn = reinterpret_cast<PFN_vkCreateInstance>(gpa(VK_NULL_HANDLE, "vkCreateInstance"));
    if (!create_fn) return 0;
    const VkApplicationInfo app_info{.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO,
                                     .pApplicationName = "d20-probe",
                                     .applicationVersion = 1,
                                     .pEngineName = "d20-probe",
                                     .engineVersion = 1,
                                     .apiVersion = VK_API_VERSION_1_0};
    const VkInstanceCreateInfo create_info{.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO,
                                           .pApplicationInfo = &app_info};
    VkInstance instance = VK_NULL_HANDLE;
    if (create_fn(&create_info, nullptr, &instance) != VK_SUCCESS || !instance) {
        return 0;
    }
    uint32_t version = 0;
    auto enumerate = reinterpret_cast<PFN_vkEnumeratePhysicalDevices>(
        gpa(instance, "vkEnumeratePhysicalDevices"));
    auto get_properties = reinterpret_cast<PFN_vkGetPhysicalDeviceProperties>(
        gpa(instance, "vkGetPhysicalDeviceProperties"));
    uint32_t count = 0;
    if (enumerate && get_properties && enumerate(instance, &count, nullptr) == VK_SUCCESS &&
        count > 0) {
        std::vector<VkPhysicalDevice> devices(count);
        if (enumerate(instance, &count, devices.data()) == VK_SUCCESS && count > 0) {
            VkPhysicalDeviceProperties properties{};
            get_properties(devices[0], &properties);
            version = properties.apiVersion;
            if (out_name) {
                *out_name = properties.deviceName;
            }
        }
    }
    if (auto destroy = reinterpret_cast<PFN_vkDestroyInstance>(gpa(instance, "vkDestroyInstance"))) {
        destroy(instance, nullptr);
    }
    return version;
}

static VulkanLoader LoadVulkanLoader() {
    VulkanLoader loader{};

    // Track 1: system loader.
    void* system_handle = dlopen("libvulkan.so", RTLD_NOW | RTLD_LOCAL);
    auto system_gpa = system_handle
                          ? reinterpret_cast<GetInstanceProcAddrFn>(
                                dlsym(system_handle, "vkGetInstanceProcAddr"))
                          : nullptr;
    uint32_t version = VK_API_VERSION_1_0;
    if (system_gpa) {
        auto enumerate = reinterpret_cast<PFN_vkEnumerateInstanceVersion>(
            system_gpa(VK_NULL_HANDLE, "vkEnumerateInstanceVersion"));
        if (enumerate) {
            enumerate(&version);
        }
    }

    bool want_turnip = false;
#if defined(__ANDROID__)
    std::string sys_name;
    const uint32_t device_version = ProbeLoaderDevice(system_gpa, &sys_name);
    // Device name also identifies Adreno when vendor system properties omit it.
    const bool adreno = SystemIsAdreno() || ExtractAdrenoSeries(sys_name) > 0;
    LOG_INFO(Render_Vulkan, "D20 probe: system instance {}.{}, device {}.{} ('{}'), adreno={}",
             VK_VERSION_MAJOR(version), VK_VERSION_MINOR(version),
             VK_VERSION_MAJOR(device_version), VK_VERSION_MINOR(device_version), sys_name, adreno);

    const std::string tmp_dir = JniActivityPath(JniDirKind::Cache);
    const std::string native_dir = JniActivityPath(JniDirKind::NativeLib);
    const std::string files_dir = JniActivityPath(JniDirKind::Files);
    const std::string state_root = !files_dir.empty() ? files_dir : tmp_dir;
    if (!state_root.empty()) {
        g_watchdog_state_path = state_root + "/vk_driver_state.txt";
    }

    // Explicit override works on ALL devices (including Vulkan 1.3+ flagships):
    //   PS4_USE_TURNIP=1 -> force Turnip
    //   PS4_USE_TURNIP=0 -> force system Vulkan
    const char* force_env = std::getenv("PS4_USE_TURNIP");
    const bool force_on = force_env && force_env[0] == '1';
    const bool force_off = force_env && force_env[0] == '0';

    // Default policy (Layer 1): on Adreno GPUs, prefer Mesa Turnip FIRST even when
    // stock Qualcomm driver reports Vulkan 1.3+ (stock libllvm-glnext.so frequently
    // crashes compiling GCN->SPIR-V story/scene pipelines). If Turnip fails its
    // live device probe (e.g. unsupported Adreno 8xx), we cleanly fall back to system.
    want_turnip = force_on ? true : (force_off ? false : adreno);

    // Layer 2 crash-safe watchdog: if the previous launch crashed before reaching
    // 300 stable Present frames, automatically flip to the alternate track and clear
    // stale VkPipelineCache so the user recovers on the very next launch.
    if (!force_on && !force_off && !g_watchdog_state_path.empty()) {
        const WatchdogState prev = ReadWatchdogState(g_watchdog_state_path);
        if (prev.pending == 1 && !prev.track.empty()) {
            const bool prev_was_turnip = (prev.track == "turnip");
            const bool can_fallback_system = system_gpa && device_version >= VK_API_VERSION_1_3;
            if (prev_was_turnip && can_fallback_system) {
                want_turnip = false;
                LOG_WARNING(Render_Vulkan,
                            "D20 watchdog: previous Turnip boot crashed while pending -> "
                            "auto-falling back to system Vulkan {}.{} & clearing pipeline cache",
                            VK_VERSION_MAJOR(device_version), VK_VERSION_MINOR(device_version));
            } else if (!prev_was_turnip && adreno) {
                want_turnip = true;
                LOG_WARNING(Render_Vulkan,
                            "D20 watchdog: previous system Vulkan boot crashed while pending -> "
                            "auto-switching to Turnip & clearing pipeline cache");
            }
            if (!files_dir.empty()) {
                const std::string cache_file = files_dir + "/shader_cache/vk_pipeline_cache.bin";
                std::remove(cache_file.c_str());
            }
        }
    }

    if (want_turnip) {
        if (!tmp_dir.empty() && !native_dir.empty()) {
            // Layer 3: allow external user-updated Turnip in files/custom_driver/ to
            // take precedence over the bundled jniLibs copy (zero-rebuild future GPU support).
            std::string driver_dir;
            const bool using_custom = StageCustomTurnipDriver(files_dir, tmp_dir, &driver_dir);
            if (!using_custom) {
                driver_dir = native_dir + "/";
            }
            struct stat driver_stat {};
            const int stat_rc = stat((driver_dir + "libvulkan_freedreno.so").c_str(), &driver_stat);
            LOG_INFO(Render_Vulkan,
                     "D20: linkernsbypass_load_status={} custom={} stat({})={} size={}",
                     linkernsbypass_load_status(), using_custom ? 1 : 0,
                     driver_dir + "libvulkan_freedreno.so", stat_rc,
                     stat_rc == 0 ? static_cast<long long>(driver_stat.st_size) : -1LL);
            void* turnip_handle = adrenotools_open_libvulkan(
                RTLD_NOW, ADRENOTOOLS_DRIVER_CUSTOM, tmp_dir.c_str(), native_dir.c_str(),
                driver_dir.c_str(), "libvulkan_freedreno.so", nullptr, nullptr);
            auto turnip_gpa = turnip_handle
                                  ? reinterpret_cast<GetInstanceProcAddrFn>(
                                        dlsym(turnip_handle, "vkGetInstanceProcAddr"))
                                  : nullptr;
            if (turnip_gpa) {
                // Live Turnip health self-check: verify Turnip enumerates a Vulkan 1.3+
                // physical device on this SoC before committing to Track 2.
                std::string turnip_dev;
                const uint32_t turnip_ver = ProbeLoaderDevice(turnip_gpa, &turnip_dev);
                if (turnip_ver >= VK_API_VERSION_1_3) {
                    loader = VulkanLoader{turnip_handle, turnip_gpa, /*turnip=*/true};
                    g_watchdog_active_track = "turnip";
                    WriteWatchdogState(g_watchdog_state_path, g_watchdog_active_track, 1);
                    LOG_INFO(Render_Vulkan,
                             "D20 track 2 (Turnip) ACTIVE: Vulkan {}.{} ('{}', custom={}, tmp={})",
                             VK_VERSION_MAJOR(turnip_ver), VK_VERSION_MINOR(turnip_ver),
                             turnip_dev, using_custom ? 1 : 0, tmp_dir);
                    return loader;
                }
                LOG_WARNING(Render_Vulkan,
                            "D20: Turnip self-check failed (ver={}.{}, dev='{}'); closing Turnip "
                            "and falling back to system Vulkan",
                            VK_VERSION_MAJOR(turnip_ver), VK_VERSION_MINOR(turnip_ver), turnip_dev);
                dlclose(turnip_handle);
            } else {
                LOG_ERROR(Render_Vulkan,
                          "adrenotools_open_libvulkan/vkGetInstanceProcAddr failed (tmp={}, dir={}); "
                          "falling back to system loader",
                          tmp_dir, driver_dir);
            }
        } else {
            LOG_ERROR(Render_Vulkan,
                      "JNI dirs unavailable (cache='{}', native='{}'); falling back to system loader",
                      tmp_dir, native_dir);
        }
    }

    g_watchdog_active_track = "system";
    WriteWatchdogState(g_watchdog_state_path, g_watchdog_active_track, 1);
    LOG_INFO(Render_Vulkan, "D20 track 1 (system) ACTIVE: device Vulkan {}.{} ('{}')",
             VK_VERSION_MAJOR(device_version), VK_VERSION_MINOR(device_version), sys_name);
#endif // __ANDROID__

    loader = VulkanLoader{system_handle, system_gpa, /*turnip=*/false};
    return loader;
}

static const VulkanLoader& Loader() {
    static const VulkanLoader loader = LoadVulkanLoader();
    return loader;
}

extern "C" int ps4_vk_is_turnip_active() {
    return Loader().turnip ? 1 : 0;
}

extern "C" void ps4_vk_note_present_success() {
#if defined(__ANDROID__)
    if (g_watchdog_marked_stable.load(std::memory_order_relaxed)) {
        return;
    }
    const uint32_t n = g_watchdog_presents.fetch_add(1, std::memory_order_relaxed) + 1;
    if (n >= 300 && !g_watchdog_marked_stable.exchange(true, std::memory_order_acq_rel)) {
        WriteWatchdogState(g_watchdog_state_path, g_watchdog_active_track, 0);
        LOG_INFO(Render_Vulkan,
                 "D20 watchdog: track '{}' confirmed stable after {} presented frames",
                 g_watchdog_active_track, n);
    }
#endif
}

static VKAPI_ATTR VkBool32 VKAPI_CALL DebugUtilsCallback(
    vk::DebugUtilsMessageSeverityFlagBitsEXT severity, vk::DebugUtilsMessageTypeFlagsEXT type,
    const vk::DebugUtilsMessengerCallbackDataEXT* callback_data, void* user_data) {
    (void)type;
    (void)user_data;

    spdlog::level level{};
    switch (severity) {
    case vk::DebugUtilsMessageSeverityFlagBitsEXT::eError:
        level = spdlog::level::err;
        break;
    case vk::DebugUtilsMessageSeverityFlagBitsEXT::eWarning:
        level = spdlog::level::info;
        break;
    case vk::DebugUtilsMessageSeverityFlagBitsEXT::eInfo:
    case vk::DebugUtilsMessageSeverityFlagBitsEXT::eVerbose:
        level = spdlog::level::debug;
        break;
    default:
        level = spdlog::level::info;
    }

    LOG_GENERIC(Common::Log::Class::Render_Vulkan, level, "{}: {}",
                callback_data->pMessageIdName ? callback_data->pMessageIdName : "<null>",
                callback_data->pMessage ? callback_data->pMessage : "<null>");

    return VK_FALSE;
}

vk::SurfaceKHR CreateSurface(vk::Instance instance, const Frontend::WindowSDL& emu_window) {
    SDL_Window* window = emu_window.GetSDLWindow();
    if (!window) {
        LOG_CRITICAL(Render_Vulkan, "CreateSurface called without an SDL window");
        return vk::SurfaceKHR{}; // M1d: recoverable (swapchain rebuild retries)
    }

#if defined(__ANDROID__)
    if (Loader().turnip) {
        // Turnip pitfall #1: SDL_Vulkan_CreateSurface would go through SDL's own
        // system-loader dlopen — a different loader than the one that created this
        // instance (ERROR_INCOMPATIBLE_DRIVER / loader crash). Use the Turnip
        // loader's vkCreateAndroidSurfaceKHR through our dispatcher instead.
        // The ANativeWindow pointer is only valid while the window exists; callers
        // must wait for the M1a window-event gate (PIXEL_SIZE_CHANGED/SHOWN/...)
        // before rebuilding — same policy as m1_vk_clear.c.
        auto* native_window = static_cast<ANativeWindow*>(
            SDL_GetPointerProperty(SDL_GetWindowProperties(window),
                                   SDL_PROP_WINDOW_ANDROID_WINDOW_POINTER, nullptr));
        if (!native_window) {
            LOG_CRITICAL(Render_Vulkan,
                         "Turnip surface: no ANativeWindow yet (wait for window-ready event)");
            return vk::SurfaceKHR{}; // M1d: surface-death race during HOME/restore
        }
        const vk::AndroidSurfaceCreateInfoKHR create_info{.window = native_window};
        auto [result, surface] = instance.createAndroidSurfaceKHR(create_info);
        if (result != vk::Result::eSuccess) {
            LOG_CRITICAL(Render_Vulkan, "vkCreateAndroidSurfaceKHR (Turnip) failed: {}",
                         vk::to_string(result));
            return vk::SurfaceKHR{}; // M1d: the window died mid-create; rebuild retries
        }
        return surface;
    }
#endif

    VkSurfaceKHR raw_surface{};
    // System track: SDL_Vulkan_CreateSurface resolves in the same system loader
    // our instance was created with (M1a evidence: 20261213-2005-m1a-lifecycle.txt,
    // 120 Hz FIFO + HOME/restore/destroy all 0 crashes).
    if (!SDL_Vulkan_CreateSurface(window, static_cast<VkInstance>(instance), nullptr,
                                  &raw_surface)) {
        LOG_CRITICAL(Render_Vulkan, "SDL_Vulkan_CreateSurface failed: {}", SDL_GetError());
        return vk::SurfaceKHR{}; // M1d: recoverable (swapchain rebuild retries)
    }
    return vk::SurfaceKHR{raw_surface};
}

static std::vector<const char*> GetInstanceExtensions(Frontend::WindowSystemType window_type,
                                                      bool enable_debug_utils,
                                                      bool enable_validation) {
    const auto [properties_result, properties] = vk::enumerateInstanceExtensionProperties();
    if (properties_result != vk::Result::eSuccess || properties.empty()) {
        LOG_ERROR(Render_Vulkan, "Failed to query extension properties: {}",
                  vk::to_string(properties_result));
        return {};
    }

    std::vector<const char*> extensions;
    extensions.reserve(5);

    if (window_type != Frontend::WindowSystemType::Headless) {
        extensions.push_back(VK_KHR_SURFACE_EXTENSION_NAME);
        extensions.push_back(VK_KHR_ANDROID_SURFACE_EXTENSION_NAME);
    }

    if (EmulatorSettings.IsHdrAllowed()) {
        extensions.push_back(VK_EXT_SWAPCHAIN_COLOR_SPACE_EXTENSION_NAME);
    }

    if (enable_debug_utils) {
        extensions.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
    }

    // Validation tuning (validate_core/gpuav_*) is delivered through
    // VK_EXT_layer_settings, same intent as upstream GetLayerExtensions().
    if (enable_validation) {
        extensions.push_back(VK_EXT_LAYER_SETTINGS_EXTENSION_NAME);
    }

    // Sanitize extension list (same as upstream vk_platform.cpp:151-164).
    std::erase_if(extensions, [&](const char* extension) -> bool {
        const auto it =
            std::find_if(properties.begin(), properties.end(), [extension](const auto& prop) {
                return std::strcmp(extension, prop.extensionName) == 0;
            });
        if (it == properties.end()) {
            LOG_INFO(Render_Vulkan, "Candidate instance extension {} is not available", extension);
            return true;
        }
        return false;
    });

    return extensions;
}

static std::vector<const char*> GetInstanceLayers(bool enable_validation,
                                                  bool enable_crash_diagnostic) {
    const auto [properties_result, properties] = vk::enumerateInstanceLayerProperties();
    if (properties_result != vk::Result::eSuccess || properties.empty()) {
        if (enable_validation || enable_crash_diagnostic) {
            LOG_INFO(Render_Vulkan, "No instance layers available (validation off)");
        }
        return {};
    }

    std::vector<const char*> layers;
    layers.reserve(2);
    if (enable_validation) {
        layers.push_back(VALIDATION_LAYER_NAME);
    }
    if (enable_crash_diagnostic) {
        layers.push_back(CRASH_DIAGNOSTIC_LAYER_NAME);
    }

    std::erase_if(layers, [&](const char* layer) -> bool {
        const auto it = std::ranges::find_if(properties, [layer](const auto& prop) {
            return std::strcmp(layer, prop.layerName) == 0;
        });
        if (it == properties.end()) {
            LOG_INFO(Render_Vulkan, "Requested layer {} is not available", layer);
            return true;
        }
        return false;
    });

    return layers;
}

vk::UniqueInstance CreateInstance(Frontend::WindowSystemType window_type, bool enable_validation,
                                  bool enable_crash_diagnostic) {
    LOG_INFO(Render_Vulkan, "Creating vulkan instance (android, D20 dual-track)");

    const VulkanLoader& loader = Loader();
    ASSERT_MSG(loader.gpa != nullptr, "Vulkan loader entry point unavailable (D20)");
    VULKAN_HPP_DEFAULT_DISPATCHER.init(loader.gpa);

    const auto [available_version_result, available_version] =
        VULKAN_HPP_DEFAULT_DISPATCHER.vkEnumerateInstanceVersion
            ? vk::enumerateInstanceVersion()
            : vk::ResultValue(vk::Result::eSuccess, VK_API_VERSION_1_0);
    ASSERT_MSG(available_version_result == vk::Result::eSuccess,
               "Failed to query Vulkan API version: {}", vk::to_string(available_version_result));
    ASSERT_MSG(available_version >= TargetVulkanApiVersion,
               "Vulkan {}.{} is required, but only {}.{} is supported by instance!",
               VK_VERSION_MAJOR(TargetVulkanApiVersion), VK_VERSION_MINOR(TargetVulkanApiVersion),
               VK_VERSION_MAJOR(available_version), VK_VERSION_MINOR(available_version));

    const auto layers = GetInstanceLayers(enable_validation, enable_crash_diagnostic);
    auto extensions =
        GetInstanceExtensions(window_type, /*enable_debug_utils=*/true, enable_validation);

    const vk::ApplicationInfo application_info = {
        .pApplicationName = "shadPS4",
        .applicationVersion = VK_MAKE_VERSION(1, 0, 0),
        .pEngineName = "shadPS4 Vulkan",
        .engineVersion = VK_MAKE_VERSION(1, 0, 0),
        .apiVersion = available_version,
    };

    const std::string extensions_string = fmt::format("{}", fmt::join(extensions, ", "));
    const std::string layers_string = fmt::format("{}", fmt::join(layers, ", "));
    LOG_INFO(Render_Vulkan, "Enabled instance extensions: {}", extensions_string);
    LOG_INFO(Render_Vulkan, "Enabled instance layers: {}", layers_string);

    vk::InstanceCreateInfo instance_ci{
        .pApplicationInfo = &application_info,
        .enabledLayerCount = static_cast<u32>(layers.size()),
        .ppEnabledLayerNames = layers.data(),
        .enabledExtensionCount = static_cast<u32>(extensions.size()),
        .ppEnabledExtensionNames = extensions.data(),
    };

    // Layer settings chain only when VK_EXT_layer_settings exists (see file header).
    const auto has_layer_settings = std::any_of(
        extensions.begin(), extensions.end(), [](const char* ext) {
            return std::strcmp(ext, VK_EXT_LAYER_SETTINGS_EXTENSION_NAME) == 0;
        });
    vk::UniqueInstance instance;
    if (has_layer_settings) {
        const vk::Bool32 enable_core =
            EmulatorSettings.IsVkValidationCoreEnabled() ? vk::True : vk::False;
        const vk::Bool32 enable_sync =
            EmulatorSettings.IsVkValidationSyncEnabled() ? vk::True : vk::False;
        const vk::Bool32 enable_gpuav =
            EmulatorSettings.IsVkValidationGpuEnabled() ? vk::True : vk::False;

        const std::array layer_settings = {
            vk::LayerSettingEXT{
                .pLayerName = VALIDATION_LAYER_NAME,
                .pSettingName = "validate_core",
                .type = vk::LayerSettingTypeEXT::eBool32,
                .valueCount = 1,
                .pValues = &enable_core,
            },
            vk::LayerSettingEXT{
                .pLayerName = VALIDATION_LAYER_NAME,
                .pSettingName = "validate_sync",
                .type = vk::LayerSettingTypeEXT::eBool32,
                .valueCount = 1,
                .pValues = &enable_sync,
            },
            vk::LayerSettingEXT{
                .pLayerName = VALIDATION_LAYER_NAME,
                .pSettingName = "gpuav_enable",
                .type = vk::LayerSettingTypeEXT::eBool32,
                .valueCount = 1,
                .pValues = &enable_gpuav,
            },
        };
        vk::StructureChain<vk::InstanceCreateInfo, vk::LayerSettingsCreateInfoEXT> chain{
            instance_ci,
            vk::LayerSettingsCreateInfoEXT{
                .settingCount = layer_settings.size(),
                .pSettings = layer_settings.data(),
            },
        };
        auto [instance_result, created] = vk::createInstanceUnique(chain.get());
        ASSERT_MSG(instance_result == vk::Result::eSuccess, "Failed to create instance: {}",
                   vk::to_string(instance_result));
        instance = std::move(created);
    } else {
        auto [instance_result, created] = vk::createInstanceUnique(instance_ci);
        ASSERT_MSG(instance_result == vk::Result::eSuccess, "Failed to create instance: {}",
                   vk::to_string(instance_result));
        instance = std::move(created);
    }

    // Re-seed after creation (mirrors upstream vk_platform.cpp:344-347).
    VULKAN_HPP_DEFAULT_DISPATCHER.init(static_cast<VkInstance>(*instance), loader.gpa);

    return instance;
}

#if defined(__ANDROID__)
// Phase 2 evidence helper (m1b_smoke): reads the SELECTED loader's device
// textureCompressionBC + VK_KHR_dynamic_rendering + apiVersion in one probe so the
// acceptance checklist can cite a log line (shadPS4 itself never logs BCn —
// vk_instance.cpp has no textureCompressionBC reference).
bool ProbeDeviceCapabilities() {
    const VulkanLoader& loader = Loader();
    if (!loader.gpa) return false;
    auto create_fn =
        reinterpret_cast<PFN_vkCreateInstance>(loader.gpa(VK_NULL_HANDLE, "vkCreateInstance"));
    if (!create_fn) return false;
    const VkApplicationInfo app_info{.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO,
                                     .pApplicationName = "m1b-cap-probe",
                                     .applicationVersion = 1,
                                     .pEngineName = "m1b-cap-probe",
                                     .engineVersion = 1,
                                     .apiVersion = VK_API_VERSION_1_0};
    const VkInstanceCreateInfo create_info{.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO,
                                           .pApplicationInfo = &app_info};
    VkInstance instance = VK_NULL_HANDLE;
    if (create_fn(&create_info, nullptr, &instance) != VK_SUCCESS || !instance) return false;

    bool ok = false;
    auto enumerate = reinterpret_cast<PFN_vkEnumeratePhysicalDevices>(
        loader.gpa(instance, "vkEnumeratePhysicalDevices"));
    auto get_properties = reinterpret_cast<PFN_vkGetPhysicalDeviceProperties>(
        loader.gpa(instance, "vkGetPhysicalDeviceProperties"));
    auto get_features = reinterpret_cast<PFN_vkGetPhysicalDeviceFeatures>(
        loader.gpa(instance, "vkGetPhysicalDeviceFeatures"));
    auto enumerate_device_extensions =
        reinterpret_cast<PFN_vkEnumerateDeviceExtensionProperties>(
            loader.gpa(instance, "vkEnumerateDeviceExtensionProperties"));
    uint32_t count = 0;
    if (enumerate && get_properties && get_features && enumerate_device_extensions &&
        enumerate(instance, &count, nullptr) == VK_SUCCESS && count > 0) {
        std::vector<VkPhysicalDevice> devices(count);
        if (enumerate(instance, &count, devices.data()) == VK_SUCCESS && count > 0) {
            VkPhysicalDeviceProperties properties{};
            VkPhysicalDeviceFeatures features{};
            get_properties(devices[0], &properties);
            get_features(devices[0], &features);
            uint32_t ext_count = 0;
            enumerate_device_extensions(devices[0], nullptr, &ext_count, nullptr);
            std::vector<VkExtensionProperties> exts(ext_count);
            if (ext_count) {
                enumerate_device_extensions(devices[0], nullptr, &ext_count, exts.data());
            }
            bool dynamic_rendering =
                properties.apiVersion >= VK_API_VERSION_1_3; // core since 1.3
            for (const auto& e : exts) {
                if (!std::strcmp(e.extensionName, VK_KHR_DYNAMIC_RENDERING_EXTENSION_NAME)) {
                    dynamic_rendering = true;
                }
            }
            LOG_INFO(Render_Vulkan,
                     "D20 cap-probe ({}/{}): device api {}.{}.{} textureCompressionBC={} "
                     "VK_KHR_dynamic_rendering={} samplerAnisotropy={} maxSamplerAnisotropy={:.1f}",
                     loader.turnip ? "Turnip" : "system", properties.deviceName,
                     VK_VERSION_MAJOR(properties.apiVersion),
                     VK_VERSION_MINOR(properties.apiVersion),
                     VK_VERSION_PATCH(properties.apiVersion),
                     features.textureCompressionBC ? 1 : 0, dynamic_rendering ? 1 : 0,
                     features.samplerAnisotropy ? 1 : 0, properties.limits.maxSamplerAnisotropy);
            ok = features.textureCompressionBC && dynamic_rendering;
        }
    }
    if (auto destroy = reinterpret_cast<PFN_vkDestroyInstance>(
            loader.gpa(instance, "vkDestroyInstance"))) {
        destroy(instance, nullptr);
    }
    return ok;
}

static int ExtractAdrenoSeries(std::string_view name) {
    // Look for "adreno" followed by digits (e.g. "Turnip Adreno (TM) 725" -> 725,
    // "Adreno (TM) 840" -> 840). Returns 0 if not an Adreno string.
    std::string lowered(name);
    std::transform(lowered.begin(), lowered.end(), lowered.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    const size_t pos = lowered.find("adreno");
    if (pos == std::string::npos) return 0;
    for (size_t i = pos + 6; i < lowered.size(); ++i) {
        if (std::isdigit(static_cast<unsigned char>(lowered[i]))) {
            int val = 0;
            while (i < lowered.size() && std::isdigit(static_cast<unsigned char>(lowered[i]))) {
                val = val * 10 + (lowered[i] - '0');
                ++i;
            }
            if (val >= 100) return val;
        }
    }
    return 0;
}

AndroidGpuTierInfo DetectAndroidGpuTier() {
    AndroidGpuTierInfo info{};
    info.tier_name = "BALANCED_720P";
    const VulkanLoader& loader = Loader();
    if (!loader.gpa) return info;
    auto create_fn =
        reinterpret_cast<PFN_vkCreateInstance>(loader.gpa(VK_NULL_HANDLE, "vkCreateInstance"));
    if (!create_fn) return info;
    const VkApplicationInfo app_info{.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO,
                                     .pApplicationName = "m6-tier-probe",
                                     .applicationVersion = 1,
                                     .pEngineName = "m6-tier-probe",
                                     .engineVersion = 1,
                                     .apiVersion = VK_API_VERSION_1_0};
    const VkInstanceCreateInfo create_info{.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO,
                                           .pApplicationInfo = &app_info};
    VkInstance instance = VK_NULL_HANDLE;
    if (create_fn(&create_info, nullptr, &instance) != VK_SUCCESS || !instance) return info;

    auto enumerate = reinterpret_cast<PFN_vkEnumeratePhysicalDevices>(
        loader.gpa(instance, "vkEnumeratePhysicalDevices"));
    auto get_properties = reinterpret_cast<PFN_vkGetPhysicalDeviceProperties>(
        loader.gpa(instance, "vkGetPhysicalDeviceProperties"));
    auto get_features = reinterpret_cast<PFN_vkGetPhysicalDeviceFeatures>(
        loader.gpa(instance, "vkGetPhysicalDeviceFeatures"));
    uint32_t count = 0;
    if (enumerate && get_properties && get_features &&
        enumerate(instance, &count, nullptr) == VK_SUCCESS && count > 0) {
        std::vector<VkPhysicalDevice> devices(count);
        if (enumerate(instance, &count, devices.data()) == VK_SUCCESS && count > 0) {
            VkPhysicalDeviceProperties properties{};
            VkPhysicalDeviceFeatures features{};
            get_properties(devices[0], &properties);
            get_features(devices[0], &features);
            info.device_name = properties.deviceName;
            info.vendor_id = properties.vendorID;
            info.device_id = properties.deviceID;
            info.af_supported = features.samplerAnisotropy != 0;
            info.max_af = properties.limits.maxSamplerAnisotropy;
            info.default_af = info.af_supported ? std::min(8, static_cast<int>(info.max_af)) : 0;

            const int adreno_series = ExtractAdrenoSeries(info.device_name);
            info.async_present = loader.turnip && adreno_series == 840;
            if (adreno_series >= 800 || properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU) {
                // Flagship tier (e.g. K90 Adreno 840): native 1080p + 8x AF, CAS off by default.
                info.tier_name = "FLAGSHIP_1080P";
                info.default_scale_h = 1080;
                info.default_cas = 0.0f;
            } else {
                // Mainstream tier (e.g. marble Adreno 725): 720p internal + 0.25 CAS + 8x AF.
                info.tier_name = "BALANCED_720P";
                info.default_scale_h = 720;
                info.default_cas = 0.25f;
            }
        }
    }
    if (auto destroy = reinterpret_cast<PFN_vkDestroyInstance>(
            loader.gpa(instance, "vkDestroyInstance"))) {
        destroy(instance, nullptr);
    }
    return info;
}
#endif // __ANDROID__

vk::UniqueDebugUtilsMessengerEXT CreateDebugCallback(vk::Instance instance) {
    const vk::DebugUtilsMessengerCreateInfoEXT msg_ci = {
        .messageSeverity = vk::DebugUtilsMessageSeverityFlagBitsEXT::eInfo |
                           vk::DebugUtilsMessageSeverityFlagBitsEXT::eError |
                           vk::DebugUtilsMessageSeverityFlagBitsEXT::eWarning |
                           vk::DebugUtilsMessageSeverityFlagBitsEXT::eVerbose,
        .messageType = vk::DebugUtilsMessageTypeFlagBitsEXT::eGeneral |
                       vk::DebugUtilsMessageTypeFlagBitsEXT::eValidation |
                       vk::DebugUtilsMessageTypeFlagBitsEXT::ePerformance,
        .pfnUserCallback = DebugUtilsCallback,
    };
    auto [messenger_result, messenger] = instance.createDebugUtilsMessengerEXTUnique(msg_ci);
    ASSERT_MSG(messenger_result == vk::Result::eSuccess, "Failed to create debug callback: {}",
               vk::to_string(messenger_result));
    return std::move(messenger);
}

} // namespace Vulkan
