"""Shipping movie dependencies, stalled menu leases, and production touch geometry."""
import base64
from pathlib import Path
import re
import shutil
import subprocess
import zlib

import pytest

from test_fx2 import block, compile_run
from tools import gfx_mods as gfx

ROOT = Path(__file__).resolve().parents[1]


@pytest.mark.parametrize('edition', ['base', 'whiplash'])
def test_shipped_tutorial_dependencies_and_heartbeat(tmp_path, edition):
    folder = 'build/gfx' if edition == 'base' else 'build/whiplash-features/gfx-build'
    original = ROOT / folder / 'dump/danielle_tutoriallist.gfx'
    if not original.exists() or not gfx.FFDEC.exists():
        pytest.skip('private original TutorialList and FFDec required to decode shipping delta')
    table = ROOT / ('android/host/prey_gfx_mods.inc' if edition == 'base'
                    else 'android/host/prey_whiplash_gfx_mods.inc')
    row = next(line for line in table.read_text().splitlines() if '"danielle_tutoriallist.gfx"' in line)
    length, old_hash, result_length, result_hash, symbol = re.search(
        r'", (\d+)u, UINT64_C\(0x([a-f0-9]+)\), (\d+)u, UINT64_C\(0x([a-f0-9]+)\), &(gfx_delta_[a-f0-9]+)', row).groups()
    shared = (ROOT / 'android/host/prey_gfx_deltas.inc').read_text()
    packed = base64.b64decode(''.join(re.findall(r'^\s*"([A-Za-z0-9+/=]+)"', shared, re.M)))
    dictionary_size = int(re.search(r'gfx_delta_dictionary_compressed_size = (\d+)u', shared)[1])
    dictionary = zlib.decompress(packed[:dictionary_size])
    offset, size, raw_size = map(int, re.search(
        r'GfxDelta ' + symbol + r' = \{(\d+)u, (\d+)u, (\d+)u\}', shared).groups())
    decoder = zlib.decompressobj(zdict=dictionary)
    stream = decoder.decompress(packed[offset:offset + size]) + decoder.flush()
    assert decoder.eof and len(stream) == raw_size
    source = original.read_bytes()
    assert len(source) == int(length) and gfx.fnv1a(source) == int(old_hash, 16)
    movie = gfx.decode_delta(source, stream, int(result_length))
    assert gfx.fnv1a(movie) == int(result_hash, 16)
    patched = tmp_path / 'tutorial.gfx'
    patched.write_bytes(movie)
    export = tmp_path / 'decoded'
    subprocess.run([gfx.JAVA, '-jar', str(gfx.FFDEC), '-export', 'script', str(export), str(patched)],
                   check=True, capture_output=True, timeout=180)
    scripts = {str(p.relative_to(export)): p.read_text(encoding='utf-8') for p in export.rglob('*.as')}
    frame = next(s for s in scripts.values() if 'portPauseTick.onEnterFrame' in s)
    tick = block(frame, 'portPauseTick.onEnterFrame = function') + ';'
    unload = block(frame, 'portPauseTick.onUnload = function') + ';'
    prompt = next(s for p, s in scripts.items() if p.endswith('PromptFormat.as'))
    for helper in re.findall(r'PromptFormat\.(port\w+)\(', tick):
        assert re.search(r'function\s+' + helper + r'\(', prompt), (edition, helper)
    for helper in re.findall(r'(?<![.\w])(port\w+)\(', tick):
        assert any(re.search(r'function\s+' + helper + r'\(', s) for s in scripts.values()), helper
    # Execute decoded AS2's JS-compatible callback without supplying any port helpers.
    node = r'''
const assert = require('node:assert/strict');
let events=[];
const fscommand=(a,b)=>events.push([a,b]);
const _root={_visible:true,_alpha:100,list:{isOpenBool:true}};
const parent={_visible:true,_alpha:100,_parent:_root};
_root.master_mc={_visible:true,_alpha:100,_parent:parent};
const portPauseTick={};
''' + tick + unload + r'''
function poll(expected){events=[];portPauseTick.onEnterFrame();assert.deepEqual(events,[['portPauseMenu',expected]]);}
for(let i=0;i<2400;i++)poll('1|5');
parent._visible=false;poll('0|5');parent._visible=true;
parent._alpha=0;poll('0|5');parent._alpha=100;
parent._parent=null;poll('0|5');parent._parent=_root;
_root._visible=false;poll('0|5');_root._visible=true;
_root.list.isOpenBool=false;poll('0|5');
events=[];portPauseTick.onUnload();assert.deepEqual(events,[['portPauseMenu','0|5']]);
'''
    subprocess.run(['node', '-'], input=node, text=True, encoding='utf-8', check=True, capture_output=True)


