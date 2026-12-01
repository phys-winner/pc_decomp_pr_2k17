/* BC textures on a Vulkan driver that lacks their format (the Mali and PowerVR system drivers):
 * the image is created in a format the driver samples and every upload of BC blocks is translated.
 *
 *   XLAT_CACHE   ASTC 6x6 (BC1/2/3/7), EAC R11/RG11 (BC4/BC5, signed kept), ASTC 4x4 HDR (BC6H): the
 *                blocks come from the launcher's cache (android/texcache/texcache_format.h) by the hash
 *                of the uploaded BC blocks; a miss is encoded here (astcenc / prey_eac), so a texture
 *                the converter did not see is still right, only slower to load.
 *   XLAT_DECODE  the driver lacks the cache format too: BC decoded on the CPU into RGBA8 / R8 / RG8
 *                (UNORM or SNORM) / RGB9E5 (or RGBA16F) -- larger, but exact.
 *
 * A driver that samples the original BC format uses it directly (XLAT_NONE). */
#pragma once
#include <cstddef>
#include <cstdint>
#include "formats.h"
#include "vk.h"

namespace rdvk {

enum : uint8_t { XLAT_NONE = 0, XLAT_CACHE = 1, XLAT_DECODE = 2 };

struct BcRoute {
    uint8_t xlat = XLAT_NONE;
    VkFormat image = VK_FORMAT_UNDEFINED;               /* format of the VkImage */
    VkFormat unorm = VK_FORMAT_UNDEFINED, srgb = VK_FORMAT_UNDEFINED;   /* view formats (srgb == unorm: none) */
    Format storage;                                      /* blocks of the image: upload sizes */
    uint8_t target = 0;                                  /* prey_texcache::Dst (cache) or a decode kind */
};

/* After device creation: the route of every BC format and the cache files of this game folder. */
void texcache_init();
/* The route of a DXGI format (XLAT_NONE for formats that are not BC). */
const BcRoute& bc_route(uint32_t dxgi);
/* Translates w x h texels of BC blocks (`pitch` bytes between block rows) at texel (x, y) of a
 * subresource of `full_w` x `full_h` into tightly packed blocks of the route's storage format.
 * False when the region cannot be translated (an ASTC 6x6 region that is not block aligned). */
bool translate(uint32_t dxgi, const uint8_t* src, size_t pitch, uint32_t x, uint32_t y, uint32_t w, uint32_t h,
               uint32_t full_w, uint32_t full_h, uint8_t* dst);
/* Whether `translate` accepts that region (an ASTC 6x6 texture takes whole subresources only); logs when not. */
bool translatable(uint32_t dxgi, uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint32_t full_w, uint32_t full_h);
/* Bytes `translate` writes for a w x h region. */
size_t translated_bytes(uint32_t dxgi, uint32_t w, uint32_t h);
/* Diagnostics: RDVK_TEXCACHE counters (render thread, at present). */
void texcache_frame();

}  // namespace rdvk
