"""Ending choice bridge and touch state checks; no device required."""
import os
import shutil
import subprocess
from pathlib import Path

from tools.gfx_rules import CHOICE_INIT, RULES

ROOT = Path(__file__).resolve().parents[1]


def test_choice_movie_heartbeat_and_direct_selection():
    rules = RULES['danielle_endgame.gfx']
    assert any('choiceOutput' in old and '"0|"' in new for _, old, new in rules)
    assert any('exitPage' in old and '"0|"' in new for _, old, new in rules)
    assert any('onMouseDown' in old and '20562' in new for _, old, new in rules)
    script = r'''
const assert = require('node:assert/strict');
let now = 100, command = 0, outputs = [], reports = [], tick;
const getTimer = () => now;
const Key = {getAscii:()=>{let n=command; command=0; return n;}};
const fscommand = (cmd, value)=>{if(cmd=="portChoice")reports.push([cmd,value]);};
const Loc = {_visible:true,_alpha:100};
const leftMC = {}, rightMC = {}, leftTXT = {text:'Убить|всех'}, rightTXT = {text:'Take hand'};
const _root = {getNextHighestDepth:()=>1, createEmptyMovieClip:()=>tick={}};
const owner = {pageEnabled:false, currentNum:0, HLLeft(){this.currentNum=1;},
 HLRight(){this.currentNum=2;}, btnSelect(){if(this.pageEnabled){outputs.push(this.currentNum); this.pageEnabled=false;}}};
'''
    # Evaluate the actual injected body in the same scope as the mocked static clips.
    script += '(function(){' + CHOICE_INIT + '}).call(owner);\n'
    script += r'''
tick.onEnterFrame(); assert.equal(reports.length,0);
owner.pageEnabled=true;
tick.onEnterFrame(); assert.equal(reports[0][1],'1|endgame|2|'+escape(leftTXT.text)+'|Take%20hand');
now=299; tick.onEnterFrame(); assert.equal(reports.length,1);
now=300; tick.onEnterFrame(); assert.equal(reports.length,2);
command=2; tick.onEnterFrame(); assert.equal(owner.currentNum,2); assert.equal(outputs.length,0);
command=1; tick.onEnterFrame(); assert.equal(owner.currentNum,1);
command=4; tick.onEnterFrame(); assert.deepEqual(outputs,[2]);
now=1000; tick.onEnterFrame(); assert.equal(reports.length,2);
owner.pageEnabled=true; Loc._visible=false; tick.onEnterFrame(); assert.equal(reports.length,2);
Loc._visible=true; leftMC.onPress(); assert.deepEqual(outputs,[2,1]);
rightMC.onPress(); assert.equal(outputs.length,2);
owner.pageEnabled=true; rightMC.onPress(); assert.deepEqual(outputs,[2,1,2]);
'''
    subprocess.run(['node', '-'], input=script, text=True, encoding='utf-8', check=True, capture_output=True)


def test_choice_c_lease_and_port_logic(tmp_path):
    zig = shutil.which('zig')
    assert zig, 'zig cc required'
    binary = tmp_path / 'port_logic.exe'
    subprocess.run([zig, 'cc', '-std=c11', '-Wall', '-Wextra', '-Werror',
                    '-I', str(ROOT / 'android/host'), '-I', str(ROOT),
                    str(ROOT / 'tests/test_port_logic.c'), str(ROOT / 'android/host/port_logic.c'),
                    '-o', str(binary)], check=True, capture_output=True)
    subprocess.run([str(binary)], check=True, capture_output=True)


