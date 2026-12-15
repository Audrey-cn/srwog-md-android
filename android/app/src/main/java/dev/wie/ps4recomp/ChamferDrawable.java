package dev.wie.ps4recomp;

import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.ColorFilter;
import android.graphics.LinearGradient;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.PixelFormat;
import android.graphics.Shader;
import android.graphics.drawable.Drawable;

/**
 * M3 「方向 B 雷达扇形指令盘 / 方向 A 紧凑设置卡」的招牌造型：斜切深海蓝玻璃。
 *
 * 对齐视觉样板 moon-native-ux-concepts.html：
 *   background: linear-gradient(135deg, rgba(7,28,54,0.88), rgba(6,18,36,0.78))
 *   clip-path:  polygon(10px 0, 100% 0, calc(100% - 10px) 100%, 0 100%)   // 右倾平行四边形
 *   border-left: 2px solid rgba(62,224,255,0.55)                           // 青蓝引线
 *
 * GradientDrawable 只会画圆角矩形，画不出 clip-path 的斜切，故自带 Path 裁剪。
 * 造型只此一处，指令盘节点 / 设置项 / 分段选择器共用，保证零模拟器胶囊味。
 */
public class ChamferDrawable extends Drawable {
    private final Paint fill = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint stroke = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Path path = new Path();
    private final float chamferPx;
    private final boolean leftBar;

    private int colorStart;
    private int colorEnd;
    private int accent;
    private boolean pressed;

    public ChamferDrawable(float chamferPx, boolean leftBar) {
        this.chamferPx = chamferPx;
        this.leftBar = leftBar;
        stroke.setStyle(Paint.Style.STROKE);
        stroke.setStrokeWidth(Math.max(1f, chamferPx * 0.22f));
        setPalette(0x8807_1c36, 0x8806_1224, 0x8c3ee0ff);
    }

    /** 深海蓝玻璃渐变 + 青蓝描边；按下时整体提亮，模拟样板 hover/active。 */
    public void setPalette(int start, int end, int accentColor) {
        this.colorStart = start;
        this.colorEnd = end;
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
        int s = colorStart, e = colorEnd;
        if (pressed) {
            s = lighten(colorStart, 0.16f);
            e = lighten(colorEnd, 0.16f);
        }
        fill.setShader(new LinearGradient(0, 0, getBounds().width(), getBounds().height(),
                s, e, Shader.TileMode.CLAMP));
    }

    private static int lighten(int argb, float amt) {
        int a = Color.alpha(argb);
        int r = Math.min(255, (int) (Color.red(argb) + 255 * amt));
        int g = Math.min(255, (int) (Color.green(argb) + 255 * amt));
        int b = Math.min(255, (int) (Color.blue(argb) + 255 * amt));
        return Color.argb(a, r, g, b);
    }

    @Override
    protected void onBoundsChange(android.graphics.Rect bounds) {
        super.onBoundsChange(bounds);
        float w = bounds.width(), h = bounds.height();
        float c = Math.min(chamferPx, Math.min(w, h) * 0.5f);
        path.reset();
        // 与样板 clip-path polygon(10px 0, 100% 0, calc(100% - 10px) 100%, 0 100%) 同形：
        // 左上与右下各斜切 c，形成向右倾斜的平行四边形。
        path.moveTo(bounds.left + c, bounds.top);
        path.lineTo(bounds.right, bounds.top);
        path.lineTo(bounds.right - c, bounds.bottom);
        path.lineTo(bounds.left, bounds.bottom);
        path.close();
        rebuildShader();
    }

    @Override
    public void draw(Canvas canvas) {
        canvas.drawPath(path, fill);
        stroke.setColor(pressed ? lighten(accent, 0.25f) : accent);
        canvas.drawPath(path, stroke);
        if (leftBar) {
            // 左缘青蓝引线（样板 .tac-item 的 border-left）
            Paint bar = new Paint(Paint.ANTI_ALIAS_FLAG);
            bar.setColor(accent);
            bar.setStrokeWidth(stroke.getStrokeWidth() * 1.6f);
            android.graphics.Rect b = getBounds();
            canvas.drawLine(b.left + chamferPx * 0.5f, b.top + 2, b.left + 2, b.bottom - 2, bar);
        }
    }

    @Override
    public void setAlpha(int alpha) {
        fill.setAlpha(alpha);
        stroke.setAlpha(alpha);
    }

    @Override
    public void setColorFilter(ColorFilter cf) {
        fill.setColorFilter(cf);
        stroke.setColorFilter(cf);
    }

    @Override
    public int getOpacity() {
        return PixelFormat.TRANSLUCENT;
    }
}
