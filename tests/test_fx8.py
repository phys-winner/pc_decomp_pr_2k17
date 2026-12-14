"""Execute ownership filters, protected choice delivery and synchronous DOWN routing."""
from pathlib import Path
import os
import re
import shutil
import subprocess

from test_fx2 import block, compile_run

ROOT = Path(__file__).resolve().parents[1]


def test_meaningful_physical_input_filters(tmp_path):
    app = (ROOT / 'android/app/app.c').read_text(encoding='utf-8')
    window = (ROOT / 'android/host/win64_window.c').read_text(encoding='utf-8')
    # Use the real Android enum values without requiring Android headers on the host.
    import sys
    sys.path.insert(0, str(ROOT / 'tools'))
    import build_android as build
    header = (build.clang_bin().parents[4] / 'toolchains/llvm/prebuilt/windows-x86_64/sysroot/usr/include/android/keycodes.h').read_text()
    enums = '\n'.join('#define %s %s' % pair for pair in re.findall(r'\b(AKEYCODE_\w+)\s*=\s*(\d+)', header)) + '\n'
    funcs = 'static int prey_qte_try_physical_input(void){return 1;}\n' + ''.join(block(app, name) for name in (
        'static int input_analog_owner(int device, int active, uint64_t now) {', 'static int input_game_key(', 'static int input_mouse_owner('))
    # The keyboard eligibility must agree with the host's actual translation map.
    funcs += block(window, 'static unsigned virtual_key(')
    compile_run(tmp_path, '#include <assert.h>\n#include <stdint.h>\n#include <math.h>\n' + enums + funcs + r'''
int main(void) {
 for(int key=0;key<400;++key) assert(input_game_key(key)==(virtual_key(key)!=0 && key!=AKEYCODE_F12));
 assert(!input_game_key(AKEYCODE_VOLUME_UP));assert(!input_game_key(AKEYCODE_VOLUME_MUTE));
 assert(!input_analog_owner(1,1,100));assert(!input_analog_owner(1,1,219));
 assert(input_analog_owner(1,1,220));assert(!input_analog_owner(1,0,221));
 assert(!input_analog_owner(1,1,300));assert(!input_analog_owner(1,0,301));
 assert(!input_analog_owner(1,1,500));assert(!input_analog_owner(2,1,620));
 assert(input_analog_owner(2,1,740));assert(!input_analog_owner(2,1,1000));
 assert(!input_analog_owner(0,1,1200));assert(!input_analog_owner(2,1,1201));
 assert(!input_analog_owner(-1,0,1320));assert(input_analog_owner(-1,0,1321));
 assert(!input_analog_owner(-1,0,1500)); /* held axis does not steal repeatedly */
 assert(!input_analog_owner(2,0,1501));assert(!input_analog_owner(-1,0,2000));
 assert(!input_mouse_owner(1,0,0,0,0,900,900,100)); /* passive hover enter */
 assert(!input_mouse_owner(1,0,1,0,0,900,900,101)); /* first absolute baseline */
 assert(!input_mouse_owner(1,0,1,0,0,901,900,102));
 assert(input_mouse_owner(1,0,1,0,0,904,900,103)); /* accumulated slow motion */
 assert(!input_mouse_owner(2,1,1,0,0,0,0,104)); /* capture/zero packet */
 assert(!input_mouse_owner(2,1,1,0,0,1,0,105));
 assert(input_mouse_owner(2,1,1,0,0,1,0,106));
 assert(!input_mouse_owner(2,1,1,0,0,0,0,107));
 assert(!input_mouse_owner(-1,1,1,1,1,100,100,108)); /* synthetic device */
 assert(input_mouse_owner(2,1,0,1,0,0,0,109)); /* deliberate click */
 assert(input_mouse_owner(2,0,0,0,1,0,0,110)); /* wheel */
 assert(!input_mouse_owner(2,1,1,0,0,NAN,INFINITY,111));
}
''')
    # Synthesized output, including gyro, never sets ownership.
    assert 'prey_qte_input_source' not in block(app, 'JNIEXPORT void JNICALL Java_com_prey_staticrecomp_GameActivity_submitInput(')
    native = block(app, 'static int32_t input(')
    assert native.index('AKEYCODE_VOLUME_UP') < native.index('input_game_key(keycode)')


