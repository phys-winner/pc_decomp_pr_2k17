"""Run the actual split limiter, UI classification and mouse detection code."""
from pathlib import Path
import os
import shutil
import subprocess

import pytest
from test_fx2 import block, compile_run

ROOT = Path(__file__).resolve().parents[1]


def test_split_host_clock_coalesces_callbacks(tmp_path):
    text = (ROOT / 'android/host/prey_input_bridge.c').read_text()
    compile_run(tmp_path, r'''
#include <assert.h>
#include <stdint.h>
#include <stddef.h>
#include <string.h>
static uint64_t split_nav_at,split_error_at,split_end_at;
static int split_nav_seen,split_error_seen,split_end_event;
''' + block(text, 'static const char *split_sound(') + r'''
int main(void) {
  assert(split_sound("NavUp",0));
  for(int i=0;i<100;++i) assert(!split_sound("NavDown",20));
  assert(!split_sound("NavUp",159)); assert(split_sound("NavDown",160));
  assert(split_sound("ErrorPress",161));
  for(int i=162;i<561;++i) assert(!split_sound("Error",i));
  assert(split_sound("Error",561));
  assert(split_sound("ErrorPress",562)); /* independent physical press */
  assert(!split_sound("Error",562)); /* raw listener duplicate */
  assert(!strcmp(split_sound("Cancel",563),"Play_Transcribe_Cancel"));
  assert(!split_sound("Cancel",564));
  assert(!strcmp(split_sound("Select",565),"Play_Transcribe_Select"));
  assert(!split_sound("bad",1000));
}
''')


def test_pad_pause_and_save_override_hidden_cursor(tmp_path):
    text = (ROOT / 'android/app/app.c').read_text()
    funcs = ''.join(block(text, name) for name in [
        'void prey_touch_pause_menu(', 'static int touch_pause_menu(',
        'int prey_ui_mode(', 'int prey_touch_is_modal('])
    compile_run(tmp_path, r'''
#include <assert.h>
#include <stdint.h>
#include <limits.h>
static uint64_t now=100,ui_pause_until[5],ui_frame_serial;
static uint64_t touch_millis(void){return now;}
static int32_t ui_cursor_count=-1;
static uint32_t ui_world_hold=45;
static int ui_modal,ui_play_seen,context,info,prompts;
static int touch_context(void){return context;}
static int prey_info_popups(void){return info;}
static unsigned prey_any_key_prompts(void){return prompts;}
''' + funcs + r'''
int main(void) {
 assert(prey_ui_mode()==1); /* drawn world and hidden controller cursor */
 prey_touch_pause_menu(0,1); assert(prey_ui_mode()==0&&prey_touch_is_modal());
 prey_touch_pause_menu(1,1); prey_touch_pause_menu(0,0);
 assert(prey_ui_mode()==0); /* save replaces pause */
 prey_touch_pause_menu(2,0); assert(prey_ui_mode()==0); /* preloaded options */
 prey_touch_pause_menu(1,0); assert(prey_ui_mode()==1&&!prey_touch_is_modal());
 prey_touch_pause_menu(2,1); now+=1500;
 assert(prey_ui_mode()==1&&!prey_touch_is_modal()); /* expires even without presents */
 context=16; assert(prey_ui_mode()==0); context=0;
 ui_cursor_count=0; assert(prey_ui_mode()==0); /* keyboard menu still hides */
 ui_cursor_count=-1; assert(prey_ui_mode()==1); /* ordinary HUD stays play */
}
''')


