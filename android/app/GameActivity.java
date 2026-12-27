package com.prey.staticrecomp;

import android.app.AlertDialog;
import android.app.NativeActivity;
import com.prey.staticrecomp.launcher.PortPreferences;
import android.graphics.PixelFormat;
import android.hardware.Sensor;
import android.hardware.SensorEvent;
import android.hardware.SensorEventListener;
import android.hardware.SensorManager;
import android.hardware.input.InputManager;
import android.view.Surface;
import android.system.Os;
import android.os.Build;
import android.os.Bundle;
import android.util.Log;
import android.view.Gravity;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import android.view.WindowManager;
import android.app.Dialog;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.StateListDrawable;
import android.widget.CheckBox;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;
import java.io.ByteArrayOutputStream;
import java.io.InputStream;
import org.json.JSONArray;
import org.json.JSONObject;
import android.window.OnBackInvokedDispatcher;

import com.prey.staticrecomp.launcher.Launch;
import com.prey.staticrecomp.launcher.PreyLauncherChoices;

/**
 * The game's activity. The launcher base (com.prey.staticrecomp.launcher) is the home-screen
 * entry and starts this activity with the chosen renderer and the game folder; Launch.attach puts
 * them into the process environment (PORT_RENDERER, PORT_PART_GAME, PORT_TURNIP_DRIVER, ...)
 * before NativeActivity loads libprey_common.so. Started without the launcher (am start), the
 * native defaults apply.
 */
public final class GameActivity extends NativeActivity implements Launch.ArchiveWorker {
    // NativeActivity opens the library for ANativeActivity_onCreate via dlopen.
    // ART must load the same DSO through this class loader to resolve Java natives.
    static { System.loadLibrary("prey_common"); }

    private Launch launch;
    private String launchRenderScale;
    private String launchUiResolution;
    private TouchControls touch;
    private com.prey.staticrecomp.launcher.FpsOverlay fps;
    private android.widget.FrameLayout fpsPanel;
    private ShaderProgress shaderProgress;
    private AudioRoutes audioRoutes;
    private int fpsLevel;
    private WindowManager.LayoutParams touchWindow;
    /** Dialogs of the port (settings, layout editor) keep the touch controls hidden while open. */
    private int portDialogs;
    private boolean gameplayActive;
    private boolean gamepadConnected;
    private boolean gamepadPrompted;
    private boolean gamepadListenerRegistered;
    private AlertDialog gamepadDialog;
    private final InputManager.InputDeviceListener gamepadListener = new InputManager.InputDeviceListener() {
        @Override public void onInputDeviceAdded(int deviceId) { refreshGamepadState(); }
        @Override public void onInputDeviceRemoved(int deviceId) { refreshGamepadState(); }
        @Override public void onInputDeviceChanged(int deviceId) { refreshGamepadState(); }
    };
    private int uiModeSeen = -2;
    private long uiModeSince;
    private final android.os.Handler uiHandler = new android.os.Handler(android.os.Looper.getMainLooper());
    /** Follows the game: the touch controls show while the game hides its cursor (play) and hide
     *  in every screen with a pointer (menus, inventory, map, dialogs, loading). */
    private final Runnable uiModePoll = new Runnable() {
        @Override public void run() {
            if (touch == null || isFinishing() || isDestroyed()) return;
            int mode = nativeUiMode();
            nativeEditionMainMenu(); // Ask the game thread to refresh the loaded-level guard.
            long now = android.os.SystemClock.uptimeMillis();
            if (mode != uiModeSeen) {
                if (uiModeSeen == 1 && mode == 0) {
                    sensorRotation = -1;
                    tiltX = tiltY = 0;
                    nativeMenuTilt(0);
                }
                uiModeSeen = mode;
                uiModeSince = now;
            }
            // A mode must hold for 120 ms: the game briefly toggles its cursor while screens change.
            boolean wheel = readWheelOpen();
            boolean modal = nativeTouchModal();
            boolean choice = touch.setChoiceState(nativeChoiceState(), mode == 1);
            boolean hacking = touch.setHackState(modal ? "0|" : nativeHackState());
            touch.setGameState(readCapabilityMask(), wheel, nativeTouchContext());
            // A tutorial card owns the pointer even if the underlying weapon wheel is still open.
            boolean tutorial = mode == 2;
            showSplitControls(mode == 0 && splitAvailable());
            boolean want = (choice || (!modal && !tutorial && (hacking || mode == 1 || wheel || (gameplay() && touch.wheelHeld())))) && portDialogs == 0;
            if (want != gameplay() && (now - uiModeSince >= 120 || portDialogs > 0 || tutorial || modal)) setGameplay(want);
            maybePromptGamepad(mode, now);
            updateMenuSensor();
            if (shaderProgress != null) shaderProgress.update(resumed && hasWindowFocus() && mode <= 0 && !want && portDialogs == 0);
            if (++pointerChecks % 20 == 0) updatePointerCapture();
            uiHandler.postDelayed(this, 50);
        }
    };
    private boolean russian;
    private AlertDialog mooncrashDialog;
    private TouchLayoutEditor layoutEditor;
    static native void submitInput(int key, boolean down, float dx, float dy, int buttons);
    /** Also called synchronously after a real touch DOWN restores touch ownership. */
    static boolean refreshTouchChoice(TouchControls controls) {
        return controls.setChoiceState(nativeChoiceState(), nativeUiMode() == 1);
    }
    /** The newest intervals between presented frames in microseconds, oldest first; returns how many
     *  intervals were recorded so far (frames presented minus one). */
    static native long nativeFrameTimes(int[] intervalsUs);
    static native int nativeBottleneck();
    private String bottleneckLine() {
        switch (nativeBottleneck()) {
        case 1: return "CPU-bound (estimate)";
        case 2: return "GPU-bound (estimate)";
        case 3: return "Balanced / frame cap (estimate)";
        default: return null;
        }
    }
    /** Stops or resumes the game's AAudio output while the activity is in the background. */
    static native void nativeAudioPaused(boolean paused);
    /** 1 the game is in play (cursor hidden), 0 a screen with a pointer, -1 not known yet. */
    static native int nativeUiMode();
    static native int nativeTouchContext();
    static native int nativeDefaultRenderScale(long pixels);
    private static native int nativeDefaultGraphicsSpec();
    private static native String nativeProfileName();
    /** -1 unknown. Available action bits, low to high: fire, psi, reload, weapon wheel/slots,
     *  psychoscope, flashlight, medkit, psi hypo, food and suit repair. Zero means known empty. */
    static native int nativeCapabilityMask();
    static native boolean nativeWheelOpen();
    static native boolean nativeConfirmWheel();
    static native boolean nativeCancelWheel();
    static native boolean nativeWheelConfirmPending();
    static native int nativeTapWheelItem(int x, int y);
    static native int nativeWeaponBinding(String action, int fallback);
    static native void nativePulseBinding(int binding, int buttons, int cycleDirection);
    private static native void nativePortSettings(boolean centered, int uiPercent, int shadows,
            boolean cheats, boolean russian);
    private static native void nativeMenuTilt(int xy);
    private static native int nativeCheatChoices();
    private static native boolean nativeQueueCheat(int id);

    private void publishPortSettings() {
        nativePortSettings(getCrosshairCentered(), getUiScalePercent(), getShadowMode(), getCheatsEnabled(),
                russian);
        menuTiltEnabled = getMenuTiltByGyro();
    }

    private boolean resumed, menuTiltEnabled, sensorRequested;
    private SensorManager menuSensors;
    private int sensorRotation = -1;
    private final float[] rotationMatrix = new float[9], landscape = new float[9], neutral = new float[9];
    private final float[] angles = new float[3];
    private float tiltX, tiltY;
    private static final float MENU_TILT_GAIN = 4.8f;
    private final SensorEventListener menuListener = new SensorEventListener() {
        @Override public void onAccuracyChanged(Sensor sensor, int accuracy) { }
        @Override public void onSensorChanged(SensorEvent event) {
            if (!sensorRequested) return;
            SensorManager.getRotationMatrixFromVector(rotationMatrix, event.values);
            int rotation = getWindowManager().getDefaultDisplay().getRotation();
            int x = SensorManager.AXIS_X, y = SensorManager.AXIS_Y;
            if (rotation == Surface.ROTATION_90) { x = SensorManager.AXIS_Y; y = SensorManager.AXIS_MINUS_X; }
            else if (rotation == Surface.ROTATION_180) { x = SensorManager.AXIS_MINUS_X; y = SensorManager.AXIS_MINUS_Y; }
            else if (rotation == Surface.ROTATION_270) { x = SensorManager.AXIS_MINUS_Y; y = SensorManager.AXIS_X; }
            if (!SensorManager.remapCoordinateSystem(rotationMatrix, x, y, landscape)) return;
            if (rotation != sensorRotation) {
                System.arraycopy(landscape, 0, neutral, 0, neutral.length);
                sensorRotation = rotation;
                tiltX = tiltY = 0;
                Log.i("PreyPort", "PREY_MENU_TILT recentered rotation=" + rotation);
            }
            SensorManager.getAngleChange(angles, landscape, neutral);
            tiltX += .24f * (Math.max(-1f, Math.min(1f, angles[2] * MENU_TILT_GAIN)) - tiltX);
            tiltY += .24f * (Math.max(-1f, Math.min(1f, angles[1] * MENU_TILT_GAIN)) - tiltY);
            nativeMenuTilt((1024 + Math.round(1000 * tiltX)) | ((1024 + Math.round(1000 * tiltY)) << 11));
        }
    };

    private void updateMenuSensor() {
        boolean want = resumed && menuTiltEnabled && uiModeSeen == 0 && portDialogs == 0 &&
                hasWindowFocus() && !gameplay();
        if (want == sensorRequested) return;
        sensorRequested = want;
        sensorRotation = -1;
        nativeMenuTilt(0);
        if (!want) {
            if (menuSensors != null) menuSensors.unregisterListener(menuListener);
            return;
        }
        menuSensors = getSystemService(SensorManager.class);
        if (menuSensors == null) return;
        Sensor sensor = menuSensors.getDefaultSensor(Sensor.TYPE_GAME_ROTATION_VECTOR);
        if (sensor == null) sensor = menuSensors.getDefaultSensor(Sensor.TYPE_ROTATION_VECTOR);
        boolean active = sensor != null && menuSensors.registerListener(menuListener, sensor, SensorManager.SENSOR_DELAY_GAME);
        Log.i("PreyPort", "PREY_MENU_TILT sensor=" + active);
    }

