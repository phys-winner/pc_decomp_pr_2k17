"""Drive the installed Prey APK in the isolated QA profile: load a save, play, measure.

Without the port's old overlay buttons (Confirm / Play controls): the title prompt and the
retail confirmation take a real Enter key event, play mode follows the game's own cursor
(PREY_UI_MODE in native-qa.log).

    python -X utf8 tools/qa_play.py load Campaign0/autosave2 --out build/qa-play
    python -X utf8 tools/qa_play.py stop
    python -X utf8 tools/qa_play.py load Campaign0/autosave2 --prop debug.prey.qa_preset=fight

As a module: import qa_play; qa_play.connect(); qa_play.load('Campaign0/autosave2') ...

QA cheats (unset means the game starts unchanged). Pass them with --prop k=v.
stop() clears every name below. Props are read at process startup. The retail
command-line allowlist includes map. The host enables the engine's dev mode
when dispatching a queued console command after the player exists. A portLoad
event rearms queued console commands. Quickload and reload each run once per
process. If both are requested, quickload takes precedence.

    debug.prey.qa_language=russian  optional text/audio language; default English, pack fallback applies
    debug.prey.qa_preset=fight     g_godMode 1, g_infiniteAmmo 1, pl_infinite_stamina 1, pl_health 500
    debug.prey.qa_preset=ghost     g_godMode 1, p_fly_mode 1
    debug.prey.qa_preset=mod       pl_infiniteNeuromods 1 and i_giveitem ArkPickups.Player.Neuromod 12
    debug.prey.qa_god=1            g_godMode 1. The player still takes fall damage.
    debug.prey.qa_fly=1            p_fly_mode 1
    debug.prey.qa_ammo=1           g_infiniteAmmo 1
    debug.prey.qa_stamina=1        pl_infinite_stamina 1
    debug.prey.qa_neuromods=1      pl_infiniteNeuromods 1
    debug.prey.qa_health=500       pl_health 500
    debug.prey.qa_timescale=0.5    t_Scale 0.5
    debug.prey.qa_give=ARCH [n]    i_giveitem. ArkPickups.Player.Neuromod, ArkPickups.Weapons.Wrench,
                                   ArkPickups.Medical.Medkit, ArkPickups.Medical.PsiHypo are in the binary
    debug.prey.qa_pack=NAME        i_giveequipmentpack NAME (e.g. ArkPlayer_SoldierLoadout)
    debug.prey.qa_spawn=ArkBeta    spawnActor ArkBeta (entity class used by BasePhantom)
    debug.prey.qa_goto=X Y Z       goto X Y Z
    debug.prey.qa_map=LEVEL        +map LEVEL (allowlisted). Example: campaign/research/lobby
    debug.prey.qa_quickload=1      press F9 through the retail input path
    debug.prey.qa_reload=1         queue map for the current level through IGameFramework
    debug.prey.qa_allow=1          required before qa_cmd
    debug.prey.qa_cmd=LINE         one extra retail console line

Tablet QA on the Lenovo TB373FU, Campaign0/manual1:

    god             NO EFFECT on fall damage. Control ended at 29/100 HP, god at 28/100.
    fly             WORKS. Hovered at the same drop coordinates with 100/100 HP.
    ammo            WORKS. Three shotgun shots took total ammo from 25 to 22 in
                    the control and from 25 to 25 with the cheat enabled.
    stamina         NO EFFECT demonstrated on wrench fatigue. The CVar read back
                    as 1. Both runs showed a stamina meter during repeated swings.
    health          WORKS in engine units. 500 displayed as 50/100 HP.
    timescale       WORKS. t_Scale read back as 0.5 and recorded jumps slowed.
    give, pack      WORKS. Three medkits added. SoldierLoadout granted weapons and ammo.
    spawn           WORKS with ArkBeta. Retail logged successful actor creation.
                    BasePhantom is an archetype. Its full name, ArkPhantom and ArkNpc
                    all failed when passed as actor classes. Phantom AI was unverified.
    goto            WORKS. Teleported above the Simulation Labs workstation.
    map             Lobby reached gameplay on both bundled PanVK and system Mali in W69.
                    W68 observed one VK_ERROR_DEVICE_LOST during a cold +map launch.
                    Use qa_map for a single launch. A map in qa_cmd rearms on level load.
    quickload       F9 loaded the most recent manual1 save in the tablet QA profile.
    reload          WORKS. System Mali reloaded Simulation Labs and returned to gameplay.
                    One bundled PanVK trial lost the device during the same level change.
    preset=fight    WORKS as a bundle. All four lines ran. God still allowed fall damage.
    preset=ghost    WORKS as a bundle. Both god and fly CVars read back as 1.
    preset=mod      WORKS as a bundle. The neuromod grant opened the pickup tutorial.
    neuromods       WORKS at CVar level (effective=1). Spending was unverified.
    allow + cmd     WORKS. pl_health 370 displayed as 37/100. Without allow it stayed at 100.

The neuromod options grant currency or request unlimited currency. They do
not unlock every ability. The retail help for p_fly_mode takes 0 or 1.
"""
from port_storage import port_command, read_port_file

