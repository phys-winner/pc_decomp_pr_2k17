"""Round-8 input, edition handoff and freeze/fault regressions; no device/build writes."""
from pathlib import Path
import json
import os
import re
import shutil
import subprocess

import pytest
from test_fx2 import block, compile_run

ROOT = Path(__file__).resolve().parents[1]
REPO = Path(os.environ.get('PREY_FX10I_REPO', ROOT))


def read(name):
    p = ROOT / name
    return (p if p.exists() else REPO / name).read_text(encoding='utf-8')


def java_run(tmp_path, text, name='Check'):
    javac = shutil.which('javac')
    if not javac:
        pytest.skip('JDK unavailable')
    src = tmp_path / (name + '.java')
    src.write_text(text, encoding='utf-8')
    p = subprocess.run([javac, '--release', '8', '-encoding', 'UTF-8', '-d', str(tmp_path), str(src)], capture_output=True, text=True)
    assert p.returncode == 0, p.stderr
    java = str(Path(javac).with_name('java.exe' if os.name == 'nt' else 'java'))
    p = subprocess.run([java, '-ea', '-cp', str(tmp_path), name], capture_output=True, text=True, timeout=15)
    assert p.returncode == 0, p.stderr


def linux_run(tmp_path, text, cpp=False):
    """Use an ephemeral Linux temp directory, matching the stall1 host checks."""
    if os.name == 'nt' and not shutil.which('wsl'):
        pytest.skip('WSL unavailable')
    runner = r'''
import json,pathlib,subprocess,sys,tempfile
d=json.load(sys.stdin)
with tempfile.TemporaryDirectory(prefix='prey-fx10i-') as tmp:
    src=pathlib.Path(tmp)/('check.cpp' if d['cpp'] else 'check.c');src.write_text(d['source'])
    exe=str(pathlib.Path(tmp)/'check')
    cmd=['c++' if d['cpp'] else 'cc','-std=c++17' if d['cpp'] else '-std=c11','-O2','-Wall','-Wextra','-Wno-unused-parameter',str(src),'-pthread','-o',exe]
    p=subprocess.run(cmd,capture_output=True,text=True)
    out=dict(compile=p.returncode,diagnostics=p.stdout+p.stderr)
    if p.returncode==0:
        p=subprocess.run([exe],cwd=tmp,capture_output=True,text=True,timeout=10)
        out.update(run=p.returncode,stdout=p.stdout,stderr=p.stderr)
    print(json.dumps(out))
'''
    command = ['wsl', '--cd', '/', '--exec', 'python3', '-c', runner] if os.name == 'nt' else ['python3', '-c', runner]
    p = subprocess.run(command, input=json.dumps(dict(source=text, cpp=cpp)), capture_output=True, text=True, timeout=45)
    assert p.returncode == 0, p.stderr
    result = json.loads(p.stdout)
    (tmp_path / 'linux-result.json').write_text(json.dumps(result, indent=2), encoding='utf-8')
    assert result['compile'] == 0, result['diagnostics']
    assert result['run'] == 0, result
    return result


