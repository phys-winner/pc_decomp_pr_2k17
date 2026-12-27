"""port.json "sha256": another version of the game is named before Play (Pinned.java), for a folder and
for an archive played in place, for each edition; an unreadable file is left to the game's own check."""
import os
from pathlib import Path
import subprocess
from test_group_ui import method

CHECK = r'''
package port.launcher;
import java.io.*;
import java.nio.file.*;
import java.util.*;
import java.util.zip.*;

public final class PinnedCheck {
    static int opened;
    static final byte[] BASE = bytes("base dll", 600000), ADDON = bytes("addon dll", 300000), OTHER = bytes("another store", 600000);

    static byte[] bytes(String seed, int size) {
        byte[] data = new byte[size];
        new Random(seed.hashCode()).nextBytes(data);
        return data;
    }
    static String sha(byte[] data) throws IOException { return Pinned.digest(new ByteArrayInputStream(data), data.length); }
    static void check(boolean ok, String what) { if (!ok) throw new AssertionError(what); }
    static void write(File root, String path, byte[] data) throws IOException {
        File file = new File(root, path);
        file.getParentFile().mkdirs();
        Files.write(file.toPath(), data);
    }

    static Spec.Part part() throws IOException {
        Spec.Part p = new Spec.Part();
        p.id = "game"; p.title = p.folder = "game"; p.marker = "Binaries/game.dll"; p.mount = true;
        p.required.addAll(Arrays.asList("Binaries/game.dll", "data/"));
        p.requiredByEdition.put("base", Arrays.asList("Binaries/game.dll", "data/"));
        p.requiredByEdition.put("addon", Arrays.asList("Addon/Binaries/game.dll", "Addon/Engine/a.pak"));
        p.sha256.put("Binaries/game.dll", sha(BASE));
        p.sha256.put("Addon/Binaries/game.dll", sha(ADDON));
        for (String path : new String[] {"Binaries/", "data/", "Addon/"}) p.needed.add(new Glob(path));
        return p;
    }
    static void game(File root, byte[] base, byte[] addon) throws IOException {
        if (base != null) { write(root, "Binaries/game.dll", base); write(root, "data/a.pak", new byte[] {1}); }
        if (addon != null) { write(root, "Addon/Binaries/game.dll", addon); write(root, "Addon/Engine/a.pak", new byte[] {2}); }
    }
    static String folder(File state, Spec.Part p, String edition, File root) {
        return Pinned.mismatch(state, Install.editionPart(p, edition, false), root, null, null);
    }

    static void folders(File dir) throws Exception {
        File state = new File(dir, "state"), root = new File(dir, "game");
        state.mkdirs();
        Spec.Part p = part();
        game(root, BASE, ADDON);
        check(folder(state, p, "base", root) == null && folder(state, p, "addon", root) == null, "the pinned version passes");
        /* Kept by size and time: the changed content under the same stamp is not read again, a new time is. */
        File dll = new File(root, "Binaries/game.dll");
        long time = dll.lastModified();
        Files.write(dll.toPath(), OTHER);
        check(dll.setLastModified(time), "time");
        check(folder(state, p, "base", root) == null, "a known file is not read again");
        /* The game found that one: the kept digests go (Launch.wrongVersion). On Android the inode and the change
           time tell such a file apart as well; the platform calls of this test's android.jar only throw. */
        Pinned.forget(state);
        check("Binaries/game.dll".equals(folder(state, p, "base", root)), "after the game's own verdict the file is read again");
        check(State.read(state, Pinned.CACHE).isEmpty(), "physical mismatches are not cached");
        Files.write(dll.toPath(), BASE);
        check(dll.setLastModified(time) && folder(state, p, "base", root) == null, "same-stamp repair");
        Files.write(dll.toPath(), OTHER);
        check(dll.setLastModified(time + 4000), "time");
        check("Binaries/game.dll".equals(folder(state, p, "base", root)), "a newer file is read again: another version");
        check(folder(state, p, "addon", root) == null, "one edition's version says nothing about the other");
        Files.write(dll.toPath(), Arrays.copyOf(OTHER, 1000));
        check(dll.setLastModified(time + 4000), "time");
        check("Binaries/game.dll".equals(folder(state, p, "base", root)), "another size is read again");
        /* An updated port pins another version: the kept digest is compared with the new pin. */
        p.sha256.put("Binaries/game.dll", sha(Arrays.copyOf(OTHER, 1000)));
        check(folder(state, p, "base", root) == null, "the verdict is not what is kept");
        p = part();
        Files.write(dll.toPath(), BASE);
        Files.write(new File(root, "Addon/Binaries/game.dll").toPath(), OTHER);
        check(folder(state, p, "base", root) == null && "Addon/Binaries/game.dll".equals(folder(state, p, "addon", root)), "the add-on's own file");
        /* Unreadable: no verdict, nothing kept. */
        check(dll.delete() && dll.mkdir(), "directory");
        check(folder(state, p, "base", root) == null, "a file that cannot be read is left to the game");
        check(folder(state, p, "base", new File(dir, "nowhere")) == null, "a folder that is gone is left to the game");
        Spec.Part unpinned = part();
        unpinned.sha256.clear();
        check(folder(state, unpinned, "addon", root) == null, "no pins, as before");
        for (int i = 0; i < 100; ++i) {
            write(new File(dir, "many" + i), "Binaries/game.dll", BASE);
            check(folder(state, p, "base", new File(dir, "many" + i)) == null, "many");
        }
        check(State.read(state, Pinned.CACHE).size() <= 32, "the kept digests stay few");
    }

    static void picks(File dir) throws Exception {
        File state = new File(dir, "state");
        state.mkdirs();
        Spec.Part p = part();
        File both = new File(dir, "both"), wrong = new File(dir, "wrong"), half = new File(dir, "half"), alone = new File(dir, "alone");
        game(both, BASE, ADDON);
        game(wrong, OTHER, null);
        game(half, OTHER, ADDON);
        write(alone, "Binaries/game.dll", OTHER);
        write(alone, "Engine/a.pak", new byte[] {2});
        check(Pinned.pick(state, p, both) == null, "a good folder");
        check("Binaries/game.dll".equals(Pinned.pick(state, p, wrong)), "a folder with another version only");
        check(Pinned.pick(state, p, half) == null, "a folder with one edition that fits is taken");
        check("Binaries/game.dll".equals(Pinned.pick(state, Install.editionPart(p, "addon", true), alone)), "a folder of the add-on alone");
        write(alone, "Binaries/game.dll", ADDON);
        new File(alone, "Binaries/game.dll").setLastModified(1700000000000L);
        check(Pinned.pick(state, Install.editionPart(p, "addon", true), alone) == null, "the add-on alone, right version");
    }

    static File archive(File file, boolean packed, Object... content) throws IOException {
        try (ZipOutputStream out = new ZipOutputStream(new FileOutputStream(file))) {
            for (int i = 0; i < content.length; i += 2) {
                byte[] data = (byte[]) content[i + 1];
                ZipEntry entry = new ZipEntry((String) content[i]);
                entry.setMethod(packed ? ZipEntry.DEFLATED : ZipEntry.STORED);
                if (!packed) {
                    CRC32 crc = new CRC32();
                    crc.update(data);
                    entry.setSize(data.length); entry.setCompressedSize(data.length); entry.setCrc(crc.getValue());
                }
                out.putNextEntry(entry);
                out.write(data);
                out.closeEntry();
            }
        }
        return file;
    }
    static Zip open(File file) throws IOException { return new Zip(new FileInputStream(file).getChannel()); }
    static Pinned.Archive source(File file) { return () -> { ++opened; return new FileInputStream(file); }; }

    /** Indexes the archive as the launcher's MountJob does; a packed file goes into the sidecar. */
    static File index(File archive, Install.ArchivePart plan, File sidecar) throws IOException {
        File index = new File(archive.getPath() + ".zmi");
        try (Zip zip = open(archive)) {
            StoredArchive.Plan items = StoredArchive.plan(zip, plan.root, plan.part.needed, Install.mountPrefix(plan.part));
            for (StoredArchive.Item item : items.items) if (!item.stored()) {
                ByteArrayOutputStream data = new ByteArrayOutputStream();
                byte[] buffer = new byte[65536];
                try (InputStream in = zip.open(item.entry)) { for (int n; (n = in.read(buffer)) > 0;) data.write(buffer, 0, n); }
                write(sidecar, item.path, data.toByteArray());
            }
            index.delete();
            StoredArchive.writeIndex(items, zip.length(), StoredArchive.fingerprint(zip), index);
        }
        return index;
    }

    static void archives(File dir) throws Exception {
        File state = new File(dir, "state");
        state.mkdirs();
        Spec.Part p = part();
        Spec.Distribution d = new Spec.Distribution();
        d.id = "game"; d.parts.add(p);
        List<Spec.Distribution> all = Collections.singletonList(d);
        for (boolean packed : new boolean[] {false, true}) {
            String name = packed ? "packed" : "stored";
            File good = archive(new File(dir, name + "-good.zip"), packed, "Game/Binaries/game.dll", BASE, "Game/data/a.pak", new byte[] {1},
                "Game/Addon/Binaries/game.dll", ADDON, "Game/Addon/Engine/a.pak", new byte[] {2});
            File bad = archive(new File(dir, name + "-bad.zip"), packed, "Game/BINARIES/Game.dll", OTHER, "Game/data/a.pak", new byte[] {1});
            File half = archive(new File(dir, name + "-half.zip"), packed, "Game/Binaries/game.dll", OTHER, "Game/data/a.pak", new byte[] {1},
                "Game/Addon/Binaries/game.dll", ADDON, "Game/Addon/Engine/a.pak", new byte[] {2});
            File alone = archive(new File(dir, name + "-alone.zip"), packed, "Addon/Binaries/game.dll", OTHER, "Addon/Engine/a.pak", new byte[] {2});
            for (File file : new File[] {good, bad, half, alone}) try (Zip zip = open(file)) {
                List<Install.ArchivePart> plan = Install.plan(zip, all);
                check(plan.size() == 1, file + ": one part");
                String wrong = Pinned.pick(zip, plan);
                check(file == good || file == half ? wrong == null : "Binaries/game.dll".equals(wrong), file + " before the import: " + wrong);
                File sidecar = new File(dir, file.getName() + ".side");
                File index = index(file, plan.get(0), sidecar);
                Spec.Part base = Install.editionPart(p, "base", false), addon = Install.editionPart(p, "addon", false);
                opened = 0;
                for (int i = 0; i < 2; ++i) {
                    String first = file == alone ? null : Pinned.mismatch(state, base, sidecar, index, source(file));
                    String second = file == bad ? null : Pinned.mismatch(state, addon, sidecar, index, source(file));
                    check(file == bad || file == half ? "Binaries/game.dll".equals(first) : first == null, file + " base: " + first);
                    check(file == alone ? "Addon/Binaries/game.dll".equals(second) : second == null, file + " add-on: " + second);
                }
                check(opened == (packed ? 0 : file == good || file == half ? 2 : 1), file + ": each file is read once, " + opened);
            }
        }
        /* The archive is replaced (another index): read again.  It cannot be opened or ends early: left to the game. */
        File file = archive(new File(dir, "swap.zip"), false, "Binaries/game.dll", BASE, "data/a.pak", new byte[] {1});
        Spec.Part base = Install.editionPart(p, "base", false);
        File index, sidecar = new File(dir, "swap.side");
        try (Zip zip = open(file)) { index = index(file, Install.plan(zip, all).get(0), sidecar); }
        File fresh = new File(dir, "fresh");
        fresh.mkdirs();
        check(Pinned.mismatch(fresh, base, sidecar, index, () -> { throw new FileNotFoundException("no permission"); }) == null, "an archive that cannot be opened");
        File cut = new File(dir, "cut.zip");
        Files.write(cut.toPath(), Arrays.copyOf(Files.readAllBytes(file.toPath()), 5000));
        check(Pinned.mismatch(fresh, base, sidecar, index, source(cut)) == null, "an archive that ends early");
        check(State.read(fresh, Pinned.CACHE).isEmpty(), "no digest is kept of what could not be read");
        check(Pinned.mismatch(fresh, base, sidecar, new File(dir, "no-index"), source(file)) == null, "no index");
        check(Pinned.mismatch(fresh, base, sidecar, index, source(file)) == null, "readable again: passes");
        archive(file, false, "Binaries/game.dll", OTHER, "data/a.pak", new byte[] {1});
        try (Zip zip = open(file)) { index = index(file, Install.plan(zip, all).get(0), sidecar); }
        check("Binaries/game.dll".equals(Pinned.mismatch(fresh, base, sidecar, index, source(file))), "the replaced archive is read again");
    }

    public static void main(String[] args) throws Exception {
        File dir = new File(args[0]);
        folders(new File(dir, "folders"));
        picks(new File(dir, "picks"));
        archives(new File(dir, "archives"));
        System.out.println("pinned version: folder, archive, both editions, unreadable files and the kept digests passed");
    }
}
'''