def test_touch_contact_and_queued_confirmation_survive_takeover(tmp_path):
    bridge = (ROOT / 'android/host/prey_input_bridge.c').read_text(encoding='utf-8')
    registry = bridge[bridge.index('static PreyChoice choice_slots[3];'):bridge.index('JNIEXPORT jstring JNICALL Java_com_prey_staticrecomp_GameActivity_nativeChoiceState')]
    contact = block(bridge, 'JNIEXPORT void JNICALL Java_com_prey_staticrecomp_TouchControls_nativeContact(')
    compile_run(tmp_path, r'''
#include <assert.h>
#include <stdatomic.h>
#include <stddef.h>
#include <string.h>
''' + '#include "' + (ROOT / 'android/host/prey_choice.h').as_posix() + '"\n' + r'''
#define JNIEXPORT
#define JNICALL
typedef void JNIEnv;typedef void *jclass;typedef int jboolean;
static atomic_int qte_touch=1;
static int choice_mu, locked;
static uint64_t now=100;
static uint64_t split_millis(void){return now;}
static void pthread_mutex_lock(int *p){assert(!locked);locked=1;}
static void pthread_mutex_unlock(int *p){assert(locked);locked=0;}
''' + registry + contact + r'''
int main(void) {
 PreyChoice *s=&choice_slots[0];
 prey_choice_report(s,"1|endgame|2|A|B|0|src=0|id=11",now);
 choice_input_changed(0);assert(!atomic_load(&qte_touch));
 Java_com_prey_staticrecomp_TouchControls_nativeContact(0,0,1);
 assert(atomic_load(&qte_touch));
 for(int i=0;i<100;++i)choice_input_changed(0);
 assert(atomic_load(&qte_touch)); /* pad/mouse/keyboard cannot interrupt a finger */
 assert(prey_choice_enqueue(s,11,3,now));
 Java_com_prey_staticrecomp_TouchControls_nativeContact(0,0,0);
 choice_input_changed(0);assert(!atomic_load(&qte_touch));assert(s->used==1);
 assert(prey_choice_tagged(1048576+11*4+1)==3); /* pending Confirm still consumed */
 assert(!prey_choice_tagged(1048576+11*4+1));
 choice_input_changed(1);assert(prey_choice_enqueue(s,11,4,now));
 now+=1500;assert(!prey_choice_tagged(1048576+11*4+1));
}
''')


