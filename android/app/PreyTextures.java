package com.prey.staticrecomp.launcher;

import java.io.File;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;
import org.json.JSONObject;

/** Prey's texture cache (port.json "textures.backend"; native side android/texcache/texconv.cpp in
 *  libprey_texconv.so): the BC textures of the game's encrypted PAKs re-encoded for Vulkan drivers that
 *  lack the BC formats -- BC1/2/3/7 to ASTC 6x6, BC4/BC5 (normal maps signed) to EAC R11/RG11, BC6H to
 *  ASTC 4x4 HDR -- one file per PAK in {cache root}/prey-texture-cache.  The game's files are only read.
 *  The native Vulkan renderer (android/vulkan/lib/texcache.cpp) reads the cache per format, only for the
 *  formats the selected driver lacks, so a conversion can be limited to those (selective). */
public final class PreyTextures implements TextureBackend {
    private static boolean loaded;
    private volatile String message = "";
    private volatile boolean running;
    /* cache bytes of this data set at each quality level, from the last scan; null before it */
    private volatile long[] estimates;

    private static native String nativeInspect(String game, String cache, int skip, String index, int archiveFd);
    private static native String nativeConvert(String game, String cache, int threads, int skip, int mask, String index, int archiveFd);
    private static native void nativeCancel();
    private static native long[] nativeProgress();
    private static native String nativeMessage();
    private static native String nativeRemove(String cache);

    private static synchronized void load() {
        if (!loaded) { System.loadLibrary("prey_texconv"); loaded = true; }
    }

    /** The cache folder inside the launcher's texture cache root (PORT_TEXTURE_CACHE_ROOT for the game). */
    static File folder(File cacheRoot) { return new File(cacheRoot, "prey-texture-cache"); }

    @Override public boolean canEncode(int format) { return format == ASTC; }
    @Override public boolean selective() { return true; }

    /* Source classes of texcache_format.h (bit 1 << Src) and the launcher's format names of each. */
    private static final String[][] CLASSES = {
        null,
        {"BC1_RGB", "BC1_RGB_SRGB", "BC1_RGBA", "BC1_RGBA_SRGB", "DXT1", "DXT1_SRGB"},
        {"BC2", "BC2_SRGB", "DXT2", "DXT3", "DXT3_SRGB"},
        {"BC3", "BC3_SRGB", "DXT4", "DXT5", "DXT5_SRGB"},
        {"BC4"}, {"BC4_SNORM"}, {"BC5"}, {"BC5_SNORM"}, {"BC6H_UFLOAT"}, {"BC6H_SFLOAT"},
        {"BC7", "BC7_SRGB"}};
    private static final int ALL = 0x7fe;

    static int mask(List<String> sources) {
        if (sources == null) return ALL;
        int mask = 0;
        for (String name : sources)
            for (int c = 1; c < CLASSES.length; ++c)
                if (Arrays.asList(CLASSES[c]).contains(name)) mask |= 1 << c;
        return mask;
    }

    /* The names Scan.convertedFormats reports: the launcher's names of Prey's formats (port.json textures.formats). */
    private static final String[][] SHOWN = {
        null, {"BC1_RGBA", "BC1_RGBA_SRGB"}, {"BC2", "BC2_SRGB"}, {"BC3", "BC3_SRGB"}, {"BC4"}, {"BC4_SNORM"}, {"BC5"},
        {"BC5_SNORM"}, {"BC6H_UFLOAT"}, {"BC6H_SFLOAT"}, {"BC7", "BC7_SRGB"}};

    static List<String> names(int mask) {
        List<String> out = new ArrayList<>();
        for (int c = 1; c < SHOWN.length; ++c) if ((mask & (1 << c)) != 0) out.addAll(Arrays.asList(SHOWN[c]));
        return out;
    }

    @Override public Scan scan(File game) { return scan(game, game, null, -1); }

    @Override public Scan scan(File game, File cache, File index, int archiveFd) {
        Scan s = new Scan();
        try {
            load();
            JSONObject o = new JSONObject(nativeInspect(game.getAbsolutePath(), folder(cache).getAbsolutePath(), level(cache), index == null ? null : index.getAbsolutePath(), archiveFd));
            if (o.has("error")) { s.failure = o.getString("error"); return s; }
            s.textures = o.getLong("textures");
            s.bytes = o.getLong("bytes");
            int paks = o.getInt("paks"), ready = o.getInt("ready");
            s.converted = paks > 0 && ready == paks ? ASTC : 0;
            s.convertedTextures = o.getLong("cacheTextures");
            s.convertedBytes = o.getLong("cacheBytes");
            org.json.JSONArray e = o.optJSONArray("estimates");
            if (e != null && e.length() == LEVELS) {
                long[] sizes = new long[LEVELS];
                for (int i = 0; i < LEVELS; ++i) sizes[i] = e.getLong(i);
                estimates = sizes;
            }
            if (s.converted != 0) s.convertedFormats = names(o.getInt("covers"));
        } catch (Exception | LinkageError failure) {
            s.failure = String.valueOf(failure.getMessage());
        }
        return s;
    }

