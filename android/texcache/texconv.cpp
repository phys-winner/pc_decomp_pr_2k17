/* Prey texture cache converter (launcher side): every BC texture of the game's PAKs -> the cache of
 * android/texcache/texcache_format.h, one NAME.ptc per PAK in <cache root>/prey-texture-cache/.
 *
 * Source layout (CryEngine, checked against all 63 PAKs by tools/texcache_check.py): NAME.dds holds
 * 'DDS ' + header (+ DX10) and the mips it keeps, face by face; a split texture (CryEngine flag
 * 0x200000) adds NAME.dds.1 .. NAME.dds.K where chunk c holds mip K - c of every face; attached alpha
 * is NAME.dds.a (header without the magic) with NAME.dds.1a .. NAME.dds.Ka; a texture that is not split
 * may carry its attached alpha as a whole DDS in an 'AttC' chunk of the 'CExt' block after its mips.
 *
 * The originals are only read.  Each PAK's file is written to NAME.ptc.tmp and renamed when complete,
 * so an interrupted or cancelled conversion leaves the finished PAKs valid and no partial file. */
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <unordered_set>
#include <vector>
#include "astcenc.h"
#include "eac.h"
#include "prey_pak.h"
#ifdef __ANDROID__
#include "zipmount.h"
#include <android/log.h>
#endif
#include "texcache_format.h"
#define BCDEC_STATIC
#define BCDEC_IMPLEMENTATION
#include "bcdec.h"
#include "encode.h"
#ifdef _WIN32
#include <io.h>
#include <process.h>
#include <sys/stat.h>
#else
#include <unistd.h>
#include <sys/stat.h>
#endif

namespace fs = std::filesystem;
using namespace prey_texcache;

namespace texconv {

/* What the APK's converter was built from (the manifest names it). */
constexpr const char* ENCODER = "astcenc baff485b0ff36d2f95d28961605106502c653966 (fast preset) + prey_eac 1";

struct Progress {
    std::atomic<uint64_t> bytes_done{0}, bytes_total{0}, items_done{0}, items_total{0};
    std::atomic<bool> cancel{false};
    std::mutex lock;
    std::string message;
    void say(const std::string& text) { std::lock_guard<std::mutex> g(lock); message = text; }
    std::string text() { std::lock_guard<std::mutex> g(lock); return message; }
};

struct Failure : std::runtime_error { using std::runtime_error::runtime_error; };
[[noreturn]] void fail(const std::string& why) { throw Failure(why); }
struct Cancelled : std::runtime_error { Cancelled() : std::runtime_error("Conversion cancelled") {} };

uint32_t u32(const uint8_t* p) { uint32_t v; std::memcpy(&v, p, 4); return v; }

/* ------------------------------------------------------------------ PAKs of the game */
std::string lower(std::string s) {
    for (char& c : s) if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
    return s;
}
/* Relative PAK paths, including Mooncrash Precache and level packs. */
std::vector<std::string> game_paks(const std::string& game, const prey_pak::Archive* archive) {
    std::vector<std::string> out;
    auto add = [&](const std::string& rel) {
        const std::string l = lower(rel);
        if (l.compare(0, 9, "whiplash/") == 0) return; // scanned separately as the selected edition root
        const char* only = std::getenv("PREY_TEXCONV_ONLY");   /* checks: a substring of the PAKs to convert */
        if (only && l.find(lower(only)) == std::string::npos) return;
        if (l.size() > 4 && l.compare(l.size() - 4, 4, ".pak") == 0) out.push_back(rel);
    };
    std::error_code ec;
    for (auto it = fs::recursive_directory_iterator(game, fs::directory_options::skip_permission_denied, ec);
         it != fs::recursive_directory_iterator(); it.increment(ec)) {
        if (ec) break;
        // The launcher scans the selected edition's root separately. Do not mix caches.
        if (it->is_directory(ec) && lower(it->path().lexically_relative(game).generic_string()) == "whiplash") {
            it.disable_recursion_pending();
            continue;
        }
        if (!it->is_regular_file(ec)) continue;
        std::string rel = it->path().lexically_relative(game).generic_string();
        add(rel);
    }
#ifdef __ANDROID__
    if (archive) {
        auto selected = [&](const std::string& path) {
            if (path.size() >= archive->prefix.size() && lower(path.substr(0, archive->prefix.size())) == lower(archive->prefix))
                add(path.substr(archive->prefix.size()));
        };
        zm_list(archive->mount, archive->prefix.empty() ? "" : archive->prefix.substr(0, archive->prefix.size() - 1).c_str(), [](const zm_entry* e, void* context) {
            if (!(e->flags & ZM_SIDECAR))
                (*static_cast<decltype(selected)*>(context))(std::string(e->path, e->length));
            return 0;
        }, &selected);
    }
#endif
    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());
    return out;
}
std::string cache_name(const std::string& rel) {
    std::string name;
    for (char c : rel) name += (c == '/' || c == '\\') ? std::string("__") : std::string(1, c);
    return name + SUFFIX;
}
std::string dll_path(const std::string& game) { return game + "/Binaries/Danielle/x64/Release/PreyDll.dll"; }

/* ------------------------------------------------------------------ textures of a PAK */
struct Texture {
    std::string base;                                /* lower-case NAME.dds */
    bool alpha = false;                              /* attached alpha (NAME.dds.a) */
    std::vector<const prey_pak::Entry*> chunks;      /* [0] header file, [c] chunk c */
    uint64_t bytes = 0;
};

std::vector<Texture> textures_of(const prey_pak::Pak& pak) {
    std::vector<Texture> out;
    /* key: base + ('a' | 'c'), value: chunk number -> entry */
    std::vector<std::tuple<std::string, int, const prey_pak::Entry*>> parts;
    for (const auto& e : pak.entries()) {
        std::string n = lower(e.name);
        for (char& c : n) if (c == '\\') c = '/';
        if (n.size() > 6 && n.compare(n.size() - 6, 6, ".dds.a") == 0) { parts.emplace_back(n.substr(0, n.size() - 2) + "|a", 0, &e); continue; }
        if (n.size() > 4 && n.compare(n.size() - 4, 4, ".dds") == 0) { parts.emplace_back(n + "|c", 0, &e); continue; }
        const size_t at = n.rfind(".dds.");
        if (at == std::string::npos) continue;
        std::string tail = n.substr(at + 5);
        bool alpha = !tail.empty() && tail.back() == 'a';
        if (alpha) tail.pop_back();
        if (tail.empty() || tail.size() > 2 || tail.find_first_not_of("0123456789") != std::string::npos) continue;
        parts.emplace_back(n.substr(0, at + 4) + (alpha ? "|a" : "|c"), std::stoi(tail), &e);
    }
    std::sort(parts.begin(), parts.end(), [](const auto& a, const auto& b) {
        return std::get<0>(a) != std::get<0>(b) ? std::get<0>(a) < std::get<0>(b) : std::get<1>(a) < std::get<1>(b);
    });
    for (size_t i = 0; i < parts.size();) {
        size_t j = i;
        while (j < parts.size() && std::get<0>(parts[j]) == std::get<0>(parts[i])) ++j;
        const std::string& key = std::get<0>(parts[i]);
        if (std::get<1>(parts[i]) == 0) {
            Texture t;
            t.base = key.substr(0, key.size() - 2);
            t.alpha = key.back() == 'a';
            /* chunks 1..K must be contiguous; a gap keeps the header file and the chunks before it */
            for (size_t k = i; k < j; ++k) {
                if (std::get<1>(parts[k]) != int(t.chunks.size())) break;
                t.chunks.push_back(std::get<2>(parts[k]));
                t.bytes += std::get<2>(parts[k])->usize;
            }
            out.push_back(std::move(t));
        }
        i = j;
    }
    return out;
}

/* ------------------------------------------------------------------ DDS headers */
struct Dds {
    uint32_t w = 0, h = 0, mips = 1, layers = 1;
    Src src = SRC_NONE;
    bool srgb = false, split = false;
    bool reducible = false;   /* CryEngine may leave out top mips (CRYF header without EIF_SupressEngineReduce 0x10) */
    uint32_t kept = 0;        /* header byte 116: the mips the header file keeps (CImageDDSFile: at least 3)        */
    size_t header = 0;      /* bytes before the first mip */
};

