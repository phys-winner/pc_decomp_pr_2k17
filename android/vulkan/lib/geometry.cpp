/* Reduced index buffers are private to exact world draws. Game resources keep their original bytes. */
#include "native_worker.h"
#include "geometry.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <thread>
#include <tuple>
#include <vector>
#include <pthread.h>
#include <strings.h>
#include <sys/resource.h>
#include <time.h>
#include <unistd.h>
#include "context.h"
#include "meshoptimizer.h"
#include "rdvk.h"

namespace rdvk {
namespace geometry {
std::atomic<bool> drawing{false};

namespace {
constexpr unsigned MIN_INDICES = 600;               /* 200 triangles: smaller ranges are not worth a job */
constexpr uint32_t PAGE_BYTES = 4096;
constexpr uint32_t MAX_JOB_BYTES = 8u << 20;
constexpr unsigned MAX_PENDING = 6;
constexpr uint32_t APPEND_ALIGNED = 0xFFFFFFFFu, TOPOLOGY_TRIANGLELIST = 4;

/* DXGI formats of vertex attributes. */
enum : uint32_t {
    F_RGBA32_FLOAT = 2, F_RGBA32_UINT = 3, F_RGBA32_SINT = 4, F_RGB32_FLOAT = 6, F_RGB32_UINT = 7, F_RGB32_SINT = 8,
    F_RGBA16_FLOAT = 10, F_RGBA16_UNORM = 11, F_RGBA16_UINT = 12, F_RGBA16_SNORM = 13, F_RGBA16_SINT = 14,
    F_RG32_FLOAT = 16, F_RG32_UINT = 17, F_RG32_SINT = 18, F_RGB10A2_UNORM = 24, F_RGB10A2_UINT = 25, F_RG11B10_FLOAT = 26,
    F_RGBA8_UNORM = 28, F_RGBA8_UINT = 30, F_RGBA8_SNORM = 31, F_RGBA8_SINT = 32,
    F_RG16_FLOAT = 34, F_RG16_UNORM = 35, F_RG16_UINT = 36, F_RG16_SNORM = 37, F_RG16_SINT = 38,
    F_R32_FLOAT = 41, F_R32_UINT = 42, F_R32_SINT = 43, F_RG8_UNORM = 49, F_RG8_UINT = 50, F_RG8_SNORM = 51, F_RG8_SINT = 52,
    F_R16_FLOAT = 54, F_R16_UNORM = 56, F_R16_UINT = 57, F_R16_SNORM = 58, F_R16_SINT = 59,
    F_R8_UNORM = 61, F_R8_UINT = 62, F_R8_SNORM = 63, F_R8_SINT = 64, F_BGRA8_UNORM = 87,
};

struct Element { bool present = false; unsigned slot = 0, offset = 0; uint32_t format = 0; };
enum class Eligibility { Static, Unsupported, Skinned, Instanced };
struct Layout { Element position, normal, uv; uint64_t id; Eligibility eligibility; };
std::atomic<size_t> shadow_bytes{0};
size_t budget;
std::atomic<uint64_t> missed_pages{0};
std::atomic<bool> page_pressure{false};
std::atomic<uint64_t> ib_page_demand{0}, vb_page_demand{0};
std::atomic<uint64_t> ib_page_misses{0}, vb_page_misses{0};

bool reserve_shadow(size_t bytes, bool pool = false) {
    // Leave room for at least one pair of job snapshots when a large level fills the pool budget.
    const size_t limit = pool ? budget - std::min(budget / 4, size_t(2 * MAX_JOB_BYTES)) : budget;
    size_t used = shadow_bytes.load(std::memory_order_relaxed);
    do {
        if (used + bytes > limit) return false;
    } while (!shadow_bytes.compare_exchange_weak(used, used + bytes, std::memory_order_relaxed));
    return true;
}

struct Work {
    std::vector<uint8_t> vertices;
    std::vector<uint32_t> indices;
    Layout layout;
    uint32_t low, stride;
    float error;
};
struct Output {
    std::vector<uint32_t> indices;
    size_t reserved = 0;
    ~Output() { shadow_bytes -= reserved; }
    std::atomic<bool> done{false};
};
struct Job { Work work; std::shared_ptr<Output> output; };
struct Key {
    uint32_t begin, count, width;
    uint64_t vertices, layout;
    uint32_t offset, stride;
    int32_t base;
    auto fields() const { return std::tie(begin, count, width, vertices, layout, offset, stride, base); }
    bool operator<(const Key& other) const { return fields() < other.fields(); }
};
struct Shadow;
struct Atom;
using Dependencies = std::multimap<uint32_t, Atom*>;
struct Atom {
    const Key* key;
    Shadow *ib, *vb;
    Dependencies::iterator vertex_link;
    uint32_t vertex_end;
    std::shared_ptr<Output> output;
    Buffer* reduced = nullptr;
    uint32_t count = 0;
    unsigned uses = 0;
    bool missing_vertices = false;
    ~Atom();
};
struct Shadow {
    uint64_t id;
    bool source, pool;
    bool index = false;
    bool mapping = false, gpu_written = false;
    std::map<uint32_t, std::unique_ptr<uint8_t[]>> pages;