def test_pad_lifecycle_and_blocked_held_axis(tmp_path):
    app = read('android/app/app.c')
    import sys
    sys.path.insert(0, str(REPO / 'tools'))
    import build_android as build
    header = (build.clang_bin().parents[4] / 'toolchains/llvm/prebuilt/windows-x86_64/sysroot/usr/include/android/keycodes.h').read_text()
    enums = '\n'.join('#define %s %s' % pair for pair in re.findall(r'\b(AKEYCODE_\w+)\s*=\s*(\d+)', header)) + '\n'
    axes = ['LTRIGGER', 'RTRIGGER', 'BRAKE', 'GAS', 'HAT_X', 'HAT_Y', 'X', 'Y', 'Z', 'RZ']
    enums += '\n'.join(f'#define AMOTION_EVENT_AXIS_{name} {i}' for i, name in enumerate(axes)) + '\n'
    code = r'''
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <math.h>
#define JNIEXPORT
#define JNICALL
typedef void JNIEnv;typedef void *jclass;typedef int jboolean;
typedef int pthread_mutex_t;
static int pad_mu,locked;
static void pthread_mutex_lock(int *p){assert(!locked);locked=1;}
static void pthread_mutex_unlock(int *p){assert(locked);locked=0;}
static uint16_t pad_buttons;
static int16_t pad_axes[4];static uint8_t pad_triggers[2];static int pad_physical;
static uint64_t now;static int allow_take=1,takes,enters,prompts;
static uint64_t touch_millis(void){return now;}
static int prey_qte_try_physical_input(void){assert(locked);if(!allow_take)return 0;++takes;return 1;}
static void prey_qte_input_source(int touch){assert(locked);if(!touch&&allow_take)++takes;}
static unsigned prey_any_key_prompts(void){return prompts;}
static int prey_android_key_pair(int key){++enters;return 1;}
#define AINPUT_SOURCE_GAMEPAD 0x401
#define AINPUT_SOURCE_JOYSTICK 0x1000010
#define AINPUT_EVENT_TYPE_KEY 1
#define AINPUT_EVENT_TYPE_MOTION 2
#define AKEY_EVENT_ACTION_DOWN 0
#define AKEY_EVENT_ACTION_UP 1
typedef struct {int source,type,key,action,repeat,device;float axes[10];} AInputEvent;
static int AInputEvent_getSource(AInputEvent *e){return e->source;}
static int AInputEvent_getType(AInputEvent *e){return e->type;}
static int AInputEvent_getDeviceId(AInputEvent *e){return e->device;}
static int AKeyEvent_getKeyCode(AInputEvent *e){return e->key;}
static int AKeyEvent_getAction(AInputEvent *e){return e->action;}
static int AKeyEvent_getRepeatCount(AInputEvent *e){return e->repeat;}
static float AMotionEvent_getAxisValue(AInputEvent *e,int axis,int pointer){return e->axes[axis];}
static int input_analog_owner(int device,int active,uint64_t now);
typedef struct app_context app_context;
static app_context *pad_restore_host;
static void pad_note_restore(app_context *c){(void)c;}
'''
    code += enums
    start = app.index('static int title_a_held, pad_focused')
    end = app.index('JNIEXPORT void JNICALL Java_com_prey_staticrecomp_GameActivity_nativeHackPadDisconnected', start)
    code += app[start:end]
    code += block(app, 'JNIEXPORT void JNICALL Java_com_prey_staticrecomp_GameActivity_nativeHackPadDisconnected(')
    code += ''.join(block(app, name) for name in ('static int pad_source(', 'static uint16_t pad_button(', 'static int16_t pad_stick(',
        'static int input_analog_owner(int device, int active, uint64_t now) {', 'static void input_poll_ownership(void) {',
        'static int pad_axis_significant(', 'static int pad_event('))
    code += r'''
static void foreground(void){pad_lifecycle(1,1);Java_com_prey_staticrecomp_GameActivity_nativePadFocus(0,0,1);}
static void zero(void){assert(!pad_buttons&&!pad_axes[0]&&!pad_axes[1]&&!pad_axes[2]&&!pad_axes[3]&&!pad_triggers[0]&&!pad_triggers[1]&&!title_a_held);}
int main(void){
 AInputEvent key={.source=AINPUT_SOURCE_GAMEPAD,.type=AINPUT_EVENT_TYPE_KEY,.key=AKEYCODE_BUTTON_B,.device=7};
 assert(pad_event(&key));zero();assert(!pad_physical&&!takes);
 foreground();assert(pad_event(&key));assert(pad_buttons);
 pad_lifecycle(0,-1);zero();key.key=AKEYCODE_BUTTON_R2;pad_event(&key);zero();
 pad_lifecycle(1,-1);key.key=AKEYCODE_BUTTON_B;key.action=1;pad_event(&key);zero();
 AInputEvent axis={.source=AINPUT_SOURCE_JOYSTICK,.type=AINPUT_EVENT_TYPE_MOTION,.device=7};
 axis.axes[AMOTION_EVENT_AXIS_X]=.9f;axis.axes[AMOTION_EVENT_AXIS_LTRIGGER]=.7f;
 now=100;pad_event(&axis);assert(pad_axes[0]&&pad_triggers[0]);
 Java_com_prey_staticrecomp_GameActivity_nativePadFocus(0,0,0);zero();
 now=300;input_poll_ownership();pad_event(&axis);zero();
 foreground();pad_lifecycle(-1,0);zero();now=500;pad_event(&axis);input_poll_ownership();zero();
 foreground();prompts=1;key.key=AKEYCODE_BUTTON_A;key.action=0;pad_event(&key);assert(title_a_held&&enters==1);
 Java_com_prey_staticrecomp_GameActivity_nativeHackPadDisconnected(0,0);zero();assert(!pad_physical);
 key.action=1;pad_event(&key);assert(!title_a_held);key.action=0;pad_event(&key);assert(enters==2);
 pad_lifecycle(0,-1);foreground();prompts=0;takes=0;allow_take=0;
 now=1000;pad_event(&axis);now=1120;input_poll_ownership();assert(takes==0);
 now=1200;input_poll_ownership();assert(takes==0);
 allow_take=1;now=1201;input_poll_ownership();assert(takes==1);
 now=1500;input_poll_ownership();pad_event(&axis);assert(takes==1);
 axis.axes[AMOTION_EVENT_AXIS_X]=axis.axes[AMOTION_EVENT_AXIS_LTRIGGER]=0;pad_event(&axis);
 now=1600;axis.axes[AMOTION_EVENT_AXIS_X]=1;pad_event(&axis);now=1720;input_poll_ownership();assert(takes==2);
 pad_lifecycle(0,-1);foreground();now=2000;input_poll_ownership();assert(takes==2);
}
'''
    compile_run(tmp_path, code)


