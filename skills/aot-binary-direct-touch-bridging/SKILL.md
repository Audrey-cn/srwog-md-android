---
name: aot-binary-direct-touch-bridging
description: Methodology for reverse-engineering closed-source AOT-recompiled console binaries (e.g., PS4 SELF -> code_NNN.s) to locate cursor/menu state offsets and bridge mobile screen taps directly into guest memory (<0.1 ms latency) with 3D ground-plane inverse projection and multi-aspect viewport sync. Triggers on "指哪点哪", "AOT直点", "AOT内存桥接", "反演光标内存", "code_*.s检索", "presented_touch_viewport", or replacing virtual D-pad macro tapping with true direct touch in a recompiled console port.
---

# AOT Binary Direct-Touch Bridging Methodology

> Distilled from implementing true `<0.1 ms` direct screen touch (intermission menu row jump + 3D tactical map ground-plane inverse projection) in a closed-source PS4 → Android ARM64 AOT port without original source code.

---

## 1. Why Direct-Touch Bridging Beats Virtual D-Pads & Macro Tapping

Simulating repeated virtual D-pad presses to move a console cursor across a 20-item menu or a 3D tactical grid feels sluggish, desynchronizes on frame drops, and makes a native mobile port feel like an emulator.

In an **AOT-recompiled** port, the guest memory arena is directly addressable in-process (`GuestBase() + vaddr`). By locating the exact guest cursor/menu state fields, a touch tap can write the target index or grid coordinate directly in **0.04–0.08 ms** while keeping 100% of the original game's UI, combat, AI, and sound logic intact.

---

## 2. Static Semantic Convergence on AOT Assembly (`code_NNN.s`)

Closed-source console executables (such as PS4 SELF headers `4f 15 3d 1d`) are often rejected by standard ELF reverse-engineering tools. However, AOT recompilers emit `code_NNN.s` chunks that preserve **every original x86-64 instruction as a comment** alongside full `fn_0x<guest_addr>` symbols (500k+ functions in `libguest_aot.a`).

Use **4-round static semantic convergence** to pinpoint navigation state objects in seconds instead of manually reading ARM64 assembly:

1. **Round 1 — Input Bitmask Filter**: Grep original x86 comments for DPAD bitmask tests matching the HLE pad header (e.g., `TEST <reg>, 0x(10|20|40|80)` for UP/RIGHT/DOWN/LEFT). Typically narrows to ~500–1,000 hits.
2. **Round 2 — Multi-Direction Function Grouping**: Keep only functions testing **≥3 distinct directional masks** inside the same `fn_0x...` body (~50–80 candidates).
3. **Round 3 — Unit-Step Mutation Filter**: Require `±1` arithmetic (`INC`, `DEC`, `ADD/SUB <reg>, 0x1`, or `LEA [reg-0x1]`) within the directional branches (~20–40 candidates).
4. **Round 4 — Orthogonal Paired-Offset Signature**: Require `UP` & `DOWN` branches to write the **same struct offset** (`[RBX+0xY]`) and `LEFT` & `RIGHT` branches to write a **different struct offset** (`[RBX+0xX]`).
   - In practice, this narrows **593,438 functions down to 1–3 exact cursor/menu handlers**!

---

## 3. Evidence-Graded Verification (Never Blind-Write Guest Memory)

Never write touch coordinates to a guest offset on a hunch — writing the wrong struct corrupts game state or crashes later. Classify every candidate strictly into 3 tiers:

| Evidence Tier | Meaning | Action |
| :--- | :--- | :--- |
| **Confirmed** | Exact function, base register, and struct offsets (`+0x40`, `+0x44`) verified directly in AOT x86 comments and matching HLE pad masks. | Safe to instrument. |
| **Inferred** | Behavioral clues (e.g., `IMUL reg, col, 0x14` wrapping every 20 rows indicates a paginated menu list rather than an unbounded 2D map). | Requires runtime confirmation before writing. |
| **Unconfirmed** | Ambiguous whether the struct drives the 2D tactical grid or a list menu. | **Do NOT write yet.** |

**Minimum Runtime Confirmation Experiments**:
- **HLE Anchor Trace**: Trace which `fn_0x*` consumes the bitmask returned by `scePadReadState` during the target scene (title, intermission, or tactical map).
- **Live Guest Arena Diff**: Capture two read-only snapshots of the guest arena before and after pressing one D-pad direction on real hardware; diff adjacent `u32` pairs to lock `(gridX, gridY)` or `selectedRow` with 100% certainty. (Remove any temporary memory-dump hook before release!)

---

## 4. Screen-to-Guest Coordinate Mapping & Viewport Sync

### 2D Menus (Intermission / Lists)
- Map screen tap `(tx, ty)` into normalized game coordinates `(gx, gy)` using the **actual presented Vulkan viewport** (never raw window width/height!).
- Hit-test against the known menu row bounding boxes → write `selectedRow` directly → inject a single clean confirm pulse (`PAD_CIRCLE` / `PAD_CROSS` per region) only when the user taps an already-focused or directly-targeted item.

### 3D Tactical Maps (Ground-Plane Inverse Projection)
- Intercept the active camera/projection matrices from the rasterizer constant hook (`OnConstants` / `projection_data`, translated via `HostPtr`).
- Unproject the normalized touch ray onto the tactical ground plane (`y = tileHeight` or plane intersection) to compute `(worldX, worldZ) → (gridX, gridY)`.
- Guard every floating-point transform with **`isfinite` / NaN checks** and clamp `(gridX, gridY)` strictly to valid map bounds before writing guest memory.

### Multi-Aspect Viewport Synchronization (`presented_touch_viewport`)
- When supporting multiple display scale modes (e.g., Full-Bleed Stretch / Smart Scale / Native 16:9 letterbox), **publish the exact `VkViewport` / presenter destination rectangle** atomically from the render thread to the input layer.
- Reject or clamp taps outside the presented rect in 16:9 letterbox mode so tapping black bars never triggers unintended menu clicks.

---

## 5. Thread-Safety & Lifecycle Hardening

1. **Serialize Touch Handoff**: Touch events arrive on Android's UI/SDL thread while guest memory and GPU constants update on the guest/render threads. Queue or atomic-snapshot direct-touch requests and apply them at a deterministic frame/input boundary (e.g., inside `scePadReadState` polling) — never race raw writes from the UI thread.
2. **Scene-Aware Gating**: Enable direct-touch writes **only** when the game is confirmed to be in the matching interactive scene (tactical map or intermission menu). Disable during cutscenes, battle animations, loading screens, and `SaveDataDialog` modals.
3. **Pause/Resume & Cancel Hygiene**: On `ACTION_CANCEL`, focus loss, or `onPause()`, immediately flush pending touch states and release any synthetic confirm buttons so backgrounding never leaves stuck inputs.
