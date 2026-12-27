"""debug.prey.rdvk_fragbarrier and rdvk_carryclear (on for Mali) with the production bodies of the barrier code: random clears,
uploads, copies, draws and passes on a texture with mips and layers against a model of Vulkan's rules.  Every access finds
the layout it needs, every write before it is visible to its stage, and the pixels are those of the guest's order."""
import shutil
import subprocess
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import pytest

from test_ui_resolution import function

ROOT = Path(__file__).resolve().parents[1]
SOURCE = (ROOT / "android/vulkan/lib/context.cpp").read_text(encoding="utf-8")
STUBS = r'''
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <random>
#include <type_traits>
#include <vector>
#include <vulkan/vulkan_core.h>
#define CHECK(x) do { if (!(x)) { printf("line %d: %s\n", __LINE__, #x); exit(1); } } while (0)
constexpr uint32_t MAX_RT = 8, MAX_SRV = 32, MAX_UAV = 8, MIPS = 3, LAYERS = 2, SUBS = MIPS * LAYERS;
namespace d3d { enum { BIND_UNORDERED_ACCESS = 0x80, BIND_RENDER_TARGET = 0x20, BIND_SHADER_RESOURCE = 8, MAP_READ = 1 };
struct BUFFER_DESC { uint32_t ByteWidth = 0, Usage = 0, BindFlags = 0, CPUAccessFlags = 0; }; struct BOX { uint32_t left, top, front, right, bottom, back; };
struct MAPPED_SUBRESOURCE { uint64_t pData = 0; uint32_t RowPitch, DepthPitch; }; constexpr uint32_t HR_S_OK = 0; }
enum Stage { VS, HS, DS, GS, PS, CS };
enum Dirty : uint64_t { D_ALL = ~0ull };
enum { PE_SPLIT };
enum class Kind { Texture2D, Texture1D, Texture3D };
struct Format { VkFormat image, view; bool srgb; };
static const Format& format(uint32_t dxgi) {
    static const Format unorm{VK_FORMAT_R8G8B8A8_UNORM, VK_FORMAT_R8G8B8A8_UNORM, false}, srgb{VK_FORMAT_R8G8B8A8_UNORM, VK_FORMAT_R8G8B8A8_SRGB, true};
    return dxgi == 29 ? srgb : unorm; }
struct Object {};
struct Buffer : Object { d3d::BUFFER_DESC desc; uint64_t backing_generation = 0; std::vector<uint8_t> bytes; };
struct Texture : Object {
    VkImage image = VkImage(1); Kind kind = Kind::Texture2D; uint32_t mips = MIPS, layers = LAYERS, bind = 0x28;
    VkImageAspectFlags aspect = VK_IMAGE_ASPECT_COLOR_BIT; VkFormat vk_format = VK_FORMAT_R8G8B8A8_UNORM;
    bool ui_attachment = false, geometry_hidden = false, mixed_layouts = false;
    std::vector<VkImageLayout> layouts = std::vector<VkImageLayout>(SUBS);
    struct HeldClear { bool color = false, depth = false, stencil = false; VkClearValue value{}; VkImageSubresourceRange range{};
        uint32_t width = 0, height = 0; VkFormat format = VK_FORMAT_UNDEFINED; } held;
    bool holds_clear() const { return held.color || held.depth || held.stencil; }
    VkImageLayout layout(uint32_t mip, uint32_t layer) const { CHECK(mip < mips && layer < layers); return layouts[layer * mips + mip]; }
};
struct View : Object { Texture* texture = nullptr; Buffer* buffer = nullptr; VkImageSubresourceRange range{}; uint32_t width = 8, height = 8, dxgi = 28;
    VkFormat format = VK_FORMAT_R8G8B8A8_UNORM; bool read_only_depth = false, read_only_stencil = false; };
struct Shader { struct BindingInfo { uint32_t space, slot; }; std::vector<BindingInfo> bindings; };
struct InputLayout { struct Attribute { uint32_t location, binding, format_dxgi, offset; }; std::vector<Attribute> attributes; };
struct VertexBinding { Buffer* buffer = nullptr; uint32_t offset = 0, stride = 0; };
struct StageBindings { View* srv[MAX_SRV] = {}; };
struct PendingClear { bool color = false, depth = false, stencil = false, discard = false; VkClearValue value{}; };
static struct { struct { bool geometry = false, tessellation = false, defer_attachment_transitions = false, tile_color = false; } caps; VkCommandBuffer cmd() { return VkCommandBuffer(1); } } gpu;
static struct { bool fragbarrier = true, carryclear = true; } levers;
static bool tracing = false;
static uint32_t changed_spaces; constexpr uint32_t all_stage_cb = 1;
static void log(const char*, ...) {}
static void rdvk_diag_barrier() {}
static uint32_t transfer_begin(VkCommandBuffer) { return 0; }
static void transfer_end(uint32_t, VkCommandBuffer, const char*, const Texture*) {}

/* The GPU: what the commands say, one value per subresource. */
constexpr VkAccessFlags WRITES = VK_ACCESS_SHADER_WRITE_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT |
    VK_ACCESS_TRANSFER_WRITE_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
struct Sub {
    VkImageLayout layout = VK_IMAGE_LAYOUT_UNDEFINED; float value = 0;
    VkPipelineStageFlags wrote = 0, sees = 0; VkAccessFlags wrote_access = 0, sees_access = 0;   /* last write; who sees it */
    VkPipelineStageFlags readers = 0;                                                            /* reads since then */
    void barrier(VkPipelineStageFlags src, VkAccessFlags src_access, VkPipelineStageFlags dst, VkAccessFlags dst_access, bool changes) {
        const auto in = [](VkPipelineStageFlags set, VkPipelineStageFlags s) { return (set & VK_PIPELINE_STAGE_ALL_COMMANDS_BIT) || !(s & ~set); };
        const bool made = !wrote || (in(src, wrote) && (src_access & (wrote_access | VK_ACCESS_MEMORY_WRITE_BIT)));
        const bool chained = (src & VK_PIPELINE_STAGE_ALL_COMMANDS_BIT) || (sees && (src & sees));
        if (changes) {   /* the new layout is a write of its own: after everything before it, seen by dst */
            CHECK(made || chained); CHECK(in(src, readers));
            wrote = dst; wrote_access = 0; sees = dst; sees_access = dst_access; readers = 0;
        } else if (made || chained) { sees |= dst; sees_access |= dst_access; }
    }
    void use(VkPipelineStageFlags stage, VkAccessFlags access, VkImageLayout want) {
        CHECK(layout == want);
        CHECK(!wrote || (sees & (stage | VK_PIPELINE_STAGE_ALL_COMMANDS_BIT)));
        CHECK(!wrote || (sees_access & (access | (access & WRITES ? VK_ACCESS_MEMORY_WRITE_BIT : VK_ACCESS_MEMORY_READ_BIT))));
        if (access & WRITES) { wrote = stage; wrote_access = access; sees = 0; sees_access = 0; readers = 0; } else readers |= stage;
    }
};
static Sub real[SUBS]; static unsigned barriers_seen, transfers, geometry_waits; static VkPipelineStageFlags last_dst;
struct Vk {
    void vkCmdPipelineBarrier(VkCommandBuffer, VkPipelineStageFlags src, VkPipelineStageFlags dst, VkDependencyFlags, uint32_t memories, const VkMemoryBarrier* m,
                              uint32_t, const VkBufferMemoryBarrier*, uint32_t n, const VkImageMemoryBarrier* images) {
        ++barriers_seen; last_dst = dst;
        constexpr VkPipelineStageFlags tess = VK_PIPELINE_STAGE_TESSELLATION_CONTROL_SHADER_BIT | VK_PIPELINE_STAGE_TESSELLATION_EVALUATION_SHADER_BIT;
        CHECK(gpu.caps.tessellation || !((src | dst) & tess)); CHECK(gpu.caps.geometry || !((src | dst) & VK_PIPELINE_STAGE_GEOMETRY_SHADER_BIT));
        for (uint32_t i = 0; i < memories; ++i) for (Sub& s : real) s.barrier(src, m[i].srcAccessMask, dst, m[i].dstAccessMask, false);
        for (uint32_t i = 0; i < n; ++i) {
            const VkImageMemoryBarrier& b = images[i];
            Sub& s = real[b.subresourceRange.baseArrayLayer * MIPS + b.subresourceRange.baseMipLevel];
            CHECK(b.oldLayout == s.layout);
            s.barrier(src, b.srcAccessMask, dst, b.dstAccessMask, b.oldLayout != b.newLayout);
            s.layout = b.newLayout;
        }
    }
    void vkCmdClearColorImage(VkCommandBuffer, VkImage, VkImageLayout layout, const VkClearColorValue* v, uint32_t, const VkImageSubresourceRange* r) {
        ++transfers; Sub& s = real[r->baseArrayLayer * MIPS + r->baseMipLevel];
        s.use(VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT, layout); s.value = v->float32[0];
    }
    void vkCmdClearDepthStencilImage(VkCommandBuffer, VkImage, VkImageLayout, const VkClearDepthStencilValue*, uint32_t, const VkImageSubresourceRange*) { ++transfers; }
} static vk;
'''
CONTEXT = r'''
struct Context {
    enum { PE_SPLIT, PE_TARGETS };
    VkCommandBuffer cmd_ = VkCommandBuffer(1); bool in_pass_ = false; uint64_t dirty_ = 0, held_folded_ = 0, held_settled_ = 0, carried_clears = 0, geometry_barriers = 0;
    View *rtv_[MAX_RT] = {}, *dsv_ = nullptr, *uav_gfx_[MAX_UAV] = {}; uint32_t rt_count_ = 0; PendingClear clear_[MAX_RT + 1];
    std::vector<Texture*> held_, attachment_layouts_; Shader* shader_[5] = {}; StageBindings stage_[6]; VertexBinding vb_[4]; Buffer* ib_ = nullptr;
    bool compute_hidden_ = false, compute_reads_ = false;
    void equal_lost(const Object*) {} void use(Texture*) {} void end_pass(int) { in_pass_ = false; }
    void transition(Texture*, const VkImageSubresourceRange&, VkImageLayout, bool rebind = false); void transition_view(View* v, VkImageLayout l) { transition(v->texture, v->range, l); }
    bool hold_clear(View*, bool, bool, bool, const VkClearValue&); void drop_held(Texture*); void settle(Texture*); void fold_held_clears(uint32_t, uint32_t);
    bool carry_clears(); void geometry_visible(); bool srv_ready(const View&, VkImageLayout) const; bool reads_compute_buffers() const; bool geometry_writes_buffers() const;
    /* the cube of the decals */
    uint32_t ib_offset_ = 0, ib_format_ = 57; InputLayout* layout_ = nullptr; uint64_t frames = 0; uint32_t reads = 0;
    MESH
    bool decal_corners(uint32_t, int32_t);
    uint32_t create_buffer(const d3d::BUFFER_DESC& d, const void*, Buffer** out, bool) { *out = new Buffer; (*out)->desc = d; (*out)->bytes.resize(d.ByteWidth); return 0; }
    void copy_region(Buffer* dst, int, int, int, int, Buffer* src, int, const d3d::BOX* b) { ++reads; memcpy(dst->bytes.data(), src->bytes.data() + b->left, b->right - b->left); }
    uint32_t map(Buffer* b, uint32_t, uint32_t, uint32_t, d3d::MAPPED_SUBRESOURCE* m) { m->pData = uint64_t(b->bytes.data()); return 0; }
    void unmap(Buffer*, uint32_t) {} void release(Buffer* b) { delete b; }
};
'''
MAIN = r'''
static VkImageSubresourceRange range(uint32_t mip, uint32_t mips, uint32_t layer, uint32_t layers, VkImageAspectFlags a = VK_IMAGE_ASPECT_COLOR_BIT) { return {a, mip, mips, layer, layers}; }
struct World {
    Texture t; Context c; float want[SUBS] = {}; View attach[SUBS], sample; float next = 1;
    World() { for (Sub& s : real) s = Sub{}; for (uint32_t i = 0; i < SUBS; ++i) { attach[i].texture = &t; attach[i].range = range(i % MIPS, 1, i / MIPS, 1); } sample.texture = &t; }
    void finish() { barriers.flush(c.cmd_); for (uint32_t i = 0; i < SUBS; ++i) CHECK(t.layouts[i] == real[i].layout); }
    void clear(uint32_t i) { VkClearValue v{}; v.color.float32[0] = want[i] = next++; CHECK(c.hold_clear(&attach[i], true, false, false, v)); }
    void upload(uint32_t i) {   /* update_subresource: a copy in the frame's command buffer */
        c.settle(&t);
        c.transition(&t, attach[i].range, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL); barriers.flush(c.cmd_);
        real[i].use(VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL); real[i].value = want[i] = next++;
        if (!(int(next) % 3)) c.transition(&t, attach[i].range, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);   /* else left as a copy leaves it */
    }
    void mips() {   /* generate_mips of layer 0 */
        c.settle(&t);
        for (uint32_t m = 1; m < MIPS; ++m) {
            c.transition(&t, range(m - 1, 1, 0, 1), VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL); c.transition(&t, range(m, 1, 0, 1), VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL); barriers.flush(c.cmd_);
            real[m - 1].use(VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_READ_BIT, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
            real[m].use(VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
            real[m].value = real[m - 1].value; want[m] = want[m - 1];
        }
    }
    void draw(uint32_t i, bool clears) {   /* a pass that has subresource i attached */
        c.rt_count_ = 1; c.rtv_[0] = &attach[i]; c.clear_[0] = PendingClear{};
        if (clears) { c.clear_[0].color = true; c.clear_[0].value.color.float32[0] = next++; }
        c.fold_held_clears(8, 8);
        c.transition(&t, attach[i].range, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, true); barriers.flush(c.cmd_);
        if (c.clear_[0].color) real[i].value = c.clear_[0].value.color.float32[0];
        if (clears) want[i] = c.clear_[0].value.color.float32[0];
        real[i].use(VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_COLOR_ATTACHMENT_READ_BIT, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL); CHECK(real[i].value == want[i]);
        if (gpu.caps.tile_color) real[i].use(VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_ACCESS_COLOR_ATTACHMENT_READ_BIT, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);   /* dual_source.h */
        real[i].use(VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL); real[i].value = want[i] = next++;
        c.rt_count_ = 0; c.rtv_[0] = nullptr; c.clear_[0] = PendingClear{};
    }
    void carried(uint32_t i) {   /* bound and cleared, then other targets before any draw */
        c.settle(&t);
        c.rt_count_ = 1; c.rtv_[0] = &attach[i]; c.clear_[0].color = true; c.clear_[0].value.color.float32[0] = want[i] = next++;
        CHECK(c.carry_clears() && !c.clear_[0].color && t.holds_clear()); c.rt_count_ = 0; c.rtv_[0] = nullptr;
    }
    void read(bool vertex, uint32_t mip, uint32_t mips, uint32_t layer, uint32_t layers) {   /* prepare_draw's rule for a sampled view */
        sample.range = range(mip, mips, layer, layers);
        if (mip + mips == MIPS && int(next) % 2) sample.range.levelCount = VK_REMAINING_MIP_LEVELS;      /* as objects.cpp keeps them */
        if (layer + layers == LAYERS && int(next) % 3) sample.range.layerCount = VK_REMAINING_ARRAY_LAYERS;
        const VkImageLayout ro = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        if (t.holds_clear()) c.settle(&t);
        if (!c.srv_ready(sample, ro)) c.transition_view(&sample, ro);
        if (vertex && t.geometry_hidden) { c.geometry_visible(); t.geometry_hidden = false; }
        barriers.flush(c.cmd_);
        for (uint32_t l = layer; l < layer + layers; ++l) for (uint32_t m = mip; m < mip + mips; ++m) {
            Sub& s = real[l * MIPS + m];
            s.use(vertex ? VK_PIPELINE_STAGE_VERTEX_SHADER_BIT : VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_ACCESS_SHADER_READ_BIT, ro);
            CHECK(s.value == want[l * MIPS + m]);
        }
    }
};
static void textures() {
    for (int run = 0; run < 3000; ++run) {
        std::mt19937 rng(run); auto below = [&](uint32_t n) { return uint32_t(rng() % n); };
        levers.fragbarrier = run & 1; gpu.caps.defer_attachment_transitions = run & 2; gpu.caps.geometry = run & 4; gpu.caps.tessellation = run & 8; gpu.caps.tile_color = run & 16;
        barriers = Barriers{}; World w;
        for (uint32_t i = 0; i < SUBS; ++i) w.upload(i);
        for (int k = 0; k < 60; ++k) {
            const uint32_t i = below(SUBS), mip = below(MIPS), layer = below(LAYERS);
            switch (below(7)) {
                case 0: w.clear(i); break;
                case 1: w.carried(i); break;
                case 2: w.upload(i); break;
                case 3: w.mips(); break;
                case 4: w.draw(i, below(3) == 0); break;
                case 5: w.read(below(2), mip, 1 + below(MIPS - mip), layer, 1 + below(LAYERS - layer)); break;
                case 6: w.read(below(2), 0, MIPS, 0, LAYERS); break;
            }
            w.finish();
        }
        w.read(true, 0, MIPS, 0, LAYERS); w.read(false, 0, MIPS, 0, LAYERS);
        const unsigned before = barriers_seen; w.read(false, 0, MIPS, 0, LAYERS); CHECK(barriers_seen == before && !w.t.mixed_layouts);
    }
}
static void clears() {
    Texture t; Context c; View v; v.texture = &t; v.range = range(0, 1, 0, 1); barriers = Barriers{};
    auto carry = [&](float x) { c.drop_held(&t); c.rt_count_ = 1; c.rtv_[0] = &v; c.clear_[0] = PendingClear{}; c.clear_[0].color = true;
        for (float& f : c.clear_[0].value.color.float32) f = x; const bool done = c.carry_clears(); CHECK(done != c.clear_[0].color && done == t.holds_clear()); return done; };
    CHECK(carry(0.5f) && carry(1));
    v.dxgi = 29; v.format = VK_FORMAT_R8G8B8A8_SRGB;                        /* the image keeps UNORM: a transfer clear writes other bytes */
    CHECK(!carry(0.5f) && carry(0) && carry(1));
    v.dxgi = 28; v.format = VK_FORMAT_R8G8B8A8_UINT; CHECK(!carry(0) && !carry(0.5f));
    /* A stencil clear and a pass that reads the depth: the attachment has a read-only layout, so no load op CLEAR. */
    Texture d; d.mips = d.layers = 1; d.layouts.assign(1, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL); d.aspect = VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT;
    for (int kind = 0; kind < 3; ++kind) {
        Context e; View writable; writable.texture = &d; writable.range = range(0, 1, 0, 1, d.aspect); View bound = writable;
        bound.read_only_depth = kind == 1; bound.read_only_stencil = kind == 2; barriers = Barriers{}; for (Sub& s : real) { s = Sub{}; s.layout = d.layouts[0]; }
        CHECK(e.hold_clear(&writable, false, false, true, VkClearValue{})); const unsigned before = transfers;
        e.dsv_ = &bound; e.fold_held_clears(8, 8);
        CHECK(!d.holds_clear() && e.clear_[MAX_RT].stencil == (kind == 0) && transfers - before == (kind ? 1u : 0u));
    }
}
/* A clear through an sRGB view that ends as a transfer into the UNORM image: the byte an attachment clear leaves there. */
/* The open pass tests one layer of a depth array and the shader samples all of them. */
static void read_only_depth() {
    const VkImageLayout ro = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL, mixed = VK_IMAGE_LAYOUT_DEPTH_READ_ONLY_STENCIL_ATTACHMENT_OPTIMAL, late = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    const VkImageAspectFlags both = VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT;
    for (int alias = 0; alias < 2; ++alias) for (uint32_t at = 0; at < 2; ++at) {   /* alias: the interface's depth keeps its stencil writable */
        Texture d; d.mips = 1; d.layers = 2; d.aspect = both; d.ui_attachment = alias; d.mixed_layouts = true; d.layouts.assign(2, ro);
        View dsv, all, one; dsv.texture = all.texture = one.texture = &d; dsv.read_only_depth = true; dsv.read_only_stencil = !alias;
        dsv.range = one.range = range(0, 1, at, 1, both); all.range = range(0, 1, 0, VK_REMAINING_ARRAY_LAYERS, both);
        Context c; c.dsv_ = &dsv; c.in_pass_ = true; gpu.caps.defer_attachment_transitions = false;
        d.layouts[at] = depth_attachment_layout(&dsv); CHECK(d.layouts[at] == (alias ? mixed : ro));
        CHECK(c.srv_ready(one, ro) && c.srv_ready(all, ro));
        d.mixed_layouts = true; d.layouts[1 - at] = late; CHECK(c.srv_ready(one, ro) && !c.srv_ready(all, ro));     /* a cleared layer */
        if (alias) {
            d.layouts[1 - at] = mixed; CHECK(!c.srv_ready(all, ro)); d.layouts[1 - at] = ro;                       /* not the attached one */
            c.in_pass_ = false; CHECK(!c.srv_ready(all, ro)); c.in_pass_ = true;
            d.layouts[at] = late; CHECK(!c.srv_ready(one, ro)); d.layouts[at] = mixed;
            dsv.read_only_depth = false; CHECK(!c.srv_ready(all, ro));
        }
    }
}
static void srgb_clears() {
    Texture t; Context c; View v; v.texture = &t; v.range = range(0, 1, 0, 1); v.dxgi = 29; v.format = VK_FORMAT_R8G8B8A8_SRGB;
    const float in[] = {0, 0.001f, 0.0031308f, 0.01f, 0.25f, 0.5f, 0.9f, 1, 7, -1, NAN}; const int bytes[] = {0, 3, 10, 25, 137, 188, 243, 255, 255, 0, 0};
    for (int i = 0; i < 11; ++i) {
        barriers = Barriers{}; for (uint32_t s = 0; s < SUBS; ++s) { real[s] = Sub{}; real[s].layout = t.layouts[s]; }
        VkClearValue x{}; for (float& f : x.color.float32) f = in[i];
        CHECK(c.hold_clear(&v, true, false, false, x)); c.settle(&t); CHECK(std::lround(real[0].value * 255) == bytes[i]);
        const VkClearColorValue same = image_clear_value(x.color, VK_FORMAT_R8G8B8A8_UNORM, VK_FORMAT_R8G8B8A8_UNORM), other = image_clear_value(x.color, v.format, t.vk_format);
        CHECK(!memcmp(&same, &x.color, 16) && !memcmp(&other.float32[3], &x.color.float32[3], 4));                        /* a view of the same format; alpha */
    }
}
static void compute() {
    Buffer uav, plain; uav.desc.BindFlags = d3d::BIND_UNORDERED_ACCESS; View v; v.buffer = &uav; Context c; Shader reads{{{2, 0}}}, writes{{{3, 0}}};
    CHECK(!c.geometry_writes_buffers() && !c.reads_compute_buffers());
    c.shader_[VS] = &reads; c.stage_[VS].srv[0] = &v; CHECK(c.reads_compute_buffers() && !c.geometry_writes_buffers());
    c.stage_[VS].srv[0] = nullptr; c.uav_gfx_[0] = &v; CHECK(!c.geometry_writes_buffers());
    c.shader_[PS] = &writes; CHECK(!c.geometry_writes_buffers());
    c.shader_[GS] = &writes; CHECK(c.geometry_writes_buffers() && c.reads_compute_buffers());
    for (int f = 0; f < 4; ++f) {
        gpu.caps.geometry = f & 1; gpu.caps.tessellation = f & 2; c.compute_hidden_ = c.compute_reads_ = true; c.geometry_visible(); barriers.flush(c.cmd_);
        CHECK(!c.compute_hidden_ && !c.compute_reads_ && (last_dst & VK_PIPELINE_STAGE_VERTEX_SHADER_BIT));
        CHECK(!(last_dst & VK_PIPELINE_STAGE_GEOMETRY_SHADER_BIT) == !gpu.caps.geometry && !(last_dst & VK_PIPELINE_STAGE_TESSELLATION_CONTROL_SHADER_BIT) == !gpu.caps.tessellation);
    }
}
static void cube() {
    Context c; InputLayout in; in.attributes = {{0, 0, 6, 0}}; Buffer vb, ib; const uint32_t stride = 24;
    vb.desc.ByteWidth = 4096; vb.bytes.resize(4096); ib.desc.ByteWidth = 4096; ib.bytes.resize(4096);
    auto corner = [&](uint32_t at, int i, float scale) { const float p[3] = {i & 1 ? scale : 0, i & 2 ? scale : 0, i & 4 ? scale : 0}; memcpy(vb.bytes.data() + at + i * stride, p, 12); };
    for (int i = 0; i < 8; ++i) { corner(0, i, 1); corner(12, i, 2); corner(2048, i, 5); }
    for (int i = 0; i < 2048; ++i) { const uint16_t x = uint16_t(i % 8); memcpy(ib.bytes.data() + 2 * i, &x, 2); }
    c.vb_[0] = {&vb, 0, stride}; c.ib_ = &ib; c.layout_ = &in;
    auto size = [&] { CHECK(c.decal_corners(0, 0)); return c.decal_mesh_.hi[0] - c.decal_mesh_.lo[0]; };
    CHECK(size() == 1 && c.reads == 2 && size() == 1 && c.reads == 2);
    c.decal_mesh_written(&vb, 2048, 500); c.decal_mesh_written(&ib, 72, 1000); CHECK(size() == 1 && c.reads == 2);   /* other parts of the pool */
    for (int i = 0; i < 8; ++i) corner(0, i, 3);
    c.decal_mesh_written(&vb, 170, 4); CHECK(size() == 3 && c.reads == 4);
    in.attributes[0].offset = 12; CHECK(size() == 2 && c.reads == 6);                                                  /* another position */
    c.vb_[0].offset = 2048; in.attributes[0].offset = 0; CHECK(size() == 5 && c.reads == 8);
    c.vb_[0].offset = 0; CHECK(!c.decal_corners(0, 0));                                                                /* four reads: enough for now */
    c.frames = 600; CHECK(size() == 3);
    c.ib_format_ = 42; c.frames = 1200; CHECK(!c.decal_corners(0, 0));                                                 /* the same bytes as 32-bit indices */
    c.ib_format_ = 57; c.frames = 1800; CHECK(size() == 3); vb.desc.BindFlags = d3d::BIND_UNORDERED_ACCESS; CHECK(!c.decal_corners(0, 0));
}
int main() { textures(); clears(); read_only_depth(); srgb_clears(); compute(); cube(); puts("ok"); }
'''


