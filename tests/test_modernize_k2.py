"""Execute production cadence, shader snapshot, probe watchdog and audio/HUD policies."""
import os
from pathlib import Path
import re
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
LAUNCHER = ROOT / "android/launcher/android/src/port/launcher"


def method(source, name):
    match = re.search(r"(?m)^    (?:private |public )?static (?:synchronized )?[^\n]*\b" + name + r"\([^\n]*\) \{", source)
    assert match, name
    begin = source.index("{", match.start())
    depth = 1
    end = begin + 1
    while depth:
        depth += (source[end] == "{") - (source[end] == "}")
        end += 1
    return source[match.start():end]


def java_run(tmp_path, sources, main):
    sys.path.insert(0, str(ROOT / "tools"))
    import build_android
    java = build_android.find_java()
    paths = []
    for name, text in sources.items():
        path = tmp_path / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text, encoding="utf-8")
        paths.append(str(path))
    subprocess.run([str(java.parent / "javac.exe" if os.name == "nt" else java.parent / "javac"),
                    "--release", "8", "-encoding", "UTF-8", "-d", str(tmp_path), *paths], check=True)
    subprocess.run([str(java), "-cp", str(tmp_path), main, str(tmp_path)], check=True, timeout=15)


def test_display_cadence_and_shader_snapshot(tmp_path):
    shader = (ROOT / "android/app/ShaderProgress.java").read_text(encoding="utf-8")
    helpers = "\n".join(method(shader, name) for name in ("total", "done", "show", "label"))
    java_run(tmp_path, {
        "FrameRates.java": (LAUNCHER / "FrameRates.java").read_text(encoding="utf-8"),
        "Check.java": '''package port.launcher;
public class Check {
static final long COUNT_MASK=(1L<<30)-1, COMPILING=1L<<60;
''' + helpers + '''
static void check(boolean value) { if(!value) throw new AssertionError(); }
public static void main(String[] args) {
float[] rates={60,90,120,144};
check(FrameRates.best(rates,40)==2); check(FrameRates.best(rates,45)==1);
check(FrameRates.best(rates,30)==0); check(FrameRates.best(rates,60)==2);
check(FrameRates.best(rates,72)==3); check(FrameRates.best(rates,90)==1);
check(FrameRates.best(rates,120)==2); check(FrameRates.best(new float[]{60},40)==0);
check(FrameRates.even(119.88f,40)); check(!FrameRates.even(60,40));
check(FrameRates.best(new float[]{Float.NaN},40)==-1);
long value=COMPILING | (17L<<30) | 30;
check(total(value)==30 && done(value)==17 && show(value,true));
check(!show(value,false) && !show(value & ~COMPILING,true));
check(!show(COMPILING,true)); check(done((99L<<30)|30)==30);
java.util.Set<String> labels=new java.util.HashSet<>();
for(String language:new String[]{"en","ru","de","pl","fr","it","es","cs"}) labels.add(label(language));
check(labels.size()==8); check(label("invalid").equals(label("en")));
}
}'''}, "port.launcher.Check")


