package dev.wie.ps4recomp;

import android.hardware.input.InputManager;
import android.os.Handler;
import android.util.SparseArray;
import android.view.InputDevice;
import android.view.KeyEvent;
import android.view.MotionEvent;

/** Android controller events go straight to ScePad, including devices unknown to SDL. */
final class AndroidGamepad implements InputManager.InputDeviceListener {
    interface Sink {
        void update(int buttons, float lx, float ly, float rx, float ry, float l2, float r2);
    }

    private final InputManager manager;
    private final Sink sink;
    private final Runnable takeOver, restoreTouch;
    private final SparseArray<State> devices = new SparseArray<>();

    AndroidGamepad(InputManager manager, Handler handler, Sink sink, Runnable takeOver, Runnable restoreTouch) {
        this.manager = manager;
        this.sink = sink;
        this.takeOver = takeOver;
        this.restoreTouch = restoreTouch;
        manager.registerInputDeviceListener(this, handler);
    }

    // Android's standard gamepad layout is positional. Keep the game's own
    // confirm/cancel convention, including simultaneous shoulder and face keys.
    static int mask(int code) {
        switch (code) {
            case KeyEvent.KEYCODE_BUTTON_A: return 0x4000; // south, Cross
            case KeyEvent.KEYCODE_BUTTON_B: return 0x2000; // east, Circle
            case KeyEvent.KEYCODE_BUTTON_X: return 0x8000; // west, Square
            case KeyEvent.KEYCODE_BUTTON_Y: return 0x1000; // north, Triangle
            case KeyEvent.KEYCODE_BUTTON_L1: return 0x400;
            case KeyEvent.KEYCODE_BUTTON_R1: return 0x800;
            case KeyEvent.KEYCODE_BUTTON_L2: return 0x100;
            case KeyEvent.KEYCODE_BUTTON_R2: return 0x200;
            case KeyEvent.KEYCODE_BUTTON_THUMBL: return 2;
            case KeyEvent.KEYCODE_BUTTON_THUMBR: return 4;
            case KeyEvent.KEYCODE_BUTTON_START:
            case KeyEvent.KEYCODE_MENU: return 8; // Options
            case KeyEvent.KEYCODE_BUTTON_SELECT: return 0x100000; // touchpad click
            case KeyEvent.KEYCODE_DPAD_UP: return 0x10;
            case KeyEvent.KEYCODE_DPAD_RIGHT: return 0x20;
            case KeyEvent.KEYCODE_DPAD_DOWN: return 0x40;
            case KeyEvent.KEYCODE_DPAD_LEFT: return 0x80;
            default: return 0;
        }
    }

    static int hat(float x, float y) {
        return (x < -.5f ? 0x80 : x > .5f ? 0x20 : 0)
                | (y < -.5f ? 0x10 : y > .5f ? 0x40 : 0);
    }

    private static final class State {
        int keys, hat, active;
        float lx, ly, rx, ry, l2, r2;
    }

    private State state(int id) {
        State s = devices.get(id);
        if (s == null) {
            s = new State();
            devices.put(id, s);
        }
        return s;
    }

    private static boolean pad(int sources) {
        return (sources & InputDevice.SOURCE_GAMEPAD) == InputDevice.SOURCE_GAMEPAD
                || (sources & InputDevice.SOURCE_JOYSTICK) == InputDevice.SOURCE_JOYSTICK;
    }

    boolean key(KeyEvent event) {
        int code = event.getKeyCode(), bit = mask(code);
        if (bit == 0) return false;
        if (!pad(event.getSource()) && !KeyEvent.isGamepadButton(code)) {
            InputDevice device = event.getDevice();
            if (device == null || !pad(device.getSources())) return false;
        }
        int action = event.getAction();
        if (action != KeyEvent.ACTION_DOWN && action != KeyEvent.ACTION_UP) return false;
        State s = state(event.getDeviceId());
        int before = s.keys;
        if (action == KeyEvent.ACTION_DOWN && !event.isCanceled()) s.keys |= bit;
        else s.keys &= ~bit;
        if (before != s.keys) {
            if ((s.keys & ~before) != 0) takeOver.run();
            publish();
        }
        return true;
    }

    private static InputDevice.MotionRange range(InputDevice d, int axis) {
        return d == null ? null : d.getMotionRange(axis, InputDevice.SOURCE_JOYSTICK);
    }

    static float normalize(float value, float min, float max, float flat, boolean trigger) {
        if (!(max > min) || !Float.isFinite(value)) return 0;
        float center = trigger ? min : (min + max) * .5f;
        if (Math.abs(value - center) <= flat) return 0;
        float f = (value - center) / (max - center);
        return Math.max(trigger ? 0 : -1, Math.min(1, f));
    }

