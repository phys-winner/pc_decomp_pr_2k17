"""The engine's lock-free growing lists (tools/fix_list_growth.py): an entry written while another thread grows the list.

The lifted functions of both editions are compiled as they are, with and without the repair, and the interleaving is
forced: the writer is held at a chosen instruction while a second thread fills the list through the same code until it
grows.  Only the engine's helpers around the growth (lock, allocate and copy, pointer swap) are replaced by small models:
the copy takes the whole old capacity, as the engine's does, so a lost entry shows the entry of an earlier frame."""
import importlib.util
from pathlib import Path
import re
import shutil
import subprocess
import sys

import pytest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
spec = importlib.util.spec_from_file_location('fix_list_growth', ROOT / 'tools/fix_list_growth.py')
fix = importlib.util.module_from_spec(spec)
spec.loader.exec_module(fix)

TREES = {'base': 'build/localflags-r/src', 'whiplash': 'build/whiplash-localflags-r/src'}
BODY = re.compile(r'\nvoid L_([0-9A-F]{12})\(CPU \*restrict c\)\n\{\n(.*?)\n\}', re.S)
CALL = re.compile(r'L_([0-9A-F]{12})\(c\)')
# offsets of size, limit, count, growing size, array, storage holder; entry bytes; bytes from the entry point to the limit read
LAYOUT = {
    'permanent objects': (0x1110, 0x1114, 0x1118, 0x111C, 0x1120, 0x1128, 24, 0x40),
    'temporary objects': (0x1068, 0x106C, 0x1070, 0x1074, 0x1078, 0x1080, 16, None),
    'render items': (0, 4, 8, 0xC, 0x10, 0x18, 48, 0x1C),
    'pair list': (0x3A0, 0x3A4, 0x3A8, 0x3AC, 0x3B0, 0x3B8, 8, 0x28),
}
SIZE_LINE = re.compile(r'const uint32_t list_size = rd32_acq\((.*)\); SET32\(c->(r[ac]x), list_size\);')


def units(edition):
    """Units with the four lists, unrepaired and repaired, whatever the state of the tree is."""
    out = []
    for path in sorted((ROOT / TREES[edition]).glob('recomp_funcs_*.c')):
        text = path.read_bytes().decode('utf-8').replace('\r\n', '\n')
        if not any('/* %012X:' % a in text for a in fix.LIMITS[edition].values()):
            continue
        old = SIZE_LINE.sub(lambda m: 'SET32(c->%s, rd32(%s));' % (m[2], m[1]), text)
        old = re.sub(r'\n.*LIST_AGAIN_IF_MOVED\(.*', '', old).replace(fix.INCLUDE + '\n', '')
        out.append((old, fix.transform(old, edition)[0]))
    return out


