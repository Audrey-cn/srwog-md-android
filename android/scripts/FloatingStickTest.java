package dev.wie.ps4recomp;

/** Standalone JVM test for the touch-to-ScePad axis contract. */
public final class FloatingStickTest {
    private int x = 128, y = 128, outputs;
    private final FloatingStick stick = new FloatingStick(2f, (a, b) -> {
        x = a;
        y = b;
        outputs++;
    });

    private void expect(int horizontal, int vertical, boolean moved) {
        if (x != horizontal || y != vertical || stick.dragged() != moved)
            throw new AssertionError("Stick " + x + "," + y + " drag=" + stick.dragged());
    }

    private void check() {
        stick.begin(400, 500);
        stick.move(408, 499);
        expect(128, 128, false);
        stick.move(464, 500);
        expect(192, 128, true);
        stick.move(496, 500);
        expect(255, 128, true);
        stick.move(1200, 500);
        expect(255, 128, true);
        if (outputs != 2) throw new AssertionError("Repeated value");
        stick.move(240, 340);
        expect(37, 37, true);
        stick.move(400, 500);
        expect(128, 128, true);
        stick.move(400, 780);
        expect(128, 255, true);
        stick.reset();
        expect(128, 128, false);
        stick.begin(1620, 340);
        stick.move(1620, 200);
        expect(128, 0, true);
        stick.begin(560, 70);
        expect(128, 128, false);
        stick.move(10, 70);
        expect(0, 128, true);
        stick.reset();
        expect(128, 128, false);
    }

    private void y700() {
        FloatingStick pad = new FloatingStick(2.75f, (a, b) -> { x = a; y = b; });
        pad.begin(1520, 950);
        pad.move(1564, 950);
        if (pad.dragged() || !pad.isTap(1564, 950, 499) || x != 128 || y != 128)
            throw new AssertionError("44 px drift should still tap");
        if (pad.isTap(1565, 950, 100) || pad.isTap(1520, 950, 500))
            throw new AssertionError("Release slop or time limit ignored");
        pad.move(1552, 982);
        pad.move(1520, 950);
        if (!pad.dragged() || pad.isTap(1520, 950, 120))
            throw new AssertionError("Returning to the center must not confirm");
        pad.reset();
        pad.begin(100, 150);
        pad.move(232, 150);
        if (x != 255 || y != 128) throw new AssertionError("Full travel changed");
    }

    public static void main(String[] args) {
        FloatingStickTest test = new FloatingStickTest();
        test.check();
        test.y700();
    }
}
