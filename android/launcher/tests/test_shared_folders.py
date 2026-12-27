"""Run production grouped-folder migration and selection with real disk-backed State."""
import os
from pathlib import Path
import subprocess
import tempfile

def method(source, declaration):
    start = source.index("    " + declaration)
    body = source.index("{", start)
    depth = 1
    end = body + 1
    while depth:
        depth += (source[end] == "{") - (source[end] == "}")
        end += 1
    return source[start:end]

def check(root, folder):
    with tempfile.TemporaryDirectory(prefix="shared-folders-", dir=folder) as temporary:
        work = Path(temporary)
        source = (root / "android/src/port/launcher/Install.java").read_text(encoding="utf-8")
        methods = "\n".join(method(source, declaration) for declaration in (
            "static String key(", "static List<File> legacyFolders(", "static boolean ambiguous(",
            "static File folder(", "static void choose(", "static File child(", "static List<String> missing(", "static String mount(",
            "static Spec.Part editionPart(", "static boolean editionPresent(", "static String relative(", "static boolean present(", "static boolean isLink(",
            "static void createUserFolders(", "static void ensureUserFolders(",
            "static String selectedEdition(", "static String editionKey(", "static final class Resolution",
            "static String resolutionKey(", "static Resolution resolve(", "static void rememberResolution(", "private static Resolution resolveUncached(",
            "static String rawMount(", "static String editionSubfolder(", "static boolean editionAvailable(", "static File archiveIndex(",
            "static boolean mountedPresent(", "static File existingChild(", "static File standaloneTarget(",
            "static File standaloneParent(", "static File defaultImportTarget(", "static java.util.Set<String> editionSubfolders(", "private static boolean managedUserdata(", "static File target(", "static File editionRoot(", "static File textureCacheRoot(", "static File legacyArchiveIndex(", "static File registrationIndex(", "static void freezeLegacyMount(", "static void registerMount(",
            "private static boolean keepOther(", "static String mountPrefix(", "static boolean ready(", "static Resolution snapshotResolution("))
        activity = (root / "android/src/port/launcher/LauncherActivity.java").read_text(encoding="utf-8")
        initialize = method(activity, "private void initialize(")
        worker = initialize[initialize.index("background(() -> {"):initialize.index("}, interrupted -> {")]
        assert worker.index("Launch.migrate(this, hooks);") < worker.index("Install.ensureUserFolders(this, spec);")
        messages = "\n".join(method(activity, declaration) for declaration in (
            "private static final class FileStatus", "private void inspectFiles(",
            "private List<String> missing(", "private String missingSummary("))
        files = {
            "android/content/Context.java": """package android.content;import java.io.File;
public class Context {private final File files;public Context(File files){this.files=files;}public File getFilesDir(){return files;}}""",
            "android/os/Environment.java": """package android.os;import java.io.File;public class Environment {public static boolean isExternalStorageRemovable(File path){return false;}}""",
            "port/launcher/State.java": (root / "android/src/port/launcher/State.java").read_text(encoding="utf-8"),
            "port/launcher/SharedFoldersCheck.java": """package port.launcher;
import java.io.*;import java.util.*;import android.content.Context;
class Work {static int warnings;static void warn(String text,Throwable error){warnings++;}}
class Storage {static boolean access=true;static boolean own(Context c,File path){return false;}static boolean allFiles(Context c){return access;}}
class Spec {
    static Spec latest;Spec(){latest=this;} static Spec get(Context c){return latest;}
    static class Part {boolean mount;String marker,importSubfolder="",importEdition="";List<Glob> needed=new ArrayList<>();Map<String,List<String>> requiredByEdition=new LinkedHashMap<>();String id="game",folder,folderGroup="",fallbackFolder="";Object title="game";boolean fixed;List<String> required=new ArrayList<>();Map<String,String> sha256=new LinkedHashMap<>();Map<String,Object> userFolders=new LinkedHashMap<>();}
    static class Distribution {String id;List<Part> parts=new ArrayList<>();}
    List<Distribution> distributions=new ArrayList<>();boolean separateTextureCache=true;String downloadArchivePrefix="";File resolve(Context c,String path){return new File(path);}
}
class Glob {Glob(String path){}}
class StoredArchive {static final int SIDECAR=1;}
class GameAccess {static String boundRoot(Context c,String p){return null;}static String boundEdition(Context c){return null;}static Properties snapshot(Context c){return new Properties();}}
class Install {
    private static final java.util.Map<String, Resolution> resolutions = new java.util.concurrent.ConcurrentHashMap<>();
    static Set<String> gone=new HashSet<>();
    static boolean archiveAvailable(Context c,String source,File index){return archiveOk&&!gone.contains(source);}
    static String wrongVersion(Object c,Spec s,Spec.Distribution d,Spec.Part p,String edition){return null;}
    static boolean archiveOk;static boolean archiveAvailable(Context c,Spec.Distribution d,Spec.Part p,String source){return archiveOk;}
    static List<File> downloadArchives(File folder,String prefix){return Collections.emptyList();}
    private static final String NO_MEDIA=".nomedia";
""" + methods + """
}
class Texts {
    static final int GROUP_PICK=1;
    static String t(Context c,int id){return "LEGACY_ROOT_CHOICE_REQUIRED";}
    static String of(Context c,Object value){return String.valueOf(value);}
}
class TestLauncher extends Context {
    Spec spec;TestLauncher(File files,Spec spec){super(files);this.spec=spec;}
    final FileStatus installed=new FileStatus();
    final Hooks hooks=new Hooks();
    static final class Hooks {
        String installationProblem(Context context,String edition,String part,File folder){return null;}
    }
    List<String> extraMissing(Spec.Distribution d,Spec.Part p){return new ArrayList<>();}
    File downloadsFolder(){return new File(".");}
    String summary(Spec.Distribution d){inspectFiles(installed);return missingSummary(d);}
""" + messages + """
}
public class SharedFoldersCheck {
    static Spec.Distribution add(Spec spec,String id,String group,String folder){
        Spec.Distribution d=new Spec.Distribution();d.id=id;Spec.Part p=new Spec.Part();p.folderGroup=group;p.folder=folder;d.parts.add(p);spec.distributions.add(d);return d;
    }
    static void put(File root,String path)throws Exception {
        File file=new File(root,path);file.getParentFile().mkdirs();java.nio.file.Files.write(file.toPath(),new byte[]{1});
    }
    static void index(File file,String... paths)throws Exception {
        try(DataOutputStream out=new DataOutputStream(new FileOutputStream(file))){
            out.writeInt(0x5a4d4931);out.writeInt(Integer.reverseBytes(paths.length));
            out.writeLong(Long.reverseBytes(100000));out.write(new byte[32]);
            for(String path:paths){byte[] name=path.getBytes("UTF-8");out.writeLong(0);out.writeLong(Long.reverseBytes(1));
                out.writeInt(0);out.writeInt(0);out.writeLong(0);out.writeByte(name.length);out.writeByte(0);out.write(name);}
        }
    }
    static void importTarget(Context c,File work)throws Exception {
        Spec spec=new Spec();File root=new File(work,"Prey_2017");
        Spec.Part p=new Spec.Part();p.folder=root.getAbsolutePath();p.fallbackFolder=new File(work,"private").getAbsolutePath();
        p.required.add("base.dat");p.requiredByEdition.put("base",Arrays.asList("base.dat"));
        p.requiredByEdition.put("whiplash",Arrays.asList("Whiplash/game.dll"));
        put(root,"Whiplash/game.dll");put(root,"userdata/.storage-v1");put(root,".nomedia");
        assert Install.defaultImportTarget(c,spec,p).equals(root) : "the launcher's .nomedia, managed userdata and Mooncrash keep the shared folder as the base import target";
        put(root,"notes.txt");
        assert Install.defaultImportTarget(c,spec,p).equals(new File(work,"Prey_2017-2")) : "a foreign file still moves the import beside it";
    }
    static void combinedSelection(Context c,File work)throws Exception {
        Spec spec=new Spec();File root=new File(work,"steam/common/Prey");
        Spec.Distribution d=add(spec,"prey","",root.getAbsolutePath());Spec.Part p=d.parts.get(0);
        p.required.add("base.dat");p.requiredByEdition.put("base",Arrays.asList("base.dat"));
        p.requiredByEdition.put("whiplash",Arrays.asList("Whiplash/game.dll"));
        put(root,"base.dat");put(root,"Whiplash/game.dll");
        State.put(c,State.CHOICES,Install.editionKey(d,p,"whiplash"),new File(work,"old-mc").getAbsolutePath());
        Install.choose(c,d,p,root);
        for(String edition:Arrays.asList("base","whiplash")) {
            State.put(c,State.CHOICES,"option.edition",edition);
            assert Install.editionAvailable(c,spec,d,p,edition);
            assert Install.folder(c,spec,d,p).equals(root) : "one selected Steam folder registers both editions";
        }
        assert root.list().length==2 : "registration does not copy or mutate game content";
        File dlcOnly=new File(work,"dlc-only");put(dlcOnly,"Whiplash/game.dll");
        State.put(c,State.CHOICES,"option.edition","whiplash");
        State.put(c,State.CHOICES,Install.key(d,p)+".mount","content://base-kept");
        Install.choose(c,d,p,dlcOnly);
        assert State.get(c,State.CHOICES,Install.key(d,p),"").equals(root.getAbsolutePath());
        assert State.get(c,State.CHOICES,Install.key(d,p)+".mount","").equals("content://base-kept") : "DLC-only selection cannot unmount base";
        State.put(c,State.CHOICES,Install.key(d,p)+".mount",null);
        State.put(c,State.CHOICES,"option.edition","base");
        Install.choose(c,d,p,root);
        assert State.get(c,State.CHOICES,Install.editionKey(d,p,"whiplash"),"").equals(dlcOnly.getAbsolutePath()) : "base selection keeps valid explicit DLC";
        State.put(c,State.CHOICES,"option.edition","whiplash");Install.choose(c,d,p,root);
        assert State.get(c,State.CHOICES,Install.editionKey(d,p,"whiplash"),"").equals(root.getAbsolutePath()) : "selected DLC can be deliberately replaced";
        State.put(c,State.CHOICES,Install.editionKey(d,p,"whiplash"),null);
        State.put(c,State.CHOICES,"option.edition","base");
        File other=new File(work,"other-combined");put(other,"base.dat");put(other,"Whiplash/game.dll");
        Install.choose(c,d,p,other);
        assert Install.folder(c,spec,d,p).equals(other):"explicit base moved";
        assert Install.editionAvailable(c,spec,d,p,"whiplash");
        State.put(c,State.CHOICES,"option.edition","whiplash");
        assert Install.folder(c,spec,d,p).equals(root):"implicit DLC kept its shared root";
        System.out.println("PASS shared Steam selection registers both editions without copying");
    }
    static void editionFlows(Context c,File work)throws Exception {
        Spec spec=new Spec();
        File custom=new File(work,"custom-base"),standard=new File(work,"standard");
        Spec.Distribution d=add(spec,"game","",standard.getAbsolutePath());Spec.Part p=d.parts.get(0);
        p.required.add("base.dat");p.requiredByEdition.put("base",new ArrayList<>(p.required));
        p.requiredByEdition.put("extra",Arrays.asList("Addon/game.dll","Addon/level.pak"));
        put(custom,"base.dat");put(standard,"Addon/game.dll");put(standard,"Addon/level.pak");
        Install.choose(c,d,p,custom);
        assert Install.editionAvailable(c,spec,d,p,"extra");
        State.put(c,State.CHOICES,"option.edition","extra");
        assert Install.folder(c,spec,d,p).equals(standard) : "4: availability and Play resolve the same standard installation";
        java.lang.reflect.Field cacheField=Install.class.getDeclaredField("resolutions");cacheField.setAccessible(true);
        ((Map<?,?>)cacheField.get(null)).clear();
        assert Install.folder(c,spec,d,p).equals(standard) : "4: a fresh game process reads the worker's same concrete root";
        assert Install.editionRoot(c,p,Install.folder(c,spec,d,p)).equals(new File(standard,"Addon"));
        State.put(c,State.CHOICES,"option.edition","base");
        assert Install.folder(c,spec,d,p).equals(custom) : "4: custom base choice survives edition selection";
        File sidecar=new File(work,"mount-sidecar");sidecar.mkdirs();
        State.put(c,State.CHOICES,Install.key(d,p),sidecar.getAbsolutePath());
        State.put(c,State.CHOICES,Install.key(d,p)+".mount","content://base-zip");
        // Make the standard alternate unavailable so import must use durable storage outside the sidecar.
        new File(standard,"Addon/game.dll").delete();
        index(Install.archiveIndex(c,d,p),"base.dat");Install.archiveOk=true;
        assert !Install.editionAvailable(c,spec,d,p,"extra");
        Spec.Part standalone=Install.editionPart(p,"extra",true);
        File parent=Install.standaloneParent(c,spec,d,p,standalone);
        assert !parent.toPath().startsWith(sidecar.toPath()) : "5: extracted edition is outside disposable mount sidecar";
        assert parent.getAbsoluteFile().equals(standard.getAbsoluteFile()) : "5: extracted edition lands in the part's shared folder, not app-private storage";
        File destination=Install.standaloneTarget(parent,standalone);
        put(destination,"game.dll");put(destination,"level.pak");Install.choose(c,d,standalone,destination);
        assert Install.editionAvailable(c,spec,d,p,"extra");
        State.put(c,State.CHOICES,"option.edition","extra");
        assert Install.folder(c,spec,d,p).equals(destination.getParentFile())&&Install.mount(c,d,p).isEmpty();
        State.put(c,State.CHOICES,"option.edition","base");
        assert Install.folder(c,spec,d,p).equals(sidecar)&&Install.mount(c,d,p).equals("content://base-zip");
        assert State.get(c,State.CHOICES,Install.key(d,p)+".mount","").equals("content://base-zip") : "5: standalone import retains mounted base";
        // Remount changes only the base's source and sidecar, leaving extracted alternate data available.
        File remount=new File(work,"remounted-sidecar");remount.mkdirs();
        State.put(c,State.CHOICES,Install.key(d,p),remount.getAbsolutePath());
        State.put(c,State.CHOICES,Install.key(d,p)+".mount","content://remounted-zip");
        assert Install.editionAvailable(c,spec,d,p,"extra")&&new File(destination,"game.dll").isFile();
        // Combined mounted archive: directory creation must never change texture-cache placement.
        State.update(c,State.CHOICES,v->v.remove(Install.editionKey(d,p,"extra")));
        index(Install.archiveIndex(c,d,p),"base.dat","Addon/game.dll","Addon/level.pak");
        assert Install.editionAvailable(c,spec,d,p,"extra");
        State.put(c,State.CHOICES,"option.edition","extra");
        File game=Install.editionRoot(c,p,Install.folder(c,spec,d,p));
        assert !game.exists();File cache=Install.textureCacheRoot(c,spec,d,game);
        game.mkdirs();assert Install.editionAvailable(c,spec,d,p,"extra");
        assert cache.equals(Install.textureCacheRoot(c,spec,d,Install.editionRoot(c,p,Install.folder(c,spec,d,p)))) : "11: mount cache survives child creation";
        assert !cache.toPath().startsWith(remount.toPath());
        State.put(c,State.CHOICES,"option.edition","base");
        System.out.println("PASS edition flows: concrete fallback, preserved custom base, independent extracted source, remount and stable mounted cache");
    }
    static void mounts(Context c,File work)throws Exception {
        Spec spec=new Spec();Spec.Distribution d=add(spec,"mounts","",new File(work,"default").getAbsolutePath());Spec.Part p=d.parts.get(0);
        p.required.add("base.dat");p.requiredByEdition.put("base",Arrays.asList("base.dat"));p.requiredByEdition.put("extra",Arrays.asList("Addon/dlc.dat"));
        File old=new File(work,"legacy-sidecar");old.mkdirs();File legacy=Install.legacyArchiveIndex(c,d,p);index(legacy,"base.dat","Addon/dlc.dat");
        State.put(c,State.CHOICES,Install.key(d,p),old.getAbsolutePath());State.put(c,State.CHOICES,Install.key(d,p)+".mount","legacy.zip");Install.archiveOk=true;
        assert Install.editionAvailable(c,spec,d,p,"base")&&Install.editionAvailable(c,spec,d,p,"extra"):"old single-index install still launches";
        File custom=new File(work,"folder-choice");put(custom,"base.dat");Install.choose(c,d,p,custom);
        assert Install.registrationIndex(c,d,p,"extra").equals(legacy):"legacy DLC index frozen before replacing base";
        File base=new File(work,"new-base"),bi=new File(work,"base.zmi");base.mkdirs();index(bi,"base.dat");
        Install.registerMount(c,d,p,base,bi,"base.zip");
        assert Install.folder(c,spec,d,p).equals(base)&&Install.mount(c,d,p).equals("base.zip"):"mount replaces selected folder override";
        State.put(c,State.CHOICES,"option.edition","extra");
        assert Install.folder(c,spec,d,p).equals(old)&&Install.mount(c,d,p).equals("legacy.zip");
        File dlc=new File(work,"new-dlc"),di=new File(work,"dlc.zmi");dlc.mkdirs();index(di,"Addon/dlc.dat");
        Install.registerMount(c,d,p,dlc,di,"dlc.zip");
        assert Install.folder(c,spec,d,p).equals(dlc)&&Install.registrationIndex(c,d,p,"extra").equals(di);
        State.put(c,State.CHOICES,"option.edition","base");
        assert Install.folder(c,spec,d,p).equals(base)&&Install.registrationIndex(c,d,p,"base").equals(bi);
        Spec.Part subset=Install.editionPart(p,"extra",false);subset.importEdition="extra";
        File combined=new File(work,"combined");put(combined,"Addon/dlc.dat");
        Install.choose(c,d,subset,combined);
        assert Install.registrationIndex(c,d,p,"extra").equals(di):"mixed folder kept mounted DLC";
        Install.registerMount(c,d,subset,old,legacy,"combined.zip");
        assert Install.registrationIndex(c,d,p,"extra").equals(di):"mixed archive kept mounted DLC";
        State.put(c,State.CHOICES,"option.edition","extra");
        Install.choose(c,d,subset,combined);
        assert Install.folder(c,spec,d,p).equals(combined)&&Install.mount(c,d,p).isEmpty():"explicit pick replaces DLC";
        State.put(c,State.CHOICES,"option.edition","base");
        Install.registerMount(c,d,subset,old,legacy,"combined.zip");
        State.put(c,State.CHOICES,"option.edition","extra");
        assert Install.folder(c,spec,d,p).equals(combined)&&Install.mount(c,d,p).isEmpty():"mixed archive kept folder";
        State.put(c,State.CHOICES,"option.edition","base");
        assert legacy.isFile():"migration never overwrites old index";
        Install.archiveOk=false;try{Install.registerMount(c,d,p,old,legacy,"changed.zip");throw new AssertionError("stale archive accepted");}catch(IOException expected){}
        assert Install.mount(c,d,p).equals("base.zip");Install.archiveOk=true;
        System.out.println("PASS legacy single-index migration, independent per-edition source/sidecar/index, selected folder override replaced, stale archive rejected without registration change");
    }
    /** A stored Mooncrash-only archive (indexed below Whiplash/) is registered for its edition only:
     *  a stale base mount stays the base's, and a later base archive does not take Mooncrash over. */
    static void standaloneMount(Context c,File work)throws Exception {
        Spec spec=new Spec();File storage=new File(work,"Prey_2017");
        Spec.Distribution d=add(spec,"prey","",storage.getAbsolutePath());Spec.Part p=d.parts.get(0);p.mount=true;
        p.fallbackFolder=new File(work,"private-game").getAbsolutePath();
        p.required.add("base.dat");p.requiredByEdition.put("base",Arrays.asList("base.dat"));
        p.requiredByEdition.put("whiplash",Arrays.asList("Whiplash/game.dll","Whiplash/level.pak"));
        // The 12-14 state: a stale base "play from the archive" whose sidecar is gone.
        File staleSidecar=new File(work,"mount-prey-game");
        index(Install.legacyArchiveIndex(c,d,p),"base.dat");
        State.put(c,State.CHOICES,Install.key(d,p),staleSidecar.getAbsolutePath());
        State.put(c,State.CHOICES,Install.key(d,p)+".mount","content://stale-base.zip");
        Install.gone.add("content://stale-base.zip");Install.archiveOk=true;
        State.put(c,State.CHOICES,"option.edition","base");
        Spec.Part standalone=Install.editionPart(p,"whiplash",true);
        assert standalone.mount&&Install.mountPrefix(standalone).equals("Whiplash/")&&Install.mountPrefix(p).isEmpty():"MC-only archive is mountable below Whiplash/";
        File broken=new File(work,"mc-broken"),bi=new File(work,"mc-broken.zmi");broken.mkdirs();index(bi,"Whiplash/game.dll");
        try{Install.registerMount(c,d,standalone,broken,bi,"content://mc-broken.zip");throw new AssertionError("incomplete MC archive registered");}
        catch(IOException expected){}
        assert State.get(c,State.CHOICES,Install.editionKey(d,p,"whiplash")+".mount","").isEmpty();
        File mc=new File(work,"mount-prey-game-mc"),mi=new File(work,"mount-mc.zmi");mc.mkdirs();index(mi,"Whiplash/game.dll","Whiplash/level.pak");
        Install.registerMount(c,d,standalone,mc,mi,"content://mc.zip");   // while base is selected
        assert State.get(c,State.CHOICES,Install.key(d,p),"").equals(staleSidecar.getAbsolutePath())
            &&State.get(c,State.CHOICES,Install.key(d,p)+".mount","").equals("content://stale-base.zip"):"MC mount never touches the base keys";
        assert !State.get(c,State.CHOICES,Install.editionKey(d,p,"base")+".mount","").equals("content://mc.zip")
            &&!State.get(c,State.CHOICES,Install.editionKey(d,p,"base"),"").equals(mc.getAbsolutePath()):"MC mount is not recorded for base";
        assert State.get(c,State.CHOICES,Install.editionKey(d,p,"whiplash"),"").equals(mc.getAbsolutePath())
            &&State.get(c,State.CHOICES,Install.editionKey(d,p,"whiplash")+".mount","").equals("content://mc.zip")
            &&State.get(c,State.CHOICES,Install.editionKey(d,p,"whiplash")+".index","").equals(mi.getAbsolutePath()):"MC mount recorded per edition";
        assert !Install.editionAvailable(c,spec,d,p,"base")&&Install.editionAvailable(c,spec,d,p,"whiplash"):"stale base degrades only base";
        assert !Install.ready(c,spec,d):"base selected: not ready";
        State.put(c,State.CHOICES,"option.edition","whiplash");
        assert Install.ready(c,spec,d):"Mooncrash from the archive is ready";
        assert Install.folder(c,spec,d,p).equals(mc)&&Install.mount(c,d,p).equals("content://mc.zip")&&Install.archiveIndex(c,d,p).equals(mi);
        // What Launch.start snapshots and Launch.environment exports: PORT_PART_GAME, PORT_MOUNT_GAME (+ FD).
        Install.Resolution launch=Install.snapshotResolution(c,spec,d,p,"whiplash");
        assert launch.root.equals(mc)&&launch.source.equals("content://mc.zip")&&launch.index.equals(mi):"launch snapshot of the MC mount";
        File game=Install.editionRoot(c,p,Install.folder(c,spec,d,p));
        assert game.equals(new File(mc,"Whiplash")):"texture root is the edition folder in the sidecar: "+game;
        File cache=Install.textureCacheRoot(c,spec,d,game);
        assert !cache.toPath().startsWith(mc.toPath()):"texture cache of a mount lives outside the disposable sidecar";
        // A combined base + Mooncrash archive mounted later with base selected keeps the MC-only mount.
        State.put(c,State.CHOICES,"option.edition","base");
        File base=new File(work,"mount-prey-game-base"),ci=new File(work,"mount-base.zmi");base.mkdirs();index(ci,"base.dat","Whiplash/game.dll","Whiplash/level.pak");
        Install.registerMount(c,d,p,base,ci,"content://base.zip");
        assert Install.editionAvailable(c,spec,d,p,"base")&&Install.folder(c,spec,d,p).equals(base)&&Install.mount(c,d,p).equals("content://base.zip");
        assert State.get(c,State.CHOICES,Install.editionKey(d,p,"whiplash")+".mount","").equals("content://mc.zip"):"base mount coexists with MC mount";
        State.put(c,State.CHOICES,"option.edition","whiplash");
        assert Install.folder(c,spec,d,p).equals(mc)&&Install.mount(c,d,p).equals("content://mc.zip");
        // The MC archive goes away: only Mooncrash says so, base still plays from its archive.
        Install.gone.add("content://mc.zip");
        assert !Install.editionAvailable(c,spec,d,p,"whiplash")&&!Install.ready(c,spec,d)&&Install.mount(c,d,p).equals("content://mc.zip");
        State.put(c,State.CHOICES,"option.edition","base");
        assert Install.editionAvailable(c,spec,d,p,"base")&&Install.ready(c,spec,d);
        // An MC unpack later replaces only the MC mount.
        Install.gone.remove("content://mc.zip");
        File unpacked=new File(storage,"Whiplash");put(unpacked,"game.dll");put(unpacked,"level.pak");Install.choose(c,d,standalone,unpacked);
        assert State.get(c,State.CHOICES,Install.editionKey(d,p,"whiplash")+".mount","").isEmpty()&&Install.editionAvailable(c,spec,d,p,"whiplash");
        assert Install.mount(c,d,p).equals("content://base.zip");
        Install.gone.clear();
        System.out.println("PASS MC-only stored archive: per-edition mount, stale base isolated, ready, launch snapshot, coexists with base mount");
    }
    public static void main(String[] args)throws Exception{
        Context c=new Context(new File(args[0]));Spec spec=new Spec();
        Spec.Distribution vanilla=add(spec,"vanilla","gold","/default/gold"),hof=add(spec,"hof","gold","/default/gold"),toe=add(spec,"toe","","/default/toe");
        Spec.Part v=vanilla.parts.get(0),h=hof.parts.get(0),t=toe.parts.get(0);
        State.put(c,State.CHOICES,"part.vanilla.game","/old/base");State.put(c,State.CHOICES,"part.hof.game","/old/addon");
        State.put(c,State.CHOICES,"part.toe.game","/chosen/toe");State.put(c,State.CHOICES,"option.other","kept");
        assert Install.ambiguous(c,spec,vanilla,v)&&Install.ambiguous(c,spec,hof,h);
        assert Install.folder(c,spec,vanilla,v).equals(Install.folder(c,spec,hof,h));
        v.required.addAll(Arrays.asList("bin/game.exe","data/base.pak","data/patch.pak","DataLS/patch.pak"));
        String warning=new TestLauncher(new File(args[0]),spec).summary(vanilla);
        warning=warning.replace((char)92,'/');
        assert warning.startsWith("LEGACY_ROOT_CHOICE_REQUIRED")&&warning.contains("/old/base")&&warning.contains("/old/addon"):
            "the explicit legacy-root choice and old paths must survive the three-path summary limit: "+warning;
        assert State.get(c,State.CHOICES,"part.vanilla.game","").equals("/old/base");
        assert State.get(c,State.CHOICES,"part.hof.game","").equals("/old/addon");
        State.put(c,State.CHOICES,"part.vanilla.game","/old/gold");State.put(c,State.CHOICES,"part.hof.game","/old/./gold");
        assert !Install.ambiguous(c,spec,vanilla,v)&&Install.legacyFolders(c,spec,h).size()==1;
        assert Install.folder(c,spec,vanilla,v).equals(Install.folder(c,spec,hof,h));
        Install.choose(c,vanilla,v,new File("/chosen/gold"));
        Context reopened=new Context(new File(args[0]));
        assert Install.folder(reopened,spec,vanilla,v).equals(new File("/chosen/gold").getAbsoluteFile());
        assert Install.folder(reopened,spec,hof,h).equals(new File("/chosen/gold").getAbsoluteFile());
        assert !Install.ambiguous(reopened,spec,hof,h);
        assert Install.folder(reopened,spec,toe,t).equals(new File("/chosen/toe"));
        Install.choose(reopened,hof,h,new File("/chosen/other-gold"));
        assert Install.folder(c,spec,vanilla,v).equals(new File("/chosen/other-gold").getAbsoluteFile());
        assert Install.folder(c,spec,toe,t).equals(new File("/chosen/toe"));
        assert State.get(c,State.CHOICES,"option.other","").equals("kept");
        assert State.get(c,State.CHOICES,"part.vanilla.game","").equals("/old/gold");
        assert State.get(c,State.CHOICES,"part.hof.game","").equals("/old/./gold");
        File game=new File(args[0],"Gold"),tribes=new File(args[0],"Tribes");assert game.mkdirs()&&tribes.mkdirs();
        java.nio.file.Files.write(new File(game,"game.dat").toPath(),new byte[]{1});
        java.nio.file.Files.write(new File(tribes,"game.dat").toPath(),new byte[]{2});
        for(Spec.Part p:Arrays.asList(v,h,t)){p.required.clear();p.required.add("game.dat");p.userFolders.put("UserMODs","Mods");p.userFolders.put("Maps",null);}
        v.userFolders.put("UserCampaigns",null);t.userFolders.put("DuelPresets",null);
        File mods=new File(game,"usermods");assert mods.mkdir();
        java.nio.file.Files.write(new File(mods,"keep.h5u").toPath(),new byte[]{3,4,5});
        Install.choose(c,vanilla,v,game);Install.choose(c,toe,t,tribes);Install.ensureUserFolders(c,spec);
        assert new File(game,"Maps").isDirectory()&&new File(game,"UserCampaigns").isDirectory();
        assert new File(tribes,"UserMODs").isDirectory()&&new File(tribes,"DuelPresets").isDirectory();
        assert Arrays.equals(java.nio.file.Files.readAllBytes(new File(mods,"keep.h5u").toPath()),new byte[]{3,4,5});
        int modFolders=0;for(File f:game.listFiles())if(f.getName().equalsIgnoreCase("UserMODs"))modFolders++;assert modFolders==1;
        Install.ensureUserFolders(c,spec);assert Work.warnings==0 : "idempotent startup must preserve existing content";
        v.userFolders.put("PermissionPending",null);Storage.access=false;Install.ensureUserFolders(c,spec);
        assert !new File(game,"PermissionPending").exists();Storage.access=true;
        State.put(c,State.CHOICES,Install.key(vanilla,v)+".mount","content://archive");Install.ensureUserFolders(c,spec);
        assert !new File(game,"PermissionPending").exists();State.put(c,State.CHOICES,Install.key(vanilla,v)+".mount","");
        Install.ensureUserFolders(c,spec);assert new File(game,"PermissionPending").isDirectory();
        File uninstalled=new File(args[0],"NotInstalled");Install.choose(c,toe,t,uninstalled);Install.ensureUserFolders(c,spec);
        assert !uninstalled.exists() : "do not populate a default or incomplete game folder";
        v.userFolders.put("Ambiguous",null);v.folder=h.folder=game.getAbsolutePath();
        Context ambiguous=new Context(new File(args[0],"ambiguous-state"));
        State.put(ambiguous,State.CHOICES,"part.vanilla.game","/first/root");State.put(ambiguous,State.CHOICES,"part.hof.game","/second/root");
        Install.ensureUserFolders(ambiguous,spec);assert !new File(game,"Ambiguous").exists();
        int warned=Work.warnings;
        Install.createUserFolders(game,Arrays.asList("../escape","sub/../escape","/absolute","C:/escape","",".","UserMODs\\\\wrong"));
        assert Work.warnings==warned+7&&!new File(game.getParentFile(),"escape").exists();
        File occupied=new File(game,"Occupied");java.nio.file.Files.write(occupied.toPath(),new byte[]{6,7});
        Install.createUserFolders(game,Arrays.asList("Occupied","AfterOccupied"));
        assert Work.warnings==warned+8&&new File(game,"AfterOccupied").isDirectory();
        assert Arrays.equals(java.nio.file.Files.readAllBytes(occupied.toPath()),new byte[]{6,7});
        File outside=new File(args[0],"Outside"),link=new File(game,"Linked");assert outside.mkdir();
        boolean linked=false;
        try{java.nio.file.Files.createSymbolicLink(link.toPath(),outside.toPath());linked=true;}
        catch(IOException|UnsupportedOperationException failure){
            if(System.getProperty("os.name").startsWith("Windows"))
                linked=new ProcessBuilder("cmd","/c","mklink","/J",link.getAbsolutePath(),outside.getAbsolutePath()).redirectErrorStream(true).start().waitFor()==0;
        }
        assert linked : "the containment test needs an actual symbolic link or Windows junction";
        Install.createUserFolders(game,Arrays.asList("Linked/new"));
        assert Work.warnings==warned+9&&!new File(outside,"new").exists();
        assert link.delete()&&outside.isDirectory();
        combinedSelection(new Context(new File(args[0],"combined-state")),new File(args[0],"combined"));
        importTarget(new Context(new File(args[0],"import-state")),new File(args[0],"import"));
        mounts(new Context(new File(args[0],"mount-state")),new File(args[0],"mounts"));
        editionFlows(new Context(new File(args[0],"editions-state")),new File(args[0],"editions"));
        standaloneMount(new Context(new File(args[0],"standalone-mount-state")),new File(args[0],"standalone-mount"));
        System.out.println("PASS shared folders: two logical roots, legacy ambiguity, same-path migration, choice from either edition, real persisted reload, no file moves or old setting loss");
        System.out.println("PASS user folders: both roots, case preservation, idempotence, access/mount/ambiguity guards, missing game, occupied file and real link containment");
    }
}
""",
        }
        for name, data in files.items():
            path = work / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(data, encoding="utf-8")
        java = Path(os.environ["JAVA_HOME"]) / "bin"
        subprocess.run([str(java / "javac.exe"), "--release", "8", "-d", str(work), *[str(work / path) for path in files]], check=True)
        subprocess.run([str(java / "java.exe"), "-ea", "-cp", str(work), "port.launcher.SharedFoldersCheck", str(work / "state")], check=True)
    return True

if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="launcher-shared-folders-") as temporary:
        check(Path(__file__).resolve().parents[1], Path(temporary))
