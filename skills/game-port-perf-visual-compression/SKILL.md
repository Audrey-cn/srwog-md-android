---
name: game-port-perf-visual-compression
description: Battle-tested engineering methodology for game ports (WebGL/Three.js, Android Vulkan/ARM64 AOT, desktop) covering four pillars: (1) Frame-rate & frame-pacing (60–120Hz decoupled interpolation, draw-call batching, pipeline caches, zero-leak memory gates); (2) Rendering & visual clarity upgrades (true-layer aerial perspective, edge-protected 5-tap CAS, tiered oblique AF, bevel lighting, TSL/GLSL presets); (3) Extreme asset & binary compression (WebP/Opus/Meshopt/Brotli-11, seekable Zstd-19 VFS archives, 720p HEVC hardware-decoded movie repack, R8/strip); and (4) Anti-fake-green verification gates. Triggers on "帧率提升", "渲染增强", "画质优化", "极限压缩", "体积瘦身", "稳帧", "画质档位", or optimizing any game port.
---

# Game Port Performance, Visual Enhancement & Extreme Compression

When porting console/PC games to Web (WebGL/Three.js) or Mobile (Android ARM64/Vulkan), naive ports suffer from **stuttering frame pacing, blurry or oversharpened shaders, multi-gigabyte bloat, and silent GPU/memory leaks**. Apply these four battle-tested engineering pillars.

---

## Pillar 1 — Frame Rate, Frame Pacing & Determinism（帧率提升与稳帧）

1. **Decouple Display Interpolation from Gameplay Logic (60 / 90 / 120Hz)**:
   - Never mutate logical world/projectile/collision coordinates with render interpolation (`alpha`).
   - Maintain **double-buffered ID + generation render snapshots** so gameplay ticks run at a fixed logical cadence while presentation interpolates smoothly to 90/120Hz.
   - **Mandatory Gate**: 600-tick determinism test proving 60Hz / 90Hz / 120Hz produce **byte-identical** logical state and zero RNG drift.
2. **Draw-Call Batching & Scratch Reuse (Zero Per-Frame GC)**:
   - Group adjacent static/animated quads sharing material & blend state — **always flush at `actorAt` depth boundaries** so characters interleave cleanly with foreground/background layers.
   - Reuse fixed-size scratch arrays, light pools (e.g. 8-slot pool), and ghost geometry pools across frames (zero `new Float32Array` / `new Geometry` in hot render loops).
   - **Mandatory Gate**: Pixel-exact A/B comparison (`diff = 0`) between batched and unbatched paths before enabling by default.
3. **Shader / Pipeline Warmth & Native GPU Sync**:
   - On Vulkan/Android: persist `VkPipelineCache` to disk for sub-second cold boot; use native BCn textures directly when `textureCompressionBC=1` instead of CPU ASTC transcoding.
   - When hardware write-watch (`mprotect` + `SIGSEGV`) is too expensive on mobile arenas, use **XXH3 dirty-hash tracking** on dynamic vertex/index ranges before draw submission to prevent stale-geometry vertex explosions.
4. **Zero-Leak Resource Lifecycle**:
   - Dispose every WebGL geometry, texture array material, offscreen canvas, and `Blob` URL (`URL.revokeObjectURL`) on room/skin teardown.
   - **Dynamic Post-FX Lifecycle**: When hot-switching quality tiers (`high ↔ low`), dynamically attach/detach the post-processing pipeline and explicitly dispose every owned `Pass` / `Bloom` / `Blur` render target (never leave half-disposed targets leaking across 20× tier switches).
   - **Unclamped Frame-Pacing Telemetry**: Measure raw un-clamped `requestAnimationFrame` delta intervals for real `p95` / `p99` stutter detection — never average clamped simulation `dt` (which hides real frame hitches).
   - **Mandatory Gate**: 10–30 step `A → B → A` scene-churn test asserting bounded textures, geometries, buffers, canvases, Blob URLs, and JS heap.

---

## Pillar 2 — Rendering Enhancement & Visual Clarity（渲染增强与画质优化）

1. **Three-Tier Quality Presets (`eco` / `balanced` / `storybook`)**:
   - `eco`: direct render, zero post-FX overhead, lower DPR cap for battery/low-end GPUs.
   - `balanced`: clean 1×–1.5× clarity, subtle lighting.
   - `storybook` / High: full post-FX + high DPR + high AF, live hot-switchable without resetting gameplay RNG or leaking render targets.
