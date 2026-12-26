package dev.wie.ps4recomp;

import static dev.wie.ps4recomp.TapSequence.Action.*;

/** Standalone JVM checks for the touch clock, slop and one-Circle-per-pair contract. */
public final class TapSequenceTest {
    private static void check(boolean condition, String label) {
        if (!condition) throw new AssertionError(label);
    }

    private static TapSequence first() {
        TapSequence taps = new TapSequence(2.75f);
        check(!taps.begin(100, 200, 1000), "First down");
        check(taps.complete(1150) == SINGLE, "First tap");
        check(taps.deadline() == 1410, "Window starts on release");
        return taps;
    }

    public static void main(String[] args) {
        TapSequence configured = new TapSequence(2, 35, 320);
        configured.begin(100, 200, 1000);
        configured.complete(1100);
        check(configured.deadline() == 1420 && configured.begin(170, 200, 1419), "Signed tap settings");
        TapSequence taps = first();
        check(taps.begin(177, 200, 1409), "Y700 radius and last millisecond");
        check(taps.complete(1560) == CIRCLE, "Pair before second release");
        check(!taps.begin(177, 200, 1570), "Third tap starts another pair");
        check(taps.complete(1580) == SINGLE, "Third tap");
        check(taps.begin(177, 200, 1600), "Fourth tap pairs with third");
        check(taps.complete(1640) == CIRCLE, "Fourth tap");

        taps = first();
        taps.confirmed();
        check(taps.begin(77, 170, 1200), "Already confirmed");
        check(taps.complete(1250) == CONSUME, "Never accept the next prompt");
        check(!first().begin(178, 200, 1200), "Outside radius");
        check(!first().begin(155, 255, 1200), "Use radial distance");
        check(!first().begin(100, 200, 1410), "Expired pair");
        check(!first().begin(100, 200, 1149), "Out-of-order contact");

        taps = first();
        taps.reset();
        check(!taps.begin(100, 200, 1200), "Focus or overlay change");
        taps = first();
        check(taps.begin(100, 200, 1200), "Candidate");
        // A drag never calls complete. The next contact must not inherit it.
        check(!taps.begin(100, 200, 1260), "Interrupted pair");
        check(taps.complete(1320) == SINGLE, "New tap after dragging");
        taps = first();
        taps.begin(100, 200, 1200);
        taps.reset();
        check(taps.complete(1300) == SINGLE, "Cancelled candidate cannot confirm");

        taps = new TapSequence(1f);
        taps.begin(0, 0, 0);
        taps.complete(10);
        check(!taps.begin(29, 0, 20), "Density-aware radius");
        check(taps.complete(30) == SINGLE, "Distinct tap");
        check(taps.begin(57, 0, 40), "New origin");
        check(taps.complete(45) == CIRCLE, "Pair at 1x");
    }
}
