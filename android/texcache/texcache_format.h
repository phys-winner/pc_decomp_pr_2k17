/* Prey's texture cache for Vulkan drivers without the game's BC formats: one file per source PAK
 * (NAME.ptc), written by the launcher's converter (android/texcache/texconv.cpp) and read by the
 * native Vulkan renderer (android/vulkan/lib/texcache.cpp).
 *
 * The cache is content-addressed: an entry is keyed by XXH64 (seed 0) of the BC blocks of one
 * subresource (one mip of one face, block rows packed tightly), its block class and its size, which
 * is exactly what the engine hands to CreateTexture2D / UpdateSubresource / a STAGING copy.  The
 * renderer hashes what it is given and looks the key up, so it never needs file names, and a layout
 * the converter did not model costs a miss (the renderer then encodes on the fly), never a wrong
 * picture.
 *
 * Targets keep the meaning of the source:
 *   BC1, BC2, BC3, BC7 (LDR colour, UNORM or sRGB views)  -> ASTC 6x6 LDR (sRGB textures encoded
 *                                                             with the sRGB error metric)
 *   BC4 UNORM / SNORM (one channel)                         -> EAC R11 UNORM / SNORM
 *   BC5 UNORM / SNORM (two channels: normal maps)           -> EAC RG11 UNORM / SNORM
 *   BC6H UF16 (HDR cubemaps)                                -> ASTC 4x4 HDR (the same 8 bpp)
 * ASTC has no signed formats, so a signed BC4/BC5 in ASTC would need shader changes; EAC R11/RG11 is
 * the compressed signed one/two-channel format of mobile GPUs at exactly BC4/BC5's rate.
 *
 * File layout (little endian): Header (128 bytes), the target blocks of every entry, then the index
 * (entry_count Entry records sorted by hash, src, width, height). */
#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace prey_texcache {

constexpr char MAGIC[8] = {'P', 'R', 'E', 'Y', 'T', 'X', 'C', '1'};
constexpr uint32_t VERSION = 2;
constexpr const char* FOLDER = "prey-texture-cache";   /* inside PORT_TEXTURE_CACHE_ROOT */
constexpr const char* SUFFIX = ".ptc";

/* Block classes of the source (sRGB does not change BC blocks; signedness does). */
enum Src : uint8_t {
    SRC_NONE = 0, SRC_BC1 = 1, SRC_BC2 = 2, SRC_BC3 = 3, SRC_BC4U = 4, SRC_BC4S = 5, SRC_BC5U = 6, SRC_BC5S = 7,
    SRC_BC6U = 8, SRC_BC6S = 9, SRC_BC7 = 10
};
/* Formats of the cache. */
enum Dst : uint8_t {
    DST_NONE = 0, DST_ASTC6 = 1, DST_EAC_R11 = 2, DST_EAC_R11S = 3, DST_EAC_RG11 = 4, DST_EAC_RG11S = 5, DST_ASTC4_HDR = 6
};

