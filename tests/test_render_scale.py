"""Run the actual shared app.c option/coordinate logic without Android or a phone."""
import json
import re
import shutil
import subprocess
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[1]


def function(source, name):
    start = re.search(r"^(?:static )?int " + name + r"\([^\n]*\) \{", source, re.M).start()
    body = source.index("{", start)
    depth = 1
    end = body + 1
    while depth:
        depth += (source[end] == "{") - (source[end] == "}")
        end += 1
    return source[start:end]


def test_native_render_scale_and_coordinates(tmp_path):
    zig = shutil.which("zig")
    if not zig:
        pytest.skip("zig C compiler unavailable")
    app = (ROOT / "android/app/app.c").read_text(encoding="utf-8")
    boot = (ROOT / "android/host/prey_boot.h").read_text(encoding="utf-8")
    defaults = re.search(r"enum \{.*?PREY_DEFAULT_SPEC.*?\};", boot, re.S).group()
    source = r'''
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define PROP_VALUE_MAX 92
static int render_scale_percent = -1, resolution_height, physical_height = 1080;
static const char *option = "auto", *property = "", *potato = "0", *height_option = "";
static const char *test_getenv(const char *key) {
    if (!strcmp(key,"PORT_OPTION_RENDER_SCALE")) return option;
    if (!strcmp(key,"PORT_OPTION_POTATO_GRAPHICS")) return potato;
    if (!strcmp(key,"PORT_RESOLUTION_HEIGHT")) return height_option;
    return NULL;
}
#define getenv test_getenv
static int __system_property_get(const char *key, char *out) {
    assert(!strcmp(key,"debug.prey.renderscale"));
    strcpy(out, property); return (int)strlen(out);
}
static int prey_screen_size(int *w, int *h) { *w = 2400; *h = 1080; return 1; }
'''
    source += defaults + "\n" + "\n".join(function(app, name) for name in (
        "default_render_percent", "prey_render_percent", "render_scaled_requested"))
    source += r'''
int main(void) {
    const char *old_choices[] = {NULL,"","auto","0","invalid","20","25","35","50","75","100"};
    // Both editions use these same host entry points. Restart clears only the option cache.
    for (unsigned edition=0; edition<2; ++edition)
    for (unsigned i=0; i<sizeof(old_choices)/sizeof(*old_choices); ++i) {
        option=old_choices[i]; int wanted=option ? atoi(option) : 0;
        if (wanted<20 || wanted>100) wanted=50;
        for (unsigned toggle=0; toggle<4; ++toggle) {
            potato=toggle&1 ? "1" : "0"; render_scale_percent=-1;
            assert(default_render_percent(0)==50);
            assert(default_render_percent(INT64_MAX)==50);
            assert(prey_render_percent()==wanted);
            int width=render_scaled_requested(2400),height=render_scaled_requested(1080);
            assert(width==((2400*wanted+50)/100 & ~1));
            assert(height==((1080*wanted+50)/100 & ~1));
            // Screen input normalized into the unchanged guest client rectangle.
            assert((1200LL*width/2400)==width/2);
            assert((540LL*height/1080)==height/2);
        }
    }
    option="20"; property="75"; render_scale_percent=-1; assert(prey_render_percent()==75);
    property="0"; render_scale_percent=-1; assert(prey_render_percent()==20);
    property=""; option="50"; height_option="720"; render_scale_percent=-1;
    assert(render_scaled_requested(2400)==800 && render_scaled_requested(1080)==360);
    option="20"; height_option=""; render_scale_percent=-1;
    assert(render_scaled_requested(1)==2 && render_scaled_requested(0)==0);
    return 0;
}
'''
    c = tmp_path / "render_scale.c"
    exe = tmp_path / "render_scale.exe"
    c.write_text(source, encoding="utf-8")
    subprocess.run([zig, "cc", "-std=c11", "-O2", str(c), "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True, capture_output=True)


def test_launcher_and_native_defaults_have_no_quality_dependency():
    activity = (ROOT / "android/app/GameActivity.java").read_text(encoding="utf-8")
    assert "return GraphicsPreset.renderScale(launchRenderScale, override);" in activity
    assert "return GraphicsPreset.renderScale(launchRenderScale, 0);" in activity
    # Cvars and saved sys_spec changes must never silently override the independent selection.
    win64 = (ROOT / "android/host/win64.c").read_text(encoding="utf-8")
    body = win64.split("static void prey_potato_args(void)", 1)[1].split("\n}", 1)[0]
    assert not re.search(r"r_(?:Width|Height)|RENDER_SCALE|renderscale", body, re.I)
    spec = json.loads((ROOT / "android/port.json").read_text(encoding="utf-8"))
    options = {o["key"]: o for o in spec["options"]}
    assert options["render_scale"]["default"] == "auto"
    assert "20" in {o["value"] for o in options["render_scale"]["choices"]}
    for key in ("render_scale", "potato_graphics"):
        assert set(options[key]["hint"]) == {"en", "ru", "de", "pl"}
        assert all("50" in hint for hint in options[key]["hint"].values())
        assert all("20" not in hint for hint in options[key]["hint"].values())
