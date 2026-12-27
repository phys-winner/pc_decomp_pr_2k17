package port.launcher;

import android.content.Context;
import android.media.MediaScannerConnection;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.util.ArrayDeque;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.HashSet;
import java.util.List;
import java.util.Locale;
import java.util.zip.CRC32;

/** Where a distribution's parts are and how they get there: case-insensitive checks of the files a
 *  part needs, discovery in a folder the player points at, a plan of what a ZIP archive holds, and
 *  the jobs that unpack, copy or move a part into place. Every job writes into "<target>.part"
 *  first and swaps it in only when everything arrived whole, so a stopped or failed import leaves
 *  the previous files as they were. */
final class Install {
    static final String PART = ".part", OLD = ".old";

    private Install() { }

    /* ------------------------------------------------------------- paths */

    /** A path inside an archive relative to the part's root, '/' separated; "" for the root itself,
     *  null if it would leave the root. */
    static String relative(String name) {
        String path = name.replace('\\', '/');
        if (path.indexOf('\0') >= 0 || path.startsWith("/") || path.matches("^[A-Za-z]:.*")) return null;
        StringBuilder out = new StringBuilder();
        for (String part : path.split("/")) {
            if (part.isEmpty() || part.equals(".")) continue;
            if (part.equals("..")) return null;
            if (out.length() > 0) out.append('/');
            out.append(part);
        }
        return out.toString();
    }

    static boolean wanted(String path, List<Glob> needed) {
        if (needed.isEmpty()) return true;
        for (Glob g : needed) if (g.matches(path)) return true;
        return false;
    }

    /** root/path with every name matched ignoring case, as Windows games expect; null if absent. */
    static File child(File root, String path) {
        File at = root;
        for (String part : path.split("/")) {
            if (part.isEmpty()) continue;
            if (at == null) return null;
            File direct = new File(at, part);
            if (direct.exists()) { at = direct; continue; }
            File[] children = at.listFiles();
            at = null;
            if (children != null) for (File item : children) if (item.getName().equalsIgnoreCase(part)) { at = item; break; }
        }
        return at;
    }

    static List<String> missing(Spec.Part part, File folder) {
        List<String> result = new ArrayList<>();
        for (String path : part.required) {
            File found = folder != null ? child(folder, path) : null;
            boolean ok = found != null && (path.endsWith("/") ? found.isDirectory() : found.isFile() && found.canRead());
            if (!ok) result.add(path);
            else if (!path.endsWith("/") && found.length() == 0) result.add(path + " (0 B)");
        }
        return result;
    }

    static Spec.Part editionPart(Spec.Part original, String edition, boolean standalone) {
        List<String> paths = original.requiredByEdition.get(edition);
        if (paths == null) return original;
        Spec.Part part = new Spec.Part();
        part.id = original.id; part.title = original.title;
        part.folder = original.folder; part.fallbackFolder = original.fallbackFolder;
        part.mount = original.mount; part.needed = original.needed;
        String subfolder = editionSubfolder(original, edition);
        for (String path : paths) part.required.add(standalone ? path.substring(subfolder.length() + 1) : path);
        part.marker = part.required.get(0);
        for (java.util.Map.Entry<String, String> pin : original.sha256.entrySet())
            if (paths.contains(pin.getKey())) part.sha256.put(standalone ? pin.getKey().substring(subfolder.length() + 1) : pin.getKey(), pin.getValue());
        if (standalone) {
            part.importSubfolder = subfolder;
            part.importEdition = edition;
            /* Played from a stored archive too: its index lists the files under the edition's subfolder
               (mountPrefix), the layout of a combined base + edition archive, so readiness, Play and the
               texture converter treat both the same. */
            part.needed = new ArrayList<>();
            for (String path : new String[]{"Binaries/", "Engine/", "GameSDK/", "Localization/", "system.cfg"}) part.needed.add(new Glob(path));
        }
        return part;
    }

    static boolean editionPresent(Spec.Part part, File folder, String edition) {
        return missing(editionPart(part, edition, false), folder).isEmpty();
    }

    static boolean present(Spec.Part part, File folder) {
        if (folder == null || !folder.isDirectory()) return false;
        if (missing(part, folder).isEmpty()) return true;
        for (String edition : part.requiredByEdition.keySet()) if (editionPresent(part, folder, edition)) return true;
        return false;
    }

    /** Only empty, missing content directories; existing content is never replaced. */
    static void createUserFolders(File root, java.util.Collection<String> paths) {
        for (String path : paths) try {
            String clean = relative(path);
            if (clean == null || clean.isEmpty() || !clean.equals(path)) throw new IOException("Invalid user folder: " + path);
            File boundary = root.getCanonicalFile(), target = boundary;
            for (String name : path.split("/")) {
                File existing = child(target, name);
                target = existing != null ? existing : new File(target, name);
                if (isLink(target) || !target.getCanonicalFile().toPath().startsWith(boundary.toPath()))
                    throw new IOException("User folder leaves the game: " + path);
            }
            if (!target.isDirectory() && !target.mkdirs() && !target.isDirectory())
                throw new IOException("Cannot create user folder: " + target);
        } catch (IOException | SecurityException failure) {
            Work.warn("cannot prepare user folder " + path, failure);
        }
    }

    /** Called by the launcher's startup worker, after choices and storage access are available. */
    static void ensureUserFolders(Context context, Spec spec) {
        for (Spec.Distribution d : spec.distributions) for (Spec.Part p : d.parts) {
            if (p.userFolders.isEmpty() || !mount(context, d, p).isEmpty() || ambiguous(context, spec, d, p)) continue;
            File root = folder(context, spec, d, p);
            if ((!Storage.own(context, root) && !Storage.allFiles(context)) || !present(p, root)) continue;
            createUserFolders(root, p.userFolders.keySet());
        }
    }

    /* ------------------------------------------------ where parts live now */

    static String key(Spec.Distribution d, Spec.Part p) { return "part." + (p.folderGroup.isEmpty() ? d.id : p.folderGroup) + "." + p.id; }

    /** Old per-edition choices are kept. A single legacy location is adopted by the shared root;
     * conflicting locations require an explicit choice, without moving or deleting either copy. */
    static List<File> legacyFolders(Context context, Spec spec, Spec.Part part) {
        List<File> result = new ArrayList<>();
        if (part.folderGroup.isEmpty()) return result;
        for (Spec.Distribution d : spec.distributions) for (Spec.Part p : d.parts) if (part.folderGroup.equals(p.folderGroup)) {
            String path = State.get(context, State.CHOICES, "part." + d.id + "." + p.id, "");
            if (path.isEmpty()) continue;
            File file = new File(path);
            boolean duplicate = false;
            for (File previous : result) try { duplicate |= previous.getCanonicalFile().equals(file.getCanonicalFile()); }
                catch (IOException ignored) { duplicate |= previous.equals(file); }
            if (!duplicate) result.add(file);
        }
        return result;
    }

    static boolean ambiguous(Context context, Spec spec, Spec.Distribution d, Spec.Part p) {
        return !p.folderGroup.isEmpty() && State.get(context, State.CHOICES, key(d, p), "").isEmpty()
            && legacyFolders(context, spec, p).size() > 1;
    }

    /** The selected edition's resolved parent root, shared by inspection, import and launch. */
    static File folder(Context context, Spec spec, Spec.Distribution d, Spec.Part p) {
        String bound = GameAccess.boundRoot(context, p.id);
        if (bound != null) return new File(bound);
        return resolve(context, spec, d, p, selectedEdition(context)).root;
    }

