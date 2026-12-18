package dev.wie.ps4recomp;

import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.LinearGradient;
import android.graphics.Paint;
import android.graphics.RectF;
import android.graphics.Shader;
import android.view.HapticFeedbackConstants;
import android.view.MotionEvent;
import android.view.View;

/**
 * Integrated mech maintenance dock: one shared HudPlate armour surface with
 * seven frameless cells split into three groups by faint vertical hairlines.
 *
 * The armour plate, dividers, labels, icons and pressed-cell band are baked
 * together into a single renderScale ARGB bitmap and upscaled bilinearly so
 * foreground typography shares the soft optical character of the plate.
 */
final class WorkshopDock extends View {
    interface Listener {
        void onAction(int index, int key);
    }

    private static final String[] LABELS = {
            "上一機", "−", "＋", "下一機", "返回", "確定", "收起"
    };
    // Same pad masks as MainActivity: L1, LEFT (minus), RIGHT (plus), R1, CROSS, CIRCLE, collapse.
    private static final int[] KEYS = {
            0x0400, 0x80, 0x20, 0x0800, 0x4000, 0x2000, 0
    };
    private static final int DIVIDER_COLOR = 0x339fb9cd;

    private final HudPlate.Chrome chrome = new HudPlate.Chrome();
    private final Paint textPaint = new Paint(Paint.ANTI_ALIAS_FLAG | Paint.SUBPIXEL_TEXT_FLAG);
    private final Paint dividerPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint accentPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint iconPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint bandPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint bitmapPaint = new Paint(Paint.ANTI_ALIAS_FLAG | Paint.FILTER_BITMAP_FLAG);
    private final RectF dst = new RectF();
    private final float[] cellW = new float[7];
    private final float[] cellL = new float[7];
    private final float[] cellR = new float[7];
    private final float[] divX = new float[2];
    private final float density;
    private final float renderScale;
    private final Listener listener;
    private Bitmap card;
    private int cardW, cardH;
    private int bakedPressed = Integer.MIN_VALUE;
    private boolean cardValid;
    private int pressedIndex = -1;
    private int lastW, lastH;

    WorkshopDock(Context context, Listener listener) {
        super(context);
        this.listener = listener;
        density = getResources().getDisplayMetrics().density;
        float scaled = getResources().getDisplayMetrics().scaledDensity;
        renderScale = HudPlate.renderScale(density);

        chrome.configure(HudTheme.PLATE_TOP, HudTheme.PLATE_MID, HudTheme.PLATE_BOTTOM,
                HudTheme.BORDER, HudTheme.ICE, dp(8f), dp(3.2f), renderScale);

        textPaint.setTypeface(HudTheme.TYPEFACE);
        textPaint.setFakeBoldText(true);
        textPaint.setTextSize(scaled * 14f);
        textPaint.setTextAlign(Paint.Align.CENTER);

        dividerPaint.setStyle(Paint.Style.STROKE);
        dividerPaint.setStrokeWidth(dp(0.8f));
        dividerPaint.setColor(DIVIDER_COLOR);

        accentPaint.setStyle(Paint.Style.STROKE);
        accentPaint.setStrokeCap(Paint.Cap.ROUND);
        accentPaint.setStrokeWidth(dp(1.5f));
        accentPaint.setColor(HudTheme.GOLD);

        iconPaint.setStyle(Paint.Style.STROKE);
        iconPaint.setStrokeCap(Paint.Cap.ROUND);
        iconPaint.setStrokeJoin(Paint.Join.ROUND);
        iconPaint.setStrokeWidth(dp(1.7f));

        bandPaint.setStyle(Paint.Style.FILL);

        float textPad = dp(11f);
        float iconW = dp(9f);
        float iconGap = dp(4f);
        for (int i = 0; i < LABELS.length; i++) {
            float tw = textPaint.measureText(LABELS[i]);
            if (i == 1 || i == 2) {
                cellW[i] = dp(32f);
            } else if (i == 6) {
                cellW[i] = iconW + iconGap + tw + dp(20f);
            } else {
                cellW[i] = Math.max(dp(46f), tw + textPad * 2f);
            }
            if (i == 5) cellW[i] = Math.max(cellW[i], dp(50f));
        }
        setClickable(true);
        setFocusable(true);
        setContentDescription("整備操作");
    }

    private float dp(float value) {
        return value * density;
    }

    @Override
    protected void onMeasure(int widthSpec, int heightSpec) {
        float total = dp(22f);
        for (float w : cellW) total += w;
        total += dp(11f) * 2f;
        int desiredW = Math.round(total);
        int desiredH = Math.round(48f * density);
        setMeasuredDimension(resolveSize(desiredW, widthSpec),
                resolveSize(desiredH, heightSpec));
    }

    private void layoutCells(int w, int h) {
        if (w == lastW && h == lastH) return;
        lastW = w;
        lastH = h;
        float total = 0f;
        for (float cw : cellW) total += cw;
        float divW = dp(11f);
        total += divW * 2f;
        float x = (w - total) * 0.5f;
        for (int i = 0; i < 4; i++) {
            cellL[i] = x;
            cellR[i] = x + cellW[i];
            x += cellW[i];
        }
        divX[0] = x + divW * 0.5f;
        x += divW;
        for (int i = 4; i < 6; i++) {
            cellL[i] = x;
            cellR[i] = x + cellW[i];
            x += cellW[i];
        }
        divX[1] = x + divW * 0.5f;
        x += divW;
        cellL[6] = x;
        cellR[6] = x + cellW[6];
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
        if (cardValid && bakedPressed == pressedIndex) return;
        bakedPressed = pressedIndex;
        cardValid = true;
        card.eraseColor(0);
        Canvas off = new Canvas(card);
        off.scale(bw / (float) w, bh / (float) h);
        drawCard(off, w, h, pressedIndex);
    }

