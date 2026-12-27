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
#include <map>
#include <vector>
#include "bc_tiles.h"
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
/* The route of a DXGI format (XLAT_NONE for formats that are not BC). `atlas`: that of Texture::atlas. */
const BcRoute& bc_route(uint32_t dxgi, bool atlas = false);
/* A texture that the game will fill tile by tile (the terrain's 2048x2048 ones, 256x256 a tile) where the route is ASTC
 * 6x6: encoding a tile takes 12-30 ms on a PC, so such a texture is RGBA8 as long as all of them stay below 64 MB.
 * Told by its creation: large, one level, no data. Whatever this misses still gets its tiles (BcTiles), only slower. */
bool atlas_shape(uint32_t dxgi, uint32_t w, uint32_t h, uint32_t mips, uint32_t layers, bool default_usage, uint32_t bind, bool has_data);
/* Reserves the memory (false: over the limit) and gives it back. */
bool atlas_reserve(uint32_t dxgi, uint32_t w, uint32_t h);
void atlas_release(uint32_t w, uint32_t h);
/* Translates w x h texels of BC blocks (`pitch` bytes between block rows) at texel (x, y) of a
 * subresource of `full_w` x `full_h` into tightly packed blocks of the route's storage format.
 * False when the region cannot be translated (an ASTC 6x6 region that is not block aligned: see bc_tiles.h). */
bool translate(uint32_t dxgi, const uint8_t* src, size_t pitch, uint32_t x, uint32_t y, uint32_t w, uint32_t h,
               uint32_t full_w, uint32_t full_h, uint8_t* dst, bool atlas = false);
/* Whether the image has 6x6 blocks: a part of a subresource then goes through BcTiles. */
bool six_texel_blocks(uint32_t dxgi);
/* Blocks in the colour of zeroed BC blocks (black): before the first tile of a subresource, and when a translation
 * fails. Zeroed ASTC blocks are invalid and come out magenta. */
void blank_blocks(uint32_t dxgi, uint32_t w, uint32_t h, uint8_t* dst);
/* An upload into a subresource of an image with 6x6 blocks. The whole subresource: `out` stays empty, upload it as it is.
 * A tile: `out` are the BC blocks of `region` (rows packed), which goes up instead, with the rest of the subresource
 * blank before it if `blank`. `tiles` and `written`: see Texture. */
struct TileUpload { BcTiles::Region region{}; bool refused = false, first = false, blank = false; };
TileUpload tile_upload(uint32_t dxgi, std::map<uint32_t, BcTiles>& tiles, BcTiles::Written& written, uint32_t sub, uint32_t full_w, uint32_t full_h,
                       const BcTiles::Region& tile, const uint8_t* blocks, size_t pitch, std::vector<uint8_t>& out);
/* Counts and logs a tile. `first`: of its subresource. */
void note_tile(uint32_t dxgi, const BcTiles& tiles, const BcTiles::Region& tile, bool first, double ms);
/* Bytes `translate` writes for a w x h region. */
size_t translated_bytes(uint32_t dxgi, uint32_t w, uint32_t h);
/* Diagnostics: RDVK_TEXCACHE counters (render thread, at present). */
void texcache_frame();

}  // namespace rdvk
