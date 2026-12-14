"""Exercise the offline Steam ABI on the host without an Android device or game DLL."""
import shutil
import subprocess
import os
import re
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[1]


def test_offline_slots_and_callbacks(tmp_path):
    zig = shutil.which("zig")
    if not zig:
        pytest.skip("zig C compiler unavailable")
    source = tmp_path / "steam.c"
    include = (ROOT / "android/steam/offline_interfaces.inc").as_posix()
    source.write_text(r'''
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <assert.h>
typedef struct {uint64_t rax,rcx,rdx,r8,r9,rsp;} CPU;
typedef int pthread_mutex_t;
#define PTHREAD_MUTEX_INITIALIZER 0
static void pthread_mutex_lock(int *p) {(void)p;}
static void pthread_mutex_unlock(int *p) {(void)p;}
static void win64_region_add(uint64_t a,size_t b,int c) {(void)a;(void)b;(void)c;}
static void *win64_pointer(uint64_t a,size_t b,int c) {(void)b;(void)c;return (void*)(uintptr_t)a;}
static uint64_t rd64(uint64_t p){uint64_t v;memcpy(&v,(void*)(uintptr_t)p,8);return v;}
static uint8_t rd8(uint64_t p){return *(uint8_t*)(uintptr_t)p;}
static void wr8(uint64_t p,uint8_t v){*(uint8_t*)(uintptr_t)p=v;}
static void wr32(uint64_t p,uint32_t v){memcpy((void*)(uintptr_t)p,&v,4);}
static void wr64(uint64_t p,uint64_t v){memcpy((void*)(uintptr_t)p,&v,8);}
static void push64(CPU *c,uint64_t v){c->rsp-=8;memcpy((void*)(uintptr_t)c->rsp,&v,8);}
static unsigned busy, writes, imports, callbacks, callback_handle;
static int prey_edition_is_base(void){return 1;}
static int prey_screenshot_request(void){if(busy)return 0;busy=1;return 1;}
static int prey_screenshot_trigger(int hooked){(void)hooked;return prey_screenshot_request();}
static unsigned prey_screenshot_write(const void *p,size_t n,unsigned w,unsigned h){assert(p&&n==18&&w==3&&h==2);++writes;return 42;}
static unsigned prey_screenshot_import(const char *p){assert(p&&!strcmp(p,"photo.png"));++imports;return 43;}
static void dispatch(CPU *c,uint64_t target){assert(target==123);++callbacks;callback_handle=*(unsigned*)(uintptr_t)c->rdx;}
#include "INCLUDE"
int main(void){
    offline_init();uint64_t context[16]={0};offline_context((uintptr_t)context);
    for(unsigned k=0;k<OFF_COUNT;++k){assert(context[offline_offsets[k]/8]);for(unsigned s=0;s<offline_slots[k];++s)assert(offline_vt[k][s]==OFFLINE_BASE+k*0x400+s*8);}
    assert(offline_slots[OFF_SHOTS]==9);
    uint64_t stack[128]={0};CPU c={0};c.rsp=(uintptr_t)&stack[100];
    uint64_t steam_id=123;c.rdx=(uintptr_t)&steam_id;
    assert(offline_dispatch(&c,offline_vt[OFF_USER][2])&&steam_id==0&&c.rax==c.rdx);
    assert(offline_dispatch(&c,offline_vt[OFF_REMOTE][9])&&c.rax==UINT64_MAX);
    c.rdx=1;assert(offline_dispatch(&c,offline_vt[OFF_SHOTS][3]));
    assert(offline_dispatch(&c,offline_vt[OFF_SHOTS][7])&&c.rax==1);
    assert(offline_dispatch(&c,offline_vt[OFF_SHOTS][2])&&busy==1);
    assert(offline_dispatch(&c,offline_vt[OFF_SHOTS][2])&&steam_event_count==1);
    char pixels[18]={0};c.rdx=(uintptr_t)pixels;c.r8=18;c.r9=3;stack[105]=2;
    assert(offline_dispatch(&c,offline_vt[OFF_SHOTS][0])&&c.rax==42&&writes==1);
    c.rdx=(uintptr_t)"photo.png";assert(offline_dispatch(&c,offline_vt[OFF_SHOTS][1])&&c.rax==43&&imports==1);
    for(unsigned s=4;s<=6;++s){assert(offline_dispatch(&c,offline_vt[OFF_SHOTS][s])&&c.rax==0);}
    c.r8=(uintptr_t)"photo.png";assert(offline_dispatch(&c,offline_vt[OFF_SHOTS][8])&&c.rax==43);
    uint64_t vt[]={123},callback[2]={(uintptr_t)vt,0};c.rcx=(uintptr_t)callback;c.rdx=2301;
    assert(offline_import(&c,"SteamAPI_RegisterCallback"));assert(((uint8_t*)callback)[8]&1);
    prey_steam_screenshot_event(2301,42,1);assert(offline_import(&c,"SteamAPI_RunCallbacks"));assert(callbacks==1&&callback_handle==42);
    assert(offline_import(&c,"SteamAPI_UnregisterCallback"));assert(!(((uint8_t*)callback)[8]&1));
    prey_steam_screenshot_event(2301,43,2);offline_import(&c,"SteamAPI_RunCallbacks");assert(callbacks==1);
    assert(!offline_dispatch(&c,OFFLINE_BASE-8));
    return 0;
}
'''.replace("INCLUDE", include), encoding="utf-8")
    exe = tmp_path / "steam.exe"
    subprocess.run([zig, "cc", "-std=c11", str(source), "-o", str(exe)], check=True, capture_output=True)
    subprocess.run([str(exe)], check=True, capture_output=True)


