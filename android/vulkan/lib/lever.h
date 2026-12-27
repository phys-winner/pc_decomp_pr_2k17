#pragma once
/* The value of a switch that has a default of its own.  Plain C++: tests/test_lever.py. */
#include <charconv>
#include <cstdint>
#include <string_view>
#include <system_error>

namespace rdvk::lever {
/* The property decides: "1" = on, "0" = off.  Anything else, normally unset = the default. */
inline bool on(std::string_view value, bool by_default) { return value == "1" || (value != "0" && by_default); }

/* The same for a switch with more than two values. */
inline int number(std::string_view value, int by_default) {
    int v = 0;
    return std::from_chars(value.data(), value.data() + value.size(), v).ec == std::errc() ? v : by_default;
}

/* debug.prey.rdvk_fragbarrier, rdvk_carryclear and rdvk_decalmerge are on for these GPUs.  Mali-G615 with PanVK: the first two
 * together +6.3 % FPS, decalmerge +8.4 %; with ARM's driver 7-9 % and 2.3 % fewer GPU cycles.  Nothing gained on an Adreno. */
constexpr bool mali(uint32_t vendor) { return vendor == 0x13B5; }
}  // namespace rdvk::lever
