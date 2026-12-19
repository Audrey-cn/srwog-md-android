package dev.wie.ps4recomp;

import android.graphics.Bitmap;
import android.graphics.Rect;
import android.os.Handler;
import android.view.InputDevice;
import android.view.MotionEvent;
import android.view.PixelCopy;
import android.view.SurfaceView;
import java.util.function.BooleanSupplier;

/** Routes a single gesture to the game or SDL, never both. All callbacks run on the UI thread. */
final class TacticalInput {
    interface Pad { void set(int mask, boolean down); }

    private static final int UP = 0x10, RIGHT = 0x20, DOWN = 0x40, LEFT = 0x80;
    private static final int CIRCLE = 0x2000, CROSS = 0x4000, TRIANGLE = 0x1000;
    private static final int FAST_FORWARD = 0x0800 | CIRCLE; // R1 + Circle
    private final BooleanSupplier inBattle;
    private boolean checkingHold, fastForward, suppressContact;
    private final Runnable holdCheck = this::checkHold;
    private final Runnable renewHold = this::renewHold;
    private final Handler ui;
    private final Pad pad;
    private final SurfaceView surface;
    private final TouchTarget target = new TouchTarget();
    private final Bitmap image = Bitmap.createBitmap(TouchTarget.W, TouchTarget.H, Bitmap.Config.ARGB_8888);
    private final FloatingStick stick;
    private final TapSequence taps;
    private final TwoFinger gesture;
    private boolean twoFingers;
    private static final int NO_ACTION = -1, OPEN_WHEEL = -2;
    private int pending = NO_ACTION;
    private final Runnable singleTimeout = this::commitSingle;
    private MotionEvent down, up;
    private boolean forwarding, copying, confirmTile, marginContact;
    private int generation, scale, held, horizontal, vertical, attempts;
    private int[] viewport;
    private float fingerX, fingerY;
    private int tileX, tileY;
    private final int[] surfaceOrigin = new int[2];
    private Runnable wheelFallback;
    private TouchTarget.Menu retryMenu = TouchTarget.Menu.NONE;
    private final Runnable release = this::releaseKey;
    private final Runnable advance = this::step;
    private final Runnable timeout = this::timeout;
    private final Runnable resample = () -> sample(20);

    TacticalInput(SurfaceView surface, Handler ui, Pad pad, FloatingStick.Sink sink,
                  BooleanSupplier inBattle) {
        this.inBattle = inBattle;
        this.surface = surface;
        this.ui = ui;
        this.pad = pad;
        float density = surface.getResources().getDisplayMetrics().density;
        gesture = new TwoFinger(density);
        stick = new FloatingStick(density, sink);
        ReleaseFeed f = new UpdateStore(surface.getContext()).active();
        taps = f == null ? new TapSequence(density) : new TapSequence(density, f.radius, f.gap);
    }

    private void checkHold() {
        if (down == null || up != null || forwarding || stick.dragged()) return;
        if (inBattle.getAsBoolean()) {
            renewHold();
        } else {
            // Story conversations can appear over a 2D map. Probe once, only
            // after the tap window, without polling the surface on every frame.
            checkingHold = true;
            sample(20);
        }
    }

    private void renewHold() {
        fastForward = true;
        pad.set(FAST_FORWARD, true);
        ui.postDelayed(renewHold, 100);
    }

    private void endHold() {
        ui.removeCallbacks(holdCheck);
        ui.removeCallbacks(renewHold);
        checkingHold = false;
        if (fastForward) pad.set(FAST_FORWARD, false);
        fastForward = false;
    }

    private void releaseKey() {
        if (held != 0) pad.set(held, false);
        held = 0;
        if (horizontal != 0 || vertical != 0) ui.postDelayed(advance, 48);
        else if (confirmTile) ui.postDelayed(resample, 95);
    }

    private void press(int mask) {
        if (held != 0) {
            ui.removeCallbacks(release);
            pad.set(held, false);
        }
        held = mask;
        pad.set(mask, true);
        ui.postDelayed(release, 68);
    }

    private void step() {
        if (Math.abs(horizontal) >= Math.abs(vertical) && horizontal != 0) {
            press(horizontal > 0 ? RIGHT : LEFT);
            horizontal -= Integer.signum(horizontal);
        } else if (vertical != 0) {
            press(vertical > 0 ? DOWN : UP);
            vertical -= Integer.signum(vertical);
        }
    }

    private void stopQueue() {
        confirmTile = false;
        ui.removeCallbacks(resample);
        horizontal = vertical = 0;
        ui.removeCallbacks(advance);
    }

    private void stopKeys() {
        stopQueue();
        ui.removeCallbacks(release);
        releaseKey();
    }

