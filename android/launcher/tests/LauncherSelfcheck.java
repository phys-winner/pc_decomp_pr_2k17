package port.launcher;

import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.RandomAccessFile;
import java.lang.reflect.Field;
import java.nio.file.Files;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Collections;
import java.util.List;
import java.util.Map;
import java.util.zip.CRC32;

/** Plain-Java checks of the launcher base, run on the PC by tests/run_tests.py with fixtures it
 *  writes: archives, import plans and jobs, the stored-archive index, discovery, cleanup, texts. */
public final class LauncherSelfcheck {
    private static int failures, checks;

    private static void check(boolean condition, String what) {
        ++checks;
        if (!condition) {
            ++failures;
            System.out.println("FAIL " + what);
        }
    }

    public static void main(String[] args) throws Exception {
        File fixtures = new File(args[0]);
        java.util.Locale.setDefault(java.util.Locale.ENGLISH);
        Texts.reset();
        globs();
        paths();
        mooncrash(new File(fixtures, "mooncrash"));
        manifestEditionReadiness(fixtures);
        steamDiscovery(fixtures);
        texts();
        hyperOs();
        sizes();
        workProgress();
        versions();
        launches(new File(fixtures, "state"));
        memoryDefaults();
        probe();
        cacheFormats();
        performanceHud(new File(fixtures, "thermal"));
        List<Spec.Distribution> dists = Collections.singletonList(ut3());
        archive(new File(fixtures, "game.zip"), dists, new File(fixtures, "work"));
        archiveMd5(new File(fixtures, "stored.zip"));
        downloadArchives(new File(fixtures, "downloads"));
        zip64(new File(fixtures, "zip64.zip"));
        unsafe(new File(fixtures, "unsafe.zip"), dists);
        stored(new File(fixtures, "stored.zip"), new File(fixtures, "stored.zmi"));
        editions(new File(fixtures, "editions.zip"), new File(fixtures, "editions"));
        adopt(new File(fixtures, "adopt"));
        discovery(dists, new File(fixtures, "tree"));
        editionFolders(new File(fixtures, "edition-folders"));
        pickedFolderOthers(new File(fixtures, "picked-folders"));
        gogMetadata();
        cleanup(new File(fixtures, "clean"));
        turnip(new File(fixtures, "turnip"));
        System.out.println(checks + " checks, " + failures + " failed");
        System.exit(failures == 0 ? 0 : 1);
    }

    private static void steamDiscovery(File fixtures) throws Exception {
        File manifest = new File(fixtures, "base-required.txt");
        if (!manifest.isFile()) return;
        Spec.Part p = new Spec.Part(); p.id = "game";
        p.required.addAll(Files.readAllLines(manifest.toPath())); p.marker = p.required.get(0);
        p.requiredByEdition.put("base", new ArrayList<>(p.required));
        p.requiredByEdition.put("whiplash", Files.readAllLines(new File(fixtures, "edition-required.txt").toPath()));
        Spec.Distribution d = new Spec.Distribution(); d.id = "prey"; d.parts.add(p);
        for (String only : new String[]{"both", "base", "whiplash"}) {
            File parent = new File(fixtures, "steam-" + only), common = new File(parent, "steamapps/common");
            File root = new File(common, only.equals("both") ? "Prey" : "Copied installation");
            for (String edition : p.requiredByEdition.keySet()) if (only.equals("both") || only.equals(edition))
                for (String path : p.requiredByEdition.get(edition)) {
                    File entry = new File(root, path);
                    if (path.endsWith("/")) entry.mkdirs(); else write(entry, 1);
                }
            List<File> picks = new ArrayList<>(Arrays.asList(parent, common, root));
            for (String deep : new String[]{"Whiplash", "Binaries/Danielle/x64/Release", "Whiplash/GameSDK/Levels/Campaign/Whiplash/Crater"})
                if (new File(root,deep).isDirectory()) picks.add(new File(root,deep));
            for (File picked : picks) {
                List<Install.Found> found = Install.discover(d, picked);
                check(found.size() == 1 && found.get(0).folder.equals(root), "Steam/copy selection resolves one root: " + only + "/" + picked.getName());
                for (String edition : p.requiredByEdition.keySet())
                    check(Install.editionPresent(p, found.get(0).folder, edition) == (only.equals("both") || only.equals(edition)),
                        "one selection discovers exactly installed editions: " + only + "/" + edition);
            }
        }
        check(Texts.editionPlay(null, "whiplash").equals("☾  Play Mooncrash"), "Mooncrash Play has its own icon and title");
        check(Texts.editionPlay(null, "base").equals("▶  Play Prey"), "base Play has its own icon and title");
    }

    private static void mooncrash(File folder) throws Exception {
        Spec.Part p = new Spec.Part(); p.id="game"; p.folder=folder.getPath(); p.title="Prey";
        p.required.add("GameSDK/Textures.pak"); p.marker="GameSDK/Textures.pak";
        p.requiredByEdition.put("base", new ArrayList<>(p.required));
        p.requiredByEdition.put("whiplash", Arrays.asList("Whiplash/Binaries/Danielle/x64/Release/PreyDll.dll",
            "Whiplash/Engine/Engine.pak", "Whiplash/GameSDK/GameData.pak"));
        p.requiredByEdition.put("whiplash", new ArrayList<>(p.requiredByEdition.get("whiplash")));
        p.requiredByEdition.get("whiplash").add("Whiplash/GameSDK/Precache/Campaign.pak");
        p.needed.add(new Glob("GameSDK/")); p.needed.add(new Glob("Whiplash/"));
        check(!Install.present(p, folder), "empty install unavailable");
        for (String path : p.requiredByEdition.get("whiplash")) write(new File(folder, path), 1);
        check(Install.present(p,folder) && Install.editionPresent(p,folder,"whiplash"), "Mooncrash root needs no Textures.pak");
        check(!Install.editionPresent(p,folder,"base"), "Mooncrash cannot satisfy base files");
        write(new File(folder,"GameSDK/Textures.pak"),1);
        check(Install.editionPresent(p,folder,"base"), "both editions available");
        Spec.Distribution d=new Spec.Distribution();d.id="prey";d.parts.add(p);
        for (String prefix : new String[]{"", "Whiplash/", "Prey/Whiplash/"}) {
            File archive=new File(folder,"mc-"+prefix.length()+".zip");
            try (java.util.zip.ZipOutputStream out=new java.util.zip.ZipOutputStream(new FileOutputStream(archive))) {
                for (String path : new String[]{"Binaries/Danielle/x64/Release/PreyDll.dll", "Engine/Engine.pak",
                        "GameSDK/GameData.pak", "GameSDK/Precache/Campaign.pak", "GameSDK/Levels/Campaign/Whiplash/Crater/levelData_textures.pak"}) {
                    out.putNextEntry(new java.util.zip.ZipEntry(prefix+path));out.write(1);out.closeEntry();
                }
            }
            try (Zip zip=new Zip(new FileInputStream(archive).getChannel())) {
                List<Install.ArchivePart> plans=Install.plan(zip,Collections.singletonList(d));
                check(plans.size()==1 && plans.get(0).part.importSubfolder.equals("Whiplash"), "standalone MC archive target "+prefix);
                check(plans.size()==1 && plans.get(0).size==5 && plans.get(0).paths.size()==5, "MC archive size includes level paks "+prefix);
                File target = new File(folder,"standalone-"+prefix.length());
                write(new File(target,"GameSDK/Textures.pak"),3);
                Install.UnpackJob job=new Install.UnpackJob(null,zip,plans,Collections.singletonList(new File(target,"Whiplash")));
                job.run();
                check(job.failure==null && new File(target,"GameSDK/Textures.pak").length()==3 &&
                    new File(target,"Whiplash/GameSDK/Levels/Campaign/Whiplash/Crater/levelData_textures.pak").length()==1,
                    "standalone import preserves base and level pak "+prefix);
            }
        }
        // Play from the archive: a stored Mooncrash-only ZIP (either root level) is offered, and its index
        // lists the files below Whiplash/, the layout the game and the texture converter read.
        boolean wasMount = p.mount; p.mount = true;
        String[] mcFiles = {"Binaries/Danielle/x64/Release/PreyDll.dll", "Engine/Engine.pak", "GameSDK/GameData.pak",
            "GameSDK/Precache/Campaign.pak", "GameSDK/Levels/Campaign/Whiplash/Crater/levelData_textures.pak"};
        for (String prefix : new String[]{"", "Whiplash/", "Prey/Whiplash/"}) {
            File archive=new File(folder,"mc-stored-"+prefix.length()+".zip");
            try (java.util.zip.ZipOutputStream out=new java.util.zip.ZipOutputStream(new FileOutputStream(archive))) {
                for (String path : mcFiles) {
                    java.util.zip.ZipEntry e=new java.util.zip.ZipEntry(prefix+path);
                    if (!path.equals("Engine/Engine.pak")) {
                        CRC32 crc=new CRC32();crc.update(1);
                        e.setMethod(java.util.zip.ZipEntry.STORED);e.setSize(1);e.setCompressedSize(1);e.setCrc(crc.getValue());
                    }
                    out.putNextEntry(e);out.write(1);out.closeEntry();
                }
            }
            try (Zip zip=new Zip(new FileInputStream(archive).getChannel())) {
                List<Install.ArchivePart> plans=Install.plan(zip,Collections.singletonList(d));
                Install.ArchivePart part=plans.get(0);
                check(plans.size()==1 && part.part.mount && part.also.isEmpty() && part.compressed==1
                    && part.part.importEdition.equals("whiplash"), "stored MC-only archive offers Play from the archive "+prefix);
                check(Install.mountPrefix(part.part).equals("Whiplash/") && Install.mountPrefix(p).isEmpty(), "MC mount prefix "+prefix);
                StoredArchive.Plan mount=StoredArchive.plan(zip,part.root,part.part.needed,Install.mountPrefix(part.part));
                check(mount.items.size()==5 && mount.sidecarFiles==1, "MC mount plan "+mount.items.size()+"/"+mount.sidecarFiles+" "+prefix);
                File sidecar=new File(folder,"mc-sidecar-"+prefix.length()), index=new File(folder,"mc-"+prefix.length()+".zmi");
                for (StoredArchive.Item item : mount.items) {
                    check(item.path.startsWith("Whiplash/") && !item.path.startsWith("Whiplash/Whiplash/"), "MC index path "+item.path);
                    if (!item.stored()) write(new File(sidecar,item.path),1);   // where MountJob unpacks it
                }
                StoredArchive.writeIndex(mount,zip.length(),StoredArchive.fingerprint(zip),index);
                check(StoredArchive.matches(zip,index) && Install.mountedPresent(Install.editionPart(p,"whiplash",false),sidecar,index),
                    "MC-only index makes Mooncrash ready "+prefix);
                check(!Install.mountedPresent(Install.editionPart(p,"base",false),sidecar,index), "MC-only index never makes base ready "+prefix);
                new File(sidecar,"Whiplash/Engine/Engine.pak").delete();
                check(!Install.mountedPresent(Install.editionPart(p,"whiplash",false),sidecar,index), "missing MC sidecar file disables readiness "+prefix);
            }
        }
        p.mount = wasMount;
        File fullArchive = new File(folder,"full.zip");
        try (java.util.zip.ZipOutputStream out=new java.util.zip.ZipOutputStream(new FileOutputStream(fullArchive))) {
            for (String path : new String[]{"Prey/GameSDK/Textures.pak", "Prey/Whiplash/GameSDK/Precache/Campaign_textures-part0.pak"}) {
                out.putNextEntry(new java.util.zip.ZipEntry(path));out.write(1);out.closeEntry();
            }
        }
        try (Zip zip=new Zip(new FileInputStream(fullArchive).getChannel())) {
            List<Install.ArchivePart> plans=Install.plan(zip,Collections.singletonList(d));
            check(plans.size()==1 && plans.get(0).part.importSubfolder.isEmpty() && plans.get(0).paths.size()==2,
                "full Prey archive retains Whiplash subtree");
            File target=new File(folder,"unpacked");
            Install.UnpackJob job=new Install.UnpackJob(null,zip,plans,Collections.singletonList(target));job.run();
            check(job.failure==null && new File(target,"Whiplash/GameSDK/Precache/Campaign_textures-part0.pak").length()==1,
                "full import writes MC below root");
        }
        editionRegressions(folder, p, d);
        File dll=new File(folder,"Whiplash/Binaries/Danielle/x64/Release/PreyDll.dll");
        write(dll,0);
        check(!Install.editionPresent(p,folder,"whiplash"), "zero-byte Mooncrash DLL disabled");
    }