/* `alpha`: an attached-alpha header file, which has no 'DDS ' magic (offsets below include it). */
bool parse_dds(const uint8_t* file, size_t n, bool alpha, Dds& d) {
    const ptrdiff_t shift = alpha ? -4 : 0;
    auto at = [&](size_t off) { return file + ptrdiff_t(off) + shift; };
    if (n < size_t(128 + shift)) return false;
    if (!alpha && std::memcmp(file, "DDS ", 4)) return false;
    if (u32(at(4)) != 124) return false;
    d.h = u32(at(12)); d.w = u32(at(16));
    const uint32_t depth = u32(at(24));
    d.mips = std::max(1u, u32(at(28)));
    const bool cry = !std::memcmp(at(124), "CRYF", 4) || !std::memcmp(at(124), "FYRC", 4);
    const uint32_t flags = cry ? u32(at(36)) : 0, pf = u32(at(80)), caps2 = u32(at(112));
    const uint8_t* fourcc = at(84);
    bool cube = (flags & 1) || (caps2 & 0x200);
    const bool volume = (flags & 2) || (caps2 & 0x200000) || depth > 1;
    uint32_t dxgi = 0, array = 1;
    d.header = size_t(128 + shift);
    if (pf & 4) {
        if (!std::memcmp(fourcc, "DX10", 4)) {
            if (n < size_t(148 + shift)) return false;
            dxgi = u32(at(128));
            if (u32(at(136)) & 4) cube = true;
            array = std::max(1u, u32(at(140)));
            d.header = size_t(148 + shift);
        } else if (!std::memcmp(fourcc, "DXT1", 4)) dxgi = 71;
        else if (!std::memcmp(fourcc, "DXT2", 4) || !std::memcmp(fourcc, "DXT3", 4)) dxgi = 74;
        else if (!std::memcmp(fourcc, "DXT4", 4) || !std::memcmp(fourcc, "DXT5", 4)) dxgi = 77;
        else if (!std::memcmp(fourcc, "ATI1", 4) || !std::memcmp(fourcc, "BC4U", 4)) dxgi = 80;
        else if (!std::memcmp(fourcc, "BC4S", 4)) dxgi = 81;
        else if (!std::memcmp(fourcc, "ATI2", 4) || !std::memcmp(fourcc, "BC5U", 4)) dxgi = 83;
        else if (!std::memcmp(fourcc, "BC5S", 4)) dxgi = 84;
    }
    d.src = volume ? SRC_NONE : src_of_dxgi(dxgi);
    d.srgb = (flags & 0x800) || dxgi == 72 || dxgi == 75 || dxgi == 78 || dxgi == 99;
    d.split = (flags & 0x200000) != 0;
    d.reducible = cry && !(flags & 0x10);
    d.kept = cry ? *at(116) : 0;
    /* CryEngine writes a cubemap's DX10 array size as its six faces */
    d.layers = cube ? 6 * (array >= 6 && array % 6 == 0 ? array / 6 : array) : array;
    return d.w && d.h && d.w <= 16384 && d.h <= 16384 && d.mips <= 16 && d.layers <= 6 * 64;
}

/* The top mips CryEngine leaves out of an image when its r_texturesstreamingSkipMips is setting:
 * CImageDDSFile::LoadFromFile (0x18101C350) keeps max(kept mips, r_texturesstreamingMinUsableMips,
 * mips - SkipMips) of them, at most all, and none are left out when the header carries
 * EIF_SupressEngineReduce; kept mips = min(max(3, header byte 116), mips) (0x18101D3B0).  The
 * renderer's hook (prey_texture_skip_mips) gives a texture served from the cache exactly this setting,
 * so the cache holds the mips the engine loads and no more. MinUsableMips is 8 (sys_spec_Texture.cfg). */
constexpr uint32_t MIN_USABLE_MIPS = 8;
uint32_t engine_skip(const Dds& d, uint32_t setting) {
    if (!setting || !d.reducible) return 0;
    const uint32_t kept = std::min(std::max(3u, d.kept), d.mips);
    const uint32_t keep = std::min(d.mips, std::max({kept, MIN_USABLE_MIPS, d.mips > setting ? d.mips - setting : 0u}));
    return d.mips - keep;
}

uint64_t mip_bytes(const Dds& d, uint32_t m) { return src_bytes(d.src, std::max(1u, d.w >> m), std::max(1u, d.h >> m)); }

/* ------------------------------------------------------------------ encoders */
/* The converter's encoder: astcenc's fast preset (Frostpunk's converter uses the same), errors as exceptions. */
class Encoder {
public:
    std::vector<uint8_t> encode(Src src, bool srgb, const uint8_t* blocks, uint32_t w, uint32_t h, const std::atomic<bool>& cancel) {
        std::vector<uint8_t> out(size_t(dst_bytes(dst_of(src), w, h)));
        if (!enc_.encode(src, srgb, blocks, w, h, out.data(), &cancel)) {
            if (cancel.load()) throw Cancelled();
            fail("ASTC compression failed");
        }
        return out;
    }

private:
    prey_texenc::Encoder enc_{ASTCENC_PRE_FAST};
};
/* ------------------------------------------------------------------ one PAK -> one cache file */
struct KeyHash {
    size_t operator()(const Entry& e) const { return size_t(e.hash ^ (uint64_t(e.src) << 56) ^ (uint64_t(e.width) << 32) ^ e.height); }
};
struct KeyEq {
    bool operator()(const Entry& a, const Entry& b) const {
        return a.hash == b.hash && a.src == b.src && a.width == b.width && a.height == b.height;
    }
};

bool valid_cache(const std::string& path, uint64_t size, int64_t mtime, const uint8_t digest[32], Header& h) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
#ifdef _WIN32
    struct _stat64 st;
    bool stated = !_fstat64(_fileno(f), &st);
    auto seek = _fseeki64;
#else
    struct stat st;
    bool stated = !fstat(fileno(f), &st);
    auto seek = fseeko;
#endif
    const char* reason = "unreadable header";
    if (stated && std::fread(&h, sizeof h, 1, f) == 1) {
        reason = validate_index(h, st.st_size, [&](uint64_t pos, Entry* out, size_t n) {
            return !seek(f, pos, SEEK_SET) && std::fread(out, 1, n, f) == n;
        });
        if (!reason && (h.source_size != size || h.source_mtime != mtime || std::memcmp(h.source_digest, digest, 32)))
            reason = "source PAK changed";
    }
    std::fclose(f);
    if (reason) {
#ifdef __ANDROID__
        __android_log_print(ANDROID_LOG_WARN, "PreyTextures", "%s: %s", path.c_str(), reason);
#endif
        std::fprintf(stderr, "PREY_TEXCACHE %s: %s\n", path.c_str(), reason);
    }
    return !reason;
}

class Writer {
public:
    Writer(const std::string& path) : path_(path) {
        f_ = std::fopen(path.c_str(), "wb");
        if (!f_) fail("Cannot create " + path);
        std::setvbuf(f_, nullptr, _IOFBF, 1 << 20);
        const uint8_t zero[sizeof(Header)] = {};
        put(zero, sizeof zero);
    }
    ~Writer() { if (f_) std::fclose(f_); }
    /* True when the key is new (the caller encodes it); false: already stored. */
    bool claim(const Entry& key) {
        std::lock_guard<std::mutex> g(lock_);
        return seen_.insert(key).second;
    }
    void add(Entry e, const std::vector<uint8_t>& data) {
        std::lock_guard<std::mutex> g(lock_);
        e.offset = offset_;
        e.dst_check = uint32_t(xxh64(data.data(), data.size()));
        put(data.data(), data.size());
        entries_.push_back(e);
        bytes_ += data.size();
    }
    void finish(Header h) {
        std::sort(entries_.begin(), entries_.end(), entry_less);
        h.index_offset = offset_;
        h.data_offset = sizeof(Header);
        h.entry_count = uint32_t(entries_.size());
        h.index_check = xxh64(entries_.data(), entries_.size() * sizeof(Entry));
        put(entries_.data(), entries_.size() * sizeof(Entry));
        h.file_bytes = offset_;
        if (std::fflush(f_) || std::fseek(f_, 0, SEEK_SET) || std::fwrite(&h, sizeof h, 1, f_) != 1 || std::fflush(f_))
            fail("Cannot write " + path_ + " (storage full?)");
#ifdef _WIN32
        if (_commit(_fileno(f_))) fail("Cannot sync " + path_);
#else
        if (fsync(fileno(f_))) fail("Cannot sync " + path_);
#endif
        if (std::fclose(f_)) { f_ = nullptr; fail("Cannot close " + path_); }
        f_ = nullptr;
    }
    size_t entries() const { return entries_.size(); }
    uint64_t bytes() const { return bytes_; }

private:
    void put(const void* p, size_t n) {
        if (n && std::fwrite(p, 1, n, f_) != n) fail("Cannot write " + path_ + ": the storage may be full");
        offset_ += n;
    }
    std::string path_;
    FILE* f_ = nullptr;
    std::mutex lock_;
    uint64_t offset_ = 0, bytes_ = 0;
    std::vector<Entry> entries_;
    std::unordered_set<Entry, KeyHash, KeyEq> seen_;
};

struct Stats {
    std::atomic<uint64_t> subresources{0}, duplicates{0}, skipped{0}, textures{0}, odd{0};
    std::atomic<uint64_t> per_src[16];
    Stats() { for (auto& v : per_src) v = 0; }
};

