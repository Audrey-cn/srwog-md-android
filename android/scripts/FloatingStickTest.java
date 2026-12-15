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
        stick.move(456, 500);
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

    public static void main(String[] args) { new FloatingStickTest().check(); }
}
