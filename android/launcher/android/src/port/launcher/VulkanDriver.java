package port.launcher;

import android.content.Context;
import android.net.Uri;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.io.RandomAccessFile;
import java.nio.charset.StandardCharsets;
import java.util.Enumeration;
import java.util.regex.Matcher;
import java.util.regex.Pattern;
import java.util.zip.ZipEntry;
import java.util.zip.ZipFile;
import java.nio.file.AtomicMoveNotSupportedException;
import java.nio.file.StandardCopyOption;

/** The player's app-local Vulkan driver, stored and checked separately for each GPU family. */
enum VulkanDriver {
    TURNIP("turnip"), PANVK("panvk");

    private final String kind, key, titleKey;
    private static final long MAX_SIZE = 256L << 20;
    /** Shorter than an ELF64 header plus one program header: a helper, not the driver. */
    private static final long STUB_SIZE = 64 + 56;
    private static final Pattern LIBRARY = Pattern.compile("\"libraryName\"\\s*:\\s*\"([^\"\\\\]+)\"");
    private static final Pattern NAME = Pattern.compile("\"name\"\\s*:\\s*\"((?:[^\"\\\\]|\\\\.)*)\"");

    VulkanDriver(String kind) {
        this.kind = kind;
        key = kind + ".driver";
        titleKey = kind + ".title";
    }

    File folder(Context context) { return new File(State.privateFolder(context), kind); }

    /** The player's driver; null for the port's own (or when its file has gone). */
    File chosen(Context context) {
        String name = State.get(context, State.CHOICES, key, "");
        File file = name.isEmpty() || name.indexOf('/') >= 0 || name.indexOf('\\') >= 0
            ? null : new File(folder(context), name);
        return file != null && file.isFile() ? file : null;
    }

    /** The driver's name for the player: its package's own, else the library's. */
    String title(Context context) {
        File file = chosen(context);
        return file == null ? "" : State.get(context, State.CHOICES, titleKey, file.getName());
    }

    /** What the driver check depends on: empty for the port's own driver. */
    static String identity(File file) {
        return file == null ? "" : file.getName() + ":" + file.length() + ":" + file.lastModified();
    }

    /** Copies the picked file (a content Uri, or a path of the built-in browser) and makes the driver in
     *  it the player's; returns its title. IOException with the reason when it is no driver. */
    String install(Context context, Uri uri, File path) throws IOException {
        File dir = folder(context);
        if (!dir.isDirectory() && !dir.mkdirs()) throw new IOException("cannot create " + dir);
        deleteParts(dir);
        File picked = File.createTempFile("picked-", ".part", dir);
        long expected = path != null ? path.length() : declaredSize(context, uri);
        try {
            try (InputStream in = path != null ? new FileInputStream(path) : context.getContentResolver().openInputStream(uri);
                 FileOutputStream out = new FileOutputStream(picked)) {
                if (in == null) throw new IOException("the file cannot be read");
                long copied = copy(in, out, MAX_SIZE);
                out.getFD().sync();
                if (expected >= 0 && copied != expected) throw new IOException("incomplete copy");
            }
            String name = path != null ? path.getName() : Storage.displayName(context, uri, null);
            String[] driver = unpack(picked, name, dir);
            return select(context, new File(dir, driver[0]), driver[1]);
        } finally {
            picked.delete();
        }
    }

    /** Back to the port's own driver; external libraries stay cached until cleanup. */
    void reset(Context context) throws IOException {
        if (!State.update(context, State.CHOICES, values -> {
            values.remove(key);
            values.remove(titleKey);
        })) throw new IOException("cannot save the selected driver");
    }

    /** The driver of a picked file into dir: {library file name, title}. A ZIP is a driver package
     *  (meta.json's libraryName, else its only .so); anything else must be the library itself. */
    String[] unpack(File picked, String pickedName, File dir) throws IOException {
        /* No deleteParts(dir) here: install()'s picked copy is itself a .part in dir, and deleting it
         * made every picker import fail with ENOENT. install() clears stale parts before the copy. */
        byte[] magic = new byte[4];
        try (RandomAccessFile in = new RandomAccessFile(picked, "r")) {
            if (in.read(magic) != 4) throw new IOException("the file is empty");
        }
        if (magic[0] == 'P' && magic[1] == 'K' && magic[2] == 3 && magic[3] == 4) {
            try (ZipFile zip = new ZipFile(picked)) {
                ZipEntry meta = zip.getEntry("meta.json");
                String text = meta != null ? new String(read(zip.getInputStream(meta), 1 << 16), StandardCharsets.UTF_8) : "";
                Matcher library = LIBRARY.matcher(text), title = NAME.matcher(text);
                ZipEntry entry = library.find() ? zip.getEntry(library.group(1)) : plausible(zip);
                if (entry == null || entry.isDirectory())
                    throw new IOException(meta != null ? "the package lacks its library" : "no meta.json and no single .so in the archive");
                /* ZipFile reads the central directory. Size -1 means the stream length is unknown. */
                if (entry.getSize() < 0) throw new IOException("incomplete copy");
                String file = safe(entry.getName());
                File part = File.createTempFile("library-", ".part", dir);
                try {
                    extract(zip.getInputStream(entry), part, entry.getSize());
                    return settle(part, dir, title.find() ? unescape(title.group(1)) : file);
                } finally {
                    part.delete();
                }
            }
        }
        String file = safe(pickedName != null ? pickedName : "");
        File part = File.createTempFile("library-", ".part", dir);
        try {
            extract(new FileInputStream(picked), part, picked.length());
            return settle(part, dir, file);
        } finally {
            part.delete();
        }
    }