    private boolean capabilityBridge = true, wheelBridge = true;
    private int readCapabilityMask() {
        if (capabilityBridge) try { return nativeCapabilityMask(); }
        catch (UnsatisfiedLinkError absent) {
            capabilityBridge = false;
            Log.i("PreyPort", "PREY_TOUCH_CAPS bridge=absent mask=-1");
        }
        return -1;
    }
    private boolean readWheelOpen() {
        if (wheelBridge) try { return nativeWheelOpen(); }
        catch (UnsatisfiedLinkError absent) {
            wheelBridge = false;
            Log.i("PreyPort", "PREY_TOUCH_WHEEL bridge=absent");
        }
        return false;
    }
    /** The virtual XInput pad that receives the game's force feedback without a real gamepad. */
    static native void nativeVirtualGamepad(boolean on);
    /** The key the player's profile binds to a Prey action (actionmaps.xml), or the fallback. */
    static native int nativeActionKey(String action, int fallback);
    static native String nativeHackState();
    static native String nativeChoiceState();
    static native boolean nativeGameRussian();
    static native void nativeChoiceAction(int choice, boolean confirm);
    static native boolean nativeTouchModal();
    static native int nativeHackPadKey(String action, int fallback);
    static native void nativeHackPadDisconnected();
    private static native void nativePadFocus(boolean focused);

    /* ------------------------------------------------------------ vibration */
    private android.os.Vibrator phoneVibrator;
    /** "Vibration strength" when the player has not set it: half of the game's motor amplitudes. */
    private static final int VIBRATION_STRENGTH_DEFAULT = 50;
    private int rumbleAmplitude;

    /** The game's controller force feedback (app.c rumble thread): XInput motor speeds 0..65535.
     *  Plays on the phone (port setting phoneVibration) and on every gamepad with motors. */
    public void onRumble(int strong, int weak) {
        float level = Math.max(strong / 65535f, weak / 65535f * .6f);
        // Port setting "Vibration strength" (10..200 %, default 50 %): the motor scale of the game's amplitudes.
        float strength = Math.max(10, Math.min(200, prefInt(portPrefs(), "vibrationStrength", VIBRATION_STRENGTH_DEFAULT))) / 100f;
        int amplitude = level <= 0 ? 0 : Math.max(1, Math.min(255, Math.round(level * strength * 255)));
        boolean phone = portPrefs().getBoolean("phoneVibration", true);
        try {
            if (phoneVibrator == null) {
                android.os.VibratorManager manager = getSystemService(android.os.VibratorManager.class);
                phoneVibrator = manager != null ? manager.getDefaultVibrator() : null;
            }
            int wanted = phone ? amplitude : 0;
            if (phoneVibrator != null && phoneVibrator.hasVibrator() && wanted != rumbleAmplitude) {
                if (wanted == 0) phoneVibrator.cancel();
                else phoneVibrator.vibrate(android.os.VibrationEffect.createOneShot(10000,
                        phoneVibrator.hasAmplitudeControl() ? Math.max(1, wanted) : android.os.VibrationEffect.DEFAULT_AMPLITUDE));
                rumbleAmplitude = wanted;
            }
            for (int id : android.view.InputDevice.getDeviceIds()) {
                android.view.InputDevice device = android.view.InputDevice.getDevice(id);
                if (device == null || (device.getSources() & android.view.InputDevice.SOURCE_GAMEPAD) != android.view.InputDevice.SOURCE_GAMEPAD) continue;
                android.os.Vibrator pad = device.getVibratorManager().getDefaultVibrator();
                if (pad == null || !pad.hasVibrator()) continue;
                if (amplitude == 0) pad.cancel();
                else pad.vibrate(android.os.VibrationEffect.createOneShot(10000,
                        pad.hasAmplitudeControl() ? Math.max(1, amplitude) : android.os.VibrationEffect.DEFAULT_AMPLITUDE));
            }
        } catch (RuntimeException error) {
            Log.w("PreyPort", "rumble", error);
        }
    }

    static void press(int key) {
        submitInput(key, true, 0, 0, 0);
        submitInput(key, false, 0, 0, 0);
    }

    /** PERF-PLAN 2.4: the display mode whose refresh rate is a multiple of the frame limit (rdvk
     *  present.cpp paces to PORT_OPTION_FPS_LIMIT): 120 Hz for 60 and 40, 90 Hz for 45, 60 Hz for 30.
     *  The native ANativeWindow_setFrameRate vote alone left this phone at 60 Hz (2026-11-21), so the
     *  window also names the mode.  debug.prey.fpslimit overrides the launcher option, as in app.c. */
    private void preferRefreshRate() {
        try {
            String prop = (String) Class.forName("android.os.SystemProperties").getMethod("get", String.class)
                .invoke(null, "debug.prey.fpslimit");
            String option = Os.getenv("PORT_OPTION_FPS_LIMIT");
            int limit = 60;
            if (prop != null && !prop.isEmpty()) limit = Integer.parseInt(prop.trim());
            else if (option != null && !option.isEmpty()) limit = Integer.parseInt(option.trim());
            android.view.Display display = getWindowManager().getDefaultDisplay();
            android.view.Display.Mode current = display.getMode(), best = null;
            java.util.ArrayList<android.view.Display.Mode> modes = new java.util.ArrayList<>();
            for (android.view.Display.Mode m : display.getSupportedModes()) {
                if (m.getPhysicalWidth() != current.getPhysicalWidth() || m.getPhysicalHeight() != current.getPhysicalHeight()) continue;
                modes.add(m);
            }
            float[] rates = new float[modes.size()];
            for (int i = 0; i < rates.length; ++i) rates[i] = modes.get(i).getRefreshRate();
            int index = com.prey.staticrecomp.launcher.FrameRates.best(rates, limit);
            if (index < 0) return;
            best = modes.get(index);
            setPortEnv("PREY_DISPLAY_HZ", Float.toString(best.getRefreshRate()));
            setPortEnv("PREY_PREFERRED_HZ", Float.toString(best.getRefreshRate()));
            WindowManager.LayoutParams attrs = getWindow().getAttributes();
            attrs.preferredDisplayModeId = best.getModeId();
            attrs.preferredRefreshRate = best.getRefreshRate();
            getWindow().setAttributes(attrs);
            Log.i("PreyPort", "PREY_DISPLAY_MODE limit=" + limit + " mode=" + best.getModeId() + " hz=" + best.getRefreshRate());
        } catch (Exception | LinkageError e) {
            Log.w("PreyPort", "PREY_DISPLAY_MODE failed", e);
        }
    }

    @Override protected void onCreate(Bundle state) {
        setVolumeControlStream(android.media.AudioManager.STREAM_MUSIC);
        if (getWindowManager().getDefaultDisplay() != null)
            setPortEnv("PREY_DISPLAY_HZ", Float.toString(getWindowManager().getDefaultDisplay().getRefreshRate()));
        graphics = new PortPreferences("prey-port");
        touchLayout = new PortPreferences("prey-touch-layout");
        try {
            launch = Launch.attach(this);
            launch.starting();
        } catch (RuntimeException error) {
            Log.w("PreyPort", "launcher state unavailable", error);
            launch = null;
            Launch.reopen(this);   // back from the recent apps after the process ended; a tool's start goes on
        }
        /* The archive the launcher checked cannot be opened here (access withdrawn, storage removed): without it
         * the game would look for its files in an empty folder and end without a word. */
        if (launch != null && launch.archiveProblem() != null) launch.refused(launch.archiveProblem());
        activeEdition = Launch.option(this, "edition");
        // A release APK unpacks this edition's library (assets/native xz) while the activity starts.
        GameLibrary.prefetch(this, activeEdition);
        russian = "ru".equals(Launch.language(this));
        launchRenderScale = launch != null ? launch.option("render_scale") : Os.getenv("PORT_OPTION_RENDER_SCALE");
        launchUiResolution = launch != null ? launch.option("ui_resolution") : Os.getenv("PORT_OPTION_UI_RESOLUTION");
        String selectedProfile = nativeProfileName();
        profileDirectory = com.prey.staticrecomp.launcher.PreyStorage.configureProfile(this, selectedProfile);
        setPortEnv("PREY_QA_PROFILE_SELECTED", "profile-qa".equals(selectedProfile) ? "1" : "0");
        publishBuildIdentity();
        prepareGraphicsPreset();
        // app.c turns the game's own force feedback option on in the profile when the phone vibrates.
        setPortEnv("PORT_PHONE_VIBRATION", portPrefs().getBoolean("phoneVibration", true) ? "1" : "0");
        publishPreorderEnv();
        setPortEnv("PORT_OPTION_RENDER_SCALE", Integer.toString(getRenderScalePercent()));
        setPortEnv("PORT_OPTION_UI_RESOLUTION", Integer.toString(getUiResolutionPercent()));
        setPortEnv("PORT_RESOLUTION_HEIGHT", Integer.toString(getResolutionHeight()));
        publishPortSettings();
        fpsLevel = startFpsLevel();
        preferRefreshRate();
        super.onCreate(state);
        getWindow().getDecorView().post(() -> {
            if (!isFinishing() && !isDestroyed() && touch == null) addTouchControls();
        });
        uiHandler.post(unpackPoll);
        audioRoutes = new AudioRoutes(this);
        nativeVirtualGamepad(portPrefs().getBoolean("phoneVibration", true));
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        preferRefreshRate();
        if (Build.VERSION.SDK_INT >= 33) {
            /* targetSdk 36+: Android 16 no longer sends KEYCODE_BACK or onBackPressed by default.
             * The back gesture must not close the running game; it is the game's own Back. */
            getOnBackInvokedDispatcher().registerOnBackInvokedCallback(
                OnBackInvokedDispatcher.PRIORITY_DEFAULT, this::gameBack);
        }
    }

    /** System back gesture: Backspace in pointer menus (the "Назад" prompt: closes context
     *  menus, popups and the inventory, also while a tutorial step locks the inventory key),
     *  Escape (pause) in play. Never finishes the activity. */
    private void gameBack() {
        boolean play = gameplay();
        if (splitAvailable() && nativeUiMode() == 0) {
            endSplit(KeyEvent.KEYCODE_ESCAPE);
            return;
        }
        Log.i("PreyPort", "PREY_BACK " + (play ? "pause" : "menu"));
        press(play ? KeyEvent.KEYCODE_ESCAPE : KeyEvent.KEYCODE_DEL);
    }

    /** The game thread opens its mount before bootstrap probes either edition. */
    public int prepareGameArchive(int unused) {
        return launch != null && launch.prepareArchives() ? 1 : 0;
    }

    /** Native code (app.c, prey_edition.c) on the game thread, before it opens the edition library:
     *  waits for this edition's unpack (GameLibrary) and returns the library's absolute path, "" when it
     *  is in lib/. Throws when the unpack failed (native STOP: a partial library is never opened). */
    public String gameLibrary(String edition) throws java.io.IOException {
        if (android.os.Looper.myLooper() == android.os.Looper.getMainLooper())
            throw new IllegalStateException("gameLibrary on the UI thread");
        try {
            return GameLibrary.await(this, edition);
        } catch (java.io.IOException | RuntimeException error) {
            Log.e("PreyPort", "PREY_UNPACK failed " + edition, error);
            unpackFailure = tr("Unpacking the game library failed:", "Ошибка распаковки библиотеки игры:") + " "
                + (error.getMessage() != null ? error.getMessage() : error.toString());
            throw error;
        }
    }

