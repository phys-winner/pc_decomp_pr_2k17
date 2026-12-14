"""Post-lift guard for the renderer bump allocator's zero stride.

Keyed by the guest address of `mov r11d, dword ptr [rax + r8 + 0x74]`, not by
C line numbers. Both canonical and restricted shapes are patched. A zero
stride is the pool reset's own store (rebind zeroes the bucket, then inits
it). Between those two calls the rebind thread enters an indirect
`jmp [vtable+0x20]` (MC L_0001810254E0, base L_0001810020A0), so a wait in
the allocator can deadlock the job the rebind is joining. This pass therefore
does not spin: it re-reads the stride once with acquire and, if it is still
0, publishes {base=0, index=0, count=0} and returns. L_000181024980 /
L_000181001540 skip that count.

python tools/fix_zero_stride_guard.py --edition base [--check]
python tools/fix_zero_stride_guard.py --edition whiplash --tree path [--check]
--check exits 1 when repairs remain and never writes. A missing or repeated
site fails.
"""
import argparse
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
INCLUDE = '#include "spin/cpu64_spin.h"\n'
LOAD_ASM = 'mov r11d, dword ptr [rax + r8 + 0x74]'
COMMENT = re.compile(r'/\* ([0-9A-F]{12}): (.*?) \*/')

# Stride load, then the conditional div and the unconditional div.
SITES = {
    'whiplash': {
        'load': '000180ECAAAD',
        'divs': ('000180ECAAD1', '000180ECAB07'),
    },
    'base': {
        'load': '000180EA719D',
        'divs': ('000180EA71C1', '000180EA71F7'),
    },
}


def _newline(text):
    return '\r\n' if '\r\n' in text else '\n'


def _guard(addr, newline):
    # rcx is dead until `mov ecx, r11d` in the bump loop. rbx is the bucket
    # index saved at [rsp+8]; the out pointer is the home slot [rsp+0x28].
    body = (
        '    if (R32(c->r11) == 0) { /* fx20-zero-stride %s */\n'
        '        SET32(c->r11, rd32_acq((c->rax + c->r8*1 + 0x74ull))); /* fx20 re-read acquire; no yield */\n'
        '        if (R32(c->r11) == 0) {\n'
        '            SET64(c->rcx, rd64((c->rsp + 0x28ull)));\n'
        '            SET64(c->rbx, rd64((c->rsp + 0x8ull)));\n'
        '            wr64((c->rcx), (uint64_t)(0ull));\n'
        '            wr32((c->rcx + 0x8ull), (uint32_t)(0u));\n'
        '            wr32((c->rcx + 0xCull), (uint32_t)(0u));\n'
        '            extern void prey_zero_stride_note(uint64_t site);\n'
        '            prey_zero_stride_note(0x%sull);\n'
        '            c->rsp += 8; return;\n'
        '        }\n'
        '    }\n'
    ) % (addr, addr)
    return body.replace('\n', newline)


def transform(text, edition):
    """Return repaired text and 1 if this text gained a guard, else 0.

    The edition's load site must occur exactly once, with both div sites.
    """
    site = SITES[edition]
    load = site['load']
    lines = text.splitlines(keepends=True)
    hits = []
    divs = {addr: 0 for addr in site['divs']}
    for i, line in enumerate(lines):
        m = COMMENT.search(line)
        if not m:
            continue
        if m[1] == load:
            if m[2] != LOAD_ASM:
                raise ValueError('instruction mismatch at %s: %s' % (load, m[2]))
            if 'rd32(' not in line[:m.start()] or line[:m.start()].count('rd32(') != 1:
                raise ValueError('unexpected stride load lowering at %s' % load)
            hits.append(i)
        elif m[1] in divs:
            if 'guest_divide(' not in line[:m.start()]:
                raise ValueError('unexpected div lowering at %s' % m[1])
            divs[m[1]] += 1
    if len(hits) != 1:
        raise ValueError('stride load %s found %d times' % (load, len(hits)))
    for addr, count in divs.items():
        if count != 1:
            raise ValueError('div %s found %d times' % (addr, count))
    i = hits[0]
    newline = _newline(text)
    marker = 'fx20-zero-stride %s' % load
    guard = _guard(load, newline)
    nxt = lines[i + 1] if i + 1 < len(lines) else ''
    changed = 0
    if marker not in nxt:
        lines.insert(i + 1, guard)
        changed = 1
    else:
        start = i + 1
        depth = 0
        end = start
        while end < len(lines):
            depth += lines[end].count('{') - lines[end].count('}')
            end += 1
            if depth == 0:
                break
        else:
            raise ValueError('unclosed zero-stride guard at %s' % load)
        if ''.join(lines[start:end]) != guard:
            lines[start:end] = [guard]
            changed = 1
    out = ''.join(lines)
    if INCLUDE.strip() not in out:
        match = re.search(r'^#include "cpu64.h"\r?\n', out, re.M)
        if not match:
            raise ValueError('missing cpu64.h include')
        out = out[:match.end()] + INCLUDE.rstrip('\n') + newline + out[match.end():]
    return out, changed


def repair_tree(tree, edition, check=False, paths=None):
    site = SITES[edition]['load']
    count = units = 0
    seen = 0
    files = list(paths) if paths is not None else sorted(Path(tree).glob('recomp_funcs_*.c'))
    for path in files:
        text = path.read_bytes().decode('utf-8')
        if ('/* %s:' % site) not in text:
            continue
        seen += text.count('/* %s:' % site)
        out, n = transform(text, edition)
        if out != text:
            units += 1
            count += n
            if not check:
                path.write_bytes(out.encode('utf-8'))
            print('FIX_ZERO_STRIDE %s sites=%d%s' % (path.name, n, ' check' if check else ''), flush=True)
    if paths is None and seen != 1:
        raise ValueError('stride load %s found %d times in %s' % (site, seen, tree))
    if paths is not None and seen not in (0, 1):
        raise ValueError('stride load %s found %d times in the given paths' % (site, seen))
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
            print('FIX_ZERO_STRIDE edition=%s tree=%s units=%d sites=%d' % (name, tree, units, count))
    raise SystemExit(1 if args.check and total else 0)


if __name__ == '__main__':
    main()
