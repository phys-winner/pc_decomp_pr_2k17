"""android/vulkan/lib/prebuild_guard.h: which ends of the app count against a recipe, and which switch the prebuild off."""
import re
import shutil
import subprocess
from pathlib import Path

import pytest

import test_library_pipelines as library

ROOT = Path(__file__).resolve().parents[1]
SOURCE = r'''
#include "android/vulkan/lib/prebuild_guard.h"
#include <cstdlib>
using namespace rdvk::prebuild_guard;
#define CHECK(x) do { if (!(x)) { printf("line %d: %s\n", __LINE__, #x); exit(1); } } while (0)
static const char* path; static uint64_t scope = 1;
/* A new process: the file is all that is left. */
static void start() { if (guard.fd >= 0) close(guard.fd); guard.fd = -1; guard.file = File{}; guard.unsaved = guard.unsynced = false; guard.at_work = 0; for (auto& t : guard.thread) t = 0; rdvk::prebuild_guard::open(path, scope); }
static void work(unsigned slot, uint64_t recipe, int thread) { new Mark(slot, recipe, thread); }   /* never ends */
enum { KILL, DRIVER, GAME };
static void session(int end, uint64_t recipe, bool with_other = false) { start(); if (recipe) work(0, recipe, 77); if (with_other) work(1, recipe + 1, 78); if (end) crashed(end == DRIVER ? 77 : 5); }
static void fresh() { ++scope; start(); CHECK(!off() && !any()); }
int main(int, char** argv) {
    path = argv[1];
    /* The thread itself: left out at once, its neighbour is not blamed. Twice in a row: off, for good. */
    session(DRIVER, 100, true); start(); CHECK(skip(100) == 1 && !skip(101) && !off());
    session(DRIVER, 200); start(); CHECK(skip(200) == 1 && !off());   /* the start in between ended well */
    session(DRIVER, 300); session(DRIVER, 400); start(); CHECK(off()); start(); CHECK(off());
    /* Killed in it: the second time. Built in between: forgiven. */
    fresh(); session(KILL, 100); start(); CHECK(!skip(100)); session(KILL, 100); start(); CHECK(skip(100) == 2 && !off());
    fresh(); session(KILL, 100); start(); { Mark m(0, 100, 77); } session(KILL, 100); start(); CHECK(!skip(100));
    /* Two threads at the same recipe are one end of the app, not two. */
    fresh(); start(); work(0, 50, 77); work(3, 50, 79); start(); CHECK(!skip(50)); start(); work(0, 50, 77); work(3, 50, 79); start(); CHECK(skip(50) == 2);
    fresh(); start(); work(0, 50, 77); work(3, 50, 79); crashed(79); start(); CHECK(skip(50) == 1);
    /* A prebuild that reached its end clears both counters. */
    fresh(); session(DRIVER, 100); for (int i = 0; i < 5; ++i) session(GAME, 200 + i); start(); finished(); session(DRIVER, 300); start(); CHECK(!off());
    for (int i = 0; i < 5; ++i) session(GAME, 400 + i); start(); CHECK(!off());
    /* The game crashes elsewhere while a worker builds: not the prebuild's fault, but not without end. */
    fresh(); for (int i = 0; i < 5; ++i) session(GAME, 100 + i); start(); CHECK(!off());
    for (int i = 0; i < 6; ++i) session(GAME, 200 + i); start(); CHECK(off());
    fresh(); for (int i = 0; i < 20; ++i) session(GAME, 0); start(); CHECK(!off());   /* nothing was being built */
    /* A game crash between two of the driver does not clear the first. */
    fresh(); session(DRIVER, 100); session(GAME, 200); session(DRIVER, 300); start(); CHECK(off());
    /* More recipes than the list holds, all of them only killed: never off, and a real crash is still kept. */
    fresh(); session(DRIVER, 7); for (int i = 0; i < 300; ++i) session(KILL, 1000 + i, true);
    start(); CHECK(!off() && skip(7) == 1 && guard.file.count == LISTED);
    session(DRIVER, 8); start(); CHECK(skip(8) == 1 && skip(7) == 1 && !off());
    session(KILL, 9); session(KILL, 9); start(); CHECK(skip(9) == 2);
    /* Left out after two kills, then built by the game itself: one more try, in the file too; a real crash stays out. */
    fresh(); session(KILL, 100); session(KILL, 100); session(DRIVER, 200); start(); CHECK(skip(100) == 2 && skip(200) == 1);
    CHECK(!forgive(200) && !forgive(300) && forgive(100) && !forgive(100)); CHECK(!skip(100) && skip(200) == 1);
    start(); CHECK(skip(100) == 2);   /* the render thread wrote nothing */
    CHECK(forgive(100)); save_forgiven(); start(); CHECK(!skip(100) && skip(200) == 1);
    { Mark m(0, 100, 77); } start(); CHECK(!skip(100));
    session(KILL, 100); start(); CHECK(!skip(100)); session(KILL, 100); start(); CHECK(skip(100) == 2 && !forgive(100));
    /* One kill is not yet left out: nothing to forgive, the way back stays unused. */
    fresh(); session(KILL, 100); start(); CHECK(!forgive(100)); session(KILL, 100); start(); CHECK(skip(100) == 2 && forgive(100));
    /* A recipe that ends the app at every try in advance and that the game can build: the kills end. The same one with a crash after the way back: out. */
    fresh(); int kills = 0; for (int i = 0; i < 100; ++i) { start(); if (!skip(100)) { work(0, 100, 77); ++kills; } else { forgive(100); save_forgiven(); } }
    printf("kills=%d\n", kills); CHECK(kills == 4);
    fresh(); session(KILL, 100); session(KILL, 100); start(); CHECK(forgive(100)); save_forgiven(); session(DRIVER, 100); start(); CHECK(skip(100) == 1 && !forgive(100));
    /* One sync after an end that counted, none after a normal one, and only where sync() is called. */
    fresh(); sync(); start(); sync(); CHECK(syncs == 0);
    session(GAME, 0); start(); sync(); CHECK(syncs == 0);
    session(KILL, 100); CHECK(syncs == 0); start(); CHECK(syncs == 0); sync(); sync(); CHECK(syncs == 1);
    session(DRIVER, 200); { Mark m(1, 5, 78); } start(); CHECK(syncs == 1); sync(); CHECK(syncs == 2);
    puts("guard ok"); return 0;
}
'''


