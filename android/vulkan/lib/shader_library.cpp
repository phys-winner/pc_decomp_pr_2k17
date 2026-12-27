#include "shader_library.h"
#include "rdvk.h"
#include "device.h"
#include <android/asset_manager.h>
#include <dlfcn.h>
#include <sys/mman.h>
#include <unistd.h>
#include <unordered_map>
#include <zlib.h>

namespace rdvk {
namespace {
struct Index { uint32_t count = 0, offset = 0; };
struct Record { uint64_t key, second; uint32_t dxbc, offset, compressed, raw; };
static_assert(sizeof(Record) == 32);

class Library {
    void* mapping = MAP_FAILED;
    size_t mapped_length = 0;
    const uint8_t* data = nullptr;
    size_t length = 0;
    Index base, delta;
    std::unordered_map<uint64_t, std::weak_ptr<const Compiled>> decoded;
    uint64_t hits = 0, misses = 0;
    std::mutex mutex;
    std::once_flag initialized;

    bool open() {
        using GetAssets = AAssetManager* (*)();
        auto get = reinterpret_cast<GetAssets>(dlsym(RTLD_DEFAULT, "prey_shader_asset_manager"));
        AAssetManager* assets = get ? get() : nullptr;
        if (!assets) return false;
        AAsset* asset = AAssetManager_open(assets, "rdvk-shaderlib.bin", AASSET_MODE_RANDOM);
        if (!asset) return false;
        off64_t start, bytes;
        int fd = AAsset_openFileDescriptor64(asset, &start, &bytes);
        AAsset_close(asset);
        if (fd < 0) return false;  // Compressed APK entries cannot be mapped.
        long page = sysconf(_SC_PAGESIZE);
        if (page <= 0 || start < 0 || bytes < 16 || bytes > UINT32_MAX) { close(fd); return false; }
        size_t prefix = start % page;
        length = size_t(bytes);
        mapped_length = prefix + length;
        mapping = mmap(nullptr, mapped_length, PROT_READ, MAP_PRIVATE, fd, start - prefix);
        close(fd);
        if (mapping == MAP_FAILED) return false;
        data = static_cast<const uint8_t*>(mapping) + prefix;
        if (length < 16 || memcmp(data, "RDVKSL01", 8)) return false;
        auto u32 = [&](size_t at) { uint32_t v; memcpy(&v, data + at, 4); return v; };
        uint32_t variants = u32(12);
        if (u32(8) != 0x24100001 || variants == 0 || variants > 4 || length < 16 + 12 * variants) return false;
        uint32_t selected = 0;
        for (uint32_t i = 0; i < variants; ++i) {
            size_t pos = 16 + 12 * i;
            uint32_t align = u32(pos);
            Index index{u32(pos + 4), u32(pos + 8)};
            if (index.offset > length || index.count > (length - index.offset) / sizeof(Record)) return false;
            if (align == 4) base = index;
            if (align == gpu.caps.min_storage_offset) {
                selected = align;
                if (align != 4) delta = index;
            }
        }
        if (!selected) log("RDVK_SHADER_LIBRARY unsupported_alignment=%llu", (unsigned long long)gpu.caps.min_storage_offset);
        if (!base.count || !selected) return false;
        log("RDVK_SHADER_LIBRARY alignment=%u base=%u delta=%u bytes=%zu", selected, base.count, delta.count, length);
        return true;
    }

    bool find(Index index, uint64_t key, Record& row) const {
        uint32_t lo = 0, hi = index.count;
        while (lo < hi) {
            uint32_t mid = lo + (hi - lo) / 2;
            memcpy(&row, data + index.offset + sizeof(row) * mid, sizeof(row));
            if (row.key == key) return true;
            if (row.key < key) lo = mid + 1;
            else hi = mid;
        }
        return false;
    }

    std::shared_ptr<const Compiled> lookup(uint64_t key, uint64_t second, size_t size) {
        Record r;
        if (!data || (!find(delta, key, r) && !find(base, key, r))) return {};
        if (r.second != second || r.dxbc != size || r.offset > length || r.compressed > length - r.offset
            || !r.raw || r.raw > 64 * 1024 * 1024) return {};
        auto& weak = decoded[key];
        if (auto live = weak.lock()) return live;
        auto out = decode(r);
        if (out) weak = out;
        return out;
    }

