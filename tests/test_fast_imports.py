"""The direct handlers of hot imports (win64_*_fast_import) give what the dispatch by name gives, on the PC."""
import re
import shutil
import subprocess
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[1]
HOST = ROOT / "android/host"

COMMON = r'''
#include <setjmp.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cpu64.h"
#define CHECK(x) do { if (!(x)) { printf("line %d: %s\n", __LINE__, #x); exit(1); } } while (0)
static uint64_t seed = 88172645463325252ull;
static uint64_t rnd(void) { seed ^= seed << 13; seed ^= seed >> 7; seed ^= seed << 17; return seed; }
static void fill(CPU *c) { for (size_t i = 0; i < sizeof *c / 8; ++i) ((uint64_t *)c)[i] = rnd(); }
'''

MATH = COMMON + r'''
#include <errno.h>
#include <math.h>
static jmp_buf out; static int guest_errno;
static _Noreturn void test_exit(int code) { longjmp(out, code ? code : 1); }
void win64_stdio_set_errno(int e) { guest_errno = e; }
uint64_t win64_math_error_handler(void) { return 0; }
void *win64_pointer(uint64_t p, size_t n, int w) { return (void *)(uintptr_t)p; }
#undef stderr
#define stderr quiet
static FILE *quiet;
#define _Exit test_exit
#include "win64_math.c"
#undef _Exit
static int run(CPU *c, const char *name, int (*fast)(CPU *), int *stopped) {
    guest_errno = 0;
    *stopped = setjmp(out);
    if (*stopped) return 0;
    return fast ? fast(c) : win64_math_call(c, name);
}
int main(void) {
    static const uint32_t special[] = {0, 0x80000000, 1, 0x80000001, 0x007fffff, 0x00800000, 0x80800000, 0x38ffffff, 0x39000000, 0x31ffffff, 0x32000000,
        0x3f800000, 0xbf800000, 0x3f7fffff, 0x3f800001, 0x3f000000, 0x40490fdb, 0x4b000000, 0x7f7fffff, 0x7f800000, 0xff800000, 0x7fc00000, 0x7f812345, 0xffc12345};
    quiet = fopen("quiet.txt", "w");
    unsigned long calls = 0, stops = 0;
    for (size_t k = 0; k < sizeof math_fast / sizeof *math_fast; ++k) {
        const char *name = math_fast[k].name;
        /* Nobody in front of this handler takes the name, so the chain ends at the same one. */
        CPU probe = {0}; probe.mxcsr = 0x1f80; int stopped;
        CHECK(run(&probe, name, NULL, &stopped) == 1 && !stopped);
        unsigned slot = math_memo_slot(name);
        CHECK(math_memo[slot].name == name && math_chain[math_memo[slot].handler] == math_fast[k].handler);
        CHECK(win64_math_fast_import(name) == math_fast[k].fast);
        for (int i = 0; i < 60000; ++i) {
            CPU a, b; fill(&a);
            a.mxcsr = 0x1f80 | (rnd() & 3) << 13 | ((rnd() & 7) ? 0 : 0x8040) | (rnd() & 63);
            if (i % 997 == 0) a.mxcsr &= ~0x1000u;      /* an unmasked exception: both stop */
            int wide = !strcmp(name, "sin") || !strcmp(name, "cos");
            for (int r = 0; r < 2; ++r) {
                float f = (float)((int64_t)rnd() % 2000001 - 1000000) / (r ? 1000.f : 250000.f); double d = f;
                if (wide) memcpy(&a.xmm[r], &d, 8);
                else memcpy(&a.xmm[r], &f, 4);
                if (i % 3 == 0) a.xmm[r].u32[0] = special[rnd() % 24];
                else if (i % 3 == 1 && !wide) a.xmm[r].u32[0] = (uint32_t)rnd();
            }
            b = a; int sa, sb, ea, ra = run(&a, name, NULL, &sa); ea = guest_errno;
            int rb = run(&b, name, math_fast[k].fast, &sb);
            CHECK(sa == sb && ra == rb && ea == guest_errno);
            if (!sa) CHECK(!memcmp(&a, &b, sizeof a));
            ++calls; stops += sa != 0;
        }
    }
    CHECK(!win64_math_fast_import("sqrtf") && !win64_math_fast_import("sinff") && !win64_math_fast_import(""));
    CHECK(stops < calls / 2);
    puts("ok");
}
'''