    private volatile String unpackFailure;

    private TextView unpackText;
    /** A simple progress line while the edition library is unpacked (first start of a build). */
    private final Runnable unpackPoll = new Runnable() {
        @Override public void run() {
            if (isFinishing() || isDestroyed()) return;
            long[] progress = GameLibrary.progress();
            if (progress != null && unpackText == null && fpsPanel != null) {
                unpackText = new TextView(GameActivity.this);
                unpackText.setTextSize(16);
                unpackText.setTextColor(0xffffffff);
                unpackText.setBackgroundColor(0xd0121619);
                unpackText.setPadding(dp(12), dp(8), dp(12), dp(8));
                fpsPanel.addView(unpackText, new android.widget.FrameLayout.LayoutParams(-2, -2, Gravity.CENTER));
            }
            if (unpackText != null) {
                if (progress != null) {
                    int percent = (int)(progress[0] * 100 / Math.max(1, progress[1]));
                    unpackText.setText(tr("Unpacking the game library", "Распаковка библиотеки игры") + " " + percent + "%");
                    unpackText.setVisibility(View.VISIBLE);
                } else {
                    unpackText.setVisibility(View.GONE);
                }
            }
            if (!GameLibrary.settled() || progress != null) uiHandler.postDelayed(this, 200);
            else if (unpackText != null) {
                fpsPanel.removeView(unpackText);
                unpackText = null;
            }
        }
    };

    /** Native code (app.c) calls this once, after the first presented frame. Any thread. */
    public void onFirstFrame() {
        runOnUiThread(() -> {
            if (launch != null) launch.firstFrame(null);
            if (!isFinishing() && touch == null) addTouchControls();
            Log.i("PreyPort", "PREY_FIRST_FRAME");
        });
    }

    /** Native code (app.c) when the selected renderer failed: it did not start (driver library missing or
     *  refused, wrong identity, instance/device/swapchain creation failed, a feature missing) or the GPU
     *  device was lost. The launcher's renderer failure policy: no switch here; the record, then the
     *  launcher offers the next renderer of its list. Any thread; it does not return. */
    public void onRendererFailed(String reason, boolean deviceLost) {
        Log.w("PreyPort", "PREY_RENDERER_FAILED lost=" + deviceLost + " " + reason);
        Launch.rendererFailed(this, reason, deviceLost);
    }

    /** Native code (bootstrap.c, fail) stopped before the first presented frame, when the player has seen only
     *  a black screen: the launcher opens and its card says why. Any thread; it does not return. */
    public void onStartFailed(String reason) {
        Log.w("PreyPort", "PREY_START_FAILED " + reason);
        if (launch != null && launch.archiveProblem() != null) reason = launch.archiveProblem();
        if (unpackFailure != null && "Unpacking the game library failed".equals(reason)) reason = unpackFailure;
        if (reason.startsWith("PreyDll hash"))
            reason = Launch.wrongVersion(this, ("whiplash".equals(activeEdition) ? "Whiplash/" : "") + "Binaries/Danielle/x64/Release/PreyDll.dll");
        if (launch != null) launch.refused(reason);
        else Launch.refused(this, reason);
    }

    /** The retail Mooncrash menu action is intercepted before it can restart the game. */
    public void onPreyUnavailable() { editionUnavailable(true); }
    public void onMooncrashUnavailable() { editionUnavailable(false); }
    private volatile boolean editionSwitchPending;
    private String activeEdition;
    private static native boolean nativeQuitForEdition();
    private static native int nativeEditionQuitResult();
    private static native int nativeCancelEditionQuit();
    private static native boolean nativeEditionMainMenu();
    private String deferredEdition;
    private java.util.function.BooleanSupplier applyEditionSettings;

    private boolean editionMenuAllowed() {
        if (nativeEditionMainMenu()) return true;
        android.widget.Toast.makeText(this, com.prey.staticrecomp.launcher.Texts.switchMainMenu(this), android.widget.Toast.LENGTH_LONG).show();
        return false;
    }

    private void editionUnavailable(boolean prey) {
        final String edition = prey ? "base" : "whiplash";
        runOnUiThread(() -> {
            if (!resumed) { deferredEdition = edition; return; }
            if (!editionMenuAllowed()) return;
            if (applyEditionSettings != null && !applyEditionSettings.getAsBoolean()) return;
            if (editionSwitchPending || isFinishing() || isDestroyed() || (mooncrashDialog != null && mooncrashDialog.isShowing())) return;
            mooncrashDialog = new AlertDialog.Builder(this)
                .setTitle(com.prey.staticrecomp.launcher.Texts.switchLabel(this, edition))
                .setMessage(com.prey.staticrecomp.launcher.Texts.switchPrompt(this, edition))
                .setPositiveButton(android.R.string.ok, (dialog, which) -> new Thread(() -> {
                    boolean installed = Launch.editionInstalled(this, edition);
                    runOnUiThread(() -> {
                        if (isFinishing() || isDestroyed()) return;
                        if (!resumed) { deferredEdition = edition; return; }
                        if (installed) switchEdition(edition);
                        else mooncrashDialog = new AlertDialog.Builder(this)
                            .setMessage(com.prey.staticrecomp.launcher.Texts.switchMissing(this, edition))
                            .setPositiveButton(android.R.string.ok, (d, w) -> switchEdition(edition))
                            .setNegativeButton(android.R.string.cancel, null).show();
                    });
                }, "edition-check").start())
                .setNegativeButton(android.R.string.cancel, null)
                .show();
        });
    }

    private void switchEdition(String edition) {
        if (editionSwitchPending) return;
        if (!resumed) { deferredEdition = edition; return; }
        if (!editionMenuAllowed()) return;
        try {
            if (!Launch.switchEdition(this, edition)) return;
            editionSwitchPending = true;
            final long deadline = android.os.SystemClock.elapsedRealtime() + 20000;
            uiHandler.post(new Runnable() {
                boolean queued;
                public void run() {
                    if (!queued && Launch.editionQuitAcknowledged(GameActivity.this)) {
                        if (!nativeQuitForEdition()) { rejectedEditionQuit(); return; }
                        queued = true;
                    }
                    if (queued) {
                        int result=nativeEditionQuitResult();
                        if(result==2){Launch.editionQuitResult(GameActivity.this,true);return;}
                        if(result<0){rejectedEditionQuit();return;}
                    }
                    if (android.os.SystemClock.elapsedRealtime() >= deadline || isDestroyed()) {
                        cancelEditionQuit(); return;
                    }
                    uiHandler.postDelayed(this, 100);
                }
            });
        } catch (RuntimeException error) { Log.e("PreyPort", "edition switch", error); }
    }

    private boolean cancelEditionQuit() {
        boolean accepted = nativeCancelEditionQuit() == 2;
        Launch.editionQuitResult(this, accepted);
        if (!accepted) editionSwitchPending = false;
        return accepted;
    }
    private void rejectedEditionQuit() {
        if (cancelEditionQuit()) return;
        if(resumed) android.widget.Toast.makeText(this, com.prey.staticrecomp.launcher.Texts.switchMainMenu(this), android.widget.Toast.LENGTH_LONG).show();
    }

    /** The game's Port settings row calls this from the native UI bridge. */
    public void onPortSettings() {
        runOnUiThread(() -> { if (!isFinishing() && !isDestroyed()) showPortSettings(); });
    }

    private volatile boolean guestExited;

    /** Called on the guest thread. The exit import may end this process as soon as we return. */
    public int onGameExit(int code) {
        ScreenshotCapture.awaitIdle();
        guestExited = true;
        if (editionSwitchPending && nativeEditionQuitResult()==2) Launch.editionQuitResult(this,true);
        PreyLauncherChoices.recordExit(this, code);
        Log.i("PreyPort", "PREY_GAME_EXIT code=" + code);
        if (editionSwitchPending) finish();
        else if (getIntent().getBooleanExtra("frontend", false)) { moveTaskToBack(true); finish(); }
        else finishAndRemoveTask();
        return 1;
    }

    private String tr(String en, String ru) { return russian ? ru : en; }
    public boolean receiveScreenshot(int id, byte[] bytes, int width, int height, int channels, String edition, String metadata) {
        return ScreenshotCapture.receive(id, bytes, width, height, channels, edition, metadata);
    }
    @Override public boolean dispatchKeyEvent(KeyEvent event) {
        if (event.getKeyCode() == KeyEvent.KEYCODE_F12 || event.getKeyCode() == KeyEvent.KEYCODE_SYSRQ) {
            if (event.getAction() == KeyEvent.ACTION_DOWN && event.getRepeatCount() == 0) ScreenshotCapture.request();
            return true;
        }
        return super.dispatchKeyEvent(event);
    }

    private int dp(float value) { return Math.round(value * getResources().getDisplayMetrics().density); }

    private GradientDrawable plate(int fill, int border) {
        GradientDrawable drawable = new GradientDrawable();
        drawable.setColor(fill);
        drawable.setStroke(dp(1), border);
        return drawable;
    }

    private TextView text(String title, int size, int color) {
        TextView view = new TextView(this);
        view.setText(title);
        view.setTextSize(size);
        view.setTextColor(color);
        view.setTypeface(Typeface.create("sans-serif-light", Typeface.NORMAL));
        return view;
    }

    private TextView button(String title, Runnable action) {
        TextView view = text(title, 15, 0xffe6e6e6);
        StateListDrawable states = new StateListDrawable();
        states.addState(new int[]{android.R.attr.state_pressed}, plate(0xffe6e6e6, 0xffffffff));
        states.addState(new int[]{}, plate(0x00000000, 0xffd0d0d0));
        view.setBackground(states);
        view.setTextColor(new android.content.res.ColorStateList(
                new int[][]{{android.R.attr.state_pressed}, {}}, new int[]{0xff101010, 0xffe6e6e6}));
        view.setGravity(Gravity.CENTER);
        view.setMinHeight(dp(44));
        view.setPadding(dp(14), dp(6), dp(14), dp(6));
        view.setFocusable(true);
        view.setOnClickListener(v -> action.run());
        return view;
    }

