"""Call android/host/prey_views.c from the lifted view code: no dead render object in a view's lists after a level change.

Only plain calls are added, so the functions keep their profile (PGO) hashes.  Addresses and instruction texts are pinned.

python tools/fix_view_lists.py --edition base|whiplash|both [--tree path] [--check]
"""
import argparse
import re
from pathlib import Path

# call, instruction it goes in front of, address per edition.  The double brackets keep tools/localflags.py from taking the
# line for a guest call (it would reload the flags from the CPU state).
SITES = (
    ('prey_view_born((c->rsi));', 'mov rax, rsi', {'base': 0x180EDFA1D, 'whiplash': 0x180F0343D}),
    ('prey_view_dead((c->rcx));', 'mov qword ptr [rsp + 8], rbx', {'base': 0x180EE1460, 'whiplash': 0x180F04F10}),
    ('prey_view_compile_ready((c->rcx));', 'mov qword ptr [rsp + 8], rcx', {'base': 0x180EE46D0, 'whiplash': 0x180F08180}),
    ('prey_view_permanent_ready((c->rcx));', 'mov qword ptr [rsp + 8], rcx', {'base': 0x180EE4B10, 'whiplash': 0x180F085C0}),
    ('prey_views_pool_end();', 'mov rdi, qword ptr [rsi + 0x6fc8]', {'base': 0x180F3A3ED, 'whiplash': 0x180F5D68D}),
)


def transform(text, edition):
    """Return the text with the calls, the number of calls added and the addresses found."""
    newline = '\r\n' if '\r\n' in text else '\n'
    added, seen = 0, set()
    for call, asm, addresses in SITES:
        address = '%012X' % addresses[edition]
        rows = re.findall(r'^[^\r\n]*/\* %s: (.*?) \*/' % address, text, re.M)
        if not rows:
            continue
        if rows != [asm]:
            raise ValueError('unexpected instruction at %s: %s' % (address, rows))
        seen.add(address)
        line = '    %s /* PREY_VIEW_LISTS %s */' % (call, address)
        if line in text:
            continue
        text, n = re.subn(r'^(?=[^\r\n]*/\* %s: )' % address, lambda m: line + newline, text, count=1, flags=re.M)
        declaration = 'void %s(%s);' % (call.split('(')[0], '' if '()' in call else 'uint64_t view')
        declaration = declaration.replace('()', '(void)')
        if declaration not in text:
            text, k = re.subn(r'(#include "cpu64\.h"\r?\n)', lambda m: m[1] + declaration + newline, text, count=1)
            n += k - 1
        if n != 1:
            raise ValueError('cannot add %s' % call)
        added += 1
    return text, added, seen


def repair_tree(tree, edition, check=False):
    want, total = {'%012X' % a[edition] for _, _, a in SITES}, 0
    for path in sorted(Path(tree).glob('recomp_funcs_*.c')):
        text = path.read_bytes().decode('utf-8')
        if not any('/* %s:' % a in text for a in want):
            continue
        out, n, seen = transform(text, edition)
        want -= seen
        total += n
        if n and not check:
            path.write_bytes(out.encode('utf-8'))
        if n:
            print('FIX_VIEW_LISTS %s calls=%d%s' % (path.name, n, ' check' if check else ''), flush=True)
    if want:
        raise ValueError('sites missing from %s: %s' % (tree, sorted(want)))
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
            print('FIX_VIEW_LISTS edition=%s tree=%s calls=%d' % (name, tree, n))
    raise SystemExit(1 if args.check and total else 0)


if __name__ == '__main__':
    main()
