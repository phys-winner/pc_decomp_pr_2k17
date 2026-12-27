"""Replay shipped AS2 callbacks against native popup/lease state, including interruptions."""
import base64
import json
from pathlib import Path
import re
import subprocess
import zlib

import pytest

from test_fx2 import block, compile_run
from tools import gfx_mods as gfx

ROOT = Path(__file__).resolve().parents[1]
BEFORE = ROOT / 'build/ak/fx16/before'


def decode(folder, edition, movie, before=False):
    originals = 'build/gfx' if edition == 'base' else 'build/whiplash-features/gfx-build'
    original = ROOT / originals / 'dump' / movie
    tables = BEFORE if before else ROOT
    table = tables / ('android/host/prey_gfx_mods.inc' if edition == 'base'
                      else 'android/host/prey_whiplash_gfx_mods.inc')
    if not original.exists() or not gfx.FFDEC.exists() or not table.exists():
        pytest.skip('private originals, FFDec and requested descriptors required')
    row = next(s for s in table.read_text().splitlines() if '"' + movie + '"' in s)
    length, old_hash, result_length, result_hash, symbol = re.search(
        r'", (\d+)u, UINT64_C\(0x([a-f0-9]+)\), (\d+)u, UINT64_C\(0x([a-f0-9]+)\), &(gfx_delta_[a-f0-9]+)', row).groups()
    shared = (tables / 'android/host/prey_gfx_deltas.inc').read_text()
    packed = base64.b64decode(''.join(re.findall(r'^\s*"([A-Za-z0-9+/=]+)"', shared, re.M)))
    dictionary_size = int(re.search(r'gfx_delta_dictionary_compressed_size = (\d+)u', shared)[1])
    offset, size, raw_size = map(int, re.search(
        r'GfxDelta ' + symbol + r' = \{(\d+)u, (\d+)u, (\d+)u\}', shared).groups())
    decoder = zlib.decompressobj(zdict=zlib.decompress(packed[:dictionary_size]))
    stream = decoder.decompress(packed[offset:offset + size]) + decoder.flush()
    assert decoder.eof and len(stream) == raw_size
    source = original.read_bytes()
    assert len(source) == int(length) and gfx.fnv1a(source) == int(old_hash, 16)
    result = gfx.decode_delta(source, stream, int(result_length))
    assert gfx.fnv1a(result) == int(result_hash, 16)
    folder.mkdir(parents=True, exist_ok=True)
    target = folder / movie
    target.write_bytes(result)
    export = folder / 'decoded'
    subprocess.run([gfx.JAVA, '-jar', str(gfx.FFDEC), '-export', 'script', str(export), str(target)],
                   check=True, capture_output=True, timeout=180)
    return {str(p.relative_to(export)): p.read_text(encoding='utf-8') for p in export.rglob('*.as')}


@pytest.fixture(scope='module')
def movies(tmp_path_factory):
    cache = {}

    def get(edition, before):
        key = edition, before
        if key not in cache:
            folder = tmp_path_factory.mktemp('fx16-' + edition)
            cache[key] = [decode(folder / name, edition, name, before)
                          for name in ('danielle_tutoriallist.gfx', 'danielle_tutorial_card.gfx')]
        return cache[key]
    return get


def methods(source, owner, names):
    return '\n'.join(re.sub(r'^function (\w+)\(', owner + r'.\1 = function(',
                            block(source, 'function ' + name + '('), count=1) + ';' for name in names)


def callbacks(scripts, name):
    frame = next((s for s in scripts.values() if name + '.onEnterFrame' in s), '')
    if not frame:
        return ''  # ui28's card has no heartbeat or unload callback.
    return '\n'.join(block(frame, name + '.' + event + ' = function') + ';'
                     for event in ('onEnterFrame', 'onUnload'))


