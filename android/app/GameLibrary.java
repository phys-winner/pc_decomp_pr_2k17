package com.prey.staticrecomp;

import android.content.Context;
import android.content.res.AssetManager;
import android.os.SystemClock;
import android.util.Log;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.IOException;
import java.io.InputStream;
import java.nio.charset.StandardCharsets;
import java.security.MessageDigest;
import java.security.NoSuchAlgorithmException;
import java.util.HashMap;
import java.util.concurrent.ExecutionException;
import java.util.concurrent.FutureTask;

/**
 * The edition libraries (libprey_game_base.so, libprey_game_whiplash.so). A release APK carries
 * them as chunked xz in assets/native (tools/native_xz.py), a third of the deflated size. The one
 * being started is unpacked by lib/libpreyxz.so (android/unpack/unpack.c, all cores) into
 * no_backup/game-native/&lt;build&gt;/, where &lt;build&gt; names this APK's index.txt (so the libraries'
 * digests); folders of other builds are removed. The unpack writes a temporary name; only a
 * complete file (every xz stream ended, its CRC32 checked, the exact size) is renamed to the
 * library name that prey_edition.c dlopens. A development APK (no index.txt) keeps the libraries
 * in lib/. GameActivity starts the unpack in onCreate; the game thread waits for it (gameLibrary).
 */
final class GameLibrary {
    private static final String TAG = "PreyPort";
    private static native long nativeUnpack(AssetManager assets, String name, String path, long total, int chunk,
                                            int[] sizes);
    private static native long nativeUnpacked();

    private static final HashMap<String, FutureTask<String>> tasks = new HashMap<>();
    private static final Object unpackLock = new Object();
    private static boolean unpacker;
    /** The size of the library being unpacked now, 0 when none is. */
    private static volatile long unpacking;
    /** Set once the game thread has its library (or the unpack failed). */
    private static volatile boolean settled;

    private GameLibrary() { }

    /** Starts preparing `edition`'s library in the background (GameActivity.onCreate). */
    static void prefetch(Context context, String edition) {
        if (!"base".equals(edition) && !"whiplash".equals(edition)) return;
        FutureTask<String> task = task(context.getApplicationContext(), edition);
        Thread worker = new Thread(task, "prey-unpack");
        worker.setPriority(Thread.MAX_PRIORITY);
        worker.start();
    }

    /** Blocks until `edition`'s library is ready. Returns its absolute path, "" when the library is in
     *  lib/ (development APK). Never on the UI thread. */
    static String await(Context context, String edition) throws IOException {
        if (!"base".equals(edition) && !"whiplash".equals(edition)) throw new IOException("edition " + edition);
        FutureTask<String> task = task(context.getApplicationContext(), edition);
        task.run();   // no-op when the prefetch thread already runs or ran it
        try {
            return task.get();
        } catch (ExecutionException error) {
            Throwable cause = error.getCause();
            throw cause instanceof IOException ? (IOException) cause : new IOException(cause);
        } catch (InterruptedException interrupted) {
            Thread.currentThread().interrupt();
            throw new IOException("interrupted");
        } finally {
            settled = true;
        }
    }

    /** {bytes unpacked, total} of the running unpack, or null when none runs. */
    static long[] progress() {
        long total = unpacking;
        if (total <= 0) return null;
        long done;
        try { done = nativeUnpacked(); } catch (UnsatisfiedLinkError error) { done = 0; }
        return new long[] {Math.max(0, Math.min(total, done)), total};
    }

    static boolean settled() { return settled; }

    private static FutureTask<String> task(Context context, String edition) {
        synchronized (tasks) {
            FutureTask<String> task = tasks.get(edition);
            if (task == null) {
                task = new FutureTask<>(() -> prepare(context, edition));
                tasks.put(edition, task);
            }
            return task;
        }
    }