    static String selectedEdition(Context context) {
        String bound = GameAccess.boundEdition(context);
        return bound != null ? bound : State.get(context, State.CHOICES, "option.edition", "base");
    }

    static String editionKey(Spec.Distribution d, Spec.Part p, String edition) {
        return key(d, p) + ".edition." + edition;
    }

    static final class Resolution {
        final File root;
        final String source; final File index;
        Resolution(File root, String source) { this(root, source, null); }
        Resolution(File root, String source, File index) { this.root = root; this.source = source; this.index = index; }
    }

    private static final java.util.Map<String, Resolution> resolutions = new java.util.concurrent.ConcurrentHashMap<>();

    static String resolutionKey(Context context, Spec.Distribution d, Spec.Part p, String edition) {
        return context.getFilesDir().getAbsolutePath() + "\n" + key(d, p) + "\n" + edition + "\n"
            + State.get(context, State.CHOICES, key(d, p), "") + "\n" + rawMount(context, d, p) + "\n"
            + State.get(context, State.CHOICES, editionKey(d, p, edition), "") + "\n"
            + State.get(context, State.CHOICES, editionKey(d, p, edition) + ".mount", "") + "\n"
            + State.get(context, State.CHOICES, editionKey(d, p, edition) + ".index", "") + "\n" + Storage.allFiles(context);
    }

    /** One concrete root and source for an edition; never borrow readiness from another root. */
    static Resolution resolve(Context context, Spec spec, Spec.Distribution d, Spec.Part p, String edition) {
        String cacheKey = resolutionKey(context, d, p, edition);
        Resolution cached = resolutions.get(cacheKey);
        if (cached != null) return cached;
        java.util.Properties snapshot = State.read(State.privateFolder(context), "resolved-" + d.id + "-" + p.id + "-" + edition);
        if (cacheKey.equals(snapshot.getProperty("key"))) {
            Resolution resolved = new Resolution(new File(snapshot.getProperty("root")), snapshot.getProperty("source", ""),
                snapshot.getProperty("index", "").isEmpty() ? null : new File(snapshot.getProperty("index")));
            resolutions.put(cacheKey, resolved);
            return resolved;
        }
        // Before the background inspection, show only configured paths. Never open a provider here.
        String chosen = State.get(context, State.CHOICES, editionKey(d, p, edition), "");
        String editionSource = State.get(context, State.CHOICES, editionKey(d, p, edition) + ".mount", "");
        if (!chosen.isEmpty() && !editionSource.isEmpty()) return new Resolution(new File(chosen), editionSource, registrationIndex(context,d,p,edition));
        if (!chosen.isEmpty() && editionPresent(p, new File(chosen), edition)) return new Resolution(new File(chosen), "");
        chosen = p.fixed ? "" : State.get(context, State.CHOICES, key(d, p), "");
        if (!chosen.isEmpty()) return new Resolution(new File(chosen), rawMount(context, d, p));
        List<File> legacy = legacyFolders(context, spec, p);
        if (legacy.size() == 1) return new Resolution(legacy.get(0), "");
        return new Resolution(spec.resolve(context, !p.fallbackFolder.isEmpty() && !Storage.allFiles(context)
            ? p.fallbackFolder : p.folder), "");
    }

    static void rememberResolution(Context context, Spec.Distribution d, Spec.Part p, String edition, Resolution resolved) {
        String cacheKey = resolutionKey(context, d, p, edition);
        resolutions.put(cacheKey, resolved);
        // The game runs in a separate process: it consumes the same root selected by the worker.
        State.update(State.privateFolder(context), "resolved-" + d.id + "-" + p.id + "-" + edition, values -> {
            values.setProperty("key", cacheKey);
            values.setProperty("root", resolved.root.getAbsolutePath());
            values.setProperty("source", resolved.source);
            values.setProperty("index", resolved.index == null ? "" : resolved.index.getAbsolutePath());
        });
    }

    static Resolution snapshotResolution(Context c, Spec s, Spec.Distribution d, Spec.Part p, String edition) {
        // Use the root selected by the background scan. Opening a provider here blocks Play.
        // The game validates the archive on the actual descriptor before using the mount.
        Resolution resolved = resolve(c, s, d, p, edition);
        if (resolved.source.isEmpty() && !editionPresent(p, resolved.root, edition))
            throw new java.util.ConcurrentModificationException("Game files changed before launch");
        return resolved;
    }

    /** Give the Play action a localized reason while it rescans the installation. */
    static Resolution snapshotResolution(android.app.Activity activity, Spec s, Spec.Distribution d, Spec.Part p, String edition) {
        try {
            return snapshotResolution((Context) activity, s, d, p, edition);
        } catch (java.util.ConcurrentModificationException changed) {
            throw new java.util.ConcurrentModificationException(Texts.t(activity, Texts.EDITION_FILES_MISSING), changed);
        }
    }

    private static Resolution resolveUncached(Context context, Spec spec, Spec.Distribution d, Spec.Part p, String edition) {
        String chosen = State.get(context, State.CHOICES, editionKey(d, p, edition), "");
        String editionSource = State.get(context, State.CHOICES, editionKey(d, p, edition) + ".mount", "");
        if (!chosen.isEmpty() && !editionSource.isEmpty()) return new Resolution(new File(chosen), editionSource, registrationIndex(context,d,p,edition));
        if (!chosen.isEmpty() && editionPresent(p, new File(chosen), edition)) return new Resolution(new File(chosen), "");
        String saved = p.fixed ? "" : State.get(context, State.CHOICES, key(d, p), "");
        String source = rawMount(context, d, p);
        if (!saved.isEmpty() && (p.requiredByEdition.isEmpty() || p.required.equals(p.requiredByEdition.get(edition))))
            return new Resolution(new File(saved), source);
        if (!saved.isEmpty() && !source.isEmpty() && archiveAvailable(context, source, legacyArchiveIndex(context,d,p))
                && mountedPresent(editionPart(p, edition, false), new File(saved), legacyArchiveIndex(context,d,p)))
            return new Resolution(new File(saved), source);
        List<File> candidates = new ArrayList<>();
        if (!saved.isEmpty() && source.isEmpty()) candidates.add(new File(saved));
        List<File> legacy = legacyFolders(context, spec, p);
        if (saved.isEmpty() && legacy.size() == 1) candidates.add(legacy.get(0));
        File primary = spec.resolve(context, p.folder);
        File fallback = p.fallbackFolder.isEmpty() ? null : spec.resolve(context, p.fallbackFolder);
        if (fallback == null || Storage.allFiles(context)) candidates.add(primary);
        if (fallback != null) candidates.add(fallback);
        for (File candidate : candidates)
            if (editionPresent(p, candidate, edition)) return new Resolution(candidate, "");
        if (!saved.isEmpty()) return new Resolution(new File(saved), source);
        return new Resolution(!candidates.isEmpty() ? candidates.get(0) : primary, "");
    }