def replay(scripts, schedule):
    listing, card_scripts = scripts
    list_source = next(s for p, s in listing.items() if p.endswith('TutorialList.as'))
    card_source = next(s for p, s in card_scripts.items() if p.endswith('TutorialCard.as'))
    js = r'''
const assert=require('node:assert/strict');
let now=10,frame=0,trace=[];
const fscommand=(cmd,args='')=>trace.push([now,frame,cmd,String(args)]);
const Mouse={addListener(){},removeListener(){}};
const _com={greensock:{TweenMax:{fromTo(){},to(){}},easing:{Back:{easeOut:0}}}};
const sound={playSound(){},Cancel:0,Select:0};
const code={Shell:{Common:{SoundManager:sound}},PDA:{Common:{SoundManager:sound}},
 Util:{ForceFeedback:{playRumble(){},Select:0}}};
const iID=0,iText=1;
function tree(){
 const root={_visible:true,_alpha:100};
 root.master_mc={_visible:true,_alpha:100,_parent:root};
 return root;
}
const listMovie=(()=>{
 const _root=tree(),Loc={};
 _root.black_mc={};_root.black_grad_mc={};
 _root.list={disableButtons(){},updateItem(){},btnArray:[['card','text']],currentNum:0};
 const portPauseTick={};
''' + methods(list_source, '_root.list', ('openPage', 'exitPage', 'btnSelect', 'btnBack')) + callbacks(listing, 'portPauseTick') + r'''
 return {root:_root,list:_root.list,tick:()=>portPauseTick.onEnterFrame(),unload:()=>portPauseTick.onUnload()};
})();
const cardMovie=(()=>{
 const _root=tree();_root.testing=true;
 const Loc={_visible:false,_alpha:0,_parent:_root.master_mc,footer_mc:{help_txt:{}}};
 _root.master_mc.card_mc=Loc;
 const tween={pause(){},restart(){},reverse(){}};
 const card={openTween:{pause(){},restart(){Loc._visible=true;Loc._alpha=100;}},
  closeTween:{pause(){},restart(){card.closing=true;}},blackTween:tween,imageTween:tween};
 const portTutorialCardTick={onEnterFrame(){},onUnload(){}};
''' + methods(card_source, 'card', ('tutorialCardOpen', 'tutorialCardClose', 'closeEvent', 'onButtonPress')) + callbacks(card_scripts, 'portTutorialCardTick') + r'''
 return {root:_root,loc:Loc,card,tick:()=>portTutorialCardTick.onEnterFrame(),unload:()=>portTutorialCardTick.onUnload()};
})();
function check(shown){fscommand(shown===null?'#poll':'#check',shown?'1':'0');}
function step(ms=20,list=true,card=true,expected=false){
 now+=ms;frame++;
 if(list)listMovie.tick();if(card)cardMovie.tick();check(expected);
}
function select(){
 listMovie.list.openPage();listMovie.tick();check(false);
 listMovie.list.btnSelect();
 assert(trace.some(e=>e[2]==='ListSelect'));
 listMovie.list.exitPage();listMovie.root.master_mc._visible=false;
 cardMovie.card.tutorialCardOpen();cardMovie.tick();check(false);
}
''' + (r'''
cardMovie.root.testing=false;
cardMovie.card.openTween.restart=()=>{}; // actual alpha-zero opening state
''' if schedule == 'close_early' else '') + r'''
select();
''' + {
        'hidden': r'''
cardMovie.root.master_mc._visible=false;
for(let i=0;i<180;i++)step(20,true,true,i>=75);
''',
        'hidden_suspended': r'''
cardMovie.root.master_mc._visible=false;
for(let i=0;i<180;i++)step(20,true,false,i>=75);
''',
        'reset': r'''
fscommand('portLoad','');check(true);
for(let i=0;i<90;i++)step(20,true,true,true);
// A retained engine close after reset must not rearm the card either.
cardMovie.card.tutorialCardClose();check(true);
for(let i=0;i<90;i++)step(20,true,true,true);
cardMovie.card.tutorialCardOpen();step();
fscommand('portAttract','');check(true);
for(let i=0;i<90;i++)step(20,true,true,true);
// The list remains independently renewable after reset.
listMovie.root.master_mc._visible=true;listMovie.list.openPage();step(20,true,true);
''',
        'close_early': r'''
assert.equal(cardMovie.root.testing,false);
assert.equal(cardMovie.loc._alpha,0);assert.equal(cardMovie.loc._visible,false);
cardMovie.card.tutorialCardClose(); // engine callback, not debug pad handling
for(let i=0;i<50;i++)step(20,true,true,false);
cardMovie.card.closeEvent();check(true);
''',
        'interrupted': r'''
// No list openPage/back/unload: both normal completion and a load interruption.
for(let i=0;i<60;i++)step();
cardMovie.card.onButtonPress('xi_b');
for(let i=0;i<50;i++)step();
cardMovie.card.closeEvent();cardMovie.root.master_mc._visible=false;
for(let i=0;i<90;i++)step(20,true,false,i>=75?true:null);
cardMovie.card.tutorialCardOpen();cardMovie.root.master_mc._visible=true;step();
fscommand('portLoad','');cardMovie.root.master_mc._visible=false;
for(let i=0;i<90;i++)step(20,true,false,i>=75?true:null);
''',
        'suspended': r'''
// The list stops advancing; its timeout fence retires while the card presents.
for(let i=0;i<100;i++)step(20,false,true);
cardMovie.card.onButtonPress('xi_b');
assert(cardMovie.card.closing);
for(let i=0;i<50;i++){
 if(i===25){listMovie.unload();check(false);}
 step(20,false,true);
}
cardMovie.card.closeEvent();check(true);
''',
        'normal': r'''
for(let i=0;i<100;i++)step();
cardMovie.card.onButtonPress('xi_b');
for(let i=0;i<50;i++)step();
cardMovie.card.closeEvent();
listMovie.root.master_mc._visible=true;listMovie.list.openPage();step(20,true,false);
// Unload/clear of the card cannot clear the newly reopened list.
cardMovie.unload();check(false);
for(let i=0;i<100;i++)step(20,true,false);
listMovie.list.btnBack();listMovie.list.exitPage();check(true);
''',
        'unload': r'''
for(let i=0;i<100;i++)step();
// TutorialClose is skipped; unload must clear both popup and lease immediately.
cardMovie.unload();check(true);
assert(!trace.some(e=>e[2]==='TutorialClose'));
// The card's own visibility, not just its master's, gates renewals.
cardMovie.card.tutorialCardOpen();step();
cardMovie.loc._visible=false;fscommand('portLoad','');step(20,true,true,true);
''',
    }[schedule] + '\nprocess.stdout.write(JSON.stringify(trace));'
    result = subprocess.run(['node', '-'], input=js, capture_output=True, text=True, encoding='utf-8')
    assert result.returncode == 0, result.stderr
    return json.loads(result.stdout)


