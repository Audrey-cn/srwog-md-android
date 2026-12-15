---
name: retro-console-ui-craft
description: Methodology and asset pipeline for replicating native console game menus, tabs, HUD cards, and bitmap typography when adding new UI features to game ports (PSV/PS4/Switch/3DS/Web/Android). Covers asset forensics first (atlas & glyph reuse), retro resolution/aging alignment (downsampling, feathering, desaturation), anti-web-form console layouts, and real-asset visual verification. Triggers on "复刻原生菜单", "标签做旧", "主机卡片生成", "UI融合度", "复古像素/油画风格UI", "仿原版标签/菜单", or adding new settings/tabs to any game port.
---

# Retro Console UI Craft（原生主机菜单复刻与做旧融合技能）

When adding new tabs, settings pages, radial menus, or HUD cards to a console/handheld game port, **the #1 visual failure mode is "modern high-DPI web-app/emulator sticker smell"**: razor-sharp 1px vector borders, pitch-black opaque modal dialogs, Bootstrap-style rounded button grids, high-DPI system fonts, and oversaturated colors floating on top of a soft, low-resolution painted or 720p/544p console world.

Follow this 4-stage pipeline whenever creating or modifying port UI.

---

## Stage 1 — Asset Forensics First（拆包复用优先，绝不盲目手画）

Before writing a single line of CSS, Canvas, or Android `Paint`, inspect the game's actual shipped UI atlases / rig manifests:

1. **Inspect composite rigs before assuming text is baked**:
   - Many console UI tabs (e.g., Vanillaware `Interface/rig.json.br` `LIST_A1..H1`) are **NOT** monolithic images — they are composed of **reusable chrome quads** (iron border, gradient bar, jewel socket, active glow track) **+ individual bitmap letter quads**.
   - If the target word's glyphs exist across sibling tabs (e.g. synthesizing `INPUT` from `LIST_B1` `U` + `LIST_G1` `I/N/P/T`), **clone the native clip tracks & active animations at runtime** and inject into the engine's own render pipeline (`view.paint()`). Result: 100% authentic chrome, pixel density, font, and hover/glow animation with zero fake CSS.
2. **Reuse native panel & bar primitives**:
   - Check for existing native multi-row frames (`MULTI_F_*`), highlight bands (`MULTI_B_*`), and gauges (`VOLUME_A/B`, HP/EXP bars).
   - Never cover an existing native tab or float a modal over an existing detail panel (`STATUS / Gold / PlayTime`): insert cleanly into the native tab roster and toggle the native detail-suppression flag (`details = true`) so the new page occupies the native content region cleanly.

---

## Stage 2 — Resolution & Aging Alignment（分辨率与做旧对齐管线）

When a new UI element cannot be 100% composed from native atlas quads (e.g. localized CJK radial slices, custom icons, or HTML/Android overlays), **explicitly match the host game's era, resolution, and optical softness**:

### A. Pre-Rendered / Baked Sprite Cards (Android / Native / WebGL)
Use an offline aging pipeline (Python/Pillow or Canvas) so **text and frame age together as a single texture** — never draw crisp 3× system-font text directly on top of a soft pre-rendered card:
1. **Render at 1× base** with bold/medium weight matching native stroke thickness + subtle dark ambient text shadow (`0xcc040814`, `1–2px` offset).
2. **Match host render resolution (Optical Downsample-Upsample)**:
   - For 720p/544p console ports on 1080p–1440p phones: downsample the composite card (frame + baked label) by **`0.60×–0.70×`** (`Image.BILINEAR` / `LANCZOS`), then upscale back to target size with **`BILINEAR`** (or apply `GaussianBlur(radius=0.6–0.9)` on the decorative layer).
   - Keep text contrast `>= 4.5:1` while eliminating harsh sub-pixel vector aliasing.
3. **Color & Saturation Discipline**:
   - Sample exact RGB/Alpha from the game's real panels (never invent bright `#FF`/`#EBCD8B` vector accents or pure `#000` black).
   - Desaturate new accent colors by **15–25%** and lower luminance to match surrounding HUD chrome.
   - Add subtle low-frequency grain (`±3–4 / 255`) or faint scanline/parchment tooth if the native HUD carries texture.
