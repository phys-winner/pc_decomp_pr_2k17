package port.launcher;

import java.io.File;
import java.io.FileInputStream;
import java.io.FileNotFoundException;
import java.io.IOException;
import java.io.InputStream;
import java.security.MessageDigest;
import java.security.NoSuchAlgorithmException;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;

/** Files a part pins by SHA-256 (port.json "sha256"), for a port whose compiled code works with one
 *  exact file of the game: another store's or an older version is named before Play instead of
 *  ending the game's start. A file that cannot be read says nothing here; the game's own check
 *  decides then. The digests are kept with what identifies the file (its size and time, or the
 *  archive's fingerprint and entry), so a matching file is read whole once. Never on the UI thread. Plain Java. */
final class Pinned {
    static final String CACHE = "pinned";
    private static final int CACHED = 32;

    /* bootstrap.c accepts PreyDll.dll only up to MAX_IMAGE. Other ports may pin larger files. */
    private static boolean tooLarge(String path, long size) {
        return size > (64L << 20) && path.endsWith("Binaries/Danielle/x64/Release/PreyDll.dll");
    }

    /** The archive a part is played from, opened anew for each read. */
    interface Archive { FileInputStream open() throws IOException; }

    private Pinned() { }

    /** The first pinned file of the part that is another version; null when all fit or are unreadable.
     *  index and archive: of a part played from its archive, else null. */
    static String mismatch(File state, Spec.Part part, File root, File index, Archive archive) {
        try {
            return check(state, part, root, index, archive);
        } catch (Failure corrupt) {
            throw new java.io.UncheckedIOException(corrupt);
        }
    }

    static String check(File state, Spec.Part part, File root, File index, Archive archive) throws Failure {
        for (Map.Entry<String, String> pin : part.sha256.entrySet()) {
            String path = pin.getKey();
            if (!part.required.contains(path)) continue;
            try {
                if (differs(path, archive == null ? ofFile(state, root, path, pin.getValue()) : ofArchive(state, root, index, archive, path, pin.getValue()), pin.getValue()))
                    return path;
            } catch (Failure failure) {
                throw failure;
            } catch (IOException | RuntimeException e) {
                Work.warn("cannot check the version of " + path + ", the game checks it: " + e, e);
            }
        }
        return null;
    }

    /** A mixed pick keeps per-edition registrations. Never publish its whole root as a new default. */
    static final class Selection {
        final List<Spec.Part> accepted = new ArrayList<>();
        String rejected;
        Failure corrupt;
        String selected;

        void add(Spec.Part part, String edition, String wrong) {
            if (wrong != null) {
                if (rejected == null) rejected = wrong;
            } else {
                if (!edition.isEmpty()) part.importEdition = edition;
                accepted.add(part);
            }
        }

        List<Spec.Part> registrations(Spec.Part original) {
            return rejected == null && corrupt == null ? java.util.Collections.singletonList(original) : accepted;
        }
    }

    private static Iterable<String> editions(Spec.Part part) {
        return part.requiredByEdition.isEmpty() ? java.util.Collections.singleton("") : part.requiredByEdition.keySet();
    }

    static Selection folder(File state, Spec.Part part, File folder) throws IOException {
        Selection result = new Selection();
        for (String id : editions(part)) {
            Spec.Part edition = Install.editionPart(part, id, false);
            if (!Install.missing(edition, folder).isEmpty()) continue;
            result.add(edition, id, check(state, edition, folder, null, null));
        }
        return result;
    }

    static String pick(File state, Spec.Part part, File folder) throws IOException {
        Selection result = folder(state, part, folder);
        return result.accepted.isEmpty() ? result.rejected : null;
    }

    /** Check all complete editions before an import, including those following the first match. */
    static String pick(Zip zip, List<Install.ArchivePart> plans) throws Failure {
        return pick(zip, plans, null);
    }