def test_choice_canceled_pointer_never_confirms(tmp_path):
    touch = read('android/app/TouchControls.java')
    branch = block(block(touch, 'private boolean routeTouchEvent('), 'if (choosing && !editing) {')
    java_run(tmp_path, r'''
class MotionEvent {
 static final int ACTION_DOWN=0,ACTION_UP=1,ACTION_MOVE=2,ACTION_POINTER_DOWN=5,ACTION_POINTER_UP=6,FLAG_CANCELED=32;
 int action,id,flags;float x=5,y=5;
 MotionEvent(int a,int i,int f){action=a;id=i;flags=f;}
 float getX(int i){return x;}float getY(int i){return y;}
 int getPointerId(int i){return id;}int findPointerIndex(int i){return i==id?0:-1;}int getFlags(){return flags;}
}
public class Check {
 boolean choosing=true,editing=false;int choicePointer=-1,choiceTarget,taps;float choiceX,choiceY,dp=1;
 int choiceHit(float x,float y){return 9;}void choiceTap(int target){if(target==9)++taps;}
 boolean route(MotionEvent event){int action=event.action,index=0;
''' + branch + r'''
 return false;
 }
 public static void main(String[] args){
  Check c=new Check();c.route(new MotionEvent(0,7,0));
  c.route(new MotionEvent(6,7,32));assert c.taps==0&&c.choicePointer==-1&&c.choiceTarget==0;
  c.route(new MotionEvent(5,8,0));c.route(new MotionEvent(6,9,32));assert c.choicePointer==8;
  c.route(new MotionEvent(6,8,0));assert c.taps==1&&c.choicePointer==-1&&c.choiceTarget==0;
  c.route(new MotionEvent(5,10,0));c.route(new MotionEvent(1,10,0));assert c.taps==2;
 }
}
''')


