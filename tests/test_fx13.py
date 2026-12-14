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
#define WORLD_HOLD 45u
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
static uint64_t now,ui_pause_until[6],ui_frame_serial;
static uint64_t touch_millis(void){return now;}
static int32_t ui_cursor_count=-1;
static int ui_world_hold=1,ui_play_seen=1,ui_modal,context;
static int prey_info_popups(void){return 0;}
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
  assert(android_mode()==1 && !android_modal());
  return 0;
 }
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
  prey_android_note_present();context=16;assert(android_mode()==0);
  context=0;assert(android_mode()==1);
  // A renewed heartbeat and another source keep the menu hidden after a frame.
  set(source,1);now+=1500;assert(android_mode()==0);
  set(source,1);prey_android_note_present();assert(android_mode()==0);
  set(source,0);assert(android_mode()==1);
 }
 set(0,1);set(5,1);now+=1500;assert(android_mode()==0);
 prey_android_note_present();assert(android_mode()==0); // source 5 is first observed expired now
 prey_android_note_present();assert(android_mode()==1);
 set(0,1);set(5,1);set(5,0);assert(android_mode()==0);set(0,0);assert(android_mode()==1);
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
 Fx13Camera(){Arrays.fill(customX,Float.NaN);Arrays.fill(customSize,Float.NaN);}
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