def test_guard(tmp_path):
    zig = shutil.which('zig')
    if not zig:
        pytest.skip('zig c++ is required')
    for name, text in library.SHIMS.items():
        (tmp_path / 'shim' / name).parent.mkdir(parents=True, exist_ok=True)
        (tmp_path / 'shim' / name).write_text(text)
    (tmp_path / 't.cpp').write_text(SOURCE)
    exe = tmp_path / 't.exe'
    done = subprocess.run([zig, 'c++', '-std=c++17', '-w', '-I', str(tmp_path / 'shim'), '-include', str(tmp_path / 'shim/pre.h'), '-I', str(ROOT), str(tmp_path / 't.cpp'), '-o', str(exe)],
                          capture_output=True, text=True)
    assert not done.returncode, done.stderr[-3000:]
    done = subprocess.run([str(exe), str(tmp_path / 'guard.bin')], capture_output=True, text=True, timeout=60)
    assert not done.returncode and 'guard ok' in done.stdout, done.stdout + done.stderr


# The driver takes the phone down: only what the storage had is left, and the signal handler never ran.
FALLS = r'''
#include <cstdio>
#include <string>
static const char* path; static std::string disk; static int notes;
static std::string content() { std::string s; if (FILE* f = fopen(path, "rb")) { char b[4096]; s.assign(b, fread(b, 1, sizeof b, f)); fclose(f); } return s; }
static int reach_the_storage(int) { disk = content(); ++notes; return 0; }
#define fdatasync reach_the_storage
#include "android/vulkan/lib/prebuild_guard.h"
#include <cstdlib>
using namespace rdvk::prebuild_guard;
#define CHECK(x) do { if (!(x)) { printf("line %d: %s\n", __LINE__, #x); exit(1); } } while (0)
static uint64_t now = 1800000000, booted = now - 5000;
static void start() {
    if (guard.fd >= 0) close(guard.fd);
    guard.fd = -1; guard.file = File{}; guard.unsynced = guard.unsaved = false; for (auto& t : guard.thread) t = 0;
#ifdef NOTE
    guard.at_work = 0; rdvk::prebuild_guard::open(path, 1, booted);
#else
    rdvk::prebuild_guard::open(path, 1);
#endif
    sync();
}
static void begin(unsigned worker, uint64_t time, bool play = false) {
#ifdef NOTE
    working(worker, time, play);
#endif
}
static void fall() { if (guard.fd >= 0) close(guard.fd); guard.fd = -1; FILE* f = fopen(path, "wb"); fwrite(disk.data(), 1, disk.size(), f); fclose(f); now += 90; booted = now - 40; }
static void fresh() { if (guard.fd >= 0) close(guard.fd); guard.fd = -1; remove(path); disk.clear(); notes = 0; }
enum { DONE, FELL, OFF };
/* 60 recipes, the driver ends the phone in number 40; the system writes the file back at every `back`th. */
static int prebuild(int back, uint64_t deadly = 40) {
    start(); now += 5;
    if (off()) return OFF;
    begin(0, now); begin(1, now);
    for (uint64_t r = 1; r <= 60; ++r) {
        if (skip(r)) continue;
        Mark mark(r % 3, r, 77);
        if (r % back == 0) disk = content();
        if (r == deadly) { fall(); return FELL; }
    }
    begin(1, 0); begin(0, 0); finished();
    return DONE;
}
int main(int, char** argv) {
    path = argv[1];
    for (int back : {1000, 7, 13, 39, 1}) {
        fresh(); int falls = 0;
        for (int i = 0; i < 20; ++i) falls += prebuild(back) == FELL;
        printf("back=%d falls=%d ", back, falls);
    }
    puts("");
#ifdef NOTE
    /* A run without trouble: one sync, and nothing stays behind; it also ends the count. */
    fresh(); CHECK(prebuild(7, 0) == DONE && notes == 1 && !guard.file.restarts);
    CHECK(prebuild(7) == FELL); CHECK(prebuild(7, 0) == DONE); CHECK(prebuild(7) == FELL); CHECK(prebuild(7, 0) == DONE);
    now += 60; booted = now - 30; start(); CHECK(!off() && !guard.file.restarts);   /* restarted, but no prebuild ran */
    /* No recipe is blamed for a fall. */
    fresh(); CHECK(prebuild(1) == FELL); start(); CHECK(guard.file.restarts == 1 && !any());
    /* The app was closed, and the phone not restarted, or only later. A crash and then a restart is a crash. */
    fresh(); for (int i = 0; i < 9; ++i) { start(); begin(0, now += 9); new Mark(0, 100 + i, 77); } start(); CHECK(!guard.file.restarts && !off());
    fresh(); for (int i = 0; i < 9; ++i) { start(); begin(0, now += 9); now += 8000; booted = now - 60; } start(); CHECK(!guard.file.restarts && !off());
    fresh(); start(); begin(0, now += 9); { new Mark(0, 100, 77); } crashed(77); now += 90; booted = now - 30; start(); CHECK(!guard.file.restarts && skip(100) == 1);
    /* Rest while the player plays: the note goes, the next stretch in a menu brings it back with one sync; none in play. */
    fresh(); start(); begin(0, now); begin(1, now); begin(2, now); CHECK(notes == 1);
    begin(0, 0); begin(1, 0); CHECK(content()[sizeof(File) - 16]); begin(2, 0); CHECK(notes == 1 && !content()[sizeof(File) - 16] && !content()[sizeof(File) - 15]);
    now += 60; booted = now - 30; start(); CHECK(!guard.file.restarts);
    begin(1, now); begin(0, now); CHECK(notes == 2); begin(0, 0); begin(1, 0);
    /* A note from play is on the storage before a worker begins in a menu; the warm list's thread asks at every recipe. */
    begin(3, now, true); begin(3, now, true); CHECK(notes == 2); begin(3, now + 1); CHECK(notes == 3);
    begin(1, now); begin(3, now); begin(3, now, true); begin(3, now); begin(1, 0); begin(3, now); CHECK(notes == 3);
    /* Two falls count only one after the other: the app closed in a prebuild between them, the phone went on. Off stays off. */
    fresh(); CHECK(prebuild(1) == FELL); start(); CHECK(guard.file.restarts == 1); begin(0, now += 5); start(); CHECK(!guard.file.restarts);
    CHECK(prebuild(1) == FELL); start(); CHECK(guard.file.restarts == 1 && !off());
    CHECK(prebuild(1) == FELL); start(); CHECK(off()); begin(3, now += 5); start(); CHECK(off());
#ifdef LEAVE
    /* The game's own exit in the middle of a prebuild, the threads still at work; then the phone is switched off. */
    fresh(); for (int i = 0; i < 9; ++i) { start(); guard.left = false; begin(0, now += 5); leave(); begin(1, now); begin(0, 0); begin(0, now); now += 60; booted = now - 30; }
    start(); CHECK(!guard.file.restarts && !off());
#endif
#endif
    puts("falls ok"); return 0;
}
'''


