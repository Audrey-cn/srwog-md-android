package dev.wie.ps4recomp;

import android.graphics.BlurMaskFilter;
import android.graphics.Canvas;
import android.graphics.LinearGradient;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.Shader;

/** Native-size command plates. Only geometry is scaled; labels are drawn in physical pixels. */
final class CommandPainter {
    static final int ICE = HudTheme.ICE;
    static final int GOLD = HudTheme.GOLD;
    static final int CYAN = HudTheme.CYAN;

    private final Paint ink = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint type = new Paint(Paint.ANTI_ALIAS_FLAG | Paint.SUBPIXEL_TEXT_FLAG);
    private final Paint panel = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint feather = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Path outline = new Path();
    private final Path glyph = new Path();
    private final float density;
    private final float fontScale;

    CommandPainter(float density, float scaledDensity) {
        this.density = density;
        fontScale = Math.min(1.2f, scaledDensity / density);
        type.setTypeface(HudTheme.TYPEFACE);
        type.setTextAlign(Paint.Align.CENTER);
        type.setFakeBoldText(true);
        ink.setStrokeJoin(Paint.Join.ROUND);
        ink.setStrokeCap(Paint.Cap.ROUND);
        feather.setStyle(Paint.Style.STROKE);
        feather.setStrokeJoin(Paint.Join.ROUND);
        feather.setMaskFilter(new BlurMaskFilter(0.95f, BlurMaskFilter.Blur.NORMAL));
        panel.setShader(new LinearGradient(0, -22, 0, 22,
                new int[]{HudTheme.FILL_TOP, HudTheme.FILL_MID, HudTheme.FILL_BOTTOM},
                new float[]{0, .42f, 1}, Shader.TileMode.CLAMP));
        outline.moveTo(-79, -8);
        outline.lineTo(-64, -22);
        outline.lineTo(79, -22);
        outline.lineTo(69, 12);
        outline.lineTo(58, 22);
        outline.lineTo(-79, 22);
        outline.close();
    }

    private void label(Canvas c, String text, float x, float y, float px,
                       float maxWidth, int color, int alpha) {
        type.setColor(color);
        type.setAlpha(alpha);
        type.setTextSize(px * fontScale);
        float measured = type.measureText(text);
        if (measured > maxWidth) type.setTextSize(type.getTextSize() * maxWidth / measured);
        c.drawText(text, Math.round(x), Math.round(y - (type.ascent() + type.descent()) / 2), type);
    }

    void wing(Canvas c, int index, String caption, float x, float y, float width, float height,
              int accent, boolean pressed, float opacity) {
        float sx = width / 160f, sy = height / 46f;
        int alpha = Math.round(255 * opacity);
        c.save();
        c.translate(x, y);
        c.scale(sx, sy);
        panel.setAlpha(alpha);
        c.drawPath(outline, panel);
        ink.setStyle(Paint.Style.FILL);
        ink.setColor(accent);
        ink.setAlpha(Math.round(alpha * (pressed ? .32f : .065f)));
        c.drawPath(outline, ink);
        // Feathered halo under the crisp hairline keeps the plate edges soft against the art.
        feather.setColor((Math.round(alpha * HudTheme.FEATHER_ALPHA * (pressed ? 1.35f : 1f)) << 24)
                | (accent & 0xffffff));
        feather.setStrokeWidth(pressed ? 3.4f : 2.6f);
        c.drawPath(outline, feather);
        ink.setStyle(Paint.Style.STROKE);
        ink.setStrokeWidth(pressed ? 2.2f : 1.2f);
        ink.setColor(pressed ? 0xffffffff : accent);
        ink.setAlpha(alpha);
        c.drawPath(outline, ink);
        ink.setStrokeWidth(2.4f);
        c.drawLine(-63, -20, -31, -20, ink);
        c.drawLine(33, 20, 57, 20, ink);
        ink.setStrokeWidth(1);
        ink.setAlpha(alpha / 3);
        c.drawLine(-39, -12, -39, 12, ink);
        ink.setAlpha(alpha);
        ink.setStrokeWidth(2);
        c.translate(-57, 0);
        drawSymbol(c, index);
        c.restore();
        float size = Math.min(18 * sx, height * .42f);
        label(c, caption, x + 12 * sx, y, size, 94 * sx, HudTheme.TEXT, alpha);
    }

