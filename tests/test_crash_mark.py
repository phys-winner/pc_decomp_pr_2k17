"""The crash mark (prebuild_guard.h, rdvk-guard.txt) is on file before the signal handler waits for the log: Android may
kill the app during that second. The real prey_log_exit.cpp and handler of stability.cpp with a log that looks at the file."""
import os
import shutil
import subprocess
from pathlib import Path

import pytest

import test_library_pipelines as library
from test_fx2 import block

ROOT = Path(__file__).resolve().parents[1]
SIGNAL = r'''#pragma once
#include_next <signal.h>
#include <stdint.h>
#define SA_SIGINFO 4
#define SA_ONSTACK 8
struct siginfo_t { int si_signo, si_code; void* si_addr; };
struct sigaction { union { void (*sa_handler)(int); void (*sa_sigaction)(int, siginfo_t*, void*); }; int sa_flags; };
int sigaction(int, const struct sigaction*, struct sigaction*);
'''
MAIN = r'''
#include <signal.h>
#include "android/vulkan/lib/prebuild_guard.h"
#include <cstdlib>
#define SYS_gettid 0
#define syscall(x) gettid()
extern "C" int __wrap_sigaction(int, const struct sigaction*, struct sigaction*);
static struct sigaction installed;
extern "C" int __real_sigaction(int, const struct sigaction* a, struct sigaction* old) { if (old) *old = {}; installed = *a; return 0; }
int sigaction(int, const struct sigaction*, struct sigaction*) { return 0; }
extern "C" void __real__Exit(int code) { _Exit(code); }
namespace rdvk {
static std::atomic<bool> handling{false}, marked{false};
static struct sigaction previous[32]; static int fault_fd = -1, level; static uintptr_t fault_base;
static int markers;
static void write_crash_marker() { ++markers; }
@CODE@
}
using namespace rdvk;
static const char* path; static int waited;
static uint32_t on_file() { prebuild_guard::File f{}; FILE* i = fopen(path, "rb"); if (!i || fread(&f, sizeof f, 1, i) != 1) _Exit(3); fclose(i); return f.crash; }
extern "C" void prey_log_drain(int) { if (waited++) return; printf("while the log drains: crash=%u markers=%d\n", on_file(), markers); fflush(stdout); }
static void chained(int, siginfo_t*, void*) {
    if (waited == 1) {   /* a second thread crashes: it does not take the first one's place */
        prebuild_guard::guard.thread[2] = 1;
        rdvk::handling = false;
        installed.sa_sigaction(11, nullptr, nullptr);
    }
    printf("end: crash=%u markers=%d\n", on_file(), markers); fflush(stdout); _Exit(0);
}
int main(int, char** argv) {
    path = argv[1];
    prebuild_guard::open(path, 1);
    new prebuild_guard::Mark(2, 77, gettid());
    previous[11].sa_sigaction = chained; previous[11].sa_flags = SA_SIGINFO;
    struct sigaction action{}, old; action.sa_sigaction = on_fatal; action.sa_flags = SA_SIGINFO | SA_ONSTACK;
    __wrap_sigaction(11, &action, &old);
    installed.sa_sigaction(11, nullptr, nullptr);
    return 9;
}
'''


def test_the_crash_mark_is_written_before_the_log_drains(tmp_path):
    zig = shutil.which('zig')
    if not zig or os.name != 'nt':
        pytest.skip('zig on Windows is required')
    stability = (ROOT / 'android/vulkan/lib/stability.cpp').read_text(encoding='utf-8')
    mark = block(stability, 'void crash_mark(') + '\n' if 'void crash_mark(' in stability else 'void crash_mark() {}\n'
    for name, text in {**library.SHIMS, 'signal.h': SIGNAL}.items():
        (tmp_path / 'shim' / name).parent.mkdir(parents=True, exist_ok=True)
        (tmp_path / 'shim' / name).write_text(text)
    (tmp_path / 't.cpp').write_text(MAIN.replace('@CODE@', mark + block(stability, 'void on_fatal(')))
    exe = tmp_path / 't.exe'
    done = subprocess.run([zig, 'c++', '-std=c++17', '-w', '-I', str(tmp_path / 'shim'), '-include', str(tmp_path / 'shim/pre.h'), '-I', str(ROOT),
                           str(tmp_path / 't.cpp'), str(ROOT / 'android/vulkan/prey_log_exit.cpp'), '-o', str(exe)], capture_output=True, text=True)
    assert not done.returncode, done.stderr[-3000:]
    done = subprocess.run([str(exe), str(tmp_path / 'guard.bin')], capture_output=True, text=True, timeout=60)
    assert not done.returncode, (done.returncode, done.stdout, done.stderr)
    assert done.stdout.splitlines() == ['while the log drains: crash=3 markers=1', 'end: crash=3 markers=1'], done.stdout
