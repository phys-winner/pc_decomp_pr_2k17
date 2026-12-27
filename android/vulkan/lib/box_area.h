#pragma once
/* The screen rectangle of a deferred decal volume (debug.prey.rdvk_decalmerge). Plain C++, tests/test_box_area.py runs it.
 * The vertex shader DecalVolumeVS (f4ef9689fbf3b691) computes
 *     world = (dot(cb0[3], p), dot(cb0[4], p), dot(cb0[5], p), 1),  clip = (dot(cb13[5..8], world))
 * for each corner p of a box, so the rectangle around the projected corners holds every pixel of the draw. */
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace rdvk::box_area {
enum class Kind { Whole, Rect, Empty };   /* Whole: no smaller rectangle is certain. Empty: nothing is drawn. */
struct Area { Kind kind = Kind::Whole; int32_t x = 0, y = 0; uint32_t width = 0, height = 0; };
struct Viewport { float x, y, width, height; };

/* lo, hi: the corners of the box in the vertex buffer. cb0 from its row 0, cb13 from its row 0; sizes in bytes. */
inline Area of_decal(const void* cb0, size_t size0, const void* cb13, size_t size13, const float lo[3], const float hi[3],
                     const Viewport& v, uint32_t target_width, uint32_t target_height) {
    Area whole{Kind::Whole, 0, 0, target_width, target_height};
    if (!cb0 || !cb13 || size0 < 6 * 16 || size13 < 9 * 16 || !(v.width > 0) || !(v.height > 0)) return whole;
    float world[3][4], view[4][4];
    memcpy(world, static_cast<const char*>(cb0) + 3 * 16, sizeof world);
    memcpy(view, static_cast<const char*>(cb13) + 5 * 16, sizeof view);
    double x0 = INFINITY, y0 = INFINITY, x1 = -INFINITY, y1 = -INFINITY;
    for (unsigned corner = 0; corner < 8; ++corner) {
        const double p[4] = {corner & 1 ? hi[0] : lo[0], corner & 2 ? hi[1] : lo[1], corner & 4 ? hi[2] : lo[2], 1};
        /* error: what the GPU's floats may be off in c.  Two dot products of four terms: at most 8 roundings of 2^-24 on
         * the sum of the magnitudes (positions far from the origin cancel, so this can be pixels near the camera). */
        double w[4] = {0, 0, 0, 1}, c[4] = {}, size = 0, magnitude[4] = {0, 0, 0, 1}, error[4] = {};
        for (int r = 0; r < 3; ++r) for (int i = 0; i < 4; ++i) {
            w[r] += double(world[r][i]) * p[i];
            magnitude[r] += std::fabs(double(world[r][i]) * p[i]);
        }
        for (int r = 0; r < 4; ++r) for (int i = 0; i < 4; ++i) {
            c[r] += double(view[r][i]) * w[i];
            error[r] += std::fabs(double(view[r][i])) * magnitude[i] * (8.0 / 16777216);
            if (r == 3) size += std::fabs(double(view[r][i]) * w[i]);
        }
        /* At or behind the camera, or so near that the GPU's floats could see it there: no bound. */
        if (!(c[3] > 1e-4 + size * 1e-5 + 2 * error[3]) || !std::isfinite(c[0]) || !std::isfinite(c[1]) || !std::isfinite(c[3])) return whole;
        const double sx = v.x + (c[0] / c[3] + 1) * 0.5 * v.width, sy = v.y + (1 - c[1] / c[3]) * 0.5 * v.height;
        const double off = 1 / (c[3] - error[3]);
        const double ex = (error[0] + std::fabs(c[0] / c[3]) * error[3]) * off * 0.5 * v.width;
        const double ey = (error[1] + std::fabs(c[1] / c[3]) * error[3]) * off * 0.5 * v.height;
        x0 = std::min(x0, sx - ex); x1 = std::max(x1, sx + ex);
        y0 = std::min(y0, sy - ey); y1 = std::max(y1, sy + ey);
    }
    /* One pixel around for the rounding of the GPU's float arithmetic, then the viewport and the target. */
    x0 = std::max({std::floor(x0) - 1, std::floor(double(v.x)), 0.0});
    y0 = std::max({std::floor(y0) - 1, std::floor(double(v.y)), 0.0});
    x1 = std::min({std::ceil(x1) + 1, std::ceil(double(v.x) + v.width), double(target_width)});
    y1 = std::min({std::ceil(y1) + 1, std::ceil(double(v.y) + v.height), double(target_height)});
    if (!(x1 > x0) || !(y1 > y0)) return Area{Kind::Empty, 0, 0, 0, 0};
    return Area{Kind::Rect, int32_t(x0), int32_t(y0), uint32_t(x1 - x0), uint32_t(y1 - y0)};
}
}
