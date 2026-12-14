"""Replay the CFG-audited spin-load acquire / unlock-store release repairs.

The companion catalog pins original guest instruction addresses and complete
disassembly, not generated C line numbers or unit packing. Both canonical and
restricted source shapes are supported; overlapping fragments are all patched.
Only rdN/wrN at cataloged instructions change; guest CFG and PGO hashes survive.

python tools/fix_spin_acquire.py --edition base [--check]
python tools/fix_spin_acquire.py --edition whiplash --tree path [--check]
--check exits 1 when repairs remain and never writes. Unexpected lowerings fail.
"""
import argparse
import json
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
CATALOG = Path(__file__).with_name('fix_spin_acquire_sites.json')
COMMENT = re.compile(r'/\* ([0-9A-F]{12}): (.*?) \*/')
INCLUDE = '#include "spin/cpu64_spin.h"\n'


def catalog(edition):
    return json.loads(CATALOG.read_text(encoding='utf-8'))[edition]['sites']


def transform(text, sites):
    """Return repaired text and number of instruction occurrences changed."""
    lines = text.splitlines(keepends=True)
    changed = 0
    uses = False
    for i, line in enumerate(lines):
        m = COMMENT.search(line)
        if not m or m[1] not in sites:
            continue
        site = sites[m[1]]
        if m[2] != site['asm']:
            raise ValueError('instruction mismatch at %s: %s' % (m[1], m[2]))
        old = site['helper']
        new = old + ('_acq' if old.startswith('rd') else '_rel')
        code = line[:m.start()]
        if re.search(r'\b' + new + r'\(', code):
            uses = True
            continue
        count = len(re.findall(r'\b' + old + r'\(', code))
        if count != 1:
            raise ValueError('unexpected lowering at %s (%s count=%d)' % (m[1], old, count))
        lines[i] = re.sub(r'\b' + old + r'\(', new + '(', code) + line[m.start():]
        changed += 1
        uses = True
    out = ''.join(lines)
    if uses and INCLUDE.strip() not in out:
        # A declaration/include only: no additional branch in any lifted body.
        match = re.search(r'^#include "cpu64.h"\r?\n', out, re.M)
        if not match:
            raise ValueError('missing cpu64.h include')
        newline = '\r\n' if match[0].endswith('\r\n') else '\n'
        out = out[:match.end()] + INCLUDE.rstrip('\n') + newline + out[match.end():]
    return out, changed


def repair_tree(tree, edition, check=False, paths=None):
    sites = catalog(edition)
    count = units = 0
    seen = set()
    for path in sorted(paths if paths is not None else Path(tree).glob('recomp_funcs_*.c')):
        text = path.read_bytes().decode('utf-8')
        seen.update(m[1] for m in COMMENT.finditer(text) if m[1] in sites)
        out, n = transform(text, sites)
        if out != text:
            units += 1
            count += n
            if not check:
                path.write_bytes(out.encode('utf-8'))
            print('FIX_SPIN_ACQUIRE %s sites=%d%s' % (path.name, n, ' check' if check else ''), flush=True)
    if paths is None and sites.keys() - seen:
        raise ValueError('catalog instructions missing from %s: %s' % (tree, sorted(sites.keys() - seen)[:10]))
    return units, count


def main():
    from prey_editions import edition
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--edition', choices=('base', 'whiplash', 'both'), default='both')
    ap.add_argument('--tree', type=Path)
    ap.add_argument('--check', action='store_true')
    args = ap.parse_args()
    if args.tree and args.edition == 'both':
        ap.error('--tree requires one --edition')
    total = 0
    for name in ('base', 'whiplash') if args.edition == 'both' else (args.edition,):
        selected = edition(name)
        for tree in (args.tree,) if args.tree else (selected['generated'], selected['restricted']):
            units, count = repair_tree(tree, name, args.check)
            total += units
            print('FIX_SPIN_ACQUIRE edition=%s tree=%s units=%d sites=%d' % (name, tree, units, count))
    raise SystemExit(1 if args.check and total else 0)


if __name__ == '__main__':
    main()
