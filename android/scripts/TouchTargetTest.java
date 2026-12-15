package dev.wie.ps4recomp;

import java.util.Arrays;

/** Standalone JVM checks. Compile with TouchTarget.java and run dev.wie.ps4recomp.TouchTargetTest. */
public final class TouchTargetTest {
    private static final int CYAN = 0x0099ee;
    private final TouchTarget screen = new TouchTarget();

    private void paint(int x, int y, int width, int height, int color) {
        for (int row = y; row < y + height; row++) {
            int start = row * TouchTarget.W + x;
            Arrays.fill(screen.pixels, start, start + width, color);
        }
    }

    private void expect(int x, int y, int action, int dx, int dy) {
        int actual = screen.tap(x, y);
        if (actual != action || screen.dx != dx || screen.dy != dy) {
            throw new AssertionError("Tap at " + x + "," + y + " returned " + actual
                    + " with delta " + screen.dx + "," + screen.dy);
        }
    }

    private void command() {
        for (int y : new int[]{31, 74, 116}) paint(293, y, 61, 1, CYAN);
        expect(324, 121, TouchTarget.BLOCK, 0, 0);
        paint(292, 33, 64, 9, CYAN);
        expect(324, 121, TouchTarget.MOVE, 0, -1);
        expect(324, 79, TouchTarget.MOVE, 0, 3);
        expect(324, 37, TouchTarget.CONFIRM, 0, 0);
        expect(192, 120, TouchTarget.BLOCK, 0, 0);
        paint(292, 117, 64, 9, CYAN);
        expect(324, 121, TouchTarget.BLOCK, 0, 0); // Ambiguous transition.
        paint(292, 33, 64, 9, 0);
        expect(324, 121, TouchTarget.CONFIRM, 0, 0);
        expect(324, 37, TouchTarget.MOVE, 0, 1);
    }

    private void modal() {
        Arrays.fill(screen.pixels, 0);
        paint(68, 69, 60, 12, CYAN);
        paint(199, 110, 58, 20, CYAN);
        expect(155, 120, TouchTarget.MOVE, -1, 0);
        expect(220, 120, TouchTarget.CONFIRM, 0, 0);
        expect(192, 120, TouchTarget.BLOCK, 0, 0);
        expect(155, 140, TouchTarget.BLOCK, 0, 0);
    }

    private void map() {
        Arrays.fill(screen.pixels, 0);
        expect(192, 108, TouchTarget.PASS, 0, 0);
        radar();
        expect(192, 108, TouchTarget.BLOCK, 0, 0);
        for (int color : new int[]{0xdddddd, 0x0088ff, 0xdf3833}) {
            cursor(color);
            expect(192, 108, TouchTarget.CONFIRM, 0, 0);
            expect(209, 117, TouchTarget.MOVE, 1, 0);
            expect(209, 99, TouchTarget.MOVE, 0, -1);
            expect(192, 89, TouchTarget.MOVE, -1, -1);
            expect(159, 108, TouchTarget.MOVE, -1, 1);
            expect(384, 215, TouchTarget.BLOCK, 0, 0);
        }
    }

    private void radar() {
        paint(324, 13, 9, 9, CYAN);
        paint(307, 32, 9, 9, CYAN);
        paint(346, 33, 9, 9, CYAN);
        paint(325, 54, 9, 9, CYAN);
    }

    private void cursor(int color) {
        for (int i = -3; i <= 3; i++) {
            int edge = 16 - Math.abs(i) * 3 / 2;
            paint(192 - edge, 108 + i, 2, 1, color);
            paint(191 + edge, 108 + i, 2, 1, color);
            paint(192 + i, 116 - Math.abs(i) / 2, 1, 2, color);
        }
    }

    private void pan() {
        // A stationary background must not confirm a blocked cursor.
        Arrays.fill(screen.pixels, 0);
        radar();
        cursor(0xdf3833);
        paint(217, 87, 24, 43, 0x446644);
        expect(225, 108, TouchTarget.MOVE, 1, -1);
        screen.rememberCell();
        if (screen.reachedCell()) throw new AssertionError("Stationary cursor");
        // Camera pans 33 pixels left and keeps the cursor centered.
        paint(217, 87, 24, 43, 0);
        paint(184, 87, 24, 43, 0x446644);
        cursor(0xdf3833);
        expect(225, 108, TouchTarget.MOVE, 1, -1);
        if (!screen.reachedCell()) throw new AssertionError("Panned cell");
    }

    private static void viewport(int w, int h, int mode, int... expected) {
        int[] actual = TouchTarget.viewport(w, h, mode);
        if (!Arrays.equals(actual, expected)) throw new AssertionError(Arrays.toString(actual));
    }

    public static void main(String[] args) {
        viewport(3040, 1904, 2, 0, 97, 3040, 1710);
        viewport(3040, 1904, 0, 0, 0, 3040, 1904);
        viewport(3040, 1904, 1, 0, 0, 3040, 1904);
        viewport(2400, 1080, 2, 240, 0, 1920, 1080);
        TouchTargetTest test = new TouchTargetTest();
        test.command();
        test.modal();
        test.map();
        test.pan();
    }
}
