package dev.wie.ps4recomp;

import static dev.wie.ps4recomp.VirtualPad.*;

/** Standalone JVM regression checks for layout, pointer ownership and pad output. */
public final class VirtualPadTest {
    private final VirtualPad pad = new VirtualPad();

    private static void check(boolean ok, String label) {
        if (!ok) throw new AssertionError(label);
    }

    private void press(int id, int key, float x, float y) {
        pad.down(id, (pad.x(key) + x) * pad.unit, (pad.y(key) + y) * pad.unit);
    }

    private void move(int id, int key, float x, float y) {
        pad.move(id, (pad.x(key) + x) * pad.unit, (pad.y(key) + y) * pad.unit);
    }

    private void expect(int keys, float x, float y, float r, float s) {
        pad.publish((buttons, lx, ly, rx, ry, l2, r2) -> {
            check(buttons == keys, "buttons " + buttons + " expected " + keys);
            check(l2 == ((keys & L2) != 0 ? 1 : 0) && r2 == ((keys & R2) != 0 ? 1 : 0), "triggers");
            check(Math.abs(lx - x) < .001f && Math.abs(ly - y) < .001f, "left stick");
            check(Math.abs(rx - r) < .001f && Math.abs(ry - s) < .001f, "right stick");
        });
    }

    private void keys(int mask) { expect(mask, 0, 0, 0, 0); }

    private void run(int w, int h, float density) {
        pad.layout(w, h, density);
        keys(0);
        check((pad.x(CIRCLE) + 36) * pad.unit <= w - 72 * density, "wheel overlap");
        check((pad.y(LS) + 64) * pad.unit <= h - 52 * density, "toolbar overlap");
        check((pad.y(OPTIONS) - 28) * pad.unit >= 50 * density, "speed badge overlap");
        check(pad.x(LS) + 128 <= pad.x(RS), "stick overlap");
        for (int key : CONTROLS) {
            if (key < 0) continue;
            press(31, key, 0, 0);
            keys(key);
            pad.up(31);
            keys(0);
        }

        press(4, R1, 0, 0);
        press(12, CIRCLE, 0, 0);
        keys(0x2800);
        pad.up(12);
        press(3, OPTIONS, 0, 0);
        keys(0x808);
        pad.up(4);
        keys(OPTIONS);
        pad.clear();
        press(1, L2, 0, 0);
        press(2, R2, 0, 0);
        press(3, PAD, -40, 40);
        keys(L2 | R2 | LEFT | DOWN);
        move(3, PAD, 40, -40);
        keys(L2 | R2 | UP | RIGHT);
        move(3, PAD, 0, 1);
        keys(L2 | R2);
        pad.clear();

        press(2, LS, 0, 0);
        press(5, RS, 4, 1);
        keys(0);
        move(2, LS, -80, 0);
        move(5, RS, 0, 90);
        press(8, CROSS, 0, 0);
        expect(CROSS, -1, 0, 0, 1);
        press(10, LS, 0, 0);
        pad.up(10);
        expect(CROSS, -1, 0, 0, 1);
        pad.up(2);
        expect(CROSS, 0, 0, 0, 1);
        pad.clear();
        keys(0);

        pad.down(1, w / 2f, h / 2f);
        move(1, CIRCLE, 0, 0);
        keys(0);
        press(2, SQUARE, 0, 0);
        press(3, SQUARE, 0, 0);
        pad.up(2);
        keys(SQUARE);
        move(3, CROSS, 0, 0);
        keys(0);
        press(4, TRIANGLE, 0, 0);
        pad.layout(w, h, density);
        keys(0);
    }

    public static void main(String[] args) {
        VirtualPadTest test = new VirtualPadTest();
        test.run(3040, 1904, 2.75f);
        test.run(2400, 1080, 3f);
        test.run(2160, 990, 2.75f);
        test.run(1920, 1080, 3f);
        test.run(640, 360, 1f);
        test.run(2048, 1536, 2f);
    }
}
