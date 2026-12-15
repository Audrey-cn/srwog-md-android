# Engineering Retrospective: SRW OG: The Moon Dwellers (PS4 → Android ARM64 AOT)

> **Project**: `Audrey-cn/srwog-md-android` · **Milestones**: M0 → M6.1 (Release-Hardened)
> **Scope**: Technical post-mortem covering Ahead-of-Time (AOT) x86-64 → ARM64 static recompilation, dual-track Vulkan driver loading, GPU pipeline & vertex dirty-hash optimization, 43% asset/movie compression (`12 GB → 6.8 GB`), console-native direct-touch UX, and M6.1 multi-thread/BYOG release hardening.

---

## 1. Architecture Overview

Unlike dynamic binary translation (DBT) emulators that burn mobile CPU/battery translating x86-64 blocks at runtime, this port statically recompiles the PS4 executable ahead of time into native **ARM64 C/C++** linked directly against a lean Android runtime:

```text
PS4 x86-64 ELF (BYOG local dump)
        │  [Host AOT Recompiler: ps4-recomp -target android]
        ▼
Generated C/C++ (build-android/, local-only)
        │  [Android NDK 28 + Clang + LTO + R8]
        ▼
app-release.apk (14 MB) ───► libmain.so + SDL3 + shadPS4 Vulkan + Turnip ICD
        │
        ├──► VFS Layer: Seekable Zstd-19 (.zpsarc) + 720p HEVC (AMediaCodec sw=0)
        ├──► Input Layer: 3D Ground-Plane Direct Touch + 7-Wing Aged Rotary Wheel + Gamepad
        └──► System Layer: Pure-C SaveDataDialog + Lifecycle-Safe State Machine
```

---

## 2. Key Engineering Milestones (M0 → M6.1)

| Milestone | Core Problem | Engineering Solution | Verified Result |
| :--- | :--- | :--- | :--- |
| **M0–M1: AOT Boot & Render** | PS4 x86-64 syscalls, GCN shaders, and Adreno proprietary Vulkan quirks caused black screens or crashes on Snapdragon devices. | Adapted `PS4Recomp` + `shadPS4` Vulkan backend to Android ARM64; bundled **dual-track Vulkan loader** (Turnip Mesa `1.4.370` ICD on Adreno with clean fallback to system Vulkan). | Cold boot straight into title, intermission, 3D tactical map, and mecha battle animations at full speed. |
| **M2: Native Persistence** | PS4 `sceSaveDataDialog` blocked saving/loading on Android with no native OS modal. | Implemented a **pure-C `SaveDataDialog`** backed by atomic Android external-files persistence (`Android/data/dev.wie.ps4recomp/files`), preserving full multi-slot Save/Load semantics. | 100% end-to-end Save & Load verified across cold restarts (`m2c-load-restored`). |
| **M3–M4: Zero-Emulator Touch UX** | Traditional floating D-pad/face buttons made a native ARM64 port feel like a cheap emulator and obscured SRPG maps. | Built **AOT Direct Touch** (3D ground-plane inverse projection + menu hit-testing) paired with a docked right-edge trigger that unfolds a **7-wing aged cold-blue steel rotary wheel** (2×/Smart Speed, Auto-Skip, Global Command, Unit Details, Switch Unit, Smart Scale). | Zero permanent virtual gamepad clutter; instant seamless switching between Touch & Bluetooth/USB Gamepad. |
| **M5: Extreme Compression & Clarity** | Raw PS4 BYOG data exceeded **12 GB**, and 1080p software-decoded cutscenes spiked CPU/thermals; raw vector overlays clashed with 720p/1080p console art. | 1. **Seekable Zstd-19 `.zpsarc`** archive streaming with zero-copy block cache.<br>2. **720p HEVC hardware decode** (`AMediaCodec`, `sw=0`) for `.slim.cpk` movies.<br>3. **Edge-protected 5-tap CAS** sharpening & retro-aged rotary textures.<br>4. **R8 + native strip** on Release APK. | Data shrunk **12 GB → 6.8 GB (-43%)**; Release APK shrunk to **14 MB**; hardware video decode (`sw=0`) verified on Snapdragon 7+ Gen 2 (`marble`). |
| **M6.1: Production Hardening** | Multi-threaded touch/lifecycle races, stale viewport mapping during smart scaling, and public-repo BYOG hygiene. | 1. **Release & BYOG Hygiene**: Strict `test_release_apk.py` (8/8) content gate ensuring zero copyrighted assets or private host paths ever leak into CI or APKs.<br>2. **Native Runtime Hardening**: Fixed audio/video/Vulkan thread shutdown ordering and `presented_touch_viewport` coordinate synchronization.<br>3. **Input Lifecycle State**: Guarded pause/resume, focus loss, and touch-cancel state transitions so backgrounding never leaves stuck inputs. | `864/864` native targets + R8 Release Gate PASS; verified live on `marble` with 0 crashes. |

