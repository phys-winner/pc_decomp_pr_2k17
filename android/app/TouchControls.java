package com.prey.staticrecomp;

import android.content.Context;
import com.prey.staticrecomp.launcher.PortPreferences;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Rect;
import android.hardware.Sensor;
import android.hardware.SensorEvent;
import android.hardware.SensorEventListener;
import android.hardware.SensorManager;
import android.os.Bundle;
import android.os.SystemClock;
import android.util.Log;
import android.view.Display;
import android.view.HapticFeedbackConstants;
import android.view.InputDevice;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.Surface;
import android.view.View;
import android.view.ViewConfiguration;
import android.view.WindowInsets;
import android.view.accessibility.AccessibilityEvent;
import android.view.accessibility.AccessibilityManager;
import android.view.accessibility.AccessibilityNodeInfo;
import android.view.accessibility.AccessibilityNodeProvider;
import java.util.ArrayList;
import java.util.Arrays;

/**
 * UT3's touch layer (GameControls) for Prey: per-contact ownership, a floating, fixed or W/A/S/D
 * movement stick, relative look from every right-hand contact with acceleration, action buttons,
 * pies for more actions and the quick slots, gyroscope aim and in-place layout editing. Prey sees
 * its PC keyboard and mouse through GameActivity.submitInput.
 */
final class TouchControls extends View implements SensorEventListener {
    interface Host {
        boolean russian();
        /** prey_graphics: the port's settings, touch_scale and the touch* options. */
        PortPreferences settings();
        /** prey_touch_layout: positions, sizes and hidden controls. */
        PortPreferences layout();
        /** Pause pressed: Escape, and the original menus want the pointer. */
        void pause();
        /** A menu screen opened by a key (inventory, map): the pointer is needed there. */
        void menu();
        void portSettings();
        void editLayout();
    }

    /** Control behaviours beyond TouchInput's held action bits. */
    private static final int MORE = -1, WEAPON = -2, SETTINGS = -3, EDITOR = -4, PREVIOUS = -5, NEXT = -6, SCREENSHOT = -7;
    private static final int PIE_ACTIONS = 0, PIE_SLOTS = 1;
    private static final int ACCENT = 0xFFFFAE42;
    private static final long SPRINT_TAP_MS = 300, HINT_MS = 5500, ACTION_PULSE_MS = 100;
    private static final long EDIT_DWELL_MS = 900;
    private static final int CAP_FIRE = 1, CAP_PSI = 2, CAP_RELOAD = 4, CAP_WEAPON = 8,
        CAP_MEDKIT = 64, CAP_HYPO = 128, CAP_FOOD = 256, CAP_REPAIR = 512;
    // Wheel buttons reuse the gameplay layout's thumb targets, with independent labels and bindings.
    private static final int[] WHEEL_TARGETS = {TouchLayout.FIRE, TouchLayout.ALT, TouchLayout.USE,
        TouchLayout.RELOAD, TouchLayout.JUMP, TouchLayout.DUCK, TouchLayout.FLASHLIGHT};
    // PC focusmode selects on mouse1/3 press. Only the controller selects on opener release.
    // The retail focus handler at 0x1813832CA dispatches the four use_* actions to the
    // inventory checks for medkits, psi hypos, food and suit patch kits.
    private static final String[] WHEEL_BINDINGS = {"mouse_select_item", "mouse_cancel_focusmode_type1",
        "use_healing_item", "use_psi_item", "use_food_item", "use_armor_item", "toggle_flashlight"};
    private static final int[] WHEEL_DEFAULTS = {-1, KeyEvent.KEYCODE_ESCAPE, KeyEvent.KEYCODE_E,
        KeyEvent.KEYCODE_Q, KeyEvent.KEYCODE_C, KeyEvent.KEYCODE_Z, KeyEvent.KEYCODE_V};
    private static final int[] WHEEL_KEYS = WHEEL_DEFAULTS.clone();
    private static final String[] WEAPON_BINDINGS = {"", "equip_last_weapon", "nextweapon", "prevweapon"};
    private static final int[] WEAPON_DEFAULTS = {0, KeyEvent.KEYCODE_TAB, -5, -6};
    private static final int[] WEAPON_KEYS = WEAPON_DEFAULTS.clone();
    private static final int[] WHEEL_CAPS = {0, 0, CAP_MEDKIT, CAP_HYPO, CAP_FOOD, CAP_REPAIR, 0};
    private static final String[] WHEEL_EN = {"Confirm", "Exit", "Medkit", "Psi hypo", "Food", "Suit repair", "Flashlight"};
    private static final String[] WHEEL_RU = {"Выбрать", "Выход", "Аптечка", "Пси-гипо", "Еда", "Ремонт", "Фонарик"};
    private static final int HINT_LOOK = 1, HINT_MORE = 2, HINT_SPRINT = 4, HINT_WEAPON = 8;
    static final int GYRO_OFF = 0, GYRO_FIRING = 1, GYRO_ALWAYS = 2;
    static final int STICK_FLOATING = 0, STICK_FIXED = 1, STICK_WASD = 2;

    /** Prey's PC default keys as Android key codes (win64_window.c turns them into Win32 keys). Fire is the
     *  left and Psi the right mouse button; the stick gives W/A/S/D. */
    private static final int[] MOVE_KEYS = {KeyEvent.KEYCODE_W, KeyEvent.KEYCODE_A, KeyEvent.KEYCODE_S, KeyEvent.KEYCODE_D};
    private static final int[] HOLD_BINDING_INDICES = {2, 15}; // use, specialUse
    private static final int[] ACTION_BITS = new int[16 + TouchInput.SLOTS], ACTION_KEYS = new int[ACTION_BITS.length],
        DEFAULT_KEYS = new int[ACTION_BITS.length];
    /** Prey's action names (actionmaps.xml) of the first touch actions, in ACTION_BITS order; the
     *  player's rebinds win over the PC defaults (an imported profile moved "sneak" to Left Ctrl). */
    private static int scopeBinding = KeyEvent.KEYCODE_Z;
    private static final String[] ACTION_NAMES = {"jump", "sneak", "use", "reload", "sprint", null, null, null, null,
        "toggle_flashlight", null, null, "togglemap", null, null, "specialUse"};
    /** Re-reads the player's bindings (cheap; done each time play starts). */
    static void refreshBindings() {
        scopeBinding = GameActivity.nativeWeaponBinding("toggle_scope", KeyEvent.KEYCODE_Z);
        for (int i = 0; i < WHEEL_KEYS.length; ++i) {
            // Escape is the common cancel binding for both retail focus-mode control types.
            if (i == 1 || WHEEL_TARGETS[i] == TouchLayout.FLASHLIGHT) continue;
            WHEEL_KEYS[i] = GameActivity.nativeWeaponBinding(WHEEL_BINDINGS[i], WHEEL_DEFAULTS[i]);
        }
        for (int i = 1; i < WEAPON_KEYS.length; ++i)
            WEAPON_KEYS[i] = GameActivity.nativeWeaponBinding(WEAPON_BINDINGS[i], WEAPON_DEFAULTS[i]);
        for (int i = 0; i < ACTION_NAMES.length; ++i) {
            if (ACTION_NAMES[i] == null) continue;
            try { ACTION_KEYS[i] = (i == 2 || i == 15) ?
                GameActivity.nativeWeaponBinding(ACTION_NAMES[i], DEFAULT_KEYS[i]) :
                GameActivity.nativeActionKey(ACTION_NAMES[i], DEFAULT_KEYS[i]); }
            catch (UnsatisfiedLinkError | RuntimeException error) { ACTION_KEYS[i] = DEFAULT_KEYS[i]; }
        }
    }
    static {
        int[][] keys = {
            {TouchInput.JUMP, KeyEvent.KEYCODE_SPACE}, {TouchInput.DUCK, KeyEvent.KEYCODE_C},
            {TouchInput.USE, KeyEvent.KEYCODE_F}, {TouchInput.RELOAD, KeyEvent.KEYCODE_R},
            {TouchInput.SPRINT, KeyEvent.KEYCODE_SHIFT_LEFT}, {TouchInput.PAUSE, KeyEvent.KEYCODE_ESCAPE},
            {TouchInput.TAB, KeyEvent.KEYCODE_TAB}, {TouchInput.LEAN_LEFT, KeyEvent.KEYCODE_Q},
            {TouchInput.LEAN_RIGHT, KeyEvent.KEYCODE_E}, {TouchInput.FLASHLIGHT, KeyEvent.KEYCODE_V},
            {TouchInput.SCOPE, KeyEvent.KEYCODE_Z}, {TouchInput.INVENTORY, KeyEvent.KEYCODE_I},
            {TouchInput.MAP, KeyEvent.KEYCODE_M}, {TouchInput.QUICKSAVE, KeyEvent.KEYCODE_F5},
            {TouchInput.QUICKLOAD, KeyEvent.KEYCODE_F9}, {TouchInput.SPECIAL, KeyEvent.KEYCODE_G}};
        for (int i = 0; i < keys.length; ++i) { ACTION_BITS[i] = keys[i][0]; ACTION_KEYS[i] = keys[i][1]; DEFAULT_KEYS[i] = keys[i][1]; }
        for (int i = 0; i < TouchInput.SLOTS; ++i) {
            ACTION_BITS[keys.length + i] = TouchInput.SLOT1 << i;
            ACTION_KEYS[keys.length + i] = i == 9 ? KeyEvent.KEYCODE_0 : KeyEvent.KEYCODE_1 + i;
        }
    }