    /** Validate indexed sizes and the actual extracted files required by this edition. */
    static boolean mountedPresent(Spec.Part part, File sidecar, File index) {
        try (java.io.DataInputStream in = new java.io.DataInputStream(new java.io.BufferedInputStream(new FileInputStream(index)))) {
            if (in.readInt() != 0x5a4d4931) return false;
            long count = Integer.toUnsignedLong(Integer.reverseBytes(in.readInt()));
            if (count > (index.length() - 48) / 34) return false;
            long archiveSize = Long.reverseBytes(in.readLong()); byte[] fingerprint = new byte[32]; in.readFully(fingerprint);
            HashSet<String> found = new HashSet<>();
            for (long i = 0; i < count; ++i) {
                long offset = Long.reverseBytes(in.readLong());
                long size = Long.reverseBytes(in.readLong());
                in.readInt(); int flags = Integer.reverseBytes(in.readInt()); in.readLong();
                int length = in.readUnsignedByte() | (in.readUnsignedByte() << 8);
                byte[] bytes = new byte[length]; in.readFully(bytes);
                String path = new String(bytes, java.nio.charset.StandardCharsets.UTF_8);
                if (relative(path) == null || size <= 0 || offset < 0 || (flags & ~StoredArchive.SIDECAR) != 0) continue;
                if ((flags & StoredArchive.SIDECAR) == 0 && (size > archiveSize || offset > archiveSize - size)) continue;
                if ((flags & StoredArchive.SIDECAR) != 0) {
                    File file = child(sidecar, path);
                    if (file == null || !file.isFile() || !file.canRead() || file.length() != size) continue;
                }
                for (String required : part.required) {
                    String want = required.toLowerCase(Locale.ROOT), name = path.toLowerCase(Locale.ROOT);
                    if (required.endsWith("/") ? name.startsWith(want) : name.equals(want)) found.add(required);
                }
            }
            return found.containsAll(part.required);
        } catch (IOException | RuntimeException e) { return false; }
    }

    static File defaultImportTarget(Context context, Spec spec, Spec.Part part) {
        boolean dualLayout = !part.fallbackFolder.isEmpty();
        File target = spec.resolve(context, dualLayout && !Storage.allFiles(context) ? part.fallbackFolder : part.folder);
        if (part.fixed || !target.exists() || missing(part, target).isEmpty()) return target;
        String[] contents = dualLayout ? target.list() : null;
        // The port's own settings and an extracted edition (commit keeps both) do not make the folder foreign.
        boolean ours = contents != null;
        if (contents != null) for (String name : contents) {
            if (NO_MEDIA.equalsIgnoreCase(name)) continue;  // backfillNoMedia marks complete installs
            boolean edition = false;
            for (String sub : editionSubfolders(part)) edition |= sub.equalsIgnoreCase(name);
            if (!edition && !(name.equals("userdata") && managedUserdata(target))) ours = false;
        }
        if (ours) return target;
        return target(target.getParentFile(), target.getName());
    }

    /** The archive a mounted part is played from (its content URI), "" when it is a folder. */
    static String rawMount(Context context, Spec.Distribution d, Spec.Part p) {
        return State.get(context, State.CHOICES, key(d, p) + ".mount", "");
    }

    static String mount(Context context, Spec.Distribution d, Spec.Part p) {
        return resolve(context, Spec.get(context), d, p, selectedEdition(context)).source;
    }

    static File legacyArchiveIndex(Context context, Spec.Distribution d, Spec.Part p) {
        return new File(State.privateFolder(context), "mount-" + d.id + "-" + p.id + ".zmi");
    }
    static File registrationIndex(Context context, Spec.Distribution d, Spec.Part p, String edition) {
        String path = State.get(context, State.CHOICES, editionKey(d,p,edition) + ".index", "");
        return path.isEmpty() ? legacyArchiveIndex(context,d,p) : new File(path);
    }
    static File archiveIndex(Context context, Spec.Distribution d, Spec.Part p) {
        String bound = GameAccess.snapshot(context).getProperty("part."+p.id+".index");
        return bound != null && !bound.isEmpty() ? new File(bound) : registrationIndex(context,d,p,selectedEdition(context));
    }
    static void freezeLegacyMount(Context c, Spec.Distribution d, Spec.Part p) {
        String source=rawMount(c,d,p),root=State.get(c,State.CHOICES,key(d,p),"");
        if(source.isEmpty()||root.isEmpty())return;
        File index=legacyArchiveIndex(c,d,p);
        State.update(c,State.CHOICES,values->{
            for(String edition:p.requiredByEdition.keySet()) {
                String ek=editionKey(d,p,edition);
                if(values.containsKey(ek)||!mountedPresent(editionPart(p,edition,false),new File(root),index))continue;
                values.setProperty(ek,root);values.setProperty(ek+".mount",source);values.setProperty(ek+".index",index.getAbsolutePath());
            }
        });
    }
    /** Where a part's files go in its archive index: "" for a whole game root, the edition subfolder
     *  ("Whiplash/") for a standalone edition archive, so the game finds them where it expects them. */
    static String mountPrefix(Spec.Part part) {
        return part.importSubfolder.isEmpty() ? "" : part.importSubfolder + "/";
    }

    // A compatible subset of a combined pick is not a standalone edition request.
    private static boolean keepOther(Context c, Spec.Distribution d, Spec.Part part) {
        if (part.importEdition.isEmpty() || !part.importSubfolder.isEmpty() || part.importEdition.equals(selectedEdition(c))) return false;
        for (Spec.Part original : d.parts) if (original.id.equals(part.id))
            return editionAvailable(c, Spec.get(c), d, original, part.importEdition);
        return false;
    }

    static void registerMount(Context c, Spec.Distribution d, Spec.Part mounted, File sidecar, File index, String source) throws IOException {
        if (keepOther(c, d, mounted)) return;
        if(!archiveAvailable(c,source,index))throw new IOException("Archive changed before registration");
        // A standalone edition archive registers only its edition, on the manifest's part: never the
        // base or the legacy per-part keys, whatever edition is selected.
        final String selected=mounted.importEdition.isEmpty()?selectedEdition(c):mounted.importEdition;
        Spec.Part original=mounted;
        if(!mounted.importEdition.isEmpty()){
            original=null;for(Spec.Part o:d.parts)if(o.id.equals(mounted.id))original=o;
            if(original==null||!original.requiredByEdition.containsKey(selected))throw new IOException("Unknown edition part "+mounted.id);
        }
        final Spec.Part p=original;
        freezeLegacyMount(c,d,p);
        java.util.Set<String> accepted=new java.util.HashSet<>();
        for(String edition:p.requiredByEdition.keySet())
            if((mounted.importEdition.isEmpty() || edition.equals(selected)) && mountedPresent(editionPart(p,edition,false),sidecar,index) &&
               (edition.equals(selected)||!editionAvailable(c,Spec.get(c),d,p,edition)))accepted.add(edition);
        if(!p.requiredByEdition.isEmpty()&&!accepted.contains(selected))throw new IOException("Selected edition is incomplete in archive");
        if(!State.update(c,State.CHOICES,values->{
            if(p.requiredByEdition.isEmpty()){values.setProperty(key(d,p),sidecar.getAbsolutePath());values.setProperty(key(d,p)+".mount",source);}
            for(String edition:accepted){String ek=editionKey(d,p,edition);values.setProperty(ek,sidecar.getAbsolutePath());
                values.setProperty(ek+".mount",source);values.setProperty(ek+".index",index.getAbsolutePath());values.setProperty(ek+".origin","explicit");}
        }))throw new IOException("Cannot save archive registration");
    }

    static android.os.ParcelFileDescriptor openArchive(Context context, String source) throws IOException {
        android.os.ParcelFileDescriptor fd = source.startsWith("content:")
            ? context.getContentResolver().openFileDescriptor(android.net.Uri.parse(source), "r")
            : android.os.ParcelFileDescriptor.open(new File(source), android.os.ParcelFileDescriptor.MODE_READ_ONLY);
        if (fd == null) throw new java.io.FileNotFoundException(source);
        return fd;
    }