    /** Prey's ◀ ▶ value arrows: grey, white while pressed, no box. */
    private TextView arrow(String glyph, Runnable action) {
        TextView view = text(glyph, 16, 0xff9a9a9a);
        view.setTextColor(new android.content.res.ColorStateList(
                new int[][]{{android.R.attr.state_pressed}, {}}, new int[]{0xffffffff, 0xff9a9a9a}));
        view.setGravity(Gravity.CENTER);
        view.setMinWidth(dp(48));
        view.setMinHeight(dp(40));
        view.setFocusable(true);
        view.setOnClickListener(v -> action.run());
        return view;
    }

    private final TouchControls.Host touchHost = new TouchControls.Host() {
        @Override public boolean russian() { return russian; }
        @Override public PortPreferences settings() { return portPrefs(); }
        @Override public PortPreferences layout() { return touchLayout; }
        @Override public void pause() { press(KeyEvent.KEYCODE_ESCAPE); }
        @Override public void menu() { }
        @Override public void portSettings() { showPortSettings(); }
        @Override public void editLayout() { openLayoutEditor(portPrefs().getInt("touch_scale", 100)); }
    };

    private void addTouchControls() {
        /* Window order is drawing order: the FPS counter under the touch controls, the tools on top. */
        fpsPanel = new android.widget.FrameLayout(this);
        shaderProgress = new ShaderProgress(this);
        android.widget.FrameLayout.LayoutParams progressParams = new android.widget.FrameLayout.LayoutParams(-2, -2, Gravity.TOP | Gravity.RIGHT);
        progressParams.rightMargin = dp(12);
        fpsPanel.addView(shaderProgress, progressParams);
        WindowManager.LayoutParams fpsWindow = panel(-1, -1, Gravity.TOP | Gravity.START);
        fpsWindow.flags |= WindowManager.LayoutParams.FLAG_NOT_TOUCHABLE;
        fpsWindow.y = dp(64);
        getWindowManager().addView(fpsPanel, fpsWindow);
        touch = new TouchControls(this, touchHost, true);
        touch.focusChanged(hasWindowFocus());
        touch.setVisibility(View.GONE);
        touchWindow = panel(-1, -1, Gravity.FILL);
        touchWindow.flags |= WindowManager.LayoutParams.FLAG_NOT_TOUCHABLE;
        getWindowManager().addView(touch, touchWindow);
        applyFpsCounter(fpsLevel);
        uiHandler.post(uiModePoll);
    }

    private WindowManager.LayoutParams panel(int width, int height, int gravity) {
        WindowManager.LayoutParams p = new WindowManager.LayoutParams(width, height,
                WindowManager.LayoutParams.TYPE_APPLICATION_PANEL,
                WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE | WindowManager.LayoutParams.FLAG_NOT_TOUCH_MODAL |
                WindowManager.LayoutParams.FLAG_SPLIT_TOUCH | WindowManager.LayoutParams.FLAG_LAYOUT_IN_SCREEN,
                PixelFormat.TRANSLUCENT);
        p.gravity = gravity;
        p.token = getWindow().getDecorView().getWindowToken();
        return p;
    }

    private void setGameplay(boolean enabled) {
        gameplayActive = enabled;
        if (touch == null) return;
        boolean visible = enabled && portPrefs().getBoolean("touchControlsVisible", true);
        if (visible) touchWindow.flags &= ~WindowManager.LayoutParams.FLAG_NOT_TOUCHABLE;
        else touchWindow.flags |= WindowManager.LayoutParams.FLAG_NOT_TOUCHABLE;
        getWindowManager().updateViewLayout(touch, touchWindow);
        touch.setVisibility(visible ? View.VISIBLE : View.GONE);
        Log.i("PreyPort", "PREY_TOUCH_CONTROLS shown=" + (enabled ? 1 : 0) + " visible=" + (visible ? 1 : 0));
        touch.setPlaying(enabled);
        updatePointerCapture();
    }

    private boolean gameplay() { return gameplayActive; }

    private void applyTouchControlsVisible(boolean visible) {
        portPrefs().edit().putBoolean("touchControlsVisible", visible).apply();
        if (touch != null) {
            boolean show = gameplayActive && visible;
            if (show) touchWindow.flags &= ~WindowManager.LayoutParams.FLAG_NOT_TOUCHABLE;
            else touchWindow.flags |= WindowManager.LayoutParams.FLAG_NOT_TOUCHABLE;
            getWindowManager().updateViewLayout(touch, touchWindow);
            touch.setVisibility(show ? View.VISIBLE : View.GONE);
        }
        Log.i("PREY_PAD", "touch_visible=" + (visible ? 1 : 0));
        updatePointerCapture();
    }

    private boolean connectedGamepad() {
        try {  // debug.prey.fake_gamepad=1/0 forces the state for device tests without a pad
            String fake = (String) Class.forName("android.os.SystemProperties").getMethod("get", String.class)
                .invoke(null, "debug.prey.fake_gamepad");
            if ("1".equals(fake)) return true;
            if ("0".equals(fake)) return false;
        } catch (Exception ignored) {}
        for (int id : android.view.InputDevice.getDeviceIds()) {
            android.view.InputDevice device = android.view.InputDevice.getDevice(id);
            if (device == null || device.isVirtual()) continue;
            String name = device.getName();
            if (name != null && name.toLowerCase(java.util.Locale.ROOT).contains("fingerprint")) continue;
            int sources = device.getSources();
            if ((sources & android.view.InputDevice.SOURCE_GAMEPAD) == android.view.InputDevice.SOURCE_GAMEPAD ||
                    (sources & android.view.InputDevice.SOURCE_JOYSTICK) == android.view.InputDevice.SOURCE_JOYSTICK) return true;
        }
        return false;
    }

    private void refreshGamepadState() {
        boolean connected = connectedGamepad();
        if (!connected) nativeHackPadDisconnected();
        if (connected != gamepadConnected) {
            gamepadConnected = connected;
            gamepadPrompted = false;
            if (gamepadDialog != null && gamepadDialog.isShowing()) gamepadDialog.dismiss();
        }
    }

    private long gamepadScanAt;
    private void maybePromptGamepad(int mode, long now) {
        if (now - gamepadScanAt >= 1000) { gamepadScanAt = now; refreshGamepadState(); }  // also catches debug.prey.fake_gamepad
        if (!resumed || !hasWindowFocus() || mode != 1 || now - uiModeSince < 120 ||
                portDialogs != 0 || gamepadPrompted ||
                portPrefs().getBoolean("touchControlsPromptDisabled", false)) return;
        boolean visible = portPrefs().getBoolean("touchControlsVisible", true);
        if (visible != gamepadConnected || (gamepadDialog != null && gamepadDialog.isShowing())) return;
        gamepadPrompted = true;
        final boolean attached = gamepadConnected;
        String[] words = gamepadPromptWords(attached);
        CheckBox dontAsk = new CheckBox(this);
        dontAsk.setText(words[4]);
        int pad = dp(20);
        dontAsk.setPadding(pad, dp(4), pad, dp(8));
        gamepadDialog = new AlertDialog.Builder(this)
                .setTitle(words[0]).setMessage(words[1]).setView(dontAsk)
                .setPositiveButton(words[2], (dialog, which) -> applyTouchControlsVisible(!attached))
                .setNegativeButton(words[3], null).create();
        gamepadDialog.setOnDismissListener(dialog -> {
            if (dontAsk.isChecked()) portPrefs().edit().putBoolean("touchControlsPromptDisabled", true).apply();
            gamepadDialog = null;
        });
        Log.i("PREY_PAD", "attached=" + (attached ? 1 : 0) + " prompt");
        gamepadDialog.show();
    }

    private String[] gamepadPromptWords(boolean attached) {
        String lang = Os.getenv("PORT_OPTION_GAME_LANGUAGE");
        if (lang == null || lang.isEmpty() || lang.equals("auto")) lang = Launch.language(this);
        switch (lang) {
            case "ru": case "russian": return attached
                    ? new String[]{"Геймпад подключён", "Скрыть экранное управление?", "Скрыть", "Отмена", "Больше не спрашивать"}
                    : new String[]{"Геймпад отключён", "Показать экранное управление?", "Показать", "Отмена", "Больше не спрашивать"};
            case "de": case "german": return attached
                    ? new String[]{"Gamepad verbunden", "Bildschirmsteuerung ausblenden?", "Ausblenden", "Abbrechen", "Nicht erneut fragen"}
                    : new String[]{"Gamepad getrennt", "Bildschirmsteuerung anzeigen?", "Anzeigen", "Abbrechen", "Nicht erneut fragen"};
            case "pl": case "polish": return attached
                    ? new String[]{"Podłączono gamepad", "Ukryć sterowanie ekranowe?", "Ukryj", "Anuluj", "Nie pytaj ponownie"}
                    : new String[]{"Odłączono gamepad", "Pokazać sterowanie ekranowe?", "Pokaż", "Anuluj", "Nie pytaj ponownie"};
            default: return attached
                    ? new String[]{"Gamepad connected", "Hide the on-screen controls?", "Hide", "Cancel", "Don't ask again"}
                    : new String[]{"Gamepad disconnected", "Show the on-screen controls?", "Show", "Cancel", "Don't ask again"};
        }
    }

    private static native int nativeSplitVisible();
    private static native void nativeSplitFocus(boolean focused);
    private static native boolean nativeSplitAction(int action, int steps, boolean repeat, int instance);
    private int splitPanelInstance;
    private LinearLayout splitPanel;
    private View splitHeld;
    private int splitKey;
    private long splitDownAt, splitSubmittedAt;

    private boolean splitAvailable() {
        return resumed && portDialogs == 0 && hasWindowFocus() && nativeSplitVisible() != 0
                && android.os.SystemClock.uptimeMillis() - splitSubmittedAt > 250;
    }

    private void stopSplitHold() {
        uiHandler.removeCallbacks(splitRepeat);
        if (splitHeld != null) splitHeld.setPressed(false);
        splitHeld = null;
    }

    private final Runnable splitRepeat = new Runnable() {
        @Override public void run() {
            if (splitHeld == null || !splitAvailable() || nativeUiMode() != 0) {
                stopSplitHold();
                return;
            }
            long held = android.os.SystemClock.uptimeMillis() - splitDownAt;
            int steps = held < 1600 ? 1 : held < 3000 ? 10 : 100;
            nativeSplitAction(splitKey == KeyEvent.KEYCODE_W ? 1 : 2, steps, true, splitPanelInstance);
            uiHandler.postDelayed(this, steps == 100 ? 200 : 100);
        }
    };

    private void endSplit(int key) {
        if (!nativeSplitAction(key == KeyEvent.KEYCODE_ENTER ? 3 : 4, 1, false, splitPanelInstance)) return;
        splitSubmittedAt = android.os.SystemClock.uptimeMillis();
        showSplitControls(false);
    }

