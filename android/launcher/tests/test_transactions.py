"""Crash-boundary import recovery and cross-process start exclusion using production Java."""
import subprocess
from test_shared_folders import method


def check(root, folder):
    from run_tests import java_tool
    base=root/'android/src/port/launcher'
    switch=(base/'EditionSwitch.java').read_text(encoding='utf-8-sig')
    switch=switch.replace(method(switch,'static String identity('),'    static String identity(int pid){return Processes.ids.getOrDefault(pid, "");}')
    files={
      'android/content/Context.java': '''package android.content;import java.io.*;public class Context {
        final File dir;public Context(File d){dir=d;}public File getFilesDir(){return dir;}
        public String getPackageName(){return "test";}}''',
      'android/content/Intent.java': '''package android.content;import java.util.*;public class Intent {Map<String,String> p=new HashMap<>();
        public Intent putExtra(String k,String v){p.put(k,v);return this;}public String getStringExtra(String k){return p.get(k);}}''',
      'android/app/Application.java': 'package android.app;public class Application {public static String getProcessName(){return "test:launcher";}}',
      'android/app/Activity.java': '''package android.app;import java.io.*;import android.content.*;public class Activity extends Context {
        Intent i;public Activity(File d,Intent i){super(d);this.i=i;}public Intent getIntent(){return i;}}''',
      'android/os/SystemClock.java': 'package android.os;public class SystemClock {public static long time=1000;public static long elapsedRealtime(){return time;}}',
      'android/os/Process.java': 'package android.os;public class Process {public static int myPid(){return 1234;}}',
      'port/launcher/EditionSwitch.java':switch,
      'port/launcher/TransactionCheck.java':r'''package port.launcher;
import java.io.*;import java.nio.file.*;import java.util.*;import android.content.*;import android.app.*;
class Work {static void warn(String s,Throwable e){}}
class Processes {static Map<Integer,String> ids=new HashMap<>();}
class Spec {static File storage;static Spec get(Context c){return new Spec();}File storageRoot(){return storage;}
    List<Distribution> distributions=Arrays.asList(new Distribution());static class Distribution {}}
class Launch {static boolean running;static boolean gameAlive(Context c,Spec.Distribution d){return running;}}
public class TransactionCheck {
    static void put(File f,String s)throws Exception{f.getParentFile().mkdirs();Files.write(f.toPath(),s.getBytes("UTF-8"));}
    static String get(File f)throws Exception{return new String(Files.readAllBytes(f.toPath()),"UTF-8");}
    static void stage(File root,boolean move,int stop)throws Exception {
        ImportJournal.configure(new File(root,"private"));File target=new File(root,"game"),source=new File(root,"original");
        put(new File(target,"userdata/save"),"latest-old-save");put(new File(target,"base.dat"),"old-game");
        if(move){put(new File(source,"data"),"only-source");put(new File(source,"userdata/save"),"incoming-original-save");put(new File(source,"userdata/incoming-save"),"incoming-save");}
        ImportJournal j=ImportJournal.begin(target,move?source:null);if(stop==0)return;
        File part=new File(target+".part");if(!move&&stop==1)return;
        if(move){j.phase("move");if(stop==1)return;assert source.renameTo(part);}else put(new File(part,"data"),"new-game");
        if(stop==2)return;
        if(move&&stop>=8) {
            if(stop==10){j.p.setProperty("incomingUserdata","userdata.imported-before-rename");j.phase("move");return;}
            j.protectIncomingUserdata(part);if(stop==8)return;
            put(new File(part,"userdata/save"),"snapshot-save");if(stop==9)return;
        }
        put(new File(part,"userdata/save"),"snapshot-save");j.phase("swap");if(stop==3)return;
        assert target.renameTo(j.backup());if(stop==4)return;
        j.phase("promote");if(stop==5)return;
        assert part.renameTo(target);if(stop==6)return;
        j.phase("committed");
    }
    static void recover(File root,boolean move,int stop)throws Exception {
        ImportJournal.configure(new File(root,"private"));ImportJournal.recoverAll();ImportJournal.recoverTarget(new File(root,"game"));
        File target=new File(root,"game"),source=new File(root,"original");
        if(stop!=7)assert get(new File(target,"userdata/save")).equals("latest-old-save");
        else assert get(new File(target,"userdata/save")).equals("snapshot-save");
        if(move && stop!=7)assert get(new File(source,"data")).equals("only-source"):"restore original before cleanup "+stop;
        if(move&&stop>=8)assert get(new File(source,"userdata/save")).equals("incoming-original-save"):"incoming save restored after snapshot interruption";
        if(move)assert Files.walk(root.toPath()).anyMatch(p->p.getFileName().toString().equals("incoming-save")):"incoming saves retained";
        assert Files.walk(root.toPath()).filter(Files::isRegularFile).anyMatch(p->{try{return get(p.toFile()).equals("latest-old-save");}catch(Exception e){return false;}}):"last save kept";
        ImportJournal.begin(target,null);ImportJournal.recoverAll();
        if(move&&stop!=7)assert new File(source,"data").isFile():"subsequent import must not delete source";
    }
    static void access(File root)throws Exception {
        Context c=new Context(root);Spec.storage=new File(root,"game");
        try(GameAccess.Guard held=GameAccess.lock(c)) {
            try{GameAccess.replacing(c);throw new AssertionError("overlapping replacement");}catch(IOException expected){}
        }
        Properties p=new Properties();p.setProperty("edition","whiplash");p.setProperty("part.game.root","immutable-install");
        String token;try(GameAccess.Guard held=GameAccess.lock(c)){token=GameAccess.reserve(c,p);}
        assert GameAccess.busy(new Context(root));
        try{GameAccess.replacing(c);throw new AssertionError("replacement while starting");}catch(IOException expected){}
        Intent i=new Intent().putExtra(GameAccess.EXTRA,token).putExtra(GameAccess.EDITION,"base");
        try{GameAccess.attach(new Activity(root,i));throw new AssertionError("mismatched edition");}catch(IllegalStateException expected){}
        Processes.ids.put(1234,"session-start");i.putExtra(GameAccess.EDITION,"whiplash");GameAccess.attach(new Activity(root,i));
        State.put(c,State.CHOICES,"option.edition","base");
        assert GameAccess.boundEdition(c).equals("whiplash") && GameAccess.boundRoot(c,"game").equals("immutable-install");
        assert GameAccess.busy(new Context(root));
        try{GameAccess.replacing(c);throw new AssertionError("replacement while live");}catch(IOException expected){}
        Processes.ids.put(1234,"pid-reused");GameAccess.active=null;
        try(GameAccess.Guard held=GameAccess.replacing(c)){}
        Launch.running=true;try{GameAccess.replacing(c);throw new AssertionError("unregistered live game");}catch(IOException expected){}
        Launch.running=false;
        // Recovery precedes userdata initialization, including a previous storage locator.
        File previous=new File(root,"previous");put(new File(previous,"userdata/save"),"locator-save");
        ImportJournal.configure(State.privateFolder(c));ImportJournal j=ImportJournal.begin(previous,null);j.phase("swap");assert previous.renameTo(j.backup());
        put(new File(root,"port-storage.path"),new File(previous,"userdata").getAbsolutePath());
        GameAccess.recoverBeforeStorage(c);assert get(new File(previous,"userdata/save")).equals("locator-save");
    }
    public static void main(String[] args)throws Exception {
        File root=new File(args[1]);
        if(args[0].equals("stage"))stage(root,Boolean.parseBoolean(args[2]),Integer.parseInt(args[3]));
        else if(args[0].equals("recover"))recover(root,Boolean.parseBoolean(args[2]),Integer.parseInt(args[3]));
        else access(root);
    }
}'''}
    for name in ['ImportJournal.java','GameAccess.java','State.java']:
        files['port/launcher/'+name]=(base/name).read_text(encoding='utf-8-sig')
    work=folder/'transactions';sources=[]
    for name,data in files.items():
        path=work/name;path.parent.mkdir(parents=True,exist_ok=True);path.write_text(data,encoding='utf-8');sources.append(str(path))
    subprocess.run([java_tool('javac'),'--release','8','-d',str(work),*sources],check=True)
    command=[java_tool('java'),'-ea','-cp',str(work),'port.launcher.TransactionCheck']
    for move in [False,True]:
        for step in range(11 if move else 8):
            args=[str(work/f'crash-{move}-{step}'),str(move).lower(),str(step)]
            subprocess.run(command+['stage']+args,check=True)
            subprocess.run(command+['recover']+args,check=True)
    subprocess.run(command+['access',str(work/'access')],check=True)
    print('PASS 19 fresh-process import/move interruption boundaries, last saves retained, source restored, recovery before storage, shared live/start/replacement lock, immutable attached edition/root')
    return True