    static boolean archiveAvailable(Context context, Spec.Distribution d, Spec.Part p, String source) {
        return archiveAvailable(context, source, archiveIndex(context,d,p));
    }
    static boolean archiveAvailable(Context context, String source, File index) {
        if (!index.isFile()) return false;
        try (android.os.ParcelFileDescriptor.AutoCloseInputStream in = new android.os.ParcelFileDescriptor.AutoCloseInputStream(openArchive(context,source));
             Zip zip = new Zip(in.getChannel())) {
            return StoredArchive.matches(zip,index);
        } catch (IOException | RuntimeException e) {
            android.util.Log.w("Launcher", "archive " + source + ": " + e); return false;
        }
    }

    static boolean archiveMatches(android.os.ParcelFileDescriptor fd, File index) throws IOException {
        try (android.os.ParcelFileDescriptor.AutoCloseInputStream in = new android.os.ParcelFileDescriptor.AutoCloseInputStream(android.os.ParcelFileDescriptor.dup(fd.getFileDescriptor()));
             Zip zip = new Zip(in.getChannel())) { return StoredArchive.matches(zip,index); }
    }

    static List<File> downloadArchives(File downloads, String prefix) {
        if (prefix.isEmpty()) return java.util.Collections.emptyList();
        String lowerPrefix = prefix.toLowerCase(Locale.ROOT);
        File[] found = downloads.listFiles(file -> {
            String name = file.getName().toLowerCase(Locale.ROOT);
            return name.startsWith(lowerPrefix) && name.endsWith(".zip") && file.isFile() && file.canRead();
        });
        if (found == null) return java.util.Collections.emptyList();
        java.util.Arrays.sort(found, java.util.Comparator.comparing(File::getName, String.CASE_INSENSITIVE_ORDER));
        return java.util.Arrays.asList(found);
    }

    static File editionRoot(Context context, Spec.Part part, File game) {
        String subfolder = editionSubfolder(part, selectedEdition(context));
        return subfolder.isEmpty() ? game : existingChild(game, subfolder);
    }

    /** Edition paths in the manifest define the standalone subtree. */
    static String editionSubfolder(Spec.Part part, String edition) {
        List<String> paths = part.requiredByEdition.get(edition);
        if (paths == null || paths.isEmpty() || paths.equals(part.required)) return "";
        int slash = paths.get(0).indexOf('/');
        if (slash < 0) return "";
        String prefix = paths.get(0).substring(0, slash);
        for (String path : paths) if (!path.startsWith(prefix + "/")) return "";
        return prefix;
    }

    static File existingChild(File parent, String name) {
        File existing = child(parent, name);
        return existing != null ? existing : new File(parent, name);
    }

    /** Unknown existing children are kept: import next to them, never over them. */
    static File standaloneTarget(File parent, Spec.Part standalone) {
        File target = existingChild(parent, standalone.importSubfolder);
        if (!target.exists() || missing(standalone, target).isEmpty()) return target;
        return new File(target(parent, "installed-edition"), standalone.importSubfolder);
    }

    static File standaloneParent(Context context, Spec spec, Spec.Distribution d, Spec.Part original, Spec.Part standalone) {
        String edition = standalone.importEdition;
        Resolution resolved = resolve(context, spec, d, original, edition);
        if (resolved.source.isEmpty()) return resolved.root;
        // A mounted base (its sidecar is disposable) must not decide where an extracted edition goes:
        // it lands in the part's own folder, the shared storage when the app may use it.
        return spec.resolve(context, !original.fallbackFolder.isEmpty() && !Storage.allFiles(context)
            ? original.fallbackFolder : original.folder);
    }

    static File textureCacheRoot(Context context, Spec spec, Spec.Distribution d, File game) {
        if (!spec.separateTextureCache) return game;
        File source = game;
        try { source = game.getCanonicalFile(); } catch (IOException ignored) { }
        boolean removable = false;
        try { removable = android.os.Environment.isExternalStorageRemovable(source); }
        catch (IllegalArgumentException ignored) { }
        // A single cache can exceed FAT32's file limit, and media folders can restrict writes.
        if (mount(context, d, d.parts.get(0)).isEmpty() && !removable && game.canWrite()) return game;
        String identity = d.id + "\n" + source.getAbsolutePath() + "\n" + mount(context, d, d.parts.get(0));
        String key = java.util.UUID.nameUUIDFromBytes(identity.getBytes(java.nio.charset.StandardCharsets.UTF_8)).toString();
        return new File(context.getFilesDir(), "texture-caches/" + key);
    }

    static void choose(Context context, Spec.Distribution d, Spec.Part p, File folder) {
        if (keepOther(context, d, p)) return;
        final File selectedFolder = p.importSubfolder.isEmpty() ? folder : folder.getParentFile();
        freezeLegacyMount(context,d,p);
        final String selecting = selectedEdition(context);
        final java.util.Map<String, Resolution> keep = new java.util.HashMap<>();
        for (String edition : p.requiredByEdition.keySet())
            if (!edition.equals(selecting) && editionAvailable(context, Spec.get(context), d, p, edition))
                keep.put(edition, resolve(context, Spec.get(context), d, p, edition));
        State.update(context, State.CHOICES, values -> {
            if (!p.importEdition.isEmpty()) {
                values.setProperty(editionKey(d, p, p.importEdition), selectedFolder.getAbsolutePath());
                values.setProperty(editionKey(d, p, p.importEdition) + ".origin", "explicit");
                values.remove(editionKey(d,p,p.importEdition)+".mount");values.remove(editionKey(d,p,p.importEdition)+".index");
                return;
            }
            boolean primary = p.requiredByEdition.isEmpty() || missing(p, selectedFolder).isEmpty();
            // A DLC-only pick must not move or unmount the base installation.
            boolean keepPrimary = false;
            for (String edition : keep.keySet()) if (p.required.equals(p.requiredByEdition.get(edition))) keepPrimary = true;
            if (primary && !keepPrimary) {
                // A detected edition may still rely on the shared root.
                for (String edition : keep.keySet()) {
                    Resolution old = keep.get(edition);
                    if (old.source.isEmpty() && !old.root.equals(selectedFolder))
                        values.setProperty(editionKey(d, p, edition), old.root.getAbsolutePath());
                }
                values.setProperty(key(d, p), selectedFolder.getAbsolutePath());
                values.remove(key(d, p) + ".mount");
            }
            for (String edition : p.requiredByEdition.keySet()) {
                if (keep.containsKey(edition) || !editionPresent(p, selectedFolder, edition)) continue;
                String ek = editionKey(d, p, edition), old = values.getProperty(ek, "");
                boolean valid = !old.isEmpty() && editionPresent(p, new File(old), edition);
                if (valid && !edition.equals(selecting)) continue;
                if (primary && !keepPrimary && p.required.equals(p.requiredByEdition.get(edition))) values.remove(ek);
                else values.setProperty(ek, selectedFolder.getAbsolutePath());
                values.remove(ek+".mount");values.remove(ek+".index");
                values.setProperty(ek + ".origin", edition.equals(selecting) ? "explicit" : "detected");
            }
        });
    }

