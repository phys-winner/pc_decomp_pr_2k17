"""The renderer's lists of changed meshes (tools/fix_mesh_list_lock.py, android/host/prey_meshlist.c).

The render thread took entries out without the lock that every other thread holds: two neighbours unlinked at the same moment
leave a list whose walk never ends.  The lifted units of both editions run on the PC: as they were (each race and the state
read from the frozen game must hang), and repaired."""
import importlib.util
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import re
import shutil
import subprocess
import sys

import pytest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
spec = importlib.util.spec_from_file_location('fix_mesh_list_lock', ROOT / 'tools/fix_mesh_list_lock.py')
fix = importlib.util.module_from_spec(spec)
spec.loader.exec_module(fix)

TREES = {'base': 'build/localflags-r/src', 'whiplash': 'build/whiplash-localflags-r/src'}
CANONICAL = {'base': 'generated/preydll', 'whiplash': 'generated/whiplash'}
UNITS = {'base': ('0296', '0297'), 'whiplash': ('0299', '0300')}
BODY = re.compile(r'\nvoid L_([0-9A-F]{12})\(CPU \*restrict c\)\n\{\n(.*?)\n\}', re.S)
CALL = re.compile(r'\bL_([0-9A-F]{12})\(c\)')
# function: entry in the base game, bytes, distance to Mooncrash; model of every call it makes, by the call's address
FUNCTIONS = {
    'changed': (0x1810344C0, 0x1FB, 0x234A0, {0x1810344F7: 'enter', 0x18103454A: 'thread', 0x1810345B2: 'sync', 0x1810345D2: 'update',
                                              0x1810346B1: 'leave'}),
    'released': (0x181027180, 0x190, 0x234F0, {0x1810271BF: 'enter', 0x18102720A: 'thread', 0x18102725F: 'free', 0x181027301: 'leave'}),
    'append': (0x181030B00, 0x9E, 0x234A0, {0x181030B45: 'enter', 0x181030B89: 'leave'}),
}

