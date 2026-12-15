package dev.wie.ps4recomp;

import android.graphics.Bitmap;
import android.graphics.Rect;
import android.os.Handler;
import android.view.InputDevice;
import android.view.MotionEvent;
import android.view.PixelCopy;
import android.view.SurfaceView;

/** Routes a single gesture to the game or SDL, never both. All callbacks run on the UI thread. */
final class TacticalInput {
    interface Pad { void set(int mask, boolean down); }

    private static final int UP = 0x10, RIGHT = 0x20, DOWN = 0x40, LEFT = 0x80;
    private static final int CIRCLE = 0x2000, CROSS = 0x4000, TRIANGLE = 0x1000;
    private final Handler ui;
    private final Pad pad;
    private final SurfaceView surface;
    private final TouchTarget target = new TouchTarget();
    private final Bitmap image = Bitmap.createBitmap(TouchTarget.W, TouchTarget.H, Bitmap.Config.ARGB_8888);
    private final float density;
    private MotionEvent down, up;
    private boolean forwarding, moved, ready, copying, tracking, confirmTile;
    private int generation, scale, held, horizontal, vertical, attempts;
    private int[] viewport;
    private float fingerX, fingerY;
    private int tileX, tileY, sentX, sentY;
    private final Runnable release = this::releaseKey;
    private final Runnable advance = this::step;
    private final Runnable timeout = this::timeout;
    private final Runnable resample = () -> sample(20);

    TacticalInput(SurfaceView surface, Handler ui, Pad pad) {
        this.surface = surface;
        this.ui = ui;
        this.pad = pad;
        density = surface.getResources().getDisplayMetrics().density;
    }

    private void releaseKey() {
        if (held != 0) pad.set(held, false);
        held = 0;
        if (horizontal != 0 || vertical != 0) ui.postDelayed(advance, 48);
        else if (confirmTile) ui.postDelayed(resample, 95);
    }

    private void press(int mask) {
        held = mask;
        pad.set(mask, true);
        ui.postDelayed(release, 68);
    }

    private void step() {
        if (Math.abs(horizontal) >= Math.abs(vertical) && horizontal != 0) {
            press(horizontal > 0 ? RIGHT : LEFT);
            sentX += Integer.signum(horizontal);
            horizontal -= Integer.signum(horizontal);
        } else if (vertical != 0) {
            press(vertical > 0 ? DOWN : UP);
            sentY += Integer.signum(vertical);
            vertical -= Integer.signum(vertical);
        }
    }

    private void stopKeys() {
        confirmTile = false;
        ui.removeCallbacks(resample);
        horizontal = vertical = 0;
        ui.removeCallbacks(advance);
        ui.removeCallbacks(release);
        releaseKey();
    }

    private void forget() {
        ++generation;
        ui.removeCallbacks(timeout);
        if (!confirmTile) ui.removeCallbacks(resample);
        if (down != null) down.recycle();
        if (up != null) up.recycle();
        down = up = null;
        moved = ready = tracking = forwarding = false;
    }

    void cancel() {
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
                if (ticket != generation || forwarding || (down == null && !confirmTile)) return;
                if (result != PixelCopy.SUCCESS || surface.getWidth() != w || surface.getHeight() != h) {
                    retry(ticket, retries);
                    return;
                }
                image.getPixels(target.pixels, 0, TouchTarget.W, 0, 0, TouchTarget.W, TouchTarget.H);
                if (confirmTile) {
                    // The map may have scrolled, an event may have started or the
                    // cursor may be blocked. Do not confirm an unrelated selection.
                    int tileAction = target.tap(tileX, tileY);
                    boolean reached = target.onMap && (tileAction == TouchTarget.CONFIRM || target.reachedCell());
                    if (target.onMap && !reached && attempts++ < 2) {
                        ui.postDelayed(resample, 64);
                        return;
                    }
                    confirmTile = false;
                    if (reached) press(CIRCLE);
                    return;
                }
                // During the cursor pulse a single frame may lack a corner.
                if (target.radar() && hit() == TouchTarget.BLOCK && target.onMap && attempts++ < 2) {
                    ui.postDelayed(resample, 35);
                    return;
                }
                ready = true;
                if (up != null) finish();
                else if (moved) drag();
            }, ui);
        } catch (IllegalArgumentException unavailable) {
            copying = false;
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
        if (down == null || forwarding) return;
        if (up != null) {
            // Never convert a missing frame into an accidental confirm.
            if (moved && !target.onMap) scroll();
            forget();
        } else if (!moved && ready && hit() == TouchTarget.PASS) {
            forwardDown();
        }
    }

    private int hit() {
        tileX = (int) Math.floor((fingerX - viewport[0]) * TouchTarget.W / viewport[2]);
        tileY = (int) Math.floor((fingerY - viewport[1]) * TouchTarget.H / viewport[3]);
        return tracking ? target.project(tileX, tileY) : target.tap(tileX, tileY);
    }

    private void drag() {
        int action = hit();
        if (!target.onMap || action == TouchTarget.BLOCK) return;
        tracking = true;
        // Replace stale directions as the finger turns. No Circle on release.
        horizontal = target.dx - sentX;
        vertical = target.dy - sentY;
        if (held == 0) {
            ui.removeCallbacks(advance);
            step();
        }
    }

    private void scroll() {
        float dx = (fingerX - down.getX()) / density;
        float dy = (fingerY - down.getY()) / density;
        float distance = Math.max(Math.abs(dx), Math.abs(dy));
        if (distance < 16) return;
        int count = Math.min(6, 1 + (int) ((distance - 16) / 55));
        if (Math.abs(dx) > Math.abs(dy)) horizontal = dx < 0 ? -count : count;
        else vertical = dy < 0 ? -count : count;
        step();
    }

    private void finish() {
        if (moved) {
            drag();
            if (!tracking && !target.onMap) scroll();
        } else if (up.getEventTime() - down.getEventTime() < 360) {
            int result = hit();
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
            else if (result == TouchTarget.PASS) {
                surface.dispatchTouchEvent(down);
                surface.dispatchTouchEvent(up);
            }
        }
        forget();
    }

    boolean dispatch(MotionEvent event, boolean game, int scale) {
        int action = event.getActionMasked();
        fingerX = event.getX();
        fingerY = event.getY();
        if (action == MotionEvent.ACTION_DOWN) {
            cancel();
            if (!game || !event.isFromSource(InputDevice.SOURCE_TOUCHSCREEN)) return false;
            down = MotionEvent.obtain(event);
            this.scale = scale;
            attempts = sentX = sentY = 0;
            sample(20);
            ui.postDelayed(timeout, 200);
            return true;
        }
        if (down == null) return false;
        if (action == MotionEvent.ACTION_CANCEL) {
            cancel();
            return true;
        }
        if (!forwarding && action == MotionEvent.ACTION_POINTER_DOWN) forwardDown();
        if (forwarding) {
            surface.dispatchTouchEvent(event);
            if (action == MotionEvent.ACTION_UP) forget();
            return true;
        }
        moved |= Math.max(Math.abs(fingerX - down.getX()), Math.abs(fingerY - down.getY())) >= density * 12;
        if (action == MotionEvent.ACTION_UP) {
            up = MotionEvent.obtain(event);
            ui.removeCallbacks(timeout);
            if (ready) finish();
            else ui.postDelayed(timeout, 190);
        } else if (moved && ready) drag();
        return true;
    }
}