    static boolean editionAvailable(Context context, Spec spec, Spec.Distribution d, Spec.Part p, String edition) {
        Resolution resolved = resolveUncached(context, spec, d, p, edition);
        rememberResolution(context, d, p, edition, resolved);
        if (resolved.source.isEmpty()) return editionPresent(p, resolved.root, edition);
        File index=resolved.index!=null?resolved.index:registrationIndex(context,d,p,edition);
        return archiveAvailable(context, resolved.source, index)
            && mountedPresent(editionPart(p, edition, false), resolved.root, index);
    }

    /** The file of an installed edition that is another version of the game than the port was made for
     *  (port.json "sha256"), null when it fits, nothing is pinned or it cannot be read. Reads the file
     *  whole the first time: never on the UI thread. */
    static String wrongVersion(Context context, Spec spec, Spec.Distribution d, Spec.Part p, String edition) {
        if (p.sha256.isEmpty()) return null;
        Resolution resolved = resolve(context, spec, d, p, edition);
        Spec.Part part = editionPart(p, edition, false);
        File state = State.privateFolder(context);
        if (resolved.source.isEmpty()) return Pinned.mismatch(state, part, resolved.root, null, null);
        File index = resolved.index != null ? resolved.index : registrationIndex(context, d, p, edition);
        try {
            return Pinned.check(state, part, resolved.root, index,
                () -> new android.os.ParcelFileDescriptor.AutoCloseInputStream(openArchive(context, resolved.source)));
        } catch (Failure corrupt) {
            throw new java.io.UncheckedIOException(Texts.failure(context, corrupt), corrupt);
        }
    }

    static boolean ready(Context context, Spec spec, Spec.Distribution d) {
        for (Spec.Part p : d.parts) {
            if (ambiguous(context, spec, d, p) || !editionAvailable(context, spec, d, p, selectedEdition(context))) return false;
        }
        return true;
    }

    /* ------------------------------------------------------- discovery */

    static final class Found {
        final Spec.Distribution distribution;
        final Spec.Part part;
        final File folder;
        Pinned.Selection selection = new Pinned.Selection();

        Found(Spec.Distribution distribution, Spec.Part part, File folder) {
            this.distribution = distribution;
            this.part = part;
            this.folder = folder;
        }
    }

    /** Parts in a chosen folder: the folder itself or one of its three parents, else the shallowest
     *  match among at most 512 folders four levels below it. Links never lead outside it. */
    static List<Found> discover(Spec spec, File source) { return discover(spec.distributions, source); }

    /** A folder picked for one edition must never reconfigure the other editions. */
    static List<Found> discover(Spec.Distribution distribution, File source) {
        return discover(java.util.Collections.singletonList(distribution), source);
    }

    static List<Found> discover(List<Spec.Distribution> distributions, Spec.Distribution choosing, File source) {
        if (choosing.parts.size() != 1 || choosing.parts.get(0).folderGroup.isEmpty()) return discover(choosing, source);
        Spec.Part original = choosing.parts.get(0), combined = new Spec.Part();
        combined.id = original.id; combined.marker = original.marker;
        for (Spec.Distribution d : distributions) for (Spec.Part p : d.parts) if (original.folderGroup.equals(p.folderGroup))
            for (String required : p.required) if (!combined.required.contains(required)) combined.required.add(required);
        Spec.Distribution group = new Spec.Distribution(); group.id = choosing.id; group.parts.add(combined);
        List<Found> result = new ArrayList<>();
        for (Found found : discover(group, source)) result.add(new Found(choosing, original, found.folder));
        return result;
    }

    /** The other distributions' parts in a folder picked for one, as the games' own launchers took
     *  them (Heroes V: one pick of the folder that holds the shared original + add-on folder and
     *  Tribes of the East beside it): each folder group once, no fixed part (that needs an import),
     *  and never a folder found for the chosen distribution or one that holds it too (The Void's
     *  original needs a subset of its add-on's files), so one installation is never taken for
     *  another distribution. The launcher takes only those whose distribution is not ready yet. */
    static List<Found> others(List<Spec.Distribution> distributions, Spec.Distribution choosing, File source, List<Found> chosen) {
        List<Found> result = new ArrayList<>();
        HashSet<String> keys = new HashSet<>();
        for (Spec.Part p : choosing.parts) keys.add(key(choosing, p));
        for (Spec.Distribution d : distributions) {
            if (d.id.equals(choosing.id)) continue;
            boolean open = false;
            for (Spec.Part p : d.parts) open |= !p.fixed && !keys.contains(key(d, p));
            if (!open) continue;
            for (Found f : discover(distributions, d, source))
                if (!f.part.fixed && keys.add(key(f.distribution, f.part)) && !holds(choosing, chosen, f.folder)) result.add(f);
        }
        return result;
    }

    private static boolean holds(Spec.Distribution choosing, List<Found> chosen, File folder) {
        for (Spec.Part p : choosing.parts) if (present(p, folder)) return true;
        for (Found f : chosen) {
            try {
                if (f.folder.getCanonicalFile().equals(folder.getCanonicalFile())) return true;
            } catch (IOException unreadable) {
                if (f.folder.equals(folder)) return true;
            }
        }
        return false;
    }

    static List<Found> discover(List<Spec.Distribution> distributions, File source) {
        List<Found> result = new ArrayList<>();
        HashSet<String> done = new HashSet<>();
        File up = source;
        while (up != null) {
            collect(distributions, up, result, done);
            up = up.getParentFile();
        }
        if (source == null || !source.isDirectory()) return result;
        String boundary;
        try { boundary = source.getCanonicalPath(); } catch (IOException unreadable) { return result; }
        String prefix = boundary.endsWith(File.separator) ? boundary : boundary + File.separator;
        ArrayDeque<File> folders = new ArrayDeque<>();
        ArrayDeque<Integer> depths = new ArrayDeque<>();
        HashSet<String> seen = new HashSet<>();
        folders.add(source);
        depths.add(0);
        int count = 0;
        while (!folders.isEmpty() && count++ < 512) {
            File folder = folders.removeFirst();
            int depth = depths.removeFirst();
            String canonical;
            try { canonical = folder.getCanonicalPath(); } catch (IOException unreadable) { continue; }
            if ((!canonical.equals(boundary) && !canonical.startsWith(prefix)) || !seen.add(canonical)) continue;
            collect(distributions, folder, result, done);
            if (depth >= 4) continue;
            File[] children = folder.listFiles(File::isDirectory);
            if (children == null) continue;
            Arrays.sort(children);
            for (File child : children) if (!child.getName().startsWith(".")) { folders.add(child); depths.add(depth + 1); }
        }
        return result;
    }

    private static void collect(List<Spec.Distribution> distributions, File folder, List<Found> result, HashSet<String> done) {
        for (Spec.Distribution d : distributions)
            for (Spec.Part p : d.parts) {
                String id = d.id + "/" + p.id;
                if (present(p, folder)) {
                    Found previous = null;
                    for (Found found : result) if (found.distribution == d && found.part == p) previous = found;
                    int score = 0, priorScore = 0;
                    for (String edition : p.requiredByEdition.keySet()) {
                        if (editionPresent(p, folder, edition)) score++;
                        if (previous != null && editionPresent(p, previous.folder, edition)) priorScore++;
                    }
                    if (!done.contains(id) || score > priorScore) {
                        if (previous != null) result.remove(previous);
                        done.add(id); result.add(new Found(d, p, folder));
                    }
                }
            }
    }

    /* ------------------------------------------------------- archives */