    private void forget() {
        endHold();
        twoFingers = suppressContact = false;
        ++generation;
        ui.removeCallbacks(singleTimeout);
        pending = NO_ACTION;
        ui.removeCallbacks(timeout);
        if (!confirmTile) ui.removeCallbacks(resample);
        if (down != null) down.recycle();
        if (up != null) up.recycle();
        down = up = null;
        wheelFallback = null;
        marginContact = forwarding = false;
        stick.reset();
    }

    void cancel() {
        taps.reset();
        stopKeys();
        if (forwarding && down != null) {
            down.setAction(MotionEvent.ACTION_CANCEL);
            surface.dispatchTouchEvent(down);
        }
        forget();
    }

    private void sample(int retries) {
        int w = surface.getWidth(), h = surface.getHeight();
        if (w <= 0 || h <= 0 || !surface.getHolder().getSurface().isValid()) return;
        int ticket = generation;
        if (copying) {
            retry(ticket, retries);
            return;
        }
        viewport = TouchTarget.viewport(w, h, scale);
        int[] v = viewport;
        copying = true;
        try {
            // Only sample the game surface, on demand. No screenshots are stored.
            PixelCopy.request(surface, new Rect(v[0], v[1], v[0]+v[2], v[1]+v[3]), image, result -> {
                copying = false;
                if (ticket != generation || forwarding || (down == null && wheelFallback == null && !confirmTile)) return;
                if (result != PixelCopy.SUCCESS || surface.getWidth() != w || surface.getHeight() != h) {
                    retry(ticket, retries);
                    return;
                }
                image.getPixels(target.pixels, 0, TouchTarget.W, 0, 0, TouchTarget.W, TouchTarget.H);
                if (checkingHold) {
                    checkingHold = false;
                    if (target.dialogueFrame()) renewHold();
                    return;
                }
                if (confirmTile) {
                    // The map may have scrolled, an event may have started or the
                    // cursor may be blocked. Do not confirm an unrelated selection.
                    int tileAction = target.tap(tileX, tileY, false);
                    boolean reached = target.onMap && (tileAction == TouchTarget.CONFIRM || target.reachedCell());
                    if (target.onMap && !reached && attempts++ < 2) {
                        ui.postDelayed(resample, 64);
                        return;
                    }
                    confirmTile = false;
                    if (reached) press(CIRCLE);
                    return;
                }
                if (up == null && wheelFallback == null) return;
                int action = hit();
                // A weak pulse can hide the cursor for a frame. A retry must
                // never confirm a different menu or fall through to SDL.
                if (retryMenu != TouchTarget.Menu.NONE && target.menu != retryMenu) {
                    forget();
                    return;
                }
                if (wheelFallback != null && (!target.underHandle()
                        || (action == TouchTarget.BLOCK && !target.retryHighlight))) {
                    defer(OPEN_WHEEL);
                    return;
                }
                if (action == TouchTarget.BLOCK && (target.onMap || target.retryHighlight)
                        && attempts++ < 2) {
                    retryMenu = target.menu;
                    ui.postDelayed(resample, 35);
                    return;
                }
                if (action == TouchTarget.CONFIRM) {
                    // A second tap should never accept the next dialog as well.
                    taps.confirmed();
                    finish(action);
                } else if (action == TouchTarget.BLOCK) {
                    forget();
                } else {
                    // A move, a different button or SDL's implicit Circle cannot be undone.
                    defer(action);
                }
            }, ui);
        } catch (IllegalArgumentException unavailable) {
            copying = false;
            retry(ticket, retries);
        }
    }

    // Vulkan may have all swapchain buffers in flight between presents.
    private void retry(int ticket, int retries) {
        if (retries > 0) ui.postDelayed(() -> {
            if (ticket == generation && !forwarding) sample(retries - 1);
        }, 4 + retries % 5);
    }

    private void forwardDown() {
        stopKeys();
        forwarding = true;
        ui.removeCallbacks(timeout);
        surface.dispatchTouchEvent(down);
    }

    private void timeout() {
        if (wheelFallback != null) defer(OPEN_WHEEL);
        else if (up != null) forget();
    }

    private void defer(int result) {
        ++generation; // Ignore a late PixelCopy after the handle timeout.
        ui.removeCallbacks(timeout);
        pending = result;
        ui.postAtTime(singleTimeout, taps.deadline());
    }

    private void commitSingle() {
        if (pending == OPEN_WHEEL) {
            Runnable open = wheelFallback;
            cancel();
            open.run();
        } else if (pending != NO_ACTION) {
            finish(pending);
        }
    }

    private void locate(float rawX, float rawY, int scale) {
        surface.getLocationOnScreen(surfaceOrigin);
        fingerX = rawX - surfaceOrigin[0];
        fingerY = rawY - surfaceOrigin[1];
        this.scale = scale;
        retryMenu = TouchTarget.Menu.NONE;
        attempts = 0;
    }

