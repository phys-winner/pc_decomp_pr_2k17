#include "texcache.h"
#include <dirent.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <memory>
#include <mutex>
#include <string>
#include <vector>
#include "bc_upload.h"
#include "d3d.h"
#include "device.h"
#include "rdvk.h"
#include "encode.h"
#include "texcache_format.h"

namespace rdvk {
namespace {
using namespace prey_texcache;

enum Decode : uint8_t { DEC_NONE, DEC_RGBA8, DEC_R8, DEC_R8S, DEC_RG8, DEC_RG8S, DEC_RGB9E5, DEC_RGBA16F };

std::array<BcRoute, 128> routes, atlas_routes;
std::atomic<uint64_t> atlas_bytes{0};
constexpr uint64_t ATLAS_LIMIT = 64ull << 20;
bool routes_ready = false;

/* ------------------------------------------------------------------ cache files */
struct CacheFile { const uint8_t* map = nullptr; size_t size = 0; std::string name; };
struct Ref { Entry e; uint32_t file; };
std::vector<CacheFile> files;
uint32_t cache_skip = 0;   /* top mips the cache files leave out (the smallest of them) */
std::vector<Ref> index_;

struct Counters {
    std::atomic<uint64_t> hits{0}, misses{0}, partial{0}, refused{0}, bad{0}, hit_bytes{0}, miss_ms_x10{0}, decoded{0};
    std::atomic<uint64_t> miss_src[16] = {};
};
Counters counters;
std::atomic<uint64_t> reported{0};

const char* vk_name(VkFormat f) {
    switch (int(f)) {
    case VK_FORMAT_ASTC_6x6_UNORM_BLOCK: return "ASTC_6x6_UNORM";
    case VK_FORMAT_EAC_R11_UNORM_BLOCK: return "EAC_R11_UNORM";
    case VK_FORMAT_EAC_R11_SNORM_BLOCK: return "EAC_R11_SNORM";
    case VK_FORMAT_EAC_R11G11_UNORM_BLOCK: return "EAC_R11G11_UNORM";
    case VK_FORMAT_EAC_R11G11_SNORM_BLOCK: return "EAC_R11G11_SNORM";
    case 1000066000: return "ASTC_4x4_SFLOAT";
    case VK_FORMAT_R8G8B8A8_UNORM: return "R8G8B8A8_UNORM";
    case VK_FORMAT_R8_UNORM: return "R8_UNORM";
    case VK_FORMAT_R8_SNORM: return "R8_SNORM";
    case VK_FORMAT_R8G8_UNORM: return "R8G8_UNORM";
    case VK_FORMAT_R8G8_SNORM: return "R8G8_SNORM";
    case VK_FORMAT_E5B9G9R9_UFLOAT_PACK32: return "E5B9G9R9_UFLOAT";
    case VK_FORMAT_R16G16B16A16_SFLOAT: return "R16G16B16A16_SFLOAT";
    default: return "?";
    }
}

/* Sampled with linear filtering and copied (pool textures move mips between images). */
bool usable(VkFormat f) {
    if (f == VK_FORMAT_UNDEFINED) return false;
    VkFormatProperties p{};
    vk.vkGetPhysicalDeviceFormatProperties(gpu.physical, f, &p);
    constexpr VkFormatFeatureFlags need = VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT |
                                          VK_FORMAT_FEATURE_TRANSFER_SRC_BIT | VK_FORMAT_FEATURE_TRANSFER_DST_BIT;
    return (p.optimalTilingFeatures & need) == need;
}

Format storage(uint32_t block, uint32_t bytes) {
    Format f;
    f.block = block; f.bytes = bytes; f.compressed = block > 1;
    return f;
}

bool colour(uint32_t dxgi) { return (dxgi >= 70 && dxgi <= 78) || (dxgi >= 97 && dxgi <= 99); }
bool srgb_family(uint32_t dxgi) { return colour(dxgi); }

void route(uint32_t dxgi, bool prefer_cache) {
    BcRoute& r = routes[dxgi];
    const Format& f = format(dxgi);
    /* the original: its image format and, for sRGB-capable formats, the sRGB view */
    const VkFormat srgb_view = dxgi <= 72 ? VK_FORMAT_BC1_RGBA_SRGB_BLOCK : dxgi <= 75 ? VK_FORMAT_BC2_SRGB_BLOCK : dxgi <= 78 ? VK_FORMAT_BC3_SRGB_BLOCK
                             : VK_FORMAT_BC7_SRGB_BLOCK;
    const bool native = gpu.caps.bc || (usable(f.image) && (f.view == f.image || usable(f.view)) &&
                                        (!srgb_family(dxgi) || f.typeless == false || usable(srgb_view)));
    if (native && !prefer_cache) {
        r.xlat = XLAT_NONE;
        r.image = f.image; r.unorm = f.view; r.srgb = f.view;
        r.storage = f;
        return;
    }
    const Src src = src_of_dxgi(dxgi);
    const Dst dst = dst_of(src);
    VkFormat image = VK_FORMAT_UNDEFINED, unorm = VK_FORMAT_UNDEFINED, srgb = VK_FORMAT_UNDEFINED;
    switch (dst) {
    case DST_ASTC6: image = unorm = VK_FORMAT_ASTC_6x6_UNORM_BLOCK; srgb = VK_FORMAT_ASTC_6x6_SRGB_BLOCK; break;
    case DST_EAC_R11: image = unorm = srgb = VK_FORMAT_EAC_R11_UNORM_BLOCK; break;
    case DST_EAC_R11S: image = unorm = srgb = VK_FORMAT_EAC_R11_SNORM_BLOCK; break;
    case DST_EAC_RG11: image = unorm = srgb = VK_FORMAT_EAC_R11G11_UNORM_BLOCK; break;
    case DST_EAC_RG11S: image = unorm = srgb = VK_FORMAT_EAC_R11G11_SNORM_BLOCK; break;
    case DST_ASTC4_HDR: if (gpu.caps.astc_hdr) image = unorm = srgb = VkFormat(1000066000); break;   /* ASTC_4x4_SFLOAT */
    default: break;
    }
    if (image != VK_FORMAT_UNDEFINED && usable(image) && (srgb == image || usable(srgb))) {
        r.xlat = XLAT_CACHE;
        r.image = image; r.unorm = unorm; r.srgb = srgb;
        r.storage = storage(dst_block_edge(dst), dst_block_bytes(dst));
        r.target = dst;
        return;
    }
    /* decode on the CPU */
    struct Option { Decode kind; VkFormat image, srgb; uint32_t bytes; };
    std::vector<Option> options;
    if (colour(dxgi)) options.push_back({DEC_RGBA8, VK_FORMAT_R8G8B8A8_UNORM, VK_FORMAT_R8G8B8A8_SRGB, 4});
    else if (src == SRC_BC4U) options.push_back({DEC_R8, VK_FORMAT_R8_UNORM, VK_FORMAT_R8_UNORM, 1});
    else if (src == SRC_BC4S) options.push_back({DEC_R8S, VK_FORMAT_R8_SNORM, VK_FORMAT_R8_SNORM, 1});
    else if (src == SRC_BC5U) options.push_back({DEC_RG8, VK_FORMAT_R8G8_UNORM, VK_FORMAT_R8G8_UNORM, 2});
    else if (src == SRC_BC5S) options.push_back({DEC_RG8S, VK_FORMAT_R8G8_SNORM, VK_FORMAT_R8G8_SNORM, 2});
    else if (src == SRC_BC6U) {
        options.push_back({DEC_RGB9E5, VK_FORMAT_E5B9G9R9_UFLOAT_PACK32, VK_FORMAT_E5B9G9R9_UFLOAT_PACK32, 4});
        options.push_back({DEC_RGBA16F, VK_FORMAT_R16G16B16A16_SFLOAT, VK_FORMAT_R16G16B16A16_SFLOAT, 8});
    } else if (src == SRC_BC6S) options.push_back({DEC_RGBA16F, VK_FORMAT_R16G16B16A16_SFLOAT, VK_FORMAT_R16G16B16A16_SFLOAT, 8});
    for (const Option& o : options) {
        if (!usable(o.image) || !usable(o.srgb)) continue;
        r.xlat = XLAT_DECODE;
        r.image = o.image; r.unorm = o.image; r.srgb = o.srgb;
        r.storage = storage(1, o.bytes);
        r.target = o.kind;
        return;
    }
    r.xlat = XLAT_NONE;
    r.image = VK_FORMAT_UNDEFINED;
}

std::string env(const char* name) { const char* v = getenv(name); return v ? v : ""; }

void load_cache() {
    std::string root = env("PORT_TEXTURE_CACHE_ROOT");
    const std::string active = env("PREY_ACTIVE_GAME_ROOT");
    const std::string game = active.empty() ? env("PORT_PART_GAME") : active;
    if (root.empty()) root = game;
    if (root.empty()) { log("RDVK_TEXCACHE no cache folder (PORT_TEXTURE_CACHE_ROOT and PORT_PART_GAME unset)"); return; }
    const std::string folder = root + "/" + FOLDER;
    DIR* dir = opendir(folder.c_str());
    if (!dir) { log("RDVK_TEXCACHE none at %s", folder.c_str()); return; }
    uint64_t bytes = 0;
    unsigned stale = 0, broken = 0;
    uint32_t skip = UINT32_MAX;
    using ArchiveStat = int (*)(const char*, struct stat*);
    auto archive_stat = reinterpret_cast<ArchiveStat>(dlsym(RTLD_DEFAULT, "fp_data_stat"));
    while (dirent* d = readdir(dir)) {
        const std::string name = d->d_name;
        if (name.size() <= 4 || name.compare(name.size() - 4, 4, SUFFIX) != 0) continue;
        const std::string path = folder + "/" + name;
        const int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC);
        if (fd < 0) continue;
        struct stat st;
        Header h{};
        const char* reason = "unreadable header";
        if (!fstat(fd, &st) && pread(fd, &h, sizeof h, 0) == ssize_t(sizeof h))
            reason = validate_index(h, st.st_size, [&](uint64_t pos, Entry* out, size_t n) {
                return pread(fd, out, n, pos) == ssize_t(n);
            });
        if (reason) { log("RDVK_TEXCACHE broken %s: %s", name.c_str(), reason); close(fd); ++broken; continue; }
        /* the PAK it was made from must be unchanged (size and time; the launcher also checks its directory) */
        std::string rel = name.substr(0, name.size() - 4);
        for (size_t at; (at = rel.find("__")) != std::string::npos;) rel.replace(at, 2, "/");
        struct stat source;
        if (!game.empty() && ((stat((game + "/" + rel).c_str(), &source) && !(archive_stat && archive_stat(rel.c_str(), &source))) || uint64_t(source.st_size) != h.source_size ||
                              int64_t(source.st_mtime) != h.source_mtime)) {
            close(fd); ++stale;
            log("RDVK_TEXCACHE stale %s (its PAK changed)", name.c_str());
            continue;
        }
        void* map = mmap(nullptr, size_t(st.st_size), PROT_READ, MAP_SHARED, fd, 0);
        close(fd);
        if (map == MAP_FAILED) { log("RDVK_TEXCACHE broken %s: mmap failed", name.c_str()); ++broken; continue; }
        const auto* entries = reinterpret_cast<const Entry*>(static_cast<const uint8_t*>(map) + h.index_offset);
        const uint32_t id = uint32_t(files.size());
        files.push_back({static_cast<const uint8_t*>(map), size_t(st.st_size), name});
        index_.reserve(index_.size() + h.entry_count);
        for (uint32_t i = 0; i < h.entry_count; ++i) {
            const Entry& e = entries[i];
            index_.push_back({e, id});
        }
        bytes += uint64_t(st.st_size);
        skip = std::min(skip, h.skip_mips);
    }
    closedir(dir);
    std::stable_sort(index_.begin(), index_.end(), [](const Ref& a, const Ref& b) { return entry_less(a.e, b.e); });
    cache_skip = files.empty() ? 0 : skip;
    log("RDVK_TEXCACHE files=%zu entries=%zu bytes=%llu stale=%u broken=%u skip_mips=%u folder=%s", files.size(), index_.size(),
        (unsigned long long)bytes, stale, broken, cache_skip, folder.c_str());
}

const Ref* lookup(uint64_t hash, Src src, uint32_t w, uint32_t h) {
    Entry key{};
    key.hash = hash; key.src = src; key.width = uint16_t(w); key.height = uint16_t(h);
    auto it = std::lower_bound(index_.begin(), index_.end(), key, [](const Ref& a, const Entry& b) { return entry_less(a.e, b); });
    if (it == index_.end() || it->e.hash != hash || it->e.src != src || it->e.width != w || it->e.height != h) return nullptr;
    return &*it;
}

/* ------------------------------------------------------------------ decoding */
uint32_t rgb9e5(float r, float g, float b) {
    constexpr float max = 65408.f;   /* (2^9 - 1) / 2^9 * 2^(31 - 15) */
    auto clampf = [](float v) { return v > 0.f ? (v < max ? v : max) : 0.f; };
    const float rc = clampf(r), gc = clampf(g), bc = clampf(b);
    const float m = std::max(rc, std::max(gc, bc));
    int exp_p = std::max(-16, int(std::floor(std::log2(std::max(m, 1e-30f))))) + 1 + 15;
    int max_s = int(std::floor(m / std::ldexp(1.f, exp_p - 15 - 9) + 0.5f));
    const int e = max_s == 512 ? exp_p + 1 : exp_p;
    const float scale = std::ldexp(1.f, e - 15 - 9);
    const uint32_t rs = uint32_t(std::floor(rc / scale + 0.5f)), gs = uint32_t(std::floor(gc / scale + 0.5f)), bs = uint32_t(std::floor(bc / scale + 0.5f));
    return std::min(rs, 511u) | std::min(gs, 511u) << 9 | std::min(bs, 511u) << 18 | uint32_t(std::max(0, std::min(e, 31))) << 27;
}

/* w x h texels (block-aligned region) -> tight pixels of the decode format */
void decode_region(Decode kind, Src src, const uint8_t* blocks, size_t pitch, uint32_t w, uint32_t h, uint8_t* dst) {
    const uint32_t px = kind == DEC_RGBA8 || kind == DEC_RGB9E5 ? 4 : kind == DEC_RGBA16F ? 8 : (kind == DEC_RG8 || kind == DEC_RG8S) ? 2 : 1;
    const uint32_t bb = src_block_bytes(src);
    for (uint32_t by = 0; by < (h + 3) / 4; ++by)
        for (uint32_t bx = 0; bx < (w + 3) / 4; ++bx) {
            const uint8_t* b = blocks + size_t(by) * pitch + size_t(bx) * bb;
            uint8_t tex[16][8];
            if (kind == DEC_RGBA8) {
                uint8_t rgba[16][4];
                prey_texenc::decode_colour(src, b, rgba);
                for (int i = 0; i < 16; ++i) memcpy(tex[i], rgba[i], 4);
            } else if (kind == DEC_RGB9E5 || kind == DEC_RGBA16F) {
                if (kind == DEC_RGBA16F) {
                    uint16_t half[16][4];
                    prey_texenc::decode_bc6h(b, src == SRC_BC6S, half);
                    for (int i = 0; i < 16; ++i) memcpy(tex[i], half[i], 8);
                } else {
                    float rgb[16][3];
                    bcdec_bc6h_float(b, rgb, 12, src == SRC_BC6S);
                    for (int i = 0; i < 16; ++i) { const uint32_t v = rgb9e5(rgb[i][0], rgb[i][1], rgb[i][2]); memcpy(tex[i], &v, 4); }
                }
            } else {
                const int channels = (kind == DEC_RG8 || kind == DEC_RG8S) ? 2 : 1;
                const bool sgn = kind == DEC_R8S || kind == DEC_RG8S;
                for (int c = 0; c < channels; ++c) {
                    float v[16];
                    prey_eac::bc4_channel(b + 8 * c, sgn, v);
                    for (int i = 0; i < 16; ++i)
                        tex[i][c] = sgn ? uint8_t(int8_t(std::lround(v[i]))) : uint8_t(std::lround(v[i]));
                }
            }
            for (uint32_t y = 0; y < 4 && by * 4 + y < h; ++y)
                for (uint32_t i = 0; i < 4 && bx * 4 + i < w; ++i)   /* a texel has 8 bytes in `tex`, px in the image */
                    memcpy(dst + (size_t(by * 4 + y) * w + bx * 4 + i) * px, tex[y * 4 + i], px);
        }
}

thread_local std::unique_ptr<prey_texenc::Encoder> encoder;
thread_local std::vector<uint8_t> packed;

void report(bool force) {
    const uint64_t n = counters.hits + counters.misses + counters.decoded;
    uint64_t last = reported.load();
    if (!force && (n < 64 || n < last * 2)) return;
    if (!reported.compare_exchange_strong(last, n)) return;
    log("RDVK_TEXCACHE uploads=%llu hits=%llu hit_mb=%.1f misses=%llu (bc1=%llu bc2=%llu bc3=%llu bc4=%llu bc5=%llu bc5s=%llu bc6h=%llu bc7=%llu) "
        "miss_ms=%.1f decoded=%llu partial=%llu refused=%llu bad=%llu",
        (unsigned long long)n, (unsigned long long)counters.hits, double(counters.hit_bytes) / 1048576.0, (unsigned long long)counters.misses,
        (unsigned long long)counters.miss_src[SRC_BC1], (unsigned long long)counters.miss_src[SRC_BC2], (unsigned long long)counters.miss_src[SRC_BC3],
        (unsigned long long)(counters.miss_src[SRC_BC4U] + counters.miss_src[SRC_BC4S]), (unsigned long long)counters.miss_src[SRC_BC5U],
        (unsigned long long)counters.miss_src[SRC_BC5S], (unsigned long long)counters.miss_src[SRC_BC6U], (unsigned long long)counters.miss_src[SRC_BC7],
        double(counters.miss_ms_x10) / 10.0, (unsigned long long)counters.decoded, (unsigned long long)counters.partial,
        (unsigned long long)counters.refused, (unsigned long long)counters.bad);
}
}  // namespace

