package com.prey.staticrecomp;

import android.graphics.Color;
import android.view.Gravity;
import android.view.View;
import android.widget.TextView;

/** BioShock ShaderProgress's packed snapshot contract, with an idle-hidden, input-transparent card. */
final class ShaderProgress extends TextView {
    static final long COUNT_MASK = (1L << 30) - 1, COMPILING = 1L << 60;
    private static native long snapshot();
    static int total(long value) { return (int)(value & COUNT_MASK); }
    static int done(long value) { return (int)Math.min(total(value), (value >>> 30) & COUNT_MASK); }
    static boolean show(long value, boolean menu) { return menu && total(value) > 0 && (value & COMPILING) != 0; }
    private final String label;

    static String label(String language) {
        switch (language) {
        case "ru": return "Подготовка шейдеров";
        case "de": return "Shader vorbereiten";
        case "pl": return "Przygotowywanie shaderów";
        case "fr": return "Préparation des shaders";
        case "it": return "Preparazione shader";
        case "es": return "Preparando sombreadores";
        case "cs": return "Příprava shaderů";
        default: return "Preparing shaders";
        }
    }
    ShaderProgress(android.content.Context context) {
        super(context);
        label = label(com.prey.staticrecomp.launcher.Launch.language(context));
        setTextSize(12);
        setTextColor(Color.WHITE);
        setBackgroundColor(0xD0121619);
        int pad = Math.round(8 * getResources().getDisplayMetrics().density);
        setPadding(pad, pad, pad, pad);
        setGravity(Gravity.CENTER);
        setClickable(false);
        setFocusable(false);
        setImportantForAccessibility(IMPORTANT_FOR_ACCESSIBILITY_NO);
        setVisibility(View.GONE);
    }
    void update(boolean menu) {
        long value = snapshot();
        boolean visible = show(value, menu);
        setVisibility(visible ? View.VISIBLE : View.GONE);
        if (visible) setText(label + "  " + done(value) + " / " + total(value));
    }
}
