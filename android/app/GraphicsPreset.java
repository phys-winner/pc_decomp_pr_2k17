package com.prey.staticrecomp;

import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.NoSuchFileException;
import java.nio.file.Path;
import java.nio.file.StandardCopyOption;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

/** Set CryEngine's saved preset before it loads the profile. All other cfg bytes are opaque. */
final class GraphicsPreset {
    private static final Pattern SPEC = Pattern.compile(
            "(?im)^[\\t ]*(sys_spec(?:_\\w+)?)[\\t ]*=[\\t ]*([^\\s;]+)");
    private static final String PREVIOUS_DEFAULT = "2";

    /** Resolution is a separate choice from quality, including profiles saved by older APKs.
     * An explicit old 20% choice is intentional; only Auto/missing/invalid choices use 50%.
     */
    static int renderScale(String choice, int savedOverride) {
        if (savedOverride >= 20 && savedOverride <= 100) return savedOverride;
        if (choice != null) try {
            int scale = Integer.parseInt(choice);
            if (scale >= 20 && scale <= 100) return scale;
        } catch (NumberFormatException ignored) { }
        return 50;
    }

    static String prepare(Path cfg, int defaultSpec, boolean migratePrevious) throws IOException {
        String original;
        try {
            original = new String(Files.readAllBytes(cfg), StandardCharsets.ISO_8859_1);
        } catch (NoSuchFileException missing) {
            original = "";
        }
        Matcher spec = SPEC.matcher(original);
        boolean hasMaster = false;
        boolean hasQuality = false;
        StringBuffer updated = new StringBuffer();
        while (spec.find()) {
            hasQuality = true;
            hasMaster |= spec.group(1).equalsIgnoreCase("sys_spec");
            if (!migratePrevious || !PREVIOUS_DEFAULT.equals(spec.group(2))) return "saved";
            spec.appendReplacement(updated, Matcher.quoteReplacement(
                    original.substring(spec.start(), spec.start(2)) + defaultSpec));
        }
        if (hasQuality) {
            if (!hasMaster) return "saved";
            spec.appendTail(updated);
        } else {
            updated.append(original).append("\r\nsys_spec = ").append(defaultSpec).append("\r\n");
        }
        Files.createDirectories(cfg.getParent());
        Path tmp = Files.createTempFile(cfg.getParent(), "preset-", ".tmp");
        try {
            Files.write(tmp, updated.toString().getBytes(StandardCharsets.ISO_8859_1));
            Files.move(tmp, cfg, StandardCopyOption.ATOMIC_MOVE, StandardCopyOption.REPLACE_EXISTING);
        } finally {
            Files.deleteIfExists(tmp);
        }
        return hasQuality ? "migrated-low" : "default-low";
    }

    /** Potato graphics: every saved sys_spec / sys_spec_* value becomes 1 (Low) at each start. */
    static String forceLowest(Path cfg) throws IOException {
        String original;
        try {
            original = new String(Files.readAllBytes(cfg), StandardCharsets.ISO_8859_1);
        } catch (NoSuchFileException missing) {
            original = "";
        }
        Matcher spec = SPEC.matcher(original);
        boolean hasMaster = false;
        StringBuffer updated = new StringBuffer();
        while (spec.find()) {
            hasMaster |= spec.group(1).equalsIgnoreCase("sys_spec");
            spec.appendReplacement(updated, Matcher.quoteReplacement(
                    original.substring(spec.start(), spec.start(2)) + "1"));
        }
        spec.appendTail(updated);
        if (!hasMaster) updated.append("\r\nsys_spec = 1\r\n");
        String result = updated.toString();
        if (result.equals(original)) return "potato-unchanged";
        Files.createDirectories(cfg.getParent());
        Path tmp = Files.createTempFile(cfg.getParent(), "preset-", ".tmp");
        try {
            Files.write(tmp, result.getBytes(StandardCharsets.ISO_8859_1));
            Files.move(tmp, cfg, StandardCopyOption.ATOMIC_MOVE, StandardCopyOption.REPLACE_EXISTING);
        } finally {
            Files.deleteIfExists(tmp);
        }
        return "potato-low";
    }
}