STRING = COMMON + r'''
void *win64_pointer(uint64_t p, size_t n, int w) { return (void *)(uintptr_t)p; }
const char *win64_string_a(uint64_t p) { return (const char *)(uintptr_t)p; }
CODE
int main(void) {
    static const char *names[] = {"strstr", "strchr", "strrchr"};
    char a[80], b[8];
    for (int i = 0; i < 400000; ++i) {
        int n = rnd() % 70, m = rnd() % 5;
        for (int k = 0; k < n; ++k) a[k] = "abc\xe4"[rnd() % 4]; a[n] = 0;
        for (int k = 0; k < m; ++k) b[k] = "abc\xe4"[rnd() % 4]; b[m] = 0;
        int w = i % 3; CPU x, y; fill(&x); x.rcx = (uintptr_t)a; x.rdx = w ? (rnd() & ~255ull) | (uint8_t)"abcd\xe4\0"[rnd() % 6] : (uintptr_t)b; y = x;
        CHECK(win64_string_call(&x, names[w]) == 1 && win64_string_fast_import(names[w])(&y) == 1 && !memcmp(&x, &y, sizeof x));
    }
    CHECK(!win64_string_fast_import("strncmp"));
    puts("ok");
}
'''

STDIO = COMMON + r'''
#define NAMES
typedef struct { char *bytes; uint64_t length; } output;
typedef struct { FILE *native; uint64_t guest; } file_state;
static uint64_t args[8], seen[12]; static int prints;
static uint64_t win64_argument(CPU *c, unsigned i) { return args[i]; }
static int format_buffer(CPU *c, uint64_t options, uint64_t buffer, uint64_t capacity, uint64_t max_count, uint64_t format, uint64_t locale, uint64_t va, int secure, int counted) {
    uint64_t v[] = {options, buffer, capacity, max_count, format, locale, va, (uint64_t)secure, (uint64_t)counted, (uintptr_t)c};
    memcpy(seen, v, sizeof v); ++prints; return -(int)(options & 7);
}
static void files_init(void) {}
static int stream_call(CPU *c, const char *n) { return 0; }
#define OUTPUT_LIMIT 1
static char standard_files[3];
static _Noreturn void stdio_stop(const char *s) { exit(3); }
static uint32_t count_exchange(int v) { return 0; } static uint32_t count_enabled(void) { return 0; }
static file_state *stream_acquire(uint64_t h) { return 0; } static void stream_release(file_state *s) {}
static void stream_lock(FILE *f) {} static void stream_unlock(FILE *f) {} static void unbuffered_check(uint64_t g) {}
static output render(const char *f, uint64_t va, uint64_t o, uint32_t m, uint64_t l, int s) { output x = {0}; return x; }
static const char *win64_string_a(uint64_t p) { return 0; } static void win64_stdio_set_errno(int e) {}
#include <errno.h>
CODE
int main(void) {
    static const char *names[] = {"__stdio_common_vsprintf", "__stdio_common_vsprintf_s", "__stdio_common_vsnprintf_s"};
    for (int i = 0; i < 3000; ++i) {
        CPU x, y; fill(&x); y = x; for (int k = 0; k < 8; ++k) args[k] = rnd();
        uint64_t first[10];
        CHECK(win64_stdio_call(&x, names[i % 3]) == 1); memcpy(first, seen, 72);
        CHECK(win64_stdio_fast_import(names[i % 3])(&y) == 1 && !memcmp(first, seen, 72) && !memcmp(&x, &y, sizeof x) && prints == 2 * i + 2);
    }
    CHECK(!win64_stdio_fast_import("__stdio_common_vfprintf") && !win64_stdio_fast_import("vsprintf"));
    puts("ok");
}
'''