/* The subresources of one DDS file image (header file + chunk files), encoded into `out`. */
void convert_texture(const prey_pak::Pak& pak, const Texture& t, uint32_t skip_setting, uint32_t mask, Writer& out, Encoder& enc,
                     Progress& progress, Stats& stats) {
    std::string error;
    std::vector<uint8_t> head;
    if (!pak.read(*t.chunks[0], head, error)) fail(error);
    Dds d;
    if (!parse_dds(head.data(), head.size(), t.alpha, d) || d.src == SRC_NONE || dst_of(d.src) == DST_NONE || !(mask & (1u << d.src))) {
        ++stats.skipped;
        progress.bytes_done += t.bytes;
        return;
    }
    const uint32_t present = uint32_t(t.chunks.size() - 1);   /* chunk files found in this PAK */
    const bool trace = std::getenv("PREY_TEXCONV_TRACE") != nullptr;
    if (present >= d.mips) { ++stats.odd; progress.bytes_done += t.bytes; if (trace) std::fprintf(stderr, "odd %s: %u chunks for %u mips\n", t.base.c_str(), present, d.mips); return; }
    auto kept = [&](uint32_t k) { uint64_t s = 0; for (uint32_t m = k; m < d.mips; ++m) s += mip_bytes(d, m) * d.layers; return s; };
    /* streamed mips of the texture: the chunk files, or -- for a split texture whose chunk files are
     * not in this PAK (attached alpha headers left in Textures.pak) -- what the header file's size says */
    uint32_t chunks = present;
    if (d.split && head.size() < d.header + kept(chunks))
        for (uint32_t k = chunks + 1; k < d.mips; ++k)
            if (head.size() == d.header + kept(k)) { chunks = k; break; }
    const uint64_t persistent = kept(chunks);
    if (head.size() < d.header + persistent) {
        ++stats.odd;
        progress.bytes_done += t.bytes;
        if (trace) std::fprintf(stderr, "odd %s%s: header file %zu < %zu + %llu (%ux%u mips=%u layers=%u chunks=%u %s)\n", t.base.c_str(), t.alpha ? ".a" : "",
                                head.size(), d.header, (unsigned long long)persistent, d.w, d.h, d.mips, d.layers, chunks, src_name(d.src));
        return;
    }
    /* CryEngine r_TexturesStreamingSkipMips: streamed textures lose up to that many top mips, never
     * below r_TexturesStreamingMinUsableMips (8) mips. */
    const uint32_t skip = engine_skip(d, skip_setting);
    auto one = [&](uint32_t m, const uint8_t* blocks) {
        const uint32_t w = std::max(1u, d.w >> m), h = std::max(1u, d.h >> m);
        const size_t bytes = size_t(mip_bytes(d, m));
        Entry e{};
        e.hash = xxh64(blocks, bytes);
        e.src_bytes = uint32_t(bytes);
        e.width = uint16_t(w); e.height = uint16_t(h);
        e.src = d.src; e.dst = dst_of(d.src);
        ++stats.subresources;
        if (!out.claim(e)) { ++stats.duplicates; return; }
        out.add(e, enc.encode(d.src, d.srgb, blocks, w, h, progress.cancel));
        ++stats.per_src[d.src];
    };
    /* the header file: mips chunks..mips-1 of each layer */
    const uint8_t* p = head.data() + d.header;
    for (uint32_t layer = 0; layer < d.layers; ++layer)
        for (uint32_t m = chunks; m < d.mips; ++m) {
            if (m >= skip) one(m, p);
            p += mip_bytes(d, m);
        }
    progress.bytes_done += t.chunks[0]->usize;
    /* the attached alpha of a texture that is not split: a whole DDS in the CExt block */
    const size_t rest = head.size() - size_t(p - head.data());
    if (!t.alpha && rest >= 8 && !std::memcmp(p, "CExt", 4)) {
        size_t at = size_t(p - head.data()) + 4;
        while (at + 8 <= head.size() && std::memcmp(&head[at], "CEnd", 4)) {
            const uint32_t size = u32(&head[at + 4]);
            if (at + 8 + size > head.size()) break;
            Dds a;
            if (!std::memcmp(&head[at], "AttC", 4) && parse_dds(&head[at + 8], size, false, a) && a.src != SRC_NONE && (mask & (1u << a.src)) &&
                dst_of(a.src) != DST_NONE) {
                uint64_t need = a.header;
                for (uint32_t m = 0; m < a.mips; ++m) need += src_bytes(a.src, std::max(1u, a.w >> m), std::max(1u, a.h >> m)) * a.layers;
                if (need <= size) {
                    const uint8_t* q = &head[at + 8 + a.header];
                    const uint32_t askip = engine_skip(a, skip_setting);
                    for (uint32_t layer = 0; layer < a.layers; ++layer)
                        for (uint32_t m = 0; m < a.mips; ++m) {
                            const uint32_t w = std::max(1u, a.w >> m), h = std::max(1u, a.h >> m);
                            const size_t bytes = size_t(src_bytes(a.src, w, h));
                            if (m < askip) { q += bytes; continue; }
                            Entry e{};
                            e.hash = xxh64(q, bytes);
                            e.src_bytes = uint32_t(bytes);
                            e.width = uint16_t(w); e.height = uint16_t(h);
                            e.src = a.src; e.dst = dst_of(a.src);
                            ++stats.subresources;
                            if (out.claim(e)) { out.add(e, enc.encode(a.src, a.srgb, q, w, h, progress.cancel)); ++stats.per_src[a.src]; }
                            else ++stats.duplicates;
                            q += bytes;
                        }
                }
            }
            at += 8 + size;
        }
    }
    /* the chunk files: chunk c holds mip chunks - c of every layer */
    for (uint32_t c = 1; c <= present; ++c) {
        const uint32_t m = chunks - c;
        if (m < skip) { progress.bytes_done += t.chunks[c]->usize; continue; }
        if (progress.cancel) throw Cancelled();
        std::vector<uint8_t> data;
        if (!pak.read(*t.chunks[c], data, error)) fail(error);
        if (data.size() != mip_bytes(d, m) * d.layers) {
            ++stats.odd;
            if (trace) std::fprintf(stderr, "odd %s: chunk %u %zu bytes != mip %u x %u layers\n", t.base.c_str(), c, data.size(), m, d.layers);
            progress.bytes_done += t.chunks[c]->usize;
            continue;
        }
        for (uint32_t layer = 0; layer < d.layers; ++layer) one(m, data.data() + size_t(mip_bytes(d, m)) * layer);
        progress.bytes_done += t.chunks[c]->usize;
    }
    ++stats.textures;
}

struct PakResult {
    std::string pak, file;
    uint64_t size = 0, bytes = 0, source_bytes = 0;
    int64_t mtime = 0;
    uint8_t digest[32] = {};
    uint32_t textures = 0, entries = 0;
    bool done = false;
};

/* One PAK of `textures` (already listed) -> its cache file; workers share the texture list. */
void convert_pak(const prey_pak::Pak& pak, std::vector<Texture> textures, const std::string& final_path, uint32_t skip, uint32_t mask,
                 unsigned threads, Progress& progress, PakResult& result, std::string& log) {
    std::sort(textures.begin(), textures.end(), [](const Texture& a, const Texture& b) { return a.bytes > b.bytes; });
    static std::atomic<unsigned> sequence{0};
#ifdef _WIN32
    const int pid = _getpid();
#else
    const int pid = getpid();
#endif
    const std::string tmp = final_path + "." + std::to_string(pid) + "." + std::to_string(sequence++) + ".ptc.tmp";
    std::error_code ec;
    fs::remove(tmp, ec);
    Stats stats;
    {
        Writer out(tmp);
        std::atomic<size_t> next{0};
        std::mutex failure_lock;
        std::string failure;
        bool cancelled = false;
        /* Bytes of source textures in flight, so that a few 8192 x 8192 textures do not decode at once. */
        std::mutex budget_lock;
        std::condition_variable budget_cv;
        uint64_t in_flight = 0;
        const uint64_t budget = 384ull << 20;
        auto work = [&]() {
            Encoder enc;
            for (;;) {
                const size_t i = next.fetch_add(1);
                if (i >= textures.size() || progress.cancel) return;
                {
                    std::lock_guard<std::mutex> g(failure_lock);
                    if (!failure.empty()) return;
                }
                const uint64_t cost = std::min<uint64_t>(textures[i].bytes * 2, budget);
                {
                    std::unique_lock<std::mutex> g(budget_lock);
                    budget_cv.wait(g, [&] { return in_flight == 0 || in_flight + cost <= budget; });
                    in_flight += cost;
                }
                try {
                    convert_texture(pak, textures[i], skip, mask, out, enc, progress, stats);
                } catch (const Cancelled&) {
                    std::lock_guard<std::mutex> g(failure_lock);
                    cancelled = true;
                } catch (const std::exception& e) {
                    std::lock_guard<std::mutex> g(failure_lock);
                    if (failure.empty()) failure = std::string(e.what()) + " (" + textures[i].base + ")";
                }
                {
                    std::lock_guard<std::mutex> g(budget_lock);
                    in_flight -= cost;
                }
                budget_cv.notify_all();
                ++progress.items_done;
            }
        };
        std::vector<std::thread> pool;
        for (unsigned i = 1; i < threads; ++i) pool.emplace_back(work);
        work();
        for (auto& t : pool) t.join();
        if (cancelled || progress.cancel) { fs::remove(tmp, ec); throw Cancelled(); }
        if (!failure.empty()) { fs::remove(tmp, ec); fail(failure); }
        Header h{};
        std::memcpy(h.magic, MAGIC, 8);
        h.version = VERSION;
        h.header_bytes = sizeof(Header);
        h.entry_bytes = sizeof(Entry);
        h.source_size = pak.size();
        h.source_mtime = pak.mtime();
        std::memcpy(h.source_digest, pak.digest(), 32);
        h.skip_mips = skip;
        h.src_mask = mask;
        h.textures = uint32_t(stats.textures);
        try { out.finish(h); } catch (...) { fs::remove(tmp, ec); throw; }
        result.entries = uint32_t(out.entries());
        result.bytes = fs::file_size(tmp, ec);
        result.textures = uint32_t(stats.textures);
    }
    Header verified{};
    if (!valid_cache(tmp, pak.size(), pak.mtime(), pak.digest(), verified)) {
        fs::remove(tmp, ec);
        fail("Cache verification failed for " + result.pak);
    }
    fs::rename(tmp, final_path, ec);
    if (ec) { fs::remove(tmp, ec); fail("Cannot rename the finished cache file " + final_path); }
    char line[512];
    std::snprintf(line, sizeof line, "%s: textures=%llu subresources=%llu duplicates=%llu skipped=%llu odd=%llu entries=%u bytes=%llu"
                  " bc1=%llu bc2=%llu bc3=%llu bc4=%llu bc4s=%llu bc5=%llu bc5s=%llu bc6h=%llu bc7=%llu\n",
                  result.pak.c_str(), (unsigned long long)stats.textures, (unsigned long long)stats.subresources,
                  (unsigned long long)stats.duplicates, (unsigned long long)stats.skipped, (unsigned long long)stats.odd,
                  result.entries, (unsigned long long)result.bytes,
                  (unsigned long long)stats.per_src[SRC_BC1], (unsigned long long)stats.per_src[SRC_BC2], (unsigned long long)stats.per_src[SRC_BC3],
                  (unsigned long long)stats.per_src[SRC_BC4U], (unsigned long long)stats.per_src[SRC_BC4S], (unsigned long long)stats.per_src[SRC_BC5U],
                  (unsigned long long)stats.per_src[SRC_BC5S], (unsigned long long)stats.per_src[SRC_BC6U], (unsigned long long)stats.per_src[SRC_BC7]);
    log += line;
    result.done = true;
}