def test_mouse_sources_keep_other_buttons_and_release_once(tmp_path):
    window = read('android/host/win64_window.c')
    # Execute the real button-combination code and touch edge emitter, plus
    # each relative/absolute consumer's exact source mapping.
    relative = window.split('        unsigned before=mouse_buttons;\n',1)[1].split('        if ((wanted & ~before)',1)[0]
    absolute = block(window, 'if(mouse){\n                static unsigned bar_buttons;')
    code = r'''
#include <assert.h>
#include <stdint.h>
#include <stddef.h>
#define AINPUT_SOURCE_TOUCHSCREEN 0x1002
#define AMOTION_EVENT_ACTION_CANCEL 3
#define AMOTION_EVENT_BUTTON_PRIMARY 1
#define AMOTION_EVENT_BUTTON_SECONDARY 2
#define AMOTION_EVENT_BUTTON_TERTIARY 4
#define WM_LBUTTONDOWN 1
#define WM_RBUTTONDOWN 2
#define WM_MBUTTONDOWN 3
#define WM_LBUTTONUP 4
#define WM_RBUTTONUP 5
#define WM_MBUTTONUP 6
typedef int guest_window;
static unsigned mouse_buttons,physical_mouse_buttons,overlay_mouse_buttons,gesture_mouse_buttons;
static unsigned async_keys[256],async_pressed[256],presses,releases;
static void push_edge_locked(int device,unsigned offset,unsigned data,uint32_t time){if(data)++presses;else ++releases;}
static void touch_message_trace(unsigned msg,int32_t x,int32_t y,uint32_t time){}
static uint64_t point_parameter(int32_t x,int32_t y){return 0;}
static void event_locked(guest_window *w,unsigned msg,unsigned buttons,uint64_t p,uint32_t time){}
'''
    code += block(window, 'static uint32_t source_buttons(') + block(window, 'static void touch_button_locked(')
    code += r'''
typedef struct {unsigned source,buttons;} Event;
static void relative(Event *event){
''' + relative + r'''
mouse_buttons=wanted;
}
static int inside=1;
static void absolute(unsigned buttons,unsigned action){int mouse=1;Event e={0,buttons};Event *event=&e;unsigned before=mouse_buttons,after=before;
''' + absolute + r'''
mouse_buttons=after;
}
int main(void){
 Event physical={0x20004,1},gyro={AINPUT_SOURCE_TOUCHSCREEN,0},touch={AINPUT_SOURCE_TOUCHSCREEN,2};
 relative(&physical);assert(mouse_buttons==1);relative(&gyro);assert(mouse_buttons==1);
 relative(&touch);assert(mouse_buttons==3);physical.buttons=0;relative(&physical);assert(mouse_buttons==2);
 absolute(0,0);assert(mouse_buttons==2);absolute(4,0);assert(mouse_buttons==18);
 touch.buttons=0;relative(&touch);assert(mouse_buttons==16);absolute(0,3);assert(!mouse_buttons);
 guest_window w=0;touch_button_locked(&w,1,1,0,0,0);assert(mouse_buttons==1&&presses==1);
 physical.buttons=1;relative(&physical);touch_button_locked(&w,1,0,0,0,0);assert(mouse_buttons==1&&releases==0);
 touch_button_locked(&w,2,1,0,0,0);assert(mouse_buttons==3&&presses==2);
 physical.buttons=0;relative(&physical);assert(mouse_buttons==2);touch_button_locked(&w,2,0,0,0,0);assert(!mouse_buttons&&releases==1);
 /* A button pressed on a black bar stays out of the game until released; one pressed in the picture is kept. */
 inside=0;absolute(1,0);assert(!mouse_buttons);inside=1;absolute(1,2);assert(!mouse_buttons);
 absolute(3,2);assert(mouse_buttons==2);absolute(0,1);absolute(1,0);assert(mouse_buttons==1);
 inside=0;absolute(1,2);assert(mouse_buttons==1);absolute(0,1);assert(!mouse_buttons);
}
'''
    compile_run(tmp_path, code)
    cancel = block(window, 'static void cancel_input_locked(')
    assert 'physical_mouse_buttons=overlay_mouse_buttons=gesture_mouse_buttons=0' in cancel