def native_replay(tmp_path, trace, before, ui29=False):
    source_root = ROOT / 'build/ak/fx17/before' if ui29 else BEFORE if before else ROOT
    app = (source_root / 'android/app/app.c').read_text(encoding='utf-8')
    bridge = (source_root / 'android/host/prey_input_bridge.c').read_text(encoding='utf-8')
    funcs = '\n'.join(block(app, name) for name in (
        'void prey_touch_pause_menu(', 'void prey_touch_instructions_menu(',
        'static int touch_pause_menu(', 'static int touch_pause_frame_pending(',
        'int prey_ui_mode(',
        'JNIEXPORT jint JNICALL Java_com_prey_staticrecomp_GameActivity_nativeUiMode('))
    route = block(bridge, 'if (!strcmp(cmd, "portPauseMenu")) {')
    if not before:
        route += '\n' + block(bridge, 'if (!strcmp(cmd, "portTutorialCardLease")) {')
    start = bridge.index('    int popup = !strcmp(cmd,"TutorialOpen")')
    end = bridge.index('    if (!strcmp(cmd,"portTouchContext")', start)
    popup = bridge[start:end]
    if not before:
        popup = block(bridge, 'if (!strcmp(cmd,"portTutorialCardClosed")') + '\n' + popup
        done = 'if (!strcmp(cmd,"TutorialCloseComplete")'
        if done in bridge:
            popup = block(bridge, done) + '\n' + popup
    rows = ',\n'.join('{%du,%du,%s,%s}' % (t, f, json.dumps(cmd), json.dumps(arg))
                     for t, f, cmd, arg in trace)
    freshness = 'tutorial_card_state' in bridge
    popup_query = block(bridge, 'int prey_info_popups(void)') if freshness else r'''
static int prey_info_popups(void){return atomic_load(&info_popups);}
'''
    compile_run(tmp_path, r'''
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <limits.h>
#include <stdatomic.h>
#define JNIEXPORT
#define JNICALL
typedef void JNIEnv;typedef void *jclass;typedef int jint;
static uint64_t now,ui_pause_until[6],ui_closing_until,ui_frame_serial;
static uint64_t touch_millis(void){return now;}
static int32_t ui_cursor_count=-1;
static int ui_world_hold=1,ui_play_seen=1,ui_modal;static uint32_t ui_load;
static atomic_int info_popups;
static atomic_int tutorial_card_state;
static atomic_uint_fast64_t tutorial_card_until,tutorial_card_fence;
static uint64_t split_millis(void){return now;}
static uint64_t prey_touch_present_serial(void){return ui_frame_serial;}
''' + popup_query + r'''
static int prey_reset_card(void){return 0;}
static unsigned prey_any_key_prompts(void){return 0;}
static int touch_context(void){return 0;}
static void input_poll_ownership(void){}
''' + funcs + r'''
static void dispatch(const char *cmd,const char *args){
 struct {uint64_t rax,rsp;} packet={0},*c=&packet;
''' + route + popup + r'''
}
static struct {uint64_t time,frame;const char *cmd,*arg;} events[]={
''' + rows + r'''
};
int main(void){
 for(unsigned i=0;i<sizeof events/sizeof events[0];i++){
  now=events[i].time;ui_frame_serial=events[i].frame;
  if(!strcmp(events[i].cmd,"#check")){
   int shown=Java_com_prey_staticrecomp_GameActivity_nativeUiMode(NULL,NULL)==1;
   if(shown!=(events[i].arg[0]=='1')){
    fprintf(stderr,"REPLAY_MISMATCH event=%u ms=%llu shown=%d expected=%s\n",i,
      (unsigned long long)now,shown,events[i].arg);return 1;
   }
  }else if(!strcmp(events[i].cmd,"#poll")){
   Java_com_prey_staticrecomp_GameActivity_nativeUiMode(NULL,NULL);
  }else dispatch(events[i].cmd,events[i].arg);
 }
}
''')