    private static float axis(MotionEvent e, InputDevice device, int axis, boolean trigger) {
        InputDevice.MotionRange r = range(device, axis);
        float value = e.getAxisValue(axis);
        return r == null ? normalize(value, trigger ? 0 : -1, 1, 0, trigger)
                : normalize(value, r.getMin(), r.getMax(), r.getFlat(), trigger);
    }

    boolean motion(MotionEvent e) {
        if (!e.isFromSource(InputDevice.SOURCE_JOYSTICK)) return false;
        if (e.getActionMasked() == MotionEvent.ACTION_CANCEL) {
            release(e.getDeviceId());
            return true;
        }
        if (e.getActionMasked() != MotionEvent.ACTION_MOVE) return false;
        InputDevice d = e.getDevice();
        State s = state(e.getDeviceId());
        s.lx = axis(e, d, MotionEvent.AXIS_X, false);
        s.ly = axis(e, d, MotionEvent.AXIS_Y, false);
        // Some USB descriptors expose RX/RY instead of Android's usual Z/RZ.
        boolean alt = range(d, MotionEvent.AXIS_RX) != null && range(d, MotionEvent.AXIS_RY) != null
                && (range(d, MotionEvent.AXIS_Z) == null || range(d, MotionEvent.AXIS_RZ) == null
                    || range(d, MotionEvent.AXIS_Z).getMin() >= 0);
        s.rx = axis(e, d, alt ? MotionEvent.AXIS_RX : MotionEvent.AXIS_Z, false);
        s.ry = axis(e, d, alt ? MotionEvent.AXIS_RY : MotionEvent.AXIS_RZ, false);
        s.l2 = Math.max(axis(e, d, MotionEvent.AXIS_LTRIGGER, true), axis(e, d, MotionEvent.AXIS_BRAKE, true));
        s.r2 = Math.max(axis(e, d, MotionEvent.AXIS_RTRIGGER, true), axis(e, d, MotionEvent.AXIS_GAS, true));
        if (alt && range(d, MotionEvent.AXIS_Z) != null && range(d, MotionEvent.AXIS_RZ) != null) {
            s.l2 = Math.max(s.l2, axis(e, d, MotionEvent.AXIS_Z, true));
            s.r2 = Math.max(s.r2, axis(e, d, MotionEvent.AXIS_RZ, true));
        }
        s.hat = hat(e.getAxisValue(MotionEvent.AXIS_HAT_X), e.getAxisValue(MotionEvent.AXIS_HAT_Y));
        int active = s.hat | (Math.max(Math.abs(s.lx), Math.abs(s.ly)) > .2f ? 1 : 0)
                | (Math.max(Math.abs(s.rx), Math.abs(s.ry)) > .2f ? 2 : 0)
                | (s.l2 > .1f ? 4 : 0) | (s.r2 > .1f ? 8 : 0);
        if ((active & ~s.active) != 0) takeOver.run();
        s.active = active;
        publish();
        return true;
    }

    private final State virtual = new State();

    void virtualInput(int keys, float lx, float ly, float rx, float ry, float l2, float r2) {
        virtual.keys = keys;
        virtual.lx = lx;
        virtual.ly = ly;
        virtual.rx = rx;
        virtual.ry = ry;
        virtual.l2 = l2;
        virtual.r2 = r2;
        publish();
    }

    // Composite controllers can deliver keys and axes on separate Android IDs.
    private void publish() {
        int buttons = virtual.keys;
        float lx = virtual.lx, ly = virtual.ly, rx = virtual.rx, ry = virtual.ry;
        float l2 = virtual.l2, r2 = virtual.r2;
        for (int i = 0; i < devices.size(); ++i) {
            State s = devices.valueAt(i);
            buttons |= s.keys | s.hat;
            if (s.lx*s.lx + s.ly*s.ly > lx*lx + ly*ly) { lx = s.lx; ly = s.ly; }
            if (s.rx*s.rx + s.ry*s.ry > rx*rx + ry*ry) { rx = s.rx; ry = s.ry; }
            l2 = Math.max(l2, s.l2);
            r2 = Math.max(r2, s.r2);
        }
        sink.update(buttons, lx, ly, rx, ry, l2, r2);
    }

    private void release(int id) {
        if (devices.get(id) == null) return;
        devices.remove(id);
        publish();
        if (devices.size() == 0) restoreTouch.run();
    }

    void clear() {
        if (devices.size() == 0) return;
        devices.clear();
        publish();
        restoreTouch.run();
    }

    void close() {
        manager.unregisterInputDeviceListener(this);
        clear();
    }

    @Override public void onInputDeviceAdded(int id) {}
    @Override public void onInputDeviceRemoved(int id) { release(id); }
    @Override public void onInputDeviceChanged(int id) { release(id); }
}