import argparse
import base64
import io
import json
import re
import shlex
import subprocess
import tarfile
import time
from pathlib import Path

from PIL import Image, ImageChops, ImageStat

PACKAGE = 'com.prey.staticrecomp'
ACTIVITY = PACKAGE + '/.GameActivity'
PROFILE = 'files/profile-qa/Saved Games/Arkane Studios/Prey'
ROOT = Path(__file__).resolve().parent.parent
device = '192.168.1.103:5555'
width, height = 2780, 1264
title_reference = None


def adb(*args, data=None, timeout=60):
    # Wi-Fi adb drops now and then (daemon restart, "device offline"): reconnect and retry.
    for attempt in range(4):
        try:
            p = subprocess.run(['adb', '-s', device, *args], input=data, capture_output=True, timeout=timeout)
        except subprocess.TimeoutExpired:
            p = None
        error = '' if p is None else p.stderr.decode(errors='replace')
        if p is not None and not p.returncode:
            return p.stdout
        transient = p is None or any(word in error for word in ('daemon', 'offline', 'not found', 'closed', 'protocol fault'))
        if not transient or attempt == 3:
            raise RuntimeError(error.strip() or str(args))
        time.sleep(3)
        subprocess.run(['adb', 'start-server'], capture_output=True, timeout=60)
        if ':' in device:
            subprocess.run(['adb', 'connect', device], capture_output=True, timeout=60)
    raise RuntimeError(str(args))


def shell(command):
    return adb('shell', command)


def connect(serial=None):
    global device, width, height, title_reference
    if serial:
        device = serial
    if ':' in device:
        subprocess.run(['adb', 'connect', device], capture_output=True, timeout=30)
    dims = re.findall(rb'(\d+)x(\d+)', shell('wm size'))
    width, height = sorted(map(int, dims[-1]), reverse=True)
    ref = ROOT / 'build' / 'prey-title-20261120.png'
    if ref.exists():
        with Image.open(ref) as image:
            title_reference = image.convert('RGB').resize((1000, 455))


def tap(x, y):
    shell(f'input tap {round(x * width)} {round(y * height)}')


def swipe(x0, y0, x1, y1, ms=300):
    shell(f'input swipe {round(x0 * width)} {round(y0 * height)} {round(x1 * width)} {round(y1 * height)} {ms}')


def key(name):
    shell('input keyevent ' + name)


def pid():
    value = shell(f'pidof {PACKAGE} || true').strip()
    return value.decode() if value.isdigit() else None


def private_read(path):
    try:
        return adb('exec-out', 'run-as', PACKAGE, 'cat', shlex.quote(path), timeout=120)
    except RuntimeError:
        return b''


def native_log():
    return read_port_file(adb, PACKAGE, 'native-qa.log').decode(errors='replace')


def screen():
    raw = adb('exec-out', 'screencap', '-p')
    image = Image.open(io.BytesIO(raw)).convert('RGB')
    return raw, (image.resize((1000, 455)) if image.width >= image.height else None)


def shot(path):
    raw, _ = screen()
    Path(path).parent.mkdir(parents=True, exist_ok=True)
    Path(path).write_bytes(raw)
    return path


def ui_modes(log=None):
    """[(gameplay, count)] from PREY_UI_MODE lines, oldest first."""
    log = native_log() if log is None else log
    return [(int(m.group(1)), int(m.group(2))) for m in re.finditer(r'PREY_UI_MODE gameplay=(\d) count=(-?\d+)', log)]


def stops(log=None):
    log = native_log() if log is None else log
    return [line for line in log.splitlines() if line.startswith('STOP ')]