    static String pick(Zip zip, List<Install.ArchivePart> plans, String selected) throws Failure {
        for (Install.ArchivePart plan : plans) {
            for (Install.ArchivePart each : plan.served()) {
                if (each.part.sha256.isEmpty()) continue;
                Map<String, Zip.Entry> entries = new HashMap<>();
                for (int i = 0; i < each.paths.size(); ++i) entries.put(each.paths.get(i).toLowerCase(Locale.ROOT), each.entries.get(i));
                Selection result = new Selection();
                result.selected = selected;
                boolean selectedFits = false;
                for (String id : editions(each.part)) {
                    Spec.Part edition = Install.editionPart(each.part, id, false);
                    if (!holds(entries, edition.required)) continue;
                    try {
                        String wrong = mismatch(zip, entries, edition);
                        result.add(edition, id, wrong);
                        if (id.equals(selected) && wrong == null) selectedFits = true;
                    } catch (Failure bad) {
                        // Only a direct mount can leave the damaged stored file unread.
                        if (bad.code != Failure.CORRUPT || plans.size() != 1 || !plan.also.isEmpty()
                                || !each.part.mount || each.compressed != 0 || id.equals(selected)) throw bad;
                        result.corrupt = bad;
                    }
                }
                if (result.corrupt != null && !selectedFits) throw result.corrupt;
                if (result.rejected != null && result.accepted.isEmpty()) return result.rejected;
                each.selection = result;
            }
        }
        return null;
    }

    private static String mismatch(Zip zip, Map<String, Zip.Entry> entries, Spec.Part part) throws Failure {
        for (Map.Entry<String, String> pin : part.sha256.entrySet()) {
            Zip.Entry entry = part.required.contains(pin.getKey()) ? entries.get(pin.getKey().toLowerCase(Locale.ROOT)) : null;
            if (entry == null) continue;
            if (tooLarge(pin.getKey(), entry.size)) return pin.getKey();
            try (InputStream in = zip.open(entry)) {
                String found = checkedDigest(in, entry.size, entry.crc, entry.name);
                if (in.read() != -1) throw new Failure(Failure.CORRUPT, entry.name);
                if (differs(pin.getKey(), found, pin.getValue())) return pin.getKey();
            } catch (Failure bad) {
                throw bad;
            } catch (java.util.zip.ZipException | java.io.EOFException bad) {
                throw new Failure(Failure.CORRUPT, entry.name);
            } catch (IOException e) {
                throw Failure.of(e);
            }
        }
        return null;
    }

    private static String checkedDigest(InputStream in, long size, long crc, String path) throws IOException {
        java.util.zip.CRC32 actual = new java.util.zip.CRC32();
        String found = digest(new java.util.zip.CheckedInputStream(in, actual), size);
        if (actual.getValue() != crc) throw new Failure(Failure.CORRUPT, path);
        return found;
    }

    /* The native bootstrap opens physical files case-sensitively, including every parent directory. */
    static String sidecarPath(Spec.Part part, String path) {
        for (String pin : part.sha256.keySet()) {
            String canonical = Install.mountPrefix(part) + pin;
            if (canonical.equalsIgnoreCase(path)) return canonical;
            // Keep siblings in the same directory, even on a case-sensitive filesystem.
            for (int end = canonical.lastIndexOf('/'); end >= 0; end = canonical.lastIndexOf('/', end - 1))
                if (path.regionMatches(true, 0, canonical, 0, end + 1))
                    return canonical.substring(0, end + 1) + path.substring(end + 1);
        }
        return path;
    }

    private static boolean holds(Map<String, Zip.Entry> entries, List<String> required) {
        for (String path : required) {
            String want = path.toLowerCase(Locale.ROOT);
            boolean found = !path.endsWith("/") && entries.containsKey(want);
            if (path.endsWith("/")) for (String name : entries.keySet()) if (name.startsWith(want)) { found = true; break; }
            if (!found) return false;
        }
        return true;
    }

