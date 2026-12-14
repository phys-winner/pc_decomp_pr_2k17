package port.launcher;

import android.app.ApplicationExitInfo;
import android.content.Context;
import android.os.Build;
import java.io.File;
import java.io.InputStream;
import java.io.RandomAccessFile;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.util.LinkedHashMap;
import java.util.Locale;

/** Local, bounded evidence only. Never exports filenames from guest I/O or device identifiers. */
final class CrashEvidence {
    static final int CAP = 32768, TAIL = 262144;

    static String redact(String text) {
        return text.replaceAll("(?:/[^\\s:]+)+", "<path>")
            .replaceAll("(?i)\\b(?:serial|android_id|device_id)\\s*[=:]\\s*\\S+", "<identifier>");
    }

    static boolean userRemovedTask(ApplicationExitInfo exit) {
        if (exit.getReason() == ApplicationExitInfo.REASON_USER_REQUESTED) return true;
        if (exit.getReason() != ApplicationExitInfo.REASON_OTHER || exit.getStatus() != 0) return false;
        String text = exit.getDescription();
        if (text == null) return false;
        text = text.toLowerCase(Locale.ROOT).replace('-', ' ');
        return text.contains("swipeupclean") || text.contains("remove task") || text.contains("remove by pid");
    }

    private static File bundle(Context context) { return new File(context.getFilesDir(), "crash-evidence.txt"); }

    static synchronized void capture(Context context, ApplicationExitInfo exit, String reason) {
        try {
            File target = bundle(context);
            String marker = "Exit timestamp: " + exit.getTimestamp() + "\n";
            if (target.isFile() && tail(target, CAP).startsWith(marker)) return;
            reason = redact(reason);
            if (reason.length() > 512) reason = reason.substring(0, 512);
            StringBuilder report = new StringBuilder(marker).append("Reason: ").append(reason)
                .append("\nStatus: ").append(exit.getStatus()).append("\n");
            // Read only diagnostic categories; keep the latest STOP, memory and identity snapshots.
            File locator = new File(context.getFilesDir(), "port-storage.path");
            try { if (locator.isFile() && locator.length() < 4096) {
                File root = new File(tail(locator, 4096).trim());
                File log = new File(root, "native.log");
                for (String name : new String[] {"native.log.previous", "native-qa.log", "native-qa.log.previous"}) {
                    File candidate = new File(root, name);
                    if (candidate.isFile() && candidate.lastModified() > log.lastModified()) log = candidate;
                }
                report.append(logSummary(log));
            } } catch (java.io.IOException unavailable) { report.append("Native log: unavailable\n"); }
            if (Build.VERSION.SDK_INT >= 31 && exit.getReason() == ApplicationExitInfo.REASON_CRASH_NATIVE) {
                try (InputStream stream = exit.getTraceInputStream()) {
                    Tombstone tombstone = Tombstone.read(stream);
                    if (tombstone != null) tombstone.addTo(report);
                } catch (Exception unavailable) { report.append("\nTombstone: unavailable"); }
            }
            String text = redact(report.toString());
            // ASCII output makes the byte bound exact even for arbitrary system descriptions.
            text = text.replaceAll("[^\\x20-\\x7e\\n\\t]", "?");
            if (text.length() > CAP) text = text.substring(0, CAP);
            File temp = new File(context.getFilesDir(), "crash-evidence.tmp");
            Files.write(temp.toPath(), text.getBytes(StandardCharsets.UTF_8));
            File previous = new File(target.getPath() + ".previous");
            File older = new File(target.getPath() + ".previous2");
            if (previous.isFile()) Files.move(previous.toPath(), older.toPath(), java.nio.file.StandardCopyOption.REPLACE_EXISTING);
            if (target.isFile()) Files.move(target.toPath(), previous.toPath(), java.nio.file.StandardCopyOption.REPLACE_EXISTING);
            Files.move(temp.toPath(), target.toPath(), java.nio.file.StandardCopyOption.REPLACE_EXISTING);
        } catch (Exception unavailable) { android.util.Log.w("Launcher", "crash evidence unavailable"); }
    }

    static String logSummary(File log) throws java.io.IOException {
        LinkedHashMap<String, String> latest = new LinkedHashMap<>();
        String head = "";
        if (log.isFile()) try (java.io.FileInputStream input = new java.io.FileInputStream(log)) {
            byte[] data = new byte[32768]; int count = input.read(data);
            if (count > 0) head = new String(data, 0, count, StandardCharsets.UTF_8);
        }
        for (String line : (head + "\n" + tail(log, TAIL)).split("\n")) {
            if (line.length() > 2048) continue;
            for (String tag : new String[] {"STOP", "PREY_MEM", "PREY_SCHED ", "PREY_EDITION", "PREY_BUILD", "PREY_APK", "PREY_PLAYTEST", "RDVK_GPU", "RDVK_DIAG", "PREY_RENDERER", "PREY_TURNIP"}) {
                if (line.startsWith(tag)) {
                    String key = tag;
                    if (tag.equals("PREY_BUILD")) {
                        int begin = line.indexOf("library="), end = begin < 0 ? -1 : line.indexOf(' ', begin);
                        key += begin >= 0 ? line.substring(begin, end < 0 ? line.length() : end) : "apk";
                    }
                    latest.put(key, redact(line)); break;
                }
            }
        }
        return String.join("\n", latest.values()) + "\n";
    }

    private static String tail(File file, int cap) throws java.io.IOException {
        if (!file.isFile()) return "";
        try (RandomAccessFile in = new RandomAccessFile(file, "r")) {
            int size = (int)Math.min(in.length(), cap);
            in.seek(in.length() - size);
            byte[] data = new byte[size]; in.readFully(data);
            return new String(data, StandardCharsets.UTF_8);
        }
    }

    static String summary(Context context) {
        try {
            String result = tail(bundle(context), CAP);
            if (!result.isEmpty()) return "\nCrash evidence:\n" + result;
            File locator = new File(context.getFilesDir(), "port-storage.path");
            if (!locator.isFile() || locator.length() >= 4096) return "";
            result = logSummary(new File(tail(locator, 4096).trim(), "native.log"));
            if (result.length() > CAP) result = result.substring(0, CAP);
            return result.trim().isEmpty() ? "" : "\nNative evidence:\n" + result;
        } catch (Exception unavailable) { return ""; }
    }
}