RENDER = COMMON + r'''
#include <ctype.h>
#include <errno.h>
#include <fenv.h>
#include <float.h>
#include <limits.h>
#include <math.h>
#define OUTPUT_LIMIT (16u*1024u*1024u)
void *win64_pointer(uint64_t p, size_t n, int w) { return (void *)(uintptr_t)p; }
const char *win64_string_a(uint64_t p) { return (const char *)(uintptr_t)p; }
static int count_enabled(void) { return 0; }
static _Noreturn void stdio_stop(const char *s) { printf("stop %s\n", s); exit(3); }
static void win64_stdio_set_errno(int e) {}
CODE
'''

RENDER_MAIN = r'''
int main(void) {
    static const char *lengths[] = {"", "h", "hh", "l", "ll", "I64", "I32", "z"};
    static char words[4][400] = {"", "a", "models/props\xc3\xa9", ""}; memset(words[3], 'x', 390);
    long plain = 0;
    for (int i = 0; i < 300000; ++i) {
        char format[200]; int n = 0; uint64_t va[24]; int k = 0, parts = 1 + rnd() % 4;
        for (int j = 0; j < parts; ++j) {
            n += sprintf(format + n, "%s%%", rnd() % 2 ? "t:" : "");
            if (rnd() % 4 == 0) { static const char f[] = "-+ #0"; for (int q = rnd() % 3; q >= 0; --q) format[n++] = f[rnd() % 5]; }
            if (rnd() % 4 == 0) n += sprintf(format + n, "%d", (int)(rnd() % 70));
            if (rnd() % 6 == 0) n += sprintf(format + n, ".%d", (int)(rnd() % 60));
            if (rnd() % 3) { n += sprintf(format + n, "%s%c", lengths[rnd() % 8], "diuoxX"[rnd() % 6]); va[k++] = rnd() % 3 ? rnd() >> (rnd() % 64) : (uint64_t)-(int64_t)(rnd() % 100); }
            else if (rnd() % 9) { format[n++] = 's'; va[k++] = rnd() % 20 ? (uintptr_t)words[rnd() % 4] : 0; }
            else { format[n++] = 'c'; va[k++] = 'a' + rnd() % 20; }
        }
        format[n] = 0; size_t limit = rnd() % 5 ? OUTPUT_LIMIT : rnd() % 90;
        output a = new_render(format, (uintptr_t)va, 0, 0x1f80, limit, 0), b = old_render(format, (uintptr_t)va, 0, 0x1f80, limit, 0);
        if (a.length != b.length || a.truncated != b.truncated || memcmp(a.bytes, b.bytes, a.length + 1)) { printf("format %s\n[%s]\n[%s]\n", format, a.bytes, b.bytes); return 1; }
        plain += a.length > 0; free(a.bytes); free(b.bytes);
    }
    CHECK(plain > 200000);
    puts("ok");
}
'''

