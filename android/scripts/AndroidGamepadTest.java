package dev.wie.ps4recomp;

import android.view.KeyEvent;

/** JVM checks. Compile and run with the Android SDK android.jar on the classpath. */
public final class AndroidGamepadTest {
    private static void check(boolean valid) {
        if (!valid) throw new AssertionError();
    }

    public static void main(String[] args) {
        int[] keys = {KeyEvent.KEYCODE_BUTTON_A, KeyEvent.KEYCODE_BUTTON_B,
                KeyEvent.KEYCODE_BUTTON_X, KeyEvent.KEYCODE_BUTTON_Y,
                KeyEvent.KEYCODE_BUTTON_L1, KeyEvent.KEYCODE_BUTTON_R1,
                KeyEvent.KEYCODE_BUTTON_L2, KeyEvent.KEYCODE_BUTTON_R2,
                KeyEvent.KEYCODE_BUTTON_THUMBL, KeyEvent.KEYCODE_BUTTON_THUMBR,
                KeyEvent.KEYCODE_BUTTON_START, KeyEvent.KEYCODE_BUTTON_SELECT,
                KeyEvent.KEYCODE_DPAD_LEFT, KeyEvent.KEYCODE_DPAD_UP,
                KeyEvent.KEYCODE_DPAD_RIGHT, KeyEvent.KEYCODE_DPAD_DOWN};
        int[] bits = {0x4000, 0x2000, 0x8000, 0x1000, 0x400, 0x800, 0x100, 0x200,
                2, 4, 8, 0x100000, 0x80, 0x10, 0x20, 0x40};
        for (int i = 0; i < keys.length; ++i) check(AndroidGamepad.mask(keys[i]) == bits[i]);
        check(AndroidGamepad.mask(KeyEvent.KEYCODE_BACK) == 0);
        check(AndroidGamepad.hat(1, -1) == 0x30);
        check(AndroidGamepad.hat(-1, 1) == 0xc0);
        check(AndroidGamepad.hat(0, 0) == 0);
        check(AndroidGamepad.normalize(0, -1, 1, 0, true) == .5f);
        check(AndroidGamepad.normalize(255, 0, 255, 0, true) == 1);
        check(AndroidGamepad.normalize(.05f, -1, 1, .1f, false) == 0);
        check(AndroidGamepad.normalize(-1, -1, 1, .1f, false) == -1);
        check(AndroidGamepad.normalize(1, -1, 1, .1f, false) == 1);
        check(AndroidGamepad.normalize(Float.NaN, -1, 1, .1f, false) == 0);
    }
}
