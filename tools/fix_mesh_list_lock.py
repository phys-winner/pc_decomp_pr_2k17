"""Give the render thread the lock of the renderer's lists of changed meshes, for single steps only.

See native/runtime64/spin/cpu64_meshlist.h for the race.  Two walks (vertex data changed, lists at mesh+0x190/0x1A0; data to
throw away, mesh+0x170/0x180) and the render thread's own append are repaired.  Addresses, instruction texts and the lifted
code of every replaced line are pinned; anything unexpected fails.  Only plain calls are added and no branch, so the
functions keep their profile (PGO) hashes.  rcx and rax, which the original take-out leaves behind, are dead there.

python tools/fix_mesh_list_lock.py --edition base|whiplash|both [--tree path] [--check]
python tools/fix_mesh_list_lock.py --edition base --tree scratch --delay-only     (diagnosis: the race without the repair)
"""
import argparse
import re
from pathlib import Path

INCLUDE = '#include "spin/cpu64_meshlist.h"'
ROW = re.compile(r'^    (?P<code>\S.*?)?\s*/\* (?P<at>[0-9A-F]{12}): (?P<asm>.*?) \*/$')
LOCK = {'base': 0x182BB3708, 'whiplash': 0x182D2CCE8}
UNLINK = (('SET64(c->rcx, rd64((c->rdx)));', 0, 'mov rcx, qword ptr [rdx]'),
          ('SET64(c->rax, rd64((c->rdx + 0x8ull)));', 3, 'mov rax, qword ptr [rdx + 8]'),
          ('wr64((c->rcx + 0x8ull), (uint64_t)(c->rax));', 7, 'mov qword ptr [rcx + 8], rax'),
          ('SET64(c->rcx, rd64((c->rdx + 0x8ull)));', 11, 'mov rcx, qword ptr [rdx + 8]'),
          ('SET64(c->rax, rd64((c->rdx)));', 15, 'mov rax, qword ptr [rdx]'),
          ('wr64((c->rcx), (uint64_t)(c->rax));', 18, 'mov qword ptr [rcx], rax'),
          ('wr64((c->rdx + 0x8ull), (uint64_t)(c->rdx));', 21, 'mov qword ptr [rdx + 8], rdx'),
          ('wr64((c->rdx), (uint64_t)(c->rdx));', 25, 'mov qword ptr [rdx], rdx'))