    private static void manifestEditionReadiness(File fixtures) throws Exception {
        File manifest = new File(fixtures,"edition-required.txt");
        if (!manifest.isFile()) return;
        Spec.Part p = new Spec.Part();p.id="game";p.title="Game";p.required.add("base.dat");p.marker="base.dat";
        List<String> required = Files.readAllLines(manifest.toPath(), java.nio.charset.StandardCharsets.UTF_8);
        p.requiredByEdition.put("whiplash",required);
        File root=new File(fixtures,"edition-readiness");
        for (String path : required) if (!path.contains("/Levels/")) write(new File(root,path),1);
        check(!Install.editionPresent(p,root,"whiplash"), "9: missing playable levels cannot be Ready");
        for (String path : required) write(new File(root,path),1);
        check(Install.editionPresent(p,root,"whiplash")&&!Install.editionPresent(p,root,"base"),
            "9: complete standalone edition is ready without base game");
        for (String path : new String[]{"Whiplash/GameSDK/Precache/Campaign.pak","Whiplash/Engine/Shaders.pak",
                "Whiplash/GameSDK/Levels/Campaign/Whiplash/Crater/level.pak"}) {
            check(required.contains(path), "9: runtime dependency is in manifest "+path);
            new File(root,path).delete();
            check(!Install.editionPresent(p,root,"whiplash"), "9: missing required runtime asset disables Play "+path);
            write(new File(root,path),1);
        }
        File zipFile=new File(fixtures,"zero-campaign.zip");
        try (java.util.zip.ZipOutputStream out=new java.util.zip.ZipOutputStream(new FileOutputStream(zipFile))) {
            for(String path : required) {
                out.putNextEntry(new java.util.zip.ZipEntry(path));
                if (!path.endsWith("/Precache/Campaign.pak")) out.write(1);
                out.closeEntry();
            }
        }
        Spec.Distribution d=new Spec.Distribution();d.id="game";d.parts.add(p);
        File destination=new File(fixtures,"staged-validated/Whiplash");write(new File(destination,"owner.dat"),7);
        try (Zip zip=new Zip(new FileInputStream(zipFile).getChannel())) {
            List<Install.ArchivePart> plans=Install.plan(zip,Collections.singletonList(d));
            check(plans.size()==1, "9: archive candidate can be inspected before nonempty staged validation");
            Install.UnpackJob job=new Install.UnpackJob(null,zip,plans,Collections.singletonList(destination));job.run();
            check(job.failure!=null && new File(destination,"owner.dat").length()==7,
                "9: incomplete staged import fails before replacing installed data");
        }
    }

    private static void editionRegressions(File folder, Spec.Part p, Spec.Distribution d) throws Exception {
        Spec.Part standalone = Install.editionPart(p, "whiplash", true);
        File custom = new File(folder, "custom-parent");
        File lower = new File(custom, "whiplash");
        for (String required : standalone.required) write(new File(lower, required), 2);
        check(Install.standaloneTarget(custom, standalone).getCanonicalFile().equals(lower.getCanonicalFile()), "13: import reuses existing child spelling");
        File unknown = new File(folder, "unknown-parent");
        write(new File(unknown, "Whiplash/owner-save"), 7);
        File safe = Install.standaloneTarget(unknown, standalone);
        check(!safe.exists() && !safe.getParentFile().equals(unknown)
            && safe.getName().equals("Whiplash"), "1: unknown child gets fresh parent and canonical child");
        check(new File(unknown,"Whiplash/owner-save").length()==7, "1: unknown data survives planning");
        long preserved = Install.preservedBytes(custom, Collections.singletonList("GameSDK/Textures.pak"), p);
        check(preserved == 2 * standalone.required.size(), "12: base replacement budgets complete preserved DLC");
        check(Install.preservedBytes(custom, Collections.singletonList("WHIPLASH/new.pak"), p) == preserved,
            "partial DLC always budgets complete existing edition");
        File baseZip = new File(folder,"replace-base.zip");
        try (java.util.zip.ZipOutputStream out=new java.util.zip.ZipOutputStream(new FileOutputStream(baseZip))) {
            out.putNextEntry(new java.util.zip.ZipEntry("GameSDK/Textures.pak"));out.write(1);out.closeEntry();
        }
        try (Zip zip=new Zip(new FileInputStream(baseZip).getChannel())) {
            List<Install.ArchivePart> plans=Install.plan(zip,Collections.singletonList(d));
            Install.UnpackJob job=new Install.UnpackJob(null,zip,plans,Collections.singletonList(custom));job.run();
            check(job.failure==null && Install.editionPresent(p,custom,"whiplash")
                && Install.child(custom,"Whiplash/GameSDK/Precache/Campaign.pak").length()==2,
                "12: base replacement carries the fully budgeted existing edition");
        }
        for (int partialSize : new int[]{0, 1}) {
            File partialZip = new File(folder,"partial-dlc-" + partialSize + ".zip");
            try (java.util.zip.ZipOutputStream out=new java.util.zip.ZipOutputStream(new FileOutputStream(partialZip))) {
                out.putNextEntry(new java.util.zip.ZipEntry("GameSDK/Textures.pak"));out.write(1);out.closeEntry();
                out.putNextEntry(new java.util.zip.ZipEntry("Whiplash/Binaries/Danielle/x64/Release/PreyDll.dll"));
                out.write(new byte[partialSize]);out.closeEntry();
            }
            try (Zip zip=new Zip(new FileInputStream(partialZip).getChannel())) {
                List<Install.ArchivePart> plans=Install.plan(zip,Collections.singletonList(d));
                Install.UnpackJob job=new Install.UnpackJob(null,zip,plans,Collections.singletonList(custom));job.run();
                check(job.failure==null && Install.editionPresent(p,custom,"whiplash"), "partial incoming DLC cannot remove complete installed DLC");
                for (String path : p.requiredByEdition.get("whiplash"))
                    check(Install.child(custom,path).length()==2, "preserved complete DLC byte sizes " + partialSize + "/" + path);
            }
        }
        File nested = new File(folder,"outer-incomplete.zip");
        try (java.util.zip.ZipOutputStream out=new java.util.zip.ZipOutputStream(new FileOutputStream(nested))) {
            for (String path : standalone.required) {
                // Outer root shares the common files but lacks the campaign and base texture marker.
                if (!path.equals("GameSDK/Precache/Campaign.pak")) {
                    out.putNextEntry(new java.util.zip.ZipEntry("Prey/"+path));out.write(1);out.closeEntry();
                }
                out.putNextEntry(new java.util.zip.ZipEntry("Prey/Whiplash/"+path));out.write(1);out.closeEntry();
            }
        }
        try (Zip zip=new Zip(new FileInputStream(nested).getChannel())) {
            List<Install.ArchivePart> plans=Install.plan(zip, Collections.singletonList(d));
            check(plans.size()==1 && plans.get(0).root.equals("prey/whiplash/"),
                "6: incomplete outer candidate cannot hide complete standalone child");
        }
        File mounted = new File(folder,"mounted.zip"), index = new File(folder,"mounted.zmi"), sidecar = new File(folder,"sidecar");
        Spec.Part mountedPart=new Spec.Part();mountedPart.required.add("bin/game.dll");
        for (int size : new int[]{0,3}) {
            try (java.util.zip.ZipOutputStream out=new java.util.zip.ZipOutputStream(new FileOutputStream(mounted))) {
                out.putNextEntry(new java.util.zip.ZipEntry("bin/game.dll"));out.write(new byte[size]);out.closeEntry();
            }
            try (Zip zip=new Zip(new FileInputStream(mounted).getChannel())) {
                StoredArchive.Plan plan=StoredArchive.plan(zip,"",Collections.emptyList());
                index.delete();
                StoredArchive.writeIndex(plan,zip.length(),StoredArchive.fingerprint(zip),index);
            }
            check(!Install.mountedPresent(mountedPart,sidecar,index), "10: zero or missing sidecar DLL disables readiness "+size);
        }
        write(new File(sidecar,"bin/game.dll"),3);
        check(Install.mountedPresent(mountedPart,sidecar,index), "10: complete extracted DLL enables mounted readiness");
        write(new File(sidecar,"bin/game.dll"),2);
        check(!Install.mountedPresent(mountedPart,sidecar,index), "10: truncated extracted DLL disables readiness");
        // A stored zero-byte entry must also fail, independently of the sidecar flag.
        try (java.util.zip.ZipOutputStream out=new java.util.zip.ZipOutputStream(new FileOutputStream(mounted))) {
            java.util.zip.ZipEntry entry=new java.util.zip.ZipEntry("bin/game.dll");
            entry.setMethod(java.util.zip.ZipEntry.STORED);entry.setSize(0);entry.setCompressedSize(0);entry.setCrc(0);
            out.putNextEntry(entry);out.closeEntry();
        }
        try (Zip zip=new Zip(new FileInputStream(mounted).getChannel())) {
            index.delete();
            StoredArchive.writeIndex(StoredArchive.plan(zip,"",Collections.emptyList()),zip.length(),StoredArchive.fingerprint(zip),index);
        }
        check(!Install.mountedPresent(mountedPart,sidecar,index), "10: zero-byte stored DLL disables readiness");
    }

    private static void cacheFormats() {
        List<String> mixed = Arrays.asList("ASTC_4x4", "ETC2_RGB", "EAC_RG11_SNORM");
        for (String name : mixed) check(TextureFormats.cacheFormat(name, true), "ASTC cache format " + name);
        check(!TextureFormats.cacheFormat("ASTC_4x4", false) && !TextureFormats.cacheFormat("ASTC_NOT_A_FORMAT", true),
            "the two targets retain their format validation");
        long astc = 1L << TextureFormats.index("ASTC_4x4");
        check(Boolean.TRUE.equals(TextureFormats.supports(astc, TextureFormats.ASTC)) &&
            Boolean.FALSE.equals(TextureFormats.supports(astc, mixed)),
            "ASTC alone reads a pure ASTC cache and lacks the ETC2 and EAC in a mixed cache");
    }