HARNESS = r'''
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
enum { MESHES = 34, WALK = 1, OTHER = 2, THIRD = 3 };
static uint64_t image[0x20000], renderer[0x5000 / 8], rt[0x100 / 8];
#undef GVA
#define GVA(a) ((uint64_t)image + ((a) & 0xFFFF8))
typedef struct { _Alignas(16) char bytes[0x400]; } Mesh;
static Mesh mesh[MESHES];
static uint32_t no_chunks[8] = {0, 0, 0, 0x80000000u};
static _Thread_local int me;
static int which, visits, trap;
static const char *mode = "";
#define ENTRY(m) ((uint64_t)&mesh[m] + (which ? 0x170 : 0x190))
#define HEAD ((uint64_t)image + ((which ? LIST_released : LIST_changed) & 0xFFFF8))
#define AT(a) (*(volatile uint64_t *)(uintptr_t)(a))
#define I32(m, o) (*(volatile int32_t *)(mesh[m].bytes + (o)))
static void nap(long us) { nanosleep(&(struct timespec){0, us * 1000}, NULL); }
static int64_t us_now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000000ll + t.tv_nsec / 1000; }

/* the critical section: recursive, one owner */
static int cs_owner, cs_depth, enters, leaves;
uint32_t win64_critical_try_for(uint64_t a, uint32_t us) {
    if (a != GVA(LOCK)) { printf("WRONG LOCK\n"); exit(3); }
    if (__atomic_load_n(&cs_owner, __ATOMIC_RELAXED) != me) {
        int64_t end = us_now() + us;
        for (int free = 0; !__atomic_compare_exchange_n(&cs_owner, &free, me, 0, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED); free = 0) if (us_now() >= end) return 0;
    }
    enters++;
    return ++cs_depth;
}
void win64_critical_unlock(uint64_t a) {
    if (a != GVA(LOCK) || cs_owner != me || cs_depth < 1) { printf("NOT OWNED\n"); exit(3); }
    leaves++;
    if (!--cs_depth) __atomic_store_n(&cs_owner, 0, __ATOMIC_RELEASE);
}
static void model_enter(CPU *c) { while (!win64_critical_try_for(c->rcx, 1000)) {} c->rsp += 8; }
static void model_leave(CPU *c) { win64_critical_unlock(c->rcx); c->rsp += 8; }
static void model_thread(CPU *c) {
    if (++visits > 200000) { printf("ENDLESS\n"); fflush(stdout); _Exit(0); }
    c->rax = me; c->rsp += 8;
}
void dispatch_site(CPU *c, uint64_t target, uint64_t *site) { (void)target; (void)site; c->rax = me; c->rsp += 8; }
void guest_unsupported_cpu(CPU *c, uint64_t va, const char *text) { (void)c; (void)va; puts(text); abort(); }
int guest_lock_unaligned;
static void model_sync(CPU *c) { c->rax = 1; c->rsp += 8; }
static void model_beyond(CPU *c) { (void)c; abort(); }          /* behind the last ret */
static void model_free(CPU *c) { c->rsp += 8; }
static int number(uint64_t m) { return (int)((Mesh *)(uintptr_t)m - mesh); }
static volatile int stage;
static int until(int s, int ms) { for (int64_t end = us_now() + ms * 1000ll; stage < s;) if (us_now() > end) return 0; return 1; }
static void model_update(CPU *c) {              /* the render thread holds the lock of the mesh here */
    if (trap >= 0 && number(c->rcx) == trap) { trap = -1; stage = 1; until(2, 1000); }
    c->rax = 1; c->rsp += 8;
}

/* order R1 a1 a2 R2 a3 R3: the render thread takes N out, the other thread puts M back, both held up at their two points */
static _Thread_local int point;
static void test_race(void) {
    if (!strcmp(mode, "delay")) { prey_meshlist_diag_delay(); return; }
    if (strcmp(mode, "order")) return;
    point++;
    if (me == WALK && point == 1) { stage = 1; until(2, 100); }
    if (me == WALK && point == 2) { stage = 3; until(4, 100); }
    if (me == OTHER && point == 2) { stage = 2; until(3, 1000); }
}
@LIFTED@
static _Alignas(16) char stack[4][0x8000];
static CPU run(void (*f)(CPU *restrict), uint64_t rcx, uint64_t rdx) {
    CPU c; memset(&c, 0, sizeof c);
    uint64_t *r[] = {&c.rbx, &c.rbp, &c.rsi, &c.rdi, &c.r12, &c.r13, &c.r14, &c.r15};
    for (int i = 0; i < 8; i++) *r[i] = 0x1111111111111111ull * (i + 1);
    c.rcx = rcx; c.rdx = rdx; c.rsp = (uint64_t)stack[me] + 0x6000 - 8;
    f(&c);
    for (int i = 0; i < 8; i++) if (*r[i] != 0x1111111111111111ull * (i + 1)) { printf("REGISTER %d\n", i); exit(3); }
    if (c.rsp != (uint64_t)stack[me] + 0x6000) { printf("STACK\n"); exit(3); }
    return c;
}
static CPU walk(int threaded) { visits = 0; return run(which ? RUN_released : RUN_changed, threaded, 0); }
static void append(int m) { run(RUN_append, ENTRY(m), HEAD); }
static void link_all(int n) {
    AT(HEAD) = AT(HEAD + 8) = HEAD;
    for (int m = 0; m < MESHES; m++) {
        AT(ENTRY(m)) = AT(ENTRY(m) + 8) = ENTRY(m);
        if (m >= n) continue;
        uint64_t last = AT(HEAD + 8);
        AT(ENTRY(m)) = HEAD; AT(ENTRY(m) + 8) = last; AT(last) = ENTRY(m); AT(HEAD + 8) = ENTRY(m);
    }
}
static int length(void) {                       /* -1: forward and backward do not match */
    int n = 0;
    for (uint64_t e = HEAD; ; e = AT(e)) { if (AT(AT(e) + 8) != e || n > MESHES) return -1; if (AT(e) == HEAD) return n; n++; }
}
static void result(const char *what) { printf("%s length=%d enters=%d leaves=%d left=%d\n", what, length(), enters, leaves, cs_depth); fflush(stdout); }

static volatile int stop;
static void mesh_lock(int m) { for (int32_t z = 0; !__atomic_compare_exchange_n(&I32(m, 0x130), &z, 1, 0, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED); z = 0) if (stop == 2) return; I32(m, 0x134) = me; *(short *)(mesh[m].bytes + 0x138) = 1; }
static void mesh_unlock(int m) { I32(m, 0x134) = 0; __atomic_store_n(&I32(m, 0x130), 0, __ATOMIC_RELEASE); }
static void *one_append(void *p) { me = OTHER; until(1, 1000); mesh_lock(1); append(1); mesh_unlock(1); stage = 4; return p; }
static void *many_appends(void *p) {
    me = OTHER;
    for (uint32_t r = 1; !stop;) { r = r * 1664525u + 1013904223u; int m = (r >> 16) % 6; mesh_lock(m); append(m); mesh_unlock(m); if (*(int *)p) nap(1); }
    return p;
}
static void *list_then_mesh(void *p) {
    me = THIRD; until(1, 1000);
    while (!win64_critical_try_for(GVA(LOCK), 1000)) {}
    stage = 2; mesh_lock(3); mesh_unlock(3); win64_critical_unlock(GVA(LOCK));
    return p;
}

int main(int argc, char **argv) {
    const char *what = argv[1]; which = atoi(argv[2]); int milliseconds = argc > 3 ? atoi(argv[3]) : 0;
    pthread_t t; me = WALK; trap = -1;
    for (int i = 0; i < 0x20000; i++) image[i] = (uint64_t)renderer;
    renderer[0xD90 / 8] = (uint64_t)rt; rt[0] = 1;
    ((uint32_t *)rt)[0x54 / 4] = WALK; ((uint32_t *)rt)[0x58 / 4] = 0; ((uint32_t *)rt)[0x5C / 4] = 99;
    for (int m = 0; m < MESHES; m++) *(uint64_t *)(mesh[m].bytes + 0x1B0) = (uint64_t)(no_chunks + 4);
    link_all(4);
    if (!strcmp(what, "plain")) {               /* nobody else: everything as before */
        for (int threaded = 0; threaded < 2; threaded++) for (int n = 0; n <= MESHES; n += 17) { link_all(n); enters = leaves = 0; CPU c = walk(threaded); printf("rax=%d ", (int)(c.rax & 255)); result("PLAIN"); }
        link_all(3);
        me = WALK; enters = leaves = 0; append(1); append(20); result("OWN");
        me = OTHER; enters = leaves = 0; append(2); append(21); result("OTHER");
        for (uint64_t e = AT(HEAD); e != HEAD; e = AT(e)) printf("%d ", number(e - (which ? 0x170 : 0x190)));
        puts("");
    } else if (!strcmp(what, "order")) {
        mode = what; pthread_create(&t, NULL, one_append, NULL);
        I32(2, 0x13C) = I32(3, 0x13C) = 1;      /* only N = 0 (and M = 1) are due */
        walk(1); pthread_join(t, NULL); mode = "";
        printf("list=%d ", length()); I32(2, 0x13C) = I32(3, 0x13C) = 0;
        walk(1); walk(1); result("ORDER");
    } else if (!strcmp(what, "threads") || !strcmp(what, "delay")) {
        int rest = !strcmp(what, "delay"); mode = what;
        pthread_create(&t, NULL, many_appends, &rest);
        int walks = 0;
        for (int64_t end = us_now() + milliseconds * 1000ll; us_now() < end; walks++) walk(1);
        stop = 1; pthread_join(t, NULL);
        int before = length(); walk(1);
        printf("walks=%s list=%s ", walks > 100 ? "many" : "few", before < 0 ? "broken" : "whole"); result("THREADS");
    } else if (!strcmp(what, "third")) {        /* the holder of the list waits for the mesh that the render thread has */
        trap = 3; pthread_create(&t, NULL, list_then_mesh, NULL);
        int64_t start = us_now(); walk(1); int ms = (int)((us_now() - start) / 1000); pthread_join(t, NULL);
        printf("slow=%d kept=%d ", ms > 500, length()); walk(1); result("THIRD");
    } else if (!strcmp(what, "bare")) {         /* the lock is never free: no step may hang */
        me = THIRD; win64_critical_try_for(GVA(LOCK), 0); me = WALK;
        int64_t start = us_now(); walk(1); int ms = (int)((us_now() - start) / 1000); append(9); append(10);
        printf("slow=%d ", ms > 500); me = THIRD; win64_critical_unlock(GVA(LOCK)); me = WALK; result("BARE"); walk(1); result("AFTER");
    } else if (!strcmp(what, "frozen") || !strcmp(what, "middle")) {      /* read from the frozen game: 1 and 0 out, head -> 1, 2 -> 0 back */
        int middle = !strcmp(what, "middle"); link_all(MESHES);          /* "middle": one healthy entry before the broken place */
        uint64_t before = middle ? ENTRY(0) : HEAD, N = ENTRY(middle), M = ENTRY(middle + 1), after = ENTRY(middle + 2);
        AT(M) = AT(M + 8) = M; AT(N) = AT(N + 8) = N; AT(before) = M; AT(after + 8) = N;
        walk(1); printf("walk1=%d ", length()); walk(1); walk(1); result("FROZEN");
    } else if (!strcmp(what, "gone")) {         /* taken out for good between two steps, the list is whole */
        MeshStep s = prey_meshlist_next(GVA(LOCK), HEAD, ENTRY(20));
        printf("end=%d ", s.entry == HEAD); result("GONE");
    }
    return 0;
}
'''