    private static String prepare(Context context, String edition) throws IOException {
        String file = "libprey_game_" + edition + ".so";
        byte[] index = index(context.getAssets());
        if (index == null) return "";   // development APK: lib/
        String[] entry = entry(index, file);
        if (entry == null) throw new IOException(file + " missing from assets/native/index.txt");
        long size = Long.parseLong(entry[1]);
        int chunk = Integer.parseInt(entry[3]);
        String[] packed = entry[4].split(",");
        int[] sizes = new int[packed.length];
        for (int i = 0; i < sizes.length; ++i) {
            sizes[i] = Integer.parseInt(packed[i]);
            if (sizes[i] <= 0) throw new IOException("bad chunk size in index.txt");
        }
        if (size <= 0 || chunk <= 0 || entry[2].length() != 64) throw new IOException("bad index.txt entry " + file);
        synchronized (unpackLock) {
            File root = new File(context.getNoBackupFilesDir(), "game-native");
            String build = buildId(index);
            File dir = new File(root, build);
            removeOtherBuilds(root, build);
            File target = new File(dir, file);
            if (target.isFile() && target.length() == size) {
                Log.i(TAG, "PREY_UNPACK reuse " + target);
                return target.getAbsolutePath();
            }
            if (!dir.isDirectory() && !dir.mkdirs()) throw new IOException("cannot make " + dir);
            File part = new File(dir, file + ".part");
            if (part.exists() && !part.delete()) throw new IOException("cannot remove " + part);
            if (target.exists() && !target.delete()) throw new IOException("cannot remove " + target);
            long free = dir.getUsableSpace();
            if (free < size + (64L << 20))
                throw new IOException("not enough storage to unpack " + file + ": " + (size >> 20) + " MB needed, "
                        + (free >> 20) + " MB free");
            if (!unpacker) {
                System.loadLibrary("preyxz");
                unpacker = true;
            }
            long started = SystemClock.elapsedRealtime(), written;
            unpacking = size;
            try {
                written = nativeUnpack(context.getAssets(), "native/" + file + ".xz", part.getAbsolutePath(), size,
                        chunk, sizes);
            } finally {
                unpacking = 0;
            }
            if (written != size || part.length() != size) {
                part.delete();
                throw new IOException("unpacking " + file + " failed (" + written + " of " + size + ")");
            }
            part.setReadOnly();
            if (!part.renameTo(target)) {
                part.delete();
                throw new IOException("cannot rename " + part);
            }
            Log.i(TAG, "PREY_UNPACK " + file + " bytes=" + size + " ms=" + (SystemClock.elapsedRealtime() - started)
                    + " dir=" + dir);
            return target.getAbsolutePath();
        }
    }

    /** The build's folder name: the first 16 hex digits of SHA-256(index.txt). */
    private static String buildId(byte[] index) throws IOException {
        try {
            byte[] digest = MessageDigest.getInstance("SHA-256").digest(index);
            StringBuilder hex = new StringBuilder();
            for (int i = 0; i < 8; ++i) hex.append(String.format("%02x", digest[i] & 0xff));
            return hex.toString();
        } catch (NoSuchAlgorithmException error) {
            throw new IOException(error);
        }
    }

    private static void removeOtherBuilds(File root, String build) {
        File[] kids = root.listFiles();
        if (kids == null) return;
        for (File kid : kids) {
            if (kid.getName().equals(build)) continue;
            deleteTree(kid);
            Log.i(TAG, "PREY_UNPACK removed old " + kid.getName());
        }
    }

    private static void deleteTree(File file) {
        File[] kids = file.listFiles();
        if (kids != null) for (File kid : kids) deleteTree(kid);
        file.delete();
    }

    /** assets/native/index.txt, or null when this APK keeps the libraries in lib/. */
    private static byte[] index(AssetManager assets) {
        try (InputStream in = assets.open("native/index.txt")) {
            return readAll(in);
        } catch (IOException e) {
            return null;
        }
    }

    /** The library's line: {name, size, sha256, chunk, packed sizes}, or null. */
    private static String[] entry(byte[] index, String file) {
        for (String line : new String(index, StandardCharsets.US_ASCII).split("\n")) {
            String[] fields = line.trim().split(" ");
            if (fields.length == 5 && fields[0].equals(file)) return fields;
        }
        return null;
    }

    private static byte[] readAll(InputStream in) throws IOException {
        ByteArrayOutputStream out = new ByteArrayOutputStream();
        byte[] buffer = new byte[4096];
        for (int n; (n = in.read(buffer)) > 0; ) out.write(buffer, 0, n);
        return out.toByteArray();
    }
}
