package dev.wie.ps4recomp;

/** Distances are in screen pixels, including on letterboxed surfaces. */
final class TwoFinger {
    static final int OUT = 0x100, IN = 0x200, PREV = 0x400, NEXT = 0x800, BACK = 0x4000;
    private final float dp;
    private float x, y, span;
    private long start, last;
    private int lock;
    private boolean tap;

    TwoFinger(float density) { dp = density; }

    void begin(float ax, float ay, float bx, float by, long time, boolean canTap) {
        x = (ax + bx) / 2;
        y = (ay + by) / 2;
        span = (float)Math.hypot(ax - bx, ay - by);
        start = time;
        last = time - 120;
        lock = 0;
        tap = canTap;
    }

    int move(float ax, float ay, float bx, float by, long time) {
        float cx = (ax + bx) / 2, cy = (ay + by) / 2;
        float distance = (float)Math.hypot(ax - bx, ay - by);
        float delta = distance - span, dx = cx - x, dy = cy - y;
        if (Math.abs(delta) > 10 * dp || Math.hypot(dx, dy) > 10 * dp) tap = false;
        if (lock == 0) {
            if (Math.abs(delta) >= 16 * dp && Math.abs(delta) > Math.abs(dx)) lock = 1;
            else if (Math.abs(dx) >= 38 * dp && Math.abs(dx) > Math.max(Math.abs(dy), Math.abs(delta))) lock = 2;
        }
        if (time - last < 115) return 0;
        if (lock == 1 && Math.abs(delta) >= 16 * dp) {
            span = distance;
            last = time;
            return delta > 0 ? IN : OUT;
        }
        if (lock == 2 && Math.abs(dx) >= 38 * dp) {
            x = cx;
            last = time;
            return dx > 0 ? NEXT : PREV;
        }
        return 0;
    }

    int end(long time) {
        return tap && lock == 0 && time - start < 350 ? BACK : 0;
    }
}
