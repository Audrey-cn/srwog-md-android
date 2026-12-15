---
name: ps4-to-android-aot-porting
description: Battle-tested engineering methodology for porting closed-source PS4 (x86-64 / GCN / Orbis OS) games to Android ARM64 via Ahead-of-Time (AOT) static recompilation (PS4Recomp + shadPS4 Vulkan + Turnip ICD). Covers G0–G9 evidence-gated bring-up, Android 39-bit VA bounded arena design, 6-pattern Guest-to-Host pointer (HostPtr) auditing, AOT toolchain/ABI/signal forensics, dual-track Adreno Turnip Vulkan + vertex dirty-hash fixes, Orbis HLE quirks, and BYOG release hygiene. Triggers on "PS4移植", "PS4Recomp", "AOT静态重编译", "Android ARM64主机移植", "Turnip双轨Vulkan", "39-bit VA", "HostPtr审计", or porting any PS4/Orbis game to Android.
---

# PS4 → Android ARM64 AOT Porting Methodology

> Distilled from real-hardware bring-up (`M0 → M6.1`) of a commercial PS4 x86-64/GCN title on Snapdragon Android ARM64 without source code and without a JIT emulator.

---

## 1. Feasibility Gate & Evidence Ladder (G0–G9)

Before writing a line of Android code, validate ISA feasibility and enforce strict evidence-gated progression (**never build new features on top of a failed Gate**):

1. **ISA & Runtime Feasibility**:
   - **PS4 (x86-64 + GCN) → ARM64 AOT**: Proven viable (`PS4Recomp` + `shadPS4` Vulkan).
   - **PS Vita (ARMv7) → ARM64**: Viable.
   - **PS3 (PPC64/Cell SPU/RSX) → ARM64**: Do **not** use as an Android AOT base (SPU/RSX effectively requires a full emulator); use PS3 only as an asset/reference source.
2. **Host-First Baseline Mandatory**: Always bring up **G0–G3 on macOS/Linux first** (`HLE unresolved: 0`, repeatable title/menu/save screenshots, audio/video baseline) before touching Android. Separating game-logic HLE bugs from Android kernel/driver quirks saves weeks.
3. **G0–G9 Gate Ladder**:
   - **G0**: Legal BYOG base + update overlay extracted, `eboot.bin` SHA-256 & `overlay-map.tsv` verified.
   - **G1**: Host AOT boot ≥10 s to VFS/first frame, 0 SIGSEGV/SIGILL.
   - **G2**: `hle_report` reaches **`unresolved: 0`**.
   - **G3**: Repeatable host title/menu/save/AV baseline.
   - **G4**: Android **null-GPU** stability ≥10 min to first flip (bare-metal CLI + plain Activity without SurfaceView noise).
   - **G5**: Real-device **Vulkan first frame** (`clear/present`, 0 device loss).
   - **G6**: Interactive title & menus (Touch + Gamepad, native BCn or verified fallback).
   - **G7**: Audio (`AAudio`), Video (`AMediaCodec` hardware decode), and Save/Load cold-restart round-trip.
   - **G8**: Sustained real-device FPS/thermal/memory stability.
   - **G9**: Reproducible cold-install R8 Release APK + external BYOG staging.

---

## 2. Android 39-bit VA Memory Layout (Bounded Arena)

Desktop PS4 recompilers reserve **2 TB** of contiguous virtual address space (`guest_mem_sz = 0x20000000000`) because PS4 user pools + PRT apertures span up to ~1 TB.

**Critical Android Kernel Trap**:
- Most 4 KB-page Android ARM64 kernels compile with `CONFIG_ARM64_VA_BITS_39=y` (~512 GiB user VA ceiling).
- A 2 TB `mmap` **always fails** on 39-bit VA kernels — **`MAP_NORESERVE` does not help** (it is a VA space limit, not overcommit).
- **Do NOT blindly copy Vita's 4 GiB arena**: Measure the game's actual host G3 peak first (`recomp_vm_alloc_named_aligned` highest address + `direct` + `flexible` budgets + whether `sceKernelSetPrtAperture` is actually invoked).
- **Proven Pattern**: Use a **measured bounded arena** (e.g. `8 GiB`, `PS4_RECOMP_MEM=8G`, `mem_base = 0x200000000` covering ~3.25 GiB peak + 5.5 GiB direct/flexible with headroom) via `mmap(..., MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE)`. Keep `dm_phys_init()` a no-op on non-Apple platforms so it does not attempt a 128 GiB reservation.

