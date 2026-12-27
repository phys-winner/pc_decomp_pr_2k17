/* Tiles of a BC atlas on a driver whose image is ASTC 6x6 (bc_tiles.h, texcache.cpp): the image is an array of ASTC
 * blocks here, read back with astcenc and compared with the BC blocks decoded directly. */
#include <cstddef>
#ifndef MAP_SHARED
#define MAP_SHARED 1
#endif
template <class Offset> static long long pread(int, void*, size_t, Offset) { return -1; }   /* no cache files here */
#include "../android/vulkan/lib/texcache.cpp"
#include <cstdio>
#include <cstdarg>
#include <random>
namespace rdvk {
void log(const char* f, ...) { va_list a; va_start(a, f); vprintf(f, a); va_end(a); puts(""); }
[[noreturn]] void stop(const char* f, ...) { puts(f); exit(2); }
}
void* dlsym(void*, const char*) { return nullptr; }
using namespace rdvk;
#define CHECK(x) do { if (!(x)) { printf("line %d: %s\n", __LINE__, #x); exit(1); } } while (0)

static void VKAPI_CALL properties(VkPhysicalDevice, VkFormat f, VkFormatProperties* p) {
    const bool bc = f >= VK_FORMAT_BC1_RGB_UNORM_BLOCK && f <= VK_FORMAT_BC7_SRGB_BLOCK;
    p->optimalTilingFeatures = bc ? 0 : ~0u;
}
struct Atlas {
    uint32_t dxgi, w, h, bytes;
    std::vector<uint8_t> image, reference;      /* ASTC blocks; BC blocks as the game has them */
    std::map<uint32_t, BcTiles> tiles; BcTiles::Written written; double ms = 0;
    uint32_t columns() const { return (w + 5) / 6; }
    Atlas(uint32_t f, uint32_t w_, uint32_t h_) : dxgi(f), w(w_), h(h_), bytes(src_block_bytes(src_of_dxgi(f))) {
        image.assign(translated_bytes(f, w, h), 0); reference.assign(size_t((w + 3) / 4) * ((h + 3) / 4) * bytes, 0);
    }
    void send(const BcTiles::Region& r, const uint8_t* blocks) {      /* what vkCmdCopyBufferToImage does */
        CHECK(!(r.x % 6) && !(r.y % 6) && (!(r.w % 6) || r.x + r.w == w) && (!(r.h % 6) || r.y + r.h == h));
        for (uint32_t row = 0, n = (r.w + 5) / 6; row < (r.h + 5) / 6; ++row)
            memcpy(&image[((r.y / 6 + row) * columns() + r.x / 6) * 16], blocks + size_t(row) * n * 16, n * 16);
    }
    bool upload(const BcTiles::Region& r, const std::vector<uint8_t>& src, size_t pitch) {   /* as Context::update_subresource */
        std::vector<uint8_t> grown, out(image.size());
        const TileUpload up = tile_upload(dxgi, tiles, written, 0, w, h, r, src.data(), pitch, grown);
        if (up.refused) return false;
        if (up.blank) { blank_blocks(dxgi, w, h, out.data()); send({0, 0, w, h}, out.data()); }
        const auto& g = up.region;
        const auto t0 = std::chrono::steady_clock::now();
        CHECK(translate(dxgi, grown.empty() ? src.data() : grown.data(), grown.empty() ? pitch : (g.w + 3) / 4 * bytes, g.x, g.y, g.w, g.h, w, h, out.data()));
        const double took = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count(); ms += took;
        if (!grown.empty()) note_tile(dxgi, tiles[0], r, up.first, took);
        send(g, out.data());
        for (uint32_t row = 0; row < (r.h + 3) / 4; ++row)
            memcpy(&reference[(size_t(r.y / 4 + row) * ((w + 3) / 4) + r.x / 4) * bytes], src.data() + row * pitch, size_t((r.w + 3) / 4) * bytes);
        return true;
    }
    std::vector<uint8_t> seen() const {
        astcenc_config c; astcenc_context* ctx;
        CHECK(!astcenc_config_init(ASTCENC_PRF_LDR, 6, 6, 1, ASTCENC_PRE_FASTEST, 0, &c) && !astcenc_context_alloc(&c, 1, &ctx, nullptr));
        std::vector<uint8_t> out(size_t(w) * h * 4); void* slice = out.data();
        astcenc_image i{w, h, 1, ASTCENC_TYPE_U8, &slice};
        const astcenc_swizzle s{ASTCENC_SWZ_R, ASTCENC_SWZ_G, ASTCENC_SWZ_B, ASTCENC_SWZ_A};
        CHECK(!astcenc_decompress_image(ctx, image.data(), image.size(), &i, &s, 0)); astcenc_context_free(ctx);
        return out;
    }
    std::vector<uint8_t> want() const {
        std::vector<uint8_t> out(size_t(w) * h * 4);
        decode_region(DEC_RGBA8, src_of_dxgi(dxgi), reference.data(), size_t((w + 3) / 4) * bytes, w, h, out.data());
        return out;
    }
};
static double error(const Atlas& a, BcTiles::Region r) {
    const auto x = a.seen(), y = a.want(); double sum = 0;
    for (uint32_t row = r.y; row < r.y + r.h; ++row) for (size_t i = (size_t(row) * a.w + r.x) * 4; i < (size_t(row) * a.w + r.x + r.w) * 4; ++i) sum += (x[i] - y[i]) * (x[i] - y[i]);
    return std::sqrt(sum / (double(r.w) * r.h * 4));
}
/* Smooth colours, different ones in each tile. */
static std::vector<uint8_t> picture(uint32_t w, uint32_t h, uint32_t bytes, uint32_t dxgi, size_t pitch, unsigned seed) {
    std::vector<uint8_t> out(pitch * ((h + 3) / 4), 0xee);
    std::mt19937 rnd(seed); const unsigned r = rnd() % 20, g = rnd() % 40, b = rnd() % 20;
    for (uint32_t y = 0; y < (h + 3) / 4; ++y) for (uint32_t x = 0; x < (w + 3) / 4; ++x) {
        uint8_t* p = &out[y * pitch + x * bytes]; memset(p, 0, bytes);
        if (dxgi >= 97) { p[0] = 0x40; p[1] = uint8_t(seed * 7); p[4] = uint8_t(x); continue; }   /* BC7 mode 6 */
        if (dxgi <= 75 && bytes == 16) memset(p, 0xcc, 8);      /* BC2: 4 bits of alpha a texel */
        else if (bytes == 16) { p[0] = 200; p[1] = 180; }
        uint8_t* c = p + bytes - 8;
        const unsigned c0 = (r + x / 8 % 10 + 2) << 11 | (g + y / 4 % 20 + 3) << 5 | (b + 2), c1 = (r + x / 8 % 10) << 11 | (g + y / 4 % 20) << 5 | b;
        c[0] = uint8_t(c0); c[1] = uint8_t(c0 >> 8); c[2] = uint8_t(c1); c[3] = uint8_t(c1 >> 8); c[4] = c[5] = c[6] = c[7] = uint8_t(0xe4);
    }
    return out;
}

