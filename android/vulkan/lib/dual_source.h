#pragma once
#include <cstdint>
#include <cstddef>
#include <vector>

namespace rdvk {
// The DXBC compiler decorates each colour output with both Location and Index=0.
// Only those targets count; a fragment input can also have Location=1.
inline bool remap_dual_source(std::vector<uint32_t>& code) {
    constexpr uint32_t decorate = 71, location = 30, index = 32;
    if (code.size() < 5 || code[0] != 0x07230203) return false;
    size_t loc1 = 0, idx1 = 0;
    bool primary = false;
    for (size_t a = 5; a < code.size();) {
        const size_t len = code[a] >> 16;
        if (!len || len > code.size() - a) return false;
        if ((code[a] & 0xffff) == decorate && len == 4 && code[a+2] == index) {
            if (code[a+3] != 0) return false;
            const uint32_t output = code[a+1];
            for (size_t b = 5; b < code.size();) {
                const size_t n = code[b] >> 16;
                if (!n || n > code.size() - b) return false;
                if ((code[b] & 0xffff) == decorate && n == 4 && code[b+1] == output && code[b+2] == location) {
                    if (code[b+3] > 1) return false;
                    if (code[b+3] == 1) {
                        if (loc1) return false;
                        loc1 = b+3;
                        idx1 = a+3;
                    } else primary = true;
                }
                b += n;
            }
        }
        a += len;
    }
    if (!primary || !loc1) return false;
    code[loc1] = 0;
    code[idx1] = 1;
    return true;
}
} // namespace rdvk