    private static void downloadArchives(File folder) throws IOException {
        String prefix = "ts2_game_data_md5_";
        check(Install.downloadArchives(folder, prefix).isEmpty(), "unavailable Downloads has no suggestions");
        Files.createDirectories(new File(folder, prefix + "folder.zip").toPath());
        Files.createDirectories(new File(folder, "subfolder").toPath());
        Files.createFile(new File(folder, "subfolder/" + prefix + "hidden.zip").toPath());
        Files.createFile(new File(folder, "another.zip").toPath());
        File first = new File(folder, prefix + "Abc (1).ZIP");
        File second = new File(folder, prefix + "def.zip");
        Files.createFile(second.toPath());
        Files.createFile(first.toPath());
        check(Install.downloadArchives(folder, prefix).equals(Arrays.asList(first, second)), "suggest only matching Downloads files");
        check(Install.downloadArchives(folder, "").isEmpty(), "Downloads suggestions are opt-in");
    }

    private static void performanceHud(File thermal) throws IOException {
        check(FpsCounter.fpsHeight(16667, 60) > 0.99f && Math.abs(FpsCounter.fpsHeight(33333, 60) - 0.5f) < 0.001f
            && FpsCounter.fpsHeight(0, 60) == 0, "FPS graph shows 60 and 30 FPS at their linear heights");
        check(FpsCounter.frameRate(30, 500_000).equals("60.0") && FpsCounter.color(66_667) == 0xffff0000,
            "UT3's FPS and frame-time graph scales");
        check(FpsCounter.screen(2424, 1080, 60, 59.94f).endsWith("limit 59.94 FPS"), "fractional FPS limit");
        check(FpsCounter.battery(78, 100, 334).equals("78% · 33.4 °C"), "battery temperature in tenths of a degree");
        check(FpsCounter.power(-850_000, 4012).equals("3.4 W · battery draw"), "watts from battery discharge");
        check(FpsCounter.power(1_200_000, 4400).equals("5.3 W · charging"), "battery charging power");
        check(FpsCounter.power(0, 4400).equals("0.0 W · battery idle"), "zero net battery power");
        check(FpsCounter.power(Long.MIN_VALUE, 4012).isEmpty() && FpsCounter.power(-850_000, 0).isEmpty(),
            "missing battery readings do not produce watts");

        String[][] zones = {{"cpu-0-0-usr", "52900"}, {"CPU-1", "634"}, {"cpu-2", "200000"}, {"kgsl", "59"},
            {"gpu-bcl", "120"}, {"cpu-skin", "80"}, {"battery", "390"}, {"gpu-invalid", "unavailable"}};
        for (int i = 0; i < zones.length; ++i) {
            File zone = new File(thermal, "thermal_zone" + i);
            Files.createDirectories(zone.toPath());
            Files.write(new File(zone, "type").toPath(), Collections.singletonList(zones[i][0]));
            Files.write(new File(zone, "temp").toPath(), Collections.singletonList(zones[i][1]));
        }
        List<File> cpu = new ArrayList<>(), gpu = new ArrayList<>();
        SystemInfo.findSensors(thermal, cpu, gpu);
        check(cpu.size() == 3 && gpu.size() == 2, "only named CPU/GPU sensors are sampled");
        check(SystemInfo.temperature(cpu).equals("63.4 °C") && SystemInfo.temperature(gpu).equals("59.0 °C"),
            "readable valid CPU/GPU temperatures with degree, deci-degree and millidegree inputs");
        check(SystemInfo.temperature(Collections.emptyList()).isEmpty(), "missing sensors omit the temperature row");
    }

    static void archiveMd5(File file) throws Exception {
        String sample = "26c88efafdd63fe4fc5fa15ed1a66506";
        check(sample.equals(ArchiveMd5.expected("ts2_game_data_md5_" + sample + ".zip")), "the tagged MD5 in a game archive name");
        check(sample.equalsIgnoreCase(ArchiveMd5.expected("data-MD5-" + sample.toUpperCase(java.util.Locale.ROOT) + " (1).ZIP")),
            "case and duplicate download suffix do not hide the MD5");
        check(sample.equals(ArchiveMd5.expected("data_" + sample + ".zip")), "an untagged 32-digit hex checksum");
        check(sample.equals(ArchiveMd5.expected("data_" + sample.replace('2', '3') + "_md5_" + sample + ".zip")),
            "prefer the explicitly tagged MD5 when another token occurs");
        check(ArchiveMd5.expected("data.zip") == null && ArchiveMd5.expected(null) == null, "archives without a checksum skip it");
        check(ArchiveMd5.expected("data_md5_" + sample + sample + ".zip") == null &&
            ArchiveMd5.expected("data_md5_" + sample + "z.zip") == null && ArchiveMd5.expected("data_md5_26c8.zip") == null,
            "longer and incomplete tokens do not imply MD5");

        byte[] data = Files.readAllBytes(file.toPath());
        String expected = VulkanDriver.hex(java.security.MessageDigest.getInstance("MD5").digest(data));
        try (FileInputStream in = new FileInputStream(file)) {
            in.getChannel().position(data.length);
            java.util.List<Long> reads = new java.util.ArrayList<>();
            check(ArchiveMd5.matches(in.getChannel(), expected.toUpperCase(java.util.Locale.ROOT), (done, size) -> {
                check(size == data.length && (reads.isEmpty() ? done == 0 : done > reads.get(reads.size() - 1)), "MD5 byte progress");
                reads.add(done);
            }), "full archive matches");
            check(reads.size() >= 3 && reads.get(reads.size() - 1) == data.length, "progress reaches the actual byte count");
            check(in.getChannel().position() == data.length, "verification covers all bytes without moving the archive channel");
        }
        data[256 * 1024 + 4] ^= 1;
        File changed = new File(file.getParentFile(), "md5-changed.zip");
        Files.write(changed.toPath(), data);
        try (FileInputStream in = new FileInputStream(changed)) {
            check(!ArchiveMd5.matches(in.getChannel(), expected, (done, size) -> {}), "changed payload must fail verification");
            try {
                ArchiveMd5.matches(in.getChannel(), expected, (done, size) -> { if (done > 0) Thread.currentThread().interrupt(); });
                check(false, "cancelled hash must stop");
            } catch (java.io.InterruptedIOException stopped) { check(Thread.interrupted(), "cancellation preserves interrupt"); }
        }
        File empty = new File(file.getParentFile(), "empty.zip");
        Files.write(empty.toPath(), new byte[0]);
        try (FileInputStream in = new FileInputStream(empty)) {
            check(ArchiveMd5.matches(in.getChannel(), "d41d8cd98f00b204e9800998ecf8427e",
                (done, size) -> check(done == 0 && size == 0, "empty archive")), "empty digest");
        }
        check(Texts.failure(null, new Failure(Failure.MD5_MISMATCH, expected)).contains(expected), "checksum mismatch identifies expected sum");
    }

    static Spec.Distribution ut3() {
        Spec.Distribution d = new Spec.Distribution();
        d.id = "ut3";
        d.activity = "org.example.GameActivity";
        Spec.Part game = new Spec.Part();
        game.id = "game";
        game.marker = "UTGame/CookedPC/";
        game.required.addAll(Arrays.asList("UTGame/CookedPC/", "UTGame/Config/", "Engine/Config/"));
        game.needed.add(new Glob("UTGame/"));
        game.needed.add(new Glob("Engine/"));
        Spec.Part images = new Spec.Part();
        images.id = "images";
        images.marker = "UT3.exe";
        images.required.addAll(Arrays.asList("UT3.exe", "PhysXCore.dll"));
        d.parts.add(game);
        d.parts.add(images);
        return d;
    }

    static void memoryDefaults() {
        Spec.Option option = new Spec.Option();
        option.defaultMinRamGiB = 5;
        long minimum = 5L << 30;
        check("0".equals(Launch.memoryDefault(option, minimum - 1)), "4 GB mode defaults off below 5 GiB RAM");
        check("1".equals(Launch.memoryDefault(option, minimum)), "4 GB mode defaults on at 5 GiB RAM");
        check("1".equals(Launch.memoryDefault(option, 12L << 30)), "RAM threshold uses 64-bit arithmetic");
        check("0".equals(Launch.memoryDefault(option, 0)), "unavailable RAM information defaults off");
    }