    static final class ArchivePart {
        final Spec.Distribution distribution;
        final Spec.Part part;
        final String root;
        Pinned.Selection selection = new Pinned.Selection();
        final List<Zip.Entry> entries = new ArrayList<>();
        final List<String> paths = new ArrayList<>();
        /** Parts of other distributions in the same folder of the archive, unpacked with this one
         *  into its folder, which they then use too (merge). */
        final List<ArchivePart> also = new ArrayList<>();
        long size, compressed;      /* bytes in all, and in entries that are not stored */

        ArchivePart(Spec.Distribution distribution, Spec.Part part, String root) {
            this.distribution = distribution;
            this.part = part;
            this.root = root;
        }

        /** This part and the ones it is unpacked for. */
        List<ArchivePart> served() {
            List<ArchivePart> all = new ArrayList<>();
            all.add(this);
            all.addAll(also);
            return all;
        }
    }

    /** The parts an archive holds: for each, the shallowest folder where all its required paths are;
     *  parts of several distributions in one folder become one (merge). */
    static List<ArchivePart> plan(Zip zip, Spec spec) throws IOException { return plan(zip, spec.distributions); }

    static List<ArchivePart> plan(Zip zip, List<Spec.Distribution> distributions) throws IOException {
        List<String> names = new ArrayList<>(zip.entries.size());
        for (Zip.Entry e : zip.entries) {
            String path = relative(e.name);
            if (path == null) throw new Failure(Failure.UNSAFE, e.name);
            names.add(path.toLowerCase(Locale.ROOT) + (e.directory() ? "/" : ""));
        }
        List<ArchivePart> result = new ArrayList<>();
        for (Spec.Distribution d : distributions)
            for (Spec.Part p : d.parts) {
                Spec.Part selectedPart = p;
                String root = root(names, p);
                if (root == null) for (String edition : p.requiredByEdition.keySet()) {
                    if (editionSubfolder(p, edition).isEmpty()) continue;
                    selectedPart = editionPart(p, edition, true);
                    root = root(names, selectedPart);
                    if (root != null) break;
                }
                if (root == null) continue;
                ArchivePart plan = new ArchivePart(d, selectedPart, root);
                for (int i = 0; i < zip.entries.size(); ++i) {
                    Zip.Entry e = zip.entries.get(i);
                    if (e.directory() || !names.get(i).startsWith(root)) continue;
                    String path = strip(relative(e.name), root.split("/", -1).length - 1);
                    if (path.isEmpty() || !wanted(path, selectedPart.needed)) continue;
                    if (e.encrypted()) throw new Failure(Failure.ENCRYPTED, e.name);
                    if (!Zip.supported(e.method)) throw new Failure(Failure.METHOD, Zip.methodName(e.method));
                    plan.entries.add(e);
                    plan.paths.add(path);
                    plan.size += e.size;
                    if (e.method != Zip.STORED) plan.compressed += e.size;
                }
                inArchiveOrder(plan);
                result.add(plan);
            }
        return merge(result);
    }

    /** One pass over the archive, in the order its data lies. */
    private static void inArchiveOrder(ArchivePart plan) {
        Integer[] order = new Integer[plan.entries.size()];
        for (int i = 0; i < order.length; ++i) order[i] = i;
        Arrays.sort(order, (a, b) -> Long.compare(plan.entries.get(a).header, plan.entries.get(b).header));
        List<Zip.Entry> entries = new ArrayList<>(plan.entries);
        List<String> paths = new ArrayList<>(plan.paths);
        plan.entries.clear();
        plan.paths.clear();
        for (int i : order) { plan.entries.add(entries.get(i)); plan.paths.add(paths.get(i)); }
    }

    /** Parts of several distributions in the same folder of an archive (Heroes V: Hammers of Fate is
     *  installed over the original game, so its folder holds both) are unpacked once, with what each
     *  of them needs, into the folder of the first; every one of them then uses that folder. A part
     *  the port reads only from its fixed folder keeps its own. */
    static List<ArchivePart> merge(List<ArchivePart> plans) {
        List<ArchivePart> result = new ArrayList<>();
        for (ArchivePart plan : plans) {
            ArchivePart into = null;
            if (!plan.part.fixed) for (ArchivePart r : result) if (!r.part.fixed && r.root.equals(plan.root)) { into = r; break; }
            if (into == null) { result.add(plan); continue; }
            into.also.add(plan);
            HashSet<String> have = new HashSet<>(into.paths);
            for (int i = 0; i < plan.entries.size(); ++i) {
                Zip.Entry e = plan.entries.get(i);
                if (!have.add(plan.paths.get(i))) continue;
                into.entries.add(e);
                into.paths.add(plan.paths.get(i));
                into.size += e.size;
                if (e.method != Zip.STORED) into.compressed += e.size;
            }
            inArchiveOrder(into);
        }
        return result;
    }

    /** One import's targets, each its own: a non-fixed part whose folder another part of the same
     *  import already takes gets the next free name beside it ("game-2"). */
    static List<File> distinct(List<ArchivePart> plans, List<File> targets) {
        List<File> result = new ArrayList<>();
        HashSet<String> taken = new HashSet<>();
        for (int i = 0; i < targets.size(); ++i) {
            File target = targets.get(i);
            // Registration alone cannot protect another edition if extraction replaces its files.
            ArchivePart plan = plans.get(i);
            boolean protect = plan.selection.rejected != null;
            if (plan.selection.selected != null && target.exists())
                for (String id : plan.part.requiredByEdition.keySet())
                    if (!id.equals(plan.selection.selected) && editionPresent(plan.part, target, id)) protect = true;
            if (!plans.get(i).part.fixed && (taken.contains(target.getAbsolutePath())
                    || (protect && target.exists()))) {
                File parent = target.getParentFile();
                String name = target.getName();
                int n = 2;
                do target = new File(parent, name + "-" + n++);
                while (target.exists() || taken.contains(target.getAbsolutePath()));
            }
            taken.add(target.getAbsolutePath());
            result.add(target);
        }
        return result;
    }

    /** The path without its first folders (lower-casing may change a name's length, not its folders). */
    static String strip(String path, int folders) {
        int at = 0;
        for (int i = 0; i < folders; ++i) at = path.indexOf('/', at) + 1;
        return path.substring(at);
    }

    /** The archive folder ("" or "a/b/", lower case) that holds every required path of the part. */
    private static String root(List<String> names, Spec.Part p) {
        String marker = p.marker.toLowerCase(Locale.ROOT);
        List<String> candidates = new ArrayList<>();
        for (String name : names) {
            int at = name.equals(marker) || (marker.endsWith("/") && name.startsWith(marker)) ? 0 : -1;
            if (at < 0) {
                int inner = name.indexOf("/" + marker);
                if (inner >= 0 && (marker.endsWith("/") || name.endsWith("/" + marker))) at = inner + 1;
            }
            if (at >= 0 && !candidates.contains(name.substring(0, at))) candidates.add(name.substring(0, at));
        }
        candidates.sort((a, b) -> Integer.compare(a.split("/", -1).length, b.split("/", -1).length));
        for (String root : candidates) {
            boolean all = true;
            for (String required : p.required) {
                String want = root + required.toLowerCase(Locale.ROOT);
                boolean found = false;
                for (String name : names) {
                    if (required.endsWith("/") ? name.startsWith(want) : name.equals(want)) { found = true; break; }
                }
                if (!found) { all = false; break; }
            }
            if (all) return root;
        }
        return null;
    }

    /* ------------------------------------------------------------ jobs */