STEP = '{ MeshStep _s = prey_meshlist_%s; SET64(c->rbx, _s.entry); SET64(c->rdi, _s.next); }'
TAKE_OUT = 'SET64(c->rdi, prey_meshlist_take_out(LOCK, c->rdx, c->rdi));'
NEXT = (('SET64(c->rbx, c->rdi);', 0, 'mov rbx, rdi'), ('SET64(c->rdi, rd64((c->rdi)));', 3, 'mov rdi, qword ptr [rdi]'))
RACE = 'PREY_MESHLIST_RACE();'
# name: address of the first row per edition; rows (code, offset, instruction); offsets of the rows whose code goes; the call
# and the row it stands behind; rows behind which the diagnostic delay goes.
SITES = {
    'changed: first': ({'base': 0x181034510, 'whiplash': 0x1810579B0},
                       (('SET64(c->rbx, rd64((c->rsi)));', 0, 'mov rbx, qword ptr [rsi]'),
                        ('SET64(c->rdi, rd64((c->rbx)));', 3, 'mov rdi, qword ptr [rbx]')),
                       (0, 3), STEP % 'first(LOCK, c->rsi)', 3, ()),
    'changed: take out': ({'base': 0x1810345E6, 'whiplash': 0x181057A86}, UNLINK, tuple(r[1] for r in UNLINK), TAKE_OUT, 25, (3, 15)),
    'changed: next': ({'base': 0x181034662, 'whiplash': 0x181057B02}, NEXT, (0, 3), STEP % 'next(LOCK, c->rsi, c->rdi)', 3, ()),
    'released: first': ({'base': 0x1810271D5, 'whiplash': 0x18104A6C5},
                        (('SET64(c->rbx, rd64((c->r15 + c->rax*1)));', 0, 'mov rbx, qword ptr [r15 + rax]'),
                         ('SET64(c->r14, (c->r15 + c->rax*1));', 4, 'lea r14, [r15 + rax]'),
                         ('SET64(c->rdi, rd64((c->rbx)));', 8, 'mov rdi, qword ptr [rbx]')),
                        (0, 8), STEP % 'first(LOCK, c->r14)', 8, ()),
    'released: take out': ({'base': 0x18102727A, 'whiplash': 0x18104A76A}, UNLINK, tuple(r[1] for r in UNLINK), TAKE_OUT, 25, (3, 15)),
    'released: next': ({'base': 0x1810272BE, 'whiplash': 0x18104A7AE}, NEXT, (0, 3), STEP % 'next(LOCK, c->r14, c->rdi)', 3, ()),
    # xor dil, dil: "no lock to give back"; its flags are dead.  With the lock the lifted code leaves it as for other threads.
    'append: lock': ({'base': 0x181030B4C, 'whiplash': 0x181053FEC}, ((None, 0, 'xor dil, dil'),), (),
                     'SET8L(c->rdi, prey_meshlist_append(LOCK));', 0, ()),
    'append: unlink': ({'base': 0x181030B4F, 'whiplash': 0x181053FEF},
                      (('SET64(c->rax, rd64((c->rbx + 0x8ull)));', 0, 'mov rax, qword ptr [rbx + 8]'),
                       ('SET64(c->rcx, rd64((c->rbx)));', 4, 'mov rcx, qword ptr [rbx]'),
                       ('wr64((c->rcx + 0x8ull), (uint64_t)(c->rax));', 7, 'mov qword ptr [rcx + 8], rax'),
                       ('SET64(c->rax, rd64((c->rbx)));', 11, 'mov rax, qword ptr [rbx]'),
                       ('SET64(c->rdx, rd64((c->rbx + 0x8ull)));', 14, 'mov rdx, qword ptr [rbx + 8]'),
                       ('wr64((c->rdx), (uint64_t)(c->rax));', 18, 'mov qword ptr [rdx], rax'),
                       ('wr64((c->rbx + 0x8ull), (uint64_t)(c->rbx));', 21, 'mov qword ptr [rbx + 8], rbx'),
                       ('wr64((c->rbx), (uint64_t)(c->rbx));', 25, 'mov qword ptr [rbx], rbx'),
                       ('SET64(c->rax, rd64((c->rsi + 0x8ull)));', 28, 'mov rax, qword ptr [rsi + 8]'),
                       ('wr64((c->rsi + 0x8ull), (uint64_t)(c->rbx));', 32, 'mov qword ptr [rsi + 8], rbx'),
                       ('wr64((c->rbx), (uint64_t)(c->rsi));', 36, 'mov qword ptr [rbx], rsi'),
                       ('wr64((c->rbx + 0x8ull), (uint64_t)(c->rax));', 39, 'mov qword ptr [rbx + 8], rax'),
                       ('wr64((c->rax), (uint64_t)(c->rbx));', 43, 'mov qword ptr [rax], rbx')),
                      (), None, None, (4, 14)),
}


def rows_of(name, edition, state, own_code):
    """The lines of one site: state 'old', 'new' (repaired) or 'delay' (original with the diagnostic delay)."""
    first, rows, gone, call, behind, race = SITES[name]
    out = []
    for code, offset, asm in rows:
        note = '/* %012X: %s */' % (first[edition] + offset, asm)
        code = code or own_code
        out.append('    ' + (note if state == 'new' and offset in gone else code.ljust(60) + ' ' + note))
        if state == 'new' and offset == behind:
            out.append('    %s /* PREY_MESHLIST %s */' % (call.replace('LOCK', 'GVA(0x%X)' % LOCK[edition]), name))
        if offset in race and (state == 'delay' or state == 'new' and not gone):
            out.append('    %s /* PREY_MESHLIST */' % RACE)
    return out


