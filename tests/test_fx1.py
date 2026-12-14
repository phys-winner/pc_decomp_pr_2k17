"""Host regressions for shared native/Java review fixes; no game/device required."""
import importlib.util
import os
from pathlib import Path
import shutil
import subprocess

import pytest

ROOT = Path(__file__).resolve().parents[1]


def run_c(tmp_path, source, includes=()):
    zig = shutil.which("zig")
    if not zig:
        pytest.skip("zig unavailable")
    path = tmp_path / "check.c"
    path.write_text(source, encoding="utf-8")
    exe = tmp_path / "check.exe"
    subprocess.run([zig, "cc", "-std=c11", *["-I" + str(p) for p in includes],
                    str(path), "-o", str(exe)], check=True, capture_output=True)
    subprocess.run([str(exe)], check=True, capture_output=True)


def test_cpu_topologies(tmp_path):
    run_c(tmp_path, r'''
#include <assert.h>
#include "prey_sched_masks.h"
int main(void) {
    const long six_two[]={1,1,1,1,1,1,2,2}, four_four[]={1,1,1,1,2,2,2,2};
    const long one_three_four[]={1,1,1,1,2,2,2,3}, one_four_three[]={1,1,1,2,2,2,2,3};
    const long two_six[]={1,1,1,1,1,1,3,3};
    const long *two_tier[]={six_two,four_four,two_six};
    for(unsigned i=0;i<3;++i) {
        PreySchedMasks m=prey_sched_masks(two_tier[i],8,255,3);
        assert(!m.policy && m.all==255 && m.render);
    }
    PreySchedMasks a=prey_sched_masks(one_three_four,8,255,3);
    assert(a.policy==3 && a.little==15 && a.mid==112 && a.prime==128);
    assert(a.normal==127 && a.main==240 && a.render==112);
    PreySchedMasks b=prey_sched_masks(one_four_three,8,255,3);
    assert(b.policy==3 && b.little==7 && b.mid==120 && b.prime==128 && b.render==120);
    a=prey_sched_masks(one_three_four,8,255,2); assert(a.policy==2 && a.main==128);
    a=prey_sched_masks(one_three_four,8,127,3); assert(!a.policy); /* cpuset removes prime */
    a=prey_sched_masks(one_three_four,8,255,0); assert(!a.policy);
    const long unknown[]={1,1,1,1,2,2,0,3};
    a=prey_sched_masks(unknown,8,255,3);assert(!a.policy);
}
''', [ROOT / "android/host"])


def test_export_guard():
    spec = importlib.util.spec_from_file_location("fx1_builder", ROOT / "tools/build_android.py")
    builder = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(builder)
    callbacks = {"prey_android_screenshot", "prey_sched_native_worker", "prey_sched_frame_target"}
    assert callbacks <= builder.project_dlsym_names()
    with pytest.raises(SystemExit, match="prey_android_screenshot"):
        builder.require_exports("fixture.so", callbacks, callbacks - {"prey_android_screenshot"}, callbacks)
    builder.require_exports("fixture.so", callbacks, callbacks, callbacks | {"libc_symbol"})


def test_png_metadata_stream_boundaries(tmp_path):
    text = (ROOT / "android/app/ScreenshotCapture.java").read_text(encoding="utf-8")
    stream = text[text.index("    private static final class PngMetadataStream"):text.rfind("}")]
    source = tmp_path / "PngStreamTest.java"
    source.write_text("import java.io.*;import java.util.*;public class PngStreamTest {\n" + stream + r'''
    public static void main(String[] args)throws Exception {
        byte[] png=new byte[101],meta={11,12,13};for(int i=0;i<png.length;++i)png[i]=(byte)i;
        for(int size=1;size<=102;++size) {
            ByteArrayOutputStream out=new ByteArrayOutputStream();
            PngMetadataStream stream=new PngMetadataStream(out,meta);
            for(int p=0;p<png.length;p+=size)stream.write(png,p,Math.min(size,png.length-p));
            stream.flush();byte[] got=out.toByteArray();
            if(got.length!=104)throw new AssertionError("length");
            for(int p=0;p<got.length;++p)if(got[p]!=(p<33?png[p]:p<36?meta[p-33]:png[p-3]))throw new AssertionError("boundary "+size);
        }
        ByteArrayOutputStream out=new ByteArrayOutputStream();PngMetadataStream stream=new PngMetadataStream(out,meta);
        for(byte b:png)stream.write(b);if(out.size()!=104)throw new AssertionError("single byte");
        OutputStream failing=new OutputStream(){public void write(int b)throws IOException{throw new IOException("disk");}};
        try{new PngMetadataStream(failing,meta).write(png);throw new AssertionError("swallowed IO");}catch(IOException expected){}
    }
}''', encoding="utf-8")
    java = Path(os.environ.get("JAVA_HOME", "C:/Portable/jdk-24.0.1")) / "bin"
    subprocess.run([str(java / "javac.exe"), "--release", "8", "-d", str(tmp_path), str(source)], check=True, capture_output=True)
    subprocess.run([str(java / "java.exe"), "-cp", str(tmp_path), "PngStreamTest"], check=True, capture_output=True)


