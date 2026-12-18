package dev.wie.ps4recomp;

import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.ColorFilter;
import android.graphics.LinearGradient;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.RectF;
import android.graphics.Shader;

/**
 * Shared Banpresto armour-plate silhouette and baked chrome material.
 *
 * Silhouette: upright lower-left edge, small 45-degree top-left chamfer,
 * horizontal top, outward-slanted right wing, bottom-right chamfer, plus
 * restrained top-left / bottom-right highlight ticks.
 *
 * Material: thick 3-4dp beveled metal gradient frame, translucent deep-sea
 * indigo glass with a very faint mecha diamond lattice and scanlines, a
 * restrained diagonal glint slash at the top-left, and a multi-layer diffuse
 * dark drop shadow. Whole-card consumers (command wings, hub, badges, dock,
 * gauge, virtual pad) bake this material and their vector text/icons together
 * into a single offscreen bitmap at renderScale = clamp(1.38 / density,
 * 0.44, 0.55) and upscale it bilinearly, keeping the entire control at the
 * optical softness of the 720p/1080p game art. No BlurMaskFilter is used.
 */
final class HudPlate {
    static final float MIN_RENDER_SCALE = 0.44f;
    static final float MAX_RENDER_SCALE = 0.55f;
    private static final int SHADOW_COLOR = 0x040a16;

    private static final int[] COLD_FRAME = {
            0xffcfe4f4, 0xffa8d0ee, 0xff6296c6, 0xff366090, 0xff24415f
    };
    private static final int[] WARM_FRAME = {
            0xffead4a6, 0xffd9bd89, 0xffa98854, 0xff735a34, 0xff40311b
    };
    private static final float[] FRAME_STOPS = {0f, 0.18f, 0.45f, 0.74f, 1f};

    private HudPlate() {}

    /** 720p-aligned optical downscale factor for high-DPI screens. */
    static float renderScale(float density) {
        if (density <= 0f) return MAX_RENDER_SCALE;
        return Math.max(MIN_RENDER_SCALE, Math.min(MAX_RENDER_SCALE, 1.38f / density));
    }

    static boolean isWarm(int accent) {
        return Color.red(accent) > Color.blue(accent) + 15;
    }

    private static float clampChamfer(float chamfer, float width, float height) {
        return Math.max(0f, Math.min(chamfer, Math.min(width * 0.22f, height * 0.38f)));
    }

    static void buildOutline(Path out, float left, float top, float right, float bottom,
                             float chamferPx) {
        float w = right - left;
        float h = bottom - top;
        if (w <= 1f || h <= 1f) {
            out.reset();
            return;
        }
        float c = clampChamfer(chamferPx, w, h);
        float bottomCut = c * 0.82f;
        float slant = c * 0.55f;
        out.reset();
        out.moveTo(left, bottom);
        out.lineTo(left, top + c);
        out.lineTo(left + c, top);
        out.lineTo(right, top);
        out.lineTo(right - slant, bottom - bottomCut);
        out.lineTo(right - slant - bottomCut, bottom);
        out.close();
    }

    /** Cached chrome renderer / direct material painter. */
    static final class Chrome {
        private final Paint bitmapPaint = new Paint(Paint.ANTI_ALIAS_FLAG | Paint.FILTER_BITMAP_FLAG);
        private final Paint fillPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
        private final Paint strokePaint = new Paint(Paint.ANTI_ALIAS_FLAG);
        private final Paint decoPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
        private final Paint latticePaint = new Paint(Paint.ANTI_ALIAS_FLAG);
        private final Paint scanPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
        private final Paint glintPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
        private final Paint pressPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
        private final Path outerPath = new Path();
        private final Path innerPath = new Path();
        private final RectF dst = new RectF();
        private final Bitmap[] cache = new Bitmap[4];
        private final int[] cacheW = new int[4];
        private final int[] cacheH = new int[4];
        private final boolean[] cachePressed = new boolean[4];
        private int evict;

        private int colorTop = HudTheme.PLATE_TOP;
        private int colorMid = HudTheme.PLATE_MID;
        private int colorBottom = HudTheme.PLATE_BOTTOM;
        private int border = HudTheme.BORDER;
        private int accent = HudTheme.ICE;
        private float chamferPx = 8f;
        private float borderPx = 3.2f;
        private float renderScale = MAX_RENDER_SCALE;
        private boolean warm;

        private float shaderL, shaderT, shaderR, shaderB;
        private boolean shaderValid;
        private Shader frameShader;
        private Shader glassShader;

        Chrome() {
            fillPaint.setStyle(Paint.Style.FILL);
            fillPaint.setDither(true);
            strokePaint.setStyle(Paint.Style.STROKE);
            strokePaint.setStrokeJoin(Paint.Join.ROUND);
            strokePaint.setStrokeCap(Paint.Cap.ROUND);
            decoPaint.setStyle(Paint.Style.STROKE);
            decoPaint.setStrokeJoin(Paint.Join.ROUND);
            decoPaint.setStrokeCap(Paint.Cap.ROUND);
            latticePaint.setStyle(Paint.Style.STROKE);
            scanPaint.setStyle(Paint.Style.STROKE);
            glintPaint.setStyle(Paint.Style.STROKE);
            glintPaint.setStrokeJoin(Paint.Join.ROUND);
            glintPaint.setStrokeCap(Paint.Cap.ROUND);
            pressPaint.setStyle(Paint.Style.FILL);
        }