def test_a_phone_that_goes_down_does_so_twice_at_most(tmp_path):
    zig = shutil.which('zig')
    if not zig:
        pytest.skip('zig c++ is required')
    for name, text in library.SHIMS.items():
        (tmp_path / 'shim' / name).parent.mkdir(parents=True, exist_ok=True)
        (tmp_path / 'shim' / name).write_text(text)
    (tmp_path / 'falls.cpp').write_text(FALLS)
    exe = tmp_path / 'falls.exe'
    header = (ROOT / 'android/vulkan/lib/prebuild_guard.h').read_text(encoding='utf-8')
    note = [flag for flag, name in (('-DNOTE', 'inline void working('), ('-DLEAVE', 'inline void leave(')) if name in header]
    done = subprocess.run([zig, 'c++', '-std=c++17', '-w', *note, '-I', str(tmp_path / 'shim'), '-include', str(tmp_path / 'shim/pre.h'), '-I', str(ROOT),
                           str(tmp_path / 'falls.cpp'), '-o', str(exe)], capture_output=True, text=True)
    assert not done.returncode, done.stderr[-3000:]
    done = subprocess.run([str(exe), str(tmp_path / 'guard.bin')], capture_output=True, text=True, timeout=60)
    assert not done.returncode and 'falls ok' in done.stdout, done.stdout + done.stderr
    falls = [int(n) for n in re.findall(r'falls=(\d+)', done.stdout)]
    assert falls == [2] * 5, done.stdout             # two: the second one switches the prebuild off


