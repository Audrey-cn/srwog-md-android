package dev.wie.ps4recomp;

import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.RectF;
import android.view.MotionEvent;
import android.view.View;

import static dev.wie.ps4recomp.VirtualPad.*;

/** Full-size input surface below the wheel, toolbar and modal controls. */
final class VirtualPadView extends View {
    private final VirtualPad pad = new VirtualPad();
    private final Painter painter;
    private final AndroidGamepad.Sink sink;
    private boolean wheelOpen;

    VirtualPadView(Context context, AndroidGamepad.Sink sink) {
        super(context);
        this.sink = sink;
        painter = new Painter(getResources().getDisplayMetrics().density);
        setVisibility(GONE);
        setFocusable(false);
    }

    void setWheelOpen(boolean open) {
        if (wheelOpen == open) return;
        wheelOpen = open;
        if (open) releaseAll();
        else invalidate();
    }

    void releaseAll() {
        pad.clear();
        pad.publish(sink);
        invalidate();
    }

    @Override protected void onSizeChanged(int w, int h, int oldW, int oldH) {
        pad.layout(w, h, getResources().getDisplayMetrics().density);
        pad.publish(sink);
    }

    @Override protected void onDetachedFromWindow() {
        releaseAll();
        super.onDetachedFromWindow();
    }

    @Override public boolean onTouchEvent(MotionEvent e) {
        if (wheelOpen) return true;
        int index = e.getActionIndex();
        switch (e.getActionMasked()) {
            case MotionEvent.ACTION_DOWN:
                pad.clear();
                pad.down(e.getPointerId(index), e.getX(index), e.getY(index));
                break;
            case MotionEvent.ACTION_POINTER_DOWN:
                pad.down(e.getPointerId(index), e.getX(index), e.getY(index));
                break;
            case MotionEvent.ACTION_MOVE:
                for (int i = 0; i < e.getPointerCount(); ++i)
                    pad.move(e.getPointerId(i), e.getX(i), e.getY(i));
                break;
            case MotionEvent.ACTION_POINTER_UP:
                pad.up(e.getPointerId(index));
                break;
            case MotionEvent.ACTION_UP:
            case MotionEvent.ACTION_CANCEL:
                pad.clear();
                break;
            default: return true;
        }
        pad.publish(sink);
        invalidate();
        return true;
    }

    @Override protected void onDraw(Canvas canvas) {
        painter.draw(canvas, pad, wheelOpen, getWidth(), getHeight());
    }

    static final class Painter {
        private static final int EDGE = HudTheme.PAD_EDGE;
        private static final int EDGE_ACTIVE = HudTheme.PAD_EDGE_ACTIVE;
        private static final int INK = HudTheme.PAD_INK;
        private static final int ACTIVE = HudTheme.PAD_ACTIVE;
        // Soft dark under-stroke around each key; combined with renderScale bake
        // this replaces the old hard 1px white outline + halo.
        private static final int SHADOW = 0x55040a16;
        private final Paint p = new Paint(Paint.ANTI_ALIAS_FLAG);
        private final Paint bitmapPaint = new Paint(Paint.ANTI_ALIAS_FLAG | Paint.FILTER_BITMAP_FLAG);
        private final Path path = new Path();
        private final RectF dst = new RectF();
        private final float renderScale;
        private Bitmap staticLayer;
        private int staticW, staticH;
        private boolean staticWheelOpen;
        private boolean staticValid;

        Painter(float density) {
            renderScale = HudPlate.renderScale(density);
            p.setStrokeJoin(Paint.Join.ROUND);
            p.setStrokeCap(Paint.Cap.ROUND);
            p.setTextAlign(Paint.Align.CENTER);
            p.setTypeface(HudTheme.TYPEFACE);
            p.setFakeBoldText(true);
        }

        private Paint fill(int color) {
            p.setStyle(Paint.Style.FILL);
            p.setColor(color);
            return p;
        }

        private Paint line(int color, float width) {
            p.setStyle(Paint.Style.STROKE);
            p.setStrokeWidth(width);
            p.setColor(color);
            return p;
        }

        private static boolean down(VirtualPad pad, int key) {
            return (pad.buttons & key) != 0;
        }

        private static boolean active(VirtualPad pad, int key) {
            if (key == PAD) return (pad.buttons & (UP | RIGHT | DOWN | LEFT)) != 0;
            if (key == LS) return pad.lx != 0 || pad.ly != 0;
            if (key == RS) return pad.rx != 0 || pad.ry != 0;
            return (pad.buttons & key) != 0;
        }

        private void ensureStatic(VirtualPad pad, boolean wheelOpen, int w, int h) {
            int bw = Math.max(1, Math.round(w * renderScale));
            int bh = Math.max(1, Math.round(h * renderScale));
            if (staticLayer == null || staticW != bw || staticH != bh) {
                if (staticLayer != null) staticLayer.recycle();
                staticLayer = Bitmap.createBitmap(bw, bh, Bitmap.Config.ARGB_8888);
                staticW = bw;
                staticH = bh;
                staticValid = false;
            }
            if (staticValid && staticWheelOpen == wheelOpen) return;
            staticValid = true;
            staticWheelOpen = wheelOpen;
            staticLayer.eraseColor(0);
            Canvas off = new Canvas(staticLayer);
            off.scale(bw / (float) w, bh / (float) h);
            off.scale(pad.unit, pad.unit);
            for (int key : CONTROLS) {
                if (wheelOpen && pad.x(key) > pad.x(OPTIONS)) continue;
                off.save();
                off.translate(pad.x(key), pad.y(key));
                switch (key) {
                    case PAD: dpad(off, 0); break;
                    case LS: stick(off, 0, 0); break;
                    case RS: stick(off, 0, 0); break;
                    case L1: shoulder(off, "L1", false); break;
                    case L2: shoulder(off, "L2", false); break;
                    case R1: shoulder(off, "R1", false); break;
                    case R2: shoulder(off, "R2", false); break;
                    case OPTIONS: shoulder(off, "OPTIONS", false); break;
                    default: face(off, key, false);
                }
                off.restore();
            }
        }

