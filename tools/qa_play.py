"""Drive the installed Prey APK in the isolated QA profile: load a save, play, measure.

Without the port's old overlay buttons (Confirm / Play controls): the title prompt and the
retail confirmation take a real Enter key event, play mode follows the game's own cursor
(PREY_UI_MODE in native-qa.log).

    python -X utf8 build/review2/qa_play.py --device <serial> load Campaign0/autosave2 --out build/qa-play
    python -X utf8 build/review2/qa_play.py --device <serial> stop
    python -X utf8 build/review2/qa_play.py --device <serial> --edition whiplash load Mooncrash0/campaign1 --saves <Prey-dir>

PREY_DEVICE may supply the serial instead of --device. No built-in device default.

--edition writes launcher option.edition (PORT_OPTION_EDITION) before start.
stop --edition base restores Prey. --saves is a Prey profile tree (SaveGames/ + Profiles/).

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
    debug.prey.qa_travel=LEVEL[,ENTRY]  live base retail transition; consumable, never rearmed by a load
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
import sys
from pathlib import Path
ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
from port_storage import port_command, read_port_file

import argparse
import base64
import io
import os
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
device = os.environ.get('PREY_DEVICE', '').strip()
width, height = 2780, 1264
title_reference = None


def adb(*args, data=None, timeout=60):
    if not device:
        raise ValueError('device required: --device or PREY_DEVICE')
    if data is not None and args and args[0] == 'shell' and (b'\x1a' in data or b'\r' in data):
        # Windows adb reads `adb shell` stdin in text mode: it stops at the first 0x1A and turns
        # CRLF into LF. A raw tar piped this way truncated a 19 MB driver to 1136 bytes (2026-12-13).
        raise ValueError('binary stdin through adb shell is corrupted on Windows; base64-encode it '
                         '(see _write_runas) or adb push a file')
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
    if serial is not None:
        device = serial.strip()
    if not device:
        raise ValueError('device required: --device or PREY_DEVICE')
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


def log_tail(n=5000):
    """Last bytes of the QA log. The full file is megabytes; reading it stalls the Lobby fight."""
    path = userdata_dir().rstrip('/') + '/native-qa.log'
    return adb('shell', 'tail', '-c', str(n), path, timeout=15).decode(errors='replace')


def world_is_live(text):
    """True once a world playtest line exists. Waiting for a nonzero gpu_ms lets the Lobby mimic land first."""
    return any('PREY_PT' in ln and 'scene=world' in ln for ln in text.splitlines())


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


def userdata_dir():
    text = adb('exec-out', 'run-as', PACKAGE, 'cat', 'files/port-storage.path', timeout=30).decode().strip()
    if not text.startswith('/'):
        raise RuntimeError('port-storage.path: ' + text)
    return text


def _with_edition(raw, edition):
    lines = raw.decode('latin1', errors='replace').splitlines()
    found = False
    out = []
    for line in lines:
        if line.startswith('option.edition='):
            out.append('option.edition=' + edition)
            found = True
        else:
            out.append(line)
    if not found:
        out.append('option.edition=' + edition)
    return ('\n'.join(out).rstrip('\n') + '\n').encode('latin1')


_READ_OK = '__QA_READ_OK__'


def _read_checked(path):
    """Read a device file. exec-out drops the exit status, so a failed cat would return its error
    text as the content; a sentinel printed only after a successful cat marks a complete read.
    run-as reads private files; on the Pixel 10 it cannot read shared storage (/storage/emulated/0),
    which the shell user can."""
    script = shlex.quote(f'cat {shlex.quote(path)} && printf {_READ_OK}')
    for prefix in (f'run-as {PACKAGE} ', ''):
        raw = adb('exec-out', f'{prefix}sh -c {script}', timeout=30)
        if raw.endswith(_READ_OK.encode()):
            return raw[:-len(_READ_OK)]
    raise RuntimeError('cannot read ' + path)


def _write_runas(path, data):
    quoted = shlex.quote(path)
    remote = f'base64 -d > {quoted}.qa-tmp && mv {quoted}.qa-tmp {quoted}'
    adb('shell', '-T', f'run-as {PACKAGE} sh -c {shlex.quote(remote)}', data=base64.b64encode(data))


def set_launcher_edition(edition):
    """Write option.edition so Launch.attach publishes PORT_OPTION_EDITION.

    The public userdata file is mode 0660, group ext_data_rw. Replacing it from
    the shell changes the owner to shell and the app can no longer read it, so
    every launcher option falls back to its default (edition stays base). The
    authoritative userdata copy and private migration copy are read/written as
    the app user. Any authoritative read failure aborts before changing state.
    """
    if edition not in ('base', 'whiplash'):
        raise ValueError(edition)
    private = 'files/launcher/choices.properties'
    public = userdata_dir().rstrip('/') + '/launcher/choices.properties'
    # Launcher's userdata copy is authoritative, even if it is empty or has no option keys.
    # Do not silently substitute the private migration copy on any read failure.
    raw = _read_checked(public)
    lines = raw.decode('latin1', errors='replace').splitlines()
    selected = [line for line in lines if line.startswith('option.edition=')]
    # Already selected: leave the file alone (run-as cannot write shared storage on some phones).
    data = raw if selected == ['option.edition=' + edition] else _with_edition(raw, edition)
    shell(f'am force-stop {PACKAGE}')
    if data != raw:
        try:
            _write_runas(public, data)
        except RuntimeError as error:
            raise RuntimeError(f'{public} is not writable as the app user; select the edition in the '
                               f'launcher instead ({error})') from error
    _write_runas(private, data)
    if _read_checked(public) != data:
        raise RuntimeError('edition choices verification failed')



def push_profile_tar(blob):
    path = shlex.quote(PROFILE)
    remote = (f'rm -rf files/profile-qa && mkdir -p {path} && '
              f'base64 -d > files/profile-qa/input.tar && tar -xf files/profile-qa/input.tar -C {path} '
              '&& rm files/profile-qa/input.tar')
    adb('shell', '-T', f'run-as {PACKAGE} sh -c {shlex.quote(remote)}', data=base64.b64encode(blob), timeout=180)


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
    push_profile_tar(buffer.getvalue())


def stage_tree(prey_dir, include_prefix):
    """Stage exactly the requested save slot plus Profiles/ from a PC Prey directory."""
    prey_dir = Path(prey_dir)
    buffer = io.BytesIO()
    count = 0
    with tarfile.open(fileobj=buffer, mode='w') as target:
        for path in sorted(prey_dir.rglob('*')):
            if not path.is_file():
                continue
            rel = path.relative_to(prey_dir).as_posix()
            if not (rel == include_prefix or rel.startswith(include_prefix + '/') or rel.startswith('Profiles/')):
                continue
            data = path.read_bytes()
            info = tarfile.TarInfo(rel)
            info.size, info.mode = len(data), 0o644
            target.addfile(info, io.BytesIO(data))
            count += 1
    if count < 2:
        raise RuntimeError('QA save tree has %d files under %s' % (count, include_prefix))
    push_profile_tar(buffer.getvalue())
    return count


# Every property start() sets; stop() clears them all, so the player's next normal start is not a
# QA start (qa_profile defaults to English and an isolated profile).
QA_PROPS = {
    'debug.prey.qa_profile', 'debug.prey.qa_language', 'debug.prey.fslog',
    'debug.prey.qa_preset', 'debug.prey.qa_god', 'debug.prey.qa_fly', 'debug.prey.qa_ammo',
    'debug.prey.qa_stamina', 'debug.prey.qa_neuromods', 'debug.prey.qa_health',
    'debug.prey.qa_timescale', 'debug.prey.qa_give', 'debug.prey.qa_pack', 'debug.prey.qa_spawn',
    'debug.prey.qa_goto', 'debug.prey.qa_map', 'debug.prey.qa_quickload', 'debug.prey.qa_reload',
    'debug.prey.qa_allow', 'debug.prey.qa_cmd', 'debug.prey.qa_travel',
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


def wait_title(timeout=120, edition=None):
    """The title screen is up: the game played its attract sound (fscommand log, debug.prey.fslog=1,
    which start() sets). The title has a Bink background now, so no screenshot comparison.
    Whiplash may not emit the base attract name; after the first frame, accept its attract
    state or a live process that has already drawn for 25 seconds."""
    t0 = time.monotonic()
    first_at = None
    while time.monotonic() - t0 < timeout:
        p = pid()
        if p and b'PREY_FIRST_FRAME' in adb('logcat', '-d', '--pid=' + p, '-s', 'PreyPort'):
            if first_at is None:
                first_at = time.monotonic()
            log = native_log()
            if 'Play_Shell_Attract_Open' in log or 'PREY_TOUCH_ATTRACT_STATE open' in log:
                time.sleep(1.5)
                return time.monotonic() - t0
            if edition == 'whiplash' and time.monotonic() - first_at > 25:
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


def validate_slot(slot, edition=None):
    selected = edition or 'base'
    if selected not in ('base', 'whiplash'):
        raise ValueError(f'unsupported QA edition: {selected}')
    pattern = r'Campaign([0-2])/([A-Za-z0-9_-]+)' if selected == 'base' else r'Mooncrash(0)/(campaign[0-9]+)'
    match = re.fullmatch(pattern, slot)
    if not match:
        raise ValueError(f'invalid {selected} QA slot: {slot}')
    return selected, int(match[1])


def open_whiplash_save():
    # Mooncrash resumes its staged simulation through Continue, not base campaign tabs.
    key('KEYCODE_ENTER')
    time.sleep(2.5)
    key('KEYCODE_ENTER')


def load(slot, out=None, props=(), timeout=300, game_cfg=None, tap_only=False, close_tutorials=False, on_world=None, edition=None, saves=None, title_only=False):
    """Stage, start, load the slot. Returns a dict with timings (seconds)."""
    edition, campaign = validate_slot(slot, edition)
    out = Path(out) if out else None
    if edition:
        set_launcher_edition(edition)
    if saves:
        stage_tree(saves, 'SaveGames/' + slot)
    else:
        stage('SaveGames/' + slot, game_cfg=game_cfg)
    start(props)
    result = {'slot': slot, 'edition': edition}
    result['title_s'] = round(wait_title(edition=edition), 1)
    if title_only:
        log = native_log()
        result['phase'] = 'title'
        result['stops'] = stops(log)[-3:]
        if out:
            out.mkdir(parents=True, exist_ok=True)
            shot(out / 'title.png')
            (out / 'native.log').write_text(log, encoding='utf-8')
        return result
    time.sleep(2)
    if edition == 'whiplash':
        open_whiplash_save()
    else:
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
        live_world = world_is_live(log_tail(120000))
        _, image = screen() if not live_world else (None, None)
        if live_world:
            # World frames are already up. Return so the profiler window covers the fight
            # instead of the death screen that follows a long prompt poll.
            result['load_s'] = round(time.monotonic() - t0, 1)
            result['early_world'] = True
            result['prompt_tries'] = 0
            result['phase'] = 'world'
            break
        if image is not None and post_load_prompt(image):
            result['load_s'] = round(time.monotonic() - t0, 1)
            result['early_world'] = False
            if out:
                shot(out / 'prompt.png')
            # "Press any key/button" ignores input during its intro and does not take taps: press ENTER
            # (a camera swipe also works) until the prompt is gone.  touch_shown() alone returned while
            # the prompt was still up (2026-11-21), so the screen decides.
            t1 = time.monotonic()
            tries = 0
            completed = False
            while time.monotonic() - t1 < 40:
                if world_is_live(log_tail(120000)):
                    result['early_world'] = True
                    completed = True
                    break
                _, shown = screen()
                if shown is not None and not post_load_prompt(shown) and touch_shown(pid()):
                    completed = True
                    break
                if close_tutorials and shown is not None and tutorial_popup(shown):
                    tap(.830, .10)
                elif tries % 2 == 0:
                    key('KEYCODE_ENTER')
                else:
                    swipe(.70, .45, .74, .46, 300)
                tries += 1
                time.sleep(0.4)
            result['prompt_tries'] = tries
            if not result.get('early_world'):
                time.sleep(1.5)
            result['phase'] = 'world' if completed else 'prompt_timeout'
            break
        time.sleep(0.4)
    if result['phase'] == 'world' and on_world is not None:
        on_world()
    # A full read of native-qa.log is multi-megabyte and stalls the Lobby fight
    # long enough for the mimic to kill the player before the profiler window.
    log = log_tail(16000) if result.get('early_world') else native_log()
    # Play prefers a complete, accessible /sdcard/Prey_2017 installation, then
    # reads the legacy layout in place. Custom folders and archives report their own root.
    root = re.search(r'^PREY_GAME_ROOT (.+)$', log, re.MULTILINE)
    if root:
        result['game_root'] = root.group(1).strip()
    result['stops'] = stops(log)[-3:]
    result['ui_modes'] = ui_modes(log)[-6:]
    if out:
        out.mkdir(parents=True, exist_ok=True)
        if not result.get('early_world'):
            shot(out / 'after-load.png')
        (out / 'native.log').write_text(log, encoding='utf-8')
    return result


def travel(level, entry=None):
    """Queue one base-game retail transition in the running disposable QA session.

    The native bridge polls while a player is live. A queued marker is an
    acknowledgement; callers must separately wait for the requested world.
    """
    if shell('getprop debug.prey.qa_profile').strip() != b'1' or not pid():
        raise RuntimeError('travel requires a running disposable QA profile')
    log = native_log()
    if 'PREY_PROFILE selected=profile-qa' not in log:
        raise RuntimeError('travel requires a profile-qa session selected at launch')
    if 'PREY_EDITION id=base ' not in log:
        raise RuntimeError('travel is available only in the base edition')
    request = level + (',' + entry if entry else '')
    if not request or len(request.encode('utf-8')) > 91 or any(c in request for c in '\n\r\0'):
        raise ValueError('invalid travel request')
    # Empty must be observed before an identical request can be repeated.
    shell('setprop debug.prey.qa_travel ""')
    time.sleep(1.2)
    frames = [line for line in log_tail(16000).splitlines() if line.startswith('PREY_PT ')]
    if not frames or 'scene=world ' not in frames[-1] or not touch_shown(pid()):
        raise RuntimeError('travel requires live gameplay')
    shell('setprop debug.prey.qa_travel ' + shlex.quote(request))
    return {'request': request, 'phase': 'requested'}


def stop(edition=None):
    shell(f'am force-stop {PACKAGE}; ' + '; '.join(f'setprop {k} ""' for k in sorted(QA_PROPS)))
    if edition:
        set_launcher_edition(edition)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--device')
    parser.add_argument('--edition', choices=('base', 'whiplash'), help='launcher option.edition / PORT_OPTION_EDITION')
    sub = parser.add_subparsers(dest='cmd', required=True)
    p = sub.add_parser('load')
    p.add_argument('slot')
    p.add_argument('--out', type=Path)
    p.add_argument('--prop', action='append', default=[], help='k=v system property for this run')
    p.add_argument('--game-cfg', type=Path)
    p.add_argument('--saves', type=Path, help='PC Prey directory with SaveGames/ and Profiles/')
    p.add_argument('--title-only', action='store_true', help='stop once the title screen is up')
    p = sub.add_parser('travel', help='base retail level transition in live QA gameplay')
    p.add_argument('level')
    p.add_argument('--entry')
    sub.add_parser('stop')
    args = parser.parse_args()
    if not (args.device or device):
        parser.error('device required: --device or PREY_DEVICE')
    if args.cmd == 'load':
        validate_slot(args.slot, args.edition)
    connect(args.device)
    if args.cmd == 'load':
        props = [tuple(item.split('=', 1)) for item in args.prop]
        print(json.dumps(load(args.slot, args.out, props, game_cfg=args.game_cfg, edition=args.edition, saves=args.saves, title_only=args.title_only), ensure_ascii=False))
    elif args.cmd == 'travel':
        if args.edition == 'whiplash':
            parser.error('travel is base-only until the Mooncrash transition ABI is verified')
        print(json.dumps(travel(args.level, args.entry), ensure_ascii=False))
    else:
        stop(args.edition)