    /** The player's own Turnip driver: packages with and without meta.json, a bare library, refusals. */
    static void turnip(File dir) throws IOException {
        File drivers = new File(dir, "drivers");
        drivers.mkdirs();
        byte[] library = elf(2, 3, 183), arm32 = elf(1, 3, 40), program = elf(2, 2, 183);
        File packaged = zip(new File(dir, "Turnip_T30.zip"), "meta.json",
            "{\"schemaVersion\": 1, \"name\": \"Turnip \\\"T30\\\" \\u00e9\", \"libraryName\": \"vulkan.purple.so\"}".getBytes("UTF-8"),
            "vulkan.purple.so", library);
        String[] driver = VulkanDriver.TURNIP.unpack(packaged, packaged.getName(), drivers);
        check(driver[0].matches("libturnip-[0-9a-f]{64}[.]so") && "Turnip \"T30\" \u00e9".equals(driver[1]), "a package's meta.json names library and title: "
            + Arrays.toString(driver));
        check(Arrays.equals(library, Files.readAllBytes(new File(drivers, driver[0]).toPath())), "the library is copied whole");
        File single = zip(new File(dir, "single.zip"), "drivers/libvulkan_freedreno.so", library, "readme.txt", new byte[] {'x'});
        check(driver[0].equals(VulkanDriver.TURNIP.unpack(single, "single.zip", drivers)[0]), "identical libraries share a cache file, including a ZIP without meta.json");
        File bare = new File(dir, "bare");
        Files.write(bare.toPath(), library);
        String[] bareDriver = VulkanDriver.TURNIP.unpack(bare, "my turnip", drivers);
        check(driver[0].equals(bareDriver[0]) && "my_turnip.so".equals(bareDriver[1]), "a bare library shares the cache and keeps its safe title");
        String[] panvk = VulkanDriver.PANVK.unpack(packaged, packaged.getName(), drivers);
        check(panvk[0].matches("libpanvk-[0-9a-f]{64}[.]so") && panvk[1].equals(driver[1])
            && panvk[0].equals(VulkanDriver.PANVK.unpack(bare, "panvk.so", drivers)[0]),
            "PanVK keeps a separate cache for the same ZIP and bare library");
        Files.write(bare.toPath(), arm32);
        check(refused(bare, drivers, "64-bit"), "a 32-bit library is refused");
        Files.write(bare.toPath(), program);
        check(refused(bare, drivers, "AArch64 shared"), "an executable is refused");
        Files.write(bare.toPath(), "these words are not a driver library at all".getBytes("UTF-8"));
        check(refused(bare, drivers, "too short"), "a file that is no ELF is refused");
        File missing = zip(new File(dir, "missing.zip"), "meta.json", "{\"libraryName\": \"vulkan.ad07xx.so\"}".getBytes("UTF-8"),
            "other.so", library);
        check(refused(missing, drivers, "lacks"), "a package without its library is refused");
        byte[] stub = new byte[32];
        stub[0] = 0x7F; stub[1] = 'E'; stub[2] = 'L'; stub[3] = 'F';
        File wrong = zip(new File(dir, "wrong.zip"), "helper.so", stub, "meta.json",
            "{\"name\": \"real\", \"libraryName\": \"vulkan.purple.so\"}".getBytes("UTF-8"), "vulkan.purple.so", library);
        String[] picked = VulkanDriver.TURNIP.unpack(wrong, "wrong.zip", drivers);
        check(driver[0].equals(picked[0]) && "real".equals(picked[1]), "meta.json's library wins over an earlier stub .so");
        File unnamed = zip(new File(dir, "unnamed.zip"), "helper.so", stub, "libvulkan_freedreno.so", library);
        check(driver[0].equals(VulkanDriver.TURNIP.unpack(unnamed, "unnamed.zip", drivers)[0]),
            "without meta.json the only non-stub .so is the driver");
        byte[] truncated = java.util.Arrays.copyOf(library, 1136);
        /* Claim a load and a section table past the 1136-byte prefix, as a cut-off real ELF does. */
        truncated[32] = 64; truncated[54] = 56; truncated[56] = 1;
        truncated[40] = (byte) 0x00; truncated[41] = (byte) 0x10; truncated[58] = 64; truncated[60] = 1;
        File cut = new File(dir, "cut.so");
        Files.write(cut.toPath(), truncated);
        check(refused(cut, drivers, "damaged"), "a 1136-byte ELF whose headers sit past the end is refused");
        /* install() copies the picker file to picked-*.part inside the drivers dir, then unpacks that path.
           unpack must not deleteParts(dir) first, or the copy is gone and every import dies with ENOENT. */
        File pickedOk = File.createTempFile("picked-", ".part", drivers);
        Files.write(pickedOk.toPath(), library);
        String[] fromPart = VulkanDriver.TURNIP.unpack(pickedOk, "picked-driver.so", drivers);
        File storedPart = new File(drivers, fromPart[0]);
        check(fromPart[0].matches("libturnip-[0-9a-f]{64}[.]so") && storedPart.isFile()
            && Arrays.equals(library, Files.readAllBytes(storedPart.toPath())),
            "a picked-*.part inside the drivers dir unpacks and the stored library stays: " + Arrays.toString(fromPart));
        pickedOk.delete();
        File pickedCut = File.createTempFile("picked-", ".part", drivers);
        Files.write(pickedCut.toPath(), truncated);
        java.util.Set<String> turnips = new java.util.TreeSet<String>();
        File[] have = drivers.listFiles((d, name) -> name.startsWith("libturnip-") && name.endsWith(".so"));
        if (have != null) for (File one : have) turnips.add(one.getName());
        IOException damage = null;
        try {
            VulkanDriver.TURNIP.unpack(pickedCut, "qa-truncated-driver.so", drivers);
        } catch (IOException e) {
            damage = e;
        }
        pickedCut.delete();
        check(damage != null && VulkanDriver.damaged(damage),
            "a truncated ELF prefix in picked-*.part is damaged, not a missing file: " + damage);
        File[] still = drivers.listFiles((d, name) -> name.startsWith("libturnip-") && name.endsWith(".so"));
        java.util.Set<String> afterCut = new java.util.TreeSet<String>();
        if (still != null) for (File one : still) afterCut.add(one.getName());
        check(turnips.equals(afterCut), "a damaged picked-*.part leaves no libturnip-*.so: " + afterCut);
        check(driver[0].equals("libturnip-" + VulkanDriver.sha(new File(drivers, driver[0])) + ".so"),
            "the stored name is the SHA-256 of the bytes that were kept");
        check("evil.so".equals(VulkanDriver.TURNIP.safe("../../evil.so")) && "libvulkan_turnip.so".equals(VulkanDriver.TURNIP.safe("..")),
            "names lose their folders and leading dots");
        File[] left = drivers.listFiles((d, name) -> name.endsWith(".part"));
        check(left != null && left.length == 0, "no partial copies stay behind");
    }

    private static boolean refused(File picked, File drivers, String reason) {
        try {
            VulkanDriver.TURNIP.unpack(picked, picked.getName(), drivers);
            return false;
        } catch (IOException e) {
            return String.valueOf(e.getMessage()).contains(reason);
        }
    }

    /** A tiny ELF64 image: header, one PT_LOAD that covers the file, and a section table inside it. */
    private static byte[] elf(int elfClass, int type, int machine) {
        byte[] data = new byte[64 + 56 + 64];
        data[0] = 0x7F; data[1] = 'E'; data[2] = 'L'; data[3] = 'F';
        data[4] = (byte) elfClass; data[5] = 1; data[6] = 1;
        data[16] = (byte) type; data[18] = (byte) machine; data[19] = (byte) (machine >> 8);
        data[32] = 64; data[40] = (byte) (64 + 56);
        data[52] = 64; data[54] = 56; data[56] = 1; data[58] = 64; data[60] = 1;
        data[64] = 1; /* PT_LOAD */
        int filesz = data.length;
        data[64 + 32] = (byte) filesz; data[64 + 33] = (byte) (filesz >> 8);
        data[64 + 40] = (byte) filesz; data[64 + 41] = (byte) (filesz >> 8);
        return data;
    }

    private static File zip(File file, Object... entries) throws IOException {
        try (java.util.zip.ZipOutputStream out = new java.util.zip.ZipOutputStream(new FileOutputStream(file))) {
            for (int i = 0; i < entries.length; i += 2) {
                out.putNextEntry(new java.util.zip.ZipEntry((String) entries[i]));
                out.write((byte[]) entries[i + 1]);
                out.closeEntry();
            }
        }
        return file;
    }

    static void workProgress() {
        WorkProgress progress = new WorkProgress();
        progress.update(0, 0, 10000);
        check(progress.percent == 0 && progress.remainingSeconds < 0, "ETA waits for meaningful samples");
        for (int i = 1; i <= 6; ++i) progress.update(i * 1000L, i * 1000L, 10000);
        check(progress.percent == 60 && progress.bytesPerSecond == 1000 && progress.remainingSeconds == 4,
            "steady byte progress has an accurate rate and remaining time");
        progress.update(10000, 6000, 10000);
        check(progress.bytesPerSecond == 0 && progress.remainingSeconds < 0, "a stalled operation has no invented ETA");
        progress.update(11000, 7000, 0);
        check(progress.percent < 0 && progress.remainingSeconds < 0, "unknown totals have neither percentage nor ETA");
        progress.update(12000, 100, 10000);
        check(progress.remainingSeconds < 0, "a reset counter discards the old rate");
        progress.update(13000, Long.MAX_VALUE, Long.MAX_VALUE);
        check(progress.percent == 100 && progress.remainingSeconds < 0, "large counters do not overflow percentage");
        check("1:01".equals(WorkProgress.duration(61)) && "1:00:01".equals(WorkProgress.duration(3601)), "progress durations");
        String line = new WorkProgress().describe("ru", true, 1000, 2000, 5, 10);
        check(line.contains("50%") && line.contains("текстуры: 5 / 10") && line.contains("прошло"), "texture progress includes counts and elapsed time");
        String space = Texts.failure(null, new Failure(Failure.FULL, null, 200000000, 100000000));
        check(space.contains("200") && space.contains("100"), "disk-space failures retain required and available sizes");
    }

    static void globs() {
        check(new Glob("directx9c/").matches("DirectX9c/DXSETUP.exe"), "folder glob matches inside, any case");
        check(new Glob("directx9c/").matches("directx9c/a/b/c.cab"), "folder glob matches deep");
        check(!new Glob("directx9c/").matches("UTGame/directx9c/x"), "folder glob is anchored at the root");
        check(new Glob("*.pdf").matches("Manual.PDF"), "star matches at the top");
        check(!new Glob("*.pdf").matches("docs/Manual.pdf"), "star stays in one folder");
        check(new Glob("**/*.pdf").matches("docs/en/Manual.pdf") && new Glob("**/*.pdf").matches("Manual.pdf"), "double star spans folders");
        check(new Glob("Binaries/PS3/**").matches("binaries/ps3/x.elf"), "trailing double star");
        check(new Glob("a/**/b.txt").matches("a/b.txt") && new Glob("a/**/b.txt").matches("a/x/y/b.txt"), "inner double star");
        check(new Glob("unins???.exe").matches("unins000.exe") && !new Glob("unins???.exe").matches("unins0000.exe"), "question marks");
        check(new Glob("directx9c/").mayMatchBelow("DirectX9c") && new Glob("directx9c/").mayMatchBelow("directx9c/sub"), "may match below a folder");
        check(!new Glob("*.pdf").mayMatchBelow("docs") && new Glob("**/*.pdf").mayMatchBelow("docs/en"), "prunes unreachable folders");
    }

    static void paths() {
        check("a/b".equals(Install.relative("a\\./b")), "relative normalises separators and dots");
        check(Install.relative("../evil") == null && Install.relative("a/../../x") == null, "relative rejects parent folders");
        check(Install.relative("/etc/passwd") == null && Install.relative("C:/Windows/x") == null, "relative rejects absolute paths");
        check("".equals(Install.relative(".")) && "a".equals(Install.relative("a/./")), "relative of a dot is the root");
        check("UTGame/x.ini".equals(Install.strip("UT3 Copy/UTGame/x.ini", 1)), "strip removes leading folders");
    }

    static void texts() throws ReflectiveOperationException {
        Field f = Texts.class.getDeclaredField("TEXTS");
        f.setAccessible(true);
        String[][] table = (String[][]) f.get(null);
        for (int id : new int[]{Texts.EDITION, Texts.EDITION_FILES_MISSING, Texts.EDITION_RUNNING, Texts.EDITIONS_FOUND, Texts.PLAY_EDITION, Texts.SWITCH_EDITION, Texts.SWITCH_CONFIRM, Texts.SWITCH_MISSING, Texts.SWITCH_WAIT})
            for (int language = 1; language < Texts.LANGUAGES.length; language++)
                check(!table[id][language].equals(table[id][0]) || id == Texts.EDITION && language == 2,
                    "edition text " + id + " is translated into " + Texts.LANGUAGES[language]);
        check(table[Texts.EDITION_RUNNING][1].contains("Выйдите из игры"), "Russian edition guard explains how to exit");
        check(table.length == Texts.LAST + 1, "one row per text id (" + table.length + " rows, last id " + Texts.LAST + ")");
        check(Texts.t(null, Texts.PICKER_DISABLED_BUILTIN).endsWith("The built-in browser is used instead."),
            "the disabled-picker note is a whole sentence");
        check(!Texts.t(null, Texts.FIXED_HINT).contains("%"), "the fixed-part hint does not repeat the folder");
        for (int i = 0; i < table.length; ++i) {
            check(table[i].length == Texts.LANGUAGES.length, "row " + i + " has every language");
            for (String s : table[i]) check(s != null && !s.isEmpty(), "row " + i + " has no empty text");
            int formats = table[i][0].split("%", -1).length;
            for (String s : table[i]) check(s.split("%", -1).length == formats, "row " + i + " keeps its format arguments: " + s);
        }
    }