def test_split_action_queue_bounds_and_expiry(tmp_path):
    text = (ROOT / 'android/host/prey_input_bridge.c').read_text()
    funcs = block(text,'JNIEXPORT jboolean JNICALL Java_com_prey_staticrecomp_GameActivity_nativeSplitAction(')
    funcs += block(text,'static unsigned split_action_pop(unsigned instance) {')
    funcs += block(text,'void prey_split_focus(')
    compile_run(tmp_path,r'''
#include <assert.h>
#include <stdint.h>
#define JNIEXPORT
#define JNICALL
#define atomic_load(p) (*(p))
#define atomic_store(p,v) (*(p)=(v))
typedef void JNIEnv; typedef void *jclass; typedef int jint,jboolean;
static uint64_t now=100,split_visible_until=550;
static uint64_t split_millis(void){return now;}
static int split_mu,locked;
static void pthread_mutex_lock(int *p){assert(!locked);locked=1;}
static void pthread_mutex_unlock(int *p){assert(locked);locked=0;}
static unsigned split_actions[32],split_read,split_write;
static unsigned split_instance=1;static int split_focused=1,room=1,keys;
static int prey_android_key_pair(int key){if(!room)return 0;++keys;return 1;}
static void press_key(int key){assert(0);}
''' + funcs + r'''
static void action(int a,int n,int r){Java_com_prey_staticrecomp_GameActivity_nativeSplitAction(0,0,a,n,r,split_instance);}
int main(void){
 action(1,1,0);action(2,100,1);action(4,1,0);
 assert(split_action_pop(1)==17);
 for(int i=0;i<100;i++)assert(split_action_pop(1)==26);
 assert(split_action_pop(1)==20);assert(!split_action_pop(1));
 action(0,1,0);action(1,101,0);assert(!split_action_pop(1));
 for(int i=0;i<33;i++)action(1,1,0);
 for(int i=0;i<32;i++)assert(split_action_pop(1)==17);
 assert(!split_action_pop(1));
 action(3,1,0);now=550;assert(!split_action_pop(1));
 /* Pop before the heartbeat preserves the same instance's Confirm. */
 split_visible_until=1000;assert(split_action_pop(1)==19);
 action(3,1,0);assert(!split_action_pop(2));
 room=0;assert(!split_action_pop(1));room=1;assert(split_action_pop(1)==19);
 action(3,1,0);prey_split_focus(0);split_visible_until=1000;
 assert(!split_action_pop(1));prey_split_focus(1);assert(!split_action_pop(1));
}
''')


def test_mouse_capture_source_transition(tmp_path):
    text = (ROOT / 'android/app/GameActivity.java').read_text()
    method = block(text, 'private static boolean mouseConnected(')
    update = block(text, 'private void updatePointerCapture(')
    javac = shutil.which('javac') or r'C:\Portable\jdk-24.0.1\bin\javac.exe'
    if not Path(javac).exists(): pytest.skip('JDK unavailable')
    stub = tmp_path / 'android/view/InputDevice.java'
    stub.parent.mkdir(parents=True)
    stub.write_text('''package android.view;
public class InputDevice {
 public static final int SOURCE_MOUSE=0x2002,SOURCE_MOUSE_RELATIVE=0x20004;
 public static int source=SOURCE_MOUSE; public static boolean connected=true;
 public static int[] getDeviceIds(){return connected?new int[]{1}:new int[]{};}
 public static InputDevice getDevice(int id){return new InputDevice();}
 public boolean isVirtual(){return false;}
 public boolean supportsSource(int mask){return (source&mask)==mask;}
}''', encoding='utf-8')
    src = tmp_path / 'Check.java'
    src.write_text('''public class Check {
 static class View {boolean captured;int requests,releases;
 boolean hasPointerCapture(){return captured;}
 void requestPointerCapture(){captured=true;requests++;}
 void releasePointerCapture(){captured=false;releases++;}}
 static class Log {static void i(String a,String b){}}
 View decor=new View(); boolean play=true,focus=true;
 boolean gameplay(){return play;} boolean hasWindowFocus(){return focus;}
 Check getWindow(){return this;} View getDecorView(){return decor;}
''' + method + update + '''
 public static void main(String[] args){
 Check c=new Check();c.updatePointerCapture();
 for(int i=0;i<20;i++){
 android.view.InputDevice.source=i%2==0?0x20004:0x2002;c.updatePointerCapture();}
 if(c.decor.requests!=1||c.decor.releases!=0)throw new AssertionError();
 c.play=false;c.updatePointerCapture();
 if(c.decor.captured||c.decor.releases!=1)throw new AssertionError();
 c.play=true;c.updatePointerCapture();c.focus=false;c.updatePointerCapture();
 if(c.decor.captured)throw new AssertionError();
 c.focus=true;android.view.InputDevice.connected=false;c.updatePointerCapture();
 if(c.decor.captured)throw new AssertionError();
 }}''', encoding='utf-8')
    subprocess.run([javac,'--release','8','-d',str(tmp_path),str(stub),str(src)], check=True, capture_output=True)
    java = str(Path(javac).with_name('java.exe' if os.name == 'nt' else 'java'))
    subprocess.run([java,'-cp',str(tmp_path),'Check'], check=True, capture_output=True)


