"""Frontend intent validation and actual shared readiness routing on the JVM."""
from pathlib import Path
import subprocess
import xml.etree.ElementTree as ET
from test_shared_folders import method


def check(root, folder):
    from run_tests import java_tool, android_jar
    ui=(root/'android/src/port/launcher/LauncherActivity.java').read_text(encoding='utf-8')
    front=(root/'android/src/port/launcher/Frontend.java').read_text(encoding='utf-8-sig')
    entry=(root/'android/src/port/launcher/FrontendLaunch.java').read_text(encoding='utf-8-sig')
    launch=(root/'android/src/port/launcher/Launch.java').read_text(encoding='utf-8')
    assert 'handleFrontendRequest()' in method(ui,'private boolean awaitEditionExit(')
    assert 'playRequestedPending = true' in method(ui,'private boolean handleFrontendRequest(')
    assert 'GameAccess.reserve(launcher,snapshot)' in method(launch,'static void start(')
    assert 'Frontend.GAME_EXTRA,true' in method(launch,'static void start(')
    assert 'getData() != null' in entry and 'getClipData() != null' in entry and 'getSelector() != null' in entry
    assert 'setIntent(new Intent(this, FrontendLaunch.class)' in entry
    assert 'frontend.pending' in entry and 'Frontend.clearStart(activity)' in method(launch,'public void firstFrame(')
    assert 'manager.disableShortcuts(disabled' in front and 'manager.removeDynamicShortcuts(disabled)' in front
    manifest=ET.parse(root.parent/'app/AndroidManifest.xml').getroot();ns='{http://schemas.android.com/apk/res/android}'
    alias=next(x for x in manifest.findall('application/activity-alias') if x.get(ns+'name').endswith('.Launch'))
    assert not alias.findall('intent-filter') and alias.get(ns+'exported')=='true'
    activity=next(x for x in manifest.findall('application/activity') if x.get(ns+'name').endswith('.FrontendLaunch'))
    assert activity.get(ns+'excludeFromRecents')=='true' and activity.get(ns+'process')==':launcher'
    assert activity.get(ns+'taskAffinity').endswith('.frontend') and 'Translucent' in activity.get(ns+'theme')
    game=next(x for x in manifest.findall('application/activity') if x.get(ns+'name').endswith('.GameActivity'))
    # adb shell holds DUMP (QA tools); ordinary apps do not, and this app may always start itself.
    assert game.get(ns+'exported')=='true' and game.get(ns+'permission')=='android.permission.DUMP'
    game_source=(root.parent/'app/GameActivity.java').read_text(encoding='utf-8')
    assert 'moveTaskToBack(true)' in method(game_source,'public int onGameExit(')
    files={
      'android/content/Context.java': '''package android.content;import java.io.File;public class Context {
        File dir;public Context(File d){dir=d;}public File getFilesDir(){return dir;}
        public String getPackageName(){return "com.prey.staticrecomp";}public <T>T getSystemService(Class<T> type){return null;}}''',
      'android/os/SystemClock.java': 'package android.os;public class SystemClock {public static long time=1000;public static long elapsedRealtime(){return time;}}',
      'port/launcher/Frontend.java':front,
      'port/launcher/State.java':(root/'android/src/port/launcher/State.java').read_text(encoding='utf-8'),
      'port/launcher/FrontendCheck.java':r'''
package port.launcher;
import java.io.*;import java.util.*;import android.content.Context;import android.os.SystemClock;
class Work {static void warn(String s,Throwable e){throw new AssertionError(s,e);}}
class Texts {static final int EDITION_FILES_MISSING=262,PLAY=0,SWITCH_SLOW=271;static String t(Object c,int id){return "text";}
 static String language(Context c){return "en";}static String shortcutLabel(Context c,String e){return e;}}
class Spec {static class Distribution {}}
class Ui {Ui(Object c){}}
class Storage {static boolean allFiles(LauncherActivity c){return c.access;}}
class Install {static String selectedEdition(Context c){return State.get(c,State.CHOICES,"option.edition","base");}}
class Launch {static boolean gameAlive(LauncherActivity c,Object d){return c.running;}
 static boolean running(LauncherActivity c,Object d){return c.running&&c.task;}
 static void resume(LauncherActivity c,Object d){c.resumes++;}static boolean switchWaiting(LauncherActivity c){return false;}}
class Handler {int polls;void postDelayed(Runnable r,int ms){assert ms==500;polls++;}}
class LauncherActivity extends Context {
    LauncherActivity(File dir){super(dir);}boolean initializing,scanningFiles,finishAfterLaunch,editionResumed=true,running,focus=true,access=true;
    boolean gameReady=true,busy,playRequestedPending,frontendPoll,task=true;Object gpu=new Object();Ui ui;int resumes,scans,builds,finishes;
    Spec.Distribution selected=new Spec.Distribution();Handler handler=new Handler();final int[] ALL_SECTIONS={0};
    boolean hasWindowFocus(){return focus;}boolean isFinishing(){return false;}boolean isDestroyed(){return false;}
    void finish(){finishes++;}boolean pendingEditionSwitch(){return false;}boolean ready(Object d){return gameReady;}
    boolean playReady(){return !busy;}boolean needsAllFiles(){return true;}boolean needsGpu(Object d){return true;}
    void note(int section,String text,boolean error){}
    void build(){builds++;}void rescanFiles(){scans++;scanningFiles=true;}void refresh(int... sections){}
    void launchWhenReady(){} boolean route(){return handleFrontendRequest();}
    /* ROUTE */
}
class FrontendLaunch extends LauncherActivity {
    FrontendLaunch(File path){super(path);}boolean pending=true,revealed;String requested="base";
    boolean pending(){return pending;}String edition(){return requested;}void consumed(){pending=false;}void reveal(){revealed=true;}
}
public class FrontendCheck {
    static int checks;
    static void bad(String action,Set<String> keys,Object value,boolean payload){
        try{Frontend.parse(action,"action",keys,value,payload);throw new AssertionError("accepted invalid intent");}
        catch(IllegalArgumentException expected){checks++;}
    }
    public static void main(String[] args) {
        assert Frontend.parse(null,"action",Collections.emptySet(),null,false).isEmpty();
        assert Frontend.parse("action","action",Collections.singleton("edition"),"prey",false).equals("base");
        assert Frontend.parse("action","action",Collections.singleton("edition"),"whiplash",false).equals("whiplash");
        for(Object value:new Object[]{null,true,7,new String[]{"prey"},"base","","PREY"," prey","../prey","prey;quit"})bad("action",Collections.singleton("edition"),value,false);
        for(String key:new String[]{"game","title_id","path","renderer","frontend","launcher.play","option.edition","args","command"})bad("action",Collections.singleton(key),"prey",false);
        bad("other",Collections.emptySet(),null,false);bad("action",Collections.singleton("edition"),"prey",true);
        bad("action",new HashSet<>(Arrays.asList("edition","path")),"prey",false);
        File root=new File(args[0]);
        FrontendLaunch ready=new FrontendLaunch(new File(root,"ready"));
        assert !ready.route() && ready.playRequestedPending && !ready.pending && !ready.revealed;
        assert !ready.route() && ready.scans==0; // one shot
        for(int missing=0;missing<3;missing++) {
            FrontendLaunch c=new FrontendLaunch(new File(root,"missing"+missing));
            c.gameReady=missing!=0;c.access=missing!=1;c.busy=missing==2;
            assert !c.route() && c.revealed && !c.pending && !c.playRequestedPending;
        }
        FrontendLaunch running=new FrontendLaunch(new File(root,"running"));running.running=true;running.requested="whiplash";
        assert running.route() && running.resumes==1 && running.finishes==1 && !running.playRequestedPending;
        assert Install.selectedEdition(running).equals("base") : "a frontend cannot switch a running campaign";
        FrontendLaunch orphan=new FrontendLaunch(new File(root,"orphan"));orphan.running=true;orphan.task=false;
        assert orphan.route() && orphan.revealed && orphan.resumes==0 && orphan.finishes==0 && !orphan.playRequestedPending;

        FrontendLaunch waiting=new FrontendLaunch(new File(root,"waiting"));waiting.focus=false;
        assert waiting.route() && waiting.pending && !waiting.playRequestedPending;
        waiting.focus=true;waiting.initializing=true;assert waiting.route() && waiting.handler.polls==1;
        waiting.initializing=false;waiting.requested="whiplash";assert waiting.route() && waiting.scans==1;
        assert Install.selectedEdition(waiting).equals("whiplash");waiting.scanningFiles=false;
        assert !waiting.route() && waiting.playRequestedPending;
        Context c=new Context(new File(root,"reservation"));assert Frontend.last(c).equals("base");
        State.put(c,State.CHOICES,"last.edition","whiplash");assert Frontend.last(c).equals("whiplash");
        assert Frontend.claimStart(c);assert !Frontend.claimStart(new Context(new File(root,"reservation")));
        assert Frontend.starting(c);SystemClock.time+=Frontend.START_MS;assert !Frontend.starting(c);
        assert Frontend.claimStart(c);Frontend.clearStart(c);assert !Frontend.starting(c);
        System.out.println("PASS frontend: "+checks+" rejected payloads, default/explicit editions, shared ready/fallback/resume routing, foreground, one-shot, repeat reservation, manifest and return");
    }
}
'''.replace('/* ROUTE */',method(ui,'private boolean handleFrontendRequest('))}
    work=folder/'frontend';sources=[]
    for name,value in files.items():
        path=work/name;path.parent.mkdir(parents=True,exist_ok=True);path.write_text(value,encoding='utf-8');sources.append(str(path))
    jar=android_jar()
    subprocess.run([java_tool('javac'),'--release','8','-Xlint:-options','-encoding','UTF-8','-cp',str(jar),'-d',str(work),*sources],check=True)
    import os
    subprocess.run([java_tool('java'),'-ea','-cp',os.pathsep.join([str(work),str(jar)]),'port.launcher.FrontendCheck',str(work/'state')],check=True)
    entry_checks(root, folder)
    return True