def test_full_input_queue_preserves_releases_or_cancels(tmp_path):
    app = read('android/app/app.c')
    code = r'''
#include <assert.h>
#include <stdint.h>
#include <string.h>
#define EVENTS 256
#define FP_ANDROID_KEY 1
#define FP_ANDROID_RELATIVE 2
#define FP_ANDROID_MOTION 3
#define FP_ANDROID_CANCEL_INPUT 4
#define FP_ANDROID_FOCUS 5
#define AMOTION_EVENT_ACTION_MOVE 2
#define AMOTION_EVENT_ACTION_HOVER_MOVE 7
typedef struct {unsigned type,source,action,buttons,window_generation,keycode;int pointer_id;float x,y,scroll_x,scroll_y;uint64_t time_ns;} FrostpunkAndroidEvent;
typedef struct {int mutex,changed,head,count;uint64_t wake_sequence;unsigned generation;FrostpunkAndroidEvent events[EVENTS];} app_context;
static void pthread_mutex_lock(int *p){}static void pthread_mutex_unlock(int *p){}static void pthread_cond_broadcast(int *p){}
'''
    code += block(app, 'static int merge_motion(') + block(app, 'static void push(')
    code += r'''
static unsigned held;
static void consume(app_context *c){for(int i=0;i<c->count;++i){FrostpunkAndroidEvent *e=&c->events[(c->head+i)%EVENTS];
 if(e->type==FP_ANDROID_CANCEL_INPUT)held=0;
 if(e->type==FP_ANDROID_KEY){if(!e->action)held|=1;else held&=~1u;}
 if(e->type==FP_ANDROID_RELATIVE)held=(held&1)|(e->buttons<<1);
}c->count=0;}
int main(void){
 app_context c={.generation=9,.head=101};
 push(&c,(FrostpunkAndroidEvent){.type=FP_ANDROID_KEY});consume(&c);assert(held==1);
 for(int i=0;i<EVENTS;++i)push(&c,(FrostpunkAndroidEvent){.type=FP_ANDROID_RELATIVE,.source=2,.x=1});
 assert(c.count==EVENTS);push(&c,(FrostpunkAndroidEvent){.type=FP_ANDROID_KEY,.action=1});consume(&c);assert(!held);
 for(int i=0;i<EVENTS;++i)push(&c,(FrostpunkAndroidEvent){.type=FP_ANDROID_RELATIVE,.source=2,.x=1,.buttons=1});
 push(&c,(FrostpunkAndroidEvent){.type=FP_ANDROID_RELATIVE,.source=2,.x=2,.buttons=1});assert(c.count==EVENTS);
 assert(c.events[(c.head+c.count-1)%EVENTS].x==3);
 push(&c,(FrostpunkAndroidEvent){.type=FP_ANDROID_RELATIVE,.source=2,.buttons=0});consume(&c);assert(!held);
 for(int i=0;i<EVENTS;++i)push(&c,(FrostpunkAndroidEvent){.type=FP_ANDROID_KEY});
 push(&c,(FrostpunkAndroidEvent){.type=FP_ANDROID_KEY,.action=1});consume(&c);assert(!held);
 for(int i=0;i<EVENTS;++i)push(&c,(FrostpunkAndroidEvent){.type=FP_ANDROID_MOTION,.action=2,.source=3,.pointer_id=1,.x=i});
 push(&c,(FrostpunkAndroidEvent){.type=FP_ANDROID_MOTION,.action=2,.source=3,.pointer_id=1,.x=999});assert(c.count==EVENTS);
 assert(c.events[(c.head+c.count-1)%EVENTS].x==999);
 push(&c,(FrostpunkAndroidEvent){.type=FP_ANDROID_FOCUS});assert(c.count==2&&c.events[c.head].type==FP_ANDROID_CANCEL_INPUT);
}
'''
    compile_run(tmp_path, code)


def test_edition_cancel_wins_during_guard_and_accept_wins_before_quit(tmp_path):
    settings = read('android/host/prey_port_settings.c')
    code = r'''
#include <assert.h>
#include <stdint.h>
#include <stdatomic.h>
#include <stdio.h>
#define JNIEXPORT
#define JNICALL
typedef int jint,jboolean;typedef void JNIEnv;typedef void *jclass;typedef int CPU;
static atomic_int edition_quit_pending,edition_quit_result,edition_main_menu;
static int game_thread=1,pumping,guard_cancel,quit_cancel,no_level=1,valid_console=1,quits;
static struct {struct {uint64_t console;} addresses;} edition={{100}};
static void *prey_edition(void);
#define prey_edition() (&edition)
static int prey_ui_mode(void){return 0;}
static uint64_t rd64(uint64_t a){return 500;}
static int virtual_method(uint64_t a,int offset){return valid_console;}
JNIEXPORT jint JNICALL Java_com_prey_staticrecomp_GameActivity_nativeCancelEditionQuit(JNIEnv *,jclass);
static int edition_has_no_level(CPU *cpu){
 if(guard_cancel)assert(Java_com_prey_staticrecomp_GameActivity_nativeCancelEditionQuit(0,0)==-1);
 return no_level;
}
static void method(CPU *cpu,uint64_t c,int offset,const char *command,void *p){
 ++quits;if(quit_cancel)assert(Java_com_prey_staticrecomp_GameActivity_nativeCancelEditionQuit(0,0)==2);
}
'''
    code += ''.join(block(settings, decl) for decl in (
        'JNIEXPORT jint JNICALL Java_com_prey_staticrecomp_GameActivity_nativeCancelEditionQuit(',
        'JNIEXPORT jboolean JNICALL Java_com_prey_staticrecomp_GameActivity_nativeQuitForEdition(',
        'static void pump_edition_switch('))
    code += r'''
static void queue(void){atomic_store(&edition_main_menu,1);assert(Java_com_prey_staticrecomp_GameActivity_nativeQuitForEdition(0,0));}
int main(void){
 CPU cpu=0;queue();guard_cancel=1;pump_edition_switch(&cpu);assert(!quits&&atomic_load(&edition_quit_result)==-1);
 guard_cancel=0;queue();quit_cancel=1;pump_edition_switch(&cpu);assert(quits==1&&atomic_load(&edition_quit_result)==2);
 assert(Java_com_prey_staticrecomp_GameActivity_nativeCancelEditionQuit(0,0)==2);assert(quits==1);
 quit_cancel=0;queue();no_level=0;pump_edition_switch(&cpu);assert(quits==1&&atomic_load(&edition_quit_result)==-1);
 no_level=1;queue();valid_console=0;pump_edition_switch(&cpu);assert(quits==1&&atomic_load(&edition_quit_result)==-1);
 queue();assert(Java_com_prey_staticrecomp_GameActivity_nativeCancelEditionQuit(0,0)==-1);pump_edition_switch(&cpu);assert(quits==1);
}
'''
    compile_run(tmp_path, code)