@pytest.mark.parametrize('host_query', [False, True])
def test_menu_timeout_waits_for_completed_frame(tmp_path, host_query):
    app = (ROOT / 'android/app/app.c').read_text(encoding='utf-8')
    funcs = ''.join(block(app, name) for name in (
        'void prey_android_note_present(', 'void prey_ui_frame_draws(',
        'void prey_touch_pause_menu(', 'void prey_touch_instructions_menu(',
        'static int touch_pause_menu(', 'static int touch_pause_frame_pending(',
        'int prey_ui_mode(', 'int prey_touch_is_modal(',
        'JNIEXPORT jint JNICALL Java_com_prey_staticrecomp_GameActivity_nativeUiMode(',
        'JNIEXPORT jboolean JNICALL Java_com_prey_staticrecomp_GameActivity_nativeTouchModal('))
    compile_run(tmp_path, r'''
#include <assert.h>
#include <stdint.h>
#include <stddef.h>
#include <limits.h>
#include <stdio.h>
#define FRAME_TIMES 304u
#define WORLD_DRAWS 120u
#define WORLD_KEEP_DRAWS 50u
#define WORLD_HOLD 45u
#define LOAD_CONFIRMED UINT32_MAX
#define CLOCK_MONOTONIC 1
struct timespec {uint64_t tv_sec, tv_nsec;};
static int clock_gettime(int clock, struct timespec *ts){ts->tv_sec=0;ts->tv_nsec=1;return 0;}
static uint32_t frame_times_us[FRAME_TIMES],ui_draws_logged;
static uint64_t frame_intervals,last_present_ns;
static void prey_port_world_frame(void){} static void prey_pt_world_frame(void){}
#define JNIEXPORT
#define JNICALL
typedef void JNIEnv; typedef void *jclass; typedef int jint,jboolean;
static void input_poll_ownership(void){}
static uint64_t now,ui_pause_until[6],ui_closing_until,ui_frame_serial,ui_confirmed_ends;
static uint64_t touch_millis(void){return now;}
static int32_t ui_cursor_count=-1;
static int ui_world_hold=1,ui_play_seen=1,ui_modal,context;static uint32_t ui_load;
static int prey_info_popups(void){return 0;}
static int reset_card;
static int prey_reset_card(void){return reset_card;}
static unsigned prey_any_key_prompts(void){return 0;}
static int touch_context(void){return context;}
''' + funcs + '\n#define HOST_QUERY ' + str(int(host_query)) + r'''
static int android_mode(void){return Java_com_prey_staticrecomp_GameActivity_nativeUiMode(NULL,NULL);}
static int android_modal(void){return Java_com_prey_staticrecomp_GameActivity_nativeTouchModal(NULL,NULL);}
static void set(int source,int active){
 if(source==5)prey_touch_instructions_menu(active);else prey_touch_pause_menu(source,active);
}
int main(void){
 if(HOST_QUERY){
  // Host queries between fence creation and the next JNI poll stay time-only.
  set(0,1);now+=1500;assert(android_modal());
  assert(ui_pause_until[0] & (UINT64_C(1)<<63));
  assert(prey_ui_mode()==1 && !prey_touch_is_modal());
  prey_ui_frame_draws(120);prey_android_note_present();
  assert(prey_ui_mode()==1 && !prey_touch_is_modal());
  assert(android_mode()==0 && android_modal());prey_android_note_present();
  assert(android_mode()==1 && !android_modal());
  return 0;
 }
 // A dark view (about 100 draws) keeps a world that is on; a loading screen ends it; only a full view starts it.
 for(int i=0;i<200;i++)prey_ui_frame_draws(102);
 assert(prey_ui_mode()==1);
 for(int i=0;i<44;i++)prey_ui_frame_draws(39);
 assert(prey_ui_mode()==1);prey_ui_frame_draws(39);assert(prey_ui_mode()==0);
 for(int i=0;i<200;i++)prey_ui_frame_draws(102);
 assert(prey_ui_mode()==0);prey_ui_frame_draws(120);assert(prey_ui_mode()==1);
 // Mooncrash's reset card draws like a dark view, but is a full-screen movie: no controls on it, back after it.
 reset_card=1;for(int i=0;i<200;i++){prey_ui_frame_draws(102);assert(prey_ui_mode()==0);}
 reset_card=0;assert(prey_ui_mode()==1);prey_ui_frame_draws(120);
 for(int source=0;source<6;source++){
  assert(android_mode()==1);set(source,1);assert(android_mode()==0);
  now+=1499;assert(android_mode()==0);now++;
  for(int poll=0;poll<100;poll++)assert(android_mode()==0 && android_modal());
  // Explicit clears bypass the timeout fence immediately, even during a stall.
  set(source,0);assert(android_mode()==1);
  set(source,1);now+=1500;assert(android_mode()==0);
  // Failed acquisition still calls frame_draws, but never note_present.
  uint64_t serial=ui_frame_serial;
  prey_ui_frame_draws(120);assert(ui_frame_serial==serial);
  assert(android_mode()==0 && android_modal());
  prey_android_note_present();
  if(source!=5){assert(android_mode()==0 && android_modal());prey_android_note_present();} // its fences span two
  context=16;assert(android_mode()==0);
  context=0;assert(android_mode()==1);
  // A renewed heartbeat and another source keep the menu hidden after a frame.
  set(source,1);now+=1500;assert(android_mode()==0);
  set(source,1);prey_android_note_present();assert(android_mode()==0);
  set(source,0);assert(android_mode()==1);
 }
 set(0,1);set(5,1);now+=1500;assert(android_mode()==0);
 prey_android_note_present();assert(android_mode()==0);
 prey_android_note_present();assert(android_mode()==0); // source 5 is first observed expired now
 prey_android_note_present();assert(android_mode()==1);
 set(0,1);set(5,1);set(5,0);assert(android_mode()==0);set(0,0);assert(android_mode()==1);
}
''')