def test_probe_deadline_persistence_retry_and_process_isolation(tmp_path):
    source = (LAUNCHER / "Probe.java").read_text(encoding="utf-8")
    methods = "\n".join(method(source, name) for name in (
        "report", "running", "reported", "start", "retry", "failureFile", "killProbe", "read", "write", "parse", "age"))
    java_run(tmp_path, {
        "android/os/Process.java": '''package android.os;
public class Process { public static volatile int killed;
public static int myUid(){return 42;}
public static void killProcess(int pid){ if(pid!=7)throw new AssertionError("wrong process "+pid); ++killed; }}''',
        "android/app/ActivityManager.java": '''package android.app;
public class ActivityManager {
public static class RunningAppProcessInfo {public String processName;public int uid,pid;
public RunningAppProcessInfo(String n,int u,int p){processName=n;uid=u;pid=p;}}
public java.util.List<RunningAppProcessInfo> getRunningAppProcesses(){return java.util.Arrays.asList(
new RunningAppProcessInfo("com.prey:probe",42,7),new RunningAppProcessInfo("com.prey",42,8),
new RunningAppProcessInfo("com.prey:probe",99,9),new RunningAppProcessInfo("com.prey:launcher",42,10));}}''',
        "android/util/Log.java": '''package android.util; public class Log {
public static int w(String a,Object b){return 0;}}''',
        "Check.java": '''import java.io.*; import java.nio.file.*; import java.nio.charset.*;
import java.util.*;
class Context {
static final String ACTIVITY_SERVICE="activity"; File dir; int starts;
Context(File f){dir=f;} Context getApplicationContext(){return this;}
Object getSystemService(String key){return new android.app.ActivityManager();}
String getPackageName(){return "com.prey";} void startService(Intent i){++starts;}}
class State { static File folder(Context c){return c.dir;} }
class Spec {} class Intent {Intent(Context c,Class<?> k){}}
class Work {static void warn(Object a,Object b){throw new AssertionError(a);}}
class Probe {}
public class Check {
static final String REPORT="probe.txt",PARTIAL="probe.part",STAGE="probe.stage";
''' + re.search(r"static final long TIMEOUT_MS = \d+;", source).group() + '''
static volatile long watchdogGeneration; static String liveKey="build|libturnip-sha256-A.so";
static String key(Context c){return liveKey;}
static boolean needed(Spec s){return true;} static boolean carried(Context c){return true;}
static String startFailure(RuntimeException e){throw e;}
''' + methods + '''
static void check(boolean v){if(!v)throw new AssertionError();}
public static void main(String[] args)throws Exception {
Context c=new Context(new File(args[0])); Spec spec=new Spec();
start(c,spec); check(c.starts==1);
write(new File(c.dir,PARTIAL),liveKey+"\\nstock.status=ok\\nstock.api=1.3.0\\n");
write(new File(c.dir,STAGE),liveKey+"\\nturnip\\n");
check(new File(c.dir,STAGE).setLastModified(System.currentTimeMillis()-TIMEOUT_MS-100));
long deadline=System.currentTimeMillis()+3000;
while(!reported(c)&&System.currentTimeMillis()<deadline)Thread.sleep(10);
Map<String,String> r=report(c);
check(r!=null && "crash".equals(r.get("turnip.status")) && "ok".equals(r.get("stock.status")));
check(android.os.Process.killed==1); start(c,spec); check(c.starts==1);
liveKey="build|libturnip-sha256-B.so"; check(report(c)==null);
liveKey="build|libturnip-sha256-A.so"; check("crash".equals(report(c).get("turnip.status")));
retry(c,spec); check(c.starts==2 && !failureFile(c.dir,liveKey).exists());
write(new File(c.dir,REPORT),liveKey+"\\nstock.status=ok\\nturnip.status=ok\\n");
Thread.sleep(400); check(!running(c));
// Native crash before writing a partial report: keep launcher responsive and remember stock failure.
liveKey="new-build|sha256-C";
write(new File(c.dir,STAGE),liveKey+"\\nstock\\n");
check(new File(c.dir,STAGE).setLastModified(System.currentTimeMillis()-TIMEOUT_MS-100));
check("crash".equals(report(c).get("stock.status")));
}
}'''}, "Check")


def test_audio_backoff_and_bottleneck_measurements(tmp_path):
    code = '''#include <assert.h>
#include "prey_audio_retry.h"
#include "prey_bottleneck.h"
int main(void) {
unsigned delay=0;
assert((delay=prey_audio_retry_ms(delay,0))==20);
assert((delay=prey_audio_retry_ms(delay,0))==40);
for(int i=0;i<20;++i)delay=prey_audio_retry_ms(delay,0);
assert(delay==2000); assert(prey_audio_retry_ms(delay,1)==250);
assert(prey_bottleneck(15,4,3,17)==1);
assert(prey_bottleneck(3,4,15,17)==2);
assert(prey_bottleneck(3,4,5,17)==3);
assert(prey_bottleneck(13,14,15,17)==3);
assert(prey_bottleneck(UINT64_MAX,4,15,17)==0);
assert(prey_bottleneck(3,4,UINT64_MAX,17)==0);
assert(prey_bottleneck(3,4,0,17)==0);
return 0;
}'''
    (tmp_path / "check.c").write_text(code, encoding="utf-8")
    for name in ("prey_audio_retry.h", "prey_bottleneck.h"):
        (tmp_path / name).write_bytes((ROOT / "android/host" / name).read_bytes())
    if os.name == "nt":
        work = subprocess.check_output(["wsl", "--exec", "wslpath", "-u", str(tmp_path)], text=True).strip()
        prefix = ["wsl", "--cd", work, "--exec"]
    else:
        prefix = []
    subprocess.run([*prefix, "cc", "-std=c11", "-Wall", "-Werror", "check.c", "-o", "check"], cwd=tmp_path, check=True)
    subprocess.run([*prefix, "./check"], cwd=tmp_path, check=True)
