---
name: console-to-touch-ux
description: >-
  Native mobile touch-control, contextual dynamic UI, and 3-mode input (touch /
  gamepad / keyboard) design methodology for porting console or PC games to
  Android, iOS, and mobile Web. Use whenever designing, reviewing, or refactoring
  touch controls, HUD ergonomics, contextual interaction pills, screen-ratio
  adaptation, or multi-device input prompts for any game port ("触屏适配",
  "手机端按键", "动态交互按钮", "手柄/触屏三态", "console-to-touch").
---

# Console-to-Touch UX Methodology (Living Standard · v1.0)

## Overview

Design touch interfaces for ported console/PC games that feel like **native mobile games** (e.g. *Genshin Impact*, *Wuthering Waves*, official *Dragon Quest Builders Mobile*) — **never** like an emulator gamepad slapped onto glass.

> **Living Skill Policy**: This skill is symlinked from a single source of truth (`devkit/skills/console-to-touch-ux/`). Whenever real-device playtesting reveals a better ergonomic pattern or edge case, refine the rule and record the date in §5 (Field Calibration Log) — all local agents inherit updates automatically.

---

## When to Use

Design, review, or refactor mobile game touch controls and HUDs, including transitions between touch, gamepad, and keyboard.

## Key Patterns

### Principle 1 — Genre-First Reduction (Never Clone a 14-Button Gamepad)
Choose the control paradigm strictly by game genre (full blueprints in [genre-blueprints.md](references/genre-blueprints.md)):
- **Action / ARPG / Sandbox**: Invisible floating left thumbstick (gentle tilt = walk, full tilt = run; optional `fixed` toggle in settings) + **3–4 permanent core combat buttons** on the right.
- **Turn-Based SRPG / Tactics / Visual Novel**: **Zero permanent virtual gamepad**. Use the whole viewport as an intuitive touchpad (tap = confirm, 2-finger tap = cancel, swipe anywhere = directional cursor step pulses, long-press = fast-forward) + a collapsible `<5%` edge dock for frequent shortcuts (`△/□/L1/R1/Options`).
- **Any Non-Combat Overlay** (menus, dialogs, confirm boxes, shops, inventories, skill rings, maps, title screens): **100% hide all virtual sticks and combat buttons** (`hidden` + `pointer-events: none`) and make **every option directly tappable/scrollable** — ban virtual D-pad navigation in touch mode.

### Principle 2 — Unify Shared or Mutually Exclusive Actions
Never split one logical action into two permanent buttons:
- If the original console game uses one swing button for both attacking enemies and breaking blocks/objects (e.g. DQB1 `□/Y`), unify them into **one primary button (`挥击`)**.
- If movement walk vs run is controlled by analog stick magnitude, **delete the `步行` button**.
- If two special triggers are mutually exclusive in context (e.g. *Odin Sphere* absorb floating Phozon vs release Phozon into a sapling), unify them into **one contextual action slot**.

### Principle 3 — Dynamic Dual-State / Contextual Morphing Buttons
Let a single core button dynamically change its label, icon, accent, and enabled state based on held item or combat state:
- **Item-driven morphing**: holding a block/furniture → `放置` (with 3D placement ghost); holding a consumable/herb/food → `使用` (hide placement ghost); holding a weapon or empty slot → softly muted/disabled.
- **Resource/state-driven morphing**: Phozon nearby → purple `吸`; sapling nearby + stored Phozon → gold-green `灌`; neither → hidden (`0` footprint).
- **Threshold-triggered bursts**: ultimate/rage gauge full → pulsing highlight button appears cleanly above primary; uncharged → hidden.
- **Emergency contextual pill**: low HP (`<35%`) during combat with healing items in bag → offer 1-tap healing pill (e.g. `🍎 吃果 +30HP`) in the upper-right interaction lane; disappears once healed or out of combat.

### Principle 4 — Zone-Aware HUD Morphing (Safe Zone Unloading)
Adapt visible controls to the current room/zone:
- **Safe towns / villages / hubs / attics**: automatically unload pure combat buttons (`挡`, `闪`, combat skill shortcut), freeing 85%–95% of the viewport for art & exploration while keeping movement, jump (if needed), top-corner bag/menu icons, world tap, and contextual pills.
- **Combat rooms / active encounters**: smoothly fade combat controls back in.