---

## 3. Guest ↔ Host Pointer (`HostPtr`) 6-Pattern Audit

Desktop GPU shims (like `shadPS4` / `SRWOGMDRecomp/gpu`) frequently assume **`guest VA == host VA`** (`GuestBase == 0`). On Android's bounded arena (`GuestBase != 0`), any direct dereference of a guest address causes immediate `SIGSEGV` or silent corruption.

Before attempting G5 (first Vulkan frame), audit `video_core/` and `shader_recompiler/` across **6 search patterns** (`reinterpret_cast`, C-style `(u32*)/(u8*)`, `static_cast` pointers, `memcpy`/`span`/`XXH3` call sites, `float*` casts, fault handlers) and enforce these **5 mandatory seam contracts**:

1. **Single Choke Point for Shader Code**: Route `AmdGpu::GetParams` (`regs_shader.h`) through `HostPtr(vaddr)` so all `vk_pipeline_cache` and `shader_recompiler` GCN fetches automatically translate.
2. **Extended Userdata & Rasterizer Constants**: Wrap `ReadUdReg` (`shader_recompiler/info.h`) and all `vk_rasterizer` vertex/projection/clear-color/index-scan/motion-palette reads in `HostPtr`.
3. **PM4 Command Buffers (`Liverpool::SubmitGfx/SubmitAsc`)**: Always pass **host spans** (`span<const u32>(HostPtr(guest_addr), dword_count)`) — `liverpool.cpp` and `vk_draw_pipe` read `dcb.data()` directly.
4. **`SetGuestArena(base, size)` Initialization Contract**: Call `SetGuestArena` during GPU init with the exact `GuestContext::mem_base`. If left unset (`GuestBase() == 0`), `IsValidGpuMapping` silently returns `false` and skips every guest read!
5. **Page Fault Handler Translation**: Convert host fault addresses back to guest addresses (`host_fault - GuestBase()`) before handing them to `page_manager`.

---

## 4. AOT Toolchain, ABI & Signal Forensics

Watch out for these recurring high-severity build/runtime traps:

- **Rebuild `PS4Recomp` CLI from HEAD**: Prebuilt releases embed stale `pkg/runtime` via `go:embed`; always compile the CLI from HEAD before running `hle_report`.
- **`gcn-recompiler` Build-ID Mismatch**: CMake hashes SPIRV-Cross using absolute paths while the Go CLI sorts relative `../spirv-cross` paths. Point `GCN_SPIRV_CROSS_DIR` to a consistent canonical directory or align the path-sort order.
- **CMake Must Compile `pkg/runtime` Directly**: Never let Android CMake build a stale generated copy in `build-android/runtime/`; link `${PS4RECOMP_ROOT}/pkg/runtime` directly so runtime fixes always enter the APK.
- **Missing `-DRECOMP_ARM64_ASM=1` = Instant SIGSEGV**: Without this compile flag, `recomp_context.h` falls back to C ABI `fn(ctx)` when invoking AOT ARM64 assembly functions (`fn_0x...`), crashing immediately on the first `libc.prx` init call.
- **Isolate Early Boot with Bare-Metal CLI + Plain Activity**:
  - Build a headless `ps4_m0_cli` linked against `libguest_aot.a` and push to `/data/local/tmp` for fast crash iteration without APK/SurfaceView overhead.
  - Note: AOT assembly contains absolute shim relocations, so package it as a static archive (`libguest_aot.a`), not a standalone preemptible `.so`.
  - In Android `crash_handler`, decode ARM64 `ucontext_t` (`pc`, `regs`, `sp`, `fault_address`), mirror to `logcat` (`PS4CRASH`), and terminate with **`_exit(1)`** — calling normal `exit(1)` triggers `__cxa_finalize` and MIUI/RenderThread `FORTIFY` aborts on destroyed mutexes that mask the real guest crash.

