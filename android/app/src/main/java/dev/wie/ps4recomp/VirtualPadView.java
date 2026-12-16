package dev.wie.ps4recomp;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Path;
import android.view.MotionEvent;
import android.view.View;

import static dev.wie.ps4recomp.VirtualPad.*;

/** Full-size input surface below the wheel, toolbar and modal controls. */
final class VirtualPadView extends View {
    private final VirtualPad pad = new VirtualPad();
    private final Painter painter = new Painter();
    private final AndroidGamepad.Sink sink;
    private boolean wheelOpen;

    VirtualPadView(Context context, AndroidGamepad.Sink sink) {
        super(context);
        this.sink = sink;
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
        painter.draw(canvas, pad, wheelOpen);
    }

    static final class Painter {
        private static final int EDGE = HudTheme.PAD_EDGE;
        private static final int INK = HudTheme.PAD_INK;
        private static final int ACTIVE = HudTheme.PAD_ACTIVE;
        // Low-alpha wider stroke under every key edge: a subtle feather, not a neon glow.
        private static final int HALO = (0x30 << 24) | (HudTheme.PAD_EDGE & 0xffffff);
        private final Paint p = new Paint(Paint.ANTI_ALIAS_FLAG);
        private final Path path = new Path();

        Painter() {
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

        void draw(Canvas c, VirtualPad pad, boolean wheelOpen) {
            c.save();
            c.scale(pad.unit, pad.unit);
            for (int key : CONTROLS) {
                // The modal wheel covers the right half. Keep the left controls as a live preview.
                if (wheelOpen && pad.x(key) > pad.x(OPTIONS)) continue;
                c.save();
                c.translate(pad.x(key), pad.y(key));
                boolean down = (pad.buttons & key) != 0;
                switch (key) {
                    case PAD: dpad(c, pad.buttons); break;
                    case LS: stick(c, pad.lx, pad.ly); break;
                    case RS: stick(c, pad.rx, pad.ry); break;
                    case L1: shoulder(c, "L1", down); break;
                    case L2: shoulder(c, "L2", down); break;
                    case R1: shoulder(c, "R1", down); break;
                    case R2: shoulder(c, "R2", down); break;
                    case OPTIONS: shoulder(c, "OPTIONS", down); break;
                    default: face(c, key, down);
                }
                c.restore();
            }
            c.restore();
        }

        private void shoulder(Canvas c, String name, boolean down) {
            c.drawRoundRect(-47, -22, 47, 22, 15, 15, fill(down ? ACTIVE : INK));
            c.drawRoundRect(-47, -22, 47, 22, 15, 15, line(HALO, 3.6f));
            c.drawRoundRect(-47, -22, 47, 22, 15, 15,
                    line(down ? 0xffffffff : EDGE, down ? 2.4f : 1.8f));
            p.setTextSize(name.length() == 2 ? 21 : 15);
            c.drawText(name, 0, -(p.ascent() + p.descent()) * .5f,
                    fill(down ? INK : HudTheme.TEXT));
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
                c.drawPath(path, fill(on ? ACTIVE : INK));
                c.drawPath(path, line(HALO, 3.4f));
                c.drawPath(path, line(EDGE, 1.8f));
                c.drawLine(-8, -44, 0, -52, line(on ? INK : EDGE, 4));
                c.drawLine(0, -52, 8, -44, p);
                c.rotate(90);
            }
        }

        private void stick(Canvas c, float x, float y) {
            boolean moving = x != 0 || y != 0;
            c.drawCircle(0, 0, 57, fill(HudTheme.PAD_BASE));
            c.drawCircle(0, 0, 57, line(HALO, 3.6f));
            c.drawCircle(0, 0, 57, line(moving ? ACTIVE : EDGE, 1.8f));
            for (int i = 0; i < 4; i++) {
                c.drawLine(0, -46, 0, -52, line(EDGE, 2.4f));
                c.rotate(90);
            }
            c.translate(x * STICK_TRAVEL, y * STICK_TRAVEL);
            c.drawCircle(0, 0, 31, fill(moving ? HudTheme.PAD_STICK_ACTIVE : HudTheme.PAD_STICK));
            c.drawCircle(0, 0, 31, line(HALO, 3.4f));
            c.drawCircle(0, 0, 31, line(moving ? ACTIVE : EDGE, 2.0f));
            c.drawCircle(0, 0, 24, line(0x909accff, 1));
        }

        private void face(Canvas c, int key, boolean down) {
            int accent = key == CIRCLE ? HudTheme.PS_CIRCLE : key == CROSS ? HudTheme.PS_CROSS
                    : key == TRIANGLE ? HudTheme.PS_TRIANGLE : HudTheme.PS_SQUARE;
            c.drawCircle(0, 0, 29, fill(down ? accent : INK));
            c.drawCircle(0, 0, 29, line(HALO, 3.4f));
            c.drawCircle(0, 0, 29, line(down ? 0xffffffff : EDGE, down ? 2.8f : 1.8f));
            line(down ? INK : accent, 4.2f);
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
