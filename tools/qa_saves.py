"""Test Prey base-game saves from a local archive without editing the live profile.

Requires an installed APK with debug.prey.qa_profile and Pillow on the host.
Use --list to print the matrix. Final screenshots require visual verification.
"""
from port_storage import read_port_file

import argparse
import base64
import io
import json
from pathlib import Path
import re
import shlex
import subprocess
import tarfile
import time
from xml.etree import ElementTree

from PIL import Image, ImageChops, ImageFilter, ImageStat

PACKAGE = 'com.prey.staticrecomp'
ACTIVITY = PACKAGE + '/.GameActivity'
PROFILE = 'files/profile-qa/Saved Games/Arkane Studios/Prey'


def adb(*args, data=None):
    if data is not None and args and args[0] == 'shell' and (b'\x1a' in data or b'\r' in data):
        # Windows adb reads `adb shell` stdin in text mode: it stops at the first 0x1A and turns
        # CRLF into LF. A raw tar piped this way truncated a 19 MB driver to 1136 bytes (2026-12-13).
        raise ValueError('binary stdin through adb shell is corrupted on Windows; base64-encode it '
                         '(see _write_runas) or adb push a file')
    p = subprocess.run(['adb', '-s', device, *args], input=data, capture_output=True, timeout=30)
    if p.returncode:
        raise RuntimeError(p.stderr.decode(errors='replace').strip() or str(args))
    return p.stdout


def shell(command):
    return adb('shell', command)


def tap(x, y):
    shell(f'input tap {round(x * width)} {round(y * height)}')


def confirm_touch():
    tap(.50, .90)  # The port's separate bottom-center Enter control.


def private_read(path):
    try:
        return adb('exec-out', 'run-as', PACKAGE, 'cat', shlex.quote(path))
    except RuntimeError:
        return b''


def screen():
    raw = adb('exec-out', 'screencap', '-p')
    image = Image.open(io.BytesIO(raw)).convert('RGB')
    if image.width < image.height:
        return raw, None
    return raw, image.resize((1000, 455))


def prompt(image):
    # Exclude the left/right touch controls and the FPS counter (top left, up to x~400); they remain
    # visible on an in-session reload. Prey's post-load prompt has an otherwise black frame and a
    # bright lower-right label.
    return (ImageStat.Stat(image.crop((420, 110, 785, 350))).mean[0] < 1 and
            ImageStat.Stat(image.crop((680, 387, 830, 405))).mean[0] > 16)


def stage(source, slot):
    buffer = io.BytesIO()
    with tarfile.open(fileobj=buffer, mode='w') as target:
        for info in source:
            if info.isfile() and (info.name.startswith(slot + '/') or info.name.startswith('Profiles/')):
                target.addfile(info, source.extractfile(info))
        if game_cfg is not None:
            # The player's own CryEngine settings (sys_spec etc.) instead of a regenerated default.
            data = game_cfg.read_bytes()
            info = tarfile.TarInfo('game.cfg')
            info.size, info.mode = len(data), 0o644
            target.addfile(info, io.BytesIO(data))
    # Only the dedicated QA tree is replaced. The app is stopped before doing this.
    path = shlex.quote(PROFILE)
    remote = (f'rm -rf files/profile-qa && mkdir -p {path} && '
              f'base64 -d > files/profile-qa/input.tar && tar -xf files/profile-qa/input.tar -C {path} '
              '&& rm files/profile-qa/input.tar')
    adb('shell', '-T', f'run-as {PACKAGE} sh -c {shlex.quote(remote)}', data=base64.b64encode(buffer.getvalue()))


def death_menu(image, reference):
    # Compare the static "NO LIFE SIGNS" label, not the animated selection or tip.
    if image is None or reference is None:
        return False
    roi = (236, 191, 436, 228)
    actual = image.crop(roi).filter(ImageFilter.FIND_EDGES)
    expected = reference.crop(roi).filter(ImageFilter.FIND_EDGES)
    difference = ImageStat.Stat(ImageChops.difference(actual, expected)).mean[2]
    return difference < 1.5 and ImageStat.Stat(actual).mean[2] > 2


