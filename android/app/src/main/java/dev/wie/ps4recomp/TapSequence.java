package dev.wie.ps4recomp;

/** Pairs completed single-finger taps in screen coordinates, independent of the game frame. */
final class TapSequence {
    enum Action { SINGLE, CIRCLE, CONSUME }
    static final int GAP_MS = 260;
    private static final int RADIUS_DP = 28;

    private final float radius;
    private final int gapMs;
    private float x, y;
    private long firstUp = -1;
    private boolean sentCircle;
    private Action action = Action.SINGLE;

    TapSequence(float density) {
        this(density, RADIUS_DP, GAP_MS);
    }

    TapSequence(float density, int radiusDp, int interval) {
        radius = radiusDp * density;
        gapMs = interval;
    }

    // Pair at down so a long second contact cannot let a queued single fire.
    // Only complete() after a valid up can produce a Circle.
    boolean begin(float rawX, float rawY, long downTime) {
        long gap = downTime - firstUp;
        boolean pair = firstUp >= 0 && gap >= 0 && gap < gapMs
                && Math.hypot(rawX - x, rawY - y) <= radius;
        action = pair ? (sentCircle ? Action.CONSUME : Action.CIRCLE) : Action.SINGLE;
        firstUp = -1;
        sentCircle = false;
        x = rawX;
        y = rawY;
        return pair;
    }

    Action complete(long upTime) {
        Action result = action;
        action = Action.SINGLE;
        if (result == Action.SINGLE) firstUp = upTime;
        return result;
    }

    long deadline() {
        return firstUp + gapMs;
    }

    void confirmed() {
        sentCircle = true;
    }

    void reset() {
        firstUp = -1;
        sentCircle = false;
        action = Action.SINGLE;
    }
}
