package com.prey.staticrecomp.launcher;

import android.app.Application;
import android.content.Context;
import android.system.Os;
import android.util.AtomicFile;
import android.util.Log;
import java.io.*;
import java.nio.channels.FileLock;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.LinkOption;
import java.nio.file.NoSuchFileException;
import java.nio.file.attribute.BasicFileAttributes;
import java.util.Map;

/** Resolve once before the launcher, probe service or NativeActivity starts in each process. */
public final class PreyStorage extends Application {
    static File portDir;
    private static File retailProfile;
    private static int migratedFiles;
    private static boolean fallback;
    interface Progress { void update(String name, long copied, long total, int files); }
    private static Progress progress;

    /** Called before NativeActivity starts; QA always retains its private, disposable profile. */
    public static File configureProfile(Context context, String name) {
        File profile = "profile-qa".equals(name) ? new File(context.getFilesDir(), "profile-qa") : retailProfile;
        if (!profile.getAbsolutePath().equals(Os.getenv("PREY_PROFILE_DIR"))) publishProfile(profile);
        return profile;
    }

    private static void publishProfile(File profile) {
        String status = "PREY_STORAGE userdata=" + portDir.getAbsolutePath() +
                " profile=" + profile.getAbsolutePath() + " migrated=" + migratedFiles +
                " fallback=" + (fallback ? 1 : 0);
        try {
            Os.setenv("PREY_PROFILE_DIR", profile.getAbsolutePath(), true);
            Os.setenv("PREY_STORAGE_STATUS", status, true);
        } catch (Exception error) { throw new IllegalStateException("Cannot publish Prey profile", error); }
        Log.i("PreyPort", status);
    }

    public static File probe(Context context) { return new File(State.folder(context), "probe.txt"); }

    @Override public void onCreate() {
        super.onCreate();
        GameAccess.recoverBeforeStorage(this);
        if (getProcessName().equals(getPackageName() + ":launcher")) {
            // Let the launcher draw before its background initialization copies userdata.
            portDir = getFilesDir();
            File locator = new File(portDir, "port-storage.path");
            try {
                if (locator.isFile()) {
                    File previous = new File(new String(Files.readAllBytes(locator.toPath()), StandardCharsets.UTF_8));
                    if (new File(previous, "launcher").isDirectory()) {
                        portDir = previous;
                        State.sharedFolder = new File(previous, "launcher");
                    }
                }
            } catch (IOException | SecurityException error) {
                Log.w("PreyPort", "Cannot read previous storage location", error);
            }
            return;
        }
        initializeStorage();
    }

    static void migrateWithProgress(Context context) {
        PreyStorage storage = (PreyStorage) context.getApplicationContext();
        if (!(context instanceof android.app.Activity)) { storage.migrateStorage(null); return; }
        android.app.Activity activity = (android.app.Activity) context;
        android.os.Handler ui = new android.os.Handler(android.os.Looper.getMainLooper());
        android.app.ProgressDialog[] dialog = new android.app.ProgressDialog[1];
        String language = Launch.language(context);
        String title, completed;
        switch (language) {
        case "ru": title = "Перенос userdata"; completed = "Файлов перенесено: "; break;
        case "de": title = "userdata übertragen"; completed = "Übertragene Dateien: "; break;
        case "pl": title = "Przenoszenie userdata"; completed = "Przeniesione pliki: "; break;
        default: title = "Transferring userdata"; completed = "Files transferred: "; break;
        }
        long[] lastUpdate = {0};
        int[] lastFiles = {-1};
        try {
            storage.migrateStorage((name, copied, total, files) -> {
                long now = android.os.SystemClock.elapsedRealtime();
                if (files == lastFiles[0] && now - lastUpdate[0] < 100) return;
                lastUpdate[0] = now;
                lastFiles[0] = files;
                int percent = total == 0 ? 100 : (int) Math.min(100, 100.0 * copied / total);
                String message = completed + files + "\n" + name + "\n" +
                        String.format(java.util.Locale.ROOT, "%.1f / %.1f MiB (%d%%)", copied / 1048576.0, total / 1048576.0, percent);
                ui.post(() -> {
                    if (activity.isFinishing() || activity.isDestroyed()) return;
                    if (dialog[0] == null) {
                        dialog[0] = new android.app.ProgressDialog(activity);
                        dialog[0].setTitle(title);
                        dialog[0].setProgressStyle(android.app.ProgressDialog.STYLE_HORIZONTAL);
                        dialog[0].setCancelable(false);
                        dialog[0].setMax(100);
                        dialog[0].setProgressPercentFormat(null);
                        dialog[0].setProgressNumberFormat(null);
                        dialog[0].setMessage(message);
                        dialog[0].show();
                    }
                    dialog[0].setMessage(message);
                    dialog[0].setProgress(percent);
                });
            });
        } finally {
            ui.post(() -> { if (dialog[0] != null) dialog[0].dismiss(); });
        }
    }