    private final Host host;
    private final QteTouch qte = new QteTouch(this);
    private final boolean output;
    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Rect safe = new Rect();
    private final float[] controlX = new float[TouchLayout.COUNT], controlY = new float[TouchLayout.COUNT],
        controlR = new float[TouchLayout.COUNT], customX = new float[TouchLayout.COUNT], customY = new float[TouchLayout.COUNT],
        customSize = new float[TouchLayout.COUNT];
    private final boolean[] hidden = new boolean[TouchLayout.COUNT], shown = new boolean[TouchLayout.COUNT];
    private final ArrayList<float[]> occupied = new ArrayList<>();
    private final TouchInput input;
    private final SensorManager sensors;
    private final Sensor gyro;
    private float dp, scale = 1, layoutScale = 1, opacity = .65f, sensitivity = 1, altSensitivity = 1, gyroSensitivity = 1;
    private int scaleOverride = -1;
    private boolean playing, editing, leftHanded, invertY, acceleration = true, focused = true, gyroListening, gyroActive;
    private int stickMode, gyroMode, sensorRotation = -1;
    private long sensorTime;
    private boolean layoutDirty = true;
    /** On-screen W/A/S/D cross: its centre and cell size while shown, the finger driving it. */
    private float dpadX, dpadY, dpadCell;
    private boolean dpadShown;
    private int dpadId = -1;
    private int accessibilityFocus = -1, hovered = -1;
    // Output to the game: keys held, mouse buttons and the look counts not sent yet.
    private long keysDown;
    private int buttons;
    private float lookRestX, lookRestY;
    // Layout editor: the selected control and its active drag.
    private Runnable editorRefresh;
    private int editId = -1, editControl = -1, pinchId = -1;
    private float editDX, editDY, pinchSpan, pinchSize;
    // Sprint: held while held, a tap keeps it until the stick lets go.
    private int sprintId = -1, swallowed = -1, pauseId = -1;
    private long sprintTime, pauseTime;
    private float pauseX, pauseY;
    private int centreId = -1, centrePrompt;
    private long centreTime;
    private float centreX, centreY;
    private boolean zeroG, lightAfterWheel;
    private int capabilityMask = -1;
    private boolean reportedSprint, showAll, nativeWheel, wheelMode;
    private boolean hacking, repairContext, specialReported;
    private boolean repairPrompt, repairHeld;
    private static final long REPAIR_HIDE_MS = 400;
    private long repairHideAt = -1;
    private boolean hackController;
    private String hackPrompt = "";
    private final int[] hackKeys = new int[4], hackPads = new int[4];
    private static final int[] HACK_TARGETS = {TouchLayout.RELOAD, TouchLayout.JUMP, TouchLayout.DUCK, TouchLayout.USE};
    private static final int[] HACK_DEFAULTS = {KeyEvent.KEYCODE_Z, KeyEvent.KEYCODE_X, KeyEvent.KEYCODE_C, KeyEvent.KEYCODE_F};
    private static final int[] HACK_ACTIONS = {TouchInput.RELOAD, TouchInput.JUMP, TouchInput.DUCK, TouchInput.USE};
    private static final int[] HACK_PADS = {KeyEvent.KEYCODE_BUTTON_X, KeyEvent.KEYCODE_BUTTON_Y, KeyEvent.KEYCODE_BUTTON_A, KeyEvent.KEYCODE_BUTTON_B};
    boolean setHackState(String state) {
        boolean active = state.startsWith("1|");
        String prompt = active ? state.substring(2) : "";
        if (active != hacking) {
            releaseInput();
            hacking = active;
            hackController = false;
            if (active) for (int i = 0; i < 4; ++i) {
                String action = "hack_final" + (i + 1);
                hackKeys[i] = GameActivity.nativeWeaponBinding(action, HACK_DEFAULTS[i]);
                hackPads[i] = GameActivity.nativeHackPadKey(action, HACK_PADS[i]);
            }
            layoutDirty = true;
            invalidate();
        }
        reportSpecialVisibility();
        if (!prompt.equals(hackPrompt)) {
            hackPrompt = prompt;
            if (!prompt.isEmpty()) hackController = prompt.startsWith("xi_");
            invalidate();
        }
        return active;
    }
    private boolean choosing;
    private int choiceSerial;
    private int selectedChoice, choicePointer = -1, choiceTarget;
    private float choiceX, choiceY;
    private String choiceKind = "", choiceToken = "";
    private String[] choiceLabels = new String[0];
    boolean setChoiceState(String state) { return setChoiceState(state, true); }
    boolean setChoiceState(String state, boolean play) {
        String[] parts = state.split("\\|", -1);
        int n = 0;
        try { n = Integer.parseInt(parts[2]); } catch (RuntimeException ignored) { }
        boolean valid = state.startsWith("1|") && n > 0 && n <= 8 && parts.length >= n + 3;
        int serial = 0;
        if (parts.length > n + 4 && parts[parts.length-1].startsWith("id=")) {
            try { serial = Integer.parseInt(parts[parts.length-1].substring(3)); } catch (RuntimeException ignored) { }
        }
        String[] labels = new String[valid ? n : 0];
        if (valid) for (int i = 0; i < n; ++i) {
            labels[i] = decodeChoice(parts[i + 3]);
            if (labels[i].trim().isEmpty() || labels[i].trim().startsWith("@")) valid = false;
        }
        // A visible retail layout already owns its tappable buttons, even in play mode.
        boolean active = valid && (parts[1].equals("endgame") ||
                (parts[1].equals("dialog") && parts.length > n + 3 && parts[n + 3].equals("1")));
        if (active != choosing || (active && !state.equals(choiceToken))) {
            releaseInput(); choosing = active; selectedChoice = 0; choicePointer = -1;
            updateGyro(); invalidate();
        }
        choiceToken = state; choiceSerial = serial;
        if (active) {
            choiceKind = parts[1]; choiceLabels = labels;
            invalidate();
        }
        return active;
    }
    private static String decodeChoice(String label) {
        StringBuilder out = new StringBuilder();
        for (int j = 0; j < label.length();) {
            if (label.startsWith("%u", j) && j + 6 <= label.length()) {
                try { out.append((char)Integer.parseInt(label.substring(j + 2, j + 6),16)); j += 6; continue; }
                catch (RuntimeException ignored) { }
            }
            if (label.charAt(j) == '%' && j + 3 <= label.length()) {
                java.io.ByteArrayOutputStream bytes = new java.io.ByteArrayOutputStream();
                int start = j;
                while (j + 3 <= label.length() && label.charAt(j) == '%' && label.charAt(j + 1) != 'u') {
                    try { bytes.write(Integer.parseInt(label.substring(j + 1,j + 3),16)); j += 3; }
                    catch (RuntimeException ignored) { break; }
                }
                if (j > start) {
                    try { out.append(java.nio.charset.StandardCharsets.UTF_8.newDecoder().decode(java.nio.ByteBuffer.wrap(bytes.toByteArray()))); }
                    catch (java.nio.charset.CharacterCodingException ignored) {
                        // AS2 escape emits Latin-1 %XX as well as Unicode %uXXXX.
                        out.append(new String(bytes.toByteArray(), java.nio.charset.StandardCharsets.ISO_8859_1));
                    }
                    continue;
                }
            }
            out.append(label.charAt(j++));
        }
        return out.toString();
    }
    private float[] choiceRect(int n) {
        if (n == choiceLabels.length + 1) return new float[]{.37f,.84f,.63f,.95f};
        // Native panels measured from the 2424x1080 ending capture, relative to this
        // inset-aware view (150px left inset, 2280px width), not the full display.
        if (choiceKind.equals("endgame")) return new float[]{n == 1 ? .235f : .475f,.67f,n == 1 ? .455f : .695f,.765f};
        float step = .66f / Math.max(6, choiceLabels.length);
        return new float[]{.24f,.15f + (n-1)*step,.76f,.15f + n*step - .008f};
    }
    private int choiceHit(float x, float y) {
        float nx = x / getWidth(), ny = y / getHeight();
        for (int n = 1; n <= choiceLabels.length + 1; ++n) {
            if (n > choiceLabels.length && selectedChoice == 0) continue;
            float[] r = choiceRect(n);
            if (nx >= r[0] && nx <= r[2] && ny >= r[1] && ny <= r[3]) return n;
        }
        return 0;
    }
    private void choiceTap(int target) {
        if (target <= 0 || target > choiceLabels.length + 1) return;
        boolean confirm = target == choiceLabels.length + 1 || selectedChoice == target;
        if (target <= choiceLabels.length) selectedChoice = target;
        if (selectedChoice > 0) GameActivity.nativeChoiceAction(choiceSerial * 32 + selectedChoice, confirm);
        invalidate();
    }
    private void drawChoices(Canvas canvas) {
        for (int n = 1; n <= choiceLabels.length + 1; ++n) {
            if (n > choiceLabels.length && selectedChoice == 0) continue;
            float[] r = choiceRect(n);
            float left=r[0], top=r[1], right=r[2], bottom=r[3];
            boolean nativePanel = choiceKind.equals("endgame") && n <= choiceLabels.length;
            if (nativePanel && n != selectedChoice) continue;
            paint.setStyle(Paint.Style.FILL); paint.setColor(0x90101820);
            if (!nativePanel)
                canvas.drawRect(left * getWidth(), top * getHeight(), right * getWidth(), bottom * getHeight(), paint);
            paint.setStyle(Paint.Style.STROKE); paint.setStrokeWidth(3 * dp);
            paint.setColor(n == selectedChoice ? ACCENT : 0xFFDDDDDD);
            canvas.drawRect(left * getWidth(), top * getHeight(), right * getWidth(), bottom * getHeight(), paint);
            paint.setStyle(Paint.Style.FILL);
            if (!nativePanel) drawText(canvas, n > choiceLabels.length ? (GameActivity.nativeGameRussian() ? "Выбрать" : "Confirm") : choiceLabels[n - 1],
                (left + right) * .5f * getWidth(), (top + bottom) * .5f * getHeight(), 18 * dp,
                (right - left) * getWidth() - 12 * dp, 0xFFFFFFFF);
        }
    }
    private int hackIndex(int control) {
        if (hacking && !editing) for (int i = 0; i < 4; ++i) if (control == HACK_TARGETS[i]) return i;
        return -1;
    }
    private static String keyLabel(int key) {
        if (key < 0) return "Mouse";
        if (key >= KeyEvent.KEYCODE_A && key <= KeyEvent.KEYCODE_Z) return Character.toString((char)('A' + key - KeyEvent.KEYCODE_A));
        if (key >= KeyEvent.KEYCODE_0 && key <= KeyEvent.KEYCODE_9) return Character.toString((char)('0' + key - KeyEvent.KEYCODE_0));
        if (key == KeyEvent.KEYCODE_SPACE) return "Space";
        switch (key) {
        case KeyEvent.KEYCODE_ALT_LEFT: return "Left Alt";
        case KeyEvent.KEYCODE_ALT_RIGHT: return "Right Alt";
        case KeyEvent.KEYCODE_SHIFT_LEFT: return "Left Shift";
        case KeyEvent.KEYCODE_SHIFT_RIGHT: return "Right Shift";
        case KeyEvent.KEYCODE_CTRL_LEFT: return "Left Ctrl";
        case KeyEvent.KEYCODE_CTRL_RIGHT: return "Right Ctrl";
        case KeyEvent.KEYCODE_DEL: return "Backspace";
        case KeyEvent.KEYCODE_FORWARD_DEL: return "Delete";
        case KeyEvent.KEYCODE_MOVE_HOME: return "Home";
        case KeyEvent.KEYCODE_MOVE_END: return "End";
        case KeyEvent.KEYCODE_COMMA: return ",";
        case KeyEvent.KEYCODE_PERIOD: return ".";
        case KeyEvent.KEYCODE_SLASH: return "/";
        case KeyEvent.KEYCODE_GRAVE: return "`";
        case KeyEvent.KEYCODE_MINUS: return "-";
        case KeyEvent.KEYCODE_EQUALS: return "=";
        case KeyEvent.KEYCODE_LEFT_BRACKET: return "[";
        case KeyEvent.KEYCODE_RIGHT_BRACKET: return "]";
        case KeyEvent.KEYCODE_BACKSLASH: return "\\";
        case KeyEvent.KEYCODE_SEMICOLON: return ";";
        case KeyEvent.KEYCODE_APOSTROPHE: return "'";
        }
        String name = KeyEvent.keyCodeToString(key).replace("KEYCODE_", "");
        name = name.replace("DPAD_", "");
        return name.replace('_', ' ');
    }
    private boolean hackPadPrompt() { return hackController; }
    private String hackLabel(int index) {
        if (!hackPadPrompt()) return keyLabel(hackKeys[index]);
        switch (hackPads[index]) {
        case KeyEvent.KEYCODE_BUTTON_X: return "X";
        case KeyEvent.KEYCODE_BUTTON_Y: return "Y";
        case KeyEvent.KEYCODE_BUTTON_A: return "A";
        case KeyEvent.KEYCODE_BUTTON_B: return "B";
        default: return keyLabel(hackPads[index]);
        }
    }
    private boolean hackHighlighted(int index) {
        String token = hackPrompt;
        if (hackKeys[index] < 0 && !hackPadPrompt()) {
            if (token.equalsIgnoreCase("Mouse")) return true;
            int button = hackKeys[index] == -4 ? 3 : -hackKeys[index];
            if (token.equalsIgnoreCase("mouse" + button) || token.equalsIgnoreCase("mouse " + button)) return true;
        }
        if (token.startsWith("xi_")) token = token.substring(3);
        return !token.isEmpty() && hackLabel(index).equalsIgnoreCase(token);
    }
    private void hackPress(int index) {
        if (hackKeys[index] < -4) {
            GameActivity.nativePulseBinding(hackKeys[index], buttons, 0);
            return; // A wheel notch has no held state.
        }
        pulseAction(HACK_ACTIONS[index], null);
        haptic(HapticFeedbackConstants.VIRTUAL_KEY);
    }
    private int actionKey(int index) {
        if (hacking) for (int i = 0; i < 4; ++i)
            if (ACTION_BITS[index] == HACK_ACTIONS[i]) return hackKeys[i];
        return ACTION_KEYS[index];
    }
    private final WeaponGesture weapon = new WeaponGesture();
    private int weaponTap, sentWheelX, sentWheelY, pendingWheelAction = -1, itemTapId = -1;
    private float itemTapX, itemTapY;
    private static native long presentedFrames();
    private static native void tapWheelAt(int packedPoint);
    private static native boolean aimSpiral(int degrees, boolean confirm);
    private long motionFrame;
    private boolean holdWheel, swipeWeapon, weaponButtons, wheelClosing;
    private long wheelActionTime, cancelOnOpenUntil;
    private final Runnable weaponHold = () -> openHeldWheel(SystemClock.uptimeMillis());
    private final Runnable giveUpWheel = () -> {
        if (!wheelHeld()) return;
        if (GameActivity.nativeWheelOpen()) {
            if (pendingWheelAction >= 0) wheelClick(pendingWheelAction);
        }
        else { Log.i("PreyPort", "PREY_TOUCH_WHEEL_ACTION open_timeout"); dropWheel(); updateWheel(); }
    };
    // Pie: more actions or the quick slots; drag and release, or tap to keep it open.
    private boolean pieOpen, pieDragged, pieSticky;
    private int pieId = -1, pieKind, pieSelected = -1, pieSource = -1;
    private int[] pieItems = new int[0];
    private float pieX, pieY, pieR, pieStartX, pieStartY;
    private String pieHint;
    // One-time hints.
    private int hintsSeen;
    private String hintText;
    private long hintUntil;
    private final Runnable pauseHold = new Runnable() {
        @Override public void run() {
            if (pauseId >= 0 && playing && !editing) {
                Log.i("PreyPort", "PREY_TOUCH_PAUSE editor");
                pauseId = -1;
                release();
                haptic(HapticFeedbackConstants.LONG_PRESS);
                host.editLayout();
            }
        }
    };
    private final Runnable hintCheck = new Runnable() {
        @Override public void run() { offerHint(); }
    };

    /** output: false for the layout editor's preview, which never talks to the game. */
    TouchControls(Context context, Host host, boolean output) {
        super(context);
        this.host = host;
        this.output = output;
        setHapticFeedbackEnabled(true);
        setImportantForAccessibility(View.IMPORTANT_FOR_ACCESSIBILITY_YES);
        input = new TouchInput(new TouchInput.Sink() {
            @Override public void submit(float moveX, float moveY, float lookX, float lookY, int held) {
                publish(moveX, moveY, lookX, lookY, held);
                updateGyro();
            }
            @Override public void reset() {
                lookRestX = lookRestY = 0;
                publish(0, 0, 0, 0, 0);
            }
        });
        sensors = (SensorManager)context.getSystemService(Context.SENSOR_SERVICE);
        gyro = sensors == null ? null : sensors.getDefaultSensor(Sensor.TYPE_GYROSCOPE);
        migrateLayout(host.layout());
        reloadSettings();
    }

    private String text(String english, String russian) { return host.russian() ? russian : english; }
    private static float clamp(float value, float minimum, float maximum) {
        return Math.max(minimum, Math.min(maximum, value));
    }

    /** Keep pulsed keys down across game frames; menu transitions must wait for the key edge. */
    private void pulseAction(int action, Runnable after) {
        if (!input.pulse(action)) return;
        postDelayed(() -> {
            input.releasePulse(action);
            if (after != null) after.run();
        }, ACTION_PULSE_MS);
    }