def stage(slot, archive=ROOT / 'build' / 'prey-pc-saves-import.tar', game_cfg=None):
    buffer = io.BytesIO()
    with tarfile.open(archive) as source, tarfile.open(fileobj=buffer, mode='w') as target:
        for info in source:
            if info.isfile() and (info.name.startswith(slot + '/') or info.name.startswith('Profiles/')):
                target.addfile(info, source.extractfile(info))
        if game_cfg is not None:
            data = Path(game_cfg).read_bytes()
            info = tarfile.TarInfo('game.cfg')
            info.size, info.mode = len(data), 0o644
            target.addfile(info, io.BytesIO(data))
    path = shlex.quote(PROFILE)
    remote = (f'rm -rf files/profile-qa && mkdir -p {path} && '
              f'base64 -d > files/profile-qa/input.tar && tar -xf files/profile-qa/input.tar -C {path} '
              '&& rm files/profile-qa/input.tar')
    adb('shell', '-T', f'run-as {PACKAGE} sh -c {shlex.quote(remote)}', data=base64.b64encode(buffer.getvalue()))


# Every property start() sets; stop() clears them all, so the player's next normal start is not a
# QA start (qa_profile defaults to English and an isolated profile).
QA_PROPS = {
    'debug.prey.qa_profile', 'debug.prey.qa_language', 'debug.prey.fslog',
    'debug.prey.qa_preset', 'debug.prey.qa_god', 'debug.prey.qa_fly', 'debug.prey.qa_ammo',
    'debug.prey.qa_stamina', 'debug.prey.qa_neuromods', 'debug.prey.qa_health',
    'debug.prey.qa_timescale', 'debug.prey.qa_give', 'debug.prey.qa_pack', 'debug.prey.qa_spawn',
    'debug.prey.qa_goto', 'debug.prey.qa_map', 'debug.prey.qa_quickload', 'debug.prey.qa_reload',
    'debug.prey.qa_allow', 'debug.prey.qa_cmd',
}


def start(props=()):
    QA_PROPS.update(k for k, _ in props)
    shell(f'am force-stop {PACKAGE}')
    shell('setprop debug.prey.qa_profile 1')
    shell('setprop debug.prey.fslog 1')
    for k, v in props:
        shell(f'setprop {k} {shlex.quote(v)}')
    port_command(adb, PACKAGE, ['rm', '-f'], 'rdvk-guard.txt')
    adb('logcat', '-c')
    shell('input keyevent KEYCODE_WAKEUP')
    shell(f'am start -n {ACTIVITY}')


def wait_title(timeout=120):
    """The title screen is up: the game played its attract sound (fscommand log, debug.prey.fslog=1,
    which start() sets). The title has a Bink background now, so no screenshot comparison."""
    t0 = time.monotonic()
    while time.monotonic() - t0 < timeout:
        p = pid()
        if p and b'PREY_FIRST_FRAME' in adb('logcat', '-d', '--pid=' + p, '-s', 'PreyPort') and                 'Play_Shell_Attract_Open' in native_log():
            time.sleep(1.5)
            return time.monotonic() - t0
        if not p and time.monotonic() - t0 > 20:
            raise RuntimeError('process exited before the title: ' + ' | '.join(stops()[-3:]))
        time.sleep(1)
    # Which marker is missing, and where the game is (the failure is rare and not tied to one build).
    p = pid()
    first = bool(p) and b'PREY_FIRST_FRAME' in adb('logcat', '-d', '--pid=' + p, '-s', 'PreyPort')
    try:
        tail = [l for l in native_log().splitlines() if l.strip()][-4:]
    except Exception as e:  # noqa: BLE001
        tail = ['native log: %s' % e]
    raise RuntimeError('no title (pid=%s first_frame=%s) last: %s' % (p, first, ' | '.join(t[:120] for t in tail)))


def touch_shown(p):
    if not p:
        return False
    states = re.findall(rb'PREY_TOUCH_CONTROLS shown=(\d)', adb('logcat', '-d', '--pid=' + p, '-s', 'PreyPort'))
    return bool(states) and states[-1] == b'1'


def post_load_prompt(image):
    # Black frame with the bright "Press any key/button" label at the lower right (left side may
    # carry the FPS counter).
    return (ImageStat.Stat(image.crop((600, 110, 785, 350))).mean[0] < 1 and
            ImageStat.Stat(image.crop((680, 387, 830, 405))).mean[0] > 16)


