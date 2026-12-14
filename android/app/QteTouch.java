package com.prey.staticrecomp;

import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Rect;
import android.os.SystemClock;
import android.view.HapticFeedbackConstants;
import android.view.MotionEvent;
import android.view.View;

/** Contextual mash target; independent of the player's hidden gameplay controls. */
final class QteTouch {
    private static native String nativeState();
    private static native int nativeBinding(int action);
    private static native long nativeFrames();
    private static native void nativeEdge(int binding, boolean down);
    static native void nativeTouch();
    private final View view;
    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final QtePulse pulse;
    private int action, binding, pointer = -1, progress = -1;
    private boolean visible, russian, vibration, focused = true;
    private float x, y, radius;
    QteTouch(View view) {
        this.view = view;
        pulse = new QtePulse(down -> nativeEdge(binding, down));
    }
    void update(boolean allowed, boolean russian, boolean vibration) {
        this.russian = russian; this.vibration = vibration;
        String[] parts = nativeState().split("\\|", -1);
        int next = 0;
        try {
            if (allowed && parts.length == 4 && parts[0].equals("1")) next = Integer.parseInt(parts[1]);
            progress = parts.length == 4 ? Integer.parseInt(parts[2]) : -1;
        } catch (NumberFormatException ignored) { next = 0; }
        if (next < 1 || next > 3) next = 0;
        if (action != next) {
            cancel(); action = next;
            binding = next == 0 ? 0 : nativeBinding(next);
        }
        visible = next != 0;
        if (visible) { view.removeCallbacks(tick); view.post(tick); view.invalidate(); }
    }
    void cancel() {
        pulse.cancel(); pointer = -1; visible = false;
        view.removeCallbacks(tick); view.invalidate();
    }
    boolean active() { return visible; }
    void focusChanged(boolean value) { focused = value; if (!value) cancel(); }
    boolean ownsKey(int key) { return visible && key > 0 && binding == key; }
    int mouseMask() { return visible && binding >= -4 && binding < 0 ? -binding : 0; }
    private final Runnable tick = new Runnable() {
        @Override public void run() {
            if (!visible || !view.isShown() || !focused) { cancel(); return; }
            // Parent polls the leased native state every 50 ms, including without input.
            pulse.tick(SystemClock.uptimeMillis(), nativeFrames());
            view.invalidate(); view.postDelayed(this, 10);
        }
    };
    void draw(Canvas canvas, Rect safe) {
        if (!visible) return;
        float dp = view.getResources().getDisplayMetrics().density;
        radius = Math.min(58 * dp, Math.min(view.getWidth(), view.getHeight()) * .13f);
        x = Math.max(safe.left + radius, view.getWidth() - safe.right - Math.max(radius + 16 * dp, view.getWidth() * .24f));
        y = Math.max(safe.top + radius, Math.min(view.getHeight() - safe.bottom - radius, view.getHeight() * .50f));
        float glow = (float)(.5 + .5 * Math.sin(SystemClock.uptimeMillis() / 160.0));
        paint.setStyle(Paint.Style.FILL); paint.setColor(pulse.down() ? 0xEEB96D15 : 0xE51A2028);
        canvas.drawCircle(x, y, radius, paint);
        paint.setStyle(Paint.Style.STROKE); paint.setStrokeWidth((3 + glow * 2) * dp); paint.setColor(0xFFFFAE42);
        canvas.drawCircle(x, y, radius - 3 * dp, paint);
        if (progress >= 0 && progress <= 1000) {
            paint.setColor(0xFF85E8BB); paint.setStrokeWidth(5 * dp);
            canvas.drawArc(x-radius+6*dp,y-radius+6*dp,x+radius-6*dp,y+radius-6*dp,-90,progress*.36f,false,paint);
        }
        paint.setStyle(Paint.Style.FILL); paint.setTextAlign(Paint.Align.CENTER); paint.setTextSize(17 * dp); paint.setColor(0xFFFFFFFF);
        canvas.drawText(action == 2 ? (russian ? "Пригнуться" : "Get down") : (russian ? "Вырваться" : "Break free"), x, y, paint);
        paint.setTextSize(11 * dp);
        canvas.drawText(russian ? "Жмите / удерживайте" : "Tap / hold", x, y + 20 * dp, paint);
    }
    boolean touch(MotionEvent event) {
        if (!visible) return false;
        int kind = event.getActionMasked(), i = event.getActionIndex(), id = event.getPointerId(i);
        if ((kind == MotionEvent.ACTION_DOWN || kind == MotionEvent.ACTION_POINTER_DOWN) && pointer < 0 &&
            Math.hypot(event.getX(i)-x, event.getY(i)-y) <= radius) {
            nativeTouch(); pointer = id;
            pulse.start(SystemClock.uptimeMillis(), nativeFrames());
            if (vibration) view.performHapticFeedback(HapticFeedbackConstants.VIRTUAL_KEY);
            view.invalidate(); return true;
        }
        if ((kind == MotionEvent.ACTION_UP || kind == MotionEvent.ACTION_POINTER_UP) && id == pointer) {
            pointer = -1; pulse.lift(); return true;
        }
        return false;
    }
}