def test_jni_allocation_failures(tmp_path):
    jdk = Path(os.environ.get("JAVA_HOME", "C:/Portable/jdk-24.0.1"))
    bridge = (ROOT / "android/app/screenshot_bridge.inc").read_text(encoding="utf-8").split("JNIEXPORT jboolean", 1)[0]
    source = r'''
#include <assert.h>
#include <stdint.h>
#include <stddef.h>
#include <jni.h>
static int step, fail_at, pending, refs;
static int next(void){assert(!pending);if(++step==fail_at){pending=1;return 0;}return 1;}
static jobject ref(void){if(!next())return NULL;++refs;return (jobject)(uintptr_t)step;}
static jclass JNICALL klass(JNIEnv *e,jobject o){return (jclass)ref();}
static jmethodID JNICALL method(JNIEnv *e,jclass c,const char *n,const char *s){return next()?(jmethodID)1:NULL;}
static jbyteArray JNICALL bytes(JNIEnv *e,jsize n){return (jbyteArray)ref();}
static jstring JNICALL string(JNIEnv *e,const char *s){return (jstring)ref();}
static void JNICALL region(JNIEnv *e,jbyteArray a,jsize s,jsize n,const jbyte *p){next();}
static jboolean JNICALL call(JNIEnv *e,jobject o,jmethodID m,...){return next()?JNI_TRUE:JNI_FALSE;}
static jboolean JNICALL check(JNIEnv *e){return pending;}
static void JNICALL clear(JNIEnv *e){pending=0;}
static void JNICALL del(JNIEnv *e,jobject o){assert(o);--refs;}
static const struct JNINativeInterface_ functions={.GetObjectClass=klass,.GetMethodID=method,.NewByteArray=bytes,
    .NewStringUTF=string,.SetByteArrayRegion=region,.CallBooleanMethod=call,.ExceptionCheck=check,.ExceptionClear=clear,.DeleteLocalRef=del};
static JNIEnv env=&functions;
static jint JNICALL get(JavaVM *v,void **out,jint version){*out=&env;return JNI_OK;}
static const struct JNIInvokeInterface_ invocation={.GetEnv=get};
static JavaVM vm=&invocation;
struct activity {JavaVM *vm;jobject clazz;};
struct android_app {struct activity *activity;};
static struct activity activity={&vm,(jobject)1};
static struct android_app app={&activity};
static struct android_app *first_frame_app=&app;
''' + bridge + r'''
int main(void){
    unsigned char pixels[4]={0};
    for(int failure=1;failure<=8;++failure){
        step=pending=refs=0;fail_at=failure;
        int ok=prey_android_screenshot(1,pixels,4,1,1,4,"prey","");
        assert(ok==(failure==8));assert(step==(failure==8?7:failure));assert(!pending&&!refs);
    }
}
'''
    run_c(tmp_path, source, [jdk / "include", jdk / "include/win32"])


