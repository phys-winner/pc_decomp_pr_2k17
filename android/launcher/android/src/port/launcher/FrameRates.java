package port.launcher;

/** Display cadence policy, independent of Android for host regression checks. */
public final class FrameRates {
    private FrameRates() { }

    public static boolean even(float hz, int fps) {
        if (!Float.isFinite(hz) || hz < 1 || fps < 1) return false;
        int divisor = Math.round(hz / fps);
        return divisor >= 1 && Math.abs(hz - divisor * fps) < .6f;
    }

    /** Prefer the historical 120/90/60 modes; otherwise an even multiple, then fastest. */
    public static int best(float[] rates, int fps) {
        int best = -1;
        float score = Float.MAX_VALUE;
        float preferred = fps == 30 ? 60 : fps == 45 ? 90 : fps == 40 || fps == 60 ? 120 : fps;
        for (int i = 0; i < rates.length; ++i) {
            float hz = rates[i];
            if (!Float.isFinite(hz) || hz < 1) continue;
            float candidate = fps <= 0 ? -hz : even(hz, fps) ? Math.abs(hz - preferred) : 10000 - hz;
            if (candidate < score) { score = candidate; best = i; }
        }
        return best;
    }
}
