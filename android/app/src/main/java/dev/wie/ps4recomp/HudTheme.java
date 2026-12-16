package dev.wie.ps4recomp;

import android.graphics.Typeface;

/**
 * Single source of truth for the in-game Banpresto steel/glass HUD skin.
 *
 * The palette is sampled from the shipped mecha wing art and the original
 * dialogue window: translucent deep-sea cobalt/indigo glass (alpha 0.78-0.85),
 * desaturated cold silver-steel borders and clean cold-white type. Accents are
 * reserved for active/confirm states and stay low-saturation.
 */
final class HudTheme {
    private HudTheme() {}

    // Semantic accents (shared by the rotary wheel, badges, picker and confirmation chips).
    static final int ICE = 0xffa9c3d9;
    static final int CYAN = 0xff8bc2c9;
    static final int GOLD = 0xffd8be8e;
    static final int DANGER = 0xffc98b8b;
    static final int DANGER_TEXT = 0xffe0abab;

    // Type.
    static final int TEXT = 0xfff2f6fa;
    static final int TEXT_MUTED = 0xffc0d0dc;
    static final int TEXT_DIM = 0xff93a6b8;
    static final int TEXT_SHADOW = 0xcc040814;
    static final int SHADOW_EDGE = 0x66040a16;

    // Borders: cold silver steel-blue, desaturated ~20% from the source art.
    static final int BORDER = 0xff9fb9cd;
    static final int BORDER_SOFT = 0xb39fb9cd;
    static final int BORDER_STRONG = 0xffc3d6e3;

    // Plate fills: one translucent deep-sea indigo ramp (alpha 0.78-0.85).
    static final int PLATE_TOP = 0xd81e3160;
    static final int PLATE_MID = 0xd016264e;
    static final int PLATE_BOTTOM = 0xc70f1a3a;
    static final int PLATE_SOFT_TOP = 0xc91c2d55;
    static final int PLATE_SOFT_MID = 0xc7152448;
    static final int PLATE_SOFT_BOTTOM = 0xc70f1a3a;
    static final int DANGER_TOP = 0xd03a202d;
    static final int DANGER_MID = 0xcc2c1824;
    static final int DANGER_BOTTOM = 0xc724131d;

    // Chrome details.
    static final int GLINT = 0xffdce7f0;
    static final int SLIDER_TRACK = 0xcc101f3c;

    // Optional virtual pad: muted deep translucent ink and cold silver edges.
    static final int PAD_INK = 0xb00e1b33;
    static final int PAD_WELL = 0x5c0c1930;
    static final int PAD_BASE = 0x8c0d1b34;
    static final int PAD_STICK = 0xc71d3054;
    static final int PAD_STICK_ACTIVE = 0xcc6e9ba3;
    static final int PAD_EDGE = 0x999fb9cd;
    static final int PAD_EDGE_ACTIVE = 0xcc8bc2c9;
    static final int PAD_ACTIVE = 0xcc8bc2c9;
    static final int PS_CIRCLE = 0xffd28f96;
    static final int PS_CROSS = 0xff90b2d2;
    static final int PS_TRIANGLE = 0xff8cc9bd;
    static final int PS_SQUARE = 0xffd29bc0;

    // Shape and typography.
    static final int CHAMFER_DP = 8;
    static final Typeface TYPEFACE = Typeface.create("sans-serif-medium", Typeface.NORMAL);
    static final Typeface TYPEFACE_BOLD = Typeface.create("sans-serif-medium", Typeface.BOLD);
}