    @Override public int convert(File game, int format, int threads) { return convert(game, game, format, threads, null, -1, null); }

    @Override public int convert(File game, File cache, int format, int threads, File index, int archiveFd) {
        return convert(game, cache, format, threads, index, archiveFd, null);
    }

    @Override public int convert(File game, File cache, int format, int threads, File index, int archiveFd, List<String> sources) {
        if (format != ASTC) { message = "Prey's texture cache is written in ASTC (EAC for BC4/BC5)"; return -1; }
        int mask = mask(sources);
        if (mask == 0) { message = "No texture format to convert"; return -1; }
        try {
            load();
            running = true;
            /* every core: the conversion is the only work while the launcher waits for it */
            String error = nativeConvert(game.getAbsolutePath(), folder(cache).getAbsolutePath(),
                Math.max(1, Math.min(8, threads)), level(cache), mask, index == null ? null : index.getAbsolutePath(), archiveFd);
            message = error == null ? "" : error;
            return error == null ? 0 : -1;
        } catch (LinkageError failure) {
            message = String.valueOf(failure.getMessage());
            return -1;
        } finally {
            running = false;
        }
    }

    @Override public int undo(File game) { return undo(game, game); }

    @Override public int undo(File game, File cache) {
        try {
            load();
            String error = nativeRemove(folder(cache).getAbsolutePath());
            message = error == null ? "" : error;
            return error == null ? 0 : -1;
        } catch (LinkageError failure) {
            message = String.valueOf(failure.getMessage());
            return -1;
        }
    }

    /* ---- quality: the top mips the cache leaves out (0, 1 or 2), where CryEngine may leave them out
     *      (r_texturesstreamingSkipMips rule); the engine then loads those textures without them
     *      (android/host/prey_texture_limit.c).  Kept per data set in the cache folder. */
    static final int LEVELS = 3;
    private static final String[][] LEVEL_TITLES = {
        {"Full (every mip)", "Without the top mip", "Without the two top mips"},
        {"Полное (все mip-уровни)", "Без верхнего mip-уровня", "Без двух верхних mip-уровней"},
        {"Voll (alle Mip-Stufen)", "Ohne die oberste Mip-Stufe", "Ohne die zwei obersten Mip-Stufen"},
        {"Pełna (wszystkie poziomy mip)", "Bez najwyższego poziomu mip", "Bez dwóch najwyższych poziomów mip"}};

    private static File levelFile(File cache) { return new File(folder(cache), "quality"); }

    static int level(File cache) {
        try {
            byte[] bytes = java.nio.file.Files.readAllBytes(levelFile(cache).toPath());
            int level = Integer.parseInt(new String(bytes, "US-ASCII").trim());
            return level >= 0 && level < LEVELS ? level : 0;
        } catch (Exception failure) {
            return 0;
        }
    }

    @Override public List<String> qualities(android.content.Context context, File game, File cache) {
        String language = Launch.language(context);
        int row = "ru".equals(language) ? 1 : "de".equals(language) ? 2 : "pl".equals(language) ? 3 : 0;
        long[] sizes = estimates;
        List<String> out = new ArrayList<>();
        for (int i = 0; i < LEVELS; ++i)
            out.add(LEVEL_TITLES[row][i] + (sizes != null ? " · " + Texts.size(context, sizes[i]) : ""));
        return out;
    }

    @Override public int quality(android.content.Context context, File game, File cache) { return level(cache); }

    @Override public void setQuality(android.content.Context context, File game, File cache, int level) {
        if (level < 0 || level >= LEVELS) return;
        File dir = folder(cache), file = levelFile(cache), tmp = new File(dir, "quality.tmp");
        if (!dir.isDirectory() && !dir.mkdirs()) return;
        try (java.io.FileOutputStream out = new java.io.FileOutputStream(tmp)) {
            out.write(Integer.toString(level).getBytes("US-ASCII"));
            out.getFD().sync();
        } catch (java.io.IOException failure) {
            return;
        }
        if (!tmp.renameTo(file)) tmp.delete();
    }

    @Override public void cancel() { if (loaded) nativeCancel(); }

    @Override public long[] progress() { return loaded ? nativeProgress() : new long[]{0, 0, 0, 0}; }

    @Override public String message() {
        if (running && loaded) {
            String now = nativeMessage();
            return now == null ? "" : now;
        }
        return message;
    }
}