    /** HyperOS by Build.MANUFACTURER and Build.VERSION.INCREMENTAL (HyperOs.detected). */
    static void hyperOs() {
        check(HyperOs.detected("Xiaomi", "OS3.0.3.0.WNLRUXM"), "HyperOS 3 is HyperOS");
        check(HyperOs.detected("Xiaomi", "OS2.0.1.0.VNCCNXM"), "HyperOS 2 is HyperOS");
        check(!HyperOs.detected("Xiaomi", "V14.0.5.0.TMRMIXM"), "MIUI 14 is not HyperOS");
        check(!HyperOs.detected("Xiaomi", ""), "an empty version is not HyperOS");
        check(!HyperOs.detected("Xiaomi", null), "a missing version is not HyperOS");
        check(HyperOs.detected("XIAOMI", "OS3.0.3.0.WNLRUXM") && HyperOs.detected("xiaomi", "OS3.0.3.0.WNLRUXM"),
            "the manufacturer is compared without case");
        check(!HyperOs.detected("Google", "OS3.0.3.0.WNLRUXM") && !HyperOs.detected(null, "OS3.0.3.0.WNLRUXM"),
            "another manufacturer's OS-like version is not HyperOS");
        check(!HyperOs.detected("Xiaomi", "OS3") && !HyperOs.detected("Xiaomi", "xOS3.0.3.0"), "the version starts with OS<major>.<minor>");
        String why = Texts.fmt(null, Texts.HYPEROS_WHY, "One UI", HyperOs.advice(HyperOs.SAMSUNG, 0));
        check(why.startsWith("One UI keeps the processor") && why.contains("For full performance, add it to Gaming Hub")
            && !why.contains("%") && !why.contains("Game Turbo") && Texts.t(null, Texts.HYPEROS_LOG).contains("%s"),
            "the tip names the system and its own tool; the log paragraph names the path");
        check("Open Gaming Hub".equals(Texts.fmt(null, Texts.HYPEROS_OPEN, HyperOs.tool(HyperOs.SAMSUNG, 0)))
            && "Smoother play on HyperOS".equals(Texts.fmt(null, Texts.HYPEROS_TITLE, HyperOs.system(HyperOs.XIAOMI, "Xiaomi"))),
            "the button and the title are built from the vendor's names");
        check(Texts.fmt(null, Texts.HYPEROS_LOG, "/sdcard/Port/game.log").startsWith("Game log: /sdcard/Port/game.log\n"),
            "the log paragraph shows the full path");
        check(new PortHooks() { }.logFile(null, "game") == null, "a port without logFile names no log");
    }

    static void sizes() {
        check("0 KB".equals(Texts.size(null, 0)), "zero bytes: " + Texts.size(null, 0));
        check("0.5 KB".equals(Texts.size(null, 512)), "half a kilobyte: " + Texts.size(null, 512));
        check("12 KB".equals(Texts.size(null, 12_000)), "kilobytes below 0.1 MB: " + Texts.size(null, 12_000));
        check("0.1 MB".equals(Texts.size(null, 100_000)), "0.1 MB: " + Texts.size(null, 100_000));
        check("37 MB".equals(Texts.size(null, 37_000_000)), "megabytes: " + Texts.size(null, 37_000_000));
        check("4.2 GB".equals(Texts.size(null, 4_200_000_000L)), "gigabytes: " + Texts.size(null, 4_200_000_000L));
    }

    /** Launch records: a refused start names its reason and is not blamed on the renderer. */
    static void launches(File dir) throws java.io.IOException {
        dir.mkdirs();
        Launch.recordStart(dir, "ut3", "10:1", "gles");
        File marker = new File(dir, "fatal-ut3.bin");
        java.nio.file.Files.write(marker.toPath(), new byte[]{11, 42, 1, 0, 0});
        check(Launch.fatalSignal(dir, "ut3", 298, 1) == 11 && Launch.fatalSignal(dir, "ut3", 42, 1) == 0
            && Launch.fatalSignal(dir, "other", 298, 1) == 0, "only the crashing edition and PID receive its signal");
        java.nio.file.Files.write(marker.toPath(), new byte[]{11, 42, 1, 0, 0, 1, 42, 1, 0, 0});
        check(Launch.fatalSignal(dir, "ut3", 298, 1) == 11, "first present and fatal signal share the native journal");
        java.util.Properties record = State.read(dir, State.launch("ut3"));
        check("gles".equals(Renderers.failed(record, "10:1")), "a start without its first frame names its renderer");
        check(Renderers.failed(record, "11:2") == null, "another build's record says nothing");
        check(Launch.refusal(record, "10:1") == null, "a start the game did not refuse has no reason");
        Launch.recordFailure(dir, "ut3", "Game language files are missing: INT\n");
        record = State.read(dir, State.launch("ut3"));
        check("Game language files are missing: INT".equals(Launch.refusal(record, "10:1")), "Launch.failed records the reason: " + record);
        check(Renderers.failed(record, "10:1") == null, "a refused start does not blame the renderer");
        check("1".equals(record.getProperty("started")) && "gles".equals(record.getProperty("renderer")), "the start record stays");
        State.update(dir, State.launch("ut3"), values -> values.setProperty("edition", "whiplash"));
        RendererFailure.write(RendererFailure.file(dir,"ut3"), 298, "lost", "gles", System.currentTimeMillis(), 0, "old Mooncrash error");
        Launch.recordStart(dir, "ut3", "10:1", "dxvk");
        record = State.read(dir, State.launch("ut3"));
        check("whiplash".equals(State.read(dir, State.launch("ut3-whiplash")).getProperty("edition")), "outgoing launch record is archived under its actual edition");
        check(Launch.fatalSignal(dir, "ut3-whiplash", 298, 1) == 11, "outgoing native crash diagnostics survive the next start");
        check(RendererFailure.read(RendererFailure.file(dir,"ut3-whiplash")).reason.equals("old Mooncrash error"), "outgoing renderer diagnostics survive under their edition");
        check(Launch.refusal(record, "10:1") == null && "dxvk".equals(Renderers.failed(record, "10:1")), "a new start clears the reason");
        State.update(dir, State.launch("ut3"), values -> values.setProperty("exit", "0"));
        check(Renderers.failed(State.read(dir, State.launch("ut3")), "10:1") == null, "a start the player closed is no renderer's fault");
        State.update(dir, State.launch("ut3"), values -> { values.setProperty("exit", "73"); });
        check("dxvk".equals(Renderers.failed(State.read(dir, State.launch("ut3")), "10:1")), "another exit is told");
        State.update(dir, State.launch("ut3"), values -> values.setProperty("reached", "1"));
        check(Renderers.failed(State.read(dir, State.launch("ut3")), "10:1") == null, "a start that reached its first frame did not fail");
    }

    static Spec.Mode mode(String id, String kind) {
        Spec.Mode m = new Spec.Mode();
        m.id = id;
        m.kind = kind;
        m.title = id;
        return m;
    }