    // ---------------------------------------------------------------- output
    /** The stick as W/A/S/D, held actions as keys and mouse buttons, look as relative mouse counts. */
    private void publish(float moveX, float moveY, float lookX, float lookY, int held) {
        if (!output) return;
        // The overlay follows cursor changes with a short debounce. Never let a
        // stale contact or accessibility pulse send Use into a pointer menu.
        if (GameActivity.nativeTouchModal()) held = 0;
        else if (!hacking && GameActivity.nativeUiMode() != 1) held &= ~TouchInput.USE;
        boolean sprint = input.autoSprinting();
        if (sprint != reportedSprint) {
            reportedSprint = sprint;
            Log.i("PreyPort", "PREY_TOUCH_SPRINT auto=" + sprint + " forward=" + moveY);
        }
        long next = 0;
        float magnitude = (float)Math.hypot(moveX, moveY);
        if (magnitude >= .2f) {
            if (Math.abs(moveX) >= Math.abs(moveY) * .45f) next |= moveX < 0 ? 2 : 8;
            if (Math.abs(moveY) >= Math.abs(moveX) * .45f) next |= moveY > 0 ? 1 : 4;
        }
        for (int i = 0; i < ACTION_BITS.length; ++i)
            if ((held & ACTION_BITS[i]) != 0 && !qte.ownsKey(actionKey(i))) next |= 1L << (4 + i);
        long changed = next ^ keysDown;
        keysDown = next;
        for (int i = 0; i < 4 + ACTION_KEYS.length; ++i) if ((changed & (1L << i)) != 0) {
            int key = i < 4 ? MOVE_KEYS[i] : actionKey(i - 4);
            if (key > 0) GameActivity.submitInput(key, (next & (1L << i)) != 0, 0, 0, 0);
        }
        if (Float.isFinite(lookX) && Float.isFinite(lookY)) { lookRestX += lookX; lookRestY += lookY; }
        int dx = (int)lookRestX, dy = (int)lookRestY;
        lookRestX -= dx;
        lookRestY -= dy;
        int mouse = ((held & TouchInput.FIRE) != 0 ? 1 : 0) | ((held & TouchInput.ALT) != 0 ? 2 : 0) |
            ((held & TouchInput.WHEEL) != 0 ? 4 : 0);
        if (hacking) for (int i = 0; i < 4; ++i)
            if ((held & HACK_ACTIONS[i]) != 0 && hackKeys[i] < 0 && hackKeys[i] >= -4) mouse |= -hackKeys[i];
        if (!hacking) for (int i : HOLD_BINDING_INDICES) {
            int key = ACTION_KEYS[i];
            if ((held & ACTION_BITS[i]) != 0 && key >= -4 && key < 0) {
                mouse |= -key;
                if (key == -4) mouse |= 8; // literal mouse3, not the weapon-wheel opener
            }
        }
        mouse &= ~qte.mouseMask();
        if (dx != 0 || dy != 0 || mouse != buttons) GameActivity.submitInput(0, false, dx, dy, mouse);
        buttons = mouse;
    }

    // -------------------------------------------------------------- settings
    void reloadSettings() {
        releaseInput();
        dp = getResources().getDisplayMetrics().density;
        PortPreferences p = host.settings(), l = host.layout();
        sensitivity = clamp(floatPref(p, "touchSensitivity", 1), .2f, 4);
        altSensitivity = clamp(floatPref(p, "touchAltSensitivity", 1), .1f, 3);
        int percent = scaleOverride > 0 ? scaleOverride : intPref(p, "touch_scale", 100);
        scale = clamp(percent / 100f, .5f, 1.5f);
        opacity = clamp(floatPref(p, "touchOpacity", .65f), .2f, 1);
        showAll = p.getBoolean("showAllGameButtons", false);
        weaponTap = Math.max(0, Math.min(2, intPref(p, "weaponTap", WeaponGesture.LAST)));
        holdWheel = p.getBoolean("weaponWheel", true);
        swipeWeapon = p.getBoolean("weaponSwipe", true);
        weaponButtons = p.getBoolean("weaponButtons", false);
        leftHanded = p.getBoolean("touchLeftHanded", false);
        invertY = p.getBoolean("touchInvertY", false);
        acceleration = p.getBoolean("touchAcceleration", true);
        stickMode = Math.max(STICK_FLOATING, Math.min(STICK_WASD, intPref(p, "touchStick", STICK_FLOATING)));
        input.stickSprint(p.getBoolean("stickSprint", true) && stickMode != STICK_WASD);
        gyroMode = Math.max(GYRO_OFF, Math.min(GYRO_ALWAYS, intPref(p, "touchGyroMode", GYRO_OFF)));
        gyroSensitivity = clamp(floatPref(p, "touchGyroSensitivity", 1), .1f, 5);
        hintsSeen = intPref(p, "touchHints", 0);
        for (int i = 0; i < TouchLayout.COUNT; ++i) {
            String name = TouchLayout.NAMES[i];
            float x = floatPref(l, "touchX" + name, Float.NaN), y = floatPref(l, "touchY" + name, Float.NaN);
            if (x >= 0 && x <= 1 && y >= 0 && y <= 1) { customX[i] = x; customY[i] = y; }
            else customX[i] = customY[i] = Float.NaN;
            customSize[i] = floatPref(l, "touchSize" + name, Float.NaN);
            // Up to 0.2-dev the camera was shown by default and saved no flag for it: a player who had moved it keeps it.
            boolean kept = i == TouchLayout.SCREENSHOT && !Float.isNaN(customX[i]);
            hidden[i] = l.getBoolean("touchHidden" + name, TouchLayout.HIDDEN[i] && !kept);
        }
        if (output) Log.i("PreyPort", "PREY_TOUCH_ANCHORS pause=" + anchorSource(TouchLayout.PAUSE)
            + " tab=" + anchorSource(TouchLayout.TAB));
        input.density(dp);
        input.acceleration(acceleration);
        setContentDescription(text("Touch controls. Drag on the right to look; drag Fire to aim while shooting.",
            "Сенсорное управление. Ведите пальцем справа для обзора; ведите по кнопке огня, чтобы целиться при стрельбе."));
        layoutDirty = true;
        configureInput();
        updateGyro();
        invalidate();
    }
    private String anchorSource(int control) { return Float.isNaN(customX[control]) ? "top_left" : "custom"; }

    /** The editor previews a touch scale the settings dialog has not saved yet. */
    void previewScale(int percent) { scaleOverride = percent; reloadSettings(); }

    private static float floatPref(PortPreferences p, String key, float fallback) {
        try { return p.getFloat(key, fallback); } catch (ClassCastException wrongType) { return fallback; }
    }
    private static int intPref(PortPreferences p, String key, int fallback) {
        try { return p.getInt(key, fallback); } catch (ClassCastException wrongType) { return fallback; }
    }

    /** PreyTouch's layout (role_<n>_x/_y/_size/_visible, sizes in percent of its small buttons) once
     *  into UT3's keys; positions the player never moved keep the new defaults. */
    static void migrateLayout(PortPreferences l) {
        if (l.getBoolean("touchLayoutV2", false)) return;
        PortPreferences.Editor e = l.edit().putBoolean("touchLayoutV2", true);
        int[] roles = {-3, -4, 4, 5, 6, 7, 8, 9, 10, -1};
        int[] controls = {TouchLayout.FIRE, TouchLayout.ALT, TouchLayout.JUMP, TouchLayout.DUCK, TouchLayout.USE,
            TouchLayout.RELOAD, TouchLayout.TAB, TouchLayout.SPRINT, TouchLayout.PAUSE, TouchLayout.STICK};
        float[][] defaults = {{.88f, .53f}, {.97f, .43f}, {.95f, .70f}, {.95f, .88f}, {.85f, .71f}, {.85f, .88f},
            {.96f, .17f}, {.11f, .49f}, {.88f, .17f}, {.16f, .77f}};
        for (int i = 0; i < roles.length; ++i) {
            String k = "role_" + roles[i], name = TouchLayout.NAMES[controls[i]];
            if (l.contains(k + "_x") && l.contains(k + "_y")) {
                float x = floatPref(l, k + "_x", defaults[i][0]), y = floatPref(l, k + "_y", defaults[i][1]);
                if (Math.abs(x - defaults[i][0]) > .005f || Math.abs(y - defaults[i][1]) > .005f)
                    e.putFloat("touchX" + name, clamp(x, 0, 1)).putFloat("touchY" + name, clamp(y, 0, 1));
                int size = intPref(l, k + "_size", 100);
                if (size != 100) e.putFloat("touchSize" + name, clamp(TouchLayout.SIZE[controls[i]] * size / 100f, TouchLayout.MIN_DP, 200));
                if (!l.getBoolean(k + "_visible", true)) e.putBoolean("touchHidden" + name, true);
            }
            e.remove(k + "_x").remove(k + "_y").remove(k + "_size").remove(k + "_visible");
        }
        e.apply();
    }

    // ----------------------------------------------------------------- state
    void setPlaying(boolean value) {
        release();
        playing = value;
        updateWheel();
        reportSpecialVisibility();
        if (value && output) refreshBindings();
        layoutDirty = true;
        removeCallbacks(hintCheck);
        if (playing && !editing) postDelayed(hintCheck, 1500);
        updateGyro();
        invalidate();
    }
    boolean playing() { return playing; }
    /** The game's wheel is open from the weapon button: the game shows its pointer, the contact stays. */
    boolean wheelHeld() { return (input.held() & TouchInput.WHEEL) != 0; }
    private boolean available(int bit) { return bit == 0 || capabilityMask == -1 || (capabilityMask & bit) != 0; }
    private boolean actionAvailable(int action) {
        if (hacking) for (int bit : HACK_ACTIONS) if (action == bit) return true;
        if (showAll) return true;
        switch (action) {
        case TouchInput.FIRE: return capabilityMask >= 0 && (capabilityMask & CAP_FIRE) != 0;
        case TouchInput.WHEEL: case PREVIOUS: case NEXT:
            return capabilityMask >= 0 && (capabilityMask & CAP_WEAPON) != 0;
        case TouchInput.ALT: return available(CAP_PSI);
        // Reload is on by default whenever a weapon is in hand (the HUD rarely reports CAP_RELOAD itself).
        case TouchInput.RELOAD: return available(CAP_RELOAD | CAP_FIRE | CAP_WEAPON);
        default: return true;
        }
    }

    void setGameState(int mask, boolean nativeOpen, int context) {
        boolean qteWasActive = qte.active();
        if (output) qte.update(focused && playing && !editing && !choosing && !hacking &&
            !GameActivity.nativeTouchModal() && GameActivity.nativeUiMode() == 1,
            host.russian(), host.settings().getBoolean("phoneVibration", true));
        if (!qteWasActive && qte.active()) input.cancel();
        if (hacking || choosing) nativeOpen = false;
        if (zeroG != ((context & 8) != 0)) { zeroG = (context & 8) != 0; refreshTargets(); }
        repairPrompt = (context & 32) != 0;
        updateRepairContext();
        if (wheelClosing && wheelActionTime == 0 && !GameActivity.nativeWheelConfirmPending()) {
            dropWheel();
            wheelClosing = false;
        }
        if (wheelClosing && wheelActionTime != 0 && SystemClock.uptimeMillis() - wheelActionTime > 250) wheelClosing = false;
        if (nativeWheel && !nativeOpen) {
            if (lightAfterWheel && playing) GameActivity.nativePulseBinding(KeyEvent.KEYCODE_V, buttons, 0);
            lightAfterWheel = false;
            dropWheel();
            wheelClosing = false;
        }
        nativeWheel = nativeOpen;
        if (nativeOpen && cancelOnOpenUntil != 0) {
            boolean cancel = SystemClock.uptimeMillis() <= cancelOnOpenUntil;
            cancelOnOpenUntil = 0;
            if (cancel) wheelClick(1);
        }
        if (capabilityMask != mask) {
            capabilityMask = mask;
            Log.i("PreyPort", "PREY_TOUCH_CAPS mask=" + mask + " showAll=" + showAll);
            int blocked = 0;
            for (int control : TouchLayout.ORDER) {
                int a = action(control);
                if (a > 0 && !actionAvailable(a)) blocked |= a;
            }
            if ((blocked & TouchInput.WHEEL) != 0 && wheelHeld()) {
                if (nativeOpen) wheelClick(1);
                else cancelOnOpenUntil = SystemClock.uptimeMillis() + 2000;
                dropWheel();
            }
            input.restrictContacts(blocked, false);
            closePie();
            refreshTargets();
        }
        updateWheel();
        if (!specialVisible()) input.restrictContacts(TouchInput.SPECIAL, false);
        reportSpecialVisibility();
        if (weapon.pointer >= 0 && !wheelHeld() && (nativeOpen || !actionAvailable(TouchInput.WHEEL))) clearWeapon();
        if (nativeOpen && wheelHeld()) {
            sendWheelMotion();
            if (pendingWheelAction >= 0) wheelClick(pendingWheelAction);
        }
    }
    private void refreshTargets() {
        layoutDirty = true;
        hovered = accessibilityFocus = -1;
        invalidate();
        sendAccessibilityEvent(AccessibilityEvent.TYPE_WINDOW_CONTENT_CHANGED);
    }
    private void updateWheel() {
        boolean open = playing && (nativeWheel || wheelHeld());
        if (open == wheelMode) return;
        wheelMode = open;
        if (open) {
            centreId = -1;
            input.restrictContacts(0, true);
            cancelPause();
            sprintId = dpadId = swallowed = -1;
            closePie();
        }
        Log.i("PreyPort", "PREY_TOUCH_WHEEL open=" + open + " touch=" + wheelHeld() + " native=" + nativeWheel);
        updateGyro();
        refreshTargets();
        reportSpecialVisibility();
    }
    private static int wheelIndex(int control) {
        for (int i = 0; i < WHEEL_TARGETS.length; ++i) if (WHEEL_TARGETS[i] == control) return i;
        return -1;
    }
    private String wheelLabel(int index) { return text(WHEEL_EN[index], WHEEL_RU[index]); }
    private void wheelClick(int index) {
        if (index < 0 || wheelClosing) return;
        if (!GameActivity.nativeWheelOpen()) {
            // Never feed LMB/E/Q/C/Z to gameplay before focusmode is installed.
            if (index <= 1 && wheelHeld() && !nativeWheel) {
                pendingWheelAction = index;
                removeCallbacks(giveUpWheel);
                postDelayed(giveUpWheel, 2000);
            }
            return;
        }
        nativeWheel = true;
        if (WHEEL_TARGETS[index] == TouchLayout.FLASHLIGHT) {
            wheelClick(1);
            lightAfterWheel = wheelClosing;
            return;
        }
        if (index == 0 && weapon.wheel && aimSpiral(weaponAngle(), true)) {
            pendingWheelAction = -1;
            wheelClosing = true;
            wheelActionTime = SystemClock.uptimeMillis();
            return;
        }
        sendWheelMotion();
        // The movie samples DirectInput once per frame. A fast swipe can finish
        // before its final delta has changed the highlight in the retail HUD.
        if (index == 0 && weapon.wheel && presentedFrames() - motionFrame < 2) {
            pendingWheelAction = index;
            return;
        }
        if (index <= 1) {
            dropWheel();
            boolean armed = index == 0 ? GameActivity.nativeConfirmWheel() : GameActivity.nativeCancelWheel();
            if (armed) {
                wheelClosing = true;
                wheelActionTime = 0;
                Log.i("PreyPort", "PREY_TOUCH_WHEEL_ACTION " + (index == 0 ? "confirm_highlight" : "confirm_cancel"));
            }
            updateWheel();
            return;
        }
        Log.i("PreyPort", "PREY_TOUCH_WHEEL_ACTION name=" + WHEEL_BINDINGS[index] + " key=" + WHEEL_KEYS[index]);
        GameActivity.nativePulseBinding(WHEEL_KEYS[index], buttons, 0);
        updateWheel();
    }