def test_controls_stay_hidden_through_a_load(tmp_path):
    """The order of events after "Load Last Saved Game" is the one of the device logs."""
    app = (ROOT / 'android/app/app.c').read_text(encoding='utf-8')
    state = app[app.index('#define WORLD_DRAWS'):app.index('/* 1 play, 0 menu (pointer shown')]
    if 'prey_ui_load_started' not in state:  # the code before the fix: the assertions below must catch it
        state += 'void prey_ui_load_started(void){}\n'
    compile_run(tmp_path, r'''
#include <assert.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
static int32_t ui_cursor_count=-1;
static uint64_t ui_frame_serial;
static uint64_t touch_millis(void){return 0;}
#define CLOSING_FRAMES 30u
static int ui_modal,ui_play_seen,context;
static unsigned prompts;
static void prey_port_world_frame(void){} static void prey_pt_world_frame(void){}
static int touch_pause_menu(void){return 0;} static int prey_info_popups(void){return 0;}
static int prey_reset_card(void){return 0;} static unsigned prey_any_key_prompts(void){return prompts;}
static int touch_context(void){return context;}
''' + state + block(app, 'int prey_ui_mode(void)') + r'''
/* The mode is read at every frame, as on the device. */
static void frames(int n,uint32_t draws,int mode){for(int i=0;i<n;i++){prey_ui_frame_draws(draws);assert(prey_ui_mode()==mode);}}
static void tap_load(void){ui_cursor_count=-1;prey_ui_load_started();assert(prey_ui_mode()==0);}
int main(void){
 frames(100,590,1);
 for(int late=0;late<3;late++){                 /* frames of the old world still on their way */
  context=0;ui_cursor_count=0;frames(100,590,0); /* the death menu */
  tap_load();frames(late,590,0);frames(170,1,0); /* black picture; the old world's hold is 45 frames */
  context=4;frames(5,1083,0);                    /* the new world, cursor still hidden, a tutorial card up */
  ui_cursor_count=0;frames(14,1083,0);
  prompts=1;frames(300,1083,0);prompts=0;        /* "press any key" */
  ui_cursor_count=-1;frames(1,1083,1);           /* no delay after it */
  context=0;frames(100,102,1);                   /* a dark view keeps them */
  ui_cursor_count=0;frames(100,102,0);ui_cursor_count=-1;frames(100,102,1); /* and a menu closed in it gives them back */
 }
 /* The prompt with a dark first view behind it. */
 ui_cursor_count=0;frames(1,590,0);tap_load();frames(170,1,0);prompts=1;frames(3,130,0);frames(50,102,0);prompts=0;frames(1,102,1);
 /* A load without a prompt gives the controls back by itself; loading screens do not count. */
 tap_load();frames(2000,39,0);frames(59,1083,0);frames(1,1083,1);
 /* A second load while the first is still on. */
 tap_load();frames(100,1,0);frames(30,1083,0);tap_load();frames(59,1083,0);frames(1,1083,1);
}
''')


