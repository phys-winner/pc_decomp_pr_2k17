package com.prey.staticrecomp.launcher;

import android.app.Application;
import android.content.Context;
import android.system.Os;
import android.util.AtomicFile;
import android.util.Log;
import java.io.*;
import java.nio.channels.FileLock;
import java.nio.charset.StandardCharsets;
import java.util.Map;

/** Resolve once before the launcher, probe service or NativeActivity starts in each process. */
public final class PreyStorage extends Application {
    static File portDir;

    public static File probe(Context context) { return new File(State.folder(context), "probe.txt"); }

    @Override public void onCreate() {
        super.onCreate();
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
            File target = new File(game, "userdata");
            try {
                initialize(target, previous, oldLauncher);
                portDir = target;
                State.sharedFolder = new File(target, "launcher");
            } catch (IOException | SecurityException error) {
                Log.w("PreyPort", "PREY_STORAGE_FALLBACK " + target + " -> " + files, error);
                State.sharedFolder = null;
                portDir = files;
                migratePreferences(files, previous);
            }
            byte[] path = portDir.getAbsolutePath().getBytes(StandardCharsets.UTF_8);
            FileOutputStream out = locator.startWrite();
            try { out.write(path); locator.finishWrite(out); }
            catch (IOException error) { locator.failWrite(out); throw error; }
            Os.setenv("PREY_PORT_DIR", portDir.getAbsolutePath(), true);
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

    private static void copyMissing(File source, File target) throws IOException {
        if (target.exists() || !source.isFile()) return;
        AtomicFile file = new AtomicFile(target);
        try (FileInputStream in = new FileInputStream(source)) {
            FileOutputStream out = file.startWrite();
            try {
                byte[] buffer = new byte[8192];
                int n;
                while ((n = in.read(buffer)) != -1) out.write(buffer, 0, n);
                file.finishWrite(out);
            } catch (IOException error) { file.failWrite(out); throw error; }
        }
    }
}
