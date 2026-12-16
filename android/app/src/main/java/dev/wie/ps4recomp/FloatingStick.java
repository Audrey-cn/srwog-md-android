package dev.wie.ps4recomp;

/** One fixed origin per contact. Screen Y and ScePad Y both increase downwards. */
final class FloatingStick {
    interface Sink { void set(int x, int y); }

    static final int TAP_SLOP_DP = 16;
    static final int TAP_MS = 500;
    private final Sink sink;
    private final float deadZone, radius;
    private float x, y;
    private int lastX = 128, lastY = 128;
    private boolean dragged;

    FloatingStick(float density, Sink sink) {
        this.sink = sink;
        deadZone = TAP_SLOP_DP * density;
        radius = 48f * density;
    }

    void begin(float x, float y) {
        reset();
        this.x = x;
        this.y = y;
    }

    void move(float x, float y) {
        float dx = x - this.x, dy = y - this.y;
        float distance = (float) Math.hypot(dx, dy);
        if (distance <= deadZone) {
            emit(128, 128);
            return;
        }
        dragged = true;
        float factor = Math.min(1f, (distance - deadZone) / (radius - deadZone)) / distance;
        emit(axis(dx * factor), axis(dy * factor));
    }

    private static int axis(float value) {
        return Math.round(128 + value * (value < 0 ? 128 : 127));
    }

    private void emit(int x, int y) {
        if (x == lastX && y == lastY) return;
        lastX = x;
        lastY = y;
        sink.set(x, y);
    }

    boolean dragged() { return dragged; }

    boolean isTap(float endX, float endY, long elapsedMs) {
        return !dragged && elapsedMs >= 0 && elapsedMs < TAP_MS
                && Math.hypot(endX - x, endY - y) <= deadZone;
    }

    void reset() {
        emit(128, 128);
        dragged = false;
    }
}