def test_capture_layout_schema():
    text = (ROOT / "android/app/TouchLayout.java").read_text(encoding="utf-8")
    assert 'SCREENSHOT = 19, COUNT = 20' in text
    assert '"screenshot"' in text
    assert 'TouchLayout.SCREENSHOT' in (ROOT / "android/app/TouchLayoutEditor.java").read_text(encoding="utf-8")


def test_request_limit_and_completion(tmp_path):
    zig = shutil.which("zig")
    if not zig:
        pytest.skip("zig C compiler unavailable")
    # Compile the actual request/write/completion logic; only Android service boundaries
    # and the monotonic clock are replaced. No Vulkan, Java VM or installed game is needed.
    source = (ROOT / "android/host/prey_screenshot.c").read_text(encoding="utf-8").split("typedef struct { uint32_t id; int fd;", 1)[0]
    source = re.sub(r'^#include ["<](?:prey_screenshot.h|prey_edition.h|win64_kernel.h|dlfcn.h|pthread.h)[">]\n', '', source, flags=re.M)
    source = re.sub(r'static uint64_t now_ms\(void\) \{[^}]+\}', 'static uint64_t now_ms(void) { return fake_now; }', source)
    fixture = r'''
#include <stdint.h>
#include <stddef.h>
#include <assert.h>
typedef int pthread_mutex_t;
#define PTHREAD_MUTEX_INITIALIZER 0
static void pthread_mutex_lock(pthread_mutex_t *p){}
static void pthread_mutex_unlock(pthread_mutex_t *p){}
static uint64_t fake_now;
static unsigned delivered,events,last_id;
static const struct {const char *id;} edition={"whiplash"};
static const void *prey_edition(void){return &edition;}
static int send_pixels(uint32_t id,const unsigned char *p,size_t n,unsigned w,unsigned h,unsigned c,const char *ed,const char *m){assert(p&&n==18&&w==3&&h==2&&c==3);++delivered;last_id=id;return 1;}
static void *dlsym(void *h,const char *s){return (void*)send_pixels;}
#define RTLD_DEFAULT ((void*)0)
static void prey_steam_screenshot_event(unsigned id,unsigned handle,int result){assert(id==2301&&handle);++events;}
int prey_screenshot_trigger(int hooked);
void prey_screenshot_complete(uint32_t id,int success);
'''.replace('static const void *prey_edition(void){return &edition;}', 'static const typeof(edition) *prey_edition(void){return &edition;}')
    fixture += source + r'''
int main(void){
    assert(!prey_screenshot_request());prey_screenshot_active(1);
    assert(prey_screenshot_request());assert(!prey_screenshot_request());unsigned id=prey_screenshot_take();assert(id);
    assert(!prey_screenshot_take());prey_screenshot_complete(id+1,1);assert(prey_screenshot_busy());
    prey_screenshot_complete(id,1);assert(!prey_screenshot_busy()&&events==1);
    assert(prey_screenshot_trigger(1));assert(!prey_screenshot_take());char rgb[18]={0};
    id=prey_screenshot_write(rgb,18,3,2);assert(id&&delivered==1&&last_id==id);assert(!prey_screenshot_take());
    assert(!prey_screenshot_write(rgb,18,3,2));prey_screenshot_complete(id,1);
    assert(!prey_screenshot_write(rgb,17,3,2));assert(!prey_screenshot_write(rgb,18,0,2));
    assert(prey_screenshot_trigger(1));fake_now=1001;id=prey_screenshot_take();assert(id);prey_screenshot_active(0);
    assert(prey_screenshot_busy());assert(!prey_screenshot_request());
    prey_screenshot_active(1);assert(!prey_screenshot_valid(id));
    prey_screenshot_pixels(id,(const unsigned char*)rgb,18,3,2,3,"");
    assert(delivered==1);assert(!prey_screenshot_busy());assert(events==3);
    assert(prey_screenshot_request());prey_screenshot_active(0);assert(!prey_screenshot_busy()&&events==4);
    prey_screenshot_active(1);assert(prey_screenshot_trigger(1));id=atomic_exchange(&pending,0);
    assert(!prey_screenshot_write(rgb,18,3,2));assert(delivered==1);prey_screenshot_complete(id,0);
    assert(prey_screenshot_request());id=prey_screenshot_take();prey_screenshot_drain(0);
    assert(prey_screenshot_busy()&&!prey_screenshot_request());prey_screenshot_complete(id,1);assert(events==6);
}
'''
    path = tmp_path / "limit.c"
    path.write_text(fixture, encoding="utf-8")
    exe = tmp_path / "limit.exe"
    subprocess.run([zig, "cc", "-std=gnu11", str(path), "-o", str(exe)], check=True, capture_output=True)
    subprocess.run([str(exe)], check=True, capture_output=True)