INSPECT = r'''
import java.io.File;
import java.util.*;
class Spec {
    static class Part { String id = "game"; List<String> required = new ArrayList<>(); Map<String, List<String>> requiredByEdition = new LinkedHashMap<>(); }
    static class Distribution { String id = "game"; List<Part> parts = new ArrayList<>(); }
    List<Distribution> distributions = new ArrayList<>();
    String downloadArchivePrefix = "";
}
class Texts { static final int GROUP_PICK = 1; static String t(Object c, int id) { return "pick"; } }
class State { static final String CHOICES = "choices"; static String get(Object c, String name, String key, String fallback) { return InspectCheck.edition; } }
class Install {
    static boolean mounted, archive = true, files = true;
    static Map<String, String> wrong = new HashMap<>();
    static int asked;
    static String selectedEdition(Object c) { return InspectCheck.edition; }
    static boolean editionAvailable(Object c, Spec s, Spec.Distribution d, Spec.Part p, String e) { return files && archive; }
    static File folder(Object c, Spec s, Spec.Distribution d, Spec.Part p) { return new File("."); }
    static String mount(Object c, Spec.Distribution d, Spec.Part p) { return mounted ? "content:zip" : ""; }
    static boolean archiveAvailable(Object c, Spec.Distribution d, Spec.Part p, String a) { return archive; }
    static Spec.Part editionPart(Spec.Part p, String e, boolean alone) { return p; }
    static List<String> missing(Spec.Part p, File f) { return files ? new ArrayList<>() : new ArrayList<>(Arrays.asList("a.dll")); }
    static boolean ambiguous(Object c, Spec s, Spec.Distribution d, Spec.Part p) { return false; }
    static List<File> legacyFolders(Object c, Spec s, Spec.Part p) { return new ArrayList<>(); }
    static List<File> downloadArchives(File f, String prefix) { return new ArrayList<>(); }
    static String wrongVersion(Object c, Spec s, Spec.Distribution d, Spec.Part p, String e) { ++asked; return wrong.get(e); }
}
class InspectCheck {
    static String edition = "base";
    static class Hooks { String installationProblem(Object c, String d, String p, File f) { return null; } }
    Spec spec = new Spec();
    Hooks hooks = new Hooks();
    List<String> extraMissing(Spec.Distribution d, Spec.Part p) { return new ArrayList<>(); }
    File downloadsFolder() { return new File("."); }
    /* PRODUCTION */
    FileStatus look() { FileStatus result = new FileStatus(); inspectFiles(result); return result; }
    public static void main(String[] args) {
        InspectCheck c = new InspectCheck();
        Spec.Distribution d = new Spec.Distribution();
        Spec.Part p = new Spec.Part();
        d.parts.add(p); c.spec.distributions.add(d);
        for (boolean mounted : new boolean[] {false, true}) {
            Install.mounted = mounted;
            Install.wrong.clear();
            assert c.look().ready.contains(d) : "the pinned version starts";
            Install.wrong.put("base", "a.dll");
            FileStatus status = c.look();
            assert !status.ready.contains(d) && "a.dll".equals(status.wrongVersion.get(p)) : "another version is not ready";
            assert status.missing.get(p).isEmpty() : "and nothing is called missing";
            edition = "addon";
            assert c.look().ready.contains(d) : "only the selected edition counts";
            edition = "base";
        }
        Install.asked = 0; Install.archive = false;
        assert !c.look().ready.contains(d) && Install.asked == 0 : "an unavailable archive is not asked for its version";
        Install.mounted = false; Install.archive = true; Install.files = false;
        assert !c.look().ready.contains(d) && Install.asked == 0 : "missing files come first";
        System.out.println("pinned version: the file inspection keeps another version from starting");
    }
}
'''