---

## 3. Hard-Won Lessons & Pitfalls

1. **Dual-Track Vulkan (`libvulkan_freedreno.so`) Is Mandatory on Adreno**: Stock vendor Adreno Vulkan drivers often miscompile complex GCN-translated SPIR-V shaders or lack dynamic-rendering edge features. Loading Turnip via `dlopen` with safe runtime fallback eliminated driver-specific geometry glitches without breaking non-Adreno devices.
2. **Retro UI Integration Beats "Crisp Vector Overlays"**: Pure high-DPI vector menus over a PS4 SRPG look pasted-on. Applying controlled downsampling, 0.4–0.8 texel edge feathering, and palette alignment to the 7-wing steel rotary wheel made custom touch controls visually indistinguishable from native Banpresto UI.
3. **Never Pack >4 GB Into a Monolithic APK**: Android's `PackageInstaller` and ZIP32/APK v2–v3 tooling hit hard practical limits around 2–4 GB and duplicate storage during install. Keeping the APK ultra-lean (**14 MB**) while streaming seekable `.zpsarc` + `.slim.cpk` from `Android/data/<pkg>/files/` makes updates instant and storage predictable.
4. **Anti-Fake-Green Verification**: Every milestone was gated not just on host unit tests, but on **real Snapdragon Android hardware (`marble`)** via ADB logcat assertions (`AMediaCodec video/hevc sw=0`, zero fatal signals, live framebuffer screenshots).

---

## 4. Reusable Agent Skills Extracted

All cross-project methodologies distilled from this port (and sibling console ports) are bundled directly in this repository under [`skills/`](../../skills/):

- [`skills/ps4-to-android-aot-porting/SKILL.md`](../../skills/ps4-to-android-aot-porting/SKILL.md) — End-to-end PS4 (x86-64/GCN/Orbis) → Android ARM64 AOT bring-up, 39-bit VA bounded arena, 6-pattern `HostPtr` audit, dual-track Turnip Vulkan, and G0–G9 gates.
- [`skills/aot-binary-direct-touch-bridging/SKILL.md`](../../skills/aot-binary-direct-touch-bridging/SKILL.md) — 4-round static semantic convergence on `code_NNN.s`, evidence-graded offset verification, and `<0.1 ms` 3D ground-plane direct-touch bridging.
- [`skills/retro-console-ui-craft/SKILL.md`](../../skills/retro-console-ui-craft/SKILL.md) — Asset forensics, retro resolution/aging alignment, and console-native menu replication.
- [`skills/console-to-touch-ux/SKILL.md`](../../skills/console-to-touch-ux/SKILL.md) — Direct-touch inverse projection, contextual radial wheels, and 3-mode (Touch / Gamepad / Keyboard) input ergonomics.
- [`skills/game-port-perf-visual-compression/SKILL.md`](../../skills/game-port-perf-visual-compression/SKILL.md) — Seekable Zstd-19 VFS, hardware HEVC movie repack, CAS clarity, and anti-fake-green verification gates.