    private void clearWeapon() {
        removeCallbacks(weaponHold);
        weapon.clear();
    }
    private void dropWheel() {
        clearWeapon();
        itemTapId = pendingWheelAction = -1;
        removeCallbacks(giveUpWheel);
        input.restrictContacts(TouchInput.WHEEL, false);
    }
    private void openHeldWheel(long time) {
        if (!holdWheel || !playing || !focused || wheelMode || !weapon.openDue(time, swipeWeapon)) return;
        if (GameActivity.nativeWheelOpen()) { clearWeapon(); return; }
        cancelOnOpenUntil = 0;
        weapon.wheel = true;
        sentWheelX = sentWheelY = 0;
        motionFrame = 0;
        removeCallbacks(giveUpWheel);
        postDelayed(giveUpWheel, 2000);
        input.restrictContacts(0, true);
        input.toggle(TouchInput.WHEEL);
        updateWheel();
    }
    private int weaponAngle() {
        if (Math.hypot(weapon.dx, weapon.dy) < 12 * dp) return -1;
        return (360 + Math.round((float)Math.toDegrees(Math.atan2(weapon.dx, -weapon.dy)))) % 360;
    }
    private void sendWheelMotion() {
        if (!nativeWheel || !weapon.wheel || wheelClosing) return;
        int x = Math.round(2 * weapon.dx / dp), y = Math.round(2 * weapon.dy / dp);
        if (x != sentWheelX || y != sentWheelY) {
            if (!aimSpiral(weaponAngle(), false)) {
                GameActivity.submitInput(0, false, x - sentWheelX, y - sentWheelY, buttons);
                motionFrame = presentedFrames();
            }
        }
        sentWheelX = x;
        sentWheelY = y;
    }
    private void switchWeapon(int action) {
        if (action == WeaponGesture.OFF || GameActivity.nativeWheelOpen()) return;
        Log.i("PreyPort", "PREY_TOUCH_WEAPON action=" + WEAPON_BINDINGS[action] + " key=" + WEAPON_KEYS[action]);
        int direction = action == WeaponGesture.NEXT ? 1 : action == WeaponGesture.PREVIOUS ? -1 : 0;
        GameActivity.nativePulseBinding(WEAPON_KEYS[action], buttons, direction);
    }
    static native void nativeContact(boolean active);
    void release() { releaseInput(); }
    private void releaseInput() {
        qte.cancel();
        choicePointer = -1; choiceTarget = 0;
        centreId = -1;
        lightAfterWheel = false;
        cancelPause();
        if (input != null) {
            if (wheelHeld()) {
                if (GameActivity.nativeWheelOpen()) wheelClick(1);
                else if (!nativeWheel) cancelOnOpenUntil = SystemClock.uptimeMillis() + 2000;
            }
            dropWheel();
            input.cancel();
            updateWheel();
        }
        editId = pinchId = -1;
        if (!editing) editControl = -1;
        sprintId = swallowed = dpadId = -1;
        pieOpen = false; pieId = -1; pieSelected = -1;
        sensorTime = 0; gyroActive = false; stopGyro(); invalidate();
    }
    /** The activity's focus: the overlay's own window never takes it. */
    void focusChanged(boolean value) {
        focused = value;
        qte.focusChanged(value);
        if (!value) { if (output) nativeContact(false); release(); } else updateGyro();
    }

    // ---------------------------------------------------------------- editor
    void startEditing(Runnable refresh) {
        release();
        editorRefresh = refresh;
        editing = true;
        playing = false;
        layoutDirty = true;
        editControl = TouchLayout.FIRE;
        invalidate();
        announceForAccessibility(text("Drag a control. Tap Save to keep the layout.",
            "Перетащите кнопки. Нажмите «Сохранить» для сохранения раскладки."));
    }
    void saveLayout() {
        PortPreferences.Editor e = host.layout().edit();
        for (int i = 0; i < TouchLayout.COUNT; ++i) {
            String name = TouchLayout.NAMES[i];
            if (Float.isNaN(customX[i])) e.remove("touchX" + name).remove("touchY" + name);
            else e.putFloat("touchX" + name, customX[i]).putFloat("touchY" + name, customY[i]);
            if (Float.isFinite(customSize[i])) e.putFloat("touchSize" + name, customSize[i]);
            else e.remove("touchSize" + name);
            // A moved camera always gets its flag: without one it counts as moved in an older version, see reloadSettings().
            boolean flag = i == TouchLayout.SCREENSHOT && !Float.isNaN(customX[i]);
            if (hidden[i] == TouchLayout.HIDDEN[i] && !flag) e.remove("touchHidden" + name);
            else e.putBoolean("touchHidden" + name, hidden[i]);
        }
        e.apply();
    }
    String editLabel(int control) {
        if (control == TouchLayout.STICK) return text("Movement stick", "Стик движения");
        if (control == TouchLayout.SPECIAL) return text("Repair (" + keyLabel(ACTION_KEYS[15]) + ")", "Ремонт (" + keyLabel(ACTION_KEYS[15]) + ")");
        return label(control);
    }
    int editSelection() { return editControl; }
    float editSize() { return buttonSize(editControl) / dp; }
    boolean editHidden() { return editControl >= 0 && hidden[editControl]; }
    void editSelect(int control) { editControl = control; invalidate(); }
    void editSize(float diameter) {
        if (editControl < 0) return;
        customSize[editControl] = clamp(diameter, TouchLayout.MIN_DP, 200);
        layoutDirty = true; configureInput(); invalidate();
    }
    void editHidden(boolean value) { if (editControl >= 0) hidden[editControl] = value; invalidate(); }
    void resetEditedLayout() {
        Arrays.fill(customX, Float.NaN); Arrays.fill(customY, Float.NaN); Arrays.fill(customSize, Float.NaN);
        System.arraycopy(TouchLayout.HIDDEN, 0, hidden, 0, hidden.length);
        layoutDirty = true; configureInput(); invalidate();
    }
    private void editorChanged() { if (editorRefresh != null) editorRefresh.run(); }

    // ---------------------------------------------------------------- layout
    private float buttonSize(int control) {
        return control >= 0 && Float.isFinite(customSize[control]) ? clamp(customSize[control], TouchLayout.MIN_DP, 200) * dp :
            TouchLayout.size(Math.max(0, control), dp, layoutScale);
    }
    private float stickRadius() { return buttonSize(TouchLayout.STICK) * .5f; }
    private void configureInput() {
        input.configure(stickRadius(), sensitivity / Math.max(.5f, dp), altSensitivity, invertY);
    }
    private float[] stickAnchor() {
        int c = TouchLayout.STICK;
        if (Float.isFinite(customX[c])) return new float[]{safe.left + (leftHanded ? 1 - customX[c] : customX[c]) * width(), safe.top + customY[c] * height()};
        return TouchLayout.anchor(c, safe.left, safe.top, getWidth() - safe.right, getHeight() - safe.bottom, dp, layoutScale, leftHanded);
    }
    @Override public WindowInsets onApplyWindowInsets(WindowInsets insets) {
        android.graphics.Insets bars = insets.getInsets(WindowInsets.Type.systemBars());
        safe.set(bars.left, bars.top, bars.right, bars.bottom);
        if (insets.getDisplayCutout() != null) {
            safe.left = Math.max(safe.left, insets.getDisplayCutout().getSafeInsetLeft());
            safe.top = Math.max(safe.top, insets.getDisplayCutout().getSafeInsetTop());
            safe.right = Math.max(safe.right, insets.getDisplayCutout().getSafeInsetRight());
            safe.bottom = Math.max(safe.bottom, insets.getDisplayCutout().getSafeInsetBottom());
        }
        layoutDirty = true; invalidate(); return insets;
    }
    @Override protected void onSizeChanged(int width, int height, int oldWidth, int oldHeight) {
        release(); layoutDirty = true; super.onSizeChanged(width, height, oldWidth, oldHeight);
    }
    @Override protected void onDetachedFromWindow() {
        removeCallbacks(hintCheck); removeCallbacks(pauseHold);
        if (output) nativeContact(false);
        release(); super.onDetachedFromWindow();
    }
    private float width() { return Math.max(1, getWidth() - safe.left - safe.right); }
    private float height() { return Math.max(1, getHeight() - safe.top - safe.bottom); }

    /** What a control does; 0 hides it. */
    private int action(int control) {
        switch (control) {
        case TouchLayout.SCREENSHOT: return SCREENSHOT;
        case TouchLayout.FIRE: case TouchLayout.FIRE2: return TouchInput.FIRE;
        case TouchLayout.ALT: return TouchInput.ALT;
        case TouchLayout.JUMP: return TouchInput.JUMP;
        case TouchLayout.DUCK: return TouchInput.DUCK;
        case TouchLayout.USE: return TouchInput.USE;
        case TouchLayout.SPECIAL: return TouchInput.SPECIAL;
        case TouchLayout.WEAPON: return TouchInput.WHEEL;
        case TouchLayout.PREVIOUS_WEAPON: return weaponButtons ? PREVIOUS : 0;
        case TouchLayout.NEXT_WEAPON: return weaponButtons ? NEXT : 0;
        case TouchLayout.RELOAD: return TouchInput.RELOAD;
        case TouchLayout.SPRINT: return TouchInput.SPRINT;
        case TouchLayout.MORE: return MORE;
        case TouchLayout.PAUSE: return TouchInput.PAUSE;
        case TouchLayout.TAB: return TouchInput.TAB;
        case TouchLayout.LEAN_LEFT: return TouchInput.LEAN_LEFT;
        case TouchLayout.FLASHLIGHT: return TouchInput.FLASHLIGHT;
        case TouchLayout.LEAN_RIGHT: return TouchInput.LEAN_RIGHT;
        default: return 0;
        }
    }
    /** Re-evaluated by GameActivity's recurring 50 ms UI poll, even without HUD changes. */
    private void updateRepairContext() {
        long now = SystemClock.uptimeMillis();
        boolean held = input.holding(TouchInput.SPECIAL);
        if (repairPrompt) {
            repairContext = true;
            repairHideAt = -1;
        } else if (repairContext) {
            // A held repair owns its contact until lift; then give it a full grace interval.
            if (held || repairHeld || repairHideAt < 0) repairHideAt = now + REPAIR_HIDE_MS;
            if (!held && now >= repairHideAt) repairContext = false;
        }
        repairHeld = held;
    }
    private boolean specialVisible() {
        return playing && (repairContext || input.holding(TouchInput.SPECIAL)) && !editing && !hacking && !wheelMode &&
            !GameActivity.nativeTouchModal() && GameActivity.nativeUiMode() == 1;
    }
    private void reportSpecialVisibility() {
        boolean visible = specialVisible();
        if (visible != specialReported) {
            specialReported = visible;
            refreshTargets();
            if (output) Log.i("PreyPort", "PREY_TOUCH_SPECIAL visible=" + visible);
        }
    }
    private boolean visible(int control) {
        if (editing) return true;
        if (control == TouchLayout.SCREENSHOT) return playing && !hidden[control] && !wheelMode && !hacking;
        if (control == TouchLayout.SPECIAL) return specialVisible();
        if (hacking) return playing && (control == TouchLayout.PAUSE || hackIndex(control) >= 0);
        if (wheelMode) {
            int index = wheelIndex(control);
            return index >= 0 && available(WHEEL_CAPS[index]);
        }
        if (zeroG && (control == TouchLayout.LEAN_LEFT || control == TouchLayout.LEAN_RIGHT)) return playing;
        return playing && !hidden[control] && action(control) != 0 && actionAvailable(action(control));
    }
    private static int icon(int control) {
        switch (control) {
        case TouchLayout.SCREENSHOT: return TouchIcons.CAMERA;
        case TouchLayout.FIRE: case TouchLayout.FIRE2: return TouchIcons.FIRE;
        case TouchLayout.ALT: return TouchIcons.ALT;
        case TouchLayout.JUMP: return TouchIcons.JUMP;
        case TouchLayout.DUCK: return TouchIcons.DUCK;
        case TouchLayout.USE: return TouchIcons.USE;
        case TouchLayout.WEAPON: return TouchIcons.WEAPON;
        case TouchLayout.RELOAD: return TouchIcons.RELOAD;
        case TouchLayout.SPRINT: return TouchIcons.SPRINT;
        case TouchLayout.MORE: return TouchIcons.MORE;
        case TouchLayout.PAUSE: return TouchIcons.PAUSE;
        case TouchLayout.TAB: return TouchIcons.TAB;
        case TouchLayout.LEAN_LEFT: return TouchIcons.LEAN_LEFT;
        case TouchLayout.FLASHLIGHT: return TouchIcons.FLASHLIGHT;
        case TouchLayout.LEAN_RIGHT: return TouchIcons.LEAN_RIGHT;
        default: return 0;
        }
    }
    private String label(int control) {
        switch (control) {
        case TouchLayout.SCREENSHOT: return ScreenshotCapture.label();
        case TouchLayout.FIRE: return text("Fire", "Огонь");
        case TouchLayout.FIRE2: return text("Fire, left thumb", "Огонь левой рукой");
        case TouchLayout.ALT: return text("Psi / aim", "Пси / прицел");
        case TouchLayout.JUMP: return text("Jump", "Прыжок");
        case TouchLayout.DUCK: return text("Crouch", "Присесть");
        case TouchLayout.USE: return text("Use", "Действие");
        case TouchLayout.SPECIAL: return keyLabel(ACTION_KEYS[15]);
        case TouchLayout.WEAPON: return text("Switch weapon", "Смена оружия");
        case TouchLayout.PREVIOUS_WEAPON: return text("Previous weapon", "Предыдущее оружие");
        case TouchLayout.NEXT_WEAPON: return text("Next weapon", "Следующее оружие");
        case TouchLayout.RELOAD: return text("Reload", "Перезарядка");
        case TouchLayout.SPRINT: return text("Sprint", "Бег");
        case TouchLayout.MORE: return text("More", "Ещё");
        case TouchLayout.PAUSE: return text("Pause", "Пауза");
        case TouchLayout.TAB: return "Tab";
        case TouchLayout.LEAN_LEFT: return text("Lean left", "Наклон влево");
        case TouchLayout.FLASHLIGHT: return text("Flashlight", "Фонарик");
        case TouchLayout.LEAN_RIGHT: return text("Lean right", "Наклон вправо");
        default: return "";
        }
    }
    private String accessibilityLabel(int control) {
        switch (control) {
        case TouchLayout.WEAPON: return holdWheel
            ? text("Swipe to select a weapon. Hold and release on the button to keep the wheel open.",
                "Проведите для выбора оружия. Удерживайте и отпустите на кнопке, чтобы оставить колесо открытым.")
            : label(control);
        case TouchLayout.SPRINT: return text("Sprint: hold, or tap to run until you stop",
            "Бег: удерживайте или коснитесь, чтобы бежать до остановки");
        case TouchLayout.PAUSE: return text("Tap to pause, hold to edit the layout", "Коснитесь для паузы, удерживайте для настройки раскладки");
        case TouchLayout.MORE: return text("More actions", "Ещё действия");
        case TouchLayout.SPECIAL: return text("Repair: hold " + keyLabel(ACTION_KEYS[15]), "Ремонт: удерживайте " + keyLabel(ACTION_KEYS[15]));
        default: return label(control);
        }
    }