/* ------------------------------------------------------------------ the cache of a game folder */
std::string hex(const uint8_t* p, size_t n) {
    static const char* digits = "0123456789abcdef";
    std::string s;
    for (size_t i = 0; i < n; ++i) { s += digits[p[i] >> 4]; s += digits[p[i] & 15]; }
    return s;
}
std::string json_string(const std::string& s) {
    std::string o = "\"";
    for (char c : s) {
        if (c == '"' || c == '\\') { o += '\\'; o += c; }
        else if (uint8_t(c) < 0x20) { char b[8]; std::snprintf(b, sizeof b, "\\u%04x", c); o += b; }
        else o += c;
    }
    return o + "\"";
}

/* A memo of the PAKs examined before, so that a scan reads a PAK's directory and texture headers only
 * once: <cache>/scan2.memo, one line "digest size mtime textures bytes out0 out1 out2" per PAK, outN = the
 * cache bytes of its textures at quality N (N top mips left out where the engine allows it). */
constexpr uint32_t LEVELS = 3;
struct MemoRow {
    std::string digest;
    uint64_t size = 0;
    int64_t mtime = 0;
    uint32_t textures = 0;
    uint64_t bytes = 0, out[LEVELS] = {0, 0, 0};
};
struct Memo {
    std::vector<MemoRow> rows;
    void load(const std::string& path) {
        FILE* f = std::fopen(path.c_str(), "r");
        if (!f) return;
        char digest[80];
        unsigned long long size, bytes, o0, o1, o2;
        long long mtime;
        unsigned textures;
        while (std::fscanf(f, "%70s %llu %lld %u %llu %llu %llu %llu", digest, &size, &mtime, &textures, &bytes, &o0, &o1, &o2) == 8) {
            MemoRow r;
            r.digest = digest; r.size = size; r.mtime = mtime; r.textures = textures; r.bytes = bytes;
            r.out[0] = o0; r.out[1] = o1; r.out[2] = o2;
            rows.push_back(r);
        }
        std::fclose(f);
    }
    const MemoRow* find(const std::string& digest, uint64_t size, int64_t mtime) const {
        for (const auto& r : rows)
            if (r.digest == digest && r.size == size && r.mtime == mtime) return &r;
        return nullptr;
    }
    void save(const std::string& path) const {
        const std::string tmp = path + ".tmp";
        FILE* f = std::fopen(tmp.c_str(), "w");
        if (!f) return;
        for (const auto& r : rows)
            std::fprintf(f, "%s %llu %lld %u %llu %llu %llu %llu\n", r.digest.c_str(), (unsigned long long)r.size, (long long)r.mtime,
                         r.textures, (unsigned long long)r.bytes, (unsigned long long)r.out[0], (unsigned long long)r.out[1],
                         (unsigned long long)r.out[2]);
        std::fclose(f);
        std::error_code ec;
        fs::rename(tmp, path, ec);
    }
};

/* Cache bytes of one texture at each quality level, from the first bytes of its header file. */
template<class Count>
void estimate(const prey_pak::Pak& pak, const Texture& t, uint32_t mask, bool include_attached, Count count) {
    std::vector<uint8_t> head;
    Dds d;
    if (!pak.read_prefix(*t.chunks[0], 160, head) || !parse_dds(head.data(), head.size(), t.alpha, d) || d.src == SRC_NONE ||
        dst_of(d.src) == DST_NONE || !(mask & (1u << d.src)))
        return;
    /* the mips the PAK really has, as convert_texture finds them: chunk files, or the header file's size */
    const uint32_t present = uint32_t(t.chunks.size() - 1);
    if (present >= d.mips) return;
    auto kept = [&](uint32_t k) { uint64_t s = 0; for (uint32_t m = k; m < d.mips; ++m) s += mip_bytes(d, m) * d.layers; return s; };
    const uint64_t file = t.chunks[0]->usize;
    uint32_t chunks = present;
    if (d.split && file < d.header + kept(chunks))
        for (uint32_t k = chunks + 1; k < d.mips; ++k)
            if (file == d.header + kept(k)) { chunks = k; break; }
    if (file < d.header + kept(chunks)) return;   /* convert_texture skips it as well */
    count(d, chunks - present);
    // convert_texture also emits eligible alpha DDS data embedded in a CExt/AttC chunk.
    const size_t tail = size_t(d.header + kept(chunks));
    if (!include_attached || t.alpha || file < tail + 12) return;
    std::string error;
    if (!pak.read(*t.chunks[0], head, error)) fail(error);
    if (head.size() < tail + 12 || std::memcmp(head.data() + tail, "CExt", 4)) return;
    for (size_t at = tail + 4; at + 8 <= head.size() && std::memcmp(head.data() + at, "CEnd", 4);) {
        const uint32_t size = u32(head.data() + at + 4);
        if (size > head.size() - at - 8) break;
        Dds alpha;
        if (!std::memcmp(head.data() + at, "AttC", 4) && parse_dds(head.data() + at + 8, size, false, alpha) &&
            alpha.src != SRC_NONE && dst_of(alpha.src) != DST_NONE && (mask & (1u << alpha.src)))
            count(alpha, 0);
        at += 8 + size;
    }
}

uint64_t retained_bytes(const Dds& d, uint32_t first, uint32_t skip, bool include_index) {
    uint64_t bytes = 0;
    for (uint32_t m = std::max(engine_skip(d, skip), first); m < d.mips; ++m) {
        const uint64_t payload = dst_bytes(dst_of(d.src), std::max(1u, d.w >> m), std::max(1u, d.h >> m));
        bytes += (payload + (include_index ? sizeof(Entry) : 0)) * d.layers;
    }
    return bytes;
}

/* Summary of the game folder and its cache as JSON (PreyTextures.scan): every PAK, whether it has
 * textures, whether its cache file is valid and made at quality `skip`, and the cache sizes per quality. */