def text_of(edition, state, canonical=False):
    """Text of the two units in one state, whatever the state of the tree is."""
    tree = ROOT / (CANONICAL if canonical else TREES)[edition]
    if not tree.is_dir():
        pytest.skip('no lifted sources')
    out = []
    for unit in UNITS[edition]:
        text = (tree / ('recomp_funcs_%s.c' % unit)).read_bytes().decode('utf-8')
        out.append(fix.transform(fix.transform(text, edition, 'old')[0], edition, state)[0])
    return out


def build(folder, edition, state):
    zig = shutil.which('zig')
    if not zig:
        pytest.skip('zig unavailable')
    texts = text_of(edition, state)
    bodies = {int(m[1], 16): m[2] for t in texts for m in BODY.finditer(t)}
    heads, parts = [], []
    for name, (entry, size, distance, calls) in FUNCTIONS.items():
        shift = distance if edition == 'whiplash' else 0
        entry += shift
        inside = [va for va in bodies if entry <= va < entry + size]
        assert entry in inside
        models = {}
        for va in inside:
            for m in re.finditer(r'L_([0-9A-F]{12})\(c\); (?:LF_RELOAD\(c\);|return;)\s*/\* ([0-9A-F]{12}): (?:call|jmp) ', bodies[va]):
                if int(m[1], 16) not in inside:
                        models[int(m[1], 16)] = calls[int(m[2], 16) - shift]
        assert sorted(set(models.values())) == sorted(set(calls.values()))
        for va in inside:
            def call(m):
                callee = int(m[1], 16)
                return 'R_%X(c)' % callee if callee in inside else 'model_%s(c)' % models.get(callee, 'beyond')
            heads.append('static void R_%X(CPU *restrict c);' % va)
            parts.append('static void R_%X(CPU *restrict c)\n{\n%s\n}' % (va, CALL.sub(call, bodies[va])))
        parts.append('#define RUN_%s R_%X' % (name, entry))
    lists = {'base': (0x18227C830, 0x18227C810), 'whiplash': (0x1823F38B0, 0x1823F3890)}[edition]
    prologue = texts[0][:texts[0].index('\nvoid L_')].replace(fix.INCLUDE, '')
    defines = '#define LOCK 0x%Xull\n#define LIST_changed 0x%Xull\n#define LIST_released 0x%Xull\n' % (fix.LOCK[edition], *lists)
    models, main = HARNESS.split('@LIFTED@')
    text = ('#define PREY_MESHLIST_DIAG 1\nstatic void test_race(void);\n#define PREY_MESHLIST_RACE() test_race()\n#include "%s"\n'
            % (ROOT / 'android/host/prey_meshlist.c').as_posix()) + prologue + '\n' + defines + models + '\n'.join(heads + parts) + main
    src, exe = folder / ('%s-%s.c' % (edition, state)), folder / ('%s-%s.exe' % (edition, state))
    src.write_text(text, encoding='utf-8')
    r = subprocess.run([zig, 'cc', '-O2', '-w', '-std=gnu11', '-I', str(ROOT / 'native/runtime64'), '-I', str(ROOT / TREES[edition]),
                        str(src), '-o', str(exe), '-lpthread'], capture_output=True, text=True)
    assert r.returncode == 0, r.stderr[-3000:]
    return exe