    private void drawSymbol(Canvas c, int index) {
        glyph.rewind();
        switch (index) {
            case 0: // Speed
            case 1: // Skip
            case 5: // Auto-skip
                for (int x = -8; x <= 0; x += 8) {
                    glyph.moveTo(x, -6);
                    glyph.lineTo(x + 6, 0);
                    glyph.lineTo(x, 6);
                }
                if (index != 0) c.drawLine(10, -7, 10, 7, ink);
                if (index == 5) c.drawLine(-8, 10, 8, 10, ink);
                break;
            case 2: // Command list
                for (int y = -6; y <= 6; y += 6) {
                    c.drawPoint(-8, y, ink);
                    c.drawLine(-3, y, 8, y, ink);
                }
                break;
            case 3: // Unit details
                c.drawCircle(0, 0, 9, ink);
                c.drawPoint(0, -4, ink);
                c.drawLine(0, 0, 0, 5, ink);
                break;
            case 4: // Two independently tappable halves
                glyph.moveTo(-4, -5);
                glyph.lineTo(-9, 0);
                glyph.lineTo(-4, 5);
                glyph.moveTo(4, -5);
                glyph.lineTo(9, 0);
                glyph.lineTo(4, 5);
                break;
            case 8: // Controller
                c.drawRoundRect(-10, -6, 10, 6, 4, 4, ink);
                c.drawLine(-7, 0, -2, 0, ink);
                c.drawLine(-4.5f, -2.5f, -4.5f, 2.5f, ink);
                c.drawPoint(3, 1.5f, ink);
                c.drawPoint(6, -1.5f, ink);
                break;
            case 7: // Adjustment sliders
                for (int y = -6; y <= 6; y += 6) {
                    c.drawLine(-9, y, 9, y, ink);
                    c.drawCircle(y == 0 ? 4 : -4, y, 2, ink);
                }
                break;
            case 6: // Aspect ratio
                c.drawRoundRect(-10, -7, 10, 7, 1, 1, ink);
                c.drawRect(-5, -3, 5, 3, ink);
                break;
        }
        c.drawPath(glyph, ink);
    }

    void hub(Canvas c, float x, float y, float scale, float rotation, float opacity) {
        float unit = density * scale;
        int alpha = Math.round(255 * opacity);
        c.save();
        c.translate(x, y);
        c.rotate(rotation);
        c.scale(unit, unit);
        ink.setStyle(Paint.Style.FILL);
        ink.setColor(HudTheme.FILL_MID);
        ink.setAlpha(alpha);
        c.drawCircle(0, 0, 31, ink);
        feather.setColor((Math.round(alpha * HudTheme.FEATHER_ALPHA) << 24)
                | (HudTheme.ICE & 0xffffff));
        feather.setStrokeWidth(3.4f);
        c.drawCircle(0, 0, 31, feather);
        ink.setStyle(Paint.Style.STROKE);
        ink.setStrokeWidth(1);
        ink.setColor(ICE);
        ink.setAlpha(alpha / 2);
        c.drawCircle(0, 0, 26, ink);
        ink.setAlpha(alpha);
        ink.setStrokeWidth(2);
        for (int angle = 0; angle < 360; angle += 90) {
            c.drawArc(-30, -30, 30, 30, angle + 6, 78, false, ink);
        }
        c.restore();
        label(c, "收起", x, y, 16 * unit, 41 * unit, HudTheme.TEXT, alpha);
    }
}
