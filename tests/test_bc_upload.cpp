#include "../android/vulkan/lib/bc_upload.h"
#include <array>
#include <cstdio>

int main() {
    std::array<uint8_t, 16> bc6h{};
    std::array<uint16_t, 5> hdr{1, 1, 1, 1, 0xbeef};
    rdvk::decode_bc(reinterpret_cast<uint8_t*>(hdr.data()), bc6h.data(), 16, 1, 1, true, false);
    if (hdr != std::array<uint16_t, 5>{0, 0, 0, 0x3c00, 0xbeef}) {
        std::fputs("BC6H 1x1 mip or destination bounds failed\n", stderr);
        return 1;
    }

    std::array<uint8_t, 72> bc7{};
    // Mode 6, both alpha endpoints 127 before adding the zero p-bits.
    bc7[56] = 0x40;
    bc7[62] = 0xfe;
    bc7[63] = 0x7f;
    std::array<uint8_t, 101> rgba;
    rgba.fill(0x5a);
    rdvk::decode_bc(rgba.data(), bc7.data(), 40, 5, 5, false, false);
    std::array<uint8_t, 101> expected{};
    expected[99] = 254;
    expected[100] = 0x5a;
    if (rgba != expected) {
        std::fputs("BC7 partial blocks, padded row pitch or destination bounds failed\n", stderr);
        return 1;
    }
    std::puts("BC6H and BC7 upload tests passed");
}