@pytest.fixture(scope='module')
def programs(tmp_path_factory):
    folder = tmp_path_factory.mktemp('meshlist')
    keys = [(e, s) for e in sorted(TREES) for s in ('old', 'delay', 'new')]
    with ThreadPoolExecutor(3) as pool:
        return dict(zip(keys, pool.map(lambda k: build(folder, *k), keys)))


def play(exe, what, released, ms=0):
    r = subprocess.run([str(exe), what, str(int(released)), str(ms)], capture_output=True, text=True, timeout=60)
    assert r.returncode == 0, r.stdout + r.stderr
    return ' '.join(r.stdout.split()), r.stderr


BOTH = pytest.mark.parametrize('released', (False, True), ids=('changed', 'released'))
EDITION = pytest.mark.parametrize('edition', sorted(TREES))


@EDITION
@BOTH
def test_alone_nothing_changes(programs, edition, released):
    old, new = (play(programs[edition, s], 'plain', released) for s in ('old', 'new'))
    drop = lambda t: re.sub(r'enters=\d+ leaves=\d+ ', '', t)
    assert drop(old[0]) == drop(new[0]) and 'left=0' in new[0]
    assert old[0].endswith('0 1 20 2 21') and all(a == b for a, b in re.findall(r'enters=(\d+) leaves=(\d+)', new[0]))
    counts = lambda t: [int(n) for n in re.findall(r'enters=(\d+)', t)]
    assert counts(old[0]) == [1, 1, 1, 0, 0, 0, 0, 2]                   # the whole walk under the lock, or none; own appends none
    assert counts(new[0]) == [2, 36, 70, 1, 35, 69, 2, 2]               # one short step to begin, two per entry
    assert new[1] == ''