def test_choice_java_selection_and_labels(tmp_path):
    source = (ROOT / 'android/app/TouchControls.java').read_text(encoding='utf-8')
    # Execute the real view's pure state/geometry methods without Android classes.
    methods = source.split('    private boolean choosing;', 1)[1].split('    private void drawChoices(', 1)[0]
    touch = source.split('if (choosing && !editing) {', 2)[2].split('if (editing) return editTouch', 1)[0]
    fixture = '''public class ChoiceCheck {
    private boolean choosing;
    boolean editing; float dp = 1;
    int releases, calls, chosen; boolean confirmed;
    void releaseInput(){releases++;} void updateGyro(){} void invalidate(){}
    int getWidth(){return 2400;} int getHeight(){return 1080;}
    static class GameActivity {
        static int n, count; static boolean confirm;
        static void nativeChoiceAction(int value, boolean yes){n=value;confirm=yes;count++;}
    }
    static class MotionEvent {
        static final int ACTION_DOWN=0, ACTION_UP=1, ACTION_MOVE=2,
            ACTION_POINTER_DOWN=5, ACTION_POINTER_UP=6, FLAG_CANCELED=32;
        int action, id, flags; float x, y;
        MotionEvent(int a, int i, int f, float px, float py){action=a;id=i;flags=f;x=px;y=py;}
        float getX(int i){return x;} float getY(int i){return y;}
        int getPointerId(int i){return id;} int findPointerIndex(int i){return i==id?0:-1;}
        int getFlags(){return flags;}
    }
''' + methods + '''
    boolean routeChoice(MotionEvent event) {
        int action=event.action, index=0;
        if (choosing && !editing) {
''' + touch + r'''
        return false;
    }
    public static void main(String[] args) {
        ChoiceCheck c = new ChoiceCheck();
        assert decodeChoice("Caf%E9").equals("Café");
        assert decodeChoice("Caf%C3%A9").equals("Café");
        assert decodeChoice("a%7Cb%25+%uD83D%uDE00").equals("a|b%+😀");
        assert !c.setChoiceState("0|");
        assert c.setChoiceState("1|endgame|2|%u0423%u0431%u0438%u0442%u044C%7C%20%25|Take%20hand");
        assert c.choiceLabels[0].equals("Убить| %") && c.choiceLabels[1].equals("Take hand");
        assert c.releases==1;
        assert c.choiceHit(900,750)==1 && c.choiceHit(1500,750)==2;
        assert c.choiceHit(100,100)==0 && c.choiceHit(1200,960)==0;
        c.choiceTap(1); assert c.selectedChoice==1 && GameActivity.n==1 && !GameActivity.confirm;
        c.choiceTap(2); assert GameActivity.n==2 && !GameActivity.confirm;
        c.choiceTap(2); assert GameActivity.n==2 && GameActivity.confirm;
        assert c.choiceHit(1200,960)==3;
        c.choiceTap(3); assert GameActivity.n==2 && GameActivity.confirm;
        c.setChoiceState("1|endgame|2|A|B"); assert c.selectedChoice==0;
        c.setChoiceState("0|"); assert c.selectedChoice==0 && c.releases==3 && !c.choosing;
        assert c.setChoiceState("1|dialog|3|Да|%D0%9D%D0%B5%D1%82|%u0412%u044B%u0445%u043E%u0434|1", false);
        assert c.choiceLabels[1].equals("Нет") && c.choiceLabels[2].equals("Выход");
        c.choiceTap(3); c.choiceTap(4); assert GameActivity.n==3 && GameActivity.confirm;
        assert !c.setChoiceState("1|dialog|3|A|B|C|0", false);
        assert !c.setChoiceState("1|dialog|3|A|B|C|0|src=1|id=14", true);
        assert !c.setChoiceState("1|dialog|2|%40ui_confirm|B|1|src=1|id=15", true);
        assert !c.setChoiceState("1|endgame|2||B|0|src=0|id=16", true);
        // Direct cinematic loads can report choices before gameplay/HUD detection.
        assert c.setChoiceState("1|endgame|2|Kill|Hand|0|src=0|id=12", false);
        c.choiceTap(2); assert GameActivity.n==12*32+2;
        assert !c.setChoiceState("1|dialog|4|A", true);
        c.setChoiceState("1|endgame|2|Kill|Hand|0|src=0|id=12", false);
        int before=GameActivity.count;
        assert c.routeChoice(new MotionEvent(0,7,0,900,750));
        assert c.routeChoice(new MotionEvent(1,7,0,900,750));
        assert GameActivity.count==before+1 && GameActivity.n==12*32+1 && !GameActivity.confirm;
        assert c.choicePointer==-1 && c.choiceTarget==0;
        // A canceled Confirm lift cannot commit, including POINTER_UP with another finger down.
        c.routeChoice(new MotionEvent(5,8,0,1200,960));
        c.routeChoice(new MotionEvent(6,8,32,1200,960));
        assert GameActivity.count==before+1 && c.choicePointer==-1 && c.choiceTarget==0;
        c.routeChoice(new MotionEvent(5,9,0,1200,960));
        c.routeChoice(new MotionEvent(6,10,32,1200,960));
        assert c.choicePointer==9 && GameActivity.count==before+1;
        c.routeChoice(new MotionEvent(6,9,0,1200,960));
        assert GameActivity.count==before+2 && GameActivity.n==12*32+1 && GameActivity.confirm;
        assert c.choicePointer==-1 && c.choiceTarget==0;
    }
}'''
    path = tmp_path / 'ChoiceCheck.java'
    path.write_text(fixture, encoding='utf-8')
    java = Path(os.environ.get('JAVA_HOME', 'C:/Portable/jdk-24.0.1')) / 'bin'
    subprocess.run([str(java / 'javac.exe'), '-encoding', 'UTF-8', '-d', str(tmp_path), str(path)], check=True, capture_output=True)
    subprocess.run([str(java / 'java.exe'), '-ea', '-cp', str(tmp_path), 'ChoiceCheck'], check=True, capture_output=True)
    assert 'playing && !choosing && !hacking' in source
    bridge = (ROOT / 'android/host/prey_input_bridge.c').read_text(encoding='utf-8')
    assert 'selector == 20585 ? prey_choice_command()' in bridge
    assert 'value <= 20585' in bridge
    assert '(prey_edition()->originals.fscommand)(c);' in bridge  # choiceOutput still reaches the game.