def test_java_timeout_honors_native_winner_and_persisted_acceptance(tmp_path):
    activity = read('android/app/GameActivity.java')
    edition = read('android/launcher/android/src/port/launcher/EditionSwitch.java')
    result = block(edition, 'static void quitResult(').replace('Context c', 'Object c')
    java_run(tmp_path, r'''
import java.util.Properties;
class State {
 static Properties stored=new Properties();
 static String privateFolder(Object c){return "test";}static long getLong(Properties p,String k,int fallback){return Long.parseLong(p.getProperty(k,"0"));}
 static boolean update(String dir,String name,java.util.function.Consumer<Properties> fn){fn.accept(stored);return true;}
}
class Process {static int myPid(){return 42;}}
class android {static class os {static class Process {static int myPid(){return 42;}}}}
class Launch {
 static void editionQuitResult(Object c,boolean accepted){EditionSwitch.quitResult(c,accepted);}
}
class EditionSwitch {
 static final String FILE="test";static String identity(int pid){return "session";}
''' + result + r'''
}
public class Check {
 boolean editionSwitchPending=true;int result;int nativeCancelEditionQuit(){return result;}
''' + block(activity, 'private boolean cancelEditionQuit(') + r'''
 public static void main(String[] args){
  State.stored.setProperty("pid","42");State.stored.setProperty("identity","session");
  Check c=new Check();c.result=2;assert c.cancelEditionQuit();assert c.editionSwitchPending;
  EditionSwitch.quitResult(c,false);assert State.stored.getProperty("quit").equals("1");assert !State.stored.containsKey("cancelled");
  State.stored.remove("quit");c.result=-1;assert !c.cancelEditionQuit();assert !c.editionSwitchPending;
  assert State.stored.getProperty("cancelled").equals("1");assert !State.stored.containsKey("quit");
 }
}
''')


def test_watchdog_foreground_grace_and_async_flush(tmp_path):
    threads = read('android/host/win64_threads.c')
    playtest = read('android/host/prey_playtest.c')
    flush = block(playtest, 'void prey_pt_flush_stall(')
    compile_run(tmp_path, '#include <assert.h>\n#include <stdint.h>\n#include <stdatomic.h>\nstatic atomic_int stall_flush_requested;\n' +
        flush + block(threads, 'static int64_t stall_idle_ns(') + r'''
int main(void){
 const int64_t S=1000000000LL,last=10*S;
 assert(stall_idle_ns(200*S,last,0)==-1);
 assert(stall_idle_ns(200*S,0,190*S)==-1);
 assert(stall_idle_ns(200*S,last,200*S)==0);
 for(int i=0;i<3;++i){int64_t threshold=4*S<<i;assert(stall_idle_ns(last+threshold,last,1)==threshold);}
 assert(stall_idle_ns(216*S,last,200*S)==16*S);
 assert(stall_idle_ns(201*S,202*S,200*S)==0);
 for(int i=0;i<1000;++i)prey_pt_flush_stall();assert(atomic_exchange(&stall_flush_requested,0)==1);
}
''')
    watch = block(threads, 'static void *stall_watch(')
    assert watch.index('win64_threads_dump_guest(tag)') < watch.index('prey_pt_flush_stall()')
    assert not any(word in flush for word in ('pthread_mutex_', 'drain(', 'fflush', 'fprintf'))


