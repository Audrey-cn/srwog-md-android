package dev.wie.ps4recomp;

import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.LinearGradient;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.RectF;
import android.graphics.Shader;
import android.view.MotionEvent;
import android.view.View;

/**
 * Self-drawn mecha energy gauge replacing the Android SeekBar for virtual pad
 * transparency. The whole card (armour plate, label, trough, cool cyan fill,
 * slanted cursor and ambient text shadow) is baked into one renderScale ARGB
 * bitmap and upscaled bilinearly so typography and chrome share one optical
 * softness.
 */
final class HudGaugeBar extends View {
    interface Listener {
        void onChanged(int level);
        void onReleased(int level);
    }

    static final int MAX = 85;

    private final HudPlate.Chrome chrome = new HudPlate.Chrome();
    private final Paint textPaint = new Paint(Paint.ANTI_ALIAS_FLAG | Paint.SUBPIXEL_TEXT_FLAG);
    private final Paint trackPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint trackBorder = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint fillPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint cursorPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint cursorEdge = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint cursorCore = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint bitmapPaint = new Paint(Paint.ANTI_ALIAS_FLAG | Paint.FILTER_BITMAP_FLAG);
    private final Path trackPath = new Path();
    private final Path cursorPath = new Path();
    private final RectF dst = new RectF();
    private final Listener listener;
    private final float density;
    private final float scaledDensity;
    private final float renderScale;

    private int progress;
    private boolean pressed;
    private boolean dragging;
    private int lastW, lastH;
    private float padLeft, trackLeft, trackRight, trackTop, trackBottom, cursorLeft, cursorRight;
    private String label = "";
    private Bitmap card;
    private int cardW, cardH;
    private int bakedProgress = Integer.MIN_VALUE;
    private boolean bakedPressed;
    private boolean cardValid;

    HudGaugeBar(Context context, int initial, Listener listener) {
        super(context);
        this.listener = listener;
        density = getResources().getDisplayMetrics().density;
        scaledDensity = getResources().getDisplayMetrics().scaledDensity;
        renderScale = HudPlate.renderScale(density);
        progress = Math.max(0, Math.min(MAX, initial));

        chrome.configure(HudTheme.PLATE_TOP, HudTheme.PLATE_MID, HudTheme.PLATE_BOTTOM,
                HudTheme.BORDER, HudTheme.CYAN, dp(8f), dp(3.2f), renderScale);
        textPaint.setTypeface(HudTheme.TYPEFACE);
        textPaint.setFakeBoldText(true);
        textPaint.setTextSize(scaledDensity * 13f);
        trackPaint.setStyle(Paint.Style.FILL);
        trackPaint.setColor(HudTheme.SLIDER_TRACK);
        trackBorder.setStyle(Paint.Style.STROKE);
        trackBorder.setStrokeJoin(Paint.Join.ROUND);
        trackBorder.setStrokeWidth(dp(0.8f));
        trackBorder.setColor(HudTheme.BORDER_SOFT);
        fillPaint.setStyle(Paint.Style.FILL);
        cursorPaint.setStyle(Paint.Style.FILL);
        cursorPaint.setColor(0xffe3ebf2);
        cursorEdge.setStyle(Paint.Style.STROKE);
        cursorEdge.setStrokeJoin(Paint.Join.ROUND);
        cursorEdge.setStrokeWidth(dp(1.6f));
        cursorEdge.setColor(HudTheme.SHADOW_EDGE);
        setClickable(true);
        setFocusable(true);
        setContentDescription("虛擬按鍵透明度");
    }

    private float dp(float value) {
        return value * density;
    }

    int getProgress() {
        return progress;
    }

    void setProgress(int level) {
        int next = Math.max(0, Math.min(MAX, level));
        if (next == progress) return;
        progress = next;
        invalidate();
    }

    @Override
    protected void onMeasure(int widthSpec, int heightSpec) {
        int w = Math.round(303 * density);
        int h = Math.round(48 * density);
        setMeasuredDimension(resolveSize(w, widthSpec), resolveSize(h, heightSpec));
    }

    private void layoutMetrics(int w, int h) {
        if (w == lastW && h == lastH) return;
        lastW = w;
        lastH = h;
        padLeft = dp(16f);
        float maxLabel = textPaint.measureText("透明度 " + MAX + "%");
        trackLeft = padLeft + maxLabel + dp(8f);
        trackRight = w - dp(16f);
        float cy = h * 0.5f;
        float half = dp(2.2f);
        trackTop = cy - half;
        trackBottom = cy + half;
        cursorLeft = trackLeft + dp(4f);
        cursorRight = trackRight - dp(4f);
        buildTrack(trackPath, trackLeft, trackRight, trackTop, trackBottom, dp(2.2f));
        fillPaint.setShader(new LinearGradient(trackLeft, 0, trackRight, 0,
                new int[]{0xff4e7480, 0xff7fadb4, 0xff9bc3c8},
                new float[]{0f, 0.58f, 1f}, Shader.TileMode.CLAMP));
        label = "透明度 " + progress + "%";
    }

    private static void buildTrack(Path out, float left, float right, float top, float bottom,
                                   float cut) {
        out.reset();
        out.moveTo(left + cut, top);
        out.lineTo(right, top);
        out.lineTo(right - cut, bottom);
        out.lineTo(left, bottom);
        out.close();
    }

