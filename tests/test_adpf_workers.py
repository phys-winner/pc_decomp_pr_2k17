"""Host test for the ADPF worker-list updater and its default-off switch."""
import shutil
import subprocess
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[1]


def test_worker_list_logic_with_stub_hint_api(tmp_path):
    zig = shutil.which("zig")
    cc = shutil.which("cc") or shutil.which("clang") or shutil.which("gcc")
    if not cc and not zig:
        pytest.skip("a host C compiler (or zig cc) is required")
    source = (ROOT / "android/host/prey_sched.c").read_text(encoding="utf-8")
    helper = source[source.index("#define ADPF_MAX_WORKERS"):source.index("static void adpf_try_create(void)")]
    harness = r'''
#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/types.h>
#include <string.h>
typedef struct APerformanceHintSession { int unused; } APerformanceHintSession;
static int adpf_workers = 0;
static _Atomic pid_t main_tid = 101, render_tid = 202;
static APerformanceHintSession fake_session;
static APerformanceHintSession *_Atomic hint_session = &fake_session;
static int api_calls, api_error, last_count, last_tids[130];
static int stub_set_threads(APerformanceHintSession *session, const pid_t *tids, size_t count) {
    if (session != &fake_session) abort();
    ++api_calls; last_count = (int)count;
    for (size_t i = 0; i < count; ++i) last_tids[i] = tids[i];
    return api_error;
}
static int (*hint_set_threads)(APerformanceHintSession *, const pid_t *, size_t) = stub_set_threads;
HELPER
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "check failed line %d: %s\\n", __LINE__, #x); return 1; } } while (0)
int main(void) {
    (void)hint_last_actual;
    adpf_update_workers();
    CHECK(api_calls == 0); /* off means no call */
    adpf_workers = 1;
    adpf_update_workers();
    CHECK(api_calls == 1 && last_count == 2 && last_tids[0] == 101 && last_tids[1] == 202);
    pthread_mutex_lock(&adpf_workers_mutex);
    adpf_worker_tids[adpf_worker_count++] = 303;
    atomic_fetch_add(&adpf_workers_generation, 1);
    pthread_mutex_unlock(&adpf_workers_mutex);
    adpf_update_workers();
    CHECK(api_calls == 2 && last_count == 3 && last_tids[2] == 303);
    api_error = 7;
    pthread_mutex_lock(&adpf_workers_mutex);
    adpf_worker_tids[adpf_worker_count++] = 404;
    atomic_fetch_add(&adpf_workers_generation, 1);
    pthread_mutex_unlock(&adpf_workers_mutex);
    adpf_update_workers();
    CHECK(api_calls == 3 && atomic_load(&adpf_workers_update_failed));
    adpf_update_workers();
    CHECK(api_calls == 3); /* failed updates do not retry */
    puts("PASS");
    return 0;
}
'''.replace("HELPER", helper)
    cfile, binary = tmp_path / "adpf_workers.c", tmp_path / "adpf_workers.exe"
    cfile.write_text(harness, encoding="utf-8")
    command = [cc, "-std=c11", "-Wall", "-Werror", str(cfile), "-pthread", "-o", str(binary)] if cc else [zig, "cc", "-std=c11", "-Wall", "-Werror", str(cfile), "-o", str(binary)]
    subprocess.run(command, check=True)
    result = subprocess.run([str(binary)], capture_output=True, text=True, timeout=30)
    assert result.returncode == 0 and result.stdout.strip() == "PASS", result.stdout + result.stderr


def test_property_default_and_ndk_setthreads_symbol():
    source = (ROOT / "android/host/prey_sched.c").read_text(encoding="utf-8")
    assert 'prop_int("debug.prey.adpf_workers", 0)' in source
    assert 'dlsym(lib, "APerformanceHint_setThreads")' in source
    assert "workers=%zu" in source
    assert "hint_set_threads(session, tids, n)" in source