    private static boolean differs(String path, String found, String pinned) {
        if (found.equalsIgnoreCase(pinned)) return false;
        Work.warn("another version of the game: " + path + " is " + found + ", the port needs " + pinned, null);
        return true;
    }

    /** The kept digests did not match what the game found: the next check reads the files again. */
    static void forget(File state) { State.update(state, CACHE, java.util.Properties::clear); }

    /** Inode and change time: a file put in another's place with its size and time kept (a restored backup, an
     *  unpacked archive) is told apart. Empty where Android cannot say. */
    private static String identity(File file) {
        try {
            android.system.StructStat stat = android.system.Os.stat(file.getPath());
            return stat.st_ino + ":" + stat.st_ctime + ":";
        } catch (Exception | LinkageError e) {
            return "";
        }
    }

    private static String ofFile(File state, File root, String path, String expected) throws IOException {
        File file = Install.child(root, path);
        if (file == null || !file.isFile()) throw new FileNotFoundException(path);
        long size = file.length(), time = file.lastModified();
        if (tooLarge(path, size)) return "oversized";
        String key = "file:" + file.getAbsolutePath(), stamp = size + ":" + time + ":" + identity(file);
        String saved = saved(state, key, stamp);
        if (time > 0 && expected.equalsIgnoreCase(saved)) return saved;
        String digest;
        try (FileInputStream in = new FileInputStream(file)) { digest = digest(in, size); }
        if (file.length() != size || file.lastModified() != time) throw new IOException("changed while it was read: " + file);
        if (time > 0 && expected.equalsIgnoreCase(digest)) save(state, key, stamp + digest);
        return digest;
    }

    private static String ofArchive(File state, File sidecar, File index, Archive archive, String path, String expected) throws IOException {
        StoredArchive.Located at = StoredArchive.locate(index, path);
        if (at == null) throw new FileNotFoundException(path);
        if (at.sidecar) return ofFile(state, sidecar, path, expected);
        if (tooLarge(path, at.size)) return "oversized";
        /* Older cache entries were not CRC checked. A fresh registration also gets its own index. */
        String key = "archive-crc:" + index.getAbsolutePath() + ":" + at.fingerprint + ":" + path;
        String stamp = at.offset + ":" + at.size + ":" + at.crc + ":";
        String saved = saved(state, key, stamp);
        if (saved != null) return saved;
        String digest;
        try (FileInputStream in = archive.open()) {
            in.getChannel().position(at.offset);
            digest = checkedDigest(in, at.size, at.crc, path);
        }
        save(state, key, stamp + digest);
        return digest;
    }

    private static String saved(File state, String key, String stamp) {
        String value = State.read(state, CACHE).getProperty(key, "");
        return value.startsWith(stamp) && value.length() == stamp.length() + 64 ? value.substring(stamp.length()) : null;
    }

    private static void save(File state, String key, String value) {
        State.update(state, CACHE, values -> {
            if (values.size() >= CACHED) values.clear();
            values.setProperty(key, value);
        });
    }

    /** SHA-256 of the next size bytes; a shorter stream is an error. */
    static String digest(InputStream in, long size) throws IOException {
        MessageDigest digest;
        try { digest = MessageDigest.getInstance("SHA-256"); }
        catch (NoSuchAlgorithmException e) { throw new AssertionError(e); }
        byte[] buffer = new byte[1 << 18];
        for (long left = size; left > 0;) {
            int n = in.read(buffer, 0, (int) Math.min(buffer.length, left));
            if (n <= 0) throw new java.io.EOFException("ends " + left + " bytes early");
            digest.update(buffer, 0, n);
            left -= n;
        }
        return hex(digest.digest());
    }

    static String hex(byte[] bytes) {
        StringBuilder text = new StringBuilder(bytes.length * 2);
        for (byte b : bytes) text.append(Character.forDigit((b >> 4) & 15, 16)).append(Character.forDigit(b & 15, 16));
        return text.toString();
    }
}
