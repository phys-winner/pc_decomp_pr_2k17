/* Top mips left out of textures served from the texture cache (android/texcache, owner's decision of
 * 25 November 2026: "the limits apply only to converted textures the cache lacks levels of").
 *
 * CryEngine's CImageDDSFile::LoadFromFile (0x18101C350) leaves the top mips of an image out when it
 * reads the header: it keeps max(kept mips, r_texturesstreamingMinUsableMips, mips -
 * r_texturesstreamingSkipMips) of them, so the streamer never reads, uploads or asks for the others.
 * That is the only read of r_texturesstreamingSkipMips (0x182B1C4EC), at 0x18101C534;
 * tools/texcache_hook.py replaces it in the lifted unit with prey_texture_skip_mips(c).  For an image of
 * a BC format the renderer serves from the cache (libprey_rdvk.so reports the formats and the cache's
 * skip through host.texture_limits) it returns the larger of the game's setting and the cache's: the
 * converter left out exactly the mips that setting leaves out (texconv.cpp engine_skip).  Every other
 * image keeps the game's own setting unless the constrained RAM policy also limits BC textures. */
#include "win64.h"
#include "../vulkan/rdvk_memory.h"
#include <stdatomic.h>
#include <stdio.h>
#include <strings.h>

static uint64_t game_skip_va = 0x182B1C4ECull, game_min_va = 0x182B1C4F0ull;
void prey_texture_edition_configure(uint64_t skip, uint64_t minimum) {
    game_skip_va = skip; game_min_va = minimum;
}
static _Atomic uint32_t limit_classes, limit_skip;
static _Atomic uint32_t limited, seen;

/* From libprey_rdvk.so (texcache_init): source classes 1 << Src (BC1 = 1 ... BC7 = 10) and the skip. */
void prey_texture_cache_limits(uint32_t classes, uint32_t skip_mips) {
    atomic_store(&limit_classes, classes);
    atomic_store(&limit_skip, skip_mips);
    fprintf(stderr, "PREY_TEXTURE_LIMITS classes=0x%x skip_mips=%u min_usable=%u game_skip=%u\n", classes, skip_mips,
            rd32(GVA(game_min_va)), rd32(GVA(game_skip_va)));
}

/* At 0x18101C534 of CImageDDSFile::LoadFromFile: r13 = the image (ETEX_Format byte at +0xA0, mips at
 * +0x28, kept mips at +0x2C).  Prey's ETEX_Format 22..31 are BC1, BC2, BC3, BC4, BC4S, BC5, BC5S, BC6H UF16,
 * BC6H SF16, BC7 (0x18101BEA0), the classes 1..10 of texcache_format.h. */
uint32_t prey_texture_skip_mips(CPU *c) {
    /* CImageFile's filename CryString is at +0x98 (constructor 0x18101A60E).
     * Projector cookies must retain their original dimensions/mips: the tiled
     * spot atlas rejects images smaller than 512 or with fewer than eight mips.
     * In particular, the constrained policy below turns ArkFlashlight's 512/8
     * into 128/6. Exempt the light-cookie directory before either mip policy,
     * including the game's skip; RDVK translates uncached top levels on demand
     * through the same BC route used by the empty atlas array. */
    const char *name = (const char *)(uintptr_t)rd64(c->r13 + 0x98);
    if (name && !strncasecmp(name, "textures/lights/", 16)) return 0;
    const uint32_t game = rd32(GVA(game_skip_va));
    uint32_t skip = atomic_load_explicit(&limit_skip, memory_order_relaxed);
    if (!skip && !prey_budget.constrained) return game;
    const uint8_t format = *(const uint8_t *)(uintptr_t)(c->r13 + 0xA0);
    const uint32_t cls = format >= 22 && format <= 31 ? format - 21u : 0u;
    if (!cls) return game;
    if (!(atomic_load_explicit(&limit_classes, memory_order_relaxed) & (1u << cls))) skip = 0;
    /* At the hooked DDS subtraction ECX holds the per-image minimum mip count.
     * Preserve the file's mandatory tail (R9D), including non-streamable data. */
    if (prey_budget.constrained) {
        if (c->rcx > 6) c->rcx = 6;
        if (skip < 4) skip = 4;
    }
    if (!skip) return game;
    const uint32_t result = game > skip ? game : skip;
    /* what the engine leaves out of this image with it (the formula of 0x18101C534..0x18101C552) */
    const uint32_t mips = rd32(c->r13 + 0x28), kept = rd32(c->r13 + 0x2C), min_usable = (uint32_t)c->rcx;
    uint32_t keep = mips > result ? mips - result : 0;
    if (keep < min_usable) keep = min_usable;
    if (keep < kept) keep = kept;
    if (keep > mips) keep = mips;
    const uint32_t reduced = mips - keep ? atomic_fetch_add(&seen, 1) + 1 : atomic_load(&seen);
    const uint32_t n = atomic_fetch_add(&limited, 1) + 1;
    if (n <= 4 || (n & (n - 1)) == 0)
        fprintf(stderr, "PREY_TEXTURE_LIMIT images=%u reduced=%u format=%u mips=%u kept=%u min_usable=%u game_skip=%u skip=%u left_out=%u\n",
                n, reduced, format, mips, kept, min_usable, game, result, mips - keep);
    return result;
}
