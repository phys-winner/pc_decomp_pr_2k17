package com.prey.staticrecomp.launcher;

import android.content.Context;
import android.app.Activity;
import android.widget.LinearLayout;
import java.util.Locale;
import java.util.Map;

/** Keeps the native Qualcomm-driver restriction visible before starting the game.
 *  Mode ids are the common ones (vulkan, vulkan-turnip, vulkan-panvk); the ids of older APKs
 *  (native_vulkan, dxvk, native_turnip, turnip, panvk) are aliases in port.json and stay accepted here,
 *  because the in-game panel and saved choices may still hold them. */
public final class PreyLauncherHooks implements PortHooks {
    @Override public String optionProblem(Context context, String key, String value) {
        if (!"fps_limit".equals(key)) return null;
        int fps;
        try { fps = Integer.parseInt(value); } catch (NumberFormatException invalid) { return "Invalid frame rate"; }
        if (fps <= 60) return null; // Existing saved values remain valid on every display.
        android.hardware.display.DisplayManager manager = context.getSystemService(android.hardware.display.DisplayManager.class);
        android.view.Display display = manager == null ? null : manager.getDisplay(android.view.Display.DEFAULT_DISPLAY);
        if (display != null) {
            android.view.Display.Mode current = display.getMode();
            for (android.view.Display.Mode mode : display.getSupportedModes())
                if (mode.getPhysicalWidth() == current.getPhysicalWidth() && mode.getPhysicalHeight() == current.getPhysicalHeight()
                        && FrameRates.even(mode.getRefreshRate(), fps)) return null;
        }
        switch (Launch.language(context)) {
        case "ru": return "Экран не поддерживает равномерный вывод с этой частотой.";
        case "de": return "Das Display unterstützt keine gleichmäßige Ausgabe mit dieser Bildrate.";
        case "pl": return "Ekran nie obsługuje równego wyświetlania przy tej liczbie klatek.";
        default: return "The display does not support an even cadence at this frame rate.";
        }
    }
    @Override public void migrate(Context context) { PreyStorage.migrateWithProgress(context); }

    @Override public void addLauncherActions(Activity activity, LinearLayout parent) {
        if (Storage.allFiles(activity)) return;
        // Ask once on upgrade; the launcher keeps Play blocked until access is granted.
        parent.post(() -> {
            if (activity.isFinishing() || activity.isDestroyed() || Storage.allFiles(activity)
                    || "1".equals(State.get(activity, State.CHOICES, "asked.preyRequiredStorage", ""))) return;
            State.put(activity, State.CHOICES, "asked.preyRequiredStorage", "1");
            Storage.requestAllFiles(activity, 0); // Android 11+ opens Settings without a request code.
        });
    }

    @Override public String rendererProblem(Context context, String mode, String gpu, String driver) {
        return problem(mode, gpu, Launch.language(context));
    }

    /** The in-game panel's check: the policy plus the hardware a Turnip or PanVK mode needs (the
     *  launcher's own renderer card checks these itself, with its own reasons). */
    public static String rendererProblem(Context context, String mode) {
        Map<String, String> report = Probe.report(context);
        String gpu = report == null ? "" : report.getOrDefault("stock.device", "");
        String language = Launch.language(context);
        String policy = problem(mode, gpu, language);
        return policy != null ? policy : hardwareProblem(mode, gpu, language);
    }

    /** The canonical id of a mode id of this or an older APK. */
    static String canonical(String mode) {
        if (mode == null) return "";
        switch (mode) {
        case "native_vulkan": case "dxvk": return "vulkan";
        case "native_turnip": case "turnip": return "vulkan-turnip";
        case "native_panvk": case "panvk": return "vulkan-panvk";
        default: return mode;
        }
    }

    static String problem(String mode, String gpu, String language) {
        if (!"vulkan".equals(canonical(mode))) return null;
        String name = gpu == null ? "" : gpu.toLowerCase(Locale.ROOT);
        if (!name.contains("adreno") && !name.contains("qualcomm")) return null;
        // Preserve the existing native guard's Qualcomm scope until a driver is verified independently.
        switch (language) {
        case "ru": return "Системный драйвер Qualcomm отключён в Prey из-за зависаний GPU. Выберите Vulkan (Turnip).";
        case "de": return "Der Qualcomm-Systemtreiber ist in Prey wegen GPU-Hängern gesperrt. Wählen Sie Vulkan (Turnip).";
        case "pl": return "Systemowy sterownik Qualcomm jest wyłączony w Prey z powodu zawieszania GPU. Wybierz Vulkan (Turnip).";
        default: return "The Qualcomm system driver is disabled in Prey because of GPU hangs. Select Vulkan (Turnip).";
        }
    }

    /** Turnip runs on Adreno only, PanVK on Mali only; an unknown GPU (no probe yet) is not refused. */
    static String hardwareProblem(String mode, String gpu, String language) {
        String id = canonical(mode), name = gpu == null ? "" : gpu.toLowerCase(Locale.ROOT);
        if (name.isEmpty()) return null;
        boolean adreno = name.contains("adreno") || name.contains("qualcomm") || name.contains("turnip");
        boolean mali = name.contains("mali") || name.contains("immortalis") || name.contains("panvk");
        if ("vulkan-turnip".equals(id) && !adreno) {
            switch (language) {
            case "ru": return "Turnip работает только на GPU Adreno.";
            case "de": return "Turnip läuft nur auf Adreno-GPUs.";
            case "pl": return "Turnip działa tylko na układach Adreno.";
            default: return "Turnip runs on Adreno GPUs only.";
            }
        }
        if ("vulkan-panvk".equals(id) && !mali) {
            switch (language) {
            case "ru": return "PanVK работает только на GPU Mali.";
            case "de": return "PanVK läuft nur auf Mali-GPUs.";
            case "pl": return "PanVK działa tylko na układach Mali.";
            default: return "PanVK runs on Mali GPUs only.";
            }
        }
        return null;
    }
}
