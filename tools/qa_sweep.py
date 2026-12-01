"""Load every save (or every level through "+map") in the isolated QA profile, play ~25 s with
camera turns and movement, and record load time, frame rate, memory, temperature and crashes.

    python -X utf8 tools/qa_sweep.py saves  [--out build/sweep/saves]  [slot ...]
    python -X utf8 tools/qa_sweep.py levels [--out build/sweep/levels] [level ...]

Results: <out>/results.jsonl (one row per case) and <out>/<case>/{world.png,end.png,native.log}.
The world is "entered" when GameActivity shows the touch controls (PREY_TOUCH_CONTROLS shown=1:
the game hides its cursor and draws the world).
"""
import argparse
import json
import re
import subprocess
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import qa_play as q  # noqa: E402

LEVELS = ['campaign/research/lobby', 'campaign/research/simulationlabs', 'campaign/research/prototype',
          'campaign/research/psychotronics', 'campaign/research/zerog_utilitytunnels',
          'campaign/research/shuttlebay', 'campaign/station/exterior', 'campaign/executive/arboretum',
          'campaign/executive/bridge', 'campaign/executive/corporateit', 'campaign/executive/crewfacilities',
          'campaign/engineering/cargobay', 'campaign/engineering/lifesupport',
          'campaign/engineering/powersource', 'campaign/endgame', 'campaign/playergenderselect']


def touch_shown(pid):
    out = q.adb('logcat', '-d', '--pid=' + pid, '-s', 'PreyPort').decode(errors='replace')
    states = re.findall(r'PREY_TOUCH_CONTROLS shown=(\d)', out)
    return states[-1] == '1' if states else False


def temps():
    out = q.shell('cat /sys/class/thermal/thermal_zone*/type /sys/class/thermal/thermal_zone*/temp 2>/dev/null').decode(errors='replace').split()
    n = len(out) // 2
    zones = dict(zip(out[:n], out[n:]))
    cpu = [int(v) / 1000 for k, v in zones.items() if k.startswith('cpu') and v.lstrip('-').isdigit()]
    return round(max(cpu), 1) if cpu else None


def pss_mb(pid):
    out = q.shell(f'dumpsys meminfo {pid} | grep -E "TOTAL PSS|TOTAL:"').decode(errors='replace')
    m = re.search(r'TOTAL(?: PSS)?:\s+(\d+)', out)
    return round(int(m.group(1)) / 1024) if m else None


def presents(log):
    return [int(x) for x in re.findall(r'^PREY_PRESENT ns=(\d+)', log, re.M)]


