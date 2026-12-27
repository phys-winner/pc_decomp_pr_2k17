/* A BC atlas that the game fills tile by tile (the terrain's 2048x2048 one in 256x256 tiles), on a driver whose image is
 * ASTC 6x6: a tile's edge lies inside 6x6 blocks that also hold texels of its neighbours. So a subresource that gets a
 * tile keeps the guest's BC blocks here, and a tile is encoded again with the neighbours it shares blocks with: the
 * region grows to multiples of 12 texels, which are whole blocks of both formats. */
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <vector>

namespace rdvk {

struct BcTiles {
    struct Region { uint32_t x, y, w, h; };   /* texels */
    uint32_t width = 0, height = 0, bytes = 0;   /* of the subresource; bytes of a BC block */
    std::vector<uint8_t> blocks, known;       /* row by row; zero (transparent black) until written */

    /* Which subresources of a texture have content; as many as were ever marked. */
    struct Written {
        std::vector<bool> subs;
        bool has(uint32_t sub) const { return sub < subs.size() && subs[sub]; }
        void mark(uint32_t sub) { if (sub >= subs.size()) subs.resize(size_t(sub) + 1); subs[sub] = true; }
    };
    uint32_t columns() const { return (width + 3) / 4; }
    uint32_t rows() const { return (height + 3) / 4; }
    size_t memory() const { return blocks.size() + known.size(); }
    void start(uint32_t w, uint32_t h, uint32_t block_bytes) {
        width = w; height = h; bytes = block_bytes;
        blocks.assign(size_t(columns()) * rows() * bytes, 0);
        known.assign(size_t(columns()) * rows(), 0);
    }
    /* Inside the subresource, on whole BC blocks. */
    static bool aligned(const Region& r, uint32_t w, uint32_t h) {
        return r.w && r.h && r.x < w && r.y < h && r.w <= w - r.x && r.h <= h - r.y && !(r.x % 4) && !(r.y % 4) &&
               (!(r.w % 4) || r.x + r.w == w) && (!(r.h % 4) || r.y + r.h == h);
    }
    /* On whole 6x6 blocks of a w x h subresource (the last ones may be cut off by its edge). */
    static bool on_six(const Region& r, uint32_t w, uint32_t h) {
        return !(r.x % 6) && !(r.y % 6) && (!(r.w % 6) || r.x + r.w == w) && (!(r.h % 6) || r.y + r.h == h);
    }
    void put(const Region& r, const uint8_t* src, size_t pitch) {
        const uint32_t bx = r.x / 4, n = (r.w + 3) / 4;
        for (uint32_t row = 0; row < (r.h + 3) / 4; ++row) {
            const size_t at = size_t(r.y / 4 + row) * columns() + bx;
            memcpy(blocks.data() + at * bytes, src + row * pitch, size_t(n) * bytes);
            memset(known.data() + at, 1, n);
        }
    }
    Region grown(const Region& r) const {
        const uint32_t x = r.x / 12 * 12, y = r.y / 12 * 12;
        return {x, y, std::min(width, (r.x + r.w + 11) / 12 * 12) - x, std::min(height, (r.y + r.h + 11) / 12 * 12) - y};
    }
    /* The blocks of `g` = grown(tile), rows packed. A neighbour that was never written repeats the tile's edge. */
    void take(const Region& tile, const Region& g, std::vector<uint8_t>& out) const {
        const uint32_t n = (g.w + 3) / 4, m = (g.h + 3) / 4;
        const uint32_t x0 = tile.x / 4, x1 = (tile.x + tile.w - 1) / 4, y0 = tile.y / 4, y1 = (tile.y + tile.h - 1) / 4;
        out.resize(size_t(n) * m * bytes);
        for (uint32_t row = 0; row < m; ++row)
            for (uint32_t col = 0; col < n; ++col) {
                uint32_t x = g.x / 4 + col, y = g.y / 4 + row;
                if (!known[size_t(y) * columns() + x]) { x = std::clamp(x, x0, x1); y = std::clamp(y, y0, y1); }
                memcpy(out.data() + (size_t(row) * n + col) * bytes, blocks.data() + (size_t(y) * columns() + x) * bytes, bytes);
            }
    }
};

}  // namespace rdvk