# The marks are written in one source file and the signal handler's word in another: no write may land at the other's offset.
MARKS = r'''
#include "android/vulkan/lib/prebuild_guard.h"
void marks(std::atomic<bool>& stop) { while (!stop) rdvk::prebuild_guard::Mark mark(3, 0x1111111111111111, 79); }
'''
CRASHES = r'''
#include "android/vulkan/lib/prebuild_guard.h"
#include <thread>
using namespace rdvk::prebuild_guard;
void marks(std::atomic<bool>&);
int main(int, char** argv) {
    rdvk::prebuild_guard::open(argv[1], 1);
    guard.thread[0] = 77;
    std::atomic<bool> stop{false};
    std::thread other(marks, std::ref(stop));
    int lost = 0;
    for (int i = 0; i < 20000; ++i) {
        const uint32_t none = 0;
        store(offsetof(File, crash), &none, 4);
        crashed(77);
        File now{};
        FILE* f = fopen(argv[1], "rb");
        if (!f || fread(&now, sizeof now, 1, f) != 1) { puts("unreadable"); return 1; }
        fclose(f);
        lost += now.crash != 1 || (now.slot[3] && now.slot[3] != 0x1111111111111111);
    }
    stop = true;
    other.join();
    printf("lost=%d\n", lost);
}
'''