def production():
    """The bodies under test, with the declarations they need, straight from context.cpp and context.h."""
    first = SOURCE.index("/* Stage bits of a disabled feature")
    helpers = SOURCE[first:SOURCE.index("VkPrimitiveTopology vk_topology(")]
    mesh = (ROOT / "android/vulkan/lib/context.h").read_text(encoding="utf-8")
    mesh = mesh[mesh.index("    struct DecalMesh {"):mesh.index("    uint64_t decal_read_frame_ = 0;")] + "uint64_t decal_read_frame_ = 0;"
    bodies = "\n".join(function(SOURCE, name) for name in (
        "bool srgb_view(", "VkClearColorValue image_clear_value(", "uint32_t mip_end(", "uint32_t layer_end(", "bool srv_layout_matches(", "static VkImageLayout depth_attachment_layout(", "static bool same_range(", "void Context::transition(", "bool Context::hold_clear(",
        "void Context::drop_held(", "void Context::settle(", "void Context::fold_held_clears(", "bool Context::carry_clears(", "void Context::geometry_visible(",
        "bool Context::srv_ready(", "bool Context::reads_compute_buffers(", "bool Context::geometry_writes_buffers(", "bool Context::decal_corners(", "void Context::decal_mesh_written("))
    return STUBS + helpers + "static bool fold_clears_on() { return true; }\n" + CONTEXT.replace("MESH", mesh) + bodies + MAIN


