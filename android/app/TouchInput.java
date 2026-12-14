package com.prey.staticrecomp;

/** Pointer ownership and sampling, independent of Android and the render rate (UT3's TouchInput). */
final class TouchInput {
    /** Held actions; TouchControls maps them to Prey's PC keys and mouse buttons. */
    static final int FIRE = 1, ALT = 2, JUMP = 4, DUCK = 8, USE = 16, RELOAD = 32, SPRINT = 64, PAUSE = 128,
        TAB = 256, LEAN_LEFT = 512, LEAN_RIGHT = 1024, FLASHLIGHT = 2048, SCOPE = 4096, INVENTORY = 8192,
        MAP = 1 << 14, QUICKSAVE = 1 << 15, QUICKLOAD = 1 << 16;
    /** Quick slots 1..9, 0: SLOT1 << index. */
    static final int SLOT1 = 1 << 17, SLOTS = 10;
    /** The game's favourites wheel: the middle mouse button held while the finger picks a sector. */
    static final int WHEEL = SLOT1 << SLOTS, SPECIAL = WHEEL << 1;
    static final int ACTIONS = (SPECIAL << 1) - 1;
    /** What a contact does: drive the stick, turn the camera, or only hold its action. */
    static final int MOVEMENT = 1, LOOK = 2, BUTTON = 3, PASSIVE = 4;
    /** Buttons whose contact also turns the camera when dragged: the thumb that just fired, jumped or
     *  crouched keeps aiming without lifting first. */
    static final int LOOK_BUTTONS = FIRE | ALT | JUMP | DUCK | WHEEL;
    /** Latched actions that end with the stick contact: a tapped Sprint runs until the thumb stops. */
    static final int STICK_LATCHES = SPRINT;
    /**
     * Look acceleration: a drag slower than ACCEL_SLOW dp/ms turns linearly; the gain then rises
     * evenly to ACCEL_MAX at ACCEL_FAST, so a quick swipe turns around while slow aiming keeps its
     * precision.
     */
    static final float ACCEL_SLOW = .5f, ACCEL_FAST = 2.5f, ACCEL_MAX = 2.5f;
    /** Speed smoothing time constant; touch samples arrive every 4-8 ms. */
    static final float ACCEL_SMOOTH_MS = 30;
    interface Sink {
        void submit(float moveX, float moveY, float lookX, float lookY, int held);
        void reset();
    }
    private final Sink sink;
    private final int[] ids = new int[10], actions = new int[10], roles = new int[10];
    private final float[] x = new float[10], y = new float[10], speed = new float[10], untimed = new float[10];
    private final long[] times = new long[10];
    /** Every looking contact turns the camera by its own movement: a held button never blocks another finger. */
    private final boolean[] looks = new boolean[10];
    private int movement = -1;
    private int latched, pulsed;
    private float anchorX, anchorY, moveX, moveY;
    private float radius = 60, gain = 1, altGain = 1, density = 1, padDead = 1;
    private boolean invertY, acceleration = true, pad, stickSprint, autoSprinting;

    void stickSprint(boolean enabled) {
        stickSprint = enabled;
        if (!enabled && autoSprinting) { autoSprinting = false; send(0, 0); }
    }
    boolean autoSprinting() { return autoSprinting; }

    TouchInput(Sink sink) { this.sink = sink; clear(); }

    void configure(float radiusPixels, float countsPerPixel, float alternativeGain, boolean invert) {
        radius = Math.max(1, finite(radiusPixels, 60));
        gain = Math.max(0.001f, finite(countsPerPixel, 1));
        altGain = Math.max(0.1f, Math.min(3, finite(alternativeGain, 1)));
        invertY = invert;
    }
    void density(float value) { density = Math.max(.5f, Math.min(8, finite(value, 1))); }
    void acceleration(boolean enabled) { acceleration = enabled; }

    private static float finite(float value, float fallback) {
        return Float.isNaN(value) || Float.isInfinite(value) ? fallback : value;
    }
    /** Camera gain at a smoothed finger speed in dp/ms (1 when slow). */
    static float accelerationGain(float dpPerMs) {
        float t = (dpPerMs - ACCEL_SLOW) / (ACCEL_FAST - ACCEL_SLOW);
        return 1 + (ACCEL_MAX - 1) * (Float.isFinite(t) ? Math.max(0, Math.min(1, t)) : 0);
    }

