"""Ends of a start that used to leave a black screen without a word now reach the launcher (audit of 2026-12-26):
each uses the existing report (prey_start_stopped or renderer_failure), and only before the first frame."""
import re
import shutil
import subprocess
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[1]


def run(tmp_path, source, cpp=False):
    zig = shutil.which('zig')
    if not zig:
        pytest.skip('zig unavailable')
    file, exe = tmp_path / ('check.cpp' if cpp else 'check.c'), tmp_path / 'check.exe'
    file.write_text(source, encoding='utf-8')
    built = subprocess.run([zig, 'c++' if cpp else 'cc', '-std=c++20' if cpp else '-std=c11', '-I', str(ROOT), str(file), '-o', str(exe)],
                           capture_output=True, text=True)
    assert built.returncode == 0, built.stderr
    result = subprocess.run([str(exe)], capture_output=True, text=True)
    assert result.returncode == 0, result.stdout + result.stderr
    return result.stdout


def read(name):
    return (ROOT / name).read_text(encoding='utf-8')


def body(text, start):
    at = text.index(start)
    return text[at:text.index('\n}\n', at)]


def test_every_end_before_the_first_frame_has_a_reason():
    host = read('android/host/bootstrap.c')
    report = body(host, 'void prey_start_stopped(const char *reason) {')
    assert '__atomic_load_n(&prey_last_present_ns, __ATOMIC_RELAXED)) return;' in report, 'silent once a frame was shown'
    assert body(host, 'static _Noreturn void fail(').index('prey_start_stopped(reason)') > 0
    fault = body(host, 'static void prey_fault_handler(')
    assert 'prey_start_stopped' not in fault and 'fail(' not in fault, 'JNI is not for signal handlers'
    leave = body(read('android/host/prey_exit.c'), '_Noreturn void prey_process_exit(')
    assert leave.index('prey_start_stopped(reason)') < leave.index('frostpunk_android_exiting(code)') < leave.index('_exit((int)code)')
    edition = read('android/host/prey_edition.c')
    refuse = body(edition, 'static _Noreturn void refuse(')
    assert refuse.index('STOP %s') < refuse.index('prey_start_stopped(reason)') < refuse.index('abort();')
    assert edition.count('abort();') == 1, 'no other end of this file is silent'
    assert re.search(r'errno!=EEXIST\)\s+refuse\(.*strerror\(errno\)\);', edition), 'a full storage is named'
    app = body(read('android/app/app.c'), 'static void start_worker(')
    assert app.index('pthread_mutex_unlock', app.index('worker_started = 0')) < app.index('prey_android_start_failed(')


def test_closing_the_game_while_it_starts_is_a_normal_end(tmp_path):
    """The report itself, with the app and the process end replaced."""
    report = body(read('android/host/bootstrap.c'), 'void prey_start_stopped(const char *reason) {') + '\n}\n'
    out = run(tmp_path, r'''
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <setjmp.h>
#include <stdlib.h>
#define CHECK(x) do { if (!(x)) { printf("line %d: %s\n", __LINE__, #x); exit(1); } } while (0)
static jmp_buf ended;
static int64_t prey_last_present_ns;
static int closing, recorded = -1, left = -1, slept, reports;
static char told[512];
static void prey_android_start_failed(const char *reason) { ++reports; snprintf(told, sizeof told, "%s", reason); }
static int prey_android_closing(void) { return closing; }
static void frostpunk_android_exiting(uint32_t code) { recorded = (int)code; }
static void end(int code) { left = code; longjmp(ended, 1); }
static void nap(int s) { slept += s; }
#define _Exit end
#define sleep nap
''' + report.replace('prey_start_stopped', 'closed') + report.replace('prey_start_stopped', 'failed') + r'''
int main(void) {
    prey_last_present_ns = 5; failed("late");
    CHECK(!reports && left == -1);                       /* a picture was shown: the caller goes on as before */
    prey_last_present_ns = 0; closing = 1;
    if (!setjmp(ended)) { closed("android window size 0x0"); CHECK(!"returned"); }
    CHECK(left == 0 && recorded == 0 && !reports);       /* no reason, no launcher */
    closing = 0; left = recorded = -1; failed("a\nb\xc3\xa9");
    CHECK(reports == 1 && !strcmp(told, "a?b??") && left == -1 && recorded == -1);
    failed("second"); CHECK(reports == 1 && slept == 3); /* another thread stops meanwhile */
    puts("ok"); return 0;
}
''')
    assert out.strip() == 'ok'
    app = read('android/app/app.c')
    closing = body(app, 'int prey_android_closing(void) {')
    assert 'app->destroyRequested' in closing and 'app->userData && stopping(app->userData)' in closing, 'userData is set after first_frame_app'
    closed = body(app, 'static void command(struct android_app *app, int32_t value) {')
    closed = closed[closed.index('value == APP_CMD_DESTROY'):]
    assert closed.index('c->stopping = 1;') < closed.index('if (started && prey_start_stopped) prey_start_stopped(') < closed.index('FP_ANDROID_DESTROY'), \
        'at once, before the engine sees it; an activity recreated before its game thread began starts anew'
    renderers = read('android/launcher/android/src/port/launcher/Renderers.java')
    assert '"0".equals(launch.getProperty("exit"))' in renderers and 'Launch.closedByPlayer(context, d, launch)' in renderers


