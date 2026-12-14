"""The list releases card ownership; transition logging remains bounded."""
import subprocess
from pathlib import Path

import pytest

from test_fx2 import block, compile_run
from test_fx13 import test_shipped_tutorial_dependencies_and_heartbeat as decode_shipped


@pytest.mark.parametrize('edition', ['base', 'whiplash'])
def test_shipped_instructions_list_releases_card(tmp_path, edition, monkeypatch):
    run = subprocess.run

    def exercise(args, **kwargs):
        if args == ['node', '-']:
            scripts = tmp_path / 'decoded'
            source = next(scripts.rglob('TutorialList.as')).read_text(encoding='utf-8')
            methods = '\n'.join('_root.list.' + block(source, 'function ' + name).replace(
                'function ' + name, name[:-2] + ' = function()', 1) + ';'
                for name in ('openPage()', 'exitPage()', 'btnSelect()', 'btnBack()'))
            kwargs['input'] += r'''
const Loc={};
const Mouse={addListener(){},removeListener(){}};
const _com={greensock:{TweenMax:{fromTo(){},to(){}},easing:{Back:{easeOut:0}}}};
const sound={playSound(){},Cancel:0,Select:0};
const code={Shell:{Common:{SoundManager:sound}},Util:{ForceFeedback:{playRumble(){},Select:0}}};
const iID=0,iText=1;
_root.list.disableButtons=()=>{};
_root.list.updateItem=()=>{};
_root.list.btnArray=[['card','text']];_root.list.currentNum=0;
_root.black_mc={};_root.black_grad_mc={};
''' + methods + r'''
function leased(){
  events=[];
  portPauseTick.onEnterFrame();
  assert(!events.some(e=>e[0]==='portPauseMenu'&&e[1]==='0|5'),JSON.stringify(events));
  assert(events.some(e=>e[0]==='portPauseMenu'&&e[1]==='1|5'));
  events=[];
}
events=[];_root.list.openPage();leased();
// Pad A invokes btnSelect -> ListSelect; the engine exits/hides the list for
// the separate TutorialCard. A hidden list must never extend card ownership.
_root.list.btnSelect();
assert(events.some(e=>e[0]==='ListSelect'&&e[1]==='card'));
_root.list.exitPage();_root.master_mc._visible=false;
for(let frame=0;frame<2400;frame++)poll('0|5');
// Even a hidden root must leave list ownership revoked throughout card close.
// The card's real methods, popup and close tween are exercised by test_fx16.
_root._visible=false;
for(let frame=0;frame<60;frame++)poll('0|5');
_root._visible=true;
_root.master_mc._visible=true;_root.list.openPage();leased();
// A second round trip catches a stale card flag across reopen.
_root.list.btnArray=[['card','text']];
_root.list.btnSelect();_root.list.exitPage();poll('0|5');
_root.list.openPage();leased();
// List B exits Instructions, rather than transferring ownership to a card.
_root.list.btnBack();_root.list.exitPage();events=[];poll('0|5');
events=[];_root.list.openPage();leased();events=[];portPauseTick.onUnload();
assert.deepEqual(events,[['portPauseMenu','0|5']]);
'''
            kwargs['check'] = False
            result = run(args, **kwargs)
            assert result.returncode == 0, result.stderr
            return result
        return run(args, **kwargs)

    monkeypatch.setattr(subprocess, 'run', exercise)
    decode_shipped(tmp_path, edition)


def test_source5_transition_logs_and_expiry(tmp_path):
    app = (Path(__file__).resolve().parents[1] / 'android/app/app.c').read_text(encoding='utf-8')
    funcs = ''.join(block(app, name) for name in (
        'void prey_touch_instructions_menu(', 'static int touch_pause_menu(',
        'static int touch_pause_frame_pending('))
    compile_run(tmp_path, r'''
#include <assert.h>
#include <stdint.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
static uint64_t now,ui_pause_until[6],ui_frame_serial;
static uint64_t touch_millis(void){return now;}
static int on,off,expired_count;
int lease_log(const char *format,...){
 char line[128];va_list args;va_start(args,format);
 vsnprintf(line,sizeof line,format,args);va_end(args);
 unsigned long long seq;char state[16];
 assert(sscanf(line,"PREY_UI_LEASE seq=%llu src=5 %15s",&seq,state)==2 && seq>0);
 if(!strcmp(state,"on"))on++;
 else if(!strcmp(state,"off"))off++;
 else {assert(!strcmp(state,"expired"));expired_count++;}
 return 0;
}
#define printf lease_log
''' + funcs + r'''
int main(void){
 prey_touch_instructions_menu(0);assert(!off);
 for(int i=0;i<2400;i++){prey_touch_instructions_menu(1);now++;}
 assert(on==1 && !off && !expired_count && touch_pause_menu());
 prey_touch_instructions_menu(0);prey_touch_instructions_menu(0);assert(off==1);
 prey_touch_instructions_menu(1);now+=1500;
 assert(!touch_pause_menu() && touch_pause_frame_pending());
 assert(!expired_count);ui_frame_serial++;
 assert(!touch_pause_frame_pending() && expired_count==1);
 assert(!touch_pause_frame_pending() && expired_count==1);
 prey_touch_instructions_menu(1);assert(on==3);
 prey_touch_instructions_menu(0);assert(off==2);
}
''')