    private void showSplitControls(boolean show) {
        if (!show) {
            if (splitPanel != null) {
                stopSplitHold();
                getWindowManager().removeViewImmediate(splitPanel);
                splitPanel = null;
            }
            return;
        }
        int instance = nativeSplitVisible();
        if (splitPanel != null && instance != splitPanelInstance) showSplitControls(false);
        if (splitPanel != null || instance == 0) return;
        splitPanelInstance = instance;
        String lang = Os.getenv("PORT_OPTION_GAME_LANGUAGE");
        if (lang == null || lang.isEmpty() || lang.equals("auto")) lang = Launch.language(this);
        String confirm = "Confirm", cancel = "Cancel";
        switch (lang) {
            case "ru": case "russian": confirm = "Подтвердить"; cancel = "Отмена"; break;
            case "de": case "german": confirm = "Bestätigen"; cancel = "Abbrechen"; break;
            case "pl": case "polish": confirm = "Potwierdź"; cancel = "Anuluj"; break;
        }
        splitPanel = new LinearLayout(this);
        splitPanel.setOrientation(LinearLayout.VERTICAL);
        addSplitButton(confirm, KeyEvent.KEYCODE_ENTER, false);
        addSplitButton("+", KeyEvent.KEYCODE_W, true);
        addSplitButton("−", KeyEvent.KEYCODE_S, true);
        addSplitButton(cancel, KeyEvent.KEYCODE_ESCAPE, false);
        WindowManager.LayoutParams window = panel(-2, -2, Gravity.RIGHT | Gravity.CENTER_VERTICAL);
        window.x = dp(16);
        getWindowManager().addView(splitPanel, window);
    }

    private void addSplitButton(String label, int key, boolean repeats) {
        TextView view = text(label, 15, 0xffd7edf6);
        view.setTypeface(Typeface.create("sans-serif", Typeface.NORMAL));
        view.setGravity(Gravity.CENTER);
        view.setPadding(dp(12), 0, dp(12), 0);
        StateListDrawable background = new StateListDrawable();
        GradientDrawable pressed = plate(0xee526f7c, 0xffd7edf6);
        GradientDrawable idle = plate(0xdd14232d, 0x997d99a6);
        pressed.setCornerRadius(dp(8));
        idle.setCornerRadius(dp(8));
        background.addState(new int[]{android.R.attr.state_pressed}, pressed);
        background.addState(new int[]{}, idle);
        view.setBackground(background);
        view.setOnClickListener(v -> {
            if (!splitAvailable() || nativeUiMode() != 0) return;
            if (repeats) nativeSplitAction(key == KeyEvent.KEYCODE_W ? 1 : 2, 1, false, splitPanelInstance);
            else endSplit(key);
        });
        if (repeats) view.setOnTouchListener((v, event) -> {
            switch (event.getActionMasked()) {
                case MotionEvent.ACTION_DOWN:
                    stopSplitHold();
                    if (!splitAvailable() || nativeUiMode() != 0) return true;
                    splitHeld = v;
                    splitKey = key;
                    splitDownAt = android.os.SystemClock.uptimeMillis();
                    v.setPressed(true);
                    v.performClick();
                    uiHandler.postDelayed(splitRepeat, 400);
                    break;
                case MotionEvent.ACTION_MOVE:
                    if (event.getX() >= 0 && event.getX() < v.getWidth() &&
                            event.getY() >= 0 && event.getY() < v.getHeight()) break;
                    // Leaving the button cancels this hold until the next press.
                case MotionEvent.ACTION_POINTER_DOWN:
                case MotionEvent.ACTION_CANCEL:
                case MotionEvent.ACTION_UP:
                    if (splitHeld == v) stopSplitHold();
                    break;
            }
            return true;
        });
        LinearLayout.LayoutParams row = new LinearLayout.LayoutParams(-1, dp(44));
        if (splitPanel.getChildCount() > 0) row.topMargin = dp(4);
        splitPanel.addView(view, row);
    }

    /* ------------------------------------------------------------ mouse */
    private int pointerChecks;
    private static boolean mouseConnected() {
        for (int id : android.view.InputDevice.getDeviceIds()) {
            android.view.InputDevice device = android.view.InputDevice.getDevice(id);
            if (device != null && !device.isVirtual() &&
                    (device.supportsSource(android.view.InputDevice.SOURCE_MOUSE) ||
                     device.supportsSource(android.view.InputDevice.SOURCE_MOUSE_RELATIVE))) return true;
        }
        return false;
    }
    /** In play a real mouse is captured: relative motion turns the camera (app.c MOUSE_RELATIVE);
     *  in menus it is released and points as usual. */
    private void updatePointerCapture() {
        View decor = getWindow().getDecorView();
        boolean want = gameplay() && hasWindowFocus() && mouseConnected();
        if (want && !decor.hasPointerCapture()) { decor.requestPointerCapture(); Log.i("PreyPort", "PREY_POINTER_CAPTURE on"); }
        else if (!want && decor.hasPointerCapture()) { decor.releasePointerCapture(); Log.i("PreyPort", "PREY_POINTER_CAPTURE off"); }
    }

    // Retain the previous render/overlay scale preferences across APK updates.
    private PortPreferences graphics, touchLayout;
    private java.io.File profileDirectory;
    private PortPreferences portPrefs() { return graphics; }

    /** Launcher option potato_graphics (port.json): in-game specs all Low, bilinear upscaling,
     *  extra cvars below Low (win64.c prey_potato_args); render scale is independent. */
    private boolean potatoGraphics() {
        String value = null;
        try { if (launch != null) value = launch.option("potato_graphics"); }
        catch (RuntimeException error) { Log.w("PreyPort", "potato_graphics option", error); }
        if (value == null || value.isEmpty()) value = Os.getenv("PORT_OPTION_POTATO_GRAPHICS");
        return "1".equals(value);
    }

    private void prepareGraphicsPreset() {
        if (potatoGraphics()) {
            setPortEnv("PORT_OPTION_POTATO_GRAPHICS", "1");
            setPortEnv("PORT_OPTION_UPSCALER", "bilinear");
            setPortEnv("PORT_OPTION_MODEL_DETAIL", "5");
            String profile = nativeProfileName();
            try {
                java.nio.file.Path cfg = profileDirectory.toPath()
                        .resolve("Saved Games/Arkane Studios/Prey/game.cfg");
                Log.i("PreyPort", "PREY_POTATO profile=" + profile + " result=" + GraphicsPreset.forceLowest(cfg));
            } catch (java.io.IOException error) {
                Log.w("PreyPort", "PREY_POTATO profile=" + profile, error);
            }
            return;
        }
        int spec = nativeDefaultGraphicsSpec();
        if (spec == 0) return;
        String profile = nativeProfileName();
        String key = "graphicsDefaultV2." + profile;
        boolean migratePrevious = !portPrefs().getBoolean(key, false);
        try {
            java.nio.file.Path cfg = profileDirectory.toPath()
                    .resolve("Saved Games/Arkane Studios/Prey/game.cfg");
            String result = GraphicsPreset.prepare(cfg, spec, migratePrevious);
            if (migratePrevious) portPrefs().edit().putBoolean(key, true).apply();
            Log.i("PreyPort", "PREY_GRAPHICS_DEFAULT profile=" + profile + " result=" + result);
        } catch (java.io.IOException error) {
            Log.w("PreyPort", "PREY_GRAPHICS_DEFAULT profile=" + profile, error);
        }
    }

    private void publishBuildIdentity() {
        try {
            android.content.pm.PackageInfo info = getPackageManager().getPackageInfo(getPackageName(), 0);
            setPortEnv("PREY_PORT_VERSION", info.versionName + "/" + info.getLongVersionCode());
            java.io.File apk = new java.io.File(getApplicationInfo().sourceDir);
            java.io.File cache = new java.io.File(getCacheDir(), "render-apk.sha256");
            String key = apk.getPath() + "|" + apk.length() + "|" + info.lastUpdateTime + "|";
            String saved = cache.isFile() ? new String(java.nio.file.Files.readAllBytes(cache.toPath()), "UTF-8") : "";
            String hash;
            if (saved.startsWith(key) && saved.substring(key.length()).matches("[0-9a-f]{64}")) hash = saved.substring(key.length());
            else {
                java.security.MessageDigest digest = java.security.MessageDigest.getInstance("SHA-256");
                try (java.io.InputStream input = new java.io.FileInputStream(apk)) {
                    byte[] buffer = new byte[131072];
                    int n;
                    while ((n = input.read(buffer)) != -1) digest.update(buffer, 0, n);
                }
                StringBuilder hex = new StringBuilder();
                for (byte b : digest.digest()) hex.append(String.format(java.util.Locale.ROOT,"%02x", b & 255));
                hash = hex.toString();
                setPortEnv("PREY_APK_SHA256", hash);
                java.nio.file.Files.write(cache.toPath(), (key+hash).getBytes("UTF-8"));
            }
            setPortEnv("PREY_APK_SHA256", hash);
        } catch (Exception e) { Log.w("PreyPort","APK identity",e); }
    }

    private void setPortEnv(String name, String value) {
        try { Os.setenv(name, value, true); }
        catch (android.system.ErrnoException error) { Log.w("PreyPort", name, error); }
    }

    /* ------------------------------------------------------------ FPS counter */
    /** 0 off, 1 selected HUD rows, 2 legacy system lines. The launcher's option
     *  (port.json fps_counter) when the launcher started the game, else the last in-game choice. */
    private int startFpsLevel() {
        String value = null;
        try { if (launch != null) value = launch.option("fps_counter"); }
        catch (RuntimeException error) { Log.w("PreyPort", "fps_counter option", error); }
        if (value == null || value.isEmpty()) value = Os.getenv("PORT_OPTION_FPS_COUNTER");
        if (value == null || value.isEmpty()) value = portPrefs().getString("fps_counter", "0");
        int level = "0".equals(value) ? 0 : "2".equals(value) ? 2 : 1;
        portPrefs().edit().putString("fps_counter", Integer.toString(level)).apply();
        return level;
    }

    private void applyFpsCounter(int level) {
        fpsLevel = level;
        if (fpsPanel == null) return;
        if (fps != null) {
            fps.stop();
            fpsPanel.removeView(fps);
        }
        fps = com.prey.staticrecomp.launcher.FpsOverlay.create(this, Integer.toString(level), GameActivity::nativeFrameTimes,
            () -> Os.getenv("PORT_RENDERER"), () -> 0, null);
        if (fps != null) {
            fps.setBottleneck(this::bottleneckLine);
            fpsPanel.addView(fps);
            fps.start();
        }
    }

    private JSONObject portSpec() throws Exception {
        try (InputStream in = getAssets().open("launcher/port.json")) {
            ByteArrayOutputStream bytes = new ByteArrayOutputStream();
            byte[] buffer = new byte[4096];
            for (int n; (n = in.read(buffer)) != -1;) bytes.write(buffer, 0, n);
            return new JSONObject(bytes.toString("UTF-8"));
        }
    }