def program(edition, repaired):
    parts, prologue, table = [], None, []
    for pair in units(edition):
        text = pair[repaired]
        prologue = prologue or text[:text.index('\nvoid L_')].replace(fix.INCLUDE + '\n', '')
        bodies = {int(m[1], 16): m[2] for m in BODY.finditer(text)}
        for name, (size, store, slow, *_rest) in fix.SHAPES.items():
            limit = fix.LIMITS[edition][name]
            if '/* %012X:' % limit not in text:
                continue
            layout = LAYOUT[name]
            home = next(v for v, b in bodies.items() if '/* %012X:' % limit in b)
            entry = limit - layout[7] if layout[7] else home
            picked, todo, calls = {}, [entry], []
            while todo:                 # the function's own fragments; everything else is a model
                va = todo.pop(0)
                if va in picked or va not in bodies:
                    continue
                body = bodies[va]
                if va == home:
                    lines = body.split('\n')
                    at = lambda a: [i for i, l in enumerate(lines) if '/* %012X:' % a in l]
                    first, last = at(limit + size)[0], at(limit + store)[0]
                    array = max(i for i in range(first, last) if re.search(r'rd64\(\(c->r\w+ \+ 0x%Xull\)\)' % layout[4], lines[i]))
                    lines[last] += '\n    test_hold(c, 2);'
                    lines[array] += '\n    test_hold(c, 1);'
                    lines[first] += '\n    test_hold(c, 0);'
                    if name == 'temporary objects':     # a large function: only the part from the claimed index on
                        begin = next(i for i in range(first, 0, -1) if 'lock xadd' in lines[i] and 'lock xadd' not in lines[i - 1])
                        done = re.search(r'goto (L_\w+);', next(l for l in lines[last + 1:] if l.startswith('    goto ')))[1]
                        end = next(i for i, l in enumerate(lines) if l.startswith(done + ':'))
                        lines = ['    LF_DECL(c);'] + lines[begin:end + 1] + ['    return;']
                    body = '\n'.join(lines)
                picked[va] = body
                for m in CALL.finditer(body):
                    callee = int(m[1], 16)
                    if entry <= callee < limit + 0x188:
                        todo.append(callee)
                    elif callee not in calls and not entry <= callee < limit + 0x400:   # not the code behind the add
                        calls.append(callee)
            order = {}
            for body in picked.values():
                for line in body.split('\n'):
                    m, at = CALL.search(line), fix.COMMENT.search(line)
                    if m and at and int(m[1], 16) in calls:
                        order[int(m[1], 16)] = int(at[1], 16)
            calls.sort(key=order.get)
            # Models in the order of the engine's code: lock, keep the old storage, allocate and copy, swap, unlock.
            roles = ['lock', 'keep', 'grow', 'swap', 'unlock']
            assert len(calls) == 5, (name, calls)
            tag = name.split()[0]
            for va in picked:
                parts.append('static void %s_%X(CPU *restrict c);' % (tag, va))
            for va, body in picked.items():
                def call(m):
                    callee = int(m[1], 16)
                    if callee in picked:
                        return '%s_%X(c)' % (tag, callee)
                    return 'test_%s(c)' % (roles[calls.index(callee)] if callee in calls else 'end')
                parts.append('static void %s_%X(CPU *restrict c)\n{\n%s\n}' % (tag, va, CALL.sub(call, body)))
            table.append('{"%s", %s_%X, {%s}, %d},' % (name, tag, entry, ', '.join(map(str, layout[:6])), layout[6]))
    assert len(table) == 4
    harness = HARNESS.replace('@TABLE@', '\n'.join(table))
    models, main = harness.split('@LIFTED@')
    return prologue + ('\n' + fix.INCLUDE if repaired else '') + '\n' + models + '\n'.join(parts) + main