2. **Shader Correctness & Painterly Clarity**:
   - Audit all GLSL `smoothstep(edge0, edge1, x)` calls — inverted bounds (`edge0 > edge1`) are undefined across Metal/ANGLE/Adreno drivers!
   - **True-Layer Aerial Perspective**: compute haze/depth tint from true scene `actorAt` depth bands instead of flat screen-space fog so foreground heroes pop while distant castles recede naturally.
   - **Edge-Protected 5-Tap CAS (Contrast Adaptive Sharpening)**: sharpen painterly brush strokes without creating white ringing halos on dark outlines; pair with ultra-subtle dark-area film grain to eliminate 8-bit banding.
   - **Tiered Oblique Anisotropic Filtering (2× / 4× / 8×)**: apply AF only to oblique ground/platform surfaces clamped to actual GPU `maxAnisotropy`, keeping front-facing 2D sprite atlases isolated from mip-bleed.
   - **3D Voxel / Stylized Bevel Lighting**: ensure bevel normals respect point/directional light attenuation so edges catch warm rim highlights without glowing in shadow.
3. **PS4-Grade Motion Feel**:
   - Per-layer locomotion cross-fade (preserve matched layers even when 1 atlas layer swaps), confirmed heavy-hit hitstop (visual pose hold only — never stall logic timers), bounded world-space weapon tip ribbon trails, and reduced-motion-safe camera damping.

---

## Pillar 3 — Extreme Asset & Binary Compression（极限体积压缩）

Always compress **offline into read-only, seekable, zero-copy runtime formats** — never decompress multi-GB archives into RAM at boot.

### A. Web / Browser Ports
1. **Textures**: Lossy/near-lossless **WebP** (`q=82–88`, `method=6`) for painted backgrounds & sprites; preserve lossless/high-q for UI/font atlases.
2. **Audio**: **Opus-only** (`.opus` / `.webm`, 64–96 kbps for BGM, 48–64 kbps for SFX/voice) — cuts audio footprint by 60–80% vs MP3/WAV with zero perceptual loss.
3. **3D Geometry**: **Meshopt** quantization/compression (verify per-mesh safety, e.g. 11/11 safe meshes; skip if vertex attributes require float precision).
4. **JSON / Rig Manifests & HTTP Transport**: Pre-compress static `.json` / `.js` / `.wasm` with **Brotli-11 (`.br`)** + Gzip fallback; serve via RFC 9110-compliant `Accept-Encoding` q-weight negotiation + `Vary` + `HEAD Range`.

### B. Native / Android Ports (Multi-GB Console Games)
1. **Archive VFS (`.zpsarc` Seekable Zstd-19)**:
   - Re-compress zlib/uncompressed game archives offline into **1 MiB seekable Zstd-19 blocks** with an uncompressed TOC + SHA-256 bit-exact verification (`0` file mismatches).
   - Mount transparently in `vfs` with automatic fallback; **release the global VFS mutex during block decompression** so multi-threaded streaming never stalls.
2. **Video Repack (720p HEVC + Hardware Decode)**:
   - Demux container streams (e.g. `.cpk` / `.usm`), transcode video track offline to **1280×720 HEVC**, preserve original audio track & PTS timestamps byte-for-byte, and route Annex-B HEVC NALs (VPS/SPS) to hardware `AMediaCodec video/hevc` (`sw=0`). Typical savings: **~75% video size reduction** (e.g. `5.89 GiB → 1.49 GiB`).
3. **Binary / APK Slimming**:
   - Enable R8 `minifyEnabled=true` + `shrinkResources=true` + native symbol stripping (`-Wl,--gc-sections`) with explicit JNI `-keep` rules. Typical savings: **~50% APK size reduction** (e.g. `30 MB → 15 MB`).

---

## Pillar 4 — Anti-Fake-Green Verification Gates（防假绿性能与画质门禁）

Never trust synthetic benchmarks or single-frame screenshots alone:
1. **Determinism**: 60/90/120Hz 600-tick logical state hash match.
2. **Batch Parity**: A/B pixel diff `= 0` with identical clock & camera.
3. **Memory Churn**: 10–30 step route loop (`A → B → A`) with strict upper bounds on textures, geometries, canvases, Blob URLs, and heap.
4. **Real-Device Proof**: Headless Metal/ANGLE or real Android device (`dumpsys meminfo` PSS, live FPS, `AAudio` non-zero RMS / `dropped=0`, hardware codec `sw=0`, and real-asset visual screenshot audit).
