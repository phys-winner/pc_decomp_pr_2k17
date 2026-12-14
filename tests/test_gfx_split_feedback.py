"""Execute the shipped split AS2 with a deterministic clock and inventory."""
import subprocess
from pathlib import Path

import pytest

from tools.gfx_rules import RULES, SPLIT_FEEDBACK


def test_split_counts_sound_limits_and_lifecycle():
    lifecycle = next(new[len(old):] for _, old, new in RULES['danielle_PDA.gfx']
                     if 'function portSetSplit(open)' in new)
    script = r'''
const assert = require('node:assert/strict');
let now=0, key=87, sounds=[], registered, nextDepth=0;
const _global={};
const getTimer=()=>now, setInterval=()=>1, clearInterval=()=>{};
let actions=[], commands=[];
const fscommand=(cmd,arg)=>{commands.push([cmd,arg]);if(cmd==='portSplitSound')sounds.push([now,arg]);};
const Key={getCode:()=>key,addListener:l=>registered=l,getAscii:()=>actions.shift()||0};
const template={embedFonts:true,getTextFormat:()=>({font:'$Ark',size:20})};
const _root={portSplitTotal:25,master_mc:{page2_mc:{inventory_mc:{}},footer_mc:{prompts_mc:{}}},
  getNextHighestDepth:()=>++nextDepth,
  createEmptyMovieClip(){return {};},
  createTextField(name,depth,x,y,w,h){
    this[name]={setNewTextFormat(f){this.format=f;},x,y,w,h};
  },
  inv:{currentID:'held',activeMC:{label_mc:{text_txt:template}},
    invArray:[['held',0,0,0,0,0,0,7],['source',0,0,0,0,0,0,18]],
    getItemIndex(id){return this.invArray.findIndex(x=>x[0]===id);}}
};
let visible=true;
const code={HUD:{Common:{PromptFormat:{portShown:()=>visible}}},PDA:{Common:{
  ColorScheme:{textBtnHLColor:0xffffff},SoundManager:{
    NavUp:'Play_Transcribe_NavUp',NavDown:'Play_Transcribe_NavDown',
    Select:'Play_Transcribe_Select',Cancel:'Play_Transcribe_Cancel',Error:'Play_Transcribe_Error',
    playSound:event=>sounds.push([now,event])
  }
}}};
'''
    exports = '''
Object.assign(_root,{portSplitCount,portSplitSound,portReportSplit,portSplitActions});
'''
    replay = r'''
portSetSplit(true); portReportSplit();
const field=_root.portSplitCount_txt;
assert.equal(field.text,'7 / 24');
assert.equal(field.format.font,'$Ark'); assert.equal(field.format.size,38);
assert.equal(field.embedFonts,true); assert.equal(field.selectable,false);
assert.equal(field.textColor,0xd7edf6);
assert.deepEqual(sounds,[]);
_root.portSplitUp=true; _root.portSplitDown=true;
registered.onKeyDown(); assert.equal(sounds.at(-1)[1],'NavUp');
// Panel actions run before their retail keys, without a raw Key listener.
actions.push((1<<4)|8|2); portSplitActions();
assert.equal(sounds.at(-1)[1],'NavDown');
assert.equal(_root.portSplitSynthetic[83],1);
// Only the matching native key is suppressed; a denied hardware S remains audible.
key=83; registered.onKeyDown(); _root.portSplitDown=false; now=100;
registered.onKeyDown();assert.equal(sounds.at(-1)[1],'ErrorPress');
registered.onKeyUp();
key=87;
_root.portSplitUp=false; actions.push((1<<4)|1); portSplitActions();
assert.equal(sounds.at(-1)[1],'ErrorPress');
actions.push((100<<4)|8|1); portSplitActions();
assert.equal(sounds.at(-1)[1],'Error');
actions.push((1<<4)|4); portSplitActions();
assert.equal(sounds.at(-1)[1],'Cancel');
assert.equal(_root.portSplitSynthetic[27],1);
// Current stack updates live; donor updates cannot change the denominator.
now=1200; _root.inv.invArray[0][7]=24; _root.inv.invArray[1][7]=1;
portSplitCount(); assert.equal(field.text,'24 / 24');
assert.equal(sounds.at(-1)[1],'NavUp');
// Canceled native input must not leave a permanent synthetic-key credit.
key=87; registered.onKeyDown(); assert.equal(sounds.at(-1)[1],'Error');
now=1400; _root.portSplitSynthetic={}; _root.portSplitUp=false; registered.onKeyDown();
assert.equal(sounds.at(-1)[1],'Error');
now=1600; key=83; _root.inv.invArray[0][7]=1; portSplitCount();
assert.equal(field.text,'1 / 24'); assert.equal(sounds.at(-1)[1],'NavDown');
now=1800; _root.portSplitDown=false; registered.onKeyDown();
assert.equal(sounds.at(-1)[1],'ErrorPress');
registered.onKeyDown(); assert.equal(sounds.at(-1)[1],'Error');
registered.onKeyUp(); registered.onKeyDown(); assert.equal(sounds.at(-1)[1],'ErrorPress');
now=2000; key=13; registered.onKeyDown();
assert.equal(sounds.at(-1)[1],'Select');
now=2200; key=27; registered.onKeyDown();
assert.equal(sounds.at(-1)[1],'Cancel');
visible=false; portReportSplit(); assert.equal(field._visible,false);
const n=sounds.length; now=2400; registered.onKeyDown(); assert.equal(sounds.length,n);
portSetSplit(false); assert.equal(field._visible,false);
visible=true; _root.portSplitTotal=10; _root.inv.invArray[0][7]=3;
portSetSplit(true); portReportSplit(); assert.equal(field.text,'3 / 9');
assert.equal(sounds.length,n); assert.equal(nextDepth,2);
_root.inv.invArray[0][7]=undefined; portSplitCount(); assert.equal(field._visible,false);
'''
    result = subprocess.run(['node', '-'], input=script + SPLIT_FEEDBACK + lifecycle + exports + replay,
                            text=True, encoding='utf-8', capture_output=True)
    assert result.returncode == 0, result.stderr


@pytest.mark.parametrize('edition', ['base', 'whiplash'])
def test_split_rules_replay_on_each_retail_edition(edition, monkeypatch):
    root = Path(__file__).resolve().parents[1]
    export = root / ('build/gfx/as/ffdec-26.5.0' if edition == 'base'
                     else 'build/whiplash-features/gfx-build/as')
    if not export.exists():
        pytest.skip('private retail GFx exports unavailable')
    rules = RULES
    if edition == 'whiplash':
        monkeypatch.syspath_prepend(str(root / 'tools'))
        from tools.whiplash_gfx_rules import rules as adapt
        rules, _ = adapt(export)
    texts = {}
    for path, old, new in rules['danielle_PDA.gfx']:
        if path not in texts:
            texts[path] = (export / 'danielle_PDA/scripts' / path).read_text(encoding='utf-8')
        assert texts[path].count(old) == 1, (edition, path, old)
        texts[path] = texts[path].replace(old, new)
    frame = texts['frame_1/DoAction.as']
    assert SPLIT_FEEDBACK in frame
    assert '_root.portSplitUp = up;' in texts['__Packages/code/PDA/Common/Global.as']
    assert '_root.portSplitCount();' in texts['__Packages/code/PDA/Inventory.as']
    context = texts['__Packages/code/PDA/Common/ContextMenu.as']
    assert '_root.portSplitTotal = Number(_root.inv.invArray[_loc4_][7]);' in context
