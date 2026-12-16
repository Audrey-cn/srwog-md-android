package dev.wie.ps4recomp;

import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.LinearGradient;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.RadialGradient;
import android.graphics.RectF;
import android.graphics.Shader;

/**
 * Native command wheel painter. Each wing (armour plate + symbol + label) and
 * the hub (metal ring + rivets + "收起" label) are baked together into one
 * renderScale ARGB bitmap and upscaled with bilinear filtering, so foreground
 * text, icons and the plate share the soft optical character of the 720p game.
 */
final class CommandPainter {
    static final int ICE = HudTheme.ICE;
    static final int GOLD = HudTheme.GOLD;
    static final int CYAN = HudTheme.CYAN;

    private static final float HUB_EXTENT = 42f; // logical dp radius incl. diffuse shadow

    private final Paint ink = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint type = new Paint(Paint.ANTI_ALIAS_FLAG | Paint.SUBPIXEL_TEXT_FLAG);
    private final Paint bitmapPaint = new Paint(Paint.ANTI_ALIAS_FLAG | Paint.FILTER_BITMAP_FLAG);
    private final Paint hubPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Path glyph = new Path();
    private final RectF dst = new RectF();
    private final HudPlate.Chrome iceChrome = new HudPlate.Chrome();
    private final HudPlate.Chrome cyanChrome = new HudPlate.Chrome();
    private final HudPlate.Chrome goldChrome = new HudPlate.Chrome();
    private final WingCard[] wingCards = new WingCard[9];
    private final float density;
    private final float fontScale;
    private final float renderScale;
    private final float wingBaseW;
    private final float wingBaseH;
    private Bitmap hubCard;
    private int hubW, hubH;

    private static final class WingCard {
        Bitmap bitmap;
        int w, h;
        String caption;
        int accent;
        boolean pressed;
        boolean baked;
    }

    CommandPainter(float density, float scaledDensity) {
        this.density = density;
        fontScale = Math.min(1.2f, scaledDensity / density);
        renderScale = HudPlate.renderScale(density);
        type.setTypeface(HudTheme.TYPEFACE);
        type.setTextAlign(Paint.Align.CENTER);
        type.setFakeBoldText(true);
        ink.setStrokeJoin(Paint.Join.ROUND);
        ink.setStrokeCap(Paint.Cap.ROUND);
        float chamfer = density * 10f;
        float border = density * 3.0f;
        configureChrome(iceChrome, ICE, chamfer, border);
        configureChrome(cyanChrome, CYAN, chamfer, border);
        configureChrome(goldChrome, GOLD, chamfer, border);
        // Canonical wing canvas slightly larger than the largest animated draw
        // size; it is scaled into the animated destination rect at runtime.
        wingBaseW = density * 186f;
        wingBaseH = wingBaseW * 46f / 160f;
    }

    private void configureChrome(HudPlate.Chrome chrome, int accent, float chamfer, float border) {
        chrome.configure(HudTheme.PLATE_TOP, HudTheme.PLATE_MID, HudTheme.PLATE_BOTTOM,
                HudTheme.BORDER, accent, chamfer, border, renderScale);
    }

    private HudPlate.Chrome chromeFor(int accent) {
        if (accent == CYAN) return cyanChrome;
        if (accent == GOLD) return goldChrome;
        return iceChrome;
    }

    private void label(Canvas c, String text, float x, float y, float px,
                       float maxWidth, int color, int alpha) {
        type.setTextSize(px * fontScale);
        float measured = type.measureText(text);
        if (measured > maxWidth && measured > 0f) {
            type.setTextSize(type.getTextSize() * maxWidth / measured);
        }
        float baseline = Math.round(y - (type.ascent() + type.descent()) / 2f);
        float tx = Math.round(x);
        // Light dark ambient shadow (0xcc040814).
        type.setColor(0xff040814);
        type.setAlpha(Math.round(alpha * 0.80f));
        c.drawText(text, tx, baseline + Math.max(1f, px * 0.055f), type);
        type.setColor(color);
        type.setAlpha(alpha);
        c.drawText(text, tx, baseline, type);
    }

    void wing(Canvas c, int index, String caption, float x, float y, float width, float height,
              int accent, boolean pressed, float opacity) {
        WingCard card = wingCards[index];
        if (card == null) {
            card = new WingCard();
            wingCards[index] = card;
        }
        if (card.bitmap == null) {
            card.w = Math.max(1, Math.round(wingBaseW * renderScale));
            card.h = Math.max(1, Math.round(wingBaseH * renderScale));
            card.bitmap = Bitmap.createBitmap(card.w, card.h, Bitmap.Config.ARGB_8888);
            card.baked = false;
        }
        if (!card.baked || card.accent != accent || card.pressed != pressed
                || !caption.equals(card.caption)) {
            card.caption = caption;
            card.accent = accent;
            card.pressed = pressed;
            card.baked = true;
            card.bitmap.eraseColor(0);
            Canvas off = new Canvas(card.bitmap);
            off.scale(card.w / wingBaseW, card.h / wingBaseH);
            drawWingCard(off, index, caption, accent, pressed);
        }
        float hw = width * 0.5f, hh = height * 0.5f;
        dst.set(x - hw, y - hh, x + hw, y + hh);
        bitmapPaint.setAlpha(Math.max(0, Math.min(255, Math.round(255f * opacity))));
        c.drawBitmap(card.bitmap, null, dst, bitmapPaint);
    }

