"""Run the durable edition handoff against real disk-backed State on the JVM."""
from pathlib import Path
import subprocess
from test_shared_folders import method


def check(root, folder):
    from run_tests import java_tool
    source = (root / "android/src/port/launcher/EditionSwitch.java").read_text(encoding="utf-8-sig")
    source = source.replace(method(source, "static String identity("),
                            '    static String identity(int pid) { return Processes.identities.getOrDefault(pid, ""); }')
    launch = (root / "android/src/port/launcher/Launch.java").read_text(encoding="utf-8")
    start = method(launch, "static void start(")
    assert start.index("switchWaiting(launcher)") < start.index("recordStart(")
    assert "gameAlive(" in start and 'State.CHOICES, "last.edition"' not in start
    ui = (root / "android/src/port/launcher/LauncherActivity.java").read_text(encoding="utf-8")
    handoff = method(ui, "private boolean handleEditionSwitch(")
    assert handoff.index("!editionResumed || !hasWindowFocus()") < handoff.index("EditionSwitch.consume(this)")
    assert "EditionSwitch.timedOut(pending)" in handoff and "SWITCH_KEEP_WAITING" in handoff and "EditionSwitch.cancel(this)" in handoff
    game = (root.parent / "app/GameActivity.java").read_text(encoding="utf-8")
    switch = method(game, "private void switchEdition(")
    assert switch.index("!resumed") < switch.index("Launch.switchEdition(")
    assert switch.index("editionMenuAllowed()") < switch.index("Launch.switchEdition(")
    assert switch.index("Launch.editionQuitAcknowledged(") < switch.index("nativeQuitForEdition()")
    assert "applyEditionSettings.getAsBoolean()" in method(game, "private void editionUnavailable(")
    native = (root.parent / "host/prey_port_settings.c").read_text(encoding="utf-8")
    assert '!edition_has_no_level(cpu)' in native and '!invoke(cpu, levels, 0x80' in native
    files = {
        "android/content/Context.java": 'package android.content;import java.io.File;public class Context {public static final String ACTIVITY_SERVICE="activity";File dir;public Context(File d){dir=d;}public File getFilesDir(){return dir;}}',
        "android/os/Process.java": 'package android.os;public class Process {public static int myPid(){return 1234;}}',
        "android/os/SystemClock.java": 'package android.os;public class SystemClock {public static long time=1000;public static long elapsedRealtime(){return time;}}',
        "port/launcher/State.java": (root / "android/src/port/launcher/State.java").read_text(encoding="utf-8"),
        "port/launcher/EditionSwitch.java": source,
        "port/launcher/EditionSwitchCheck.java": r'''
package port.launcher;
import java.io.*;import java.util.*;import android.content.Context;import android.os.SystemClock;
class Work {static void warn(String m,Throwable e){throw new AssertionError(m,e);}}
class Processes {static Map<Integer,String> identities=new HashMap<>();}
public class EditionSwitchCheck {
    public static void main(String[] args) throws Exception {
        Context c=new Context(new File(args[0]));
        String stat="1234 (name with ) parens) S";
        for(int field=4;field<=22;field++)stat+=" "+field;
        assert EditionSwitch.startTime(stat).equals("22");
        assert EditionSwitch.startTime("bad").equals("?");
        for(String target:new String[]{"base","whiplash"}) {
            Processes.identities.put(1234,target+"-session-start");
            assert EditionSwitch.prepare(c,target);
            Properties p=EditionSwitch.read(c);String session=p.getProperty("session");
            Context recreated=new Context(new File(args[0]));
            assert EditionSwitch.live(EditionSwitch.read(recreated));
            assert !EditionSwitch.prepare(c,target) : "ordinary/recreated launcher cannot bypass exclusion";
            assert !EditionSwitch.authorizeQuit(c) : "no quit before launcher acknowledgement";
            EditionSwitch.acknowledge(recreated);assert EditionSwitch.authorizeQuit(c);
            assert EditionSwitch.consume(c)==null : "clean mark cannot allow overlapping processes";
            EditionSwitch.quitResult(c,true);EditionSwitch.cleanExit(c,7);assert !EditionSwitch.clean(EditionSwitch.read(c));
            EditionSwitch.cleanExit(c,0);assert EditionSwitch.clean(EditionSwitch.read(c));
            assert EditionSwitch.read(c).getProperty("clean").equals(session);
            Processes.identities.put(1234,"?");assert EditionSwitch.live(EditionSwitch.read(c)) : "permission errors fail closed";
            SystemClock.time+=20001;assert EditionSwitch.timedOut(EditionSwitch.read(c));
            EditionSwitch.waitAgain(c);assert !EditionSwitch.timedOut(EditionSwitch.read(c));
            Processes.identities.put(1234,"reused-pid");assert !EditionSwitch.live(EditionSwitch.read(c));
            assert target.equals(EditionSwitch.consume(recreated));assert EditionSwitch.consume(c)==null;
        }
        Processes.identities.put(1234,"crash-session");assert EditionSwitch.prepare(c,"base");
        EditionSwitch.acknowledge(c);assert EditionSwitch.authorizeQuit(c);
        Processes.identities.remove(1234);assert EditionSwitch.consume(c)==null : "crash cannot trigger automatic Play";
        Processes.identities.put(1234,"cancel-session");assert EditionSwitch.prepare(c,"base");
        EditionSwitch.acknowledge(c);assert EditionSwitch.authorizeQuit(c);EditionSwitch.quitResult(c,false);
        assert !EditionSwitch.read(c).containsKey("quit");
        assert EditionSwitch.prepare(c,"base") : "native rejection can be retried";
        EditionSwitch.cancel(c);assert EditionSwitch.live(EditionSwitch.read(c));
        assert !EditionSwitch.automatic(EditionSwitch.read(c)) && !EditionSwitch.authorizeQuit(c);
        assert EditionSwitch.prepare(c,"whiplash") : "cancel before quit can be retried by original game";
        SystemClock.time+=EditionSwitch.TTL_MS;assert !EditionSwitch.automatic(EditionSwitch.read(c));
        Processes.identities.remove(1234);assert EditionSwitch.consume(c)==null;
        System.out.println("PASS durable edition switch: no-level/Apply/foreground/ack gates, persisted identity, bounded wait, retry/cancel/expiry, clean session, crash, final-start exclusion");
    }
}
'''}
    files["port/launcher/StartBoundaryCheck.java"] = r'''package port.launcher;
import java.io.*;import java.util.*;
import android.content.Context;
class ActivityNotFoundException extends RuntimeException {ActivityNotFoundException(String s){}}
class ActivityManager {boolean live;}
class Activity extends Context {
    ActivityManager manager=new ActivityManager();int starts;
    Activity(File path){super(path);}Object getSystemService(String key){return manager;}
    String getPackageName(){return "test";}void startActivity(Intent intent){starts++;}
}
class FrontendLaunch extends Activity {FrontendLaunch(File p){super(p);}}
class Frontend {static final String GAME_EXTRA="frontend";static boolean claimStart(Object c){return true;}static void clearStart(Object c){}}
class Intent {static final int FLAG_ACTIVITY_NEW_TASK=1;Intent addFlags(int f){return this;}Intent setClassName(String p,String a){return this;}Intent putExtra(String k,Object v){return this;}}
class Spec {static Spec get(Object c){return new Spec();}static class Part {String id="game";}static class Distribution {String id="prey",activity="Game";boolean intro,introDefault;Part[] parts={new Part()};}}
class Install {static String selectedEdition(Object c){return "base";}
 static File registrationIndex(Object a,Object b,Object c,String d){return new File("index");}
 static boolean editionAvailable(Object a,Object b,Object c,Object d,String e){return true;}
 static class Resolution {File root=new File("immutable-root"),index;String source="";}
 static Resolution snapshotResolution(Object a,Object b,Object c,Object d,String e){return new Resolution();}}
class ImportJournal {static void configure(File f){}static void recoverAll(){}}
class GameAccess {static final String EXTRA="session",EDITION="edition";static boolean reserved;
 static class Guard implements AutoCloseable {public void close(){}}static Guard lock(Object c)throws IOException{return new Guard();}
 static boolean busy(Object c){return reserved;}static String reserve(Object c,Properties p){assert p.getProperty("edition").equals("base");assert p.getProperty("part.game.root").endsWith("immutable-root");reserved=true;return "token";}
 static void abandon(Object c,String t){reserved=false;}}
class PortHooks {void prepare(Activity a,String id,Intent i){}}
public class StartBoundaryCheck {
    static int records;static final String EXTRA_DISTRIBUTION="distribution",EXTRA_RENDERER="renderer",EXTRA_SKIP_INTRO="intro";
    static boolean present(Activity a,Spec.Distribution d){return true;}
    static boolean switchWaiting(Activity a){return EditionSwitch.live(EditionSwitch.read(a));}
    static boolean alive(ActivityManager manager,String process){return manager.live;}
    static boolean gameAlive(Activity a,Spec.Distribution d){return a.manager.live;}
    static String process(Activity a,Spec.Distribution d){return "game";}static String build(Activity a){return "test";}
    static void recordStart(File f,String id,String build,String renderer){records++;}
    /* START */
    public static void main(String[] args) {
        Activity a=new Activity(new File(args[0]));Spec.Distribution d=new Spec.Distribution();PortHooks hooks=new PortHooks();
        Processes.identities.put(1234,"outgoing");assert EditionSwitch.prepare(a,"whiplash");
        for(int step=0;step<3;step++) {
            if(step==1)EditionSwitch.cancel(a);
            if(step==2){Processes.identities.remove(1234);a.manager.live=true;}
            try{start(a,d,"vulkan",hooks);throw new AssertionError("overlapping process allowed");}
            catch(IllegalStateException expected){}
            assert records==0 && a.starts==0 : "no crash evidence cleared before exclusion";
        }
        a.manager.live=false;start(a,d,"vulkan",hooks);assert records==1 && a.starts==1;
        try{start(a,d,"vulkan",hooks);throw new AssertionError("duplicate ordinary start");}catch(IllegalStateException expected){}
        assert records==1 && a.starts==1;
        System.out.println("PASS final start boundary: fresh launcher, removed task, cancelled handoff, independent live game, no diagnostic mutation");
    }
}
'''.replace("/* START */", start)
    work = folder / "edition-switch"
    sources=[]
    for name,text in files.items():
        path=work/name;path.parent.mkdir(parents=True,exist_ok=True);path.write_text(text,encoding="utf-8");sources.append(str(path))
    subprocess.run([java_tool("javac"),"--release","8","-Xlint:-options","-encoding","UTF-8","-d",str(work),*sources],check=True)
    subprocess.run([java_tool("java"),"-ea","-cp",str(work),"port.launcher.EditionSwitchCheck",str(work/"state")],check=True)
    subprocess.run([java_tool("java"),"-ea","-cp",str(work),"port.launcher.StartBoundaryCheck",str(work/"boundary-state")],check=True)
    return True