    private void buildCursor(Path out, float cx, float cy, float halfW, float halfH,
                             float slant) {
        out.reset();
        out.moveTo(cx - halfW + slant, cy - halfH);
        out.lineTo(cx + halfW, cy - halfH);
        out.lineTo(cx + halfW - slant, cy + halfH);
        out.lineTo(cx - halfW, cy + halfH);
        out.close();
    }

    private void ensureCard(int w, int h) {
        int bw = Math.max(1, Math.round(w * renderScale));
        int bh = Math.max(1, Math.round(h * renderScale));
        if (card == null || cardW != bw || cardH != bh) {
            if (card != null) card.recycle();
            card = Bitmap.createBitmap(bw, bh, Bitmap.Config.ARGB_8888);
            cardW = bw;
            cardH = bh;
            cardValid = false;
        }
        if (cardValid && bakedProgress == progress && bakedPressed == pressed) return;
        bakedProgress = progress;
        bakedPressed = pressed;
        cardValid = true;
        card.eraseColor(0);
        Canvas off = new Canvas(card);
        off.scale(bw / (float) w, bh / (float) h);
        drawCard(off, w, h);
    }

    private void drawCard(Canvas canvas, int w, int h) {
        chrome.drawDirect(canvas, 0, 0, w, h, pressed ? 0.65f : 0f);

        float baseline = h * 0.5f - (textPaint.ascent() + textPaint.descent()) * 0.5f;
        textPaint.setColor(0xff040814);
        textPaint.setAlpha(204);
        canvas.drawText(label, padLeft, baseline + dp(1f), textPaint);
        textPaint.setColor(HudTheme.TEXT);
        textPaint.setAlpha(255);
        canvas.drawText(label, padLeft, baseline, textPaint);

        // Slender dark trough.
        canvas.drawPath(trackPath, trackPaint);
        canvas.drawPath(trackPath, trackBorder);

        float frac = progress / (float) MAX;
        float cursorX = cursorLeft + (cursorRight - cursorLeft) * frac;

        // Low-saturation cool cyan fill clipped to the trough.
        if (cursorX > trackLeft) {
            canvas.save();
            canvas.clipRect(trackLeft - dp(1f), trackTop - dp(1f),
                    cursorX, trackBottom + dp(1f));
            canvas.drawPath(trackPath, fillPaint);
            canvas.restore();
        }

        // Small slanted cursor (6 x 14dp, not a pill).
        float cy = h * 0.5f;
        buildCursor(cursorPath, cursorX, cy, dp(3f), dp(7f), dp(1.7f));
        canvas.drawPath(cursorPath, cursorEdge);
        canvas.drawPath(cursorPath, cursorPaint);
        cursorCore.setStyle(Paint.Style.STROKE);
        cursorCore.setStrokeWidth(dp(0.9f));
        cursorCore.setColor(HudTheme.CYAN);
        canvas.drawLine(cursorX - dp(0.3f), cy - dp(4.2f),
                cursorX + dp(0.3f), cy + dp(4.2f), cursorCore);
    }

    @Override
    protected void onDraw(Canvas canvas) {
        super.onDraw(canvas);
        int w = getWidth(), h = getHeight();
        if (w <= 0 || h <= 0) return;
        layoutMetrics(w, h);
        label = "透明度 " + progress + "%";
        ensureCard(w, h);
        dst.set(0, 0, w, h);
        bitmapPaint.setAlpha(255);
        canvas.drawBitmap(card, null, dst, bitmapPaint);
    }

    @Override
    public boolean onTouchEvent(MotionEvent event) {
        int w = getWidth(), h = getHeight();
        if (w <= 0 || h <= 0) return super.onTouchEvent(event);
        layoutMetrics(w, h);
        float x = event.getX();
        switch (event.getActionMasked()) {
            case MotionEvent.ACTION_DOWN:
                pressed = true;
                dragging = true;
                if (getParent() != null) getParent().requestDisallowInterceptTouchEvent(true);
                updateFromX(x);
                return true;
            case MotionEvent.ACTION_MOVE:
                if (dragging) updateFromX(x);
                return true;
            case MotionEvent.ACTION_UP:
                if (dragging) {
                    updateFromX(x);
                    dragging = false;
                    pressed = false;
                    invalidate();
                    performClick();
                    if (listener != null) listener.onReleased(progress);
                }
                if (getParent() != null) getParent().requestDisallowInterceptTouchEvent(false);
                return true;
            case MotionEvent.ACTION_CANCEL:
                dragging = false;
                pressed = false;
                invalidate();
                if (getParent() != null) getParent().requestDisallowInterceptTouchEvent(false);
                return true;
            default:
                return super.onTouchEvent(event);
        }
    }

    private void updateFromX(float x) {
        float x0 = Math.max(trackLeft, cursorLeft);
        float x1 = Math.max(x0 + 1f, cursorRight);
        float frac = Math.max(0f, Math.min(1f, (x - x0) / (x1 - x0)));
        int next = Math.round(frac * MAX);
        pressed = true;
        if (next != progress) {
            progress = next;
            if (listener != null) listener.onChanged(progress);
        }
        invalidate();
    }

    @Override
    public boolean performClick() {
        super.performClick();
        return true;
    }
}