        void configure(int top, int mid, int bottom, int borderColor, int accentColor,
                       float chamfer, float borderWidth, float scale) {
            boolean changed = top != colorTop || mid != colorMid || bottom != colorBottom
                    || borderColor != border || accentColor != accent
                    || chamfer != chamferPx || borderWidth != borderPx;
            if (!changed) return;
            colorTop = top;
            colorMid = mid;
            colorBottom = bottom;
            border = borderColor;
            accent = accentColor;
            chamferPx = chamfer;
            borderPx = borderWidth;
            renderScale = scale;
            warm = isWarm(accent);
            shaderValid = false;
            for (int i = 0; i < cache.length; i++) {
                cache[i] = null;
                cacheW[i] = cacheH[i] = 0;
            }
        }

        void setColorFilter(ColorFilter filter) {
            bitmapPaint.setColorFilter(filter);
        }

        private void updateShaders(float l, float t, float r, float b) {
            if (shaderValid && l == shaderL && t == shaderT && r == shaderR && b == shaderB) {
                return;
            }
            shaderValid = true;
            shaderL = l;
            shaderT = t;
            shaderR = r;
            shaderB = b;
            float w = r - l;
            frameShader = new LinearGradient(l, t, l + w * 0.35f, b,
                    warm ? WARM_FRAME : COLD_FRAME, FRAME_STOPS, Shader.TileMode.CLAMP);
            glassShader = new LinearGradient(0, t, 0, b,
                    new int[]{colorTop, colorMid, colorBottom},
                    new float[]{0f, 0.42f, 1f}, Shader.TileMode.CLAMP);
        }