std::string inspect(const std::string& game, const std::string& cache, uint32_t skip, std::string& error, const prey_pak::Archive* archive = nullptr) {
    const std::vector<std::string> paks = game_paks(game, archive);
    Memo memo;
    memo.load(cache + "/scan2.memo");
    bool memo_changed = false;
    std::unique_ptr<prey_pak::Key> key;
    uint64_t textures = 0, bytes = 0, cache_bytes = 0, cache_textures = 0, out[LEVELS] = {0, 0, 0};
    uint32_t covers = ALL_SOURCES, file_skip = UINT32_MAX;
    unsigned with = 0, ready = 0, other = 0;
    std::string rows;
    for (const std::string& rel : paks) {
        uint8_t digest[32];
        uint64_t size;
        int64_t mtime;
        if (!prey_pak::Pak::source_digest(game + "/" + rel, digest, size, mtime, error, archive)) { error = rel + ": " + error; return ""; }
        const std::string dhex = hex(digest, 32);
        const MemoRow* known = memo.find(dhex, size, mtime);
        MemoRow row;
        if (known) row = *known;
        else {
            if (!key) {
                key.reset(new prey_pak::Key());
                if (!prey_pak::key_from_dll(dll_path(game), *key, error, archive)) return "";
            }
            prey_pak::Pak pak;
            if (!pak.open(game + "/" + rel, key.get(), error, archive)) { error = rel + ": " + error; return ""; }
            row.digest = dhex; row.size = size; row.mtime = mtime;
            for (const Texture& t : textures_of(pak)) {
                ++row.textures;
                row.bytes += t.bytes;
                estimate(pak, t, ALL_SOURCES, false, [&](const Dds& d, uint32_t first) {
                    for (uint32_t l = 0; l < LEVELS; ++l) row.out[l] += retained_bytes(d, first, l, false);
                });
            }
            memo.rows.push_back(row);
            memo_changed = true;
        }
        Header h{};
        const bool valid = row.textures && valid_cache(cache + "/" + cache_name(rel), size, mtime, digest, h);
        const bool matches = valid && h.skip_mips == skip;
        if (row.textures) {
            ++with;
            textures += row.textures;
            bytes += row.bytes;
            for (uint32_t l = 0; l < LEVELS; ++l) out[l] += row.out[l];
        }
        if (valid) { cache_bytes += h.file_bytes; cache_textures += h.textures; file_skip = std::min(file_skip, h.skip_mips); }
        if (matches) { ++ready; covers &= h.src_mask; }
        else if (valid) ++other;
        char line[320];
        std::snprintf(line, sizeof line, "%s{\"pak\":%s,\"textures\":%u,\"bytes\":%llu,\"cache\":%s,\"cacheBytes\":%llu,\"skip\":%u,\"mask\":%u}",
                      rows.empty() ? "" : ",", json_string(rel).c_str(), row.textures, (unsigned long long)row.bytes,
                      !row.textures ? "\"none\"" : matches ? "\"ok\"" : valid ? "\"other-quality\"" : "\"missing\"",
                      (unsigned long long)(valid ? h.file_bytes : 0), valid ? h.skip_mips : 0u, valid ? h.src_mask : 0u);
        rows += line;
    }
    if (memo_changed) {
        std::error_code ec;
        fs::create_directories(cache, ec);
        memo.save(cache + "/scan2.memo");
    }
    char head[512];
    std::snprintf(head, sizeof head, "{\"textures\":%llu,\"bytes\":%llu,\"paks\":%u,\"ready\":%u,\"otherQuality\":%u,\"covers\":%u,"
                  "\"cacheBytes\":%llu,\"cacheTextures\":%llu,\"cacheSkip\":%d,\"estimates\":[%llu,%llu,%llu],\"items\":[",
                  (unsigned long long)textures, (unsigned long long)bytes, with, ready, other, ready ? covers : 0u,
                  (unsigned long long)cache_bytes, (unsigned long long)cache_textures, file_skip == UINT32_MAX ? -1 : int(file_skip),
                  (unsigned long long)out[0], (unsigned long long)out[1], (unsigned long long)out[2]);
    return std::string(head) + rows + "]}";
}

void write_manifest(const std::string& cache, const std::vector<PakResult>& results, uint32_t skip) {
    std::string text = "{\n \"format\": \"prey-texture-cache\",\n \"version\": " + std::to_string(VERSION) +
        ",\n \"encoder\": " + json_string(ENCODER) + ",\n \"skipMips\": " + std::to_string(skip) +
        ",\n \"targets\": {\"BC1 BC2 BC3 BC7\": \"ASTC_6x6 (sRGB textures with the sRGB metric)\", \"BC4\": \"EAC_R11\", "
        "\"BC4_SNORM\": \"EAC_R11_SNORM\", \"BC5\": \"EAC_RG11\", \"BC5_SNORM\": \"EAC_RG11_SNORM\", \"BC6H_UF16\": \"ASTC_4x4 HDR\"},\n \"paks\": [";
    bool first = true;
    for (const auto& r : results) {
        if (!r.done) continue;
        text += std::string(first ? "\n" : ",\n") + "  {\"pak\": " + json_string(r.pak) + ", \"file\": " + json_string(r.file) +
            ", \"size\": " + std::to_string(r.size) + ", \"mtime\": " + std::to_string(r.mtime) + ", \"digest\": \"" + hex(r.digest, 32) +
            "\", \"textures\": " + std::to_string(r.textures) + ", \"entries\": " + std::to_string(r.entries) +
            ", \"bytes\": " + std::to_string(r.bytes) + "}";
        first = false;
    }
    text += "\n ]\n}\n";
    const std::string tmp = cache + "/manifest.json.tmp";
    FILE* f = std::fopen(tmp.c_str(), "w");
    if (!f) return;
    std::fwrite(text.data(), 1, text.size(), f);
    std::fclose(f);
    std::error_code ec;
    fs::rename(tmp, cache + "/manifest.json", ec);
}

/* Converts every PAK of `game` whose cache file is missing or stale. 0: done. */
int convert(const std::string& game, const std::string& cache, unsigned threads, uint32_t skip, uint32_t mask, Progress& progress,
            std::string& error, std::string& log, const prey_pak::Archive* archive = nullptr) {
    try {
        threads = std::max(1u, std::min(threads, 8u));
        std::error_code ec;
        fs::create_directories(cache, ec);
        if (ec) fail("Cannot create the texture cache folder " + cache);
        progress.say("Reading the game's archives");
        prey_pak::Key key;
        if (!prey_pak::key_from_dll(dll_path(game), key, error, archive)) fail(error);
        struct Todo { std::string rel; std::unique_ptr<prey_pak::Pak> pak; std::vector<Texture> textures; uint64_t bytes = 0; uint32_t mask = 0; };
        std::vector<Todo> todo;
        std::vector<PakResult> results;
        uint64_t total = 0, items = 0, output_bytes = 0;
        for (const std::string& rel : game_paks(game, archive)) {
            if (progress.cancel) throw Cancelled();
            Todo t;
            t.rel = rel;
            t.pak.reset(new prey_pak::Pak());
            if (!t.pak->open(game + "/" + rel, &key, error, archive)) fail(rel + ": " + error);
            t.textures = textures_of(*t.pak);
            PakResult r;
            r.pak = rel; r.file = cache_name(rel); r.size = t.pak->size(); r.mtime = t.pak->mtime();
            std::memcpy(r.digest, t.pak->digest(), 32);
            Header h{};
            if (t.textures.empty()) continue;
            const bool valid = valid_cache(cache + "/" + r.file, r.size, r.mtime, r.digest, h);
            /* a selective conversion adds to what the file holds; another quality or source redoes it */
            if (valid && h.skip_mips == skip && (h.src_mask & mask) == mask) {
                r.done = true; r.textures = h.textures; r.entries = h.entry_count; r.bytes = h.file_bytes;
                results.push_back(r);
                continue;
            }
            t.mask = mask | (valid && h.skip_mips == skip ? h.src_mask : 0u);
            output_bytes += sizeof(Header);
            for (const Texture& x : t.textures) {
                if (progress.cancel) throw Cancelled();
                t.bytes += x.bytes;
                estimate(*t.pak, x, t.mask, true, [&](const Dds& d, uint32_t first) {
                    output_bytes += retained_bytes(d, first, skip, true);
                });
            }
            total += t.bytes;
            items += t.textures.size();
            results.push_back(r);
            todo.push_back(std::move(t));
        }
        progress.bytes_total = total;
        progress.items_total = items;
        const fs::space_info space = fs::space(cache, ec);
        log += "PREY_TEXCONV preflight output_bytes=" + std::to_string(output_bytes) + " reserve_bytes=67108864\n";
        if (!ec && space.available < output_bytes + (64ull << 20))
            fail("Not enough free space for the texture cache: about " + std::to_string(output_bytes >> 20) +
                 " MB are needed, " + std::to_string(space.available >> 20) + " MB are free");
        write_manifest(cache, results, skip);
        for (Todo& t : todo) {
            if (progress.cancel) throw Cancelled();
            progress.say(t.rel);
            PakResult* r = nullptr;
            for (auto& x : results) if (x.pak == t.rel) r = &x;
            convert_pak(*t.pak, std::move(t.textures), cache + "/" + r->file, skip, t.mask, threads, progress, *r, log);
            t.pak.reset();
            write_manifest(cache, results, skip);
        }
        progress.say("Done");
        return 0;
    } catch (const Cancelled& c) {
        error = c.what();
    } catch (const std::exception& e) {
        error = e.what();
    }
    return -1;
}

