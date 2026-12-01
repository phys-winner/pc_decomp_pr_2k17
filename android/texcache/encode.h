/* BC blocks of one subresource -> the cache's target blocks (android/texcache/texcache_format.h):
 * shared by the launcher's converter (texconv.cpp, astcenc's fast preset) and the renderer's
 * on-the-fly path for cache misses (android/vulkan/lib/texcache.cpp, the fastest preset).  Header only;
 * one Encoder per thread (its astcenc contexts are single threaded). */
#pragma once
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <vector>
#include "astcenc.h"
#include "eac.h"
#include "texcache_format.h"
#ifndef BCDEC_HEADER_INCLUDED
#define BCDEC_STATIC
#define BCDEC_IMPLEMENTATION
#include "bcdec.h"
#endif

namespace prey_texenc {
using namespace prey_texcache;

/* One BC block -> 16 RGBA8 texels (colour classes) in row order. */
inline void decode_colour(Src src, const uint8_t* b, uint8_t rgba[16][4]) {
    if (src == SRC_BC1) bcdec_bc1(b, rgba, 16);
    else if (src == SRC_BC2) bcdec_bc2(b, rgba, 16);
    else if (src == SRC_BC3) bcdec_bc3(b, rgba, 16);
    else bcdec_bc7(b, rgba, 16);
}
/* One BC6H block -> 16 RGBA half texels (alpha 1.0). */
inline void decode_bc6h(const uint8_t* b, bool is_signed, uint16_t half[16][4]) {
    uint16_t rgb[16][3];
    bcdec_bc6h_half(b, rgb, 12, is_signed ? 1 : 0);
    for (int i = 0; i < 16; ++i) { std::memcpy(half[i], rgb[i], 6); half[i][3] = 0x3c00; }
}

class Encoder {
public:
    explicit Encoder(float preset) : preset_(preset) {}
    ~Encoder() { for (auto* c : contexts_) if (c) astcenc_context_free(c); }
    Encoder(const Encoder&) = delete;

    /* `blocks`: the w x h subresource's BC blocks, rows packed; `out`: dst_bytes(dst_of(src), w, h).
     * False when astcenc failed or *cancel became true. */
    bool encode(Src src, bool srgb, const uint8_t* blocks, uint32_t w, uint32_t h, uint8_t* out, const std::atomic<bool>* cancel = nullptr) {
        const Dst dst = dst_of(src);
        const uint32_t bw = (w + 3) / 4, bh = (h + 3) / 4;
        if (dst == DST_EAC_R11 || dst == DST_EAC_R11S || dst == DST_EAC_RG11 || dst == DST_EAC_RG11S) {
            const int channels = (dst == DST_EAC_RG11 || dst == DST_EAC_RG11S) ? 2 : 1;
            const bool is_signed = dst == DST_EAC_R11S || dst == DST_EAC_RG11S;
            for (uint32_t i = 0; i < bw * bh; ++i) {
                if ((i & 4095) == 0 && cancel && cancel->load(std::memory_order_relaxed)) return false;
                prey_eac::bc_to_eac(blocks + size_t(i) * 8 * channels, channels, is_signed, out + size_t(i) * 8 * channels);
            }
            return true;
        }
        if (dst != DST_ASTC6 && dst != DST_ASTC4_HDR) return false;
        const bool hdr = dst == DST_ASTC4_HDR;
        const uint32_t edge = hdr ? 4 : 6, px = hdr ? 8 : 4;
        astcenc_context* ctx = context(hdr ? 2 : srgb ? 1 : 0);
        if (!ctx) return false;
        const uint32_t bx = (w + edge - 1) / edge;
        /* strips of whole ASTC block rows that are also whole BC block rows (12 rows) */
        const uint32_t strip = std::max<uint32_t>(12, std::min<uint32_t>(1536, (24u << 20) / std::max(1u, w * px) / 12 * 12));
        pixels_.resize(size_t(w) * std::min(strip, h) * px);
        for (uint32_t y0 = 0; y0 < h; y0 += strip) {
            if (cancel && cancel->load(std::memory_order_relaxed)) return false;
            const uint32_t rows = std::min(strip, h - y0);
            for (uint32_t by = y0 / 4; by < (y0 + rows + 3) / 4; ++by)
                for (uint32_t bxx = 0; bxx < bw; ++bxx) {
                    const uint8_t* b = blocks + (size_t(by) * bw + bxx) * src_block_bytes(src);
                    alignas(8) uint16_t half[16][4];
                    alignas(4) uint8_t rgba[16][4];
                    if (hdr) decode_bc6h(b, false, half);
                    else decode_colour(src, b, rgba);
                    const uint32_t cols = std::min(4u, w - bxx * 4);
                    for (uint32_t r = 0; r < 4; ++r) {
                        const uint32_t y = by * 4 + r;
                        if (y < y0 || y >= y0 + rows) continue;
                        std::memcpy(pixels_.data() + (size_t(y - y0) * w + bxx * 4) * px,
                                    hdr ? static_cast<const void*>(half[r * 4]) : static_cast<const void*>(rgba[r * 4]), cols * px);
                    }
                }
            void* slice = pixels_.data();
            astcenc_image image{w, rows, 1, hdr ? ASTCENC_TYPE_F16 : ASTCENC_TYPE_U8, &slice};
            const astcenc_swizzle swizzle{ASTCENC_SWZ_R, ASTCENC_SWZ_G, ASTCENC_SWZ_B, ASTCENC_SWZ_A};
            const size_t first = size_t(y0 / edge) * bx * 16;
            const size_t length = size_t((rows + edge - 1) / edge) * bx * 16;
            const astcenc_error e = astcenc_compress_image(ctx, &image, &swizzle, out + first, length, 0);
            astcenc_compress_reset(ctx);
            if (e != ASTCENC_SUCCESS) return false;
        }
        return true;
    }

private:
    float preset_;
    astcenc_context* contexts_[3] = {nullptr, nullptr, nullptr};
    std::vector<uint8_t> pixels_;
    astcenc_context* context(int which) {
        if (!contexts_[which]) {
            astcenc_config config;
            const astcenc_profile profile = which == 2 ? ASTCENC_PRF_HDR_RGB_LDR_A : which == 1 ? ASTCENC_PRF_LDR_SRGB : ASTCENC_PRF_LDR;
            const unsigned edge = which == 2 ? 4 : 6;
            if (astcenc_config_init(profile, edge, edge, 1, preset_, 0, &config) != ASTCENC_SUCCESS ||
                astcenc_context_alloc(&config, 1, &contexts_[which], nullptr) != ASTCENC_SUCCESS)
                contexts_[which] = nullptr;
        }
        return contexts_[which];
    }
};

}  // namespace prey_texenc
