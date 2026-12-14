"""Replay the actual retail menu methods with the edition-row rules applied."""
import re
import subprocess
from pathlib import Path

import pytest

from tools.gfx_rules import EDITION_ROW_METHODS, RULES

ROOT = Path(__file__).resolve().parents[1]


def method(text, name):
    match = re.search(r'function ' + name + r'\([^)]*\)\s*\{', text)
    assert match, name
    depth, end = 1, match.end()
    while depth:
        depth += (text[end] == '{') - (text[end] == '}')
        end += 1
    return text[match.start():end]


@pytest.mark.parametrize('edition', ['base', 'whiplash'])
def test_edition_row_retail_navigation(edition, monkeypatch):
    export = ROOT / ('build/gfx/as/ffdec-26.5.0' if edition == 'base'
                     else 'build/whiplash-features/gfx-build/as')
    file = export / 'danielle_shell/scripts/__Packages/code/Shell/MainMenu.as'
    if not file.exists():
        pytest.skip('private retail exports unavailable')
    rules = RULES
    if edition == 'whiplash':
        monkeypatch.syspath_prepend(str(ROOT / 'tools'))
        from tools.whiplash_gfx_rules import rules as adapt
        rules, _ = adapt(export)
    text = file.read_text(encoding='utf-8')
    for path, old, new in rules['danielle_shell.gfx']:
        if path.endswith('/MainMenu.as'):
            assert text.count(old) == 1, old
            text = text.replace(old, new)
    names = ['portEditionRow', 'portEditionLabel', 'HLUp', 'HLDown', 'btnSelect', 'mouseBtnPress']
    methods = '\n'.join(method(text, name) for name in names)
    target = 'RelaunchWhiplash' if edition == 'base' else 'RelaunchPrey'
    script = r'''
const assert = require('node:assert/strict');
const iID=0, iEnabled=2, _root={testing:false};
const code={Shell:{Common:{SoundManager:{playSound:()=>{}}}},
            Util:{ForceFeedback:{playRumble:()=>{}}}};
const sent=[]; const fscommand=(command,id)=>sent.push([command,id]);
const target=TARGET;
'''.replace('TARGET', repr(target)) + methods + r'''
const menu={btnArray:[],currentNum:0,columnNum:1,mouseEnabled:true};
Object.assign(menu,{portEditionRow,portEditionLabel,HLUp,HLDown,btnSelect,mouseBtnPress});
const label=id=>'@ui_'+id;
// Retail builds PurchaseWhiplash when DLC is absent; normalize its style/enabled state.
menu.btnArray=[['Continue','Continue',false,0],['NewGame','New Game',true,0],
              ['Options','Options',true,0],[target==='RelaunchPrey'?target:'PurchaseWhiplash','Buy',false,2],
              ['Exit','Exit',true,0]];
const selected=menu.btnArray[4];
assert.equal(menu.portEditionRow(4),4); assert.equal(menu.btnArray[4],selected);
assert.deepEqual(menu.btnArray[3],[target,label(target),true,0]);
menu.portEditionRow(); menu.portEditionRow();
assert.equal(menu.btnArray.filter(x=>x[0]===target).length,1);
// Selecting an existing localized launch row has the same result.
menu.btnArray[3][2]=false; menu.portEditionRow(); assert(menu.btnArray[3][2]);
// A retail list without a DLC row gains one next to Options, preserving native selection.
menu.btnArray.splice(3,1);
assert.equal(menu.portEditionRow(2),3); assert.equal(menu.btnArray[3][0],'Options');
assert.equal(menu.btnArray[2][0],target);
// Duplicate incoming rows never produce duplicate switches.
menu.btnArray.push([target,label(target),true,0]); menu.portEditionRow();
assert.equal(menu.btnArray.filter(x=>x[0]===target).length,1);
const clips={}; for(let i=0;i<menu.btnArray.length;i++) clips['Btn'+(i+1)]={index:i};
const buttonMC=clips;
menu.btnUnSelected=()=>{}; menu.btnSelected=clip=>{menu.currentNum=clip.index;};
menu.currentNum=1; menu.HLDown(); menu.btnSelect();
assert.deepEqual(sent.pop(),['MainMenuSelect',target]);
menu.currentNum=3; menu.HLUp(); menu.btnSelect();
assert.deepEqual(sent.pop(),['MainMenuSelect',target]);
// Native retail on(release) calls this same method for a single pointer/touch tap.
menu.columnNum=2; menu.mouseBtnPress({toString:()=>'/main/buttons/Btn3'},false);
assert.deepEqual(sent.pop(),['MainMenuSelect',target]);
const field={text:label(target)}; menu.portEditionLabel(field,target);
assert(!field.text.startsWith('@'));
field.text='Localized edition title'; menu.portEditionLabel(field,target);
assert.equal(field.text,'Localized edition title');
'''
    subprocess.run(['node', '-'], input=script, text=True, encoding='utf-8',
                   check=True, capture_output=True)
    assert 'N = this.portEditionRow(N);' in text
    assert re.search(r'buttonMC\._y = - \(_loc\d+_ - 60\) / 2;', text)
    assert 'textAutoSize = "shrink";' in text
    scripts = export / 'danielle_shell/scripts'
    release = [p for p in scripts.rglob('*.as') if 'on(release)' in p.name]
    assert any('_root.mm.mouseBtnPress(_parent)' in p.read_text(encoding='utf-8') for p in release)


def test_main_menu_switch_keeps_existing_confirmation_and_missing_content_path():
    app = (ROOT / 'android/app/GameActivity.java').read_text(encoding='utf-8')
    bridge = (ROOT / 'android/host/prey_input_bridge.c').read_text(encoding='utf-8')
    start = app.index('private void editionUnavailable(boolean prey)')
    stop = app.index('private void switchEdition(', start)
    dialog = app[start:stop]
    assert 'if (!editionMenuAllowed()) return;' in dialog
    assert 'Texts.switchPrompt(this, edition)' in dialog
    assert 'Texts.switchMissing(this, edition)' in dialog
    assert 'Launch.editionInstalled(this, edition)' in dialog
    assert 'setNegativeButton(android.R.string.cancel, null)' in dialog
    assert '!strcmp(cmd, "MainMenuSelect")' in bridge
    assert 'prey_android_mooncrash_unavailable();' in bridge
    assert 'prey_android_edition_unavailable();' in bridge
    assert 'PurchaseWhiplash' in EDITION_ROW_METHODS