    /** The folder a non-fixed part is unpacked into: an empty chosen folder itself, else a new
     *  folder named after the part inside it. */
    static File target(File chosen, String name) {
        String[] inside = chosen.list();
        if (inside == null || inside.length == 0) return chosen;
        File target = new File(chosen, name);
        for (int n = 2; target.exists(); ++n) target = new File(chosen, name + "-" + n);
        return target;
    }

    private static boolean managedUserdata(File root) {
        return new File(root, "userdata/.storage-v1").isFile();
    }

    /** The replacement must carry the player's port settings even if an import is interrupted. */
    private static void stageUserdata(File source, File destination) throws IOException {
        if (isLink(source) || isLink(destination)) throw new IOException("Unexpected link in userdata: " + source);
        if (source.isDirectory()) {
            if (!destination.isDirectory() && !destination.mkdirs()) throw new IOException("Cannot create " + destination);
            File[] files = source.listFiles();
            if (files == null) throw new IOException("Cannot list " + source);
            for (File file : files) stageUserdata(file, new File(destination, file.getName()));
        } else {
            java.nio.file.Files.copy(source.toPath(), destination.toPath(), java.nio.file.StandardCopyOption.REPLACE_EXISTING);
        }
    }

    /** Include preserved installations and settings before writing any incoming bytes. */
    static long treeBytes(File file) throws IOException {
        if (!file.exists()) return 0;
        if (isLink(file)) throw new IOException("Unexpected link: " + file);
        if (file.isFile()) return file.length();
        File[] children = file.listFiles();
        if (children == null) throw new IOException("Cannot list " + file);
        long size = 0;
        for (File child : children) size = Math.addExact(size, treeBytes(child));
        return size;
    }

    static java.util.Set<String> editionSubfolders(Spec.Part part) {
        java.util.Set<String> names = new java.util.LinkedHashSet<>();
        if (part != null) for (String edition : part.requiredByEdition.keySet()) {
            String name = editionSubfolder(part, edition);
            if (!name.isEmpty()) names.add(name);
        }
        return names;
    }

    static long preservedBytes(File target, List<String> incoming, Spec.Part part) throws IOException {
        long size = managedUserdata(target) ? treeBytes(new File(target, "userdata")) : 0;
        for (String name : editionSubfolders(part)) {
            File other = child(target, name);
            boolean replaces = false;
            for (String path : incoming) if (path.regionMatches(true, 0, name + "/", 0, name.length() + 1)) replaces = true;
            if (other != null) size = Math.addExact(size, treeBytes(other)); // Budget preservation even for partial incoming DLC.
        }
        return size;
    }

    /** Swaps a finished "<target>.part" in: the old target moves aside first and goes last. */
    static void commit(File staged, File target, Spec.Part part) throws IOException {
        ImportJournal journal = ImportJournal.begin(target, null);
        File old = journal.backup();
        for (String name : editionSubfolders(part)) {
            File other = child(target, name);
            boolean completeIncoming = true;
            for (String edition : part.requiredByEdition.keySet())
                if (name.equals(editionSubfolder(part, edition)) && !editionPresent(part, staged, edition)) completeIncoming = false;
            if (other != null && !completeIncoming) {
                File partial = child(staged, name);
                if (partial != null) delete(partial); // Only disposable extracted staging content.
                stageUserdata(other, new File(staged, other.getName()));
            }
        }
        if (managedUserdata(target)) {
            journal.protectIncomingUserdata(staged);
            stageUserdata(new File(target, "userdata"), new File(staged, "userdata"));
        }
        journal.phase("swap");
        boolean had = target.exists();
        if (had && !target.renameTo(old)) throw new Failure(Failure.READ_ONLY, target.getPath());
        journal.phase("promote");
        if (!staged.renameTo(target)) {
            if (had) old.renameTo(target);
            throw new Failure(Failure.READ_ONLY, target.getPath());
        }
        journal.phase("committed");
        ImportJournal.current.remove();
        if (had) { ImportJournal.retained=old.getAbsolutePath(); Work.warn("Previous installation retained at " + old, null); }
    }

    /** What an import interrupted with the process left: the staged copy goes; a target moved aside
     *  but not replaced comes back. true if anything was found. */
    static boolean recover(File target) {
        boolean found = new File(target.getPath() + PART).exists() || new File(target.getPath() + OLD).exists();
        try { ImportJournal.recoverTarget(target); }
        catch (IOException error) { throw new IllegalStateException("Recovery kept the data at " + target, error); }
        return found;
    }

    static void delete(File file) {
        File[] children = file.isDirectory() && !isLink(file) ? file.listFiles() : null;
        if (children != null) for (File child : children) delete(child);
        if (!file.delete() && file.exists()) Work.warn("cannot delete " + file, null);
    }

    static boolean isLink(File file) {
        try {
            return java.nio.file.Files.isSymbolicLink(file.toPath());
        } catch (RuntimeException e) {
            return false;
        }
    }

    private static final String NO_MEDIA = ".nomedia";

    private static void protectStaging(File root) throws IOException {
        File marker = new File(root, NO_MEDIA);
        if (!marker.createNewFile()) throw new Failure(Failure.READ_ONLY, marker.getPath());
    }

    /** Called from the file inspection worker for complete folder installs. */
    static void backfillNoMedia(Context context, File root) {
        try {
            File marker = new File(root, NO_MEDIA);
            if (marker.exists() || !marker.createNewFile()) return;
            marker = marker.getCanonicalFile();
            // Older providers hide the subtree on marker insertion. Newer scanners can rescan the directory.
            MediaScannerConnection.scanFile(context.getApplicationContext(),
                new String[] {marker.getPath(), marker.getParent()}, null, null);
        } catch (IOException | RuntimeException e) {
            Work.warn("cannot backfill .nomedia in " + root, e);
        }
    }

    static File staging(File target) throws IOException {
        ImportJournal.begin(target, null);
        File staged = new File(target.getPath() + PART);
        if (staged.exists()) throw new IOException("Unrecovered staging retained at " + staged);
        if (!staged.mkdirs()) throw new Failure(Failure.READ_ONLY, staged.getParent());
        return staged;
    }

    /** Unpacks parts of one archive, checking every file's CRC-32; the job owns the archive. */
    static final class UnpackJob extends Work.Job {
        final Context context;
        final Zip zip;
        final List<ArchivePart> plans;
        final List<File> targets;

        UnpackJob(Context context, Zip zip, List<ArchivePart> plans, List<File> targets) {
            super(Texts.t(context, Texts.JOB_UNPACK), targets.get(0));
            this.context = context != null ? context.getApplicationContext() : null;
            this.zip = zip;
            this.plans = plans;
            this.targets = targets;
            for (ArchivePart plan : plans) { total += plan.size; itemsTotal += plan.entries.size(); }
        }

        @Override void work() throws IOException {
            try {
                for (int i = 0; i < plans.size(); ++i) {
                    unpack(plans.get(i), targets.get(i));
                    if (context != null) for (ArchivePart served : plans.get(i).served())
                        if (!served.part.fixed) for (Spec.Part registration : served.selection.registrations(served.part))
                            choose(context, served.distribution, registration, targets.get(i));
                }
            } finally {
                try { zip.close(); } catch (IOException ignored) { /* only read */ }
            }
        }