void texcache_init() {
    // PanVK advertises BC on the G615, but its BC6H cube arrays and streamed BC
    // mip chains require much more backing than the hardware cache formats.
    const bool compact = gpu.caps.driver_id == VK_DRIVER_ID_MESA_PANVK &&
                         gpu.caps.device_id == 0xb8a31030 && host->budget && host->budget->constrained;
    if (compact) load_cache();
    gpu.caps.compact_bc_cache = compact && !index_.empty();
    for (uint32_t dxgi = 0; dxgi < routes.size(); ++dxgi)
        if (is_bc(dxgi)) {
            const bool probe_or_channel = (dxgi >= 79 && dxgi <= 84) || (dxgi >= 94 && dxgi <= 96);
            route(dxgi, gpu.caps.compact_bc_cache && probe_or_channel);
            BcRoute& a = atlas_routes[dxgi] = routes[dxgi];
            if (a.xlat == XLAT_CACHE && a.target == DST_ASTC6 && usable(VK_FORMAT_R8G8B8A8_UNORM) && usable(VK_FORMAT_R8G8B8A8_SRGB)) {
                a.xlat = XLAT_DECODE;
                a.image = a.unorm = VK_FORMAT_R8G8B8A8_UNORM; a.srgb = VK_FORMAT_R8G8B8A8_SRGB;
                a.storage = storage(1, 4);
                a.target = DEC_RGBA8;
            }
        }
    routes_ready = true;
    bool any = false;
    for (uint32_t dxgi = 0; dxgi < routes.size(); ++dxgi) {
        if (!is_bc(dxgi)) continue;
        const BcRoute& r = routes[dxgi];
        any |= r.xlat == XLAT_CACHE;
        log("RDVK_TEXCACHE format dxgi=%u %s path=%s image=%s", dxgi, src_name(src_of_dxgi(dxgi)),
            r.xlat == XLAT_NONE ? (r.image ? "original" : "UNSUPPORTED") : r.xlat == XLAT_CACHE ? "cache" : "cpu-decode",
            r.xlat == XLAT_NONE ? "BC" : vk_name(r.image));
    }
    if (any && !compact) load_cache();
    /* The engine loads textures of the cached formats without the top mips the cache leaves out, and only
     * those textures (the runtime's prey_texture_skip_mips); originals and every other format keep the
     * game's own texture setting. */
    uint32_t classes = 0;
    for (uint32_t dxgi = 0; dxgi < routes.size(); ++dxgi)
        if (is_bc(dxgi) && routes[dxgi].xlat == XLAT_CACHE) classes |= 1u << src_of_dxgi(dxgi);
    if (host && host->texture_limits) host->texture_limits(cache_skip ? classes : 0, cache_skip);
    log("RDVK_TEXCACHE limits classes=0x%x skip_mips=%u (textures of these formats load without that many top mips)",
        cache_skip ? classes : 0, cache_skip);
}