    void migrateStorage(Progress listener) {
        progress = listener;
        try { initializeStorage(); }
        finally { progress = null; }
    }

    private void initializeStorage() {
        GameAccess.recoverBeforeStorage(this);
        File files = getFilesDir(), oldLauncher = State.privateFolder(this);
        AtomicFile locator = new AtomicFile(new File(files, "port-storage.path"));
        try (RandomAccessFile file = new RandomAccessFile(new File(files, "port-storage.lock"), "rw");
             FileLock lock = file.getChannel().lock()) {
            File previous = null;
            if (locator.getBaseFile().isFile()) {
                previous = new File(new String(locator.readFully(), StandardCharsets.UTF_8));
                File choices = new File(previous, "launcher/choices.properties");
                if (choices.isFile()) State.sharedFolder = choices.getParentFile();
            }
            File game = Launch.folder(this, "prey", "game");
            Spec spec = Spec.get(this);
            Spec.Part part = spec.distribution("prey").part("game");
            if (game == null || game.toPath().startsWith(files.toPath()) ||
                    (Storage.allFiles(this) && game.equals(spec.resolve(this, part.fallbackFolder)) &&
                     !Install.present(part, game))) game = spec.storageRoot();
            File legacy = new File(game, "userdata");
            boolean shared = Storage.allFiles(this);
            File target = shared ? new File(spec.storageRoot(), "userdata") : legacy;
            retailProfile = new File(files, "profile");
            fallback = !shared;
            try {
                if (shared) {
                    File marker = new File(target, ".public-storage-v1");
                    File profile = new File(target, "profile");
                    if (!marker.isFile()) {
                        copyTreeMissing(legacy, target);
                        // The launcher may have switched to the shared install already; its old
                        // app-owned userdata can still contain settings/logs without game files.
                        copyTreeMissing(new File(spec.resolve(this, part.fallbackFolder), "userdata"), target);
                        if (previous != null && !previous.equals(files)) copyTreeMissing(previous, target);
                        copyTreeMissing(retailProfile, profile);
                    }
                    ensureDirectory(profile);
                    // Check profile writability even when migration completed on an earlier run.
                    File probe = File.createTempFile(".profile-probe-", ".tmp", profile);
                    if (!probe.delete()) throw new IOException("Cannot remove storage probe " + probe);
                    initialize(target, previous, oldLauncher);
                    if (!marker.isFile()) writeMarker(marker);
                    retailProfile = profile;
                } else {
                    initialize(target, previous, oldLauncher);
                }
                portDir = target;
                State.sharedFolder = new File(target, "launcher");
            } catch (IOException | SecurityException error) {
                Log.w("PreyPort", "PREY_STORAGE_FALLBACK " + target + " -> " + legacy, error);
                fallback = true;
                retailProfile = new File(files, "profile");
                try {
                    if (!shared) throw error; // Preserve the original no-access fallback.
                    initialize(legacy, previous, oldLauncher);
                    portDir = legacy;
                    State.sharedFolder = new File(legacy, "launcher");
                } catch (IOException | SecurityException legacyError) {
                    Log.w("PreyPort", "PREY_STORAGE_FALLBACK " + legacy + " -> " + files, legacyError);
                    State.sharedFolder = null;
                    portDir = files;
                    migratePreferences(files, previous);
                }
            }
            byte[] path = portDir.getAbsolutePath().getBytes(StandardCharsets.UTF_8);
            FileOutputStream out = locator.startWrite();
            try { out.write(path); locator.finishWrite(out); }
            catch (IOException error) { locator.failWrite(out); throw error; }
            Os.setenv("PREY_PORT_DIR", portDir.getAbsolutePath(), true);
            publishProfile(retailProfile);
            Log.i("PreyPort", "PREY_PORT_DIR " + portDir);
        } catch (Exception error) {
            throw new IllegalStateException("Cannot initialize Prey port storage", error);
        }
    }

