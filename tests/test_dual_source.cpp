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
}