const BcRoute& bc_route(uint32_t dxgi, bool atlas) {
    static const BcRoute none;
    if (dxgi >= routes.size() || !routes_ready || !is_bc(dxgi)) return none;
    return atlas ? atlas_routes[dxgi] : routes[dxgi];
}

const Format& bc_storage(uint32_t dxgi, bool atlas) { return bc_route(dxgi, atlas).storage; }

bool atlas_shape(uint32_t dxgi, uint32_t w, uint32_t h, uint32_t mips, uint32_t layers, bool default_usage, uint32_t bind, bool has_data) {
    return !has_data && default_usage && !(bind & (d3d::BIND_RENDER_TARGET | d3d::BIND_DEPTH_STENCIL | d3d::BIND_UNORDERED_ACCESS)) && mips == 1 && layers == 1 && w >= 1024 && h >= 1024 &&
           bc_route(dxgi).xlat == XLAT_CACHE && bc_route(dxgi, true).xlat == XLAT_DECODE;
}

bool atlas_reserve(uint32_t dxgi, uint32_t w, uint32_t h) {
    const uint64_t bytes = uint64_t(w) * h * 4, total = atlas_bytes.fetch_add(bytes) + bytes;
    const bool fits = total <= ATLAS_LIMIT;
    if (!fits) atlas_bytes -= bytes;
    log("RDVK_TEXCACHE atlas %ux%u dxgi=%u image=%s kb=%llu all_kb=%llu", w, h, dxgi, fits ? "R8G8B8A8" : "ASTC_6x6 (limit reached)",
        (unsigned long long)(fits ? bytes >> 10 : 0), (unsigned long long)((fits ? total : total - bytes) >> 10));
    return fits;
}

