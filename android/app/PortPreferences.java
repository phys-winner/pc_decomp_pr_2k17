package com.prey.staticrecomp.launcher;

import java.util.HashMap;
import java.util.Map;
import java.util.Properties;

/** A game-process snapshot for hot input callbacks. Merge edits under the launcher's file lock. */
public final class PortPreferences {
    private final String name;
    private final Properties values;

    public PortPreferences(String name) {
        this.name = name;
        values = State.read(PreyStorage.portDir, name);
    }

    public String getString(String key, String fallback) { return values.getProperty(key, fallback); }
    public boolean contains(String key) { return values.containsKey(key); }
    public boolean getBoolean(String key, boolean fallback) {
        String value = getString(key, "");
        return "true".equalsIgnoreCase(value) || (!"false".equalsIgnoreCase(value) && fallback);
    }
    public int getInt(String key, int fallback) {
        try { return Integer.parseInt(getString(key, "")); } catch (NumberFormatException invalid) { return fallback; }
    }
    public float getFloat(String key, float fallback) {
        try { return Float.parseFloat(getString(key, "")); } catch (NumberFormatException invalid) { return fallback; }
    }

    public Editor edit() { return new Editor(); }
    public final class Editor {
        private final Map<String, String> changes = new HashMap<>();
        public Editor putString(String key, String value) { changes.put(key, value); return this; }
        public Editor putInt(String key, int value) { return putString(key, Integer.toString(value)); }
        public Editor putFloat(String key, float value) { return putString(key, Float.toString(value)); }
        public Editor putBoolean(String key, boolean value) { return putString(key, Boolean.toString(value)); }
        public Editor remove(String key) { return putString(key, null); }
        public void apply() { commit(); }
        public boolean commit() {
            if (!State.update(PreyStorage.portDir, name, this::merge)) return false;
            merge(values); return true;
        }
        private void merge(Properties target) {
            changes.forEach((k,v) -> { if (v == null) target.remove(k); else target.setProperty(k, v); });
        }
    }
}