def cpu_definition():
    return '''typedef struct {uint64_t rax,rcx,rdx,rbx,rsp,rbp,rsi,rdi,r8,r9,r10,r11,r12,r13,r14,r15,rip;} CPU;\n'''


def test_stall1_grid_evidence_retained_for_both_editions(tmp_path):
    fixture = read('tests/fx10i_stall_grid.c')
    cpu = read('native/runtime64/cpu64.h')
    types = cpu[cpu.index('typedef union {'):cpu.index('} CPU;') + len('} CPU;')]
    fixture = fixture.replace('#include "../native/runtime64/cpu64.h"', '#include <stdint.h>\n#include <stdlib.h>\n#include <string.h>\n' + types)
    fixture = fixture.replace('#include "../android/host/prey_stall_grid.inc"', read('android/host/prey_stall_grid.inc'))
    result = linux_run(tmp_path, fixture)
    assert result['stdout'] == 'STALL_DIAGNOSTIC_OK\n'
    rows = result['stderr']
    assert rows.count('cycle index=1 first=0 steps=2') == 12
    assert rows.count('invalid index=100 capacity=100') == 2
    assert rows.count('limit steps=64 next=65') == 2
    assert rows.count('test end steps=2 next=0') == 2
    assert rows.count('lock48=00010001') >= 4
    assert 'edition=base' in rows and 'edition=whiplash' in rows
    assert rows.count('head=1') == 6
    assert rows.count('using_register_world=') == 2
    assert rows.count('cell x=1 y=0 flat=1 region=0 slot=1') == 2


def test_dump_unpins_before_reads_walks_and_output(tmp_path):
    threads = read('android/host/win64_threads.c')
    code = r'''
#define _GNU_SOURCE
#include <assert.h>
#include <stdint.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
''' + cpu_definition() + r'''
typedef struct thread_state thread_state;
struct thread_state {thread_state *next;CPU *live;int tid,published,finishing;uint64_t stack_low,stack_bytes;char guest_name[256];};
static pthread_mutex_t threads_mutex=PTHREAD_MUTEX_INITIALIZER;
static thread_state *states;static int stall_detail,reads,walks,outputs,expected_busy;
static CPU live;static thread_state state;static uint64_t stack[512];
static void unlocked(void){assert(!pthread_mutex_trylock(&threads_mutex));pthread_mutex_unlock(&threads_mutex);}
static int output(FILE *f,const char *fmt,...){if(!expected_busy)unlocked();++outputs;return 0;}
static int stall_grid_read(uint64_t address,void *out,size_t bytes){
 unlocked();++reads;/* Simulate detach immediately after the registry unlock. */
 memset(&live,0,sizeof live);memset(&state,0,sizeof state);memcpy(out,(void *)(uintptr_t)address,bytes);return 1;
}
static void stall_grid_dump(const char *tag,int tid,const CPU *cpu){unlocked();++walks;assert(cpu->rip==0x180BBB713&&cpu->r14==0x1234);}
#define fprintf output
''' + block(threads, 'void win64_threads_dump_guest(') + r'''
static void setup(void){
 live=(CPU){.rip=0x180BBB713,.rsp=(uintptr_t)stack,.r14=0x1234};stack[0]=0x18067c210;
 state=(thread_state){.live=&live,.tid=7,.published=1,.stack_low=(uintptr_t)stack,.stack_bytes=sizeof stack};
 strcpy(state.guest_name,"Worker_0");states=&state;
}
int main(void){
 setup();win64_threads_dump_guest("stall1");assert(reads==1&&walks==0&&outputs==1);
 setup();stall_detail=1;win64_threads_dump_guest("stall2");assert(reads==2&&walks==1&&outputs==2);
 setup();pthread_mutex_lock(&threads_mutex);expected_busy=1;
 win64_threads_dump_guest("stall3");assert(reads==2&&walks==1&&outputs==3);
 pthread_mutex_unlock(&threads_mutex);
}
'''
    linux_run(tmp_path, code)


