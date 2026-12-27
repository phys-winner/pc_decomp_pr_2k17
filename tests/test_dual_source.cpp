#include "../android/vulkan/lib/dual_source.h"
#include <cassert>

int main() {
    constexpr uint32_t decor = (4u << 16) | 71;
    // Synthetic annotations: input 8 and output 11 both begin at Location 1.
    const std::vector<uint32_t> fragment = {0x07230203, 0x10000, 0, 20, 0,
        decor, 8, 30, 1,
        decor, 10, 30, 0, decor, 10, 32, 0,
        decor, 11, 30, 1, decor, 11, 32, 0};
    auto code = fragment;
    assert(rdvk::remap_dual_source(code));
    auto expected = fragment;
    expected[20] = 0;
    expected[24] = 1;
    assert(code == expected);
    assert(!rdvk::remap_dual_source(code) && code == expected);
    code = fragment;
    code[20] = 2;
    const auto incompatible = code;
    assert(!rdvk::remap_dual_source(code) && code == incompatible);
    code = fragment;
    code.pop_back();
    assert(!rdvk::remap_dual_source(code));

    // The tile variable must be part of the interface. Preserve EarlyFragmentTests.
    auto op = [](unsigned n, unsigned code) { return n << 16 | code; };
    const std::vector<uint32_t> shader = {0x07230203, 0x10600, 0, 20, 0,
        op(2,17), 1, op(6,11), 14, 0x4c534c47, 0x6474732e, 0x3035342e, 0,
        op(3,14), 0, 1, op(7,15), 4, 10, 0x6e69616d, 0, 8, 9,
        op(3,16), 10, 7, op(3,16), 10, 9,
        decor, 8, 30, 0, decor, 9, 30, 1,
        op(2,19), 1, op(3,33), 2, 1, op(3,22), 3, 32, op(4,23), 4, 3, 4, op(4,32), 5, 3, 4,
        op(4,59), 5, 8, 3, op(4,59), 5, 9, 3,
        op(5,54), 1, 10, 0, 2, op(2,248), 13, op(1,253), op(1,56)};
    for (auto pass : {rdvk::DualPass::TileGlass, rdvk::DualPass::TileHair, rdvk::DualPass::TileGlassAlpha}) {
        code = shader;
        assert(rdvk::select_dual_pass(code, pass));
        unsigned early = 0, reads = 0, tile = 0, interface_id = 0;
        for (size_t i = 5; i < code.size(); i += code[i] >> 16) {
            unsigned opcode = code[i] & 65535;
            if (opcode == 15) interface_id = code[i + (code[i] >> 16) - 1];
            if (opcode == 59 && code[i+3] == 4172) tile = code[i+2];
            if (opcode == 16 && code[i+2] == 9) ++early;
            if (opcode == 4160) ++reads;
        }
        assert(tile >= shader[3] && tile < code[3] && tile == interface_id && early == 1 && reads == 1);
    }
    code = shader;
    code[1] = 0x10300;
    auto old = code;
    assert(!rdvk::select_dual_pass(code, rdvk::DualPass::TileGlass) && code == old);
}
