# Android M1 TODO

Status: **M0** produces the Android/ELF assembly and a platform scaffold that boots the generated
`ps4_main` against a null GPU/VideoOut backend. The generated code is validated: all 23 assembly
chunks assemble with NDK r28c `aarch64-linux-android26-clang -march=armv8.5-a+crypto`, and the
linker script keeps `.recomp_guest` with `__recomp_guest_start/end` (checked with `ld.lld`).

## Blocked in this environment (M0 report)

- `cmake` and `ninja` are not installed, and the Android SDK has no `build-tools`, `platforms`
  (`android-35`) or Gradle/Java runtime. The Gradle/CMake build could not be executed here.
- `SDL3_ROOT` (`third_party/sdl3-android`) and `SDL3_SRC` (`third_party/sdl3-src`) are not present.
  The SDL3 Android build and its Java glue must be fetched/built (ask before downloading).
- The portable runtime compiles with NDK r28c except for 21 desktop-only translation units. The
  core runtime, threading/sync, VideoOut/vblank, GNM driver, NGS2, Zlib and the null backends
  compile; the remaining units are listed below.

## M1 port work (runtime)

1. Event queues: `kernel/equeue/ps4_equeue.c` uses kqueue (`sys/event.h`). Port to `epoll`/pipe.
2. Network: `modules/libSceNet/*` uses kqueue, `sin_len`/`sin6_len`, `IP_DONTFRAG`,
   `CommonCrypto`; `libSceNetCtl` uses `net/if_dl.h`; `shadnet_client.c` uses `SO_NOSIGPIPE`.
   Add a POSIX-sockets backend and a portable SHA/HMAC (or link a static OpenSSL/BoringSSL).
3. Media: `libSceVideodec/ps4_h264_vt.c` is VideoToolbox-only. Link static FFmpeg (or move the
   existing H.264 core to a portable decoder). `libSceAvPlayer` is excluded in M0; replace
   `ps4_null_media.c` when FFmpeg is available.
4. Fonts: `libSceFont`/`libSceFreeType` need a FreeType build for arm64-v8a (or reuse the vendored
   FreeType sources).
5. Codecs/crypto: `libSceJpegDec/JpegEnc` (Apple ImageIO), `libSceAudiodec` (AudioToolbox),
   `libSceAjm` (Apple JPEG), `libSceAppContent`, `libSceMusicPlayerService`, and
   `libkernel/ps4_sysmodule.c` (`CommonCrypto` SHA-1, used for NID resolution).
6. `libSceGnmDriver/ps4_gnm_capture.cpp` and `ps4_gnm_membudget.c` use `mach_vm`; the capture
   helper can stay desktop-only. Membudget needs an Android `mincore`/`/proc/self/smaps` path.
7. GPU: implement `vk_renderer.h` (Vulkan swapchain + PM4 decode) and switch `ps4_gnm_metal_*`
   from `ps4_null_gpu.c` to it. Keep the flip/label/vblank contract described in that file.
8. Input/UI: replace `ps4_null_input.c`, `ps4_null_dialog.c` and `ps4_android_platform.c` with
   SDL gamepad/keyboard state and an on-device dialog UI.

## Exact build commands once the SDK/NDK/SDL3 are ready

```sh
# 1. Generate the Android sources (host Go CLI; no game data leaves this machine):
/tmp/go/go/bin/go build -mod=vendor -o /tmp/ps4-recomp-android ./cmd/ps4-recomp
/tmp/ps4-recomp-android -target android -compile=false -o build-android /path/to/eboot.bin

# 2. Native library (CMake/Ninja + NDK r28c):
export ANDROID_NDK=$HOME/Library/Android/sdk/ndk/android-ndk-r28c
cmake -S android/native -B android/native/build -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE=$ANDROID_NDK/build/cmake/android.toolchain.cmake \
  -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-26 \
  -DPS4RECOMP_ROOT=$PWD -DPS4RECOMP_OUT_DIR=$PWD/build-android \
  -DSDL3_ROOT=$PWD/third_party/sdl3-android
cmake --build android/native/build --parallel 8

# 3. APK:
cd android && ./gradlew :app:assembleDebug
#   output: android/app/build/outputs/apk/debug/app-debug.apk

# 4. Push runtime inputs (guest_image.bin + app0) and launch:
PS4RECOMP_OUT_DIR=$PWD/build-android AP0_DIR=/path/to/app0 android/scripts/install_android.sh
```

`-march=armv8.5-a+crypto` is required by the generated code (LSE atomics, RCPC `ldapr`, PMULL/AES
helpers). Devices older than ARMv8.3/with no LSE are out of scope until the lifter grows a
feature-gated lowering.

## On-device log

`/data/user/0/dev.wie.ps4recomp/files/runtime.log` (stderr) and `.../stdout.log`.
