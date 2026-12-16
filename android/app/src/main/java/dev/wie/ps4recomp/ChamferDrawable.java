package dev.wie.ps4recomp;

import android.graphics.BlurMaskFilter;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.ColorFilter;
import android.graphics.LinearGradient;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.PixelFormat;
import android.graphics.Rect;
import android.graphics.Shader;
import android.graphics.drawable.Drawable;

/**
 * Shared Banpresto steel-glass HUD plate.
 *
 * The silhouette mirrors the rotary wheel wing (left edge upright, chamfered top-left
 * and bottom-right corners, slanted right flank) and the fill uses the same vertical
 * three-stop ramp as CommandPainter so wheel items, badges, toolbars, the transparency
 * card and the save dialog read as one family.
 *
 * A low-alpha blurred halo feathers the outer border slightly (0.5-0.8dp) so the
 * vector plate melts into the soft 720p/1080p game art instead of cutting like a
 * crisp web overlay.
 */
public class ChamferDrawable extends Drawable {
    private final Paint fill = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint stroke = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint feather = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Path path = new Path();
    private final float chamferPx;
    private final boolean leftBar;

    private int colorTop;
    private int colorMid;
    private int colorBottom;
    private int accent;
    private boolean pressed;
    private int alphaScale = 255;

    public ChamferDrawable(float chamferPx, boolean leftBar) {
        this.chamferPx = chamferPx;
        this.leftBar = leftBar;
        stroke.setStyle(Paint.Style.STROKE);
        stroke.setStrokeJoin(Paint.Join.ROUND);
        // Same 1.2dp accent hairline as the wheel wing.
        stroke.setStrokeWidth(Math.max(1f, chamferPx * 0.15f));
        feather.setStyle(Paint.Style.STROKE);
        feather.setStrokeJoin(Paint.Join.ROUND);
        feather.setMaskFilter(new BlurMaskFilter(Math.max(1.2f, chamferPx * 0.09f),
                BlurMaskFilter.Blur.NORMAL));
        setPalette(HudTheme.PLATE_TOP, HudTheme.PLATE_MID, HudTheme.PLATE_BOTTOM, HudTheme.BORDER);
    }

    /** Two-stop compatibility wrapper; blends the middle stop toward the bottom. */
    public void setPalette(int start, int end, int accentColor) {
        setPalette(start, blend(start, end, 0.42f), end, accentColor);
    }

    /** Unified top/mid/bottom glass ramp + accent border. */
    public void setPalette(int top, int mid, int bottom, int accentColor) {
        this.colorTop = top;
        this.colorMid = mid;
        this.colorBottom = bottom;
        this.accent = accentColor;
        rebuildShader();
        invalidateSelf();
    }

    public void setPressed(boolean p) {
        if (this.pressed != p) {
            this.pressed = p;
            rebuildShader();
            invalidateSelf();
        }
    }

    private void rebuildShader() {
        int t = colorTop, m = colorMid, b = colorBottom;
        if (pressed) {
            t = lighten(t, 0.16f);
            m = lighten(m, 0.16f);
            b = lighten(b, 0.16f);
        }
        Rect bounds = getBounds();
        fill.setShader(new LinearGradient(0, bounds.top, 0, bounds.bottom,
                new int[]{t, m, b}, new float[]{0f, 0.42f, 1f}, Shader.TileMode.CLAMP));
    }

    private static int lighten(int argb, float amt) {
        int a = Color.alpha(argb);
        int r = Math.min(255, (int) (Color.red(argb) + 255 * amt));
        int g = Math.min(255, (int) (Color.green(argb) + 255 * amt));
        int b = Math.min(255, (int) (Color.blue(argb) + 255 * amt));
        return Color.argb(a, r, g, b);
    }

    private static int blend(int a, int b, float t) {
        int aa = Color.alpha(a), ba = Color.alpha(b);
        int r = Math.round(Color.red(a) * (1 - t) + Color.red(b) * t);
        int g = Math.round(Color.green(a) * (1 - t) + Color.green(b) * t);
        int bl = Math.round(Color.blue(a) * (1 - t) + Color.blue(b) * t);
        return Color.argb(Math.round(aa * (1 - t) + ba * t), r, g, bl);
    }

    @Override
    protected void onBoundsChange(Rect bounds) {
        super.onBoundsChange(bounds);
        float w = bounds.width(), h = bounds.height();
        float c = Math.min(chamferPx, Math.min(w, h) * 0.5f);
        float cutX = c;
        float cutY = c * 0.85f;
        float slant = Math.min(c * 0.12f, w * 0.08f);
        float bottomCut = Math.min(c * 1.05f, w * 0.25f);
        path.reset();
        // Same silhouette language as CommandPainter's wing outline.
        path.moveTo(bounds.left, bounds.bottom - cutY);
        path.lineTo(bounds.left + cutX, bounds.top);
        path.lineTo(bounds.right, bounds.top);
        path.lineTo(bounds.right - slant, bounds.bottom - cutY);
        path.lineTo(bounds.right - bottomCut, bounds.bottom);
        path.lineTo(bounds.left, bounds.bottom);
        path.close();
        rebuildShader();
    }

    @Override
    public void draw(Canvas canvas) {
        canvas.drawPath(path, fill);
        int featherA = Math.round(Color.alpha(accent) * (alphaScale / 255f)
                * HudTheme.FEATHER_ALPHA * (pressed ? 1.35f : 1f));
        if (featherA > 0) {
            feather.setColor((featherA << 24) | (accent & 0xffffff));
            feather.setStrokeWidth(stroke.getStrokeWidth() * 2.0f);
            canvas.drawPath(path, feather);
        }
        stroke.setColor(pressed ? lighten(accent, 0.25f) : accent);
        stroke.setAlpha(alphaScale);
        canvas.drawPath(path, stroke);
        if (leftBar) {
            // Left cyan lead-in shared by selected rows, primary actions and the transparency card.
            Paint bar = new Paint(Paint.ANTI_ALIAS_FLAG);
            bar.setColor(accent);
            bar.setAlpha(alphaScale);
            bar.setStrokeWidth(stroke.getStrokeWidth() * 1.6f);
            Rect b = getBounds();
            canvas.drawLine(b.left + chamferPx * 0.5f, b.top + 2, b.left + 2, b.bottom - 2, bar);
        }
    }

    @Override
    public void setAlpha(int alpha) {
        alphaScale = alpha;
        fill.setAlpha(alpha);
        stroke.setAlpha(alpha);
    }

    @Override
    public void setColorFilter(ColorFilter cf) {
        fill.setColorFilter(cf);
        stroke.setColorFilter(cf);
        feather.setColorFilter(cf);
    }

    @Override
    public int getOpacity() {
        return PixelFormat.TRANSLUCENT;
    }
}