    private String title(JSONObject json, String field) {
        JSONObject translations = json.optJSONObject(field);
        return translations == null ? json.optString(field) : translations.optString(Launch.language(this), translations.optString("en"));
    }

    private RunnableChoice addPortChoice(LinearLayout content, String key, String label, JSONArray choices, String valueKey) throws Exception {
        String[] labels = new String[choices.length() + 1], values = new String[labels.length];
        values[0] = "";
        labels[0] = tr("Default", "По умолчанию");
        String current = PreyLauncherChoices.get(this, key);
        int index = 0;
        for (int i = 0; i < choices.length(); ++i) {
            JSONObject opt = choices.getJSONObject(i);
            values[i + 1] = opt.getString(valueKey);
            labels[i + 1] = title(opt, "title");
            if (current.equals(values[i + 1])) index = i + 1;
            // A renderer saved under an older id (native_turnip, native_vulkan, ...) is the mode
            // that lists it in its port.json aliases.
            JSONArray aliases = opt.optJSONArray("aliases");
            for (int a = 0; aliases != null && a < aliases.length(); ++a)
                if (current.equals(aliases.optString(a))) index = i + 1;
        }
        int[] value = {index};
        stepper(content, label, () -> labels[value[0]], step -> {
            int next = Math.floorMod(value[0] + step, labels.length);
            if ("renderer".equals(key)) {
                while (next != value[0] && com.prey.staticrecomp.launcher.PreyLauncherHooks.rendererProblem(this, values[next]) != null)
                    next = Math.floorMod(next + step, labels.length);
            }
            value[0] = next;
        });
        return prefs -> prefs.put(key, values[value[0]]);
    }

    private interface RunnableChoice { void save(java.util.Map<String, String> prefs); }

    private void stepper(LinearLayout panel, String label, java.util.function.Supplier<String> value,
                         java.util.function.IntConsumer change) {
        LinearLayout row = new LinearLayout(this);
        row.setGravity(Gravity.CENTER_VERTICAL);
        row.setPadding(dp(12), dp(3), dp(4), dp(3));
        StateListDrawable rowStates = new StateListDrawable();
        rowStates.addState(new int[]{android.R.attr.state_pressed}, plate(0x66808080, 0x00000000));
        rowStates.addState(new int[]{}, plate(0x14ffffff, 0x00000000));
        row.setBackground(rowStates);
        LinearLayout.LayoutParams layout = new LinearLayout.LayoutParams(-1, -2);
        layout.bottomMargin = dp(4);
        panel.addView(row, layout);
        TextView heading = text(label, 14, 0xff9a9a9a);
        row.addView(heading, new LinearLayout.LayoutParams(0, -2, 1));
        TextView selected = text(value.get(), 14, 0xffffffff);
        selected.setGravity(Gravity.CENTER);
        TextView left = arrow("◀", () -> { change.accept(-1); selected.setText(value.get()); });
        left.setContentDescription(tr("Previous: ", "Назад: ") + label);
        row.addView(left);
        row.addView(selected, new LinearLayout.LayoutParams(0, -2, 1));
        TextView right = arrow("▶", () -> { change.accept(1); selected.setText(value.get()); });
        right.setContentDescription(tr("Next: ", "Далее: ") + label);
        row.addView(right);
    }

    /** A stepper over fixed labels; index[0] holds the choice. */
    private void choice(LinearLayout panel, String label, String[] labels, int[] index) {
        index[0] = Math.max(0, Math.min(labels.length - 1, index[0]));
        stepper(panel, label, () -> labels[index[0]], step -> index[0] = Math.floorMod(index[0] + step, labels.length));
    }

    private void heading(LinearLayout panel, String title) {
        TextView view = text(title.toUpperCase(java.util.Locale.ROOT), 13, 0xffe6e6e6);
        view.setLetterSpacing(.08f);
        view.setPadding(dp(4), dp(14), dp(4), dp(4));
        panel.addView(view);
        View line = new View(this);
        line.setBackgroundColor(0x80ffffff);
        LinearLayout.LayoutParams lineLayout = new LinearLayout.LayoutParams(-1, Math.max(1, dp(1)));
        lineLayout.bottomMargin = dp(6);
        panel.addView(line, lineLayout);
    }

    private static float prefFloat(PortPreferences p, String key, float fallback) {
        try { return p.getFloat(key, fallback); } catch (ClassCastException wrongType) { return fallback; }
    }
    private static int prefInt(PortPreferences p, String key, int fallback) {
        try { return p.getInt(key, fallback); } catch (ClassCastException wrongType) { return fallback; }
    }
    private static String percent(int value) { return value + "%"; }
    /** Look sensitivity in percent of one mouse count per dp: steps of 10 up to 200, then 20. */
    private static int lookStep(int value, int step) {
        int size = step > 0 ? (value >= 200 ? 20 : 10) : (value > 200 ? 20 : 10);
        return Math.max(20, Math.min(400, value + size * step));
    }

    // JNI instance getters. A zero resolution height keeps the current display mode.
    public boolean getCrosshairCentered() { return portPrefs().getBoolean("crosshairCentered", false); }
    public int getUiScalePercent() { return Math.max(50, Math.min(150, prefInt(portPrefs(), "uiScale", 100))); }
    public boolean getMenuTiltByGyro() { return portPrefs().getBoolean("menuTiltByGyro", true); }
    public int getShadowMode() {
        if (potatoGraphics()) return 0; /* potato: the game's own Low shadows, no port shadow floors */
        return Math.max(0, Math.min(2, prefInt(portPrefs(), "shadowMode", 0)));
    }
    public boolean getCheatsEnabled() { return portPrefs().getBoolean("cheatsEnabled", false); }
    /** Default on: EntitlementLibrary SteamID 550030 and Cosmonaut pack 601820. */
    public boolean getPreorderBonus() { return portPrefs().getBoolean("preorderBonus", true); }
    private void publishPreorderEnv() {
        boolean on = getPreorderBonus();
        setPortEnv("PORT_OPTION_PREORDER", on ? "1" : "0");
        Log.i("PreyPort", "PREY_DLC preorder=" + (on ? 1 : 0) + " appid=550030,601820");
    }
    public int getResolutionHeight() { return prefInt(portPrefs(), "resolutionHeight", 0); }
    public int getRenderScalePercent() {
        int override = prefInt(portPrefs(), "render_scale", 0);
        return GraphicsPreset.renderScale(launchRenderScale, override);
    }
    public int getUiResolutionPercent() {
        int saved = prefInt(portPrefs(), "ui_resolution", -1);
        if (saved > 0) return validUiResolution(saved) ? saved : 0;
        int value = 0;
        try { value = Integer.parseInt(launchUiResolution); } catch (RuntimeException ignored) {}
        return validUiResolution(value) ? value : 0;
    }
    private static boolean validUiResolution(int value) {
        return value == 25 || value == 35 || value == 50 || value == 75 || value == 100;
    }
    private static final int[] UI_RESOLUTIONS = {0, 25, 35, 50, 75, 100};
    private static final int[] DISPLAY_HEIGHTS = {0, 720, 900, 1080};

    // Called synchronously by the two retail list widgets. Each edit also feeds
    // the Android panel and the next launch's render and output settings.
    public int retailDisplayOption(int operation) {
        boolean resolution = operation >= 9;
        int step = resolution ? operation - 10 : operation;
        int current = resolution ? getResolutionHeight() : getRenderScalePercent();
        if (step != -1 && step != 1) return current;
        int next;
        if (resolution) {
            int index = 0;
            for (int i = 1; i < DISPLAY_HEIGHTS.length; i++) if (DISPLAY_HEIGHTS[i] == current) index = i;
            next = DISPLAY_HEIGHTS[(index + step + DISPLAY_HEIGHTS.length) % DISPLAY_HEIGHTS.length];
        } else {
            next = current + step * 5;
            if (next < 20) next = 100;
            if (next > 100) next = 20;
        }
        String key = resolution ? "resolutionHeight" : "render_scale";
        portPrefs().edit().putInt(key, next).apply();
        Log.i("PreyPort", "PREY_RETAIL_DISPLAY " + key + "=" + next);
        return next;
    }
    private int launcherRenderScale() {
        return GraphicsPreset.renderScale(launchRenderScale, 0);
    }

    private void showCheats(java.util.ArrayList<Integer> selected) {
        int available = nativeCheatChoices();
        String[] names = {tr("Toggle flight", "Переключить полёт"),
                tr("Toggle infinite ammo", "Переключить бесконечные патроны"),
                tr("Give one medkit", "Дать аптечку"), tr("Give one Psi hypo", "Дать пси-гипоспрей"),
                tr("Give 12 neuromods", "Дать 12 нейромодов"), tr("Give one suit repair kit", "Дать комплект ремонта костюма"),
                tr("Toggle infinite neuromods", "Переключить бесконечные нейромоды"),
                tr("Toggle half speed", "Переключить замедление времени вдвое"),
                tr("Give crafting materials", "Дать материалы для фабрикатора"),
                tr("Restore full health", "Восстановить здоровье полностью"),
                tr("Travel: Ending", "Перейти: Финал"),
                tr("Travel: Cargo Bay", "Перейти: Грузовой отсек"),
                tr("Travel: Life Support", "Перейти: Жизнеобеспечение"),
                tr("Travel: Power Plant", "Перейти: Электростанция"),
                tr("Travel: Arboretum", "Перейти: Дендрарий"),
                tr("Travel: Talos I Bridge", "Перейти: Мостик «Талоса-1»"),
                tr("Travel: Deep Storage", "Перейти: Хранилище данных"),
                tr("Travel: Crew Quarters", "Перейти: Жилая секция"),
                tr("Travel: Character selection", "Перейти: Выбор персонажа"),
                tr("Travel: Lobby", "Перейти: Холл"),
                tr("Travel: Hardware Labs", "Перейти: Аппаратная лаборатория"),
                tr("Travel: Psychotronics", "Перейти: Лаборатория психотроники"),
                tr("Travel: Shuttle Bay", "Перейти: Отсек для шаттла"),
                tr("Travel: Your Apartment", "Перейти: Ваши апартаменты"),
                tr("Travel: G.U.T.S.", "Перейти: САГИТТа"),
                tr("Travel: Talos I Exterior", "Перейти: Обшивка «Талоса-1»")};
        java.util.ArrayList<String> labels = new java.util.ArrayList<>();
        java.util.ArrayList<Integer> ids = new java.util.ArrayList<>();
        for (int i = 0; i < names.length; ++i) if ((available & (1 << i)) != 0) {
            ids.add(i);
            labels.add(names[i]);
        }
        AlertDialog.Builder picker = new AlertDialog.Builder(this).setTitle(tr("Cheats", "Читы"))
                .setNegativeButton(tr("Back", "Назад"), null);
        if (ids.isEmpty()) picker.setMessage(tr("Load a game to use cheats.", "Загрузите игру для использования читов."));
        else picker.setItems(labels.toArray(new String[0]), (dialog, which) -> {
            int id = ids.get(which);
            String message;
            if (getCheatsEnabled()) {
                message = nativeQueueCheat(id) ? tr("Command queued", "Команда в очереди") :
                        tr("Command unavailable", "Команда недоступна");
            } else {
                // Stage ordinary cheats before a single final transition.
                if (id >= 10) selected.removeIf(value -> value >= 10);
                int at = 0;
                while (at < selected.size() && selected.get(at) < 10) ++at;
                selected.add(at, id);
                message = tr("Press Apply to use cheat", "Нажмите «Применить», чтобы использовать чит");
            }
            android.widget.Toast.makeText(this, message, android.widget.Toast.LENGTH_SHORT).show();
        });
        picker.show();
    }

