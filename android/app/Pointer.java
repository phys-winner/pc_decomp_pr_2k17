package com.prey.staticrecomp;

import android.app.Activity;
import android.util.Log;
import android.view.PointerIcon;
import android.view.View;

public final class Pointer {
    private Pointer() {}

    /** Enqueue the icon change. The caller treats a true return as acceptance, not as apply completion. */
    public static boolean show(final Activity activity, final boolean visible) {
        if (activity == null || activity.isFinishing() || activity.isDestroyed()) {
            Log.e("PreyPointer", "ANDROID_POINTER_FAILED stage=activity_stopped accepted=0");
            return false;
        }
        final int type = visible ? PointerIcon.TYPE_ARROW : PointerIcon.TYPE_NULL;
        try {
            activity.runOnUiThread(new Runnable() {
                @Override public void run() {
                    if (activity.isFinishing() || activity.isDestroyed()) return;
                    View decor = activity.getWindow().getDecorView();
                    PointerIcon icon = PointerIcon.getSystemIcon(activity, type);
                    if (icon == null) {
                        Log.e("PreyPointer", "ANDROID_POINTER_FAILED stage=null_icon type=" + type);
                        return;
                    }
                    decor.setPointerIcon(icon);
                    Log.i("PreyPointer", "ANDROID_POINTER_APPLIED visible=" + (visible ? 1 : 0) + " type=" + type);
                }
            });
        } catch (RuntimeException failure) {
            Log.e("PreyPointer", "ANDROID_POINTER_FAILED stage=enqueue", failure);
            return false;
        }
        return true;
    }

    /** Cover the cutout and hide the system bars. Returns landscape real size, or {0,0}. */
    public static int[] fillDisplay(final Activity activity) {
        final int[] size = new int[] {0, 0};
        if (activity == null || activity.isFinishing() || activity.isDestroyed()) return size;
        if (android.os.Looper.myLooper() == android.os.Looper.getMainLooper()) {
            applyFill(activity, size);
            return size;
        }
        final Object gate = new Object();
        synchronized (gate) {
            activity.runOnUiThread(new Runnable() {
                @Override public void run() {
                    synchronized (gate) {
                        applyFill(activity, size);
                        gate.notifyAll();
                    }
                }
            });
            try {
                gate.wait(2500);
            } catch (InterruptedException interrupted) {
                Thread.currentThread().interrupt();
            }
        }
        return size;
    }

    private static void applyFill(Activity activity, int[] size) {
        try {
            if (activity.isFinishing() || activity.isDestroyed()) return;
            android.view.Window window = activity.getWindow();
            View decor = window.getDecorView();
            decor.setSystemUiVisibility(
                View.SYSTEM_UI_FLAG_LAYOUT_STABLE
                | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN
                | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION
                | View.SYSTEM_UI_FLAG_FULLSCREEN
                | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION
                | View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY);
            if (android.os.Build.VERSION.SDK_INT >= 28) {
                android.view.WindowManager.LayoutParams params = window.getAttributes();
                params.layoutInDisplayCutoutMode = android.view.WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES;
                if (android.os.Build.VERSION.SDK_INT >= 30)
                    params.layoutInDisplayCutoutMode = android.view.WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_ALWAYS;
                window.setAttributes(params);
            }
            if (android.os.Build.VERSION.SDK_INT >= 30) {
                window.setDecorFitsSystemWindows(false);
                android.view.WindowInsetsController bars = window.getInsetsController();
                if (bars != null) {
                    bars.setSystemBarsBehavior(android.view.WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
                    bars.hide(android.view.WindowInsets.Type.systemBars());
                }
            }
            if (android.os.Build.VERSION.SDK_INT >= 30) {
                android.graphics.Rect bounds = activity.getWindowManager().getMaximumWindowMetrics().getBounds();
                size[0] = Math.max(bounds.width(), bounds.height());
                size[1] = Math.min(bounds.width(), bounds.height());
            }
            if (size[0] <= 0 || size[1] <= 0) {
                android.view.Display display = activity.getDisplay();
                if (display == null) display = activity.getWindowManager().getDefaultDisplay();
                android.graphics.Point point = new android.graphics.Point();
                display.getRealSize(point);
                size[0] = Math.max(point.x, point.y);
                size[1] = Math.min(point.x, point.y);
            }
            Log.i("PreyDisplay", "PREY_DISPLAY_FILL " + size[0] + "x" + size[1]);
        } catch (RuntimeException failure) {
            Log.e("PreyDisplay", "PREY_DISPLAY_FILL_FAIL", failure);
            size[0] = 0;
            size[1] = 0;
        }
    }
}