def test_controls_stay_hidden_behind_a_door(tmp_path):
    """Order and longest frame counts of 30 doors in the device logs; the dialog's commands go through the bridge."""
    app = (ROOT / 'android/app/app.c').read_text(encoding='utf-8')
    bridge = (ROOT / 'android/host/prey_input_bridge.c').read_text(encoding='utf-8')
    state = app[app.index('#define WORLD_DRAWS'):app.index('/* 1 play, 0 menu (pointer shown')]
    route = load = ''
    if 'prey_ui_dialog_confirmed' in bridge:  # without the fix the assertions below must catch it
        start = bridge.index('    static int dialog_confirmed')
        route = bridge[start:bridge.index('    if (!strcmp(cmd, "portChoice")) {', start)]
        load = 'if (!strcmp(cmd,"portLoad")) prey_ui_load_started();'
        assert block(bridge, 'else if (!strcmp(cmd,"portLoad")) {').count('prey_ui_load_started();') == 1
    else:
        state += 'static void ui_confirm_edge(void){}\n'
    edge = block(app, 'void prey_ui_cursor_count(')
    compile_run(tmp_path, r'''
#include <assert.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
static int32_t ui_cursor_count=-1;
static uint32_t ui_cursor_changes;
static uint64_t ui_frame_serial=1000;
static double now=100000,step=1000/60.0;
static uint64_t touch_millis(void){return (uint64_t)now;}
#define CLOSING_FRAMES 30u
static int ui_modal,ui_play_seen,context;
static unsigned prompts;
static void prey_port_world_frame(void){} static void prey_pt_world_frame(void){}
static void touch_pause_cursor(int hidden){(void)hidden;}
static int touch_pause_menu(void){return 0;} static int prey_info_popups(void){return 0;}
static int prey_reset_card(void){return 0;} static unsigned prey_any_key_prompts(void){return prompts;}
static int touch_context(void){return context;}
''' + state + edge + block(app, 'int prey_ui_mode(void)') + r'''
static void say(const char *cmd,const char *args){(void)cmd;(void)args;
''' + route + load + r'''
}
static void frames(int n,uint32_t draws,int mode){for(int i=0;i<n;i++){now+=step;prey_ui_frame_draws(draws);ui_frame_serial++;assert(mode==-2||prey_ui_mode()==mode);}}
static int source=3;                               /* 3: danielle_dialog.GFX, 4: the in-game dialog */
static int late;                                    /* frames from onHide to the cursor */
static void ask(const char *button){                 /* a dialog over the world, closed by a button */
 prey_ui_cursor_count(0);say("onShow","");frames(100,900,0);
 if(button)say("onButtonPress",button);
 /* Both movies are loaded and report on every frame; the one that closes does it last. */
 frames(45,900,0);say("portPauseMenu",source==3?"0|4":"0|3");say("portPauseMenu",source==3?"0|3":"0|4");say("onHide","");
 frames(late,900,0);prey_ui_cursor_count(-1);}
int main(void){
 frames(100,900,1);
 for(int again=0;again<3;again++){
  late=again*10;ask("0");frames(63,900,0);                         /* black, the old world still draws */
  say("portLoad","");frames(12,900,0);say("portLoad","");frames(28,900,0);
  frames(400,8,0);                                   /* the loading screen */
  frames(14,1083,0);prey_ui_cursor_count(0);frames(5,1083,0);
  prompts=1;frames(100,1083,0);prompts=0;prey_ui_cursor_count(-1);frames(200,1083,1);
 }
 late=0;
 /* A map change without a question. */
 say("portLoad","");frames(30,900,0);frames(400,8,0);frames(14,1083,0);prompts=1;frames(9,1083,0);prompts=0;frames(100,1083,1);
 /* Declined, or closed with the back key: no delay. */
 ask("1");frames(100,900,1);ask(NULL);frames(100,900,1);ask("-1");frames(100,900,1);
 /* Any frame rate, the slowest door of the logs (1.9 s), one present after a long gap, then the load. */
 for(int fps=20;fps<=120;fps+=20){
  step=1000.0/fps;ask("0");frames(fps*19/10,900,0);now+=2000;
  say("portLoad","");frames(28,900,0);frames(400,8,0);frames(14,1083,0);prompts=1;frames(9,1083,0);prompts=0;frames(9,1083,1);
  /* Confirmed, but no load follows: the controls come back by themselves after 2.5 s, in a dark view too. */
  for(int draws=102;draws<=900;draws+=798){ask("0");frames(fps*245/100,draws,0);frames(fps/10+1,draws,-2);frames(100,draws,1);}
  /* A menu opened during the hold does not keep the rest of it. */
  ask("0");frames(fps/4,900,0);prey_ui_cursor_count(0);frames(fps*3,900,0);prey_ui_cursor_count(-1);frames(100,900,1);
  /* The in-game dialog (repair) is no door. */
  source=4;ask("0");frames(100,900,1);source=3;
 }
 step=1000/60.0;
 /* The load begins before the cursor goes: its own count holds. */
 prey_ui_cursor_count(0);say("onShow","");frames(50,900,0);say("onButtonPress","0");frames(45,900,0);say("onHide","");say("portLoad","");
 prey_ui_cursor_count(-1);frames(400,8,0);frames(14,1083,0);prompts=1;frames(9,1083,0);prompts=0;frames(100,1083,1);
 /* The load fails or shows no prompt: the same. */
 ask("0");frames(20,900,0);say("portLoad","");frames(300,8,0);frames(59,900,0);frames(100,900,1);
 /* Confirmed inside another menu, which is closed later: no delay. */
 prey_ui_cursor_count(0);say("onShow","");frames(50,900,0);say("onButtonPress","0");frames(45,900,0);say("onHide","");
 frames(31,900,0);prey_ui_cursor_count(-1);frames(100,900,1);
}
''')