def test_audio_waker_start_failure_and_pause_during_open(tmp_path):
    text = (ROOT / "android/host/prey_aaudio_sink.c").read_text(encoding="utf-8")
    lifecycle = text[text.index("static void close_stream"):text.index("/* ---- waker thread ---- */")]
    waker = text[text.index("static void *aas_waker"):text.index("/* ---- lifetime ---- */")]
    pause = text[text.index("void prey_aasink_pause"):text.index("/* ---- guest-visible methods ---- */")]
    callback = text[text.index("static aaudio_data_callback_result_t aas_data"):text.index("/* AAudio forbids closing")]
    source = r'''
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdatomic.h>
#include <time.h>
#include "prey_audio_retry.h"
#include "prey_aasink_entry.h"
typedef int AAudioStream;
typedef int aaudio_result_t;
typedef int aaudio_data_callback_result_t;
#define AAUDIO_OK 0
#define AAUDIO_ERROR_INVALID_STATE -1
#define AAUDIO_CALLBACK_RESULT_CONTINUE 0
#define AAS_CHANNELS 2
typedef struct {
    AAudioStream *stream;
    aas_gap_fade fade;
    _Atomic int paused,quit,started,disconnected,wake_pending,dead,primed,starved;
    _Atomic uint64_t underrun_frames,played_frames,callbacks;
    _Atomic uint32_t target;
    uint32_t fpb,rate,cap;
    uint64_t event,reopens,wakes;
    int wake,lowlat,seen_xruns;
} aas_sink;
static int aas_mu,locked;
static _Atomic unsigned aas_route_generation;
static _Atomic int aas_app_paused;
static aas_sink *aas_active;
static int mode,iterations,opens,starts,closes,virtual_reads,audible_reads;
static long fake_ms;
void prey_aasink_pause(int);
static void pthread_mutex_lock(int *m){assert(!locked);locked=1;}
static void pthread_mutex_unlock(int *m){assert(locked);locked=0;}
static void request_wake(aas_sink *k){atomic_store(&k->wake_pending,1);}
static int AAudioStream_requestStop(AAudioStream *s){assert(!locked);return 0;}
static int AAudioStream_close(AAudioStream *s){assert(!locked);++closes;return 0;}
static int AAudioStream_requestStart(AAudioStream *s){assert(!locked);++starts;return mode==1&&starts==1?-10:0;}
static const char *AAudio_convertResultToText(int rc){return "fixture";}
static int AAudioStream_getXRunCount(AAudioStream *s){return 0;}
static int open_stream(aas_sink *k){
    assert(!locked);++opens;k->stream=(AAudioStream*)1;
    if((mode==2||mode==4)&&opens==1)prey_aasink_pause(1); /* reentry while HAL is servicing open */
    return mode==4&&opens==1?-10:0;
}
static unsigned prop_uint(const char *n,unsigned d,unsigned max){return 0;}
void prey_sched_native_worker(const char *n,int fg){}
static uint32_t ring_free(aas_sink *k){return 0;}
static uint32_t buffers_needed(aas_sink *k){return 1;}
static uint32_t ring_read(aas_sink *k,float *out,uint32_t frames){
    if(out){++audible_reads;for(unsigned i=0;i<frames*2;++i)out[i]=1;}
    else {assert(!k->stream);++virtual_reads;}return frames;
}
static void win64_kernel_set_event(uint64_t e){}
static int tune_buffer(aas_sink *k,int opening,int xruns){return 0;}
static void log_stats(aas_sink *k,const char *reason){}
static void log_latency(aas_sink *k,int xruns){}
static void aas_entry_update(aas_sink *k,const struct timespec *now,int ending){}
static int fake_clock(int clock,struct timespec *t){t->tv_sec=fake_ms/1000;t->tv_nsec=(fake_ms%1000)*1000000;return 0;}
#define clock_gettime fake_clock
#undef CLOCK_MONOTONIC
#undef CLOCK_REALTIME
#define CLOCK_MONOTONIC 1
#define CLOCK_REALTIME 2
static int sem_timedwait(int *s,const struct timespec *t){
    ++iterations;fake_ms+=(iterations==1||mode<3)?100:1;
    if(mode==2&&iterations==3)prey_aasink_pause(0);
    if(mode==3&&iterations==2)atomic_store(&aas_active->disconnected,1);
    if(mode==4&&iterations==2)prey_aasink_pause(0);
    if(mode==4&&iterations==3)assert(opens==2); /* cancellation did not impose a HAL failure cooldown */
    if(iterations==(mode>=3?3:9))atomic_store(&aas_active->quit,1);
    return -1;
}
''' + lifecycle + waker + pause + callback + r'''
int main(void){
    for(mode=1;mode<=4;++mode){
        aas_sink k={0};aas_active=&k;k.started=1;k.paused=1;k.fpb=1024;k.rate=48000;k.cap=4096;
        iterations=opens=starts=closes=virtual_reads=audible_reads=0;fake_ms=0;aas_app_paused=0;
        aas_waker(&k);
        assert(!locked && !k.stream && k.paused && virtual_reads>0);
        if(mode==3)assert(opens==1 && closes==1 && starts==1);
        else assert(opens==2 && closes==2 && starts==(mode==1?2:1));
        /* A quick pause/resume, unseen by the waker, must not strand paused=1. */
        k.paused=0;float pcm[4]={1,1,1,1};prey_aasink_pause(1);
        aas_data(NULL,&k,pcm,2);assert(pcm[0]==0&&audible_reads==0);
        prey_aasink_pause(0);aas_data(NULL,&k,pcm,2);assert(pcm[0]==1&&audible_reads==1);
    }
}
'''
    run_c(tmp_path, source, [ROOT / "android/host"])