    private void buildLayout() {
        layoutDirty = false;
        occupied.clear();
        layoutScale = TouchLayout.fitScale(scale, height() / dp);
        float left = safe.left, top = safe.top, right = getWidth() - safe.right, bottom = getHeight() - safe.bottom;
        // The stick has no button action. Fixed input accepts 1.25x its radius,
        // even when hidden; reserve that area for the default camera.
        ArrayList<float[]> cameraReserved = new ArrayList<>();
        if (playing && !wheelMode && !editing && (stickMode == STICK_FIXED || hacking || !hidden[TouchLayout.STICK])) {
            float[] at = stickAnchor();
            float r = stickRadius() * (stickMode == STICK_FIXED ? 1.25f : 1);
            cameraReserved.add(new float[]{at[0] - r, at[1] - r, at[0] + r, at[1] + r});
        }
        // A player's own placement is kept as dropped; defaults avoid it.
        for (int pass = 0; pass < 2; ++pass) for (int control : TouchLayout.ORDER) {
            boolean custom = !hacking && !Float.isNaN(customX[control]);
            if (custom != (pass == 0)) continue;
            shown[control] = visible(control);
            if (!shown[control]) continue;
            float size = buttonSize(control);
            float[] at = TouchLayout.anchor(control, left, top, right, bottom, dp, layoutScale, leftHanded);
            int hack = hackIndex(control);
            if (hack >= 0) {
                float cx = left + width() * (leftHanded ? .2f : .8f), cy = top + height() * .65f;
                float spacing = size * .85f;
                at[0] = cx + (hack == 0 ? -spacing : hack == 3 ? spacing : 0);
                at[1] = cy + (hack == 1 ? -spacing : hack == 2 ? spacing : 0);
            }
            if (custom) {
                float nx = leftHanded && TouchLayout.mirrored(control) ? 1 - customX[control] : customX[control];
                at[0] = left + nx * width(); at[1] = top + customY[control] * height();
            }
            float[] r = custom ? TouchLayout.place(at[0], at[1], size, left, top, right, bottom, 4 * dp, 0, null, null) :
                TouchLayout.place(at[0], at[1], size, left, top, right, bottom, 4 * dp, 4 * dp, occupied,
                    control == TouchLayout.SCREENSHOT ? cameraReserved : null);
            if (r == null) { shown[control] = false; continue; }
            occupied.add(r);
            controlX[control] = (r[0] + r[2]) * .5f; controlY[control] = (r[1] + r[3]) * .5f; controlR[control] = size * .5f;
        }
        // The W/A/S/D cross takes the best room left in its thumb's half, near where the stick rests,
        // with smaller cells on a crowded short screen; without room the stick stays.
        dpadShown = false;
        if (stickMode == STICK_WASD && playing && !wheelMode && !editing && (hacking || !hidden[TouchLayout.STICK])) {
            float mid = left + (right - left) * .5f, from = leftHanded ? mid : left, to = leftHanded ? right : mid;
            float[] at = Float.isFinite(customX[TouchLayout.STICK]) ? stickAnchor() :
                TouchLayout.dpadAnchor(left, top, right, bottom, dp, layoutScale, leftHanded);
            float[] cross = null;
            for (float cell = TouchLayout.dpadCell(dp, layoutScale); cross == null && cell >= TouchLayout.MIN_DP * dp - .01f; cell -= 4 * dp) {
                cross = TouchLayout.place(at[0], at[1], cell * 3, from, top, to, bottom, 4 * dp, 4 * dp, occupied, null);
                dpadCell = cell;
            }
            if (cross != null) { occupied.add(cross); dpadX = (cross[0] + cross[2]) * .5f; dpadY = (cross[1] + cross[3]) * .5f; dpadShown = true; }
        }
        configureInput();
    }
    private int hit(float x, float y) {
        if (layoutDirty) buildLayout();
        int best = -1;
        float bestDistance = Float.POSITIVE_INFINITY;
        for (int c = 0; c < TouchLayout.COUNT; ++c) {
            if (!shown[c]) continue;
            // A small slop helps fingertips; the nearest centre wins between neighbours.
            float distance = (float)Math.hypot(x - controlX[c], y - controlY[c]);
            if (distance <= controlR[c] + 4 * dp && distance - controlR[c] < bestDistance) { best = c; bestDistance = distance - controlR[c]; }
        }
        return best;
    }
    private boolean inside(int control, float x, float y) {
        return control >= 0 && shown[control] && Math.hypot(x - controlX[control], y - controlY[control]) <= controlR[control] + 12 * dp;
    }
    private boolean movementZone(float x, float y) {
        float nx = (x - safe.left) / width(), ny = (y - safe.top) / height();
        return (leftHanded ? nx > .6f : nx < .4f) && ny > .35f;
    }
    private void haptic(int type) { performHapticFeedback(type); }

    // ------------------------------------------------------------------ draw
    @Override protected void onDraw(Canvas canvas) {
        if (choosing && !editing) { drawChoices(canvas); return; }
        if (layoutDirty) buildLayout();
        if (editing) canvas.drawColor(0x8C0B0D10);
        if (playing && !wheelMode && (hacking || !hidden[TouchLayout.STICK])) drawStick(canvas);
        for (int c = 0; c < TouchLayout.COUNT; ++c) if (shown[c]) drawControl(canvas, c);
        if (pieOpen) drawPie(canvas);
        else if (!wheelMode && !hacking) drawHint(canvas);
        qte.draw(canvas, safe);
    }
    private boolean pressed(int control) {
        int a = action(control);
        if (a > 0 && (input.held() & a) != 0) return true;
        if (a == TouchInput.PAUSE && pauseId >= 0) return true;
        if ((a == MORE || a == WEAPON) && pieOpen && pieSource == control) return true;
        return editing && control == editControl;
    }
    private void drawControl(Canvas canvas, int c) {
        float x = controlX[c], y = controlY[c], r = controlR[c];
        int hack = hackIndex(c);
        boolean active = hack >= 0 ? hackHighlighted(hack) : !wheelMode && pressed(c);
        float level = editing && hidden[c] ? .25f : active || editing ? Math.max(.82f, opacity) : opacity;
        paint.setStyle(Paint.Style.FILL);
        if (active) {
            paint.setColor(0x55000000 | (ACCENT & 0xFFFFFF));
            canvas.drawCircle(x, y, r + 3 * dp, paint);
        }
        paint.setColor(((int)(255 * level) << 24) | TouchIcons.BUTTON_RGB); canvas.drawCircle(x, y, r, paint);
        paint.setStyle(Paint.Style.STROKE); paint.setStrokeWidth((active ? 2.4f : 1.2f) * dp);
        paint.setColor(active ? ACCENT : ((int)(110 * level) << 24) | 0xFFFFFF);
        canvas.drawCircle(x, y, r - paint.getStrokeWidth() * .5f, paint);
        int ink = active ? ACCENT : ((int)(255 * Math.min(1, .35f + level)) << 24) | 0xFFFFFF;
        if (hack >= 0) {
            if (hackPadPrompt()) {
                String face = hackLabel(hack);
                ink = face.equals("A") ? 0xFF66DD66 : face.equals("B") ? 0xFFFF6666 :
                      face.equals("X") ? 0xFF66AAFF : 0xFFFFDD55;
            }
            drawText(canvas, hackLabel(hack), x, y, 28 * dp, 1.8f * r, ink);
            return;
        }
        if (wheelMode) {
            drawText(canvas, wheelLabel(wheelIndex(c)), x, y, 14 * dp, 1.8f * r, ink);
            return;
        }
        if (c == TouchLayout.PAUSE && pauseId >= 0) {
            float progress = Math.min(1, (SystemClock.uptimeMillis() - pauseTime) / (float)EDIT_DWELL_MS);
            paint.setStrokeWidth(3 * dp);
            paint.setColor(0xffffffff);
            canvas.drawArc(x-r, y-r, x+r, y+r, -90, 360 * progress, false, paint);
            if (progress < 1) postInvalidateOnAnimation();
        }
        if (c == TouchLayout.STICK) canvas.drawCircle(x, y, r * .35f, paint);
        else if (c == TouchLayout.PREVIOUS_WEAPON || c == TouchLayout.NEXT_WEAPON)
            drawText(canvas, c == TouchLayout.PREVIOUS_WEAPON ? "‹" : "›", x, y, r * 1.6f, r * 1.8f, ink);
        else if (c == TouchLayout.SPECIAL)
            drawText(canvas, keyLabel(ACTION_KEYS[15]), x, y, 28 * dp, 1.8f * r, ink);
        else TouchIcons.draw(canvas, paint, icon(c), x, y, Math.min(34 * dp, r * 1.05f), ink);
        if (c == TouchLayout.SPRINT && input.latched(TouchInput.SPRINT)) {
            paint.setStyle(Paint.Style.FILL); paint.setColor(ACCENT); canvas.drawCircle(x + r * .7f, y - r * .7f, 3.5f * dp, paint);
        }
        if (editing) drawText(canvas, editLabel(c), x, y + r + 11 * dp, 11 * dp, Math.max(2 * r + 24 * dp, 80 * dp), 0xFFFFFFFF);
    }
    private void drawStick(Canvas canvas) {
        if (editing) return;
        if (dpadShown) { drawDpad(canvas); return; }
        float radius = stickRadius(), knob = radius * .37f;
        boolean moving = input.moving();
        float[] anchor = stickAnchor();
        float ax = moving ? input.anchorX() : anchor[0];
        float ay = moving ? input.anchorY() : anchor[1];
        float alpha = moving ? Math.max(.45f, opacity) : opacity * (stickMode == STICK_FIXED ? .6f : .22f);
        paint.setStyle(Paint.Style.STROKE); paint.setStrokeWidth(2 * dp);
        paint.setColor(((int)(150 * alpha) << 24) | 0xFFFFFF);
        canvas.drawCircle(ax, ay, radius, paint);
        paint.setStyle(Paint.Style.FILL);
        paint.setColor(((int)(140 * alpha) << 24) | 0xFFFFFF);
        canvas.drawCircle(ax + input.moveX() * radius * .7f, ay - input.moveY() * radius * .7f, knob, paint);
    }
    /** The W/A/S/D cross; the keys of the current direction are lit. */
    private void drawDpad(Canvas canvas) {
        boolean moving = input.padActive();
        float mx = moving ? input.moveX() : 0, my = moving ? input.moveY() : 0, c = dpadCell, h = c * .46f;
        String[] keys = {"W", "A", "S", "D"};
        float[][] cells = {{0, -1}, {-1, 0}, {0, 1}, {1, 0}};
        boolean[] lit = {my > .3f, mx < -.3f, my < -.3f, mx > .3f};
        for (int i = 0; i < 4; ++i) {
            float x = dpadX + cells[i][0] * c, y = dpadY + cells[i][1] * c;
            float level = lit[i] ? Math.max(.82f, opacity) : opacity;
            paint.setStyle(Paint.Style.FILL);
            paint.setColor(lit[i] ? 0x55000000 | (ACCENT & 0xFFFFFF) : ((int)(255 * level) << 24) | TouchIcons.BUTTON_RGB);
            canvas.drawRoundRect(x - h, y - h, x + h, y + h, c * .18f, c * .18f, paint);
            paint.setStyle(Paint.Style.STROKE); paint.setStrokeWidth((lit[i] ? 2.4f : 1.2f) * dp);
            paint.setColor(lit[i] ? ACCENT : ((int)(110 * level) << 24) | 0xFFFFFF);
            canvas.drawRoundRect(x - h, y - h, x + h, y + h, c * .18f, c * .18f, paint);
            drawText(canvas, keys[i], x, y, Math.min(22 * dp, c * .42f), c * .8f, lit[i] ? ACCENT : ((int)(255 * Math.min(1, .35f + level)) << 24) | 0xFFFFFF);
        }
    }
    private boolean inDpad(float x, float y) {
        return dpadShown && Math.abs(x - dpadX) <= dpadCell * 1.5f && Math.abs(y - dpadY) <= dpadCell * 1.5f;
    }
    private void drawText(Canvas canvas, String value, float x, float y, float size, float maxWidth, int color) {
        if (value == null || value.isEmpty() || !(maxWidth > 0)) return;
        paint.setStyle(Paint.Style.FILL); paint.setColor(color); paint.setTextAlign(Paint.Align.CENTER);
        paint.setTextSize(size);
        float measured = paint.measureText(value);
        if (measured > maxWidth) paint.setTextSize(size * maxWidth / measured);
        Paint.FontMetrics metrics = paint.getFontMetrics();
        canvas.drawText(value, x, y - (metrics.ascent + metrics.descent) * .5f, paint);
    }
    private void drawHint(Canvas canvas) {
        if (hintText == null) return;
        if (SystemClock.uptimeMillis() >= hintUntil) { hintText = null; return; }
        paint.setTextSize(14 * dp);
        float widthLimit = width() * .72f, measured = Math.min(paint.measureText(hintText), widthLimit);
        float cy = getHeight() * .37f, cx = getWidth() * .5f;
        float[] r = {cx - measured * .5f - 18 * dp, cy - 18 * dp, cx + measured * .5f + 18 * dp, cy + 18 * dp};
        paint.setStyle(Paint.Style.FILL); paint.setColor(0xD0101317);
        canvas.drawRoundRect(r[0], r[1], r[2], r[3], 18 * dp, 18 * dp, paint);
        drawText(canvas, hintText, cx, cy, 14 * dp, widthLimit, 0xFFFFFFFF);
    }

