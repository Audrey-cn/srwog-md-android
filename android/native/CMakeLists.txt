cmake_minimum_required(VERSION 3.22)
project(ps4recomp_android C CXX ASM)
add_library(cpu_caps SHARED cpu_caps.c)
target_link_options(cpu_caps PRIVATE "-Wl,-z,max-page-size=16384")
add_library(startup_probe SHARED startup_probe.c)
target_link_libraries(startup_probe PRIVATE vulkan android)
target_link_options(startup_probe PRIVATE "-Wl,-z,max-page-size=16384")

# ---------------------------------------------------------------------------------------------
# Inputs
#   PS4RECOMP_ROOT     the PS4Recomp-android checkout
#   PS4RECOMP_OUT_DIR  the directory produced by:
#                        ps4-recomp -target android -compile=false -o <dir> <eboot.bin>
#   SDL3_ROOT          an arm64-v8a SDL3 install (include/SDL3, lib/libSDL3.so)
#   FFMPEG_ROOT        optional; M0 builds the null AvPlayer instead
# ---------------------------------------------------------------------------------------------
set(PS4RECOMP_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../.." CACHE PATH "PS4Recomp checkout")
set(PS4RECOMP_OUT_DIR "${PS4RECOMP_ROOT}/build-android" CACHE PATH "Generated Android sources")
set(SDL3_ROOT "${PS4RECOMP_ROOT}/third_party/sdl3-android" CACHE PATH "SDL3 arm64-v8a install")
set(FFMPEG_ROOT "${PS4RECOMP_ROOT}/third_party/ffmpeg-android" CACHE PATH "Optional static FFmpeg")
set(ZSTD_ROOT "${PS4RECOMP_ROOT}/../../third_party/zstd" CACHE PATH "Vendored Zstd v1.5.7")

if(NOT EXISTS "${PS4RECOMP_OUT_DIR}/main.c")
    message(FATAL_ERROR
        "No generated Android sources at ${PS4RECOMP_OUT_DIR}.\n"
        "Run: ps4-recomp -target android -compile=false -o ${PS4RECOMP_OUT_DIR} <eboot.bin>")
endif()
if(NOT EXISTS "${SDL3_ROOT}/include/SDL3/SDL.h")
    message(FATAL_ERROR
        "SDL3 for Android not found at ${SDL3_ROOT}.\n"
        "Build SDL3 for arm64-v8a and install it there, or pass -DSDL3_ROOT=...")
endif()
if(NOT EXISTS "${PS4RECOMP_OUT_DIR}/recomp_guest.ld")
    message(FATAL_ERROR
        "${PS4RECOMP_OUT_DIR}/recomp_guest.ld is missing; the output was not generated with -target android.")
endif()

set(GEN_DIR "${PS4RECOMP_OUT_DIR}")

# Generated translation units (main.c, guest_modules.c) and assembly (trampoline + chunks).
file(GLOB GEN_C CONFIGURE_DEPENDS "${GEN_DIR}/*.c")
file(GLOB GEN_ASM CONFIGURE_DEPENDS "${GEN_DIR}/*.s")

# The runtime tree the CLI copied into <out>/runtime. Objective-C/Objective-C++ and the
# mach-specific capture helper are desktop-only; the Android null backends replace the
# AppKit/Metal translation units.
file(GLOB_RECURSE RT_C CONFIGURE_DEPENDS "${PS4RECOMP_ROOT}/pkg/runtime/*.c")
file(GLOB_RECURSE RT_CPP CONFIGURE_DEPENDS "${PS4RECOMP_ROOT}/pkg/runtime/*.cpp")
list(FILTER RT_CPP EXCLUDE REGEX "/ps4_avplayer[^/]*\\.cpp$")
list(FILTER RT_CPP EXCLUDE REGEX "/ps4_gnm_capture\\.cpp$")

# Android always uses the portable equeue; the kqueue implementation is desktop-only.
list(FILTER RT_C EXCLUDE REGEX "/kernel/equeue/ps4_equeue\\.c$")
list(FILTER RT_C EXCLUDE REGEX "/kernel/equeue/ps4_equeue_android\\.c$")

# Desktop-only units that need Darwin frameworks or kernel APIs. M0 uses the null
# backends; M1 replaces these with FFmpeg/FreeType/AAudio/MediaCodec/epoll ports.
option(M0_SKIP_DESKTOP "Skip desktop-only runtime units for M0" OFF)
option(PS4_M0_CLI "Build the adb-pushable M0 CLI and split libguest_aot.a" OFF)
if(M0_SKIP_DESKTOP)
    foreach(pattern
        "/modules/libSceAppContent/"
        "/modules/libSceMusicPlayerService/"
        "/modules/libSceNet/"
        "/modules/libSceNetCtl/"
        "/modules/libSceHttp/"
        "/modules/libSceNpWebApi2/"
        "/modules/libSceNpTus/"
        "/modules/shadnet/"
        "/modules/libSceVideodec/ps4_h264_vt\\.c$"
        "/modules/libSceJpegDec/"
        "/modules/libSceJpegEnc/"
        "/modules/libSceAudiodec/"
        "/modules/libSceAudioIn/"
        "/modules/libSceAudioOut/"
        "/modules/libSceCamera/"
        "/modules/libSceVideoRecording/"
        "/modules/libSceBluetoothHid/"
        "/modules/libSceFont/"
        "/modules/libSceFreeType/"
        "/modules/libSceGnmDriver/ps4_gnm_membudget\\.c$")
        list(FILTER RT_C EXCLUDE REGEX "${pattern}")
        list(FILTER RT_CPP EXCLUDE REGEX "${pattern}")
    endforeach()
endif()

# libatrac9 is the decoder libSceNgs2 uses.
file(GLOB ATRAC9_C CONFIGURE_DEPENDS
    "${PS4RECOMP_ROOT}/3rdparty/libatrac9/C/src/*.c")

# M6 Wave 2: Minimal read-only Zstd decompressor for ps4_zpsarc VFS archives.
if(NOT EXISTS "${ZSTD_ROOT}/lib/zstd.h")
    message(FATAL_ERROR "Zstd headers not found at ${ZSTD_ROOT}/lib/zstd.h. Run scripts/fetch_m1_deps.sh")
endif()
add_library(ps4_zstd STATIC
    "${ZSTD_ROOT}/lib/common/debug.c"
    "${ZSTD_ROOT}/lib/common/entropy_common.c"
    "${ZSTD_ROOT}/lib/common/error_private.c"
    "${ZSTD_ROOT}/lib/common/fse_decompress.c"
    "${ZSTD_ROOT}/lib/common/xxhash.c"
    "${ZSTD_ROOT}/lib/common/zstd_common.c"
    "${ZSTD_ROOT}/lib/decompress/huf_decompress.c"
    "${ZSTD_ROOT}/lib/decompress/zstd_ddict.c"
    "${ZSTD_ROOT}/lib/decompress/zstd_decompress.c"
    "${ZSTD_ROOT}/lib/decompress/zstd_decompress_block.c"
)
target_include_directories(ps4_zstd PRIVATE "${ZSTD_ROOT}/lib/common")
target_include_directories(ps4_zstd PUBLIC "${ZSTD_ROOT}/lib")
target_compile_definitions(ps4_zstd PRIVATE XXH_NAMESPACE=ZSTD_ ZSTD_DISABLE_ASM=1)
target_compile_options(ps4_zstd PRIVATE -O2 -fPIC -fvisibility=hidden)

set(INCLUDES
    "${GEN_DIR}"
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${PS4RECOMP_ROOT}/3rdparty/libatrac9/C/src"
    "${PS4RECOMP_ROOT}/3rdparty/minimp3"
    "${SDL3_ROOT}/include"
)
# The CLI adds every runtime directory as an include directory; mirror that.
file(GLOB_RECURSE RT_ALL LIST_DIRECTORIES true "${PS4RECOMP_ROOT}/pkg/runtime/*")
foreach(p ${RT_ALL})
    if(IS_DIRECTORY "${p}")
        list(APPEND INCLUDES "${p}")
    endif()
endforeach()

set(M0_RUNTIME_COMMON
    ${RT_C}
    ${RT_CPP}
    ${ATRAC9_C}
    "${PS4RECOMP_ROOT}/pkg/runtime/kernel/equeue/ps4_equeue_android.c"
    "${PS4RECOMP_ROOT}/pkg/runtime/modules/shadnet/shadnet_pb.c"
    "${PS4RECOMP_ROOT}/pkg/runtime/modules/shadnet/shadnet_codec.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/ps4_sha1.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/ps4_android_platform.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/ps4_null_gpu.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/ps4_null_input.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/ps4_null_dialog.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/ps4_null_media.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/ps4_null_videodec.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/ps4_android_stubs.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/ps4_null_shadnet.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/ps4_null_audioout.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/ps4_null_net.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/m1_vk_clear.c"
    # m1b_smoke.cpp is NOT here (m0回归 20261214): it is only called from
    # android_entry.c's SDL_main (--m1b-smoke) and pulls the full shadPS4 header
    # world (ps4rt_emulator_android.h -> elf_info.h/fmt/texture_cache.h). The null-GPU
    # ps4_m0_cli never calls it - compiling it into the CLI was accidental and broke
    # its build. It joins M1C_RUNTIME_COMMON (libmain.so) below.
)

# M1c Phase 3B+: libmain.so swaps the null GPU seam for the shadPS4 Liverpool/Presenter
# backend (m1c_host.cpp) and the null videodec stub for Android AMediaCodec
# (ps4_h264_mediacodec.c). ps4_m0_cli keeps ps4_null_gpu.c + ps4_null_videodec.c.
set(M1C_RUNTIME_COMMON ${M0_RUNTIME_COMMON})
list(REMOVE_ITEM M1C_RUNTIME_COMMON
    "${CMAKE_CURRENT_SOURCE_DIR}/ps4_null_gpu.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/ps4_null_videodec.c")
list(APPEND M1C_RUNTIME_COMMON
    "${CMAKE_CURRENT_SOURCE_DIR}/m1c_host.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/aot_direct_touch.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/ps4_h264_mediacodec.c"
    # Vulkan smoke (android_entry.c --m1b-smoke); shadPS4 headers via shadps4_core link.
    "${CMAKE_CURRENT_SOURCE_DIR}/m1b_smoke.cpp")

# m1b_smoke.cpp pulls shadPS4 headers (std::span/bit_cast/jthread) — needs C++23
# while the rest of main stays at C++17. Explicit -std because the source
# CXX_STANDARD property alone did not emit a flag in this gradle/CMake combo.
set_source_files_properties("${CMAKE_CURRENT_SOURCE_DIR}/m1b_smoke.cpp"
    PROPERTIES CXX_STANDARD 23 CXX_STANDARD_REQUIRED ON
               COMPILE_OPTIONS "-std=gnu++23")
# m1c_host.cpp (M1c Phase 3B seam) needs the same C++23 treatment.
set_source_files_properties("${CMAKE_CURRENT_SOURCE_DIR}/m1c_host.cpp"
    PROPERTIES CXX_STANDARD 23 CXX_STANDARD_REQUIRED ON
               COMPILE_OPTIONS "-std=gnu++23")

add_library(main SHARED
    ${GEN_C}
    ${GEN_ASM}
    ${M1C_RUNTIME_COMMON}
    "${CMAKE_CURRENT_SOURCE_DIR}/android_entry.c"
)

target_include_directories(main PRIVATE ${INCLUDES})
target_compile_features(main PRIVATE c_std_11 cxx_std_17)
# armv8.5-a provides LSE (ldadd/swpa/cas) and RCPC (ldapr); +crypto provides the PMULL/AES
# instructions recomp_pclmulqdq uses.
target_compile_options(main PRIVATE
    -O2
    -ffp-contract=off
    -fPIC
    -fvisibility=hidden
    -march=armv8.5-a+crypto
    -D_FILE_OFFSET_BITS=64
    -D_GNU_SOURCE
    -D_BSD_SOURCE
    -DRECOMP_ARM64_ASM=1
    "$<$<COMPILE_LANGUAGE:C>:SHELL:-include ${CMAKE_CURRENT_SOURCE_DIR}/ps4_android_compat.h>"
    "$<$<COMPILE_LANGUAGE:CXX>:SHELL:-include ${CMAKE_CURRENT_SOURCE_DIR}/ps4_android_compat.h>")
# generated main() becomes ps4_main; android_entry.c exports SDL_main.
set_source_files_properties("${GEN_DIR}/main.c" PROPERTIES COMPILE_DEFINITIONS "main=ps4_main")

target_link_directories(main PRIVATE "${SDL3_ROOT}/lib")
target_link_libraries(main PRIVATE SDL3 android log m z dl vulkan mediandk aaudio ps4_zstd)

# M1b/D20: surgical shadPS4 Vulkan core (libshadps4_core + libadrenotools dual-track
# loader; see shadps4_vk/CMakeLists.txt). Linked into libmain.so so the APK link is
# the 0-undefined closure for Phase 1④; the adrenotools hook libs are staged into
# ${PS4_STAGE_JNILIBS} for jniLibs packaging (android/app/build.gradle).
add_subdirectory(shadps4_vk)
target_link_libraries(main PRIVATE shadps4_core)
target_link_options(main PRIVATE
    "-Wl,-u,SDL_main"
    # Apply queued map touches at the root guest pad-read import, not on the SDL
    # pump thread. The CLI target keeps the unwrapped null backend.
    "-Wl,--wrap=shim_scePadReadState"
    "-Wl,--wrap=shim_scePadRead"
    "-Wl,-z,max-page-size=16384"
    "-Wl,--script=${GEN_DIR}/recomp_guest.ld"
    "-Wl,--exclude-libs,ALL")

set_target_properties(main PROPERTIES
    OUTPUT_NAME "main"
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_LIBRARY_OUTPUT_DIRECTORY}")
if(PS4_M0_CLI)
    # AOT assembly contains absolute shim relocations, so it cannot be a preemptible .so;
    # keep it a static archive for the pushable CLI (the APK links the AOT directly).
    add_library(guest_aot STATIC ${GEN_ASM})
    target_compile_options(guest_aot PRIVATE -O2 -march=armv8.5-a+crypto -D_GNU_SOURCE -D_BSD_SOURCE)
    set_target_properties(guest_aot PROPERTIES OUTPUT_NAME "guest_aot")
    add_executable(ps4_m0_cli
        ${GEN_C}
        ${M0_RUNTIME_COMMON}
        "${CMAKE_CURRENT_SOURCE_DIR}/m0_cli_main.c"
    )
    target_include_directories(ps4_m0_cli PRIVATE ${INCLUDES})
    target_compile_options(ps4_m0_cli PRIVATE -O2 -ffp-contract=off -fPIC -fvisibility=hidden
        -march=armv8.5-a+crypto -D_FILE_OFFSET_BITS=64 -D_GNU_SOURCE -D_BSD_SOURCE -DRECOMP_ARM64_ASM=1
        "$<$<COMPILE_LANGUAGE:C>:SHELL:-include ${CMAKE_CURRENT_SOURCE_DIR}/ps4_android_compat.h>"
        "$<$<COMPILE_LANGUAGE:CXX>:SHELL:-include ${CMAKE_CURRENT_SOURCE_DIR}/ps4_android_compat.h>")
    target_link_directories(ps4_m0_cli PRIVATE "${SDL3_ROOT}/lib")
    # vulkan: m1_vk_clear.c (--vk-clear smoke) calls the loader directly (m0回归
    # 20261214 link: vkCreateInstance etc. were undefined once m1b_smoke.cpp stopped
    # masking the link with its own compile failure).
    target_link_libraries(ps4_m0_cli PRIVATE "$<TARGET_FILE:guest_aot>" android log m z dl SDL3 vulkan aaudio ps4_zstd)
    target_link_options(ps4_m0_cli PRIVATE "-rdynamic" "-Wl,--allow-shlib-undefined"
        "-Wl,-s" "-Wl,--script=${GEN_DIR}/recomp_guest.ld")
    set_target_properties(ps4_m0_cli PROPERTIES OUTPUT_NAME "ps4_m0_cli")
endif()