4. **Edge Feathering**:
   - Feather outer borders by **`0.5–0.8` source texels** (soft ink shadow + inner bevel) so edges melt into the game world instead of cutting like a razor.

### B. Live DOM / Canvas Overlays (Web Ports)
- Apply decorative softening **only to chrome/backing layers** (`backdrop`/frame), keeping interactive text crisp enough to read (`>= 4.5:1`), while avoiding `1px solid` high-contrast vector outlines.
- Match the host panel's **actual translucency** (typically `rgba(..., 0.65–0.78)` rich deep tint — e.g. sapphire-navy blue, NOT `0.96` pitch-black!) so the painted background softly breathes through.
- **Light-Parchment Ink Contrast Rule**: When switching a panel from a dark shell to a warm light-parchment / wood plaque, audit EVERY inherited text token (titles, corner counters like `持有 0`, keycaps, disabled button labels) and darken them to rich umber/brown ink (`#3A2616`–`#6E563E`, `>= 4.5:1`) so nothing washes out on light parchment.

---

## Stage 3 — Anti-Web-Form Console Layout Rules（去网页表单化铁律）

Never build a console settings/pause page like a Tailwind/Bootstrap web modal:

| Anti-Pattern (Web / Emulator Smell) | Console-Native Replacement |
| :--- | :--- |
| Giant opaque pitch-black rectangle covering 75% of the screen | Translucent host-tinted panel (`0.68–0.76` alpha) with generous breathing margin showing the game world around & through it |
| Wide sparse 3×3 mobile dashboard grid leaving 70% empty void | **Compact classic RPG Command Window** (e.g. `max-width: 290px`, 2-column frameless primary list + slim utility rail) letting the 3D world breathe |
| Top-right web `返回` / `×` close button when sibling native menus have none | Natural console exit: click another left-column tab, click empty backdrop, or press `Esc` / gamepad `B` |
| OS/PC vertical scrollbar track inside a console settings panel | Hide browser scrollbar (`scrollbar-width: none` / `::-webkit-scrollbar { display: none }`) and render a subtle glowing faceted downward scroll chevron (`— ▾ —`) that auto-hides at bottom |
| Raw OS Unicode emojis (`🎒`, `🛡️`, `🔨`) in game menus | Crisp local monochrome/gold inline SVG console icons matching the HUD frame |
| Every unselected option wrapped in a `border-radius: 6px; border: 1px solid` box grid | **Frameless, airy text rows/columns** separated only by subtle hairlines (`rgba(..., 0.14–0.18)`) |
| Heavy dark-grey accordion bars (`Section -`) | Clean typographic section headers with subtle underline or diamond divider |
| Chunky 32–40px flat HTML `<input type="range">` blocks | Slender `4–6px` tapered illuminated gauge tracks + small diamond/jewel thumb echoing native HP/Volume gauges |
| Static bordered focus rings on all items | **Only the active/hovered/focused item** illuminates with a soft translucent horizontal selection band + glowing diamond `◆` / classic RPG triangle `▸` |

---

## Stage 4 — Real-Asset Visual Gate（真资产肉眼终审）

1. **Never approve UI changes from headless/mock synthetic screenshots alone** — synthetic fixtures lack the real painted background, real alpha blending, and real atlas font weight.
2. **Stale-Port Anti-Fake-Green Check**: Before running browser gates or capturing screenshots against a local preview server, always verify with `lsof -i :<port>` (or bind a fresh strict port) so an old background server never silently serves a stale build!
3. **Always capture real-asset screenshots on BOTH mobile landscape (e.g. `844×390` / `852×393`) and desktop (`1280×720`)** showing:
   - Overview (new tab sitting alongside all native tabs — verify identical height, width, alignment, border, font, and inactive jewel state);
   - Active state (new tab glowing + right-hand panel open — verify zero overlap with native tabs, zero bleed-through of hidden `STATUS` panels, proper translucency, and zero web-form box clutter).
3. Inspect the actual PNGs visually (`read_file`) before merging or presenting to the user.
