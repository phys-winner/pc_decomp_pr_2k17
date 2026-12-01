#pragma once
#include <cstdint>
#include <vector>

namespace rdvk::texel {
struct Slot {
    uint32_t binding, format, bias, count;
    uint32_t page_elements = 0; // zero when one SSBO covers the view
    uint32_t page_binding(uint32_t page) const { return page ? 16384 + (page - 1) * 2048 + binding : binding; }
    bool operator==(const Slot& o) const {
        return binding == o.binding && format == o.format && bias == o.bias && count == o.count &&
               page_elements == o.page_elements;
    }
};
// Relocate precompiled format accessors into the selected offline shader module.
bool specialize(const std::vector<uint32_t>& base, const std::vector<Slot>& slots, std::vector<uint32_t>& result);
} // namespace rdvk::texel
