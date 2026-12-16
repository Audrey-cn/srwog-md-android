package dev.wie.ps4recomp;

import java.util.Arrays;

/** Fixed landscape controls. Drawing and hit tests share the same coordinates. */
final class VirtualPad {
    static final int OPTIONS = 8, UP = 16, RIGHT = 32, DOWN = 64, LEFT = 128;
    static final int L2 = 0x100, R2 = 0x200, L1 = 0x400, R1 = 0x800;
    static final int TRIANGLE = 0x1000, CIRCLE = 0x2000, CROSS = 0x4000, SQUARE = 0x8000;
    static final int PAD = -1, LS = -2, RS = -3;
    static final int[] CONTROLS = {PAD, LS, RS, TRIANGLE, CIRCLE, CROSS, SQUARE, L2, L1, R1, R2, OPTIONS};
    static final float FACE_STEP = 55, STICK_TRAVEL = 36;
    private final int[] owners = new int[32];
    private final int[] masks = new int[32];
    private float width, height, side, top, stickY, center;
    float unit;
    float lx, ly, rx, ry;
    int buttons;

    void layout(int w, int h, float density) {
        clear();
        // Reserve the whole 72dp wheel strip even when its handle is retracted.
        unit = Math.max(.1f, Math.min(density * 1.15f, Math.min((w - 144 * density) / 620f, h / 390f)));
        width = w / unit;
        height = h / unit;
        float dp = density / unit;
        side = Math.max(136, 72 * dp + 92);
        // Keep the top status badges and the optional bottom toolbar usable.
        float bottom = height - 56 * dp;
        stickY = Math.min(height - 101, bottom - 64);
        center = Math.min(height * .65f, bottom - FACE_STEP - 36);
        top = Math.max(height * .19f, 52 * dp + 28);
    }

    float x(int control) {
        switch (control) {
            case PAD: return side;
            case LS: return side + 147;
            case RS: return width - side - 147;
            case CIRCLE: return width - side + FACE_STEP;
            case SQUARE: return width - side - FACE_STEP;
            case L2: return 78;
            case L1: return 185;
            case R1: return width - 185;
            case R2: return width - 78;
            case OPTIONS: return width * .5f;
            default: return width - side;
        }
    }

    float y(int control) {
        switch (control) {
            case LS: case RS: return stickY;
            case TRIANGLE: return center - FACE_STEP;
            case CROSS: return center + FACE_STEP;
            case L1: case L2: case R1: case R2: case OPTIONS: return top;
            default: return center;
        }
    }

    private boolean contains(int control, float dx, float dy) {
        switch (control) {
            case L1: case L2: case R1: case R2: case OPTIONS:
                return Math.abs(dx) <= 50 && Math.abs(dy) <= 28;
            case PAD: return dx * dx + dy * dy <= 82 * 82;
            case LS: case RS: return dx * dx + dy * dy <= 64 * 64;
            default: return dx * dx + dy * dy <= 36 * 36;
        }
    }

    // Capture on first contact. Sliding in from the game area cannot trigger a button.
    void down(int id, float px, float py) {
        if (id < 0 || id >= owners.length || unit == 0) return;
        float x = px / unit, y = py / unit;
        for (int control : CONTROLS) {
            if (!contains(control, x - x(control), y - y(control))) continue;
            if (control < 0) {
                for (int owner : owners) if (owner == control) return;
            }
            owners[id] = control;
            move(id, px, py);
            return;
        }
    }

    void move(int id, float px, float py) {
        if (id < 0 || id >= owners.length) return;
        int key = owners[id];
        if (key == 0) return;
        float dx = px / unit - x(key), dy = py / unit - y(key);
        if (key == LS || key == RS) {
            float distance = (float) Math.hypot(dx, dy);
            float scale = distance < 7 ? 0 : Math.min(1f, (distance - 7) / (STICK_TRAVEL - 7)) / distance;
            if (key == LS) { lx = dx * scale; ly = dy * scale; }
            else { rx = dx * scale; ry = dy * scale; }
        } else if (key == PAD) {
            float ax = Math.abs(dx), ay = Math.abs(dy);
            int mask = 0;
            if (ax >= 10 && ax > ay * .45f) mask |= dx < 0 ? LEFT : RIGHT;
            if (ay >= 10 && ay > ax * .45f) mask |= dy < 0 ? UP : DOWN;
            masks[id] = mask;
        } else {
            masks[id] = contains(key, dx, dy) ? key : 0;
        }
    }

    void up(int id) {
        if (id < 0 || id >= owners.length) return;
        if (owners[id] == LS) lx = ly = 0;
        if (owners[id] == RS) rx = ry = 0;
        owners[id] = masks[id] = 0;
    }

    void clear() {
        Arrays.fill(owners, 0);
        Arrays.fill(masks, 0);
        buttons = 0;
        lx = ly = rx = ry = 0;
    }

    // Publish one coherent snapshot per MotionEvent, including simultaneous chords.
    void publish(AndroidGamepad.Sink sink) {
        buttons = 0;
        for (int mask : masks) buttons |= mask;
        sink.update(buttons, lx, ly, rx, ry, (buttons & L2) == 0 ? 0 : 1, (buttons & R2) == 0 ? 0 : 1);
    }
}
