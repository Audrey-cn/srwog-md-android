# Surgical shadPS4 Vulkan core for M1b (AGENTS.md §1.6 / 总工程师架构红线).
#
# Purpose: compile ONLY the pure rendering core out of upstream/SRWOGMDRecomp/gpu into a
# static library, on the host first (seconds per file) and then with NDK r28c for arm64-v8a.
#
# Deliberately NOT compiled (PC-only or unused on Android):
#   - shim/            PC overlay/HUD/cheats/exploration glue
#   - launcher/        Windows launcher, localization
#   - third_party/{amd-fsr-sdk24,fsr-vulkan,Zydis,xbyak}
#   - video_core/fsr411, vk_fsr4.*, vk_fsr_sdk24.*, vk_dlss.*, renderdoc.cpp
#   - vk_platform.cpp  (Win32-only surface/instance creation; android/native/vk_platform_android.cpp
#                       provides the SDL3-based replacement at M1c)
#   - common/ntapi.*   (Windows NT API wrapper)
#
# Vendored third-party headers live in <repo>/third_party/{vkh, fmt, vma, robin, xxhash};
# sirit/magic_enum/miniz/gcn/half come from the upstream tree itself.

cmake_minimum_required(VERSION 3.22)
project(shadps4_vk LANGUAGES C CXX)

set(SHADPS4_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../../../../upstream/SRWOGMDRecomp/gpu"
    CACHE PATH "shadPS4 vendored tree (SRWOGMDRecomp/gpu)")