        void draw(Canvas c, VirtualPad pad, boolean wheelOpen, int w, int h) {
            if (w <= 0 || h <= 0) return;
            ensureStatic(pad, wheelOpen, w, h);
            dst.set(0, 0, w, h);
            bitmapPaint.setAlpha(255);
            c.drawBitmap(staticLayer, null, dst, bitmapPaint);

            // Active/pressed controls are drawn only while held; idle stays baked.
            c.save();
            c.scale(pad.unit, pad.unit);
            for (int key : CONTROLS) {
                if (wheelOpen && pad.x(key) > pad.x(OPTIONS)) continue;
                if (!active(pad, key)) continue;
                c.save();
                c.translate(pad.x(key), pad.y(key));
                switch (key) {
                    case PAD: dpad(c, pad.buttons); break;
                    case LS: stick(c, pad.lx, pad.ly); break;
                    case RS: stick(c, pad.rx, pad.ry); break;
                    case L1: shoulder(c, "L1", down(pad, L1)); break;
                    case L2: shoulder(c, "L2", down(pad, L2)); break;
                    case R1: shoulder(c, "R1", down(pad, R1)); break;
                    case R2: shoulder(c, "R2", down(pad, R2)); break;
                    case OPTIONS: shoulder(c, "OPTIONS", down(pad, OPTIONS)); break;
                    default: face(c, key, down(pad, key));
                }
                c.restore();
            }
            c.restore();
        }

        private void shoulder(Canvas c, String name, boolean down) {
            c.drawRoundRect(-47, -22, 47, 22, 15, 15, line(SHADOW, 4.2f));
            c.drawRoundRect(-47, -22, 47, 22, 15, 15, fill(down ? ACTIVE : INK));
            c.drawRoundRect(-47, -22, 47, 22, 15, 15,
                    line(down ? EDGE_ACTIVE : EDGE, down ? 2.2f : 2.0f));
            p.setTextSize(name.length() == 2 ? 21 : 15);
            c.drawText(name, 0, -(p.ascent() + p.descent()) * .5f,
                    fill(down ? INK : HudTheme.TEXT_MUTED));
        }

        private void dpad(Canvas c, int buttons) {
            c.drawCircle(0, 0, 75, fill(HudTheme.PAD_WELL));
            path.rewind();
            path.moveTo(-21, -66);
            path.lineTo(21, -66);
            path.lineTo(21, -30);
            path.lineTo(0, -11);
            path.lineTo(-21, -30);
            path.close();
            for (int bit = UP; bit <= LEFT; bit <<= 1) {
                boolean on = (buttons & bit) != 0;
                c.drawPath(path, line(SHADOW, 4.2f));
                c.drawPath(path, fill(on ? ACTIVE : INK));
                c.drawPath(path, line(on ? EDGE_ACTIVE : EDGE, on ? 2.2f : 2.0f));
                c.drawLine(-8, -44, 0, -52, line(on ? INK : EDGE, 3.8f));
                c.drawLine(0, -52, 8, -44, p);
                c.rotate(90);
            }
        }

        private void stick(Canvas c, float x, float y) {
            boolean moving = x != 0 || y != 0;
            c.drawCircle(0, 0, 57, line(SHADOW, 4.4f));
            c.drawCircle(0, 0, 57, fill(HudTheme.PAD_BASE));
            c.drawCircle(0, 0, 57, line(EDGE, 2.0f));
            for (int i = 0; i < 4; i++) {
                c.drawLine(0, -46, 0, -52, line(EDGE, 2.2f));
                c.rotate(90);
            }
            c.translate(x * STICK_TRAVEL, y * STICK_TRAVEL);
            c.drawCircle(0, 0, 31, line(SHADOW, 4.2f));
            c.drawCircle(0, 0, 31, fill(moving ? HudTheme.PAD_STICK_ACTIVE : HudTheme.PAD_STICK));
            c.drawCircle(0, 0, 31, line(moving ? EDGE_ACTIVE : EDGE, 2.0f));
            c.drawCircle(0, 0, 24, line(0x55a9c3d9, 1.4f));
        }

        private void face(Canvas c, int key, boolean down) {
            int accent = key == CIRCLE ? HudTheme.PS_CIRCLE : key == CROSS ? HudTheme.PS_CROSS
                    : key == TRIANGLE ? HudTheme.PS_TRIANGLE : HudTheme.PS_SQUARE;
            c.drawCircle(0, 0, 29, line(SHADOW, 4.2f));
            c.drawCircle(0, 0, 29, fill(down ? ACTIVE : INK));
            c.drawCircle(0, 0, 29, line(down ? EDGE_ACTIVE : EDGE, down ? 2.2f : 2.0f));
            line(down ? INK : accent, 3.8f);
            if (key == CIRCLE) c.drawCircle(0, 0, 14, p);
            else if (key == SQUARE) c.drawRect(-12, -12, 12, 12, p);
            else if (key == CROSS) {
                c.drawLine(-11, -11, 11, 11, p);
                c.drawLine(-11, 11, 11, -11, p);
            } else {
                path.rewind();
                path.moveTo(0, -15);
                path.lineTo(16, 12);
                path.lineTo(-16, 12);
                path.close();
                c.drawPath(path, p);
            }
        }
    }
}
