"""Choice fallback eligibility, retail localization and pointer routing regressions."""
import subprocess
from pathlib import Path

from tools.gfx_rules import DIALOG_CHOICE_METHODS, RULES
from test_fx2 import block, compile_run

ROOT = Path(__file__).resolve().parents[1]


def test_localized_dialog_and_retail_layout_transitions():
    methods = DIALOG_CHOICE_METHODS[DIALOG_CHOICE_METHODS.index('   function portChoiceReport'):]
    methods = methods.replace('function portChoiceReport()', 'portChoiceReport()').replace('function portChoiceTick()', 'portChoiceTick()')
    methods = methods.replace('   }\n   portChoiceTick()', '   },\n   portChoiceTick()')
    for movie in ('danielle_dialog.GFX', 'danielle_dialog_ingame.gfx'):
        injected = next(new for _, old, new in RULES[movie] if old == '_loc4_.setLabel(label);')
        script = r'''
const assert=require('node:assert/strict');
let now=100, serial=10, reports=[], menus=[];
const Key={getAscii:(a,b,s)=>s==20586?++serial:0};
const getTimer=()=>now;
const fscommand=(cmd,arg)=>{if(cmd=='portChoice')reports.push(arg);if(cmd=='portPauseMenu')menus.push(arg);};
const owner={portSource:1,portLabels:[],portShown:true,
 m_baseMC:{_visible:true,_alpha:100},m_layoutHookMC:{_visible:true},
''' + methods + r'''};
const label='@ui_confirm';
const _loc4_={m_label:{text_txt:{text:''}},setLabel(key){this.m_label.text_txt.text='ПОДТВЕРДИТЬ';}};
''' + '(function(){' + injected + '}).call(owner);\n' + r'''
assert.deepEqual(owner.portLabels,['ПОДТВЕРДИТЬ']);
assert.equal(reports.length,0);assert.equal(menus.at(-1),'1|3');
owner.m_layoutHookMC._visible=false;owner.portChoiceTick();
assert.equal(reports.at(-1),'1|dialog|1|'+escape('ПОДТВЕРДИТЬ')+'|1|src=1|id=11');
assert.equal(menus.at(-1),'0|3');
owner.m_layoutHookMC._visible=true;owner.portChoiceTick();
assert.equal(reports.at(-1),'0|id=11');assert.equal(menus.at(-1),'1|3');
owner.m_layoutHookMC._visible=false;owner.portChoiceTick();
assert.ok(reports.at(-1).endsWith('|id=12'));
owner.m_baseMC._alpha=0;owner.portChoiceTick();assert.equal(reports.at(-1),'0|id=12');
owner.m_baseMC._alpha=100;
for(const text of ['@ui_confirm','','   ',undefined]) {
 owner.portLabels=[text];now+=300;let count=reports.length;owner.portChoiceTick();assert.equal(reports.length,count);
}
'''
        subprocess.run(['node', '-'], input=script, text=True, encoding='utf-8', check=True, capture_output=True)


def test_retail_dialog_pointer_leases_are_independent(tmp_path):
    app = (ROOT / 'android/app/app.c').read_text(encoding='utf-8')
    source = r'''
#include <assert.h>
#include <stdint.h>
static uint64_t now=100,ui_closing_until,ui_frame_serial;
static uint64_t touch_millis(void){return now;}
''' + app[app.index('static uint64_t ui_pause_until['):].split(';', 1)[0] + ';\n'
    source += block(app, 'void prey_touch_pause_menu(') + block(app, 'static int touch_pause_menu(')
    source += r'''
int main(void) {
 prey_touch_pause_menu(3,1);assert(touch_pause_menu());
 prey_touch_pause_menu(0,0);assert(touch_pause_menu());
 prey_touch_pause_menu(4,1);prey_touch_pause_menu(3,0);assert(touch_pause_menu());
 prey_touch_pause_menu(4,0);assert(!touch_pause_menu());
 prey_touch_pause_menu(3,1);now+=1500;assert(!touch_pause_menu());
 prey_touch_pause_menu(5,1);assert(!touch_pause_menu());
 for(int i=0;i<5;++i) {
  prey_touch_pause_menu(i,1);now+=1499;assert(touch_pause_menu());
  ++now;assert(!touch_pause_menu()); /* no presents required */
  prey_touch_pause_menu(i,1);now+=1000;prey_touch_pause_menu(i,1);
  now+=1000;assert(touch_pause_menu()); /* heartbeat renews */
  prey_touch_pause_menu(i,0);assert(!touch_pause_menu());
 }
 return 0;
}
'''
    compile_run(tmp_path, source)