def check(root, folder):
    from run_tests import java_tool, android_jar
    classes, jar = folder / "classes", android_jar()
    work = folder / "pinned"
    source = work / "src/port/launcher/PinnedCheck.java"
    source.parent.mkdir(parents=True)
    source.write_text(CHECK, encoding="utf-8")
    path = os.pathsep.join([str(classes), str(jar)])
    subprocess.run([java_tool("javac"), "--release", "8", "-Xlint:-options", "-encoding", "UTF-8", "-cp", path, "-d", str(work), str(source)], check=True)
    result = subprocess.run([java_tool("java"), "-cp", os.pathsep.join([str(work), path]), "port.launcher.PinnedCheck", str(work / "data")],
                            capture_output=True, text=True)
    if result.returncode:
        print(result.stdout, result.stderr[-3000:])
        return False
    assert "another version of the game: Binaries/game.dll is " in result.stderr, "the found digest is logged"
    assert "the game checks it" in result.stderr, "an unreadable file is logged"
    print(result.stdout.strip())

    activity = (root / "android/src/port/launcher/LauncherActivity.java").read_text(encoding="utf-8")
    inspect = INSPECT.replace("/* PRODUCTION */", method(activity, "private static final class FileStatus") + "\n"
                              + method(activity, "private void inspectFiles("))
    target = work / "InspectCheck.java"
    target.write_text(inspect, encoding="utf-8")
    subprocess.run([java_tool("javac"), "--release", "8", "-Xlint:-options", "-encoding", "UTF-8", "-d", str(work), str(target)], check=True)
    subprocess.run([java_tool("java"), "-ea", "-cp", str(work), "InspectCheck"], check=True)
    for name, call in (("private void chooseFolder(", "Pinned.pick(State.privateFolder(this), f.part, f.folder)"),
                       ("private void readArchive(", "Pinned.pick(zip, plan, Install.selectedEdition(this))")):
        body = method(activity, name)
        assert call in body and "Failure.WRONG_VERSION" in body, name + " refuses another version before anything is saved or unpacked"
        assert body.index(call) < body.index("setBusy(null)"), name + " checks on the worker"

    import copy, launcher, json  # noqa: E401
    spec = json.loads((root / "examples/homm5.port.json").read_text(encoding="utf-8"))
    part = spec["distributions"][0]["parts"][0]
    file = next(f for f in part["required"] if not f.endswith("/"))
    digest = "0123456789abcdef" * 4
    addon = {"addon": ["Addon/a.dll", "Addon/data/"]}
    for change, valid in ((dict(), True), (dict(sha256={}), True), (dict(sha256={file: digest}), True),
                          (dict(sha256={"Addon/a.dll": digest}, requiredByEdition=addon), True),
                          (dict(sha256={"Addon/a.dll": digest}), False), (dict(sha256={"Addon/data/": digest}, requiredByEdition=addon), False),
                          (dict(sha256=None), False), (dict(sha256=[file]), False), (dict(sha256={file: digest.upper()}), False),
                          (dict(sha256={file: digest[:-1]}), False), (dict(sha256={file: digest + "\n"}), False), (dict(sha256={file: 7}), False)):
        changed = copy.deepcopy(spec)
        changed["distributions"][0]["parts"][0].update(change)
        try:
            launcher.validate(changed)
            assert valid, "must be refused: " + repr(change)
        except launcher.SpecError as failure:
            assert not valid and "sha256" in str(failure), failure
    print("pinned version: port.json validation passed")
    return True