def attempt(source, slot, timeout, initial_wait, post_load_seconds, death_reference=None,
            touch_save=False, title_reference=None):
    folder = output / slot.replace('/', '-')
    folder.mkdir(exist_ok=True)
    shell(f'am force-stop {PACKAGE}')
    stage(source, slot)
    shell('input keyevent KEYCODE_WAKEUP')
    shell(f'am start -n {ACTIVITY}')
    deadline = time.monotonic() + initial_wait
    while time.monotonic() < deadline:
        pid = shell(f'pidof {PACKAGE} || true').strip()
        # The first Vulkan image can be black. A retail patch can also change the shell GFX.
        if pid.isdigit() and b'PREY_FIRST_FRAME' in adb('logcat', '-d', '--pid=' + pid.decode(), '-s', 'PreyPort'):
            if title_reference is None:
                if b'PREY_FLAT_MENU verified danielle_shell.gfx' in read_port_file(adb, PACKAGE, 'native-qa.log'):
                    break
            else:
                _, image = screen()
                roi = (286, 144, 716, 305)
                if image is not None and ImageStat.Stat(ImageChops.difference(
                        image.crop(roi), title_reference.crop(roi))).mean[0] < 7:
                    break
        time.sleep(1)
    else:
        native = read_port_file(adb, PACKAGE, 'native-qa.log')
        (folder / 'native.log').write_bytes(native)
        stops = [line for line in native.decode(errors='replace').splitlines() if line.startswith('STOP ')]
        return {'result': 'crash' if stops else 'no-first-frame', 'prompt': False, 'copied': False, 'stops': stops[-4:]}
    time.sleep(3)
    confirm_touch()  # Title screen
    time.sleep(2)
    tap(.347, .395)  # Load Game
    time.sleep(2)
    campaign = int(re.search(r'Campaign(\d+)', slot).group(1))
    tap((.518, .639, .762)[campaign], .088)
    time.sleep(1)
    tap(.386, .29)   # only save in the selected campaign
    time.sleep(1)
    if touch_save:
        (folder / 'row-tap.png').write_bytes(screen()[0])
        tap(.457, .617)  # Retail “Confirm” in the dialog, not the port's Enter overlay.
    else:
        confirm_touch()
        time.sleep(2)
        confirm_touch()  # ensure the original confirmation receives Enter
    time.sleep(2)
    (folder / 'selected.png').write_bytes(screen()[0])
    deadline = time.monotonic() + timeout
    prompted = False
    result = 'timeout'
    while time.monotonic() < deadline:
        if not shell(f'pidof {PACKAGE} || true').strip():
            result = 'process-exited'
            break
        raw, image = screen()
        if image is not None and prompt(image):
            (folder / 'prompt.png').write_bytes(raw)
            prompted = True
            result = 'post-load-prompt-stuck'
            for _ in range(4):
                confirm_touch()
                time.sleep(5)
                if not shell(f'pidof {PACKAGE} || true').strip():
                    result = 'process-exited'
                    break
                _, entered = screen()
                if entered is not None and not prompt(entered) and ImageStat.Stat(entered.crop((110, 110, 850, 350))).mean[0] > 6:
                    result = 'world-candidate'
                    break
            break
        time.sleep(5)
    (folder / 'final.png').write_bytes(screen()[0])
    if result == 'world-candidate':
        exterior_tutorial = slot == 'SaveGames/Campaign2/autosave2'
        if exterior_tutorial:
            tap(.832, .095)  # Close the zero-gravity tutorial with the menu pointer.
            time.sleep(.2)
            (folder / 'after-tutorial.png').write_bytes(screen()[0])
        tap(.105, .10)  # Enable Play controls; the swipe should rotate the world camera.
        if exterior_tutorial:
            ax, ay = int(width*.967), int(height*.429)
            shell(f'input swipe {ax} {ay} {ax} {ay} 450')  # Also try a held RMB.
            time.sleep(1)
        shell(f'input swipe {int(width*.73)} {int(height*.40)} {int(width*.85)} {int(height*.43)} 420')
        time.sleep(post_load_seconds)
        raw, image = screen()
        (folder / 'look.png').write_bytes(raw)
        if not shell(f'pidof {PACKAGE} || true').strip():
            result = 'process-exited'
        elif death_menu(image, death_reference):
            result = 'reload-timeout'
            confirm_touch()  # Highlighted "Load Last Saved Game".
            deadline = time.monotonic() + timeout
            while time.monotonic() < deadline:
                if not shell(f'pidof {PACKAGE} || true').strip():
                    result = 'reload-process-exited'
                    break
                raw, image = screen()
                if image is not None and prompt(image):
                    result = 'reload-reached-prompt'
                    break
                time.sleep(2)
            (folder / 'reload.png').write_bytes(screen()[0])
    native = read_port_file(adb, PACKAGE, 'native-qa.log')
    (folder / 'native.log').write_bytes(native)
    (folder / 'Game.log').write_bytes(read_port_file(adb, PACKAGE, 'profile-Game.log', PROFILE + '/Game.log'))
    lines = native.decode(errors='replace').splitlines()
    copied = any(line.startswith('COPY_FILE ok=1 ') and f'/{slot}/'.lower() in line.lower() for line in lines)
    stops = [line for line in lines if line.startswith('STOP ')]
    if not copied and not stops:
        result = 'save-not-selected'
    return {'result': 'crash' if stops else result, 'prompt': prompted, 'copied': copied, 'stops': stops[-4:]}


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--device', help='adb serial; needed unless --list')
    parser.add_argument('--archive', type=Path, default=Path('build/prey-pc-saves-import.tar'))
    parser.add_argument('--out', type=Path, default=Path('build/save-qa'))
    parser.add_argument('--list', action='store_true')
    parser.add_argument('--timeout', type=int, default=210)
    parser.add_argument('--initial-wait', type=int, default=100, help='seconds to wait for the title UI')
    parser.add_argument('--renderer', choices=('native_vulkan', 'native_turnip'), help='temporarily override the Vulkan driver')
    parser.add_argument('--post-load-seconds', type=int, default=8)
    parser.add_argument('--death-reference', type=Path, help='English NO LIFE SIGNS screenshot; enables isolated reload check')
    parser.add_argument('--touch-save', action='store_true', help='tap the save row and retail confirmation; do not use the Enter overlay for these')
    parser.add_argument('--title-reference', type=Path, help='title screenshot for retail assets whose shell does not match the flat-menu signature')
    parser.add_argument('--game-cfg', type=Path, help="copy this game.cfg (CryEngine settings) into the QA profile")
    parser.add_argument('slots', nargs='*', help='e.g. Campaign0/autosave1; empty = all base-game saves')
    args = parser.parse_args()
    if not args.list and not args.device:
        parser.error('--device is required')
    device, output, game_cfg = args.device, args.out, args.game_cfg
    with tarfile.open(args.archive) as source:
        matrix = {}
        for item in source.getmembers():
            if item.isfile() and re.fullmatch(r'SaveGames/Campaign\d+/[^/]+/save.meta', item.name):
                matrix[item.name.removeprefix('SaveGames/').removesuffix('/save.meta')] = dict(ElementTree.parse(source.extractfile(item)).getroot().attrib)
        if args.list:
            print(json.dumps(matrix, indent=2))
            raise SystemExit(0)
        cases = args.slots or list(matrix)
        if missing := set(cases) - set(matrix):
            parser.error(f'unknown saves: {sorted(missing)}')
        dimensions = re.findall(rb'(\d+)x(\d+)', shell('wm size'))
        width, height = sorted(map(int, dimensions[-1]), reverse=True)
        if shell('getprop debug.prey.qa_profile').strip() != b'1':
            parser.error('enable debug.prey.qa_profile first; do not test in the live profile')
        output.mkdir(parents=True, exist_ok=True)
        death_reference = None
        if args.death_reference:
            with Image.open(args.death_reference) as image:
                death_reference = image.convert('RGB').resize((1000, 455))
        title_reference = None
        if args.title_reference:
            with Image.open(args.title_reference) as image:
                title_reference = image.convert('RGB').resize((1000, 455))
        previous_renderer = shell('getprop debug.prey.renderer').decode().strip()
        try:
            if args.renderer:
                shell('setprop debug.prey.renderer ' + args.renderer)
            for slot in cases:
                result = attempt(source, 'SaveGames/' + slot, args.timeout, args.initial_wait,
                                 args.post_load_seconds, death_reference, args.touch_save, title_reference)
                row = json.dumps({'slot': slot, 'meta': matrix[slot], 'observation': result}, ensure_ascii=False)
                print(row, flush=True)
                with (output / 'results.jsonl').open('a', encoding='utf-8') as log:
                    log.write(row + '\n')
        finally:
            shell(f'am force-stop {PACKAGE}; setprop debug.prey.qa_profile ""')
            if args.renderer:
                shell('setprop debug.prey.renderer ' + shlex.quote(previous_renderer))