def test_shared_dialog_rules():
    from tools.gfx_rules import DIALOG_CHOICE_METHODS
    assert 'command > n' in DIALOG_CHOICE_METHODS
    assert 'this.onButtonPress(String(index))' in DIALOG_CHOICE_METHODS
    assert 'getTimer() - this.portChoiceAt < 200' in DIALOG_CHOICE_METHODS
    for movie in ('danielle_dialog.GFX', 'danielle_dialog_ingame.gfx'):
        text = '\n'.join(new for _, _, new in RULES[movie])
        assert '1|dialog|' in text and 'portLabels.push(_loc4_.m_label.text_txt.text)' in text
        assert 'portShown = false' in text and 'portChoiceTick' in text
        assert 'dialog.onButtonPress(mc.portDialogButton)' in text


def test_choice_overrides_modal_gate():
    activity = (ROOT / 'android/app/GameActivity.java').read_text(encoding='utf-8')
    assert 'touch.setChoiceState(nativeChoiceState(), mode == 1)' in activity
    assert 'boolean want = (choice || (!modal' in activity


def test_dialog_mailbox_executes_callbacks():
    from tools.gfx_rules import DIALOG_CHOICE_METHODS
    methods = DIALOG_CHOICE_METHODS[DIALOG_CHOICE_METHODS.index('   function portChoiceReport'):]
    methods = methods.replace('function portChoiceReport()', 'portChoiceReport()').replace('function portChoiceTick()', 'portChoiceTick()')
    methods = methods.replace('   }\n   portChoiceTick()', '   },\n   portChoiceTick()')
    script = r"""
const assert = require('node:assert/strict');
let command=0, now=100, reports=[], outputs=[];
const Key={getAscii:()=>{let c=command;command=0;return c;}};
const getTimer=()=>now;
const fscommand=(cmd,arg)=>{if(cmd=="portChoice")reports.push([cmd,arg]);};
const owner={portShown:true,portLabels:['Да','Нет','Выход'],currentIndex:-1,
 m_baseMC:{_visible:true,_alpha:100},m_layoutHookMC:{_visible:false},
 RollOutLast(){},RollOverNew(){},onButtonPress(id){outputs.push(id);this.portShown=false;},
 pressEnter(){this.onButtonPress(String(this.currentIndex));},
""" + methods + r"""};
owner.portChoiceTick(); assert.equal(reports[0][1],'1|dialog|3|'+escape('Да')+'|'+escape('Нет')+'|'+escape('Выход')+'|1');
command=3;owner.portChoiceTick();assert.equal(owner.currentIndex,2);assert.equal(outputs.length,0);
command=6;owner.portChoiceTick();assert.deepEqual(outputs,['2']);
owner.portShown=true; command=7;owner.portChoiceTick();assert.deepEqual(outputs,['2','2']);
owner.portShown=true; now=300;owner.portChoiceTick();assert.equal(reports.length,2);
owner.m_baseMC._visible=false;now=600;owner.portChoiceTick();assert.equal(reports.at(-1)[1],'0|');
"""
    subprocess.run(['node', '-'], input=script, text=True, encoding='utf-8', check=True, capture_output=True)