def test_guest_fault_exits_with_stderr_locked_and_invalid_stack(tmp_path):
    boot = read('android/host/bootstrap.c')
    code = r'''
#define _GNU_SOURCE
#include <assert.h>
#include <stdint.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdatomic.h>
#include <pthread.h>
#include <fcntl.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>
''' + cpu_definition() + r'''
static _Thread_local CPU *prey_cpu;static uintptr_t prey_native_base=0x1000;static int prey_fault_fd;
static atomic_int locked;
static void *hold(void *unused){flockfile(stderr);atomic_store(&locked,1);for(;;)pause();return 0;}
''' + block(boot, 'static void prey_fault_handler(') + r'''
int main(void){
 prey_fault_fd=open("guest.raw",O_RDWR|O_CREAT|O_TRUNC,0600);assert(prey_fault_fd>=0);
 pid_t child=fork();assert(child>=0);
 if(!child){pthread_t t;pthread_create(&t,0,hold,0);while(!atomic_load(&locked)){};
  CPU cpu={.rip=0x180BBB713,.rsp=UINT64_MAX,.r13=13,.rbp=14};prey_cpu=&cpu;
  siginfo_t info={0};info.si_code=SEGV_MAPERR;info.si_addr=(void *)0xdead;
  prey_fault_handler(SIGSEGV,&info,0);_Exit(99);
 }
 int status;assert(waitpid(child,&status,0)==child);assert(WIFEXITED(status)&&WEXITSTATUS(status)==71);
 uint64_t r[27];assert(lseek(prey_fault_fd,0,SEEK_SET)==0);assert(read(prey_fault_fd,r,sizeof r)==sizeof r);
 assert(r[0]==UINT64_C(0x31544c4659455250)&&r[1]==SIGSEGV&&r[3]==0xdead&&r[7]==0x1000&&r[9]==1);
 assert(r[10]==0x180BBB713&&r[15]==UINT64_MAX&&r[16]==14&&r[24]==13);close(prey_fault_fd);
}
'''
    linux_run(tmp_path, code)


def test_rdvk_fault_chains_original_context_without_stdio_or_unwind(tmp_path):
    stability = read('android/vulkan/lib/stability.cpp')
    code = r'''
#define _GNU_SOURCE
#include <cassert>
#include <cstdint>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <atomic>
#include <pthread.h>
#include <fcntl.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>
static std::atomic<bool> handling{false},marked{false},locked{false};
static struct sigaction previous[NSIG];static int fault_fd,level=1;static uintptr_t fault_base=0x2000;
static void write_crash_marker(){}
namespace prebuild_guard{static void crashed(int thread){assert(thread==int(syscall(SYS_gettid)));}}
static void *hold(void *){flockfile(stderr);locked.store(true);for(;;)pause();return nullptr;}
static void *original;
static void chained(int sig,siginfo_t *info,void *ctx){assert(sig==SIGBUS&&info->si_addr==(void *)0xbeef&&ctx==original);_Exit(42);}
''' + block(stability, 'void crash_mark(') + '\n' + block(stability, 'void on_fatal(') + r'''
int main(){
 fault_fd=open("rdvk.raw",O_RDWR|O_CREAT|O_TRUNC,0600);assert(fault_fd>=0);
 pid_t child=fork();assert(child>=0);
 if(!child){pthread_t t;pthread_create(&t,nullptr,hold,nullptr);while(!locked.load()){};
  previous[SIGBUS].sa_sigaction=chained;previous[SIGBUS].sa_flags=SA_SIGINFO;
  siginfo_t info{};info.si_code=BUS_ADRERR;info.si_addr=(void *)0xbeef;int ctx;original=&ctx;
  on_fatal(SIGBUS,&info,original);_Exit(99);
 }
 int status;assert(waitpid(child,&status,0)==child);assert(WIFEXITED(status)&&WEXITSTATUS(status)==42);
 uint64_t r[11];assert(lseek(fault_fd,0,SEEK_SET)==0);assert(read(fault_fd,r,sizeof r)==sizeof r);
 assert(r[0]==UINT64_C(0x31544c464b564452)&&r[1]==SIGBUS&&r[3]==0xbeef&&r[7]==0x2000&&r[9]==1);
 close(fault_fd);
}
'''
    linux_run(tmp_path, code, cpp=True)
    handler = block(stability, 'void crash_mark(') + block(stability, 'void on_fatal(')
    assert not any(name in handler for name in ('snprintf', 'fprintf', 'dladdr', '_Unwind', 'prctl'))