HARNESS = r'''
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>
enum { START = 256, INDEX = 100 };
static CRITICAL_SECTION lock;
static HANDLE copied, go_on;
static __thread int writer;
static int hold_at, pause_after_copy, slow, growths;
static uint32_t old_size;
static void grower_run(void);
static void test_hold(CPU *c, int place) { (void)c; if (writer && place == hold_at) { hold_at = -1; grower_run(); } }
static void test_lock(CPU *c) {
    if (writer) { slow++; SetEvent(go_on); }        /* a paused grower holds this lock: let it finish */
    EnterCriticalSection(&lock); c->rsp += 8;
}
static void test_unlock(CPU *c) { LeaveCriticalSection(&lock); c->rsp += 8; }
static void test_keep(CPU *c) { c->rsp += 8; }      /* the old array stays allocated */
static void test_end(CPU *c) { c->rsp += 8; }
static int entry_bytes;
static void test_grow(CPU *c) {                     /* rcx = result pair, rdx = new size, r8 = old storage */
    uint32_t size = *(uint32_t *)c->rdx;
    char *array = calloc(size, entry_bytes), **storage = malloc(sizeof *storage);
    memcpy(array, *(char **)c->r8, (size_t)old_size * entry_bytes);
    *storage = array; old_size = size; growths++;
    ((uint64_t *)c->rcx)[0] = (uint64_t)storage; ((uint64_t *)c->rcx)[1] = 0;
    c->rax = c->rcx; c->rsp += 8;
    if (pause_after_copy && !writer) { pause_after_copy = 0; SetEvent(copied); WaitForSingleObject(go_on, 10000); }
}
static void test_swap(CPU *c) { *(uint64_t *)c->rcx = *(uint64_t *)c->rdx; c->rsp += 8; }
void dispatch_site(CPU *c, uint64_t target, uint64_t *site) { (void)c; (void)target; (void)site; abort(); }
void guest_unsupported_cpu(CPU *c, uint64_t va, const char *text) { (void)c; (void)va; puts(text); abort(); }
@LIFTED@
typedef struct { const char *name; void (*add)(CPU *restrict); int at[6]; int bytes; } List;
static const List lists[] = { @TABLE@ };
static const List *list;
static _Alignas(16) char view[0x2000];
#define FIELD(i) (*(uint32_t *)(view + list->at[i]))
#define ARRAY (*(char **)(view + list->at[4]))
static void entry_of(uint64_t id, uint64_t *e) { for (int i = 0; i < 6; i++) e[i] = 0; for (int i = 0; i < list->bytes / 8; i++) e[i] = (id << 8) + i; }
static void add(uint64_t id) {
    static _Alignas(16) char stacks[2][0x4000];
    char *stack = memset(stacks[writer], 0, sizeof stacks[0]);     /* entries have padding taken from the stack */
    uint64_t e[6];
    CPU cpu; memset(&cpu, 0, sizeof cpu);
    entry_of(id, e);
    cpu.rsp = (uint64_t)stack + 0x3000 - 8;
    cpu.rcx = (uint64_t)view;
    if (list->bytes == 48) cpu.rdx = (uint64_t)e;
    else if (list->bytes == 8) { cpu.rdx = (uint32_t)e[0]; cpu.r8 = e[0] >> 32; }
    else if (list->bytes == 16) {
        cpu.rsi = (uint64_t)view; cpu.rbp = (uint64_t)stack + 0x2000; cpu.r15 = 1;
        memcpy((char *)cpu.rbp - 121, e, 16);
    } else { cpu.rdx = e[0]; cpu.r9 = (uint32_t)e[1]; memcpy(&cpu.xmm[2], e, 4); }
    list->add(&cpu);
}
static int filled;
static DWORD WINAPI grower(void *arg) { (void)arg; int g = growths; for (int i = 0; i < 100000 && growths == g; i++) { add(1000 + filled++); } return 0; }
static HANDLE thread;
static int grows_wanted;
static void grower_run(void) {
    int paused = pause_after_copy;
    for (int i = 0; i < grows_wanted; i++) {
        thread = CreateThread(0, 0, grower, 0, 0, 0);
        if (paused) { WaitForSingleObject(copied, 10000); return; }
        WaitForSingleObject(thread, 10000); CloseHandle(thread); thread = 0;
    }
}
/* 1 when the writer's entry is in the list the next reader sees */
static int run(int place, int pause, int grows) {
    uint64_t e[6], got[6] = {0};
    char *array = malloc(START * list->bytes), **storage = malloc(sizeof *storage);
    memset(array, 0xDD, START * list->bytes); *storage = array;     /* entries of an earlier frame */
    memset(view, 0, sizeof view);
    FIELD(0) = FIELD(3) = START; FIELD(1) = START - 128; FIELD(2) = INDEX;
    ARRAY = array; *(char ***)(view + list->at[5]) = storage;
    entry_bytes = list->bytes; old_size = START; growths = slow = filled = 0;
    ResetEvent(copied); ResetEvent(go_on);
    hold_at = place; pause_after_copy = pause; grows_wanted = grows;
    writer = 1; add(7); writer = 0;
    SetEvent(go_on);
    if (thread) { WaitForSingleObject(thread, 10000); CloseHandle(thread); thread = 0; }
    if (growths != grows) { printf("%s: growths %d, wanted %d\n", list->name, growths, grows); exit(2); }
    if (FIELD(0) != FIELD(3) || FIELD(1) != FIELD(0) - 128 || FIELD(2) != (uint32_t)(INDEX + 1 + filled)) { puts("bad list state"); exit(2); }
    /* what an undisturbed add of the same arguments writes */
    static _Alignas(16) char keep[sizeof view]; memcpy(keep, view, sizeof view);
    static char clean[START * 48]; char *cp = clean;
    memset(view, 0, sizeof view); FIELD(0) = FIELD(3) = START; FIELD(1) = START - 128; ARRAY = clean; *(char ***)(view + list->at[5]) = &cp;
    int s = slow; add(7); memcpy(e, clean, 48); slow = s;
    memcpy(view, keep, sizeof view);
    memcpy(got, ARRAY + (size_t)INDEX * list->bytes, list->bytes);
    int stale = 1; for (int i = 0; i < list->bytes; i++) stale &= ((unsigned char *)got)[i] == 0xDD;
    int right = !memcmp(got, e, list->bytes);
    if (!right && !stale) { puts("neither the entry nor the old one"); exit(2); }
    for (int i = 0; i < filled; i++)        /* no entry of the other thread is lost or overwritten */
        if (!memcmp(ARRAY + (size_t)(INDEX + 1 + i) * list->bytes, "\xDD\xDD\xDD\xDD\xDD\xDD\xDD\xDD", 8)) { puts("other entry lost"); exit(2); }
    return right;
}
int main(void) {
    InitializeCriticalSection(&lock);
    copied = CreateEventA(0, 1, 0, 0); go_on = CreateEventA(0, 1, 0, 0);
    for (int i = 0; i < 4; i++) {
        list = &lists[i];
        printf("%s|quiet %d/%d", list->name, run(-1, 0, 0), slow);
        printf("|size %d/%d", run(0, 0, 1), slow);
        printf("|pointer %d/%d", run(1, 0, 1), slow);
        printf("|pointer2 %d/%d", run(1, 0, 2), slow);
        printf("|copying %d/%d", run(1, 1, 1), slow);
        printf("|stored %d/%d\n", run(2, 0, 1), slow);
    }
    return 0;
}
'''


