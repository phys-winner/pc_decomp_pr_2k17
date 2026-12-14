"""Executable checks of audio entry timing, CPU choice and callback gap envelopes."""
from pathlib import Path
import shutil
import subprocess
import pytest

ROOT = Path(__file__).resolve().parents[1]


def test_entry_policy_and_gap_fade(tmp_path):
    zig = shutil.which("zig")
    if not zig:
        pytest.skip("zig unavailable")
    sink = (ROOT / "android/host/prey_aaudio_sink.c").read_text(encoding="utf-8")
    signal = sink[sink.index("void prey_aasink_load_event("):sink.index("/* Waker only, with the phase")]
    source = tmp_path / "entry.c"
    source.write_text(r'''
#include <assert.h>
#include <math.h>
#include <stdatomic.h>
#include <string.h>
#include "prey_aasink_entry.h"
#ifdef _WIN32
#define strcasecmp _stricmp
#else
#include <strings.h>
#endif
typedef struct {
    _Atomic int dead;
    _Atomic uint64_t underrun_frames;
    _Atomic uint32_t target;
    uint32_t fpb;
    uint32_t steady_target;
    uint64_t entry_generation;
    int entry_enabled;
    aas_entry_state entry;
} aas_sink;
static aas_sink *aas_active;
static int aas_mu, locked, wakes, aas_load_active;
static _Atomic int aas_load_tid, aas_world_tid;
static uint64_t aas_load_started, aas_world_shown, now_ms;
static uint64_t aas_load_generation;
static int aas_load_confirmed;
static uint64_t aas_now_ms(void) { return now_ms; }
static int gettid(void) { return 12; }
static void pthread_mutex_lock(int *p) { assert(!locked); locked=1; }
static void pthread_mutex_unlock(int *p) { assert(locked); locked=0; }
static void request_wake(aas_sink *k) { ++wakes; }
''' + signal + r'''
int main(void) {
    aas_sink k = {0}; aas_active = &k; k.fpb=1024; k.entry_enabled=1; k.target=1792;
    now_ms=1000;
    prey_aasink_load_event("MainMenuSelect", "Continue");
    assert(k.target==6144 && k.entry.active && wakes==1 && !locked);
    now_ms=2000;
    prey_aasink_load_event("load_start", "");
    assert(k.entry.start_ms==1000 && k.target==6144);
    now_ms=3000;
    prey_aasink_load_event("load_end", "loadingStop");
    assert(aas_world_shown==3000);
    now_ms=4000;
    prey_aasink_load_event("load_end", "world_draws");
    assert(aas_world_shown==3000 && aas_world_tid==12);
    k.entry_enabled=0; k.target=2048;
    prey_aasink_load_event("MainMenuSelect", "NewGame");
    assert(k.target==2048); /* explicit debug refill override survives */
    k.entry_enabled=1; k.target=8192;
    prey_aasink_load_event("MainMenuSelect", "LoadGame");
    assert(k.target==8192); /* do not reduce prior adaptive headroom */
    const char *retail[] = {"Load", "New"};
    for (unsigned i=0;i<2;++i) {
        memset(&k.entry,0,sizeof k.entry); k.target=1792;
        prey_aasink_load_event("MainMenuSelect", retail[i]);
        assert(k.target==6144 && k.entry.active && !aas_load_confirmed);
    }
    k.steady_target=1792;
    prey_aasink_load_event("shell_return", "Play_Shell_MainMenu_Open");
    assert(!aas_load_active && !k.entry.active && k.target==1792);
    aas_active=0;
    prey_aasink_load_event("load_start", "");
    assert(aas_load_active && !locked); /* load before sink creation */
    aas_entry_state s = {0};
    uint32_t target = 6144;
    aas_entry_begin(&s, 1000, 10);
    assert(!aas_entry_expired(&s,30999,0,0));
    assert(aas_entry_expired(&s,31000,0,0));
    assert(!aas_entry_expired(&s,90000,1,0));
    assert(!aas_entry_expired(&s,99999,1,70000));
    assert(aas_entry_expired(&s,100000,1,70000));
    assert(aas_entry_tick(&s, 90000, 10, target, 1792, 1024) == target);
    aas_entry_world(&s, 100000);
    aas_entry_world(&s, 110000);
    assert(s.world_ms == 100000);
    assert(aas_entry_tick(&s, 119999, 10, target, 1792, 1024) == target);
    assert(aas_entry_tick(&s, 120000, 20, target, 1792, 1024) == target);
    assert(aas_entry_tick(&s, 124999, 20, target, 1792, 1024) == target);
    target = aas_entry_tick(&s, 125000, 20, target, 1792, 1024);
    assert(target == 5120 && s.decay_ms == 125000);
    assert(aas_entry_tick(&s, 125001, 20, target, 1792, 1024) == target);
    target = aas_entry_tick(&s, 130000, 20, target, 1792, 1024);
    assert(target == 4096);
    aas_entry_begin(&s, 130001, 20); /* another load cancels decay */
    assert(!s.world && !s.decay_ms && s.baseline == 10);
    target = 6144;
    aas_entry_world(&s, 140000);
    for (uint64_t now = 160000; now <= 180000; now += 5000)
        target = aas_entry_tick(&s, now, 20, target, 1792, 1024);
    assert(target == 1792);
    /* Explicit refill targets retain their requested floor. */
    assert(aas_entry_tick(&s, 185000, 20, 8192, 8192, 1024) == 8192);
    int capacity[] = {300,300,700,700,700,1000};
    assert(aas_entry_cpus(capacity, 6, 63, 40) == 20); /* spare mid cores */
    assert(aas_entry_cpus(capacity, 6, 15, 8) == 4); /* cpuset respected */
    assert(aas_entry_cpus(capacity, 2, 3, 0) == 0); /* homogeneous */
    assert(aas_entry_cpus(capacity, 6, 63, 60) == 60); /* never empty */
    capacity[2] = 0;
    assert(aas_entry_cpus(capacity, 6, 63, 0) == 0); /* unknown topology */

    aas_gap_fade fade = {0};
    float out[1024];
    for (int i=0;i<1024;++i) out[i] = i%2 ? -.8f : .8f;
    out[20] = -0.f;
    float original[1024]; memcpy(original,out,sizeof out);
    aas_gap_apply(&fade, out, 512, 512, 48000);
    assert(!memcmp(out,original,sizeof out)); /* clean PCM bit-identical */
    aas_gap_apply(&fade, out, 256, 512, 48000);
    assert(out[0] == .8f && out[510] == 0 && out[511] == 0);
    for(int i=512;i<1024;++i) assert(out[i] == 0);
    for(int i=0;i<1024;++i) out[i] = 1;
    aas_gap_apply(&fade, out, 512, 512, 48000);
    assert(fabsf(out[0]-1.f/120) < 1e-6f && out[238] == 1 && out[1023] == 1);
    /* No PCM at all: a ramp continues through multiple small callbacks. */
    aas_gap_apply(&fade, out, 0, 32, 48000);
    assert(fabsf(out[0]-119.f/120) < 1e-6f);
    float previous = out[62];
    aas_gap_apply(&fade, out, 0, 32, 48000);
    assert(out[0] < previous && fabsf(previous-out[0]-1.f/120) < 1e-6f);
    /* Early refill crossfades smoothly from the unfinished down ramp. */
    for(int i=0;i<64;++i) out[i] = 1;
    previous = fade.last[0];
    aas_gap_apply(&fade, out, 32, 32, 48000);
    assert(fabsf(previous-out[0]) < .02f);
    for(int i=0;i<1024;++i) out[i] = 1;
    aas_gap_apply(&fade, out, 512, 512, 48000);
    assert(out[1023] == 1);
    /* Tiny partial buffers and repeated gaps stay bounded and finite. */
    for(int n=0;n<128;++n) {
        for(int i=0;i<256;++i) out[i] = i%2 ? -1 : 1;
        aas_gap_apply(&fade, out, n, 128, 48000);
        for(int i=0;i<256;++i) assert(isfinite(out[i]) && fabsf(out[i]) <= 1);
    }
    return 0;
}
''', encoding="utf-8")
    exe = tmp_path / "entry.exe"
    build = subprocess.run([zig, "cc", "-std=c11", "-I" + str(ROOT / "android/host"),
                            str(source), "-o", str(exe)], capture_output=True, text=True)
    assert build.returncode == 0, build.stderr
    result = subprocess.run([str(exe)], capture_output=True, text=True)
    assert result.returncode == 0, result.stderr
