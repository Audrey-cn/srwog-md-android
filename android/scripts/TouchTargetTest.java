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
        for (int x : new int[]{276, 372}) {
            expect(x, 28, TouchTarget.CONFIRM, 0, 0);
            expect(x, 43, TouchTarget.CONFIRM, 0, 0);
            if (!screen.underHandle()) throw new AssertionError("Missing command margin");
            expect(x, 44, TouchTarget.MOVE, 0, 1);
            expect(x, 129, TouchTarget.MOVE, 0, -1);
            expect(x, 130, TouchTarget.BLOCK, 0, 0);
        }
        expect(324, 37, TouchTarget.CONFIRM, 0, 0);
        expect(192, 120, TouchTarget.BLOCK, 0, 0);
        paint(292, 117, 64, 9, CYAN);
        expect(324, 121, TouchTarget.BLOCK, 0, 0); // Ambiguous transition.
        paint(292, 33, 64, 9, 0);
        expect(324, 121, TouchTarget.CONFIRM, 0, 0);
        expect(324, 37, TouchTarget.MOVE, 0, 1);
    }

    private void intermission() {
        Arrays.fill(screen.pixels, 0);
        for (int y : new int[]{27, 55, 85, 115, 141}) paint(24, y, 64, 1, CYAN);
        paint(24, 41, 61, 9, CYAN);
        for (int x : new int[]{8, 54, 101}) {
            expect(x, 45, TouchTarget.CONFIRM, 0, 0);
            expect(x, 53, TouchTarget.MOVE, 0, 1);
            expect(x, 135, TouchTarget.MOVE, 0, 6);
            expect(x, 145, TouchTarget.BLOCK, 0, 0);
        }
        expect(150, 45, TouchTarget.BLOCK, 0, 0);
    }

    private void weaponList() {
        Arrays.fill(screen.pixels, 0);
        int text = 0xf0b400;
        paint(45, 54, 22, 3, text);
        paint(139, 54, 60, 3, text);
        paint(32, 142, 24, 4, text);
        paint(29, 132, 320, 1, CYAN);
        paint(52, 62, 35, 6, 0xdddddd);
        paint(52, 73, 30, 6, 0x414140);
        paint(52, 117, 30, 6, 0xaaaaaa);
        expect(90, 76, TouchTarget.BLOCK, 0, 0);
        paint(28, 60, 328, 1, 0x6ea7cb);
        paint(28, 70, 328, 1, 0x5894ba);
        expect(65, 65, TouchTarget.CONFIRM, 0, 0);
        for (int x : new int[]{21, 190, 362}) {
            expect(x, 58, TouchTarget.CONFIRM, 0, 0);
            expect(x, 70, TouchTarget.CONFIRM, 0, 0);
            expect(x, 71, TouchTarget.MOVE, 0, 1);
            expect(x, 76, TouchTarget.MOVE, 0, 1);
            if (!screen.underHandle()) throw new AssertionError("Missing weapon margin");
        }
        expect(332, 76, TouchTarget.MOVE, 0, 1);
        expect(125, 120, TouchTarget.MOVE, 0, 5);
        expect(65, 87, TouchTarget.BLOCK, 0, 0);
        expect(65, 55, TouchTarget.BLOCK, 0, 0);
        expect(65, 140, TouchTarget.BLOCK, 0, 0);
        expect(51, 197, TouchTarget.CONFIRM, 0, 0);
        expect(54, 197, TouchTarget.BACK, 0, 0);
        expect(77, 197, TouchTarget.BACK, 0, 0);
        expect(102, 197, TouchTarget.DETAILS, 0, 0);
        paint(200, 10, 70, 4, CYAN);
        expect(51, 197, TouchTarget.BLOCK, 0, 0);
        expect(77, 197, TouchTarget.BACK, 0, 0);
        expect(102, 197, TouchTarget.DETAILS, 0, 0);
        paint(200, 10, 70, 4, 0);
        paint(28, 60, 328, 11, 0);
        paint(52, 62, 35, 6, 0xdddddd);
        paint(28, 71, 328, 1, 0x285879);
        paint(28, 81, 328, 1, 0x5784a1);
        expect(280, 65, TouchTarget.MOVE, 0, -1);
        expect(55, 76, TouchTarget.CONFIRM, 0, 0);
    }

    private void actionPopup() {
        Arrays.fill(screen.pixels, 0);
        paint(45, 48, 80, 2, CYAN);
        paint(39, 157, 90, 1, CYAN);
        paint(48, 112, 26, 4, 0xdda511);
        paint(43, 62, 90, 1, 0x4d647e);
        paint(43, 72, 90, 1, 0x38516d);
        expect(96, 78, TouchTarget.MOVE, 0, 1);
        expect(56, 67, TouchTarget.CONFIRM, 0, 0);
        expect(130, 110, TouchTarget.BLOCK, 0, 0);
        expect(314, 185, TouchTarget.BLOCK, 0, 0);
    }

    private void actionLayouts() {
        for (int[] layout : new int[][]{{72, 84, 96}, {67, 78, 89, 100}}) {
            for (int center : layout) {
                Arrays.fill(screen.pixels, 0);
                paint(45, 48, 80, 2, CYAN);
                paint(39, 157, 90, 1, CYAN);
                paint(48, 112, 26, 4, 0xdda511);
                expect(92, center, TouchTarget.BLOCK, 0, 0);
                if (!screen.retryHighlight) throw new AssertionError("Missed pulse retry");
                // The selected label stays cyan even when both borders are dim.
                for (int y : layout)
                    paint(75, y - 2, 30, 5, y == center ? 0x00cdd5 : 0xd0d0d0);
                for (int y : layout) {
                    int delta = (y - center) / (layout[1] - layout[0]);
                    for (int x : new int[]{35, 42, 92, 134, 141}) {
                        expect(x, y, delta == 0 ? TouchTarget.CONFIRM : TouchTarget.MOVE, 0, delta);
                        if (screen.retryHighlight) throw new AssertionError("Stale retry");
                    }
                }
                expect(92, 115, TouchTarget.BLOCK, 0, 0);
                expect(315, 185, TouchTarget.BLOCK, 0, 0);
                expect(43, 197, TouchTarget.CONFIRM, 0, 0);
                expect(77, 197, TouchTarget.BACK, 0, 0);
                expect(102, 197, TouchTarget.BLOCK, 0, 0);
                // A transition with two bright labels is never a confirmation.
                int other = center == layout[0] ? layout[1] : layout[0];
                paint(75, other - 2, 30, 5, 0x00cdd5);
                expect(92, center, TouchTarget.BLOCK, 0, 0);
                if (!screen.retryHighlight) throw new AssertionError("Ambiguous action");
            }
        }
    }

    private void forecast() {
        Arrays.fill(screen.pixels, 0);
        paint(202, 8, 160, 5, CYAN);
        paint(298, 179, 26, 3, 0xf5c420);
        paint(96, 176, 254, 3, CYAN);
        paint(96, 179, 60, 7, CYAN);
        expect(126, 183, TouchTarget.CONFIRM, 0, 0);
        expect(318, 183, TouchTarget.MOVE, -1, 0);
        expect(254, 183, TouchTarget.MOVE, -2, 0);
        expect(49, 197, TouchTarget.CONFIRM, 0, 0);
        expect(76, 197, TouchTarget.BACK, 0, 0);
        expect(101, 197, TouchTarget.DETAILS, 0, 0);
        paint(288, 179, 60, 7, CYAN);
        paint(298, 179, 26, 3, 0xf5c420);
        paint(106, 179, 26, 3, 0xf5c420);
        expect(126, 183, TouchTarget.BLOCK, 0, 0);
        paint(96, 179, 60, 7, 0);
        expect(126, 183, TouchTarget.MOVE, 1, 0);
    }

    private void modal() {
        Arrays.fill(screen.pixels, 0);
        paint(68, 69, 60, 12, CYAN);
        paint(199, 110, 58, 20, CYAN);
        expect(155, 120, TouchTarget.MOVE, -1, 0);
        expect(220, 120, TouchTarget.CONFIRM, 0, 0);
        expect(192, 120, TouchTarget.BLOCK, 0, 0);
        expect(155, 140, TouchTarget.BLOCK, 0, 0);

        // End-turn question with only the active label visible.
        paint(199, 110, 58, 20, 0);
        paint(68, 84, 2, 44, CYAN);
        paint(312, 84, 2, 44, CYAN);
        expect(155, 120, TouchTarget.BLOCK, 0, 0);
        if (!screen.retryHighlight) throw new AssertionError("Missing question retry");
        paint(153, 116, 6, 5, CYAN);
        expect(155, 120, TouchTarget.CONFIRM, 0, 0);
        expect(220, 120, TouchTarget.MOVE, 1, 0);
        paint(225, 116, 6, 5, CYAN);
        expect(155, 120, TouchTarget.BLOCK, 0, 0);
        paint(153, 116, 6, 5, 0);
        expect(155, 120, TouchTarget.MOVE, -1, 0);
        expect(220, 120, TouchTarget.CONFIRM, 0, 0);
    }

    private void map() {
        Arrays.fill(screen.pixels, 0);
        expect(192, 108, TouchTarget.PASS, 0, 0);
        radar();
        expect(192, 108, TouchTarget.BLOCK, 0, 0);
        for (int color : new int[]{0xdddddd, 0x0088ff, 0xdf3833}) {
            cursor(color);
            expect(192, 108, TouchTarget.CONFIRM, 0, 0);
            expect(210, 108, TouchTarget.CONFIRM, 0, 0);
            expect(174, 108, TouchTarget.CONFIRM, 0, 0);
            if (screen.tap(210, 108, false) != TouchTarget.MOVE)
                throw new AssertionError("Expanded hit area reused during move verification");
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
        cursorAt(192, 108, color);
    }

    private void cursorAt(int x, int y, int color) {
        for (int i = -3; i <= 3; i++) {
            int edge = 16 - Math.abs(i) * 3 / 2;
            paint(x - edge, y + i, 2, 1, color);
            paint(x - 1 + edge, y + i, 2, 1, color);
            paint(x + i, y + 8 - Math.abs(i) / 2, 1, 2, color);
        }
    }

    private void mapOverlays() {
        Arrays.fill(screen.pixels, 0);
        radar();
        // Earth can look like a blue cursor. The tinted white cursor has a top arrow.
        cursorAt(143, 141, 0x0088ff);
        cursorAt(209, 149, 0xcbd8ea);
        for (int i = -3; i <= 3; i++) paint(209 + i, 140 + Math.abs(i) / 2, 1, 2, 0xcbd8ea);
        expect(209, 149, TouchTarget.CONFIRM, 0, 0);

        for (int color : new int[]{0x0088ff, 0xdf3833}) {
            Arrays.fill(screen.pixels, 0);
            radar();
            paint(50, 122, 78, 1, color);
            paint(50, 181, 78, 1, color);
            cursorAt(86, 158, color);
            expect(86, 158, TouchTarget.BLOCK, 0, 0);
            cursorAt(141, 148, color);
            expect(141, 148, TouchTarget.CONFIRM, 0, 0);
            expect(86, 158, TouchTarget.BLOCK, 0, 0);
        }

        // A move-range overlay alone must not advance a dialogue.
        Arrays.fill(screen.pixels, 0);
        radar();
        paint(100, 151, 172, 3, CYAN);
        expect(190, 163, TouchTarget.BLOCK, 0, 0);
        paint(256, 197, 100, 2, CYAN);
        expect(190, 163, TouchTarget.CONFIRM, 0, 0);
    }

    private void dialogueHold() {
        Arrays.fill(screen.pixels, 0);
        radar();
        paint(100, 151, 172, 3, CYAN);
        if (screen.dialogueFrame()) throw new AssertionError("Map movement grid");
        paint(256, 197, 100, 4, CYAN);
        if (screen.dialogueFrame()) throw new AssertionError("Missing right edge");
        paint(346, 165, 20, 16, CYAN);
        if (!screen.dialogueFrame()) throw new AssertionError("Map dialogue");
        paint(100, 151, 172, 3, 0);
        if (screen.dialogueFrame()) throw new AssertionError("Table without nameplate");
        paint(100, 151, 120, 1, CYAN);
        if (!screen.dialogueFrame()) throw new AssertionError("Short speaker name");
        paint(110, 173, 146, 17, CYAN);
        if (screen.dialogueFrame()) throw new AssertionError("Bright map background");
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
        test.intermission();
        test.modal();
        test.weaponList();
        test.actionPopup();
        test.actionLayouts();
        test.forecast();
        test.map();
        test.mapOverlays();
        test.dialogueHold();
        test.pan();
    }
}