    /** The driver check's report decides the DXVK modes; unchecked ones are never picked by themselves. */
    static void probe() {
        PortHooks none = new PortHooks() { };
        try {
            check(none.packedLibraries(null).isEmpty() && none.checkLibraries(null, "turnip", java.util.Collections.<String>emptyList()) == null,
                "a game without packed libraries keeps nativeLibraryDir for its modes and the Turnip check");
        } catch (java.io.IOException e) {
            check(false, "the default checkLibraries never fails");
        }
        none.checkedLibraries(null, "turnip", null);
        check(Probe.startFailure(new IllegalStateException("Not allowed to start service")) == null,
            "a background-start rejection is retried, never cached as a Vulkan failure");
        java.util.Map<String, String> denied = Probe.parse(Probe.startFailure(new SecurityException("permission denied\nservice")));
        check("error".equals(denied.get("stock.status")) && "permission denied service".equals(denied.get("stock.error"))
            && "skipped".equals(denied.get("turnip.status")), "a permanent service-start error keeps a single-line diagnostic");
        Spec.Mode dxvk = mode("dxvk", "vulkan"), turnip = mode("turnip", "turnip"), gles = mode("gles", "gles");
        java.util.Map<String, String> mali = Probe.parse("stock.status=missing\nstock.device=Mali-G715\nstock.vendor=13b5\n"
            + "stock.api=1.4.305\nstock.formats=0\nstock.missing=bcTextures\nturnip.status=skipped\n");
        Renderers.Status s = Renderers.judge(null, dxvk, mali);
        check(!s.available && s.reason.contains("DXT5"), "no BC1-3: DXVK is unavailable and says why: " + s.reason);
        dxvk.needsBC = false;
        s = Renderers.judge(null, dxvk, mali);
        check(s.available && s.verified, "a mode that does not need BC passes the same driver");
        dxvk.needsBC = true;
        s = Renderers.judge(null, turnip, mali);
        check(!s.available && s.reason.contains("Mali-G715"), "Turnip is not offered on a Mali GPU: " + s.reason);
        java.util.Map<String, String> adreno = Probe.parse("stock.status=missing\nstock.vendor=5143\nstock.api=1.1.128\n"
            + "stock.formats=54\nturnip.formats=54\nstock.missing=vulkan13,robustness2\nturnip.status=ok\nturnip.vendor=5143\nturnip.api=1.3.289\n");
        s = Renderers.judge(null, dxvk, adreno);
        check(!s.available && s.reason.contains("1.1.128") && s.reason.contains("robustness2"), "old system driver: " + s.reason);
        s = Renderers.judge(null, turnip, adreno);
        check(s.available && s.verified, "a passing Turnip check makes Turnip verified");
        check(!Renderers.judge(null, dxvk, Probe.parse("stock.status=crash\n")).available, "a crashed check makes the mode unavailable");
        java.util.Map<String, String> fine = Probe.parse("stock.status=ok\nstock.formats=54\nstock.vendor=13b5\n");
        check(Renderers.judge(null, dxvk, fine).verified, "a passing check makes DXVK verified");

        /* "probe": "version": the port's own Vulkan renderer needs a driver that loads and its version only. */
        Spec.Mode own = mode("vulkan", "vulkan");
        own.probe = "version";
        own.vulkan = Spec.vulkanVersion("1.1");
        own.needsBC = false;
        check(own.versionProbe() && !dxvk.versionProbe() && !mode("t", "turnip").versionProbe(), "a Vulkan mode asks for the version check only with probe version");
        Spec.Mode ownTurnip = mode("ot", "turnip");
        ownTurnip.probe = "version";
        check(ownTurnip.versionProbe() && mode("pv", "panvk").versionProbe() && mode("pv", "panvk").vulkanKind(),
            "Turnip can select the version check and PanVK defaults to it");
        ownTurnip.vulkan = Spec.vulkanVersion("1.1");
        ownTurnip.needsBC = false;
        s = Renderers.judge(null, ownTurnip, Probe.parse("turnip.status=missing\nturnip.api=1.3.289\nturnip.missing=robustness2\nturnip.bc=111\n"));
        check(s.available && s.verified, "the port's own renderer on Turnip ignores DXVK's missing features");
        Spec.Mode pan = mode("pan", "panvk");
        pan.vulkan = Spec.vulkanVersion("1.1");
        pan.needsBC = false;
        s = Renderers.judge(null, pan, Probe.parse("panvk.status=ok\npanvk.api=1.4.335\npanvk.vendor=13b5\npanvk.driverId=20\n"));
        check(s.available && s.verified, "a loading Mesa PanVK verifies the panvk mode");
        s = Renderers.judge(null, pan, Probe.parse("panvk.status=ok\npanvk.api=1.4.335\npanvk.vendor=13b5\npanvk.driverId=9\n"));
        check(!s.available, "another driver than PanVK does not verify the panvk mode: " + s.reason);
        Map<String, String> panMissing = Probe.parse("panvk.status=missing\npanvk.api=1.4.363\npanvk.vendor=13b5\n"
            + "panvk.driverId=20\npanvk.missing=bcTextures,robustness2\npanvk.bc=000\n");
        check(Renderers.judge(null, pan, panMissing).verified, "a port's own PanVK renderer ignores optional DXVK requirements");
        pan.probe = "dxvk";
        pan.needsBC = true;
        check(!pan.versionProbe() && !Renderers.judge(null, pan, panMissing).available, "DXVK on PanVK requires BC and Vulkan features");
        check(!Renderers.judge(null, pan, fine).available, "a stock report cannot verify PanVK");
        String readyPan = "panvk.status=ok\npanvk.api=1.4.363\npanvk.vendor=13b5\npanvk.bc=111\npanvk.formats=54\npanvk.driverId=";
        check(Renderers.judge(null, pan, Probe.parse(readyPan + "20\n")).verified, "a passing PanVK check makes DXVK on PanVK available");
        check(!Renderers.judge(null, pan, Probe.parse(readyPan + "9\n")).available, "DXVK on PanVK requires the PanVK driver");
        s = Renderers.judge(null, own, adreno);
        check(s.available && s.verified, "Vulkan 1.1.128 without DXVK's 1.3 and robustness2 runs the port's own 1.1 renderer");
        s = Renderers.judge(null, own, mali);
        check(s.available && s.verified, "no BC1-3 is no reason when the mode does not need them");
        own.needsBC = true;
        s = Renderers.judge(null, own, Probe.parse("stock.status=missing\nstock.api=1.4.305\nstock.bc=000\nstock.formats=0\nstock.missing=bcTextures\n"));
        check(!s.available && s.reason.contains("DXT5"), "a mode that needs BC1-3 still says so: " + s.reason);
        own.needsBC = false;
        own.vulkan = Spec.vulkanVersion("1.0");
        own.maintenance1 = true;
        check(!Renderers.judge(null, own, Probe.parse("stock.status=ok\nstock.api=1.0.82\n")).available,
            "Vulkan 1.0 negative viewport requires maintenance1");
        check(Renderers.judge(null, own, Probe.parse("stock.status=ok\nstock.api=1.0.82\nstock.maintenance1=1\n")).verified,
            "Vulkan 1.0 with maintenance1 qualifies");
        own.vulkanRequires.add("robustBufferAccess");
        Map<String, String> robust = Probe.parse("stock.status=missing\nstock.api=1.0.82\nstock.maintenance1=1\nstock.robustBufferAccess=0\n");
        s = Renderers.judge(null, own, robust);
        check(!s.available && s.reason.contains("robustBufferAccess"), "required feature is checked for a native mode");
        robust.put("stock.robustBufferAccess", "1");
        check(Renderers.judge(null, own, robust).verified && Probe.requirements(java.util.Arrays.asList(own)).contains("+robustBufferAccess"),
            "native requirements qualify the mode and enter the cache key");
        own.vulkanRequires.clear();
        own.maintenance1 = false;
        long exact = TextureFormats.gles(new int[]{0x83f1, 0x8dbe, 0x8e8e, 0x93d4}, "GL_EXT_texture_compression_dxt1");
        check(TextureFormats.missing(exact, java.util.Arrays.asList("DXT1", "BC5", "BC5_SNORM", "BC6H_SFLOAT", "ASTC_6x6_SRGB", "BC7_SRGB"))
            .equals(java.util.Arrays.asList("BC5", "BC7_SRGB")), "signed, sRGB and ASTC footprint are independent");
        check(TextureFormats.supports(exact, java.util.Collections.emptyList()) == null, "unspecified source or conversion target");
        own.vulkan = Spec.vulkanVersion("1.3");
        s = Renderers.judge(null, own, adreno);
        check(!s.available && s.reason.contains("1.1.128") && s.reason.contains("1.3") && !s.reason.contains("DXVK"),
            "an older driver than the mode's Vulkan version: " + s.reason);
        own.vulkan = Spec.vulkanVersion("1.1");
        s = Renderers.judge(null, own, Probe.parse("stock.status=error\nstock.error=vkCreateInstance failed -9\n"));
        check(!s.available && s.reason.contains("vkCreateInstance"), "a driver that does not load: " + s.reason);
        check(!Renderers.judge(null, own, Probe.parse("stock.status=crash\n")).available, "a crashed check: unavailable");
        s = Renderers.judge(null, own, Probe.parse("stock.status=skipped\n"));
        check(s.available && !s.verified, "no check yet: choosable, not verified");
        check(Renderers.apiVersion("1.1.128") == ((1 << 22) | (1 << 12) | 128) && Renderers.apiVersion("") == 0
            && Renderers.apiVersion("?") == 0, "the check's apiVersion text");
        Map<String,String> versions = Probe.parse("stock.status=error\nturnip.status=ok\nturnip.api=1.3.335\npanvk.status=missing\npanvk.api=1.4.363\n");
        check(RendererInfo.title("turnip", "Vulkan", "Vulkan (system)", 0, Spec.vulkanVersion("1.0"), versions)
            .equals("Vulkan 1.3.335 (Turnip)"), "Turnip labels its own version despite an older system driver");
        check(RendererInfo.title("panvk", "Vulkan", "Vulkan (system)", 0, 0, versions)
            .equals("Vulkan 1.4.363 (PanVK)"), "PanVK version does not require DXVK's optional features");
        check(RendererInfo.title("turnip", "Vulkan", "Vulkan (system)", 0, Spec.vulkanVersion("1.3"), null)
            .equals("Vulkan (Turnip)"), "an unprobed custom driver does not inherit the system version");
        versions.put("turnip.missing", "notTurnip");
        check(RendererInfo.title("turnip", "Vulkan", "Vulkan (system)", 0, 0, versions).equals("Vulkan (Turnip)"),
            "a rejected driver identity cannot provide Turnip's version");
        check(RendererInfo.title("gles", "OpenGL ES", "", 0x30002, 0, null).equals("OpenGL ES 3.2"), "GLES title uses device version");
        check(Probe.requirements(java.util.Arrays.asList(dxvk, turnip, gles)).isEmpty(),
            "ports with DXVK's rules keep their report key");
        check("|probe:vulkan=1.1".equals(Probe.requirements(java.util.Arrays.asList(gles, own))),
            "the version check's requirements are part of the report key");
        own.needsBC = true;
        check(!Probe.requirements(java.util.Arrays.asList(gles, own)).equals("|probe:vulkan=1.1"),
            "and change with them");
        own.needsBC = false;

        java.util.List<Renderers.Status> pending = java.util.Arrays.asList(new Renderers.Status(gles, true, true, null),
            new Renderers.Status(dxvk, true, false, "not checked"));
        check("gles".equals(Renderers.effective("gles", pending, "dxvk", false)), "an unchecked mode is never chosen automatically");
        check("dxvk".equals(Renderers.effective("gles", pending, "dxvk", true)), "the player may still choose an unchecked mode");
        check("gles".equals(Renderers.effective("dxvk", pending, "dxvk", false)), "not even as the port's default");
        java.util.List<Renderers.Status> refused = java.util.Arrays.asList(new Renderers.Status(gles, true, true, null),
            new Renderers.Status(dxvk, false, false, "no BC"));
        check("gles".equals(Renderers.effective("gles", refused, "dxvk", true)), "an unavailable choice falls back to the default");
    }

    static void versions() {
        check(Renderers.version(30) == 11 && Renderers.version(32) == 12 && Renderers.version(33) == 13 && Renderers.version(37) == 17,
            "Android versions of API levels");
        check(Spec.vulkanVersion("1.3") == ((1 << 22) | (3 << 12)), "Vulkan 1.3 as PackageManager writes it");
    }

    static void archive(File file, List<Spec.Distribution> dists, File work) throws Exception {
        Zip zip = new Zip(new FileInputStream(file).getChannel());
        List<Install.ArchivePart> plan = Install.plan(zip, dists);
        check(plan.size() == 2, "the archive holds both parts");
        Install.ArchivePart game = plan.get(0), images = plan.get(1);
        check("ut3 copy/".equals(game.root), "the game's root is the folder above UTGame: " + game.root);
        check(game.paths.contains("UTGame/CookedPC/Maps/DM-Deck.ut3") && game.paths.contains("Engine/Config/BaseEngine.ini"),
            "the game's files keep their case under the root: " + game.paths);
        check(!game.paths.contains("directx9c/dxsetup.exe") && game.paths.size() == 3, "only the folders the part needs");
        check("images/".equals(images.root) && images.paths.size() == 2, "the images part: " + images.root + " " + images.paths);
        check(game.compressed > 0 && images.compressed == 0, "compressed bytes are counted");

        File gameTarget = new File(work, "game"), imageTarget = new File(work, "images");
        gameTarget.mkdirs();
        Files.write(new File(gameTarget, "old.txt").toPath(), "previous".getBytes("UTF-8"));
        Install.UnpackJob job = new Install.UnpackJob(null, zip, plan, Arrays.asList(gameTarget, imageTarget));
        job.run();
        check(job.failure == null, "unpacking works: " + job.failure);
        check(new File(gameTarget, "UTGame/CookedPC/Maps/DM-Deck.ut3").length() == 100000, "unpacked file size");
        check(!new File(gameTarget, "old.txt").exists() && !new File(work, "game.old").exists() && !new File(work, "game.part").exists(),
            "the previous folder is replaced and nothing is left aside");
        check(new File(imageTarget, "UT3.exe").isFile(), "the second part is unpacked too");
        check(job.done == job.total && job.total > 0, "progress reaches the total");

        Zip again = new Zip(new FileInputStream(file).getChannel());
        List<Install.ArchivePart> plan2 = Install.plan(again, dists);
        Install.UnpackJob stopped = new Install.UnpackJob(null, again, plan2.subList(0, 1), Collections.singletonList(gameTarget));
        stopped.cancelled = true;
        stopped.run();
        check(stopped.failure != null && stopped.failure.code == Failure.CANCELLED, "a stopped job fails as cancelled");
        check(new File(gameTarget, "UTGame/CookedPC/Maps/DM-Deck.ut3").isFile() && !new File(work, "game.part").exists(),
            "a stopped job leaves the previous files and no staging folder");

        File corrupt = new File(work, "corrupt.zip");
        Files.copy(file.toPath(), corrupt.toPath());
        try (RandomAccessFile raf = new RandomAccessFile(corrupt, "rw")) {
            Zip probe = new Zip(new FileInputStream(corrupt).getChannel());
            for (Zip.Entry e : probe.entries) if (e.name.endsWith("DM-Deck.ut3")) { raf.seek(probe.dataOffset(e) + 500); raf.write(0x5A ^ raf.read()); }
            probe.close();
        }
        Zip bad = new Zip(new FileInputStream(corrupt).getChannel());
        List<Install.ArchivePart> plan3 = Install.plan(bad, dists);
        File fresh = new File(work, "fresh");
        Install.UnpackJob broken = new Install.UnpackJob(null, bad, plan3.subList(0, 1), Collections.singletonList(fresh));
        broken.run();
        check(broken.failure != null && broken.failure.code == Failure.CORRUPT && !fresh.exists() && !new File(work, "fresh.part").exists(),
            "a CRC mismatch fails and leaves nothing: " + broken.failure);

        File recovered = new File(work, "recover");
        new File(recovered.getPath() + Install.PART, "x").mkdirs();
        new File(recovered.getPath() + Install.OLD, "kept").mkdirs();
        check(Install.recover(recovered) && recovered.isDirectory() && new File(recovered, "kept").isDirectory()
            && !new File(recovered.getPath() + Install.PART).exists(), "an interrupted swap is rolled back");
    }

