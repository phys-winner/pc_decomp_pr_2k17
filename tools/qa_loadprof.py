"""Profile a save load from the title menu: simpleperf over the whole load (QA profile).

    python -X utf8 tools/qa_loadprof.py Campaign1/manual0 --out build/perf/load1 [--seconds 45]

Prints the load time and the on-device report (per thread and per symbol).
"""
import argparse
import subprocess
import sys
import threading
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import qa_play as q  # noqa: E402

ap = argparse.ArgumentParser()
ap.add_argument('slot')
ap.add_argument('--out', type=Path, required=True)
ap.add_argument('--seconds', type=int, default=45)
ap.add_argument('--prop', action='append', default=[])
ap.add_argument('--graph', action='store_true', help='frame-pointer call graph; report inclusive time')
args = ap.parse_args()
q.connect()
args.out.mkdir(parents=True, exist_ok=True)
props = [tuple(p.split('=', 1)) for p in args.prop]
q.stage('SaveGames/' + args.slot)
q.start(props)
q.wait_title()
time.sleep(2)
campaign = int(args.slot.split('/')[0][-1])
q.open_load_menu(campaign)
q.tap(.386, .29)
time.sleep(2)
pid = q.pid()
rec = (f'rm -f /data/local/tmp/prey-load.data; /system/bin/simpleperf record --app {q.PACKAGE} -p {pid} '
       f'--duration {args.seconds} -f 1000 ' + ('--call-graph fp ' if args.graph else '') + '-o /data/local/tmp/prey-load.data 2>&1 | tail -1')
holder = {}
thread = threading.Thread(target=lambda: holder.setdefault('rec', q.shell(rec)))
thread.start()
time.sleep(0.5)
q.tap(.457, .617)                     # CONFIRM
t0 = time.monotonic()
load_s = None
while time.monotonic() - t0 < 240:
    if not q.pid():
        break
    _, image = q.screen()
    if image is not None and q.post_load_prompt(image):
        load_s = round(time.monotonic() - t0, 1)
        break
    time.sleep(0.5)
thread.join()
print('LOAD_S', load_s, holder.get('rec', b'').decode(errors='replace').strip())
reports = (('threads', 'comm', ''), ('symbols', 'comm,dso,symbol', ''))
if args.graph:
    reports += (('children', 'comm,symbol', '--children --no-show-ip -g caller --percent-limit 1.5 --max-stack 1 '),)
for name, sort, extra in reports:
    report = q.shell(f'/system/bin/simpleperf report -i /data/local/tmp/prey-load.data {extra}--sort {sort} --percent-limit 0.4 2>/dev/null | head -' + ('400' if extra else '70'))
    text = report.decode(errors='replace')
    (args.out / f'{name}.txt').write_text(text, encoding='utf-8')
    print(text)
(args.out / 'native.log').write_text(q.native_log(), encoding='utf-8')
