/* Mobile geometry on the native Vulkan device: simplified index data for static meshes, the method
 * of android/dxvk/mobile_geometry.inc (see its header) on the device's own objects. */
#pragma once
#include <atomic>
#include <cstdint>
#include "d3d.h"

namespace rdvk {
struct Object;
struct Buffer;
struct InputLayout;

namespace geometry {
extern std::atomic<bool> drawing;   /* draws may get shorter index counts */
void init();
void buffer_created(Buffer* buffer, const d3d::BUFFER_DESC& desc, const void* data);
void layout_created(InputLayout* layout, const d3d::INPUT_ELEMENT_DESC* elements, uint32_t count);
void forget(const Object* object);
/* Optional private index buffer for this direct draw. */
Buffer* draw(uint32_t& count, uint32_t start, int32_t base, bool instanced = false);
void mapped(Buffer* buffer, uint32_t type);
void unmapped(Buffer* buffer);
void buffer_write(Buffer* buffer, uint32_t offset, uint32_t size, const void* data);
const void* copied(Buffer* dst, uint32_t to, Buffer* src, uint32_t from, uint32_t size);
void present();
void draw_totals(uint64_t& skips, uint64_t& reduced);
}  // namespace geometry
}  // namespace rdvk