    static void zip64(File file) throws IOException {
        Zip zip = new Zip(new FileInputStream(file).getChannel());
        check(zip.entries.size() == 2 && zip.entries.get(0).size == 70000, "ZIP64 records are read");
        CRC32 crc = new CRC32();
        byte[] buffer = new byte[8192];
        try (java.io.InputStream in = zip.open(zip.entries.get(0))) { for (int n; (n = in.read(buffer)) > 0;) crc.update(buffer, 0, n); }
        check(crc.getValue() == zip.entries.get(0).crc, "a ZIP64 entry reads whole");
        zip.close();
    }

    static void unsafe(File file, List<Spec.Distribution> dists) throws IOException {
        Zip zip = new Zip(new FileInputStream(file).getChannel());
        try {
            Install.plan(zip, dists);
            check(false, "a path out of the archive is refused");
        } catch (Failure f) {
            check(f.code == Failure.UNSAFE, "a path out of the archive is refused as unsafe");
        } finally {
            zip.close();
        }
    }

    static void stored(File file, File index) throws IOException {
        Zip zip = new Zip(new FileInputStream(file).getChannel());
        StoredArchive.Plan plan = StoredArchive.plan(zip, "", new ArrayList<>());
        check(plan.items.size() == 4 && plan.sidecarFiles == 1, "stored and compressed items: " + plan.items.size() + "/" + plan.sidecarFiles);
        try (RandomAccessFile raw = new RandomAccessFile(file, "r")) {
            for (StoredArchive.Item item : plan.items) {
                if (!item.stored()) continue;
                byte[] data = new byte[(int) item.entry.size];
                raw.seek(item.offset);
                raw.readFully(data);
                CRC32 crc = new CRC32();
                crc.update(data);
                check(crc.getValue() == item.entry.crc, "a stored item's bytes are at its offset: " + item.path);
            }
        }
        StoredArchive.writeIndex(plan, zip.length(), StoredArchive.fingerprint(zip), index);
        check(StoredArchive.matches(zip,index), "archive fingerprint and size match");
        File changedZip=new File(file+".changed");
        byte[] replacement=java.nio.file.Files.readAllBytes(file.toPath());
        for(int i=0;i<replacement.length-20;i++)if(replacement[i]==0x50&&replacement[i+1]==0x4b&&replacement[i+2]==1&&replacement[i+3]==2){replacement[i+16]^=1;break;}
        java.nio.file.Files.write(changedZip.toPath(),replacement);
        try(Zip replaced=new Zip(new FileInputStream(changedZip).getChannel())) {
            check(!StoredArchive.matches(replaced,index), "same URI and length with changed ZIP rejects old offsets");
        }
        java.nio.file.Files.write(changedZip.toPath(),Arrays.copyOf(replacement,replacement.length-1));
        boolean rejected=false;
        try(Zip truncated=new Zip(new FileInputStream(changedZip).getChannel())) {rejected=!StoredArchive.matches(truncated,index);}
        catch(IOException expected){rejected=true;}
        check(rejected,"shorter ZIP at same URI rejects old offsets");
        File changedIndex=new File(index+".changed");
        java.nio.file.Files.copy(index.toPath(),changedIndex.toPath(),java.nio.file.StandardCopyOption.REPLACE_EXISTING);
        try(java.io.RandomAccessFile r=new java.io.RandomAccessFile(changedIndex,"rw")) {
            r.seek(8);r.writeLong(0);
        }
        check(!StoredArchive.matches(zip,changedIndex), "changed length cannot reuse index");
        java.nio.file.Files.copy(index.toPath(),changedIndex.toPath(),java.nio.file.StandardCopyOption.REPLACE_EXISTING);
        try(java.io.RandomAccessFile r=new java.io.RandomAccessFile(changedIndex,"rw")) {
            r.seek(16);r.write(new byte[32]);
        }
        check(!StoredArchive.matches(zip,changedIndex), "same length changed central directory cannot reuse index");
        check(index.isFile() && index.length() > 48, "the index is written");
        byte[] head = new byte[4];
        try (FileInputStream in = new FileInputStream(index)) { check(in.read(head) == 4 && "ZMI1".equals(new String(head, "US-ASCII")), "index magic"); }
        zip.close();
    }

    static Spec.Distribution edition(String id, String marker, List<String> required, List<String> needed) {
        Spec.Distribution d = new Spec.Distribution();
        d.id = id;
        d.activity = "org.example." + id;
        Spec.Part game = new Spec.Part();
        game.id = "game";
        game.marker = marker;
        game.required.addAll(required);
        for (String n : needed) game.needed.add(new Glob(n));
        d.parts.add(game);
        return d;
    }

    /** An archive of several distributions: parts in one folder are unpacked once for all of them;
     *  targets of one import never coincide. */
    static void editions(File file, File work) throws Exception {
        Spec.Distribution tribes = edition("tribes", "bin/game.exe", Arrays.asList("bin/game.exe", "data/base.pak", "data/tribes.pak"),
            Arrays.asList("bin/", "data/"));
        Spec.Distribution addon = edition("addon", "bin2/game.exe", Arrays.asList("bin2/game.exe", "data/base.pak", "data2/addon.pak"),
            Arrays.asList("bin2/", "data/", "data2/"));
        Spec.Distribution orig = edition("orig", "bin/game.exe", Arrays.asList("bin/game.exe", "data/base.pak", "data/patch.pak"),
            Arrays.asList("bin/", "data/"));
        Zip zip = new Zip(new FileInputStream(file).getChannel());
        List<Install.ArchivePart> plan = Install.plan(zip, Arrays.asList(tribes, addon, orig));
        check(plan.size() == 2, "the add-on and the original in one folder are one part: " + plan.size());
        Install.ArchivePart standalone = plan.get(0), gold = plan.get(1);
        check(standalone.distribution == tribes && "games/tribes/".equals(standalone.root) && standalone.also.isEmpty(),
            "the standalone distribution keeps its own part: " + standalone.root);
        check(gold.distribution == addon && gold.also.size() == 1 && gold.also.get(0).distribution == orig
            && gold.served().size() == 2, "the original is unpacked with the add-on");
        check(gold.paths.contains("bin/game.exe") && gold.paths.contains("bin2/game.exe") && gold.paths.contains("data/patch.pak")
            && !gold.paths.contains("Manual.pdf"), "the merged part carries what each needs: " + gold.paths);
        check(new java.util.HashSet<>(gold.paths).size() == gold.paths.size(), "no file twice: " + gold.paths);
        long size = 0;
        for (Zip.Entry e : gold.entries) size += e.size;
        check(size == gold.size, "the merged size is its files' size");
        for (int i = 1; i < gold.entries.size(); ++i)
            check(gold.entries.get(i - 1).header < gold.entries.get(i).header, "the merged part is read in archive order");

        File shared = new File(work, "game");
        List<File> targets = Install.distinct(plan, Arrays.asList(shared, shared));
        check(targets.get(0).equals(shared) && targets.get(1).equals(new File(work, "game-2")),
            "two parts of one import never share a folder: " + targets);
        new File(work, "game-2").mkdirs();
        targets = Install.distinct(plan, Arrays.asList(shared, shared));
        check(targets.get(1).equals(new File(work, "game-3")), "a free name is not an existing folder: " + targets);
        Install.UnpackJob job = new Install.UnpackJob(null, zip, plan, Arrays.asList(new File(work, "tribes"), new File(work, "gold")));
        job.run();
        check(job.failure == null, "unpacking several distributions works: " + job.failure);
        check(Install.present(tribes.parts.get(0), new File(work, "tribes")), "the standalone distribution is complete");
        check(Install.present(addon.parts.get(0), new File(work, "gold")) && Install.present(orig.parts.get(0), new File(work, "gold")),
            "one folder holds the add-on and the original");
        check(!new File(work, "gold/Manual.pdf").exists(), "what neither needs stays in the archive");
    }

    /** An earlier launcher's settings: taken only where the player has chosen nothing yet. */
    static void adopt(File dir) {
        dir.mkdirs();
        State.update(dir, State.CHOICES, values -> values.setProperty("part.toe.game", "/sdcard/Chosen"));
        java.util.Map<String, String> old = new java.util.LinkedHashMap<>();
        old.put("part.toe.game", "/sdcard/Old");
        old.put("part.hof.game", "/sdcard/Gold");
        old.put("option.new_creature_framework", "1");
        old.put("intro.toe", "0");
        old.put("last", "hof");
        old.put("language", "ru");
        old.put("../escape", "x");
        List<String> taken = Launch.adopt(dir, old);
        java.util.Properties choices = State.read(dir, State.CHOICES);
        check("/sdcard/Chosen".equals(choices.getProperty("part.toe.game")), "a choice made here stays");
        check("/sdcard/Gold".equals(choices.getProperty("part.hof.game")) && "1".equals(choices.getProperty("option.new_creature_framework"))
            && "0".equals(choices.getProperty("intro.toe")) && "hof".equals(choices.getProperty("last")), "the old choices are taken: " + choices);
        check(!choices.containsKey("language") && !choices.containsKey("../escape") && taken.size() == 4,
            "only the base's own kinds of choices are taken: " + taken);
        check(Launch.adopt(dir, old).isEmpty(), "taking them again changes nothing");
    }

    static void discovery(List<Spec.Distribution> dists, File tree) throws IOException {
        File base = new File(tree, "Download/games/UT3 Steam");
        for (String folder : new String[] {"UTGame/CookedPC", "UTGame/Config", "Engine/Config"}) new File(base, folder).mkdirs();
        List<Install.Found> found = Install.discover(dists, new File(tree, "Download"));
        check(found.size() == 1 && found.get(0).part.id.equals("game") && found.get(0).folder.equals(base),
            "discovery finds the game folder below the chosen one");
        found = Install.discover(dists, new File(base, "UTGame/CookedPC"));
        check(found.size() == 1 && found.get(0).folder.equals(base), "discovery finds the game folder above the chosen one");
        check(Install.missing(dists.get(0).parts.get(1), base).size() == 2, "missing files of a part are named");
    }