@pytest.mark.parametrize('edition', ['base', 'whiplash'])
@pytest.mark.parametrize('schedule', ['interrupted', 'suspended', 'normal', 'unload',
                                      'hidden', 'hidden_suspended', 'reset', 'close_early'])
def test_shipped_card_lease_schedules(tmp_path, movies, edition, schedule):
    native_replay(tmp_path, replay(movies(edition, False), schedule), False)


@pytest.mark.parametrize('edition', ['base', 'whiplash'])
@pytest.mark.parametrize('schedule', ['hidden', 'hidden_suspended', 'reset', 'close_early'])
def test_ui29_rejected_by_rev12_replays(tmp_path, movies, edition, schedule):
    if not (ROOT / 'build/ak/fx17/before/android/app/app.c').exists():
        pytest.skip('ui29 source snapshot required')
    with pytest.raises(AssertionError, match='REPLAY_MISMATCH'):
        native_replay(tmp_path, replay(movies(edition, False), schedule), False, ui29=True)


def test_popup_freshness_and_close_are_bounded_by_one_present(tmp_path):
    # Exact deadline/present boundaries, preserved opening fade, independent Note,
    # a duplicate close and positive hidden ticks cannot extend the close lease.
    trace = [
        [10, 40, 'TutorialOpen', ''],
        [10, 40, 'portTutorialCardLease', '0'],
        [1509, 40, '#check', '0'],
        [1510, 40, '#check', '0'],
        [3000, 40, '#check', '0'],
        [3001, 41, '#check', '1'],
        [3010, 41, 'NoteOpen', ''],
        [3010, 41, 'TutorialOpen', ''],
        [4510, 41, '#check', '0'],
        [4511, 42, '#check', '0'],
        [4512, 42, 'NoteClose', ''],
        [4512, 42, '#check', '1'],
        [5000, 42, 'TutorialOpen', ''],
        [5000, 42, 'TutorialClose', ''],
        [6000, 42, 'TutorialClose', ''],
        [6000, 42, 'portTutorialCardLease', '1'],
        [6499, 42, '#check', '0'],
        [6500, 42, '#check', '0'],
        [6501, 43, '#check', '1'],
        [6600, 43, 'portTutorialCardLease', '1'],
        [6600, 43, '#check', '1'],
    ]
    native_replay(tmp_path, trace, False)