    void showPortSettings() {
        if (touch == null || isFinishing() || portDialogs > 0) return;
        ++portDialogs;
        setGameplay(false);
        PortPreferences prefs = portPrefs();
        LinearLayout panel = new LinearLayout(this);
        panel.setOrientation(LinearLayout.VERTICAL);
        final int launcherPercent = launcherRenderScale();
        int[] center = {getCrosshairCentered() ? 1 : 0}, uiScale = {getUiScalePercent()};
        int[] menuTilt = {getMenuTiltByGyro() ? 1 : 0}, shadows = {getShadowMode()};
        int[] cheats = {getCheatsEnabled() ? 1 : 0};
        int[] preorder = {getPreorderBonus() ? 1 : 0};
        int[] heights = DISPLAY_HEIGHTS, resolution = {0};
        for (int i = 1; i < heights.length; ++i) if (heights[i] == getResolutionHeight()) resolution[0] = i;
        int[] autoSprint = {prefs.getBoolean("stickSprint", true) ? 1 : 0};
        int[] weaponTap = {prefInt(prefs, "weaponTap", 1)};
        int[] weaponWheel = {prefs.getBoolean("weaponWheel", true) ? 1 : 0};
        int[] weaponSwipe = {prefs.getBoolean("weaponSwipe", true) ? 1 : 0};
        int[] weaponButtons = {prefs.getBoolean("weaponButtons", false) ? 1 : 0};
        int[] allButtons = {prefs.getBoolean("showAllGameButtons", false) ? 1 : 0};
        int[] render = {prefs.getInt("render_scale", 0)};
        int[] uiResolution = {0};
        int uiChoice = prefInt(prefs, "ui_resolution", -1);
        boolean[] uiResolutionEdited = {false};
        for (int i = 1; i < UI_RESOLUTIONS.length; ++i)
            if (UI_RESOLUTIONS[i] == uiChoice) uiResolution[0] = i;
        int[] controls = {Math.max(50, Math.min(150, prefs.getInt("touch_scale", 100)))};
        int[] counter = {fpsLevel > 0 ? 1 : 0};
        int[] look = {Math.round(100 * Math.max(.2f, Math.min(4, prefFloat(prefs, "touchSensitivity", 1))))};
        int[] accel = {prefs.getBoolean("touchAcceleration", true) ? 1 : 0};
        int[] invert = {prefs.getBoolean("touchInvertY", false) ? 1 : 0};
        int[] stick = {prefInt(prefs, "touchStick", TouchControls.STICK_FLOATING)};
        int[] gyroMode = {prefInt(prefs, "touchGyroMode", TouchControls.GYRO_OFF)};
        int[] gyro = {Math.round(100 * Math.max(.1f, Math.min(5, prefFloat(prefs, "touchGyroSensitivity", 1))))};
        int[] opacity = {Math.round(100 * Math.max(.2f, Math.min(1, prefFloat(prefs, "touchOpacity", .65f))))};
        int[] hand = {prefs.getBoolean("touchLeftHanded", false) ? 1 : 0};
        int[] vibration = {prefs.getBoolean("phoneVibration", true) ? 1 : 0};
        int[] strength = {Math.max(10, Math.min(200, prefInt(prefs, "vibrationStrength", VIBRATION_STRENGTH_DEFAULT)))};
        String[] onOff = {tr("Off", "Выкл."), tr("On", "Вкл.")};

        heading(panel, tr("Display", "Экран"));
        stepper(panel, tr("Render scale (restart)", "Масштаб рендера (после перезапуска)"),
                () -> render[0] == 0 ? tr("Auto: ", "Авто: ") + launcherPercent + "%" : render[0] + "%", step -> {
                    int next = render[0] == 0 ? (step > 0 ? 20 : 100) : render[0] + 5 * step;
                    render[0] = next < 20 || next > 100 ? 0 : next;
                });
        String[] uiResolutionLabels = {tr("Launcher / Auto", "Лаунчер / Авто"), "25%", "35%", "50%", "75%", "100%"};
        stepper(panel, tr("Interface resolution (restart)", "Разрешение интерфейса (после перезапуска)"),
                () -> uiResolutionLabels[uiResolution[0]], step -> {
                    uiResolution[0] = Math.floorMod(uiResolution[0] + step, uiResolutionLabels.length);
                    uiResolutionEdited[0] = true;
                });
        choice(panel, tr("Resolution (restart)", "Разрешение (после перезапуска)"), new String[]{tr("Display default", "Как у экрана"),
            "720p", "900p", "1080p"}, resolution);
        stepper(panel, tr("UI scale", "Масштаб интерфейса"), () -> percent(uiScale[0]),
            step -> uiScale[0] = Math.max(50, Math.min(150, uiScale[0] + 5 * step)));
        choice(panel, tr("Centered crosshair", "Прицел по центру"), onOff, center);
        choice(panel, tr("Menu tilt by gyro", "Наклон меню гироскопом"), onOff, menuTilt);
        choice(panel, tr("Shadows", "Тени"), new String[]{tr("Game default", "Как в игре"), onOff[0], onOff[1]}, shadows);
        choice(panel, tr("FPS counter", "Счётчик FPS"), new String[]{tr("Off", "Выключен"),
            tr("On", "Включен")}, counter);

        heading(panel, tr("Touch controls", "Сенсорное управление"));
        stepper(panel, tr("Touch controls scale", "Масштаб сенсорного интерфейса"),
                () -> controls[0] + "%", step -> controls[0] = Math.max(50, Math.min(150, controls[0] + 5 * step)));
        stepper(panel, tr("Control opacity", "Непрозрачность кнопок"),
                () -> percent(opacity[0]), step -> opacity[0] = Math.max(20, Math.min(100, opacity[0] + 5 * step)));
        stepper(panel, tr("Look sensitivity", "Чувствительность обзора"),
                () -> percent(look[0]), step -> look[0] = lookStep(look[0], step));
        choice(panel, tr("Look acceleration", "Ускорение обзора"), onOff, accel);
        choice(panel, tr("Invert look up/down", "Инверсия обзора по вертикали"), onOff, invert);
        choice(panel, tr("Movement", "Движение"), new String[]{tr("Floating stick", "Плавающий стик"),
            tr("Fixed stick", "Неподвижный стик"), tr("W/A/S/D cross", "Крестовина W/A/S/D")}, stick);
        choice(panel, tr("Sprint by stick deflection", "Бег при отклонении стика"), onOff, autoSprint);
        choice(panel, tr("Tap weapon button", "Касание кнопки оружия"),
            new String[]{onOff[0], tr("Last weapon", "Последнее оружие"), tr("Next weapon", "Следующее оружие")}, weaponTap);
        choice(panel, tr("Hold for weapon wheel", "Удержание для колеса оружия"), onOff, weaponWheel);
        choice(panel, tr("Swipe weapon button to switch", "Смена оружия свайпом по кнопке"), onOff, weaponSwipe);
        choice(panel, tr("Previous and next weapon buttons", "Кнопки предыдущего и следующего оружия"), onOff, weaponButtons);
        choice(panel, tr("Show all game buttons", "Показывать все игровые кнопки"), onOff, allButtons);
        choice(panel, tr("Gyroscope aim", "Прицел гироскопом"), new String[]{tr("Off", "Выкл."),
            tr("While firing or Psi", "При стрельбе или пси"), tr("Always", "Всегда")}, gyroMode);
        stepper(panel, tr("Gyroscope sensitivity", "Чувствительность гироскопа"),
                () -> percent(gyro[0]), step -> gyro[0] = Math.max(10, Math.min(500, gyro[0] + 10 * step)));
        choice(panel, tr("Left-handed layout", "Раскладка для левши"), onOff, hand);
        choice(panel, tr("Vibration on the phone (applies on restart)",
            "Вибрация телефона (после перезапуска)"), onOff, vibration);
        stepper(panel, tr("Vibration strength", "Сила вибрации"),
                () -> percent(strength[0]), step -> strength[0] = Math.max(10, Math.min(200, strength[0] + 10 * step)));

        heading(panel, tr("Game", "Игра"));
        String otherEdition = "whiplash".equals(activeEdition) ? "base" : "whiplash";
        if (nativeEditionMainMenu()) panel.addView(button(com.prey.staticrecomp.launcher.Texts.switchLabel(this, otherEdition),
            () -> editionUnavailable("base".equals(otherEdition))));
        else panel.addView(text(com.prey.staticrecomp.launcher.Texts.switchMainMenu(this), 13, 0xff9a9a9a));
        choice(panel, tr("Pre-order bonus (restart)", "Бонус за предзаказ (после перезапуска)"), onOff, preorder);
        java.util.ArrayList<Integer> selectedCheats = new java.util.ArrayList<>();
        View picker = button(tr("Choose cheat", "Выбрать чит"), () -> showCheats(selectedCheats));
        stepper(panel, tr("Cheats enabled", "Включить читы"), () -> onOff[cheats[0]], step -> {
            cheats[0] = 1 - cheats[0];
            picker.setVisibility(cheats[0] == 1 ? View.VISIBLE : View.GONE);
            if (cheats[0] == 0) selectedCheats.clear();
        });
        panel.addView(picker);
        picker.setVisibility(cheats[0] == 1 ? View.VISIBLE : View.GONE);
        java.util.ArrayList<RunnableChoice> choices = new java.util.ArrayList<>();
        try {
            JSONObject spec = portSpec();
            JSONArray options = spec.getJSONArray("options");
            for (int i = 0; i < options.length(); ++i) {
                JSONObject option = options.getJSONObject(i);
                String key = option.getString("key");
                if (key.equals("game_language") || key.equals("model_detail"))
                    choices.add(addPortChoice(panel, key, title(option, "title"), option.getJSONArray("choices"), "value"));
            }
            choices.add(addPortChoice(panel, "renderer", tr("Vulkan driver", "Драйвер Vulkan"), spec.getJSONObject("renderers").getJSONArray("modes"), "id"));
        } catch (Exception error) { Log.w("PreyPort", "port option definitions", error); }
        panel.addView(text(tr("Extra languages require the original PC packs. "
                + "Hold Pause to edit the touch layout.",
                "Для других языков нужны оригинальные пакеты ПК-версии. "
                + "Удерживайте «Паузу», чтобы изменить раскладку."),
                13, 0xff9a9a9a));
        Dialog dialog = new Dialog(this);
        dialog.requestWindowFeature(android.view.Window.FEATURE_NO_TITLE);
        LinearLayout shell = new LinearLayout(this);
        shell.setOrientation(LinearLayout.VERTICAL);
        shell.setBackground(plate(0xf2080a0d, 0x00000000));
        shell.setPadding(dp(16), dp(12), dp(16), dp(12));
        TextView titleView = text("ANDROID", 26, 0xffffffff);
        titleView.setLetterSpacing(.12f);
        titleView.setGravity(Gravity.CENTER_HORIZONTAL);
        shell.addView(titleView, new LinearLayout.LayoutParams(-1, -2));
        TextView subtitle = text(tr("PORT SETTINGS", "НАСТРОЙКИ ПОРТА"), 13, 0xff9a9a9a);
        subtitle.setLetterSpacing(.1f);
        subtitle.setGravity(Gravity.CENTER_HORIZONTAL);
        shell.addView(subtitle, new LinearLayout.LayoutParams(-1, -2));
        View topLine = new View(this);
        topLine.setBackgroundColor(0xb0ffffff);
        LinearLayout.LayoutParams topLayout = new LinearLayout.LayoutParams(-1, Math.max(1, dp(1)));
        topLayout.topMargin = dp(8);
        shell.addView(topLine, topLayout);
        ScrollView scroll = new ScrollView(this);
        scroll.addView(panel);
        shell.addView(scroll, new LinearLayout.LayoutParams(-1, 0, 1));
        LinearLayout footer = new LinearLayout(this);
        footer.setGravity(Gravity.END);
        footer.setPadding(0, dp(10), 0, 0);
        java.util.function.Supplier<LinearLayout.LayoutParams> gap = () -> {
            LinearLayout.LayoutParams p = new LinearLayout.LayoutParams(-2, -2);
            p.leftMargin = dp(10);
            return p;
        };
        footer.addView(button(tr("Touch layout", "Раскладка"), () -> openLayoutEditor(controls[0])), gap.get());
        footer.addView(button(tr("Cancel", "Отмена"), dialog::dismiss), gap.get());
        java.util.function.BooleanSupplier applySettings = () -> {
            java.util.Map<String, String> launcherChoices = new java.util.HashMap<>();
            for (RunnableChoice choice : choices) choice.save(launcherChoices);
            String rendererProblem = com.prey.staticrecomp.launcher.PreyLauncherHooks.rendererProblem(this, launcherChoices.get("renderer"));
            if (rendererProblem != null) {
                android.widget.Toast.makeText(this, rendererProblem, android.widget.Toast.LENGTH_LONG).show();
                return false;
            }
            // The launcher shows and exports the same FPS counter choice.
            if (counter[0] != (fpsLevel > 0 ? 1 : 0)) launcherChoices.put("fps_counter", Integer.toString(counter[0]));
            if (!PreyLauncherChoices.save(this, launcherChoices)) {
                android.widget.Toast.makeText(this, tr("Could not save launcher choices", "Не удалось сохранить параметры запуска"), android.widget.Toast.LENGTH_LONG).show();
                return false;
            }
            PortPreferences.Editor edit = prefs.edit().putInt("touch_scale", controls[0])
                .putString("fps_counter", Integer.toString(counter[0]))
                .putFloat("touchSensitivity", look[0] / 100f)
                .putBoolean("crosshairCentered", center[0] == 1)
                .putInt("uiScale", uiScale[0])
                .putBoolean("menuTiltByGyro", menuTilt[0] == 1)
                .putInt("shadowMode", shadows[0])
                .putBoolean("cheatsEnabled", cheats[0] == 1)
                .putBoolean("preorderBonus", preorder[0] == 1)
                .putInt("resolutionHeight", heights[resolution[0]])
                .putBoolean("stickSprint", autoSprint[0] == 1)
                .putInt("weaponTap", weaponTap[0])
                .putBoolean("weaponWheel", weaponWheel[0] == 1)
                .putBoolean("weaponSwipe", weaponSwipe[0] == 1)
                .putBoolean("weaponButtons", weaponButtons[0] == 1)
                .putBoolean("showAllGameButtons", allButtons[0] == 1)
                .putBoolean("touchAcceleration", accel[0] == 1)
                .putBoolean("touchInvertY", invert[0] == 1)
                .putInt("touchStick", stick[0])
                .putInt("touchGyroMode", gyroMode[0])
                .putFloat("touchGyroSensitivity", gyro[0] / 100f)
                .putFloat("touchOpacity", opacity[0] / 100f)
                .putBoolean("touchLeftHanded", hand[0] == 1)
                .putBoolean("phoneVibration", vibration[0] == 1)
                .putInt("vibrationStrength", strength[0]);
            if (render[0] == 0) edit.remove("render_scale");
            else edit.putInt("render_scale", render[0]);
            if (uiResolutionEdited[0]) {
                if (uiResolution[0] == 0) edit.remove("ui_resolution");
                else edit.putInt("ui_resolution", UI_RESOLUTIONS[uiResolution[0]]);
            }
            if (!edit.commit()) return false;
            publishPreorderEnv();
            publishPortSettings();
            for (int id : selectedCheats) if (!nativeQueueCheat(id)) {
                android.widget.Toast.makeText(this, tr("Command unavailable", "Команда недоступна"),
                        android.widget.Toast.LENGTH_SHORT).show();
                break;
            }
            Log.i("PreyPort", "PREY_PORT_SETTINGS render=" + getRenderScalePercent() + " height=" + getResolutionHeight()
                + " ui=" + getUiScalePercent() + " centered=" + getCrosshairCentered() + " menuTilt=" + getMenuTiltByGyro()
                + " shadows=" + getShadowMode() + " cheats=" + getCheatsEnabled()
                + " preorder=" + (getPreorderBonus() ? 1 : 0) + " stickSprint=" + autoSprint[0]
                + " showAll=" + allButtons[0] + " weaponTap=" + weaponTap[0]
                + " weaponWheel=" + weaponWheel[0] + " weaponSwipe=" + weaponSwipe[0]);
            touch.reloadSettings();
            nativeVirtualGamepad(vibration[0] == 1);
            if (vibration[0] == 0 && phoneVibrator != null) { phoneVibrator.cancel(); rumbleAmplitude = 0; }
            if (counter[0] != (fpsLevel > 0 ? 1 : 0)) applyFpsCounter(counter[0]);
            dialog.dismiss();
            return true;
        };
        applyEditionSettings = applySettings;
        footer.addView(button(tr("Apply", "Применить"), () -> applySettings.getAsBoolean()), gap.get());
        shell.addView(footer);
        dialog.setContentView(shell);
        dialog.setOnDismissListener(d -> { applyEditionSettings = null; portDialogs = Math.max(0, portDialogs - 1); });
        dialog.show();
        android.view.Window window = dialog.getWindow();
        if (window != null) {
            window.setBackgroundDrawableResource(android.R.color.transparent);
            window.setLayout(Math.min(dp(760), getResources().getDisplayMetrics().widthPixels - dp(24)),
                    getResources().getDisplayMetrics().heightPixels - dp(24));
            window.setDimAmount(.75f);
        }
    }