inline Src src_of_dxgi(uint32_t dxgi) {
    switch (dxgi) {
    case 70: case 71: case 72: return SRC_BC1;
    case 73: case 74: case 75: return SRC_BC2;
    case 76: case 77: case 78: return SRC_BC3;
    case 79: case 80: return SRC_BC4U;
    case 81: return SRC_BC4S;
    case 82: case 83: return SRC_BC5U;
    case 84: return SRC_BC5S;
    case 94: case 95: return SRC_BC6U;
    case 96: return SRC_BC6S;
    case 97: case 98: case 99: return SRC_BC7;
    default: return SRC_NONE;
    }
}
inline Dst dst_of(Src s) {
    switch (s) {
    case SRC_BC1: case SRC_BC2: case SRC_BC3: case SRC_BC7: return DST_ASTC6;
    case SRC_BC4U: return DST_EAC_R11;
    case SRC_BC4S: return DST_EAC_R11S;
    case SRC_BC5U: return DST_EAC_RG11;
    case SRC_BC5S: return DST_EAC_RG11S;
    case SRC_BC6U: return DST_ASTC4_HDR;
    default: return DST_NONE;   /* BC6H SF16: ASTC HDR cannot hold negative values */
    }
}
constexpr uint32_t ALL_SOURCES = 0x7feu;   /* SRC_BC1 .. SRC_BC7 */
inline uint32_t src_block_bytes(Src s) { return s == SRC_BC1 || s == SRC_BC4U || s == SRC_BC4S ? 8u : 16u; }
inline uint32_t dst_block_edge(Dst d) { return d == DST_ASTC6 ? 6u : 4u; }
inline uint32_t dst_block_bytes(Dst d) { return d == DST_EAC_R11 || d == DST_EAC_R11S ? 8u : 16u; }
inline uint64_t src_bytes(Src s, uint32_t w, uint32_t h) {
    return uint64_t((w + 3) / 4) * ((h + 3) / 4) * src_block_bytes(s);
}
inline uint64_t dst_bytes(Dst d, uint32_t w, uint32_t h) {
    const uint32_t e = dst_block_edge(d);
    return uint64_t((w + e - 1) / e) * ((h + e - 1) / e) * dst_block_bytes(d);
}
inline const char* dst_name(Dst d) {
    switch (d) {
    case DST_ASTC6: return "ASTC_6x6";
    case DST_EAC_R11: return "EAC_R11";
    case DST_EAC_R11S: return "EAC_R11_SNORM";
    case DST_EAC_RG11: return "EAC_RG11";
    case DST_EAC_RG11S: return "EAC_RG11_SNORM";
    case DST_ASTC4_HDR: return "ASTC_4x4_HDR";
    default: return "none";
    }
}
inline const char* src_name(Src s) {
    static const char* const names[] = {"none", "BC1", "BC2", "BC3", "BC4", "BC4_SNORM", "BC5", "BC5_SNORM", "BC6H_UF16", "BC6H_SF16", "BC7"};
    return s <= SRC_BC7 ? names[s] : "?";
}

#pragma pack(push, 1)
struct Header {
    char magic[8];
    uint32_t version;
    uint32_t header_bytes;      /* sizeof(Header) */
    uint32_t entry_bytes;       /* sizeof(Entry) */
    uint32_t entry_count;
    uint64_t index_offset;
    uint64_t data_offset;
    uint64_t file_bytes;
    /* The source PAK this file was made from: its size, modification time (seconds) and the
     * SHA-256 of its central directory and end record as stored (they change with any repack). */
    uint64_t source_size;
    int64_t source_mtime;
    uint8_t source_digest[32];
    uint32_t skip_mips;         /* top mips of streamed textures left out (CryEngine r_TexturesStreamingSkipMips) */
    uint32_t textures;          /* textures of the PAK that went into the file */
    uint64_t index_check;       /* XXH64 of the index */
    uint32_t src_mask;          /* source classes converted (1 << Src): a selective conversion leaves the others out */
    uint8_t reserved[12];
};
struct Entry {
    uint64_t hash;              /* XXH64 of the source blocks */
    uint32_t src_bytes;
    uint16_t width, height;     /* of the subresource */
    uint8_t src, dst;
    uint16_t reserved;
    uint32_t dst_check;         /* low half of XXH64 of the target blocks */
    uint64_t offset;            /* of the target blocks, from the start of the file */
};
#pragma pack(pop)
static_assert(sizeof(Header) == 128, "header layout");
static_assert(sizeof(Entry) == 32, "entry layout");

inline bool entry_less(const Entry& a, const Entry& b) {
    if (a.hash != b.hash) return a.hash < b.hash;
    if (a.src != b.src) return a.src < b.src;
    if (a.width != b.width) return a.width < b.width;
    return a.height < b.height;
}

/* ------------------------------------------------------------------ XXH64 (Yann Collet's spec) */
namespace xxh {
constexpr uint64_t P1 = 0x9E3779B185EBCA87ull, P2 = 0xC2B2AE3D27D4EB4Full, P3 = 0x165667B19E3779F9ull,
                   P4 = 0x85EBCA77C2B2AE63ull, P5 = 0x27D4EB2F165667C5ull;
inline uint64_t rotl(uint64_t x, int r) { return (x << r) | (x >> (64 - r)); }
inline uint64_t read64(const uint8_t* p) { uint64_t v; std::memcpy(&v, p, 8); return v; }
inline uint32_t read32(const uint8_t* p) { uint32_t v; std::memcpy(&v, p, 4); return v; }
inline uint64_t xround(uint64_t acc, uint64_t input) { acc += input * P2; acc = rotl(acc, 31); return acc * P1; }
inline uint64_t merge(uint64_t acc, uint64_t v) { acc ^= xround(0, v); return acc * P1 + P4; }
inline uint64_t avalanche(uint64_t h) {
    h ^= h >> 33; h *= P2; h ^= h >> 29; h *= P3; h ^= h >> 32;
    return h;
}
}  // namespace xxh