@EDITION
@BOTH
def test_fixed_order(programs, edition, released):
    """The order that leaves exactly the list read from the frozen game."""
    assert play(programs[edition, 'delay'], 'order', released)[0] == 'list=-1 ENDLESS'
    out, log = play(programs[edition, 'new'], 'order', released)
    assert re.fullmatch(r'list=\d ORDER length=0 enters=(\d+) leaves=\1 left=0', out), out
    assert 'points to itself' not in log and 'repaired' not in log


@EDITION
def test_two_threads(programs, edition):
    """Real threads.  Old units: no delay added, and with the delay of the diagnostic build (X); then the repair (and Y)."""
    jobs = [('old', 'threads', r) for r in (0, 1)] + [('delay', 'delay', r) for r in (0, 1)]
    for state, what, released in jobs:
        out = play(programs[edition, state], what, released, 20000)[0]
        assert out == 'ENDLESS' or 'list=broken' in out, (state, what, released, out)
    for what in ('threads', 'delay'):
        for released in (0, 1):
            out, log = play(programs[edition, 'new'], what, released, 3000)
            assert re.fullmatch(r'walks=many list=whole THREADS length=0 enters=(\d+) leaves=\1 left=0', out), (what, released, out)
            # A read without the lock is the harmless way out when a loaded PC stops the holder for 50 ms; the list is whole.
            assert 'points to itself' not in log and 'append without the lock' not in log and 'busy:' in log


@EDITION
def test_holder_that_waits_for_the_mesh(programs, edition):
    out, log = play(programs[edition, 'new'], 'third', False)
    assert re.fullmatch(r'slow=0 kept=1 THIRD length=0 enters=(\d+) leaves=\1 left=0', out), out
    assert log.count('take-out skipped') == 1 and 'without the lock' not in log


@EDITION
def test_lock_never_free(programs, edition):
    out, log = play(programs[edition, 'new'], 'bare', False)
    assert out.startswith('slow=0 BARE length=6 ') and out.endswith('left=0') and 'AFTER length=0' in out, out
    assert log.count('take-out skipped') == 4 and log.count('read without the lock') == 1 and log.count('append without the lock: owner=') == 2


@EDITION
@BOTH
def test_entry_that_points_to_itself(programs, edition, released):
    for what in ('frozen', 'middle'):
        assert play(programs[edition, 'old'], what, released)[0] == 'ENDLESS'
    out, log = play(programs[edition, 'new'], 'frozen', released)
    assert out.startswith('walk1=0 FROZEN length=0') and out.endswith('left=0')
    assert log.count('points to itself') == 1 and log.count('list repaired') == 1 and 'kept=0+32' in log
    out, log = play(programs[edition, 'new'], 'middle', released)       # found at a "next": the rest comes at the next walk
    assert out.startswith('walk1=31 FROZEN length=0') and out.endswith('left=0')
    assert log.count('points to itself') == 1 and log.count('list repaired') == 1
    out, log = play(programs[edition, 'new'], 'gone', released)
    assert out == 'end=1 GONE length=4 enters=1 leaves=1 left=0' and 'repaired' not in log


