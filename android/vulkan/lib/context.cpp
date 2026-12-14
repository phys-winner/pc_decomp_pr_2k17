#include "stability.h"
#include "context.h"
#include "present.h"
#include <sys/stat.h>
#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <deque>
#include <cstring>
#include "texcache.h"
#include "geometry.h"
#include "pipeline.h"
#include "rdvk.h"
#include "a8xx_rdvk.h"

namespace rdvk {
Context g_ctx;

static uint64_t ls_color_load, ls_color_clear, ls_color_dontcare, ls_color_store, ls_color_store_dontcare;
static uint64_t ls_depth_load, ls_depth_clear, ls_depth_dontcare, ls_depth_store, ls_depth_store_dontcare, ls_discard;
static uint32_t diag_copies_n, diag_barriers_n, diag_dispatches_n;

struct DiagRec {
    uint32_t w, h, draws0, draws, disp, copies, barriers, folded;
    int open;
    char color[96], depth[24], load[80], store[80];
};
static DiagRec diag_recs[300];
static int diag_rec_n, diag_capturing, diag_arm, diag_latched, diag_dumped, diag_world_n;

void rdvk_diag_copy() { if (gpu.diag_enabled) ++diag_copies_n; }
void rdvk_diag_barrier() { if (gpu.diag_enabled) ++diag_barriers_n; }
void rdvk_diag_dispatch() { if (gpu.diag_enabled) ++diag_dispatches_n; }
void rdvk_diag_note_discard() { if (gpu.diag_enabled) ++ls_discard; }

static void diag_close(uint32_t draws) {
    if (diag_rec_n <= 0) return;
    DiagRec& r = diag_recs[diag_rec_n - 1];
    if (!r.open) return;
    r.draws = draws >= r.draws0 ? draws - r.draws0 : 0;
    r.open = 0;
}

void rdvk_diag_pass_open(uint32_t w, uint32_t h, const char* color, const char* depth, const char* load, const char* store,
                         uint32_t draws, uint32_t folded) {
    if (!gpu.diag_enabled || !diag_arm || diag_rec_n >= 300) return;
    diag_close(draws);
    diag_capturing = 1;
    DiagRec& r = diag_recs[diag_rec_n++];
    r = DiagRec{};
    r.w = w; r.h = h; r.draws0 = draws; r.open = 1; r.folded = folded;
    r.disp = diag_dispatches_n; r.copies = diag_copies_n; r.barriers = diag_barriers_n;
    snprintf(r.color, sizeof r.color, "%s", color && color[0] ? color : "-");
    snprintf(r.depth, sizeof r.depth, "%s", depth && depth[0] ? depth : "-");
    snprintf(r.load, sizeof r.load, "%s", load ? load : "-");
    snprintf(r.store, sizeof r.store, "%s", store ? store : "-");
}

void rdvk_diag_present(uint64_t presented, int gameplay) {
    (void)presented;
    if (!gpu.diag_enabled) return;
    if (diag_capturing) {
        diag_close((uint32_t)std::min<uint64_t>(g_ctx.draws, UINT32_MAX));
        for (int i = 0; i < diag_rec_n; ++i) {
            DiagRec& r = diag_recs[i];
            log("RDVK_FRAME_PASS i=%d w=%u h=%u color=%s depth=%s load=%s store=%s draws=%u dispatches_before=%u copies_before=%u barriers_before=%u clears_folded=%u",
                i, r.w, r.h, r.color, r.depth, r.load, r.store, r.draws, r.disp, r.copies, r.barriers, r.folded);
        }
        diag_capturing = 0;
        diag_rec_n = 0;
        diag_arm = 0;
        diag_dumped = 1;
    }
    /* Count presented frames after the first gameplay signal. A menu flicker must not restart it.
     * After the dump, the next time gameplay drops, the following level can capture again. */
    if (!gameplay) {
        if (diag_dumped) { diag_latched = 0; diag_dumped = 0; diag_world_n = 0; }
    } else if (!diag_latched) {
        diag_latched = 1;
        diag_world_n = 0;
    }
    if (diag_latched && !diag_dumped) {
        ++diag_world_n;
        if (diag_world_n == 299) diag_arm = 1;
    }
    diag_copies_n = diag_barriers_n = diag_dispatches_n = 0;
}

void rdvk_diag_loadstore() {
    if (!gpu.diag_enabled) return;
    log("RDVK_LOADSTORE color_load=%llu color_clear=%llu color_dontcare=%llu color_store=%llu color_store_dontcare=%llu "
        "depth_load=%llu depth_clear=%llu depth_dontcare=%llu depth_store=%llu depth_store_dontcare=%llu discard_view=%llu",
        (unsigned long long)ls_color_load, (unsigned long long)ls_color_clear, (unsigned long long)ls_color_dontcare,
        (unsigned long long)ls_color_store, (unsigned long long)ls_color_store_dontcare,
        (unsigned long long)ls_depth_load, (unsigned long long)ls_depth_clear, (unsigned long long)ls_depth_dontcare,
        (unsigned long long)ls_depth_store, (unsigned long long)ls_depth_store_dontcare, (unsigned long long)ls_discard);
    ls_color_load = ls_color_clear = ls_color_dontcare = ls_color_store = ls_color_store_dontcare = 0;
    ls_depth_load = ls_depth_clear = ls_depth_dontcare = ls_depth_store = ls_depth_store_dontcare = 0;
    ls_discard = 0;
}

static void diag_count_op(VkAttachmentLoadOp load, VkAttachmentStoreOp store, int depth) {
    if (!gpu.diag_enabled) return;
    uint64_t& l = depth ? (load == VK_ATTACHMENT_LOAD_OP_CLEAR ? ls_depth_clear : load == VK_ATTACHMENT_LOAD_OP_DONT_CARE ? ls_depth_dontcare : ls_depth_load)
                        : (load == VK_ATTACHMENT_LOAD_OP_CLEAR ? ls_color_clear : load == VK_ATTACHMENT_LOAD_OP_DONT_CARE ? ls_color_dontcare : ls_color_load);
    ++l;
    uint64_t& s = depth ? (store == VK_ATTACHMENT_STORE_OP_DONT_CARE ? ls_depth_store_dontcare : ls_depth_store)
                        : (store == VK_ATTACHMENT_STORE_OP_DONT_CARE ? ls_color_store_dontcare : ls_color_store);
    ++s;
}

namespace {
enum Dirty : uint64_t {
    D_PIPELINE = 1, D_VIEWPORT = 2, D_SCISSOR = 4, D_RASTER = 8, D_DEPTH = 16, D_BLEND = 32, D_VB = 64, D_IB = 128,
    D_TOPOLOGY = 256, D_DESCRIPTORS = 512, D_LAYOUT = 1024, D_ALL = ~0ull
};

/* Pending barriers, flushed as one vkCmdPipelineBarrier. */
struct Barriers {
    std::vector<VkImageMemoryBarrier> images;
    VkPipelineStageFlags src = 0, dst = 0;
    VkAccessFlags memory_src = 0, memory_dst = 0;
    void flush(VkCommandBuffer cmd) {
        if (images.empty() && !memory_src) return;
        VkMemoryBarrier mem{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
        mem.srcAccessMask = memory_src; mem.dstAccessMask = memory_dst;
        rdvk_diag_barrier();
        vk.vkCmdPipelineBarrier(cmd, src ? src : VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, dst ? dst : VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, 0,
                                memory_src ? 1 : 0, &mem, 0, nullptr, uint32_t(images.size()), images.data());
        images.clear(); src = dst = 0; memory_src = memory_dst = 0;
    }
};
Barriers barriers;

constexpr VkPipelineStageFlags SHADERS = VK_PIPELINE_STAGE_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_TESSELLATION_CONTROL_SHADER_BIT |
    VK_PIPELINE_STAGE_TESSELLATION_EVALUATION_SHADER_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT;
constexpr VkPipelineStageFlags DEPTH_STAGES = VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;

void layout_access(VkImageLayout layout, bool source, VkPipelineStageFlags& stage, VkAccessFlags& access) {
    switch (layout) {
    case VK_IMAGE_LAYOUT_UNDEFINED: stage = VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT; access = 0; break;
    case VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL:
        stage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        access = source ? VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT : (VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT);
        break;
    case VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL:
        stage = DEPTH_STAGES;
        access = source ? VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT
                        : (VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT);
        break;
    case VK_IMAGE_LAYOUT_DEPTH_READ_ONLY_STENCIL_ATTACHMENT_OPTIMAL:
    case VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_STENCIL_READ_ONLY_OPTIMAL:
        stage = DEPTH_STAGES | SHADERS;
        access = source ? VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT :
            (VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT | VK_ACCESS_SHADER_READ_BIT);
        break;
    case VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL:
        stage = DEPTH_STAGES | SHADERS;
        access = source ? 0 : (VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_SHADER_READ_BIT);
        break;
    case VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL: stage = SHADERS; access = source ? 0 : VK_ACCESS_SHADER_READ_BIT; break;
    case VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL: stage = VK_PIPELINE_STAGE_TRANSFER_BIT; access = source ? 0 : VK_ACCESS_TRANSFER_READ_BIT; break;
    case VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL: stage = VK_PIPELINE_STAGE_TRANSFER_BIT; access = VK_ACCESS_TRANSFER_WRITE_BIT; break;
    case VK_IMAGE_LAYOUT_GENERAL:
        stage = SHADERS | VK_PIPELINE_STAGE_TRANSFER_BIT;
        access = source ? (VK_ACCESS_SHADER_WRITE_BIT | VK_ACCESS_TRANSFER_WRITE_BIT) : (VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT);
        break;
    case VK_IMAGE_LAYOUT_PRESENT_SRC_KHR: stage = VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT; access = 0; break;
    default: stage = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT; access = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT; break;
    }
}

VkPrimitiveTopology vk_topology(uint32_t t, uint32_t* klass, uint32_t* points) {
    *points = 0;
    switch (t) {
    case 1: *klass = 0; return VK_PRIMITIVE_TOPOLOGY_POINT_LIST;
    case 2: *klass = 1; return VK_PRIMITIVE_TOPOLOGY_LINE_LIST;
    case 3: *klass = 1; return VK_PRIMITIVE_TOPOLOGY_LINE_STRIP;
    case 5: *klass = 2; return VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP;
    case 10: *klass = 1; return VK_PRIMITIVE_TOPOLOGY_LINE_LIST_WITH_ADJACENCY;
    case 11: *klass = 1; return VK_PRIMITIVE_TOPOLOGY_LINE_STRIP_WITH_ADJACENCY;
    case 12: *klass = 2; return VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST_WITH_ADJACENCY;
    case 13: *klass = 2; return VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP_WITH_ADJACENCY;
    default:
        if (t >= 33 && t <= 64) { *klass = 3; *points = t - 32; return VK_PRIMITIVE_TOPOLOGY_PATCH_LIST; }
        *klass = 2; return VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    }
}
VkStencilOp stencil_op(uint32_t op) {
    switch (op) {
    case 2: return VK_STENCIL_OP_ZERO; case 3: return VK_STENCIL_OP_REPLACE; case 4: return VK_STENCIL_OP_INCREMENT_AND_CLAMP;
    case 5: return VK_STENCIL_OP_DECREMENT_AND_CLAMP; case 6: return VK_STENCIL_OP_INVERT; case 7: return VK_STENCIL_OP_INCREMENT_AND_WRAP;
    case 8: return VK_STENCIL_OP_DECREMENT_AND_WRAP; default: return VK_STENCIL_OP_KEEP;
    }
}
bool is_depth_texture(const Texture* t) { return t->aspect != VK_IMAGE_ASPECT_COLOR_BIT; }

bool srv_layout_matches(const View& view, VkImageLayout layout) {
    const Texture* t = view.texture;
    const auto& range = view.range;
    if (t->layout(range.baseMipLevel, range.baseArrayLayer) != layout) return false;
    if ((range.levelCount == 1 && range.layerCount == 1) || !gpu.caps.defer_attachment_transitions ||
        !(t->bind & (d3d::BIND_RENDER_TARGET | d3d::BIND_DEPTH_STENCIL))) return true;
    /* A render pass may have written a later mip or array layer of this SRV. */
    for (uint32_t layer = range.baseArrayLayer; layer < range.baseArrayLayer + range.layerCount; ++layer)
        for (uint32_t mip = range.baseMipLevel; mip < range.baseMipLevel + range.levelCount; ++mip)
            if (t->layout(mip, layer) != layout) return false;
    return true;
}

/* Last values set in the current command buffer (dynamic state). */
struct DynamicCache {
    VkCullModeFlags cull = ~0u; VkFrontFace front = VK_FRONT_FACE_MAX_ENUM;
    VkBool32 bias_enable = 2; float bias[3] = {-1, -1, -1};
    VkBool32 depth_test = 2, depth_write = 2, stencil_test = 2; VkCompareOp depth_op = VK_COMPARE_OP_MAX_ENUM;
    uint32_t stencil_hash = ~0u, stencil_ref = ~0u;
    VkPrimitiveTopology topology = VK_PRIMITIVE_TOPOLOGY_MAX_ENUM;
    float blend[4] = {-1, -1, -1, -1};
    VkViewport viewport{}; VkRect2D scissor{};
    bool viewport_valid = false, scissor_valid = false;
};
DynamicCache dyn;

/* Descriptors pushed in the current command buffer (per layout entry). */
struct PushedEntry { uint64_t a = 0, b = 0, c = 0, generation = 0; };
const PipelineLayout* pushed_layout = nullptr;
VkPipelineBindPoint pushed_point = VK_PIPELINE_BIND_POINT_MAX_ENUM;
// One bit per stage and D3D binding space. Only the current set-0 layout owns
// these bits. All resources used by a hit were already marked in this command buffer.
constexpr uint32_t descriptor_bit(uint32_t stage, uint32_t space) { return 1u << (stage * 5 + space); }
constexpr uint32_t all_stage_cb = descriptor_bit(VS, 0) | descriptor_bit(HS, 0) | descriptor_bit(DS, 0) |
                                  descriptor_bit(GS, 0) | descriptor_bit(PS, 0) | descriptor_bit(CS, 0);
constexpr uint32_t buffer_spaces = all_stage_cb | (all_stage_cb << 2) | (all_stage_cb << 3);
uint32_t changed_spaces = ~0u;
// Upload command buffers can update a published texture's tracked layout off-thread.
std::atomic<uint64_t> uploaded_layout_epoch{0};
uint64_t last_upload_epoch = 0;
PushedEntry pushed[64];
std::vector<PushedEntry> wide_pushed;
VkDescriptorSet last_set0 = VK_NULL_HANDLE;

/* debug.prey.rdvk_dyncb (PERF-PLAN 4.6): constant buffer sets (set 1) cached by set layout, buffers
 * and ranges; a draw passes the places of its constants as dynamic offsets.  Turnip copies the whole
 * pushed set into command memory at every vkCmdPushDescriptorSetKHR, and almost every draw of the
 * engine maps new constants (a DISCARD moves the buffer to a new stream slice), so the push set
 * used to change for nearly every draw.  A buffer about to be destroyed (cb_forget) takes the sets
 * that name it out of the cache; they are freed once the GPU passed the frames that used them. */
struct CbKey {
    VkDescriptorSetLayout layout = VK_NULL_HANDLE;
    uint32_t n = 0;
    VkBuffer buffer[16] = {};
    uint32_t range[16] = {};
    bool operator==(const CbKey& o) const {
        return layout == o.layout && n == o.n && !memcmp(buffer, o.buffer, sizeof(VkBuffer) * n) && !memcmp(range, o.range, 4 * n);
    }
};
struct CbKeyHash {
    size_t operator()(const CbKey& k) const {
        uint64_t h = 1469598103934665603ull;
        h = (h ^ uint64_t(k.layout)) * 1099511628211ull;
        for (uint32_t i = 0; i < k.n; ++i) { h = (h ^ uint64_t(k.buffer[i])) * 1099511628211ull; h = (h ^ k.range[i]) * 1099511628211ull; }
        return size_t(h);
    }
};
struct CbBound { const PipelineLayout* layout = nullptr; VkDescriptorSet set = VK_NULL_HANDLE; CbKey key; uint32_t offset[16] = {}; uint64_t generation[16] = {}; };
CbBound cb_bound[2];   /* graphics, compute: what the current command buffer has in set 1 */
struct CbSet { VkDescriptorSet set; VkDescriptorPool pool; };
std::unordered_map<CbKey, CbSet, CbKeyHash> cb_sets;
std::unordered_map<VkBuffer, std::vector<CbKey>> cb_by_buffer;   /* keys may be stale (already evicted) */
std::vector<VkDescriptorPool> cb_pools, cb_free_pools;
std::vector<std::pair<uint64_t, VkDescriptorPool>> cb_retired;   /* (serial, pool): reset once completed */
struct CbLater { uint64_t serial; CbSet set; };
std::vector<CbLater> cb_free_later;                              /* evicted sets, freed once completed */
std::mutex cb_forget_mutex;
std::vector<VkBuffer> cb_forget_list;
std::atomic<bool> cb_forget_pending{false};
uint64_t cb_stat_hits = 0, cb_stat_new = 0, cb_stat_offsets = 0, cb_stat_flushes = 0, cb_stat_evicted = 0;

void cb_reclaim(bool pressure = false) {
    for (size_t i = 0; i < cb_free_later.size();) {
        if (gpu.can_retire(cb_free_later[i].serial, pressure && cb_free_pools.empty())) {
            vk.vkFreeDescriptorSets(gpu.device, cb_free_later[i].set.pool, 1, &cb_free_later[i].set.set);
            cb_free_later[i] = cb_free_later.back();
            cb_free_later.pop_back();
        } else ++i;
    }
    for (size_t i = 0; i < cb_retired.size();) {
        if (gpu.can_retire(cb_retired[i].first, pressure && cb_free_pools.empty())) {
            vk.vkResetDescriptorPool(gpu.device, cb_retired[i].second, 0);
            cb_free_pools.push_back(cb_retired[i].second);
            cb_retired.erase(cb_retired.begin() + long(i));
        } else ++i;
    }
}
void cb_flush() {
    for (VkDescriptorPool p : cb_pools) cb_retired.emplace_back(gpu.serial(), p);
    cb_pools.clear();
    cb_sets.clear();
    cb_by_buffer.clear();
    cb_free_later.clear();   /* their pools are reset as a whole */
    for (CbBound& b : cb_bound) b = CbBound{};
    ++cb_stat_flushes;
    cb_reclaim();
}
CbSet cb_allocate(VkDescriptorSetLayout layout) {
    for (int attempt = 0; attempt < 4; ++attempt) {
        if (!cb_pools.empty()) {
            VkDescriptorSetAllocateInfo info{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
            info.descriptorPool = cb_pools.back(); info.descriptorSetCount = 1; info.pSetLayouts = &layout;
            VkDescriptorSet set;
            if (vk.vkAllocateDescriptorSets(gpu.device, &info, &set) == VK_SUCCESS) return CbSet{set, cb_pools.back()};
        }
        cb_reclaim(true);
        if (!cb_free_pools.empty()) { cb_pools.push_back(cb_free_pools.back()); cb_free_pools.pop_back(); continue; }
        VkDescriptorPoolSize sizes[] = {{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 16384}};
        VkDescriptorPoolCreateInfo info{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        info.flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT;
        info.maxSets = 2048; info.poolSizeCount = 1; info.pPoolSizes = sizes;
        VkDescriptorPool pool;
        vk_check(vk.vkCreateDescriptorPool(gpu.device, &info, nullptr, &pool), "vkCreateDescriptorPool(cb)");
        cb_pools.push_back(pool);
    }
    stop("rdvk: constant buffer descriptor set allocation failed");
    return CbSet{};
}
/* The sets naming buffers that cb_forget() reported leave the cache (render thread, before a bind). */
void cb_evict() {
    std::vector<VkBuffer> list;
    {
        std::lock_guard<std::mutex> lock(cb_forget_mutex);
        list.swap(cb_forget_list);
        cb_forget_pending.store(false, std::memory_order_relaxed);
    }
    for (VkBuffer buffer : list) {
        auto it = cb_by_buffer.find(buffer);
        if (it == cb_by_buffer.end()) continue;
        for (const CbKey& key : it->second) {
            auto s = cb_sets.find(key);
            if (s == cb_sets.end()) continue;
            cb_free_later.push_back(CbLater{gpu.serial(), s->second});
            cb_sets.erase(s);
            ++cb_stat_evicted;
        }
        cb_by_buffer.erase(it);
        for (CbBound& b : cb_bound)
            for (uint32_t k = 0; k < b.key.n; ++k)
                if (b.key.buffer[k] == buffer) { b = CbBound{}; break; }
    }
    cb_reclaim();
}

/* Descriptor pools for layouts above the push limit, one per frame slot. */
struct PoolSlot { std::vector<VkDescriptorPool> pools; size_t next = 0; uint64_t serial = 0; };
PoolSlot pool_slots[Gpu::FRAMES];
VkDescriptorSet allocate_set(VkDescriptorSetLayout layout) {
    PoolSlot& slot = pool_slots[gpu.serial() % Gpu::FRAMES];
    if (slot.serial != gpu.serial()) {
        for (VkDescriptorPool p : slot.pools) vk.vkResetDescriptorPool(gpu.device, p, 0);
        slot.next = 0; slot.serial = gpu.serial();
    }
    for (;;) {
        if (slot.next == slot.pools.size()) {
            VkDescriptorPoolSize sizes[] = {{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 8192}, {VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 8192},
                                            {VK_DESCRIPTOR_TYPE_SAMPLER, 8192}, {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 2048},
                                            {VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1024}, {VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER, 1024},
                                            {VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER, 1024}};
            VkDescriptorPoolCreateInfo info{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
            info.maxSets = 1024; info.poolSizeCount = 7; info.pPoolSizes = sizes;
            VkDescriptorPool pool;
            vk_check(vk.vkCreateDescriptorPool(gpu.device, &info, nullptr, &pool), "vkCreateDescriptorPool");
            slot.pools.push_back(pool);
        }
        VkDescriptorSetAllocateInfo info{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        info.descriptorPool = slot.pools[slot.next]; info.descriptorSetCount = 1; info.pSetLayouts = &layout;
        VkDescriptorSet set;
        if (vk.vkAllocateDescriptorSets(gpu.device, &info, &set) == VK_SUCCESS) return set;
        ++slot.next;
    }
}

VkBuffer dummy_buffer = VK_NULL_HANDLE;
Allocation dummy_memory;
/* Stand-ins for unbound SRV/UAV slots where the driver has no robustness2 nullDescriptor (the
 * Mali-G615 driver of the Lenovo tablet, Vulkan 1.3.247, crashed in vkUpdateDescriptorSets on a
 * VK_NULL_HANDLE view): zeroed 1x1 images of every view type in GENERAL layout and a texel view of
 * the zeroed buffer, as DXVK does. */
struct Dummies {
    VkImage image[3] = {};          /* 1D, 2D (6 layers, cube compatible), 3D */
    Allocation memory[3];
    VkImageView view[7] = {};       /* by VkImageViewType */
    VkBufferView texel = VK_NULL_HANDLE;
} dummies;

VkImageView dummy_view(VkImageViewType type) {
    if (gpu.caps.robustness2_null) return VK_NULL_HANDLE;
    VkImageView v = unsigned(type) < 7 ? dummies.view[type] : VK_NULL_HANDLE;
    return v ? v : dummies.view[VK_IMAGE_VIEW_TYPE_2D];
}
VkBufferView dummy_texel() { return gpu.caps.robustness2_null ? VK_NULL_HANDLE : dummies.texel; }

void create_dummies() {
    if (gpu.caps.robustness2_null) return;
    VkFormat format = VK_FORMAT_R8G8B8A8_UNORM;
    VkFormatProperties props{};
    vk.vkGetPhysicalDeviceFormatProperties(gpu.physical, format, &props);
    VkImageUsageFlags usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    if (props.optimalTilingFeatures & VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT) usage |= VK_IMAGE_USAGE_STORAGE_BIT;
    const VkImageType types[3] = {VK_IMAGE_TYPE_1D, VK_IMAGE_TYPE_2D, VK_IMAGE_TYPE_3D};
    for (int i = 0; i < 3; ++i) {
        VkImageCreateInfo info{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        info.imageType = types[i];
        info.format = format;
        info.extent = VkExtent3D{1, 1, 1};
        info.mipLevels = 1;
        info.arrayLayers = i == 1 ? 6 : 1;
        if (i == 1) info.flags = VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT;
        info.samples = VK_SAMPLE_COUNT_1_BIT;
        info.tiling = VK_IMAGE_TILING_OPTIMAL;
        info.usage = usage;
        info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        vk_check(vk.vkCreateImage(gpu.device, &info, nullptr, &dummies.image[i]), "vkCreateImage(dummy)");
        VkMemoryRequirements req;
        vk.vkGetImageMemoryRequirements(gpu.device, dummies.image[i], &req);
        dummies.memory[i] = gpu.memory.allocate(req, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, 0);
        vk_check(vk.vkBindImageMemory(gpu.device, dummies.image[i], dummies.memory[i].memory, dummies.memory[i].offset), "bind dummy image");
    }
    struct { VkImageViewType type; int image; uint32_t layers; } views[] = {
        {VK_IMAGE_VIEW_TYPE_1D, 0, 1}, {VK_IMAGE_VIEW_TYPE_1D_ARRAY, 0, 1}, {VK_IMAGE_VIEW_TYPE_2D, 1, 1},
        {VK_IMAGE_VIEW_TYPE_2D_ARRAY, 1, 1}, {VK_IMAGE_VIEW_TYPE_CUBE, 1, 6}, {VK_IMAGE_VIEW_TYPE_CUBE_ARRAY, 1, 6},
        {VK_IMAGE_VIEW_TYPE_3D, 2, 1}};
    for (const auto& v : views) {
        VkImageViewCreateInfo info{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        info.image = dummies.image[v.image];
        info.viewType = v.type;
        info.format = format;
        info.subresourceRange = VkImageSubresourceRange{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, v.layers};
        if (vk.vkCreateImageView(gpu.device, &info, nullptr, &dummies.view[v.type]) != VK_SUCCESS) dummies.view[v.type] = VK_NULL_HANDLE;
    }
    VkBufferViewCreateInfo texel{VK_STRUCTURE_TYPE_BUFFER_VIEW_CREATE_INFO};
    texel.buffer = dummy_buffer;
    texel.format = VK_FORMAT_R32_UINT;
    texel.range = 65536;
    if (vk.vkCreateBufferView(gpu.device, &texel, nullptr, &dummies.texel) != VK_SUCCESS) dummies.texel = VK_NULL_HANDLE;
    /* Zero and GENERAL, before the first frame. */
    auto lock = gpu.upload_lock();
    gpu.upload([](VkCommandBuffer cmd) {
        for (int i = 0; i < 3; ++i) {
            VkImageSubresourceRange range{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, i == 1 ? 6u : 1u};
            VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
            b.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED; b.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
            b.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
            b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            b.image = dummies.image[i]; b.subresourceRange = range;
            vk.vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1, &b);
            VkClearColorValue zero{};
            vk.vkCmdClearColorImage(cmd, dummies.image[i], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &zero, 1, &range);
            b.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL; b.newLayout = VK_IMAGE_LAYOUT_GENERAL;
            b.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT; b.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
            vk.vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, nullptr, 0, nullptr, 1, &b);
        }
    });
    log("RDVK_NULL_DESCRIPTORS stand-ins: no robustness2 nullDescriptor on this driver (storage=%d)", (usage & VK_IMAGE_USAGE_STORAGE_BIT) ? 1 : 0);
}

/* Intersect a scissor with the pass. A zero extent is valid for vkCmdSetScissor (no VUID requires
 * width/height > 0; offset must be >= 0 and the sum must not overflow a signed add). */
VkRect2D clamped_scissor(VkRect2D sc, VkRect2D pass) {
    int64_t x0 = std::max(int64_t(sc.offset.x), int64_t(pass.offset.x));
    int64_t y0 = std::max(int64_t(sc.offset.y), int64_t(pass.offset.y));
    int64_t x1 = std::min(int64_t(sc.offset.x) + int64_t(sc.extent.width), int64_t(pass.offset.x) + int64_t(pass.extent.width));
    int64_t y1 = std::min(int64_t(sc.offset.y) + int64_t(sc.extent.height), int64_t(pass.offset.y) + int64_t(pass.extent.height));
    if (x1 <= x0 || y1 <= y0) return VkRect2D{{std::max(0, pass.offset.x), std::max(0, pass.offset.y)}, {0, 0}};
    return VkRect2D{{int32_t(x0), int32_t(y0)}, {uint32_t(x1 - x0), uint32_t(y1 - y0)}};
}

/* Y-flipped viewport (height < 0) only. A zero viewport is invalid, so an empty intersection is left alone. */
void clamp_viewport(VkViewport& vp, VkRect2D pass) {
    if (!pass.extent.width || !pass.extent.height) return;
    if (!(vp.x == vp.x && vp.y == vp.y && vp.width == vp.width && vp.height == vp.height)) return;
    if (vp.x < -1.0e7f || vp.x > 1.0e7f || vp.y < -1.0e7f || vp.y > 1.0e7f || vp.width > 1.0e7f || vp.height < -1.0e7f) return;
    if (!(vp.width > 0.0f) || !(vp.height < 0.0f)) return;
    double left = vp.x, right = double(vp.x) + double(vp.width);
    double top = double(vp.y) + double(vp.height), bottom = vp.y;
    double p_left = pass.offset.x, p_top = pass.offset.y;
    double p_right = p_left + double(pass.extent.width), p_bottom = p_top + double(pass.extent.height);
    if (left >= p_left && right <= p_right && top >= p_top && bottom <= p_bottom) return;
    double n_left = std::max(left, p_left), n_right = std::min(right, p_right);
    double n_top = std::max(top, p_top), n_bottom = std::min(bottom, p_bottom);
    float w = float(n_right - n_left), h = float(n_top - n_bottom);
    if (!(n_right > n_left) || !(n_bottom > n_top) || !(w > 0.0f) || !(h < 0.0f)) return;
    vp.x = float(n_left);
    vp.width = w;
    vp.y = float(n_bottom);
    vp.height = h;
}
}  // namespace

void Context::init() {
    VkSamplerCreateInfo s{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    s.magFilter = s.minFilter = VK_FILTER_LINEAR; s.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
    s.addressModeU = s.addressModeV = s.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    s.maxLod = VK_LOD_CLAMP_NONE;
    vk_check(vk.vkCreateSampler(gpu.device, &s, nullptr, &default_sampler_), "vkCreateSampler(default)");
    VkBufferCreateInfo b{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    b.size = 65536;
    b.usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT |
              VK_BUFFER_USAGE_UNIFORM_TEXEL_BUFFER_BIT | VK_BUFFER_USAGE_STORAGE_TEXEL_BUFFER_BIT;
    vk_check(vk.vkCreateBuffer(gpu.device, &b, nullptr, &dummy_buffer), "vkCreateBuffer(dummy)");
    VkMemoryRequirements req;
    vk.vkGetBufferMemoryRequirements(gpu.device, dummy_buffer, &req);
    dummy_memory = gpu.memory.allocate(req, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, 0);
    vk_check(vk.vkBindBufferMemory(gpu.device, dummy_buffer, dummy_memory.memory, dummy_memory.offset), "bind dummy");
    memset(dummy_memory.mapped, 0, 65536);
    create_dummies();
    viewport_ = d3d::VIEWPORT{0, 0, 1, 1, 0, 1};
}

Slice Context::stream_slice(VkDeviceSize bytes) { return gpu.stream.allocate((bytes + 15) & ~VkDeviceSize(15), 0, true); }

/* ------------------------------------------------------------------ whole state (Prey: command lists, ClearState) */
void Context::save_state(SavedState& out) const {
    for (uint32_t st = 0; st < STAGES; ++st) { out.shader[st] = shader_[st]; out.stage[st] = stage_[st]; }
    out.layout = layout_;
    out.blend = blend_;
    memcpy(out.blend_factor, blend_factor_, sizeof(out.blend_factor));
    out.sample_mask = sample_mask_;
    out.depth = depth_;
    out.stencil_ref = stencil_ref_;
    out.raster = raster_;
    out.topology = topology_;
    out.viewport = viewport_;
    out.viewport_set = viewport_set_;
    out.scissor = scissor_;
    out.scissor_set = scissor_set_;
    out.viewport_scope = viewport_scope_; out.scissor_scope = scissor_scope_;
    for (uint32_t i = 0; i < MAX_UAV; ++i) { out.uav[i] = uav_[i]; out.uav_gfx[i] = uav_gfx_[i]; }
    for (uint32_t i = 0; i < MAX_VB; ++i) { out.vb[i].buffer = vb_[i].buffer; out.vb[i].offset = vb_[i].offset; out.vb[i].stride = vb_[i].stride; }
    out.ib = ib_;
    out.ib_format = ib_format_;
    out.ib_offset = ib_offset_;
    for (uint32_t i = 0; i < MAX_RT; ++i) out.rtv[i] = rtv_[i];
    out.dsv = dsv_;
    out.rt_count = rt_count_;
}
void Context::restore_state(const SavedState& in) {
    if (gpu.descskip) pushed_layout = nullptr;
    for (uint32_t st = 0; st < STAGES; ++st) { set_shader(Stage(st), in.shader[st]); stage_[st] = in.stage[st]; }
    set_input_layout(in.layout);
    set_blend(in.blend, in.blend_factor, in.sample_mask);
    set_depth(in.depth, in.stencil_ref);
    set_raster(in.raster);
    set_topology(in.topology);
    viewport_ = in.viewport;
    viewport_set_ = in.viewport_set;
    scissor_ = in.scissor;
    scissor_set_ = in.scissor_set;
    viewport_scope_ = in.viewport_scope; scissor_scope_ = in.scissor_scope;
    for (uint32_t i = 0; i < MAX_UAV; ++i) { uav_[i] = in.uav[i]; uav_gfx_[i] = in.uav_gfx[i]; }
    for (uint32_t i = 0; i < MAX_VB; ++i) vb_[i] = VertexBinding{in.vb[i].buffer, in.vb[i].offset, in.vb[i].stride};
    ib_ = in.ib;
    ib_format_ = in.ib_format;
    ib_offset_ = in.ib_offset;
    set_targets(in.rt_count, in.rtv, in.dsv);
    dirty_ |= D_PIPELINE | D_LAYOUT | D_DESCRIPTORS | D_VB | D_IB | D_VIEWPORT | D_SCISSOR | D_RASTER | D_DEPTH | D_BLEND | D_TOPOLOGY;
}

/* ------------------------------------------------------------------ state setters */
void Context::set_shader(Stage stage, Shader* shader) {
    if (shader_[stage] == shader) return;
    shader_[stage] = shader;
    dirty_ |= D_PIPELINE | D_DESCRIPTORS | D_LAYOUT;
    if (stage == VS || stage == PS) last_diag_draw_ = nullptr;
}

/* Pipeline layouts by shader combination, without building the binding list per draw. */
const PipelineLayout* Context::layout_for(const Shader* const* shaders, uint32_t count, bool compute) {
    LayoutKey key{};
    for (uint32_t i = 0; i < count && i < 5; ++i) key.shader[i] = shaders[i];
    key.compute = compute;
    auto found = layout_cache_.find(key);
    if (found != layout_cache_.end()) return found->second;
    const PipelineLayout* layout = pipeline_layout(shaders, count, compute);
    layout_cache_.emplace(key, layout);
    return layout;
}
void Context::set_constant_buffer(Stage stage, uint32_t slot, Buffer* b) {
    if (slot < MAX_CB && stage_[stage].cb[slot] != b) {
        changed_spaces |= descriptor_bit(stage, 0);
        stage_[stage].cb[slot] = b; dirty_ |= D_DESCRIPTORS;
    }
}
void Context::set_srv(Stage stage, uint32_t slot, View* v) {
    if (v) ui_trace("srv_bind",v->resource);
    if (slot >= MAX_SRV) return;
    View*& old = stage_[stage].srv[slot];
    if (old == v) return;
    changed_spaces |= descriptor_bit(stage, 2);
    if (stage != CS && ((old && old->ssbo_texel_count) || (v && v->ssbo_texel_count)))
        dirty_ |= D_PIPELINE | D_LAYOUT;
    old = v;
    dirty_ |= D_DESCRIPTORS;
}
void Context::set_sampler(Stage stage, uint32_t slot, Sampler* s) {
    if (slot < MAX_SAMPLER && stage_[stage].sampler[slot] != s) {
        changed_spaces |= descriptor_bit(stage, 1);
        stage_[stage].sampler[slot] = s; dirty_ |= D_DESCRIPTORS;
    }
}
void Context::set_uav(uint32_t slot, View* v) {
    if (v) ui_trace("uav_bind",v->resource,true);
    if (slot < MAX_UAV && uav_[slot] != v) {
        changed_spaces |= descriptor_bit(CS, 3);
        uav_[slot] = v; dirty_ |= D_DESCRIPTORS;
    }
}
void Context::set_uav_gfx(uint32_t slot, View* v) {
    if (v) ui_trace("uav_gfx_bind",v->resource,true);
    if (slot >= MAX_UAV || uav_gfx_[slot] == v) return;
    if ((uav_gfx_[slot] && uav_gfx_[slot]->ssbo_texel_count) || (v && v->ssbo_texel_count))
        dirty_ |= D_PIPELINE | D_LAYOUT;
    changed_spaces |= all_stage_cb << 3;
    uav_gfx_[slot] = v;
    dirty_ |= D_DESCRIPTORS;
}
void Context::set_vertex_buffer(uint32_t slot, Buffer* b, uint32_t offset, uint32_t stride) {
    if (slot >= MAX_VB) return;
    const VertexBinding& old = vb_[slot];
    if (gpu.statecache && old.buffer == b && old.offset == offset && old.stride == stride) return;
    vb_[slot] = VertexBinding{b, offset, stride};
    dirty_ |= D_VB;
}
void Context::set_index_buffer(Buffer* b, uint32_t dxgi, uint32_t offset) { ib_ = b; ib_format_ = dxgi; ib_offset_ = offset; dirty_ |= D_IB; }
void Context::set_input_layout(InputLayout* l) {
    if (layout_ == l) return;
    layout_ = l;
    // The highest binding in the input layout also sets the dummy VB span.
    dirty_ |= D_PIPELINE | (gpu.statecache ? D_VB : 0);
}
void Context::set_topology(uint32_t t) { if (topology_ != t) { topology_ = t; dirty_ |= D_TOPOLOGY | D_PIPELINE; } }
void Context::set_blend(BlendState* s, const float factor[4], uint32_t mask) {
    static constexpr float white[4] = {1, 1, 1, 1};
    if (gpu.statecache && blend_ == s && sample_mask_ == mask && !memcmp(blend_factor_, factor ? factor : white, 16)) return;
    if (blend_ != s || sample_mask_ != mask) dirty_ |= D_PIPELINE;
    blend_ = s; sample_mask_ = mask;
    if (factor) memcpy(blend_factor_, factor, 16); else { for (float& f : blend_factor_) f = 1.0f; }
    dirty_ |= D_BLEND;
}
void Context::set_depth(DepthState* s, uint32_t ref) {
    if (gpu.statecache && depth_ == s && stencil_ref_ == ref) return;
    depth_ = s; stencil_ref_ = ref; dirty_ |= D_DEPTH;
}
void Context::set_raster(RasterState* s) {
    if (raster_ != s) {
        bool clip_changed = !raster_ || !s || raster_->desc.DepthClipEnable != s->desc.DepthClipEnable;
        raster_ = s;
        dirty_ |= D_RASTER | D_SCISSOR | (clip_changed ? D_PIPELINE : 0);
    }
}
void Context::set_viewport(const d3d::VIEWPORT& v) {
    viewport_scope_ = ui_enabled.load(std::memory_order_relaxed) ? ui_scope_get() : PreyUiScope{};
    if (gpu.statecache && viewport_set_ && !memcmp(&viewport_, &v, sizeof(v))) return;
    viewport_ = v; viewport_set_ = true; dirty_ |= D_VIEWPORT;
}
void Context::set_scissor(const d3d::RECT& r) {
    scissor_scope_ = ui_enabled.load(std::memory_order_relaxed) ? ui_scope_get() : PreyUiScope{};
    if (gpu.statecache && scissor_set_ && !memcmp(&scissor_, &r, sizeof(r))) return;
    scissor_ = r; scissor_set_ = true; dirty_ |= D_SCISSOR;
}

void Context::set_targets(uint32_t count, View* const* rtvs, View* dsv) {
    count = std::min(count, MAX_RT);
    View* next[MAX_RT] = {};
    for (uint32_t i = 0; i < count; ++i) next[i] = rtvs ? rtvs[i] : nullptr;
    uint32_t used = 0;
    for (uint32_t i = 0; i < count; ++i) if (next[i]) used = i + 1;
    bool same = dsv == dsv_ && used == rt_count_;
    for (uint32_t i = 0; same && i < used; ++i) same = next[i] == rtv_[i];
    if (same) return;
    end_pass(PE_TARGETS);
    for (uint32_t i = 0; i < MAX_RT; ++i) rtv_[i] = i < used ? next[i] : nullptr;
    rt_count_ = used;
    // A repeated OMSetDepthStencilState may now be elided. Attachment presence,
    // stencil aspect and read-only depth also feed the emitted dynamic state.
    if (gpu.statecache && dsv_ != dsv) dirty_ |= D_DEPTH;
    dsv_ = dsv;
    dirty_ |= D_PIPELINE | D_SCISSOR | D_VIEWPORT;
}

/* ------------------------------------------------------------------ transitions */
void Context::transition(Texture* t, const VkImageSubresourceRange& range, VkImageLayout layout, bool rebind) {
    uint32_t mip_end = range.baseMipLevel + (range.levelCount == VK_REMAINING_MIP_LEVELS ? t->mips - range.baseMipLevel : range.levelCount);
    uint32_t layer_end = range.baseArrayLayer + (range.layerCount == VK_REMAINING_ARRAY_LAYERS ? t->layers - range.baseArrayLayer : range.layerCount);
    mip_end = std::min(mip_end, t->mips);         /* never past the layouts vector (c1-144) */
    layer_end = std::min(layer_end, t->layers);
    for (uint32_t layer = range.baseArrayLayer; layer < layer_end; ++layer)
        for (uint32_t mip = range.baseMipLevel; mip < mip_end; ++mip) {
            VkImageLayout& current = t->layouts[layer * t->mips + mip];
            if (current == layout && !rebind) continue;
            VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
            VkPipelineStageFlags src, dst;
            layout_access(current, true, src, b.srcAccessMask);
            if (layout != current && current != VK_IMAGE_LAYOUT_UNDEFINED && !b.srcAccessMask) {
                // A read-only current layout does not imply there are no prior writes.
                // In particular sync validation detects an upload -> sampled -> update WAW.
                src = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
                b.srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT;
            }
            layout_access(layout, false, dst, b.dstAccessMask);
            b.oldLayout = current; b.newLayout = layout;
            b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            b.image = t->image;
            b.subresourceRange = VkImageSubresourceRange{t->aspect, mip, 1, layer, 1};
            barriers.images.push_back(b);
            barriers.src |= src; barriers.dst |= dst;
            changed_spaces |= all_stage_cb << 2;
            current = layout;
            if (!gpu.caps.defer_attachment_transitions &&
                (layout == VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL || layout == VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL ||
                 layout == VK_IMAGE_LAYOUT_DEPTH_READ_ONLY_STENCIL_ATTACHMENT_OPTIMAL || layout == VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_STENCIL_READ_ONLY_OPTIMAL)) {
                if (std::find(attachment_layouts_.begin(), attachment_layouts_.end(), t) == attachment_layouts_.end())
                    attachment_layouts_.push_back(t);
            }
        }
}

void Context::transition_view(View* v, VkImageLayout layout) { transition(v->texture, v->range, layout); }

VkImageLayout Context::srv_layout(const View* v) const {
    return is_depth_texture(v->texture) ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
}

/* Textures left in an attachment layout by earlier passes go to their sampling layout now, so
 * later draws never have to split a render pass to read them. */
/* The current viewport as an integer rectangle inside width x height (false: none set or empty). */
bool Context::viewport_rect(uint32_t width, uint32_t height, VkRect2D& out) const {
    if (!viewport_set_ || !(viewport_.Width > 0) || !(viewport_.Height > 0)) return false;
    double x0 = std::max(0.0, std::floor(double(viewport_.TopLeftX))), y0 = std::max(0.0, std::floor(double(viewport_.TopLeftY)));
    double x1 = std::min(double(width), std::ceil(double(viewport_.TopLeftX) + double(viewport_.Width)));
    double y1 = std::min(double(height), std::ceil(double(viewport_.TopLeftY) + double(viewport_.Height)));
    if (!(x1 > x0) || !(y1 > y0)) return false;
    out = VkRect2D{{int32_t(x0), int32_t(y0)}, {uint32_t(x1 - x0), uint32_t(y1 - y0)}};
    return true;
}

void Context::sweep_attachments(Texture* present_source) {
    if (gpu.caps.defer_attachment_transitions) return;
    for (size_t i = 0; i < attachment_layouts_.size();) {
        Texture* t = attachment_layouts_[i];
        bool current = false;
        for (uint32_t r = 0; r < rt_count_; ++r) current |= rtv_[r] && rtv_[r]->texture == t;
        if (dsv_ && dsv_->texture == t) current = true;
        if (current || t == present_source) { ++i; continue; }
        VkImageLayout target = is_depth_texture(t) ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        attachment_layouts_.erase(attachment_layouts_.begin() + long(i));
        for (uint32_t layer = 0; layer < t->layers; ++layer)
            for (uint32_t mip = 0; mip < t->mips; ++mip) {
                VkImageLayout l = t->layout(mip, layer);
                if (l == VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL || l == VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL ||
                    l == VK_IMAGE_LAYOUT_DEPTH_READ_ONLY_STENCIL_ATTACHMENT_OPTIMAL || l == VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_STENCIL_READ_ONLY_OPTIMAL)
                    transition(t, VkImageSubresourceRange{t->aspect, mip, 1, layer, 1}, target);
            }
    }
}

/* ------------------------------------------------------------------ render passes */
static VkImageLayout depth_attachment_layout(const View* view) {
    /* Preserve the legacy path for guest attachments, including its layout
     * choices. Mixed-aspect corrections belong to the physical UI aliases. */
    if (!view->texture->ui_attachment)
        return view->read_only_depth ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
    if (!(view->texture->aspect & VK_IMAGE_ASPECT_STENCIL_BIT))
        return view->read_only_depth ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
    if (view->read_only_depth && view->read_only_stencil) return VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL;
    if (view->read_only_depth) return VK_IMAGE_LAYOUT_DEPTH_READ_ONLY_STENCIL_ATTACHMENT_OPTIMAL;
    if (view->read_only_stencil) return VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_STENCIL_READ_ONLY_OPTIMAL;
    return VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
}

void Context::begin_pass(bool clear_only) {
    std::copy(rtv_,rtv_+MAX_RT,ui_pass_rt_); ui_pass_ds_ = dsv_;
    cmd_ = gpu.cmd();
    uint64_t fold_before = held_folded_;
    if (!held_.empty()) {
        uint32_t w = UINT32_MAX, h = UINT32_MAX;
        for (uint32_t i = 0; i < rt_count_; ++i)
            if (rtv_[i]) { w = std::min(w, rtv_[i]->width); h = std::min(h, rtv_[i]->height); }
        if (dsv_) { w = std::min(w, dsv_->width); h = std::min(h, dsv_->height); }
        fold_held_clears(w, h);
    }
    sweep_attachments();
    /* A subsequent pass still needs to see writes to an attachment it reuses in place. */
    /* LOAD after a pass split needs attachment visibility on Mali too.
     * Same-layout barriers are emitted only at this existing pass boundary. */
    bool rebind = true;
    for (uint32_t i = 0; i < rt_count_; ++i)
        if (rtv_[i]) {
            transition(rtv_[i]->texture, rtv_[i]->range, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, rebind);
            use(rtv_[i]->texture);
        }
    bool undefined_clear_only = false;
    if (dsv_) {
        // end_pass opens this pass solely to flush pending clears. Only the
        // untouched aspect of a previously undefined subresource can die here.
        const auto& range = dsv_->range;
        undefined_clear_only = gpu.bo_depthstore && clear_only && range.levelCount == 1 &&
            range.layerCount == 1 && range.baseMipLevel < dsv_->texture->mips &&
            range.baseArrayLayer < dsv_->texture->layers && dsv_->texture->layout(range.baseMipLevel, range.baseArrayLayer) ==
            VK_IMAGE_LAYOUT_UNDEFINED;
        transition(dsv_->texture, dsv_->range, depth_attachment_layout(dsv_),
                   rebind && (!dsv_->read_only_depth || (dsv_->texture->ui_attachment && (dsv_->texture->aspect & VK_IMAGE_ASPECT_STENCIL_BIT) && !dsv_->read_only_stencil)));
        use(dsv_->texture);
    }
    barriers.flush(cmd_);
    VkRenderingAttachmentInfo colors[MAX_RT];
    uint32_t width = UINT32_MAX, height = UINT32_MAX;
    for (uint32_t i = 0; i < rt_count_; ++i) {
        VkRenderingAttachmentInfo& a = colors[i];
        a = VkRenderingAttachmentInfo{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
        if (!rtv_[i]) { a.imageView = VK_NULL_HANDLE; continue; }
        a.imageView = rtv_[i]->view;
        a.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        a.loadOp = clear_[i].color ? VK_ATTACHMENT_LOAD_OP_CLEAR : clear_[i].discard ? VK_ATTACHMENT_LOAD_OP_DONT_CARE : VK_ATTACHMENT_LOAD_OP_LOAD;
        a.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        a.clearValue = clear_[i].value;
        width = std::min(width, rtv_[i]->width); height = std::min(height, rtv_[i]->height);
    }
    VkRenderingAttachmentInfo depth{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    VkRenderingAttachmentInfo stencil{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    if (dsv_) {
        PendingClear& c = clear_[MAX_RT];
        depth.imageView = dsv_->view;
        depth.imageLayout = depth_attachment_layout(dsv_);
        depth.loadOp = c.depth ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD;
        depth.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        depth.clearValue = c.value;
        stencil = depth;
        if (undefined_clear_only) {
            if (!c.depth) depth.storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
            if (!c.stencil) stencil.storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        }
        stencil.loadOp = c.stencil ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD;
        width = std::min(width, dsv_->width); height = std::min(height, dsv_->height);
    }
    if (width == UINT32_MAX) { width = uint32_t(std::max(1.0f, viewport_.Width)); height = uint32_t(std::max(1.0f, viewport_.Height)); }
    if (gpu.diag_enabled) {
        for (uint32_t i = 0; i < rt_count_; ++i) if (rtv_[i]) diag_count_op(colors[i].loadOp, colors[i].storeOp, 0);
        if (dsv_) diag_count_op(depth.loadOp, depth.storeOp, 1);
        char color[96] = {}, load[80] = {}, store[80] = {}, depth_fmt[24] = {};
        int atc = 0, atl = 0, ats = 0;
        for (uint32_t i = 0; i < rt_count_ && rtv_[i]; ++i) {
            atc += snprintf(color + atc, sizeof color - size_t(atc), "%s%x", i ? "," : "", unsigned(rtv_[i]->format));
            atl += snprintf(load + atl, sizeof load - size_t(atl), "%s%s", i ? "," : "",
                colors[i].loadOp == VK_ATTACHMENT_LOAD_OP_CLEAR ? "clear" : colors[i].loadOp == VK_ATTACHMENT_LOAD_OP_DONT_CARE ? "dontcare" : "load");
            ats += snprintf(store + ats, sizeof store - size_t(ats), "%s%s", i ? "," : "",
                colors[i].storeOp == VK_ATTACHMENT_STORE_OP_DONT_CARE ? "dontcare" : "store");
        }
        if (dsv_) {
            snprintf(depth_fmt, sizeof depth_fmt, "%x", unsigned(dsv_->format));
            snprintf(load + atl, sizeof load - size_t(atl), "%sd=%s", atl ? "|" : "",
                depth.loadOp == VK_ATTACHMENT_LOAD_OP_CLEAR ? "clear" : depth.loadOp == VK_ATTACHMENT_LOAD_OP_DONT_CARE ? "dontcare" : "load");
            snprintf(store + ats, sizeof store - size_t(ats), "%sd=%s", ats ? "|" : "",
                depth.storeOp == VK_ATTACHMENT_STORE_OP_DONT_CARE ? "dontcare" : "store");
        }
        rdvk_diag_pass_open(width, height, color, depth_fmt, load, store, uint32_t(draws), uint32_t(held_folded_ - fold_before));
    }
    VkRenderingInfo info{VK_STRUCTURE_TYPE_RENDERING_INFO};
    info.renderArea = VkRect2D{{0, 0}, {width, height}};
    /* D3D11 rasterizes only inside the viewport, so a pass whose first draw targets a small part of the
     * attachments (CryEngine's 4096x4096 shadow pool: two tiles per frame) loads and stores only that
     * part: the load/store of the whole 64 MB atlas was the most expensive pass of the Lobby frame
     * (1.3-1.7 ms of ~9.5).  Not with a pending clear: that one covers the whole view.
     * debug.prey.rdvk_area=0 keeps full-size passes. */
    pass_area_limited_ = false;
    {
        static const bool area_on = property("debug.prey.rdvk_area") != "0";
        bool pending = false;
        for (const PendingClear& c : clear_) pending |= c.color || c.depth || c.stencil;
        VkRect2D vp;
        if (area_on && !pending && viewport_rect(width, height, vp) &&
            uint64_t(vp.extent.width) * vp.extent.height * 2 <= uint64_t(width) * height) {
            info.renderArea = vp;
            pass_area_limited_ = true;
        }
    }
    pass_area_ = info.renderArea;
    if (rdvk_guards().scissorclamp) dirty_ |= D_SCISSOR;   /* re-clip the scissor to the new pass area */
    pass_big_ = uint64_t(width) * height >= 2048ull * 2048ull;
    if (uint64_t(width) * height >= 2048ull * 2048ull) {
        /* Diagnostics for big passes (the 4096x4096 shadow pool): what keeps them full size. */
        static unsigned noted = 0;
        if (noted < 24 && draws > 100000 && ++noted) {
            const PendingClear& dc = clear_[MAX_RT];
            log("RDVK_BIG_PASS %ux%u area=%d,%d %ux%u limited=%d vp_set=%d vp=%.0f,%.0f %.0fx%.0f scissor=%d sc=%d,%d,%d,%d clear_d=%d clear_s=%d dload=%d",
                width, height, info.renderArea.offset.x, info.renderArea.offset.y, info.renderArea.extent.width, info.renderArea.extent.height,
                int(pass_area_limited_), int(viewport_set_), double(viewport_.TopLeftX), double(viewport_.TopLeftY), double(viewport_.Width),
                double(viewport_.Height), int(raster_ && raster_->desc.ScissorEnable), scissor_.left, scissor_.top, scissor_.right, scissor_.bottom,
                int(dc.depth), int(dc.stencil), dsv_ ? int(dc.depth ? 1 : 0) : -1);
        }
    }
    info.layerCount = 1;
    info.colorAttachmentCount = rt_count_;
    info.pColorAttachments = colors;
    bool stencil_aspect = dsv_ && (dsv_->texture->aspect & VK_IMAGE_ASPECT_STENCIL_BIT);
    info.pDepthAttachment = dsv_ ? &depth : nullptr;
    info.pStencilAttachment = stencil_aspect ? &stencil : nullptr;
    if (tracing)
        log("RDVK_TRACE pass_begin #%llu rt0=%p cload=%d ds=%p:%s dload=%d sload=%d dstore=%d sstore=%d satt=%d dlayout=%d %ux%u", (unsigned long long)passes + 1,
            rt_count_ && rtv_[0] ? static_cast<void*>(rtv_[0]->texture) : nullptr, rt_count_ ? int(colors[0].loadOp) : -1,
            dsv_ ? static_cast<void*>(dsv_->texture) : nullptr,
            dsv_ && dsv_->read_only_depth ? "ro" : "rw", int(depth.loadOp), int(stencil.loadOp), int(depth.storeOp), int(stencil.storeOp), int(info.pStencilAttachment != nullptr),
            int(depth.imageLayout), width, height);
    if (gpu.gputime) {
        /* Signature: attachment formats and size plus the first pixel shader (none for a clear-only
         * pass), FNV-1a over the fields. */
        uint64_t key = 1469598103934665603ull;
        auto mix = [&key](uint64_t v) { key = (key ^ v) * 1099511628211ull; };
        mix(rt_count_); mix(width); mix(height);
        for (uint32_t i = 0; i < rt_count_; ++i) mix(rtv_[i] ? uint64_t(rtv_[i]->format) : 0);
        mix(dsv_ ? uint64_t(dsv_->format) : 0);
        const char* ps = shader_[PS] ? shader_[PS]->name : "-";
        for (const char* p = ps; *p; ++p) mix(uint8_t(*p));
        pass_key_ = key;
        snprintf(pass_label_, sizeof pass_label_, "pass %ux%u rt=%u f0=%d ds=%d ps=%s", width, height, rt_count_,
                 rt_count_ && rtv_[0] ? int(rtv_[0]->format) : 0, dsv_ ? int(dsv_->format) : 0, ps);
        pass_q0_ = gpu.timestamp(cmd_);
        pass_draws0_ = draws;
    }
    diag_pass(rt_count_ > 1 ? "multiple_color_targets" : rt_count_ ? (dsv_ ? "color_depth" : "color") : "depth_only");
    vk.vkCmdBeginRendering(cmd_, &info);
    for (PendingClear& c : clear_) c = PendingClear{};
    in_pass_ = true;
    pass_vk_draws_ = 0;
    if (gpu.statecache) dirty_ |= D_PIPELINE;
    if (gpu.caps.reset_dynamic_per_pass) {
        dyn = DynamicCache{};
        dirty_ |= D_VIEWPORT | D_SCISSOR | D_RASTER | D_DEPTH | D_BLEND | D_TOPOLOGY | D_VB;
    }
    for (Query* q : active_queries_) open_query(q);
    ++passes;
    last_diag_draw_ = nullptr;
}

/* Ends the current pass.  Outside a pass, clears still folded into the load ops of the current
 * targets are carried out by an empty pass first: whatever comes next (other targets, a copy, a
 * dispatch, a readback, the present) must see them. */
/* ------------------------------------------------------------------ occlusion queries */
namespace {
constexpr uint32_t QUERY_POOL_SIZE = 1024;
std::vector<VkQueryPool> query_pools;
std::vector<uint32_t> free_slots;                    /* reset, ready to begin */
std::deque<std::pair<uint64_t, uint32_t>> retired_slots;   /* (serial of the last use, slot) */

int occlusion_mode() {   /* 0 real queries, 1 old stub (0 samples), 2 always visible */
    static const int mode = [] {
        std::string m = property("debug.fp.rdvk_occlusion");
        int v = m == "stub" ? 1 : m == "visible" ? 2 : 0;
        if (v == 0 && !gpu.caps.host_query_reset) v = 2;
        log("RDVK_OCCLUSION mode=%s", v == 0 ? "vulkan queries" : v == 1 ? "stub (0 samples)" : "always visible");
        return v;
    }();
    return mode;
}
bool is_occlusion(const Query* q) { return q->desc.Query == d3d::QUERY_OCCLUSION || q->desc.Query == d3d::QUERY_OCCLUSION_PREDICATE; }
VkQueryPool pool_of(uint32_t slot) { return query_pools[slot / QUERY_POOL_SIZE]; }

uint32_t take_slot() {
    while (!retired_slots.empty() && gpu.can_retire(retired_slots.front().first, free_slots.empty())) {
        uint32_t s = retired_slots.front().second;
        retired_slots.pop_front();
        vk.vkResetQueryPool(gpu.device, pool_of(s), s % QUERY_POOL_SIZE, 1);
        free_slots.push_back(s);
    }
    if (free_slots.empty()) {
        VkQueryPoolCreateInfo info{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
        info.queryType = VK_QUERY_TYPE_OCCLUSION;
        info.queryCount = QUERY_POOL_SIZE;
        VkQueryPool pool = VK_NULL_HANDLE;
        if (vk.vkCreateQueryPool(gpu.device, &info, nullptr, &pool) != VK_SUCCESS) return UINT32_MAX;
        vk.vkResetQueryPool(gpu.device, pool, 0, QUERY_POOL_SIZE);
        uint32_t base = uint32_t(query_pools.size()) * QUERY_POOL_SIZE;
        query_pools.push_back(pool);
        for (uint32_t i = QUERY_POOL_SIZE; i-- > 0;) free_slots.push_back(base + i);
        log("RDVK_QUERY_POOL occlusion pools=%zu", query_pools.size());
    }
    uint32_t s = free_slots.back();
    free_slots.pop_back();
    return s;
}
void retire(std::vector<uint32_t>& slots, uint64_t serial) {
    for (uint32_t s : slots) retired_slots.emplace_back(serial, s);
    slots.clear();
}
}  // namespace

void Context::trace_poll() {
    static std::string last = property("debug.fp.rdvk_trace");
    if (tracing) { tracing = false; log("RDVK_TRACE end frame=%llu", (unsigned long long)frames); }
    if (Texture* t = dump_pending) {
        dump_pending = nullptr;
        uint32_t w = 0, h = 0, f = 0;
        uint8_t* rgba = nullptr;
        uint32_t hr = 0;
        if (t->dxgi == 10 && t->kind == Kind::Texture2D) {
            /* RGBA16F: staging copy, halves to 8-bit RGBA (clamped). */
            w = t->width; h = t->height; f = 10;
            d3d::TEXTURE2D_DESC desc{w, h, 1, 1, 10, {1, 0}, d3d::USAGE_STAGING, 0, d3d::CPU_ACCESS_READ, 0};
            Texture* staging = nullptr;
            hr = create_texture(2, &desc, nullptr, &staging);
            if (hr == d3d::HR_S_OK) {
                copy_resource(staging, t);
                d3d::MAPPED_SUBRESOURCE mapped{};
                hr = map(staging, 0, d3d::MAP_READ, 0, &mapped);
                if (hr == d3d::HR_S_OK) {
                    rgba = static_cast<uint8_t*>(malloc(size_t(w) * h * 4));
                    auto half = [](uint16_t v) {
                        uint32_t e = (v >> 10) & 31, m = v & 1023;
                        float x = e == 0 ? m / 16777216.0f : e == 31 ? 65504.0f : (1.0f + m / 1024.0f) * float(1u << e) / 32768.0f;
                        return (v & 0x8000) ? -x : x;
                    };
                    for (uint32_t y = 0; y < h; ++y) {
                        const uint16_t* row = reinterpret_cast<const uint16_t*>(reinterpret_cast<const uint8_t*>(mapped.pData) + size_t(y) * mapped.RowPitch);
                        for (uint32_t x = 0; x < w * 4; ++x) {
                            float v = half(row[x]);
                            rgba[size_t(y) * w * 4 + x] = uint8_t(std::min(1.0f, std::max(0.0f, v)) * 255.0f + 0.5f);
                        }
                    }
                    unmap(staging, 0);
                }
                release(staging);
            }
        } else {
            hr = read_texture(guest_of(t), &w, &h, &f, &rgba);
        }
        size_t nonzero = 0, alpha = 0;
        if (rgba) {
            for (size_t i = 0; i < size_t(w) * h; ++i) { nonzero += (rgba[i * 4] | rgba[i * 4 + 1] | rgba[i * 4 + 2]) != 0; alpha += rgba[i * 4 + 3] != 0; }
            char path[512];
            snprintf(path, sizeof(path), "%s/rdvk-dump-%ux%u.rgba", diagnostics_dir(), w, h);
            if (FILE* file = fopen(path, "wb")) { fwrite(rgba, 4, size_t(w) * h, file); fclose(file); }
            free(rgba);
        }
        log("RDVK_DUMP tex=%p %ux%u dxgi=%u hr=0x%x pixels_with_colour=%zu pixels_with_alpha=%zu", static_cast<void*>(t), w, h, f, hr, nonzero, alpha);
        release(t);
        if (t == capture_copy_) { release(capture_copy_); capture_copy_ = nullptr; }
    }
    frame_draw_ = 0;
    hunt_present();
    if (frames % 30 == 0) {
        std::string hunt = property("debug.prey.rdvk_hunt");
        int mode = 0;
        unsigned long long from = 0;
        if (!hunt.empty()) sscanf(hunt.c_str(), "%d:%llu", &mode, &from);
        if (mode < 0 || mode > 2) mode = 0;
        if (mode != hunt_mode || from != hunt_from)
            log("RDVK_HUNT mode=%d from_frame=%llu frame=%llu", mode, from, (unsigned long long)frames);
        hunt_mode = mode;
        hunt_from = from;
    }
    if (frames % 30 == 0) {
        std::string skip = property("debug.fp.rdvk_skip");
        unsigned long long a = 0, b = 0;
        if (skip.empty() || sscanf(skip.c_str(), "%llu-%llu", &a, &b) != 2) a = b = 0;
        if (a != skip_lo_ || b != skip_hi_) log("RDVK_SKIP draws %llu..%llu of each frame", a, b);
        skip_lo_ = a; skip_hi_ = b;
    }
    if (frames % 60) return;
    static timespec trace_stamp{};
    struct stat trace_file{};
    std::string trace_path = std::string(diagnostics_dir()) + "/render-trace.txt";
    if (!stat(trace_path.c_str(), &trace_file) && (trace_stamp.tv_sec != trace_file.st_mtim.tv_sec || trace_stamp.tv_nsec != trace_file.st_mtim.tv_nsec)) {
        tracing = true;
        log("RDVK_TRACE begin file=render-trace.txt frame=%llu", (unsigned long long)frames+1);
    }
    trace_stamp = trace_file.st_mtim;
    std::string now = property("debug.fp.rdvk_trace");
    if (now != last && !now.empty() && now != "0") { tracing = true; log("RDVK_TRACE begin frame=%llu draws so far=%llu", (unsigned long long)frames + 1, (unsigned long long)draws); }
    last = now;
}

void Context::capture_after_draw() {
    static const long long want = property("debug.fp.rdvk_capture").empty() ? -1 : atoll(property("debug.fp.rdvk_capture").c_str());
    if (want < 0 || (long long)(frame_draw_ - 1) != want || capture_copy_ || !rt_count_ || !rtv_[0]) return;
    Texture* src = rtv_[0]->texture;
    d3d::TEXTURE2D_DESC desc{src->width, src->height, 1, 1, src->dxgi, {1, 0}, d3d::USAGE_DEFAULT, d3d::BIND_SHADER_RESOURCE, 0, 0};
    if (create_texture(2, &desc, nullptr, &capture_copy_) != d3d::HR_S_OK) { capture_copy_ = nullptr; return; }
    copy_resource(capture_copy_, src);   /* ends the pass; the next draw begins a new one with LOAD */
    dump_pending = capture_copy_;
    add_ref(capture_copy_);
    log("RDVK_CAPTURE rt0=%p dxgi=%u %ux%u after draw fi=%lld", static_cast<void*>(src), src->dxgi, src->width, src->height, want);
}

void Context::trace_draw(const char* kind, uint32_t count, uint32_t instances, bool skipped) {
    char line[1600];
    int at = 0;
    auto put = [&](const char* fmt, auto... a) {
        if (at < int(sizeof(line)) - 1) at += snprintf(line + at, sizeof(line) - size_t(at), fmt, a...);
    };
    put("RDVK_TRACE d=%llu fi=%llu %s n=%u inst=%u skip=%d pipe=%d pass=%llu", (unsigned long long)draws, (unsigned long long)frame_draw_ - 1, kind, count, instances, int(skipped),
        int(bound_pipeline_ != VK_NULL_HANDLE), (unsigned long long)passes);
    for (uint32_t i = 0; i < rt_count_ && i < MAX_RT; ++i)
        if (rtv_[i]) put(" rt%u=%p:%u:%ux%u", i, static_cast<void*>(rtv_[i]->texture), rtv_[i]->texture->dxgi, rtv_[i]->width, rtv_[i]->height);
    if (dsv_) put(" ds=%p:%u%s", static_cast<void*>(dsv_->texture), dsv_->texture->dxgi, dsv_->read_only_depth ? ":ro" : "");
    put(" vp=%.0f,%.0f,%.0f,%.0f", double(viewport_.TopLeftX), double(viewport_.TopLeftY), double(viewport_.Width), double(viewport_.Height));
    if (raster_ && raster_->desc.ScissorEnable) put(" sc=%d,%d,%d,%d", scissor_.left, scissor_.top, scissor_.right, scissor_.bottom);
    put(" vs=%s ps=%s", shader_[VS] ? shader_[VS]->name : "-", shader_[PS] ? shader_[PS]->name : "-");
    if (blend_) {
        const d3d::RENDER_TARGET_BLEND_DESC& b = blend_->desc.RenderTarget[0];
        put(" blend=%u:%u/%u:%u/%u:wm%x a2c=%u", b.BlendEnable, b.SrcBlend, b.DestBlend, b.SrcBlendAlpha, b.DestBlendAlpha, b.RenderTargetWriteMask,
            blend_->desc.AlphaToCoverageEnable);
    }
    if (depth_) {
        const d3d::DEPTH_STENCIL_DESC& z = depth_->desc;
        put(" depth=%u/%u/%u stencil=%u:%u:ref%u ops=%u%u%u%u/%u%u%u%u masks=%02x/%02x", z.DepthEnable, z.DepthWriteMask, z.DepthFunc, z.StencilEnable,
            z.FrontFace.StencilFunc, stencil_ref_, z.FrontFace.StencilFailOp, z.FrontFace.StencilDepthFailOp, z.FrontFace.StencilPassOp,
            z.FrontFace.StencilFunc, z.BackFace.StencilFailOp, z.BackFace.StencilDepthFailOp, z.BackFace.StencilPassOp, z.BackFace.StencilFunc,
            z.StencilReadMask, z.StencilWriteMask);
    }
    if (raster_) put(" cull=%u", raster_->desc.CullMode);
    if (Shader* ps = shader_[PS]) {
        for (const Shader::BindingInfo& b : ps->bindings) {
            if (b.space == 0 && b.slot < MAX_CB) {
                Buffer* cb = stage_[PS].cb[b.slot];
                put(" cb%u=%u/%u", b.slot, cb ? cb->desc.ByteWidth : 0u, b.slot < 16 ? ps->cb_vec4[b.slot] * 16u : 0u);
            } else if (b.space == 2 && b.type == VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE && b.slot < MAX_SRV) {
                View* v = stage_[PS].srv[b.slot];
                if (!v || !v->texture) { put(" t%u=null", b.slot); continue; }
                Texture* t = v->texture;
                static const std::string dump = property("debug.fp.rdvk_dump");
                char size[32], slot_size[40];
                snprintf(size, sizeof(size), "%ux%u", t->width, t->height);
                snprintf(slot_size, sizeof(slot_size), "t%u:%u:%ux%u", b.slot, t->dxgi, t->width, t->height);
                if (!dump_pending && (dump == size || dump == slot_size)) { dump_pending = t; add_ref(t); }
                put(" t%u=%p:%u:%ux%u:m%u:l%u:u%u:b%x:v%d/%d", b.slot, static_cast<void*>(t), v->dxgi, t->width, t->height, t->mips, t->layers,
                    t->usage, t->bind, int(v->view_type), int(b.view));
            }
        }
    }
    log("%s", line);
}

/* ------------------------------------------------------------------ GPU-hang hunt */
void Context::hunt_after(unsigned slot, uint64_t a1, uint64_t a2, uint64_t a3) {
    const bool draw = slot == 12 || slot == 13 || slot == 20 || slot == 21 || slot == 39 || slot == 40;
    const bool dispatch = slot == 41 || slot == 42;
    const bool work = draw || dispatch || slot == 46 || slot == 47 || slot == 48 || slot == 49 || slot == 50 || slot == 51 ||
                      slot == 52 || slot == 53 || slot == 54 || slot == 58;
    if (!work || frames < hunt_from) return;
    if (!device_lost_hook) device_lost_hook = [] {
        log("RDVK_HUNT_LOST at a submit or wait outside the hunt sync; pending operations:");
        g_ctx.hunt_dump();
    };
    char line[512];
    int at = snprintf(line, sizeof(line), "f=%llu d=%llu pass=%llu slot=%u a=%llu,%llu,%llu", (unsigned long long)frames,
                      (unsigned long long)draws, (unsigned long long)passes, slot, (unsigned long long)a1, (unsigned long long)a2,
                      (unsigned long long)a3);
    auto put = [&](const char* fmt, auto... v) {
        if (at < int(sizeof(line)) - 1) at += snprintf(line + at, sizeof(line) - size_t(at), fmt, v...);
    };
    static const char* const stage_names[STAGES] = {"vs", "hs", "ds", "gs", "ps", "cs"};
    for (uint32_t s = 0; s < STAGES; ++s) {
        if (dispatch != (s == CS) || !(draw || dispatch) || !shader_[s]) continue;
        put(" %s=%016llx", stage_names[s], (unsigned long long)shader_[s]->hash);
        if (std::find(hunt_shaders_.begin(), hunt_shaders_.end(), shader_[s]) == hunt_shaders_.end() && hunt_shaders_.size() < 256) {
            add_ref(shader_[s]);
            hunt_shaders_.push_back(shader_[s]);
        }
    }
    if (draw) {
        for (uint32_t i = 0; i < rt_count_ && i < MAX_RT; ++i)
            if (rtv_[i]) put(" rt%u=%u:%ux%u", i, rtv_[i]->texture->dxgi, rtv_[i]->width, rtv_[i]->height);
        if (dsv_) put(" ds=%u:%ux%u%s", dsv_->texture->dxgi, dsv_->width, dsv_->height, dsv_->read_only_depth ? ":ro" : "");
        put(" topo=%u", topology_);
    }
    if (dispatch)
        for (uint32_t i = 0; i < MAX_UAV; ++i)
            if (uav_[i]) put(" u%u=%u:%ux%u", i, uav_[i]->texture ? uav_[i]->texture->dxgi : 0u, uav_[i]->texture ? uav_[i]->texture->width : 0u,
                             uav_[i]->texture ? uav_[i]->texture->height : 0u);
    hunt_ops_.emplace_back(line);
    if (hunt_ops_.size() > 4096) hunt_ops_.pop_front();
    if (hunt_mode == 1 && draw && passes == hunt_pass_) return;
    hunt_pass_ = passes;
    hunt_sync();
}

/* Everything a draw depends on, for a draw the GPU did not finish in time. */
void Context::hunt_state() {
    auto tex = [](const char* what, const View* v) {
        if (!v || !v->texture) { log("RDVK_HUNT_STATE %s null", what); return; }
        const Texture* t = v->texture;
        log("RDVK_HUNT_STATE %s view=%p dxgi=%u vk=%d type=%d mip=%u+%u layer=%u+%u %ux%u | tex=%p dim=%u %ux%ux%u mips=%u layers=%u samples=%u "
            "dxgi=%u vk=%d usage=%u bind=0x%x cpu=0x%x misc=0x%x image=%p mem=%p+%llu size=%llu block=%d type=%u",
            what, static_cast<const void*>(v), v->dxgi, int(v->format), int(v->view_type), v->range.baseMipLevel, v->range.levelCount,
            v->range.baseArrayLayer, v->range.layerCount, v->width, v->height, static_cast<const void*>(t), t->dimension, t->width, t->height,
            t->depth, t->mips, t->layers, t->samples, t->dxgi, int(t->vk_format), t->usage, t->bind, t->cpu, t->misc,
            static_cast<void*>(t->image), static_cast<void*>(t->memory.memory), (unsigned long long)t->memory.offset,
            (unsigned long long)t->memory.size, t->memory.block, t->memory.type);
    };
    auto buf = [](const char* what, uint32_t slot, const Buffer* b, uint32_t offset, uint32_t stride) {
        if (!b) { log("RDVK_HUNT_STATE %s%u null", what, slot); return; }
        log("RDVK_HUNT_STATE %s%u buf=%p bytes=%u usage=%u bind=0x%x cpu=0x%x misc=0x%x stride=%u | vk=%p at=%llu dyn=%d home=%p mem=%p+%llu size=%llu "
            "block=%d type=%u | bound_offset=%u bound_stride=%u",
            what, slot, static_cast<const void*>(b), b->desc.ByteWidth, b->desc.Usage, b->desc.BindFlags, b->desc.CPUAccessFlags, b->desc.MiscFlags,
            b->desc.StructureByteStride, static_cast<void*>(b->buffer), (unsigned long long)b->offset, int(b->dynamic), static_cast<void*>(b->home),
            static_cast<void*>(b->memory.memory), (unsigned long long)b->memory.offset, (unsigned long long)b->memory.size, b->memory.block,
            b->memory.type, offset, stride);
    };
    char name[16];
    for (uint32_t i = 0; i < rt_count_ && i < MAX_RT; ++i) { snprintf(name, sizeof(name), "rt%u", i); tex(name, rtv_[i]); }
    if (dsv_) { tex("ds", dsv_); log("RDVK_HUNT_STATE ds read_only depth=%d stencil=%d", int(dsv_->read_only_depth), int(dsv_->read_only_stencil)); }
    if (graphics_layout_) {
        log("RDVK_HUNT_STATE pipeline_layout push=%d entries=%zu", int(graphics_layout_->push), graphics_layout_->entries.size());
        for (const LayoutEntry& e : graphics_layout_->entries)
            log("RDVK_HUNT_STATE entry binding=%u type=%d stages=0x%x stage=%u space=%u slot=%u view=%d icb=%p", e.binding, int(e.type), e.stages,
                unsigned(e.stage), unsigned(e.space), unsigned(e.slot), int(e.view), static_cast<const void*>(e.icb));
    }
    log("RDVK_HUNT_STATE topology=%u layout=%p hs=%d ds=%d gs=%d uav_gfx=%d%d%d%d", topology_, static_cast<void*>(layout_), shader_[HS] != nullptr,
        shader_[DS] != nullptr, shader_[GS] != nullptr, uav_gfx_[0] != nullptr, uav_gfx_[1] != nullptr, uav_gfx_[2] != nullptr, uav_gfx_[3] != nullptr);
    if (layout_) {
        for (const InputLayout::Attribute& a : layout_->attributes)
            log("RDVK_HUNT_STATE attr loc=%u binding=%u dxgi=%u vk=%d offset=%u", a.location, a.binding, a.format_dxgi, int(a.format), a.offset);
        for (const InputLayout::Binding& b : layout_->bindings)
            log("RDVK_HUNT_STATE binding=%u instanced=%d step=%u", b.binding, int(b.instanced), b.step);
    }
    for (uint32_t i = 0; i < MAX_VB; ++i) if (vb_[i].buffer) buf("vb", i, vb_[i].buffer, vb_[i].offset, vb_[i].stride);
    if (ib_) buf("ib", ib_format_, ib_, ib_offset_, 0);
    static const char* const stage_names[STAGES] = {"vs", "hs", "ds", "gs", "ps", "cs"};
    for (uint32_t st = 0; st < CS; ++st) {
        Shader* sh = shader_[st];
        if (!sh) continue;
        log("RDVK_HUNT_STATE %s=%s in=0x%x out=0x%x bindings=%zu", stage_names[st], sh->name, sh->input_mask, sh->output_mask, sh->bindings.size());
        for (const Shader::BindingInfo& b : sh->bindings) {
            char what[32];
            if (b.space == 0 && b.slot < MAX_CB) {
                snprintf(what, sizeof(what), "%s.cb", stage_names[st]);
                const Buffer* cb = stage_[st].cb[b.slot];
                if (cb) buf(what, b.slot, cb, 0, b.slot < 16 ? sh->cb_vec4[b.slot] * 16u : 0u);
                else log("RDVK_HUNT_STATE %s%u null declared=%u", what, b.slot, b.slot < 16 ? sh->cb_vec4[b.slot] * 16u : 0u);
            } else if (b.space == 1) {
                const Sampler* smp = b.slot < MAX_SAMPLER ? stage_[st].sampler[b.slot] : nullptr;
                log("RDVK_HUNT_STATE %s.s%u sampler=%p filter=0x%x addr=%u,%u,%u cmp=%u aniso=%u", stage_names[st], b.slot, static_cast<const void*>(smp),
                    smp ? smp->desc.Filter : 0u, smp ? smp->desc.AddressU : 0u, smp ? smp->desc.AddressV : 0u, smp ? smp->desc.AddressW : 0u,
                    smp ? smp->desc.ComparisonFunc : 0u, smp ? smp->desc.MaxAnisotropy : 0u);
            } else if (b.space == 2 && b.slot < MAX_SRV) {
                View* v = stage_[st].srv[b.slot];
                snprintf(what, sizeof(what), "%s.t%u(dt%d,vt%d)", stage_names[st], b.slot, int(b.type), int(b.view));
                if (v && v->buffer) {
                    buf(what, 0, v->buffer, uint32_t(v->buffer_offset), uint32_t(v->buffer_size));
                    log("RDVK_HUNT_STATE %s buffer view dxgi=%u texel=%p", what, v->dxgi, static_cast<void*>(v->texel));
                } else tex(what, v);
            } else {
                log("RDVK_HUNT_STATE %s binding space=%u slot=%u type=%d", stage_names[st], unsigned(b.space), b.slot, int(b.type));
            }
        }
    }
}

void Context::hunt_present() {
    if (!hunt_mode || frames < hunt_from) return;
    char line[64];
    snprintf(line, sizeof(line), "present f=%llu", (unsigned long long)frames);
    hunt_ops_.emplace_back(line);
    if (hunt_ops_.size() > 4096) hunt_ops_.pop_front();
}

void Context::hunt_dump() {
    size_t n = hunt_ops_.size(), i = 0;
    for (const std::string& op : hunt_ops_) {
        if (n <= 96 || i < 16 || i + 80 >= n) log("RDVK_HUNT_OP %zu/%zu %s", i, n, op.c_str());
        ++i;
    }
    static std::vector<uint64_t> dumped;
    for (Shader* s : hunt_shaders_) {
        if (std::find(dumped.begin(), dumped.end(), s->hash) != dumped.end()) continue;
        dumped.push_back(s->hash);
        char path[512];
        snprintf(path, sizeof(path), "%s/rdvk-hang-%s.dxbc", diagnostics_dir(), s->name);
        if (FILE* f = fopen(path, "wb")) { fwrite(s->bytecode.data(), 1, s->bytecode.size(), f); fclose(f); }
        snprintf(path, sizeof(path), "%s/rdvk-hang-%s.spv", diagnostics_dir(), s->name);
        if (FILE* f = fopen(path, "wb")) { fwrite(s->spirv().data(), 4, s->spirv().size(), f); fclose(f); }
        log("RDVK_HUNT_SHADER %s dxbc=%zu spirv=%zu", s->name, s->bytecode.size(), s->spirv().size() * 4);
    }
}

void Context::hunt_sync() {
    flush();
    const uint64_t serial = gpu.serial() - 1;
    timespec t0{}, t1{};
    clock_gettime(CLOCK_MONOTONIC, &t0);
    VkResult r = gpu.wait_serial_for(serial, 2000000000ull);
    clock_gettime(CLOCK_MONOTONIC, &t1);
    double ms = (t1.tv_sec - t0.tv_sec) * 1e3 + (t1.tv_nsec - t0.tv_nsec) / 1e6;
    ++hunt_syncs_;
    if (r == VK_SUCCESS) {
        if (ms >= 8.0 && hunt_slow_++ < 400) {
            log("RDVK_HUNT_SLOW ms=%.1f ops=%zu last=%s", ms, hunt_ops_.size(), hunt_ops_.empty() ? "-" : hunt_ops_.back().c_str());
            /* The operation's state is still bound: its resources, and its shaders on disk. */
            static int detailed = 0;
            if (ms >= 100.0 && detailed == 0) {
                size_t i = 0;
                for (const std::string& done : hunt_done_) log("RDVK_HUNT_DONE %zu/%zu %s", i++, hunt_done_.size(), done.c_str());
            }
            if (ms >= 100.0 && detailed++ < 24) {
                trace_draw("hunt-slow", 0, 0, false);
                if (detailed <= 3) hunt_state();
                hunt_dump();
            }
        }
        for (const std::string& op : hunt_ops_) {
            char t[24];
            snprintf(t, sizeof(t), "ms=%.1f ", ms);
            hunt_done_.push_back(t + op);
            if (hunt_done_.size() > 300) hunt_done_.pop_front();
        }
        hunt_ops_.clear();
        for (Shader* s : hunt_shaders_) release(s);
        hunt_shaders_.clear();
        return;
    }
    log("RDVK_HUNT_STUCK result=%s waited_ms=%.0f syncs=%llu serial=%llu ops=%zu", vk_result(r), ms, (unsigned long long)hunt_syncs_,
        (unsigned long long)serial, hunt_ops_.size());
    hunt_dump();
    if (r == VK_TIMEOUT) {
        clock_gettime(CLOCK_MONOTONIC, &t0);
        r = gpu.wait_serial_for(serial, 30000000000ull);
        clock_gettime(CLOCK_MONOTONIC, &t1);
        ms = (t1.tv_sec - t0.tv_sec) * 1e3 + (t1.tv_nsec - t0.tv_nsec) / 1e6;
        if (r == VK_SUCCESS) {
            log("RDVK_HUNT_RECOVERED after_ms=%.0f", ms + 2000.0);
            hunt_ops_.clear();
            for (Shader* s : hunt_shaders_) release(s);
            hunt_shaders_.clear();
            return;
        }
    }
    log("RDVK_HUNT_LOST result=%s", vk_result(r));
    stop("RDVK hunt: the GPU did not complete the operations above (%s)", vk_result(r));
}

void Context::open_query(Query* q) {
    uint32_t s = take_slot();
    if (s == UINT32_MAX) return;
    q->slots.push_back(s);
    q->open = true;
    vk.vkCmdBeginQuery(cmd_, pool_of(s), s % QUERY_POOL_SIZE, gpu.caps.occlusion_precise ? VK_QUERY_CONTROL_PRECISE_BIT : 0);
}

void Context::close_query(Query* q) {
    if (!q->open) return;
    uint32_t s = q->slots.back();
    vk.vkCmdEndQuery(cmd_, pool_of(s), s % QUERY_POOL_SIZE);
    q->open = false;
}

void Context::query_begin(Query* q) {
    ++query_stats[0];
    q->issued = false;
    q->serial = gpu.serial();
    if (!is_occlusion(q) || occlusion_mode() != 0) return;
    if (q->running) query_end(q);   /* Begin twice: the interval restarts */
    retire(q->slots, q->end_serial);
    q->running = true;
    active_queries_.push_back(q);
    if (in_pass_) open_query(q);
}

void Context::query_end(Query* q) {
    ++query_stats[1];
    q->serial = gpu.serial();
    q->issued = true;
    if (!q->running) return;
    close_query(q);
    q->running = false;
    q->end_serial = gpu.serial();
    active_queries_.erase(std::remove(active_queries_.begin(), active_queries_.end(), q), active_queries_.end());
}

int Context::query_samples(Query* q, uint64_t* samples) {
    ++query_stats[2];
    *samples = 0;
    if (!q->issued) { ++query_stats[4]; return 0; }
    if (q->serial >= gpu.serial()) flush();
    gpu.poll();
    if (gpu.completed() < q->serial) { ++query_stats[4]; return 0; }
    int mode = occlusion_mode();
    if (mode == 2) *samples = 1u << 20;
    if (mode == 0) {
        for (uint32_t s : q->slots) {
            uint64_t v = 0;
            VkResult r = vk.vkGetQueryPoolResults(gpu.device, pool_of(s), s % QUERY_POOL_SIZE, 1, sizeof(v), &v, sizeof(v), VK_QUERY_RESULT_64_BIT);
            if (r == VK_NOT_READY) { ++query_stats[4]; return 0; }
            *samples += v;
        }
    }
    ++query_stats[3];
    if (*samples) ++query_stats[5];
    return 1;
}

void Context::query_forget(Query* q) {
    if (q->running) {
        close_query(q);
        q->running = false;
        active_queries_.erase(std::remove(active_queries_.begin(), active_queries_.end(), q), active_queries_.end());
    }
    retire(q->slots, gpu.serial());
}

/* debug.prey.gputime: transfer work outside render passes (texture copies, clears of views that are
 * not bound) is timed too, keyed by kind, size and format, so RDVK_GPU_PASS ranks it next to the
 * passes; with debug.fp.rdvk_trace it is also in the one-frame trace. */
static uint32_t transfer_begin(VkCommandBuffer cmd) { return gpu.gputime ? gpu.timestamp(cmd) : UINT32_MAX; }
static void transfer_end(uint32_t q0, VkCommandBuffer cmd, const char* kind, const Texture* t) {
    if (q0 == UINT32_MAX || !t) return;
    char label[72];
    snprintf(label, sizeof label, "%s %ux%u fmt=%d mips=%u layers=%u", kind, t->width, t->height, int(t->vk_format), t->mips, t->layers);
    uint64_t key = 1469598103934665603ull;
    for (const char* p = label; *p; ++p) key = (key ^ uint8_t(*p)) * 1099511628211ull;
    gpu.timing_note(q0, gpu.timestamp(cmd), key ^ 0x7E4Aull, label, 0);
}

/* ------------------------------------------------------------------ held clears (debug.prey.rdvk_foldclear) */
/* CryEngine clears most targets with ClearRenderTargetView / ClearDepthStencilView before it binds them: the
 * 4096x4096 D32 shadow map at the start of the frame, its 256x256 cascades, the main depth buffer.  Recorded
 * at once, every such clear is a transfer clear of the whole image (0.8-0.9 ms for the 64 MB shadow map) and
 * the pass that renders it later loads the cleared memory again (load op LOAD).  A held clear becomes the load
 * op CLEAR of the pass that binds the view, which a tiler does in GMEM for free; any other use of the texture
 * records the clear first, in D3D11 order. */
static bool fold_clears_on() {
    static const bool on = a8xx_fold_clear() != 0;
    return on;
}
static bool same_range(const VkImageSubresourceRange& a, const VkImageSubresourceRange& b) {
    return a.aspectMask == b.aspectMask && a.baseMipLevel == b.baseMipLevel && a.levelCount == b.levelCount &&
           a.baseArrayLayer == b.baseArrayLayer && a.layerCount == b.layerCount;
}

bool Context::hold_clear(View* v, bool color, bool depth, bool stencil, const VkClearValue& value) {
    Texture* t = v->texture;
    /* One layer only: begin_pass renders layerCount 1, so a load op CLEAR would miss the other layers of a view. */
    if (!fold_clears_on() || !t || !t->image || (t->kind != Kind::Texture2D && t->kind != Kind::Texture1D) || !v->width || !v->height ||
        v->range.layerCount != 1 || v->range.levelCount != 1)
        return false;
    /* Bound as a target right now (through another view): the clear must land between the open pass's draws. */
    for (uint32_t i = 0; i < rt_count_; ++i)
        if (rtv_[i] && rtv_[i]->texture == t) return false;
    if (dsv_ && dsv_->texture == t) return false;
    Texture::HeldClear& h = t->held;
    if (t->holds_clear() && (!same_range(h.range, v->range) || h.width != v->width || h.height != v->height || h.format != v->format)) settle(t);
    if (!t->holds_clear()) {
        h = Texture::HeldClear{};
        h.range = v->range; h.width = v->width; h.height = v->height; h.format = v->format;
        held_.push_back(t);
    }
    if (color) { h.color = true; h.value.color = value.color; }
    if (depth) { h.depth = true; h.value.depthStencil.depth = value.depthStencil.depth; }
    if (stencil) { h.stencil = true; h.value.depthStencil.stencil = value.depthStencil.stencil; }
    if (tracing)
        log("RDVK_TRACE hold_clear tex=%p %ux%u mip=%u layers=%u+%u color=%d depth=%d stencil=%d", static_cast<void*>(t), v->width, v->height,
            v->range.baseMipLevel, v->range.baseArrayLayer, v->range.layerCount, int(h.color), int(h.depth), int(h.stencil));
    return true;
}

void Context::drop_held(Texture* t) {
    t->held = Texture::HeldClear{};
    held_.erase(std::remove(held_.begin(), held_.end(), t), held_.end());
}

void Context::settle(Texture* t) {
    if (!t || !t->holds_clear()) return;
    const Texture::HeldClear h = t->held;
    drop_held(t);
    if (in_pass_) { end_pass(PE_SPLIT); dirty_ |= D_ALL; }
    cmd_ = gpu.cmd();
    transition(t, h.range, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, true);
    barriers.flush(cmd_);
    uint32_t q0 = transfer_begin(cmd_);
    if (h.color) {
        vk.vkCmdClearColorImage(cmd_, t->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &h.value.color, 1, &h.range);
    } else {
        VkImageSubresourceRange range = h.range;
        range.aspectMask = (h.depth ? VK_IMAGE_ASPECT_DEPTH_BIT : 0) | (h.stencil ? VK_IMAGE_ASPECT_STENCIL_BIT : 0);
        range.aspectMask &= t->aspect;
        if (range.aspectMask) vk.vkCmdClearDepthStencilImage(cmd_, t->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &h.value.depthStencil, 1, &range);
    }
    transfer_end(q0, cmd_, h.color ? "clear_rt" : "clear_ds", t);
    use(t);
    ++held_settled_;
    if (tracing) log("RDVK_TRACE settle_clear tex=%p %ux%u", static_cast<void*>(t), h.width, h.height);
}

void Context::settle_all() {
    while (!held_.empty()) settle(held_.back());
}

/* begin_pass, before anything is recorded: a held clear of one of the coming pass's targets becomes its load op
 * CLEAR when the pass covers the whole view and may write it; otherwise it is recorded now.  A clear issued
 * after binding (clear_) is later in D3D11 order and wins. */
void Context::fold_held_clears(uint32_t width, uint32_t height) {
    for (uint32_t i = 0; i < rt_count_; ++i) {
        View* v = rtv_[i];
        if (!v || !v->texture || !v->texture->holds_clear()) continue;
        Texture* t = v->texture;
        const Texture::HeldClear& h = t->held;
        if (h.color && same_range(h.range, v->range) && h.format == v->format && h.width == v->width && h.height == v->height && v->width <= width &&
            v->height <= height) {
            if (!clear_[i].color) { clear_[i].color = true; clear_[i].value.color = h.value.color; }
            clear_[i].discard = false;
            if (tracing) log("RDVK_TRACE fold_clear tex=%p rt%u %ux%u", static_cast<void*>(t), i, v->width, v->height);
            drop_held(t);
            ++held_folded_;
        } else {
            settle(t);
        }
    }
    if (dsv_ && dsv_->texture && dsv_->texture->holds_clear()) {
        Texture* t = dsv_->texture;
        const Texture::HeldClear& h = t->held;
        bool fits = !h.color && same_range(h.range, dsv_->range) && h.format == dsv_->format && h.width == dsv_->width && h.height == dsv_->height &&
                    dsv_->width <= width && dsv_->height <= height && !(h.depth && dsv_->read_only_depth) &&
                    !(h.stencil && dsv_->read_only_stencil);
        if (fits) {
            PendingClear& c = clear_[MAX_RT];
            if (h.depth && !c.depth) { c.depth = true; c.value.depthStencil.depth = h.value.depthStencil.depth; }
            if (h.stencil && (t->aspect & VK_IMAGE_ASPECT_STENCIL_BIT) && !c.stencil) { c.stencil = true; c.value.depthStencil.stencil = h.value.depthStencil.stencil; }
            if (tracing) log("RDVK_TRACE fold_clear tex=%p ds %ux%u depth=%d stencil=%d", static_cast<void*>(t), dsv_->width, dsv_->height, int(h.depth), int(h.stencil));
            drop_held(t);
            ++held_folded_;
        } else {
            settle(t);
        }
    }
}

void Context::end_pass(uint8_t why) {
    if (in_pass_) ++pass_ends[why < PE_COUNT ? why : PE_OTHER];
    if (!in_pass_) {
        bool pending = false;
        for (const PendingClear& c : clear_) pending |= c.color || c.depth || c.stencil;
        if (!pending) { for (PendingClear& c : clear_) c.discard = false; return; }
        begin_pass(true);
    }
    for (Query* q : active_queries_) close_query(q);
    /* debug.prey.rdvk_bigpad=N (PERF-PLAN 4.1; default 5, 0 = off): Turnip's autotuner never looks at a render
     * pass with fewer than 5 draws ("Too few draws to tune") and renders it in SYSMEM.  The 4096x4096 D32 shadow
     * pass has 2 real draws: ~1.9 ms in SYSMEM.  Empty draws (vertexCount 0, the pipeline and state of the last
     * draw) raise a >= 2048x2048 pass to N draws so TU_AUTOTUNE_ALGO decides; nothing is rasterized.  With its
     * clear folded into the load op (held clears) the bandwidth estimate picks GMEM. */
    static const uint32_t bigpad = uint32_t(a8xx_bigpad());
    if (bigpad && pass_big_ && bound_pipeline_ && pass_vk_draws_ && pass_vk_draws_ < bigpad)
        for (uint32_t i = pass_vk_draws_; i < bigpad; ++i) vk.vkCmdDraw(cmd_, 0, 1, 0, 0);
    vk.vkCmdEndRendering(cmd_);
    in_pass_ = false;
    pass_area_limited_ = false;
    if (gpu.gputime && pass_q0_ != UINT32_MAX) {
        gpu.timing_note(pass_q0_, gpu.timestamp(cmd_), pass_key_, pass_label_, uint32_t(draws - pass_draws0_));
        pass_q0_ = UINT32_MAX;
    }
}

void Context::clear_rtv(View* v, const float color[4]) {
    if (!v) return;
    with_ui("clear",&v,[&] {
        if (tracing)
            log("RDVK_TRACE clear_rtv tex=%p dxgi=%u current=%d in_pass=%d color=%g,%g,%g,%g", static_cast<void*>(v->texture), v->texture->dxgi,
                int(std::any_of(rtv_, rtv_ + rt_count_, [&](View* r) { return r == v; })), int(in_pass_), double(color[0]), double(color[1]),
                double(color[2]), double(color[3]));
        for (uint32_t i = 0; i < rt_count_; ++i) {
            if (rtv_[i] != v) continue;
            if (in_pass_ && pass_area_limited_) { end_pass(PE_CLEAR_RTV); dirty_ |= D_ALL; }   /* the clear covers the whole view */
            if (!in_pass_) {   /* folded into the load op of the coming pass */
                clear_[i].color = true;
                memcpy(clear_[i].value.color.float32, color, 16);
                return;
            }
            VkClearAttachment a{VK_IMAGE_ASPECT_COLOR_BIT, i, {}};
            memcpy(a.clearValue.color.float32, color, 16);
            VkClearRect rect{{{0, 0}, {v->width, v->height}}, 0, 1};
            vk.vkCmdClearAttachments(cmd_, 1, &a, 1, &rect);
            return;
        }
        /* Not a current target: held for the pass that binds it, or cleared outside of a pass. */
        {
            VkClearValue held{};
            memcpy(held.color.float32, color, 16);
            if (hold_clear(v, true, false, false, held)) return;
        }
        end_pass(PE_CLEAR_RTV);
        cmd_ = gpu.cmd();
        settle(v->texture);
        transition_view(v, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        barriers.flush(cmd_);
        VkClearColorValue value;
        memcpy(value.float32, color, 16);
        uint32_t q0 = transfer_begin(cmd_);
        vk.vkCmdClearColorImage(cmd_, v->texture->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &value, 1, &v->range);
        transfer_end(q0, cmd_, "clear_rt", v->texture);
        use(v->texture);
    });
}

void Context::clear_dsv(View* v, uint32_t flags, float depth, uint8_t stencil) {
    if (!v) return;
    const auto aspects = v->range.aspectMask & v->texture->aspect;
    flags &= ((aspects & VK_IMAGE_ASPECT_DEPTH_BIT) ? 1u : 0u) |
             ((aspects & VK_IMAGE_ASPECT_STENCIL_BIT) ? 2u : 0u);
    if (!flags) return;
    ui_clear_depth_alias(v,flags,depth,stencil);
    with_ui("clear_depth",&v,[&] {
        bool clear_depth = flags & 1, clear_stencil = (flags & 2) && (v->texture->aspect & VK_IMAGE_ASPECT_STENCIL_BIT);
        if (tracing)
            log("RDVK_TRACE clear_dsv view=%p tex=%p current=%d in_pass=%d depth=%d(%g) stencil=%d(%u)", static_cast<void*>(v), static_cast<void*>(v->texture),
                int(v == dsv_), int(in_pass_), int(clear_depth), double(depth), int(clear_stencil), unsigned(stencil));
        /* A logical read-only-depth view still permits stencil clears. Issue
         * those as transfers here, before a target change can flush a pending
         * CLEAR with the legacy fully read-only attachment layout. */
        bool transfer_clear = !v->texture->ui_attachment && v->read_only_depth && !v->read_only_stencil && clear_stencil;
        if (v == dsv_ && !transfer_clear) {
            if (in_pass_ && pass_area_limited_) { end_pass(PE_CLEAR_DSV); dirty_ |= D_ALL; }   /* the clear covers the whole view */
            if (!in_pass_) {
                PendingClear& c = clear_[MAX_RT];
                if (clear_depth) { c.depth = true; c.value.depthStencil.depth = depth; }
                if (clear_stencil) { c.stencil = true; c.value.depthStencil.stencil = stencil; }
                /* A pending clear of one aspect keeps the other's value. */
                return;
            }
            VkClearAttachment a{VkImageAspectFlags((clear_depth ? VK_IMAGE_ASPECT_DEPTH_BIT : 0) | (clear_stencil ? VK_IMAGE_ASPECT_STENCIL_BIT : 0)), 0, {}};
            a.clearValue.depthStencil = {depth, stencil};
            VkClearRect rect{{{0, 0}, {v->width, v->height}}, 0, 1};
            if (a.aspectMask) vk.vkCmdClearAttachments(cmd_, 1, &a, 1, &rect);
            return;
        }
        {
            VkClearValue held{};
            held.depthStencil = {depth, stencil};
            if (!transfer_clear && hold_clear(v, false, clear_depth, clear_stencil, held)) return;
        }
        end_pass(PE_CLEAR_DSV);
        cmd_ = gpu.cmd();
        settle(v->texture);
        transition(v->texture, v->range, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, true);
        barriers.flush(cmd_);
        VkClearDepthStencilValue value{depth, stencil};
        VkImageSubresourceRange range = v->range;
        range.aspectMask = (clear_depth ? VK_IMAGE_ASPECT_DEPTH_BIT : 0) | (clear_stencil ? VK_IMAGE_ASPECT_STENCIL_BIT : 0);
        uint32_t q0 = transfer_begin(cmd_);
        vk.vkCmdClearDepthStencilImage(cmd_, v->texture->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &value, 1, &range);
        transfer_end(q0, cmd_, "clear_ds", v->texture);
        use(v->texture);
    },&flags);
}

void Context::clear_uav(View* v, const uint32_t values[4], bool floats) {
    if (v) if (auto* chain = ui_chain(v->resource)) if (chain->ui_active) ui_fallback(chain,"uav_clear");
    if (!v) return;
    end_pass(PE_CLEAR_UAV);
    cmd_ = gpu.cmd();
    settle(v->texture);
    if (v->texture) {
        transition_view(v, VK_IMAGE_LAYOUT_GENERAL);
        barriers.flush(cmd_);
        VkClearColorValue value;
        memcpy(floats ? (void*)value.float32 : (void*)value.uint32, values, 16);
        vk.vkCmdClearColorImage(cmd_, v->texture->image, VK_IMAGE_LAYOUT_GENERAL, &value, 1, &v->range);
        use(v->texture);
    } else if (v->buffer) {
        Buffer* b = v->buffer;
        vk.vkCmdFillBuffer(cmd_, b->buffer, b->offset + v->buffer_offset, v->buffer_size & ~VkDeviceSize(3), values[0]);
        barriers.src |= VK_PIPELINE_STAGE_TRANSFER_BIT; barriers.dst |= SHADERS;
        barriers.memory_src |= VK_ACCESS_TRANSFER_WRITE_BIT; barriers.memory_dst |= VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT;
        use(b);
    }
}

/* ------------------------------------------------------------------ descriptors */
void Context::bind_descriptors(VkPipelineBindPoint point, const PipelineLayout* layout, const Shader* const* shaders, uint32_t count) {
    (void)shaders; (void)count;
    const bool layout_changed = pushed_layout != layout || pushed_point != point;
    if (gpu.descskip && layout_changed) {
        cb_bound[point == VK_PIPELINE_BIND_POINT_COMPUTE ? 1 : 0] = CbBound{};
        last_set0 = VK_NULL_HANDLE;
    }
    if (layout->entries.empty()) {
        pushed_layout = layout;
        pushed_point = point;
        return;
    }
    const size_t limit = layout->entries.size();
    VkWriteDescriptorSet local_writes[64], *writes = local_writes;
    VkDescriptorBufferInfo local_buffers[64], *buffers = local_buffers;
    VkDescriptorImageInfo local_images[64], *images = local_images;
    VkBufferView local_texels[64], *texels = local_texels;
    if (limit > 64) {
        // Additional physical pages of very large storage views can exceed the
        // inline descriptor cache. Keep the ordinary draw path allocation-free.
        thread_local std::vector<VkWriteDescriptorSet> wide_writes;
        thread_local std::vector<VkDescriptorBufferInfo> wide_buffers;
        thread_local std::vector<VkDescriptorImageInfo> wide_images;
        thread_local std::vector<VkBufferView> wide_texels;
        wide_writes.resize(limit); writes = wide_writes.data();
        wide_buffers.resize(limit); buffers = wide_buffers.data();
        wide_images.resize(limit); images = wide_images.data();
        wide_texels.resize(limit); texels = wide_texels.data();
    }
    uint32_t n = 0;
    bool reset = layout_changed || (!layout->push && (!gpu.descskip || !last_set0));
    PushedEntry* previous = pushed;
    size_t cached = 64;
    if (gpu.descskip && limit > cached) {
        wide_pushed.resize(limit);
        previous = wide_pushed.data();
        cached = limit;
    }
    // A changed ordinary set is immutable once recorded. Copy its unchanged bindings
    // into the new set. If every entry matches, leave the original set bound.
    thread_local std::vector<VkCopyDescriptorSet> unchanged;
    unchanged.clear();
    pushed_layout = layout; pushed_point = point;
    const bool fast_push = gpu.descskip && layout->push;
    uint32_t dirty_spaces = changed_spaces;
    if (fast_push) {
        uint64_t epoch = uploaded_layout_epoch.load(std::memory_order_acquire);
        if (epoch != last_upload_epoch) dirty_spaces |= all_stage_cb << 2;
        last_upload_epoch = epoch;
        changed_spaces = 0;
    }
    const bool dyncb = gpu.caps.dyncb;
    for (size_t i = 0; i < limit; ++i) {
        const LayoutEntry& e = layout->entries[i];
        if (dyncb && e.space == 0) continue;   /* set 1: bind_cb_set */
        if (fast_push && !reset && !(dirty_spaces & descriptor_bit(e.stage, e.space))) {
            ++descriptor_writes_skipped_;
            continue;
        }
        VkWriteDescriptorSet& w = writes[n];
        w = VkWriteDescriptorSet{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        w.dstBinding = e.binding; w.descriptorCount = 1; w.descriptorType = e.type;
        PushedEntry value{};
        const StageBindings& sb = stage_[e.stage];
        uint64_t generation = 0;
        auto dummy = [&] {
            if (++diag_dummy_binds <= 3) diag_example(Diag::Dummy, diag_dummy_binds, "stage=%u space=%u slot=%u binding=%u type=%d", unsigned(e.stage), unsigned(e.space), unsigned(e.slot), e.binding, int(e.type));
        };
        switch (e.space) {
        case 0: {  /* constant buffer */
            VkDescriptorBufferInfo& bi = buffers[n];
            if (e.icb) bi = VkDescriptorBufferInfo{e.icb->uniform, 0, VkDeviceSize((e.icb->uniform_data.size() + 15) & ~size_t(15))};
            else if (Buffer* b = e.slot < MAX_CB ? sb.cb[e.slot] : nullptr) {
                bi = VkDescriptorBufferInfo{b->buffer, b->offset, std::min<VkDeviceSize>(b->desc.ByteWidth, 65536)};
                generation = b->backing_generation;
                use(b);
            } else { dummy(); bi = VkDescriptorBufferInfo{dummy_buffer, 0, 65536}; }
            w.pBufferInfo = &bi;
            value = PushedEntry{uint64_t(bi.buffer), bi.offset, bi.range};
            break;
        }
        case 1: {  /* sampler */
            VkDescriptorImageInfo& ii = images[n];
            Sampler* s = e.slot < MAX_SAMPLER ? sb.sampler[e.slot] : nullptr;
            if (!s) dummy();
            ii = VkDescriptorImageInfo{s ? s->sampler : default_sampler_, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED};
            w.pImageInfo = &ii;
            value = PushedEntry{uint64_t(ii.sampler), 0, 0};
            break;
        }
        case 2: case 3: {  /* SRV / UAV */
            View* const* uavs = point == VK_PIPELINE_BIND_POINT_COMPUTE ? uav_ : uav_gfx_;
            View* v = e.space == 2 ? (e.slot < MAX_SRV ? sb.srv[e.slot] : nullptr) : (e.slot < MAX_UAV ? uavs[e.slot] : nullptr);
            if (v && v->buffer) generation = v->buffer->backing_generation;
            if (e.type == VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE || e.type == VK_DESCRIPTOR_TYPE_STORAGE_IMAGE) {
                VkDescriptorImageInfo& ii = images[n];
                VkImageView typed = v && v->texture && v->view ? view_of_type(v, e.view) : VK_NULL_HANDLE;
                bool ok = typed != VK_NULL_HANDLE;
                if (fast_push && !ok && v && v->texture && v->view)
                    changed_spaces |= descriptor_bit(e.stage, e.space);
                if (!ok) dummy();
                VkImageView none = ok ? VK_NULL_HANDLE : dummy_view(e.view);
                ii = VkDescriptorImageInfo{VK_NULL_HANDLE, ok ? typed : none,
                                           ok ? (e.space == 3 ? VK_IMAGE_LAYOUT_GENERAL : v->texture->layout(v->range.baseMipLevel, v->range.baseArrayLayer))
                                              : none ? VK_IMAGE_LAYOUT_GENERAL : VK_IMAGE_LAYOUT_UNDEFINED};
                if (ok) use(v->texture);
                w.pImageInfo = &ii;
                value = PushedEntry{uint64_t(ii.imageView), uint64_t(ii.imageLayout), 0};
            } else if (e.type == VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER || e.type == VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER) {
                if (!v || !v->texel) dummy();
                texels[n] = v && v->texel ? v->texel : dummy_texel();
                if (v && v->buffer) use(v->buffer);
                w.pTexelBufferView = &texels[n];
                value = PushedEntry{uint64_t(texels[n]), 0, 0};
            } else {  /* raw / structured buffer */
                VkDescriptorBufferInfo& bi = buffers[n];
                if (v && v->buffer) {
                    Buffer* b = v->buffer;
                    bi = VkDescriptorBufferInfo{b->buffer, b->offset + v->buffer_offset, v->buffer_size};
                    if (e.oversized) {
                        VkDeviceSize bias = v->storage_bias();
                        VkDeviceSize step = v->storage_page_bytes();
                        VkDeviceSize page_offset = e.page * step;
                        bi.offset += page_offset;
                        bi.offset -= bias;
                        bi.range = (bias + std::min(step, bi.range - page_offset) + 3) & ~VkDeviceSize(3);
                    }
                    use(b);
                } else { dummy(); bi = VkDescriptorBufferInfo{dummy_buffer, 0, 65536}; }
                w.pBufferInfo = &bi;
                value = PushedEntry{uint64_t(bi.buffer), bi.offset, bi.range};
            }
            break;
        }
        default: {  /* UAV counters: not used by the engine */
            VkDescriptorBufferInfo& bi = buffers[n];
            bi = VkDescriptorBufferInfo{dummy_buffer, 0, 256};
            w.pBufferInfo = &bi;
            value = PushedEntry{uint64_t(dummy_buffer), 0, 256};
            break;
        }
        }
        value.generation = gpu.descskip ? generation : 0;
        if (i < cached && !reset && !memcmp(&previous[i], &value, sizeof(value))) {
            if (!layout->push) {
                VkCopyDescriptorSet copy{VK_STRUCTURE_TYPE_COPY_DESCRIPTOR_SET};
                copy.srcSet = last_set0;
                copy.srcBinding = copy.dstBinding = e.binding;
                copy.descriptorCount = 1;
                unchanged.push_back(copy);
            }
            ++descriptor_writes_skipped_;
            continue;
        }
        if (i < cached) previous[i] = value;
        ++n;
    }
    if (n) {
        if (layout->push) {
            vk.vkCmdPushDescriptorSetKHR(cmd_, point, layout->layout, 0, n, writes);
        } else {
            VkDescriptorSet set = allocate_set(layout->set_layout);
            for (uint32_t i = 0; i < n; ++i) writes[i].dstSet = set;
            for (auto& copy : unchanged) copy.dstSet = set;
            vk.vkUpdateDescriptorSets(gpu.device, n, writes, uint32_t(unchanged.size()), unchanged.data());
            last_set0 = set;
            vk.vkCmdBindDescriptorSets(cmd_, point, layout->layout, 0, 1, &set, 0, nullptr);
        }
    }
    if (dyncb && !layout->cb_index.empty()) bind_cb_set(point, layout);
}

void cb_forget(VkBuffer buffer) {
    if (!gpu.caps.dyncb || !buffer) return;
    std::lock_guard<std::mutex> lock(cb_forget_mutex);
    cb_forget_list.push_back(buffer);
    cb_forget_pending.store(true, std::memory_order_relaxed);
}

void Context::log_dyncb() {
    log("RDVK_DYNCB per frame: offsets=%.1f hits=%.1f new=%.1f evicted=%.1f flushes=%llu sets=%zu pools=%zu later=%zu",
        double(cb_stat_offsets) / 600.0, double(cb_stat_hits) / 600.0, double(cb_stat_new) / 600.0, double(cb_stat_evicted) / 600.0,
        (unsigned long long)cb_stat_flushes, cb_sets.size(), cb_pools.size() + cb_free_pools.size(), cb_free_later.size());
    cb_stat_offsets = cb_stat_hits = cb_stat_new = cb_stat_evicted = 0;
}

void Context::bind_cb_set(VkPipelineBindPoint point, const PipelineLayout* layout) {
    CbBound& bound = cb_bound[point == VK_PIPELINE_BIND_POINT_COMPUTE ? 1 : 0];
    CbKey key;
    key.layout = layout->cb_set_layout;
    key.n = uint32_t(std::min<size_t>(layout->cb_index.size(), 16));
    uint32_t offset[16];
    uint64_t generation[16] = {};
    for (uint32_t k = 0; k < key.n; ++k) {
        const LayoutEntry& e = layout->entries[layout->cb_index[k]];
        const StageBindings& sb = stage_[e.stage];
        VkBuffer buffer = dummy_buffer;
        VkDeviceSize off = 0, range = 65536;
        if (e.icb) { buffer = e.icb->uniform; range = VkDeviceSize((e.icb->uniform_data.size() + 15) & ~size_t(15)); }
        else if (Buffer* b = e.slot < MAX_CB ? sb.cb[e.slot] : nullptr) {
            buffer = b->buffer; off = b->offset; range = std::min<VkDeviceSize>(b->desc.ByteWidth, 65536);
            generation[k] = b->backing_generation;
            use(b);
        }
        if (buffer == dummy_buffer && ++diag_dummy_binds <= 3)
            diag_example(Diag::Dummy, diag_dummy_binds, "dynamic_cb stage=%u slot=%u", unsigned(e.stage), unsigned(e.slot));
        key.buffer[k] = buffer; key.range[k] = uint32_t(range); offset[k] = uint32_t(off);
    }
    const bool same_generation = !gpu.descskip || !memcmp(bound.generation, generation, sizeof(uint64_t) * key.n);
    if (!same_generation) memcpy(bound.generation, generation, sizeof(uint64_t) * key.n);
    if (!layout->cb_dynamic) {   /* more constant buffers than dynamic descriptors: a set per change */
        if (same_generation && bound.layout == layout && bound.key == key && !memcmp(bound.offset, offset, 4 * key.n)) return;
        VkDescriptorSet set = allocate_set(layout->cb_set_layout);
        VkWriteDescriptorSet writes[16];
        VkDescriptorBufferInfo infos[16];
        for (uint32_t k = 0; k < key.n; ++k) {
            infos[k] = VkDescriptorBufferInfo{key.buffer[k], offset[k], key.range[k]};
            writes[k] = VkWriteDescriptorSet{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
            writes[k].dstSet = set; writes[k].dstBinding = layout->entries[layout->cb_index[k]].binding;
            writes[k].descriptorCount = 1; writes[k].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER; writes[k].pBufferInfo = &infos[k];
        }
        vk.vkUpdateDescriptorSets(gpu.device, key.n, writes, 0, nullptr);
        vk.vkCmdBindDescriptorSets(cmd_, point, layout->layout, 1, 1, &set, 0, nullptr);
        bound.layout = layout; bound.set = set; bound.key = key; memcpy(bound.offset, offset, 4 * key.n);
        return;
    }
    if (cb_forget_pending.load(std::memory_order_relaxed)) cb_evict();
    if (cb_sets.size() > 16384) cb_flush();
    if (bound.layout == layout && bound.set && bound.key == key) {
        if (same_generation && !memcmp(bound.offset, offset, 4 * key.n)) return;
        vk.vkCmdBindDescriptorSets(cmd_, point, layout->layout, 1, 1, &bound.set, key.n, offset);
        memcpy(bound.offset, offset, 4 * key.n);
        ++cb_stat_offsets;
        return;
    }
    VkDescriptorSet set;
    auto it = cb_sets.find(key);
    if (it != cb_sets.end()) { set = it->second.set; ++cb_stat_hits; }
    else {
        CbSet made = cb_allocate(key.layout);
        set = made.set;
        VkWriteDescriptorSet writes[16];
        VkDescriptorBufferInfo infos[16];
        for (uint32_t k = 0; k < key.n; ++k) {
            infos[k] = VkDescriptorBufferInfo{key.buffer[k], 0, key.range[k]};
            writes[k] = VkWriteDescriptorSet{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
            writes[k].dstSet = set; writes[k].dstBinding = layout->entries[layout->cb_index[k]].binding;
            writes[k].descriptorCount = 1; writes[k].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC; writes[k].pBufferInfo = &infos[k];
        }
        vk.vkUpdateDescriptorSets(gpu.device, key.n, writes, 0, nullptr);
        cb_sets.emplace(key, made);
        for (uint32_t k = 0; k < key.n; ++k) {
            bool seen = false;
            for (uint32_t j = 0; j < k; ++j) seen = seen || key.buffer[j] == key.buffer[k];
            if (!seen) cb_by_buffer[key.buffer[k]].push_back(key);
        }
        ++cb_stat_new;
    }
    vk.vkCmdBindDescriptorSets(cmd_, point, layout->layout, 1, 1, &set, key.n, offset);
    bound.layout = layout; bound.set = set; bound.key = key; memcpy(bound.offset, offset, 4 * key.n);
}

Shader* Context::shader_for_views(Stage st) {
    Shader* base = shader_[st];
    if (!base || !base->has_texel_bindings) return base;
    std::vector<texel::Slot> slots;
    for (const auto& b : base->bindings) {
        View* view = nullptr;
        if (b.type == VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER && b.slot < MAX_SRV) view = stage_[st].srv[b.slot];
        if (b.type == VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER && b.slot < MAX_UAV) view = (st == CS ? uav_ : uav_gfx_)[b.slot];
        if (!view || !view->ssbo_texel_count) continue;
        // Raw buffer declarations compiled to an R32_UINT texel fetch use the bits verbatim.
        uint32_t format_id = view->texel_format_id();
        uint32_t bias = uint32_t(view->storage_bias());
        VkDeviceSize step = view->storage_page_bytes();
        uint32_t page = step < view->buffer_size ? uint32_t(step / format(format_id).bytes) : 0;
        slots.push_back({b.binding, format_id, bias, view->ssbo_texel_count, page});
    }
    Shader* variant = shader_texel_variant(base, slots);
    if (!variant) stop("RDVK_TEXEL_SPECIALIZE_FAILED shader=%s binding=%u dxgi=%u", base->name, slots.front().binding, slots.front().format);
    return variant;
}

Shader* shader_texel_variant(Shader* base, const std::vector<texel::Slot>& slots) {
    if (slots.empty()) return base;
    std::lock_guard lock(base->variant_mutex);
    for (auto& s : base->texel_variants) if (s->texel_slots == slots) return s.get();
    auto s = std::make_unique<Shader>(base->kind);
    s->texel_base = base;
    s->texel_slots = slots;
    if (!texel::specialize(base->spirv(), slots, s->override_words)) {
        diag(Diag::Shader, "specialize=%s binding=%u",base->name, slots.front().binding);
        return nullptr;
    }
    s->stage = base->stage; s->hash = base->hash; s->bindings = base->bindings;
    s->uniform = base->uniform; s->uniform_data = base->uniform_data;
    s->input_mask = base->input_mask; s->output_mask = base->output_mask; s->patch_vertices = base->patch_vertices;
    memcpy(s->name, base->name, sizeof(s->name));
    for (const auto& slot : slots) {
        for (size_t i = 0; i < s->bindings.size(); ++i) {
            auto& b = s->bindings[i];
            if (b.binding != slot.binding) continue;
            b.type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
            b.oversized = true;
            diag(Diag::Texel, "shader=%s slot=%c%u dxgi=%u elements=%u byte_bias=%u", base->name,
                b.space == 2 ? 't' : 'u', b.slot, slot.format, slot.count, slot.bias);
            if (slot.page_elements) {
                auto page_binding = b;
                for (uint32_t page = 1; page <= (slot.count - 1) / slot.page_elements; ++page) {
                    page_binding.binding = slot.page_binding(page);
                    page_binding.page = page;
                    s->bindings.push_back(page_binding);
                }
            }
            break;
        }
    }
    VkShaderModuleCreateInfo ci{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    ci.codeSize = s->override_words.size() * 4; ci.pCode = s->override_words.data();
    VkResult result = vk.vkCreateShaderModule(gpu.device, &ci, nullptr, &s->module);
    if (result != VK_SUCCESS) {
        diag(Diag::Shader,"texel_module=%s result=%d",base->name,int(result));
        diag_failure(Diag::VkError,"vkCreateShaderModule(texel)",int(result));
        return nullptr;
    }
    base->texel_variants.push_back(std::move(s));
    return base->texel_variants.back().get();
}

/* ------------------------------------------------------------------ draws */
void Context::maybe_split_submit() {
    // Called between operations outside rendering. Pending load-op clears stay on the
    // context for the next pass. Only present() acquires or touches a swapchain image.
    if (gpu.caps.split_submits && (passes - batch_start_passes_ + batch_dispatches_ >= 16 ||
                                  draws - batch_start_draws_ >= 160)) {
        submit_commands();
        ++frame_splits_;
    }
}

void Context::prepare_draw() {
    if (!in_pass_) maybe_split_submit();
    cmd_ = gpu.cmd();
    /* Shader resources reach their sampling layout before the pass (or split it). */
    for (uint32_t s = 0; s < 5; ++s) {
        if (!shader_[s]) continue;
        const StageBindings& sb = stage_[s];
        for (const Shader::BindingInfo& b : shader_[s]->bindings) {
            if (b.space != 2 || b.type != VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE || b.slot >= MAX_SRV) continue;
            View* v = sb.srv[b.slot];
            if (!v || !v->texture) continue;
            ui_read(v->texture);
            if (v->texture->holds_clear()) settle(v->texture);   /* ends an open pass */
            VkImageLayout want = srv_layout(v);
            if (srv_layout_matches(*v, want)) continue;
            if (in_pass_) {
                if (!gpu.caps.defer_attachment_transitions && dsv_ && dsv_->texture == v->texture && dsv_->read_only_depth) continue;
                static unsigned noted = 0;
                if (noted < 24 && ++noted)
                    log("RDVK_SPLIT_CAUSE stage=%u slot=%u tex=%p dxgi=%u %ux%u mips=%u layers=%u bind=0x%x layout=%d want=%d is_rt=%d is_ds=%d ps=%s",
                        s, b.slot, static_cast<void*>(v->texture), v->texture->dxgi, v->texture->width, v->texture->height, v->texture->mips,
                        v->texture->layers, v->texture->bind, int(v->texture->layout(v->range.baseMipLevel, v->range.baseArrayLayer)), int(want),
                        int(std::any_of(rtv_, rtv_ + rt_count_, [&](View* r) { return r && r->texture == v->texture; })),
                        int(dsv_ && dsv_->texture == v->texture), shader_[PS] ? shader_[PS]->name : "-");
                end_pass(PE_SPLIT);
                dirty_ |= D_ALL;
            }
            transition_view(v, want);
        }
        for (const Shader::BindingInfo& b : shader_[s]->bindings) {
            if (b.space != 3 || b.type != VK_DESCRIPTOR_TYPE_STORAGE_IMAGE || b.slot >= MAX_UAV) continue;
            View* v = uav_gfx_[b.slot];
            if (v) if (auto* chain = ui_chain(v->resource)) ui_fallback(chain,"graphics_uav");
            if (v && v->texture && v->texture->holds_clear()) settle(v->texture);
            if (!v || !v->texture || srv_layout_matches(*v, VK_IMAGE_LAYOUT_GENERAL)) continue;
            if (in_pass_) { end_pass(PE_SPLIT); dirty_ |= D_ALL; }
            transition_view(v, VK_IMAGE_LAYOUT_GENERAL);
        }
    }
    if (in_pass_ && pass_area_limited_) {
        VkRect2D vp;
        bool inside = viewport_rect(pass_area_.offset.x + pass_area_.extent.width + 0x10000u,
                                    pass_area_.offset.y + pass_area_.extent.height + 0x10000u, vp) &&
                      vp.offset.x >= pass_area_.offset.x && vp.offset.y >= pass_area_.offset.y &&
                      vp.offset.x + int64_t(vp.extent.width) <= pass_area_.offset.x + int64_t(pass_area_.extent.width) &&
                      vp.offset.y + int64_t(vp.extent.height) <= pass_area_.offset.y + int64_t(pass_area_.extent.height);
        if (!inside) { end_pass(PE_SPLIT); dirty_ |= D_ALL; }
    }
    if (!in_pass_) begin_pass();
    else barriers.flush(cmd_);

    ++prepared_draws_;
    uint32_t ssdo_scale[2] = {};
    if (shader_[PS] && (shader_[PS]->hash == 0x535b800e21eed30full || shader_[PS]->hash == 0xa448d9af5b6d18abull)) {
        View* depth = stage_[PS].srv[1];
        View* normal = stage_[PS].srv[0];
        Texture* rt = rt_count_ && rtv_[0] ? rtv_[0]->texture : nullptr;
        Texture* src = depth ? depth->texture : nullptr;
        if (src && rt && normal && normal->texture && normal->texture->width == src->width && normal->texture->height == src->height &&
            rt->width == (src->width+1)/2 && rt->height == (src->height+1)/2 &&
            viewport_.TopLeftX == 0 && viewport_.TopLeftY == 0 && viewport_.Width == rt->width && viewport_.Height == rt->height) {
            float ratio[] = {float(src->width)/rt->width, float(src->height)/rt->height};
            memcpy(ssdo_scale, ratio, sizeof ratio);
            static unsigned logged = 0;
            if (logged++ < 4) log("RDVK_SSDO_HALF source=%ux%u output=%ux%u ratio=%g,%g",src->width,src->height,rt->width,rt->height,ratio[0],ratio[1]);
        }
    }
    if (memcmp(draw_key_.ssdo_scale, ssdo_scale, sizeof ssdo_scale)) dirty_ |= D_PIPELINE;
    const bool rebuild = dirty_ & (D_PIPELINE | D_TOPOLOGY);
    uint32_t klass = 2, points = 0;
    if (rebuild || !gpu.statecache) draw_topology_ = vk_topology(topology_, &klass, &points);
    VkPrimitiveTopology topology = draw_topology_;
    Shader** graphics = graphics_stages_;
    // Shader specialization depends on the shader and texel views, independent of
    // blend state, input layout and primitive topology.
    if ((dirty_ & D_LAYOUT) || !graphics_layout_ || (!gpu.statecache && rebuild))
        for (unsigned s = 0; s < 5; ++s) graphics[s] = shader_for_views(Stage(s));
    if ((dirty_ & D_LAYOUT) || !graphics_layout_) { graphics_layout_ = layout_for(graphics, 5, false); dirty_ &= ~D_LAYOUT; }
    const PipelineLayout* layout = graphics_layout_;
    GraphicsKey& key = draw_key_;
    if (rebuild) {
        ++keys_rebuilt_;
        key = GraphicsKey{};
        memcpy(key.ssdo_scale, ssdo_scale, sizeof ssdo_scale);
        for (int i = 0; i < 5; ++i) key.shader[i] = graphics[i];
        key.input = layout_ ? layout_->key : 0;
        key.blend = blend_ ? blend_->key : 0;
        key.color_count = rt_count_;
        for (uint32_t i = 0; i < rt_count_; ++i) key.color[i] = rtv_[i] ? rtv_[i]->format : VK_FORMAT_UNDEFINED;
        key.depth = dsv_ ? dsv_->format : VK_FORMAT_UNDEFINED;
        key.stencil = dsv_ && (dsv_->texture->aspect & VK_IMAGE_ASPECT_STENCIL_BIT);
        key.samples = rt_count_ && rtv_[0] ? rtv_[0]->texture->samples : dsv_ ? dsv_->texture->samples : 1;
        key.topology_class = shader_[HS] ? 3 : klass;
        key.patch_points = points;
        key.sample_mask = sample_mask_;
        key.depth_clamp = 1;
        key.depth_clip = raster_ ? raster_->desc.DepthClipEnable : 1;
    }
    if (rebuild || retry_pipeline_) {
        /* Async compile only for scene/shadow draws (the pass has a depth attachment). Full-screen,
         * post, UI and the backbuffer have no depth: skipping those flashes. An open occlusion query
         * reads the draw back, so it stays on the render thread. Stream-out is not implemented. */
        bool defer = dsv_ != nullptr && active_queries_.empty();
        bool deferred = false;
        VkPipeline pipeline = graphics_pipeline(key, layout, layout_, blend_, nullptr, defer, &deferred);
        retry_pipeline_ = deferred && gpu.statecache;
        if (deferred) {
            // Retry the lookup on the next draw, reusing the key until a key input changes.
            if (gpu.statecache) dirty_ &= ~D_PIPELINE;
            bound_pipeline_ = VK_NULL_HANDLE;
        } else {
            if (pipeline != bound_pipeline_) {
                if (pipeline) vk.vkCmdBindPipeline(cmd_, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
                bound_pipeline_ = pipeline;
                if (pipeline) {
                    uint32_t samples = key.samples;
                    vk.vkCmdPushConstants(cmd_, layout->layout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, 4, &samples);
                }
            }
            dirty_ &= ~D_PIPELINE;
        }
    }
    if (dirty_ & D_TOPOLOGY) {
        if (dyn.topology != topology) { vk.vkCmdSetPrimitiveTopology(cmd_, topology); dyn.topology = topology; }
        dirty_ &= ~D_TOPOLOGY;
    }
    if (dirty_ & D_VIEWPORT) {
        VkViewport vp{viewport_.TopLeftX, viewport_.TopLeftY + viewport_.Height, viewport_.Width, -viewport_.Height,
                      std::clamp(viewport_.MinDepth, 0.0f, 1.0f), std::clamp(viewport_.MaxDepth, 0.0f, 1.0f)};
        if (!viewport_set_ || viewport_.Width <= 0) {
            uint32_t w = rt_count_ && rtv_[0] ? rtv_[0]->width : dsv_ ? dsv_->width : 1;
            uint32_t h = rt_count_ && rtv_[0] ? rtv_[0]->height : dsv_ ? dsv_->height : 1;
            vp = VkViewport{0, float(h), float(w), -float(h), 0, 1};
        }
        if (!dyn.viewport_valid || memcmp(&vp, &dyn.viewport, sizeof(vp))) { vk.vkCmdSetViewportWithCount(cmd_, 1, &vp); dyn.viewport = vp; dyn.viewport_valid = true; }
        dirty_ &= ~D_VIEWPORT;
    }
    if (dirty_ & D_SCISSOR) {
        VkRect2D sc;
        if (raster_ && raster_->desc.ScissorEnable && scissor_set_) {
            int32_t x = std::max(0, scissor_.left), y = std::max(0, scissor_.top);
            sc = VkRect2D{{x, y}, {uint32_t(std::max(0, scissor_.right - x)), uint32_t(std::max(0, scissor_.bottom - y))}};
        } else sc = VkRect2D{{0, 0}, {16384, 16384}};
        if (rdvk_guards().scissorclamp) sc = clamped_scissor(sc, pass_area_);
        if (!dyn.scissor_valid || memcmp(&sc, &dyn.scissor, sizeof(sc))) { vk.vkCmdSetScissorWithCount(cmd_, 1, &sc); dyn.scissor = sc; dyn.scissor_valid = true; }
        dirty_ &= ~D_SCISSOR;
    }
    if (dirty_ & D_RASTER) {
        const d3d::RASTERIZER_DESC* r = raster_ ? &raster_->desc : nullptr;
        VkCullModeFlags cull = !r ? VK_CULL_MODE_BACK_BIT : r->CullMode == 1 ? VK_CULL_MODE_NONE : r->CullMode == 2 ? VK_CULL_MODE_FRONT_BIT : VK_CULL_MODE_BACK_BIT;
        VkFrontFace front = r && r->FrontCounterClockwise ? VK_FRONT_FACE_COUNTER_CLOCKWISE : VK_FRONT_FACE_CLOCKWISE;
        if (cull != dyn.cull) { vk.vkCmdSetCullMode(cmd_, cull); dyn.cull = cull; }
        if (front != dyn.front) { vk.vkCmdSetFrontFace(cmd_, front); dyn.front = front; }
        float bias[3] = {r ? float(r->DepthBias) : 0.0f, r ? r->DepthBiasClamp : 0.0f, r ? r->SlopeScaledDepthBias : 0.0f};
        if (bias[1] != 0.0f && !gpu.caps.depth_bias_clamp) {
            /* depthBiasClamp is an optional feature (external-theories T02 h): unclamped bias. */
            if (first_time("depth_bias_clamp")) log("RDVK_FALLBACK depthBiasClamp unsupported: DepthBiasClamp %g ignored", double(bias[1]));
            bias[1] = 0.0f;
        }
        VkBool32 enable = bias[0] != 0.0f || bias[2] != 0.0f;
        if (enable != dyn.bias_enable) { vk.vkCmdSetDepthBiasEnable(cmd_, enable); dyn.bias_enable = enable; }
        if (memcmp(bias, dyn.bias, sizeof(bias))) { vk.vkCmdSetDepthBias(cmd_, bias[0], bias[1], bias[2]); memcpy(dyn.bias, bias, sizeof(bias)); }
        dirty_ &= ~D_RASTER;
    }
    if (dirty_ & D_DEPTH) {
        d3d::DEPTH_STENCIL_DESC def{1, 1, 2, 0, 0xFF, 0xFF, {}, {1, 1, 1, 8}, {1, 1, 1, 8}};
        const d3d::DEPTH_STENCIL_DESC& d = depth_ ? depth_->desc : def;
        VkBool32 test = dsv_ ? d.DepthEnable : VK_FALSE;
        VkBool32 write = dsv_ && d.DepthEnable && d.DepthWriteMask && !dsv_->read_only_depth;
        VkCompareOp op = compare_of(d.DepthFunc);
        VkBool32 stencil = dsv_ && d.StencilEnable && (dsv_->texture->aspect & VK_IMAGE_ASPECT_STENCIL_BIT);
        static const int debug_flags = atoi(property("debug.fp.rdvk_debug").c_str());
        if (debug_flags & 1) stencil = VK_FALSE;   /* diagnostics: debug.fp.rdvk_debug=1, no stencil test */
        if (test != dyn.depth_test) { vk.vkCmdSetDepthTestEnable(cmd_, test); dyn.depth_test = test; }
        if (write != dyn.depth_write) { vk.vkCmdSetDepthWriteEnable(cmd_, write); dyn.depth_write = write; }
        if (op != dyn.depth_op) { vk.vkCmdSetDepthCompareOp(cmd_, op); dyn.depth_op = op; }
        if (stencil != dyn.stencil_test) { vk.vkCmdSetStencilTestEnable(cmd_, stencil); dyn.stencil_test = stencil; }
        uint32_t hash = d.FrontFace.StencilFailOp | d.FrontFace.StencilDepthFailOp << 4 | d.FrontFace.StencilPassOp << 8 | d.FrontFace.StencilFunc << 12 |
                        d.BackFace.StencilFailOp << 16 | d.BackFace.StencilDepthFailOp << 20 | d.BackFace.StencilPassOp << 24 | d.BackFace.StencilFunc << 28;
        uint32_t stencil_write = dsv_ && dsv_->texture->ui_attachment && dsv_->read_only_stencil ? 0 : d.StencilWriteMask;
        uint32_t masks = d.StencilReadMask | stencil_write << 8;
        if (hash != dyn.stencil_hash || masks != (dyn.stencil_ref >> 8 & 0xFFFF) || stencil_ref_ != (dyn.stencil_ref & 0xFF)) {
            vk.vkCmdSetStencilOp(cmd_, VK_STENCIL_FACE_FRONT_BIT, stencil_op(d.FrontFace.StencilFailOp), stencil_op(d.FrontFace.StencilPassOp),
                                 stencil_op(d.FrontFace.StencilDepthFailOp), compare_of(d.FrontFace.StencilFunc));
            vk.vkCmdSetStencilOp(cmd_, VK_STENCIL_FACE_BACK_BIT, stencil_op(d.BackFace.StencilFailOp), stencil_op(d.BackFace.StencilPassOp),
                                 stencil_op(d.BackFace.StencilDepthFailOp), compare_of(d.BackFace.StencilFunc));
            vk.vkCmdSetStencilCompareMask(cmd_, VK_STENCIL_FACE_FRONT_AND_BACK, d.StencilReadMask);
            vk.vkCmdSetStencilWriteMask(cmd_, VK_STENCIL_FACE_FRONT_AND_BACK, stencil_write);
            vk.vkCmdSetStencilReference(cmd_, VK_STENCIL_FACE_FRONT_AND_BACK, stencil_ref_ & 0xFF);
            dyn.stencil_hash = hash; dyn.stencil_ref = (stencil_ref_ & 0xFF) | masks << 8;
        }
        dirty_ &= ~D_DEPTH;
    }
    if (dirty_ & D_BLEND) {
        if (memcmp(blend_factor_, dyn.blend, 16)) { vk.vkCmdSetBlendConstants(cmd_, blend_factor_); memcpy(dyn.blend, blend_factor_, 16); }
        dirty_ &= ~D_BLEND;
    }
    if (dirty_ & D_VB) {
        VkBuffer buffers[MAX_VB]; VkDeviceSize offsets[MAX_VB], strides[MAX_VB];
        uint32_t count = 0;
        for (uint32_t i = 0; i < MAX_VB; ++i) if (vb_[i].buffer) count = i + 1;
        if (layout_) for (const auto& b : layout_->bindings) count = std::max(count, b.binding + 1);
        count = std::min(count, MAX_VB);
        for (uint32_t i = 0; i < count; ++i) {
            if (Buffer* b = vb_[i].buffer) { buffers[i] = b->buffer; offsets[i] = b->offset + vb_[i].offset; strides[i] = vb_[i].stride; use(b); }
            else { buffers[i] = dummy_buffer; offsets[i] = 0; strides[i] = 0; }
        }
        if (count) vk.vkCmdBindVertexBuffers2(cmd_, 0, count, buffers, offsets, nullptr, strides);
        dirty_ &= ~D_VB;
    }
    if (dirty_ & D_IB) {
        if (ib_) { vk.vkCmdBindIndexBuffer(cmd_, ib_->buffer, ib_->offset + ib_offset_, ib_format_ == 42 ? VK_INDEX_TYPE_UINT32 : VK_INDEX_TYPE_UINT16); use(ib_); }
        dirty_ &= ~D_IB;
    }
    bind_descriptors(VK_PIPELINE_BIND_POINT_GRAPHICS, layout, graphics, 5);
    dirty_ &= ~D_DESCRIPTORS;
}

void Context::note_big_draw(const char* kind, uint32_t count, uint32_t instances, uint32_t first) {
    static unsigned noted = 0;
    if (noted >= 48) return;
    ++noted;
    const VertexBinding& v0 = vb_[0];
    log("RDVK_BIG_DRAW pass=%llu %s count=%u inst=%u first=%u topo=%u vs=%s ps=%s vp=%.0f,%.0f %.0fx%.0f sc_on=%d sc=%d,%d,%d,%d "
        "depth=%d write=%u func=%u stencil=%d cull=%u bias=%d vb0=%p+%u/%u layout=%p",
        (unsigned long long)passes, kind, count, instances, first, topology_, shader_[VS] ? shader_[VS]->name : "-",
        shader_[PS] ? shader_[PS]->name : "-", double(viewport_.TopLeftX), double(viewport_.TopLeftY), double(viewport_.Width),
        double(viewport_.Height), int(raster_ && raster_->desc.ScissorEnable), scissor_.left, scissor_.top, scissor_.right,
        scissor_.bottom, depth_ ? int(depth_->desc.DepthEnable) : -1, depth_ ? depth_->desc.DepthWriteMask : 0u,
        depth_ ? depth_->desc.DepthFunc : 0u, depth_ ? int(depth_->desc.StencilEnable) : -1, raster_ ? raster_->desc.CullMode : 0u,
        raster_ ? raster_->desc.DepthBias : 0, static_cast<void*>(v0.buffer), v0.offset, v0.stride, static_cast<void*>(layout_));
}

inline void Context::record_draw(const char* kind) {
    // VS/PS changes and new graphics passes invalidate the published breadcrumb.
    if (last_diag_draw_ != kind) {
        diag_draw(shader_[VS]->hash, shader_[PS] ? shader_[PS]->hash : 0, passes, kind);
        last_diag_draw_ = kind;
    }
    ++draws;
}

void Context::draw(uint32_t count, uint32_t first, uint32_t instances, uint32_t first_instance) {
    if (!count || !instances || !shader_[VS]) return;
    if (skip_draw()) return;
    if (fp_skip_draw()) { if (tracing) trace_draw("draw", count, instances, true); return; }
    with_ui_draw("draw",[&](auto emit) __attribute__((noinline)) {
        prepare_draw();
        if (tracing) trace_draw("draw", count, instances, false);
        if (pass_big_) note_big_draw("draw", count, instances, first);
        if (bound_pipeline_) { vk.vkCmdDraw(cmd_, count, instances, first, first_instance); ++pass_vk_draws_; emit(); }
        record_draw("draw");
        if (fp_lowres_) fp_finish_lowres();
    });
}

void Context::sample_indices(uint32_t count, uint32_t first, int32_t base) {
    if (!layout_ || !ib_->mapped || !ib_->dynamic || ib_->map_open ||
        (ib_->desc.BindFlags & d3d::BIND_UNORDERED_ACCESS) ||
        std::max(ib_->last_write,ib_->queued_write) > gpu.proven()) return;
    unsigned width = ib_format_ == 57 ? 2 : ib_format_ == 42 ? 4 : 0;
    uint64_t begin = ib_offset_ + uint64_t(first)*width;
    if (!width || begin + uint64_t(count)*width > ib_->desc.ByteWidth) return;
    for (unsigned sample : {0u, count/2, count-1}) {
        uint32_t index = 0;
        memcpy(&index,ib_->mapped+begin+uint64_t(sample)*width,width);
        if ((topology_==3 || topology_==5) && index==(width==2 ? 0xffffu : UINT32_MAX)) continue;
        int64_t vertex = int64_t(index)+base;
        for (const auto& binding : layout_->bindings) {
            if (binding.instanced || binding.binding>=MAX_VB) continue;
            const auto& vb = vb_[binding.binding];
            if (!vb.buffer || !vb.stride) continue;
            // Each consumed attribute must fit, including a partial final stride.
            for (const auto& attr : layout_->attributes) {
                if (attr.binding!=binding.binding) continue;
                uint64_t start = uint64_t(vb.offset)+attr.offset;
                if (vertex>=0 && start <= vb.buffer->desc.ByteWidth &&
                    format(attr.format_dxgi).bytes <= vb.buffer->desc.ByteWidth-start &&
                    uint64_t(vertex) <= (vb.buffer->desc.ByteWidth-start-format(attr.format_dxgi).bytes)/vb.stride) continue;
                diag(Diag::IndexRange, "sample=%u index=%u base=%d binding=%u vb_bytes=%u stride=%u vs=%s",
                    sample,index,base,binding.binding,vb.buffer->desc.ByteWidth,vb.stride,shader_[VS]->name);
                return;
            }
        }
    }
}

void Context::draw_indexed(uint32_t count, uint32_t first, int32_t base, uint32_t instances, uint32_t first_instance, bool instanced) {
    if (!count || !instances || !shader_[VS] || !ib_) return;
    if (skip_draw()) return;
    if (fp_skip_draw()) { if (tracing) trace_draw("indexed", count, instances, true); return; }
    with_ui_draw("indexed",[&](auto emit) __attribute__((noinline)) {
        if ((diag_indexed_draws_++ & 4095) == 0) sample_indices(count, first, base);
        Buffer* reduced = geometry::drawing.load(std::memory_order_relaxed) ? geometry::draw(count, first, base, instanced) : nullptr;
        prepare_draw();
        if (tracing) trace_draw("indexed", count, instances, false);
        if (pass_big_) note_big_draw("indexed", count, instances, first);
        if (bound_pipeline_) {
            if (reduced) {
                vk.vkCmdBindIndexBuffer(cmd_, reduced->buffer, reduced->offset, VK_INDEX_TYPE_UINT32);
                use(reduced);
                first = 0;
                dirty_ |= D_IB;
            }
            vk.vkCmdDrawIndexed(cmd_, count, instances, first, base, first_instance);
            ++pass_vk_draws_;
            emit();
        }
        if (tracing) capture_after_draw();
        record_draw("indexed");
        if (fp_lowres_) fp_finish_lowres();
    });
}

void Context::draw_indirect(Buffer* args, uint32_t offset, bool indexed) {
    if (!args || !args->buffer || !shader_[VS] || (indexed && !ib_)) return;
    if (skip_draw()) return;
    with_ui_draw("indirect",[&](auto emit) __attribute__((noinline)) {
        prepare_draw();
        if (tracing) trace_draw(indexed ? "indexed-indirect" : "indirect", 0, 0, false);
        if (pass_big_) note_big_draw(indexed ? "indexed-indirect" : "indirect", 0, 0, offset);
        if (bound_pipeline_) {
            ++pass_vk_draws_;
            if (indexed) vk.vkCmdDrawIndexedIndirect(cmd_, args->buffer, args->offset + offset, 1, 20);
            else vk.vkCmdDrawIndirect(cmd_, args->buffer, args->offset + offset, 1, 16);
            emit();
        }
        use(args);
        record_draw("indirect");
    });
}

void Context::run_dispatch(uint32_t x, uint32_t y, uint32_t z, Buffer* indirect, uint32_t indirect_offset) {
    Shader* cs = shader_for_views(CS);
    if (!cs || !x || !y || !z) return;
    if (!indirect) fp_clamp_dispatch(x, y);
    diag_pass("compute");
    end_pass(PE_DISPATCH);
    maybe_split_submit();
    cmd_ = gpu.cmd();
    const StageBindings& sb = stage_[CS];
    for (const Shader::BindingInfo& b : cs->bindings) {
        if (b.space == 2 && b.type == VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE && b.slot < MAX_SRV && sb.srv[b.slot] && sb.srv[b.slot]->texture) {
            ui_read(sb.srv[b.slot]->texture);
            settle(sb.srv[b.slot]->texture);
            transition_view(sb.srv[b.slot], srv_layout(sb.srv[b.slot]));
        }
        if (b.space == 3 && b.type == VK_DESCRIPTOR_TYPE_STORAGE_IMAGE && b.slot < MAX_UAV && uav_[b.slot] && uav_[b.slot]->texture) {
            if (auto* chain = ui_chain(uav_[b.slot]->resource)) ui_fallback(chain,"compute_uav");
            settle(uav_[b.slot]->texture);
            transition_view(uav_[b.slot], VK_IMAGE_LAYOUT_GENERAL);
        }
    }
    barriers.flush(cmd_);
    const Shader* shaders[1] = {cs};
    const PipelineLayout* layout = layout_for(shaders, 1, true);
    VkPipeline pipeline = compute_pipeline(cs, layout);
    if (!pipeline) return;
    vk.vkCmdBindPipeline(cmd_, VK_PIPELINE_BIND_POINT_COMPUTE, pipeline);
    bind_descriptors(VK_PIPELINE_BIND_POINT_COMPUTE, layout, shaders, 1);
    uint32_t q0 = gpu.gputime ? gpu.timestamp(cmd_) : UINT32_MAX;
    if (indirect) { vk.vkCmdDispatchIndirect(cmd_, indirect->buffer, indirect->offset + indirect_offset); use(indirect); }
    else if (cs->hash == 0x2288b5fdd3cc0304ull) {
        /* debug.prey.rdvk_tile_rows=N (0 = one dispatch). Y stripes of N group rows. The DXBC path
         * emits BuiltInWorkgroupId, which includes the vkCmdDispatchBase origin. */
        static const uint32_t tile_rows = [] {
            std::string v = property("debug.prey.rdvk_tile_rows");
            int n = v.empty() ? 0 : atoi(v.c_str());
            return n > 0 ? uint32_t(n) : 0u;
        }();
        static const bool tile_flush = property("debug.prey.rdvk_tile_flush") == "1";
        const bool stripe = tile_rows > 0 && gpu.caps.dispatch_base && vk.vkCmdDispatchBase;
        if (tile_rows > 0) {
            static bool logged = false;
            if (!logged) {
                logged = true;
                uint32_t stripes = stripe ? (y + tile_rows - 1) / tile_rows : 1u;
                log("RDVK_TILE_STRIPES hash=2288b5fdd3cc0304 total_y=%u rows=%u stripes=%u dispatch_base=%d",
                    y, tile_rows, stripes, int(stripe));
                if (tile_flush)
                    log("RDVK_TILE_FLUSH skipped: Gpu::submit ends the frame, writes the completion marker and retires stream/staging; a stripe is not a frame boundary");
            }
        }
        if (stripe) {
            for (uint32_t y0 = 0; y0 < y; y0 += tile_rows) {
                uint32_t rows = std::min(tile_rows, y - y0);
                vk.vkCmdDispatchBase(cmd_, 0, y0, 0, x, rows, z);
            }
        } else vk.vkCmdDispatch(cmd_, x, y, z);
    } else vk.vkCmdDispatch(cmd_, x, y, z);
    ++batch_dispatches_;
    rdvk_diag_dispatch();
    if (q0 != UINT32_MAX) {
        char label[72];
        snprintf(label, sizeof label, "dispatch %ux%ux%u cs=%s", x, y, z, cs->name);
        uint64_t key = 1469598103934665603ull;
        for (const char* p = cs->name; *p; ++p) key = (key ^ uint8_t(*p)) * 1099511628211ull;
        gpu.timing_note(q0, gpu.timestamp(cmd_), key ^ 0xD15Aull, label, 0);
    }
    /* D3D11 orders every dispatch before later reads and writes of its outputs. */
    VkMemoryBarrier mem{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
    mem.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
    mem.dstAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT | VK_ACCESS_INDIRECT_COMMAND_READ_BIT |
                        VK_ACCESS_VERTEX_ATTRIBUTE_READ_BIT | VK_ACCESS_INDEX_READ_BIT | VK_ACCESS_TRANSFER_READ_BIT;
    vk.vkCmdPipelineBarrier(cmd_, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 1, &mem, 0, nullptr, 0, nullptr);
    /* Graphics state is unaffected, but descriptors pushed for compute replaced the graphics ones. */
    pushed_layout = nullptr;
    dirty_ |= D_DESCRIPTORS;
}

/* ------------------------------------------------------------------ buffers and maps */
/* A dynamic buffer of more than 1 MiB (the engine's user vertex/index buffers: 40 MiB, discarded
 * when they wrap) gets an allocation of its own for every DISCARD instead of a stream chunk of that
 * size; the old one is freed once the GPU used it. */
void Context::backing_changed(Buffer* b) {
    ++b->backing_generation;
    changed_spaces |= buffer_spaces;
    dirty_ |= D_DESCRIPTORS | D_VB | D_IB;
    // Texel-specialized shaders encode the storage offset bias and page length.
    if (gpu.statecache && (b->desc.BindFlags & (d3d::BIND_SHADER_RESOURCE | d3d::BIND_UNORDERED_ACCESS)))
        dirty_ |= D_LAYOUT | D_PIPELINE;
}

bool Context::discard_home(Buffer* b) {
    VkBufferCreateInfo info{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    info.size = (b->desc.ByteWidth + 15) & ~VkDeviceSize(15);
    info.usage = gpu.stream.usage();
    VkBuffer home = VK_NULL_HANDLE;
    if (vk.vkCreateBuffer(gpu.device, &info, nullptr, &home) != VK_SUCCESS) return false;
    VkMemoryRequirements req;
    vk.vkGetBufferMemoryRequirements(gpu.device, home, &req);
    Allocation memory = gpu.memory.allocate(req, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, 0);
    if (!memory.memory || !memory.mapped || vk.vkBindBufferMemory(gpu.device, home, memory.memory, memory.offset) != VK_SUCCESS) {
        vk.vkDestroyBuffer(gpu.device, home, nullptr);
        if (memory.memory) gpu.memory.release(memory);
        return false;
    }
    gpu.stream.release(b->chunk, gpu.serial());
    release_home(b);
    b->home = home; b->home_memory = memory;
    b->buffer = home; b->offset = 0; b->mapped = memory.mapped; b->chunk = -1;
    ++b->discards;
    backing_changed(b);
    return true;
}

uint8_t* Context::discard(Buffer* b, uint32_t bytes) {
    b->last_write = 0;  // A DISCARD replaces the backing targeted by any pending staged update.
    if (b->desc.ByteWidth > (1u << 20) && discard_home(b)) return b->mapped;
    Slice s = gpu.stream.allocate((std::max<uint32_t>(bytes, b->desc.ByteWidth) + 15) & ~uint32_t(15), 0, true);
    gpu.stream.release(b->chunk, gpu.serial());
    if (b->home) release_home(b);
    ++b->discards;
    b->buffer = s.buffer; b->offset = s.offset; b->mapped = s.data; b->chunk = s.chunk;
    backing_changed(b);
    return s.data;
}

/* Dynamic buffers whose contents outlived their stream chunk (mapped once, drawn for many frames)
 * keep the whole 8 MiB chunk from being reused.  Their contents move to an allocation of their own
 * (exact size, host visible) until the next DISCARD gives them a stream slice again; the chunk is
 * free once the frames recorded so far completed.  Runs at present, on the render thread. */
void Context::compact_stream() {
    std::vector<int32_t> pinned;
    gpu.stream.pinned(gpu.completed(), pinned);
    if (pinned.empty()) return;
    std::sort(pinned.begin(), pinned.end());
    uint32_t moved = 0;
    uint64_t bytes = 0;
    VkBufferUsageFlags usage = gpu.stream.usage();
    for_each_dynamic_buffer([&](Buffer* b) {
        if (b->chunk < 0 || !std::binary_search(pinned.begin(), pinned.end(), b->chunk)) return;
        if (b->map_open) {
            ++gpu.sync.compact_open;
            if (gpu.fix_compact) return;
        }
        if (b->last_write > gpu.proven()) return;
        VkBufferCreateInfo info{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        info.size = (b->desc.ByteWidth + 15) & ~VkDeviceSize(15);
        info.usage = usage;
        VkBuffer home = VK_NULL_HANDLE;
        if (vk.vkCreateBuffer(gpu.device, &info, nullptr, &home) != VK_SUCCESS) return;
        VkMemoryRequirements req;
        vk.vkGetBufferMemoryRequirements(gpu.device, home, &req);
        Allocation memory = gpu.memory.allocate(req, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, 0);
        if (!memory.memory || !memory.mapped || vk.vkBindBufferMemory(gpu.device, home, memory.memory, memory.offset) != VK_SUCCESS) {
            vk.vkDestroyBuffer(gpu.device, home, nullptr);
            if (memory.memory) gpu.memory.release(memory);
            return;
        }
        memcpy(memory.mapped, b->mapped, b->desc.ByteWidth);   /* Allocation::mapped already points at the allocation */
        gpu.stream.release(b->chunk, gpu.serial());
        b->home = home; b->home_memory = memory;
        b->buffer = home; b->offset = 0; b->mapped = memory.mapped; b->chunk = -1;
        backing_changed(b);
        ++moved; bytes += info.size;
    });
    home_buffers_ += moved;
    home_bytes_ += bytes;
}

namespace {
uint64_t map_now_ns() { timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return uint64_t(t.tv_sec) * 1000000000ull + uint64_t(t.tv_nsec); }
constexpr uint32_t MAP_FLAG_DO_NOT_WAIT = 0x100000;
constexpr uint32_t DXGI_ERROR_WAS_STILL_DRAWING = 0x887A000Au;

/* debug.prey.rdvk_mapwritewait, read once. Default off: MAP_WRITE on staging does not wait. */
bool map_write_waits() {
    static const bool on = a8xx_map_wait("debug.prey.rdvk_mapwritewait") != 0;
    return on;
}

/* MAP_WRITE that would return while the GPU still owns the staging resource. Logged either way. */
void note_map_write_skip(Resource* r) {
    if (!map_write_waits()) ++gpu.sync.stage_skip;
    uint64_t completed = gpu.completed();
    if (r->last_use <= completed) return;
    static uint64_t n = 0;
    ++n;
    if (n <= 5 || n % 1000 == 0)
        log("RDVK_MAP_WRITE_SKIP n=%llu last_use=%llu completed=%llu",
            (unsigned long long)n, (unsigned long long)r->last_use, (unsigned long long)completed);
}
}

/* Map of a staging resource for reading.  D3D11_MAP_FLAG_DO_NOT_WAIT: if the GPU has not finished
 * with it, answer DXGI_ERROR_WAS_STILL_DRAWING instead of waiting (the commands that use it are
 * submitted, so a later call sees it complete).  Without the flag the CPU waits, as in D3D11. */
bool Context::staging_busy(Resource* r, uint32_t flags) {
    if (!(flags & MAP_FLAG_DO_NOT_WAIT) || property_flag_wait()) return false;
    if (r->last_use >= gpu.serial()) flush();
    gpu.poll();
    if (gpu.completed() >= r->last_use) return false;
    ++gpu.sync.map_busy;
    return true;
}

bool Context::property_flag_wait() {
    static int wait = -1;
    if (wait < 0) wait = a8xx_map_wait("debug.prey.rdvk_mapwait");
    return wait == 1;
}

void Context::timed_wait_for(Resource* r, uint32_t type, uint32_t flags) {
    const bool busy = r->last_use > gpu.completed();
    const uint64_t t0 = map_now_ns(), behind = gpu.serial() - r->last_use;
    wait_for(r);
    const uint64_t dt = map_now_ns() - t0;
    if (!busy) return;
    ++gpu.sync.map_waits; gpu.sync.map_wait_ns += dt;
    static int logged = 0;
    if (logged < 24 && dt > 200000) {
        ++logged;
        if (r->kind == Kind::Buffer) {
            auto* b = static_cast<Buffer*>(r);
            log("RDVK_MAP_WAIT buffer bytes=%u type=%u flags=0x%x behind=%llu waited_ms=%.2f", b->desc.ByteWidth, type, flags,
                (unsigned long long)behind, double(dt) / 1e6);
        } else {
            auto* t = static_cast<Texture*>(r);
            log("RDVK_MAP_WAIT texture %ux%u dxgi=%u mips=%u layers=%u type=%u flags=0x%x behind=%llu waited_ms=%.2f", t->width, t->height,
                t->dxgi, t->mips, t->layers, type, flags, (unsigned long long)behind, double(dt) / 1e6);
        }
    }
}

uint32_t Context::map(Resource* r, uint32_t sub, uint32_t type, uint32_t flags, d3d::MAPPED_SUBRESOURCE* out) {
    if (ui_depth_chain(r)) { if (type == 1) ui_read(r); else ui_write(r); }
    if (auto* chain = ui_chain(r)) if (chain->ui_active) ui_fallback(chain,"cpu_update_or_map");
    // Only staged CPU updates set last_write. DISCARD on a dynamic buffer gets fresh storage.
    if (r->last_write && !(r->kind == Kind::Buffer && static_cast<Buffer*>(r)->dynamic && type == d3d::MAP_WRITE_DISCARD)) {
        if (r->last_write == gpu.serial()) flush();
        bool blocking = !(flags & MAP_FLAG_DO_NOT_WAIT) || property_flag_wait();
        if (!gpu.staged_write_ready(r->last_write, blocking)) {
            ++gpu.sync.map_busy;
            return DXGI_ERROR_WAS_STILL_DRAWING;
        }
        r->last_write = 0;
    }
    if (r->kind == Kind::Buffer) {
        auto* b = static_cast<Buffer*>(r);
        if (b->dynamic) {
            if (type == d3d::MAP_WRITE_DISCARD) discard(b, b->desc.ByteWidth);
            else ++gpu.sync.dynamic_keep;
            b->map_open = true;
            if (b->geometry) geometry::mapped(b, type);
            out->pData = reinterpret_cast<uint64_t>(b->mapped);
            out->RowPitch = out->DepthPitch = b->desc.ByteWidth;
            return d3d::HR_S_OK;
        }
        if (b->staging) {
            /* D3D11 MAP_WRITE waits out the GPU. DISCARD and NO_OVERWRITE keep today's path. */
            if (type == d3d::MAP_WRITE) note_map_write_skip(b);
            if (type != d3d::MAP_WRITE || map_write_waits()) {
                if (staging_busy(b, flags)) return DXGI_ERROR_WAS_STILL_DRAWING;
                timed_wait_for(b, type, flags);
            }
            if (b->geometry) geometry::mapped(b, type);
            out->pData = reinterpret_cast<uint64_t>(b->mapped);
            out->RowPitch = out->DepthPitch = b->desc.ByteWidth;
            return d3d::HR_S_OK;
        }
        return d3d::HR_E_INVALIDARG;
    }
    auto* t = static_cast<Texture*>(r);
    if (sub >= t->mips * t->layers) return d3d::HR_E_INVALIDARG;
    if (t->readback && type == d3d::MAP_READ && sub == 0 && t->readback->issued) {
        ReadbackRing& ring = *t->readback;
        uint32_t index = ring.issued >= READBACK_RING ? ring.next : (ring.next + READBACK_RING - 1) % READBACK_RING;
        return map(ring.ring[index], 0, type, flags, out);
    }
    const Format& f = format(t->dxgi);
    uint32_t mip = sub % t->mips;
    if (t->usage == d3d::USAGE_STAGING) {
        /* MAP_WRITE_DISCARD still skips the wait. MAP_WRITE waits only when rdvk_mapwritewait=1. */
        if (type == d3d::MAP_WRITE) note_map_write_skip(t);
        if (type == d3d::MAP_WRITE ? map_write_waits() : type != d3d::MAP_WRITE_DISCARD) {
            if (staging_busy(t, flags)) return DXGI_ERROR_WAS_STILL_DRAWING;
            timed_wait_for(t, type, flags);
        }
        out->pData = reinterpret_cast<uint64_t>(t->linear_memory.mapped + t->sub_offset[sub]);
        out->RowPitch = t->sub_pitch[sub];
        out->DepthPitch = t->sub_pitch[sub] * row_count(f, t->sub_height(mip));
        return d3d::HR_S_OK;
    }
    if (t->usage == d3d::USAGE_DYNAMIC) {
        /* A dynamic texture: the CPU writes a stream slice, Unmap copies it into the image. */
        uint32_t pitch = row_bytes(f, t->sub_width(mip));
        VkDeviceSize bytes = VkDeviceSize(pitch) * row_count(f, t->sub_height(mip)) * t->sub_depth(mip);
        Slice s = gpu.stream.allocate(bytes, 16, true);
        if (t->sub_offset.size() != size_t(t->mips) * t->layers) { t->sub_offset.assign(size_t(t->mips) * t->layers, 0); t->sub_pitch.assign(size_t(t->mips) * t->layers, 0); }
        t->sub_offset[sub] = s.offset;
        t->sub_pitch[sub] = pitch;
        t->linear = s.buffer;
        t->linear_memory.mapped = s.data - s.offset;
        t->linear_memory.block = s.chunk;  /* the retained chunk */
        out->pData = reinterpret_cast<uint64_t>(s.data);
        out->RowPitch = pitch;
        out->DepthPitch = pitch * row_count(f, t->sub_height(mip));
        return d3d::HR_S_OK;
    }
    return d3d::HR_E_INVALIDARG;
}

namespace {
uint32_t mip_dim(uint32_t base, uint32_t mip) {
    if (!base) return 0;
    if (mip >= 31) return 1;
    uint32_t v = base >> mip;
    return v ? v : 1;
}

uint32_t block_lcm(uint32_t a, uint32_t b) {
    if (a <= 1) return b < 1 ? 1u : b;
    if (b <= 1) return a;
    uint32_t x = a, y = b;
    while (y) { uint32_t t = x % y; x = y; y = t; }
    return (a / x) * b;
}

/* BC (and any block > 1): offset is block-aligned, and the extent is block-aligned or lands on the
 * mip edge. An extent may stick out to the next block only when that end is the block-rounded mip edge. */
bool axis_inside(int32_t off, uint32_t ext, uint32_t mip, uint32_t block) {
    if (ext == 0) return true;
    if (off < 0) return false;
    uint64_t end = uint64_t(off) + ext;
    if (block <= 1) return end <= mip;
    if (uint32_t(off) % block != 0) return false;
    if (end <= mip) return (ext % block) == 0 || end == mip;
    uint32_t edge = (mip % block) == 0 ? mip : (mip / block + 1) * block;
    return uint64_t(off) < mip && end == edge;
}

struct MipBox { uint32_t w = 0, h = 0, d = 0, block = 1; bool on = false; };

MipBox mip_box(CopySpan side, uint32_t mip) {
    MipBox m{};
    if (!side.width || !side.height) return m;
    m.on = true;
    m.w = mip_dim(side.width, mip);
    m.h = mip_dim(side.height, mip);
    m.d = mip_dim(side.depth ? side.depth : 1u, mip);
    m.block = side.block ? side.block : 1u;
    return m;
}

bool side_inside(MipBox m, VkOffset3D off, VkExtent3D ext) {
    if (!m.on) return true;
    return axis_inside(off.x, ext.width, m.w, m.block) && axis_inside(off.y, ext.height, m.h, m.block) &&
           axis_inside(off.z, ext.depth, m.d, 1);
}

void log_copy_oob(const char* site, MipBox src, uint32_t src_mip, MipBox dst, uint32_t dst_mip, VkOffset3D off, VkExtent3D ext) {
    static std::atomic<uint32_t> seen{0};
    uint32_t n = seen.fetch_add(1, std::memory_order_relaxed) + 1;
    if (n <= 32)
        log("RDVK_COPY_OOB site=%s src=%ux%u mip=%u dst=%ux%u mip=%u off=%d,%d,%d ext=%ux%ux%u",
            site, src.on ? src.w : 0u, src.on ? src.h : 0u, src.on ? src_mip : 0u, dst.on ? dst.w : 0u, dst.on ? dst.h : 0u,
            dst.on ? dst_mip : 0u, off.x, off.y, off.z, ext.width, ext.height, ext.depth);
    else if (n % 1000u == 0)
        log("RDVK_COPY_OOB count=%u", n);
}

bool clamp_axis(int32_t& s, int32_t& d, uint32_t& ext, bool s_on, uint32_t s_mip, uint32_t s_block, bool d_on, uint32_t d_mip, uint32_t d_block) {
    if (!ext) return false;
    auto trim_neg = [&](int32_t& a, int32_t& b) {
        if (a >= 0) return;
        uint32_t n = uint32_t(-int64_t(a));
        if (n >= ext) { ext = 0; return; }
        int64_t nb = int64_t(b) + n;
        if (nb > 0x7fffffff) { ext = 0; return; }
        a = 0;
        b = int32_t(nb);
        ext -= n;
    };
    trim_neg(s, d);
    if (!ext) return false;
    trim_neg(d, s);
    if (!ext) return false;
    auto trim_end = [&](int32_t off, bool on, uint32_t mip) {
        if (!on || !ext) return;
        if (off < 0 || uint64_t(off) >= mip) { ext = 0; return; }
        if (uint64_t(off) + ext > mip) ext = uint32_t(mip - uint32_t(off));
    };
    trim_end(s, s_on, s_mip);
    if (!ext) return false;
    trim_end(d, d_on, d_mip);
    if (!ext) return false;
    uint32_t block = 1;
    if (s_on) block = block_lcm(block, s_block);
    if (d_on) block = block_lcm(block, d_block);
    if (block <= 1) return true;
    auto align_off = [&](int32_t& off, int32_t& other) {
        if (off < 0 || !ext) return;
        uint32_t rem = uint32_t(off) % block;
        if (!rem) return;
        uint32_t add = block - rem;
        if (add >= ext) { ext = 0; return; }
        int64_t no = int64_t(off) + add, nb = int64_t(other) + add;
        if (no > 0x7fffffff || nb > 0x7fffffff) { ext = 0; return; }
        off = int32_t(no);
        other = int32_t(nb);
        ext -= add;
    };
    align_off(s, d);
    align_off(d, s);
    if (!ext) return false;
    trim_end(s, s_on, s_mip);
    trim_end(d, d_on, d_mip);
    if (!ext) return false;
    bool at_edge = true;
    if (s_on) at_edge = at_edge && uint64_t(s) + ext == s_mip;
    if (d_on) at_edge = at_edge && uint64_t(d) + ext == d_mip;
    if (!at_edge && ext % block) ext -= ext % block;
    return ext != 0;
}

bool clamp_box(MipBox src, MipBox dst, VkOffset3D& s, VkOffset3D& d, VkExtent3D& e) {
    if (!clamp_axis(s.x, d.x, e.width, src.on, src.w, src.block, dst.on, dst.w, dst.block)) return false;
    if (!clamp_axis(s.y, d.y, e.height, src.on, src.h, src.block, dst.on, dst.h, dst.block)) return false;
    if (!clamp_axis(s.z, d.z, e.depth, src.on, src.d, 1, dst.on, dst.d, 1)) return false;
    return e.width && e.height && e.depth;
}
}  // namespace

CopySpan copy_span(const Texture* t) {
    if (!t || !t->width || !t->height) return {};
    const Format& f = t->image ? t->upload_format() : format(t->dxgi);
    return CopySpan{t->width, t->height, t->depth ? t->depth : 1u, f.block ? f.block : 1u};
}

bool guard_copy(const char* site, CopySpan src, uint32_t src_mip, CopySpan dst, uint32_t dst_mip, VkOffset3D& src_off, VkOffset3D& dst_off,
                VkExtent3D& extent) {
    if (!extent.width || !extent.height || !extent.depth) return !rdvk_guards().copyclamp;
    MipBox sm = mip_box(src, src_mip), dm = mip_box(dst, dst_mip);
    bool src_bad = !side_inside(sm, src_off, extent);
    bool dst_bad = !side_inside(dm, dst_off, extent);
    if (!src_bad && !dst_bad) return true;
    log_copy_oob(site, sm, src_mip, dm, dst_mip, src_bad ? src_off : dst_off, extent);
    if (!rdvk_guards().copyclamp) return true;
    VkOffset3D s = src_off, d = dst_off;
    VkExtent3D e = extent;
    if (!clamp_box(sm, dm, s, d, e)) return false;
    src_off = s;
    dst_off = d;
    extent = e;
    return true;
}

bool guard_blit(const char* site, CopySpan src, uint32_t src_mip, CopySpan dst, uint32_t dst_mip, VkImageBlit& region) {
    auto box_of = [](const VkOffset3D o[2], VkOffset3D& off, VkExtent3D& ext, int& sx, int& sy, int& sz) {
        sx = o[1].x < o[0].x ? -1 : 1;
        sy = o[1].y < o[0].y ? -1 : 1;
        sz = o[1].z < o[0].z ? -1 : 1;
        int32_t x0 = std::min(o[0].x, o[1].x), x1 = std::max(o[0].x, o[1].x);
        int32_t y0 = std::min(o[0].y, o[1].y), y1 = std::max(o[0].y, o[1].y);
        int32_t z0 = std::min(o[0].z, o[1].z), z1 = std::max(o[0].z, o[1].z);
        off = VkOffset3D{x0, y0, z0};
        ext = VkExtent3D{uint32_t(x1 - x0), uint32_t(y1 - y0), uint32_t(z1 - z0)};
    };
    auto put = [](VkOffset3D o[2], VkOffset3D off, VkExtent3D ext, int sx, int sy, int sz) {
        VkOffset3D a = off;
        VkOffset3D b{off.x + int32_t(ext.width), off.y + int32_t(ext.height), off.z + int32_t(ext.depth)};
        if (sx < 0) std::swap(a.x, b.x);
        if (sy < 0) std::swap(a.y, b.y);
        if (sz < 0) std::swap(a.z, b.z);
        o[0] = a;
        o[1] = b;
    };
    VkOffset3D s_off{}, d_off{};
    VkExtent3D s_ext{}, d_ext{};
    int ssx = 1, ssy = 1, ssz = 1, dsx = 1, dsy = 1, dsz = 1;
    box_of(region.srcOffsets, s_off, s_ext, ssx, ssy, ssz);
    box_of(region.dstOffsets, d_off, d_ext, dsx, dsy, dsz);
    MipBox sm = mip_box(src, src_mip), dm = mip_box(dst, dst_mip);
    bool src_bad = !side_inside(sm, s_off, s_ext);
    bool dst_bad = !side_inside(dm, d_off, d_ext);
    if (!src_bad && !dst_bad) return true;
    log_copy_oob(site, sm, src_mip, dm, dst_mip, src_bad ? s_off : d_off, src_bad ? s_ext : d_ext);
    if (!rdvk_guards().copyclamp) return true;
    MipBox none{};
    VkOffset3D discard{};
    if (!clamp_box(sm, none, s_off, discard, s_ext)) return false;
    discard = VkOffset3D{};
    if (!clamp_box(none, dm, discard, d_off, d_ext)) return false;
    put(region.srcOffsets, s_off, s_ext, ssx, ssy, ssz);
    put(region.dstOffsets, d_off, d_ext, dsx, dsy, dsz);
    return true;
}

namespace {
uint32_t guard_buffer_image(const char* site, const Texture* image, bool to_image, VkBufferImageCopy* regions, uint32_t count) {
    CopySpan span = copy_span(image);
    uint32_t kept = 0;
    for (uint32_t i = 0; i < count; ++i) {
        VkBufferImageCopy c = regions[i];
        VkOffset3D s_off{}, d_off{};
        if (to_image) d_off = c.imageOffset;
        else s_off = c.imageOffset;
        VkExtent3D ext = c.imageExtent;
        if (!guard_copy(site, to_image ? CopySpan{} : span, to_image ? 0 : c.imageSubresource.mipLevel, to_image ? span : CopySpan{},
                        to_image ? c.imageSubresource.mipLevel : 0, s_off, d_off, ext))
            continue;
        c.imageOffset = to_image ? d_off : s_off;
        c.imageExtent = ext;
        regions[kept++] = c;
    }
    return kept;
}
}  // namespace

void Context::unmap(Resource* r, uint32_t sub) {
    if (auto* chain = ui_chain(r)) if (chain->ui_active) ui_fallback(chain,"cpu_unmap");
    if (r->kind == Kind::Buffer) {
        auto* b = static_cast<Buffer*>(r);
        b->map_open = false;
        if (b->geometry) geometry::unmapped(b);
    } else {
        auto* t = static_cast<Texture*>(r);
        if (t->usage == d3d::USAGE_DYNAMIC && t->linear) {
            end_pass(PE_UNMAP);
            cmd_ = gpu.cmd();
            uint32_t mip = sub % t->mips, layer = sub / t->mips;
            transition(t, VkImageSubresourceRange{t->aspect, mip, 1, layer, 1}, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
            barriers.flush(cmd_);
            const Format& f = format(t->dxgi);
            VkBufferImageCopy copy{};
            copy.bufferOffset = t->sub_offset[sub];
            copy.bufferRowLength = t->sub_pitch[sub] / f.bytes * f.block;
            copy.imageSubresource = VkImageSubresourceLayers{t->aspect, mip, layer, 1};
            copy.imageExtent = VkExtent3D{t->sub_width(mip), t->sub_height(mip), t->sub_depth(mip)};
            uint32_t ncopy = guard_buffer_image("unmap", t, true, &copy, 1);
            if (ncopy) vk.vkCmdCopyBufferToImage(cmd_, t->linear, t->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, ncopy, &copy);
            transition(t, VkImageSubresourceRange{t->aspect, mip, 1, layer, 1}, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
            gpu.stream.release(t->linear_memory.block, gpu.serial());
            t->linear = VK_NULL_HANDLE;
            use(t);
        }
    }
}

void Context::upload_buffer(Buffer* b, uint32_t offset, const void* data, uint32_t bytes, bool in_stream, bool staged_host_write) {
    if (in_stream) {
        end_pass(PE_UPDATE_BUFFER);
        cmd_ = gpu.cmd();
        barriers.flush(cmd_);
        Slice s = gpu.stream.allocate(bytes, 16);
        memcpy(s.data, data, bytes);
        VkMemoryBarrier before{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
        before.srcAccessMask = VK_ACCESS_MEMORY_READ_BIT;
        if (staged_host_write || (gpu.fix_copy && std::max(b->last_use, b->queued_write) > gpu.proven()))
            before.srcAccessMask |= VK_ACCESS_MEMORY_WRITE_BIT;
        before.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        vk.vkCmdPipelineBarrier(cmd_, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 1, &before, 0, nullptr, 0, nullptr);
        VkBufferCopy copy{s.offset, b->offset + offset, bytes};
        (rdvk_diag_copy(), vk.vkCmdCopyBuffer(cmd_, s.buffer, b->buffer, 1, &copy));
        VkMemoryBarrier after{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
        after.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        after.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT;
        VkPipelineStageFlags next = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
        if (staged_host_write) {
            after.dstAccessMask |= VK_ACCESS_MEMORY_WRITE_BIT | VK_ACCESS_HOST_READ_BIT;
            next |= VK_PIPELINE_STAGE_HOST_BIT;
        }
        vk.vkCmdPipelineBarrier(cmd_, VK_PIPELINE_STAGE_TRANSFER_BIT, next, 0, 1, &after, 0, nullptr, 0, nullptr);
        use(b);
        return;
    }
    auto lock = gpu.upload_lock();
    Slice s = gpu.staging.allocate(bytes, 16);
    memcpy(s.data, data, bytes);
    gpu.upload_copy(s.buffer, b->buffer, VkBufferCopy{s.offset, b->offset + offset, bytes},
                    std::max(b->last_use, b->queued_write));
    b->queued_write = gpu.serial();
}

namespace {
/* (x, y) and full_w x full_h: where the region lies in its subresource (a translated BC texture
 * looks whole subresources up in the texture cache, texcache.h). */
void pack_texture_upload(const Texture* t, uint8_t* dst, const uint8_t* src, size_t src_pitch,
                         size_t src_slice, uint32_t width, uint32_t height, uint32_t depth,
                         uint32_t x = 0, uint32_t y = 0, uint32_t full_w = 0, uint32_t full_h = 0) {
    const Format& guest = format(t->dxgi);
    if (!src_pitch) src_pitch = row_bytes(guest, width);
    if (!src_slice) src_slice = src_pitch * row_count(guest, height);
    if (t->decoded_bc()) {
        translate(t->dxgi, src, src_pitch, x, y, width, height, full_w ? full_w : width, full_h ? full_h : height, dst);
        return;
    }
    uint32_t pitch = row_bytes(guest, width), rows = row_count(guest, height);
    for (uint32_t z = 0; z < depth; ++z)
        for (uint32_t y = 0; y < rows; ++y)
            memcpy(dst + (size_t(z) * rows + y) * pitch, src + size_t(z) * src_slice + size_t(y) * src_pitch, pitch);
}
}  // namespace

void Context::upload_texture_initial(Texture* t, const d3d::SUBRESOURCE_DATA* data) {
    const Format& f = t->upload_format();
    uint32_t count = t->mips * t->layers;
    VkDeviceSize total = 0;
    for (uint32_t i = 0; i < count; ++i) {
        uint32_t mip = i % t->mips;
        total += VkDeviceSize(row_bytes(f, t->sub_width(mip))) * row_count(f, t->sub_height(mip)) * t->sub_depth(mip);
        total = (total + 15) & ~VkDeviceSize(15);
    }
    auto lock = gpu.upload_lock();
    Slice s = gpu.staging.allocate(total, 16);
    std::vector<VkBufferImageCopy> copies;
    VkDeviceSize at = 0;
    for (uint32_t i = 0; i < count; ++i) {
        uint32_t mip = i % t->mips, layer = i / t->mips;
        uint32_t pitch = row_bytes(f, t->sub_width(mip)), rows = row_count(f, t->sub_height(mip)), slices = t->sub_depth(mip);
        const uint8_t* src = reinterpret_cast<const uint8_t*>(data[i].pSysMem);
        if (src) {
            pack_texture_upload(t, s.data + at, src, data[i].SysMemPitch, data[i].SysMemSlicePitch,
                                t->sub_width(mip), t->sub_height(mip), slices);
            VkBufferImageCopy c{};
            c.bufferOffset = s.offset + at;
            c.imageSubresource = VkImageSubresourceLayers{t->aspect, mip, layer, 1};
            c.imageExtent = VkExtent3D{t->sub_width(mip), t->sub_height(mip), slices};
            copies.push_back(c);
        }
        at += VkDeviceSize(pitch) * rows * slices;
        at = (at + 15) & ~VkDeviceSize(15);
    }
    /* Recorded by the render thread at the next submit (Gpu::upload). */
    {
        uint32_t ncopy = guard_buffer_image("upload_initial", t, true, copies.data(), uint32_t(copies.size()));
        copies.resize(ncopy);
    }
    VkImage image = t->image;
    VkBuffer source = s.buffer;
    VkImageSubresourceRange whole{t->aspect, 0, t->mips, 0, t->layers};
    VkImageLayout final_layout = t->aspect != VK_IMAGE_ASPECT_COLOR_BIT ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    gpu.upload([image, source, whole, final_layout, copies = std::move(copies)](VkCommandBuffer cmd) {
        VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
        b.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED; b.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        b.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        b.image = image;
        b.subresourceRange = whole;
        vk.vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1, &b);
        if (!copies.empty()) vk.vkCmdCopyBufferToImage(cmd, source, image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, uint32_t(copies.size()), copies.data());
        b.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL; b.newLayout = final_layout;
        b.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT; b.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
        vk.vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, nullptr, 0, nullptr, 1, &b);
    });
    std::fill(t->layouts.begin(), t->layouts.end(), final_layout);
}

void Context::update_subresource(Resource* r, uint32_t sub, const d3d::BOX* box, const void* data, uint32_t row_pitch, uint32_t depth_pitch) {
    if (ui_depth_chain(r)) ui_write(r);
    if (auto* chain = ui_chain(r)) if (chain->ui_active) ui_fallback(chain,"cpu_update_or_map");
    if (!data) return;
    if (r->kind == Kind::Buffer) {
        auto* b = static_cast<Buffer*>(r);
        uint32_t offset = box ? box->left : 0, bytes = box ? box->right - box->left : b->desc.ByteWidth;
        if (!bytes) return;
        const auto diag_proven = gpu.proven();
        if (b->last_use > diag_proven) diag(Diag::UpdateBusy, "offset=%u bytes=%u last=%llu proven=%llu", offset, bytes, (unsigned long long)b->last_use, (unsigned long long)diag_proven);
        if (b->geometry) geometry::buffer_write(b, offset, bytes, data);
        if (b->dynamic || b->staging) {
            if (b->last_use > gpu.proven()) {
                ++gpu.sync.busy_update;
                if (gpu.fix_update) {
                    upload_buffer(b, offset, data, bytes, true, true);
                    b->last_write = gpu.serial();
                    return;
                }
            }
            memcpy(b->mapped + offset, data, bytes);
            return;
        }
        upload_buffer(b, offset, data, bytes, b->last_use >= gpu.serial());
        return;
    }
    auto* t = static_cast<Texture*>(r);
    if (sub >= t->mips * t->layers) return;
    /* Before in_stream below: the recorded clear marks the texture used this frame, so the upload follows it. */
    settle(t);
    const Format& f = format(t->dxgi);
    uint32_t mip = sub % t->mips, layer = sub / t->mips;
    uint32_t x = box ? box->left : 0, y = box ? box->top : 0, z = box ? box->front : 0;
    uint32_t w = box ? box->right - box->left : t->sub_width(mip), h = box ? box->bottom - box->top : t->sub_height(mip);
    uint32_t d = box ? box->back - box->front : t->sub_depth(mip);
    if (!w || !h || !d) return;
    if (t->decoded_bc() && (x >= t->sub_width(mip) || w > t->sub_width(mip) - x ||
                            y >= t->sub_height(mip) || h > t->sub_height(mip) - y || z || d != 1)) return;
    if (t->usage == d3d::USAGE_STAGING) {
        uint32_t rows = row_count(f, h);
        if (t->last_use > gpu.proven()) {
            ++gpu.sync.busy_update;
            if (gpu.fix_update) {
                end_pass(PE_UPDATE_BUFFER);
                cmd_ = gpu.cmd();
                barriers.flush(cmd_);
                uint32_t width = row_bytes(f, w);
                Slice source = gpu.stream.allocate(VkDeviceSize(width) * rows * d, 16);
                std::vector<VkBufferCopy> regions;
                for (uint32_t zz = 0; zz < d; ++zz) {
                    for (uint32_t yy = 0; yy < rows; ++yy) {
                        VkDeviceSize packed = (VkDeviceSize(zz) * rows + yy) * width;
                        VkDeviceSize dst = t->sub_offset[sub] + (VkDeviceSize(z + zz) * row_count(f, t->sub_height(mip)) +
                            y / f.block + yy) * t->sub_pitch[sub] + x / f.block * f.bytes;
                        memcpy(source.data + packed, static_cast<const uint8_t*>(data) + size_t(zz) * depth_pitch + size_t(yy) * row_pitch, width);
                        if (!regions.empty() && regions.back().dstOffset + regions.back().size == dst)
                            regions.back().size += width;
                        else regions.push_back(VkBufferCopy{source.offset + packed, dst, width});
                    }
                }
                gpu.before_buffer_copy(cmd_);
                (rdvk_diag_copy(), vk.vkCmdCopyBuffer(cmd_, source.buffer, t->linear, uint32_t(regions.size()), regions.data()));
                VkMemoryBarrier after{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
                after.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
                after.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT | VK_ACCESS_HOST_READ_BIT;
                vk.vkCmdPipelineBarrier(cmd_, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT | VK_PIPELINE_STAGE_HOST_BIT,
                                        0, 1, &after, 0, nullptr, 0, nullptr);
                use(t);
                t->last_write = gpu.serial();
                return;
            }
        }
        for (uint32_t zz = 0; zz < d; ++zz)
            for (uint32_t yy = 0; yy < rows; ++yy)
                memcpy(t->linear_memory.mapped + t->sub_offset[sub] + (size_t(z + zz) * row_count(f, t->sub_height(mip)) + y / f.block + yy) * t->sub_pitch[sub] + x / f.block * f.bytes,
                       static_cast<const uint8_t*>(data) + size_t(zz) * depth_pitch + size_t(yy) * row_pitch, row_bytes(f, w));
        return;
    }
    const Format& storage = t->upload_format();
    if (t->decoded_bc() && row_count(f, h) > 1 && row_pitch < row_bytes(f, w)) {
        log("RDVK_BC_INVALID_PITCH %u for %ux%u dxgi=%u", row_pitch, w, h, t->dxgi);
        return;
    }
    if (t->decoded_bc() && !translatable(t->dxgi, x, y, w, h, t->sub_width(mip), t->sub_height(mip))) return;
    VkOffset3D upd_src{0, 0, 0}, upd_dst{int32_t(x), int32_t(y), int32_t(z)};
    VkExtent3D upd_ext{w, h, d};
    const uint32_t ox = x, oy = y, oz = z, ow = w, oh = h;
    if (!guard_copy("update_subresource", CopySpan{}, 0, copy_span(t), mip, upd_src, upd_dst, upd_ext)) return;
    const uint8_t* src_data = static_cast<const uint8_t*>(data);
    uint32_t pack_pitch = row_pitch, pack_slice = depth_pitch;
    if (upd_dst.x != int32_t(ox) || upd_dst.y != int32_t(oy) || upd_dst.z != int32_t(oz) || upd_ext.width != w || upd_ext.height != h ||
        upd_ext.depth != d) {
        if (upd_dst.x < int32_t(ox) || upd_dst.y < int32_t(oy) || upd_dst.z < int32_t(oz)) return;
        uint32_t block = f.block ? f.block : 1u;
        if (!pack_pitch) pack_pitch = row_bytes(f, ow);
        if (!pack_slice) pack_slice = pack_pitch * row_count(f, oh);
        src_data += size_t(uint32_t(upd_dst.z) - oz) * pack_slice;
        src_data += size_t((uint32_t(upd_dst.y) - oy) / block) * pack_pitch;
        src_data += size_t((uint32_t(upd_dst.x) - ox) / block) * f.bytes;
        if (((uint32_t(upd_dst.x) - ox) % block) || ((uint32_t(upd_dst.y) - oy) % block)) return;
        x = uint32_t(upd_dst.x);
        y = uint32_t(upd_dst.y);
        z = uint32_t(upd_dst.z);
        w = upd_ext.width;
        h = upd_ext.height;
        d = upd_ext.depth;
        if (t->decoded_bc() && !translatable(t->dxgi, x, y, w, h, t->sub_width(mip), t->sub_height(mip))) return;
    }
    uint32_t pitch = row_bytes(storage, w), rows = row_count(storage, h);
    VkDeviceSize bytes = VkDeviceSize(pitch) * rows * d;
    /* Explicit QA telemetry for the shared GFx A8 glyph atlas. Stable pages
     * should stop uploading; log actual patch bytes, not allocation size. */
    if (t->dxgi == 65 && t->width == 1024 && t->height == 1024 &&
        property("debug.prey.ui_glyph_stats") == "1")
        log("RDVK_UIATLAS_UPLOAD frame=%llu x=%u y=%u w=%u h=%u bytes=%llu",
            (unsigned long long)frames,x,y,w,h,(unsigned long long)bytes);
    bool in_stream = t->last_use >= gpu.serial();
    std::unique_lock<std::mutex> lock;
    if (!in_stream) lock = gpu.upload_lock();
    Slice s = in_stream ? gpu.stream.allocate(bytes, 16) : gpu.staging.allocate(bytes, 16);
    pack_texture_upload(t, s.data, src_data, pack_pitch, pack_slice, w, h, d, x, y, t->sub_width(mip), t->sub_height(mip));
    VkBufferImageCopy copy{};
    copy.bufferOffset = s.offset;
    copy.imageSubresource = VkImageSubresourceLayers{t->aspect, mip, layer, 1};
    copy.imageOffset = VkOffset3D{int32_t(x), int32_t(y), int32_t(z)};
    copy.imageExtent = VkExtent3D{w, h, d};
    VkImageSubresourceRange range{t->aspect, mip, 1, layer, 1};
    VkImageLayout final_layout = t->layout(mip, layer);
    if (final_layout == VK_IMAGE_LAYOUT_UNDEFINED || final_layout == VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL)
        final_layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    if (in_stream) {
        end_pass(PE_UPDATE_TEXTURE);
        cmd_ = gpu.cmd();
        transition(t, range, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, t->ui_transfer_serial == gpu.serial());
        barriers.flush(cmd_);
        vk.vkCmdCopyBufferToImage(cmd_, s.buffer, t->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
        transition(t, range, final_layout);
        use(t);
    } else {
        VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
        b.oldLayout = t->layout(mip, layer); b.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        // An earlier queued upload (or a previous frame) may still be writing these bytes.
        // A layout transition is itself a write; execution order alone is insufficient.
        b.srcAccessMask = b.oldLayout == VK_IMAGE_LAYOUT_UNDEFINED ? 0 : VK_ACCESS_MEMORY_WRITE_BIT;
        b.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        b.image = t->image; b.subresourceRange = range;
        VkBuffer source = s.buffer;
        gpu.upload([b, copy, source, final_layout](VkCommandBuffer cmd) {
            VkImageMemoryBarrier x = b;
            vk.vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1, &x);
            vk.vkCmdCopyBufferToImage(cmd, source, x.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
            x.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL; x.newLayout = final_layout;
            VkPipelineStageFlags dst;
            layout_access(final_layout, false, dst, x.dstAccessMask);
            x.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
            vk.vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, dst, 0, 0, nullptr, 0, nullptr, 1, &x);
        });
        t->layouts[layer * t->mips + mip] = final_layout;
        uploaded_layout_epoch.fetch_add(1, std::memory_order_release);
    }
}

namespace {
bool linear_only(const Texture* t) { return t->image == VK_NULL_HANDLE && t->linear != VK_NULL_HANDLE; }
/* Byte offset of texel (x, y, z) of subresource `sub` in the linear copy of `t`. */
VkDeviceSize linear_offset(const Texture* t, uint32_t sub, uint32_t x, uint32_t y, uint32_t z) {
    const Format& f = format(t->dxgi);
    uint32_t mip = sub % t->mips;
    VkDeviceSize slice = VkDeviceSize(t->sub_pitch[sub]) * row_count(f, t->sub_height(mip));
    return t->sub_offset[sub] + z * slice + VkDeviceSize(y / f.block) * t->sub_pitch[sub] + VkDeviceSize(x / f.block) * f.bytes;
}
}  // namespace

void Context::copy_resource(Resource* dst, Resource* src) {
    if (!dst || !src) return;
    ui_trace("copy_src",src); ui_trace("copy_dst",dst,true);
    ui_read(src);
    if (ui_copy(dst,0,0,0,0,src,0,nullptr)) return;
    end_pass(PE_COPY);
    cmd_ = gpu.cmd();
    if (dst->kind == Kind::Buffer && src->kind == Kind::Buffer) {
        auto* d = static_cast<Buffer*>(dst); auto* s = static_cast<Buffer*>(src);
        uint32_t size = std::min(d->desc.ByteWidth, s->desc.ByteWidth);
        const auto diag_proven = gpu.proven();
        if (std::max({d->last_use, s->queued_write, d->queued_write}) > diag_proven)
            diag(Diag::CopyBusy, "dst_offset=%u bytes=%llu dst_last=%llu src_write=%llu proven=%llu", 0u, (unsigned long long)size, (unsigned long long)d->last_use, (unsigned long long)s->queued_write, (unsigned long long)diag_proven);
        if (d->geometry) {
            if (const void* bytes = geometry::copied(d, 0, s, 0, size)) {
                upload_buffer(d, 0, bytes, size, true);
                return;
            }
        }
        barriers.flush(cmd_);
        if (gpu.fix_copy && std::max({s->last_use, d->last_use, s->queued_write, d->queued_write}) > gpu.proven()) {
            gpu.before_buffer_copy(cmd_);
            ++gpu.sync.copy_dep;
        }
        VkBufferCopy copy{s->offset, d->offset, size};
        (rdvk_diag_copy(), vk.vkCmdCopyBuffer(cmd_, s->buffer, d->buffer, 1, &copy));
        VkMemoryBarrier mem{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
        mem.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT; mem.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_HOST_READ_BIT;
        vk.vkCmdPipelineBarrier(cmd_, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT | VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &mem, 0, nullptr, 0, nullptr);
        use(d); use(s);
        return;
    }
    auto* d = static_cast<Texture*>(dst); auto* s = static_cast<Texture*>(src);
    settle(d); settle(s);
    if (!d->readback_slot && d->kind == Kind::Texture2D && d->usage == d3d::USAGE_STAGING && (d->cpu & d3d::CPU_ACCESS_READ) &&
        d->width * d->height <= 16 && d->mips == 1 && d->layers == 1 && d->samples == 1 && s->kind == Kind::Texture2D) {
        if (!d->readback) {
            d->readback = new ReadbackRing();
            d3d::TEXTURE2D_DESC desc{d->width, d->height, 1, 1, d->dxgi, {1, 0}, d3d::USAGE_STAGING, 0, d3d::CPU_ACCESS_READ, 0};
            for (Texture*& slot : d->readback->ring) {
                if (create_texture(2, &desc, nullptr, &slot) != d3d::HR_S_OK) stop("readback ring allocation");
                slot->readback_slot = true;
            }
        }
        ReadbackRing& ring = *d->readback;
        copy_resource(ring.ring[ring.next], src);
        ring.next = (ring.next + 1) % READBACK_RING;
        ++ring.issued;
        return;
    }
    uint32_t mips = std::min(d->mips, s->mips), layers = std::min(d->layers, s->layers);
    if (tracing)
        log("RDVK_TRACE copy dst=%p src=%p %ux%u fmt=%d->%d mips=%u layers=%u usage=%u->%u", static_cast<void*>(d), static_cast<void*>(s),
            s->width, s->height, int(s->vk_format), int(d->vk_format), mips, layers, s->usage, d->usage);
    const bool mismatch = s->aspect == VK_IMAGE_ASPECT_COLOR_BIT && d->aspect == VK_IMAGE_ASPECT_COLOR_BIT &&
        (s->upload_format().bytes != d->upload_format().bytes || s->upload_format().block != d->upload_format().block);
    if (linear_only(s) || mismatch) {   /* Per-subresource upload or format conversion. */
        for (uint32_t layer = 0; layer < layers; ++layer)
            for (uint32_t mip = 0; mip < mips; ++mip) copy_region(d, layer * d->mips + mip, 0, 0, 0, s, layer * s->mips + mip, nullptr);
        return;
    }
    transition(s, VkImageSubresourceRange{s->aspect, 0, mips, 0, layers}, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    // A clear or a copy can already have left the destination in TRANSFER_DST.
    // Rebind emits the same-layout transfer write dependency that CopyResource still needs.
    if (d->usage != d3d::USAGE_STAGING) transition(d, VkImageSubresourceRange{d->aspect, 0, mips, 0, layers}, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, true);
    barriers.flush(cmd_);
    if (d->usage == d3d::USAGE_STAGING) {
        std::vector<VkBufferImageCopy> copies;
        const Format& f = format(d->dxgi);
        for (uint32_t layer = 0; layer < layers; ++layer)
            for (uint32_t mip = 0; mip < mips; ++mip) {
                uint32_t sub = layer * d->mips + mip;
                VkBufferImageCopy c{};
                c.bufferOffset = d->sub_offset[sub];
                c.bufferRowLength = d->sub_pitch[sub] / f.bytes * f.block;
                c.imageSubresource = VkImageSubresourceLayers{s->aspect & (VK_IMAGE_ASPECT_COLOR_BIT | VK_IMAGE_ASPECT_DEPTH_BIT), mip, layer, 1};
                c.imageExtent = VkExtent3D{s->sub_width(mip), s->sub_height(mip), s->sub_depth(mip)};
                VkOffset3D s_off{}, d_off{};
                if (!guard_copy("copy_readback", copy_span(s), mip, copy_span(d), mip, s_off, d_off, c.imageExtent)) continue;
                c.imageOffset = s_off;
                if (d_off.x || d_off.y || d_off.z)
                    c.bufferOffset = linear_offset(d, sub, uint32_t(d_off.x), uint32_t(d_off.y), uint32_t(d_off.z));
                copies.push_back(c);
            }
        if (!copies.empty()) {
        uint32_t q0 = transfer_begin(cmd_);
        vk.vkCmdCopyImageToBuffer(cmd_, s->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, d->linear, uint32_t(copies.size()), copies.data());
        transfer_end(q0, cmd_, "copy_readback", s);
        }
        VkMemoryBarrier mem{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
        mem.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT; mem.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
        vk.vkCmdPipelineBarrier(cmd_, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &mem, 0, nullptr, 0, nullptr);
    } else {
        std::vector<VkImageCopy> copies;
        for (uint32_t mip = 0; mip < mips; ++mip) {
            VkImageCopy c{};
            c.srcSubresource = VkImageSubresourceLayers{s->aspect, mip, 0, layers};
            c.dstSubresource = VkImageSubresourceLayers{d->aspect, mip, 0, layers};
            c.extent = VkExtent3D{d->sub_width(mip), d->sub_height(mip), d->sub_depth(mip)};
            if (!guard_copy("copy_resource", copy_span(s), mip, copy_span(d), mip, c.srcOffset, c.dstOffset, c.extent)) continue;
            copies.push_back(c);
        }
        if (!copies.empty()) {
        uint32_t q0 = transfer_begin(cmd_);
        vk.vkCmdCopyImage(cmd_, s->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, d->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, uint32_t(copies.size()), copies.data());
        transfer_end(q0, cmd_, "copy", s);
        }
    }
    use(d); use(s);
}

/* Prey (c1-139): CryEngine fills its vertex/index pools with CopySubresourceRegion of buffer ranges,
 * streams texture mips from STAGING textures and reads back into them.  Frostpunk copied whole
 * buffers here and only image -> image, so the pool copies overwrote whole pools and a STAGING
 * texture (no VkImage, only its linear host copy) reached vkCmdCopyImage as a null image. */

void Context::copy_region(Resource* dst, uint32_t dst_sub, uint32_t x, uint32_t y, uint32_t z, Resource* src, uint32_t src_sub, const d3d::BOX* box) {
    if (!dst || !src) return;
    ui_trace("copy_region_src",src); ui_trace("copy_region_dst",dst,true);
    ui_read(src);
    if (ui_copy(dst,dst_sub,x,y,z,src,src_sub,box)) return;
    end_pass(PE_COPY_REGION);
    cmd_ = gpu.cmd();
    /* Earlier draws and dispatches read or write what this copy changes (D3D11 order). */
    VkMemoryBarrier before{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
    before.srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT;
    before.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_TRANSFER_WRITE_BIT;
    VkMemoryBarrier after{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
    after.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    after.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_HOST_READ_BIT;
    if (dst->kind == Kind::Buffer || src->kind == Kind::Buffer) {
        if (dst->kind != Kind::Buffer || src->kind != Kind::Buffer) { log("RDVK_COPY_REGION buffer <-> texture is not supported"); return; }
        auto* d = static_cast<Buffer*>(dst); auto* sb = static_cast<Buffer*>(src);
        VkDeviceSize from = box ? box->left : 0;
        VkDeviceSize size = box ? (box->right > box->left ? box->right - box->left : 0) : sb->desc.ByteWidth;
        if (from >= sb->desc.ByteWidth || x >= d->desc.ByteWidth || !size) return;
        size = std::min(size, VkDeviceSize(sb->desc.ByteWidth) - from);
        size = std::min(size, VkDeviceSize(d->desc.ByteWidth) - x);
        const auto diag_proven = gpu.proven();
        if (std::max({d->last_use, sb->queued_write, d->queued_write}) > diag_proven)
            diag(Diag::CopyBusy, "dst_offset=%u bytes=%llu dst_last=%llu src_write=%llu proven=%llu", x, (unsigned long long)size, (unsigned long long)d->last_use, (unsigned long long)sb->queued_write, (unsigned long long)diag_proven);
        if (d->geometry) {
            if (const void* bytes = geometry::copied(d, x, sb, uint32_t(from), uint32_t(size))) {
                upload_buffer(d, x, bytes, uint32_t(size), true);
                return;
            }
        }
        barriers.flush(cmd_);
        vk.vkCmdPipelineBarrier(cmd_, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 1, &before, 0, nullptr, 0, nullptr);
        VkBufferCopy copy{sb->offset + from, d->offset + x, size};
        (rdvk_diag_copy(), vk.vkCmdCopyBuffer(cmd_, sb->buffer, d->buffer, 1, &copy));
        vk.vkCmdPipelineBarrier(cmd_, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT | VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &after, 0, nullptr, 0, nullptr);
        use(d); use(sb);
        return;
    }
    auto* d = static_cast<Texture*>(dst); auto* s = static_cast<Texture*>(src);
    settle(d); settle(s);
    uint32_t smip = src_sub % s->mips, slayer = src_sub / s->mips, dmip = dst_sub % d->mips, dlayer = dst_sub / d->mips;
    if (smip >= s->mips || slayer >= s->layers || dmip >= d->mips || dlayer >= d->layers) return;
    VkOffset3D from = box ? VkOffset3D{int32_t(box->left), int32_t(box->top), int32_t(box->front)} : VkOffset3D{0, 0, 0};
    VkExtent3D extent = box ? VkExtent3D{box->right - box->left, box->bottom - box->top, box->back - box->front}
                            : VkExtent3D{s->sub_width(smip), s->sub_height(smip), s->sub_depth(smip)};
    /* Never past the destination (D3D11 drops such copies; Vulkan would fault). */
    extent.width = std::min(extent.width, d->sub_width(dmip) > x ? d->sub_width(dmip) - x : 0u);
    extent.height = std::min(extent.height, d->sub_height(dmip) > y ? d->sub_height(dmip) - y : 0u);
    extent.depth = std::min(extent.depth, d->sub_depth(dmip) > z ? d->sub_depth(dmip) - z : 0u);
    if (!extent.width || !extent.height || !extent.depth) return;
    const Format& sf = format(s->dxgi);
    bool src_linear = linear_only(s), dst_linear = linear_only(d);
    if (!src_linear && !s->image) return;
    if (!dst_linear && !d->image) return;
    if (src_linear && !dst_linear && d->decoded_bc() && !s->decoded_bc()) {
        /* Texture streaming into a BC texture whose image is translated (texcache.h): the STAGING copy
         * holds the guest's blocks, which the game wrote before this copy; translate them like an
         * UpdateSubresource of the same region. */
        if (s->last_write) {
            if (s->last_write == gpu.serial()) flush();
            gpu.staged_write_ready(s->last_write, true);
            s->last_write = 0;
        }
        const uint8_t* blocks = s->linear_memory.mapped + linear_offset(s, src_sub, uint32_t(from.x), uint32_t(from.y), uint32_t(from.z));
        d3d::BOX region{x, y, z, x + extent.width, y + extent.height, z + extent.depth};
        update_subresource(d, dst_sub, &region, blocks, s->sub_pitch[src_sub], s->sub_pitch[src_sub] * row_count(sf, s->sub_height(smip)));
        return;
    }
    {
        VkOffset3D s_off = from;
        VkOffset3D d_off{int32_t(x), int32_t(y), int32_t(z)};
        if (!guard_copy("copy_region", copy_span(s), smip, copy_span(d), dmip, s_off, d_off, extent)) return;
        from = s_off;
        x = uint32_t(std::max(0, d_off.x));
        y = uint32_t(std::max(0, d_off.y));
        z = uint32_t(std::max(0, d_off.z));
    }
    bool convert = false;
    if (s->aspect == VK_IMAGE_ASPECT_COLOR_BIT && d->aspect == VK_IMAGE_ASPECT_COLOR_BIT &&
        (s->upload_format().bytes != d->upload_format().bytes || s->upload_format().block != d->upload_format().block)) {
        // Prey's exterior sends an RGBA8 image to an RGBA16F target. A size-incompatible
        // raw copy is invalid in Vulkan and can fault the GPU; convert the colour values.
        const auto ldr = VK_FORMAT_R8G8B8A8_UNORM, hdr = VK_FORMAT_R16G16B16A16_SFLOAT;
        if (!src_linear && !dst_linear && s->samples == 1 && d->samples == 1 && s->kind == d->kind &&
            ((s->vk_format == ldr && d->vk_format == hdr) || (s->vk_format == hdr && d->vk_format == ldr))) {
            VkFormatProperties src_props{}, dst_props{};
            vk.vkGetPhysicalDeviceFormatProperties(gpu.physical, s->vk_format, &src_props);
            vk.vkGetPhysicalDeviceFormatProperties(gpu.physical, d->vk_format, &dst_props);
            convert = (src_props.optimalTilingFeatures & VK_FORMAT_FEATURE_BLIT_SRC_BIT) &&
                      (dst_props.optimalTilingFeatures & VK_FORMAT_FEATURE_BLIT_DST_BIT);
        }
        if (!convert) {
            if (first_time("incompatible_copy")) log("RDVK_COPY_UNSUPPORTED vk_format=%d->%d", s->vk_format, d->vk_format);
            return;
        }
        if (first_time("colour_copy_conversion")) log("RDVK_COPY_CONVERT vk_format=%d->%d", s->vk_format, d->vk_format);
    }
    if (!src_linear) transition(s, VkImageSubresourceRange{s->aspect, smip, 1, slayer, 1}, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    if (!dst_linear) transition(d, VkImageSubresourceRange{d->aspect, dmip, 1, dlayer, 1}, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    barriers.flush(cmd_);
    vk.vkCmdPipelineBarrier(cmd_, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT | VK_PIPELINE_STAGE_HOST_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 1, &before, 0, nullptr, 0, nullptr);
    VkImageAspectFlags copy_aspect = VK_IMAGE_ASPECT_COLOR_BIT | VK_IMAGE_ASPECT_DEPTH_BIT;
    if (tracing)
        log("RDVK_TRACE copy_region dst=%p:%u src=%p:%u %ux%ux%u from=%d,%d to=%u,%u tex=%ux%u fmt=%d->%d linear=%d%d", static_cast<void*>(d), dst_sub,
            static_cast<void*>(s), src_sub, extent.width, extent.height, extent.depth, from.x, from.y, x, y, s->width, s->height, int(s->vk_format),
            int(d->vk_format), int(src_linear), int(dst_linear));
    const uint32_t q0 = transfer_begin(cmd_);
    if (!src_linear && !dst_linear) {
        VkImageCopy c{};
        c.srcSubresource = VkImageSubresourceLayers{s->aspect, smip, slayer, 1};
        c.dstSubresource = VkImageSubresourceLayers{d->aspect, dmip, dlayer, 1};
        c.srcOffset = from;
        c.dstOffset = VkOffset3D{int32_t(x), int32_t(y), int32_t(z)};
        c.extent = extent;
        if (convert) {
            auto end = [&](VkOffset3D o) { return VkOffset3D{o.x + int32_t(extent.width), o.y + int32_t(extent.height), o.z + int32_t(extent.depth)}; };
            VkImageBlit b{c.srcSubresource, {c.srcOffset, end(c.srcOffset)}, c.dstSubresource, {c.dstOffset, end(c.dstOffset)}};
            vk.vkCmdBlitImage(cmd_, s->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, d->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &b, VK_FILTER_NEAREST);
        } else vk.vkCmdCopyImage(cmd_, s->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, d->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &c);
    } else if (src_linear && !dst_linear) {   /* texture streaming: STAGING -> texture */
        VkBufferImageCopy c{};
        c.bufferOffset = linear_offset(s, src_sub, uint32_t(from.x), uint32_t(from.y), uint32_t(from.z));
        c.bufferRowLength = s->sub_pitch[src_sub] / sf.bytes * sf.block;
        c.bufferImageHeight = row_count(sf, s->sub_height(smip)) * sf.block;
        c.imageSubresource = VkImageSubresourceLayers{d->aspect & copy_aspect, dmip, dlayer, 1};
        c.imageOffset = VkOffset3D{int32_t(x), int32_t(y), int32_t(z)};
        c.imageExtent = extent;
        vk.vkCmdCopyBufferToImage(cmd_, s->linear, d->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &c);
    } else if (!src_linear && dst_linear) {   /* readback: texture -> STAGING */
        const Format& df = format(d->dxgi);
        VkBufferImageCopy c{};
        c.bufferOffset = linear_offset(d, dst_sub, x, y, z);
        c.bufferRowLength = d->sub_pitch[dst_sub] / df.bytes * df.block;
        c.bufferImageHeight = row_count(df, d->sub_height(dmip)) * df.block;
        c.imageSubresource = VkImageSubresourceLayers{s->aspect & copy_aspect, smip, slayer, 1};
        c.imageOffset = from;
        c.imageExtent = extent;
        vk.vkCmdCopyImageToBuffer(cmd_, s->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, d->linear, 1, &c);
    } else {                                   /* STAGING -> STAGING: row by row */
        uint32_t rows = row_count(sf, extent.height), bytes = row_bytes(sf, extent.width);
        std::vector<VkBufferCopy> copies;
        for (uint32_t zz = 0; zz < extent.depth; ++zz)
            for (uint32_t r = 0; r < rows; ++r)
                copies.push_back(VkBufferCopy{linear_offset(s, src_sub, uint32_t(from.x), uint32_t(from.y) + r * sf.block, uint32_t(from.z) + zz),
                                              linear_offset(d, dst_sub, x, y + r * sf.block, z + zz), bytes});
        if (!copies.empty()) (rdvk_diag_copy(), vk.vkCmdCopyBuffer(cmd_, s->linear, d->linear, uint32_t(copies.size()), copies.data()));
    }
    transfer_end(q0, cmd_, src_linear ? (dst_linear ? "copy_region_staging" : "copy_region_upload") : (dst_linear ? "copy_region_readback" : "copy_region"),
                 src_linear ? d : s);
    vk.vkCmdPipelineBarrier(cmd_, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT | VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &after, 0, nullptr, 0, nullptr);
    use(d); use(s);
}

void Context::generate_mips(View* srv) {
    if (!srv || !srv->texture) return;
    Texture* t = srv->texture;
    end_pass(PE_MIPS);
    cmd_ = gpu.cmd();
    settle(t);
    uint32_t base = srv->range.baseMipLevel, levels = srv->range.levelCount;
    uint32_t first_layer = srv->range.baseArrayLayer, layers = srv->range.layerCount;
    for (uint32_t m = base + 1; m < base + levels; ++m) {
        transition(t, VkImageSubresourceRange{t->aspect, m - 1, 1, first_layer, layers}, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
        transition(t, VkImageSubresourceRange{t->aspect, m, 1, first_layer, layers}, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        barriers.flush(cmd_);
        VkImageBlit blit{};
        blit.srcSubresource = VkImageSubresourceLayers{t->aspect, m - 1, first_layer, layers};
        blit.srcOffsets[1] = VkOffset3D{int32_t(t->sub_width(m - 1)), int32_t(t->sub_height(m - 1)), int32_t(t->sub_depth(m - 1))};
        blit.dstSubresource = VkImageSubresourceLayers{t->aspect, m, first_layer, layers};
        blit.dstOffsets[1] = VkOffset3D{int32_t(t->sub_width(m)), int32_t(t->sub_height(m)), int32_t(t->sub_depth(m))};
        if (guard_blit("generate_mips", copy_span(t), m - 1, copy_span(t), m, blit))
            vk.vkCmdBlitImage(cmd_, t->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, t->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit, VK_FILTER_LINEAR);
    }
    transition(t, VkImageSubresourceRange{t->aspect, base, levels, first_layer, layers}, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    use(t);
}

/* CPU access to a resource the GPU may still use: commands still being recorded are submitted
 * through flush() (the context's command-buffer caches start over), then the CPU waits. */
void Context::wait_for(Resource* r) {
    end_pass(PE_WAIT);
    if (r->last_use >= gpu.serial()) flush();
    gpu.wait_serial(r->last_use);
}

void Context::flush() {
    end_pass(PE_FLUSH);
    submit_commands();
}

void Context::submit_commands() {
    barriers.flush(gpu.cmd());
    gpu.submit();
    cmd_ = gpu.cmd();
    reset_command_state();
}

void Context::barrier(const VkImageMemoryBarrier& b, VkPipelineStageFlags src, VkPipelineStageFlags dst) {
    barriers.images.push_back(b);
    barriers.src |= src;
    barriers.dst |= dst;
}
void Context::flush_barriers() { barriers.flush(gpu.cmd()); }
void Context::reset_command_state() {
    batch_start_passes_ = passes;
    batch_start_draws_ = draws;
    batch_dispatches_ = 0;
    bound_pipeline_ = VK_NULL_HANDLE;
    pushed_layout = nullptr;
    for (CbBound& b : cb_bound) b = CbBound{};
    dyn = DynamicCache{};
    dirty_ = D_ALL;
}

void Context::forget(Object* o) {
    if (gpu.descskip) pushed_layout = nullptr;
    for (auto& s : stage_) {
        for (auto& b : s.cb) if (b == o) b = nullptr;
        for (auto& v : s.srv) if (v == o) v = nullptr;
        for (auto& x : s.sampler) if (x == o) x = nullptr;
    }
    for (auto& v : uav_) if (v == o) v = nullptr;
    for (auto& v : uav_gfx_) if (v == o) v = nullptr;
    for (auto& v : vb_) if (v.buffer == o) v.buffer = nullptr;
    if (ib_ == o) ib_ = nullptr;
    for (auto& s : shader_) if (s == o) s = nullptr;
    if (o->kind >= Kind::VertexShader && o->kind <= Kind::ComputeShader) { layout_cache_.clear(); graphics_layout_ = nullptr; }
    if (layout_ == o) layout_ = nullptr;
    if (blend_ == o) blend_ = nullptr;
    if (depth_ == o) depth_ = nullptr;
    if (raster_ == o) raster_ = nullptr;
    bool target = dsv_ == o;
    for (auto& v : rtv_) target |= v == o;
    if (target) {
        end_pass(PE_FORGET);
        for (auto& v : rtv_) if (v == o) v = nullptr;
        if (dsv_ == o) dsv_ = nullptr;
    }
    if (o->kind == Kind::Texture1D || o->kind == Kind::Texture2D || o->kind == Kind::Texture3D) {
        attachment_layouts_.erase(std::remove(attachment_layouts_.begin(), attachment_layouts_.end(), static_cast<Texture*>(o)), attachment_layouts_.end());
        if (static_cast<Texture*>(o)->holds_clear()) drop_held(static_cast<Texture*>(o));   /* nobody can see it any more */
    }
    dirty_ = D_ALL;
}
#include "ui_composition.inc"
}  // namespace rdvk