    private void completeTap(long time) {
        TapSequence.Action action = taps.complete(time);
        if (action != TapSequence.Action.SINGLE) {
            // No PixelCopy, frame classification, SDL or cursor navigation on this path.
            if (action == TapSequence.Action.CIRCLE) press(CIRCLE);
            forget();
            return;
        }
        ui.postDelayed(timeout, 190);
        sample(20);
    }

    void tapUnderHandle(long time, Runnable open) {
        if (!marginContact) return;
        marginContact = false;
        wheelFallback = open;
        completeTap(time);
    }

    private int hit() {
        tileX = (int) Math.floor((fingerX - viewport[0]) * TouchTarget.W / viewport[2]);
        tileY = (int) Math.floor((fingerY - viewport[1]) * TouchTarget.H / viewport[3]);
        return target.tap(tileX, tileY);
    }

    private void finish(int result) {
        if (result == TouchTarget.MOVE) {
            horizontal = target.dx;
            vertical = target.dy;
            attempts = 0;
            confirmTile = target.onMap;
            if (confirmTile) target.rememberCell();
            step();
        } else if (result == TouchTarget.CONFIRM) press(CIRCLE);
        else if (result == TouchTarget.BACK) press(CROSS);
        else if (result == TouchTarget.DETAILS) press(TRIANGLE);
        else if (result == TouchTarget.PASS && down != null && up != null) {
            surface.dispatchTouchEvent(down);
            surface.dispatchTouchEvent(up);
        }
        forget();
    }

    boolean dispatch(MotionEvent event, boolean game, boolean margin, int scale) {
        int action = event.getActionMasked();
        if (action == MotionEvent.ACTION_DOWN) {
            if ((!game && !margin) || !event.isFromSource(InputDevice.SOURCE_TOUCHSCREEN)) {
                cancel();
                return false;
            }
            // Invalidate any in-flight copy before it can change the new selection.
            // Let an immediate Circle finish its full pulse, even on a fast double tap.
            boolean pair = taps.begin(event.getRawX(), event.getRawY(), event.getEventTime());
            if (!pair && pending != OPEN_WHEEL) commitSingle();
            stopQueue();
            forget();
            // Lock onto the original contact. Release drift must not select a neighbor.
            locate(event.getRawX(), event.getRawY(), scale);
            marginContact = margin;
            if (margin) return false; // The handle still owns inward swipes.
            down = MotionEvent.obtain(event);
            stick.begin(event.getRawX(), event.getRawY());
            ui.postAtTime(holdCheck, event.getEventTime() + FloatingStick.TAP_MS);
            return true;
        }
        if (down == null) return false;
        if (action == MotionEvent.ACTION_CANCEL) {
            cancel();
            return true;
        }
        if (suppressContact) {
            if (action == MotionEvent.ACTION_UP) forget();
            return true;
        }
        if (twoFingers) {
            int key = 0;
            if (event.getPointerCount() == 2) {
                key = gesture.move(event.getX(0), event.getY(0), event.getX(1), event.getY(1), event.getEventTime());
                if (action == MotionEvent.ACTION_POINTER_UP && key == 0) key = gesture.end(event.getEventTime());
            }
            if (key != 0) press(key);
            if (event.getPointerCount() != 2 || action == MotionEvent.ACTION_POINTER_UP) {
                twoFingers = false;
                suppressContact = true;
                if (action == MotionEvent.ACTION_UP) forget();
            }
            return true;
        }
        if (!forwarding && action == MotionEvent.ACTION_POINTER_DOWN) {
            taps.reset();
            boolean wasHolding = fastForward;
            endHold();
            if (wasHolding) {
                // A second finger releases fast-forward, never starts a late SDL tap.
                suppressContact = true;
                return true;
            }
            boolean canTap = !stick.dragged() && event.getEventTime() - down.getEventTime() < 350;
            stick.reset();
            if (event.getPointerCount() == 2 && !inBattle.getAsBoolean()) {
                stopKeys();
                ++generation;
                twoFingers = true;
                gesture.begin(event.getX(0), event.getY(0), event.getX(1), event.getY(1),
                        event.getEventTime(), canTap);
                return true;
            }
            forwardDown();
        }
        if (forwarding) {
            surface.dispatchTouchEvent(event);
            if (action == MotionEvent.ACTION_UP) forget();
            return true;
        }
        if (action == MotionEvent.ACTION_MOVE) {
            boolean wasDragging = stick.dragged();
            stick.move(event.getRawX(), event.getRawY());
            if (!wasDragging && stick.dragged()) endHold();
        } else if (action == MotionEvent.ACTION_UP) {
            boolean tap = !fastForward && stick.isTap(event.getRawX(), event.getRawY(),
                    event.getEventTime() - down.getEventTime());
            endHold();
            stick.reset();
            if (!tap) {
                taps.reset();
                forget();
            } else {
                up = MotionEvent.obtain(event);
                completeTap(event.getEventTime());
            }
        }
        return true;
    }
}