    // ----------------------------------------------------------------- touch
    @Override public boolean onTouchEvent(MotionEvent event) {
        if (!event.isFromSource(InputDevice.SOURCE_TOUCHSCREEN)) return false;
        int action = event.getActionMasked(), index = event.getActionIndex();
        if (output && action == MotionEvent.ACTION_DOWN) {
            nativeContact(true);
            // Pad ownership may have hidden a still-live ending choice since the poll.
            // Restore it before any gameplay key, look delta or pointer can be emitted.
            GameActivity.refreshTouchChoice(this);
        }
        try { return routeTouchEvent(event); }
        finally {
            if (output && (action == MotionEvent.ACTION_UP || action == MotionEvent.ACTION_CANCEL)) nativeContact(false);
        }
    }
    private boolean routeTouchEvent(MotionEvent event) {
        int action = event.getActionMasked(), index = event.getActionIndex();
        if (action == MotionEvent.ACTION_CANCEL) { releaseInput(); return true; }
        if (!editing && qte.touch(event)) return true;
        if (choosing && !editing) {
            float cx = event.getX(index), cy = event.getY(index);
            if ((action == MotionEvent.ACTION_DOWN || action == MotionEvent.ACTION_POINTER_DOWN) && choicePointer < 0) {
                choicePointer = event.getPointerId(index); choiceX = cx; choiceY = cy; choiceTarget = choiceHit(cx, cy);
            } else if (action == MotionEvent.ACTION_MOVE && choicePointer >= 0) {
                int p = event.findPointerIndex(choicePointer);
                if (p < 0 || Math.hypot(event.getX(p) - choiceX, event.getY(p) - choiceY) > 24 * dp) choiceTarget = 0;
            } else if ((action == MotionEvent.ACTION_UP || action == MotionEvent.ACTION_POINTER_UP) && event.getPointerId(index) == choicePointer) {
                int target = choiceTarget;
                choicePointer = -1; choiceTarget = 0;
                if ((event.getFlags() & MotionEvent.FLAG_CANCELED) == 0 && target == choiceHit(cx, cy)) choiceTap(target);
            }
            return true;
        }
        if (editing) return editTouch(event);
        int id = event.getPointerId(index);
        float x = event.getX(index), y = event.getY(index);
        long time = event.getEventTime();
        if (action == MotionEvent.ACTION_DOWN || action == MotionEvent.ACTION_POINTER_DOWN) {
            if (event.getPointerCount() > 1) cancelPause();
            if (event.getPointerCount() == 1 || hit(x, y) != TouchLayout.PAUSE) pointerDown(id, x, y, time); invalidate();
        } else if (action == MotionEvent.ACTION_MOVE) {
            visualState(visualBefore);
            for (int sample = 0; sample <= event.getHistorySize(); ++sample) for (int p = 0; p < event.getPointerCount(); ++p) {
                boolean history = sample < event.getHistorySize();
                pointerMove(event.getPointerId(p), history ? event.getHistoricalX(p, sample) : event.getX(p),
                    history ? event.getHistoricalY(p, sample) : event.getY(p), history ? event.getHistoricalEventTime(sample) : time);
            }
            // A camera drag redraws nothing: this layer composes over the game every frame it changes.
            visualState(visualAfter);
            if (!Arrays.equals(visualBefore, visualAfter)) invalidate();
        } else if (action == MotionEvent.ACTION_UP || action == MotionEvent.ACTION_POINTER_UP) {
            if ((event.getFlags() & MotionEvent.FLAG_CANCELED) != 0) releaseInput();
            else pointerUp(id, x, y, time);
            invalidate();
        }
        return true;
    }
    private final int[] visualBefore = new int[4], visualAfter = new int[4];
    /** What a move can change on screen: held actions, stick knob, pie selection. */
    private void visualState(int[] out) {
        boolean moving = input.moving();
        out[0] = input.held();
        out[1] = moving ? Math.round(input.moveX() * 24) : Integer.MIN_VALUE;
        out[2] = moving ? Math.round(input.moveY() * 24) : 0;
        out[3] = pieOpen ? pieSelected : -3;
    }
    private void pointerDown(int id, float x, float y, long time) {
        if (pieOpen && pieDown(id, x, y)) return;
        int control = hit(x, y);
        int hack = hackIndex(control);
        if (hack >= 0) { hackPress(hack); return; }
        if (wheelMode) {
            if (weaponButtonContains(x, y)) wheelClick(1);
            else if (control >= 0) wheelClick(wheelIndex(control));
            else if (!wheelClosing && nativeWheel && itemTapId < 0) {
                itemTapId = id;
                itemTapX = x; itemTapY = y;
            }
            return;
        }
        if (control >= 0) {
            int a = action(control);
            if (a == SCREENSHOT) { ScreenshotCapture.request(); return; }
            if (a == PREVIOUS || a == NEXT) {
                switchWeapon(a == PREVIOUS ? WeaponGesture.PREVIOUS : WeaponGesture.NEXT);
                haptic(HapticFeedbackConstants.VIRTUAL_KEY);
                return;
            }
            if (a == MORE || a == WEAPON) { openPie(id, x, y, a == MORE ? PIE_ACTIONS : PIE_SLOTS, control); return; }
            if (a == TouchInput.FLASHLIGHT) { pulseAction(a, null); return; }
            if (a == TouchInput.PAUSE) { pauseDown(id, x, y, time); return; }
            if (a == TouchInput.SPRINT) { sprintDown(id, x, y, time); return; }
            if (a == TouchInput.WHEEL) {
                if (playing && weapon.begin(id, x, y, time, ViewConfiguration.get(getContext()).getScaledTouchSlop(), dp)) {
                    haptic(HapticFeedbackConstants.VIRTUAL_KEY);
                    if (holdWheel) postDelayed(weaponHold, Math.max(0, time + WeaponGesture.HOLD_MS - SystemClock.uptimeMillis()));
                }
                return;
            }
            if (playing && input.down(id, x, y, a, control == TouchLayout.FIRE2 ? TouchInput.MOVEMENT : TouchInput.BUTTON, time)) {
                if (a == TouchInput.SPECIAL) Log.i("PreyPort", "PREY_TOUCH_SPECIAL press key=" + ACTION_KEYS[15]);
                haptic(HapticFeedbackConstants.VIRTUAL_KEY);
            }
            return;
        }
        if (!playing) return;
        if (dpadId < 0 && inDpad(x, y)) {
            if (input.pad(id, x, y, dpadX, dpadY, dpadCell * .5f, time)) { dpadId = id; haptic(HapticFeedbackConstants.VIRTUAL_KEY); }
            return;
        }
        if (stickMode == STICK_FIXED && !dpadShown) {
            float[] at = stickAnchor();
            if (Math.hypot(x - at[0], y - at[1]) <= stickRadius() * 1.25f) input.fixed(id, x, y, at[0], at[1], time);
            else lookDown(id, x, y, time);
            return;
        }
        // With the W/A/S/D cross shown, the rest of the screen only looks.
        if (!dpadShown && movementZone(x, y)) input.down(id, x, y, 0, TouchInput.MOVEMENT, time);
        else lookDown(id, x, y, time);
    }
    private void lookDown(int id, float x, float y, long time) {
        if (hacking) return;
        if (!input.down(id, x, y, 0, TouchInput.LOOK, time) || centreId >= 0 || movementZone(x,y)) return;
        if (Math.abs(x - getWidth() * .5f) > getWidth() * .2f ||
            Math.abs(y - getHeight() * .5f) > getHeight() * .2f) return;
        centrePrompt = GameActivity.nativeTouchContext() & 3;
        if (centrePrompt == 0) return;
        centreId = id;
        centreTime = time;
        centreX = x;
        centreY = y;
    }
    private boolean stationaryCentre(float x, float y) {
        return Math.hypot(x - centreX, y - centreY) < ViewConfiguration.get(getContext()).getScaledTouchSlop();
    }
    private void pointerMove(int id, float x, float y, long time) {
        if (id == centreId && !stationaryCentre(x, y)) centreId = -1;
        if (id == weapon.pointer) {
            if (pendingWheelAction >= 0) return;
            weapon.move(x, y);
            openHeldWheel(time);
            sendWheelMotion();
            return;
        }
        if (id == itemTapId) {
            if (!stationaryItemTap(x, y)) itemTapId = -1;
            return;
        }
        if (id == swallowed || id == sprintId) return;
        if (id == pauseId) { if (!stationaryPause(x, y)) { cancelPause(); invalidate(); } return; }
        if (pieOpen && id == pieId) { pieMove(x, y); return; }
        if (playing) input.move(id, x, y, time);
    }
    private void pointerUp(int id, float x, float y, long time) {
        if (id == weapon.pointer) {
            if (pendingWheelAction >= 0) return;
            pointerMove(id, x, y, time);
            int result = weapon.release(time, weaponTap, swipeWeapon, weaponButtonContains(x, y));
            if (weapon.wheel && result == WeaponGesture.OFF) {
                Log.i("PreyPort", "PREY_TOUCH_WHEEL kept_open");
            } else if (weapon.wheel) wheelClick(0);
            else { clearWeapon(); switchWeapon(result); }
            return;
        }
        if (id == itemTapId) {
            itemTapId = -1;
            if (stationaryItemTap(x, y) && !wheelClosing) {
                int slot = GameActivity.nativeTapWheelItem(Math.round(x * 1000000 / getWidth()), Math.round(y * 1000000 / getHeight()));
                if (slot >= 11 && slot <= 14) wheelClick(2 + slot - 11);
                else if (slot > 0) {
                    Log.i("PreyPort", "PREY_TOUCH_WHEEL_ACTION item_slot=" + slot);
                    wheelClosing = true;
                    wheelActionTime = SystemClock.uptimeMillis();
                    dropWheel();
                    updateWheel();
                } else {
                    int nx = Math.round(clamp(x / getWidth(), 0, 1) * 4095);
                    int ny = Math.round(clamp(y / getHeight(), 0, 1) * 4095);
                    tapWheelAt(1 + (ny << 12) + nx);
                }
            }
            return;
        }
        if (id == swallowed) { swallowed = -1; return; }
        if (id == pauseId) { pauseUp(x, y, time); return; }
        if (id == dpadId) dpadId = -1;
        if (pieOpen && id == pieId) { pieUp(x, y); return; }
        if (id == sprintId) { sprintUp(x, y, time); return; }
        if (playing) {
            // Capture the hold before up(), including a press and lift between two UI polls.
            repairHeld = input.holding(TouchInput.SPECIAL);
            input.up(id, x, y, time);
            updateRepairContext();
            updateWheel();
        }
        if (id == centreId) {
            centreId = -1;
            if (playing && !pieOpen && !wheelMode && time - centreTime < 250 && stationaryCentre(x,y)
                    && hit(x,y) < 0 && (GameActivity.nativeTouchContext() & 3) == centrePrompt) {
                pulseAction(centrePrompt == 2 ? TouchInput.SCOPE : TouchInput.USE, null);
                Log.i("PreyPort", "PREY_TOUCH_CENTRE prompt=" + centrePrompt);
            }
        }
    }

    // The opener retains its gameplay coordinates while the wheel controls are displayed.
    private boolean weaponButtonContains(float x, float y) {
        int c = TouchLayout.WEAPON;
        return Math.hypot(x - controlX[c], y - controlY[c]) <= controlR[c] + 4 * dp;
    }
    private boolean stationaryItemTap(float x, float y) {
        return Math.hypot(x - itemTapX, y - itemTapY) <= ViewConfiguration.get(getContext()).getScaledTouchSlop();
    }