def squeeze(line):
    return re.sub(r'\s+', ' ', line).strip()


def transform(text, edition, state='new'):
    """Bring every site of the unit to `state`; returns the text, the number of sites changed and the names found."""
    newline = '\r\n' if '\r\n' in text else '\n'
    changed, seen = 0, set()
    for name, (first, rows, *_) in SITES.items():
        head = '/* %012X: ' % first[edition]
        if text.count(head) == 0:
            continue
        if text.count(head) != 1:
            raise ValueError('%s: %d copies of %012X' % (name, text.count(head), first[edition]))
        seen.add(name)
        lines = text[text.rindex('\n', 0, text.index(head)) + 1:].split(newline, 40)[:40]
        own = ROW.match(lines[0])
        own = own and own['code'] or ''
        if rows[0][0] is None and not re.fullmatch(r'SET8L\(c->rdi, (?:lf_)?flags_logicz\((?:c|&lf), R8L\(c->rdi\) \^ R8L\(c->rdi\), 1\)\);', own):
            raise ValueError('%s: unexpected code at %012X: %s' % (name, first[edition], lines[0]))
        want = rows_of(name, edition, state, own)
        # the longest form that fits: the plain original is also how some of the other two begin
        old = max((o for o in (rows_of(name, edition, have, own) for have in ('old', 'new', 'delay'))
                   if [squeeze(x) for x in lines[:len(o)]] == [squeeze(x) for x in o]), key=len, default=None)
        if old is None:
            raise ValueError('%s: unexpected code at %012X' % (name, first[edition]))
        if [squeeze(x) for x in old] == [squeeze(x) for x in want]:
            continue
        text = text.replace(newline.join(lines[:len(old)]) + newline, newline.join(want) + newline, 1)
        changed += 1
    if state == 'old':
        text = text.replace(INCLUDE + newline, '')
    elif changed and INCLUDE not in text:
        text, n = re.subn(r'(#include "cpu64\.h"\r?\n)', lambda m: m[1] + INCLUDE + newline, text, count=1)
        if n != 1:
            raise ValueError('missing cpu64.h include')
    return text, changed, seen


def repair_tree(tree, edition, check=False, state='new'):
    marks, seen, total = ['/* %012X: ' % s[0][edition] for s in SITES.values()], set(), 0
    for path in sorted(Path(tree).glob('recomp_funcs_*.c')):
        text = path.read_bytes().decode('utf-8')
        if not any(m in text for m in marks):
            continue
        out, n, here = transform(text, edition, state)
        seen |= here
        total += n
        if n and not check:
            path.write_bytes(out.encode('utf-8'))
        if n:
            print('FIX_MESH_LIST_LOCK %s sites=%d%s' % (path.name, n, ' check' if check else ''), flush=True)
    if seen != set(SITES):
        raise ValueError('sites missing from %s: %s' % (tree, sorted(set(SITES) - seen)))
    return total


def main():
    from prey_editions import edition
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--edition', choices=('base', 'whiplash', 'both'), default='both')
    ap.add_argument('--tree', type=Path)
    ap.add_argument('--check', action='store_true')
    ap.add_argument('--delay-only', action='store_true')
    args = ap.parse_args()
    if (args.tree or args.delay_only) and (args.edition == 'both' or not args.tree):
        ap.error('--tree requires one --edition, --delay-only a scratch --tree')
    total = 0
    for name in ('base', 'whiplash') if args.edition == 'both' else (args.edition,):
        selected = edition(name)
        trees = (selected['generated'], selected['restricted'])
        if args.delay_only and args.tree.resolve() in [Path(t).resolve() for t in trees]:
            ap.error('--delay-only never touches the project trees')
        for tree in (args.tree,) if args.tree else trees:
            n = repair_tree(tree, name, args.check, 'delay' if args.delay_only else 'new')
            total += n
            print('FIX_MESH_LIST_LOCK edition=%s tree=%s sites=%d' % (name, tree, n))
    raise SystemExit(1 if args.check and total else 0)


if __name__ == '__main__':
    main()