int main() {
    static uint8_t host_bytes[sizeof(*host)] = {};
    host = reinterpret_cast<decltype(host)>(host_bytes);
    vk.vkGetPhysicalDeviceFormatProperties = properties;
    texcache_init();
    for (uint32_t dxgi : {70u, 71u, 72u, 73u, 74u, 75u, 76u, 77u, 78u, 97u, 98u, 99u}) CHECK(six_texel_blocks(dxgi));
    for (uint32_t dxgi : {80u, 83u, 95u, 28u}) CHECK(!six_texel_blocks(dxgi));

    for (uint32_t dxgi : {71u, 74u, 76u, 98u}) {
        Atlas a(dxgi, 1000, 500);                         /* neither side a multiple of 6 or 12 */
        CHECK(a.seen()[0] == 255 && a.seen()[1] == 0);    /* zeroed ASTC blocks: magenta */
        unsigned seed = 1; bool first = true;
        for (uint32_t y : {256u, 0u}) for (uint32_t x : {256u, 768u, 0u, 512u}) {
            const BcTiles::Region r{x, y, std::min(256u, a.w - x), std::min(256u, a.h - y)};
            const size_t pitch = (r.w + 3) / 4 * a.bytes + 48;
            CHECK(a.upload(r, picture(r.w, r.h, a.bytes, dxgi, pitch, seed++), pitch));
            const double tile = error(a, r);
            if (first) {
                const double rest = error(a, {520, 0, 480, 240}); const auto seen = a.seen();
                printf("dxgi %u first tile rms %.2f, rest %.2f\n", dxgi, tile, rest); CHECK(rest == 0 && !seen[0] && !seen[1] && !seen[2]);
                first = false;
            }
            CHECK(tile < 8);
        }
        /* The seams: every tile is still right after all its neighbours came. */
        const double all = error(a, {0, 0, a.w, a.h}), seam = error(a, {250, 0, 12, a.h});
        printf("dxgi %u all rms %.2f seam %.2f tiles 8 ms %.2f\n", dxgi, all, seam, a.ms); CHECK(all < 8 && seam < 10);
        /* The same content in one piece gives the same picture except for noise of the encoder. */
        Atlas whole(dxgi, a.w, a.h); CHECK(whole.upload({0, 0, a.w, a.h}, a.reference, size_t((a.w + 3) / 4) * a.bytes));
        CHECK(whole.tiles.empty() && whole.image == a.image);
        /* A tile after a whole upload leaves the rest of it: only the blocks at its edge change. */
        const std::vector<uint8_t> before = whole.image;
        const size_t pitch = 64 / 4 * whole.bytes;
        CHECK(whole.upload({128, 64, 64, 64}, picture(64, 64, whole.bytes, dxgi, pitch, 99), pitch));
        for (uint32_t row = 0; row < (whole.h + 5) / 6; ++row) for (uint32_t col = 0; col < whole.columns(); ++col)
            if (col < 20 || col >= 32 || row < 10 || row >= 22) CHECK(!memcmp(&before[(row * whole.columns() + col) * 16], &whole.image[(row * whole.columns() + col) * 16], 16));
        CHECK(error(whole, {128, 64, 64, 64}) < 8);
        /* Not on BC blocks: refused, the picture stays. */
        const auto kept = whole.image; CHECK(!whole.upload({2, 0, 64, 64}, a.reference, pitch) && !whole.upload({0, 0, 62, 64}, a.reference, pitch) && !whole.upload({960, 0, 64, 64}, a.reference, pitch) && whole.image == kept);
    }
    Atlas big(76, 2048, 2048);
    for (uint32_t i = 0; i < 64; ++i) { const size_t pitch = 1024; CHECK(big.upload({i % 8 * 256, i / 8 * 256, 256, 256}, picture(256, 256, 16, 76, pitch, i), pitch)); }
    printf("2048x2048 in 64 tiles: %.2f ms a tile, kept %zu KB\n", big.ms / 64, big.tiles[0].memory() >> 10); CHECK(error(big, {0, 0, 2048, 2048}) < 6);
    /* Every subresource has its own mark, from 64 on too: its first tile makes the rest black, once, and never what has content. */
    {
        std::map<uint32_t, BcTiles> tiles; BcTiles::Written written; std::vector<uint8_t> out, src(64 * 64);
        for (uint32_t sub : {0u, 63u, 64u, 71u, 200u}) {
            const auto up = tile_upload(76, tiles, written, sub, 128, 128, {64, 0, 64, 64}, src.data(), 256, out); CHECK(up.first && up.blank && written.has(sub));
            const auto next = tile_upload(76, tiles, written, sub, 128, 128, {0, 0, 64, 64}, src.data(), 256, out); CHECK(!next.first && !next.blank);
        }
        CHECK(!written.has(1) && !written.has(62) && !written.has(65) && !written.has(201) && !written.has(100000));
        out.clear(); CHECK(!tile_upload(76, tiles, written, 72, 64, 64, {0, 0, 64, 64}, src.data(), 256, out).blank && out.empty() && written.has(72));
        const auto after = tile_upload(76, tiles, written, 72, 64, 64, {0, 0, 32, 32}, src.data(), 256, out); CHECK(after.first && !after.blank);
    }
    /* Copies between images only on whole 6x6 blocks. */
    CHECK(BcTiles::on_six({0, 0, 2048, 2048}, 2048, 2048) && BcTiles::on_six({2040, 6, 8, 12}, 2048, 2048) && BcTiles::on_six({12, 12, 24, 24}, 2048, 2048));
    CHECK(!BcTiles::on_six({256, 256, 256, 256}, 2048, 2048) && !BcTiles::on_six({0, 0, 256, 256}, 2048, 2048) && !BcTiles::on_six({4, 0, 12, 12}, 2048, 2048) && !BcTiles::on_six({0, 0, 12, 8}, 2048, 2048));

    /* The terrain's atlas as it is made now: RGBA8, a tile goes up decoded and exact. */
    for (uint32_t dxgi : {71u, 74u, 76u, 98u}) {
        const BcRoute& r = bc_route(dxgi, true);
        CHECK(r.xlat == XLAT_DECODE && r.image == VK_FORMAT_R8G8B8A8_UNORM && r.srgb == VK_FORMAT_R8G8B8A8_SRGB && bc_storage(dxgi, true).block == 1 && bc_storage(dxgi, true).bytes == 4);
        const uint32_t bytes = src_block_bytes(src_of_dxgi(dxgi)); const size_t pitch = 64 * bytes + 32;
        const auto src = picture(256, 256, bytes, dxgi, pitch, 5); std::vector<uint8_t> out(256 * 256 * 4 + 1, 0x5a);
        const auto t0 = std::chrono::steady_clock::now();
        CHECK(translate(dxgi, src.data(), pitch, 256, 512, 256, 256, 2048, 2048, out.data(), true));
        printf("dxgi %u decoded tile ms %.2f\n", dxgi, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
        for (uint32_t y = 0; y < 256; ++y) for (uint32_t x = 0; x < 256; ++x) {
            uint8_t rgba[16][4]; prey_texenc::decode_colour(src_of_dxgi(dxgi), &src[y / 4 * pitch + x / 4 * bytes], rgba);
            CHECK(!memcmp(&out[(y * 256 + x) * 4], rgba[y % 4 * 4 + x % 4], 4));
        }
        CHECK(out.back() == 0x5a);
    }
    /* Which textures become one: large, one level, no data, only sampled. */
    const uint32_t srv = d3d::BIND_SHADER_RESOURCE;
    CHECK(atlas_shape(76, 2048, 2048, 1, 1, true, srv, false) && atlas_shape(71, 1024, 1024, 1, 1, true, srv, false));
    CHECK(!atlas_shape(76, 2048, 2048, 12, 1, true, srv, false) && !atlas_shape(76, 2048, 2048, 1, 1, true, srv, true) && !atlas_shape(76, 512, 512, 1, 1, true, srv, false) &&
          !atlas_shape(76, 2048, 2048, 1, 6, true, srv, false) && !atlas_shape(83, 2048, 2048, 1, 1, true, srv, false) && !atlas_shape(28, 2048, 2048, 1, 1, true, srv, false) &&
          !atlas_shape(76, 2048, 2048, 1, 1, false, srv, false));
    for (int i = 0; i < 4; ++i) CHECK(atlas_reserve(76, 2048, 2048));
    CHECK(!atlas_reserve(76, 2048, 2048)); atlas_release(2048, 2048); CHECK(atlas_reserve(76, 2048, 2048));
    /* A driver with BC formats: nothing of this. */
    vk.vkGetPhysicalDeviceFormatProperties = [](VkPhysicalDevice, VkFormat, VkFormatProperties* p) { p->optimalTilingFeatures = ~0u; };
    gpu.caps.bc = true; texcache_init();
    for (uint32_t dxgi = 70; dxgi < 100; ++dxgi) CHECK(!six_texel_blocks(dxgi) && !atlas_shape(dxgi, 2048, 2048, 1, 1, true, srv, false) && bc_route(dxgi, true).xlat == XLAT_NONE);
    puts("BC_TILES_OK");
}