    private void initialize(File dir, File previous, File oldLauncher) throws IOException {
        File launcher = new File(dir, "launcher");
        if (!launcher.isDirectory() && !launcher.mkdirs() && !launcher.isDirectory())
            throw new IOException("Cannot create " + launcher);
        // Opening read/write checks access on each process start, including after a permission change.
        try (RandomAccessFile probe = new RandomAccessFile(new File(dir, ".storage-v1"), "rw")) {
            if (probe.length() != 0) return;
            File priorLauncher = previous == null ? oldLauncher : new File(previous, "launcher");
            for (File source : new File[]{priorLauncher, oldLauncher}) {
                File[] entries = source.listFiles();
                if (entries == null) continue;
                for (File entry : entries) {
                    String name = entry.getName();
                    if (name.endsWith(".properties") || name.startsWith("probe.") ||
                        name.startsWith("fatal-") || name.startsWith("renderer-failure-"))
                        copyMissing(entry, new File(launcher, name));
                }
            }
            migratePreferences(dir, previous);
            if (previous != null) copyMissing(new File(previous, "rdvk-guard.txt"), new File(dir, "rdvk-guard.txt"));
            copyMissing(new File(getFilesDir(), "rdvk-guard.txt"), new File(dir, "rdvk-guard.txt"));
            probe.write(1);
            probe.getFD().sync();
        }
    }

    private void migratePreferences(File dir, File previous) throws IOException {
        migratePreference(dir, previous, "prey-port", "prey_graphics");
        migratePreference(dir, previous, "prey-touch-layout", "prey_touch_layout");
    }

    private void migratePreference(File dir, File previous, String name, String legacy) throws IOException {
        File target = new File(dir, name + ".properties");
        if (previous != null) copyMissing(new File(previous, target.getName()), target);
        copyMissing(new File(getFilesDir(), target.getName()), target);
        if (target.exists()) return;
        Map<String, ?> old = getSharedPreferences(legacy, MODE_PRIVATE).getAll();
        if (!State.update(dir, name, values -> old.forEach((key, value) ->
                values.setProperty(key, String.valueOf(value))))) throw new IOException("Cannot migrate " + target);
    }

    private static void ensureDirectory(File dir) throws IOException {
        if (Files.isSymbolicLink(dir.toPath()) ||
                (!dir.isDirectory() && !dir.mkdirs() && !dir.isDirectory()))
            throw new IOException("Cannot create storage directory " + dir);
    }

    private static void writeMarker(File marker) throws IOException {
        File temporary = File.createTempFile(".prey-marker-", ".tmp", marker.getParentFile());
        try {
            try (FileOutputStream done = new FileOutputStream(temporary)) {
                done.write(1);
                done.getFD().sync();
            }
            Files.move(temporary.toPath(), marker.toPath());
        } finally {
            if (temporary.exists() && !temporary.delete())
                Log.w("PreyPort", "Cannot remove migration marker temporary " + temporary);
        }
    }

    private static void copyTreeMissing(File source, File target) throws IOException {
        if (source.getCanonicalFile().equals(target.getCanonicalFile())) return;
        BasicFileAttributes attrs;
        try { attrs = Files.readAttributes(source.toPath(), BasicFileAttributes.class, LinkOption.NOFOLLOW_LINKS); }
        catch (NoSuchFileException missing) { return; }
        if (attrs.isDirectory()) {
            ensureDirectory(target);
            File[] entries = source.listFiles();
            if (entries == null) throw new IOException("Cannot list " + source);
            for (File entry : entries) {
                // These markers describe the destination, never the source installation.
                if (entry.getName().equals(".storage-v1") || entry.getName().equals(".public-storage-v1")) continue;
                copyTreeMissing(entry, new File(target, entry.getName()));
            }
        } else if (attrs.isRegularFile()) {
            copyMissing(source, target);
        } else {
            throw new IOException("Unsupported migration source " + source);
        }
    }

    private static void copyMissing(File source, File target) throws IOException {
        if (target.exists() || !source.isFile()) return;
        ensureDirectory(target.getParentFile());
        // A failed copy leaves no partial destination that a retry could mistake for a save.
        // Move without REPLACE_EXISTING also preserves files created since the existence check.
        File temporary = File.createTempFile(".prey-migrate-", ".tmp", target.getParentFile());
        try {
            try (FileInputStream in = new FileInputStream(source);
                 FileOutputStream out = new FileOutputStream(temporary)) {
                byte[] buffer = new byte[8192];
                long copied = 0, total = in.getChannel().size();
                if (progress != null) progress.update(source.getName(), 0, total, migratedFiles);
                int n;
                while ((n = in.read(buffer)) != -1) {
                    out.write(buffer, 0, n);
                    copied += n;
                    if (progress != null) progress.update(source.getName(), copied, total, migratedFiles);
                }
                out.getFD().sync();
            }
            Files.move(temporary.toPath(), target.toPath());
            migratedFiles++;
            if (progress != null) progress.update(source.getName(), source.length(), source.length(), migratedFiles);
        } finally {
            if (temporary.exists() && !temporary.delete())
                Log.w("PreyPort", "Cannot remove migration temporary " + temporary);
        }
    }
}
