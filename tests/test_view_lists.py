"""A level change with an address of the old level left in a view's list (android/host/prey_views.c, tools/fix_view_lists.py).

The two lifted readers of both editions run on the PC against a small view.  Without the calls of the port the reader waits
for ever on the lock of a dead object; with them the entry is gone, and a place that was claimed but never written is left out."""
import importlib.util
from pathlib import Path
import re
import shutil
import subprocess
import sys

import pytest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
spec = importlib.util.spec_from_file_location('fix_view_lists', ROOT / 'tools/fix_view_lists.py')
fix = importlib.util.module_from_spec(spec)
spec.loader.exec_module(fix)

TREES = {'base': 'build/localflags-r/src', 'whiplash': 'build/whiplash-localflags-r/src'}
BODY = re.compile(r'\nvoid L_([0-9A-F]{12})\(CPU \*restrict c\)\n\{\n(.*?)\n\}', re.S)
CALL = re.compile(r'\bL_([0-9A-F]{12})\(c\)')
OURS = re.compile(r'^.*(?:PREY_VIEW_LISTS|prey_views?_\w+\().*\n', re.M)
READERS = {'compile': (2, 0x2A9), 'permanent': (3, 0x948)}      # index in SITES, bytes of the function


def units(edition):
    """Units with a site, without and with the calls, whatever the state of the tree is."""
    tree = ROOT / TREES[edition]
    if not tree.is_dir():
        pytest.skip('no lifted sources')
    out = []
    for path in sorted(tree.glob('recomp_funcs_*.c')):
        text = path.read_text(encoding='utf-8')
        if any('/* %012X:' % a[edition] in text for _, _, a in fix.SITES):
            old = OURS.sub('', text)
            out.append((old, fix.transform(old, edition)[0]))
    return out


HARNESS = r'''
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static uint64_t image[0x20000], thing[0x400];
#undef GVA
#define GVA(a) ((uint64_t)image + ((a) & 0xFFFF8))
static int spins, compiled_dead, drawn;
typedef struct { _Alignas(16) char bytes[1024]; } Object;
static Object live[4], dead;
static void test_spin(void) { if (++spins > 1000) { printf("SPIN\n"); exit(0); } }
static void test_other(CPU *c) { c->rsp += 8; }
static void test_draw(CPU *c) { if (c->rdx == (uint64_t)&dead) compiled_dead++; else drawn++; c->rax = 1; c->rsp += 8; }
void dispatch_site(CPU *c, uint64_t target, uint64_t *site) { (void)target; (void)site; c->rax = 77; c->rsp += 8; }
void guest_unsupported_cpu(CPU *c, uint64_t va, const char *text) { (void)c; (void)va; puts(text); abort(); }
int guest_lock_unaligned;
@LIFTED@
static _Alignas(16) char view[0x2000];
#define U32(o) (*(uint32_t *)(view + (o)))
#define U64(o) (*(uint64_t *)(view + (o)))
typedef struct { uint64_t array, places; } Storage;
static void list_new(int at, int bytes, uint32_t size) {
    Storage *s = malloc(sizeof *s); s->array = (uint64_t)calloc(size, bytes); s->places = size;
    if (U64(at + 0x18)) memcpy((void *)s->array, (void *)U64(at + 0x10), ((Storage *)U64(at + 0x18))->places * bytes);  /* as the engine grows */
    U32(at) = U32(at + 12) = size; U32(at + 4) = size - 128; U64(at + 0x10) = s->array; U64(at + 0x18) = (uint64_t)s;
}
static void put(int at, int bytes, int i, Object *o) { uint64_t *e = (uint64_t *)(U64(at + 0x10) + (uint64_t)i * bytes); e[0] = (uint64_t)o; if (bytes == 16) e[1] = (uint64_t)thing; }
static int taken(Object *o) { return *(int *)(o->bytes + 616); }
int main(int argc, char **argv) {
    int permanent = atoi(argv[1]), cured = atoi(argv[3]), at = permanent ? 0x1110 : 0xFD8, bytes = permanent ? 24 : 8;
    const char *what = argv[2];
    for (int i = 0; i < 0x20000; i++) image[i] = (uint64_t)thing;
    thing[0] = (uint64_t)thing;
    for (int i = 0; i < 4; i++) { *(uint16_t *)(live[i].bytes + 272) = 0xFFFF; *(int *)(live[i].bytes + 140) = 1; *(int *)(live[i].bytes + 584) = 3; }
    memset(dead.bytes, 0x5A, sizeof dead.bytes);                    /* the pool's memory belongs to something else now */
    if (cured) prey_view_born((uint64_t)view);
    list_new(0xFD8, 8, 256); list_new(0x1068, 16, 256); list_new(0x1110, 24, 256);
    /* old level: place 1 (and one above the count) hold an object of the pool */
    put(at, bytes, 0, &dead); put(at, bytes, 1, &dead); put(at, bytes, 200, &dead); put(0x1068, 16, 1, &dead);
    if (!strcmp(what, "left")) { U32(at + 8) = 2; U32(0x1068 + 8) = 2; }     /* never worked off */
    if (cured) prey_views_pool_end();
    if (strcmp(what, "left")) {                                     /* new level: place 1 is claimed, but not written */
        if (!strcmp(what, "grown")) list_new(at, bytes, 512);
        put(at, bytes, 0, &live[0]); put(at, bytes, 2, &live[1]); U32(at + 8) = 3;
        put(0x1068, 16, 0, &live[0]); put(0x1068, 16, 2, &live[1]); U32(0x1068 + 8) = 3;
    }
    static _Alignas(16) char stack[0x8000];
    CPU cpu; memset(&cpu, 0, sizeof cpu); cpu.rsp = (uint64_t)stack + 0x6000 - 8; cpu.rcx = (uint64_t)view;
    if (permanent) READ_permanent(&cpu); else READ_compile(&cpu);
    int seen = 0;                                                   /* the compile loop writes the frame, the permanent loop clears bit 0 */
    for (int i = 0; i < 4; i++) seen += permanent ? *(int *)(live[i].bytes + 584) == 2 : *(int *)(live[i].bytes + 588) == 77;
    if (taken(&live[0]) || taken(&live[1]) || cpu.rsp != (uint64_t)stack + 0x6000) { puts("lock or stack left over"); return 2; }
    printf("DONE seen=%d count=%u drawn=%d dead=%d\n", seen, U32(at + 8), drawn, compiled_dead);
    if (cured) { prey_view_dead((uint64_t)view); memset(view, 0xFF, sizeof view); prey_views_pool_end(); }     /* not touched any more */
    return 0;
}
'''


