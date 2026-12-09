"""Guard the repair prompt bit and the Java touch-layout schema without a device."""
import re
import subprocess
from pathlib import Path

from tools.gfx_rules import RULES

ROOT = Path(__file__).resolve().parents[1]


def _function(source, name):
    start = source.index("function " + name + "(")
    opening = source.index("{", start)
    depth = 0
    for end in range(opening, len(source)):
        if source[end] == "{":
            depth += 1
        elif source[end] == "}":
            depth -= 1
            if depth == 0:
                return source[start:end + 1]
    raise AssertionError(f"unterminated function {name}")


def test_touch_context_repair_prompt_requires_enabled_glyph():
    injected = next(new for _, _, new in RULES["danielle_hud.gfx"]
                    if "function portTouchContext()" in new)
    function = _function(injected, "portTouchContext")
    setup = r"""
const assert = require('node:assert/strict');
let now = 500;
const getTimer = () => now;
const reports = [];
const fscommand = (cmd, value) => { if (cmd === 'portTouchContext') reports.push(Number(value)); };
const safe = {_visible:true, _alpha:100, quadrant_C:{interact:{_visible:true}},
    quadrant_W:{tutorial:{inner_mc:{help_txt:{text:''}}}}};
const util = {isPaused:false}, pdaIsOpen = false;
const tut = {isTutOpen:false, isHintOpen:false, isPromptOpen:false};
const zg = {isOpen:false}, ret = {currentInteract:'', currentReticle:'default'};
const action = {isOpen:true, ParamLength:5, iPrompt:0, iEnabled:4, promptArray:[]};
let portFirePrompt = false, portControlsFire = false, portHintFire = false, portTutorialFire = false;
let portHelp = '', portExamineHint = false, portTerminalHint = false;
let portContextAt = 0, portLastContext = -1;
const portReticle = () => {};
"""
    call = "const evaluate = (entries) => { action.promptArray = entries.flat(); portTouchContext(); return reports.at(-1); };\n"
    entry = lambda glyph, enabled=True: f"['{glyph}', 0, 0, 'Repair', {str(enabled).lower()}]"
    replay = f"""
assert.ok(evaluate([{entry(' [G] ')}]) & 32, 'enabled bracketed G sets repair context');
assert.equal(evaluate([{entry('[G]', False)}]) & 32, 0, 'disabled G does not set repair context');
assert.equal(evaluate([{entry('F')}]) & 32, 0, 'F prompt does not set repair context');
assert.equal(evaluate([{entry('[Z]')}]) & 32, 0, 'Z prompt does not set repair context');
assert.ok(reports.at(-1) & 2, 'Z retains the existing examine meaning');
assert.ok(evaluate([{entry('[Z]')}, {entry('[G]')}]) & 32, 'G is still detected beside an examine prompt');
assert.ok(reports.at(-1) & 2, 'the examine prompt keeps its existing bit');
"""
    subprocess.run(["node", "-"], input=setup + function + "\n" + call + replay,
                   text=True, encoding="utf-8", check=True, capture_output=True)


def test_touch_layout_arrays_and_legacy_saved_positions():
    layout = (ROOT / "android/app/TouchLayout.java").read_text(encoding="utf-8")
    count = int(re.search(r"COUNT\s*=\s*(\d+)", layout).group(1))
    arrays = re.findall(r"static final (?:int|String|float|boolean)\[\]\s+(\w+)\s*=\s*\{(.*?)\};",
                        layout, re.S)
    assert arrays
    for name, values in arrays:
        assert len([value for value in values.split(",") if value.strip()]) == count, name
    assert '"specialUse"' in layout and "SPECIAL = 18" in layout
    editor = (ROOT / "android/app/TouchLayoutEditor.java").read_text(encoding="utf-8")
    assert "TouchLayout.SPECIAL" in editor
    controls = (ROOT / "android/app/TouchControls.java").read_text(encoding="utf-8")
    assert '"touchX" + name, Float.NaN' in controls
    assert '"touchY" + name, Float.NaN' in controls


def test_repair_hold_and_hysteresis_survive_prompt_flicker():
    controls = (ROOT / 'android/app/TouchControls.java').read_text(encoding='utf-8')
    touch = (ROOT / 'android/app/TouchInput.java').read_text(encoding='utf-8')
    activity = (ROOT / 'android/app/GameActivity.java').read_text(encoding='utf-8')
    holding = touch.split('boolean holding(int action)', 1)[1].split('boolean owns', 1)[0]
    assert 'ids[i] >= 0' in holding and '(actions[i] & action) != 0' in holding
    assert 'latched' not in holding and 'pulsed' not in holding
    update = controls.split('private void updateRepairContext()', 1)[1].split('private boolean specialVisible', 1)[0]
    assert 'REPAIR_HIDE_MS = 400' in controls
    assert 'SystemClock.uptimeMillis()' in update
    assert 'held || repairHeld || repairHideAt < 0' in update
    assert 'repairHideAt = now + REPAIR_HIDE_MS' in update
    assert '!held && now >= repairHideAt' in update
    assert 'repairHideAt = -1' in update
    assert 'restrictContacts' not in update and 'refreshTargets' not in update
    state = controls.split('void setGameState(', 1)[1].split('private void refreshTargets', 1)[0]
    assert 'repairPrompt = (context & 32) != 0' in state
    assert 'updateRepairContext();' in state
    assert 'if (!specialVisible()) input.restrictContacts(TouchInput.SPECIAL, false);' in state
    visible = controls.split('private boolean specialVisible()', 1)[1].split('private void reportSpecialVisibility', 1)[0]
    for condition in ('playing', 'repairContext || input.holding(TouchInput.SPECIAL)',
                      '!editing', '!hacking', '!wheelMode', '!GameActivity.nativeTouchModal()',
                      'GameActivity.nativeUiMode() == 1'):
        assert condition in visible
    up = controls.split('private void pointerUp(', 1)[1].split('private void', 1)[0]
    assert up.index('repairHeld = input.holding') < up.index('input.up(') < up.index('updateRepairContext();')
    poll = activity.split('Runnable uiModePoll', 1)[1].split('private boolean russian', 1)[0]
    assert 'touch.setGameState(' in poll and 'uiHandler.postDelayed(this, 50)' in poll