void atlas_release(uint32_t w, uint32_t h) { atlas_bytes -= uint64_t(w) * h * 4; }

size_t translated_bytes(uint32_t dxgi, uint32_t w, uint32_t h) {
    const BcRoute& r = bc_route(dxgi);
    return size_t((w + r.storage.block - 1) / r.storage.block) * ((h + r.storage.block - 1) / r.storage.block) * r.storage.bytes;
}

bool translate(uint32_t dxgi, const uint8_t* src, size_t pitch, uint32_t x, uint32_t y, uint32_t w, uint32_t h,
               uint32_t full_w, uint32_t full_h, uint8_t* dst, bool atlas) {
    const BcRoute& r = bc_route(dxgi, atlas);
    const Src s = src_of_dxgi(dxgi);
    if (r.xlat == XLAT_DECODE) {
        decode_region(Decode(r.target), s, src, pitch, w, h, dst);
        ++counters.decoded;
        report(false);
        return true;
    }
    if (r.xlat != XLAT_CACHE) return false;
    const Dst d = Dst(r.target);
    const bool whole = x == 0 && y == 0 && w == full_w && h == full_h;
    if (d == DST_ASTC6 && (x % 12 || y % 12 || (w % 12 && x + w != full_w) || (h % 12 && y + h != full_h))) {
        /* 6x6 blocks do not line up with BC's 4x4 ones; the callers grow a tile to whole blocks of both (BcTiles) */
        if (++counters.refused <= 8) log("RDVK_TEXCACHE partial ASTC upload refused dxgi=%u at %u,%u %ux%u of %ux%u", dxgi, x, y, w, h, full_w, full_h);
        return false;
    }
    const uint32_t row = (w + 3) / 4 * src_block_bytes(s), rows = (h + 3) / 4;
    const uint8_t* tight = src;
    if (pitch != row) {
        packed.resize(size_t(row) * rows);
        for (uint32_t i = 0; i < rows; ++i) memcpy(packed.data() + size_t(i) * row, src + size_t(i) * pitch, row);
        tight = packed.data();
    }
    const size_t out_bytes = size_t(dst_bytes(d, w, h));
    if (whole && !index_.empty()) {
        const Ref* ref = lookup(xxh64(tight, size_t(row) * rows), s, w, h);
        if (ref && ref->e.dst == d) {
            const uint8_t* blocks = files[ref->file].map + ref->e.offset;
            if (uint32_t(xxh64(blocks, out_bytes)) == ref->e.dst_check) {
                memcpy(dst, blocks, out_bytes);
                ++counters.hits;
                counters.hit_bytes += out_bytes;
                report(false);
                return true;
            }
            ++counters.bad;
        }
    }
    if (!whole) ++counters.partial;
    /* a miss: encode here (astcenc's fastest preset) */
    const auto t0 = std::chrono::steady_clock::now();
    if (!encoder) encoder.reset(new prey_texenc::Encoder(ASTCENC_PRE_FASTEST));
    const bool srgb = dxgi == 72 || dxgi == 75 || dxgi == 78 || dxgi == 99;
    const bool ok = encoder->encode(s, srgb, tight, w, h, dst);
    const auto ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    if (host->playtest_work) host->playtest_work(RDVK_PT_TEX, uint64_t(ms * 1e6));
    ++counters.misses;
    ++counters.miss_src[s];
    counters.miss_ms_x10 += uint64_t(ms * 10.0);
    report(false);
    if (!ok) log("RDVK_TEXCACHE encode failed dxgi=%u %ux%u", dxgi, w, h);
    return ok;
}