    private int find(int id) {
        for (int i = 0; i < ids.length; ++i) if (ids[i] == id) return i;
        return -1;
    }

    /** time: MotionEvent time in ms for look acceleration, -1 when unknown. */
    boolean down(int id, float px, float py, int action, int role, long time) {
        if (id < 0 || find(id) >= 0 || !valid(px, py) || (action & ~ACTIONS) != 0) return false;
        int slot = find(-1);
        if (slot < 0) return false;
        // The stick zone holds one stick; a second finger there turns the camera, also on the left Fire.
        if (role == MOVEMENT && movement >= 0) role = LOOK;
        ids[slot] = id; actions[slot] = action; roles[slot] = role; x[slot] = px; y[slot] = py;
        times[slot] = time; speed[slot] = untimed[slot] = 0;
        if (role == MOVEMENT) {
            movement = slot; anchorX = px; anchorY = py; moveX = moveY = 0;
        }
        looks[slot] = role == LOOK || (role == BUTTON && Integer.bitCount(action) == 1 && (action & LOOK_BUTTONS) != 0);
        send(0, 0);
        return true;
    }

    /** Call for every historical sample, then the current sample. */
    void move(int id, float px, float py, long time) {
        int slot = find(id);
        if (slot < 0 || !valid(px, py)) return;
        float dx = 0, dy = 0;
        if (slot == movement && pad) {
            // A W/A/S/D cross: eight directions, the diagonals between two buttons.
            float nx = px - anchorX, ny = anchorY - py;
            if (Math.hypot(nx, ny) < padDead) moveX = moveY = 0;
            else {
                double step = Math.PI / 4, angle = Math.round(Math.atan2(ny, nx) / step) * step;
                moveX = Math.abs(Math.cos(angle)) < 1e-3 ? 0 : (float)Math.cos(angle);
                moveY = Math.abs(Math.sin(angle)) < 1e-3 ? 0 : (float)Math.sin(angle);
            }
        } else if (slot == movement) {
            float nx = (px - anchorX) / radius, ny = (anchorY - py) / radius;
            float length = (float)Math.hypot(nx, ny);
            float magnitude = Math.max(0, Math.min(1, (length - 0.12f) / 0.88f));
            float forward = ny / Math.max(1, length);
            autoSprinting = stickSprint && forward >= (autoSprinting ? .75f : .90f);
            moveX = length > 0 ? nx / length * magnitude : 0;
            moveY = length > 0 ? ny / length * magnitude : 0;
        }
        if (looks[slot]) {
            float multiplier = ((held() & ALT) != 0 ? altGain : 1) * lookGain(slot, px - x[slot], py - y[slot], time);
            dx = (px - x[slot]) * gain * multiplier;
            dy = (py - y[slot]) * gain * multiplier * (invertY ? -1 : 1);
        }
        x[slot] = px; y[slot] = py;
        send(dx, dy);
    }

    /** Acceleration from the smoothed finger speed; untimed samples stay linear. */
    private float lookGain(int slot, float dx, float dy, long time) {
        if (!acceleration || time < 0) return 1;
        if (times[slot] < 0 || time < times[slot]) { times[slot] = time; untimed[slot] = speed[slot] = 0; return 1; }
        // Samples sharing a millisecond are timed together with the next one.
        untimed[slot] += (float)Math.hypot(dx, dy) / density;
        long dt = time - times[slot];
        if (dt > 0) {
            speed[slot] += (untimed[slot] / dt - speed[slot]) * (float)(1 - Math.exp(-dt / ACCEL_SMOOTH_MS));
            times[slot] = time; untimed[slot] = 0;
        }
        return accelerationGain(speed[slot]);
    }

    /** Camera counts from the gyroscope, already in counts. The sink transmits motion only;
     *  actual touchscreen DOWN events establish ownership independently of these samples. */
    void relativeLook(float dx, float dy) {
        if (!valid(dx, dy)) return;
        float multiplier = (held() & ALT) != 0 ? altGain : 1;
        send(dx * multiplier, dy * multiplier * (invertY ? -1 : 1));
    }