---

## 5. Dual-Track Vulkan (Turnip) & Orbis HLE Pitfalls

### GPU & Vulkan on Android
- **Probe Capabilities Correctly**: Running `vkEnumeratePhysicalDevices` directly from `adb shell` often returns `0` due to shell/loader namespace restrictions. Use **`adb shell cmd gpu vkjson`** to confirm `textureCompressionBC=1` (direct BCn support avoids costly ASTC transcoding) and Vulkan 1.3/1.4 extensions.
- **Dual-Track Adreno Turnip ICD**: Stock vendor Adreno Vulkan drivers often miscompile GCN-translated SPIR-V. Load Mesa Turnip (`libvulkan_freedreno.so` via `libadrenotools` / `dlopen`, rootless) on Adreno with automatic fallback to system Vulkan on non-Adreno GPUs.
- **Essential GPU Fixes**:
  - **3D Vertex Explosion**: Enable CPU-write buffer-cache invalidation (dirty-hash check via `XXH3`) so dynamic CPU-updated vertex/constant buffers re-upload before draw.
  - **Turnip BGRA Swizzle & ASLR-Safe PSRT Cache**: Handle BGRA swapchain swizzle explicitly and never persist raw host pointers inside disk-cached shader/PSRT artifacts.
  - **Serialize Surface Ops**: Route `PrepareFrame` / `RegisterVideoOutSurface` through `Liverpool::SendCommand<true>` and enforce strict Vulkan VUID destruction order + `SurfaceHolder` fresh-surface lifecycle gates on pause/resume.

### Orbis OS HLE Quirks
- **60 Hz Refresh-Rate Assertion**: Many PS4 engines reject raw `60` in `OrbisVideoOutResolutionStatus.refreshRate` and expect the PS4 enum (`2` = `59.94 Hz`). Hard-map Android 60/120 Hz displays to enum `2` unless the game explicitly supports higher enums.
- **BSD `kqueue` → In-Process `equeue`**: Replace macOS/BSD `kqueue` syscalls with a portable POSIX in-process event queue (`equeue`).
- **Native System Replacements**:
  - `libSceSaveDataDialog` → Pure-C state machine persisting atomically under `Android/data/<pkg>/files/`.
  - `sceAudioOut` → `AAudio` callback mixer with per-port lock-free rings (plus WSOLA pitch-preserving 2× speedup if supported).
  - `sceVideodec` → Android `AMediaCodec` hardware H.264/HEVC (`sw=0` verified in `logcat`).
- **ADB Staging Permission Trap (`EACCES`)**: Pushing `app0/` via `adb push` can create shell-owned files unreadable by the app UID. Ensure world-readable/app-owned staging under `/sdcard/Android/data/<pkg>/files/app0/` and log `errno` in VFS `open()` failures.

---

## 6. BYOG Legal Hygiene & Release Gate

- **Strict Source-Only Public Repos**: Never commit PS4 dumps, `.pkg`, `.zpsarc`, `.cpk`, `guest_image.bin`, decrypted artwork, keys, or **locally compiled `libmain.so` / playable APKs** (AOT `libmain.so` contains statically translated game code derived from the user's dump).
- **Two-Track Release Gate**:
  - **Public CI**: Builds and verifies an unsigned, **non-playable** Java/R8 shell against real SDL glue (`test_release_apk.py` asserts zero copyrighted assets or private host paths).
  - **Local BYOG Build**: Uses `build_android.sh --release` with external keystore env vars (or `--debug-key` for personal device testing) and external `TURNIP_ROOT` / `app0/` staging.
- **Never Pack >4 GB Into One APK**: Android `PackageInstaller` / ZIP32 hits hard limits at 2–4 GB and duplicates storage during install. Keep the APK lean (~10–20 MB via R8 + strip) and stream external data from `Android/data/<pkg>/files/`.
