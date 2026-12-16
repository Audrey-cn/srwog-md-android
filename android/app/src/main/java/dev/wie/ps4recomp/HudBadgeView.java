package dev.wie.ps4recomp;

import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.RectF;
import android.view.View;

/**
 * Top status badge whose armour plate, bevel, lattice, label and shadow are
 * baked together into one renderScale-scaled ARGB bitmap and upscaled with
 * bilinear filtering, so the label shares the plate's optical softness.
 */
final class HudBadgeView extends View {
    private final float density;
    private final float scaledDensity;
    private final float renderScale;
    private final HudPlate.Chrome chrome = new HudPlate.Chrome();
    private final Paint textPaint = new Paint(Paint.ANTI_ALIAS_FLAG | Paint.SUBPIXEL_TEXT_FLAG);
    private final Paint bitmapPaint = new Paint(Paint.ANTI_ALIAS_FLAG | Paint.FILTER_BITMAP_FLAG);
    private final RectF dst = new RectF();
    private Bitmap card;
    private int cardW, cardH;
    private String text = "";
    private int textColor = HudTheme.TEXT;
    private float textSizeSp = 15f;
    private String bakedText;
    private int bakedColor;
    private int bakedAccent;

    HudBadgeView(Context context) {
        super(context);
        density = getResources().getDisplayMetrics().density;
        scaledDensity = getResources().getDisplayMetrics().scaledDensity;
        renderScale = HudPlate.renderScale(density);
        chrome.configure(HudTheme.PLATE_TOP, HudTheme.PLATE_MID, HudTheme.PLATE_BOTTOM,
                HudTheme.BORDER, HudTheme.ICE, dp(8f), dp(3.2f), renderScale);
        textPaint.setTypeface(HudTheme.TYPEFACE_BOLD);
        textPaint.setTextAlign(Paint.Align.CENTER);
        textPaint.setFakeBoldText(true);
    }

    private float dp(float value) {
        return value * density;
    }

    void setText(CharSequence value) {
        String next = value == null ? "" : value.toString();
        if (!next.equals(text)) {
            text = next;
            invalidate();
        }
    }

    void setTextColor(int color) {
        if (color != textColor) {
            textColor = color;
            invalidate();
        }
    }

    void setTextSize(float sp) {
        if (sp != textSizeSp) {
            textSizeSp = sp;
            invalidate();
        }
    }

    @Override
    protected void onMeasure(int widthSpec, int heightSpec) {
        int desiredW = Math.round(112f * density);
        int desiredH = Math.round(48f * density);
        setMeasuredDimension(resolveSize(desiredW, widthSpec),
                resolveSize(desiredH, heightSpec));
    }

    @Override
    protected void onDraw(Canvas canvas) {
        int w = getWidth(), h = getHeight();
        if (w <= 0 || h <= 0) return;
        int accent = textColor == HudTheme.GOLD ? HudTheme.GOLD
                : textColor == HudTheme.CYAN ? HudTheme.CYAN : HudTheme.ICE;
        ensureCard(w, h, text, textColor, accent);
        dst.set(0, 0, w, h);
        bitmapPaint.setAlpha(255);
        canvas.drawBitmap(card, null, dst, bitmapPaint);
    }

    private void ensureCard(int w, int h, String label, int color, int accent) {
        int bw = Math.max(1, Math.round(w * renderScale));
        int bh = Math.max(1, Math.round(h * renderScale));
        if (card == null || cardW != bw || cardH != bh) {
            if (card != null) card.recycle();
            card = Bitmap.createBitmap(bw, bh, Bitmap.Config.ARGB_8888);
            cardW = bw;
            cardH = bh;
            bakedText = null;
        }
        if (label.equals(bakedText) && color == bakedColor && accent == bakedAccent) return;
        bakedText = label;
        bakedColor = color;
        bakedAccent = accent;
        card.eraseColor(0);
        Canvas off = new Canvas(card);
        off.scale(bw / (float) w, bh / (float) h);
        chrome.configure(HudTheme.PLATE_TOP, HudTheme.PLATE_MID, HudTheme.PLATE_BOTTOM,
                HudTheme.BORDER, accent, dp(8f), dp(3.2f), renderScale);
        chrome.drawDirect(off, 0, 0, w, h, 0f);

        textPaint.setTextSize(scaledDensity * textSizeSp);
        float maxWidth = w - dp(24f);
        float measured = textPaint.measureText(label);
        if (measured > maxWidth && measured > 0f) {
            textPaint.setTextSize(textPaint.getTextSize() * maxWidth / measured);
        }
        float baseline = h * 0.5f - (textPaint.ascent() + textPaint.descent()) * 0.5f;
        float tx = w * 0.5f;
        textPaint.setColor(0xff040814);
        textPaint.setAlpha(204);
        off.drawText(label, tx, baseline + dp(1f), textPaint);
        textPaint.setColor(color);
        textPaint.setAlpha(255);
        off.drawText(label, tx, baseline, textPaint);
    }
}