SYNC = COMMON + r'''
typedef int pid_t_; 
#define pid_t int
typedef int pthread_mutex_t, pthread_cond_t;
static int locked, broadcasts, now_tid;
static jmp_buf out;
static int pthread_mutex_lock(pthread_mutex_t *m) { CHECK(!locked); locked = 1; return 0; }
static int pthread_mutex_unlock(pthread_mutex_t *m) { CHECK(locked); locked = 0; return 0; }
static int pthread_cond_broadcast(pthread_cond_t *c) { ++broadcasts; return 0; }
static int pthread_cond_wait(pthread_cond_t *c, pthread_mutex_t *m) { longjmp(out, 1); }     /* would block: not used here */
static void condition_init(pthread_cond_t *c) { *c = 0; }
static int gettid(void) { return now_tid; }
static _Noreturn void sync_stop(const char *d, int e) { longjmp(out, 2); }
static void store_word(uint64_t a, uint64_t v) { memcpy((void *)(uintptr_t)a, &v, 8); }
static uint64_t load_word(uint64_t a) { uint64_t v; memcpy(&v, (void *)(uintptr_t)a, 8); return v; }
typedef struct shared_owner {pid_t tid;unsigned count;struct shared_owner *next;} shared_owner;
typedef struct srw_state {
    uint64_t address;unsigned readers,waiting_writers;pid_t writer;
    shared_owner *owners;pthread_cond_t changed;struct srw_state *next;
} srw_state;
static pthread_mutex_t sync_mutex; static srw_state *srw_states;
CODE
#define LOCKS 700
static uint64_t words[2][LOCKS];
static srw_state *find(uint64_t a) { for (srw_state *s = srw_states; s; s = s->next) if (s->address == a) return s; return 0; }
static int owners(srw_state *s, int tid) { int n = 0; for (shared_owner *o = s->owners; o; o = o->next) if (o->tid == tid) n = o->count; return n; }
int main(void) {
    static const char *names[] = {"AcquireSRWLockExclusive", "AcquireSRWLockShared", "TryAcquireSRWLockExclusive", "TryAcquireSRWLockShared",
                                  "ReleaseSRWLockExclusive", "ReleaseSRWLockShared"};
    long done = 0, refused = 0;
    for (int i = 0; i < 600000; ++i) {
        int k = rnd() % (i & 1 ? LOCKS : 9), w = rnd() % 6; now_tid = 1 + rnd() % 3;
        srw_state *s = find((uintptr_t)&words[0][k]);
        /* Only what a correct program does: no wait that nobody ends, no release by a stranger. */
        int free_x = !s || (!s->writer && !s->readers), free_s = !s || (!s->writer && !s->waiting_writers);
        if (w == 0 && !free_x || w == 1 && !free_s || w == 4 && (!s || s->writer != now_tid) || w == 5 && (!s || !owners(s, now_tid))) continue;
        CPU c[2]; fill(&c[0]); c[1] = c[0]; int woke[2];
        for (int run = 0; run < 2; ++run) {
            c[run].rcx = (uintptr_t)&words[run][k]; int before = broadcasts;
            if (setjmp(out)) CHECK(!"stopped");
            CHECK((run ? win64_sync_fast_import(names[w])(&c[1]) : win64_sync_call(&c[0], names[w])) == 1 && !locked);
            woke[run] = broadcasts - before; c[run].rcx = 0;
        }
        srw_state *a = find((uintptr_t)&words[0][k]), *b = find((uintptr_t)&words[1][k]);
        CHECK(!memcmp(&c[0], &c[1], sizeof c[0]) && words[0][k] == words[1][k] && woke[0] == woke[1]);
        CHECK(a && b && a->readers == b->readers && a->writer == b->writer && a->waiting_writers == b->waiting_writers);
        for (int t = 1; t < 4; ++t) CHECK(owners(a, t) == owners(b, t));
        ++done; refused += (w == 2 || w == 3) && !c[0].rax;
    }
    CHECK(done > 100000 && refused > 1000);
    /* The recent state of a slot is never taken for another address, and a word nobody registered still stops. */
    static uint64_t strange = 7;
    CPU c = {0}; c.rcx = (uintptr_t)&strange;
    if (!setjmp(out)) { win64_sync_fast_import(names[0])(&c); CHECK(!"must stop"); }
    CHECK(!win64_sync_fast_import("InitializeSRWLock") && !win64_sync_fast_import("SleepConditionVariableSRW"));
    puts("ok");
}
'''


def cut(source, head, tail="\n}\n"):
    start = source.index(head)
    return source[start:source.index(tail, start) + len(tail)]


def run(tmp_path, text):
    zig = shutil.which("zig")
    if not zig:
        pytest.skip("zig is not installed")
    (tmp_path / "t.c").write_text(text, encoding="utf-8")
    exe = tmp_path / "t.exe"
    built = subprocess.run([zig, "cc", "-std=gnu11", "-O2", "-w", "-ffp-contract=off", "-fno-strict-aliasing", "-fwrapv", "-fno-sanitize=undefined",
                            "-I", str(ROOT / "native/runtime64"), "-I", str(HOST), str(tmp_path / "t.c"), "-o", str(exe)], capture_output=True, text=True)
    assert not built.returncode, built.stderr[-3000:]
    done = subprocess.run([str(exe)], capture_output=True, text=True, cwd=tmp_path)
    assert (done.returncode, done.stdout) == (0, "ok\n"), (done.returncode, done.stdout[-500:])


