package port.launcher;

import android.app.Activity;
import android.content.ComponentName;
import android.content.Context;
import android.content.Intent;
import android.content.pm.ShortcutInfo;
import android.content.pm.ShortcutManager;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.drawable.Icon;
import java.util.*;

/** Strict public frontend contract, shortcuts and a cross-task startup reservation. */
final class Frontend {
    static final String EXTRA_EDITION = "edition", GAME_EXTRA = "frontend", START = "frontend-start";
    static final long START_MS = 15000;
    static String action(Context c) { return c.getPackageName() + ".action.LAUNCH"; }

    /** Empty means last played. No caller-supplied path, renderer or command is accepted. */
    static String parse(String action, String expectedAction, Set<String> keys, Object edition, boolean hasPayload) {
        if ((action != null && !action.equals(expectedAction)) || hasPayload) throw new IllegalArgumentException("Unsupported frontend intent");
        if (keys == null || keys.isEmpty()) return "";
        if (keys.size() != 1 || !keys.contains(EXTRA_EDITION) || !(edition instanceof String))
            throw new IllegalArgumentException("Only the string extra edition is supported");
        if ("prey".equals(edition)) return "base";
        if ("whiplash".equals(edition)) return "whiplash";
        throw new IllegalArgumentException("edition must be prey or whiplash");
    }

    static final int WAIT = 0, RESUME = 1, GUIDANCE = 2, PLAY = 3;
    static int route(boolean foreground, boolean initializing, boolean running, boolean starting, boolean ready) {
        if (!foreground) return WAIT;
        if (running) return RESUME;
        if (initializing || starting) return WAIT;
        return ready ? PLAY : GUIDANCE;
    }

    static String last(Context c) {
        String last = State.get(c, State.CHOICES, "last.edition", "base");
        return "whiplash".equals(last) ? "whiplash" : "base";
    }

    static boolean starting(Context c) {
        long time = State.getLong(State.read(State.privateFolder(c), START), "time", -START_MS);
        long age = android.os.SystemClock.elapsedRealtime() - time;
        return age >= 0 && age < START_MS;
    }
    static boolean claimStart(Context c) {
        final boolean[] claimed = {false};
        boolean saved = State.update(State.privateFolder(c), START, p -> {
            long now = android.os.SystemClock.elapsedRealtime(), age = now - State.getLong(p, "time", -START_MS);
            if (age >= 0 && age < START_MS) return;
            p.setProperty("time", Long.toString(now)); claimed[0] = true;
        });
        return saved && claimed[0];
    }
    static void clearStart(Context c) { State.update(State.privateFolder(c), START, Properties::clear); }

    private static String shortcutSignature;
    static synchronized void shortcuts(Context c, Set<String> installed) {
        if (!"com.prey.staticrecomp".equals(c.getPackageName())) return;
        String signature = Texts.language(c) + installed.contains("base") + installed.contains("whiplash");
        if (signature.equals(shortcutSignature)) return;
        ShortcutManager manager = c.getSystemService(ShortcutManager.class);
        if (manager == null || manager.isRateLimitingActive()) return;
        try {
            List<ShortcutInfo> shortcuts = new ArrayList<>();
            List<String> enabled = new ArrayList<>(), disabled = new ArrayList<>();
            for (String edition : Arrays.asList("base", "whiplash")) {
                String id = "play-" + edition;
                if (!installed.contains(edition)) { disabled.add(id); continue; }
                enabled.add(id);
                Intent intent = new Intent(action(c)).setComponent(new ComponentName(c.getPackageName(), c.getPackageName() + ".Launch"))
                    .putExtra(EXTRA_EDITION, edition.equals("base") ? "prey" : "whiplash");
                shortcuts.add(new ShortcutInfo.Builder(c, id).setShortLabel(Texts.shortcutLabel(c, edition))
                    .setLongLabel(Texts.shortcutLabel(c, edition)).setIcon(icon(edition.equals("whiplash")))
                    .setActivity(new ComponentName(c, LauncherActivity.class)).setIntent(intent).build());
            }
            manager.removeDynamicShortcuts(disabled);
            manager.disableShortcuts(disabled, Texts.t(c, Texts.EDITION_FILES_MISSING));
            manager.enableShortcuts(enabled);
            if (manager.setDynamicShortcuts(shortcuts)) shortcutSignature = signature;
        } catch (RuntimeException error) { android.util.Log.w("Launcher", "frontend shortcuts", error); }
    }

    private static Icon icon(boolean moon) {
        Bitmap bitmap = Bitmap.createBitmap(96, 96, Bitmap.Config.ARGB_8888);
        Canvas canvas = new Canvas(bitmap); Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
        paint.setColor(moon ? 0xff102323 : 0xff0a1422); canvas.drawCircle(48, 48, 46, paint);
        paint.setColor(moon ? 0xffffa45c : 0xff7fd6e8);
        if (moon) {
            canvas.drawCircle(46, 44, 27, paint);
            paint.setColor(0xff102323); canvas.drawCircle(57, 35, 24, paint);
            paint.setColor(0xff7bd8d1); canvas.drawRect(20, 76, 76, 80, paint);
        } else {
            canvas.drawRect(43, 16, 53, 80, paint);
            canvas.drawRect(23, 31, 73, 38, paint); canvas.drawRect(29, 59, 67, 66, paint);
        }
        return Icon.createWithBitmap(bitmap);
    }
}