bool six_texel_blocks(uint32_t dxgi) {
    const BcRoute& r = bc_route(dxgi);
    return r.xlat == XLAT_CACHE && r.target == DST_ASTC6;
}

void blank_blocks(uint32_t dxgi, uint32_t w, uint32_t h, uint8_t* dst) {
    const size_t end = translated_bytes(dxgi, w, h);
    const BcRoute& r = bc_route(dxgi);
    if (r.xlat != XLAT_CACHE || (r.target != DST_ASTC6 && r.target != DST_ASTC4_HDR)) { memset(dst, 0, end); return; }
    /* ASTC's constant colour block: RGBA as four 16-bit values; a zeroed BC1 block is opaque */
    uint8_t block[16] = {0xfc, 0xfd, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff};
    if (src_of_dxgi(dxgi) == SRC_BC1) block[14] = block[15] = 0xff;
    for (size_t at = 0; at < end; at += sizeof block) memcpy(dst + at, block, sizeof block);
}

TileUpload tile_upload(uint32_t dxgi, std::map<uint32_t, BcTiles>& tiles, BcTiles::Written& written, uint32_t sub, uint32_t full_w, uint32_t full_h,
                       const BcTiles::Region& tile, const uint8_t* blocks, size_t pitch, std::vector<uint8_t>& out) {
    TileUpload r;
    const uint32_t bytes = src_block_bytes(src_of_dxgi(dxgi));
    if (!pitch) pitch = size_t((tile.w + 3) / 4) * bytes;
    auto kept = tiles.find(sub);
    r.region = tile;
    if (tile.w == full_w && tile.h == full_h) {
        if (kept != tiles.end()) kept->second.put(tile, blocks, pitch);
    } else if (!BcTiles::aligned(tile, full_w, full_h)) {
        if (++counters.refused <= 8)
            log("RDVK_TEXCACHE tile refused dxgi=%u at %u,%u %ux%u of %ux%u: not on BC blocks", dxgi, tile.x, tile.y, tile.w, tile.h, full_w, full_h);
        r.refused = true;
        return r;
    } else {
        if (kept == tiles.end()) {
            kept = tiles.try_emplace(sub).first;
            kept->second.start(full_w, full_h, bytes);
            r.first = true;
            r.blank = !written.has(sub);
        }
        kept->second.put(tile, blocks, pitch);
        r.region = kept->second.grown(tile);
        kept->second.take(tile, r.region, out);
    }
    written.mark(sub);
    return r;
}

void note_tile(uint32_t dxgi, const BcTiles& tiles, const BcTiles::Region& tile, bool first, double ms) {
    static std::atomic<uint64_t> count{0}, atlases{0}, bytes{0}, us{0}, worst{0};
    if (first) { ++atlases; bytes += tiles.memory(); }
    const uint64_t n = ++count, now = uint64_t(ms * 1000.0);
    us += now;
    if (now > worst) worst = now;
    if (!first && (n & (n - 1))) return;
    log("RDVK_TEXCACHE tiles %ux%u dxgi=%u tile=%ux%u at %u,%u atlases=%llu kept_kb=%llu tiles=%llu encode_ms=%.1f worst_ms=%.1f",
        tiles.width, tiles.height, dxgi, tile.w, tile.h, tile.x, tile.y, (unsigned long long)atlases.load(), (unsigned long long)(bytes.load() >> 10),
        (unsigned long long)n, us.load() / 1000.0, worst.load() / 1000.0);
}

void texcache_frame() { report(false); }

}  // namespace rdvk