    std::shared_ptr<const Compiled> decode(const Record& r) const {
        std::vector<uint8_t> raw(r.raw);
        uLongf nbytes = raw.size();
        if (uncompress(raw.data(), &nbytes, data + r.offset, r.compressed) != Z_OK || nbytes != raw.size()) return {};
        const uint8_t* p = raw.data();
        const uint8_t* end = p + raw.size();
        auto take = [&](void* dest, size_t n) {
            if (size_t(end - p) < n) return false;
            if (n) memcpy(dest, p, n);
            p += n;
            return true;
        };
        uint32_t dxbc, n;
        uint64_t h;
        auto out = std::make_shared<Compiled>();
        if (!take(&dxbc, 4) || dxbc != r.dxbc || !take(&h, 8) || h != r.second ||
            !take(&out->stage, 4) || !take(&out->input_mask, 4) || !take(&out->output_mask, 4) ||
            !take(&out->patch_vertices, 4) || !take(&n, 4) || n > 4096) return {};
        static_assert(sizeof(Compiled::Binding) == 12);
        out->bindings.resize(n);
        if (!take(out->bindings.data(), n * 12) || !take(&n, 4) || size_t(end - p) < n) return {};
        out->uniform.assign(p, p + n);
        p += n;
        if (!take(&n, 4) || !n || size_t(end - p) != size_t(n) * 4) return {};
        out->spirv.resize(n);
        if (!take(out->spirv.data(), size_t(n) * 4) || out->spirv[0] != 0x07230203) return {};
        return out;
    }

public:
    ~Library() { if (mapping != MAP_FAILED) munmap(mapping, mapped_length); }
    /* Keys, sizes and places of all shaders this device reads. */
    uint64_t id() {
        ready();
        if (!data) return 0;
        uint64_t sum = 0xcbf29ce484222325ull, word;
        for (const Index& index : {base, delta})
            for (size_t at = 0; at < size_t(index.count) * sizeof(Record); at += 8) {
                memcpy(&word, data + index.offset + at, 8);
                sum = (sum ^ word) * 0x100000001b3ull;
                sum ^= sum >> 32;
            }
        return sum;
    }
    std::shared_ptr<const Compiled> get(uint64_t key) {
        ready();
        Record r;
        if (!data || (!find(delta, key, r) && !find(base, key, r)) || r.offset > length || r.compressed > length - r.offset
            || !r.raw || r.raw > 64 * 1024 * 1024) return {};
        {
            std::lock_guard lock(mutex);
            auto known = decoded.find(key);
            if (known != decoded.end()) if (auto live = known->second.lock()) return live;
        }
        return decode(r);   /* a background worker: never hold up the game's own look-up for the time of an inflate */
    }
    std::shared_ptr<const Compiled> get(uint64_t key, uint64_t second, size_t size) {
        ready();
        std::lock_guard lock(mutex);
        auto value = lookup(key, second, size);
        if (value) ++hits; else ++misses;
        if (!value || (hits + misses) % 50 == 0)
            log("RDVK_SPIRV_STATS hits=%llu misses=%llu", (unsigned long long)hits, (unsigned long long)misses);
        return value;
    }

private:
    void ready() {
        std::call_once(initialized, [&] {
            if (!open()) {
                data = nullptr;
                log("RDVK_SHADER_LIBRARY unavailable");
#ifndef PREY_SHADER_MODS
                /* No compiler in this build: every shader would be missing and the picture black for good. */
                stop("the shader library of this APK cannot be used (repacked or damaged APK?)");
#endif
            }
        });
    }
};
}

std::vector<uint8_t> read_shader_asset(const char* name) {
    using GetAssets = AAssetManager* (*)();
    auto get = reinterpret_cast<GetAssets>(dlsym(RTLD_DEFAULT, "prey_shader_asset_manager"));
    AAssetManager* assets = get ? get() : nullptr;
    AAsset* asset = assets ? AAssetManager_open(assets, name, AASSET_MODE_BUFFER) : nullptr;
    if (!asset) return {};
    std::vector<uint8_t> result;
    off64_t n = AAsset_getLength64(asset);
    if (n > 0 && n < (64 << 20)) {
        const auto* data = static_cast<const uint8_t*>(AAsset_getBuffer(asset));
        if (data) result.assign(data, data + n);
    }
    AAsset_close(asset);
    return result;
}

static Library& shader_library() { static Library library; return library; }
std::shared_ptr<const Compiled> lookup_shader(uint64_t key, uint64_t second, size_t size) { return shader_library().get(key, second, size); }
std::shared_ptr<const Compiled> lookup_shader(uint64_t key) { return shader_library().get(key); }
uint64_t shader_library_id() { return shader_library().id(); }
}