def test_filename_uniqueness_and_sanitization(tmp_path):
    source = (ROOT / "android/app/ScreenshotCapture.java").read_text(encoding="utf-8")
    method = source.split('    static String filename(', 1)[1].split('    static boolean receive(', 1)[0]
    path = tmp_path / "NamingCheck.java"
    path.write_text('import java.text.SimpleDateFormat; import java.util.*; public class NamingCheck { static String filename(' + method + r'''
    public static void main(String[] args) {
        TimeZone.setDefault(TimeZone.getTimeZone("UTC"));
        String mc=filename("whiplash",0,1),base=filename("base",0,1);
        assert mc.equals("Prey_Mooncrash_19700101_000000_000_1.png");
        assert base.equals("Prey_Base_19700101_000000_000_1.png");
        assert !mc.equals(filename("whiplash",0,2));assert !mc.equals(filename("whiplash",1,1));
        assert filename("../../bad",0,-1).equals("Prey_Base_19700101_000000_000_4294967295.png");
    }}
''', encoding="utf-8")
    java = Path(os.environ.get("JAVA_HOME", "C:/Portable/jdk-24.0.1")) / "bin"
    subprocess.run([str(java / "javac.exe"), "-encoding", "UTF-8", "-d", str(tmp_path), str(path)], check=True, capture_output=True)
    subprocess.run([str(java / "java.exe"), "-ea", "-cp", str(tmp_path), "NamingCheck"], check=True, capture_output=True)
