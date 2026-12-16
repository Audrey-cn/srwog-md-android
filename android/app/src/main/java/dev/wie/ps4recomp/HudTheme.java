package dev.wie.ps4recomp;

import android.graphics.Typeface;

/**
 * Single source of truth for the in-game Banpresto steel/glass HUD skin.
 *
 * Every menu plate, status badge, dialog, toolbar and the optional virtual pad pulls
 * its palette, border weight, chamfer and typeface from here so the overlay stays
 * visually coherent with the aged 720p game art and never drifts into per-widget colors.
 */
final class HudTheme {
    private HudTheme() {}

    // Semantic accents (shared by the rotary wheel, badges, picker and confirmation chips).
    static final int ICE = 0xff9accff;
    static final int CYAN = 0xff7ff5ee;
    static final int GOLD = 0xffffd47d;
    static final int DANGER = 0xffff8484;
    static final int DANGER_TEXT = 0xffffa6a6;

    // Type.
    static final int TEXT = 0xfff6fbff;
    static final int TEXT_MUTED = 0xffbdd7e8;

    // Borders.
    static final int BORDER = 0xff8bcfff;
    static final int BORDER_SOFT = 0xaa8bcfff;
    static final int BORDER_STRONG = 0xffd9efff;

    // Plate fills: one hue ramp from the rotary wheel to every ChamferDrawable surface.
    static final int FILL_TOP = 0xff274a77;
    static final int FILL_MID = 0xff12274c;
    static final int FILL_BOTTOM = 0xff0a1733;
    static final int PLATE_TOP = 0xf0274a77;
    static final int PLATE_MID = 0xfa12274c;
    static final int PLATE_BOTTOM = 0xff0a1733;
    static final int PLATE_SOFT_TOP = 0xd61b3658;
    static final int PLATE_SOFT_MID = 0xd012274c;
    static final int PLATE_SOFT_BOTTOM = 0xc808172d;
    static final int DANGER_TOP = 0xe23c1a28;
    static final int DANGER_MID = 0xde2d1521;
    static final int DANGER_BOTTOM = 0xd428101c;

    // Chrome details.
    static final int GLINT = 0xffdceeff;
    static final int SLIDER_TRACK = 0xff587998;

    // Optional virtual pad: rounded touch keys share the HUD accent/ink language.
    static final int PAD_INK = 0xdd091627;
    static final int PAD_WELL = 0x6408162b;
    static final int PAD_BASE = 0x98041426;
    static final int PAD_STICK = 0xf1203954;
    static final int PAD_STICK_ACTIVE = 0xff117199;
    static final int PAD_EDGE = BORDER_STRONG;
    static final int PAD_ACTIVE = CYAN;
    static final int PS_CIRCLE = 0xffff6d77;
    static final int PS_CROSS = 0xff79b9ff;
    static final int PS_TRIANGLE = 0xff63f5ce;
    static final int PS_SQUARE = 0xffff9ad7;

    // Shape and typography.
    static final int CHAMFER_DP = 8;
    static final float FEATHER_ALPHA = 0.26f; // subtle low-alpha halo, never a heavy glow
    static final Typeface TYPEFACE = Typeface.create("sans-serif-medium", Typeface.NORMAL);
    static final Typeface TYPEFACE_BOLD = Typeface.create("sans-serif-medium", Typeface.BOLD);
}