    void read(uint32_t offset, uint32_t size, void* dst) const {
        auto* out = static_cast<uint8_t*>(dst);
        auto page = pages.find(offset / PAGE_BYTES);
        while (size) {
            uint32_t within = offset % PAGE_BYTES;
            uint32_t n = std::min(size, PAGE_BYTES - within);
            memcpy(out, page->second.get() + within, n);
            out += n; size -= n; offset += n; ++page;
        }
    }

    void store(uint32_t offset, uint32_t size, const uint8_t* src) {
        while (size) {
            uint32_t within = offset % PAGE_BYTES;
            uint32_t n = std::min(size, PAGE_BYTES - within);
            auto it = pages.lower_bound(offset / PAGE_BYTES);
            if (it == pages.end() || it->first != offset / PAGE_BYTES) {
                ++(index ? ib_page_demand : vb_page_demand);
                if (!reserve_shadow(PAGE_BYTES, true)) {
                    ++missed_pages;
                    ++(index ? ib_page_misses : vb_page_misses);
                    // Latch pressure: later stable reduced draws can reclaim VB pages even
                    // when the pool is just below its ceiling or pressure arrived after use 8.
                    page_pressure.store(true, std::memory_order_relaxed);
                    offset += n; size -= n; src += n;
                    continue;
                }
                it = pages.emplace_hint(it, offset / PAGE_BYTES, std::unique_ptr<uint8_t[]>(new uint8_t[PAGE_BYTES]));
            }
            memcpy(it->second.get() + within, src, n);
            mark(offset, offset + n, true);
            offset += n; size -= n; src += n;
        }
    }

    // Only retire whole pages inside a completed range under pressure. Dependencies survive:
    // subsequent GPU/CPU writes still invalidate every private IB built from these bytes.
    void retire(uint32_t begin, uint32_t end) {
        auto it = pages.lower_bound((uint64_t(begin) + PAGE_BYTES - 1) / PAGE_BYTES);
        while (it != pages.end() && it->first < end / PAGE_BYTES) {
            uint32_t start = it->first * PAGE_BYTES;
            mark(start, start + PAGE_BYTES, false);
            it = pages.erase(it);
            shadow_bytes -= PAGE_BYTES;
        }
    }
    std::map<Key, Atom> atoms;
    Dependencies dependents;
    // Disjoint, merged half-open intervals of known bytes. A new zero-filled pool starts empty.
    std::map<uint32_t, uint32_t> spans;