def test_reset_card_ends_with_the_frames_of_its_movie(tmp_path):
    bink = (ROOT / 'android/host/prey_bink.c').read_text(encoding='utf-8')
    compile_run(tmp_path, r'''
#include <assert.h>
#include <stdint.h>
#include <stdatomic.h>
static _Atomic uint64_t reset_frame_ns, launch_frame_ns;
static uint64_t now=UINT64_C(900000000000);
static uint64_t monotonic_ns(void){return now;}
''' + block(bink, 'int prey_reset_card(void)') + r'''
int main(void){
 assert(!prey_reset_card()); // no frame yet: an open handle alone hides nothing
 for(int i=0;i<135;i++){now+=33333333;atomic_store(&reset_frame_ns,now);assert(prey_reset_card());}
 now+=499999999;assert(prey_reset_card());now++;assert(!prey_reset_card());
 // The launch card holds until the loading screen has taken over, then ends by itself too.
 for(int i=0;i<135;i++){now+=33333333;atomic_store(&launch_frame_ns,now);assert(prey_reset_card());}
 now+=UINT64_C(3999999999);assert(prey_reset_card());now++;assert(!prey_reset_card());
}
''')


def test_simulation_cards_are_known_by_their_file_names(tmp_path):
    """From the open to the card's last frame, through the lookup that puts these functions before the lifted ones."""
    bink = (ROOT / 'android/host/prey_bink.c').read_text(encoding='utf-8')
    state = bink[bink.index('typedef struct MovieTrace {'):bink.index('int prey_bink_opening_neuromod(void)')]
    lookup = block(bink, 'void (*prey_bink_lookup(uint64_t target))(CPU *)').replace('gettid()', '0')
    compile_run(tmp_path, r'''
#include <assert.h>
#include <inttypes.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define strcasecmp _stricmp
#define pthread_mutex_t int
#define PTHREAD_MUTEX_INITIALIZER 0
#define pthread_t int
#define pthread_mutex_lock(m) ((void)(m))
#define pthread_mutex_unlock(m) ((void)(m))
#define pthread_self() 0
#define pthread_equal(a,b) ((a)==(b))
#define BINK_BASE UINT64_C(0x1B0000000)
#define BINK_SIZE UINT64_C(0x100000)
typedef struct {uint64_t rax,rcx,rdx,rsp;} CPU;
typedef struct {uint64_t va;void (*fn)(CPU*);} bink2w64_recomp_entry_t;
static const bink2w64_recomp_entry_t bink2w64_recomp_dispatch_table[1];
static const uint32_t bink2w64_recomp_dispatch_count=0;
static atomic_int state=3;
static int avtrace,verify_planes;
static uint64_t now=UINT64_C(900000000000),next_handle,lifted_open,lifted_frame,lifted_close;
static uint64_t monotonic_ns(void){return now;}
static uint32_t rd32(uint64_t a){return 0;}
static const char *movie_path(CPU *c){return (const char*)(uintptr_t)c->rcx;}
static const char *bink_error(void){return "none";}
static void prey_pt_world_label(const char *p){}
static void prey_waveout_trace_video(void){}
static void trace_planes(uint64_t h){}
enum MovieEvent {DECODE_FAILED,READ_FAILED,FRAME_COMPLETE,CLOSED};
static void trace_movie(uint64_t h,enum MovieEvent e){}
static void L_0001B0007660(CPU *c){lifted_open++;c->rax=next_handle;}
static void L_0001B0007D20(CPU *c){lifted_frame++;c->rcx=0;}   /* the lifted code keeps no argument register */
static void L_0001B0008D30(CPU *c){lifted_close++;}
static void decode_slice(CPU *c){} static void trace_decode_start(CPU *c){}
static void trace_async_wait(CPU *c){} static void movie_should_skip(CPU *c){}
''' + state + block(bink, 'int prey_reset_card(void)') + '\n' + block(bink, 'static void trace_open(CPU *c)') + '\n'
        + 'static int loads;void prey_ui_load_started(void){loads++;}\n'
        + block(bink, 'static void trace_frame_complete(CPU *c)') + '\n' + block(bink, 'static void trace_close(CPU *c)') + '\n' + lookup + r'''
static void call(uint64_t target,uint64_t rcx){CPU c={.rcx=rcx};prey_bink_lookup(target)(&c);}
static void open_movie(const char *path,uint64_t handle){next_handle=handle;call(UINT64_C(0x1B0007660),(uint64_t)(uintptr_t)path);}
static void frame(uint64_t handle){call(UINT64_C(0x1B0007D20),handle);}
static void close_movie(uint64_t handle){call(UINT64_C(0x1B0008D30),handle);}
int main(void){
 open_movie("GameSDK/Videos/shell_bg.bk2",0x1000);
 open_movie("GameSDK\\Videos\\Simulation_Reset.bk2",0x2000);
 open_movie("GameSDK/Videos/simulation_launch.bk2",0x3000);
 assert(lifted_open==3&&!prey_reset_card());               // opened long before they play
 frame(0x1000);assert(!prey_reset_card());                 // another movie
 frame(0x2000);assert(prey_reset_card());
 now+=499999999;assert(prey_reset_card());now++;assert(!prey_reset_card());
 frame(0x3000);now+=UINT64_C(3999999999);assert(prey_reset_card());now++;assert(!prey_reset_card());
 // The address of a closed card may come back as another movie's handle.
 close_movie(0x2000);close_movie(0x3000);assert(lifted_close==2);
 open_movie("GameSDK/Videos/other.bk2",0x2000);open_movie("GameSDK/Videos/other.bk2",0x3000);
 frame(0x2000);frame(0x3000);assert(lifted_frame==5&&!prey_reset_card());
 next_handle=0;open_movie("GameSDK/Videos/simulation_reset.bk2",0);frame(0);assert(!prey_reset_card()); // the open failed
 // The backdrop of the loading screen starts a load for the touch controls, and no other movie does.
 assert(loads==0);open_movie("GameSDK\\Videos\\Startup_Loop.bk2",0x4000);assert(loads==1);
 open_movie("GameSDK/Videos/startup_loop.bk2",0);assert(loads==2);
}
''')


