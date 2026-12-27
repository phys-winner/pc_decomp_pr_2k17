#pragma once
#include <cstdint>
#include <cstring>
#include <memory>
#include <mutex>
#include <vector>

namespace rdvk {
std::vector<uint8_t> read_shader_asset(const char* name);
struct Compiled {
    uint32_t stage = 0, input_mask = 0, output_mask = 0, patch_vertices = 0;
    struct Binding { uint32_t type, binding, view; };
    std::vector<Binding> bindings;
    std::vector<uint8_t> uniform;
    std::vector<uint32_t> spirv;
};
std::shared_ptr<const Compiled> lookup_shader(uint64_t key, uint64_t second, size_t size);
/* By its key alone, for builds that have no bytecode at hand. */
std::shared_ptr<const Compiled> lookup_shader(uint64_t key);
/* Changes with any shader of the library; 0 without one. */
uint64_t shader_library_id();
}