def tutorial_popup(image):
    # Exterior tutorials have a wide centered top bar with a blue close box.
    button = ImageStat.Stat(image.crop((820, 33, 840, 52))).mean
    beside = ImageStat.Stat(image.crop((845, 33, 865, 52))).mean
    bar = ImageStat.Stat(image.crop((190, 33, 810, 52))).mean
    return button[2] > 30 and button[2] > beside[2] + 15 and 17 < bar[2] < 75


def at_title(image):
    # The light PREY wordmark stays in place over the animated background.
    boxes = ((298, 159, 354, 267), (407, 159, 452, 267), (509, 159, 555, 267), (611, 159, 660, 267))
    for box in boxes:
        crop = image.crop(box).convert('L').histogram()
        if sum(crop[200:]) < 180:
            return False
    return True


def open_load_menu(campaign):
    key('KEYCODE_ENTER')            # title "press any key"
    time.sleep(2.5)
    for _ in range(2):
        _, image = screen()
        if image is None or not at_title(image):
            break
        key('KEYCODE_ENTER')
        time.sleep(2.5)
    tap(.347, .395)                 # Load Game
    time.sleep(2)
    tap((.518, .639, .762)[campaign], .088)
    time.sleep(1.2)


def load(slot, out=None, props=(), timeout=300, game_cfg=None, tap_only=False, close_tutorials=False, on_world=None):
    """Stage, start, load the slot. Returns a dict with timings (seconds)."""
    out = Path(out) if out else None
    stage('SaveGames/' + slot, game_cfg=game_cfg)
    start(props)
    result = {'slot': slot}
    result['title_s'] = round(wait_title(), 1)
    time.sleep(2)
    campaign = int(re.search(r'Campaign(\d+)', slot).group(1))
    open_load_menu(campaign)
    tap(.386, .29)                  # the only save of the staged campaign
    time.sleep(2)
    if not tap_only:
        tap(.457, .617)             # the retail confirmation's CONFIRM
    t0 = time.monotonic()
    result['phase'] = 'loading'
    while time.monotonic() - t0 < timeout:
        if not pid():
            result['phase'] = 'exited'
            break
        _, image = screen()
        if image is not None and post_load_prompt(image):
            result['load_s'] = round(time.monotonic() - t0, 1)
            if out:
                shot(out / 'prompt.png')
            # "Press any key/button" ignores input during its intro and does not take taps: press ENTER
            # (a camera swipe also works) until the prompt is gone.  touch_shown() alone returned while
            # the prompt was still up (2026-11-21), so the screen decides.
            t1 = time.monotonic()
            tries = 0
            while time.monotonic() - t1 < 40:
                _, shown = screen()
                if shown is not None and not post_load_prompt(shown) and touch_shown(pid()):
                    if on_world is not None:
                        on_world()
                    break
                if close_tutorials and shown is not None and tutorial_popup(shown):
                    tap(.830, .10)
                elif tries % 2 == 0:
                    key('KEYCODE_ENTER')
                else:
                    swipe(.70, .45, .74, .46, 300)
                tries += 1
                time.sleep(1.5)
            result['prompt_tries'] = tries
            time.sleep(1.5)
            result['phase'] = 'world'
            break
        time.sleep(1)
    log = native_log()
    # Play prefers a complete, accessible /sdcard/Prey_2017 installation, then
    # reads the legacy layout in place. Custom folders and archives report their own root.
    root = re.search(r'^PREY_GAME_ROOT (.+)$', log, re.MULTILINE)
    if root:
        result['game_root'] = root.group(1).strip()
    result['stops'] = stops(log)[-3:]
    result['ui_modes'] = ui_modes(log)[-6:]
    if out:
        out.mkdir(parents=True, exist_ok=True)
        shot(out / 'after-load.png')
        (out / 'native.log').write_text(log, encoding='utf-8')
    return result


def stop():
    shell(f'am force-stop {PACKAGE}; ' + '; '.join(f'setprop {k} ""' for k in sorted(QA_PROPS)))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--device')
    sub = parser.add_subparsers(dest='cmd', required=True)
    p = sub.add_parser('load')
    p.add_argument('slot')
    p.add_argument('--out', type=Path)
    p.add_argument('--prop', action='append', default=[], help='k=v system property for this run')
    p.add_argument('--game-cfg', type=Path)
    sub.add_parser('stop')
    args = parser.parse_args()
    connect(args.device)
    if args.cmd == 'load':
        props = [tuple(item.split('=', 1)) for item in args.prop]
        print(json.dumps(load(args.slot, args.out, props, game_cfg=args.game_cfg), ensure_ascii=False))
    else:
        stop()
