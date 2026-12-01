package com.prey.staticrecomp;

/** One touch owner. Outcomes use Prey actions, independent of Android's event batching. */
final class WeaponGesture {
    static final long HOLD_MS = 220;
    static final int OFF = 0, LAST = 1, NEXT = 2, PREVIOUS = 3, CONFIRM = 4;
    int pointer = -1;
    boolean wheel;
    float dx, dy;
    private float startX, startY, slop, threshold;
    private long startTime;
    private boolean dragged;

    boolean begin(int id, float x, float y, long time, float touchSlop, float density) {
        if (pointer >= 0) return false;
        pointer = id;
        startX = x;
        startY = y;
        startTime = time;
        slop = touchSlop;
        threshold = Math.max(2 * slop, 24 * density);
        dx = dy = 0;
        wheel = dragged = false;
        return true;
    }

    boolean openDue(long time, boolean swipe) {
        return pointer >= 0 && !wheel && (dragged ? swipe : time - startTime >= HOLD_MS);
    }

    void move(float x, float y) {
        dx = x - startX;
        dy = y - startY;
        if (Math.hypot(dx, dy) > slop) dragged = true;
    }

    int release(long time, int tap, boolean swipe, boolean insideButton) {
        if (pointer < 0) return OFF;
        pointer = -1; // Keep the final delta until the movie acknowledges the selection.
        if (wheel) return insideButton ? OFF : CONFIRM;
        if (swipe && Math.abs(dx) >= threshold && Math.abs(dx) > 1.4f * Math.abs(dy))
            return dx < 0 ? PREVIOUS : NEXT;
        return !dragged && time - startTime < HOLD_MS ? tap : OFF;
    }

    void clear() { pointer = -1; wheel = false; }
}