def test_down_refreshes_choice_before_gameplay_and_releases_contact(tmp_path):
    touch = (ROOT / 'android/app/TouchControls.java').read_text(encoding='utf-8')
    activity = (ROOT / 'android/app/GameActivity.java').read_text(encoding='utf-8')
    javac = shutil.which('javac') or r'C:\Portable\jdk-24.0.1\bin\javac.exe'
    methods = touch.split('    private boolean choosing;', 1)[1].split('    private void drawChoices(', 1)[0]
    source = r'''
class Base {public boolean onTouchEvent(MotionEvent e){return false;}}
class InputDevice {static final int SOURCE_TOUCHSCREEN=1;}
class MotionEvent {
 static final int ACTION_DOWN=0,ACTION_UP=1,ACTION_CANCEL=3;
 int action; MotionEvent(int a){action=a;}
 boolean isFromSource(int s){return true;}int getActionMasked(){return action;}int getActionIndex(){return 0;}
}
class GameActivity {
 static boolean owner;static int packed;static boolean confirm;
 static String nativeChoiceState(){return owner?"1|endgame|2|A|B|0|src=0|id=11":"0|";}
 static int nativeUiMode(){return 1;}
 static void nativeChoiceAction(int n,boolean c){packed=n;confirm=c;}
''' + block(activity, 'static boolean refreshTouchChoice(') + r'''
}
public class TouchControls extends Base {
 boolean choosing, output=true, contact, fail;
 int gameplayEvents, choiceEvents;
 void releaseInput(){}void updateGyro(){}void invalidate(){}
 int getWidth(){return 2400;}int getHeight(){return 1080;}
 void nativeContact(boolean active){contact=active;if(active)GameActivity.owner=true;}
 boolean routeTouchEvent(MotionEvent e){
  if(fail)throw new RuntimeException();
  if(choosing)++choiceEvents;else ++gameplayEvents;
  return true;
 }
''' + methods + block(touch, '@Override public boolean onTouchEvent(') + r'''
 public static void main(String[] args) {
  TouchControls t=new TouchControls();
  t.onTouchEvent(new MotionEvent(MotionEvent.ACTION_DOWN));
  if(!t.choosing||!t.contact||t.gameplayEvents!=0||t.choiceEvents!=1)throw new AssertionError();
  t.choiceTap(1);t.onTouchEvent(new MotionEvent(MotionEvent.ACTION_UP));
  if(t.contact||t.selectedChoice!=1)throw new AssertionError();
  t.onTouchEvent(new MotionEvent(MotionEvent.ACTION_DOWN));
  if(t.selectedChoice!=1)throw new AssertionError();
  t.choiceTap(1);if(!GameActivity.confirm)throw new AssertionError();
  t.fail=true;try{t.onTouchEvent(new MotionEvent(MotionEvent.ACTION_CANCEL));}catch(RuntimeException expected){}
  if(t.contact||t.gameplayEvents!=0)throw new AssertionError();
 }
}
'''
    src = tmp_path / 'TouchControls.java'
    src.write_text(source, encoding='utf-8')
    subprocess.run([javac, '--release', '8', '-d', str(tmp_path), str(src)], check=True, capture_output=True)
    java = str(Path(javac).with_name('java.exe' if os.name == 'nt' else 'java'))
    subprocess.run([java, '-cp', str(tmp_path), 'TouchControls'], check=True, capture_output=True)


def test_dialog_hide_and_unload_revoke_pointer_source():
    from tools.gfx_rules import RULES
    for source, movie in ((1, 'danielle_dialog.GFX'), (2, 'danielle_dialog_ingame.gfx')):
        rules = RULES[movie]
        init = next(new[len(old):] for _, old, new in rules if 'tick.onUnload = function()' in new)
        hides = [next(new[len(old):] for _, old, new in rules if old == 'function ' + name + '()\n   {') for name in ('animateOff', 'onHide')]
        for hide in hides:
            script = r'''
const assert=require('node:assert/strict');let reports=[],tick;
const fscommand=(cmd,arg)=>reports.push([cmd,arg]);
const _root={getNextHighestDepth:()=>1,createEmptyMovieClip:()=>tick={}};
const owner={portSource:SOURCE,portId:11,portShown:true,portChoiceTick(){}};
''' .replace('SOURCE', str(source)) + '(function(){' + init + '}).call(owner);\n' + '(function(){' + hide + '}).call(owner);\n' + r'''
assert.equal(owner.portShown,false);
assert.deepEqual(reports[0],['portPauseMenu','0|'+(owner.portSource+2)]);
assert.deepEqual(reports[1],['portChoice','0|id=11']);
owner.portShown=true;reports=[];tick.onUnload();
assert.equal(owner.portShown,false);
assert.deepEqual(reports[0],['portPauseMenu','0|'+(owner.portSource+2)]);
assert.deepEqual(reports[1],['portChoice','0|id=11']);
'''
            subprocess.run(['node', '-'], input=script, text=True, check=True, capture_output=True)
