"""Close the lost-entry race of the engine's lock-free growing lists in the lifted sources.

See native/runtime64/spin/cpu64_list.h for the race.  Each site gets two changes: the size that the guest reads (and
drops) before the limit is kept, and after the last store of the unlocked path a check may go on to the guest's own
locked path, which writes the entry again.  Instruction addresses and texts are pinned; anything unexpected fails.

python tools/fix_list_growth.py --edition base|whiplash|both [--tree path] [--check]
"""
import argparse
import re
from pathlib import Path

COMMENT = re.compile(r'/\* ([0-9A-F]{12}): (.*?) \*/')
INCLUDE = '#include "spin/cpu64_list.h"'
# name, address of the limit read, then relative to it: size read, last unlocked store, locked path; texts of the first
# two; address of the growing size; register that restores rcx for the locked path (None: it loads rcx itself).  rcx is dead
# after the last store in all of them, so it is restored without a branch: a new `if` would lose the function's PGO counts.
SHAPES = {
    'permanent objects': (-8, 0x2A, 0x35, 'mov eax, dword ptr [rcx + 0x1110]', 'movsd qword ptr [rax + rdx*8 + 0x10], xmm1',
                          'c->rsi + 0x111Cull', 'rsi'),
    'temporary objects': (-9, 0x20, 0x29, 'mov ecx, dword ptr [rsi + 0x1068]', 'movups xmmword ptr [rax + rcx*8], xmm0',
                          'c->rsi + 0x1074ull', None),
    'render items': (-4, 0x2D, 0x3A, 'mov eax, dword ptr [rcx]', 'movups xmmword ptr [rax + rdx*8 + 0x20], xmm0',
                     'c->rdi + 0xCull', 'rdi'),
    'pair list': (-8, 0x1C, 0x27, 'mov eax, dword ptr [rcx + 0x3a0]', 'mov qword ptr [rcx + rdx*8], rax',
                  'c->rdi + 0x3ACull', 'rdi'),
}
LIMITS = {
    'base': {'permanent objects': 0x180EE31A0, 'temporary objects': 0x180EE36D2, 'render items': 0x180EE91AC, 'pair list': 0x180DBD448},
    'whiplash': {'permanent objects': 0x180F06C50, 'temporary objects': 0x180F07182, 'render items': 0x180F0CB6C, 'pair list': 0x180DDC168},
}


def transform(text, edition, need_all=False):
    """Return the repaired text and the number of sites changed."""
    newline = '\r\n' if '\r\n' in text else '\n'
    lines = text.split(newline)
    at = {}
    for i, line in enumerate(lines):
        m = COMMENT.search(line)
        if m:
            at.setdefault(int(m[1], 16), []).append((i, m[2]))
    changed = found = 0
    for name, (size, store, slow, size_asm, store_asm, growing, restore) in SHAPES.items():
        limit = LIMITS[edition][name]
        if limit + size not in at:
            continue
        found += 1
        rows = at[limit + size], at.get(limit + store, [])
        if len(rows[0]) != 1 or len(rows[1]) != 1 or rows[0][0][1] != size_asm or rows[1][0][1] != store_asm:
            raise ValueError('unexpected instructions of %s at %X' % (name, limit))
        i, j = rows[0][0][0], rows[1][0][0]
        label = 'L_%012X' % (limit + slow)
        if not any(line.startswith(label + ':') for line in lines[j:j + 12]):
            raise ValueError('locked path %s is not in the same function' % label)
        if 'list_size' in lines[i]:
            if 'LIST_AGAIN_IF_MOVED' not in lines[j + 1]:
                raise ValueError('half repaired site at %X' % limit)
            continue
        m = re.fullmatch(r'(\s*)SET32\(c->(r[ac]x), rd32\((.*)\)\);\s*(/\*.*)', lines[i])
        if not m:
            raise ValueError('unexpected lowering at %X: %s' % (limit + size, lines[i]))
        lines[i] = '%sconst uint32_t list_size = rd32_acq(%s); SET32(c->%s, list_size); %s' % (m[1], m[3], m[2], m[4])
        lines[j] += '%s    %sLIST_AGAIN_IF_MOVED(%s, list_size, %s);' % (
            newline, 'c->rcx = c->%s; ' % restore if restore else '', growing, label)
        lines = newline.join(lines).split(newline)
        at = {}
        for k, line in enumerate(lines):
            m = COMMENT.search(line)
            if m:
                at.setdefault(int(m[1], 16), []).append((k, m[2]))
        changed += 1
    out = newline.join(lines)
    if need_all and found != len(SHAPES):
        raise ValueError('%d of %d lists found' % (found, len(SHAPES)))
    if changed and INCLUDE not in out:
        out, n = re.subn(r'(#include "cpu64\.h"\r?\n)', lambda m: m[1] + INCLUDE + newline, out, count=1)
        if n != 1:
            raise ValueError('missing cpu64.h include')
    return out, changed


def repair_tree(tree, edition, check=False):
    want = {'%012X' % (a + SHAPES[n][0]) for n, a in LIMITS[edition].items()}
    seen, total = set(), 0
    for path in sorted(Path(tree).glob('recomp_funcs_*.c')):
        text = path.read_bytes().decode('utf-8')
        here = {a for a in want if '/* %s:' % a in text}
        if not here:
            continue
        seen |= here
        out, n = transform(text, edition)
        total += n
        if n and not check:
            path.write_bytes(out.encode('utf-8'))
        if n:
            print('FIX_LIST_GROWTH %s sites=%d%s' % (path.name, n, ' check' if check else ''), flush=True)
    if want - seen:
        raise ValueError('lists missing from %s: %s' % (tree, sorted(want - seen)))
    return total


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
            n = repair_tree(tree, name, args.check)
            total += n
            print('FIX_LIST_GROWTH edition=%s tree=%s sites=%d' % (name, tree, n))
    raise SystemExit(1 if args.check and total else 0)


if __name__ == '__main__':
    main()
