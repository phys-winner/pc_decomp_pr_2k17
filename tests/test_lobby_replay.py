"""Replay a restored HUD and both load completion paths through the production host bridge."""
import os
from pathlib import Path
import subprocess

from tools.gfx_rules import RULES

ROOT = Path(__file__).resolve().parents[1]


def test_loaded_hud_and_scene(tmp_path):
    # The frame-1 extension uses the AS2 subset shared with JS for its equipment snapshot.
    # Populate the live HUD objects directly, as a save restore without change notifications.
    hud = next(script for path, _, script in RULES["danielle_hud.gfx"]
               if path == "frame_1/DoAction.as" and "function portCaps(" in script)
    setup = """
const assert = require('node:assert/strict');
const _global = {}, _root = {createEmptyMovieClip: () => ({}), getNextHighestDepth: () => 1};
let epoch = 1, now = 0, portBaseScale, portCycleCheck = false, portAmmoReload;
let portFirePrompt = false, portControlsFire = false, portHintFire = false, portTutorialFire = false;
let portContextAt = 0, portLastContext = -1;
const zg = {isOpen:false}, action = {isOpen:false}, tut = {isTutOpen:false,isHintOpen:false,isPromptOpen:false};
const util = {isPaused:false}, pdaIsOpen = false;
const reports = [];
const Key = {getAscii(x,y,id) {
    if (id == 20567) return epoch;
    if (id == 20566) return 100;
    reports.push(id);
    return 1;
}};
const getTimer = () => now;
const weap = {weaponArray:[[42,'pistol','Pistol',true]]}, psi = {abilityArray:[['blast',true]]};
const favPC = {itemArray:[]}, spiral = {itemArray:[]}, ammo = {isOpen:true};
const ret = {currentReticle:'pistol'}, light = {isOpen:true};
const prompt = (visible, count) => ({_visible:visible, quantity_txt:{text:'x'+count}});
const prompts_mc = {medkit_mc:prompt(true,2), hypo_mc:prompt(false,1),
                    food_mc:prompt(true,0), suit_mc:prompt(false,0)};
const safe = {_visible:true, _alpha:100, quadrant_SE:{ammo_mc:{inner_mc:{inv_txt:{text:'/12'}}}}, wheel_mc:{prompts_mc}};
"""
    replay = """
portHudTick.onEnterFrame();
assert(reports.length > 0);
const first = reports.splice(0);
now += 600;
portHudTick.onEnterFrame();
assert.equal(reports.length,0);
++epoch;
now += 600;
portHudTick.onEnterFrame();
assert.deepEqual(reports,first);
console.log(reports.join(' '));

weap.weaponArray = []; psi.abilityArray = []; ret.currentReticle = 'default'; ammo.isOpen = false;
favPC.itemArray = [[0,0],[1,3,33,'item','Medkit',2]];
now += 600; portHudTick.onEnterFrame();
const caps = () => portSeen.reduce((mask, source) => mask | source, 0);
assert.equal(caps() & 9,0);
tut.isHintOpen = true; portHintFire = portPrimaryPrompt('<b>[Mouse1]</b>'); portTouchContext();
assert.equal(caps() & 9,1);
tut.isHintOpen = false; portTouchContext();
assert.equal(caps() & 9,0);
weap.weaponArray = [[42,'wrench','Wrench',true]]; now += 600; portHudTick.onEnterFrame();
assert.equal(caps() & 9,9);
let ticket = 2, cycle = 0, radialSelects = 0, pcSelects = 0, selected = 7;
Key.getAscii = (x,y,id) => {
    if (id == 20573) { const result = cycle; cycle = 0; return result; }
    if (id != 20574) return 0;
    const value = ticket; ticket = 0; return value;
};
spiral.selectedIndex = 7;
function fscommand(name, value) {
    if (name == "portTouchContext" || name == "portTouchLog") return;
    if (name == "portFinishCycle") {
        assert.ok(value == 'select' || value == 'cancel' || Math.abs(Number(value)) == selected + 1);
        ticket = value == 'cancel' ? (spiral.isOpen ? 3 : 4) : (spiral.isOpen ? 2 : 1);
        return;
    }
    assert.equal(name,"spiralWheelSelect"); assert.equal(value,selected);
    ++radialSelects;
}
favPC.itemSelect = () => {
    assert.equal(favPC.btnNum,3);
    ++pcSelects; favPC.isOpen = false;
};
spiral.isOpen = true;
portQuickItems(); spiral.isOpen = false; portQuickItems();
ticket = 3; spiral.isOpen = true;
portQuickItems(); spiral.isOpen = false;
assert.equal(radialSelects,1);
ticket = 1;
favPC.isOpen = true; favPC.portHighlight = 3; favPC.itemArray[3] = [3,2];
portQuickItems(); portQuickItems();
assert.equal(pcSelects,1);
// The PC list and radial are both open. The movie must leave them open until
// the native focus controller handles the highlighted slot and closes both.
spiral.isOpen = favPC.isOpen = true;
spiral.itemArray = [[2,0,'wrench',true,false,100,true],[2,1,'pistol',true,true,100,true]];
spiral.updateWheel = (slot,dir) => { spiral.selectedIndex = slot; assert.equal(slot,selected); };
for (const direction of [1,2]) {
    portCycleCheck = true; cycle = direction; selected = 0;
    portFinishWeaponCycle(); assert.equal(ticket,2);
    portQuickItems(); assert.equal(ticket,0);
}
assert.equal(radialSelects,3);
spiral.itemArray = []; portCycleCheck = true; cycle = 1;
portFinishWeaponCycle(); assert.equal(ticket,3); portQuickItems();
spiral.isOpen = false;
favPC.itemArray = Array.from({length:11}, (_,i) => [i,0]);
favPC.itemArray[3] = [3,2,42,'wrench','Wrench',false];
favPC.itemArray[4] = [4,2,43,'pistol','Pistol',true];
portCycleCheck = true; cycle = 2; portFinishWeaponCycle();
assert.equal(ticket,1); portQuickItems(); assert.equal(pcSelects,2);
"""
    reports = subprocess.check_output(["node", "-"], input=setup + hud + replay, text=True)
    app = (ROOT / "android/app/app.c").read_text(encoding="utf-8")
    start = app.index("static int32_t ui_cursor_count")
    end = app.index("JNIEXPORT", app.index("int prey_ui_mode(void)", start))
    (tmp_path / "ui_frame_draws.inc").write_text(app[start:end], encoding="utf-8")
    # Stub the Android platform calls and constants used by the host replay on Linux.
    (tmp_path / "jni.h").write_text(
        "#define JNIEXPORT\n#define JNICALL\ntypedef void *jclass; typedef void *jstring; "
        "typedef int jint; typedef unsigned char jboolean;\n"
        "struct JNINativeInterface { jstring (*NewStringUTF)(const void *, const char *); };\n"
        "typedef const struct JNINativeInterface *JNIEnv;\n")
    (tmp_path / "sys").mkdir()
    (tmp_path / "android").mkdir()
    (tmp_path / "android/keycodes.h").write_text("#define AKEYCODE_F9 139\n")
    (tmp_path / "sys/system_properties.h").write_text(
        "#define PROP_VALUE_MAX 92\nstatic int __system_property_get(const char *k,char *v)"
        "{v[0]=0;return 0;}\n")
    runner = []
    work = str(tmp_path)
    if os.name == "nt":
        runner = ["wsl", "--cd", str(ROOT), "--exec"]
        work = subprocess.check_output([*runner, "wslpath", "-u", str(tmp_path)], text=True).strip()
    exe = work + "/lobby_replay"
    subprocess.run([*runner, "cc", "-std=c11", "-D_GNU_SOURCE", "-O2", "-ffunction-sections",
                    "-fdata-sections", "-Wl,--gc-sections", "-I" + work, "-Iandroid/host",
                    "-Inative/runtime64", "tests/lobby_replay.c", "android/host/prey_input_bridge.c",
                    "android/host/prey_port_settings.c", "android/host/prey_qa_cheats.c", "-lpthread", "-lm", "-o", exe],
                   cwd=ROOT, check=True)
    result = subprocess.run([*runner, exe], input=reports, text=True, capture_output=True, check=True)
    scenes = result.stdout.splitlines()
    assert [(line.split("scene=")[1].split()[0], line.split(" ev=")[1].split()[0])
            for line in scenes] == [("loading", "load_start"), ("world", "load_end/world_draws"),
                                    ("menu", "load_end/loadingStop"), ("world", "load_end/loadingScreenEnd")]
    assert "PREY_TOUCH_CAPS" in result.stderr