/* Removes the converter's files of the cache folder (nothing else is touched). */
int remove_cache(const std::string& cache, std::string& error) {
    std::error_code ec;
    if (!fs::exists(cache, ec)) return 0;
    for (const auto& entry : fs::directory_iterator(cache, ec)) {
        const std::string name = entry.path().filename().string();
        const bool ours = name == "manifest.json" || name == "manifest.json.tmp" || name == "scan.memo" || name == "scan.memo.tmp" || name == "scan2.memo" || name == "scan2.memo.tmp" ||
            (name.size() > 4 && name.compare(name.size() - 4, 4, SUFFIX) == 0) ||
            (name.size() > 8 && name.compare(name.size() - 8, 8, ".ptc.tmp") == 0);
        if (ours) fs::remove(entry.path(), ec);
    }
    fs::remove(cache, ec);   /* only when it is empty now */
    error.clear();
    return 0;
}

}  // namespace texconv

/* ------------------------------------------------------------------ JNI (PreyTextures) */
#if defined(__ANDROID__) && !defined(PREY_TEXCONV_CLI)
#include <android/log.h>
#include <jni.h>
namespace {
texconv::Progress g_progress;
std::string jstr(JNIEnv* env, jstring s) {
    if (!s) return "";
    const char* c = env->GetStringUTFChars(s, nullptr);
    std::string r = c ? c : "";
    if (c) env->ReleaseStringUTFChars(s, c);
    return r;
}
}  // namespace
extern "C" {
JNIEXPORT jstring JNICALL Java_com_prey_staticrecomp_launcher_PreyTextures_nativeInspect(JNIEnv* env, jclass, jstring game, jstring cache, jint skip, jstring index, jint fd) {
    std::string root = jstr(env, game);
    std::unique_ptr<zm_mount, decltype(&zm_close)> mount(index ? zm_open(fd, jstr(env, index).c_str(), root.c_str()) : nullptr, zm_close);
    if (index && !mount) return env->NewStringUTF("{\"error\":\"Cannot open game archive index\"}");
    prey_pak::Archive archive{mount.get(), fd, root + "/", texconv::lower(fs::path(root).filename().string()) == "whiplash" ? "Whiplash/" : ""};

    std::string error;
    std::string json = texconv::inspect(root, jstr(env, cache), uint32_t(std::max(0, int(skip))), error, mount ? &archive : nullptr);
    if (json.empty()) json = "{\"error\":" + texconv::json_string(error) + "}";
    return env->NewStringUTF(json.c_str());
}
JNIEXPORT jstring JNICALL Java_com_prey_staticrecomp_launcher_PreyTextures_nativeConvert(JNIEnv* env, jclass, jstring game, jstring cache,
                                                                                       jint threads, jint skip, jint mask, jstring index, jint fd) {
    std::string root = jstr(env, game);
    std::unique_ptr<zm_mount, decltype(&zm_close)> mount(index ? zm_open(fd, jstr(env, index).c_str(), root.c_str()) : nullptr, zm_close);
    if (index && !mount) return env->NewStringUTF("Cannot open game archive index");
    prey_pak::Archive archive{mount.get(), fd, root + "/", texconv::lower(fs::path(root).filename().string()) == "whiplash" ? "Whiplash/" : ""};

    g_progress.cancel = false;
    g_progress.bytes_done = 0; g_progress.bytes_total = 0;
    g_progress.items_done = 0; g_progress.items_total = 0;
    std::string error, log;
    const auto t0 = std::chrono::steady_clock::now();
    const int r = texconv::convert(root, jstr(env, cache), unsigned(threads), uint32_t(std::max(0, int(skip))),
                                   uint32_t(mask) & ALL_SOURCES, g_progress, error, log, mount ? &archive : nullptr);
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    __android_log_print(r ? ANDROID_LOG_WARN : ANDROID_LOG_INFO, "PreyTexconv", "PREY_TEXCONV result=%d seconds=%.1f error=%s", r, seconds, error.c_str());
    size_t at = 0;
    while (at < log.size()) {
        size_t end = log.find('\n', at);
        if (end == std::string::npos) end = log.size();
        __android_log_print(ANDROID_LOG_INFO, "PreyTexconv", "PREY_TEXCONV %s", log.substr(at, end - at).c_str());
        at = end + 1;
    }
    return r ? env->NewStringUTF(error.c_str()) : nullptr;
}
JNIEXPORT void JNICALL Java_com_prey_staticrecomp_launcher_PreyTextures_nativeCancel(JNIEnv*, jclass) { g_progress.cancel = true; }
JNIEXPORT jlongArray JNICALL Java_com_prey_staticrecomp_launcher_PreyTextures_nativeProgress(JNIEnv* env, jclass) {
    jlong v[4] = {jlong(g_progress.items_done.load()), jlong(g_progress.items_total.load()),
                  jlong(g_progress.bytes_done.load()), jlong(g_progress.bytes_total.load())};
    jlongArray a = env->NewLongArray(4);
    if (a) env->SetLongArrayRegion(a, 0, 4, v);
    return a;
}
JNIEXPORT jstring JNICALL Java_com_prey_staticrecomp_launcher_PreyTextures_nativeMessage(JNIEnv* env, jclass) {
    return env->NewStringUTF(g_progress.text().c_str());
}
JNIEXPORT jstring JNICALL Java_com_prey_staticrecomp_launcher_PreyTextures_nativeRemove(JNIEnv* env, jclass, jstring cache) {
    std::string error;
    return texconv::remove_cache(jstr(env, cache), error) ? env->NewStringUTF(error.c_str()) : nullptr;
}
}
#endif

