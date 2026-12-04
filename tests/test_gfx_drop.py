"""Replay the actual AS2 prompt guard with a deterministic clock."""
import re
import subprocess

from tools.gfx_rules import PROMPT_NEW


def test_gfx_drop_hold_and_cooldown():
    script = PROMPT_NEW.split('   function formatPromptLine(')[0]
    names = re.findall(r'static function (\w+)\(', script)
    script = script.replace('static function ', 'function ')
    setup = """
const assert = require('node:assert/strict');
const _root = {}, code = {HUD:{Common:{PromptFormat:{}}}};
let now = 0, target, shown = true, keys = [];
const getTimer = () => now;
const setInterval = () => 1, clearInterval = () => {};
const fscommand = (cmd, value) => { if(cmd === 'portKey') keys.push(value); };
"""
    exports = '\n'.join(f'code.HUD.Common.PromptFormat.{name} = {name};' for name in names)
    replay = """
const p = code.HUD.Common.PromptFormat;
p.portTarget = () => target; p.portShown = () => shown;
for (const label of ['Выбросить','Drop','Wegwerfen','Upuść']) {
    assert(p.portDrop({portLabel:label, portKey:'q'}));
}
assert(p.portDrop({portLabel:'Other',portKey:'X'}));
target = {portLabel:'Drop',portKey:'X'};
_root.portDropUntil = 1000;
now = 200; p.portHoldStart(); now = 1500; p.portHoldTick();
assert.equal(keys.length,0); assert(p.portHoldStop());
now = 1600; p.portHoldStart(); now = 2049; p.portHoldTick();
assert.equal(keys.length,0); assert(p.portHoldStop()); p.portClick();
assert.equal(keys.length,0);
now = 2200; p.portHoldStart(); now = 2650; p.portHoldTick();
assert.deepEqual(keys,['X']); now = 4000; p.portHoldTick();
assert.deepEqual(keys,['X']); assert(p.portHoldStop());
// Placement or a newly appearing hint during a hold also blocks delivery.
keys = []; now = 5000; p.portHoldStart(); _root.portDropUntil = 6500;
now = 5500; p.portHoldTick(); assert.equal(keys.length,0); p.portHoldStop();
// Moving off the prompt and hiding it cannot release a drop key.
now = 7000; p.portHoldStart(); target = undefined; now = 7500;
p.portHoldTick(); assert.equal(keys.length,0); p.portHoldStop();
target = {portLabel:'Drop',portKey:'X'}; p.portHoldStart(); shown = false;
now = 8000; p.portHoldTick(); p.portClick(); assert.equal(keys.length,0);
// Existing quantity repeat behavior and ordinary taps remain functional.
shown = true; target = {portLabel:'Increase',portKey:'W'};
now = 9000; p.portHoldStart(); now = 9300; p.portHoldTick();
assert.deepEqual(keys,['W']); assert(p.portHoldStop());
keys = []; target = {portLabel:'Back',portKey:'Escape'}; p.portClick();
assert.deepEqual(keys,['Escape']);
"""
    subprocess.run(['node', '-'], input=setup + script + exports + replay,
                   text=True, encoding='utf-8', check=True, capture_output=True)

def test_inventory_context_open_activation_delay():
    from tools.gfx_rules import RULES

    rules = RULES['danielle_PDA.gfx']
    injections = {}
    for path, old, new in rules:
        if path.endswith('/ContextMenu.as') and 'function ' in old:
            if any(name in old for name in ('contextMenuOpen(', 'contextSelect(', 'onMouseDown(')):
                injections[old.split('function ')[1].split('(')[0]] = new[len(old):]
    assert 'this.portOpenedAt = getTimer();' in injections['contextMenuOpen']
    for method in ('contextSelect', 'onMouseDown'):
        body = injections[method]
        # Execute actual injected guards, including the native and appended row routes.
        setup = """
const assert = require('node:assert/strict');
let now = 1000, sent = [], actions = 0;
const getTimer = () => now;
const fscommand = (cmd, value) => sent.push([cmd,value]);
const _root = {portInventoryAction: () => {actions++; return true;}};
const menu = {portOpenedAt:1000,contextBtnArray:[['Drop',true,false,'X',1]],contextNav:1};
"""
        replay = """
for (now of [1000,1001,1399]) { activate.call(menu); }
assert.equal(actions,0);
assert.equal(sent.filter(x => x[0] === 'contextSelect').length,0);
assert.equal(sent.filter(x => x[1] === 'CONTEXT_GUARD').length,3);
now=1400; sent=[]; activate.call(menu);
assert.equal(sent.filter(x => x[1] === 'CONTEXT_GUARD').length,0);
"""
        if method == 'contextSelect':
            replay += "assert.equal(actions,1);\n_root.portInventoryAction=()=>false; sent=[]; activate.call(menu); assert.equal(sent[0][0],'contextSelect');"
        subprocess.run(['node', '-'], input=setup + '\nfunction activate(){' + body +
                       '\nfscommand("contextSelect",1);}\n' + replay,
                       text=True, encoding='utf-8', check=True, capture_output=True)
