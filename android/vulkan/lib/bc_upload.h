#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>

#define BCDEC_STATIC
#define BCDEC_IMPLEMENTATION
#include "../../../third_party/bcdec/bcdec.h"
#undef BCDEC_IMPLEMENTATION
#undef BCDEC_STATIC

namespace rdvk {
// Decode one plane, clipping the blocks in small and non-multiple-of-four mips.
inline void decode_bc(uint8_t* dst, const uint8_t* src, size_t src_pitch,
                      uint32_t width, uint32_t height, bool bc6h, bool is_signed) {
    const size_t pixel_bytes = bc6h ? 8 : 4;
    for (uint32_t y = 0; y < height; y += 4) {
        for (uint32_t x = 0; x < width; x += 4) {
            unsigned long long compressed[2];
            memcpy(compressed, src + size_t(y / 4) * src_pitch + size_t(x / 4) * sizeof(compressed), sizeof(compressed));
            alignas(uint32_t) uint16_t rgba[16][4];
            if (bc6h) {
                uint16_t rgb[16][3];
                bcdec_bc6h_half(compressed, rgb, 12, is_signed);
                for (size_t i = 0; i < 16; ++i) {
                    memcpy(rgba[i], rgb[i], sizeof(rgb[i]));
                    rgba[i][3] = 0x3c00;
                }
            } else {
                bcdec_bc7(compressed, rgba, 16);
            }
            for (uint32_t row = 0; row < std::min(4u, height - y); ++row) {
                memcpy(dst + (size_t(y + row) * width + x) * pixel_bytes,
                       reinterpret_cast<const uint8_t*>(rgba) + row * 4 * pixel_bytes,
                       std::min(4u, width - x) * pixel_bytes);
            }
        }
    }
}
}  // namespace rdvk