def test_the_wait_for_the_first_picture(tmp_path):
    out = run(tmp_path, r'''
#include <cstdio>
#include <cstdlib>
#include "android/vulkan/lib/start_watch.h"
using rdvk::StartWatch;
#define CHECK(x) do { if (!(x)) { printf("line %d: %s\n", __LINE__, #x); exit(1); } } while (0)
constexpr uint64_t MS = 1000000, S = 1000 * MS;
/* Seconds until the report with one present each step; 0: none within the time. */
static double after(StartWatch& w, uint64_t& now, uint64_t step, uint64_t time, bool usable = true) {
    for (uint64_t end = now + time, from = now; now < end; now += step) if (w.step(now, usable)) return double(now - from) / 1e9;
    return 0;
}
int main() {
    uint64_t now = 77 * S;
    { StartWatch w; double t = after(w, now, 16 * MS, 60 * S); CHECK(t > 19.9 && t < 20.2); }       /* fails at once */
    { StartWatch w; double t = after(w, now, 2 * S, 60 * S); CHECK(t >= 20 && t <= 22.1); }          /* each acquire waits 2 s */
    { StartWatch w; CHECK(!after(w, now, 16 * MS, 600 * S, false)); }                                /* no window, or behind another app */
    { StartWatch w; CHECK(!after(w, now, 30 * S, 200 * S)); }                                        /* loading between presents: 2.5 s each */
    { StartWatch w; CHECK(!after(w, now, 16 * MS, 15 * S)); CHECK(!after(w, now, 16 * MS, 300 * S, false));
      double t = after(w, now, 16 * MS, 60 * S); CHECK(t > 4.9 && t < 5.3); }                        /* HOME in between: the time in front adds up */
    puts("ok");
}
''', cpp=True)
    assert out.strip() == 'ok'


def test_renderer_ends_that_show_nothing():
    main = read('android/vulkan/lib/rdvk_main.cpp')
    stop = body(main, '[[noreturn]] void stop(')
    assert 'dlsym(RTLD_DEFAULT, "prey_start_stopped")' in stop and 'if (report && !any_present()) report(line);' in stop
    assert 'renderer_failure(' not in stop.split('/*')[0], 'the port\'s own stops do not blame the renderer'
    assert stop.index('guard_fatal()') < stop.index('report(line)') < stop.index('_Exit(73)'), 'the report does not return'
    device = body(read('android/vulkan/lib/device.cpp'), 'void vk_check(')
    assert device.index('if (!any_present()) renderer_failure(false,') < device.index('stop('), 'the driver\'s errors do'
    source = read('android/vulkan/lib/present.cpp')
    present = body(source, 'void Context::present(')
    check = present[present.index('if (!any_present()) {'):present.index('++frames;')]
    assert 'host->window_acquire(s->hwnd, &generation)' in check and 's->window)' not in check, 'the window of now, not the one kept'
    assert 'watch.step(now_ns(), window != nullptr)' in check and '"prey_android_resumed"' in check
    lost = source[source.index('log("RDVK_SURFACE_FAILED'):]
    lost = lost[:lost.index('return false;')]
    assert 'host->window_release(s->window);' in lost and 's->window = nullptr;' in lost, 'a dead window is not kept'
    library = read('android/vulkan/lib/shader_library.cpp')
    assert re.search(r'#ifndef PREY_SHADER_MODS\s+/\*.*?\*/\s+stop\("the shader library', library, re.S), 'a build with the compiler goes on'
    for name, file in (('int prey_android_resumed(void)', 'android/app/app.c'), ('void prey_start_stopped(const char *reason) {', 'android/host/bootstrap.c')):
        assert '__attribute__((visibility("default"))) ' + name in read(file), 'dlsym finds it'


def test_storage_alignments_are_the_librarys():
    tool = read('tools/build_shaderlib.py')
    variants = re.search(r'^ALIGNMENTS = \(([^)]+)\)', tool, re.M).group(1)
    device = body(read('android/vulkan/lib/rdvk_main.cpp'), 'void ensure_device() {')
    assert re.search(r'for \(VkDeviceSize variant : \{([^}]+)\}\)', device).group(1) == variants
    assert device.index('gpu.init()') < device.index('min_storage_offset') < device.index('objects_init()')