    /** A movement contact on a fixed W/A/S/D cross centred at (cx, cy): no direction within dead
     *  pixels of the centre. False when the stick is already driven or the contact is not new. */
    boolean pad(int id, float px, float py, float cx, float cy, float dead, long time) {
        if (movement >= 0 || !down(id, px, py, 0, MOVEMENT, time)) return false;
        int slot = find(id);
        if (slot != movement) { up(id, px, py, time); return false; }
        anchorX = cx; anchorY = cy; padDead = Math.max(1, finite(dead, 1)); pad = true;
        move(id, px, py, time);
        return true;
    }
    boolean padActive() { return movement >= 0 && pad; }

    /** A movement contact on a stick that stays where it rests. */
    boolean fixed(int id, float px, float py, float cx, float cy, long time) {
        if (movement >= 0 || !down(id, px, py, 0, MOVEMENT, time)) return false;
        anchorX = cx; anchorY = cy;
        move(id, px, py, time);
        return true;
    }

    void up(int id, float px, float py, long time) {
        int slot = find(id);
        if (slot < 0) return;
        move(id, px, py, time);
        ids[slot] = -1; actions[slot] = roles[slot] = 0; looks[slot] = false;
        if (movement == slot) endMovement();
        send(0, 0);
    }

    /** Remove invalidated contacts without replaying a final movement sample. In wheel mode
     *  only the initiating WHEEL contact may continue dragging. */
    void restrictContacts(int blocked, boolean wheelOnly) {
        boolean changed = false;
        for (int i = 0; i < ids.length; ++i) {
            if (ids[i] < 0 || ((actions[i] & blocked) == 0 && (!wheelOnly || actions[i] == WHEEL))) continue;
            ids[i] = -1;
            actions[i] = roles[i] = 0;
            looks[i] = false;
            if (movement == i) endMovement();
            changed = true;
        }
        int next = latched & ~blocked;
        if (wheelOnly) next &= WHEEL;
        if (changed || next != latched) {
            latched = next;
            send(0, 0);
        }
    }

    /** Begin a pulsed action; the view releases it after enough game frames have sampled it. */
    boolean pulse(int action) {
        if ((held() & action) != 0) return false;
        pulsed |= action;
        send(0, 0);
        return true;
    }
    void releasePulse(int action) { pulsed &= ~action; send(0, 0); }

    void toggle(int action) { latched ^= action; send(0, 0); }
    boolean latched(int action) { return (latched & action) != 0; }

    int held() {
        int mask = latched | pulsed | (autoSprinting ? SPRINT : 0);
        for (int i = 0; i < ids.length; ++i) if (ids[i] >= 0) mask |= actions[i];
        return mask;
    }
    /** True only for active finger contacts, excluding latches and pulses. */
    boolean holding(int action) {
        for (int i = 0; i < ids.length; ++i)
            if (ids[i] >= 0 && (actions[i] & action) != 0) return true;
        return false;
    }
    boolean owns(int id) { return find(id) >= 0; }
    float anchorX() { return anchorX; }
    float anchorY() { return anchorY; }
    float moveX() { return moveX; }
    float moveY() { return moveY; }
    boolean moving() { return movement >= 0; }
    boolean hasContacts() {
        for (int id : ids) if (id >= 0) return true;
        return false;
    }
    private void send(float dx, float dy) { sink.submit(moveX, moveY, dx, dy, held()); }
    private static boolean valid(float x, float y) {
        return !Float.isNaN(x) && !Float.isNaN(y) && !Float.isInfinite(x) && !Float.isInfinite(y);
    }
    private void endMovement() {
        movement = -1; moveX = moveY = 0;
        pad = autoSprinting = false;
        latched &= ~STICK_LATCHES;
    }
    private void clear() {
        for (int i = 0; i < ids.length; ++i) { ids[i] = -1; actions[i] = roles[i] = 0; looks[i] = false; }
        endMovement();
        latched = pulsed = 0;
    }
    void cancel() { clear(); sink.reset(); }
}