def camera_java():
    controls = (ROOT / 'android/app/TouchControls.java').read_text(encoding='utf-8')
    # Compile the actual layout builder, visibility predicate, anchors, sizes and hit
    # routing. Stubs supply Android view dimensions and unrelated game services only.
    methods = '\n'.join(block(controls, name) for name in (
        'private void buildLayout(', 'private boolean visible(', 'private float buttonSize(',
        'private float stickRadius(', 'private float[] stickAnchor(', 'private int hit('))
    return r'''
package com.prey.staticrecomp;
import java.util.*;
class GameActivity {static boolean nativeTouchModal(){return false;}}
public class Fx13Camera {
 static final int STICK_FIXED=1,STICK_WASD=2;
 boolean layoutDirty=true,playing=true,wheelMode,editing,hacking,leftHanded,zeroG,dpadShown;
 int stickMode;float dp,scale=1,layoutScale,dpadCell,dpadX,dpadY,w,h;
 static class Safe {float left,top,right,bottom;} Safe safe=new Safe();
 boolean[] hidden=TouchLayout.HIDDEN.clone(),shown=new boolean[TouchLayout.COUNT];
 float[] customX=new float[TouchLayout.COUNT],customY=new float[TouchLayout.COUNT],customSize=new float[TouchLayout.COUNT],
 controlX=new float[TouchLayout.COUNT],controlY=new float[TouchLayout.COUNT],controlR=new float[TouchLayout.COUNT];
 ArrayList<float[]> occupied=new ArrayList<>();
 // The camera button is optional; these cases are about its place once the player shows it.
 Fx13Camera(){Arrays.fill(customX,Float.NaN);Arrays.fill(customSize,Float.NaN);hidden[TouchLayout.SCREENSHOT]=false;}
 float width(){return w-safe.left-safe.right;}float height(){return h-safe.top-safe.bottom;}
 float getWidth(){return w;}float getHeight(){return h;}
 static float clamp(float x,float a,float b){return Math.max(a,Math.min(b,x));}
 boolean specialVisible(){return true;}boolean actionAvailable(int a){return true;}
 int action(int c){return c==TouchLayout.STICK?0:1;}
 int wheelIndex(int c){return -1;}boolean available(int c){return true;}
 static int[] WHEEL_CAPS={};int hackIndex(int c){return -1;}
 void configureInput(){}
''' + methods + r'''
 static float[] rect(Fx13Camera v,int id){float x=v.controlX[id],y=v.controlY[id],r=v.controlR[id];return new float[]{x-r,y-r,x+r,y+r};}
 static void check(Fx13Camera v){
  v.buildLayout();int id=TouchLayout.SCREENSHOT;
  if(!v.shown[id])throw new AssertionError("camera missing");
  float[] camera=rect(v,id),at=v.stickAnchor();float r=v.stickRadius()*(v.stickMode==STICK_FIXED?1.25f:1);
  if(TouchLayout.overlaps(camera,new float[]{at[0]-r,at[1]-r,at[0]+r,at[1]+r},0))throw new AssertionError("stick overlap");
  for(int c=0;c<TouchLayout.COUNT;c++)if(c!=id&&v.shown[c]&&TouchLayout.overlaps(camera,rect(v,c),0))throw new AssertionError("button overlap "+c);
  if(TouchLayout.overlaps(camera,new float[]{v.safe.left,v.h*.76f,v.w-v.safe.right,v.h},0))throw new AssertionError("subtitle overlap");
 }
 public static void main(String[] args){
  int cases=0;
  for(float[] screen:new float[][]{{1920,1080,3.5f},{2780,1264,3.5f},{1920,1200,2},{2560,1600,2},{1600,1000,1.5f}})
   for(boolean hand:new boolean[]{false,true})for(boolean zg:new boolean[]{false,true})
    for(float inset:new float[]{0,24})for(float scale:new float[]{.75f,1}){
     Fx13Camera v=new Fx13Camera();v.w=screen[0];v.h=screen[1];v.dp=screen[2];v.leftHanded=hand;v.zeroG=zg;v.scale=scale;v.safe.left=inset;
     check(v);cases++;
     if(v.w==1920&&v.h==1080&&hand&&zg&&inset==0&&scale==1&&v.hit(1600,610)==TouchLayout.SCREENSHOT)throw new AssertionError("movement intercepted");
     // Stored camera coordinates bypass automatic reservations and stay authoritative.
     v.customX[TouchLayout.SCREENSHOT]=.5f;v.customY[TouchLayout.SCREENSHOT]=.5f;v.buildLayout();
     if(Math.abs(v.controlX[TouchLayout.SCREENSHOT]-(v.safe.left+v.width()*.5f))>.01f||Math.abs(v.controlY[TouchLayout.SCREENSHOT]-v.height()*.5f)>.01f)throw new AssertionError("custom moved");
    }
  String failures="";
  for(boolean hidden:new boolean[]{false,true}){
   try {
   Fx13Camera v=new Fx13Camera();v.w=1920;v.h=1080;v.dp=3.5f;
   v.leftHanded=true;v.zeroG=true;v.stickMode=STICK_FIXED;
   v.safe.left=hidden?0:24;v.hidden[TouchLayout.STICK]=hidden;
   v.buildLayout();cases++;
   float x=hidden?1600:1701,y=hidden?610:611;
   float[] at=v.stickAnchor();
   if(Math.hypot(x-at[0],y-at[1])>v.stickRadius()*1.25f)throw new AssertionError("repro outside fixed input");
   if(v.hit(x,y)!=-1)throw new AssertionError("fixed movement intercepted hidden="+hidden);
   check(v);
   v.customX[TouchLayout.SCREENSHOT]=.5f;v.customY[TouchLayout.SCREENSHOT]=.5f;v.buildLayout();
   if(Math.abs(v.controlX[TouchLayout.SCREENSHOT]-(v.safe.left+v.width()*.5f))>.01f||Math.abs(v.controlY[TouchLayout.SCREENSHOT]-v.height()*.5f)>.01f)throw new AssertionError("fixed custom moved");
   } catch(AssertionError e){failures+=e.getMessage()+"; ";}
  }
  if(!failures.isEmpty())throw new AssertionError(failures);
  System.out.println("CAMERA_LAYOUT_OK cases="+cases);
 }
}
'''


def run_camera(tmp_path, layout):
    javac = shutil.which('javac')
    if not javac:
        pytest.skip('javac unavailable: production Java anchor regression requires a JDK')
    source = tmp_path / 'Fx13Camera.java'
    source.write_text(camera_java(), encoding='utf-8')
    subprocess.run([javac, '--release', '8', '-d', str(tmp_path), str(layout), str(source)],
                   check=True, capture_output=True, text=True)
    java = str(Path(javac).with_name('java.exe' if Path(javac).suffix == '.exe' else 'java'))
    return subprocess.run([java, '-cp', str(tmp_path), 'com.prey.staticrecomp.Fx13Camera'], capture_output=True, text=True)


def test_production_camera_layout(tmp_path):
    result = run_camera(tmp_path, ROOT / 'android/app/TouchLayout.java')
    assert result.returncode == 0, result.stderr


def test_camera_regression_rejects_pre_fx12(tmp_path):
    before = ROOT / 'build/ak/fx12/before/TouchLayout.java'
    if not before.exists():
        pytest.skip('private pre-fx12 snapshot unavailable')
    result = run_camera(tmp_path, before)
    assert result.returncode != 0 and 'subtitle overlap' in result.stderr, result.stderr