    private void drawWingCard(Canvas canvas, int index, String caption, int accent,
                              boolean pressed) {
        float w = wingBaseW, h = wingBaseH;
        chromeFor(accent).drawDirect(canvas, 0, 0, w, h, pressed ? 1f : 0f);
        float sx = w / 160f, sy = h / 46f;
        canvas.save();
        canvas.translate(w * 0.5f, h * 0.5f);
        canvas.scale(sx, sy);
        ink.setStyle(Paint.Style.STROKE);
        ink.setStrokeWidth(pressed ? 2.3f : 1.9f);
        ink.setColor(pressed ? HudTheme.TEXT : accent);
        ink.setAlpha(255);
        canvas.translate(-57f, 0f);
        drawSymbol(canvas, index);
        canvas.restore();
        float size = Math.min(18f * sx, h * 0.42f);
        label(canvas, caption, w * 0.5f + 12f * sx, h * 0.5f, size, 94f * sx,
                HudTheme.TEXT, 255);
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

    private void ensureHubCard() {
        if (hubCard != null) return;
        int size = Math.max(1, Math.round(2f * HUB_EXTENT * density * renderScale));
        hubW = hubH = size;
        hubCard = Bitmap.createBitmap(size, size, Bitmap.Config.ARGB_8888);
        Canvas off = new Canvas(hubCard);
        off.scale(hubW / (2f * HUB_EXTENT), hubH / (2f * HUB_EXTENT));
        off.translate(HUB_EXTENT, HUB_EXTENT);
        drawHubCard(off);
    }

    private void drawHubCard(Canvas canvas) {
        // Multi-stop diffuse shadow halo around the iris ring.
        Paint paint = hubPaint;
        paint.setStyle(Paint.Style.FILL);
        paint.setShader(new RadialGradient(0, 0, HUB_EXTENT,
                new int[]{0x00040a16, 0x00040a16, 0x2e040a16, 0x48040a16, 0x22040a16, 0x00040a16},
                new float[]{0f, 0.70f, 0.78f, 0.84f, 0.92f, 1f}, Shader.TileMode.CLAMP));
        paint.setAlpha(255);
        canvas.drawCircle(0, 0, HUB_EXTENT, paint);

        // Thick blue-steel gradient outer ring (radius 26.1..31).
        paint.setShader(new LinearGradient(-31f, -31f, 31f, 31f,
                new int[]{0xffcfe4f4, 0xffa8d0ee, 0xff6296c6, 0xff366090, 0xff24415f},
                new float[]{0f, 0.18f, 0.45f, 0.74f, 1f}, Shader.TileMode.CLAMP));
        canvas.drawCircle(0, 0, 31f, paint);

        // Deep indigo glass core.
        paint.setShader(new LinearGradient(0, -26f, 0, 26f,
                new int[]{HudTheme.PLATE_TOP, HudTheme.PLATE_MID, HudTheme.PLATE_BOTTOM},
                new float[]{0f, 0.42f, 1f}, Shader.TileMode.CLAMP));
        canvas.drawCircle(0, 0, 26.1f, paint);
        paint.setShader(null);

        // Inner shadow lip + subtle ring hierarchy.
        paint.setStyle(Paint.Style.STROKE);
        paint.setStrokeCap(Paint.Cap.ROUND);
        paint.setStrokeJoin(Paint.Join.ROUND);
        paint.setColor(0x88040a16);
        paint.setStrokeWidth(1.5f);
        canvas.drawCircle(0, 0, 26.1f, paint);
        paint.setColor(0x99a9c3d9);
        paint.setStrokeWidth(1.35f);
        for (int angle = 0; angle < 360; angle += 90) {
            canvas.drawArc(-23f, -23f, 23f, 23f, angle + 14f, 62f, false, paint);
        }
        paint.setColor(0x40a9c3d9);
        paint.setStrokeWidth(0.8f);
        canvas.drawCircle(0, 0, 20.4f, paint);

        // Four small anchor rivets on the steel ring.
        paint.setStyle(Paint.Style.FILL);
        for (int angle = 0; angle < 360; angle += 90) {
            double rad = Math.toRadians(angle - 90);
            float rx = (float) (Math.cos(rad) * 28.55f);
            float ry = (float) (Math.sin(rad) * 28.55f);
            paint.setColor(0x99040a16);
            canvas.drawCircle(rx, ry, 1.65f, paint);
            paint.setColor(0xffe8f2fb);
            canvas.drawCircle(rx, ry, 1.0f, paint);
        }

        // Baked label shares the same renderScale softness as the ring.
        label(canvas, "收起", 0f, 0f, 16f, 41f, HudTheme.TEXT, 255);
    }

    void hub(Canvas c, float x, float y, float scale, float rotation, float opacity) {
        ensureHubCard();
        float unit = density * scale;
        int alpha = Math.round(255 * opacity);
        c.save();
        c.translate(x, y);
        c.rotate(rotation);
        c.scale(unit, unit);
        dst.set(-HUB_EXTENT, -HUB_EXTENT, HUB_EXTENT, HUB_EXTENT);
        bitmapPaint.setAlpha(Math.max(0, Math.min(255, alpha)));
        c.drawBitmap(hubCard, null, dst, bitmapPaint);
        c.restore();
    }
}