    /** Writes the whole source, checks the byte count, then syncs. A short read never becomes the driver. */
    private static void extract(InputStream in, File part, long expected) throws IOException {
        try (InputStream source = in; FileOutputStream out = new FileOutputStream(part)) {
            long copied = copy(source, out, MAX_SIZE);
            out.getFD().sync();
            if (expected >= 0 && copied != expected) throw new IOException("incomplete copy");
        }
    }

    /** A checked library takes its final name. */
    private String[] settle(File part, File dir, String title) throws IOException {
        check(part);
        File target = new File(dir, "lib" + kind + "-" + sha(part) + ".so");
        /* The name is the SHA-256 of these bytes. Rename only after the check, so a killed
         * copy cannot leave a short file under the full driver's name. */
        try {
            java.nio.file.Files.move(part.toPath(), target.toPath(), StandardCopyOption.ATOMIC_MOVE, StandardCopyOption.REPLACE_EXISTING);
        } catch (AtomicMoveNotSupportedException unsupported) {
            throw new IOException("cannot store the driver", unsupported);
        }
        return new String[] {target.getName(), title.trim().isEmpty() ? target.getName() : title.trim()};
    }

    /** An Android library for AArch64 whose program headers, loadable bytes and section table sit inside the file. */
    static void check(File library) throws IOException {
        byte[] header = new byte[64];
        long length = library.length();
        try (RandomAccessFile in = new RandomAccessFile(library, "r")) {
            if (length < header.length || in.read(header) != header.length) throw new IOException("too short for a library");
            boolean elf = header[0] == 0x7F && header[1] == 'E' && header[2] == 'L' && header[3] == 'F';
            if (!elf || header[4] != 2 || header[5] != 1) throw new IOException("not a 64-bit library");
            int type = u16(header, 16), machine = u16(header, 18);
            if (type != 3 || machine != 183) throw new IOException("not an AArch64 shared library");
            long phoff = u64(header, 32), shoff = u64(header, 40);
            int ehsize = u16(header, 52), phentsize = u16(header, 54), phnum = u16(header, 56);
            int shentsize = u16(header, 58), shnum = u16(header, 60);
            if (ehsize < 64 || phnum < 1 || phentsize < 56 || !inside(length, phoff, (long) phnum * phentsize))
                throw new IOException("damaged library");
            /* A real driver has a section table near the end. A truncated prefix still has e_shnum set. */
            if (shnum > 0 && (shentsize < 40 || !inside(length, shoff, (long) shnum * shentsize)))
                throw new IOException("damaged library");
            byte[] ph = new byte[phentsize];
            boolean load = false;
            for (int i = 0; i < phnum; ++i) {
                in.seek(phoff + (long) i * phentsize);
                if (in.read(ph) != phentsize) throw new IOException("damaged library");
                if (u32(ph, 0) != 1) continue; /* PT_LOAD */
                long off = u64(ph, 8), filesz = u64(ph, 32);
                if (filesz <= 0 || !inside(length, off, filesz)) throw new IOException("damaged library");
                load = true;
            }
            if (!load) throw new IOException("damaged library");
        }
    }

    /** True when [offset, offset + size) is inside a file of the given length. */
    private static boolean inside(long length, long offset, long size) {
        return offset >= 0 && size >= 0 && offset <= length && size <= length - offset;
    }

    private static int u16(byte[] b, int at) { return (b[at] & 0xFF) | (b[at + 1] & 0xFF) << 8; }

    private static int u32(byte[] b, int at) {
        return (b[at] & 0xFF) | (b[at + 1] & 0xFF) << 8 | (b[at + 2] & 0xFF) << 16 | (b[at + 3] & 0xFF) << 24;
    }

    private static long u64(byte[] b, int at) {
        long v = 0;
        for (int i = 7; i >= 0; --i) v = (v << 8) | (b[at + i] & 0xFF);
        return v;
    }

    /** The driver's .so when meta.json is absent: the only one, or the only one that is not a tiny stub. */
    private static ZipEntry plausible(ZipFile zip) {
        ZipEntry found = null;
        for (Enumeration<? extends ZipEntry> e = zip.entries(); e.hasMoreElements();) {
            ZipEntry entry = e.nextElement();
            String name = entry.getName().toLowerCase(java.util.Locale.ROOT);
            if (entry.isDirectory() || !name.endsWith(".so")) continue;
            long size = entry.getSize();
            if (size >= 0 && size < STUB_SIZE) continue;
            if (found != null) return null;
            found = entry;
        }
        return found;
    }