    /** Selecting an edition is independent even when its siblings and a shared Gold copy exist. */
    static void editionFolders(File root) throws IOException {
        Spec.Distribution original = edition("original", "bin/game.exe", Arrays.asList("bin/game.exe", "data/base.pak", "DataLS/patch.pak"),
            Collections.singletonList("data/"));
        Spec.Distribution addon = edition("addon", "bina1/game.exe", Arrays.asList("bina1/game.exe", "data/base.pak", "dataa1/addon.pak"),
            Collections.singletonList("dataa1/"));
        Spec.Distribution tribes = edition("tribes", "bin/game.exe", Arrays.asList("bin/game.exe", "data/base.pak", "data/tribes.pak"),
            Collections.singletonList("data/"));
        File vanilla = new File(root, "game-vanilla"), hof = new File(root, "game-hof"), toe = new File(root, "game");
        for (Spec.Distribution d : Arrays.asList(original, addon, tribes)) {
            File target = d == original ? vanilla : d == addon ? hof : toe;
            for (String path : d.parts.get(0).required) write(new File(target, path), 32);
            List<Install.Found> found = Install.discover(d, root);
            check(found.size() == 1 && found.get(0).distribution == d && found.get(0).folder.equals(target),
                "choosing " + d.id + " discovers only its own directory");
        }
        // A valid add-on may contain the original, without either choice taking over the other.
        for (String path : original.parts.get(0).required) write(new File(hof, path), 32);
        List<Install.Found> found = Install.discover(original, hof);
        check(found.size() == 1 && found.get(0).distribution == original && found.get(0).folder.equals(hof),
            "the original can explicitly use the shared add-on installation");
        found = Install.discover(addon, new File(hof, "bina1"));
        check(found.size() == 1 && found.get(0).folder.equals(hof), "an edition's bin child resolves to its installation");
        write(new File(toe, "data/base.pak"), 0);
        check(!Install.present(tribes.parts.get(0), toe), "a zero-byte required archive never makes an edition ready");
        check(Install.missing(tribes.parts.get(0), toe).contains("data/base.pak (0 B)"), "the empty archive is named with its size");
        check(Install.discover(tribes, root).isEmpty(), "an incomplete selected edition never falls back to another edition");
        new File(vanilla, "DataLS/patch.pak").delete();
        check(Install.missing(original.parts.get(0), vanilla).equals(Collections.singletonList("DataLS/patch.pak")),
            "a missing patch is diagnosed by its precise relative path");
        check(Install.present(ut3().parts.get(0), new File(root, "empty")) == false, "missing directories are still required");
        File directories = new File(root, "directories");
        for (String path : ut3().parts.get(0).required) new File(directories, path).mkdirs();
        check(Install.present(ut3().parts.get(0), directories), "required directory markers need no nonempty-file check");
    }

    /** A folder picked for one edition also offers the editions beside it, each folder group once,
     *  but never a folder that holds the chosen edition too (The Void: the original's files are a
     *  subset of Tension's). */
    static void pickedFolderOthers(File root) throws IOException {
        Spec.Distribution original = edition("original", "bin/game.exe", Arrays.asList("bin/game.exe", "data/base.pak", "DataLS/patch.pak"),
            Collections.singletonList("data/"));
        Spec.Distribution addon = edition("addon", "bina1/game.exe", Arrays.asList("bina1/game.exe", "bin/game.exe", "data/base.pak", "dataa1/addon.pak"),
            Collections.singletonList("dataa1/"));
        Spec.Distribution tribes = edition("tribes", "bin/game.exe", Arrays.asList("bin/game.exe", "data/base.pak", "data/tribes.pak"),
            Collections.singletonList("data/"));
        original.parts.get(0).folderGroup = addon.parts.get(0).folderGroup = "gold";
        List<Spec.Distribution> all = Arrays.asList(tribes, addon, original);
        File games = new File(root, "Games"), gold = new File(games, "Heroes V"), toe = new File(games, "Tribes of the East");
        for (Spec.Distribution d : Arrays.asList(original, addon)) for (String path : d.parts.get(0).required) write(new File(gold, path), 32);
        for (String path : tribes.parts.get(0).required) write(new File(toe, path), 32);
        List<Install.Found> chosen = Install.discover(all, tribes, games);
        List<Install.Found> others = Install.others(all, tribes, games, chosen);
        check(chosen.size() == 1 && chosen.get(0).folder.equals(toe), "the parent's pick finds the chosen edition");
        check(others.size() == 1 && others.get(0).folder.equals(gold)
            && Install.key(others.get(0).distribution, others.get(0).part).equals("part.gold.game"),
            "the shared folder beside it is offered once for its group: " + others.size());
        chosen = Install.discover(all, tribes, gold);
        others = Install.others(all, tribes, gold, chosen);
        check(chosen.isEmpty() && others.size() == 1 && others.get(0).folder.equals(gold),
            "another edition's folder picked on this edition's card is offered for that edition");
        chosen = Install.discover(all, addon, games);
        others = Install.others(all, addon, games, chosen);
        check(chosen.size() == 1 && chosen.get(0).folder.equals(gold) && others.size() == 1
            && others.get(0).distribution == tribes && others.get(0).folder.equals(toe),
            "the group's pick offers the separate edition, never its own group again");
        Spec.Distribution base = edition("base", "data/info.xml", Collections.singletonList("data/info.xml"), Collections.emptyList());
        Spec.Distribution sequel = edition("sequel", "data/info.xml", Arrays.asList("data/info.xml", "bin/win32/Game.exe"), Collections.emptyList());
        List<Spec.Distribution> pair = Arrays.asList(base, sequel);
        File both = new File(root, "Sequel");
        write(new File(both, "data/info.xml"), 8);
        write(new File(both, "bin/win32/Game.exe"), 8);
        check(Install.others(pair, sequel, both, Install.discover(pair, sequel, both)).isEmpty(),
            "a folder holding the chosen edition is never offered to an edition whose files are a subset");
        check(Install.others(pair, base, both, Install.discover(pair, base, both)).isEmpty(),
            "the folder found for the chosen edition is never offered to another");
        tribes.parts.get(0).fixed = true;
        check(Install.others(all, addon, games, Install.discover(all, addon, games)).isEmpty(), "a fixed part is never offered (it needs an import)");
        tribes.parts.get(0).fixed = false;
    }

    static void gogMetadata() throws Exception {
        File setup = new File("setup_test.exe");
        List<String> manifest = Arrays.asList("GOG2\t1207661143\t6\t21\t1", "FILE\t1\tbin/H5_Game.exe",
            "FILE\t2\tdata/data.pak", "FILE\t3\tDataLS/p6-data.pak", "FILE\t4\tbina1/H5_Game.exe",
            "FILE\t5\tdataa1/a1-data.pak", "FILE\t6\tdataa1/a1p1-data.pak");
        Gog.Info info = Gog.parse(setup, manifest);
        check(info.count == 6 && info.bytes == 21 && info.split && info.id.equals("1207661143"), "GOG metadata keeps exact 64-bit sizes and split status");
        Spec.Distribution vanilla = edition("vanilla", "bin/H5_Game.exe", Arrays.asList("bin/H5_Game.exe", "data/data.pak", "DataLS/p6-data.pak"),
            Collections.singletonList("data/"));
        Spec.Distribution hof = edition("hof", "bina1/H5_Game.exe", Arrays.asList("bina1/H5_Game.exe", "dataa1/a1-data.pak", "dataa1/a1p1-data.pak"),
            Collections.singletonList("dataa1/"));
        Spec.Distribution toe = edition("toe", "bin/H5_Game.exe", Arrays.asList("bin/H5_Game.exe", "data/data.pak", "data/a2p1-data.pak"),
            Collections.singletonList("data/"));
        check(Gog.contains(info, vanilla.parts.get(0)) && Gog.contains(info, hof.parts.get(0)) && !Gog.contains(info, toe.parts.get(0)), "a combined Gold installer serves Vanilla and HoF, never ToE");
        for (String bad : Arrays.asList("../escape", "/absolute", "C:/outside", "data/../../escape", "data\\hidden", "data/./hidden", "data//hidden", "bad\tpath", "bad\"path")) {
            try { Gog.parse(setup, Arrays.asList("GOG2\t1\t1\t1\t0", "FILE\t1\t" + bad)); check(false, "GOG path refused: " + bad); }
            catch (IOException expected) { check(true, "unsafe GOG metadata refused"); }
        }
        for (List<String> bad : Arrays.asList(
            Arrays.asList("FILE\t1\tx", "GOG2\t1\t1\t1\t0"),
            Arrays.asList("GOG2\t1\t1\t1\t0", "GOG2\t1\t1\t1\t0", "FILE\t1\tx"),
            Arrays.asList("GOG2\t1\t2\t2\t0", "FILE\t1\tx", "FILE\t1\tX"),
            Arrays.asList("GOG2\t1\t2\t2\t0", "FILE\t1\tx"),
            Arrays.asList("GOG2\t1\t1\t2\t0", "FILE\t1\tx"),
            Arrays.asList("GOG2\t1\t1\t1\t2", "FILE\t1\tx"),
            Arrays.asList("GOG2\t1\t1\t1\t0", "FILE\t-1\tx"),
            Arrays.asList("GOG2\t1\t1\t1\t0", "FILE\t99999999999999999999\tx"))) {
            try { Gog.parse(setup, bad); check(false, "invalid GOG count, duplicate or size refused"); }
            catch (IOException expected) { check(true, "malformed GOG metadata refused"); }
        }
        info.files.put("data/data.pak", 0L);
        check(!Gog.contains(info, vanilla.parts.get(0)), "zero-byte required data in an installer is never accepted as complete");
    }

    static void cleanup(File root) throws Exception {
        write(new File(root, "directx9c/DXSETUP.exe"), 1000);
        write(new File(root, "directx9c/cab/x.cab"), 500);
        write(new File(root, "Manual.pdf"), 300);
        write(new File(root, "UTGame/CookedPC/map.ut3"), 2000);
        write(new File(root, "UTGame/Manual.pdf"), 100);
        Spec.Category c = new Spec.Category();
        c.id = "installers";
        c.globs.add(new Glob("directx9c/"));
        c.globs.add(new Glob("*.pdf"));
        Cleanup.Plan plan = Cleanup.scan(root, Collections.singletonList(c));
        check(plan.files.size() == 3 && plan.bytes == 1800, "cleanup previews only the matching files: " + plan.files.size() + " " + plan.bytes);
        write(new File(root, "Manual.pdf"), 301);
        Cleanup.Job changed = new Cleanup.Job(null, plan);
        changed.run();
        check(changed.failure != null && changed.failure.code == Failure.CHANGED && new File(root, "directx9c/DXSETUP.exe").isFile(),
            "a file changed since the preview stops the deletion before anything goes");
        plan = Cleanup.scan(root, Collections.singletonList(c));
        Cleanup.Job job = new Cleanup.Job(null, plan);
        check(job.section == Texts.SPACE, "cleanup progress and results belong to the space group");
        job.run();
        check(job.failure == null && !new File(root, "directx9c").exists() && !new File(root, "Manual.pdf").exists()
            && new File(root, "UTGame/Manual.pdf").isFile() && new File(root, "UTGame/CookedPC/map.ut3").isFile(),
            "cleanup deletes the previewed files and their emptied folders only");
    }

    private static void write(File file, int size) throws IOException {
        file.getParentFile().mkdirs();
        try (FileOutputStream out = new FileOutputStream(file)) { out.write(new byte[size]); }
    }
}
