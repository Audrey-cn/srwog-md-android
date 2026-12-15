<div align="center">

<img src="https://github.com/Audrey-cn.png?size=96" width="72" height="72" style="border-radius: 50%;" alt="Audrey-cn" />

# SRW OG: The Moon Dwellers — Android ARM64 AOT Port

**PS4 x86-64 → Android ARM64 Ahead-of-Time Static Recompilation · Vulkan (Turnip) · Zero-Emulator Direct Touch**

[![Platform](https://img.shields.io/badge/Platform-Android%20ARM64%20(API%2026%2B)-3DDC84?style=flat-square&logo=android&logoColor=white)](https://developer.android.com/)
[![Graphics](https://img.shields.io/badge/Renderer-Vulkan%20%2B%20Turnip%201.4.370-AC162C?style=flat-square&logo=vulkan&logoColor=white)](https://www.vulkan.org/)
[![Release](https://img.shields.io/badge/Milestone-M6.1%20Hardened-0A66C2?style=flat-square)](#milestones--architecture)
[![APK](https://img.shields.io/badge/Release%20APK-14%20MB%20(R8)-6F42C1?style=flat-square)](#build-a-local-byog-copy)
[![BYOG](https://img.shields.io/badge/Assets-BYOG%20Only%20(Zero%20Copyrighted%20Data)-D97706?style=flat-square)](#legal--non-commercial-study-disclaimer)
[![License](https://img.shields.io/badge/License-GPL--2.0-blue?style=flat-square)](LICENSE)

<br />

<img src="docs/showcase/00_hero_lunar_battle.webp" alt="SRW OG: The Moon Dwellers running natively on Android ARM64 Vulkan" width="96%" />

*Real Android hardware capture (`Snapdragon 7+ Gen 2`, Turnip Vulkan 1.4.370, 5-tap CAS clarity, zero virtual gamepad clutter).*

</div>

---

## Real-Device Showcase (`Android ARM64 · M6.1`)

| Pilot Cut-In (`60 FPS · Hardware HEVC`) | Lunar Tactical Grid (`AOT Direct Touch`) |
| :---: | :---: |
| <img src="docs/showcase/01_cutin_720p_hevc.webp" alt="Pilot cut-in running smoothly on Android ARM64" width="100%" /> | <img src="docs/showcase/02_tactical_map_clean.webp" alt="Clean lunar tactical map with zero D-pad clutter" width="100%" /> |
| **7-Wing Aged Steel Rotary Wheel (Tactical Map)** | **Unified Intermission Rotary & Smart Scale** |
| <img src="docs/showcase/03_rotary_wheel_map.webp" alt="7-wing cold-blue steel rotary wheel on tactical map" width="100%" /> | <img src="docs/showcase/04_intermission_unified_rotary.webp" alt="Unified rotary wheel in intermission menu" width="100%" /> |

---

## Highlights & Engineering Achievements

- **Ahead-of-Time (AOT) Native ARM64 Execution**: Statically translates PS4 x86-64 binaries via `PS4Recomp` into native ARM64 C/C++ (`libmain.so`), avoiding dynamic JIT overhead on mobile CPUs.
- **Dual-Track Vulkan + Turnip ICD**: Uses the adapted `shadPS4` Vulkan backend with runtime Turnip (`libvulkan_freedreno.so`) loading on Adreno GPUs and automatic fallback to system Vulkan.
- **Console-Native Direct Touch (Zero Emulator Clutter)**:
  - **3D Ground-Plane Inverse Projection**: Tap tactical grid tiles and intermission menus directly — no permanent floating D-pad or face buttons.
  - **7-Wing Aged Steel Rotary Wheel**: Docked right-edge tab unfolds 2×/Smart Speed, Auto-Skip, Global Command, Unit Details, Switch Unit, and Smart Scale, visually aged to blend with native Banpresto UI.
  - **Seamless Gamepad Support**: Instant switch between Touch and Bluetooth/USB controllers.
- **Extreme Storage & Media Optimization**:
  - Seekable **Zstd-19 `.zpsarc`** VFS streaming + **720p HEVC `AMediaCodec` (`sw=0`)** hardware movie decode cut local BYOG footprint from **12 GB → 6.8 GB (-43%)**.
  - R8 + native symbol stripping keeps the Release APK at **14 MB**.
- **Native Persistence & M6.1 Hardening**: Pure-C `SaveDataDialog` for multi-slot Save/Load, `presented_touch_viewport` coordinate sync, lifecycle-safe pause/resume input state, and automated `test_release_apk.py` (8/8) BYOG content gates.

---

## Engineering Retrospective & Reusable Agent Skills

We documented the complete M0 → M6.1 journey and distilled the battle-tested methodologies into reusable **AI Agent Skills**:

- **[Engineering Retrospective (`M0 → M6.1`)](docs/engineering/porting-retrospective.md)** — Architecture diagrams, Vulkan/Turnip lessons, compression pipeline, and real-device verification gates.
- **[`skills/ps4-to-android-aot-porting`](skills/ps4-to-android-aot-porting/SKILL.md)** — End-to-end PS4 (x86-64/GCN/Orbis) → Android ARM64 AOT bring-up: 39-bit VA bounded arena, 6-pattern `HostPtr` audit, dual-track Turnip Vulkan, Orbis HLE quirks, and G0–G9 gates.
- **[`skills/aot-binary-direct-touch-bridging`](skills/aot-binary-direct-touch-bridging/SKILL.md)** — 4-round static semantic convergence on `code_NNN.s`, evidence-graded cursor offset verification, and `<0.1 ms` 3D ground-plane direct-touch memory bridging.
- **[`skills/retro-console-ui-craft`](skills/retro-console-ui-craft/SKILL.md)** — Asset forensics, retro resolution/aging alignment, and console-native UI replication.
- **[`skills/console-to-touch-ux`](skills/console-to-touch-ux/SKILL.md)** — Direct-touch inverse projection, contextual radial wheels, and 3-mode input ergonomics.
- **[`skills/game-port-perf-visual-compression`](skills/game-port-perf-visual-compression/SKILL.md)** — Seekable Zstd-19 VFS, hardware HEVC movie repack, CAS sharpening, and anti-fake-green QA gates.

---

## Build a Local BYOG Copy

> **Bring Your Own Game (BYOG)**: This repository contains **source code, build scripts, and documentation only**. It does **not** include game binaries, decrypted assets, keys, firmware, or pre-built playable APKs.

### Prerequisites
- **Host**: JDK 17, Android SDK Platform 35 & Build Tools `35.0.0`, NDK `28.2.13676358`, CMake `3.31.6`, Go toolchain.
- **Target Device**: ARM64 Android device (Android 8.0 / API 26+, Snapdragon + Turnip recommended).
- **Dependencies**:
  - `SDL3_ROOT` (ARM64 headers + `lib/libSDL3.so`) and `SDL3_SRC` (matching SDL3 source tree).
  - `ZSTD_ROOT` (compatible Zstandard source tree) and `FFMPEG_ROOT` (Android build, if enabled).
  - `TURNIP_ROOT` (directory containing `libvulkan_freedreno.so`; defaults to repo-local `third_party/turnip`).

### Compile & Package Locally

```sh
# 1. Initialize submodules
git submodule update --init --recursive

# 2. Generate local AOT C/C++ translation from your own legally obtained PS4 dump (keep local)
ps4-recomp -target android -compile=false -o build-android /path/to/your/local/eboot.bin

# 3. Build local playable R8 Release APK (unsigned unless SRW_RELEASE_* env vars are set)
#    Use --debug-key for a local test-signed release build on your own device
bash android/scripts/build_android.sh --release --debug-key
```

### Touch controls and scene resolution

Hold one finger anywhere on the game surface to set the left stick origin. Drag to steer, move back to center to stop, or lift to release. A drag never confirms a choice. Short taps keep the direct selection controls. The right-edge command wheel remains available.

On Adreno 840 with Turnip the default internal scene resolution is 720p. To override it, place a readable `render_scale.txt` next to `app0/` in the app's external files directory. Use one line, `scale=900`, `scale=1080` or `scale=720`, then restart the app. The Android controls retain the display resolution.

### Stage Your Local BYOG Data on Device
The runtime reads game data from external app storage — **never** from inside the APK:

```text
/sdcard/Android/data/dev.wie.ps4recomp/files/
└── app0/
    ├── guest_image.bin
    └── (your local BYOG .zpsarc / .cpk / data files)
```

### Release, R8, & CI Notes
- **GitHub CI** compiles and verifies an unsigned, **non-playable** Java/R8 shell against real SDL glue (`test_release_apk.py`). It never fetches, builds, or publishes BYOG data, translated guest code, or playable APKs.
- **Signing**: Local release signing requires all four variables (`SRW_RELEASE_KEYSTORE`, `SRW_RELEASE_STORE_PASSWORD`, `SRW_RELEASE_KEY_ALIAS`, `SRW_RELEASE_KEY_PASSWORD`); keep keystores outside the repository.
- **Never redistribute locally compiled APKs**: even without `app0/`, `libmain.so` contains statically translated guest code derived from your local dump.

---

## Credits & License

- **Android ARM64 Port, Direct Touch UX & M6.1 Hardening**: **[Audrey-cn](https://github.com/Audrey-cn)**
- **Upstream Foundations**: Built on [PS4Recomp](https://github.com/wie-project/PS4Recomp) (`wie-project`), with components and inspiration from `shadPS4`, `SDL3`, `Mesa Turnip`, and `OpenOrbis`.
- **License**: Source code is licensed under [GPL-2.0](LICENSE) (plus respective third-party notices). This license covers **code only** and does not grant rights to any commercial game assets or trademarks.

---

## Legal & Non-Commercial Study Disclaimer

This project is an independent, non-commercial **software preservation, AOT compilation, and mobile graphics research** study. It is not affiliated with, endorsed by, or sponsored by Bandai Namco Entertainment, B.B. Studio, or Sony Interactive Entertainment.

- Supply **only** game files you legally own.
- Do **not** commit, request, or share commercial executables, game dumps, extracted artwork, firmware, or decryption keys in issues or pull requests.

## Contact & Technical Exchange

Interested in AOT recompilation, Android Vulkan/Turnip tuning, or console-to-touch UX research? Feel free to open a GitHub Issue or reach out via my GitHub profile (**[@Audrey-cn](https://github.com/Audrey-cn)**).