### Principle 5 — Direct World Tap + Contextual Floating Pills
Never dedicate permanent right-hand combat buttons to `交谈`, `拾取`, `开箱`, `进门`, or `使用工作台`:
- **Direct world tap**: screen-to-world hit-test (2D bounding box with ≥28px padding, or 3D raycast distinguishing camera drag vs short tap) lets players tap NPCs, speech bubbles, chests, drops, workbenches, and portals directly, with subtle ripple feedback.
- **Contextual floating pills**: when within interaction range, display 1–2 crisp semantic pills (`💬 交谈`, `✨ 拾取`, `🔨 使用石切台`, `🚪 进入区域`) in a dedicated upper-right interaction lane; auto-hide the moment the player walks away (and hide redundant static bottom prompts to avoid double banners).

### Principle 6 — Physical Touch Ergonomics, Safe Inset & Diegetic Soft-Edge Aesthetics
Never scale buttons purely by unconstrained viewport percentages, and never slap harsh arcade/emulator outlines onto game art:
- **Primary action**: `clamp(58px, 14vmin, 72px)` — **MUST be inset cleanly from the physical bottom-right corner** (right `clamp(26px, 5vw, 44px)`, bottom `clamp(22px, 6vh, 38px)`) so the thumb lands naturally without fighting screen corners or palm rejection.
- **Natural Thumb Arc (Muscle Memory)**: place **`跳` (Jump) ABOVE the primary attack button (`~270°–295°`)** so the thumb flicks naturally upward to jump; place **`闪` (Dodge) upper-left (`~225°`)** and **`挡` (Guard) left (`~185°`)** — never bury `跳` below-left of `攻`.
- **Secondary combat & contextual actions**: `clamp(44px, 10.5vmin, 56px)` — **ban `<44px` micro-buttons** (thumb accuracy floor).
- **Corner utility icons**: `clamp(34px, 8vmin, 42px)` with ≥44px touch target padding.
- **Diegetic Soft-Edge Blending (No Harsh Arcade Borders)**: derive button palette, typography, and subtle icon accents from the game's own art style; use soft translucent fills (`0.40–0.60` resting opacity) and feathered low-contrast edges so controls blend into the painting and only glow softly on press. For 3D invalid/blocked placement states, use a muted low-opacity hairline (`≤0.25` alpha), never an aggressive bright-red solid block.
- **Single Collapsible JRPG Menu Hub (Zero Button Walls)**: never sprawl 4–6 system buttons (`旅行 / 委托 / 制作 / 装备 / 保存`) across the left or top edge! Collapse all non-combat management screens into **ONE compact JRPG menu badge (`菜单`, `38–44px`) anchored cleanly beside the top-left HP/status HUD** (just like *Genshin* / *DQ* mobile). Tapping it opens a clean parchment/themed drawer (suspending combat touch controls); tapping outside closes it immediately.
- **Responsive HUD & modal caps**: constrain mobile-landscape hotbars (e.g. `height: clamp(42px, 11vh, 54px); max-width: min(56vw, 460px)`) so they never collide with right-thumb controls; cap desktop/ultrawide modals with `max-width` to prevent stretched PC boxes.
- **Portrait handling**: never hard-block startup with a dead-end portrait gate; show a dismissible non-blocking banner (`全屏横屏` + `继续游玩`) only on real small portrait touchscreens.

### Principle 7 — Pure 3-Mode Input Isolation + Touch Precision Aid
Track `InputMode = 'keyboard' | 'touch' | 'gamepad'` dynamically by the last real hardware input:
- **Touch mode**: **zero keyboard keycaps** anywhere (HUD, tooltips, item rings, skill lists, shops, dialogs); touch overlay visible only during active gameplay.
- **Gamepad mode**: **zero touch overlay**, full D-Pad/A/B focus navigation, button glyphs (`ⒶⒷⓍⓎ LB/RB`), optional rumble.
- **Keyboard mode**: **zero touch overlay**, clean keycap hints + mouse direct-click.
- **3D / fine-aim compensation**: keep free camera pitch/yaw (avoid adding extra vertical-aim mode buttons), tighten reach to console comfort distance around the player body, add **smart proximity cavity/hole snap** for building, and render a **3D glowing wireframe + translucent ghost preview** in the target empty voxel (green/cyan = valid, red = blocked).

---

## 2. Screen Aspect Ratio & Fullscreen Policy (Mobile Native)

For fixed-aspect console binaries (e.g. 16:9 PS4) running on wider phones (e.g. 20:9):
- Enable notch/cutout extension (`LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES`) + sticky immersive bars so hardware bars never eat screen area.
- **Never default to Cover/Crop** (cuts off top/bottom tactical HUD and dialogue boxes).
- Provide user-selectable scaling modes: **Stretch Fullscreen** (0 crop, 0 black bars — preferred when slight horizontal stretch is acceptable), **Smart Stretch** (cap distortion ≤12%), and **Original 16:9 Fit**.

