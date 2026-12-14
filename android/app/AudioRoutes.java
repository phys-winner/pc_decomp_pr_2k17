package com.prey.staticrecomp;

import android.media.AudioDeviceCallback;
import android.media.AudioDeviceInfo;
import android.media.AudioManager;
import android.os.Handler;
import android.os.Looper;
import java.util.HashSet;
import java.util.Set;

/** Observes output topology only. Native reopening runs on the existing audio waker. */
final class AudioRoutes extends AudioDeviceCallback {
    private final AudioManager manager;
    private Set<Integer> outputs;
    private static native void changed();

    AudioRoutes(android.content.Context context) {
        manager = context.getSystemService(AudioManager.class);
        if (manager != null) {
            outputs = snapshot();
            manager.registerAudioDeviceCallback(this, new Handler(Looper.getMainLooper()));
        }
    }
    private Set<Integer> snapshot() {
        Set<Integer> result = new HashSet<>();
        for (AudioDeviceInfo device : manager.getDevices(AudioManager.GET_DEVICES_OUTPUTS)) result.add(device.getId());
        return result;
    }
    private void update() {
        Set<Integer> next = snapshot();
        if (!next.equals(outputs)) { outputs = next; changed(); }
    }
    @Override public void onAudioDevicesAdded(AudioDeviceInfo[] devices) { update(); }
    @Override public void onAudioDevicesRemoved(AudioDeviceInfo[] devices) { update(); }
    void close() { if (manager != null) manager.unregisterAudioDeviceCallback(this); }
}