def test_math(tmp_path):
    run(tmp_path, MATH)


def test_strings(tmp_path):
    source = (HOST / "win64_string.c").read_text(encoding="utf-8")
    code = cut(source, "static _Noreturn void string_stop(") + cut(source, "static unsigned element(") + cut(source, "static size_t bounded_length(")
    code += cut(source, "static int fast_strstr(") + cut(source, "static int fast_strchr(") + cut(source, "static int fast_strrchr(")
    code += cut(source, "int (*win64_string_fast_import(")
    body = cut(source, "int win64_string_call(CPU *c")
    parts = [body[body.index('    if(!strcmp(name,"%s")' % n):] for n in ("strchr", "strstr")]
    code += "int win64_string_call(CPU *c,const char *name) {\n" + "".join(p[:p.index("\n    }\n") + 7] for p in parts) + "    return 0;\n}\n"
    run(tmp_path, STRING.replace("CODE", code))


def test_formatted_prints(tmp_path):
    source = (HOST / "win64_stdio.c").read_text(encoding="utf-8")
    start = source.index("static int common_print(")
    run(tmp_path, STDIO.replace("CODE", source[start:source.index("\n}\n", source.index("int win64_stdio_call(CPU *c")) + 3]))


def test_short_prints(tmp_path):
    """Numbers formatted once and plain %s copied, against the same code without the two shortcuts."""
    source = (HOST / "win64_stdio.c").read_text(encoding="utf-8")
    first = source.index("typedef struct { char *bytes; size_t length,capacity,limit; int truncated; } output;")
    helpers = source[first:source.index("static output render(")]
    new = source[source.index("static output render("):source.index("static int format_buffer(")]
    old = new
    for start, end in (("            char small[48];", "append(&o,small,(size_t)n);continue;}\n"),
                       ("            if(s.type=='s'&&s.precision<0&&!s.width", "append(&o,str,length);continue;\n            }\n")):
        at = old.index(start)
        old = old[:at] + old[old.index(end, at) + len(end):]
    code = helpers + new.replace("static output render(", "static output new_render(") + old.replace("static output render(", "static output old_render(")
    run(tmp_path, RENDER.replace("CODE", code) + RENDER_MAIN)


def test_srw_locks(tmp_path):
    source = (HOST / "win64_sync.c").read_text(encoding="utf-8")
    code = re.search(r"static pid_t current_tid\(void\).*\n", source)[0]
    code += source[source.index("static srw_state *srw_recent"):source.index("static cv_state *get_cv(")]
    code += source[source.index("static shared_owner **owner_slot("):source.index("static uint64_t sleep_srw(")]
    code += source[source.index("static int srw_fast("):source.index("int win64_sync_call(CPU *cpu")]
    body = cut(source, "int win64_sync_call(CPU *cpu")
    code += "int win64_sync_call(CPU *cpu,const char *name) {\n" + body[body.index("    int initialize="):]
    run(tmp_path, SYNC.replace("CODE", code))


def test_the_dispatcher_binds_them_to_the_step_they_replace():
    source = (HOST / "win64.c").read_text(encoding="utf-8")
    chain = source[source.index("static int import_chain("):source.index("#undef IMPORT_STEP")]
    for step, call, fast in ((24, "win64_stdio_call", "win64_stdio_fast_import"), (26, "win64_string_call", "win64_string_fast_import"),
                             (29, "win64_math_call", "win64_math_fast_import"), (34, "win64_sync_call", "win64_sync_fast_import")):
        after = chain[chain.index("IMPORT_STEP(%d)" % step):]
        assert call + "(c,name)) IMPORT_DONE;" in after[:after.index("IMPORT_STEP(", 12)]
        assert "step==%d && (f=%s(name))) return f;" % (step, fast) in source