---

## 3. Mandatory Verification Gate (Anti-Fake-Green)

Before declaring any touch/UI milestone complete, verify every item in [qa-assertions-checklist.md](references/qa-assertions-checklist.md) via both automated geometric assertions AND visual screenshot inspection (`read_file`):
1. Permanent right-hand combat keys `≤ 4` (ARPG) or `0` (SRPG); every clickable touch button `≥ 44px`.
2. Zero geometric overlap between: touch buttons ↔ hotbar, corner buttons ↔ chapter/skip badges, contextual pills ↔ minimap.
3. Overlay/dialog/menu/shop/ring states have **visible combat button count === 0**.
4. Touch-mode screenshots have **zero leaked keyboard letters** across ALL screens (not just HUD).
5. Real end-to-end touch actions verified (move via floating stick, world tap, contextual pill, direct menu tap, reload persistence).

---

## 4. Reference Blueprints
- [genre-blueprints.md](references/genre-blueprints.md) — Concrete button maps & interaction flows for 3D Sandbox ARPG, 2D Side-Scroll ARPG, and Turn-Based SRPG/AVG.
- [qa-assertions-checklist.md](references/qa-assertions-checklist.md) — Automated Playwright / ADB assertions and visual review checklist.

---

## 5. Field Calibration Log (Iterate Here)
- **2026-12-15 (v1.4)**: Hardened 3-mode ownership & sub-screen purity from *DQB1* v2.4, *Odin Sphere* v2.5, and *Moon Dwellers* M6 audits:
  - **Single-Device Input Ownership**: Never sum movement axes across keyboard + gamepad + touch simultaneously; enforce one active device owner, and require real rising-edge button presses or analog stick deflection past deadzone before switching from touch to gamepad.
  - **Sub-Screen Touch Purity**: Audit ALL modals/workbenches/rings (not only HUD) so `Esc / Q / E / Enter / WASD` keycaps vanish completely in `input-touch` mode, and route `ACTION_CANCEL` / `pointercancel` cleanly without firing tap actions.
  - **Topmost Modal Focus Stack**: Track the actual open-order modal stack (never DOM order) and skip `inert` ancestors so stacked open/close always restores the exact prior focus.
  - **Stable Pointer Tracking**: Bind rotary wheels and floating sticks to a locked `pointerId` rather than touch index `0`.
- **2026-12-14 (v1.3)**: Upgraded SRPG Blueprint C to **Zero-Emulator-Smell Native Architecture** (*SRW OG: The Moon Dwellers*): eliminated all permanent `L1/R1/手柄` corner pills; mapped OS edge-back → cancel, 2-finger pinch → map zoom, 2-finger swipe → unit/tab cycle; adopted a `3dp` edge handle → **Holographic Tactical Radial HUD** (B) + compact chamfered settings card (A).
- **2026-12-14 (v1.2)**: Added **Single Collapsible JRPG Menu Hub** pattern (collapse `旅行/委托/制作/装备/保存` into 1 sleek menu icon beside the top-left HP HUD instead of sprawling 5 buttons across the left or top edge).
- **2026-12-14 (v1.1)**: Real visual review calibration from *Odin Sphere* v1.7 & *DQB1* v1.5 screenshots:
  - **Ergonomics**: moved primary `攻` inward from screen corner (avoid corner/palm dead zone) and relocated `跳` **above** `攻` (`~270°–295°`) instead of lower-left to match natural thumb upward flick.
  - **Aesthetics**: banned harsh high-contrast arcade borders; mandated game-theme-matched feathered soft-edge translucent buttons (`0.40–0.60` idle, soft glow on press) and muted low-opacity 3D invalid-placement previews (no loud red blocks).
- **2026-12-14 (v1.0)**: Distilled from live real-device & mobile-emulation testing across 3 active ports:
  - *DQB1 (3D Sandbox Web)*: merged Attack+Dig → `挥击` (3 permanent right keys), dynamic `放置/使用`/disabled button, rejected extra height-toggle button in favor of free-camera smart hole-snap + 3D ghost box, added `clamp()` caps after catching hotbar/badge overlaps.
  - *Odin Sphere (2D ARPG Web)*: cut 13 permanent buttons → 4 core + contextual pills + 0-occlusion overlays; caught `<32px` contextual dots, safe-zone combat clutter, shop/ring keyboard leaks, and designed unified `吸/灌` + combat shortcut skill + low-HP heal pill.
  - *SRW OG Moon Dwellers (PS4 SRPG Android)*: designed 0-gamepad full-screen gesture touchpad + edge dock + cutout fullscreen stretch (vs crop).