    static boolean damaged(Throwable error) {
        String message = error == null ? "" : String.valueOf(error.getMessage());
        return message.contains("damaged library") || message.contains("incomplete copy");
    }

    private static void deleteParts(File dir) {
        File[] parts = dir.listFiles((d, name) -> name.endsWith(".part"));
        if (parts != null) for (File part : parts) part.delete();
    }

    /** SIZE from a content URI, or -1 when the provider does not say. */
    private static long declaredSize(Context context, Uri uri) {
        if (uri == null) return -1;
        try (android.database.Cursor cursor = context.getContentResolver().query(uri,
                new String[] {android.provider.OpenableColumns.SIZE}, null, null, null)) {
            if (cursor != null && cursor.moveToFirst() && !cursor.isNull(0)) return cursor.getLong(0);
        } catch (RuntimeException ignored) { /* a provider that cannot answer still goes through the ELF check */ }
        return -1;
    }

    /** A file name the driver folder can hold: the last path component, other characters than ASCII
     *  letters, digits and ._- as '_'. */
    String safe(String name) {
        String base = name.substring(Math.max(name.lastIndexOf('/'), name.lastIndexOf('\\')) + 1);
        StringBuilder out = new StringBuilder();
        for (char c : base.toCharArray()) out.append(c < 128 && (Character.isLetterOrDigit(c) || c == '.' || c == '_' || c == '-') ? c : '_');
        String result = out.toString().replaceAll("^\\.+", "");
        if (result.isEmpty() || result.equals("picked.part")) result = "libvulkan_" + kind + ".so";
        return result.endsWith(".so") ? result : result + ".so";
    }

    private static String unescape(String text) {
        StringBuilder out = new StringBuilder();
        for (int i = 0; i < text.length(); ++i) {
            char c = text.charAt(i);
            if (c != '\\' || i + 1 == text.length()) { out.append(c); continue; }
            char next = text.charAt(++i);
            if (next == 'u' && i + 4 < text.length()) {
                try { out.append((char) Integer.parseInt(text.substring(i + 1, i + 5), 16)); i += 4; }
                catch (NumberFormatException bad) { out.append(next); }
            } else out.append(next == 'n' || next == 't' || next == 'r' ? ' ' : next);
        }
        return out.toString();
    }

    static String hex(byte[] bytes) {
        StringBuilder out = new StringBuilder(bytes.length * 2);
        for (byte b : bytes) out.append(String.format(java.util.Locale.ROOT, "%02x", b & 255));
        return out.toString();
    }

    static String sha(File file) throws IOException {
        try (InputStream in = new FileInputStream(file)) {
            java.security.MessageDigest digest = java.security.MessageDigest.getInstance("SHA-256");
            byte[] buffer = new byte[65536];
            for (int n; (n = in.read(buffer)) > 0;) digest.update(buffer, 0, n);
            return hex(digest.digest());
        } catch (java.security.NoSuchAlgorithmException impossible) { throw new AssertionError(impossible); }
    }

    String select(Context context, File file, String title) throws IOException {
        if (!file.getCanonicalFile().getParentFile().equals(folder(context).getCanonicalFile()))
            throw new IOException("driver leaves its folder");
        check(file);
        if (!State.update(context, State.CHOICES, values -> {
            values.setProperty(key, file.getName());
            values.setProperty(titleKey, title);
        })) throw new IOException("cannot save the selected driver");
        return title;
    }

    java.util.List<File> unused(Context context) {
        java.util.List<File> result = new java.util.ArrayList<>();
        File active = chosen(context), dir = folder(context);
        File[] files = dir.listFiles();
        if (files != null) for (File file : files)
            if (file.isFile() && file.getName().endsWith(".so") && !file.equals(active)) result.add(file);
        return result;
    }

    void removeUnused(Context context) throws IOException {
        for (File file : unused(context))
            if (!file.equals(chosen(context)) && !file.delete() && file.exists())
                throw new IOException("cannot delete " + file.getName());
        if (this == TURNIP) State.update(context, "turnip-cache", values -> values.entrySet().removeIf(entry -> {
            String key = (String)entry.getKey();
            String file = key.endsWith(".title") ? key.substring(0, key.length() - 6) : (String)entry.getValue();
            return !new File(folder(context), file).isFile();
        }));
    }

    private static long copy(InputStream in, OutputStream out, long limit) throws IOException {
        byte[] buffer = new byte[1 << 16];
        long total = 0;
        for (int n; (n = in.read(buffer)) > 0;) {
            total += n;
            if (total > limit) throw new IOException("larger than a driver can be");
            out.write(buffer, 0, n);
        }
        return total;
    }

    private static byte[] read(InputStream stream, int limit) throws IOException {
        try (InputStream in = stream; java.io.ByteArrayOutputStream out = new java.io.ByteArrayOutputStream()) {
            copy(in, out, limit);
            return out.toByteArray();
        }
    }
}