def test_a_mark_of_another_thread_does_not_move_the_crash(tmp_path):
    zig = shutil.which('zig')
    if not zig:
        pytest.skip('zig c++ is required')
    for name, text in library.SHIMS.items():
        (tmp_path / 'shim' / name).parent.mkdir(parents=True, exist_ok=True)
        (tmp_path / 'shim' / name).write_text(text)
    (tmp_path / 'marks.cpp').write_text(MARKS)
    (tmp_path / 'crashes.cpp').write_text(CRASHES)
    exe = tmp_path / 'race.exe'
    done = subprocess.run([zig, 'c++', '-O2', '-std=c++17', '-w', '-I', str(tmp_path / 'shim'), '-include', str(tmp_path / 'shim/pre.h'), '-I', str(ROOT),
                           str(tmp_path / 'marks.cpp'), str(tmp_path / 'crashes.cpp'), '-o', str(exe)], capture_output=True, text=True)
    assert not done.returncode, done.stderr[-3000:]
    done = subprocess.run([str(exe), str(tmp_path / 'guard.bin')], capture_output=True, text=True, timeout=120)
    assert not done.returncode and done.stdout.split() == ['lost=0'], done.stdout + done.stderr


# forgive() takes the lock on the render thread: whoever writes to the storage once threads run must not hold it.
WRITES = r'''
#include <atomic>
#include <mutex>
#include <thread>
#include <unistd.h>
static std::mutex* watched; static int writes, held;
static long long watched_pwrite(int fd, const void* data, size_t bytes, long long at) {
    if (watched) { ++writes; std::thread([] { if (watched->try_lock()) watched->unlock(); else ++held; }).join(); }
    return pwrite(fd, data, bytes, at);
}
#define pwrite watched_pwrite
#include "android/vulkan/lib/prebuild_guard.h"
using namespace rdvk::prebuild_guard;
static void report(const char* what) { printf("%s=%d/%d ", what, held, writes > 0); held = writes = 0; }
int main(int, char** argv) {
    rdvk::prebuild_guard::open(argv[1], 1);
    entry_for(100)->points = 1; entry_for(200)->points = 2;
    watched = &guard.mutex;
    { Mark mark(0, 100, 77); } report("mark");
    forgive(200); report("forgive");
    save_forgiven(); report("save");
    finished(); report("finished");
    working(0, 1); working(0, 0); report("note");
}
'''


def test_no_write_to_the_storage_holds_the_lock(tmp_path):
    zig = shutil.which('zig')
    if not zig:
        pytest.skip('zig c++ is required')
    for name, text in library.SHIMS.items():
        (tmp_path / 'shim' / name).parent.mkdir(parents=True, exist_ok=True)
        (tmp_path / 'shim' / name).write_text(text)
    (tmp_path / 'writes.cpp').write_text(WRITES)
    exe = tmp_path / 'writes.exe'
    done = subprocess.run([zig, 'c++', '-std=c++17', '-w', '-I', str(tmp_path / 'shim'), '-include', str(tmp_path / 'shim/pre.h'), '-I', str(ROOT),
                           str(tmp_path / 'writes.cpp'), '-o', str(exe)], capture_output=True, text=True)
    assert not done.returncode, done.stderr[-3000:]
    done = subprocess.run([str(exe), str(tmp_path / 'guard.bin')], capture_output=True, text=True, timeout=60)
    assert not done.returncode and done.stdout.split() == ['mark=0/1', 'forgive=0/0', 'save=0/1', 'finished=0/1', 'SYNC', 'note=0/1'], done.stdout + done.stderr