set(TP_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../../../../third_party" CACHE PATH "vendored third-party")
# SDL3 headers only (shim/sdl_window.h -> ps4rt_window_size.h includes <SDL3/SDL_video.h>;
# the actual SDL3 library is linked by android/native/CMakeLists.txt).
set(SDL3_INCLUDE "${SDL3_ROOT}/include")

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

# ps4rt_version.h — mirror of upstream CMakeLists.txt:16-23 + :24 (configure_file of
# packaging/windows/version.h.in from the SRWOGMDRecomp/VERSION file, currently 1.2.4).
file(READ "${SHADPS4_ROOT}/../VERSION" PS4RT_VERSION)
string(STRIP "${PS4RT_VERSION}" PS4RT_VERSION)
if(NOT PS4RT_VERSION MATCHES "^([0-9]+)[.]([0-9]+)[.]([0-9]+)$")
    message(FATAL_ERROR "Bad VERSION file content: '${PS4RT_VERSION}'")
endif()
set(PS4RT_VERSION_MAJOR "${CMAKE_MATCH_1}")
set(PS4RT_VERSION_MINOR "${CMAKE_MATCH_2}")
set(PS4RT_VERSION_PATCH "${CMAKE_MATCH_3}")
configure_file("${SHADPS4_ROOT}/../packaging/windows/version.h.in"
               "${CMAKE_BINARY_DIR}/include/ps4rt_version.h" @ONLY)

file(GLOB_RECURSE VIDEO_CORE CONFIGURE_DEPENDS "${SHADPS4_ROOT}/shadps4/video_core/*.cpp")
file(GLOB_RECURSE RECOMPILER CONFIGURE_DEPENDS "${SHADPS4_ROOT}/shadps4/shader_recompiler/*.cpp")

# PC-only / not yet ported units.
set(EXCLUDE_PATTERNS
    # M1c Phase3A: replaced by src/page_manager_android.cpp (ADDRESS_BITS 40 -> 35)
    "/page_manager\\.cpp$"
    # M1c HostPtr audit (docs/13): replaced by src/vk_rasterizer_android.cpp
    # (8 guest->host pointer conversions)
    "/vk_rasterizer\\.cpp$"
    # M1c Phase3B HostPtr 补漏 (docs/13 §3 复核 2026-12-14): nested IB (0x3F) spans,
    # WRITE_DATA / COND_EXEC / EventWrite / EventWriteEos derefs and fence-write
    # fallbacks -> src/liverpool_android.cpp; XXH3 dirty-hash guest reads ->
    # src/texture_cache_android.cpp
    "/amdgpu/liverpool\\.cpp$"
    "/texture_cache/texture_cache\\.cpp$"
    "/texture_cache/image_view\\.cpp$"
    # M1c Phase3B: upstream arm64 stub is UNREACHABLE -> abort on the first shader
    # compile (marble 01:41 logcat). Work copy = warned no-op (src header explains
    # the equivalence argument for non-extended-userdata shaders).
    "/ir/passes/flatten_extended_userdata_pass\\.cpp$"
    # M1c Phase3B: GetFetchShaderCode returned a raw guest program pointer
    # (SIGSEGV in GcnDecodeContext::decodeInstruction, marble 01:52)
    "/frontend/fetch_shader\\.cpp$"
    "/fsr411/"
    "/renderer_vulkan/vk_fsr4\\."
    "/renderer_vulkan/vk_fsr_sdk24\\."
    "/renderer_vulkan/vk_dlss\\."
    "/renderer_vulkan/vk_platform\\.cpp"
    # M1d lifecycle: HOME/background kills the Android surface (ErrorSurfaceLostKHR
    # ASSERT at vk_swapchain.cpp:230) -> src/vk_swapchain_android.cpp self-heals
    # (surface rebuild + non-fatal lost-surface paths).
    "/renderer_vulkan/vk_swapchain\\.cpp$"
    # M2 Stage2 display scaling: Present() blit dispatch 3-way (Stretch/SmartStretch/Fit16x9)
    # -> src/vk_presenter_android.cpp work copy.
    "/renderer_vulkan/vk_presenter\\.cpp$"
    # M5 internal 720p render scale (2560x1440 -> 1280x720 for CUSA04712)
    "/renderer_vulkan/vk_scene_resolution\\.cpp$"
    # M6 Wave 1: single-pass fused CAS in pp_pass + VkPipelineCache disk persistence
    "/renderer_vulkan/host_passes/pp_pass\\.cpp$"
    "/renderer_vulkan/vk_pipeline_cache\\.cpp$"
    "/renderer_vulkan/renderdoc\\.cpp")
foreach(pattern ${EXCLUDE_PATTERNS})
    list(FILTER VIDEO_CORE EXCLUDE REGEX "${pattern}")
    list(FILTER RECOMPILER EXCLUDE REGEX "${pattern}")
endforeach()

# assert.cpp/log.cpp come from shim/ (upstream selects them over shadps4/common via
# file(GLOB SHIM_SOURCES shim/*.cpp shim/*/*.cpp), CMakeLists.txt:219); the shadps4
# assert.cpp needs core/emulator.h which the shim does not provide.
# signal_context.cpp is Windows-only -> src/signal_context_posix.cpp.
# miniz: cache_storage.cpp / vk_presenter.cpp need the zip reader (upstream links
# miniz::miniz, CMakeLists.txt:115-124; sources per third_party/miniz/CMakeLists.txt:143).
set(COMMON_SOURCES
    "${SHADPS4_ROOT}/shadps4/common/error.cpp"
    # io_file.cpp is Windows-only (_wfsopen/CreateFileMapping2/NtSetInformationFile)
    # -> POSIX port in src/io_file_posix.cpp (see that file's header comment).
    "${CMAKE_CURRENT_SOURCE_DIR}/src/io_file_posix.cpp"
    "${SHADPS4_ROOT}/shadps4/common/native_clock.cpp"
    "${SHADPS4_ROOT}/shadps4/common/number_utils.cpp"
    "${SHADPS4_ROOT}/shadps4/common/path_util.cpp"
    "${SHADPS4_ROOT}/shadps4/common/rdtsc.cpp"
    "${SHADPS4_ROOT}/shadps4/common/spin_lock.cpp"
    "${SHADPS4_ROOT}/shadps4/common/recursive_lock.cpp"
    "${SHADPS4_ROOT}/shadps4/common/string_util.cpp"
    # thread.cpp is Win32-only (SetThreadPriority/CreateWaitableTimerExW/...) ->
    # POSIX port in src/thread_posix.cpp (see that file's header comment).
    "${CMAKE_CURRENT_SOURCE_DIR}/src/thread_posix.cpp"
    "${SHADPS4_ROOT}/shim/common/assert.cpp"
    # log.cpp work copy: adds an Android logcat sink (src/log_android.cpp); upstream
    # only fprintf(stderr)s, which apps cannot deliver to adb logcat.
    "${CMAKE_CURRENT_SOURCE_DIR}/src/log_android.cpp"
    "${SHADPS4_ROOT}/third_party/miniz/miniz.c"
    "${SHADPS4_ROOT}/third_party/miniz/miniz_zip.c"
    "${SHADPS4_ROOT}/third_party/miniz/miniz_tinfl.c"
    "${SHADPS4_ROOT}/third_party/miniz/miniz_tdef.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/memory_android.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/runtime_glue_android.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/ps4rt_copy_android.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/signal_context_posix.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/vk_platform_android.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/ps4rt_overlay_stub.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/ps4rt_portability_stubs.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/upscaler_stubs_android.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/ffx_portable_stubs.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/gnm_stub_android.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/kernel_sce_stubs_android.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/window_android.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/page_manager_android.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/vk_rasterizer_android.cpp"
    # M1c Phase3B HostPtr 补漏 work copies (see EXCLUDE_PATTERNS above)
    "${CMAKE_CURRENT_SOURCE_DIR}/src/liverpool_android.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/texture_cache_android.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/image_view_android.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/flatten_extended_userdata_android.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/fetch_shader_android.cpp"
    # M2d 顶点爆炸根因修复：BufferCache::MarkCpuModified（见该文件头注释）
    "${CMAKE_CURRENT_SOURCE_DIR}/src/buffer_cache_android.cpp"
    # M1d lifecycle work copy (see EXCLUDE_PATTERNS above)
    "${CMAKE_CURRENT_SOURCE_DIR}/src/vk_swapchain_android.cpp"
    # M2 Stage2 display scaling work copy (see EXCLUDE_PATTERNS above)
    "${CMAKE_CURRENT_SOURCE_DIR}/src/vk_presenter_android.cpp"
    # M5 2560x1440 -> 1280x720 SceneTargets work copy
    "${CMAKE_CURRENT_SOURCE_DIR}/src/vk_scene_resolution_android.cpp"
    # M6 Wave 1 work copies: single-pass fused CAS + VkPipelineCache disk persistence
    "${CMAKE_CURRENT_SOURCE_DIR}/src/pp_pass_android.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/vk_pipeline_cache_android.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/elf_info_stub_android.cpp"
    "${TP_ROOT}/xxhash/xxhash.c")

# ps4rt port layer from upstream shim/ (upstream globs shim/*.cpp via CMakeLists.txt:219).
# Excluded and why (POSIX build):
#   shim/ps4rt_overlay.cpp         — Dear ImGui PC HUD (src/ps4rt_overlay_stub.cpp)
#   shim/ps4rt_copy.cpp            — thread pool; M1 uses src/ps4rt_copy_android.cpp
#                                    (总工程师 Phase 1④ "先单线程 inline")
#   shim/ps4rt_button_prompts.cpp  — Win32 GDI (GetDC/HFONT, file:166-233)
#   shim/ps4rt_camera_comfort.cpp  — VirtualQuery/MEM_* (file:42-45)
#   shim/ps4rt_camera_probe.cpp    — VirtualQuery (file:71-72)
#   shim/ps4rt_exploration_leader.cpp — QueryPerformanceCounter/VirtualQuery (file:147-148, 373)
#   shim/ps4rt_perf_stats.cpp      — PDH performance counters (file:50-90)
#   shim/ps4rt_hud_runtime.cpp     — Win32 code hooks (ps4rt_hud_hook.h:24-94) +
#                                    generated hud_runtime_model.h
#   shim/ps4rt_png.cpp             — FFmpeg avcodec PNG (not vendored for M1)
#                                    (both stubbed in src/ps4rt_portability_stubs.cpp)
#   shim/ps4rtgpu.cpp              — overlaps our src/memory_android.cpp (MemoryManager/
#                                    AddressSpace) and its #include "ps4rt_toggles.h"
#                                    resolves to shim/ copy while shadps4/ resolves to
#                                    ours -> enumerator redefinition in one TU (build8).
#                                    sce* it defines are wrapped in
#                                    src/kernel_sce_stubs_android.cpp instead.
#                                    TODO(evidence): M1c — ps4rtgpu_* C API for the
#                                    loader may need a work copy then.
#   shim/window.cpp                — pulls Windows-only shim/ps4rt_display.h (HMONITOR);
#                                    WindowSDL ctor/PollEvents have no callers in
#                                    video_core (baseline nm audit) — the M1 window is
#                                    created by android_entry/m1 path instead.
#   shim/common/*.cpp              — assert.cpp + logging/log.cpp already listed above
set(PS4RT_SHIM_SOURCES
    "${SHADPS4_ROOT}/shim/ps4rt_ahsl_cache.cpp"
    "${SHADPS4_ROOT}/shim/ps4rt_gpu_workarounds.cpp"
    "${SHADPS4_ROOT}/shim/ps4rt_performance_probe.cpp"
    "${SHADPS4_ROOT}/shim/ps4rt_settings.cpp"
    "${SHADPS4_ROOT}/shim/ps4rt_shader_capture.cpp"
    "${SHADPS4_ROOT}/shim/ps4rt_speed.cpp")
list(APPEND COMMON_SOURCES ${PS4RT_SHIM_SOURCES})

# performance_probe.cpp uses MS CRT localtime_s/_wgetenv; scoped to that one TU so
# fmt/chrono.h's own `localtime_s` portability function keeps compiling (build10).
set_source_files_properties("${SHADPS4_ROOT}/shim/ps4rt_performance_probe.cpp"
    PROPERTIES COMPILE_OPTIONS "-include;${CMAKE_CURRENT_SOURCE_DIR}/include/perf_probe_win_compat.h")

# sirit (SPIR-V assembly), miniz, magic_enum: upstream vendored trees.
set(SIRIT_ROOT "${SHADPS4_ROOT}/third_party/sirit")
file(GLOB_RECURSE SIRIT_SOURCES CONFIGURE_DEPENDS "${SIRIT_ROOT}/src/*.cpp")

add_library(shadps4_core STATIC ${VIDEO_CORE} ${RECOMPILER} ${COMMON_SOURCES} ${SIRIT_SOURCES})

target_include_directories(shadps4_core PUBLIC
    # OUR overrides FIRST: core/memory.h (ctx->mem_base + vaddr mapping),
    # core/address_space.h, ps4rt_toggles.h, x86intrin/windows/decoder shims.
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
    # shim/ BEFORE shadps4/ — upstream does the same (CMakeLists.txt:47 + :239):
    # ps4rt headers (ps4rt_*, imgui/renderer, core/signals.h, sdl_window.h, logging).
    "${SHADPS4_ROOT}/shim"
    "${SHADPS4_ROOT}/shadps4"
    "${SHADPS4_ROOT}"          # ps4rtgpu.h (Ps4RtGpuConfig) lives at gpu/ root
    "${SHADPS4_ROOT}/../src"
    "${SHADPS4_ROOT}/third_party/sirit/src"
    "${SHADPS4_ROOT}/third_party/sirit/include"
    "${SHADPS4_ROOT}/third_party/sirit/externals/SPIRV-Headers/include"
    "${SHADPS4_ROOT}/third_party/magic_enum/include"
    "${SHADPS4_ROOT}/third_party/gcn/include"
    "${SHADPS4_ROOT}/third_party/half/include"
    "${SHADPS4_ROOT}/third_party/miniz"
    "${SHADPS4_ROOT}/third_party/xbyak"
    "${SHADPS4_ROOT}/third_party/fsr-vulkan/include"
    "${SDL3_INCLUDE}"
    "${TP_ROOT}/vkh/include"
    "${TP_ROOT}/fmt/include"
    "${TP_ROOT}/vma/include"
    "${TP_ROOT}/robin/include"
    "${TP_ROOT}/xxhash"
    "${TP_ROOT}/spdlog2/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
    "${TP_ROOT}"  # boost headers live at third_party/boost/**
    "${CMAKE_BINARY_DIR}/include")

target_compile_definitions(shadps4_core PUBLIC
    FMT_HEADER_ONLY=1
    SPDLOG_HEADER_ONLY=1
    BOOST_ASIO_STANDALONE=1
    XXH_STATIC_LINKING_ONLY=1
    NDEBUG)

# gettid() is used without a declaring include (vk_rasterizer.cpp:559 etc.);
# ps4_posix_compat.h supplies it for macOS host + Android bionic, plus the
# std::atomic_ref polyfill any consumer of texture_cache.h needs (m1b_smoke.cpp
# in libmain) — PUBLIC so linked targets inherit the force-include.
target_compile_options(shadps4_core PUBLIC
    -include "${CMAKE_CURRENT_SOURCE_DIR}/include/ps4_posix_compat.h")

# NDK r28 libc++ hides std::jthread/stop_token behind _LIBCPP_HAS_NO_EXPERIMENTAL_STOP_TOKEN
# (sysroot __config:450) unless _LIBCPP_ENABLE_EXPERIMENTAL is set. Header-only, so no ABI
# concern for our static lib. Host libc++ already provides them.
if(ANDROID)
    target_compile_definitions(shadps4_core PUBLIC _LIBCPP_ENABLE_EXPERIMENTAL=1)
    # libmain and the guest already require ARMv8.5-A. Use its LSE subset for
    # GPU worker atomics instead of calling the per-operation dispatch helpers.
    if(CMAKE_ANDROID_ARCH_ABI STREQUAL "arm64-v8a")
        target_compile_options(shadps4_core PRIVATE -march=armv8-a+lse)
    endif()
endif()

# --- D20 (logs/decisions.md): rootless Turnip dual-track loader ------------------
# libadrenotools (bylaws/libadrenotools @8fae8ce + liblinkernsbypass @aa39758,
# fetched by scripts/fetch_m1_deps.sh into third_party/) lets vk_platform_android
# fall back to a Mesa Turnip ICD when the stock Adreno driver is below Vulkan 1.3.
# The four hook shared libs are staged into gradle's jniLibs dir when the APK build
# passes -DPS4_STAGE_JNILIBS=... (see android/app/build.gradle copyTurnipJniLib).
if(ANDROID)
    add_subdirectory("${TP_ROOT}/libadrenotools" "${CMAKE_BINARY_DIR}/adrenotools")
    target_include_directories(shadps4_core PUBLIC "${TP_ROOT}/libadrenotools/include")
    target_link_libraries(shadps4_core PUBLIC adrenotools)
    if(PS4_STAGE_JNILIBS)
        foreach(_hook hook_impl main_hook file_redirect_hook gsl_alloc_hook)
            set_target_properties(${_hook} PROPERTIES
                LIBRARY_OUTPUT_DIRECTORY "${PS4_STAGE_JNILIBS}")
        endforeach()
        message(STATUS "shadps4_vk: staging adrenotools hooks -> ${PS4_STAGE_JNILIBS}")
    endif()
endif()

# The android note: SDL3 surface + our own vk_platform replacement land in M1c.
# Host shaders: GLSL -> embedded SPIR-V headers via the NDK's glslc (no glslang download).
find_program(PS4_GLSLC_BIN glslc
    HINTS "${CMAKE_ANDROID_NDK}/shader-tools/darwin-x86_64"
          "${CMAKE_ANDROID_NDK}/shader-tools/linux-x86_64"
          "$ENV{ANDROID_NDK_HOME}/shader-tools/darwin-x86_64"
          "$ENV{HOME}/Library/Android/sdk/ndk/28.2.13676358/shader-tools/darwin-x86_64"
          "$ENV{HOME}/Library/Android/sdk/ndk/android-ndk-r28c/shader-tools/darwin-x86_64")
if(NOT PS4_GLSLC_BIN)
    message(FATAL_ERROR "glslc not found for Android CAS host shader compilation")
endif()
set(SHADER_GEN "${CMAKE_CURRENT_SOURCE_DIR}/shaders/gen_host_shaders.sh")
set(SHADER_OUT "${CMAKE_BINARY_DIR}/include/video_core/host_shaders")
set(CAS_SHADER_SRC "${CMAKE_CURRENT_SOURCE_DIR}/shaders/post_process_cas.frag")
set(CAS_SHADER_HDR "${SHADER_OUT}/POST_PROCESS_CAS_FRAG.h")
add_custom_command(
    OUTPUT "${SHADER_OUT}/.done"
    COMMAND bash "${SHADER_GEN}" "${PS4_GLSLC_BIN}" "${SHADER_OUT}" "${SHADPS4_ROOT}/shadps4/video_core/host_shaders"
    COMMAND ${CMAKE_COMMAND} -E touch "${SHADER_OUT}/.done"
    DEPENDS "${SHADER_GEN}" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/compile_shader.sh"
    COMMENT "Generating host_shaders headers (NDK glslc)"
    VERBATIM)
add_custom_command(
    OUTPUT "${CAS_SHADER_HDR}"
    COMMAND bash "${CMAKE_CURRENT_SOURCE_DIR}/shaders/compile_shader.sh" "${PS4_GLSLC_BIN}" "${CAS_SHADER_SRC}" "${CAS_SHADER_HDR}" POST_PROCESS_CAS_FRAG
    DEPENDS "${CAS_SHADER_SRC}" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/compile_shader.sh" "${SHADER_OUT}/.done"
    COMMENT "Generating POST_PROCESS_CAS_FRAG.h (NDK glslc)"
    VERBATIM)
add_custom_target(host_shaders_gen DEPENDS "${SHADER_OUT}/.done" "${CAS_SHADER_HDR}")
add_dependencies(shadps4_core host_shaders_gen)

message(STATUS "shadps4_vk: ${CMAKE_CXX_COMPILER_ID} ${CMAKE_CXX_COMPILER_VERSION}; "
               "video_core=${VIDEO_CORE} files, shader_recompiler files, common=${COMMON_SOURCES}")