    private void pauseDown(int id, float x, float y, long time) {
        if (pauseId >= 0) return;
        pauseId = id;
        pauseTime = time;
        pauseX = x; pauseY = y;
        long editorAt = time + Math.max(EDIT_DWELL_MS, ViewConfiguration.getLongPressTimeout());
        postDelayed(pauseHold, Math.max(0, editorAt - SystemClock.uptimeMillis()));
        haptic(HapticFeedbackConstants.VIRTUAL_KEY);
    }
    private void cancelPause() { pauseId = -1; removeCallbacks(pauseHold); }
    private boolean stationaryPause(float x, float y) {
        return Math.hypot(x - pauseX, y - pauseY) <= ViewConfiguration.get(getContext()).getScaledTouchSlop()
            && inside(TouchLayout.PAUSE, x, y);
    }
    private void pauseUp(float x, float y, long time) {
        cancelPause();
        boolean confirmed = playing && stationaryPause(x, y);
        Log.i("PreyPort", "PREY_TOUCH_PAUSE " + (confirmed ? "confirmed" : "ignored") + " ms=" + (time - pauseTime));
        if (confirmed) { release(); host.pause(); }
    }

    private void sprintDown(int id, float x, float y, long time) {
        if (sprintId >= 0 || !playing) return;
        haptic(HapticFeedbackConstants.VIRTUAL_KEY);
        if (input.latched(TouchInput.SPRINT)) { input.toggle(TouchInput.SPRINT); swallowed = id; return; }
        if (input.down(id, x, y, TouchInput.SPRINT, TouchInput.PASSIVE, time)) {
            sprintId = id; sprintTime = SystemClock.uptimeMillis();
            offer(HINT_SPRINT, "Tap Sprint to keep running until you stop", "Коснитесь «Бег», чтобы бежать, пока не остановитесь");
        }
    }
    private void sprintUp(float x, float y, long time) {
        int id = sprintId;
        sprintId = -1;
        // A tap keeps running: latch before the finger's hold ends.
        if (SystemClock.uptimeMillis() - sprintTime < SPRINT_TAP_MS) input.toggle(TouchInput.SPRINT);
        input.up(id, x, y, time);
    }

    // ------------------------------------------------------------------- pie
    private int[] pieItems(int kind) {
        if (kind == PIE_SLOTS) {
            int[] slots = new int[TouchInput.SLOTS];
            for (int i = 0; i < slots.length; ++i) slots[i] = TouchInput.SLOT1 << i;
            return slots;
        }
        int[] items = {TouchInput.FLASHLIGHT, TouchInput.SCOPE, TouchInput.INVENTORY, TouchInput.MAP,
            TouchInput.QUICKSAVE, TouchInput.QUICKLOAD, SETTINGS, EDITOR, SCREENSHOT};
        int count = 0;
        for (int item : items) if (actionAvailable(item)) items[count++] = item;
        return Arrays.copyOf(items, count);
    }
    private static int pieIcon(int item) {
        switch (item) {
        case TouchInput.FLASHLIGHT: return TouchIcons.FLASHLIGHT;
        case TouchInput.SCOPE: return TouchIcons.SCOPE;
        case TouchInput.INVENTORY: return TouchIcons.INVENTORY;
        case TouchInput.MAP: return TouchIcons.MAP;
        case TouchInput.QUICKSAVE: return TouchIcons.SAVE;
        case TouchInput.QUICKLOAD: return TouchIcons.LOAD;
        case SETTINGS: return TouchIcons.SETTINGS;
        case EDITOR: return TouchIcons.LAYOUT;
        case SCREENSHOT: return TouchIcons.CAMERA;
        default: return 0;
        }
    }
    /** Short caption inside a sector, or the full name in the pie's title. */
    private String pieLabel(int item, boolean full) {
        for (int i = 0; i < TouchInput.SLOTS; ++i) if (item == TouchInput.SLOT1 << i) {
            String key = Integer.toString((i + 1) % 10);
            return full ? text("Quick slot ", "Быстрый слот ") + key : key;
        }
        switch (item) {
        case TouchInput.FLASHLIGHT: return text("Flashlight", "Фонарик");
        case TouchInput.SCOPE: return full ? text("Psychoscope", "Психоскоп") : text("Scope", "Психоскоп");
        case TouchInput.INVENTORY: return full ? text("Inventory / TranScribe", "Инвентарь / TranScribe") : text("Items", "Вещи");
        case TouchInput.MAP: return text("Map", "Карта");
        case TouchInput.QUICKSAVE: return full ? text("Quick save", "Быстрое сохранение") : text("Save", "Сохр.");
        case TouchInput.QUICKLOAD: return full ? text("Quick load", "Быстрая загрузка") : text("Load", "Загр.");
        case SETTINGS: return full ? text("Port settings", "Настройки порта") : text("Port", "Порт");
        case EDITOR: return full ? text("Touch layout", "Раскладка кнопок") : text("Layout", "Раскл.");
        case SCREENSHOT: return full ? ScreenshotCapture.label() : text("Photo", "Снимок");
        default: return "";
        }
    }
    private void openPie(int id, float x, float y, int kind, int source) {
        closePie();
        pieItems = pieItems(kind); pieKind = kind; pieSource = source;
        if (pieItems.length == 0) return;
        pieOpen = true; pieId = id; pieSelected = -1; pieDragged = pieSticky = false; pieStartX = x; pieStartY = y;
        pieR = pieRadius(pieItems.length);
        pieX = clamp(x, safe.left + pieR, Math.max(safe.left + pieR, getWidth() - safe.right - pieR));
        pieY = clamp(y, safe.top + pieR, Math.max(safe.top + pieR, getHeight() - safe.bottom - pieR));
        haptic(HapticFeedbackConstants.VIRTUAL_KEY);
        // The first time, the pie's own title teaches the faster hold-and-slide gesture.
        int hint = kind == PIE_ACTIONS ? HINT_MORE : HINT_WEAPON;
        pieHint = (hintsSeen & hint) == 0 ? kind == PIE_ACTIONS ? text("Hold More and slide toward an action",
            "Удерживайте «Ещё» и проведите к действию") : text("Hold the slots button and slide toward a slot",
            "Удерживайте кнопку слотов и проведите к слоту") : null;
        if (pieHint != null) markHint(hint);
        updateGyro();
        invalidate();
    }
    /** Radius of the item icons: the middle of each sector's usable depth. */
    private float pieRing() { return pieR * .70f; }
    private float pieRadius(int count) {
        // Nine captions at 140 have the room of eight at 128.
        return Math.min((pieKind == PIE_ACTIONS && count > 8 ? 140 : count > 5 ? 128 : 118) * dp * Math.max(1, layoutScale), Math.min(height(), width()) * .45f);
    }
    /** Caption room in a sector: the chord at the inner edge of a caption under the top icon. */
    private float pieCaptionWidth(int count) {
        float edge = pieRing() - 20 * dp;
        return Math.min((float)(2 * edge * Math.sin(Math.PI / Math.max(2, count))) - 6 * dp, pieR * .64f - 6 * dp);
    }
    private void closePie() {
        if (!pieOpen) return;
        pieOpen = false; pieId = -1; pieSelected = -1; pieSource = -1; updateGyro(); invalidate();
    }
    /** True when the pie consumed this new contact. */
    private boolean pieDown(int id, float x, float y) {
        if (pieId >= 0) return false; // Another finger already drags it: other contacts keep playing.
        int hit = TouchLayout.pieHit(x, y, pieX, pieY, pieR * .36f, pieR, pieItems.length);
        if (hit == -1) {
            // A kept-open pie is dismissed by the next touch elsewhere, which does nothing else.
            closePie(); swallowed = id; return true;
        }
        pieId = id; pieSticky = true; pieSelected = hit >= 0 ? hit : -1; invalidate();
        return true;
    }
    private void pieMove(float x, float y) {
        int next;
        if (pieSticky) next = TouchLayout.pieHit(x, y, pieX, pieY, pieR * .36f, pieR, pieItems.length);
        else {
            if (Math.hypot(x - pieStartX, y - pieStartY) > 12 * dp) pieDragged = true;
            // Marking-menu direction from the finger. An edge pushes the pie away from it (More always does):
            // then the item drawn under the finger counts, and past the rim the direction from the pie's centre.
            // Within 24 dp of its start the finger chooses nothing: a tap that slips, or a way back.
            boolean pushed = Math.hypot(pieX - pieStartX, pieY - pieStartY) > 24 * dp;
            next = Math.hypot(x - pieStartX, y - pieStartY) < 24 * dp ? -1 :
                pushed ? TouchLayout.sector(x - pieX, y - pieY, pieItems.length, pieR * .36f) :
                TouchLayout.sector(x - pieStartX, y - pieStartY, pieItems.length, 24 * dp);
        }
        if (next < 0) next = -1;
        if (next != pieSelected) {
            pieSelected = next;
            if (next >= 0) haptic(HapticFeedbackConstants.CLOCK_TICK);
        }
    }
    private void pieUp(float x, float y) {
        pieMove(x, y);
        if (!pieSticky && !pieDragged) {
            // A tap keeps the pie open for a second tap on an item.
            pieSticky = true; pieId = -1; pieSelected = -1; invalidate(); return;
        }
        int selected = pieSelected;
        boolean center = pieSticky && TouchLayout.pieHit(x, y, pieX, pieY, pieR * .36f, pieR, pieItems.length) == TouchLayout.CENTER;
        if (selected >= 0 || center || !pieSticky) {
            int item = selected >= 0 ? pieItems[selected] : 0;
            closePie();
            if (item != 0) pieSelect(item);
        } else { pieId = -1; pieSelected = -1; }
        invalidate();
    }
    private void pieSelect(int item) {
        haptic(HapticFeedbackConstants.VIRTUAL_KEY);
        if (item == SETTINGS) { release(); host.portSettings(); return; }
        if (item == EDITOR) { release(); host.editLayout(); return; }
        if (item == SCREENSHOT) { ScreenshotCapture.request(); return; }
        if (item == TouchInput.SCOPE) {
            Log.i("PreyPort", "PREY_TOUCH_SCOPE toggle_scope key=" + scopeBinding);
            GameActivity.nativePulseBinding(scopeBinding, buttons, 0);
        } else if (item == TouchInput.INVENTORY || item == TouchInput.MAP) {
            pulseAction(item, () -> { release(); host.menu(); });
        } else pulseAction(item, null);
    }
    private void drawPie(Canvas canvas) {
        int n = pieItems.length;
        if (n == 0) return;
        float r = pieR, inner = r * .36f, sweep = 360f / n;
        paint.setStyle(Paint.Style.FILL); paint.setColor(0xE8101317); canvas.drawCircle(pieX, pieY, r, paint);
        if (pieSelected >= 0) {
            paint.setColor(0xF0000000 | (ACCENT & 0xFFFFFF));
            canvas.drawArc(pieX - r, pieY - r, pieX + r, pieY + r, -90 - sweep * .5f + pieSelected * sweep, sweep, true, paint);
        }
        paint.setStyle(Paint.Style.STROKE); paint.setStrokeWidth(1.5f * dp); paint.setColor(0x40FFFFFF);
        for (int i = 0; i < n; ++i) {
            double a = Math.toRadians(-90 - sweep * .5f + i * sweep);
            canvas.drawLine(pieX + (float)Math.cos(a) * inner, pieY + (float)Math.sin(a) * inner,
                pieX + (float)Math.cos(a) * r, pieY + (float)Math.sin(a) * r, paint);
        }
        canvas.drawCircle(pieX, pieY, r - .75f * dp, paint);
        paint.setStyle(Paint.Style.FILL); paint.setColor(0xF5181C22); canvas.drawCircle(pieX, pieY, inner, paint);
        float ring = pieRing(), caption = pieCaptionWidth(n);
        for (int i = 0; i < n; ++i) {
            double a = TouchLayout.sectorAngle(i, n);
            float ix = pieX + (float)Math.sin(a) * ring, iy = pieY - (float)Math.cos(a) * ring;
            int ink = i == pieSelected ? 0xFF101317 : 0xFFFFFFFF;
            int icon = pieIcon(pieItems[i]);
            if (icon != 0) {
                TouchIcons.draw(canvas, paint, icon, ix, iy - 8 * dp, 24 * dp, ink);
                drawText(canvas, pieLabel(pieItems[i], false), ix, iy + 14 * dp, 11 * dp, caption, ink);
            } else drawText(canvas, pieLabel(pieItems[i], false), ix, iy, 24 * dp, caption, ink);
        }
        // The centre shows what a release does; the full name sits in a pill clear of the pie.
        int selected = pieSelected >= 0 ? pieItems[pieSelected] : 0, centreIcon = selected != 0 ? pieIcon(selected) : TouchIcons.CLOSE;
        if (centreIcon != 0) TouchIcons.draw(canvas, paint, centreIcon, pieX, pieY, Math.min(30 * dp, inner * 1.1f), selected != 0 ? ACCENT : 0xB0FFFFFF);
        else drawText(canvas, pieLabel(selected, false), pieX, pieY, 24 * dp, inner * 1.6f, ACCENT);
        String title = selected != 0 ? pieLabel(selected, true) : pieHint != null ? pieHint :
            pieKind == PIE_SLOTS ? text("Choose a quick slot", "Выберите быстрый слот") : text("Choose an action", "Выберите действие");
        paint.setTextSize(14 * dp);
        float titleWidth = Math.min(paint.measureText(title), pieTitleWidth());
        float ty = pieY - r - safe.top >= 40 * dp ? pieY - r - 22 * dp : pieY + r + 22 * dp;
        float[] pill = {pieX - titleWidth * .5f - 16 * dp, ty - 16 * dp, pieX + titleWidth * .5f + 16 * dp, ty + 16 * dp};
        paint.setStyle(Paint.Style.FILL); paint.setColor(0xE8101317);
        canvas.drawRoundRect(pill[0], pill[1], pill[2], pill[3], 16 * dp, 16 * dp, paint);
        drawText(canvas, title, pieX, ty, 14 * dp, pieTitleWidth(), selected != 0 ? ACCENT : 0xFFFFFFFF);
    }
    private float pieTitleWidth() { return Math.min(pieR * 2.4f, width() - 32 * dp); }

