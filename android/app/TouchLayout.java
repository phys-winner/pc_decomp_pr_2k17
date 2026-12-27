package com.prey.staticrecomp;

import java.util.List;

/** Deterministic control placement and radial geometry (UT3's TouchLayout with Prey's controls). */
final class TouchLayout {
    private TouchLayout() {}
    /** Stable control ids; saved custom positions use NAMES, never these numbers. */
    static final int FIRE = 0, ALT = 1, JUMP = 2, DUCK = 3, USE = 4, WEAPON = 5, RELOAD = 6, SPRINT = 7,
        MORE = 8, PAUSE = 9, TAB = 10, LEAN_LEFT = 11, LEAN_RIGHT = 12, FIRE2 = 13, STICK = 14, FLASHLIGHT = 15,
        PREVIOUS_WEAPON = 16, NEXT_WEAPON = 17, SPECIAL = 18, SCREENSHOT = 19, COUNT = 20;
    static final String[] NAMES = {"fire", "alt", "jump", "duck", "use", "weapon", "reload", "sprint",
        "more", "pause", "tab", "leanleft", "leanright", "fire2", "stick", "flashlight", "previousWeapon", "nextWeapon", "specialUse", "screenshot"};
    /** Anchor corners of the safe area. */
    static final int BOTTOM_RIGHT = 0, BOTTOM_LEFT = 1, TOP_LEFT = 2, TOP_RIGHT = 3;
    static final int[] CORNER = {BOTTOM_RIGHT, BOTTOM_RIGHT, BOTTOM_RIGHT, BOTTOM_RIGHT, BOTTOM_RIGHT, BOTTOM_RIGHT,
        BOTTOM_RIGHT, BOTTOM_LEFT, TOP_RIGHT, TOP_LEFT, TOP_LEFT, BOTTOM_LEFT, BOTTOM_RIGHT, BOTTOM_LEFT, BOTTOM_LEFT, TOP_RIGHT,
        BOTTOM_RIGHT, BOTTOM_RIGHT, BOTTOM_RIGHT, TOP_RIGHT};
    /**
     * Centres in dp from the anchor corner, and diameters. The right thumb's arc holds the combat
     * cluster as in UT3: Fire in its middle, Jump below it, Psi and Crouch at the edge, quick slots,
     * Use and Reload inward. A second Fire sits above the left stick, Sprint beside it. Pause and Tab share
     * the top-left row, and More remains at the top right.
     */
    static final float[] DX = {140, 48, 140, 48, 230, 230, 226, 58, 134, 30, 82, 46, 48, 150, 132, 220, 360, 300, 294, 80};
    static final float[] DY = {142, 156, 50, 80, 218, 128, 42, 196, 30, 30, 30, 290, 246, 200, 112, 30, 88, 88, 270, 30};
    static final float[] SIZE = {92, 68, 70, 62, 62, 68, 56, 54, 44, 44, 44, 50, 50, 64, 120, 48, 48, 48, 60, 48};
    /** Lean is held with the movement thumb busy: optional, shown from the layout editor.
     *  The camera is optional too: its action is in the More pie. */
    static final boolean[] HIDDEN = {false, false, false, false, false, false, false, false,
        false, false, false, true, true, false, false, false, false, false, false, true};
    /** Smallest finger target, whatever the player's control size. */
    static final float MIN_DP = 44;
    /** The smallest designed combat control; below its scale the floor keeps the arc. */
    static final float SMALLEST_DP = 56;
    /** Combat controls follow the thumbs in left-handed mode; utilities keep their corner. */
    static boolean mirrored(int control) { return control <= SPRINT || (control >= LEAN_LEFT && control <= STICK)
            || control == PREVIOUS_WEAPON || control == NEXT_WEAPON || control == SPECIAL; }
    /** Order of placement: what the thumb uses most claims its place first. */
    static final int[] ORDER = {FIRE, JUMP, ALT, DUCK, WEAPON, USE, SPECIAL, RELOAD, FIRE2, SPRINT, MORE, PAUSE, TAB,
        LEAN_LEFT, LEAN_RIGHT, STICK, FLASHLIGHT, PREVIOUS_WEAPON, NEXT_WEAPON, SCREENSHOT};
    /** Height of the default cluster in dp; scale is limited so it fits the safe area. */
    static final float CLUSTER_DP = 266;

    /** Largest control scale at which the right cluster still fits a short screen. */
    static float fitScale(float scale, float safeHeightDp) {
        float limit = Math.max(.5f, (safeHeightDp - 40) / CLUSTER_DP);
        return Math.max(.5f, Math.min(Float.isFinite(scale) ? scale : 1, limit));
    }