        private void unpack(ArchivePart plan, File target) throws IOException {
            String problem = context != null ? PortHooks.of(context).installationProblem(context, plan.distribution.id, plan.part.id, target) : null;
            if (problem != null) throw new IOException(problem);
            long free = Storage.free(target.getParentFile()), required = Math.addExact(plan.size,
                Math.addExact(preservedBytes(target, plan.paths, plan.part), 64L << 20));
            if (free < required) throw new Failure(Failure.FULL, null, required, free);
            File staged = staging(target);
            try {
                protectStaging(staged);
                byte[] buffer = new byte[1 << 20];
                for (int i = 0; i < plan.entries.size(); ++i) {
                    Zip.Entry e = plan.entries.get(i);
                    String path = plan.paths.get(i);
                    if (NO_MEDIA.equalsIgnoreCase(path)) {
                        done += e.size;
                        ++itemsDone;
                        continue;
                    }
                    file = path;
                    File out = new File(staged, path);
                    File parent = out.getParentFile();
                    if (!parent.isDirectory() && !parent.mkdirs()) throw new Failure(Failure.READ_ONLY, parent.getPath());
                    CRC32 crc = new CRC32();
                    long written = 0;
                    try (InputStream in = zip.open(e); OutputStream o = new FileOutputStream(out)) {
                        for (int n; (n = in.read(buffer)) > 0;) {
                            check();
                            o.write(buffer, 0, n);
                            crc.update(buffer, 0, n);
                            written += n;
                            done += n;
                        }
                    }
                    if (written != e.size || crc.getValue() != e.crc) throw new Failure(Failure.CORRUPT, path);
                    if (e.time > 0) out.setLastModified(e.time);
                    ++itemsDone;
                }
                check();
                String stagedProblem = context != null ? PortHooks.of(context).installationProblem(context,
                    plan.distribution.id, plan.part.id, staged) : null;
                if (stagedProblem != null) throw new IOException(stagedProblem);
                List<String> absent = missing(plan.part, staged);
                if (!absent.isEmpty()) throw new IOException("Incomplete import: " + absent);
                commit(staged, target, plan.part);
            } catch (IOException | RuntimeException failure) {
                ImportJournal journal = ImportJournal.current.get();
                if (journal != null) journal.recover();
                ImportJournal.current.remove();
                throw failure;
            }
        }
    }

    /** Copies parts' folders (what each needs of them) into place. */
    static final class CopyJob extends Work.Job {
        final List<File> sources, targets;
        final List<List<Glob>> needed;
        final Context context;
        List<Found> installs = java.util.Collections.emptyList();

        CopyJob(Context context, List<File> sources, List<File> targets, List<List<Glob>> needed) {
            super(Texts.t(context, Texts.JOB_COPY), targets.get(0));
            this.context = context != null ? context.getApplicationContext() : null;
            this.sources = sources;
            this.targets = targets;
            this.needed = needed;
        }

        @Override void work() throws IOException {
            List<List<String>> lists = new ArrayList<>();
            for (int i = 0; i < sources.size(); ++i) {
                List<String> files = new ArrayList<>();
                list(sources.get(i), "", files, needed.get(i));
                long bytes = 0;
                for (String path : files) bytes += new File(sources.get(i), path).length();
                long free = Storage.free(targets.get(i).getParentFile()), required = Math.addExact(bytes,
                    Math.addExact(preservedBytes(targets.get(i), files, i < installs.size() ? installs.get(i).part : null), 64L << 20));
                if (free < required) throw new Failure(Failure.FULL, null, required, free);
                total += bytes;
                itemsTotal += files.size();
                lists.add(files);
            }
            for (int i = 0; i < sources.size(); ++i) {
                copy(sources.get(i), targets.get(i), lists.get(i), i);
                if (context != null && i < installs.size()) {
                    Found f = installs.get(i);
                    if (!f.part.fixed) choose(context, f.distribution, f.part, targets.get(i));
                }
            }
        }

        private void copy(File source, File target, List<String> files, int index) throws IOException {
            File staged = staging(target);
            try {
                protectStaging(staged);
                byte[] buffer = new byte[1 << 20];
                for (String path : files) {
                    file = path;
                    File in = new File(source, path), out = new File(staged, path);
                    File parent = out.getParentFile();
                    if (!parent.isDirectory() && !parent.mkdirs()) throw new Failure(Failure.READ_ONLY, parent.getPath());
                    try (InputStream i = new FileInputStream(in); OutputStream o = new FileOutputStream(out)) {
                        for (int n; (n = i.read(buffer)) > 0;) {
                            check();
                            o.write(buffer, 0, n);
                            done += n;
                        }
                    }
                    out.setLastModified(in.lastModified());
                    ++itemsDone;
                }
                check();
                if (index < installs.size() && !missing(installs.get(index).part, staged).isEmpty())
                    throw new IOException("Incomplete folder import: " + staged);
                commit(staged, target, index < installs.size() ? installs.get(index).part : null);
            } catch (IOException | RuntimeException failure) {
                ImportJournal journal = ImportJournal.current.get();
                if (journal != null) journal.recover();
                ImportJournal.current.remove();
                throw failure;
            }
        }

        private static void list(File folder, String prefix, List<String> out, List<Glob> needed) throws IOException {
            File[] children = folder.listFiles();
            if (children == null) throw new Failure(Failure.IO, folder.getPath());
            Arrays.sort(children);
            for (File child : children) {
                if (isLink(child)) continue;
                String path = prefix + child.getName();
                if (NO_MEDIA.equalsIgnoreCase(path)) continue;
                if (child.isDirectory()) list(child, path + "/", out, needed);
                else if (wanted(path, needed)) out.add(path);
            }
        }
    }

    /** Moves parts' folders into place: renames, when source and target share a volume. */
    static final class MoveJob extends Work.Job {
        final List<File> sources, targets;
        final Context context;
        List<Found> installs = java.util.Collections.emptyList();

        MoveJob(Context context, List<File> sources, List<File> targets) {
            super(Texts.t(context, Texts.JOB_MOVE), targets.get(0));
            this.context = context != null ? context.getApplicationContext() : null;
            this.sources = sources;
            this.targets = targets;
        }

        @Override void work() throws IOException {
            for (int i = 0; i < sources.size(); ++i) {
                File source = sources.get(i), target = targets.get(i);
                File parent = target.getParentFile();
                if (!parent.isDirectory() && !parent.mkdirs()) throw new Failure(Failure.READ_ONLY, parent.getPath());
                List<String> incoming = new ArrayList<>();
                CopyJob.list(source, "", incoming, java.util.Collections.emptyList());
                long required = Math.addExact(preservedBytes(target, incoming, i < installs.size() ? installs.get(i).part : null), 64L << 20);
                long free = Storage.free(parent);
                if (free < required) throw new Failure(Failure.FULL, null, required, free);
                ImportJournal journal = ImportJournal.begin(target, source);
                journal.phase("move");
                File staged = new File(target.getPath() + PART);
                if (staged.exists()) throw new IOException("Unrecovered move retained at " + staged);
                if (!source.renameTo(staged)) throw new Failure(Failure.READ_ONLY, source.getPath());
                try {
                    if (i < installs.size() && !missing(installs.get(i).part, staged).isEmpty())
                        throw new IOException("Incomplete folder import: " + staged);
                    commit(staged, target, i < installs.size() ? installs.get(i).part : null);
                    if (context != null && i < installs.size()) {
                        Found f = installs.get(i);
                        if (!f.part.fixed) choose(context, f.distribution, f.part, target);
                    }
                } catch (IOException failure) {
                    journal.recover(); ImportJournal.current.remove();
                    throw failure;
                }
            }
        }
    }
}
