# SRW OG: The Moon Dwellers — Android ARM64 AOT Port

**M6 1.0 · Bring Your Own Game (BYOG) · Study and preservation research**

This Android-first fork of PS4Recomp studies ahead-of-time translation of PS4 x86-64 code to Android ARM64. The Android application uses SDL3, the adapted shadPS4 Vulkan renderer, and Android media and input APIs. This is not a general-purpose emulator, a game distribution, or an official product.

## Build a local test copy

- Install JDK 17, Android SDK Platform 35 and Build Tools 35.0.0, the NDK `28.2.13676358`, and CMake `3.31.6`. Use an ARM64 Android device (minimum Android 8).
- Supply SDL3 ARM64 headers and `lib/libSDL3.so` via `SDL3_ROOT` and the matching SDL3 source tree via `SDL3_SRC`. Set `ZSTD_ROOT` to a compatible Zstandard source tree if the default CMake location is not in use. Set `FFMPEG_ROOT` to your compatible Android build when required by your test configuration.
- Initialize the source dependencies with `git submodule update --init --recursive`. Build the PS4Recomp tool on a supported host and generate the Android source locally from your own legally obtained game dump. The resulting generated code is itself game-derived; keep it local.

```sh
ps4-recomp -target android -compile=false -o build-android /path/to/your/local/eboot.bin
bash android/scripts/build_android.sh
```

Use your local on-device BYOG staging for `app0/` and `app0/guest_image.bin`. The runtime looks for the game data under the app's external files directory (`Android/data/dev.wie.ps4recomp/files`), not inside the APK. This repository does not provide instructions or links for obtaining game assets, keys, or firmware.

Set `TURNIP_ROOT` to the directory containing the Turnip ICD, `libvulkan_freedreno.so`, required by the local native packaging step. The default is the repository-local `third_party/turnip`, never a private workspace path.

## Release, R8, and assets

- GitHub Android CI builds and checks an unsigned, **nonplayable** Java/R8 release shell against real SDL glue. It does not fetch, build, upload, or publish BYOG data, translated guest code, or APK artifacts. The Android release gate runs only when manually dispatched or when an `m6-v*` tag is pushed. There are no scheduled or tag-triggered macOS releases.
- For a **local playable** R8 build and APK content check, run `bash android/scripts/build_android.sh --release`. It is unsigned unless all four local values `SRW_RELEASE_KEYSTORE`, `SRW_RELEASE_STORE_PASSWORD`, `SRW_RELEASE_KEY_ALIAS`, and `SRW_RELEASE_KEY_PASSWORD` are set. A partial set fails. For a deliberately debug-key-signed release variant on your own device, pass `--release --debug-key`; the build warns and marks the version `-debug-key`. Keep keys outside the checkout.
- The original lunar launcher artwork is the only release icon. To use your own local icon in a **debug-only** build, set `SRW_BYOG_ICON` and `SRW_BYOG_ICON_SCRIPT` and pass `--byog-icon` to the build script. The optional local slicer is not included; it must accept `--src` and `--out`. Simply having a local icon does not affect any APK.
- Do not redistribute the locally generated APK: even without a bundled `app0` its native `libmain.so` contains translated game code. Hosted checks do not establish native runtime, driver, R8/JNI execution, or real-device compatibility; those require your local legal BYOG setup.

## Credits and license

Android port research: **Audrey-cn**. Based on PS4Recomp by the wie-project contributors, with contributions from the shadPS4, SDL, and OpenOrbis communities. See the [GPL-2.0 license](LICENSE) and third-party notices for the code; this license does not cover any commercial game assets or trademarks.

This independent educational and preservation project is not affiliated with the original game publishers or platform vendors. Supply only files you are legally entitled to use. Do not commit or share commercial executables, game data, extracted artwork, system firmware, keys, or any generated derivative of them. Removing upstream test images from the current tree does not remove them from existing Git history.
