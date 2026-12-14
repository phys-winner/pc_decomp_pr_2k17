"""Additional choice review checks; leaves the existing test suite unchanged."""
from pathlib import Path
import os
import shutil
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from tools.gfx_rules import CHOICE_INIT, DIALOG_CHOICE_METHODS, RULES


def run(command, **kwargs):
    result = subprocess.run(command, capture_output=True, text=True, encoding='utf-8', **kwargs)
    if result.returncode:
        raise RuntimeError(f'{command}\n{result.stdout}\n{result.stderr}')


def main():
    with tempfile.TemporaryDirectory(prefix='prey-choice-review-') as directory:
        work = Path(directory)
        c = work / 'choice.c'
        c.write_text(r'''
#include "prey_choice.h"
#include <assert.h>
int main(void) {
    PreyChoice s={0};
    prey_choice_report(&s,"1|dialog|3|A|B|C|0|src=1|id=11",100);
    assert(s.serial==11 && s.count==3);
    assert(!prey_choice_enqueue(&s,10,4,101));
    assert(prey_choice_enqueue(&s,11,4,101));
    assert(prey_choice_enqueue(&s,11,2,101));
    assert(!prey_choice_take(&s,10,101));
    assert(s.used==2);
    assert(prey_choice_take(&s,11,101)==4);
    assert(prey_choice_take(&s,11,101)==2);
    assert(!prey_choice_take(&s,11,101));
    for(int i=0;i<4;i++) assert(prey_choice_enqueue(&s,11,1,101));
    assert(!prey_choice_enqueue(&s,11,1,101));
    prey_choice_report(&s,"1|dialog|3|A|B|C|0|src=1|id=12",102);
    assert(s.serial==12 && !s.used);
    assert(!prey_choice_enqueue(&s,11,4,103));
    assert(prey_choice_enqueue(&s,12,4,103));
    assert(!prey_choice_take(&s,12,1602));
    assert(!s.used);
    prey_choice_report(&s,"1|dialog|9|A|B|C|D|E|F|G|H|I|0|src=1|id=13",2000);
    assert(!prey_choice_active(&s,2000));
    return 0;
}
''', encoding='utf-8')
        binary = work / 'choice.exe'
        run([shutil.which('zig'), 'cc', '-std=c11', '-Wall', '-Wextra', '-Werror', '-I', str(ROOT/'android/host'), str(c), '-o', str(binary)])
        run([str(binary)])
        print('REVIEW_C_OK stale serial, FIFO ordering/full, rebuild, expiry, row limit')
        bridge=(ROOT/'android/host/prey_input_bridge.c').read_text(encoding='utf-8')
        native=bridge.split('static PreyChoice choice_slots[3];',1)[1].split('JNIEXPORT jstring JNICALL',1)[0]
        native='static PreyChoice choice_slots[3];'+native
        registry=work/'registry.c'
        registry.write_text(r'''
#include "prey_choice.h"
#include <assert.h>
#include <stdatomic.h>
static atomic_int qte_touch=1;
static int choice_mu;
static void pthread_mutex_lock(int *p) {(void)p;}
static void pthread_mutex_unlock(int *p) {(void)p;}
static uint64_t split_millis(void) {return 101;}
'''+native+r'''
int main(void) {
 (void)choice_owned;
 choice_serial=12;
 prey_choice_report(&choice_slots[0],"1|endgame|2|A|B|0|src=0|id=11",100);
 prey_choice_report(&choice_slots[1],"1|dialog|3|A|B|C|0|src=1|id=12",100);
 assert(prey_choice_enqueue(&choice_slots[1],12,4,101));
 assert(prey_choice_enqueue(&choice_slots[1],12,2,101));
 assert(!prey_choice_tagged(1048576+11*4+1));
 assert(!prey_choice_tagged(1048576+12*4+1));
 assert(choice_slots[1].used==2);
 assert(prey_choice_tagged(1048576+12*4+2)==4);
 assert(prey_choice_tagged(1048576+12*4+2)==2);
 assert(!prey_choice_command());
 assert(prey_choice_enqueue(&choice_slots[1],12,4,101));
 atomic_store(&qte_touch,0);choice_input_changed(0);
 assert(choice_slots[1].used==1);
 assert(prey_choice_tagged(1048576+12*4+2)==4);
 atomic_store(&qte_touch,1);choice_input_changed(1);
 assert(prey_choice_enqueue(&choice_slots[1],12,2,101));
 assert(prey_choice_tagged(1048576+12*4+2)==2);
 assert(prey_choice_tagged(20586)==13);
 return 0;
}
''',encoding='utf-8')
        run([shutil.which('zig'),'cc','-std=c11','-Wall','-Wextra','-Werror','-I',str(ROOT/'android/host'),str(registry),'-o',str(binary)])
        run([str(binary)])
        print('REVIEW_NATIVE_OK actual host registry isolates overlapping movie kinds and serials')


        run(['node', '-'], input=r'''
const assert=require('node:assert/strict');
let now=100, tick, command=0, reports=[];
const getTimer=()=>now;
const Key={getAscii:(a,b,selector)=>selector==20586?31:(selector==1048701?command:0)};
const fscommand=(cmd,arg)=>{if(cmd=="portChoice")reports.push([cmd,arg]);};
// Poison globals: the runtime must use the class's static clips and labels.
const leftTXT={text:'WRONG'},rightTXT={text:'WRONG'};
const Loc={_visible:false,_alpha:0};
const parent={_visible:true,_alpha:100};
const actualLoc={_visible:true,_alpha:100,_parent:parent};
const leftMC={},rightMC={};
const code={Menus:{EndGameChoice:{Loc:actualLoc,leftTXT:{text:'Да'},rightTXT:{text:'Нет'}}}};
const _root={getNextHighestDepth:()=>1,createEmptyMovieClip:()=>tick={}};
const owner={pageEnabled:true,HLLeft(){},HLRight(){},btnSelect(){}};
''' + '(function(){' + CHOICE_INIT + '}).call(owner);\n' + r'''
tick.onEnterFrame();assert.equal(reports[0][1],'1|endgame|2|'+escape('Да')+'|'+escape('Нет')+'|0|src=0|id=31');
parent._visible=false;now=300;tick.onEnterFrame();assert.equal(reports.length,1);
parent._visible=true;parent._alpha=0;now=500;tick.onEnterFrame();assert.equal(reports.length,1);
parent._alpha=100;now=700;tick.onEnterFrame();assert.equal(reports.length,2);
''')
        methods=DIALOG_CHOICE_METHODS[DIALOG_CHOICE_METHODS.index('   function portChoiceReport'):]
        methods=methods.replace('function portChoiceReport()', 'portChoiceReport()').replace('function portChoiceTick()', 'portChoiceTick()').replace('   }\n   portChoiceTick()', '   },\n   portChoiceTick()')
        run(['node','-'],input=r'''
const assert=require('node:assert/strict');
let now=100, command=0, reports=[], outputs=[];
const getTimer=()=>now;
const Key={getAscii:(a,b,s)=>{if(s==20586)return 33;assert.equal(s,1048576+owner.portId*4+2);let c=command;command=0;return c;}};
const fscommand=(cmd,arg)=>{if(cmd=="portChoice")reports.push([cmd,arg]);};
const master={_visible:true,_alpha:100};
const owner={portShown:true,portId:32,portSource:2,portLabels:['A','B','C'],currentIndex:-1,
 m_baseMC:{_visible:true,_alpha:100,_parent:master},m_layoutHookMC:{_visible:false},
 RollOutLast(){},RollOverNew(){},onButtonPress(id){outputs.push(id);},pressEnter(){this.onButtonPress(String(this.currentIndex));},
''' + methods + r'''};
owner.portChoiceTick();assert.equal(reports[0][1],'1|dialog|3|A|B|C|1|src=2|id=32');
command=4;owner.portChoiceTick();command=2;owner.portChoiceTick();assert.deepEqual(outputs,['0']);assert.equal(owner.currentIndex,1);
master._visible=false;now=300;owner.portChoiceTick();assert.equal(reports.at(-1)[1],'0|id=32');
master._visible=true;master._alpha=0;owner.portChoiceTick();assert.equal(reports.length,2);
master._alpha=100;owner.portChoiceTick();assert.equal(reports.length,3);
assert.equal(owner.portId,33);
owner.m_layoutHookMC._visible=true;owner.portChoiceTick();assert.equal(reports.at(-1)[1],'0|id=33');
owner.m_layoutHookMC._visible=false;owner.portLabels=['@ui_confirm'];owner.portChoiceTick();assert.equal(reports.length,4);
''')
        print('REVIEW_AS_OK static labels with poisoned globals, scoped selectors, ancestor visibility')

        source=(ROOT/'android/app/TouchControls.java').read_text(encoding='utf-8')
        methods=source.split('    private boolean choosing;',1)[1].split('    private void drawChoices(',1)[0]
        java=r'''public class ChoiceReview {
 private boolean choosing;
 void releaseInput(){} void updateGyro(){} void invalidate(){}
 int getWidth(){return 2400;} int getHeight(){return 1080;}
 static class GameActivity { static int packed; static boolean confirm; static void nativeChoiceAction(int n,boolean c){packed=n;confirm=c;} }
''' + methods + r'''
 public static void main(String[] args) {
  ChoiceReview c=new ChoiceReview();
  String a="1|dialog|2|A|B|1|src=1|id=11";
  assert c.setChoiceState(a,true);c.choiceTap(1);assert c.selectedChoice==1;
  assert GameActivity.packed==11*32+1 && !GameActivity.confirm;
  c.choiceTap(1);assert GameActivity.confirm;
  assert c.setChoiceState(a.replace("id=11","id=12"),true);assert c.selectedChoice==0;
  assert c.setChoiceState("1|dialog|2|A|B|1|src=1|id=13",false);
  assert !c.setChoiceState("1|dialog|2|A|B|0|src=1|id=13",true);
  for(int n=1;n<=8;n++) {
   String s="1|dialog|"+n;for(int i=0;i<n;i++)s+="|A";s+="|1|src=1|id="+(20+n);
   assert c.setChoiceState(s,true);
   for(int i=1;i<=n+1;i++){float[] r=c.choiceRect(i);assert r[0]<r[2] && r[1]<r[3] && r[1]>=0 && r[3]<=1;}
  }
  assert !c.setChoiceState("1|dialog|9|A|B|C|D|E|F|G|H|I|0|src=1|id=40",true);
 }
}'''
        path=work/'ChoiceReview.java';path.write_text(java,encoding='utf-8')
        jdk=Path(os.environ.get('JAVA_HOME','C:/Portable/jdk-24.0.1'))/'bin'
        run([str(jdk/'javac.exe'),'-encoding','UTF-8','-d',str(work),str(path)])
        run([str(jdk/'java.exe'),'-ea','-cp',str(work),'ChoiceReview'])
        assert 'MotionEvent.ACTION_POINTER_UP) && event.getPointerId(index) == choicePointer' in source
        print('REVIEW_JAVA_OK tagged actions, identical-label rebuild resets selection, pointer mode, bounds 1..8, pointer-up')

        from tools.gfx_mods import JAVA, FFDEC, WORK
        for edition,movies in [('base',WORK),('whiplash',ROOT/'build/whiplash-features/gfx-build/mods')]:
            for movie,cls in [('danielle_dialog.GFX','Component/Dialog'),('danielle_dialog_ingame.gfx','Component/Dialog_InGame'),('danielle_endgame.gfx','Menus/EndGameChoice')]:
                target=work/edition/Path(movie).stem
                run([JAVA,'-jar',str(FFDEC),'-export','script',str(target),str(movies/movie)])
                text=(target/'scripts/__Packages/code'/f'{cls}.as').read_text(encoding='utf-8')
                assert '20586' in text and '1048576' in text and '|id=' in text
                assert 'ancestor._parent' in text
                if 'dialog' in movie:
                    callback=text.split('function onButtonPress(id)',1)[1].split('function animateOn()',1)[0]
                    assert 'portShown = false' not in callback
                    assert 'this.onButtonPress(String(index))' in text
                    assert 'this.portLabels.push(_loc4_.m_label.text_txt.text)' in text
                    assert 'this.m_layoutHookMC._visible == false' in text
                    assert 'portPauseMenu' in text
                    assert 'this.m_layoutHookMC._visible = false' not in text
                else:
                    assert 'owner.portLeftTXT.text' in text and 'owner.portRightTXT.text' in text
                    assert 'var location = owner.portLoc' in text
                print('REVIEW_DECOMPILE_OK',edition,movie)


if __name__=='__main__':
    main()
