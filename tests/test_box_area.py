"""The screen rectangle of a decal volume (android/vulkan/lib/box_area.h): it holds every projected point of the box,
is tight, and gives up (whole target) when a corner is not in front of the camera."""
import shutil
import subprocess
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[1]
SOURCE = r'''
#include <cstdio>
#include <cstdlib>
#include <random>
#include "android/vulkan/lib/box_area.h"
using namespace rdvk::box_area;
#define CHECK(x) do { if (!(x)) { printf("line %d: %s\n", __LINE__, #x); exit(1); } } while (0)

int main() {
    std::mt19937 rng(7);
    auto real = [&](double a, double b) { return a + (b - a) * (rng() / 4294967296.0); };
    unsigned rects = 0, wholes = 0, empties = 0;
    for (int n = 0; n < 6000; ++n) {
        const uint32_t W = 1472, H = 920;
        float cb0[6][4] = {}, cb13[9][4] = {};
        /* The camera at the origin looks along +y (CryEngine); reversed depth, as in the game. */
        const double f = 1.3, aspect = double(W) / H, near = 0.25;
        const double view[4][4] = {{f / aspect, 0, 0, 0}, {0, 0, f, 0}, {0, 0, 0, near}, {0, 1, 0, 0}};
        for (int r = 0; r < 4; ++r) for (int i = 0; i < 4; ++i) cb13[5 + r][i] = float(view[r][i]);
        const double scale = std::pow(10, real(-2.5, 1.2));
        /* A third of the scenes lie kilometres from the origin: the float sums cancel. */
        const bool far_away = n % 3 == 0;
        const double origin[3] = {far_away ? real(-4000, 4000) : 0, far_away ? real(-4000, 4000) : 0, far_away ? real(-900, 900) : 0};
        for (int r = 0; r < 3; ++r) for (int i = 0; i < 3; ++i) cb0[3 + r][i] = float(real(-1, 1) * scale);
        cb0[3][3] = float(origin[0] + real(-15, 15)); cb0[4][3] = float(origin[1] + real(-3, 40)); cb0[5][3] = float(origin[2] + real(-10, 10));
        for (int r = 0; r < 4; ++r) for (int i = 0; i < 3; ++i) cb13[5 + r][3] -= float(view[r][i] * origin[i]);
        const bool unit = n & 1;
        const float lo[3] = {unit ? 0.f : -1.f, unit ? 0.f : -1.f, unit ? 0.f : -1.f}, hi[3] = {1, 1, 1};
        const Viewport v = n % 5 ? Viewport{0, 0, float(W), float(H)} : Viewport{100.5f, 40.25f, 600, 300};
        const Area a = of_decal(cb0, sizeof cb0, cb13, sizeof cb13, lo, hi, v, W, H);
        double x0 = 1e30, y0 = 1e30, x1 = -1e30, y1 = -1e30; bool behind = false;
        const int G = 8;
        for (int i = 0; i <= G; ++i) for (int j = 0; j <= G; ++j) for (int k = 0; k <= G; ++k) {
            if (i % G && j % G && k % G) continue;   /* the faces */
            const float p[4] = {lo[0] + (hi[0] - lo[0]) * i / G, lo[1] + (hi[1] - lo[1]) * j / G, lo[2] + (hi[2] - lo[2]) * k / G, 1};
            float w[4] = {0, 0, 0, 1}, c[4] = {};   /* float, as the GPU */
            for (int r = 0; r < 3; ++r) for (int e = 0; e < 4; ++e) w[r] += cb0[3 + r][e] * p[e];
            for (int r = 0; r < 4; ++r) for (int e = 0; e < 4; ++e) c[r] += cb13[5 + r][e] * w[e];
            if (!(c[3] > 0)) { behind = true; continue; }
            const double sx = v.x + (c[0] / c[3] + 1) * 0.5 * v.width, sy = v.y + (1 - c[1] / c[3]) * 0.5 * v.height;
            x0 = std::min(x0, sx); x1 = std::max(x1, sx); y0 = std::min(y0, sy); y1 = std::max(y1, sy);
            /* A pixel of the draw: inside the viewport and the target. */
            const double px = std::floor(sx), py = std::floor(sy);
            if (sx < v.x || sy < v.y || sx >= v.x + v.width || sy >= v.y + v.height || px < 0 || py < 0 || px >= W || py >= H) continue;
            if (a.kind == Kind::Whole) continue;
            CHECK(a.kind == Kind::Rect && px >= a.x && py >= a.y && px < a.x + double(a.width) && py < a.y + double(a.height));
        }
        if (behind) CHECK(a.kind == Kind::Whole);
        if (a.kind == Kind::Whole) { ++wholes; CHECK(a.width == W && a.height == H); }
        else if (a.kind == Kind::Empty) ++empties;
        else {
            ++rects;
            CHECK(a.x >= 0 && a.y >= 0 && a.x + a.width <= W && a.y + a.height <= H);
            if (!far_away) CHECK(a.x >= x0 - 2.01 && a.x + double(a.width) <= x1 + 2.01 && a.y >= y0 - 2.01 && a.y + double(a.height) <= y1 + 2.01);
        }
    }
    printf("rect %u whole %u empty %u\n", rects, wholes, empties);
    CHECK(rects > 1000 && wholes > 300 && empties > 300);
    /* Short or broken constants: no bound. */
    float cb0[6][4] = {}, cb13[9][4] = {}; const float lo[3] = {0, 0, 0}, hi[3] = {1, 1, 1}; const Viewport v{0, 0, 64, 64};
    CHECK(of_decal(cb0, sizeof cb0, cb13, sizeof cb13, lo, hi, v, 64, 64).kind == Kind::Whole);
    cb0[3][0] = NAN; cb13[8][3] = 1;
    CHECK(of_decal(cb0, sizeof cb0, cb13, sizeof cb13, lo, hi, v, 64, 64).kind == Kind::Whole);
    cb0[3][0] = 0.1f;
    CHECK(of_decal(cb0, sizeof cb0 - 1, cb13, sizeof cb13, lo, hi, v, 64, 64).kind == Kind::Whole);
    CHECK(of_decal(cb0, sizeof cb0, cb13, sizeof cb13 - 1, lo, hi, v, 64, 64).kind == Kind::Whole);
    CHECK(of_decal(nullptr, 0, cb13, sizeof cb13, lo, hi, v, 64, 64).kind == Kind::Whole);
    puts("ok");
}
'''


def test_box_area(tmp_path):
    zig = shutil.which("zig")
    if not zig:
        pytest.skip("zig is not installed")
    source = tmp_path / "box.cpp"
    source.write_text(SOURCE, encoding="utf-8")
    exe = tmp_path / "box.exe"
    built = subprocess.run([zig, "c++", "-std=c++17", "-O1", "-Wall", "-Wextra", "-Werror", "-I", str(ROOT), "-o", str(exe), str(source)],
                           capture_output=True, text=True)
    assert built.returncode == 0, built.stderr
    run = subprocess.run([str(exe)], capture_output=True, text=True)
    assert run.returncode == 0 and run.stdout.endswith("ok\n"), run.stdout + run.stderr
