"""Two images equal except in some rectangles (android/vulkan/lib/equal_images.h, debug.prey.rdvk_decalmerge): random
copies, draws and clears against a model that keeps every pixel, and the decal sequence of the game drawn both ways."""
import re
import shutil
import subprocess
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[1]
SOURCE = r'''
#include <cstdio>
#include <cstdlib>
#include <random>
#include <vector>
#include "android/vulkan/lib/equal_images.h"
using namespace rdvk::equal_images;
#define CHECK(x) do { if (!(x)) { printf("line %d: %s\n", __LINE__, #x); exit(1); } } while (0)
constexpr int W = 40, H = 24;
typedef std::vector<uint32_t> Image;
std::mt19937 rng(11);
int below(int n) { return int(rng() % unsigned(n)); }
Rect box(int limit) {
    if (!below(20)) return Rect{5, 5, 5, 9};   /* off the screen */
    const int w = 1 + below(limit), h = 1 + below(limit), x = below(W), y = below(H);
    return Rect{x, y, std::min(W, x + w), std::min(H, y + h)};
}

void random_writes() {
    unsigned yes = 0, no = 0, full = 0, ended = 0;
    for (int round = 0; round < 3000; ++round) {
        Image image[3];
        for (Image& i : image) { i.resize(W * H); for (uint32_t& p : i) p = rng(); }
        Pair pair;
        std::vector<Rect> written;   /* since the copy, to the pair */
        const int limit = 1 + below(12), steps = 1 + below(200);
        for (int step = 0; step < steps; ++step) {
            const int what = round % 4 ? below(100) : 3 + below(57), at = below(3);   /* a quarter: rectangles only */
            if (what < 2 || !step) {   /* a full copy */
                const int from = (at + 1 + below(2)) % 3;
                image[at] = image[from];
                pair.copied(&image[at], &image[from]);
                written.clear();
            } else if (what < 3) {     /* a clear, an upload, a draw of unknown extent */
                for (uint32_t& p : image[at]) if (below(2)) p = rng();
                const bool had = pair.has(&image[at]);
                pair.wrote(&image[at]);
                CHECK(!had || !pair.active());
                ended += had;
            } else if (what < 60) {    /* a draw inside a rectangle; it need not change every pixel of it */
                const Rect r = box(limit);
                for (int y = r.y0; y < r.y1; ++y) for (int x = r.x0; x < r.x1; ++x) if (below(3)) image[at][y * W + x] = rng();
                pair.wrote(&image[at], r);
                if (pair.has(&image[at]) && !r.empty()) written.push_back(r);
                full += pair.changed() == Pair::CAPACITY;
            }
            CHECK(pair.changed() <= Pair::CAPACITY);
            if (!pair.active()) { CHECK(!pair.equal_in(Rect{0, 0, 1, 1}) && !pair.has(nullptr)); continue; }
            const Image &a = *static_cast<const Image*>(pair.first()), &b = *static_cast<const Image*>(pair.other(pair.first()));
            CHECK(pair.other(&b) == &a && &a != &b);
            for (int k = 0; k < 4; ++k) {
                const Rect r = k ? box(limit) : Rect{0, 0, W, H};
                bool same = true, touched = false;
                for (int y = r.y0; y < r.y1; ++y) for (int x = r.x0; x < r.x1; ++x) same &= a[y * W + x] == b[y * W + x];
                for (const Rect& w : written) touched |= w.touches(r);
                const bool equal = pair.equal_in(r);
                CHECK(!equal || same);                                            /* never wrong */
                CHECK(equal || touched || pair.changed() == Pair::CAPACITY);      /* and never timid without a reason */
                ++(equal ? yes : no);
            }
        }
    }
    printf("equal %u changed %u full %u ended %u\n", yes, no, full, ended);
    CHECK(yes > 100000 && no > 100000 && full > 1000 && ended > 500);
}

/* The decals of the game: A = the normals, B = their copy, C = the target every decal blends into.
 *   masked draw:  attached B (nothing written), reads A at its pixel, blends into C
 *   writing draw: attached A, reads B at its pixel, blends into A and C
 * `merge` reads B instead of A in a masked draw whose box holds no changed pixel, so A can stay attached. */
uint32_t mix(uint32_t old, uint32_t in, uint32_t k) { return (old ^ in * 2654435761u) + k * 40503u; }
void decals() {
    unsigned merged = 0, broken = 0, passes_before = 0, passes_after = 0;
    for (int frame = 0; frame < 4000; ++frame) {
        Image a(W * H), c(W * H);
        for (uint32_t& p : a) p = rng();
        for (uint32_t& p : c) p = rng();
        Image b = a, a2 = a, b2 = a, c2 = c;
        Pair pair;
        pair.copied(&b2, &a2);
        int open = -1, open2 = -1;
        const int size = 1 + below(frame % 4 ? 8 : 40);
        for (int d = 0; d < 48; ++d) {
            const bool masked = d < 11 || below(37) < 22;
            const Rect r = box(size), known = below(12) ? r : Rect{0, 0, W, H};   /* now and then the whole target */
            const uint32_t k = rng();
            bool join = false;
            if (masked) join = pair.equal_in(known); else pair.wrote(&a2, known);
            if (open != int(masked)) { ++passes_before; open = masked; }
            const int attached = masked && !join;   /* the image the draw needs: 0 = A, 1 = B */
            if (open2 != attached) { ++passes_after; open2 = attached; }
            merged += join; broken += masked && !join;
            for (int y = r.y0; y < r.y1; ++y) for (int x = r.x0; x < r.x1; ++x) {
                if (!((x * 7 + y * 13 + k) % 5)) continue;   /* the stencil test */
                const int p = y * W + x;
                const uint32_t in = masked ? a[p] : b[p], in2 = masked && !join ? a2[p] : b2[p];
                CHECK(in == in2);
                c[p] = mix(c[p], in, k); c2[p] = mix(c2[p], in2, k);
                if (!masked) { a[p] = mix(a[p], in, k + 1); a2[p] = mix(a2[p], in2, k + 1); }
            }
        }
        CHECK(a == a2 && b == b2 && c == c2);
    }
    printf("merged %u broken %u passes %u -> %u\n", merged, broken, passes_before, passes_after);
    CHECK(merged > 20000 && broken > 5000 && passes_after < passes_before);
}

int main() { random_writes(); decals(); puts("ok"); }
'''


def test_equal_images(tmp_path):
    zig = shutil.which("zig")
    if not zig:
        pytest.skip("zig is not installed")
    source = tmp_path / "equal.cpp"
    source.write_text(SOURCE, encoding="utf-8")
    exe = tmp_path / "equal.exe"
    built = subprocess.run([zig, "c++", "-std=c++17", "-O2", "-Wall", "-Wextra", "-Werror", "-I", str(ROOT), "-o", str(exe), str(source)],
                           capture_output=True, text=True)
    assert built.returncode == 0, built.stderr
    run = subprocess.run([str(exe)], capture_output=True, text=True)
    print(run.stdout)
    assert run.returncode == 0 and run.stdout.endswith("ok\n"), run.stdout + run.stderr