def build(tmp_path, edition, cured):
    zig = shutil.which('zig')
    if not zig:
        pytest.skip('zig unavailable')
    text = '\n'.join(pair[cured] for pair in units(edition))
    bodies = {int(m[1], 16): m[2] for m in BODY.finditer(text)}
    draw = 0x180EFFCD0 if edition == 'base' else None
    parts, heads = [], []
    for name, (site, size) in READERS.items():
        entry = fix.SITES[site][2][edition]
        inside = [va for va in bodies if entry <= va < entry + size]
        assert entry in inside and len(inside) == 3
        if draw is None and name == 'compile':      # the only callee that is called from both loops
            called = [m for va in inside for m in CALL.findall(bodies[va])]
            draw = int(max(set(called), key=called.count), 16)
        for va in inside:
            def call(m):
                callee = int(m[1], 16)
                return 'R_%X(c)' % callee if callee in inside else 'test_draw(c)' if callee == draw else 'test_other(c)'
            heads.append('static void R_%X(CPU *restrict c);' % va)
            body, n = re.subn(r'/\* pause \*/', 'test_spin();', CALL.sub(call, bodies[va]))
            parts.append('static void R_%X(CPU *restrict c)\n{\n%s\n}' % (va, body))
        parts.append('#define READ_%s R_%X' % (name, entry))
    prologue = text[:text.index('\nvoid L_')]
    models, main = HARNESS.split('@LIFTED@')
    host = '#include "%s"\n' % (ROOT / 'android/host/prey_views.c').as_posix() if cured else ''
    if not cured:
        models = 'static void prey_view_born(uint64_t v) {(void)v;}\nstatic void prey_view_dead(uint64_t v) {(void)v;}\nstatic void prey_views_pool_end(void) {}\n' + models
    src, exe = tmp_path / 'views.c', tmp_path / 'views.exe'
    src.write_text(host + prologue + '\n' + models + '\n'.join(heads + parts) + main, encoding='utf-8')
    r = subprocess.run([zig, 'cc', '-O1', '-w', '-std=gnu11', '-I', str(ROOT / 'native/runtime64'), '-I', str(ROOT / TREES[edition]),
                        str(src), '-o', str(exe), '-lpthread'], capture_output=True, text=True)
    assert r.returncode == 0, r.stderr[-3000:]
    return exe


def play(exe, reader, what, cured):
    r = subprocess.run([str(exe), str(int(reader == 'permanent')), what, str(int(cured))], capture_output=True, text=True, timeout=60)
    assert r.returncode == 0, r.stdout + r.stderr
    return r.stdout.strip(), r.stderr


@pytest.mark.parametrize('edition', sorted(TREES))
def test_old_code_waits_on_the_dead_object(tmp_path, edition):
    exe = build(tmp_path, edition, False)
    for reader in READERS:
        for what in ('left', 'claimed', 'grown'):
            assert play(exe, reader, what, False)[0] == 'SPIN', (reader, what)


@pytest.mark.parametrize('edition', sorted(TREES))
def test_new_code_leaves_the_place_out(tmp_path, edition):
    exe = build(tmp_path, edition, True)
    for reader in READERS:
        out, log = play(exe, reader, 'left', True)
        assert out.startswith('DONE seen=0 count=0 drawn=0 dead=0'), (reader, out)
        assert 'left permanent=%d compile=%d temporary=2' % ((2, 0) if reader == 'permanent' else (0, 2)) in log and 'views=0' in log
        for what in ('claimed', 'grown'):
            out, log = play(exe, reader, what, True)
            if reader == 'compile':
                assert out == 'DONE seen=2 count=2 drawn=2 dead=0', (what, out)
            else:
                assert out == 'DONE seen=2 count=0 drawn=0 dead=0', (what, out)
            assert 'PREY_VIEWS empty entry: list=%s' % reader in log and 'first=1 count=3 kept=2' in log


@pytest.mark.parametrize('edition', sorted(TREES))
def test_calls_are_complete_and_idempotent(edition):
    calls = 0
    for old, new in units(edition):
        assert fix.transform(new, edition)[:2] == (new, 0)
        calls += new.count('/* PREY_VIEW_LISTS')
        asm = next(a for _, a, where in fix.SITES if '/* %012X: %s' % (where[edition], a) in old)
        with pytest.raises(ValueError):
            fix.transform(old.replace(': %s */' % asm, ': nop */'), edition)
    assert calls == len(fix.SITES)
