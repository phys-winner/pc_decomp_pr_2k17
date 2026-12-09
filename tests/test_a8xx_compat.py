"""Adreno 8xx launcher-switch resolution and TU_DEBUG merging."""
import json
import os
import shutil
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
KEYS = (
    "gpu_sync_safe", "map_wait_safe", "clear_fold_off", "fsr_full_precision",
    "turnip_nolrz", "turnip_noubwc", "turnip_nocb", "turnip_sysmem", "turnip_flushall",
    "gpu_diagnostics",
)


def test_port_options():
    """Launcher no longer exposes the Adreno 8xx section; stale keys are unknown."""
    spec = json.loads((ROOT / "android/port.json").read_text(encoding="utf-8"))
    keys = [o["key"] for o in spec["options"]]
    assert "motion_blur" not in keys
    for key in KEYS:
        assert key not in keys
    assert not any(o.get("section") == "a8xx_fixes" for o in spec["options"])
    app = (ROOT / "android/app/app.c").read_text(encoding="utf-8")
    for key in KEYS:
        assert f"PORT_OPTION_{key.upper()}" not in app
    assert "a8xx_policy_flags" in app
    header = (ROOT / "android/vulkan/lib/a8xx_rdvk.h").read_text(encoding="utf-8")
    assert "return 0;" in header  # map wait stays off unless a debug prop is set
    assert 'property("debug.prey.rdvk_selftest") == "1"' in header


def test_resolution_and_tu_debug():
    zig = shutil.which("zig")
    if not zig:
        raise RuntimeError("zig cc is required")
    source = r'''
#include "android/vulkan/a8xx_compat.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static void expect_switch(const char *prop, const char *option, int a8xx, int want, const char *name) {
    int got = rdvk_a8xx_switch_prop(prop, option, a8xx);
    if (got != want) { fprintf(stderr, "FAIL %s got %d\n", name, got); exit(1); }
}
int main(void) {
    assert(rdvk_name_is_adreno8xx("Adreno (TM) 830"));
    assert(rdvk_name_is_adreno8xx("Adreno 830"));
    assert(!rdvk_name_is_adreno8xx("Adreno (TM) 750"));
    assert(!rdvk_match_adreno8xx(0, 0, "Adreno (TM) 830"));
    assert(rdvk_match_adreno8xx(0, 0, "Turnip Adreno (TM) 830"));
    int a8xx, forced; const char *source;
    a8xx_detect(&a8xx, &forced, &source, "1", "PowerVR DXT-48", NULL);
    assert(a8xx && forced && !strcmp(source, "force"));
    a8xx_detect(&a8xx, &forced, &source, "0", "Adreno (TM) 830", NULL);
    assert(a8xx && !forced && !strcmp(source, "gles"));
    a8xx_detect(&a8xx, &forced, &source, NULL, "PowerVR DXT-48", "Adreno830");
    assert(a8xx && !strcmp(source, "kgsl"));
    a8xx_detect(&a8xx, &forced, &source, NULL, "PowerVR DXT-48", "Rogue");
    assert(!a8xx && !strcmp(source, "none"));
    expect_switch(NULL, "auto", 0, 0, "auto off gpu");
    expect_switch(NULL, "auto", 1, 1, "auto a8xx");
    expect_switch(NULL, NULL, 1, 1, "unset a8xx");
    expect_switch(NULL, "on", 0, 1, "explicit on");
    expect_switch(NULL, "off", 1, 0, "explicit off");
    expect_switch("0", "on", 1, 0, "prop off wins");
    expect_switch("1", "off", 0, 1, "prop on wins");
    expect_switch("auto", "off", 1, 0, "prop auto follows option");
    expect_switch("auto", "auto", 1, 1, "prop auto and option auto follow gpu");
    const char *flags[] = {"nolrz", "noubwc", "nocb", "sysmem", "flushall"};
    int all[5] = {1, 1, 1, 1, 1};
    int none[5] = {0, 0, 0, 0, 0};
    int some[5] = {1, 0, 1, 0, 0};
    char out[256];
    a8xx_tu_debug_build(out, sizeof out, NULL, flags, none, 5);
    assert(out[0] == 0);
    a8xx_tu_debug_build(out, sizeof out, "", flags, all, 5);
    assert(!strcmp(out, "nolrz,noubwc,nocb,sysmem,flushall"));
    a8xx_tu_debug_build(out, sizeof out, "perf,nolrz", flags, some, 5);
    assert(!strcmp(out, "perf,nolrz,nocb"));
    a8xx_tu_debug_build(out, sizeof out, "sysmem, sysmem", flags, none, 5);
    assert(!strcmp(out, "sysmem"));
    assert(a8xx_driver_turnip("vulkan-turnip") && a8xx_driver_turnip("turnip"));
    assert(!a8xx_driver_turnip("vulkan") && !a8xx_driver_turnip(NULL));
    int tu[5], sync, mapw, fold, fsr, diag;
    a8xx_policy_flags(tu, 1, 1, &sync, &mapw, &fold, &fsr, &diag);
    assert(tu[0] && !tu[1] && tu[2] && tu[3] && !tu[4]);
    assert(!sync && !mapw && fold && fsr && !diag);
    a8xx_policy_flags(tu, 1, 0, &sync, &mapw, &fold, &fsr, &diag);
    assert(!tu[0] && !tu[1] && !tu[2] && !tu[3] && !tu[4] && fold && fsr);
    a8xx_policy_flags(tu, 0, 1, &sync, &mapw, &fold, &fsr, &diag);
    assert(!tu[0] && !tu[4] && !fold && !fsr && !sync && !mapw && !diag);
    puts("a8xx compat checks passed");
    return 0;
}
'''
    with tempfile.TemporaryDirectory(prefix="prey-a8xx-") as folder:
        path = Path(folder) / "check.c"
        path.write_text(source, encoding="utf-8")
        binary = Path(folder) / "check.exe"
        subprocess.run([zig, "cc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-I", str(ROOT), path, "-o", binary], check=True)
        subprocess.run([binary], check=True)


def test_port_logic_still_passes():
    zig = shutil.which("zig")
    if not zig:
        raise RuntimeError("zig cc is required")
    with tempfile.TemporaryDirectory(prefix="prey-port-logic-") as folder:
        binary = Path(folder) / "port_logic.exe"
        subprocess.run([
            zig, "cc", "-std=c11", "-Wall", "-Wextra", "-Werror",
            "-I", str(ROOT / "android/host"),
            "-I", str(ROOT),
            ROOT / "tests/test_port_logic.c",
            ROOT / "android/host/port_logic.c",
            "-o", binary,
        ], check=True)
        subprocess.run([binary], check=True)