def test_ready_room_card_ends_with_its_closing_tween(tmp_path):
    """Mooncrash's ready room sends TutorialCloseComplete; the lease ran on for another second."""
    native_replay(tmp_path, [
        [10, 40, 'TutorialOpen', ''],
        [5000, 200, 'TutorialClose', ''],
        [5400, 210, '#check', '0'],
        [5500, 212, 'TutorialOpen', ''],           # opened again: the old tween's end is not a close
        [5500, 212, 'TutorialCloseComplete', ''],
        [5510, 213, '#check', '0'],
        [6000, 220, 'TutorialClose', ''],
        [6500, 230, '#check', '0'],
        [6510, 230, 'TutorialCloseComplete', ''],
        [6530, 231, '#check', '1'],
    ], False)


@pytest.mark.parametrize('edition', ['base', 'whiplash'])
@pytest.mark.parametrize('schedule', ['interrupted', 'suspended'])
def test_ui28_rejected_by_interrupted_schedules(tmp_path, movies, edition, schedule):
    trace = replay(movies(edition, True), schedule)
    with pytest.raises(AssertionError, match='REPLAY_MISMATCH'):
        native_replay(tmp_path, trace, True)


def test_expiry_and_heartbeat_log_in_state_order(tmp_path):
    app = (ROOT / 'android/app/app.c').read_text(encoding='utf-8')
    funcs = '\n'.join(block(app, name) for name in (
        'void prey_touch_instructions_menu(', 'static int touch_pause_menu(',
        'static int touch_pause_frame_pending('))
    compile_run(tmp_path, r'''
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cstdarg>
#include <atomic>
#include <chrono>
#include <thread>
static uint64_t now,ui_pause_until[6],ui_closing_until,ui_frame_serial;
static uint64_t touch_millis(){return now;}
static std::atomic<bool> logging(false),attempt(false),renewed(false);
static std::atomic<int> sequence[8],count(0);
int lease_log(const char *format,...){
 char line[128];va_list args;va_start(args,format);
 vsnprintf(line,sizeof line,format,args);va_end(args);
 unsigned long long seq=0;char state[16];
 assert(sscanf(line,"PREY_UI_LEASE seq=%llu src=5 %15s",&seq,state)==2);
 assert(seq>0 && seq<8);
 if(!strcmp(state,"expired")){
  logging.store(true);
  auto limit=std::chrono::steady_clock::now()+std::chrono::seconds(5);
  while(!renewed.load()){
   assert(std::chrono::steady_clock::now()<limit);std::this_thread::yield();
  }
  sequence[seq]=2;
 }else{
  assert(!strcmp(state,"on"));sequence[seq]=1;
 }
 count++;
 return 0;
}
#define printf lease_log
''' + funcs + r'''
int main(){
 prey_touch_instructions_menu(1);now=1500;
 assert(touch_pause_frame_pending());ui_frame_serial++;
 std::thread expiry([]{assert(!touch_pause_frame_pending());});
 auto limit=std::chrono::steady_clock::now()+std::chrono::seconds(5);
 while(!logging.load()){
  assert(std::chrono::steady_clock::now()<limit);std::this_thread::yield();
 }
 std::thread heartbeat([]{attempt.store(true);prey_touch_instructions_menu(3);renewed.store(true);});
 expiry.join();heartbeat.join();
 assert(count==3 && sequence[1]==1 && sequence[2]==2 && sequence[3]==1);
 assert(touch_pause_menu());
 // A silent list clear must neither erase nor renew the card's deadline.
 uint64_t deadline=ui_pause_until[5];now++;
 prey_touch_instructions_menu(0);assert(ui_pause_until[5]==deadline && count==3);
 prey_touch_instructions_menu(3);assert(count==3);
}
''', cpp=True)


def test_hidden_list_cannot_clear_card_timeout_present_fence(tmp_path):
    app = (ROOT / 'android/app/app.c').read_text(encoding='utf-8')
    funcs = '\n'.join(block(app, name) for name in (
        'void prey_touch_instructions_menu(', 'static int touch_pause_menu(',
        'static int touch_pause_frame_pending('))
    compile_run(tmp_path, r'''
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
static uint64_t now,ui_pause_until[6],ui_closing_until,ui_frame_serial;
static uint64_t touch_millis(void){return now;}
''' + funcs + r'''
int main(void){
 prey_touch_instructions_menu(3);now=1500;
 prey_touch_instructions_menu(0);
 assert(!touch_pause_menu() && touch_pause_frame_pending());
 for(int i=0;i<100;i++){
  now++;prey_touch_instructions_menu(0);assert(touch_pause_frame_pending());
 }
 ui_frame_serial++;prey_touch_instructions_menu(0);
 assert(!touch_pause_frame_pending());
 for(int i=0;i<100;i++){
  prey_touch_instructions_menu(0);assert(!touch_pause_frame_pending());
 }
 // A fresh list round trip must not resurrect the card that already expired.
 prey_touch_instructions_menu(1);assert(touch_pause_menu());
 prey_touch_instructions_menu(0);assert(!touch_pause_frame_pending());
 // Card clear also preserves an expired list's fence until a present.
 prey_touch_instructions_menu(1);now+=1500;
 prey_touch_instructions_menu(2);assert(touch_pause_frame_pending());
 ui_frame_serial++;assert(!touch_pause_frame_pending());
}
''')