def run(tmp_path, source):
    zig = shutil.which("zig")
    if not zig:
        pytest.skip("zig is not installed")
    (tmp_path / "t.cpp").write_text(source, encoding="utf-8")
    built = subprocess.run([zig, "c++", "-std=c++20", "-O1", "-w", "-I", str(ROOT / "third_party/dxvk/include/vulkan/include"), str(tmp_path / "t.cpp"), "-o", str(tmp_path / "t.exe")],
                           capture_output=True, text=True)
    assert not built.returncode, built.stderr[-4000:]
    return subprocess.run([str(tmp_path / "t.exe")], capture_output=True, text=True).stdout


def test_barriers(tmp_path):
    assert run(tmp_path, production()) == "ok\n"


MUTANTS = [
    ("for (uint32_t layer = range.baseArrayLayer; layer < layers; ++layer)\n        for (uint32_t mip = range.baseMipLevel; mip < mips; ++mip) {\n            const VkImageLayout now",
     "for (uint32_t layer = range.baseArrayLayer; layer < range.baseArrayLayer + range.layerCount; ++layer)\n        for (uint32_t mip = range.baseMipLevel; mip < range.baseMipLevel + range.levelCount; ++mip) {\n            const VkImageLayout now"),
    ("if (!attached || now != attached_layout) return false;", "if (!attached) return false;"),
    ("layer < a.baseArrayLayer || layer >= layer_end(t, a)", "false"),
    ("if (!t->mixed_layouts || (range.levelCount", "if (true || (range.levelCount"),                  # only the first mip and layer
    (" && layout != VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL) continue;", ") continue;"),                 # clear, then upload
    ("(dsv_->read_only_stencil || depth_attachment_layout(dsv_) == VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL)", "dsv_->read_only_stencil"),
    (" && same_value(rtv_[i], clear_[i].value.color)", ""),
    ("image_clear_value(h.value.color, h.format, t->vk_format)", "h.value.color"),
    ("t->geometry_hidden = true;", ""),
    ("if (gpu.caps.tile_color && !source) stage |=", "if (false) stage |="),
    ("if (!gpu.caps.geometry) stages", "if (false) stages"),
    ("hit(m.key.vertices, m.vertex_at, m.vertex_bytes)", "false"),
    ("position->offset,\n", "0,\n"),
]


def test_it_would_notice(tmp_path):
    source = production()

    def one(n):
        good, bad = MUTANTS[n]
        assert source.count(good) == 1, good
        folder = tmp_path / str(n)
        folder.mkdir()
        return run(folder, source.replace(good, bad))
    with ThreadPoolExecutor(4) as pool:
        for (good, _), out in zip(MUTANTS, pool.map(one, range(len(MUTANTS)))):
            print(out.strip(), "<-", good)
            assert out.startswith("line "), good