def frame_stats(ns):
    if len(ns) < 3:
        return {}
    gaps = sorted((b - a) / 1e6 for a, b in zip(ns, ns[1:]))
    span = (ns[-1] - ns[0]) / 1e9
    worst = gaps[-max(1, len(gaps) // 100):]
    return {'frames': len(ns), 'fps': round((len(ns) - 1) / span, 1),
            'median_ms': round(gaps[len(gaps) // 2], 1), 'p99_ms': round(gaps[int(len(gaps) * .99)], 1),
            'low1_fps': round(1000 / (sum(worst) / len(worst)), 1), 'max_ms': round(gaps[-1], 1)}


def play(seconds):
    """Camera turns (right half) and stick walks (left zone) through the touch controls."""
    w, h = q.width, q.height
    t0 = time.monotonic()
    i = 0
    while time.monotonic() - t0 < seconds:
        if not q.pid():
            return
        if i % 3 == 2:
            q.shell(f'input swipe {int(w*.16)} {int(h*.77)} {int(w*.16)} {int(h*.62)} 1500')   # walk forward
        else:
            sign = 1 if i % 2 == 0 else -1
            q.shell(f'input swipe {int(w*.62)} {int(h*.45)} {int(w*(.62+.14*sign))} {int(h*(.45+.03*sign))} 700')
        i += 1


def run_case(name, out, stage_slot, props, confirm, play_seconds):
    folder = out / name.replace('/', '-')
    folder.mkdir(parents=True, exist_ok=True)
    result = {'case': name}
    q.stage('SaveGames/' + stage_slot)
    q.start(props)
    t_start = time.monotonic()
    if confirm:
        try:
            result['title_s'] = round(q.wait_title(timeout=150), 1)
        except RuntimeError as error:
            result['phase'] = 'title-failed'
            result['error'] = str(error)
    else:
        time.sleep(5)       # "+map": no title; the level loads at start
    t_load = time.monotonic()
    if 'phase' not in result and confirm:
        time.sleep(2)
        campaign = int(re.search(r'Campaign(\d+)', stage_slot).group(1))
        q.open_load_menu(campaign)
        q.tap(.386, .29)
        time.sleep(2)
        q.tap(.457, .617)
        t_load = time.monotonic()
    pid = q.pid()
    entered = False
    deadline = time.monotonic() + 300
    while 'phase' not in result and time.monotonic() < deadline:
        pid = q.pid()
        if not pid:
            result['phase'] = 'exited-loading'
            break
        _, image = q.screen()
        if image is not None and q.post_load_prompt(image):
            result.setdefault('load_s', round(time.monotonic() - t_load, 1))
            prompts = result.get('prompt_presses', 0)
            result['prompt_presses'] = prompts + 1
            time.sleep(1.5)
            # A tap is a click; after a "+map" start only a key may count.
            [lambda: q.tap(.5, .5), lambda: q.key('KEYCODE_ENTER'), lambda: q.key('KEYCODE_SPACE')][prompts % 3]()
            time.sleep(1.5)
            continue
        if touch_shown(pid):
            result.setdefault('load_s', round(time.monotonic() - t_load, 1))
            entered = True
            break
        # The world is drawn but a tutorial card or a dialog holds the pointer: Esc closes it.
        log = q.native_log()
        drawn = re.findall(r'PREY_UI_DRAWS draws=\d+ world=(\d)', log)
        if 'prompt_presses' in result and drawn and drawn[-1] == '1':
            result['dialog_escapes'] = result.get('dialog_escapes', 0) + 1
            if result['dialog_escapes'] <= 6:
                q.key('KEYCODE_ESCAPE')
                time.sleep(2)
        time.sleep(1)
    if entered:
        result['phase'] = 'world'
        time.sleep(2)
        q.shot(folder / 'world.png')
        before = presents(q.native_log())
        mark = before[-1] if before else 0
        result['temp_start'] = temps()
        play(play_seconds)
        log = q.native_log()
        result['play'] = frame_stats([x for x in presents(log) if x > mark])
        result['temp_end'] = temps()
        if q.pid():
            result['pss_mb'] = pss_mb(q.pid())
            q.shot(folder / 'end.png')
        else:
            result['phase'] = 'exited-playing'
    elif 'phase' not in result:
        result['phase'] = 'load-timeout'
        q.shot(folder / 'end.png')
    log = q.native_log()
    (folder / 'native.log').write_text(log, encoding='utf-8')
    result['stops'] = q.stops(log)[-3:]
    result['total_s'] = round(time.monotonic() - t_start, 1)
    return result


if __name__ == '__main__':
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('mode', choices=('saves', 'levels'))
    ap.add_argument('cases', nargs='*')
    ap.add_argument('--out', type=Path)
    ap.add_argument('--play', type=int, default=25)
    ap.add_argument('--cool', type=float, default=45.0, help='wait while the CPU is hotter than this (C)')
    args = ap.parse_args()
    q.connect()
    out = args.out or Path('build/sweep') / args.mode
    out.mkdir(parents=True, exist_ok=True)
    if args.mode == 'saves':
        listing = subprocess.run([sys.executable, '-X', 'utf8', 'tools/qa_saves.py', '--list'], capture_output=True, text=True).stdout
        cases = args.cases or list(json.loads(listing))
    else:
        cases = args.cases or LEVELS
    try:
        for case in cases:
            for _ in range(12):
                t = temps()
                if t is None or t < args.cool:
                    break
                q.shell(f'am force-stop {q.PACKAGE}')
                time.sleep(10)
            try:
                if args.mode == 'saves':
                    row = run_case(case, out, case, [], True, args.play)
                else:
                    row = run_case(case, out, 'Campaign1/manual0', [('debug.fp.args', '+map ' + case)], False, args.play)
            except Exception as error:  # adb trouble or a script bug: record it, go on
                row = {'case': case, 'phase': 'harness-error', 'error': str(error)[:300]}
            print(json.dumps(row, ensure_ascii=False), flush=True)
            with (out / 'results.jsonl').open('a', encoding='utf-8') as f:
                f.write(json.dumps(row, ensure_ascii=False) + '\n')
    finally:
        q.shell('setprop debug.fp.args ""'); q.stop()