/* ------------------------------------------------------------------ command line (PC and adb checks) */
#ifdef PREY_TEXCONV_CLI
#include <cmath>
namespace {
int usage() {
    std::puts("prey_texconv selftest\n"
              "prey_texconv inspect GAME CACHE\n"
              "prey_texconv convert GAME CACHE [THREADS [SKIP]]\n"
              "prey_texconv dump GAME PAK ENTRY OUT        (one decoded PAK entry)\n"
              "prey_texconv verify CACHEFILE               (index, bounds and check of every entry)\n"
              "prey_texconv quality GAME PAK COUNT         (PSNR of the targets against the BC decode)");
    return 2;
}
int selftest() {
    using prey_texcache::xxh64;
    bool ok = xxh64("", 0) == 0xef46db3751d8e999ull && xxh64("abc", 3) == 0x44bc2cf5ad770999ull;
    std::vector<uint8_t> seq(768);
    for (size_t i = 0; i < seq.size(); ++i) seq[i] = uint8_t(i);
    ok = ok && xxh64(seq.data(), seq.size()) == 0x8e03c838c596036full;
    std::printf("xxh64 %s\n", ok ? "PASS" : "FAIL");
    const bool tf = prey_crypto::twofish_self_test();
    std::printf("twofish %s\n", tf ? "PASS" : "FAIL");
    uint8_t digest[32];
    prey_crypto::sha256("abc", 3, digest);
    const bool sha = texconv::hex(digest, 32) == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad";
    std::printf("sha256 %s\n", sha ? "PASS" : "FAIL");
    /* EAC: every encoded block decodes within a small error of its BC4 source */
    double worst = 0;
    uint32_t seed = 12345;
    for (int n = 0; n < 20000; ++n) {
        uint8_t bc[8];
        for (uint8_t& b : bc) { seed = seed * 1103515245u + 12345u; b = uint8_t(seed >> 16); }
        for (int s = 0; s < 2; ++s) {
            float v[16];
            prey_eac::bc4_channel(bc, s == 1, v);
            uint8_t block[8];
            prey_eac::bc_to_eac(bc, 1, s == 1, block);
            int out[16];
            prey_eac::decode(block, s == 1, out);
            for (int i = 0; i < 16; ++i) {
                const double want = prey_eac::to_eac(v[i], s == 1), got = out[i];
                const double unit = s ? 1023.0 / 127.0 : 2047.0 / 255.0;   /* one source step */
                worst = std::max(worst, std::fabs(want - got) / unit);
            }
        }
    }
    /* random BC4 blocks are the worst case (eight arbitrary levels): only a gross failure fails here;
     * real data is measured by `quality` and the decoder is checked against texture2ddecoder */
    std::printf("eac worst error on random BC4 blocks %.2f source steps %s\n", worst, worst < 48 ? "PASS" : "FAIL");
    return ok && tf && sha && worst < 48 ? 0 : 1;
}
/* N random BC4 blocks: source, unsigned EAC block, its decode, signed EAC block, its decode
 * (8 + 8 + 32 + 8 + 32 bytes each), for tools/texcache_check.py's comparison with texture2ddecoder. */
int eacdump(int count, const std::string& out) {
    FILE* f = std::fopen(out.c_str(), "wb");
    if (!f) return 1;
    uint32_t seed = 777;
    for (int n = 0; n < count; ++n) {
        uint8_t bc[8];
        for (uint8_t& b : bc) { seed = seed * 1103515245u + 12345u; b = uint8_t(seed >> 16); }
        std::fwrite(bc, 1, 8, f);
        for (int s = 0; s < 2; ++s) {
            uint8_t block[8];
            prey_eac::bc_to_eac(bc, 1, s == 1, block);
            int v[16];
            prey_eac::decode(block, s == 1, v);
            int16_t w[16];
            for (int i = 0; i < 16; ++i) w[i] = int16_t(v[i]);
            std::fwrite(block, 1, 8, f);
            std::fwrite(w, 2, 16, f);
        }
    }
    std::fclose(f);
    return 0;
}
int dump(const std::string& game, const std::string& rel, const std::string& name, const std::string& out) {
    std::string error;
    prey_pak::Key key;
    if (!prey_pak::key_from_dll(texconv::dll_path(game), key, error)) { std::printf("%s\n", error.c_str()); return 1; }
    prey_pak::Pak pak;
    if (!pak.open(game + "/" + rel, &key, error)) { std::printf("%s\n", error.c_str()); return 1; }
    for (const auto& e : pak.entries()) {
        if (texconv::lower(e.name) != texconv::lower(name)) continue;
        std::vector<uint8_t> data;
        if (!pak.read(e, data, error)) { std::printf("%s\n", error.c_str()); return 1; }
        FILE* f = std::fopen(out.c_str(), "wb");
        if (!f) return 1;
        std::fwrite(data.data(), 1, data.size(), f);
        std::fclose(f);
        std::printf("%s %zu bytes method %u\n", e.name.c_str(), data.size(), e.method);
        return 0;
    }
    std::printf("no entry %s\n", name.c_str());
    return 1;
}
/* The layout checks of convert_texture without encoding (chunk sizes from the directory). */
int layout(const std::string& game, const std::string& rel) {
    std::string error;
    prey_pak::Key key;
    if (!prey_pak::key_from_dll(texconv::dll_path(game), key, error)) { std::printf("%s\n", error.c_str()); return 1; }
    prey_pak::Pak pak;
    if (!pak.open(game + "/" + rel, &key, error)) { std::printf("%s\n", error.c_str()); return 1; }
    unsigned ok = 0, odd = 0, other = 0;
    for (const auto& t : texconv::textures_of(pak)) {
        std::vector<uint8_t> head;
        if (!pak.read(*t.chunks[0], head, error)) { std::printf("read %s: %s\n", t.base.c_str(), error.c_str()); return 1; }
        texconv::Dds d;
        if (!texconv::parse_dds(head.data(), head.size(), t.alpha, d) || d.src == SRC_NONE) { ++other; continue; }
        const uint32_t present = uint32_t(t.chunks.size() - 1);
        auto kept = [&](uint32_t k) { uint64_t s = 0; for (uint32_t m = k; m < d.mips; ++m) s += texconv::mip_bytes(d, m) * d.layers; return s; };
        uint32_t chunks = present;
        if (d.split && head.size() < d.header + kept(chunks))
            for (uint32_t k = chunks + 1; k < d.mips; ++k)
                if (head.size() == d.header + kept(k)) { chunks = k; break; }
        const uint64_t persistent = kept(chunks);
        std::string why;
        if (present >= d.mips) why = "more chunks than mips";
        else if (head.size() < d.header + persistent) why = "header file short by " + std::to_string(d.header + persistent - head.size());
        for (uint32_t c = 1; c <= present && why.empty(); ++c)
            if (t.chunks[c]->usize != texconv::mip_bytes(d, chunks - c) * d.layers) why = "chunk " + std::to_string(c) + " size";
        if (why.empty()) { ++ok; continue; }
        ++odd;
        std::printf("odd %s%s %s %ux%u mips=%u layers=%u chunks=%u split=%d: %s\n", t.base.c_str(), t.alpha ? " (alpha)" : "", src_name(d.src),
                    d.w, d.h, d.mips, d.layers, chunks, int(d.split), why.c_str());
    }
    std::printf("layout %s: ok=%u odd=%u not-bc=%u\n", rel.c_str(), ok, odd, other);
    return 0;
}
int verify(const std::string& path) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return 1;
    std::vector<uint8_t> all;
    uint8_t buf[1 << 16];
    for (size_t n; (n = std::fread(buf, 1, sizeof buf, f)) > 0;) all.insert(all.end(), buf, buf + n);
    std::fclose(f);
    if (all.size() < sizeof(Header)) return 1;
    Header h;
    std::memcpy(&h, all.data(), sizeof h);
    if (const char* reason = validate_index(h, all.size(), [&](uint64_t pos, Entry* out, size_t n) {
        std::memcpy(out, all.data() + pos, n); return true;
    })) { std::fprintf(stderr, "%s: %s\n", path.c_str(), reason); return 1; }
    const Entry* e = reinterpret_cast<const Entry*>(all.data() + h.index_offset);
    bool ok = true;
    uint64_t per[8] = {}, bytes[8] = {};
    for (uint32_t i = 0; i < h.entry_count && ok; ++i) {
        const uint64_t n = dst_bytes(Dst(e[i].dst), e[i].width, e[i].height);
        ok = e[i].offset + n <= h.index_offset && uint32_t(xxh64(all.data() + e[i].offset, size_t(n))) == e[i].dst_check &&
             dst_of(Src(e[i].src)) == e[i].dst && e[i].src_bytes == src_bytes(Src(e[i].src), e[i].width, e[i].height) &&
             (i == 0 || entry_less(e[i - 1], e[i]));
        if (e[i].dst < 8) { ++per[e[i].dst]; bytes[e[i].dst] += n; }
    }
    std::printf("%s entries=%u textures=%u skip=%u bytes=%llu %s\n", path.c_str(), h.entry_count, h.textures, h.skip_mips,
                (unsigned long long)h.file_bytes, ok ? "PASS" : "FAIL");
    for (int d = 1; d < 7; ++d)
        if (per[d]) std::printf("  %s: %llu entries, %llu bytes\n", dst_name(Dst(d)), (unsigned long long)per[d], (unsigned long long)bytes[d]);
    return ok ? 0 : 1;
}
/* PSNR of each target against the BC decode, on the largest mip of at most 512 texels of COUNT textures
 * of a PAK; colour sources also with ASTC 5x5 and 4x4 for comparison. */