def entry_checks(root, folder):
    from run_tests import java_tool
    front = (root / "android/src/port/launcher/Frontend.java").read_text(encoding="utf-8")
    files = {
        "android/os/Bundle.java": r'''package android.os;import java.util.*;public class Bundle extends HashMap<String,Object> {
            public Set<String> keySet(){return super.keySet();}public String getString(String k,String d){Object v=get(k);return v instanceof String?(String)v:d;}
            public boolean getBoolean(String k,boolean d){Object v=get(k);return v instanceof Boolean?(Boolean)v:d;}
            public void putString(String k,String v){put(k,v);}public void putBoolean(String k,boolean v){put(k,v);}}''',
        "android/content/Intent.java": r'''package android.content;import android.os.Bundle;public class Intent {
            public String action;public Bundle extras;public Object data,type,clip,selector;
            public Intent(){}public Intent(Object c,Class<?> t){}public String getAction(){return action;}
            public Bundle getExtras(){return extras;}public Object getData(){return data;}public Object getType(){return type;}
            public Object getClipData(){return clip;}public Object getSelector(){return selector;}
            public Intent putExtra(String k,Object v){if(extras==null)extras=new Bundle();extras.put(k,v);return this;}}''',
        "android/view/View.java": 'package android.view;public class View {public static final int VISIBLE=0,INVISIBLE=4;public int visibility;public void setVisibility(int v){visibility=v;}}',
        "android/util/Log.java": 'package android.util;public class Log {public static int w(String t,String m,Throwable e){return 0;}}',
        "port/launcher/FrontendLaunch.java": (root / "android/src/port/launcher/FrontendLaunch.java").read_text(encoding="utf-8"),
        "port/launcher/FrontendEntryCheck.java": r'''package port.launcher;
import java.util.*;import android.content.Intent;import android.os.Bundle;import android.view.View;
class Frontend {static final String EXTRA_EDITION="edition";static String action(Object c){return "action";}static String last(Object c){return "base";}
/* PARSE */
}
class LauncherActivity {
    Intent intent;int initialized,rejected,changes;boolean finished,destroyed;
    Intent getIntent(){return intent;}void setIntent(Intent i){intent=i;}boolean isFinishing(){return finished;}boolean isDestroyed(){return destroyed;}
    void finish(){finished=true;}void frontendRequestChanged(){changes++;}
    protected void onCreate(Bundle b){initialized++;}protected void onCreateRejectedFrontend(Bundle b){rejected++;}
    protected void onSaveInstanceState(Bundle b){}protected void onNewIntent(Intent i){}protected void onDestroy(){destroyed=true;}
    public void setContentView(View v){}
}
public class FrontendEntryCheck {
    public static void main(String[] args) {
        FrontendLaunch first=new FrontendLaunch();first.setIntent(new Intent().putExtra("edition","whiplash"));first.onCreate(null);
        assert first.initialized==1 && first.edition().equals("whiplash") && first.getIntent().getExtras()==null;
        View content=new View();first.setContentView(content);assert content.visibility==View.INVISIBLE;
        Bundle saved=new Bundle();first.onSaveInstanceState(saved);Intent clean=first.getIntent();first.onDestroy();
        FrontendLaunch recreated=new FrontendLaunch();recreated.setIntent(clean);recreated.onCreate(saved);
        assert recreated.initialized==1 && recreated.edition().equals("whiplash") && recreated.pending();
        recreated.onNewIntent(new Intent().putExtra("edition","prey"));assert recreated.edition().equals("whiplash") : "in-flight repeats coalesce";
        recreated.consumed();recreated.onNewIntent(new Intent().putExtra("edition","prey"));assert recreated.edition().equals("base") && recreated.pending();
        int changes=recreated.changes;recreated.onNewIntent(new Intent().putExtra("path","/sdcard/evil"));assert recreated.changes==changes;
        recreated.setContentView(content);recreated.reveal();assert content.visibility==View.VISIBLE;
        FrontendLaunch duplicate=new FrontendLaunch();duplicate.setIntent(new Intent().putExtra("edition","whiplash"));duplicate.onCreate(null);
        assert duplicate.rejected==1 && duplicate.initialized==0 && duplicate.finished;
        FrontendLaunch bad=new FrontendLaunch();bad.setIntent(new Intent().putExtra("renderer","custom"));bad.onCreate(null);
        assert bad.rejected==1 && bad.initialized==0 && bad.finished;
        recreated.onDestroy();
        System.out.println("PASS frontend entry lifecycle: sanitized intents, hidden/revealed UI, recreation, coalesced repeats, invalid/redundant entry rejection");
    }
}
'''.replace("/* PARSE */", method(front, "static String parse("))}
    work=folder/"frontend-entry";sources=[]
    for name,value in files.items():
        path=work/name;path.parent.mkdir(parents=True,exist_ok=True);path.write_text(value,encoding="utf-8");sources.append(str(path))
    subprocess.run([java_tool("javac"),"--release","8","-Xlint:-options","-encoding","UTF-8","-d",str(work),*sources],check=True)
    subprocess.run([java_tool("java"),"-ea","-cp",str(work),"port.launcher.FrontendEntryCheck"],check=True)
