/* Native objects: guest vtables, lifetime, creation of Vulkan resources with D3D11 semantics. */
#include "objects.h"
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <array>
#include <cmath>
#include <cstring>
#include <map>
#include <mutex>
#include <string>
#include <tuple>
#include <unordered_set>
#include "context.h"
#include "dual_source.h"
#include "geometry.h"
#include "lever.h"
#include "rdvk.h"
#include "texcache.h"
#include "stability.h"

namespace rdvk {
namespace {
// Start with "arm" to collect through loading, then write "1" to take the next periodic snapshot.
bool track_memory() {
    static const bool enabled = [] {
        const auto mode = property("debug.prey.mem_dump");
        return mode == "arm" || mode == "1";
    }();
    return enabled;
}
/* The staging copies of the scene depth, which the game reads as a whole every frame for its occlusion
 * test.  The Mali drivers have no memory that is cached and coherent, and from uncached memory that read
 * took 7 % of the render thread.  There such a copy goes to cached memory, and Map throws the old cache
 * lines away.  Only copies that nothing but the GPU writes, and not the tiny ones, for which an
 * invalidation costs more than the read.
 * debug.prey.rdvk_cachedread: 0 = off, 2 = count what the CPU sees of the time before the copy, for tests. */
uint8_t cached_read_wanted(const Texture* t, const VkMemoryRequirements& req, bool initial_data) {
    static const int mode = lever::number(property("debug.prey.rdvk_cachedread"), 1);
    if (mode <= 0 || initial_data || t->cpu != d3d::CPU_ACCESS_READ || req.size < 16384) return 0;
    constexpr VkMemoryPropertyFlags cached = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_CACHED_BIT;
    bool found = false;
    for (uint32_t i = 0; i < gpu.memory_properties.memoryTypeCount; ++i) {
        const VkMemoryPropertyFlags f = gpu.memory_properties.memoryTypes[i].propertyFlags;
        if (!(req.memoryTypeBits & (1u << i)) || (f & cached) != cached) continue;
        if (f & VK_MEMORY_PROPERTY_HOST_COHERENT_BIT) return 0;         /* the usual path finds this one */
        found = true;
    }
    return found ? (mode == 2 ? 2 : 1) : 0;
}
// PanVK's optimal layout can consume a 64 KiB tile for each small mip/layer.
// Compare the actual driver requirements before allocating any memory. Only
// device-native compressed cache images can use this path: linear BC images
// emulated by PanVK would need driver-side decoding on every submission.
void compact_cache_layout(VkImageCreateInfo& info, VkImage& image, VkMemoryRequirements& req) {
    if (info.mipLevels <= 1 || req.size < (64u << 10) || info.pNext) return;
    VkFormatProperties format{};
    vk.vkGetPhysicalDeviceFormatProperties(gpu.physical, info.format, &format);
    constexpr VkFormatFeatureFlags needed = VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT |
        VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT |
        VK_FORMAT_FEATURE_TRANSFER_SRC_BIT | VK_FORMAT_FEATURE_TRANSFER_DST_BIT;
    if ((format.linearTilingFeatures & needed) != needed) return;
    VkImageFormatProperties limits{};
    if (vk.vkGetPhysicalDeviceImageFormatProperties(gpu.physical, info.format, info.imageType,
            VK_IMAGE_TILING_LINEAR, info.usage, info.flags, &limits) != VK_SUCCESS ||
        info.mipLevels > limits.maxMipLevels || info.arrayLayers > limits.maxArrayLayers ||
        info.extent.width > limits.maxExtent.width || info.extent.height > limits.maxExtent.height ||
        info.extent.depth > limits.maxExtent.depth || !(limits.sampleCounts & info.samples)) return;

    VkImageCreateInfo linear = info;
    linear.tiling = VK_IMAGE_TILING_LINEAR;
    VkImage candidate = VK_NULL_HANDLE;
    if (vk.vkCreateImage(gpu.device, &linear, nullptr, &candidate) != VK_SUCCESS) return;
    VkMemoryRequirements other{};
    vk.vkGetImageMemoryRequirements(gpu.device, candidate, &other);
    if (other.size <= req.size / 2) {
        std::swap(image, candidate);
        req = other;
        info.tiling = linear.tiling;
    }
    vk.vkDestroyImage(gpu.device, candidate, nullptr);
}
struct ImageSample {
    VkFormat format;
    uint32_t usage, width, height, layers, mips;
    VkDeviceSize bytes;
    VkImageTiling tiling;
};
std::mutex sample_mutex;
std::unordered_map<VkImage, ImageSample> samples;
struct Sum {
    uint32_t count = 0;
    unsigned long long bytes = 0;
    void add(VkDeviceSize size) { ++count; bytes += size; }
};
}

void dump_texture_memory() {
    static bool done = false;
    if (done || !track_memory() || property("debug.prey.mem_dump") != "1") return;
    done = true;
    std::map<VkFormat, Sum> formats;
    std::map<uint32_t, Sum> usages, buckets, tilings;
    std::map<std::tuple<VkFormat,uint32_t,uint32_t,uint32_t,uint32_t>, Sum> shapes;
    {
        std::lock_guard lock(sample_mutex);
        for (const auto& entry : samples) {
            const auto& s = entry.second;
            formats[s.format].add(s.bytes);
            usages[s.usage].add(s.bytes);
            tilings[s.tiling].add(s.bytes);
            uint32_t bucket = s.bytes <= 4096 ? 4 : s.bytes <= 65536 ? 64 : s.bytes <= 1048576 ? 1024 : UINT32_MAX;
            buckets[bucket].add(s.bytes);
            shapes[{s.format,s.width,s.height,s.layers,s.mips}].add(s.bytes);
        }
    }
    for (auto [key, s] : formats) log("RDVK_MEM_FORMAT vk=%d count=%u bytes=%llu", int(key), s.count, s.bytes);
    for (auto [key, s] : usages) log("RDVK_MEM_USAGE mask=0x%x count=%u bytes=%llu", key, s.count, s.bytes);
    for (auto [key, s] : tilings) log("RDVK_MEM_TILING tiling=%u count=%u bytes=%llu", key, s.count, s.bytes);
    for (auto [key, s] : buckets) log("RDVK_MEM_BUCKET max_kib=%u count=%u bytes=%llu", key, s.count, s.bytes);
    for (auto [key, s] : shapes) if (s.bytes >= (8u << 20)) {
        auto [fmt,w,h,l,m] = key;
        log("RDVK_MEM_SHAPE vk=%d w=%u h=%u layers=%u mips=%u count=%u bytes=%llu", int(fmt), w,h,l,m,s.count,s.bytes);
    }
    gpu.dump_memory();
}

DeviceObject* g_device = nullptr;
DxgiDeviceObject* g_dxgi_device = nullptr;
AdapterObject* g_adapter = nullptr;
FactoryObject* g_factory = nullptr;
ContextObject* g_context = nullptr;
OutputObject* g_output = nullptr;

namespace {
uint64_t vtables[unsigned(Kind::Count)][256];
const char* const KIND_NAMES[] = {"None", "Device", "DxgiDevice", "Adapter", "Factory", "Context", "SwapChain", "Buffer",
    "Texture1D", "Texture2D", "Texture3D", "Srv", "Rtv", "Dsv", "Uav", "InputLayout", "VertexShader", "HullShader",
    "DomainShader", "GeometryShader", "PixelShader", "ComputeShader", "BlendState", "DepthState", "RasterState", "Sampler", "Query",
    "DeferredContext", "CommandList", "Output"};
static_assert(sizeof(KIND_NAMES) / sizeof(*KIND_NAMES) == unsigned(Kind::Count), "kind names");
}  // namespace

const char* kind_name(Kind kind) { return unsigned(kind) < unsigned(Kind::Count) ? KIND_NAMES[unsigned(kind)] : "?"; }

void objects_init() {
    for (unsigned k = 0; k < unsigned(Kind::Count); ++k)
        for (unsigned s = 0; s < 256; ++s) vtables[k][s] = RDVK_SENTINEL + (uint64_t(k) * 256 + s) * 8;
    g_device = new DeviceObject();
    g_dxgi_device = new DxgiDeviceObject();
    g_adapter = new AdapterObject();
    g_factory = new FactoryObject();
    g_context = new ContextObject();
    g_output = new OutputObject();
}

Object::Object(Kind k) : vtable(reinterpret_cast<uint64_t>(vtables[unsigned(k)])), kind(k) {}

void bad_object(uint64_t guest) { stop("not a native rendering-device object: 0x%llx", (unsigned long long)guest); }

void add_ref(Object* o) { if (o) o->refs.fetch_add(1, std::memory_order_relaxed); }
/* Prey (c1-141..143): CryEngine releases textures and views on its streaming threads while the
 * render thread still has them bound.  Destroying them there let the render thread write image
 * layouts (VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL = 5) into freed memory, and the guest found
 * 0x0000000500000005 in its own heap objects.  An object released to zero now waits in a queue
 * that the render thread drains at its next immediate-context call or present (destroy_pending). */
namespace {
std::mutex pending_mutex;
std::vector<Object*> pending_destroy;
std::atomic<uint32_t> pending_count{0};
}  // namespace
void release(Object* o) {
    if (!o) return;
    int32_t left = o->refs.fetch_sub(1, std::memory_order_acq_rel) - 1;
    if (left == 0) {
        std::lock_guard<std::mutex> lock(pending_mutex);
        pending_destroy.push_back(o);
        pending_count.store(uint32_t(pending_destroy.size()), std::memory_order_release);
    } else if (left < 0) stop("over-released %s %p", kind_name(o->kind), (void*)o);
}
void destroy_pending() {
    if (!pending_count.load(std::memory_order_acquire)) return;
    for (;;) {
        std::vector<Object*> batch;
        {
            std::lock_guard<std::mutex> lock(pending_mutex);
            batch.swap(pending_destroy);
            pending_count.store(0, std::memory_order_release);
        }
        if (batch.empty()) return;
        /* A view releases its resource while it is destroyed: that lands in the queue again and the
         * loop takes it in the next round. */
        for (Object* o : batch) {
            if (o->refs.load(std::memory_order_acquire) > 0) continue;   /* resurrected by QueryInterface */
            destroy_object(o);
        }
    }
}

/* ------------------------------------------------------------------ destruction */
namespace {
std::mutex dynamic_mutex;
std::unordered_set<Buffer*> dynamic_buffers;
}  // namespace

void for_each_dynamic_buffer(const std::function<void(Buffer*)>& fn) {
    std::lock_guard<std::mutex> lock(dynamic_mutex);
    for (Buffer* b : dynamic_buffers) fn(b);
}

void release_home(Buffer* b) {
    if (!b->home) return;
    VkBuffer buffer = b->home; Allocation memory = b->home_memory;
    gpu.defer([buffer, memory] { vk.vkDestroyBuffer(gpu.device, buffer, nullptr); gpu.memory.release(memory); });
    b->home = VK_NULL_HANDLE;
    b->home_memory = Allocation{};
}

void destroy_object(Object* o) {
    if (o->kind == Kind::Buffer && static_cast<Buffer*>(o)->dynamic) {
        std::lock_guard<std::mutex> lock(dynamic_mutex);
        dynamic_buffers.erase(static_cast<Buffer*>(o));
    }
    g_ctx.forget(o);
    if (o->kind == Kind::Buffer || o->kind == Kind::InputLayout) geometry::forget(o);
    o->magic = 0;
    switch (o->kind) {
    case Kind::Buffer: {
        auto* b = static_cast<Buffer*>(o);
        if (b->dynamic) { gpu.stream.release(b->chunk, gpu.serial()); release_home(b); }
        if (!b->dynamic && b->buffer) {
            VkBuffer buffer = b->buffer; Allocation memory = b->memory;
            gpu.defer([buffer, memory] { vk.vkDestroyBuffer(gpu.device, buffer, nullptr); gpu.memory.release(memory); });
        }
        delete b;
        break;
    }
    case Kind::Texture1D: case Kind::Texture2D: case Kind::Texture3D: {
        auto* t = static_cast<Texture*>(o);
        if (t->readback) {
            for (Texture* slot : t->readback->ring) release(slot);
            delete t->readback;
            t->readback = nullptr;
        }
        VkImage image = t->image; Allocation memory = t->memory; VkBuffer linear = t->linear; Allocation lm = t->linear_memory;
        gpu.defer([=] {
            if (image && track_memory()) { std::lock_guard lock(sample_mutex); samples.erase(image); }
            if (image) vk.vkDestroyImage(gpu.device, image, nullptr);
            gpu.memory.release(memory);
            if (linear) vk.vkDestroyBuffer(gpu.device, linear, nullptr);
            gpu.memory.release(lm);
        });
        delete t;
        break;
    }
    case Kind::Srv: case Kind::Rtv: case Kind::Dsv: case Kind::Uav: {
        auto* v = static_cast<View*>(o);
        VkImageView view = v->view; VkBufferView texel = v->texel;
        std::array<VkImageView, 7> alt;
        std::copy(std::begin(v->alt), std::end(v->alt), alt.begin());
        gpu.defer([view, texel, alt] {
            if (view) vk.vkDestroyImageView(gpu.device, view, nullptr);
            for (VkImageView a : alt) if (a) vk.vkDestroyImageView(gpu.device, a, nullptr);
            if (texel) vk.vkDestroyBufferView(gpu.device, texel, nullptr);
        });
        release(v->resource);
        delete v;
        break;
    }
    case Kind::Sampler: {
        auto* s = static_cast<Sampler*>(o);
        VkSampler sampler = s->sampler;
        gpu.defer([sampler] { vk.vkDestroySampler(gpu.device, sampler, nullptr); });
        delete s;
        break;
    }
    case Kind::VertexShader: case Kind::HullShader: case Kind::DomainShader: case Kind::GeometryShader:
    case Kind::PixelShader: case Kind::ComputeShader: {
        auto* s = static_cast<Shader*>(o);
        for (auto& variant : s->texel_variants) {
            pipelines_forget_shader(variant.get());
            vk.vkDestroyShaderModule(gpu.device, variant->module, nullptr);
        }
        pipelines_forget_shader(s);
        VkShaderModule module = s->module; VkBuffer uniform = s->uniform; Allocation um = s->uniform_memory;
        gpu.defer([=] {
            vk.vkDestroyShaderModule(gpu.device, module, nullptr);
            if (uniform) vk.vkDestroyBuffer(gpu.device, uniform, nullptr);
            gpu.memory.release(um);
        });
        delete s;
        break;
    }
    case Kind::BlendState: delete static_cast<BlendState*>(o); break;
    case Kind::DepthState: delete static_cast<DepthState*>(o); break;
    case Kind::RasterState: delete static_cast<RasterState*>(o); break;
    case Kind::InputLayout: delete static_cast<InputLayout*>(o); break;
    case Kind::Query: g_ctx.query_forget(static_cast<Query*>(o)); delete static_cast<Query*>(o); break;
    case Kind::SwapChain: swapchain_destroy(o); break;
    case Kind::DeferredContext: { auto* d = static_cast<DeferredContextObject*>(o); stream_delete(d->stream); delete d; break; }
    case Kind::CommandList: { auto* l = static_cast<CommandListObject*>(o); stream_delete(l->stream); delete l; break; }
    default:
        /* Device, DXGI and context singletons live for the process. */
        o->magic = OBJECT_MAGIC;
        o->refs.store(1);
        break;
    }
}

/* ------------------------------------------------------------------ buffers */
uint32_t create_buffer(const d3d::BUFFER_DESC& desc, const d3d::SUBRESOURCE_DATA* data, Buffer** out, bool capture_geometry) {
    *out = nullptr;
    if (!desc.ByteWidth) return d3d::HR_E_INVALIDARG;
    auto* b = new Buffer();
    b->desc = desc;
    b->dynamic = desc.Usage == d3d::USAGE_DYNAMIC;
    b->staging = desc.Usage == d3d::USAGE_STAGING;
    VkDeviceSize size = (desc.ByteWidth + 15) & ~VkDeviceSize(15);
    if (b->dynamic) {
        /* Contents live in stream slices; the first Map(DISCARD) provides one.  A dynamic buffer
         * with initial data gets a slice now. */
        Slice s = g_ctx.stream_slice(size);
        b->buffer = s.buffer; b->offset = s.offset; b->mapped = s.data; b->chunk = s.chunk;
        if (data && data->pSysMem) memcpy(b->mapped, reinterpret_cast<const void*>(data->pSysMem), desc.ByteWidth);
        else memset(b->mapped, 0, desc.ByteWidth);
        {
            std::lock_guard<std::mutex> lock(dynamic_mutex);
            dynamic_buffers.insert(b);
        }
        if (capture_geometry) geometry::buffer_created(b, desc, data ? reinterpret_cast<const void*>(data->pSysMem) : nullptr);
        *out = b;
        return d3d::HR_S_OK;
    }
    VkBufferCreateInfo info{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    info.size = size;
    info.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    if (desc.BindFlags & d3d::BIND_VERTEX_BUFFER) info.usage |= VK_BUFFER_USAGE_VERTEX_BUFFER_BIT;
    if (desc.BindFlags & d3d::BIND_INDEX_BUFFER) info.usage |= VK_BUFFER_USAGE_INDEX_BUFFER_BIT;
    if (desc.BindFlags & d3d::BIND_CONSTANT_BUFFER) info.usage |= VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT;
    // VkBufferView validates the buffer's texel usage against its format. In particular,
    // Qualcomm supports R32G32B32_SFLOAT for uniform texels but not for storage texels.
    if (desc.BindFlags & d3d::BIND_SHADER_RESOURCE)
        info.usage |= VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_UNIFORM_TEXEL_BUFFER_BIT;
    if (desc.BindFlags & d3d::BIND_UNORDERED_ACCESS)
        info.usage |= VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_STORAGE_TEXEL_BUFFER_BIT;
    if (desc.MiscFlags & 0x10) info.usage |= VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT;
    vk_check(vk.vkCreateBuffer(gpu.device, &info, nullptr, &b->buffer), "vkCreateBuffer");
    VkMemoryRequirements req;
    vk.vkGetBufferMemoryRequirements(gpu.device, b->buffer, &req);
    if (b->staging)
        b->memory = gpu.memory.allocate(req, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                                        VK_MEMORY_PROPERTY_HOST_CACHED_BIT);
    else
        b->memory = gpu.memory.allocate(req, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, 0);
    vk_check(vk.vkBindBufferMemory(gpu.device, b->buffer, b->memory.memory, b->memory.offset), "vkBindBufferMemory");
    b->mapped = b->memory.mapped;
    if (data && data->pSysMem) {
        if (b->mapped) memcpy(b->mapped, reinterpret_cast<const void*>(data->pSysMem), desc.ByteWidth);
        else g_ctx.upload_buffer(b, 0, reinterpret_cast<const void*>(data->pSysMem), desc.ByteWidth, false);
    }
    if (capture_geometry) geometry::buffer_created(b, desc, data ? reinterpret_cast<const void*>(data->pSysMem) : nullptr);
    *out = b;
    return d3d::HR_S_OK;
}

/* ------------------------------------------------------------------ textures */
uint32_t create_texture(uint32_t dimension, const void* raw, const d3d::SUBRESOURCE_DATA* data, Texture** out) {
    *out = nullptr;
    Kind kind = dimension == 1 ? Kind::Texture1D : dimension == 3 ? Kind::Texture3D : Kind::Texture2D;
    auto* t = new Texture(kind);
    t->dimension = dimension;
    if (dimension == 1) {
        auto& d = *static_cast<const d3d::TEXTURE1D_DESC*>(raw);
        t->width = d.Width; t->mips = d.MipLevels; t->layers = d.ArraySize; t->dxgi = d.Format;
        t->usage = d.Usage; t->bind = d.BindFlags; t->cpu = d.CPUAccessFlags; t->misc = d.MiscFlags;
    } else if (dimension == 2) {
        auto& d = *static_cast<const d3d::TEXTURE2D_DESC*>(raw);
        t->width = d.Width; t->height = d.Height; t->mips = d.MipLevels; t->layers = d.ArraySize; t->dxgi = d.Format;
        t->samples = std::max(1u, d.SampleDesc.Count);
        t->usage = d.Usage; t->bind = d.BindFlags; t->cpu = d.CPUAccessFlags; t->misc = d.MiscFlags;
    } else {
        auto& d = *static_cast<const d3d::TEXTURE3D_DESC*>(raw);
        t->width = d.Width; t->height = d.Height; t->depth = d.Depth; t->mips = d.MipLevels; t->dxgi = d.Format;
        t->usage = d.Usage; t->bind = d.BindFlags; t->cpu = d.CPUAccessFlags; t->misc = d.MiscFlags;
    }
    if (!t->width || !t->height || !t->depth || !t->layers) { delete t; return d3d::HR_E_INVALIDARG; }
    uint32_t full = 1 + uint32_t(std::floor(std::log2(double(std::max({t->width, t->height, t->depth})))));
    if (!t->mips) t->mips = full;
    if (t->mips > full) { delete t; return d3d::HR_E_INVALIDARG; }
    t->cube = (t->misc & d3d::MISC_TEXTURECUBE) != 0;
    const Format& f = format(t->dxgi);
    t->vk_format = f.image;
    /* A BC texture on a driver without its format: the texture cache's format (texcache.h).  STAGING
     * textures are host copies only and keep the guest's blocks; copies out of them are translated. */
    if (is_bc(t->dxgi) && t->usage != d3d::USAGE_STAGING) {
        const BcRoute& route = bc_route(t->dxgi);
        // On a BC-capable driver keep the guest layout for resources that the
        // cache upload path cannot translate (volume and CPU-mapped images).
        if (!gpu.caps.bc || (dimension == 2 && t->usage != d3d::USAGE_DYNAMIC)) {
            t->vk_format = route.image;
            t->xlat = route.xlat;
            if (dimension == 2 && atlas_shape(t->dxgi, t->width, t->height, t->mips, t->layers, t->usage == d3d::USAGE_DEFAULT, t->bind, data != nullptr) &&
                atlas_reserve(t->dxgi, t->width, t->height)) {
                t->atlas = true;
                t->vk_format = bc_route(t->dxgi, true).image;
                t->xlat = XLAT_DECODE;
            }
        }
    }
    if (t->vk_format == VK_FORMAT_UNDEFINED) {
        log("RDVK_BC_UNSUPPORTED dxgi=%u: the driver samples neither the format nor a cache format", t->dxgi);
        delete t;
        return d3d::HR_E_INVALIDARG;
    }
    // shortcut: translated BC is GPU-only until a caller needs compressed CPU maps or readback.
    if (t->decoded_bc() && (dimension != 2 || t->usage == d3d::USAGE_DYNAMIC)) {
        log("RDVK_BC_UNSUPPORTED dxgi=%u dimension=%u usage=%u", t->dxgi, dimension, t->usage);
        delete t;
        return d3d::HR_E_INVALIDARG;
    }
    if (t->decoded_bc() && data) {
        for (uint32_t i = 0; i < t->mips * t->layers; ++i) {
            const uint32_t mip = i % t->mips;
            if (data[i].pSysMem && row_count(f, t->sub_height(mip)) > 1 &&
                data[i].SysMemPitch < row_bytes(f, t->sub_width(mip))) {
                delete t;
                return d3d::HR_E_INVALIDARG;
            }
        }
    }
    t->aspect = f.depth ? f.aspect : VK_IMAGE_ASPECT_COLOR_BIT;
    /* Typeless depth formats without depth binding are colour textures of the same size. */
    if (f.depth && !(t->bind & d3d::BIND_DEPTH_STENCIL) && f.typeless) {
        t->vk_format = f.view == VK_FORMAT_D32_SFLOAT_S8_UINT ? VK_FORMAT_R32G32_SFLOAT : f.view;
        t->aspect = VK_IMAGE_ASPECT_COLOR_BIT;
    }
    if (t->vk_format == VK_FORMAT_R32_SFLOAT && (t->bind & d3d::BIND_DEPTH_STENCIL)) { t->vk_format = VK_FORMAT_D32_SFLOAT; t->aspect = VK_IMAGE_ASPECT_DEPTH_BIT; }
    t->layouts.assign(size_t(t->mips) * t->layers, VK_IMAGE_LAYOUT_UNDEFINED);

    if (t->usage == d3d::USAGE_STAGING) {
        /* CPU copies: a linear buffer holds every subresource tightly packed. */
        VkDeviceSize total = 0;
        for (uint32_t layer = 0; layer < t->layers; ++layer)
            for (uint32_t mip = 0; mip < t->mips; ++mip) {
                uint32_t pitch = row_bytes(f, t->sub_width(mip));
                t->sub_offset.push_back(total);
                t->sub_pitch.push_back(pitch);
                total += VkDeviceSize(pitch) * row_count(f, t->sub_height(mip)) * t->sub_depth(mip);
                total = (total + 15) & ~VkDeviceSize(15);
            }
        VkBufferCreateInfo info{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        info.size = std::max<VkDeviceSize>(total, 16);
        info.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT;
        vk_check(vk.vkCreateBuffer(gpu.device, &info, nullptr, &t->linear), "vkCreateBuffer(staging texture)");
        VkMemoryRequirements req;
        vk.vkGetBufferMemoryRequirements(gpu.device, t->linear, &req);
        t->cached_read = cached_read_wanted(t, req, data != nullptr);
        if (t->cached_read) {   /* an allocation of its own: no neighbour shares a cache line with it */
            t->linear_memory = gpu.memory.allocate(req, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_CACHED_BIT, 0, true);
            static std::atomic<int> logged{0};
            if (logged.fetch_add(1, std::memory_order_relaxed) < 8)
                log("RDVK_CACHED_READ %ux%u dxgi=%u bytes=%llu type=%u mode=%d", t->width, t->height, t->dxgi,
                    (unsigned long long)req.size, t->linear_memory.type, int(t->cached_read));
        } else
            t->linear_memory = gpu.memory.allocate(req, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                                                   VK_MEMORY_PROPERTY_HOST_CACHED_BIT);
        vk_check(vk.vkBindBufferMemory(gpu.device, t->linear, t->linear_memory.memory, t->linear_memory.offset), "bind staging texture");
        if (data) {
            for (uint32_t i = 0; i < t->mips * t->layers; ++i) {
                uint32_t mip = i % t->mips;
                if (!data[i].pSysMem) continue;
                uint32_t rows = row_count(f, t->sub_height(mip)) * t->sub_depth(mip);
                for (uint32_t r = 0; r < rows; ++r)
                    memcpy(t->linear_memory.mapped + t->sub_offset[i] + size_t(r) * t->sub_pitch[i],
                           reinterpret_cast<const uint8_t*>(data[i].pSysMem) + size_t(r) * data[i].SysMemPitch, t->sub_pitch[i]);
            }
        }
        *out = t;
        return d3d::HR_S_OK;
    }

    VkImageCreateInfo info{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    info.imageType = dimension == 1 ? VK_IMAGE_TYPE_1D : dimension == 3 ? VK_IMAGE_TYPE_3D : VK_IMAGE_TYPE_2D;
    info.format = t->vk_format;
    info.extent = {t->width, t->height, t->depth};
    info.mipLevels = t->mips;
    info.arrayLayers = t->layers;
    info.samples = VkSampleCountFlagBits(t->samples);
    info.tiling = VK_IMAGE_TILING_OPTIMAL;
    info.usage = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    if (t->bind & d3d::BIND_RENDER_TARGET) info.usage |= VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    if (t->bind & d3d::BIND_DEPTH_STENCIL) info.usage |= VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
    if (t->bind & d3d::BIND_UNORDERED_ACCESS) info.usage |= VK_IMAGE_USAGE_STORAGE_BIT;
    /* A mutable format only where a view can differ from the image format, always with the list of
     * those formats.  Without a list Turnip lays a mutable colour image out linearly and without
     * UBWC (render targets and BC textures on Adreno); DXVK passes the DXGI family the same way.
     * Depth views use the image's own format, so depth images are never mutable. */
    VkFormat view_formats[8];
    uint32_t view_format_count = 0;
    if (t->decoded_bc()) {
        /* typeless and sRGB colour textures are viewed as UNORM or sRGB of the cache format */
        const BcRoute& route = bc_route(t->dxgi, t->atlas);
        if (route.srgb != route.image && t->dxgi != 71 && t->dxgi != 74 && t->dxgi != 77 && t->dxgi != 98) {
            view_formats[0] = t->vk_format;
            view_formats[1] = route.srgb;
            view_format_count = 2;
        }
    } else if (t->aspect == VK_IMAGE_ASPECT_COLOR_BIT) {
        view_format_count = view_format_list(t->dxgi, t->vk_format, view_formats);
    }
    VkImageFormatListCreateInfo format_list{VK_STRUCTURE_TYPE_IMAGE_FORMAT_LIST_CREATE_INFO};
    if (view_format_count > 1) {
        info.flags |= VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT;
        format_list.viewFormatCount = view_format_count;
        format_list.pViewFormats = view_formats;
        info.pNext = &format_list;
    }
    if (t->cube && t->layers % 6 == 0) info.flags |= VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT;
    if (dimension == 3) info.flags |= VK_IMAGE_CREATE_2D_ARRAY_COMPATIBLE_BIT;
    info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    check_image_format(info.format, info.usage);
    VkResult r = vk.vkCreateImage(gpu.device, &info, nullptr, &t->image);
    if (r != VK_SUCCESS) {
        log("RDVK_TEXTURE_FAILED %ux%ux%u mips=%u layers=%u dxgi=%u vk=%d bind=0x%x: %s", t->width, t->height, t->depth, t->mips,
            t->layers, t->dxgi, int(t->vk_format), t->bind, vk_result(r));
        delete t;
        return d3d::HR_E_INVALIDARG;
    }
    VkMemoryRequirements req;
    vk.vkGetImageMemoryRequirements(gpu.device, t->image, &req);
    if (gpu.caps.compact_bc_cache && t->xlat == XLAT_CACHE) compact_cache_layout(info, t->image, req);
    bool attachment = (t->bind & (d3d::BIND_RENDER_TARGET | d3d::BIND_DEPTH_STENCIL)) != 0;
    t->memory = gpu.memory.allocate(req, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, 0, attachment && req.size >= (4u << 20));
    vk_check(vk.vkBindImageMemory(gpu.device, t->image, t->memory.memory, t->memory.offset), "vkBindImageMemory");
    if (track_memory()) {
        std::lock_guard lock(sample_mutex);
        samples[t->image] = {info.format, info.usage, t->width, t->height, t->layers, t->mips, req.size, info.tiling};
    }
    if (data) g_ctx.upload_texture_initial(t, data);
    else if (t->atlas) g_ctx.upload_texture_blank(t);
    *out = t;
    return d3d::HR_S_OK;
}

/* ------------------------------------------------------------------ views */
namespace {
/* Which compressed formats the game's own loader really creates and samples (resource DXGI format
 * and SRV format, so a TYPELESS resource shows the view it is read through): RDVK_TEXFMT lists
 * resource>view[c = cube]:count at 256, 512, 1024, ... compressed SRVs. */
std::mutex texfmt_mutex;
std::map<uint32_t, uint32_t> texfmt_pairs;
uint32_t texfmt_total = 0;
void note_texfmt(const Texture* t, uint32_t view) {
    if (!is_bc(t->dxgi)) return;
    std::lock_guard<std::mutex> lock(texfmt_mutex);
    ++texfmt_pairs[(t->dxgi << 16) | (view << 1) | (t->cube ? 1u : 0u)];
    ++texfmt_total;
    if (texfmt_total < 256 || (texfmt_total & (texfmt_total - 1))) return;
    std::string line;
    for (const auto& pair : texfmt_pairs) {
        char item[48];
        snprintf(item, sizeof item, " %u>%u%s:%u", pair.first >> 16, (pair.first >> 1) & 0x7fffu, (pair.first & 1u) ? "c" : "", pair.second);
        line += item;
    }
    log("RDVK_TEXFMT srvs=%u native_bc=%d%s", texfmt_total, gpu.caps.bc ? 1 : 0, line.c_str());
}
VkImageViewType srv_view_type(const Texture* t, uint32_t dim) {
    switch (dim) {
    case d3d::SRV_TEXTURE1D: return VK_IMAGE_VIEW_TYPE_1D;
    case d3d::SRV_TEXTURE1DARRAY: return VK_IMAGE_VIEW_TYPE_1D_ARRAY;
    case d3d::SRV_TEXTURE2D: case d3d::SRV_TEXTURE2DMS: return VK_IMAGE_VIEW_TYPE_2D;
    case d3d::SRV_TEXTURE2DARRAY: case d3d::SRV_TEXTURE2DMSARRAY: return VK_IMAGE_VIEW_TYPE_2D_ARRAY;
    case d3d::SRV_TEXTURE3D: return VK_IMAGE_VIEW_TYPE_3D;
    case d3d::SRV_TEXTURECUBE: return VK_IMAGE_VIEW_TYPE_CUBE;
    case d3d::SRV_TEXTURECUBEARRAY: return VK_IMAGE_VIEW_TYPE_CUBE_ARRAY;
    default: break;
    }
    (void)t;
    return VK_IMAGE_VIEW_TYPE_2D;
}
VkFormat texture_view_format(const Texture* t, uint32_t dxgi, VkImageAspectFlags* aspect) {
    if (!dxgi) dxgi = t->dxgi;
    if (t->decoded_bc()) {
        if (aspect) *aspect = VK_IMAGE_ASPECT_COLOR_BIT;
        const BcRoute& route = bc_route(t->dxgi, t->atlas);
        return dxgi == 72 || dxgi == 75 || dxgi == 78 || dxgi == 99 ? route.srgb : route.unorm;
    }
    VkFormat f = view_format(dxgi, aspect);
    if (t->aspect != VK_IMAGE_ASPECT_COLOR_BIT) {   /* depth image: views read its depth (or stencil) aspect */
        f = t->vk_format;
        if (aspect && *aspect == VK_IMAGE_ASPECT_COLOR_BIT) *aspect = VK_IMAGE_ASPECT_DEPTH_BIT;
    } else if (aspect) {
        *aspect = VK_IMAGE_ASPECT_COLOR_BIT;
        if (format(dxgi).depth) f = t->vk_format;    /* typeless depth format used as colour texture */
    }
    return f;
}
/* Prey (c1-144): a UAV of a texture array with ArraySize 0xFFFFFFFF ("all") made the layout loops
 * of Context::transition run past the texture's layouts vector.  View ranges are clamped to the
 * texture (a 3D image has one layer: its W slices are not array layers). */
void clamp_range(const Texture* t, VkImageSubresourceRange& r) {
    if (r.baseMipLevel >= t->mips) r.baseMipLevel = t->mips - 1;
    if (r.levelCount != VK_REMAINING_MIP_LEVELS && r.levelCount > t->mips - r.baseMipLevel) r.levelCount = t->mips - r.baseMipLevel;
    if (!r.levelCount) r.levelCount = 1;
    uint32_t layers = t->dimension == 3 ? 1u : t->layers;
    if (r.baseArrayLayer >= layers) r.baseArrayLayer = layers - 1;
    if (r.layerCount != VK_REMAINING_ARRAY_LAYERS && r.layerCount > layers - r.baseArrayLayer) r.layerCount = layers - r.baseArrayLayer;
    if (!r.layerCount) r.layerCount = 1;
}
VkImageView make_image_view(const Texture* t, VkImageViewType type, VkFormat f, const VkImageSubresourceRange& range, bool alpha_only) {
    VkImageViewCreateInfo info{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    info.image = t->image;
    info.viewType = type;
    info.format = f;
    info.subresourceRange = range;
    if (alpha_only) info.components = {VK_COMPONENT_SWIZZLE_ZERO, VK_COMPONENT_SWIZZLE_ZERO, VK_COMPONENT_SWIZZLE_ZERO, VK_COMPONENT_SWIZZLE_R};
    /* X24_TYPELESS_G8_UINT / X32_TYPELESS_G8X24_UINT: D3D11 shaders read the stencil in .y (as DXVK maps it). */
    if (range.aspectMask == VK_IMAGE_ASPECT_STENCIL_BIT)
        info.components = {VK_COMPONENT_SWIZZLE_ZERO, VK_COMPONENT_SWIZZLE_R, VK_COMPONENT_SWIZZLE_ZERO, VK_COMPONENT_SWIZZLE_ZERO};
    VkImageView view = VK_NULL_HANDLE;
    VkResult r = vk.vkCreateImageView(gpu.device, &info, nullptr, &view);
    if (r != VK_SUCCESS) {
        if (!any_present()) renderer_failure(r == VK_ERROR_DEVICE_LOST, "vkCreateImageView %s format=%d type=%d", vk_result(r), int(f), int(type));
        stop("vkCreateImageView %s format=%d type=%d", vk_result(r), int(f), int(type));
    }
    return view;
}
bool is_texture(const Resource* r) { return r && (r->kind == Kind::Texture1D || r->kind == Kind::Texture2D || r->kind == Kind::Texture3D); }
const char* view_type_name(VkImageViewType t) {
    static const char* const names[] = {"1D", "2D", "3D", "CUBE", "1D_ARRAY", "2D_ARRAY", "CUBE_ARRAY"};
    return unsigned(t) < 7 ? names[t] : "?";
}
}  // namespace

VkImageView view_of_type(View* v, VkImageViewType type) {
    if (type == v->view_type || unsigned(type) >= 7 || !v->texture) return v->view;
    if (v->alt[type]) return v->alt[type];
    const Texture* t = v->texture;
    bool cube_image = t->cube && t->layers % 6 == 0;
    VkImageSubresourceRange r = v->range;
    VkImageViewType from = v->view_type;
    bool ok = false;
    switch (type) {
    case VK_IMAGE_VIEW_TYPE_1D: ok = from == VK_IMAGE_VIEW_TYPE_1D_ARRAY; r.layerCount = 1; break;
    case VK_IMAGE_VIEW_TYPE_1D_ARRAY: ok = from == VK_IMAGE_VIEW_TYPE_1D; break;
    case VK_IMAGE_VIEW_TYPE_2D:
        ok = from == VK_IMAGE_VIEW_TYPE_2D_ARRAY || from == VK_IMAGE_VIEW_TYPE_CUBE || from == VK_IMAGE_VIEW_TYPE_CUBE_ARRAY;
        r.layerCount = 1;
        break;
    case VK_IMAGE_VIEW_TYPE_2D_ARRAY:
        ok = from == VK_IMAGE_VIEW_TYPE_2D || from == VK_IMAGE_VIEW_TYPE_CUBE || from == VK_IMAGE_VIEW_TYPE_CUBE_ARRAY;
        break;
    case VK_IMAGE_VIEW_TYPE_CUBE:
        ok = cube_image && r.layerCount >= 6 && (from == VK_IMAGE_VIEW_TYPE_2D_ARRAY || from == VK_IMAGE_VIEW_TYPE_CUBE_ARRAY);
        r.layerCount = 6;
        break;
    default: break;   /* 3D and cube arrays: no compatible view */
    }
    char key[64];
    snprintf(key, sizeof(key), "view_type_%d_%d_%d", int(from), int(type), ok ? 1 : 0);
    if (first_time(key))
        log("RDVK_VIEW_TYPE a %s view (dxgi %u, %ux%u, layers %u) is bound to a %s shader slot: %s", view_type_name(from), v->dxgi,
            t->width, t->height, v->range.layerCount, view_type_name(type), ok ? "a view of the slot's type is used" : "incompatible, the slot reads zeros");
    if (!ok) return VK_NULL_HANDLE;
    v->alt[type] = make_image_view(t, type, v->format, r, v->kind == Kind::Srv && v->dxgi == 65);
    return v->alt[type];
}

static bool create_typed_view(View* v) {
    const auto& fmt = format(v->texel_format_id());
    // The DXBC compiler selects a texel buffer for structured declarations when
    // their stride cannot guarantee the device's required SSBO alignment.
    if (!v->dxgi) {
        uint32_t stride = v->buffer->desc.StructureByteStride;
        if (!stride || gpu.caps.min_storage_offset <= (stride & -stride)) return true;
    }
    const uint64_t count = v->buffer_size / fmt.bytes;
    if (!count || v->buffer_offset >= v->buffer->desc.ByteWidth ||
        v->buffer_size > v->buffer->desc.ByteWidth - v->buffer_offset) return false;
    const bool uav = v->kind == Kind::Uav;
    const uint32_t limit = uav && fmt.view == VK_FORMAT_R32_UINT ? gpu.caps.max_r32_uint_uav_elements : gpu.caps.max_texel_elements;
    const bool word_view = !v->dxgi || (v->dxgi == 39 && gpu.caps.min_storage_offset > 16);
    // A dynamic view follows the current DISCARD slice. A VkBufferView would
    // freeze its handle and offset. The storage descriptor follows both at bind.
    if (count > limit || (word_view && (v->buffer_offset % gpu.caps.min_texel_offset || v->buffer->dynamic))) {
        v->ssbo_texel_count = uint32_t(count);
        static std::atomic<uint64_t> seen[2]{};
        if (!seen[uav].fetch_add(1, std::memory_order_relaxed))
            log("RDVK_TEXEL_LIMIT kind=%s dxgi=%u vk_format=%u first_byte=%llu elements=%u limit=%u path=ssbo reason=%s",
                uav ? "UAV" : "SRV", v->dxgi, unsigned(fmt.view), (unsigned long long)v->buffer_offset,
                v->ssbo_texel_count, limit, count > limit ? "size" : v->buffer->dynamic ? "dynamic" : "alignment");
        return true;
    }
    if (v->buffer->dynamic) return true;
    VkBufferViewCreateInfo info{VK_STRUCTURE_TYPE_BUFFER_VIEW_CREATE_INFO};
    info.buffer = v->buffer->buffer; info.format = fmt.view; info.offset = v->buffer_offset; info.range = v->buffer_size;
    vk_check(vk.vkCreateBufferView(gpu.device, &info, nullptr, &v->texel), "vkCreateBufferView");
    return true;
}

uint32_t create_srv(Resource* resource, const d3d::SRV_DESC* desc, View** out) {
    *out = nullptr;
    auto* v = new View(Kind::Srv);
    v->resource = resource; add_ref(resource);
    if (desc) memcpy(v->desc, desc, sizeof(*desc));
    if (resource->kind == Kind::Buffer) {
        auto* b = static_cast<Buffer*>(resource);
        v->buffer = b;
        uint32_t first = desc ? desc->a : 0, count = desc ? desc->b : 0;
        uint32_t stride = b->desc.StructureByteStride ? b->desc.StructureByteStride : (desc && desc->Format ? format(desc->Format).bytes : 4);
        v->buffer_offset = VkDeviceSize(first) * stride;
        v->buffer_size = count ? VkDeviceSize(count) * stride : b->desc.ByteWidth - v->buffer_offset;
        v->dxgi = desc ? desc->Format : 0;
        if (!create_typed_view(v)) {
            release(v);
            return d3d::HR_E_INVALIDARG;
        }
        *out = v;
        return d3d::HR_S_OK;
    }
    auto* t = static_cast<Texture*>(resource);
    v->texture = t;
    d3d::SRV_DESC d{};
    if (desc) d = *desc;
    else {
        d.Format = t->dxgi;
        d.ViewDimension = t->dimension == 1 ? (t->layers > 1 ? d3d::SRV_TEXTURE1DARRAY : d3d::SRV_TEXTURE1D)
                        : t->dimension == 3 ? d3d::SRV_TEXTURE3D
                        : t->cube ? (t->layers > 6 ? d3d::SRV_TEXTURECUBEARRAY : d3d::SRV_TEXTURECUBE)
                        : (t->layers > 1 ? d3d::SRV_TEXTURE2DARRAY : d3d::SRV_TEXTURE2D);
        d.a = 0; d.b = UINT32_MAX; d.c = 0; d.d = t->layers;
        memcpy(v->desc, &d, sizeof(d));
    }
    v->dxgi = d.Format ? d.Format : t->dxgi;
    VkImageAspectFlags aspect = 0;
    v->format = texture_view_format(t, v->dxgi, &aspect);
    v->view_type = srv_view_type(t, d.ViewDimension);
    v->range.aspectMask = aspect;
    v->range.baseMipLevel = d.a;
    v->range.levelCount = d.b == UINT32_MAX || d.b == 0 ? t->mips - d.a : d.b;
    switch (d.ViewDimension) {
    case d3d::SRV_TEXTURE1DARRAY: case d3d::SRV_TEXTURE2DARRAY: v->range.baseArrayLayer = d.c; v->range.layerCount = d.d; break;
    case d3d::SRV_TEXTURECUBE: v->range.layerCount = 6; break;
    case d3d::SRV_TEXTURECUBEARRAY: v->range.baseArrayLayer = d.c; v->range.layerCount = d.d * 6; break;
    case d3d::SRV_TEXTURE2DMSARRAY: v->range.baseArrayLayer = d.a; v->range.layerCount = d.b; v->range.baseMipLevel = 0; v->range.levelCount = 1; break;
    case d3d::SRV_TEXTURE2DMS: v->range.baseMipLevel = 0; v->range.levelCount = 1; v->range.layerCount = 1; break;
    default: v->range.layerCount = 1; break;
    }
    if (!v->range.layerCount) v->range.layerCount = 1;
    clamp_range(t, v->range);
    v->view = make_image_view(t, v->view_type, v->format, v->range, v->dxgi == 65);
    note_texfmt(t, v->dxgi);
    *out = v;
    return d3d::HR_S_OK;
}

uint32_t create_rtv(Resource* resource, const d3d::RTV_DESC* desc, View** out) {
    *out = nullptr;
    if (!is_texture(resource)) return d3d::HR_E_INVALIDARG;
    auto* t = static_cast<Texture*>(resource);
    auto* v = new View(Kind::Rtv);
    v->resource = resource; add_ref(resource); v->texture = t;
    d3d::RTV_DESC d{};
    if (desc) d = *desc; else { d.Format = t->dxgi; d.ViewDimension = t->layers > 1 ? d3d::RTV_TEXTURE2DARRAY : d3d::RTV_TEXTURE2D; d.c = t->layers; }
    memcpy(v->desc, &d, sizeof(d));
    v->dxgi = d.Format ? d.Format : t->dxgi;
    VkImageAspectFlags aspect = 0;
    v->format = texture_view_format(t, v->dxgi, &aspect);
    v->range.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    v->range.levelCount = 1; v->range.layerCount = 1;
    switch (d.ViewDimension) {
    case d3d::RTV_TEXTURE2D: case d3d::RTV_TEXTURE1D: v->range.baseMipLevel = d.a; break;
    case d3d::RTV_TEXTURE2DARRAY: case d3d::RTV_TEXTURE1DARRAY: v->range.baseMipLevel = d.a; v->range.baseArrayLayer = d.b; v->range.layerCount = std::max(1u, d.c); break;
    case d3d::RTV_TEXTURE3D: v->range.baseMipLevel = d.a; break;
    default: break;
    }
    v->view_type = v->range.layerCount > 1 ? VK_IMAGE_VIEW_TYPE_2D_ARRAY : VK_IMAGE_VIEW_TYPE_2D;
    v->width = t->sub_width(v->range.baseMipLevel);
    v->height = t->sub_height(v->range.baseMipLevel);
    clamp_range(t, v->range);
    v->view = make_image_view(t, v->view_type, v->format, v->range, false);
    *out = v;
    return d3d::HR_S_OK;
}

uint32_t create_dsv(Resource* resource, const d3d::DSV_DESC* desc, View** out) {
    *out = nullptr;
    if (!is_texture(resource)) return d3d::HR_E_INVALIDARG;
    auto* t = static_cast<Texture*>(resource);
    auto* v = new View(Kind::Dsv);
    v->resource = resource; add_ref(resource); v->texture = t;
    d3d::DSV_DESC d{};
    if (desc) d = *desc; else { d.Format = t->dxgi; d.ViewDimension = d3d::DSV_TEXTURE2D; }
    memcpy(v->desc, &d, sizeof(d));
    v->dxgi = d.Format ? d.Format : t->dxgi;
    v->format = t->vk_format;
    v->read_only_depth = d.Flags & d3d::DSV_READ_ONLY_DEPTH;
    v->read_only_stencil = d.Flags & d3d::DSV_READ_ONLY_STENCIL;
    v->range.aspectMask = t->aspect;
    v->range.levelCount = 1; v->range.layerCount = 1;
    if (d.ViewDimension == d3d::DSV_TEXTURE2D || d.ViewDimension == d3d::DSV_TEXTURE1D) v->range.baseMipLevel = d.a;
    else if (d.ViewDimension == d3d::DSV_TEXTURE2DARRAY || d.ViewDimension == d3d::DSV_TEXTURE1DARRAY) {
        v->range.baseMipLevel = d.a; v->range.baseArrayLayer = d.b; v->range.layerCount = std::max(1u, d.c);
    }
    v->view_type = v->range.layerCount > 1 ? VK_IMAGE_VIEW_TYPE_2D_ARRAY : VK_IMAGE_VIEW_TYPE_2D;
    v->width = t->sub_width(v->range.baseMipLevel);
    v->height = t->sub_height(v->range.baseMipLevel);
    clamp_range(t, v->range);
    v->view = make_image_view(t, v->view_type, v->format, v->range, false);
    *out = v;
    return d3d::HR_S_OK;
}

uint32_t create_uav(Resource* resource, const d3d::UAV_DESC* desc, View** out) {
    *out = nullptr;
    auto* v = new View(Kind::Uav);
    v->resource = resource; add_ref(resource);
    if (desc) memcpy(v->desc, desc, sizeof(*desc));
    if (resource->kind == Kind::Buffer) {
        auto* b = static_cast<Buffer*>(resource);
        v->buffer = b;
        uint32_t first = desc ? desc->a : 0, count = desc ? desc->b : 0;
        uint32_t stride = b->desc.StructureByteStride ? b->desc.StructureByteStride : (desc && desc->Format ? format(desc->Format).bytes : 4);
        v->buffer_offset = VkDeviceSize(first) * stride;
        v->buffer_size = count ? VkDeviceSize(count) * stride : b->desc.ByteWidth - v->buffer_offset;
        v->dxgi = desc ? desc->Format : 0;
        if (!create_typed_view(v)) {
            release(v);
            return d3d::HR_E_INVALIDARG;
        }
        *out = v;
        return d3d::HR_S_OK;
    }
    auto* t = static_cast<Texture*>(resource);
    v->texture = t;
    d3d::UAV_DESC d{};
    if (desc) d = *desc; else { d.Format = t->dxgi; d.ViewDimension = t->dimension == 3 ? d3d::UAV_TEXTURE3D : d3d::UAV_TEXTURE2D; }
    v->dxgi = d.Format ? d.Format : t->dxgi;
    VkImageAspectFlags aspect = 0;
    v->format = texture_view_format(t, v->dxgi, &aspect);
    v->range.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    v->range.baseMipLevel = d.a; v->range.levelCount = 1; v->range.layerCount = 1;
    v->view_type = VK_IMAGE_VIEW_TYPE_2D;
    if (d.ViewDimension == d3d::UAV_TEXTURE2DARRAY) { v->range.baseArrayLayer = d.b; v->range.layerCount = std::max(1u, d.c); v->view_type = VK_IMAGE_VIEW_TYPE_2D_ARRAY; }
    if (d.ViewDimension == d3d::UAV_TEXTURE3D) v->view_type = VK_IMAGE_VIEW_TYPE_3D;
    if (d.ViewDimension == d3d::UAV_TEXTURE1D) v->view_type = VK_IMAGE_VIEW_TYPE_1D;
    clamp_range(t, v->range);
    v->view = make_image_view(t, v->view_type, v->format, v->range, false);
    *out = v;
    return d3d::HR_S_OK;
}

/* ------------------------------------------------------------------ states */
namespace {
VkFilter filter_of(uint32_t bits) { return bits ? VK_FILTER_LINEAR : VK_FILTER_NEAREST; }
VkSamplerAddressMode address_of(uint32_t mode) {
    switch (mode) {
    case 1: return VK_SAMPLER_ADDRESS_MODE_REPEAT;
    case 2: return VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT;
    case 3: return VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    case 4: return VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
    case 5: return VK_SAMPLER_ADDRESS_MODE_MIRROR_CLAMP_TO_EDGE;
    default: return VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    }
}
}  // namespace
VkCompareOp compare_of(uint32_t func) {
    switch (func) {
    case 1: return VK_COMPARE_OP_NEVER; case 2: return VK_COMPARE_OP_LESS; case 3: return VK_COMPARE_OP_EQUAL;
    case 4: return VK_COMPARE_OP_LESS_OR_EQUAL; case 5: return VK_COMPARE_OP_GREATER; case 6: return VK_COMPARE_OP_NOT_EQUAL;
    case 7: return VK_COMPARE_OP_GREATER_OR_EQUAL; default: return VK_COMPARE_OP_ALWAYS;
    }
}

uint32_t create_sampler(const d3d::SAMPLER_DESC& desc, Sampler** out) {
    auto* s = new Sampler();
    s->desc = desc;
    VkSamplerCreateInfo info{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    uint32_t filter = desc.Filter;
    bool anisotropic = (filter & 0x40) != 0, comparison = (filter & 0x80) != 0;
    info.magFilter = anisotropic ? VK_FILTER_LINEAR : filter_of(filter & 0x4);
    info.minFilter = anisotropic ? VK_FILTER_LINEAR : filter_of(filter & 0x10);
    info.mipmapMode = (anisotropic || (filter & 0x1)) ? VK_SAMPLER_MIPMAP_MODE_LINEAR : VK_SAMPLER_MIPMAP_MODE_NEAREST;
    info.addressModeU = address_of(desc.AddressU);
    info.addressModeV = address_of(desc.AddressV);
    info.addressModeW = address_of(desc.AddressW);
    info.mipLodBias = desc.MipLODBias;
    info.anisotropyEnable = anisotropic && gpu.caps.sampler_anisotropy;
    info.maxAnisotropy = std::min(float(std::max(1u, desc.MaxAnisotropy)), gpu.caps.max_anisotropy);
    info.compareEnable = comparison;
    info.compareOp = compare_of(desc.ComparisonFunc);
    info.minLod = desc.MinLOD;
    info.maxLod = desc.MaxLOD > 1000.0f ? VK_LOD_CLAMP_NONE : desc.MaxLOD;
    const float* c = desc.BorderColor;
    bool opaque = c[3] > 0.5f;
    bool white = c[0] > 0.5f && c[1] > 0.5f && c[2] > 0.5f;
    info.borderColor = opaque ? (white ? VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE : VK_BORDER_COLOR_FLOAT_OPAQUE_BLACK) : VK_BORDER_COLOR_FLOAT_TRANSPARENT_BLACK;
    vk_check(vk.vkCreateSampler(gpu.device, &info, nullptr, &s->sampler), "vkCreateSampler");
    *out = s;
    return d3d::HR_S_OK;
}

namespace {
VkBlendFactor blend_factor(uint32_t b) {
    switch (b) {
    case 1: return VK_BLEND_FACTOR_ZERO; case 2: return VK_BLEND_FACTOR_ONE;
    case 3: return VK_BLEND_FACTOR_SRC_COLOR; case 4: return VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR;
    case 5: return VK_BLEND_FACTOR_SRC_ALPHA; case 6: return VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    case 7: return VK_BLEND_FACTOR_DST_ALPHA; case 8: return VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA;
    case 9: return VK_BLEND_FACTOR_DST_COLOR; case 10: return VK_BLEND_FACTOR_ONE_MINUS_DST_COLOR;
    case 11: return VK_BLEND_FACTOR_SRC_ALPHA_SATURATE; case 14: return VK_BLEND_FACTOR_CONSTANT_COLOR;
    case 15: return VK_BLEND_FACTOR_ONE_MINUS_CONSTANT_COLOR; case 16: return VK_BLEND_FACTOR_SRC1_COLOR;
    case 17: return VK_BLEND_FACTOR_ONE_MINUS_SRC1_COLOR; case 18: return VK_BLEND_FACTOR_SRC1_ALPHA;
    case 19: return VK_BLEND_FACTOR_ONE_MINUS_SRC1_ALPHA; default: return VK_BLEND_FACTOR_ONE;
    }
}
VkBlendFactor alpha_factor(uint32_t b) {
    VkBlendFactor f = blend_factor(b);
    if (f == VK_BLEND_FACTOR_SRC_COLOR) return VK_BLEND_FACTOR_SRC_ALPHA;
    if (f == VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR) return VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    if (f == VK_BLEND_FACTOR_DST_COLOR) return VK_BLEND_FACTOR_DST_ALPHA;
    if (f == VK_BLEND_FACTOR_ONE_MINUS_DST_COLOR) return VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA;
    if (f == VK_BLEND_FACTOR_CONSTANT_COLOR) return VK_BLEND_FACTOR_CONSTANT_ALPHA;
    if (f == VK_BLEND_FACTOR_ONE_MINUS_CONSTANT_COLOR) return VK_BLEND_FACTOR_ONE_MINUS_CONSTANT_ALPHA;
    if (f == VK_BLEND_FACTOR_SRC1_COLOR) return VK_BLEND_FACTOR_SRC1_ALPHA;
    if (f == VK_BLEND_FACTOR_ONE_MINUS_SRC1_COLOR) return VK_BLEND_FACTOR_ONE_MINUS_SRC1_ALPHA;
    return f;
}
VkBlendOp blend_op(uint32_t o) {
    switch (o) { case 2: return VK_BLEND_OP_SUBTRACT; case 3: return VK_BLEND_OP_REVERSE_SUBTRACT; case 4: return VK_BLEND_OP_MIN; case 5: return VK_BLEND_OP_MAX; default: return VK_BLEND_OP_ADD; }
}
}  // namespace

uint64_t blend_attachment_key(VkPipelineColorBlendAttachmentState (&attachments)[8], uint32_t alpha_to_coverage, bool has_split) {
    uint64_t key = 1469598103934665603ull;
    for (auto& a : attachments) {
        if (!gpu.caps.dual_src_blend) {
            /* Without dualSrcBlend SRC1 factors read the first output (external-theories T02 f). */
            bool changed = false;
            for (VkBlendFactor* f : {&a.srcColorBlendFactor, &a.dstColorBlendFactor, &a.srcAlphaBlendFactor, &a.dstAlphaBlendFactor}) {
                VkBlendFactor single = *f == VK_BLEND_FACTOR_SRC1_COLOR ? VK_BLEND_FACTOR_SRC_COLOR
                                     : *f == VK_BLEND_FACTOR_ONE_MINUS_SRC1_COLOR ? VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR
                                     : *f == VK_BLEND_FACTOR_SRC1_ALPHA ? VK_BLEND_FACTOR_SRC_ALPHA
                                     : *f == VK_BLEND_FACTOR_ONE_MINUS_SRC1_ALPHA ? VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA : *f;
                changed |= single != *f;
                *f = single;
            }
            if (changed && !has_split && a.colorWriteMask) {
                diag(Diag::Src1, "dualSrcBlend unsupported: a state without a two-draw form uses the first output");
                if (first_time("dual_source_form"))
                    log("RDVK_FALLBACK no dualSrcBlend and no two-draw form: color ops %d alpha op %d mask %x drawn from the first output",
                        int(a.colorBlendOp), int(a.alphaBlendOp), a.colorWriteMask);
            }
        }
        const uint8_t* bytes = reinterpret_cast<const uint8_t*>(&a);
        for (size_t j = 0; j < sizeof(a); ++j) { key ^= bytes[j]; key *= 1099511628211ull; }
    }
    key ^= alpha_to_coverage; key *= 1099511628211ull;
    return key;
}

uint32_t create_blend(const d3d::BLEND_DESC& desc, BlendState** out) {
    auto* b = new BlendState();
    b->desc = desc;
    for (int i = 0; i < 8; ++i) {
        const d3d::RENDER_TARGET_BLEND_DESC& r = desc.RenderTarget[desc.IndependentBlendEnable ? i : 0];
        VkPipelineColorBlendAttachmentState& a = b->attachments[i];
        a.blendEnable = r.BlendEnable;
        a.srcColorBlendFactor = blend_factor(r.SrcBlend);
        a.dstColorBlendFactor = blend_factor(r.DestBlend);
        a.colorBlendOp = blend_op(r.BlendOp);
        a.srcAlphaBlendFactor = alpha_factor(r.SrcBlendAlpha);
        a.dstAlphaBlendFactor = alpha_factor(r.DestBlendAlpha);
        a.alphaBlendOp = blend_op(r.BlendOpAlpha);
        a.colorWriteMask = r.RenderTargetWriteMask & 0xF;
        if (!a.blendEnable) {
            a.srcColorBlendFactor = a.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
            a.dstColorBlendFactor = a.dstAlphaBlendFactor = VK_BLEND_FACTOR_ZERO;
            a.colorBlendOp = a.alphaBlendOp = VK_BLEND_OP_ADD;
        }
    }
    VkPipelineColorBlendAttachmentState passes[2][8];
    static const bool both = property("debug.prey.rdvk_live") == "1";   /* debug.prey.rdvk_nodual during play */
    if (gpu.caps.tile_color && !desc.AlphaToCoverageEnable && tile_dual_source(b->attachments[0], passes[0])) {
        b->tile = std::make_unique<BlendState>();
        memcpy(b->tile->attachments, passes[0], sizeof passes[0]);
        b->tile->key = blend_attachment_key(b->tile->attachments, 0);
    }
    if ((!gpu.caps.dual_src_blend || both) && split_dual_source(b->attachments[0], passes)) {
        for (int p = 0; p < 2; ++p) {
            b->split[p] = std::make_unique<BlendState>();
            b->split[p]->desc = desc;
            memcpy(b->split[p]->attachments, passes[p], sizeof passes[p]);
            b->split[p]->key = blend_attachment_key(b->split[p]->attachments, desc.AlphaToCoverageEnable);
        }
        static std::atomic<unsigned> noted{0};
        if (noted.fetch_add(1, std::memory_order_relaxed) < 8) {
            const auto& a = b->attachments[0];
            log("RDVK_DUAL_SOURCE color %d,%d op %d alpha %d,%d op %d mask %x -> passes %u,%u tile=%u", int(a.srcColorBlendFactor),
                int(a.dstColorBlendFactor), int(a.colorBlendOp), int(a.srcAlphaBlendFactor), int(a.dstAlphaBlendFactor), int(a.alphaBlendOp),
                a.colorWriteMask, unsigned(dual_pass_of(passes[0])), unsigned(dual_pass_of(passes[1])),
                b->tile ? unsigned(dual_pass_of(b->tile->attachments)) : 0u);
        }
    }
    b->key = blend_attachment_key(b->attachments, desc.AlphaToCoverageEnable, b->split[0] != nullptr);
    *out = b;
    return d3d::HR_S_OK;
}
uint32_t create_depth(const d3d::DEPTH_STENCIL_DESC& desc, DepthState** out) { auto* d = new DepthState(); d->desc = desc; *out = d; return d3d::HR_S_OK; }
uint32_t create_raster(const d3d::RASTERIZER_DESC& desc, RasterState** out) { auto* r = new RasterState(); r->desc = desc; *out = r; return d3d::HR_S_OK; }
uint32_t create_query(const d3d::QUERY_DESC& desc, Query** out) { auto* q = new Query(); q->desc = desc; *out = q; return d3d::HR_S_OK; }
}  // namespace rdvk