double colour_psnr(const uint8_t* blocks, Src src, uint32_t w, uint32_t h, const uint8_t* rgba) {
    double se = 0;
    size_t samples = 0;
    const uint32_t bw = (w + 3) / 4;
    for (uint32_t by = 0; by < (h + 3) / 4; ++by)
        for (uint32_t bx = 0; bx < bw; ++bx) {
            uint8_t ref[16][4];
            const uint8_t* b = blocks + (size_t(by) * bw + bx) * src_block_bytes(src);
            if (src == SRC_BC1) bcdec_bc1(b, ref, 16); else if (src == SRC_BC2) bcdec_bc2(b, ref, 16);
            else if (src == SRC_BC3) bcdec_bc3(b, ref, 16); else bcdec_bc7(b, ref, 16);
            for (uint32_t y = 0; y < 4 && by * 4 + y < h; ++y)
                for (uint32_t x = 0; x < 4 && bx * 4 + x < w; ++x)
                    for (int c = 0; c < 4; ++c) {
                        const double dd = double(ref[y * 4 + x][c]) - rgba[(size_t(by * 4 + y) * w + bx * 4 + x) * 4 + c];
                        se += dd * dd; ++samples;
                    }
        }
    const double mse = se / double(std::max<size_t>(1, samples));
    return mse == 0 ? 99 : 10 * std::log10(255.0 * 255.0 / mse);
}
/* ASTC encode + decode at another block size (the experiment), RGBA8 of the decode. */
std::vector<uint8_t> astc_roundtrip(const uint8_t* blocks, Src src, bool srgb, uint32_t w, uint32_t h, unsigned edge, double& ms) {
    std::vector<uint8_t> rgba(size_t(w) * h * 4);
    const uint32_t bw = (w + 3) / 4;
    for (uint32_t by = 0; by < (h + 3) / 4; ++by)
        for (uint32_t bx = 0; bx < bw; ++bx) {
            uint8_t ref[16][4];
            const uint8_t* b = blocks + (size_t(by) * bw + bx) * src_block_bytes(src);
            if (src == SRC_BC1) bcdec_bc1(b, ref, 16); else if (src == SRC_BC2) bcdec_bc2(b, ref, 16);
            else if (src == SRC_BC3) bcdec_bc3(b, ref, 16); else bcdec_bc7(b, ref, 16);
            for (uint32_t y = 0; y < 4 && by * 4 + y < h; ++y)
                std::memcpy(&rgba[(size_t(by * 4 + y) * w + bx * 4) * 4], ref[y * 4], std::min(4u, w - bx * 4) * 4);
        }
    astcenc_config config;
    astcenc_context* ctx = nullptr;
    astcenc_config_init(srgb ? ASTCENC_PRF_LDR_SRGB : ASTCENC_PRF_LDR, edge, edge, 1, ASTCENC_PRE_FAST, 0, &config);
    astcenc_context_alloc(&config, 1, &ctx, nullptr);
    std::vector<uint8_t> out(size_t((w + edge - 1) / edge) * ((h + edge - 1) / edge) * 16);
    void* slice = rgba.data();
    astcenc_image image{w, h, 1, ASTCENC_TYPE_U8, &slice};
    const astcenc_swizzle swz{ASTCENC_SWZ_R, ASTCENC_SWZ_G, ASTCENC_SWZ_B, ASTCENC_SWZ_A};
    const auto t0 = std::chrono::steady_clock::now();
    astcenc_compress_image(ctx, &image, &swz, out.data(), out.size(), 0);
    ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    astcenc_decompress_image(ctx, out.data(), out.size(), &image, &swz, 0);
    astcenc_context_free(ctx);
    return rgba;
}
int quality(const std::string& game, const std::string& rel, int count) {
    std::string error;
    prey_pak::Key key;
    if (!prey_pak::key_from_dll(texconv::dll_path(game), key, error)) { std::printf("%s\n", error.c_str()); return 1; }
    prey_pak::Pak pak;
    if (!pak.open(game + "/" + rel, &key, error)) { std::printf("%s\n", error.c_str()); return 1; }
    auto list = texconv::textures_of(pak);
    texconv::Encoder enc;
    std::atomic<bool> never{false};
    double sum[16][3] = {}, n[16] = {}, texels[16] = {}, time[16][3] = {};
    int done = 0;
    for (size_t i = 0; i < list.size() && done < count; i += std::max<size_t>(1, list.size() / size_t(count))) {
        const auto& t = list[i];
        std::vector<uint8_t> head, chunk;
        if (!pak.read(*t.chunks[0], head, error)) continue;
        texconv::Dds d;
        if (!texconv::parse_dds(head.data(), head.size(), t.alpha, d) || d.src == SRC_NONE || dst_of(d.src) == DST_NONE) continue;
        const uint32_t chunks = uint32_t(t.chunks.size() - 1);
        uint32_t m = 0;
        while (m + 1 < d.mips && std::max(d.w >> m, d.h >> m) > 512) ++m;
        const uint8_t* blocks;
        if (m < chunks) {
            if (!pak.read(*t.chunks[chunks - m], chunk, error) || chunk.size() != texconv::mip_bytes(d, m) * d.layers) continue;
            blocks = chunk.data();
        } else {
            uint64_t at = d.header;
            for (uint32_t k = chunks; k < m; ++k) at += texconv::mip_bytes(d, k);
            if (head.size() < at + texconv::mip_bytes(d, m)) continue;
            blocks = head.data() + at;
        }
        const uint32_t w = std::max(1u, d.w >> m), h = std::max(1u, d.h >> m);
        if (w < 16 || h < 16) continue;
        const Dst dst = dst_of(d.src);
        if (dst == DST_ASTC4_HDR) continue;
        const auto t0 = std::chrono::steady_clock::now();
        std::vector<uint8_t> out = enc.encode(d.src, d.srgb, blocks, w, h, never);
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        double psnr[3] = {0, 0, 0}, mss[3] = {ms, 0, 0};
        if (dst == DST_ASTC6) {
            astcenc_config config;
            astcenc_context* ctx = nullptr;
            astcenc_config_init(d.srgb ? ASTCENC_PRF_LDR_SRGB : ASTCENC_PRF_LDR, 6, 6, 1, ASTCENC_PRE_FAST, ASTCENC_FLG_DECOMPRESS_ONLY, &config);
            astcenc_context_alloc(&config, 1, &ctx, nullptr);
            std::vector<uint8_t> rgba(size_t(w) * h * 4);
            void* slice = rgba.data();
            astcenc_image image{w, h, 1, ASTCENC_TYPE_U8, &slice};
            const astcenc_swizzle swz{ASTCENC_SWZ_R, ASTCENC_SWZ_G, ASTCENC_SWZ_B, ASTCENC_SWZ_A};
            astcenc_decompress_image(ctx, out.data(), out.size(), &image, &swz, 0);
            astcenc_context_free(ctx);
            psnr[0] = colour_psnr(blocks, d.src, w, h, rgba.data());
            psnr[1] = colour_psnr(blocks, d.src, w, h, astc_roundtrip(blocks, d.src, d.srgb, w, h, 5, mss[1]).data());
            psnr[2] = colour_psnr(blocks, d.src, w, h, astc_roundtrip(blocks, d.src, d.srgb, w, h, 4, mss[2]).data());
        } else {
            double se = 0;
            size_t samples = 0;
            const int channels = (dst == DST_EAC_RG11 || dst == DST_EAC_RG11S) ? 2 : 1;
            const bool sgn = dst == DST_EAC_R11S || dst == DST_EAC_RG11S;
            const size_t blocks_n = size_t((w + 3) / 4) * ((h + 3) / 4);
            for (size_t b = 0; b < blocks_n; ++b)
                for (int c = 0; c < channels; ++c) {
                    float v[16];
                    prey_eac::bc4_channel(blocks + b * 8 * channels + 8 * c, sgn, v);
                    int got[16];
                    prey_eac::decode(out.data() + b * 8 * channels + 8 * c, sgn, got);
                    for (int k = 0; k < 16; ++k) {
                        const double back = sgn ? got[k] * 127.0 / 1023.0 : got[k] * 255.0 / 2047.0;
                        se += (back - v[k]) * (back - v[k]); ++samples;
                    }
                }
            const double mse = se / double(std::max<size_t>(1, samples));
            psnr[0] = mse == 0 ? 99 : 10 * std::log10((sgn ? 254.0 * 254.0 : 255.0 * 255.0) / mse);
        }
        for (int k = 0; k < 3; ++k) { sum[d.src][k] += psnr[k]; time[d.src][k] += mss[k]; }
        n[d.src] += 1;
        texels[d.src] += double(w) * h;
        std::printf("%-64s %-9s %4ux%-4u -> %-14s psnr=%.2f", t.base.c_str(), src_name(d.src), w, h, dst_name(dst), psnr[0]);
        if (dst == DST_ASTC6) std::printf(" (5x5 %.2f, 4x4 %.2f)", psnr[1], psnr[2]);
        std::printf(" ms=%.1f\n", ms);
        ++done;
    }
    for (int s = 1; s <= 10; ++s) {
        if (!n[s]) continue;
        std::printf("mean %s -> %s: %.2f dB over %.0f textures, %.1f Mtexel/s", src_name(Src(s)), dst_name(dst_of(Src(s))), sum[s][0] / n[s], n[s],
                    texels[s] / 1e3 / std::max(1e-9, time[s][0]));
        if (dst_of(Src(s)) == DST_ASTC6)
            std::printf("; ASTC 5x5 %.2f dB %.1f Mtexel/s; ASTC 4x4 %.2f dB %.1f Mtexel/s", sum[s][1] / n[s], texels[s] / 1e3 / std::max(1e-9, time[s][1]),
                        sum[s][2] / n[s], texels[s] / 1e3 / std::max(1e-9, time[s][2]));
        std::printf("\n");
    }
    return 0;
}
}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return usage();
    const std::string cmd = argv[1];
    if (cmd == "selftest") return selftest();
    if (cmd == "inspect" && (argc == 4 || argc == 5)) {
        std::string error;
        const std::string json = texconv::inspect(argv[2], argv[3], argc > 4 ? uint32_t(std::atoi(argv[4])) : 0, error);
        std::printf("%s\n", json.empty() ? error.c_str() : json.c_str());
        return json.empty();
    }
    if (cmd == "convert" && argc >= 4) {
        texconv::Progress progress;
        std::string error, log;
        const unsigned threads = argc > 4 ? unsigned(std::atoi(argv[4])) : 3;
        const uint32_t skip = argc > 5 ? uint32_t(std::atoi(argv[5])) : 0;
        std::atomic<bool> running{true};
        std::thread reporter([&] {
            while (running) {
                std::this_thread::sleep_for(std::chrono::seconds(10));
                if (!running) break;
                std::printf("progress %llu/%llu textures %llu/%llu MB %s\n", (unsigned long long)progress.items_done, (unsigned long long)progress.items_total,
                            (unsigned long long)(progress.bytes_done >> 20), (unsigned long long)(progress.bytes_total >> 20), progress.text().c_str());
                std::fflush(stdout);
            }
        });
        const auto t0 = std::chrono::steady_clock::now();
        const uint32_t mask = argc > 6 ? uint32_t(std::strtoul(argv[6], nullptr, 0)) & ALL_SOURCES : ALL_SOURCES;
        const int r = texconv::convert(argv[2], argv[3], threads, skip, mask, progress, error, log);
        const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        running = false;
        reporter.join();
        std::printf("%sPREY_TEXCONV result=%d seconds=%.1f %s\n", log.c_str(), r, seconds, error.c_str());
        return r ? 1 : 0;
    }
    if (cmd == "dump" && argc == 6) return dump(argv[2], argv[3], argv[4], argv[5]);
    if (cmd == "verify" && argc == 3) return verify(argv[2]);
    if (cmd == "layout" && argc == 4) return layout(argv[2], argv[3]);
    if (cmd == "eacdump" && argc == 4) return eacdump(std::atoi(argv[2]), argv[3]);
    if (cmd == "quality" && argc == 5) return quality(argv[2], argv[3], std::atoi(argv[4]));
    return usage();
}
#endif