    bool known(uint32_t begin, uint32_t end) const {
        auto after = spans.upper_bound(begin);
        return after != spans.begin() && std::prev(after)->second >= end;
    }
    void mark(uint32_t begin, uint32_t end, bool valid) {
        auto it = spans.lower_bound(begin);
        if (it != spans.begin() && std::prev(it)->second >= begin) --it;
        while (it != spans.end() && it->first <= end) {
            auto [left, right] = *it;
            it = spans.erase(it);
            if (valid) {
                begin = std::min(begin, left);
                end = std::max(end, right);
            } else {
                if (left < begin) spans.emplace(left, begin);
                if (right > end) spans.emplace(end, right);
            }
        }
        if (valid) spans.emplace(begin, end);
    }
    void invalidate(uint32_t begin, uint32_t end) {
        // Job inputs are capped, so even overlapping draws only require a bounded lookback.
        uint32_t earliest = begin > MAX_JOB_BYTES ? begin - MAX_JOB_BYTES : 0;
        for (auto it = atoms.lower_bound(Key{earliest}); it != atoms.end();) {
            const Key& k = it->first;
            if (k.begin >= end) break;
            if (k.begin + k.count * k.width > begin) it = atoms.erase(it);
            else ++it;
        }
        auto it = dependents.lower_bound(earliest);
        while (it != dependents.end() && it->first < end) {
            Atom* a = (it++)->second;
            if (a->vertex_end > begin) a->ib->atoms.erase(*a->key);
        }
    }
};
Atom::~Atom() {
    vb->dependents.erase(vertex_link);
    if (reduced) release(reduced);
}
Shadow* shadow(const Buffer* b) { return b ? static_cast<Shadow*>(b->geometry) : nullptr; }
std::atomic<uint64_t> next_id{1};
std::atomic<unsigned> pools{0};
float pixels;
std::mutex queue_lock;
std::condition_variable queue_signal;
std::deque<Job> jobs;
std::atomic<unsigned> pending{0};
std::atomic<uint64_t> worker_us{0};
uint64_t stat_jobs, stat_ready, stat_skipped, stat_before, stat_after, frame_before, frame_after, frame;
float property_pixels() {
    static const float value = [] {
        std::string text = property("debug.fp.geometry");
        return text.empty() ? -1.0f : strtof(text.c_str(), nullptr);
    }();
    return value;
}
/* Prey's launcher option "Model detail" (PORT_OPTION_MODEL_DETAIL, debug.prey.geometry):
 * 0 auto (= full), 1 full meshes, 2 high (25 px), 3 medium (100), 4 low (250), 5 lowest (500);
 * debug.fp.geometry=N pixels overrides it, as on the DXVK path (android/dxvk/mobile_geometry.inc). */
float error_pixels() {
    float forced = property_pixels();
    if (forced >= 0.0f) return forced;
    int level = host->geometry_detail ? host->geometry_detail() : 1;
    static const float table[] = {0.0f, 0.0f, 25.0f, 100.0f, 250.0f, 500.0f};
    return level >= 0 && level <= 5 ? table[level] : 0.0f;
}

float bound_of(float pixels) {
    uint32_t width = 0, height = 0, refresh = 0;
    if (!host->display_mode || !host->display_mode(&width, &height, &refresh) || !height) height = 720;
    float bound = pixels / float(height);
    return bound < 0.01f ? 0.01f : bound > 1.0f ? 1.0f : bound;
}

/* ---- vertex attribute decoding (only what the simplifier needs) ---- */
float half_float(uint16_t h) {
    uint32_t sign = uint32_t(h >> 15) << 31, exponent = (h >> 10) & 31, mantissa = h & 1023u, bits;
    if (!exponent) {
        if (!mantissa) bits = sign;
        else { int shift = 0; while (!(mantissa & 1024u)) { mantissa <<= 1; ++shift; } bits = sign | uint32_t(113 - shift) << 23 | (mantissa & 1023u) << 13; }
    } else if (exponent == 31) bits = sign | 0x7f800000u | mantissa << 13;
    else bits = sign | (exponent + 112) << 23 | mantissa << 13;
    float value; memcpy(&value, &bits, 4); return value;
}
unsigned format_bytes(uint32_t format) {
    switch (format) {
    case F_RGBA32_FLOAT: case F_RGBA32_UINT: case F_RGBA32_SINT: return 16;
    case F_RGB32_FLOAT: case F_RGB32_UINT: case F_RGB32_SINT: return 12;
    case F_RGBA16_FLOAT: case F_RGBA16_UNORM: case F_RGBA16_UINT: case F_RGBA16_SNORM: case F_RGBA16_SINT:
    case F_RG32_FLOAT: case F_RG32_UINT: case F_RG32_SINT: return 8;
    case F_RGB10A2_UNORM: case F_RGB10A2_UINT: case F_RG11B10_FLOAT:
    case F_RGBA8_UNORM: case F_RGBA8_UINT: case F_RGBA8_SNORM: case F_RGBA8_SINT: case F_BGRA8_UNORM:
    case F_RG16_FLOAT: case F_RG16_UNORM: case F_RG16_UINT: case F_RG16_SNORM: case F_RG16_SINT:
    case F_R32_FLOAT: case F_R32_UINT: case F_R32_SINT: return 4;
    case F_RG8_UNORM: case F_RG8_UINT: case F_RG8_SNORM: case F_RG8_SINT:
    case F_R16_FLOAT: case F_R16_UNORM: case F_R16_UINT: case F_R16_SNORM: case F_R16_SINT: return 2;
    case F_R8_UNORM: case F_R8_UINT: case F_R8_SNORM: case F_R8_SINT: return 1;
    default: return 0;
    }
}
bool decode_normal(const uint8_t* p, uint32_t format, float out[3]) {
    switch (format) {
    case F_RGB32_FLOAT: case F_RGBA32_FLOAT: memcpy(out, p, 12); break;
    case F_RGBA16_SNORM: { int16_t v[3]; memcpy(v, p, 6); for (int i = 0; i < 3; ++i) out[i] = float(v[i]) / 32767.0f; break; }
    case F_RGBA16_FLOAT: { uint16_t v[3]; memcpy(v, p, 6); for (int i = 0; i < 3; ++i) out[i] = half_float(v[i]); break; }
    case F_RGBA8_SNORM: for (int i = 0; i < 3; ++i) out[i] = float(int8_t(p[i])) / 127.0f; break;
    case F_RGBA8_UNORM: for (int i = 0; i < 3; ++i) out[i] = float(p[i]) / 127.5f - 1.0f; break;
    case F_RGB10A2_UNORM: { uint32_t v; memcpy(&v, p, 4); for (int i = 0; i < 3; ++i) out[i] = float((v >> (10 * i)) & 1023u) / 511.5f - 1.0f; break; }
    default: return false;
    }
    float length = sqrtf(out[0] * out[0] + out[1] * out[1] + out[2] * out[2]);
    if (!(length > 1e-6f) || !std::isfinite(length)) return false;
    for (int i = 0; i < 3; ++i) out[i] /= length;
    return true;
}
bool decode_uv(const uint8_t* p, uint32_t format, float out[2]) {
    switch (format) {
    case F_RG32_FLOAT: case F_RGB32_FLOAT: case F_RGBA32_FLOAT: memcpy(out, p, 8); break;
    case F_RG16_FLOAT: case F_RGBA16_FLOAT: { uint16_t v[2]; memcpy(v, p, 4); out[0] = half_float(v[0]); out[1] = half_float(v[1]); break; }
    case F_RG16_SNORM: case F_RGBA16_SNORM: { int16_t v[2]; memcpy(v, p, 4); out[0] = float(v[0]) / 32767.0f; out[1] = float(v[1]) / 32767.0f; break; }
    case F_RG16_UNORM: case F_RGBA16_UNORM: { uint16_t v[2]; memcpy(v, p, 4); out[0] = float(v[0]) / 65535.0f; out[1] = float(v[1]) / 65535.0f; break; }
    default: return false;
    }
    return std::isfinite(out[0]) && std::isfinite(out[1]);
}

/* ---- worker ---- */
std::vector<uint32_t> simplify(Work& job) {
    const Layout& layout = job.layout;
    size_t vertices = job.vertices.size() / job.stride;
    bool normals = layout.normal.present && layout.normal.slot == layout.position.slot;
    bool uvs = layout.uv.present && layout.uv.slot == layout.position.slot;
    std::vector<float> positions(vertices * 3), attributes((normals || uvs) ? vertices * 5 : 0);
    for (size_t v = 0; v < vertices; ++v) {
        const uint8_t* vertex = job.vertices.data() + v * job.stride;
        const uint8_t* src = vertex + layout.position.offset;
        float* xyz = positions.data() + v * 3;
        if (layout.position.format == F_RGBA16_FLOAT || layout.position.format == F_RGBA16_UNORM ||
            layout.position.format == F_RGBA16_SNORM) {
            uint16_t packed[3];
            memcpy(packed, src, sizeof(packed));
            for (unsigned i = 0; i < 3; ++i) {
                if (layout.position.format == F_RGBA16_FLOAT) xyz[i] = half_float(packed[i]);
                else if (layout.position.format == F_RGBA16_UNORM) xyz[i] = packed[i] / 65535.f;
                else xyz[i] = std::max(-1.f, int16_t(packed[i]) / 32767.f);
            }
        } else if (layout.position.format == F_RGB10A2_UNORM) {
            uint32_t packed;
            memcpy(&packed, src, sizeof(packed));
            for (unsigned i = 0; i < 3; ++i) xyz[i] = ((packed >> (10*i)) & 1023u) / 1023.f;
        } else memcpy(xyz, src, 12);
        if (!(fabsf(xyz[0]) <= 1e6f && fabsf(xyz[1]) <= 1e6f && fabsf(xyz[2]) <= 1e6f)) {
            diag(Diag::Position, "vertex=%zu stride=%u dxgi=%u xyz=%g,%g,%g", v+job.low, job.stride, layout.position.format, xyz[0],xyz[1],xyz[2]);
            if (!std::isfinite(xyz[0]) || !std::isfinite(xyz[1]) || !std::isfinite(xyz[2])) return {};
        }
        if (!normals && !uvs) continue;
        float* a = &attributes[v * 5];
        if (normals && !decode_normal(vertex + layout.normal.offset, layout.normal.format, a)) normals = false;
        if (uvs && !decode_uv(vertex + layout.uv.offset, layout.uv.format, a + 3)) uvs = false;
    }
    if (uvs && !normals) for (size_t v = 0; v < vertices; ++v) { attributes[v * 5] = attributes[v * 5 + 1] = attributes[v * 5 + 2] = 0; }
    if (normals && !uvs) for (size_t v = 0; v < vertices; ++v) { attributes[v * 5 + 3] = attributes[v * 5 + 4] = 0; }
    auto& local = job.indices;
    for (uint32_t& index : local) index -= job.low;
    std::vector<uint32_t> result(local.size());
    /* Shading and texture seams cost error; the weights are relative to the size of the mesh. */
    const float weights[5] = {0.25f, 0.25f, 0.25f, 0.5f, 0.5f};
    float reached = 0;
    size_t kept = meshopt_simplifyWithAttributes(result.data(), local.data(), local.size(), positions.data(), vertices, 12,
        (normals || uvs) ? attributes.data() : nullptr, 20, weights, (normals || uvs) ? 5 : 0, nullptr, (local.size() / 6) * 3, job.error,
        meshopt_SimplifyErrorAbsolute | meshopt_SimplifyLockBorder | meshopt_SimplifySparse, &reached);
    result.resize(kept);
    for (uint32_t& index : result) index += job.low;
    return result;
}
void worker_main() {
    pthread_setname_np(pthread_self(), "fp-geometry");
    native_worker("rdvk-geometry");
    setpriority(PRIO_PROCESS, gettid(), 10);       /* never competes with the game's own threads */
    for (;;) {
        Job job;
        { std::unique_lock<std::mutex> guard(queue_lock); queue_signal.wait(guard, [] { return !jobs.empty(); }); job = std::move(jobs.front()); jobs.pop_front(); }
        if (job.output.use_count() > 1) {
            auto start = std::chrono::steady_clock::now();
            job.output->indices = simplify(job.work);
            worker_us += std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - start).count();
            job.output->done.store(true, std::memory_order_release);
        }
        size_t copied = job.work.vertices.size() + job.work.indices.size() * sizeof(uint32_t);
        job.work = Work{};
        shadow_bytes -= copied;
        job.output.reset();
        pending.fetch_sub(1, std::memory_order_relaxed);
    }
}
} // namespace

void init() {
    pixels = error_pixels();
    budget = size_t(64) << 20;
    auto override_mb = property("debug.fp.geometry_shadow_mb");
    if (!override_mb.empty()) {
        char* end;
        long mb = strtol(override_mb.c_str(), &end, 10);
        if (!*end && mb >= 0 && mb <= 1024) budget = size_t(mb) << 20;
    }
    drawing.store(pixels > 0, std::memory_order_relaxed);
    log("RDVK_GEOMETRY error_pixels=%.1f shadow_cap=%zu", double(pixels), budget);
}

void buffer_created(Buffer* b, const d3d::BUFFER_DESC& d, const void* data) {
    if (!drawing.load(std::memory_order_relaxed)) return;
    unsigned bind = d.BindFlags;
    unsigned role = bind & (d3d::BIND_VERTEX_BUFFER | d3d::BIND_INDEX_BUFFER);
    if (bind & ~(d3d::BIND_VERTEX_BUFFER | d3d::BIND_INDEX_BUFFER | d3d::BIND_SHADER_RESOURCE)) return;
    bool source = b->dynamic || b->staging;
    if (source) {
        if (!(d.CPUAccessFlags & d3d::CPU_ACCESS_WRITE) || (b->dynamic ? !role : bind != 0)) return;
    } else {
        if ((role != d3d::BIND_VERTEX_BUFFER && role != d3d::BIND_INDEX_BUFFER) || d.CPUAccessFlags ||
            (d.MiscFlags & ~d3d::MISC_BUFFER_ALLOW_RAW_VIEWS) || d.ByteWidth < MIN_INDICES * 2 ||
            (!data && d.Usage != d3d::USAGE_DEFAULT)) return;

    }
    auto* s = new Shadow;
    s->id = next_id++;
    s->source = source;
    s->pool = !source && !data;
    s->index = (role & d3d::BIND_INDEX_BUFFER) != 0;
    if (s->pool) ++pools;
    if (data) {
        if (source) s->mark(0, d.ByteWidth, true);
        else s->store(0, d.ByteWidth, static_cast<const uint8_t*>(data));
    }
    b->geometry = s;
}

void layout_created(InputLayout* object, const d3d::INPUT_ELEMENT_DESC* descs, uint32_t count) {
    if (!drawing.load(std::memory_order_relaxed)) return;
    Layout layout{};
    uint32_t next[16]{};
    bool supported = true, skinned = false, instanced = false;
    for (uint32_t i = 0; i < count; ++i) {
        const auto& d = descs[i];
        const char* name = reinterpret_cast<const char*>(d.SemanticName);
        instanced |= d.InputSlotClass != 0;
        if (!name || d.InputSlot >= 16) { supported = false; continue; }
        uint32_t offset = d.AlignedByteOffset == APPEND_ALIGNED ? (next[d.InputSlot] + 3u) & ~3u : d.AlignedByteOffset;
        if (offset > 2048 || !format_bytes(d.Format)) supported = false;
        next[d.InputSlot] = offset + format_bytes(d.Format);
        Element e{true, d.InputSlot, offset, d.Format};
        if (!strcasecmp(name, "POSITION")) {
            if (d.SemanticIndex || layout.position.present) supported = false;
            else layout.position = e;
            if (d.Format != F_RGB32_FLOAT && d.Format != F_RGBA32_FLOAT && d.Format != F_RGBA16_FLOAT &&
                d.Format != F_RGBA16_SNORM && d.Format != F_RGBA16_UNORM && d.Format != F_RGB10A2_UNORM) supported = false;
        } else if (!strcasecmp(name, "NORMAL")) { if (!d.SemanticIndex) layout.normal = e; }
        else if (!strcasecmp(name, "TEXCOORD")) { if (!d.SemanticIndex) layout.uv = e; }
        else if (!strncasecmp(name, "BLEND", 5)) skinned = true;
        else if (strcasecmp(name, "COLOR") && strcasecmp(name, "TANGENT") && strcasecmp(name, "BINORMAL")) supported = false;
    }
    // The shader signature can omit descriptors. Only accept a position consumed by this layout.
    const auto& position = layout.position;
    supported = supported && position.present && std::any_of(object->attributes.begin(), object->attributes.end(), [&](const auto& a) {
            return a.binding == position.slot && a.offset == position.offset && a.format_dxgi == position.format;
        });
    layout.eligibility = skinned ? Eligibility::Skinned : instanced ? Eligibility::Instanced :
        supported ? Eligibility::Static : Eligibility::Unsupported;
    layout.id = next_id++;
    object->geometry = new Layout(layout);
}

void forget(const Object* obj) {
    if (obj->kind == Kind::InputLayout) delete static_cast<Layout*>(static_cast<const InputLayout*>(obj)->geometry);
    else if (auto* s = shadow(static_cast<const Buffer*>(obj))) {
        s->invalidate(0, static_cast<const Buffer*>(obj)->desc.ByteWidth);
        shadow_bytes -= s->pages.size() * PAGE_BYTES;
        if (s->pool) --pools;
        delete s;
    }
}

// Buffer creation publishes state with its object. After publication only the immediate context
// (including deferred command list replay) accesses it. Jobs own independent range snapshots.
void mapped(Buffer* b, uint32_t type) {
    auto* s = shadow(b);
    if (!s || type == d3d::MAP_READ) return;
    s->mapping = true;
    if (b->dynamic && type == d3d::MAP_WRITE_DISCARD) s->gpu_written = false;
}
void unmapped(Buffer* b) {
    auto* s = shadow(b);
    if (!s || !s->mapping) return;
    s->mapping = false;
    // D3D supplies no dirty range. Only trust host memory with exclusively CPU provenance.
    if (!s->gpu_written) s->mark(0, b->desc.ByteWidth, true);
}
void buffer_write(Buffer* b, uint32_t offset, uint32_t size, const void* data) {
    auto* s = shadow(b);
    if (!s || !size || uint64_t(offset) + size > b->desc.ByteWidth) return;
    if (s->source && !data) s->gpu_written = true;
    s->invalidate(offset, offset + size);
    if (!s->source && data) s->store(offset, size, static_cast<const uint8_t*>(data));
    else s->mark(offset, offset + size, data && !s->gpu_written);
}

const void* copied(Buffer* dst, uint32_t to, Buffer* src, uint32_t from, uint32_t size) {
    auto* d = shadow(dst);
    if (!d || !size) return nullptr;
    auto* s = shadow(src);
    if (size <= (48u << 20) && !d->source && s && s->source && !s->mapping && !s->gpu_written && (!src->last_write || src->last_write <= gpu.proven()) && src->mapped && s->known(from, from + size)) {
        const uint8_t* bytes = src->mapped + from;
        buffer_write(dst, to, size, bytes);
        // Context immediately snapshots these same bytes into its GPU upload slice.
        auto page = d->pages.lower_bound(to / PAGE_BYTES);
        return page != d->pages.end() && page->first <= (to + size - 1) / PAGE_BYTES ? bytes : nullptr;
    }
    buffer_write(dst, to, size, nullptr);
    if (!s || s == d || s->source || d->source) return nullptr;
    auto it = s->spans.upper_bound(from);
    if (it != s->spans.begin()) --it;
    for (; it != s->spans.end() && it->first < from + size; ++it) {
        uint32_t begin = std::max(from, it->first), end = std::min(from + size, it->second);
        while (begin < end) {
            uint32_t within = begin % PAGE_BYTES;
            uint32_t n = std::min(end - begin, PAGE_BYTES - within);
            d->store(to + (begin - from), n, s->pages.at(begin / PAGE_BYTES).get() + within);
            begin += n;
        }
    }
    return nullptr;
}

namespace {
enum Reason { World, Topology, Small, LayoutUnsupported, Skinned, Instanced, NoShadow, CoverageIB,
    CoverageVB, Range, Big, Budget, Busy, Waiting, AlreadyReduced, NoGain, ReasonCount };
constexpr const char* reason_names[] = {"not_world", "not_triangle_list", "small", "layout_unsupported",
    "skinned", "instanced", "no_shadow", "ib_coverage", "vb_coverage", "range", "too_big",
    "budget", "queue_full", "pending", "already_reduced", "no_reduction"};
uint64_t reasons[ReasonCount]{};
using FormatStride = std::pair<uint32_t, uint32_t>;
std::map<FormatStride, uint64_t> layouts_seen;
Buffer* skip(Reason reason) { if (++reasons[reason] <= 3) log("RDVK_DIAG mesh_skip reason=%s n=%llu", reason_names[reason], (unsigned long long)reasons[reason]); return nullptr; }
}

Buffer* draw(uint32_t& count, uint32_t start, int32_t base, bool instanced) {
    if (!g_ctx.world_pass()) return skip(World);
    if (g_ctx.topology() != TOPOLOGY_TRIANGLELIST || count % 3) return skip(Topology);
    if (instanced) return skip(Instanced);
    if (count < MIN_INDICES) return skip(Small);
    auto* il = g_ctx.input_layout();
    auto* layout = il ? static_cast<const Layout*>(il->geometry) : nullptr;
    if (!layout) return skip(LayoutUnsupported);
    Buffer* vb; uint32_t offset, stride;
    g_ctx.vertex_binding(layout->position.slot, &vb, &offset, &stride);
    ++layouts_seen[{layout->position.format, stride}];
    static uint32_t shadow_draws = 0;
    if ((shadow_draws++ & 4095) == 0 && vb && layout->position.present && stride &&
        (layout->position.format == F_RGB32_FLOAT || layout->position.format == F_RGBA32_FLOAT ||
         layout->position.format == F_RGBA16_FLOAT)) {
        auto* ib = g_ctx.index_buffer();
        auto* indices = shadow(ib);
        auto* vertices = shadow(vb);
        unsigned width = g_ctx.index_format() == 57 ? 2 : g_ctx.index_format() == 42 ? 4 : 0;
        uint64_t addr = g_ctx.index_offset() + (uint64_t(start) + count/2)*width;
        if (width && indices && vertices && !indices->source && !vertices->source &&
            addr+width <= ib->desc.ByteWidth && indices->known(addr, addr+width)) {
            uint32_t index = 0;
            indices->read(addr,width,&index);
            int64_t v = int64_t(index)+base;
            unsigned bytes = layout->position.format == F_RGBA16_FLOAT ? 6 : 12;
            uint64_t origin = uint64_t(offset)+layout->position.offset;
            if (v < 0 || origin+bytes > vb->desc.ByteWidth ||
                uint64_t(v) > (vb->desc.ByteWidth-origin-bytes)/stride) {
                diag(Diag::IndexRange,"shadow index=%u base=%d vb_bytes=%u stride=%u",index,base,vb->desc.ByteWidth,stride);
            } else {
                uint32_t pos = uint32_t(origin+uint64_t(v)*stride);
                if (vertices->known(pos,pos+bytes)) {
                    float xyz[3];
                    if (bytes==12) vertices->read(pos,12,xyz);
                    else {
                        uint16_t half[3];
                        vertices->read(pos,6,half);
                        for (unsigned j=0;j<3;++j) xyz[j]=half_float(half[j]);
                    }
                    if (!(fabsf(xyz[0])<=1e6f && fabsf(xyz[1])<=1e6f && fabsf(xyz[2])<=1e6f))
                        diag(Diag::Position,"sample index=%u dxgi=%u xyz=%g,%g,%g",index,layout->position.format,xyz[0],xyz[1],xyz[2]);
                }
            }
        }
    }
    if (layout->eligibility == Eligibility::Skinned) return skip(Skinned);
    if (layout->eligibility == Eligibility::Instanced) return skip(Instanced);
    if (layout->eligibility != Eligibility::Static || !stride || stride > 2048) return skip(LayoutUnsupported);
    auto* ib = g_ctx.index_buffer();
    auto* indices = shadow(ib);
    auto* vertices = shadow(vb);
    if (!indices || indices->source || !vertices || vertices->source ||
        !(ib->desc.BindFlags & d3d::BIND_INDEX_BUFFER) || !(vb->desc.BindFlags & d3d::BIND_VERTEX_BUFFER)) return skip(NoShadow);
    unsigned width = g_ctx.index_format() == 57 ? 2 : g_ctx.index_format() == 42 ? 4 : 0;
    uint64_t begin64 = uint64_t(start) * width + g_ctx.index_offset();
    uint64_t end64 = begin64 + uint64_t(count) * width;
    if (!width || begin64 % width || end64 > ib->desc.ByteWidth) return skip(Range);
    if (count > MAX_JOB_BYTES / 4) return skip(Big);
    uint32_t begin = uint32_t(begin64), end = uint32_t(end64);
    for (const Element* e : {&layout->position, &layout->normal, &layout->uv})
        if (e->present && e->slot == layout->position.slot && e->offset + format_bytes(e->format) > stride) return skip(LayoutUnsupported);
    Key key{begin, count, width, vertices->id, layout->id, offset, stride, base};
    auto it = indices->atoms.find(key);
    if (it != indices->atoms.end()) {
        Atom& a = it->second;
        if (a.output && a.output->done.load(std::memory_order_acquire)) {
            auto& result = a.output->indices;
            if (!result.empty() && result.size() % 3 == 0 && result.size() * 10 <= size_t(count) * 9) {
                // Private immutable 32-bit IB. Only this exact draw binds it.
                d3d::BUFFER_DESC d{uint32_t(result.size() * 4), d3d::USAGE_IMMUTABLE, d3d::BIND_INDEX_BUFFER, 0, 0, 0};
                d3d::SUBRESOURCE_DATA data{reinterpret_cast<uint64_t>(result.data()), 0, 0};
                if (create_buffer(d, &data, &a.reduced, false) == d3d::HR_S_OK) {
                    a.count = uint32_t(result.size());
                    ++stat_ready; stat_before += count; stat_after += a.count;
                }
            } else ++stat_skipped;
            a.output.reset();
        }
        if (a.missing_vertices) return skip(CoverageVB);
        if (!a.reduced) return skip(a.output ? Waiting : NoGain);
        // Allow other passes/layouts time to take their snapshots before retiring shared bytes.
        if (a.uses < 8) ++a.uses;
        // Prefer interior VB pages of reduced, stable meshes. Keep IB coverage for new
        // draws, and retain dependencies so subsequent writes still invalidate reductions.
        if (a.uses >= 8 && (page_pressure.load(std::memory_order_relaxed) ||
                shadow_bytes.load(std::memory_order_relaxed) >= budget - budget / 4))
            vertices->retire(a.vertex_link->first, a.vertex_end);
        if (++reasons[AlreadyReduced] <= 3) log("RDVK_DIAG reduced_ib before=%u after=%u stride=%u", count, a.count, stride);
        frame_before += count; count = a.count; frame_after += count;
        return a.reduced;
    }
    if (!indices->known(begin, end)) return skip(CoverageIB);
    if (vertices->spans.empty()) return skip(CoverageVB);
    // Keep two slots available for larger draws even if small meshes flood the queue.
    if (pending.load(std::memory_order_relaxed) >= (count >= 6000 ? MAX_PENDING : MAX_PENDING - 2)) return skip(Busy);
    Work work{};
    const size_t index_bytes = size_t(count) * 4;
    if (!reserve_shadow(index_bytes * 2)) return skip(Budget);
    work.indices.resize(count);
    uint32_t low = UINT32_MAX, high = 0;
    // Scan contiguous page runs. Both supported widths divide the page size.
    for (uint32_t i = 0; i < count;) {
        uint32_t cursor = begin + i * width;
        uint32_t within = cursor % PAGE_BYTES;
        uint32_t n = std::min(count - i, (PAGE_BYTES - within) / width);
        const uint8_t* src = indices->pages.at(cursor / PAGE_BYTES).get() + within;
        for (uint32_t j = 0; j < n; ++j, ++i, src += width) {
            memcpy(&work.indices[i], src, width);
            low = std::min(low, work.indices[i]); high = std::max(high, work.indices[i]);
        }
    }
    int64_t first = offset + (int64_t(base) + low) * stride;
    int64_t last = offset + (int64_t(base) + high + 1) * stride;
    Reason reason = Budget;
    if (int64_t(base) + low < 0 || last > vb->desc.ByteWidth) { diag(Diag::IndexRange, "min=%u max=%u base=%d stride=%u vb_offset=%u vb_bytes=%u", low, high, base, stride, offset, vb->desc.ByteWidth); reason = Range; }
    else if (last - first > MAX_JOB_BYTES) reason = Big;
    else {
        const uint32_t begin_vertex = uint32_t(first);
        const uint32_t span = uint32_t(last - first);
        const bool contiguous = vertices->known(begin_vertex, uint32_t(last));
        auto address = [&](uint32_t index) { return begin_vertex + (index - low) * stride; };
        // Batches can reference islands within a pool. Require all bytes of each referenced
        // vertex. Leave unused slots zeroed so the worker never sees bytes from a coverage hole.
        if (!contiguous && !std::all_of(work.indices.begin(), work.indices.end(), [&](uint32_t index) {
                uint32_t pos = address(index);
                return vertices->known(pos, pos + stride);
            })) reason = CoverageVB;
        else if (reserve_shadow(span)) {
            work.vertices.resize(span);
            if (contiguous) vertices->read(begin_vertex, span, work.vertices.data());
            else for (uint32_t index : work.indices) {
                uint32_t pos = address(index);
                vertices->read(pos, stride, work.vertices.data() + (pos - begin_vertex));
            }
        }
    }
    if (work.vertices.empty()) {
        shadow_bytes -= index_bytes * 2;
        // Avoid rescanning the same large IB on every frame while a vertex upload is missing.
        if (reason != CoverageVB || indices->atoms.size() >= 512) return skip(reason);
    }
    auto entry = indices->atoms.try_emplace(key).first;
    Atom& a = entry->second;
    a.key = &entry->first;
    a.ib = indices;
    a.vb = vertices;
    a.vertex_end = uint32_t(last);
    a.vertex_link = vertices->dependents.emplace(uint32_t(first), &a);
    if (work.vertices.empty()) {
        a.missing_vertices = true;
        return skip(CoverageVB);
    }
    work.low = low; work.stride = stride; work.layout = *layout; work.error = bound_of(pixels);
    a.output = std::make_shared<Output>();
    a.output->reserved = index_bytes; // result vector can retain the original input capacity
    ++stat_jobs; ++pending;
    static const bool started = [] { std::thread(worker_main).detach(); return true; }();
    {
        std::lock_guard<std::mutex> guard(queue_lock);
        auto place = std::find_if(jobs.begin(), jobs.end(), [count](const Job& j) { return j.work.indices.size() < count; });
        jobs.insert(place, {std::move(work), a.output});
    }
    queue_signal.notify_one();
    return nullptr;
}

void draw_totals(uint64_t& skips, uint64_t& reduced) {
    skips = 0; reduced = reasons[AlreadyReduced];
    for (unsigned i=0; i<ReasonCount; ++i) if (i!=AlreadyReduced) skips += reasons[i];
}

void present() {
    if (!drawing.load(std::memory_order_relaxed)) return;
    if (++frame % 600 == 300) {
        std::string totals;
        for (unsigned i = 0; i < ReasonCount; ++i)
            totals += " " + std::string(reason_names[i]) + "=" + std::to_string(reasons[i]);
        log("FP_GEOMETRY skips%s page_budget_misses=%llu ib_page_demand=%llu vb_page_demand=%llu "
            "ib_page_misses=%llu vb_page_misses=%llu", totals.c_str(), (unsigned long long)missed_pages.load(),
            (unsigned long long)ib_page_demand.load(), (unsigned long long)vb_page_demand.load(),
            (unsigned long long)ib_page_misses.load(), (unsigned long long)vb_page_misses.load());
        std::vector<std::pair<uint64_t, FormatStride>> top;
        for (const auto& pair : layouts_seen) top.emplace_back(pair.second, pair.first);
        std::sort(top.rbegin(), top.rend());
        std::string rows;
        for (size_t i = 0; i < std::min<size_t>(5, top.size()); ++i) {
            auto [fmt, stride] = top[i].second;
            rows += " " + std::to_string(fmt) + "/" + std::to_string(stride) + "=" + std::to_string(top[i].first);
        }
        log("FP_GEOMETRY position_dxgi/stride=draws%s", rows.c_str());
        log("FP_GEOMETRY frame=%llu jobs=%llu ready=%llu skipped=%llu indices_before=%llu indices_after=%llu "
            "frame_indices_before=%llu frame_indices_after=%llu worker_ms=%llu shadow_bytes=%zu pools=%u",
            (unsigned long long)frame, (unsigned long long)stat_jobs, (unsigned long long)stat_ready,
            (unsigned long long)stat_skipped, (unsigned long long)stat_before, (unsigned long long)stat_after,
            (unsigned long long)frame_before, (unsigned long long)frame_after,
            (unsigned long long)(worker_us.load() / 1000), shadow_bytes.load(), pools.load());
    }
    frame_before = frame_after = 0;
}
} // namespace geometry
} // namespace rdvk