        /**
         * Paints the full armour material in the caller's current coordinate
         * space (target pixels). Callers that need optical softening should
         * invoke this on a Canvas scaled down to renderScale.
         */
        void drawDirect(Canvas canvas, float left, float top, float right, float bottom,
                        float press) {
            float w = right - left;
            float h = bottom - top;
            if (w <= 4f || h <= 4f) return;
            float borderW = Math.max(2.5f, borderPx);
            float spread = borderW * 1.15f;
            float inset = borderW * 0.5f + spread;
            float l = left + inset;
            float t = top + inset;
            float r = right - inset;
            float b = bottom - inset;
            if (r - l <= 4f || b - t <= 4f) return;
            float c = clampChamfer(chamferPx, r - l, b - t);
            buildOutline(outerPath, l, t, r, b, chamferPx);

            // Multi-layer diffuse dark drop shadow, clipped outside the plate.
            canvas.save();
            canvas.clipOutPath(outerPath);
            strokePaint.setShader(null);
            strokePaint.setColor(0xff000000 | SHADOW_COLOR);
            float[] widths = {
                    borderW + spread * 2.00f,
                    borderW + spread * 1.44f,
                    borderW + spread * 0.92f,
                    borderW + spread * 0.44f
            };
            int[] alphas = {0x12, 0x18, 0x20, 0x28};
            for (int i = 0; i < widths.length; i++) {
                strokePaint.setStrokeWidth(widths[i]);
                strokePaint.setAlpha(alphas[i]);
                canvas.drawPath(outerPath, strokePaint);
            }
            canvas.restore();

            updateShaders(l, t, r, b);

            // Thick beveled metal frame.
            fillPaint.setShader(frameShader);
            fillPaint.setAlpha(255);
            canvas.drawPath(outerPath, fillPaint);

            // Inner glass plate.
            float innerChamfer = Math.max(1f, c - borderW * 0.6f);
            buildOutline(innerPath, l + borderW, t + borderW, r - borderW, b - borderW,
                    innerChamfer);
            fillPaint.setShader(glassShader);
            canvas.drawPath(innerPath, fillPaint);

            // Subtle mecha diamond lattice + fine horizontal scanlines.
            canvas.save();
            canvas.clipPath(innerPath);
            scanPaint.setColor(0x10040a16);
            scanPaint.setStrokeWidth(Math.max(1.2f, borderW * 0.16f));
            float scanStep = Math.max(2f, borderW * 0.92f);
            for (float y = t + borderW; y < b - borderW; y += scanStep) {
                canvas.drawLine(l + borderW, y, r - borderW, y, scanPaint);
            }
            latticePaint.setColor(0x159fb9cd);
            latticePaint.setStrokeWidth(Math.max(1.3f, borderW * 0.18f));
            float gridStep = Math.max(4f, borderW * 2.9f);
            float innerH = b - t - borderW * 2f;
            for (float x = l - innerH; x < r + innerH; x += gridStep) {
                canvas.drawLine(x, t + borderW, x + innerH, b - borderW, latticePaint);
                canvas.drawLine(x, b - borderW, x + innerH, t + borderW, latticePaint);
            }
            canvas.restore();

            // Inner shadow lip separating the glass from the bevel.
            strokePaint.setStrokeWidth(Math.max(1f, borderW * 0.42f));
            strokePaint.setColor(0x88040a16);
            canvas.drawPath(innerPath, strokePaint);

            // Restrained top-left diagonal glint swept only across the metal
            // bevel band; the inner glass area stays completely clean.
            canvas.save();
            canvas.clipPath(outerPath);
            canvas.clipOutPath(innerPath);
            float outerMidX = l + c * 0.5f;
            float outerMidY = t + c * 0.5f;
            float innerMidX = l + borderW + innerChamfer * 0.5f;
            float innerMidY = t + borderW + innerChamfer * 0.5f;
            float mx = (outerMidX + innerMidX) * 0.5f;
            float my = (outerMidY + innerMidY) * 0.5f;
            float half = Math.max(2f, Math.min(c, innerChamfer) * 0.42f);
            int glintRgb = warm ? 0xffffe9bd : 0xfff2f8ff;
            glintPaint.setColor(glintRgb);
            glintPaint.setAlpha(0x55);
            glintPaint.setStrokeWidth(Math.max(2f, borderW * 0.95f));
            canvas.drawLine(mx - half, my + half, mx + half, my - half, glintPaint);
            glintPaint.setAlpha(0xf0);
            glintPaint.setStrokeWidth(Math.max(1.2f, borderW * 0.30f));
            canvas.drawLine(mx - half, my + half, mx + half, my - half, glintPaint);
            canvas.restore();

            // Restrained top-left / bottom-right accent ticks on the frame.
            decoPaint.setColor(accent);
            decoPaint.setAlpha(Math.round(Color.alpha(accent) * 0.70f));
            decoPaint.setStrokeWidth(Math.max(1.2f, borderW * 0.42f));
            float topY = t + borderW * 0.52f;
            float x0 = l + c + borderW * 0.9f;
            float x1 = Math.min(r - c * 0.55f - c, x0 + Math.max(c * 1.9f, (r - l) * 0.16f));
            if (x1 > x0) canvas.drawLine(x0, topY, x1, topY, decoPaint);
            float bottomY = b - borderW * 0.52f;
            float bx1 = r - c * 0.55f - c * 0.82f - borderW * 0.9f;
            float bx0 = Math.max(l + c * 1.2f, bx1 - Math.max(c * 1.6f, (r - l) * 0.13f));
            if (bx1 > bx0) canvas.drawLine(bx0, bottomY, bx1, bottomY, decoPaint);

            if (press > 0.01f) {
                canvas.save();
                canvas.clipPath(innerPath);
                pressPaint.setColor(accent);
                pressPaint.setAlpha(Math.round(0x2c * Math.min(1f, press)));
                canvas.drawPath(innerPath, pressPaint);
                canvas.restore();
            }
        }

        private Bitmap lookup(int w, int h, boolean pressed) {
            for (int i = 0; i < cache.length; i++) {
                if (cache[i] != null && cacheW[i] == w && cacheH[i] == h
                        && cachePressed[i] == pressed) {
                    return cache[i];
                }
            }
            return null;
        }

        private void store(int w, int h, boolean pressed, Bitmap bitmap) {
            int slot = evict;
            evict = (evict + 1) % cache.length;
            cacheW[slot] = w;
            cacheH[slot] = h;
            cachePressed[slot] = pressed;
            cache[slot] = bitmap;
        }

        private Bitmap render(int bw, int bh, float targetW, float targetH, boolean pressed) {
            Bitmap bitmap = Bitmap.createBitmap(bw, bh, Bitmap.Config.ARGB_8888);
            Canvas canvas = new Canvas(bitmap);
            canvas.scale(bw / targetW, bh / targetH);
            drawDirect(canvas, 0, 0, targetW, targetH, pressed ? 1f : 0f);
            return bitmap;
        }

        void draw(Canvas canvas, float left, float top, float right, float bottom,
                  float opacity, float press) {
            float w = right - left;
            float h = bottom - top;
            if (w <= 2f || h <= 2f || opacity <= 0.001f) return;
            boolean pressed = press > 0.5f;
            int bw = Math.max(8, Math.round(w * renderScale / 16f) * 16);
            int bh = Math.max(8, Math.round(h * renderScale / 16f) * 16);
            Bitmap bitmap = lookup(bw, bh, pressed);
            if (bitmap == null) {
                bitmap = render(bw, bh, w, h, pressed);
                store(bw, bh, pressed, bitmap);
            }
            bitmapPaint.setAlpha(Math.max(0, Math.min(255, Math.round(255f * opacity))));
            dst.set(left, top, right, bottom);
            canvas.drawBitmap(bitmap, null, dst, bitmapPaint);
        }
    }
}
