package dev.wie.ps4recomp;

import android.graphics.Canvas;
import android.graphics.ColorFilter;
import android.graphics.PixelFormat;
import android.graphics.Rect;
import android.graphics.drawable.Drawable;

/** Drawable adapter for the shared {@link HudPlate} armour material. */
public class HudPlateDrawable extends Drawable {
    private final HudPlate.Chrome chrome = new HudPlate.Chrome();
    private final float chamferPx;
    private final float borderPx;
    private final float renderScale;
    private boolean pressed;
    private int alphaScale = 255;

    public HudPlateDrawable(float chamferPx) {
        this.chamferPx = chamferPx;
        // Chamfer is always constructed from HudTheme.CHAMFER_DP.
        float density = Math.max(1f, chamferPx / HudTheme.CHAMFER_DP);
        borderPx = density * 3.2f;
        renderScale = HudPlate.renderScale(density);
        chrome.configure(HudTheme.PLATE_TOP, HudTheme.PLATE_MID, HudTheme.PLATE_BOTTOM,
                HudTheme.BORDER, HudTheme.ICE, chamferPx, borderPx, renderScale);
    }

    /** Unified top/mid/bottom glass ramp, cold border and accent ticks. */
    public void setPalette(int top, int mid, int bottom, int border, int accent) {
        chrome.configure(top, mid, bottom, border, accent, chamferPx, borderPx, renderScale);
        invalidateSelf();
    }

    public void setPressed(boolean pressed) {
        if (this.pressed != pressed) {
            this.pressed = pressed;
            invalidateSelf();
        }
    }

    @Override
    public void draw(Canvas canvas) {
        Rect bounds = getBounds();
        if (bounds.isEmpty()) return;
        chrome.draw(canvas, bounds.left, bounds.top, bounds.right, bounds.bottom,
                alphaScale / 255f, pressed ? 1f : 0f);
    }

    @Override
    public void setAlpha(int alpha) {
        alphaScale = Math.max(0, Math.min(255, alpha));
        invalidateSelf();
    }

    @Override
    public void setColorFilter(ColorFilter colorFilter) {
        chrome.setColorFilter(colorFilter);
        invalidateSelf();
    }

    @Override
    public int getOpacity() {
        return PixelFormat.TRANSLUCENT;
    }
}