    private void drawCard(Canvas canvas, int w, int h, int pressed) {
        chrome.drawDirect(canvas, 0, 0, w, h, 0f);

        float lineTop = dp(9.5f), lineBottom = h - dp(9.5f);
        canvas.drawLine(divX[0], lineTop, divX[0], lineBottom, dividerPaint);
        canvas.drawLine(divX[1], lineTop, divX[1], lineBottom, dividerPaint);

        if (pressed >= 0) drawPressBand(canvas, pressed, h);

        float baseline = h * 0.5f - (textPaint.ascent() + textPaint.descent()) * 0.5f;
        float cy = h * 0.5f;
        for (int i = 0; i < LABELS.length; i++) {
            int color = i == 5 ? HudTheme.GOLD : i == 6 ? HudTheme.TEXT_DIM : HudTheme.TEXT;
            String text = LABELS[i];
            float cx = (cellL[i] + cellR[i]) * 0.5f;
            if (i == 6) {
                float iconW = dp(9f);
                float gap = dp(4f);
                float tw = textPaint.measureText(text);
                float groupW = iconW + gap + tw;
                float start = cx - groupW * 0.5f;
                float iconCx = start + iconW * 0.5f;
                iconPaint.setColor(color);
                canvas.drawLine(iconCx - dp(3.6f), cy - dp(3.2f),
                        iconCx, cy + dp(0.3f), iconPaint);
                canvas.drawLine(iconCx, cy + dp(0.3f),
                        iconCx + dp(3.6f), cy - dp(3.2f), iconPaint);
                canvas.drawLine(iconCx - dp(4.0f), cy + dp(3.8f),
                        iconCx + dp(4.0f), cy + dp(3.8f), iconPaint);
                cx = start + iconW + gap + tw * 0.5f;
            }
            // Light dark ambient shadow (0xcc040814).
            textPaint.setColor(0xff040814);
            textPaint.setAlpha(204);
            canvas.drawText(text, cx, baseline + dp(1f), textPaint);
            textPaint.setColor(color);
            textPaint.setAlpha(255);
            canvas.drawText(text, cx, baseline, textPaint);

            if (i == 5) {
                float barW = Math.min(cellR[i] - cellL[i] - dp(14f), dp(26f));
                accentPaint.setAlpha(220);
                float y = dp(10.5f);
                canvas.drawLine(cx - barW * 0.5f, y, cx + barW * 0.5f, y, accentPaint);
            }
        }
    }

    private void drawPressBand(Canvas canvas, int index, int h) {
        float left = cellL[index] + dp(2f);
        float right = cellR[index] - dp(2f);
        if (right <= left) return;
        int tint = index == 5 ? 0xffd8be8e
                : index == 6 ? 0xffc0d0dc : 0xffa9c3d9;
        int rgb = tint & 0x00ffffff;
        bandPaint.setShader(new LinearGradient(left, 0, right, 0,
                new int[]{rgb, rgb | 0x38000000, rgb},
                new float[]{0f, 0.5f, 1f}, Shader.TileMode.CLAMP));
        float radius = dp(3f);
        canvas.drawRoundRect(left, dp(9f), right, h - dp(9f), radius, radius, bandPaint);
    }

    @Override
    protected void onDraw(Canvas canvas) {
        super.onDraw(canvas);
        int w = getWidth(), h = getHeight();
        if (w <= 0 || h <= 0) return;
        layoutCells(w, h);
        ensureCard(w, h);
        dst.set(0, 0, w, h);
        bitmapPaint.setAlpha(255);
        canvas.drawBitmap(card, null, dst, bitmapPaint);
    }

    private int hitCell(float x, float y) {
        if (y < 0 || y > getHeight()) return -1;
        for (int i = 0; i < cellL.length; i++) {
            if (x >= cellL[i] && x <= cellR[i]) return i;
        }
        return -1;
    }

    @Override
    public boolean onTouchEvent(MotionEvent event) {
        if (getWidth() <= 0 || getHeight() <= 0) return super.onTouchEvent(event);
        layoutCells(getWidth(), getHeight());
        float x = event.getX(), y = event.getY();
        switch (event.getActionMasked()) {
            case MotionEvent.ACTION_DOWN:
                pressedIndex = hitCell(x, y);
                if (pressedIndex >= 0) invalidate();
                return true;
            case MotionEvent.ACTION_MOVE: {
                int index = hitCell(x, y);
                if (index != pressedIndex) {
                    pressedIndex = index;
                    invalidate();
                }
                return true;
            }
            case MotionEvent.ACTION_UP: {
                int index = pressedIndex;
                pressedIndex = -1;
                invalidate();
                if (index >= 0 && hitCell(x, y) == index) {
                    performHapticFeedback(HapticFeedbackConstants.CLOCK_TICK);
                    performClick();
                    if (listener != null) listener.onAction(index, KEYS[index]);
                }
                return true;
            }
            case MotionEvent.ACTION_CANCEL:
                pressedIndex = -1;
                invalidate();
                return true;
            default:
                return super.onTouchEvent(event);
        }
    }

    @Override
    public boolean performClick() {
        super.performClick();
        return true;
    }
}