@EDITION
def test_tool(edition):
    for canonical in (False, True):
        for old, new, delay in zip(*(text_of(edition, s, canonical) for s in ('old', 'new', 'delay'))):
            assert fix.INCLUDE not in old and 'MESHLIST' not in old
            assert fix.transform(new, edition)[:2] == (new, 0)
            assert fix.transform(new, edition, 'old')[0] == old
            assert fix.transform(delay, edition)[0] == new
            fresh = [x for x in new.splitlines() if 'PREY_MESHLIST' in x or 'prey_meshlist' in x]
            assert fresh and not any(re.search(r'\b(if|for|while|goto|return)\b|[?<>]|&&|\|\||==|!=', x.replace('->', '.')) for x in fresh)
            assert len(re.findall(r'/\* [0-9A-F]{12}: ', new)) == len(re.findall(r'/\* [0-9A-F]{12}: ', old))
            for name, (first, rows, *_) in fix.SITES.items():
                for _, offset, asm in rows:
                    row = '/* %012X: %s */' % (first[edition] + offset, asm)
                    if row in old:
                        with pytest.raises(ValueError):
                            fix.transform(old.replace(row, row.replace(asm, 'nop')), edition)
                        with pytest.raises(ValueError):
                            fix.transform(old.replace('    ' + old.split(row)[0].rsplit('\n    ', 1)[1] + row, '    c->rax = 0; ' + row), edition)


def test_project_trees_are_repaired():
    for edition in TREES:
        for trees in (TREES, CANONICAL):
            tree = ROOT / trees[edition]
            if not tree.is_dir():
                pytest.skip('no lifted sources')
            assert fix.repair_tree(tree, edition, check=True) == 0


def test_wired_into_both_lifters():
    for name in ('lift_prey.py', 'lift_one_whiplash.py'):
        text = (ROOT / 'tools' / name).read_text(encoding='utf-8')
        assert text.index('direct_calls.transform') < text.index('fix_mesh_list_lock.repair_tree') < text.index('import localflags')


@EDITION
def test_localflags_keeps_the_repair(edition):
    import localflags
    old = localflags.RESTRICT
    try:
        localflags.configure(edition)
        localflags.RESTRICT = True
        for canonical, restricted in zip(text_of(edition, 'new', True), text_of(edition, 'new')):
            stats = dict.fromkeys(('transformed', 'no_flags', 'eh_skipped', 'spills', 'spills_other', 'reloads', 'native_calls',
                                   'native_regions', 'restrict_functions', 'restrict_skipped_units'), 0)
            lines = localflags.transform_unit(canonical, stats).split('\n')
            want = [fix.squeeze(x) for x in restricted.split('\n') if 'MESHLIST' in x or 'meshlist' in x]
            assert [fix.squeeze(x) for x in lines if 'MESHLIST' in x or 'meshlist' in x] == want and len(want) > 3
    finally:
        localflags.configure('base')
        localflags.RESTRICT = old


def test_delay_is_never_in_a_release(tmp_path):
    """The delay needs -DPREY_MESHLIST_DIAG; no build script knows it and no production object holds it."""
    for path in list((ROOT / 'tools').rglob('*.py')) + [ROOT / 'WORKER_BRIEF.md', ROOT / 'CLAUDE.md']:
        if path.exists():
            assert 'PREY_MESHLIST_DIAG' not in path.read_text(encoding='utf-8', errors='replace'), path
    header = (ROOT / 'native/runtime64/spin/cpu64_meshlist.h').as_posix()
    source = tmp_path / 'a.c'
    source.write_text('#include "%s"\nuint64_t f(uint64_t a) { return prey_meshlist_take_out(1, a, 2); }\n' % header)
    zig = shutil.which('zig')
    for extra, there in (([], False), (['-DPREY_MESHLIST_DIAG'], True)):
        if zig:
            out = subprocess.run([zig, 'cc', '-E', *extra, str(source)], capture_output=True, text=True).stdout
            assert 'prey_meshlist_take_out' in out and ('diag_delay' in out) == there
    for folder in ('objects-pgo7-acq', 'objects-whiplash-acq'):
        for unit in UNITS['base'] + UNITS['whiplash']:
            obj = ROOT / 'build/arm64' / folder / ('recomp_funcs_%s.o' % unit)
            assert not obj.exists() or b'PREY_MESHLIST_DIAG' not in obj.read_bytes()