@pytest.mark.parametrize('reverse', [False, True])
@pytest.mark.parametrize('ui29', [False, True])
def test_renewal_preserves_other_movies_accepted_present(tmp_path, reverse, ui29):
    root = ROOT / 'build/ak/fx17/before' if ui29 else ROOT
    if not (root / 'android/app/app.c').exists():
        pytest.skip('ui29 source snapshot required')
    app = (root / 'android/app/app.c').read_text(encoding='utf-8')
    funcs = '\n'.join(block(app, name) for name in (
        'void prey_touch_instructions_menu(', 'static int touch_pause_menu(',
        'static int touch_pause_frame_pending('))
    source = r'''
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
static uint64_t now,ui_pause_until[6],ui_closing_until,ui_frame_serial=40;
static uint64_t touch_millis(void){return now;}
''' + funcs + '\n#define FIRST ' + str(2 if reverse else 0) + r'''
int main(void){
 prey_touch_instructions_menu(FIRST|1);now=1500;
 assert(touch_pause_frame_pending());
 now=1510;ui_frame_serial=41; // accepted present, no JNI retirement yet
 now=1520;prey_touch_instructions_menu((FIRST^2)|1);
 now=1530;prey_touch_instructions_menu(FIRST^2);
 now=1550;
 if(touch_pause_frame_pending()){
  fprintf(stderr,"DOUBLE_CHARGED_PRESENT\n");return 1;
 }
 for(int i=0;i<100;i++){
  prey_touch_instructions_menu(FIRST^2);assert(!touch_pause_frame_pending());
 }
 // If the intervening owner also expires, its newer fence cannot replace the
 // older movie's saved fence after that older fence already saw a present.
 now=2000;prey_touch_instructions_menu(FIRST|1);
 now=3500;ui_frame_serial=50;assert(touch_pause_frame_pending());
 now=3510;prey_touch_instructions_menu((FIRST^2)|1);
 now=3520;ui_frame_serial=51;
 now=5010;ui_frame_serial=60;assert(touch_pause_frame_pending());
 now=5020;prey_touch_instructions_menu(FIRST^2);
 assert(!touch_pause_frame_pending());
}
'''
    if ui29:
        with pytest.raises(AssertionError, match='DOUBLE_CHARGED_PRESENT'):
            compile_run(tmp_path, source)
    else:
        compile_run(tmp_path, source)


def test_clear_racing_fence_retirement_cannot_resurrect_deadline(tmp_path):
    app = (ROOT / 'android/app/app.c').read_text(encoding='utf-8')
    funcs = '\n'.join(block(app, name) for name in (
        'void prey_touch_instructions_menu(', 'static int touch_pause_menu(',
        'static int touch_pause_frame_pending('))
    compile_run(tmp_path, r'''
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
static uint64_t now,ui_pause_until[6],ui_closing_until,ui_frame_serial=40;
static uint64_t touch_millis(void){return now;}
static int touch_pause_frame_pending(void);
static int interrupt_clear;
static int interleaved_cas(uint64_t *slot,uint64_t *old,uint64_t next,int weak,int success,int failure){
 if(interrupt_clear){
  interrupt_clear=0;
  assert(touch_pause_frame_pending());
  ui_frame_serial++;
  assert(!touch_pause_frame_pending());
 }
 return __atomic_compare_exchange_n(slot,old,next,weak,success,failure);
}
#define __atomic_compare_exchange_n interleaved_cas
''' + funcs + r'''
int main(void){
 prey_touch_instructions_menu(1);now=1500;
 interrupt_clear=1;prey_touch_instructions_menu(2);
 assert(!touch_pause_frame_pending());
}
''')
