"""PREY_HITCH pak_by=: which thread read how much from packs (ReadFile and fread)."""
import shutil
import subprocess
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[1]
HOST = ROOT / 'android/host'


def run(tmp_path, source):
    zig = shutil.which('zig')
    if not zig:
        pytest.skip('zig missing')
    (tmp_path / 't.c').write_text(source, encoding='utf-8')
    exe = tmp_path / 't.exe'
    built = subprocess.run([zig, 'cc', '-std=gnu11', '-O2', '-Wall', '-Werror=implicit-function-declaration', '-I', str(HOST), str(tmp_path / 't.c'), '-o', str(exe)],
                           capture_output=True, text=True, timeout=300)
    assert built.returncode == 0, built.stderr
    done = subprocess.run([str(exe)], capture_output=True, text=True, timeout=60, cwd=tmp_path)
    assert done.returncode == 0, done.stdout + done.stderr
    return done.stdout


HEAD = r'''
#include <assert.h>
#include <inttypes.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <windows.h>
#define LOAD(x) atomic_load_explicit(&(x), memory_order_relaxed)
#define ADD(x,v) atomic_fetch_add_explicit(&(x), (v), memory_order_relaxed)
static _Atomic int next_tid = 100;
static int gettid(void) { static _Thread_local int id; if (!id) id = next_tid++; return id; }
#define PAK_READER_COMM "comm%d"
static void token(char *t) { for (; *t; ++t) if (*t == ' ') *t = '_'; }
#include "prey_pak_readers.inc"
static void thread(DWORD (WINAPI *f)(void *), void *a) { HANDLE h = CreateThread(0, 0, f, a, 0, 0); assert(h); WaitForSingleObject(h, INFINITE); CloseHandle(h); }
static void comm(int tid, const char *name) { char p[32]; snprintf(p, sizeof p, "comm%d", tid); FILE *f = fopen(p, "w"); fprintf(f, "%s\n", name); fclose(f); }
'''


def test_line_names_the_threads_and_counts_only_the_gap(tmp_path):
    run(tmp_path, HEAD + r'''
static DWORD WINAPI stream(void *a) { for (int i = 0; i < 40; ++i) pak_reader_add(0, 65536, 100000); return 0; }
static DWORD WINAPI late(void *a) { pak_reader_add(1, 1, 1000); return 0; }
int main(void) {
    PakReader zero[PAK_READERS], base[PAK_READERS], now[PAK_READERS]; char text[256];
    memset(base, 0xAA, sizeof base); pak_readers_snapshot(zero);
    for (int i = 0; i < PAK_READERS; ++i) assert(!zero[i].reads[0] && !zero[i].reads[1] && !zero[i].bytes && !zero[i].ns);
    pak_readers_text(text, sizeof text, zero, zero); assert(!strcmp(text, " pak_by=-"));
    comm(100, "Main"); comm(101, "Streaming File");
    pak_reader_add(1, 1048576, 5000000);
    pak_readers_snapshot(base);
    pak_readers_text(text, sizeof text, base, zero); assert(!strcmp(text, " pak_by=Main:0r+1f/1.000/5.00"));
    pak_reader_add(1, 524288, 30000000); pak_reader_add(1, 524288, 3200000); pak_reader_add(0, 0, 0);
    thread(stream, 0);
    pak_readers_snapshot(now);
    pak_readers_text(text, sizeof text, now, base);
    puts(text);
    assert(!strcmp(text, " pak_by=Main:1r+2f/1.000/33.20,Streaming_File:40r+0f/2.500/4.00"));
    pak_readers_text(text, sizeof text, now, now); assert(!strcmp(text, " pak_by=-"));
    /* more threads than slots: the last slot is shared, nothing is lost; a dead thread has no name */
    memcpy(base, now, sizeof base);
    for (int i = 0; i < 30; ++i) thread(late, 0);
    pak_readers_snapshot(now);
    uint64_t sum = 0; for (int i = 0; i < PAK_READERS; ++i) sum += now[i].reads[1] - base[i].reads[1];
    assert(sum == 30 && now[PAK_READERS - 1].reads[1] == 21);
    pak_readers_text(text, sizeof text, now, base); puts(text);
    assert(strstr(text, " pak_by=others:0r+21f/") == text && strstr(text, ",gone@10"));
    /* a short buffer is cut, never overrun */
    for (size_t cap = 1; cap < 80; ++cap) { char small[96]; memset(small, 7, sizeof small); pak_readers_text(small, cap, now, base); assert(memchr(small, 0, cap) && small[cap] == 7); }
    /* cost guard: a read adds four counters and nothing else */
    LARGE_INTEGER f, a, b; QueryPerformanceFrequency(&f); double best = 1e9;
    for (int r = 0; r < 20; ++r) { QueryPerformanceCounter(&a); for (int i = 0; i < 100000; ++i) pak_reader_add(1, 1, 1); QueryPerformanceCounter(&b);
        double ns = (b.QuadPart - a.QuadPart) * 1e4 / f.QuadPart; if (ns < best) best = ns; }
    printf("ns=%.1f\n", best); assert(best < 200);
    return 0;
}
''')