def test_counter_contrast():
    import re
    from tools.gfx_rules import RULES
    applied='\n'.join(new for _,_,new in RULES['danielle_PDA.gfx'])
    foreground=int(re.search(r'field.textColor = (\d+);',applied)[1])
    background=int(re.search(r'field.backgroundColor = (\d+);',applied)[1])
    def luminance(rgb):
        channels = [(rgb >> shift & 255) / 255 for shift in (16,8,0)]
        return sum(w*(c/12.92 if c<=0.04045 else ((c+0.055)/1.055)**2.4)
                   for w,c in zip((0.2126,0.7152,0.0722),channels))
    light,dark=sorted((luminance(foreground),luminance(background)),reverse=True)
    assert (light+0.05)/(dark+0.05) >= 4.5


def test_split_focus_callback_flushes_before_hiding(tmp_path):
    text = (ROOT / 'android/app/GameActivity.java').read_text(encoding='utf-8')
    method = block(text, '@Override public void onWindowFocusChanged(')
    javac = shutil.which('javac') or r'C:\Portable\jdk-24.0.1\bin\javac.exe'
    if not Path(javac).exists(): pytest.skip('JDK unavailable')
    source = '''class Base {public void onWindowFocusChanged(boolean focused){}}
public class Check extends Base {
 boolean resumed=true;int queued=1;boolean focused=true,panel=true;
 class Touch {void focusChanged(boolean value){}}
 Touch touch=new Touch();
 void nativePadFocus(boolean value){}
 void nativeSplitFocus(boolean value){focused=value;if(!value)queued=0;}
 void showSplitControls(boolean value){if(queued!=0)throw new AssertionError();panel=value;}
 void updateMenuSensor(){}
''' + method + '''
 public static void main(String[] args){Check c=new Check();c.onWindowFocusChanged(false);
 if(c.focused||c.panel||c.queued!=0)throw new AssertionError();
 c.onWindowFocusChanged(true);if(!c.focused)throw new AssertionError();
 c.resumed=false;c.onWindowFocusChanged(true);if(c.focused)throw new AssertionError();}
}'''
    src=tmp_path/'Check.java';src.write_text(source,encoding='utf-8')
    subprocess.run([javac,'--release','8','-d',str(tmp_path),str(src)],check=True,capture_output=True)
    java=str(Path(javac).with_name('java.exe' if os.name=='nt' else 'java'))
    subprocess.run([java,'-cp',str(tmp_path),'Check'],check=True,capture_output=True)
    assert 'nativeSplitFocus(false);' in block(text,'@Override protected void onPause(')


def test_menu_movies_do_not_lease_when_preloaded():
    from tools.gfx_rules import RULES
    for source,movie in enumerate(('danielle_pausemenu.gfx','danielle_savegame.gfx','danielle_options.gfx')):
        heartbeat = next(new[len(old):] for _,old,new in RULES[movie]
                         if 'var portPauseTick =' in new)
        active = ['_root.pause.isOpenBool','_root.currentPage.isOpenBool','_root.portOptionsOpen'][source]
        script = '''const assert=require('node:assert/strict');let reports=[];
const _root={pause:{},currentPage:{},createEmptyMovieClip(){return {};},getNextHighestDepth(){return 1;}};
const code={HUD:{Common:{PromptFormat:{portShown:()=>true}}}};
const fscommand=(cmd,arg)=>reports.push([cmd,arg]);
''' + heartbeat + '''
portPauseTick.onEnterFrame();assert.equal(reports.at(-1)[1],'0|SOURCE');
ACTIVE=true;portPauseTick.onEnterFrame();assert.equal(reports.at(-1)[1],'1|SOURCE');
ACTIVE=false;portPauseTick.onEnterFrame();assert.equal(reports.at(-1)[1],'0|SOURCE');
ACTIVE=true;portPauseTick.onEnterFrame();portPauseTick.onUnload();assert.equal(reports.at(-1)[1],'0|SOURCE');
'''.replace('SOURCE',str(source)).replace('ACTIVE',active)
        r=subprocess.run(['node','-'],input=script,text=True,capture_output=True)
        assert r.returncode==0,r.stderr