    // ----------------------------------------------------------------- hints
    private void offer(int kind, String english, String russian) {
        long now = SystemClock.uptimeMillis();
        if ((hintsSeen & kind) != 0 || (hintText != null && now < hintUntil)) return;
        hintText = text(english, russian); hintUntil = now + HINT_MS;
        postInvalidateDelayed(HINT_MS + 50); invalidate();
        markHint(kind);
    }
    private void markHint(int kind) {
        hintsSeen |= kind;
        if (output) host.settings().edit().putInt("touchHints", hintsSeen).apply();
    }
    private void offerHint() {
        if (!playing || editing) return;
        offer(HINT_LOOK, "Drag on the right to look · hold Fire and drag to aim while shooting",
            "Ведите пальцем справа — обзор · держите «Огонь» и ведите — стрельба с прицеливанием");
    }

    // ---------------------------------------------------------------- editor
    private boolean editTouch(MotionEvent event) {
        int action = event.getActionMasked(), index = event.getActionIndex(), id = event.getPointerId(index);
        float x = event.getX(index), y = event.getY(index);
        if (layoutDirty) buildLayout();
        if (action == MotionEvent.ACTION_DOWN || action == MotionEvent.ACTION_POINTER_DOWN) {
            if (editId >= 0 && pinchId < 0 && editControl >= 0) {
                int first = event.findPointerIndex(editId);
                if (first >= 0) {
                    pinchSpan = (float)Math.hypot(x - event.getX(first), y - event.getY(first));
                    pinchSize = editSize(); pinchId = id;
                }
            } else if (editId < 0) {
                int control = hit(x, y);
                if (control >= 0) {
                    editId = id; editControl = control; editDX = controlX[control] - x; editDY = controlY[control] - y;
                    editorChanged(); haptic(HapticFeedbackConstants.VIRTUAL_KEY);
                }
            }
        } else if (action == MotionEvent.ACTION_MOVE) {
            int pointer = editId < 0 ? -1 : event.findPointerIndex(editId);
            int second = pinchId < 0 ? -1 : event.findPointerIndex(pinchId);
            if (pointer >= 0 && second >= 0 && pinchSpan > 1) {
                editSize(pinchSize * (float)Math.hypot(event.getX(second) - event.getX(pointer), event.getY(second) - event.getY(pointer)) / pinchSpan);
                editorChanged();
            } else if (pointer >= 0) dragTo(editControl, event.getX(pointer) + editDX, event.getY(pointer) + editDY);
        } else if (action == MotionEvent.ACTION_UP || action == MotionEvent.ACTION_POINTER_UP) {
            if (id == pinchId) pinchId = -1;
            if (id == editId) { editId = pinchId = -1; layoutDirty = true; }
        }
        invalidate();
        return true;
    }
    private void dragTo(int control, float x, float y) {
        if (control < 0) return;
        float nx = clamp((x - safe.left) / width(), 0, 1), ny = clamp((y - safe.top) / height(), 0, 1);
        customX[control] = leftHanded && TouchLayout.mirrored(control) ? 1 - nx : nx; customY[control] = ny;
        layoutDirty = true;
    }

    // ------------------------------------------------------------------ gyro
    private void updateGyro() {
        if (input == null) return;
        boolean active = output && focused && isShown() && playing && !choosing && !hacking && !wheelMode && !editing && !pieOpen && (gyroMode == GYRO_ALWAYS ||
            (gyroMode == GYRO_FIRING && (input.held() & (TouchInput.FIRE | TouchInput.ALT)) != 0));
        if (active != gyroActive) { sensorTime = 0; gyroActive = active; }
        if (active && gyro != null && !gyroListening) gyroListening = sensors.registerListener(this, gyro, SensorManager.SENSOR_DELAY_GAME);
        else if (!active) stopGyro();
    }
    private void stopGyro() {
        if (gyroListening && sensors != null) sensors.unregisterListener(this);
        gyroListening = false; sensorTime = 0;
    }
    @Override protected void onVisibilityChanged(View changed, int visibility) {
        super.onVisibilityChanged(changed, visibility);
        if (output && visibility != View.VISIBLE) nativeContact(false);
        updateGyro();
    }
    @Override public void onAccuracyChanged(Sensor sensor, int accuracy) { }
    @Override public void onSensorChanged(SensorEvent event) {
        if (!gyroActive || event.sensor.getType() != Sensor.TYPE_GYROSCOPE) { sensorTime = 0; return; }
        Display display = getDisplay();
        int rotation = display == null ? Surface.ROTATION_0 : display.getRotation();
        long previous = sensorTime;
        sensorTime = event.timestamp;
        if (rotation != sensorRotation) { sensorRotation = rotation; return; }
        double dt = (event.timestamp - previous) * 1e-9;
        if (previous == 0 || dt <= 0 || dt > .1) return;
        float pitchRate, yawRate;
        switch (rotation) {
        case Surface.ROTATION_90: pitchRate = event.values[1]; yawRate = -event.values[0]; break;
        case Surface.ROTATION_180: pitchRate = -event.values[0]; yawRate = -event.values[1]; break;
        case Surface.ROTATION_270: pitchRate = -event.values[1]; yawRate = event.values[0]; break;
        default: pitchRate = event.values[0]; yawRate = event.values[1];
        }
        // Counts per degree, independent of the render rate.
        input.relativeLook(gyroDelta(yawRate, dt) * 10 * gyroSensitivity, gyroDelta(pitchRate, dt) * 10 * gyroSensitivity);
    }
    static float gyroDelta(float rate, double dt) {
        if (!Float.isFinite(rate) || dt <= 0 || dt > .1) return 0;
        float degrees = (float)(rate * 180 / Math.PI * dt), dead = (float)(.4 * dt);
        return Math.copySign(Math.min(25, Math.max(0, Math.abs(degrees) - dead)), degrees);
    }

    // --------------------------------------------------------- accessibility
    private static final int NODE_PIE = 100, NODE_PIE_CENTER = 120;
    private String nodeLabel(int id) {
        int hack = hackIndex(id);
        if (hack >= 0) return hackLabel(hack);
        if (id == NODE_PIE_CENTER) return text("Close", "Закрыть");
        if (id >= NODE_PIE) return pieLabel(pieItems[id - NODE_PIE], true);
        if (wheelMode) return wheelLabel(wheelIndex(id));
        return editing ? editLabel(id) : accessibilityLabel(id);
    }
    private boolean nodeValid(int id) {
        if (layoutDirty) buildLayout();
        if (pieOpen) return id == NODE_PIE_CENTER || (id >= NODE_PIE && id < NODE_PIE + pieItems.length);
        return id >= 0 && id < TouchLayout.COUNT && shown[id];
    }
    private Rect nodeBounds(int id) {
        float x, y, r;
        if (id == NODE_PIE_CENTER) { x = pieX; y = pieY; r = pieR * .36f; }
        else if (id >= NODE_PIE) {
            double a = TouchLayout.sectorAngle(id - NODE_PIE, pieItems.length);
            x = pieX + (float)Math.sin(a) * pieRing(); y = pieY - (float)Math.cos(a) * pieRing(); r = 24 * dp;
        } else { x = controlX[id]; y = controlY[id]; r = controlR[id]; }
        return new Rect((int)(x - r), (int)(y - r), (int)(x + r), (int)(y + r));
    }
    private void accessibilityClick(int id) {
        int hack = hackIndex(id);
        if (hack >= 0) { hackPress(hack); return; }
        if (editing && id >= 0 && id < TouchLayout.COUNT) { editSelect(id); editorChanged(); return; }
        if (wheelMode) { wheelClick(wheelIndex(id)); return; }
        if (id == NODE_PIE_CENTER) closePie();
        else if (id >= NODE_PIE) { int item = pieItems[id - NODE_PIE]; closePie(); pieSelect(item); }
        else {
            int a = action(id);
            if (a == MORE || a == WEAPON) { openPie(-1, controlX[id], controlY[id], a == MORE ? PIE_ACTIONS : PIE_SLOTS, id); pieSticky = true; }
            else if (a == TouchInput.PAUSE) {
                Log.i("PreyPort", "PREY_TOUCH_PAUSE accessibility");
                release(); host.pause();
            }
            else if (a == TouchInput.WHEEL) switchWeapon(weaponTap);
            else if (a == PREVIOUS || a == NEXT) switchWeapon(a == PREVIOUS ? WeaponGesture.PREVIOUS : WeaponGesture.NEXT);
            else if (a == TouchInput.SPRINT) input.toggle(TouchInput.SPRINT);
            else if (a == SCREENSHOT) ScreenshotCapture.request();
            else if (a > 0) pulseAction(a, null);
        }
        invalidate();
    }
    private int nodeAt(float x, float y) {
        if (pieOpen) {
            int hit = TouchLayout.pieHit(x, y, pieX, pieY, pieR * .36f, pieR, pieItems.length);
            return hit == TouchLayout.CENTER ? NODE_PIE_CENTER : hit >= 0 ? NODE_PIE + hit : -1;
        }
        return hit(x, y);
    }
    private void accessibilityEvent(int id, int type) {
        if (id < 0 || getParent() == null || !nodeValid(id)) return;
        AccessibilityEvent event = AccessibilityEvent.obtain(type);
        event.setSource(this, id); event.setPackageName(getContext().getPackageName());
        event.setContentDescription(nodeLabel(id)); getParent().requestSendAccessibilityEvent(this, event);
    }
    @Override public boolean dispatchHoverEvent(MotionEvent event) {
        AccessibilityManager manager = (AccessibilityManager)getContext().getSystemService(Context.ACCESSIBILITY_SERVICE);
        if (manager != null && manager.isTouchExplorationEnabled()) {
            int next = event.getActionMasked() == MotionEvent.ACTION_HOVER_EXIT ? -1 : nodeAt(event.getX(), event.getY());
            if (next != hovered) {
                accessibilityEvent(hovered, AccessibilityEvent.TYPE_VIEW_HOVER_EXIT); hovered = next;
                accessibilityEvent(hovered, AccessibilityEvent.TYPE_VIEW_HOVER_ENTER);
            }
            return next >= 0;
        }
        return super.dispatchHoverEvent(event);
    }
    private final AccessibilityNodeProvider accessibility = new AccessibilityNodeProvider() {
        @Override public AccessibilityNodeInfo createAccessibilityNodeInfo(int id) {
            if (layoutDirty) buildLayout();
            if (id == View.NO_ID) {
                AccessibilityNodeInfo info = AccessibilityNodeInfo.obtain(TouchControls.this); onInitializeAccessibilityNodeInfo(info);
                if (pieOpen) {
                    for (int i = 0; i < pieItems.length; ++i) info.addChild(TouchControls.this, NODE_PIE + i);
                    info.addChild(TouchControls.this, NODE_PIE_CENTER);
                } else {
                    for (int i = 0; i < TouchLayout.COUNT; ++i) if (shown[i]) info.addChild(TouchControls.this, i);
                }
                return info;
            }
            if (!nodeValid(id)) return null;
            AccessibilityNodeInfo info = AccessibilityNodeInfo.obtain(); info.setSource(TouchControls.this, id); info.setParent(TouchControls.this);
            info.setPackageName(getContext().getPackageName()); info.setClassName("android.widget.Button");
            String name = nodeLabel(id);
            info.setText(name); info.setContentDescription(name); info.setEnabled(true); info.setFocusable(true);
            info.setAccessibilityFocused(accessibilityFocus == id);
            info.setClickable(true); info.setVisibleToUser(isShown());
            Rect bounds = nodeBounds(id); info.setBoundsInParent(bounds);
            int[] location = new int[2]; getLocationOnScreen(location); bounds.offset(location[0], location[1]); info.setBoundsInScreen(bounds);
            info.addAction(AccessibilityNodeInfo.ACTION_CLICK); info.addAction(AccessibilityNodeInfo.ACTION_ACCESSIBILITY_FOCUS);
            if (id == TouchLayout.WEAPON && holdWheel && !editing) {
                info.setLongClickable(true);
                info.addAction(AccessibilityNodeInfo.ACTION_LONG_CLICK);
            }
            info.addAction(AccessibilityNodeInfo.ACTION_CLEAR_ACCESSIBILITY_FOCUS);
            return info;
        }
        @Override public boolean performAction(int id, int action, Bundle args) {
            if (!nodeValid(id)) return false;
            if (action == AccessibilityNodeInfo.ACTION_CLICK) { accessibilityClick(id); return true; }
            if (action == AccessibilityNodeInfo.ACTION_LONG_CLICK && id == TouchLayout.WEAPON && holdWheel && !editing) {
                clearWeapon();
                cancelOnOpenUntil = 0;
                input.restrictContacts(0, true);
                input.toggle(TouchInput.WHEEL);
                updateWheel();
                return true;
            }
            if (action == AccessibilityNodeInfo.ACTION_ACCESSIBILITY_FOCUS || action == AccessibilityNodeInfo.ACTION_CLEAR_ACCESSIBILITY_FOCUS) {
                accessibilityFocus = action == AccessibilityNodeInfo.ACTION_ACCESSIBILITY_FOCUS ? id : -1;
                accessibilityEvent(id, action == AccessibilityNodeInfo.ACTION_ACCESSIBILITY_FOCUS ?
                    AccessibilityEvent.TYPE_VIEW_ACCESSIBILITY_FOCUSED : AccessibilityEvent.TYPE_VIEW_ACCESSIBILITY_FOCUS_CLEARED);
                return true;
            }
            return false;
        }
    };
    @Override public AccessibilityNodeProvider getAccessibilityNodeProvider() { return accessibility; }
}