def cut(text, start):
    first = text.index(start)
    return text[first:text.index('\n}\n', first) + 3]


def test_only_packs_are_timed(tmp_path):
    stdio = (HOST / 'win64_stdio.c').read_text(encoding='utf-8')
    names = stdio[stdio.index('static char pack_names['):]
    run(tmp_path, r'''
#include <assert.h>
#include <stdint.h>
#include <string.h>
typedef struct { int x; } file_state;
static file_state file_states[512];
static void *win64_pointer(uint64_t p, uint64_t n, int w) { return (void *)(uintptr_t)p; }
''' + names[:names.index('\n') + 1] + cut(stdio, 'static void note_pack(') + r'''
static const char *narrow(const char *p) { note_pack(&file_states[7], (uintptr_t)p, 0); return pack_names[7]; }
static const char *wide(const uint16_t *p) { note_pack(&file_states[511], (uintptr_t)p, 1); return pack_names[511]; }
int main(void) {
    assert(!strcmp(narrow("D:\\Prey\\GameSDK\\Animations.PAK"), "Animations.PAK"));
    assert(!strcmp(narrow("gamesdk/precache/campaign.pak"), "campaign.pak"));
    assert(!*narrow("C:/Prey/system.cfg") && !*narrow("a.pak/readme.txt") && !*narrow(".pa") && !*narrow("") && !*narrow("x.pak.bak"));
    assert(!strcmp(wide(u"levels\\x\\level.pak"), "level.pak") && !*wide(u"sound.bnk"));
    char lng[200]; memset(lng, 'q', 180); strcpy(lng + 180, ".pak");
    assert(strlen(narrow(lng)) == 47);
    return 0;
}
''')
    # a stream slot is reused: both ways to open a file set the name again
    assert stdio.count('note_pack(s,path,') == 2
    branch = stdio[stdio.index('strcmp(name,"fwrite") || !strcmp(name,"fread")'):]
    branch = branch[:branch.index('return 1;\n    }')]
    assert 'from=reading&&*pack&&prey_pt_fread_on()?prey_pt_now():0' in branch and 'if (from) prey_pt_fread(' in branch


def test_hitch_line_carries_them():
    text = (HOST / 'prey_playtest.c').read_text(encoding='utf-8')
    assert 'pak_readers_snapshot(c.readers);' in cut(text, 'static Counters snapshot(')
    assert 'pak_reader_add(0, bytes, ns);' in cut(text, 'void prey_pt_pak(')
    assert 'pak_readers_text(line+used, sizeof line-used, c->readers, base->readers);' in cut(text, 'static void row(')