def run(tmp_path, edition, repaired):
    zig = shutil.which('zig')
    if not zig:
        pytest.skip('zig unavailable')
    if not (ROOT / TREES[edition]).is_dir():
        pytest.skip('no lifted sources')
    src, exe = tmp_path / 'lists.c', tmp_path / 'lists.exe'
    src.write_text(program(edition, repaired), encoding='utf-8')
    r = subprocess.run([zig, 'cc', '-O1', '-w', '-std=gnu11', '-I', str(ROOT / 'native/runtime64'), '-I', str(ROOT / TREES[edition]),
                        str(src), '-o', str(exe)], capture_output=True, text=True)
    assert r.returncode == 0, r.stderr[-3000:]
    r = subprocess.run([str(exe)], capture_output=True, text=True, timeout=120)
    assert r.returncode == 0, r.stdout + r.stderr
    rows = {}
    for row in r.stdout.splitlines():
        name, *cells = row.split('|')
        rows[name] = {c.split()[0]: tuple(map(int, c.split()[1].split('/'))) for c in cells}
    print(r.stdout)
    assert set(rows) == set(LAYOUT)
    return rows


@pytest.mark.parametrize('edition', sorted(TREES))
def test_unrepaired_lists_lose_the_entry(tmp_path, edition):
    for name, got in run(tmp_path, edition, False).items():
        for place in ('pointer', 'pointer2', 'copying'):
            assert got[place] == (0, 0), (name, place)      # the entry of an earlier frame is back in the list
        assert got['quiet'] == got['size'] == got['stored'] == (1, 0), name


@pytest.mark.parametrize('edition', sorted(TREES))
def test_repaired_lists_keep_the_entry(tmp_path, edition):
    for name, got in run(tmp_path, edition, True).items():
        assert got.pop('quiet') == (1, 0), name             # no lock without a growth
        for place, result in got.items():
            assert result == (1, 1), (name, place)


@pytest.mark.parametrize('edition', sorted(TREES))
def test_repair_is_complete_and_idempotent(edition):
    if not (ROOT / TREES[edition]).is_dir():
        pytest.skip('no lifted sources')
    changed = 0
    for old, new in units(edition):
        assert fix.transform(new, edition) == (new, 0)
        changed += new.count('LIST_AGAIN_IF_MOVED(')
        broken = new.replace('LIST_AGAIN_IF_MOVED(', 'NOTHING(', 1)
        with pytest.raises(ValueError):
            fix.transform(broken, edition)
    assert changed == 4
