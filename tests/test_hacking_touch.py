"""Exercise the injected movie lifecycle and prompt correction without a device."""
import json
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from gfx_rules import RULES


def test_hacking_movie_session_and_bindings():
    additions = {}
    for _, old, new in RULES["danielle_hacking_2.gfx"]:
        additions[old.split("function ")[1].split("(")[0]] = new[len(old):]
    script = r'''
const assert = require('node:assert/strict');
globalThis.getTimer = () => Date.now(); // Flash getTimer(): milliseconds
const reports = [];
const root = {getNextHighestDepth:()=>1, createEmptyMovieClip:()=>({_parent:root})};
const screen = {_visible:true,_alpha:100,_parent:{_visible:true,_alpha:100}};
const code = {HUD:{HackingMinigame2:{screenMC:screen}}};
const fscommand = (cmd,args)=>reports.push([cmd,args]);
const evaluate = (source, parameters={}) =>
    Function('code','fscommand','_root', ...Object.keys(parameters), source)
    (code,fscommand,root,...Object.values(parameters));
'''
    script += "const additions = " + json.dumps(additions) + ";\n"
    script += r'''
// Capture the constructed heartbeat clip; constructor additions are isolated
// from the retail initialization, which is deliberately unchanged.
let tick;
root.createEmptyMovieClip = ()=> tick = {_parent:root};
evaluate(additions.HackingMinigame2);
tick.onEnterFrame(); assert.equal(reports.at(-1)[1],'hide|');
evaluate(additions.hackingOpen);
tick.onEnterFrame(); assert.equal(reports.at(-1)[1],'1|');
let nativeAscii = 0;
const Key = {getAscii:(a,b,id)=>nativeAscii};
const prompt = (icon, vis=true) => evaluate(additions.updatePrompt + '\nreturn icon;', {icon,vis,Key});
assert.equal(prompt('xi_x'),'xi_x'); // Physical active pad retains its glyph.
assert.equal(root.portHackToken,'xi_x');
nativeAscii = 90; assert.equal(prompt('xi_x'),'Z');
nativeAscii = 49; assert.equal(prompt('xi_y'),'1');
nativeAscii = 32; assert.equal(prompt('xi_a'),'Space');
nativeAscii = 256+135; assert.equal(prompt('xi_b'),'F5');
nativeAscii = 256+73; assert.equal(prompt('xi_b'),'\\');
assert.equal(prompt('F'),'F'); // Keyboard prompt passes through unchanged.
prompt(''); assert.equal(root.portHackToken,'F'); // Empty icon keeps the visible glyph.
prompt('F',false); assert.equal(root.portHackToken,'');
evaluate(additions.pauseHacking,{Value:true});
tick.onEnterFrame(); assert.equal(reports.at(-1)[1],'hide|');
evaluate(additions.pauseHacking,{Value:false});
tick.onEnterFrame(); assert.equal(reports.at(-1)[1],'1|');
screen._parent._visible=false;
tick.onEnterFrame(); assert.equal(reports.at(-1)[1],'hide|');
screen._parent._visible=true;
for (const end of ['hackingClose','hackingSuccess','hackingFail']) {
    evaluate(additions[end]); assert.equal(reports.at(-1)[1],'0|');
    tick.onEnterFrame(); assert.equal(reports.at(-1)[1],'hide|');
    evaluate(additions.hackingOpen);
    tick.onEnterFrame(); assert.equal(reports.at(-1)[1],'1|');
}
'''
    subprocess.run(["node", "-"], input=script, encoding="utf-8", check=True, capture_output=True)