    /** The layout editor over a preview of the controls; Save reloads the live overlay. */
    private void openLayoutEditor(int scalePercent) {
        if (touch == null || isFinishing() || (layoutEditor != null && layoutEditor.isShowing())) return;
        ++portDialogs;
        setGameplay(false);
        layoutEditor = new TouchLayoutEditor(this, touchHost, scalePercent, () -> touch.reloadSettings());
        layoutEditor.setOnDismissListener(d -> {
            layoutEditor = null;
            portDialogs = Math.max(0, portDialogs - 1);
        });
        layoutEditor.show();
    }

    @Override public void onWindowFocusChanged(boolean focused) {
        nativePadFocus(focused && resumed);
        nativeSplitFocus(focused && resumed);
        if (!focused) showSplitControls(false);
        if (touch != null) touch.focusChanged(focused);
        super.onWindowFocusChanged(focused);
        updateMenuSensor();
    }

    @Override protected void onResume() {
        super.onResume();
        ScreenshotCapture.active(this, true);
        resumed = true;
        nativePadFocus(hasWindowFocus());
        nativeSplitFocus(hasWindowFocus());
        if (deferredEdition != null) {
            String target = deferredEdition; deferredEdition = null;
            uiHandler.post(() -> editionUnavailable("base".equals(target)));
        }
        InputManager inputManager = getSystemService(InputManager.class);
        if (inputManager != null && !gamepadListenerRegistered) {
            inputManager.registerInputDeviceListener(gamepadListener, uiHandler);
            gamepadListenerRegistered = true;
        }
        refreshGamepadState();
        updateMenuSensor();
        nativeAudioPaused(false);
        if (fps != null && fpsLevel > 0) fps.start();
    }

    @Override protected void onPause() {
        ScreenshotCapture.active(this, false);
        resumed = false;
        nativePadFocus(false);
        nativeSplitFocus(false);
        InputManager inputManager = getSystemService(InputManager.class);
        if (inputManager != null && gamepadListenerRegistered) {
            inputManager.unregisterInputDeviceListener(gamepadListener);
            gamepadListenerRegistered = false;
        }
        showSplitControls(false);
        updateMenuSensor();
        if (phoneVibrator != null) { phoneVibrator.cancel(); rumbleAmplitude = 0; }
        if (touch != null) touch.release();
        if (fps != null) fps.stop();
        if (shaderProgress != null) shaderProgress.update(false);
        nativeAudioPaused(true);
        super.onPause();
    }

    @Override protected void onDestroy() {
        if (audioRoutes != null) audioRoutes.close();
        ScreenshotCapture.destroy(this);
        showSplitControls(false);
        if (layoutEditor != null) { layoutEditor.dismiss(); layoutEditor = null; }
        if (fps != null) fps.stop();
        if (fpsPanel != null) getWindowManager().removeViewImmediate(fpsPanel);
        if (touch != null) {
            uiHandler.removeCallbacks(uiModePoll);
            touch.release();
            getWindowManager().removeViewImmediate(touch);
        }
        super.onDestroy();
        // The native exit path flushes and uses _exit; do not race it with SIGKILL here.
    }

    @Override public void onBackPressed() {
        gameBack();
    }
}