    /** The W/A/S/D cross that replaces the floating stick: three cells, centred where the stick rests. */
    static final float DPAD_CELL = 52, DPAD_DX = 132, DPAD_DY = 112;
    static float[] dpadAnchor(float left, float top, float right, float bottom, float density, float scale, boolean leftHanded) {
        float spacing = Math.max(scale, MIN_DP / SMALLEST_DP);
        float dx = DPAD_DX * density * spacing, dy = DPAD_DY * density * spacing;
        return new float[]{leftHanded ? right - dx : left + dx, bottom - dy};
    }
    static float dpadCell(float density, float scale) { return Math.max(MIN_DP, DPAD_CELL * scale) * density; }

    /** Default centre {x,y} in pixels for a control inside the safe rectangle. */
    static float[] anchor(int control, float left, float top, float right, float bottom, float density,
                          float scale, boolean leftHanded) {
        // Camera uses its top-right utility slot, clear of the bottom subtitle band.
        int corner = CORNER[control];
        if (leftHanded && mirrored(control))
            corner = corner == BOTTOM_RIGHT ? BOTTOM_LEFT : corner == BOTTOM_LEFT ? BOTTOM_RIGHT :
                corner == TOP_LEFT ? TOP_RIGHT : TOP_LEFT;
        // Below the smallest designed control the 44dp floor keeps sizes, so spacing stops shrinking too.
        float spacing = mirrored(control) ? Math.max(scale, MIN_DP / SMALLEST_DP) : 1;
        int column = control;
        if (leftHanded && control == PREVIOUS_WEAPON) column = NEXT_WEAPON;
        if (leftHanded && control == NEXT_WEAPON) column = PREVIOUS_WEAPON;
        float dx = DX[column] * density * spacing;
        float dy = DY[control] * density * spacing;
        float x = corner == BOTTOM_RIGHT || corner == TOP_RIGHT ? right - dx : left + dx;
        float y = corner == BOTTOM_RIGHT || corner == BOTTOM_LEFT ? bottom - dy : top + dy;
        return new float[]{x, y};
    }
    static float size(int control, float density, float scale) {
        return Math.max(MIN_DP, SIZE[control] * (mirrored(control) ? scale : 1)) * density;
    }

    static boolean overlaps(float[] a, float[] b, float gap) {
        return a[0] < b[2] + gap && a[2] + gap > b[0] && a[1] < b[3] + gap && a[3] + gap > b[1];
    }
    private static boolean fits(float[] r, List<float[]> others, float gap) {
        if (others != null) for (float[] other : others) if (overlaps(r, other, gap)) return false;
        return true;
    }

    /**
     * Square {left,top,right,bottom} of the given size nearest to (cx,cy) inside the area which
     * overlaps neither occupied nor reserved rectangles; null without room.
     */
    static float[] place(float cx, float cy, float size, float left, float top, float right, float bottom,
                         float step, float gap, List<float[]> occupied, List<float[]> reserved) {
        if (!(size > 0) || !(step > 0) || right - left < size || bottom - top < size) return null;
        cx = Math.max(left + size / 2, Math.min(right - size / 2, cx));
        cy = Math.max(top + size / 2, Math.min(bottom - size / 2, cy));
        float[] preferred = {cx - size / 2, cy - size / 2, cx + size / 2, cy + size / 2};
        if (fits(preferred, occupied, gap) && fits(preferred, reserved, gap)) return preferred;
        float[] best = null;
        float score = Float.POSITIVE_INFINITY;
        for (float y = top; y <= bottom - size + .01f; y += step) for (float x = left; x <= right - size + .01f; x += step) {
            float distance = (x + size / 2 - cx) * (x + size / 2 - cx) + (y + size / 2 - cy) * (y + size / 2 - cy);
            if (distance >= score) continue;
            float[] candidate = {x, y, x + size, y + size};
            if (fits(candidate, occupied, gap) && fits(candidate, reserved, gap)) { best = candidate; score = distance; }
        }
        return best;
    }

    /** Pie sector of a drag direction, 0 at twelve o'clock and clockwise; -1 when shorter than dead. */
    static int sector(float dx, float dy, int count, float dead) {
        if (count < 1 || !Float.isFinite(dx) || !Float.isFinite(dy) || Math.hypot(dx, dy) < dead) return -1;
        double width = Math.PI * 2 / count;
        double angle = Math.atan2(dx, -dy) + width / 2;
        if (angle < 0) angle += Math.PI * 2;
        return (int)Math.floor(angle / width) % count;
    }

    /** Absolute pie hit: CENTER inside the inner disc, -1 outside the pie, else the sector. */
    static final int CENTER = -2;
    static int pieHit(float x, float y, float cx, float cy, float inner, float outer, int count) {
        float dx = x - cx, dy = y - cy;
        double distance = Math.hypot(dx, dy);
        if (!Double.isFinite(distance) || distance > outer) return -1;
        if (distance < inner) return CENTER;
        return sector(dx, dy, count, 0);
    }

    /** Centre angle of a sector in radians, measured like sector(). */
    static double sectorAngle(int index, int count) { return Math.PI * 2 * index / count; }
}
