package com.prey.staticrecomp.launcher;

import android.content.Context;
import java.util.Map;

/** The in-game panel and launcher edit the same choices. The launcher's normal
 * renderer compatibility checks still run at launch. */
public final class PreyLauncherChoices {
    private PreyLauncherChoices() {}

    public static void recordExit(Context context, int code) {
        State.put(context, State.launch("prey"), "exit", Integer.toString(code));
        Launch.cleanEditionExit(context, code);
    }

    private static String stateKey(String key) {
        return key.equals("renderer") ? "renderer.prey" : "option." + key;
    }

    public static String get(Context context, String key) {
        return State.get(context, State.CHOICES, stateKey(key), "");
    }

    public static boolean save(Context context, Map<String, String> choices) {
        return State.update(context, State.CHOICES, values -> choices.forEach((key, value) -> {
            if (key.equals("fps_counter")) values.setProperty(HudField.KEY, Integer.toString(HudField.mask(values, values.getProperty("option.fps_counter", "0"))));
            if (value.isEmpty()) values.remove(stateKey(key));
            else values.setProperty(stateKey(key), value);
        }));
    }
}
