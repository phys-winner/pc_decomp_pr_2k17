"""The default of a renderer switch (android/vulkan/lib/lever.h): the property decides, without one the GPU does."""
import subprocess
from pathlib import Path

from test_ui_resolution import run_cpp

SOURCE = r'''
#include <cstdio>
#include <cstdlib>
#include "android/vulkan/lib/lever.h"
#define CHECK(x) do { if (!(x)) { printf("line %d: %s\n", __LINE__, #x); exit(1); } } while (0)
using namespace rdvk::lever;
int main() {
    CHECK(mali(0x13B5) && !mali(0x5143) && !mali(0x1010) && !mali(0x144D) && !mali(0));   /* ARM; Qualcomm, Imagination, Samsung */
    for (bool by_default : {false, true}) {
        CHECK(on("1", by_default) && !on("0", by_default));
        for (const char* other : {"", "2", "01", "10", "on", " "}) CHECK(on(other, by_default) == by_default);
    }
    CHECK(number("", 1) == 1 && number("", 0) == 0 && number("0", 1) == 0 && number("2", 1) == 2 && number("-1", 3) == -1 && number("on", 1) == 1);
    puts("ok");
}
'''


def test_default_rule(tmp_path):
    run_cpp(tmp_path, SOURCE)
    out = subprocess.run([str(tmp_path / "ui.exe")], capture_output=True, text=True).stdout
    assert out == "ok\n"


def test_the_mali_switches_use_it():
    source = (Path(__file__).resolve().parents[1] / "android/vulkan/lib/context.cpp").read_text(encoding="utf-8")
    for name in ("fragbarrier", "carryclear"):
        assert f'l.{name} = lever::on(property("debug.prey.rdvk_{name}"), mali);' in source
    assert 'l.decalmerge = lever::number(property("debug.prey.rdvk_decalmerge"), mali ? 1 : 0);' in source
    assert 'l.drawstate = lever::number(property("debug.prey.rdvk_drawstate"), mali ? 7 : 1);' in source
    assert "const bool mali = lever::mali(gpu.caps.vendor);" in source
    # The defaults hold for the first frame: read when the context is made, after the device gave its vendor.
    body = source[source.index("void Context::init() {"):]
    assert "poll_levers();" in body[:body.index("\n}\n")]