inline uint64_t xxh64(const void* data, size_t len, uint64_t seed = 0) {
    using namespace xxh;
    const uint8_t* p = static_cast<const uint8_t*>(data);
    const uint8_t* const end = p + len;
    uint64_t h;
    if (len >= 32) {
        uint64_t v1 = seed + P1 + P2, v2 = seed + P2, v3 = seed, v4 = seed - P1;
        const uint8_t* const limit = end - 32;
        do {
            v1 = xround(v1, read64(p)); v2 = xround(v2, read64(p + 8));
            v3 = xround(v3, read64(p + 16)); v4 = xround(v4, read64(p + 24));
            p += 32;
        } while (p <= limit);
        h = rotl(v1, 1) + rotl(v2, 7) + rotl(v3, 12) + rotl(v4, 18);
        h = merge(h, v1); h = merge(h, v2); h = merge(h, v3); h = merge(h, v4);
    } else {
        h = seed + P5;
    }
    h += uint64_t(len);
    while (p + 8 <= end) { h ^= xround(0, read64(p)); h = rotl(h, 27) * P1 + P4; p += 8; }
    if (p + 4 <= end) { h ^= uint64_t(read32(p)) * P1; h = rotl(h, 23) * P2 + P3; p += 4; }
    while (p < end) { h ^= uint64_t(*p) * P5; h = rotl(h, 11) * P1; ++p; }
    return avalanche(h);
}

/* Index records are exactly one XXH64 stripe. Read in bounded chunks, including on
 * launcher scans of a large PAK. Check offsets before any seek or mapping access. */
template<class Read>
const char* validate_index(const Header& h, uint64_t length, Read read) {
    if (std::memcmp(h.magic, MAGIC, 8) || h.version != VERSION ||
        h.header_bytes != sizeof(Header) || h.entry_bytes != sizeof(Entry)) return "invalid cache header";
    const uint64_t bytes = uint64_t(h.entry_count) * sizeof(Entry);
    if (h.file_bytes != length || h.data_offset != sizeof(Header) || h.index_offset < h.data_offset ||
        h.index_offset > length || length - h.index_offset != bytes) return "invalid index bounds";
    using namespace xxh;
    uint64_t v1 = P1 + P2, v2 = P2, v3 = 0, v4 = 0 - P1;
    Entry chunk[512];
    bool bad_entry = false;
    for (uint64_t pos = h.index_offset; pos < length;) {
        const size_t n = length - pos < sizeof chunk ? size_t(length - pos) : sizeof chunk;
        if (!read(pos, chunk, n)) return "index read failed";
        for (size_t j = 0; j < n / sizeof(Entry); ++j) {
            const Entry& e = chunk[j];
            const auto* p = reinterpret_cast<const uint8_t*>(&e);
            v1 = xround(v1, read64(p)); v2 = xround(v2, read64(p + 8));
            v3 = xround(v3, read64(p + 16)); v4 = xround(v4, read64(p + 24));
            bad_entry |= e.offset < h.data_offset || e.offset > h.index_offset ||
                dst_bytes(Dst(e.dst), e.width, e.height) > h.index_offset - e.offset ||
                !e.width || !e.height || !e.dst || dst_of(Src(e.src)) != e.dst ||
                src_bytes(Src(e.src), e.width, e.height) != e.src_bytes;
        }
        pos += n;
    }
    uint64_t hash = P5;
    if (bytes) {
        hash = rotl(v1, 1) + rotl(v2, 7) + rotl(v3, 12) + rotl(v4, 18);
        hash = merge(merge(merge(merge(hash, v1), v2), v3), v4);
    }
    if (avalanche(hash + bytes) != h.index_check) return "index XXH64 mismatch";
    return bad_entry ? "invalid cache entry" : nullptr;
}

}  // namespace prey_texcache