CACHE = COMMON + r'''
#include <pthread.h>
#include <stdatomic.h>
typedef int (*fast_import_fn)(CPU *);
#define FP_PERF_IMPORT_NAME(d, n) ((void)0)
#define NAMES 400
static char names[NAMES][8];
static atomic_int fills[NAMES], chains, direct, wrong;
static int number(const char *name) { return (int)(name - names[0]) / 8; }
static int fast_a(CPU *c) { c->rax = 0xA; atomic_fetch_add(&direct, 1); return 1; }
static int fast_b(CPU *c) { c->rax = 0xB; atomic_fetch_add(&direct, 1); return 1; }
static unsigned import_flags(const char *dll) { return dll[0]; }
/* i % 4: 0 and 1 have a direct handler, 2 has none, 3 is an import nobody knows. */
static int import_chain(CPU *c, const char *dll, const char *name, unsigned flags, unsigned start, unsigned *handled) {
    const int i = number(name);
    atomic_fetch_add(&chains, 1);
    if (flags != 'k' || (start && start != (unsigned)i % 30 + 1)) atomic_fetch_add(&wrong, 1);
    if (i % 4 == 3) return 0;
    *handled = i % 30 + 1; c->rax = i % 4 == 0 ? 0xA : i % 4 == 1 ? 0xB : 0xC; c->rsp += 8;
    return 1;
}
static fast_import_fn fast_import_for(const char *name, unsigned flags, unsigned step) {
    const int i = number(name);
    atomic_fetch_add(&fills[i], 1);
    for (volatile int spin = 0; spin < 2000; ++spin) {}     /* leave the entry half filled for a while */
    return i % 4 == 0 ? fast_a : i % 4 == 1 ? fast_b : NULL;
}
CODE
static pthread_barrier_t gate;
static const char dll[] = "kernel32.dll";
static void *worker(void *unused) {
    for (int i = 0; i < NAMES; ++i) {
        pthread_barrier_wait(&gate);
        for (int k = 0; k < 40; ++k) {
            CPU c; memset(&c, 0, sizeof c); c.rsp = 0x1000;
            const int done = win64_dispatch_import(&c, dll, names[i]);
            const fast_import_fn f = win64_import_fast(dll, names[i]);
            if (done != (i % 4 != 3) || c.rsp != 0x1000 + 8u * done || (done && c.rax != 0xAu + i % 4)) atomic_fetch_add(&wrong, 1);
            if (f && f != (i % 4 == 0 ? fast_a : i % 4 == 1 ? fast_b : NULL)) atomic_fetch_add(&wrong, 1);
        }
    }
    return NULL;
}
int main(void) {
    pthread_t t[12];
    pthread_barrier_init(&gate, NULL, 12);
    for (int i = 0; i < 12; ++i) pthread_create(&t[i], NULL, worker, NULL);
    for (int i = 0; i < 12; ++i) pthread_join(t[i], NULL);
    CHECK(!wrong);
    for (int i = 0; i < NAMES; ++i) CHECK(fills[i] == (i % 4 != 3));      /* one thread fills an entry, once */
    for (int i = 0; i < NAMES; ++i) CHECK(!win64_import_fast(dll, names[i]) == (i % 4 >= 2));
    const int before = chains;
    CPU c; memset(&c, 0, sizeof c);
    for (int i = 0; i < NAMES; ++i) win64_dispatch_import(&c, dll, names[i]);
    CHECK(chains - before == NAMES / 2);                                    /* direct ones do not walk the names again */
    CHECK(direct > 0);
    puts("ok");
    return 0;
}
'''


def test_first_calls_from_many_threads_fill_an_entry_once(tmp_path):
    source = (HOST / "win64.c").read_text(encoding="utf-8")
    code = source[source.index("#define IMPORT_CACHE 8192u"):source.index("int win64_dispatch_dynamic(CPU *c,uint64_t address)")]
    run(tmp_path, CACHE.replace("CODE", code))
