#include "native_worker.h"
#include "pipeline.h"
#include "pipeline_cache_file.h"
#include "prebuild_guard.h"
#include "append_file.h"
#include <algorithm>
#include <array>
#include <set>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <optional>
#include <ctime>
#include <unistd.h>
#include <chrono>
#include <deque>
#include <map>
#include <sys/resource.h>
#include <string>
#include <unordered_set>
#include <thread>
#include <atomic>
#include <condition_variable>
#include <unordered_map>
#include "context.h"
#include "dual_source.h"
#include "rdvk.h"
#include "stability.h"
#include "ssdo_specialize.h"

static std::atomic<uint64_t> shader_progress_snapshot;
extern "C" __attribute__((visibility("default"))) uint64_t rdvk_shader_progress(void) {
    return shader_progress_snapshot.load(std::memory_order_relaxed);
}

namespace rdvk {
namespace {
struct KeyHash {
    size_t operator()(const GraphicsKey& k) const {
        static_assert(sizeof(GraphicsKey) % 8 == 0);
        uint64_t words[sizeof(GraphicsKey) / 8], h = 1469598103934665603ull;
        memcpy(words, &k, sizeof k);
        for (uint64_t w : words) { h = (h ^ w) * 0x9E3779B97F4A7C15ull; h ^= h >> 32; }
        return size_t(h);
    }
};
std::mutex mutex;
std::unordered_map<uint64_t, PipelineLayout*> layouts;
std::unordered_map<GraphicsKey, VkPipeline, KeyHash> graphics;
// Only serialize driver builds of the same key. Other keys can compile in parallel.
std::unordered_set<GraphicsKey, KeyHash> compiling;
std::condition_variable compile_finished;
std::unordered_map<const Shader*, VkPipeline> computes;
VkPipelineCache cache = VK_NULL_HANDLE;

Stage engine_stage(VkShaderStageFlagBits s) {
    switch (s) {
    case VK_SHADER_STAGE_VERTEX_BIT: return VS; case VK_SHADER_STAGE_TESSELLATION_CONTROL_BIT: return HS;
    case VK_SHADER_STAGE_TESSELLATION_EVALUATION_BIT: return DS; case VK_SHADER_STAGE_GEOMETRY_BIT: return GS;
    case VK_SHADER_STAGE_FRAGMENT_BIT: return PS; default: return CS;
    }
}
thread_local bool warming = false;   /* this thread builds pipelines of the warm list */
thread_local bool library_build = false; /* a recipe built only for the driver's cache: no map, no draw ever uses it */
thread_local bool library_hit = false, library_by_time = false;   /* the driver had it in its cache; known from the time it took */
thread_local bool async_build = false;   /* draw-miss worker: not the render thread, still recorded in the warm list */
void warm_record(const GraphicsKey& key, const InputLayout* input, const BlendState* blend);
void warm_record_compute(const Shader* cs);
bool async_defer(const GraphicsKey& key, const PipelineLayout* layout, const InputLayout* input, const BlendState* blend);
void async_forget(const GraphicsKey& key);
void async_note_present();
void async_add_ms(double ms);
bool async_busy();

/* Successful presents grant a single, non-accumulating gameplay permit. A create
 * spanning a present consumes both intervals. Keep the present lock independent of file IO. */
struct WarmPacing {
    std::mutex mutex;
    std::condition_variable wake;
    bool available = true, creating = false;
};
WarmPacing pacing;
void warm_begin_create() {
    std::unique_lock lock(pacing.mutex);
    // A level load can start while the game is no longer presenting.
    while (host->in_gameplay() && !pacing.available)
        pacing.wake.wait_for(lock, std::chrono::milliseconds(50));
    pacing.available = false;
    pacing.creating = true;
}
void warm_end_create() {
    std::lock_guard lock(pacing.mutex);
    pacing.creating = false;
}

/* RDVK_PIPELINE_STATS: driver compile time of the pipelines a draw or dispatch had to build
 * (warm-list builds are counted in RDVK_PIPELINE_WARM), split by pipeline-cache hits. */
void pipeline_stat(double ms, const VkPipelineCreationFeedback& feedback) {
    /* Worker compiles are not render-thread hitches. Count them with the warm list in the playtest. */
    if (host->playtest_work) host->playtest_work((warming || async_build) ? RDVK_PT_WARM : RDVK_PT_DRAW, uint64_t(ms * 1e6));
    if (async_build) async_add_ms(ms);
    if (warming || async_build) return;
    static std::mutex m;
    static uint64_t count, hits, unknown;
    static double total_ms, hit_ms, max_ms;
    std::lock_guard lock(m);
    bool valid = feedback.flags & VK_PIPELINE_CREATION_FEEDBACK_VALID_BIT;
    bool hit = valid && (feedback.flags & VK_PIPELINE_CREATION_FEEDBACK_APPLICATION_PIPELINE_CACHE_HIT_BIT);
    ++count; total_ms += ms; if (ms > max_ms) max_ms = ms;
    if (hit) { ++hits; hit_ms += ms; }
    if (!valid) ++unknown;
    if (count % 50 == 0 || ms > 30)
        log("RDVK_PIPELINE_STATS n=%llu ms=%.1f max_ms=%.1f cache_hits=%llu hit_ms=%.1f no_feedback=%llu last_ms=%.1f",
            (unsigned long long)count, total_ms, max_ms, (unsigned long long)hits, hit_ms, (unsigned long long)unknown, ms);
}
std::string cache_path;             /* pipeline_cache_init; the file of this driver */
cache_file::Owner cache_owner;
std::atomic<bool> cache_dropped{false};
std::atomic<uint32_t> cache_mark{0};   /* in the file's header: the list whose recipes are all in this data (library_jobs) */
}  // namespace

void pipeline_warm_present(bool world) {
    std::lock_guard lock(pacing.mutex);
    pacing.available = !pacing.creating;
    if (!world || pacing.available) pacing.wake.notify_one();
    async_note_present();
}

void pipeline_cache_init() {
    VkPhysicalDeviceProperties props{};
    vk.vkGetPhysicalDeviceProperties(gpu.physical, &props);
    cache_owner = {props.vendorID, props.deviceID, gpu.caps.driver_id, {}};
    memcpy(cache_owner.uuid, props.pipelineCacheUUID, 16);
    cache_path = cache_file::choose(host->files_dir, cache_owner);
    const char* state;
    uint32_t mark;
    std::vector<uint8_t> data = cache_file::load(cache_path, cache_owner, &state, &mark);
    VkPipelineCacheCreateInfo info{VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO};
    info.initialDataSize = data.size();
    info.pInitialData = data.empty() ? nullptr : data.data();
    if (vk.vkCreatePipelineCache(gpu.device, &info, nullptr, &cache) != VK_SUCCESS) {
        info.initialDataSize = 0; info.pInitialData = nullptr;
        vk_check(vk.vkCreatePipelineCache(gpu.device, &info, nullptr, &cache), "vkCreatePipelineCache");
    }
    size_t accepted = 0;
    vk.vkGetPipelineCacheData(gpu.device, cache, &accepted, nullptr);
    if (accepted >= data.size() / 2) cache_mark = mark;
    uint32_t header[8] = {};
    if (data.size() >= 32) memcpy(header, data.data(), 32);
    uint32_t uuid[4]; memcpy(uuid, props.pipelineCacheUUID, 16);
    /* accepted_bytes ~ loaded_bytes: the driver took the data; a tiny value: it rejected it. */
    log("RDVK_PIPELINE_CACHE loaded_bytes=%zu accepted_bytes=%zu file_uuid=%08x%08x device_uuid=%08x%08x file=%s state=%s", data.size(), accepted,
        header[4], header[5], uuid[0], uuid[1], strrchr(cache_path.c_str(), '/') + 1, state);
    /* load() emptied a file without a header. The driver took its data, so write it back now: a game that is closed
     * before the first save in play would otherwise lose the APK's seed for good. */
    if (!strcmp(state, "bare")) std::thread([] { native_worker("rdvk-cache"); pipeline_cache_save(); }).detach();
}

static uint64_t steady_ms() { timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return uint64_t(t.tv_sec) * 1000 + uint64_t(t.tv_nsec) / 1000000; }

bool pipeline_cache_save() {
    static std::mutex save_mutex;
    std::lock_guard save_lock(save_mutex);
    if (!cache || cache_dropped) return false;
    size_t size = 0;
    if (vk.vkGetPipelineCacheData(gpu.device, cache, &size, nullptr) != VK_SUCCESS || !size) return false;
    std::vector<uint8_t> data(size);
    if (vk.vkGetPipelineCacheData(gpu.device, cache, &size, data.data()) != VK_SUCCESS) return false;
    /* The driver hands out the same bytes when a new pipeline shared all its shaders with older ones. */
    static uint64_t written_sum;
    static size_t written_size;
    static uint32_t written_mark;
    const uint64_t sum = cache_file::checksum(data.data(), size);
    const uint32_t mark = cache_mark;
    if (size == written_size && sum == written_sum && mark == written_mark) return true;
    const uint64_t start = steady_ms();
    const bool ok = cache_file::save(cache_path, cache_owner, data.data(), size, cache_dropped, mark);
    if (ok) { written_size = size; written_sum = sum; written_mark = mark; }
    log("RDVK_PIPELINE_CACHE saved=%d bytes=%zu ms=%llu", int(ok), size, (unsigned long long)(steady_ms() - start));
    return ok;
}

/* In play, on its own thread.  The file is 11 MB; written every 600 frames (161 MB in five minutes on the Adreno 650) it
 * kept the storage so busy that the threads of the game stood still in their own small writes.  So one minute after the
 * first new pipeline, then at most every five minutes, and at once when the player leaves the game (HOME, Recents). */
bool pipeline_cache_save_later() {
    static std::atomic<uint64_t> last{0};
    static auto resumed = reinterpret_cast<int (*)()>(dlsym(RTLD_DEFAULT, "prey_android_resumed"));
    const uint64_t due = last ? last + 300000 : steady_ms() + 60000;
    while (steady_ms() < due && !cache_dropped && (!resumed || resumed())) usleep(500000);
    /* Keep the pending count on this worker. Retry at most once per minute on a full disk. */
    while (!cache_dropped) {
        if (pipeline_cache_save()) {
            last = steady_ms();
            return true;
        }
        const uint64_t retry = steady_ms() + 60000;
        while (!cache_dropped && steady_ms() < retry) usleep(500000);
    }
    return false;
}

void pipeline_cache_drop() {
    if (cache_path.empty()) return;   /* the device was lost before the cache was read */
    cache_file::drop(cache_path, cache_dropped);
    log("RDVK_PIPELINE_CACHE dropped file=%s", strrchr(cache_path.c_str(), '/') + 1);
}

const PipelineLayout* pipeline_layout(const Shader* const* shaders, uint32_t count, bool compute) {
    std::vector<LayoutEntry> entries;
    for (uint32_t i = 0; i < count; ++i) {
        const Shader* s = shaders[i];
        if (!s) continue;
        for (const Shader::BindingInfo& b : s->bindings) {
            auto it = std::find_if(entries.begin(), entries.end(), [&](const LayoutEntry& e) { return e.binding == b.binding; });
            if (it != entries.end()) { it->stages |= s->stage; continue; }
            LayoutEntry e{b.binding, b.type, VkShaderStageFlags(s->stage), uint8_t(engine_stage(s->stage)), b.space, uint8_t(b.slot), b.view, nullptr};
            e.oversized = b.oversized; e.page = b.page;
            if (b.space == 0 && b.slot == 14) e.icb = s;
            entries.push_back(e);
        }
    }
    std::sort(entries.begin(), entries.end(), [](const LayoutEntry& a, const LayoutEntry& b) { return a.binding < b.binding; });
    uint64_t key = compute ? 7 : 3;
    for (const LayoutEntry& e : entries) {
        // The cached entries drive descriptor writes, not just Vulkan layout creation.
        // Identical binding numbers may have different engine slots or image view types.
        uint64_t words[] = {e.binding, uint64_t(e.type), e.stages, uint64_t(uintptr_t(e.icb)),
                            uint64_t(e.view), e.slot, e.space, uint64_t(e.stage), uint64_t(e.oversized), e.page};
        for (uint64_t w : words) { key ^= w; key *= 1099511628211ull; }
    }
    std::lock_guard lock(mutex);
    auto found = layouts.find(key);
    if (found != layouts.end()) return found->second;
    auto* layout = new PipelineLayout();
    layout->entries = entries;
    layout->key = key;
    std::vector<VkDescriptorSetLayoutBinding> bindings;
    for (const LayoutEntry& e : entries) {
        VkDescriptorSetLayoutBinding b{};
        b.binding = e.binding; b.descriptorType = e.type; b.descriptorCount = 1; b.stageFlags = e.stages;
        bindings.push_back(b);
        layout->spaces |= 1u << (e.stage * 5 + e.space);
    }
    layout->push = gpu.caps.push_descriptor && bindings.size() <= gpu.caps.max_push_descriptors;
    VkDescriptorSetLayoutCreateInfo set{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    set.flags = layout->push ? VK_DESCRIPTOR_SET_LAYOUT_CREATE_PUSH_DESCRIPTOR_BIT_KHR : 0;
    set.bindingCount = uint32_t(bindings.size());
    set.pBindings = bindings.data();
    vk_check(vk.vkCreateDescriptorSetLayout(gpu.device, &set, nullptr, &layout->set_layout), "vkCreateDescriptorSetLayout");
    VkPushConstantRange push{VK_SHADER_STAGE_FRAGMENT_BIT, 0, 4};
    VkPipelineLayoutCreateInfo info{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    info.setLayoutCount = 1;
    info.pSetLayouts = &layout->set_layout;
    info.pushConstantRangeCount = compute ? 0 : 1;
    info.pPushConstantRanges = &push;
    vk_check(vk.vkCreatePipelineLayout(gpu.device, &info, nullptr, &layout->layout), "vkCreatePipelineLayout");
    layouts.emplace(key, layout);
    return layout;
}

/* A pipeline of the prebuild: was it in the driver's cache?
 * Turnip never reports a hit: a pipeline out of the cache takes it 0.7 ms, a compile 110 ms on average. */
static void library_note(VkPipeline pipeline, double ms, const VkPipelineCreationFeedback& feedback) {
    library_by_time = gpu.caps.driver_id == VK_DRIVER_ID_MESA_TURNIP || !(feedback.flags & VK_PIPELINE_CREATION_FEEDBACK_VALID_BIT);
    library_hit = library_by_time ? ms < 5 : (feedback.flags & VK_PIPELINE_CREATION_FEEDBACK_APPLICATION_PIPELINE_CACHE_HIT_BIT) != 0;
    if (pipeline && !library_hit) { std::lock_guard lock(mutex); ++g_ctx.pipelines_created; }   /* the cache file has something to save */
}

VkPipeline graphics_pipeline(const GraphicsKey& key, const PipelineLayout* layout, const InputLayout* input, const BlendState* blend, bool* created, bool defer, bool* deferred) {
    if (deferred) *deferred = false;
    {
        std::lock_guard lock(mutex);
        auto it = graphics.find(key);
        if (it != graphics.end()) return it->second;
    }
    /* Optional stages (external-theories T02 b): without the feature such draws are skipped. */
    bool uses_gs = key.shader[GS] != nullptr, uses_tess = key.shader[HS] || key.shader[DS];
    if ((uses_gs && !gpu.caps.geometry) || (uses_tess && !gpu.caps.tessellation)) {
        if (first_time(uses_gs ? "pipeline_gs" : "pipeline_tess"))
            log("RDVK_FALLBACK %s shaders unsupported by this driver: their draws are skipped (vs=%s)", uses_gs ? "geometry" : "tessellation",
                key.shader[VS] ? key.shader[VS]->name : "-");
        if (library_build) return VK_NULL_HANDLE;
        std::lock_guard lock(mutex);
        graphics.emplace(key, VK_NULL_HANDLE);
        async_forget(key);
        return VK_NULL_HANDLE;
    }
    if (defer && async_defer(key, layout, input, blend)) {
        if (deferred) *deferred = true;
        return VK_NULL_HANDLE;
    }
    VkPipelineShaderStageCreateInfo stages[5];
    const uint32_t ssdo_ratio[] = {key.ssdo_scale[0] ? key.ssdo_scale[0] : 0x3f800000u,
                                   key.ssdo_scale[1] ? key.ssdo_scale[1] : 0x3f800000u,
                                   uint32_t(key.ssdo_scale[0] || key.ssdo_scale[1])};
    const VkSpecializationMapEntry ssdo_entries[] = {{4000, 0, 4}, {4001, 4, 4}, {4002, 8, 4}};
    const VkSpecializationInfo ssdo_spec{3, ssdo_entries, sizeof(ssdo_ratio), ssdo_ratio};
    uint32_t stage_count = 0;
    for (const Shader* s : key.shader) {
        if (!s) continue;
        VkPipelineShaderStageCreateInfo& st = stages[stage_count++];
        st = VkPipelineShaderStageCreateInfo{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};
        st.stage = s->stage; st.module = s->module; st.pName = "main";
        if (s->stage == VK_SHADER_STAGE_FRAGMENT_BIT && ssdo::shader(s->hash)) st.pSpecializationInfo = &ssdo_spec;
    }
    VkVertexInputBindingDescription vb[16];
    VkVertexInputAttributeDescription va[32];
    uint32_t vb_count = 0, va_count = 0;
    if (input) {
        for (const auto& b : input->bindings) {
            if (vb_count >= 16) break;
            vb[vb_count++] = VkVertexInputBindingDescription{b.binding, 0, b.instanced ? VK_VERTEX_INPUT_RATE_INSTANCE : VK_VERTEX_INPUT_RATE_VERTEX};
        }
        for (const auto& a : input->attributes) {
            if (va_count >= 32) break;
            va[va_count++] = VkVertexInputAttributeDescription{a.location, a.binding, a.format, a.offset};
        }
    }
    VkPipelineVertexInputStateCreateInfo vertex{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    vertex.vertexBindingDescriptionCount = vb_count; vertex.pVertexBindingDescriptions = vb;
    vertex.vertexAttributeDescriptionCount = va_count; vertex.pVertexAttributeDescriptions = va;
    static const VkPrimitiveTopology classes[] = {VK_PRIMITIVE_TOPOLOGY_POINT_LIST, VK_PRIMITIVE_TOPOLOGY_LINE_LIST,
                                                  VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, VK_PRIMITIVE_TOPOLOGY_PATCH_LIST};
    VkPipelineInputAssemblyStateCreateInfo assembly{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
    assembly.topology = classes[std::min(key.topology_class, 3u)];
    VkPipelineTessellationStateCreateInfo tess{VK_STRUCTURE_TYPE_PIPELINE_TESSELLATION_STATE_CREATE_INFO};
    tess.patchControlPoints = std::max(1u, key.patch_points);
    VkPipelineViewportStateCreateInfo viewport{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
    VkPipelineRasterizationDepthClipStateCreateInfoEXT clip{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_DEPTH_CLIP_STATE_CREATE_INFO_EXT};
    clip.depthClipEnable = key.depth_clip;
    VkPipelineRasterizationStateCreateInfo raster{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO,
                                                  gpu.caps.depth_clip ? &clip : nullptr};
    raster.depthClampEnable = key.depth_clamp && gpu.caps.depth_clamp;
    if (!gpu.caps.depth_clip) {
        /* Without VK_EXT_depth_clip_enable clamping is what disables clipping (as in DXVK). */
        raster.depthClampEnable = !key.depth_clip && gpu.caps.depth_clamp;
        if (!key.depth_clip && first_time("depth_clip"))
            log("RDVK_FALLBACK no VK_EXT_depth_clip_enable: DepthClipEnable=FALSE drawn with depth clamp=%d", int(gpu.caps.depth_clamp));
    }
    raster.polygonMode = VK_POLYGON_MODE_FILL;
    raster.lineWidth = 1.0f;
    VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
    ms.rasterizationSamples = VkSampleCountFlagBits(key.samples);
    VkSampleMask mask = key.sample_mask;
    ms.pSampleMask = &mask;
    ms.alphaToCoverageEnable = blend ? blend->desc.AlphaToCoverageEnable : VK_FALSE;
    VkPipelineDepthStencilStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
    ds.depthCompareOp = VK_COMPARE_OP_ALWAYS;
    ds.minDepthBounds = 0; ds.maxDepthBounds = 1;
    VkPipelineColorBlendAttachmentState attachments[8];
    for (uint32_t i = 0; i < key.color_count; ++i) {
        if (blend) attachments[i] = blend->attachments[i];
        else { attachments[i] = VkPipelineColorBlendAttachmentState{}; attachments[i].colorWriteMask = 0xF; }
    }
    if (!gpu.caps.independent_blend && key.color_count > 1) {
        bool differ = false;
        for (uint32_t i = 1; i < key.color_count; ++i) differ |= memcmp(&attachments[i], &attachments[0], sizeof(attachments[0])) != 0;
        if (differ) {
            if (first_time("independent_blend")) log("RDVK_FALLBACK independentBlend unsupported: every target uses the blend state of target 0");
            for (uint32_t i = 1; i < key.color_count; ++i) attachments[i] = attachments[0];
        }
    }
    auto single_source = [](VkBlendFactor f) {
        switch (f) {
        case VK_BLEND_FACTOR_SRC1_COLOR: return VK_BLEND_FACTOR_SRC_COLOR;
        case VK_BLEND_FACTOR_ONE_MINUS_SRC1_COLOR: return VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR;
        case VK_BLEND_FACTOR_SRC1_ALPHA: return VK_BLEND_FACTOR_SRC_ALPHA;
        case VK_BLEND_FACTOR_ONE_MINUS_SRC1_ALPHA: return VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        default: return f;
        }
    };
    bool dual_source = false;
    for (uint32_t i = 0; i < key.color_count; ++i) {
        const auto& a = attachments[i];
        dual_source |= a.blendEnable && (single_source(a.srcColorBlendFactor) != a.srcColorBlendFactor ||
            single_source(a.dstColorBlendFactor) != a.dstColorBlendFactor ||
            single_source(a.srcAlphaBlendFactor) != a.srcAlphaBlendFactor ||
            single_source(a.dstAlphaBlendFactor) != a.dstAlphaBlendFactor);
    }
    VkShaderModule fragment_module = VK_NULL_HANDLE;
    auto fragment_code = [&](const std::vector<uint32_t>& code, bool optional = false) {
        VkShaderModuleCreateInfo ci{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
        ci.codeSize = code.size() * sizeof(uint32_t);
        ci.pCode = code.data();
        const VkResult result = vk.vkCreateShaderModule(gpu.device, &ci, nullptr, &fragment_module);
        if (optional && result != VK_SUCCESS) return false;
        vk_check(result, "vkCreateShaderModule(fragment)");
        for (uint32_t i = 0; i < stage_count; ++i)
            if (stages[i].stage == VK_SHADER_STAGE_FRAGMENT_BIT) stages[i].module = fragment_module;
        return true;
    };
    /* No dualSrcBlend: the single draw that blends in the shader, or one of the two draws (dual_source.h). */
    const DualPass dual_pass = blend && key.color_count == 1 && key.shader[PS] ? dual_pass_of(blend->attachments) : DualPass::None;
    if (dual_pass != DualPass::None) {
        auto code = key.shader[PS]->spirv();
        if (tile_pass(dual_pass)) {
            if (!gpu.caps.tile_color || !tile_target(key.color[0], key.samples, ms.alphaToCoverageEnable) ||
                !select_dual_pass(code, dual_pass, tile_format(key.color[0]) == TileFormat::Unorm) || !fragment_code(code, true)) {
                diag(Diag::Src1, "tile rewrite or module failed shader=%s", key.shader[PS]->name);
                /* The game's shader must not run under this key: it would not blend.  The draw falls back (prepare_draw). */
                if (!warming) {
                    std::lock_guard lock(mutex);
                    if (!compiling.count(key)) graphics.emplace(key, VK_NULL_HANDLE);
                }
                async_forget(key);
                return VK_NULL_HANDLE;
            }
        } else if (select_dual_pass(code, dual_pass)) fragment_code(code);
        else diag(Diag::Src1, "shader=%s has no two outputs for dual-source pass %u", key.shader[PS]->name, unsigned(dual_pass));
    }
    if (dual_source) {
        const Shader* ps = key.shader[PS];
        if (key.color_count == 1 && ps) {
            auto code = ps->spirv();
            if (remap_dual_source(code)) {
                fragment_code(code);
                diag(Diag::Src1, "shader=%s o1_location=0 index=1", ps->name);
            }
        }
        if (!fragment_module) {
            diag(Diag::Src1, "shader=%s incompatible outputs: using source 0", ps ? ps->name : "-");
            for (uint32_t i = 0; i < key.color_count; ++i) {
                auto& a = attachments[i];
                a.srcColorBlendFactor = single_source(a.srcColorBlendFactor);
                a.dstColorBlendFactor = single_source(a.dstColorBlendFactor);
                a.srcAlphaBlendFactor = single_source(a.srcAlphaBlendFactor);
                a.dstAlphaBlendFactor = single_source(a.dstAlphaBlendFactor);
            }
        }
    }
    VkPipelineColorBlendStateCreateInfo cb{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
    cb.attachmentCount = key.color_count; cb.pAttachments = attachments;
    std::vector<VkDynamicState> dynamic = {
        VK_DYNAMIC_STATE_VIEWPORT_WITH_COUNT, VK_DYNAMIC_STATE_SCISSOR_WITH_COUNT, VK_DYNAMIC_STATE_CULL_MODE,
        VK_DYNAMIC_STATE_FRONT_FACE, VK_DYNAMIC_STATE_PRIMITIVE_TOPOLOGY, VK_DYNAMIC_STATE_DEPTH_TEST_ENABLE,
        VK_DYNAMIC_STATE_DEPTH_WRITE_ENABLE, VK_DYNAMIC_STATE_DEPTH_COMPARE_OP, VK_DYNAMIC_STATE_STENCIL_TEST_ENABLE,
        VK_DYNAMIC_STATE_STENCIL_OP, VK_DYNAMIC_STATE_STENCIL_COMPARE_MASK, VK_DYNAMIC_STATE_STENCIL_WRITE_MASK,
        VK_DYNAMIC_STATE_STENCIL_REFERENCE, VK_DYNAMIC_STATE_DEPTH_BIAS, VK_DYNAMIC_STATE_DEPTH_BIAS_ENABLE,
        VK_DYNAMIC_STATE_BLEND_CONSTANTS, VK_DYNAMIC_STATE_VERTEX_INPUT_BINDING_STRIDE};
    VkPipelineDynamicStateCreateInfo dyn{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
    dyn.dynamicStateCount = uint32_t(dynamic.size()); dyn.pDynamicStates = dynamic.data();
    VkPipelineRenderingCreateInfo rendering{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
    rendering.colorAttachmentCount = key.color_count;
    rendering.pColorAttachmentFormats = key.color;
    rendering.depthAttachmentFormat = key.depth;
    rendering.stencilAttachmentFormat = key.stencil ? key.depth : VK_FORMAT_UNDEFINED;
    VkGraphicsPipelineCreateInfo info{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, &rendering};
    info.stageCount = stage_count; info.pStages = stages;
    info.pVertexInputState = &vertex; info.pInputAssemblyState = &assembly;
    info.pTessellationState = key.topology_class == 3 ? &tess : nullptr;
    info.pViewportState = &viewport; info.pRasterizationState = &raster; info.pMultisampleState = &ms;
    info.pDepthStencilState = &ds; info.pColorBlendState = &cb; info.pDynamicState = &dyn;
    info.layout = layout->layout;
    VkPipeline pipeline = VK_NULL_HANDLE;
    /* Creation feedback (Vulkan 1.3 core): was the pipeline served by the VkPipelineCache? */
    VkPipelineCreationFeedback feedback{};
    VkPipelineCreationFeedbackCreateInfo feedback_info{VK_STRUCTURE_TYPE_PIPELINE_CREATION_FEEDBACK_CREATE_INFO};
    feedback_info.pPipelineCreationFeedback = &feedback;
    feedback_info.pNext = info.pNext;
    info.pNext = &feedback_info;
    if (warming && !library_build) warm_begin_create();
    if (!library_build) {
        std::unique_lock lock(mutex);
        // A draw that exhausted its deferral budget may already have a worker in the driver.
        // Reuse its result. A failed warm build leaves the key free for the draw to retry.
        compile_finished.wait(lock, [&] { return !compiling.count(key); });
        auto found = graphics.find(key);
        if (found != graphics.end()) {
            lock.unlock();
            if (fragment_module) vk.vkDestroyShaderModule(gpu.device, fragment_module, nullptr);
            if (warming) warm_end_create();
            return found->second;
        }
        compiling.insert(key);
    }
    timespec t0, t1;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    VkResult r = vk.vkCreateGraphicsPipelines(gpu.device, cache, 1, &info, nullptr, &pipeline);
    clock_gettime(CLOCK_MONOTONIC, &t1);
    pipeline_stat((t1.tv_sec - t0.tv_sec) * 1e3 + (t1.tv_nsec - t0.tv_nsec) / 1e6, feedback);
    {   /* Diagnostics (W141): debug.prey.rdvk_pipelog=1 logs every real pipeline create with its stages. */
        static const bool pipelog = property("debug.prey.rdvk_pipelog") == "1";
        if (pipelog)
            log("RDVK_PIPELOG r=%d warm=%d async=%d vs=%s hs=%s ds=%s gs=%s ps=%s colors=%u depth=%d inputs=%zu",
                int(r), int(warming), int(async_build), key.shader[0] ? key.shader[0]->name : "-",
                key.shader[1] ? key.shader[1]->name : "-", key.shader[2] ? key.shader[2]->name : "-",
                key.shader[3] ? key.shader[3]->name : "-", key.shader[4] ? key.shader[4]->name : "-",
                key.color_count, int(key.depth), input ? input->attributes.size() : size_t(0));
    }
    if (warming && !library_build) warm_end_create();
    if (fragment_module) vk.vkDestroyShaderModule(gpu.device, fragment_module, nullptr);
    /* Mali can return VK_INCOMPLETE with a valid pipeline (external-theories T05 b): accepted. */
    if (r > VK_SUCCESS && pipeline && first_time("pipeline_result")) log("RDVK_PIPELINE_RESULT %s with a valid pipeline: accepted", vk_result(r));
    if (r == VK_ERROR_DEVICE_LOST) vk_check(r, "vkCreateGraphicsPipelines");   /* does not return */
    if (r < VK_SUCCESS || !pipeline) {
        diag(Diag::Pipeline, "RDVK_PIPELINE_FAILED %s vs=%s ps=%s colors=%u depth=%d", vk_result(r), key.shader[0] ? key.shader[0]->name : "-",
            key.shader[4] ? key.shader[4]->name : "-", key.color_count, int(key.depth));
        pipeline = VK_NULL_HANDLE;
    }
    if (library_build) {
        library_note(pipeline, (t1.tv_sec - t0.tv_sec) * 1e3 + (t1.tv_nsec - t0.tv_nsec) / 1e6, feedback);
        return pipeline;
    }
    {
        std::lock_guard lock(mutex);
        compiling.erase(key);
        compile_finished.notify_all();
        if (warming && !pipeline) return VK_NULL_HANDLE;
        graphics.emplace(key, pipeline);
        if (created) *created = true;
        ++g_ctx.pipelines_created;
    }
    async_forget(key);
    if (pipeline && !warming) warm_record(key, input, blend);
    return pipeline;
}

/* What a dispatch needs from the driver; also for the prebuild (library_compute), so both ask for the same pipeline. */
static VkPipeline create_compute(const Shader* cs, const PipelineLayout* layout, VkPipelineCreationFeedback* feedback) {
    /* Vulkan once demanded exactly one stage entry here. ARM's r44p1 writes to it without a look at the count (e10
     * crashed in its first compute pipeline with none). */
    VkPipelineCreationFeedback stage_feedback{};
    VkPipelineCreationFeedbackCreateInfo feedback_info{VK_STRUCTURE_TYPE_PIPELINE_CREATION_FEEDBACK_CREATE_INFO};
    feedback_info.pPipelineCreationFeedback = feedback;
    feedback_info.pipelineStageCreationFeedbackCount = 1;
    feedback_info.pPipelineStageCreationFeedbacks = &stage_feedback;
    VkComputePipelineCreateInfo info{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
    info.pNext = &feedback_info;
    /* debug.prey.rdvk_tile_rows: vkCmdDispatchBase needs this bit so SV_GroupID includes the base.
     * Only the tiled-lighting hash; other compute pipelines stay without it. */
    if (cs->hash == 0x2288b5fdd3cc0304ull && gpu.caps.dispatch_base)
        info.flags |= VK_PIPELINE_CREATE_DISPATCH_BASE_BIT;
    info.stage = VkPipelineShaderStageCreateInfo{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};
    info.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT; info.stage.module = cs->module; info.stage.pName = "main";
    info.layout = layout->layout;
    VkPipeline pipeline = VK_NULL_HANDLE;
    VkShaderModule replacement = VK_NULL_HANDLE;
    VkResult r = tile_light_module(cs, &replacement);
    if (r == VK_SUCCESS && replacement) {
        info.stage.module = replacement;
        r = vk.vkCreateComputePipelines(gpu.device, cache, 1, &info, nullptr, &pipeline);
        vk.vkDestroyShaderModule(gpu.device, replacement, nullptr);
    }
    if (r == VK_ERROR_DEVICE_LOST) vk_check(r, "vkCreateComputePipelines");
    if (r < VK_SUCCESS || !pipeline) {   /* VK_INCOMPLETE with a pipeline is one: see graphics_pipeline */
        if (r != VK_SUCCESS || replacement)
            log("RDVK_TILE_LIGHT event=fallback result=%d hash=%016llx", int(r), (unsigned long long)cs->hash);
        info.stage.module = cs->module;
        pipeline = VK_NULL_HANDLE;
        r = vk.vkCreateComputePipelines(gpu.device, cache, 1, &info, nullptr, &pipeline);
        if (r == VK_ERROR_DEVICE_LOST) vk_check(r, "vkCreateComputePipelines");
        if (r < VK_SUCCESS || !pipeline) {
            /* Remember it: a shader this driver always rejects must not be compiled again at every dispatch. */
            diag(Diag::Pipeline, "RDVK_COMPUTE_PIPELINE_FAILED %s %s", vk_result(r), cs->name);
            pipeline = VK_NULL_HANDLE;
        }
    }
    return pipeline;
}

VkPipeline compute_pipeline(const Shader* cs, const PipelineLayout* layout) {
    {
        std::lock_guard lock(mutex);
        auto it = computes.find(cs);
        if (it != computes.end()) return it->second;
    }
    VkPipelineCreationFeedback feedback{};
    const auto t0 = std::chrono::steady_clock::now();
    VkPipeline pipeline = create_compute(cs, layout, &feedback);
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    pipeline_stat(ms, feedback);
    if (ms > 20)   /* a dispatch cannot be left out: the frame stood still for it */
        log("RDVK_COMPUTE_COMPILE shader=%s ms=%.1f cache_hit=%d texel_slots=%zu", cs->name, ms,
            int((feedback.flags & VK_PIPELINE_CREATION_FEEDBACK_APPLICATION_PIPELINE_CACHE_HIT_BIT) != 0), cs->texel_slots.size());
    if (pipeline) warm_record_compute(cs);
    std::lock_guard lock(mutex);
    computes.emplace(cs, pipeline);
    ++g_ctx.pipelines_created;   /* the cache file has something to save */
    return pipeline;
}

void warm_shader_destroyed(Shader* s);
void pipelines_forget_shader(Shader* s) {
    warm_shader_destroyed(s);
    std::lock_guard lock(mutex);
    for (auto it = graphics.begin(); it != graphics.end();) {
        bool uses = false;
        for (const Shader* k : it->first.shader) uses |= k == s;
        if (uses) {
            VkPipeline p = it->second;
            if (p) gpu.defer([p] { vk.vkDestroyPipeline(gpu.device, p, nullptr); });
            it = graphics.erase(it);
        } else ++it;
    }
    auto c = computes.find(s);
    if (c != computes.end()) {
        VkPipeline p = c->second;
        if (p) gpu.defer([p] { vk.vkDestroyPipeline(gpu.device, p, nullptr); });
        computes.erase(c);
    }
}
/* ------------------------------------------------------------------ pipeline warm list */
namespace {
enum class WarmResult { Pending, Built, Cached, VariantFailed, PipelineFailed, Recorded };
struct WarmRecord {
    std::vector<texel::Slot> slots[5];
    uint64_t shader[5] = {};          /* DXBC fnv (Shader::hash) per stage, 0 = none */
    GraphicsKey key;                  /* shader pointers filled in at build time */
    std::vector<InputLayout::Attribute> attributes;
    std::vector<InputLayout::Binding> bindings;
    bool has_input = false, has_blend = false;
    uint32_t alpha_to_coverage = 0;
    VkPipelineColorBlendAttachmentState attachments[8]{};
    WarmResult result = WarmResult::Pending;
    bool priority = false;
    bool queued = false;
    bool skip = false;                /* it crashed the driver in an earlier start (prebuild_guard.h) */
    bool other_form = false;          /* this GPU draws the same recipe with words (warm_forms) */
    uint64_t generation = 0;
};
struct WarmCompute { uint64_t shader = 0; std::vector<texel::Slot> slots; };   /* the driver's cache gets it from the prebuild */
struct Warm {
    std::mutex m;
    std::condition_variable wake;
    bool started = false;
    std::vector<WarmRecord> records;
    std::vector<WarmCompute> computes;
    std::unordered_map<uint64_t, std::vector<uint32_t>> by_shader;   /* shader hash -> records */
    std::unordered_set<uint64_t> known;                               /* payload hashes on file */
    std::unordered_map<uint64_t, std::vector<Shader*>> live;  /* base objects only, newest first choice */
    std::set<std::array<uint64_t, 5>> priority_stages;
    std::deque<uint32_t> queue;
    AppendFile append;                              /* the warm list's thread only, once it runs */
    std::vector<std::vector<uint8_t>> unwritten;    /* whole records for it */
    size_t loaded = 0, duplicates = 0, invalid = 0, remapped = 0;
    bool stats_dirty = true;
    size_t prepared = 0;
    bool in_flight = false;
    bool complete = false;                    /* the driver has built all the shipped recipes: the warm list needs no note */
    int64_t building[4] = {-1, -1, -1, -1};   /* the record in work: 0-2 the prebuild's workers, 3 the warm list's thread */
    bool built_now(uint32_t index) const { return std::find(building, building + 4, int64_t(index)) != building + 4; }
    std::chrono::steady_clock::time_point arrival{};   /* the game created a shader */
};
Warm& warm() { static Warm w; return w; }
bool warm_prepared(WarmResult result) {
    return result == WarmResult::Built || result == WarmResult::Cached || result == WarmResult::Recorded;
}
/* O(1), under w.m; the UI reads only the host's atomic snapshot. */
void warm_publish(const Warm& w) {
    constexpr uint64_t mask = (uint64_t(1) << 30) - 1;
    shader_progress_snapshot.store((uint64_t(w.records.size()) & mask) | ((uint64_t(w.prepared) & mask) << 30)
        | (w.in_flight || !w.queue.empty() ? uint64_t(1) << 60 : 0), std::memory_order_relaxed);
}
constexpr uint32_t kWarmMagic = 0x4D575052u;   /* "RPWM" */

uint64_t fnv_bytes(const void* data, size_t size) {
    const uint8_t* b = static_cast<const uint8_t*>(data);
    uint64_t h = 1469598103934665603ull;
    for (size_t i = 0; i < size; ++i) { h ^= b[i]; h *= 1099511628211ull; }
    return h;
}

std::vector<uint8_t> warm_serialize(const WarmRecord& r) {
    std::vector<uint8_t> out;
    auto put = [&](const void* v, size_t n) { const uint8_t* b = static_cast<const uint8_t*>(v); out.insert(out.end(), b, b + n); };
    auto u32 = [&](uint32_t v) { put(&v, 4); };
    put(r.shader, sizeof(r.shader));
    put(&r.key.input, 8); put(&r.key.blend, 8);
    for (VkFormat f : r.key.color) u32(uint32_t(f));
    u32(uint32_t(r.key.depth)); u32(r.key.color_count); u32(r.key.samples); u32(r.key.topology_class);
    u32(r.key.patch_points); u32(r.key.sample_mask); u32(r.key.depth_clamp); u32(r.key.depth_clip); u32(r.key.stencil);
    u32(r.has_input); u32(uint32_t(r.attributes.size()));
    for (const auto& a : r.attributes) { u32(a.location); u32(a.binding); u32(a.format_dxgi); u32(a.offset); u32(uint32_t(a.format)); }
    u32(uint32_t(r.bindings.size()));
    for (const auto& b : r.bindings) { u32(b.binding); u32(b.instanced); u32(b.step); }
    u32(r.has_blend); u32(r.alpha_to_coverage);
    put(r.attachments, sizeof(r.attachments));
    bool variants = false;
    for (const auto& slots : r.slots) variants |= !slots.empty();
    bool ssdo = r.key.ssdo_scale[0] || r.key.ssdo_scale[1];
    if (variants || ssdo) {
        u32(ssdo ? 2 : 1);  /* v2 adds SSDO extent ratios after the texel slots */
        for (const auto& slots : r.slots) {
            u32(uint32_t(slots.size()));
            for (const auto& slot : slots) {
                u32(slot.binding); u32(slot.format); u32(slot.bias); u32(slot.count); u32(slot.page_elements);
            }
        }
        if (ssdo) { u32(r.key.ssdo_scale[0]); u32(r.key.ssdo_scale[1]); }
    }
    return out;
}

bool warm_parse(const uint8_t* p, size_t n, WarmRecord& r) {
    const uint8_t* end = p + n;
    auto get = [&](void* v, size_t k) { if (size_t(end - p) < k) return false; memcpy(v, p, k); p += k; return true; };
    uint32_t v = 0, count = 0;
    auto u32 = [&](uint32_t& x) { return get(&x, 4); };
    if (!get(r.shader, sizeof(r.shader)) || !get(&r.key.input, 8) || !get(&r.key.blend, 8)) return false;
    for (VkFormat& f : r.key.color) { if (!u32(v)) return false; f = VkFormat(v); }
    if (!u32(v)) return false;
    r.key.depth = VkFormat(v);
    uint32_t* fields[] = {&r.key.color_count, &r.key.samples, &r.key.topology_class, &r.key.patch_points, &r.key.sample_mask,
                          &r.key.depth_clamp, &r.key.depth_clip, &r.key.stencil};
    for (uint32_t* f : fields) if (!u32(*f)) return false;
    if (r.key.color_count > 8) return false;
    if (!u32(v) || !u32(count) || count > 32) return false;
    r.has_input = v != 0;
    r.attributes.resize(count);
    for (auto& a : r.attributes) { uint32_t f; if (!u32(a.location) || !u32(a.binding) || !u32(a.format_dxgi) || !u32(a.offset) || !u32(f)) return false; a.format = VkFormat(f); }
    if (!u32(count) || count > 16) return false;
    r.bindings.resize(count);
    for (auto& b : r.bindings) { uint32_t inst; if (!u32(b.binding) || !u32(inst) || !u32(b.step)) return false; b.instanced = inst != 0; }
    if (!u32(v) || !u32(r.alpha_to_coverage)) return false;
    r.has_blend = v != 0;
    if (!get(r.attachments, sizeof(r.attachments))) return false;
    if (p == end) return true;
    if (!u32(v) || (v != 1 && v != 2)) return false;
    uint32_t extension = v;
    for (int i = 0; i < 5; ++i) {
        if (!u32(count) || count > MAX_SRV + MAX_UAV || (count && !r.shader[i])) return false;
        r.slots[i].resize(count);
        for (auto& slot : r.slots[i]) {
            if (!u32(slot.binding) || !u32(slot.format) || !u32(slot.bias) || !u32(slot.count) ||
                !u32(slot.page_elements) || !slot.count) return false;
        }
    }
    if (extension == 2 && (!u32(r.key.ssdo_scale[0]) || !u32(r.key.ssdo_scale[1]) || !ssdo::shader(r.shader[4]))) return false;
    return p == end;
}

/* A compute recipe has a payload of its own in the same file, always shorter than a graphics recipe: what cannot read
 * it (an older version, tools/shader_seed.py writes the same) counts it as invalid and goes on. */
constexpr uint32_t kComputeMagic = 0x53434452u;   /* "RDCS" */
std::vector<uint8_t> warm_serialize(const WarmCompute& r) {
    std::vector<uint32_t> out = {kComputeMagic, 1, uint32_t(r.shader), uint32_t(r.shader >> 32), uint32_t(r.slots.size())};
    for (const auto& s : r.slots) out.insert(out.end(), {s.binding, s.format, s.bias, s.count, s.page_elements});
    const auto* bytes = reinterpret_cast<const uint8_t*>(out.data());
    return {bytes, bytes + out.size() * 4};
}
bool warm_parse(const uint8_t* p, size_t n, WarmCompute& r) {
    uint32_t head[5];
    if (n < sizeof head) return false;
    memcpy(head, p, sizeof head);
    if (head[0] != kComputeMagic || head[1] != 1 || head[4] > 16 || n != sizeof head + head[4] * 20u) return false;
    r.shader = head[2] | uint64_t(head[3]) << 32;
    r.slots.resize(head[4]);
    for (size_t i = 0; i < r.slots.size(); ++i) {
        uint32_t v[5];
        memcpy(v, p + sizeof head + i * sizeof v, sizeof v);
        auto& s = r.slots[i];
        s.binding = v[0]; s.format = v[1]; s.bias = v[2]; s.count = v[3]; s.page_elements = v[4];
        if (!s.count) return false;
    }
    return r.shader != 0;
}

/* Under w.m. */
void warm_add(Warm& w, WarmRecord&& r) {
    if (warm_prepared(r.result)) ++w.prepared;
    uint32_t index = uint32_t(w.records.size());
    for (uint64_t h : r.shader) if (h) {
        auto& list = w.by_shader[h];
        if (list.empty() || list.back() != index) list.push_back(index);
    }
    w.records.push_back(std::move(r));
}

/* Takes a reference unless the shader is already released to zero (waiting for destroy). */
bool try_ref(Shader* s) {
    int32_t refs = s->refs.load(std::memory_order_acquire);
    while (refs > 0)
        if (s->refs.compare_exchange_weak(refs, refs + 1, std::memory_order_acq_rel)) return true;
    return false;
}

/* Draw-path misses. Two normal-priority threads compile graphics pipelines off the render thread.
 * The warm-list thread stays paced (one create between presents). These threads are not: a camera
 * turn can miss dozens of pipelines in one frame, and an 8-frame cap would force them back onto
 * the render thread if the worker only built one per present. */
constexpr uint64_t kAsyncPendingFrames = 8;
/* A mesh that writes a colour target may stay left out while a worker compiles for it, up to this long:
 * a missing object for a moment instead of a frozen picture (Mali needs 0.3-0.9 s for a large shader). */
constexpr auto kAsyncHold = std::chrono::milliseconds(2000);
struct AsyncJob {
    GraphicsKey key;
    const PipelineLayout* layout = nullptr;
    std::vector<InputLayout::Attribute> attributes;
    std::vector<InputLayout::Binding> bindings;
    bool has_input = false, has_blend = false;
    uint32_t alpha_to_coverage = 0;
    VkPipelineColorBlendAttachmentState attachments[8]{};
    Shader* hold[5] = {};   /* base shader (variant owner) kept alive across the compile */
    uint64_t generation = 0;
};
struct AsyncPending {
    uint64_t frame = 0, generation = 0;
    std::chrono::steady_clock::time_point since{};
    bool queued = false, moved = false;
};
struct AsyncState {
    std::mutex m;
    std::condition_variable wake;
    std::deque<AsyncJob> queue;
    std::unordered_map<GraphicsKey, AsyncPending, KeyHash> pending;
    bool started = false;
    uint64_t queued = 0, skipped = 0, fallbacks = 0, max_pending_frames = 0;
    uint64_t held = 0, moved = 0;   /* draws left out past the 8 frames; queued builds moved to the front */
    double held_ms = 0;             /* the longest time one pipeline kept its draws out */
    double worker_ms = 0;
    uint64_t logged_queued = 0, logged_skipped = 0, logged_fallbacks = 0;
    double logged_worker_ms = 0;
    std::chrono::steady_clock::time_point next_log{};
    std::chrono::steady_clock::time_point active{};   /* the last request of the game, or the end of its build */
};
AsyncState& async_state() { static AsyncState s; return s; }
std::atomic<uint64_t> async_frame{0};

bool async_pipe_on() {
    /* debug.prey.async_pipe: default on. 0 keeps the render thread compiling. Read once, like the other props. */
    static const bool on = property("debug.prey.async_pipe") != "0";
    return on;
}

void async_add_ms(double ms) {
    AsyncState& a = async_state();
    std::lock_guard lock(a.m);
    a.worker_ms += ms;
}

void async_log(AsyncState& a, bool force) {
    using Clock = std::chrono::steady_clock;
    if (!force && Clock::now() < a.next_log) return;
    a.next_log = Clock::now() + std::chrono::seconds(10);
    if (a.queued == a.logged_queued && a.skipped == a.logged_skipped && a.fallbacks == a.logged_fallbacks &&
        a.worker_ms == a.logged_worker_ms) return;
    a.logged_queued = a.queued; a.logged_skipped = a.skipped; a.logged_fallbacks = a.fallbacks; a.logged_worker_ms = a.worker_ms;
    log("RDVK_ASYNC_PIPE queued=%llu skipped=%llu sync_fallback=%llu max_pending_frames=%llu worker_ms=%.1f held_draws=%llu longest_gap_ms=%.0f moved=%llu",
        (unsigned long long)a.queued, (unsigned long long)a.skipped, (unsigned long long)a.fallbacks,
        (unsigned long long)a.max_pending_frames, a.worker_ms, (unsigned long long)a.held, a.held_ms, (unsigned long long)a.moved);
}

/* The game asks for new pipelines, or did a moment ago: a new place, where more will follow. */
bool async_busy() {
    AsyncState& a = async_state();
    std::lock_guard lock(a.m);
    return !a.pending.empty() || std::chrono::steady_clock::now() - a.active < std::chrono::seconds(2);
}

void async_note_present() {
    async_frame.fetch_add(1, std::memory_order_relaxed);
    AsyncState& a = async_state();
    std::lock_guard lock(a.m);
    async_log(a, false);
}

void async_forget(const GraphicsKey& key) {
    AsyncState& a = async_state();
    std::lock_guard lock(a.m);
    if (a.pending.erase(key)) a.active = std::chrono::steady_clock::now();
}

Shader* async_hold(const Shader* s) {
    if (!s) return nullptr;
    /* GraphicsKey stores const Shader*. The refcount is the object's, and a texel variant is owned by its base. */
    Shader* base = const_cast<Shader*>(s->texel_base ? s->texel_base : s);
    return try_ref(base) ? base : nullptr;
}

/* debug.prey.async_cores: the player waits to see what these threads build, so not only the little cores (0). There is no
 * mask without the core of the render thread, which moves; 2 (default) = every core but the fastest: a long compile goes
 * to a free middle core, and to a little one before it pushes the render thread aside. 1 = the middle cores only. */
int async_cores() {
    static const std::string value = property("debug.prey.async_cores");
    return value == "0" ? 0 : value == "1" ? 1 : 2;
}

void async_thread() {
    native_worker("rdvk-pipeline", async_cores());
    AsyncState& a = async_state();
    for (;;) {
        AsyncJob job;
        {
            std::unique_lock lock(a.m);
            a.wake.wait(lock, [&] { return !a.queue.empty(); });
            job = std::move(a.queue.front());
            a.queue.pop_front();
        }
        InputLayout input;
        input.attributes = std::move(job.attributes);
        input.bindings = std::move(job.bindings);
        input.key = job.key.input;
        BlendState blend;
        blend.desc.AlphaToCoverageEnable = job.alpha_to_coverage;
        memcpy(blend.attachments, job.attachments, sizeof(job.attachments));
        blend.key = job.key.blend;
        async_build = true;
        graphics_pipeline(job.key, job.layout, job.has_input ? &input : nullptr, job.has_blend ? &blend : nullptr);
        async_build = false;
        input.magic = 0; blend.magic = 0;
        {
            AsyncState& st = async_state();
            std::lock_guard lock(st.m);
            auto it = st.pending.find(job.key);
            if (it != st.pending.end() && it->second.generation == job.generation) st.pending.erase(it);
        }
        for (Shader* h : job.hold) if (h) release(h);
    }
}

void async_start(AsyncState& a) {
    if (a.started) return;
    a.started = true;
    a.next_log = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    std::thread(async_thread).detach();
    std::thread(async_thread).detach();
}

bool async_hold_on() {
    /* debug.prey.async_hold: default on. 0: every draw waits for its pipeline after kAsyncPendingFrames. Read once.
     * Off where a compile on a worker stops the render thread as well. */
    static const bool on = property("debug.prey.async_hold") != "0";
    return on && !driver_serialized();
}

/* Scene meshes: a colour target, a depth buffer and a vertex layout with a tangent frame (5 attributes or
 * more). Full-screen passes, decal boxes and light volumes have 3 attributes or fewer, and shadow and
 * depth-only passes no colour target: a longer gap in those is a flash over the whole picture. */
bool async_may_hold(const GraphicsKey& key, const InputLayout* input) {
    return key.color_count && key.depth != VK_FORMAT_UNDEFINED && input && input->attributes.size() >= 5;
}

/* True: the draw should skip. False: compile on this thread (switch off, not gameplay, too old, or the shader is going away). */
bool async_defer(const GraphicsKey& key, const PipelineLayout* layout, const InputLayout* input, const BlendState* blend) {
    static bool announced = false;
    if (!announced) {
        announced = true;
        log("RDVK_ASYNC_PIPE enabled=%d threads=2 pending_frames=%llu hold=%d cores=%d", int(async_pipe_on()), (unsigned long long)kAsyncPendingFrames, int(async_hold_on()), async_cores());
    }
    if (!async_pipe_on() || !host->in_gameplay()) return false;
    uint64_t frame = async_frame.load(std::memory_order_relaxed);
    AsyncState& a = async_state();
    std::lock_guard lock(a.m);
    async_start(a);
    const bool may_hold = async_hold_on() && async_may_hold(key, input);
    auto it = a.pending.find(key);
    if (it != a.pending.end()) {
        AsyncPending& p = it->second;
        uint64_t age = frame - p.frame;
        const auto waited = std::chrono::steady_clock::now() - p.since;
        a.held_ms = std::max(a.held_ms, std::chrono::duration<double, std::milli>(waited).count());
        if (age > a.max_pending_frames) a.max_pending_frames = age;
        /* Still behind other builds: next in line, before the frames run out for a draw that cannot be held. */
        if (async_hold_on() && !p.moved && age >= (may_hold ? kAsyncPendingFrames : kAsyncPendingFrames / 2)) {
            p.moved = true;
            auto job = std::find_if(a.queue.begin(), a.queue.end(), [&](const AsyncJob& j) { return j.generation == p.generation; });
            if (job != a.queue.end() && job != a.queue.begin()) {
                std::rotate(a.queue.begin(), job, job + 1);
                ++a.moved;
            }
        }
        if (age >= kAsyncPendingFrames && may_hold && waited < kAsyncHold) {
            ++a.held;
            ++a.skipped;
            return true;
        }
        if (age >= kAsyncPendingFrames) {
            ++a.fallbacks;
            diag(Diag::PipelineFallback, "reason=pending frames=%llu vs=%s", (unsigned long long)age, key.shader[0] ? key.shader[0]->name : "-");
            return false;
        }
        ++a.skipped;
        return true;
    }
    AsyncJob job;
    job.key = key;
    job.layout = layout;
    if (input) { job.has_input = true; job.attributes = input->attributes; job.bindings = input->bindings; }
    if (blend) {
        job.has_blend = true;
        job.alpha_to_coverage = blend->desc.AlphaToCoverageEnable;
        memcpy(job.attachments, blend->attachments, sizeof(job.attachments));
    }
    for (int i = 0; i < 5; ++i) {
        if (!key.shader[i]) continue;
        Shader* h = async_hold(key.shader[i]);
        if (!h) {
            for (Shader* held : job.hold) if (held) release(held);
            diag(Diag::PipelineFallback, "reason=variant_owner stage=%d", i);
            ++a.fallbacks;
            return false;
        }
        job.hold[i] = h;
    }
    AsyncPending pend;
    pend.frame = frame;
    pend.since = std::chrono::steady_clock::now();
    pend.generation = a.queued + 1;   /* unique for this enqueue; a finished job must not clear a later one */
    pend.queued = true;
    job.generation = pend.generation;
    a.pending.emplace(key, pend);
    a.queue.push_back(std::move(job));
    a.active = pend.since;
    ++a.queued;
    ++a.skipped;
    a.wake.notify_one();
    return true;
}

/* Called under w.m when the preferred object for a hash changes. Each index
 * occurs at most once in the queue. A later arrival revisits missing stages. */
void warm_refresh(Warm& w, uint64_t hash) {
    auto it = w.by_shader.find(hash);
    if (it == w.by_shader.end()) return;
    for (uint32_t index : it->second) {
        auto& r = w.records[index];
        ++r.generation;
        if (warm_prepared(r.result)) --w.prepared;
        r.result = WarmResult::Pending;
        if (r.queued || r.skip || r.other_form) continue;
        bool ready = true;
        for (uint64_t h : r.shader) if (h && !w.live.count(h)) ready = false;
        if (ready) {
            r.queued = true;
            if (r.priority) w.queue.push_front(index);
            else w.queue.push_back(index);
        }
    }
    w.stats_dirty = true;
    warm_publish(w);
    w.wake.notify_one();
}

void warm_stats(Warm& w) {
    size_t built = 0, cached = 0, missing = 0, ready = 0, failed = 0, bad_variant = 0, variants = 0, recorded = 0;
    for (const auto& r : w.records) {
        for (const auto& slots : r.slots) if (!slots.empty()) { ++variants; break; }
        switch (r.result) {
        case WarmResult::Pending: if (r.queued) ++ready; else ++missing; break;
        case WarmResult::Built: ++built; break;
        case WarmResult::Cached: ++cached; break;
        case WarmResult::PipelineFailed: ++failed; break;
        case WarmResult::VariantFailed: ++bad_variant; break;
        case WarmResult::Recorded: ++recorded; break;
        }
    }
    log("RDVK_WARM_STATS loaded=%zu built=%zu cached=%zu skipped_missing_shader=%zu pending_ready=%zu "
        "skipped_pipeline=%zu skipped_variant=%zu skipped_duplicate=%zu skipped_invalid=%zu variants=%zu "
        "draw_recorded=%zu remapped=%zu", w.loaded, built, cached, missing, ready, failed, bad_variant,
        w.duplicates, w.invalid, variants, recorded, w.remapped);
    w.stats_dirty = false;
}

/* A variant seed may have been written with another device's paging limits. */
bool replay_slots_supported(const Shader& base, const std::vector<texel::Slot>& slots) {
    if (slots.empty()) return true;
    uint64_t descriptors = 0;
    for (const auto& b : base.bindings) descriptors += b.type == VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    for (const auto& slot : slots) {
        auto it = std::find_if(base.bindings.begin(), base.bindings.end(), [&](const auto& b) {
            return b.binding == slot.binding && (b.type == VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER ||
                                                 b.type == VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER);
        });
        if (it == base.bindings.end()) return false;
        descriptors += 1 + uint64_t(slot.page_elements ? (slot.count - 1) / slot.page_elements : 0);
    }
    return descriptors <= gpu.caps.max_stage_storage_buffers;
}

bool trace_recipes() {
    static const bool enabled = property("debug.prey.rdvk_warmtrace") == "1";
    return enabled;
}

/* The pipeline of a recipe with these shader objects. */
WarmResult warm_build(WarmRecord& r, Shader* const* bases, VkPipeline* out = nullptr) {
    Shader* shaders[5] = {};
    for (int i = 0; i < 5; ++i) {
        if (!bases[i]) continue;
        if (!replay_slots_supported(*bases[i], r.slots[i])) return WarmResult::VariantFailed;
        shaders[i] = shader_texel_variant(bases[i], r.slots[i]);
        if (!shaders[i]) return WarmResult::VariantFailed;
        r.key.shader[i] = shaders[i];
    }
    InputLayout input;
    input.attributes = r.attributes; input.bindings = r.bindings; input.key = r.key.input;
    BlendState blend;
    blend.desc.AlphaToCoverageEnable = r.alpha_to_coverage;
    memcpy(blend.attachments, r.attachments, sizeof(r.attachments));
    blend.key = r.key.blend;
    const PipelineLayout* layout = pipeline_layout(shaders, 5, false);
    bool created = false;
    VkPipeline p = graphics_pipeline(r.key, layout, r.has_input ? &input : nullptr,
                                     r.has_blend ? &blend : nullptr, &created);
    input.magic = 0; blend.magic = 0;
    if (out) *out = p;
    return !p ? WarmResult::PipelineFailed : created ? WarmResult::Built : WarmResult::Cached;
}

constexpr const char* SKIPPED[] = {"", "crashed_before", "ended_twice"};
uint64_t recipe_hash(const WarmRecord& r) {
    const auto payload = warm_serialize(r);
    return fnv_bytes(payload.data(), payload.size());
}
/* Under w.m, before a thread builds: what an earlier start died in. */
void warm_guard(Warm& w, uint64_t seeds, size_t shipped) {
    const uint64_t scope = (fnv_bytes(&cache_owner, sizeof cache_owner) ^ seeds ^ (shader_library_id() << 1)) + 1;   /* + version of the build code */
    prebuild_guard::open(std::string(host->files_dir) + "/rdvk-prebuild-guard-" + std::to_string(gpu.caps.driver_id) + ".bin", scope);
    if (prebuild_guard::guard.file.restarts) log("RDVK_LIBRARY phone_restarted=%u", prebuild_guard::guard.file.restarts);
    if (prebuild_guard::guard.unsynced) std::thread([] { native_worker("rdvk-cache"); prebuild_guard::sync(); }).detach();
    /* Twice: the warm list, too, builds only what this phone has drawn itself. */
    if (prebuild_guard::guard.file.restarts >= 2) for (size_t i = 0; i < shipped; ++i) w.records[i].skip = true;
    if (!prebuild_guard::any()) return;
    for (WarmRecord& r : w.records) {
        if (r.skip) continue;
        const uint64_t recipe = recipe_hash(r);
        const int reason = prebuild_guard::skip(recipe);
        r.skip = reason != 0;
        if (r.skip) log("RDVK_LIBRARY skip recipe=%016llx vs=%016llx ps=%016llx reason=%s", (unsigned long long)recipe,
                        (unsigned long long)r.shader[VS], (unsigned long long)r.shader[PS], SKIPPED[reason]);
    }
}

/* The shipped lists hold many recipes twice: plain, and with the dynamic structured buffers bound as words. ARM's driver
 * needs the words (its storage alignment is above the stride of these buffers, objects.cpp create_typed_view) and never
 * draws the plain form: of 145 recipes the G615 added to its list 65 had words and one was plain beside a form with them.
 * Words of a buffer over 65,536 elements, the least texel limit of Vulkan, may stand there for its size alone, which
 * follows the picture: such a form takes nothing away. Only the shipped recipes; what the player's list holds was drawn. */
void warm_forms(Warm& w) {
    if (gpu.caps.driver_id != VK_DRIVER_ID_ARM_PROPRIETARY || gpu.caps.min_storage_offset < 64) return;
    auto plain = [](const WarmRecord& r) {
        WarmRecord copy = r;
        for (auto& slots : copy.slots) slots.clear();
        return warm_serialize(copy);
    };
    auto words = [](const WarmRecord& r) {
        bool any = false;
        for (const auto& slots : r.slots) for (const auto& slot : slots) {
            if (slot.count > 65536) return false;
            any = true;
        }
        return any;
    };
    std::set<std::vector<uint8_t>> covered;
    for (const WarmRecord& r : w.records) if (words(r)) covered.insert(plain(r));
    for (WarmRecord& r : w.records) {
        bool has_slots = false;
        for (const auto& slots : r.slots) has_slots |= !slots.empty();
        r.other_form = !has_slots && covered.count(warm_serialize(r));
    }
}

/* debug.prey.rdvk_library. The game creates many shader objects only in the frame that first draws with them, too
 * late for the warm list: about 500 of its 1600 recipes were still waiting at the end of a session. These threads build
 * such recipes from the shader library of the APK. Only the driver's cache keeps the result; the real pipeline then
 * comes out of it in half a millisecond. Low priority; one worker in play, which rests debug.prey.library_rest times as
 * long as it worked (3; the calm view lost 12 % FPS with 1 on the Dimensity 8300, one start each), two more
 * while nothing is played or loaded; everything the game asks for goes first.  The cache file's header says when a list
 * is complete: then nothing is done.  After an interrupted run the driver answers for the first part from its cache.
 * The compute shaders come first: a dispatch cannot be left out, so each one missing stops the picture (the tiled light
 * shader 0.45 s with ARM's driver, 0.2 s with PanVK). */
struct LibraryWork {   /* under Warm::m */
    std::map<uint64_t, std::vector<std::vector<texel::Slot>>> computes;   /* by shader; taken out as they are built */
    size_t compute_shaders = 0;
    unsigned compute_built = 0, compute_cached = 0, compute_failed = 0, skipped = 0, other_form = 0;
    double compute_ms = 0;
    std::vector<uint32_t> order;
    size_t next = 0;
    bool left() const { return !computes.empty() || next < order.size(); }
    uint32_t mark = 0;
    unsigned workers = 0, built = 0, cached = 0, absent = 0, variants = 0, failed = 0;
    bool by_time = false;   /* the driver does not say whether its cache had the pipeline (Turnip) */
    double built_ms = 0, cached_ms = 0;
    std::chrono::steady_clock::time_point begin{};
};
LibraryWork library_work;

/* 0 off, 1 only while nothing is played (menu, pause), 2 also in play. debug.prey.rdvk_library = 0, menu, 1.
 * In play only where it was measured (cold cache, e7): Turnip on the Adreno 650 had the list done in 3 minutes, PanVK in
 * 15 s; ARM's driver takes most of an hour of play, but the worst freeze fell from 3.1 to 0.5 s. */
int library_mode() {
    static const int mode = [] {
        const std::string v = property("debug.prey.rdvk_library");
        if (v == "0") return 0;
        if (v == "menu") return 1;
        if (v == "1") return 2;
        switch (gpu.caps.driver_id) {
        case VK_DRIVER_ID_MESA_TURNIP: case VK_DRIVER_ID_MESA_PANVK: case VK_DRIVER_ID_ARM_PROPRIETARY: return 2;
        default: return 1;   /* Qualcomm, PowerVR, Xclipse and what comes */
        }
    }();
    return mode;
}

double library_rest() {
    static const double times = [] { const std::string v = property("debug.prey.library_rest"); return v.empty() ? 3.0 : std::clamp(atof(v.c_str()), 0.0, 20.0); }();
    return times;
}

/* HOME, Recents, the screen off: the workers rest and take their note back, the phone may be switched off next. */
bool in_front() {
    static auto resumed = reinterpret_cast<int (*)()>(dlsym(RTLD_DEFAULT, "prey_android_resumed"));
    return !resumed || resumed();
}

/* Under w.m. */
bool library_may_run(const Warm& w, unsigned worker) {
    const bool play = host->in_gameplay(), warm_list = !w.queue.empty() || w.in_flight;
    if (warm_list && (play || driver_serialized())) return false;
    if (driver_serialized() && worker) return false;   /* they would only queue for the driver's mutex */
    if (play) return !worker && library_mode() == 2 && !driver_serialized();
    /* In the menu the workers go beside the warm list. Its one thread has about 1000 recipes to do after a first start
     * (109 s with ARM's driver, 50 s with Turnip) and finds in the driver's cache what they have built before it came there. */
    return std::chrono::steady_clock::now() - w.arrival > std::chrono::seconds(3);   /* a level load creates shaders all the time */
}

/* All forms of one compute shader that fit this GPU; the plain one if none does.  Texel slots name a buffer that this
 * driver reads as words, which others bind as it is. */
struct ComputeCount { unsigned built = 0, cached = 0, failed = 0, skipped = 0; };
ComputeCount library_compute(unsigned worker, uint64_t key, std::vector<std::vector<texel::Slot>> forms) {
    ComputeCount n;
    /* The module itself has a mark of its own: all forms are made from it. */
    const uint64_t module = fnv_bytes(&key, sizeof key);
    if (const int reason = prebuild_guard::skip(module)) {
        log("RDVK_LIBRARY skip recipe=%016llx cs=%016llx reason=%s", (unsigned long long)module, (unsigned long long)key, SKIPPED[reason]);
        n.skipped = 1;
        return n;
    }
    Shader* base = nullptr;
    { prebuild_guard::Mark mark(worker, module, gettid()); base = library_shader(key); }
    if (!base || base->stage != VK_SHADER_STAGE_COMPUTE_BIT) { library_shader_free(base); n.failed = 1; return n; }
    forms.erase(std::remove_if(forms.begin(), forms.end(), [&](const auto& slots) { return !replay_slots_supported(*base, slots); }), forms.end());
    if (forms.empty()) forms.emplace_back();
    for (const auto& slots : forms) {
        const auto payload = warm_serialize(WarmCompute{key, slots});
        const uint64_t recipe = fnv_bytes(payload.data(), payload.size());
        if (const int reason = prebuild_guard::skip(recipe)) {
            log("RDVK_LIBRARY skip recipe=%016llx cs=%016llx reason=%s", (unsigned long long)recipe, (unsigned long long)key, SKIPPED[reason]);
            ++n.skipped;
            continue;
        }
        prebuild_guard::Mark mark(worker, recipe, gettid());
        const Shader* cs = shader_texel_variant(base, slots);
        VkPipeline p = VK_NULL_HANDLE;
        library_hit = false;
        if (cs) {
            const PipelineLayout* layout = pipeline_layout(&cs, 1, true);
            VkPipelineCreationFeedback feedback{};
            const auto t0 = std::chrono::steady_clock::now();
            p = create_compute(cs, layout, &feedback);
            library_note(p, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count(), feedback);
        }
        if (p) vk.vkDestroyPipeline(gpu.device, p, nullptr);
        ++(!p ? n.failed : library_hit ? n.cached : n.built);
    }
    prebuild_guard::Mark mark(worker, module, gettid());
    library_shader_free(base);
    return n;
}

/* The rest after a build in play, in steps: a pause menu ends it. */
void library_pause(double ms) {
    using Clock = std::chrono::steady_clock;
    const auto until = Clock::now() + std::chrono::duration<double, std::milli>(std::clamp(ms, 30.0, 2000.0) * library_rest());
    while (host->in_gameplay() && in_front() && Clock::now() < until) usleep(20000);
}

void library_jobs(unsigned worker) {
    using Clock = std::chrono::steady_clock;
    native_worker("rdvk-library");
    if (setpriority(PRIO_PROCESS, 0, 10) != 0) log("RDVK_LIBRARY setpriority failed");
    warming = library_build = true;
    Warm& w = warm();
    LibraryWork& l = library_work;
    Shader* vertex = nullptr;   /* kept for the next recipe: the order goes by vertex shader */
    uint64_t vertex_recipe = 0;
    bool noted = false;
    auto drop_vertex = [&] {    /* in the name of the last recipe that used it */
        if (!vertex) return;
        prebuild_guard::Mark mark(worker, vertex_recipe, gettid());
        library_shader_free(vertex);
        vertex = nullptr;
    };
    for (;;) {
        WarmRecord r;
        uint64_t compute = 0;
        std::vector<std::vector<texel::Slot>> forms;
        bool found = false, wait = false;
        const bool busy = async_busy();   /* not under w.m: a release under the other lock can ask for w.m */
        {
            std::lock_guard lock(w.m);
            wait = l.left() && (busy || !in_front() || !library_may_run(w, worker));
            if (!wait && !l.computes.empty()) {
                auto first = l.computes.begin();
                compute = first->first;
                forms = std::move(first->second);
                l.computes.erase(first);
            }
            while (!wait && !compute && !found && l.next < l.order.size()) {
                if (w.built_now(l.order[l.next])) {   /* the warm list has it in hand: not twice, but `done` waits for it */
                    if (l.next + 1 == l.order.size()) { wait = true; break; }
                    std::swap(l.order[l.next], l.order[l.next + 1]);
                    if (w.built_now(l.order[l.next])) { wait = true; break; }
                }
                w.building[worker] = l.order[l.next];
                WarmRecord& rec = w.records[l.order[l.next++]];
                if (rec.result != WarmResult::Pending || rec.skip || rec.other_form) continue;   /* the warm list was here first */
                r = rec;
                found = true;
            }
            if (!found) w.building[worker] = -1;   /* a recipe it only looked at: the warm list's thread would wait for it */
        }
        if (wait) {
            if (noted && (!in_front() || (host->in_gameplay() && (library_mode() == 1 || driver_serialized())))) { prebuild_guard::working(worker, 0); noted = false; }
            usleep(200000);
            continue;
        }
        if (!compute && !found) break;
        if (!noted) { prebuild_guard::working(worker, uint64_t(time(nullptr)), host->in_gameplay()); noted = true; }
        const auto t0 = Clock::now();
        if (compute) {
            const ComputeCount n = library_compute(worker, compute, std::move(forms));
            const double ms = std::chrono::duration<double, std::milli>(Clock::now() - t0).count();
            {
                std::lock_guard lock(w.m);
                l.compute_built += n.built; l.compute_cached += n.cached; l.compute_failed += n.failed; l.skipped += n.skipped; l.compute_ms += ms;
            }
            if (n.built) library_pause(ms);
            continue;
        }
        if (vertex && vertex->hash != r.shader[VS]) drop_vertex();
        const uint64_t recipe = recipe_hash(r);
        std::optional<prebuild_guard::Mark> mark(std::in_place, worker, recipe, gettid());
        Shader* bases[5] = {};
        bool absent = false;
        for (int i = 0; i < 5; ++i) {
            if (!r.shader[i]) continue;
            bases[i] = i == VS && vertex ? vertex : library_shader(r.shader[i]);
            if (i == VS) { vertex = bases[i]; vertex_recipe = recipe; }
            absent |= !bases[i];
        }
        VkPipeline p = VK_NULL_HANDLE;
        library_hit = false;
        library_by_time = false;
        const WarmResult result = absent ? WarmResult::Pending : warm_build(r, bases, &p);
        if (p) vk.vkDestroyPipeline(gpu.device, p, nullptr);
        for (int i = 0; i < 5; ++i) if (i != VS) library_shader_free(bases[i]);
        mark.reset();
        const double ms = std::chrono::duration<double, std::milli>(Clock::now() - t0).count();
        {
            std::lock_guard lock(w.m);
            w.building[worker] = -1;
            l.by_time |= library_by_time;
            if (absent) ++l.absent;
            else if (result == WarmResult::VariantFailed) ++l.variants;   /* its buffers do not fit this GPU: never drawn here */
            else if (!p) ++l.failed;
            else if (library_hit) { ++l.cached; l.cached_ms += ms; }
            else { ++l.built; l.built_ms += ms; }
            const unsigned n = l.absent + l.variants + l.failed + l.cached + l.built;
            if (n % 100 == 0 && !library_hit) log("RDVK_LIBRARY progress=%u/%zu built=%u cached=%u", n, l.order.size(), l.built, l.cached);
        }
        if (!library_hit) library_pause(ms);
    }
    drop_vertex();
    prebuild_guard::working(worker, 0);
    LibraryWork done;
    {
        std::lock_guard lock(w.m);
        if (--l.workers) return;
        done = l;
        w.complete = true;
    }
    w.wake.notify_one();   /* the warm list's thread takes its note back */
    prebuild_guard::finished();
    /* Once, or Android's next kill of the app throws the work away. */
    cache_mark = done.mark;
    const bool saved = pipeline_cache_save();
    size_t bytes = 0;
    if (cache) vk.vkGetPipelineCacheData(gpu.device, cache, &bytes, nullptr);
    log("RDVK_LIBRARY done recipes=%zu built=%u built_ms=%.0f cached=%u cached_ms=%.1f hits_by=%s no_shader=%u variants=%u failed=%u skipped=%u compute=%zu/%u/%u/%u compute_ms=%.0f seconds=%.0f saved=%d cache_bytes=%zu",
        done.order.size(), done.built, done.built_ms, done.cached, done.cached_ms, done.by_time ? "time" : "driver", done.absent, done.variants, done.failed, done.skipped,
        done.compute_shaders, done.compute_built, done.compute_cached, done.compute_failed, done.compute_ms,   /* shaders/built/cached/failed */
        std::chrono::duration<double>(Clock::now() - done.begin).count(), int(saved), bytes);
}

/* Under w.m, once the lists are loaded. The recipes of the start of the game first, then by vertex shader. */
void library_start(Warm& w, uint64_t seeds) {
    if (!library_mode()) return;
    LibraryWork& l = library_work;
    /* The player's own list is left out: those recipes were built when they were recorded. */
    const uint64_t shaders = shader_library_id();
    if (!shaders) return;
    constexpr uint64_t version = 2;   /* 2: with compute shaders */
    const uint64_t list = (seeds ^ (version << 60) ^ shaders ^ (gpu.caps.dual_src_blend ? 1 : gpu.caps.use_tile(gpu.caps.nodual) ? 2 : 0)) * 0x9E3779B97F4A7C15ull;
    l.mark = uint32_t(list >> 32) | 1;
    if (prebuild_guard::off()) { log("RDVK_LIBRARY off reason=%s", prebuild_guard::guard.file.restarts >= 2 ? "phone_restarted_twice" : prebuild_guard::guard.file.crashes >= 2 ? "crashed_twice_in_a_row" : "crashed_elsewhere_in_a_row"); return; }
    if (cache_mark == l.mark) { w.complete = true; log("RDVK_LIBRARY complete recipes=%zu, by an earlier start", w.records.size()); return; }
    for (uint32_t i = 0; i < w.records.size(); ++i) {
        l.skipped += w.records[i].skip;
        l.other_form += w.records[i].other_form;
        if (w.records[i].result == WarmResult::Pending && !w.records[i].skip && !w.records[i].other_form) l.order.push_back(i);
    }
    std::stable_sort(l.order.begin(), l.order.end(), [&](uint32_t a, uint32_t b) {
        const WarmRecord &x = w.records[a], &y = w.records[b];
        return x.priority != y.priority ? x.priority : x.shader[VS] < y.shader[VS];
    });
    for (const WarmCompute& r : w.computes) l.computes[r.shader].push_back(r.slots);
    l.compute_shaders = l.computes.size();
    l.begin = std::chrono::steady_clock::now();
    l.workers = 3;
    log("RDVK_LIBRARY start recipes=%zu compute=%zu mode=%s rest=%.1f plain_left_out=%u", l.order.size(), l.compute_shaders, library_mode() == 2 ? "play" : "menu", library_rest(), l.other_form);
    for (unsigned i = 0; i < 3; ++i) std::thread(library_jobs, i).detach();
}

void warm_jobs(bool policy, bool play) {
    warming = true;
    Warm& w = warm();
    using Clock = std::chrono::steady_clock;
    auto next_stats = Clock::now(), note_until = next_stats;
    static bool noted = false;   /* one of these threads at a time */
    for (;;) {
        WarmRecord r;
        Shader* bases[5] = {};
        uint32_t index;
        bool ready = true;
        std::vector<std::vector<uint8_t>> records;
        bool work, complete;
        { std::lock_guard lock(w.m); records.swap(w.unwritten); work = !w.queue.empty(); complete = w.complete; }
        for (const auto& record : records) w.append.append(record.data(), record.size());
        prebuild_guard::save_forgiven();
        /* The note of worker 3, before a recipe is taken: whoever waits for one never waits for the storage. It stays for 5 s
         * without work, or each burst of new shaders would cost a sync. */
        const bool front = in_front();
        if (work && front && !complete) {
            prebuild_guard::working(3, uint64_t(time(nullptr)), host->in_gameplay());
            noted = true;
            note_until = Clock::now() + std::chrono::seconds(5);
        } else if (noted && (!front || complete || Clock::now() >= note_until)) {
            prebuild_guard::working(3, 0);
            noted = false;
        }
        {
            std::unique_lock lock(w.m);
            if (prebuild_guard::guard.unsaved || !w.unwritten.empty()) continue;   /* since the lines above; both change under w.m */
            if (w.stats_dirty && Clock::now() >= next_stats) {
                warm_stats(w);
                next_stats = Clock::now() + std::chrono::seconds(5);
            }
            if (w.queue.empty()) {
                if (w.stats_dirty || noted) w.wake.wait_until(lock, !noted ? next_stats : w.stats_dirty ? std::min(next_stats, note_until) : note_until);
                else w.wake.wait(lock);
                continue;
            }
            if (!w.complete && !(front && noted)) {   /* new since the lines above, or in the background: rest as the workers do */
                if (!front) w.wake.wait_for(lock, std::chrono::milliseconds(200));
                continue;
            }
            if (policy && bool(host->in_gameplay()) != play) return;
            /* A worker of the prebuild has it in hand: later, then the driver's cache has it. */
            for (size_t n = std::min<size_t>(w.queue.size() - 1, 3); n && w.built_now(w.queue.front()); --n) {
                w.queue.push_back(w.queue.front());
                w.queue.pop_front();
            }
            if (w.built_now(w.queue.front())) {   /* the last ones, all in hand */
                w.wake.wait_for(lock, std::chrono::milliseconds(20));
                continue;
            }
            index = w.queue.front();
            w.queue.pop_front();
            w.in_flight = true;
            w.building[3] = index;
            warm_publish(w);
            auto& rec = w.records[index];
            rec.queued = false;
            for (int i = 0; i < 5; ++i) {
                if (!rec.shader[i]) continue;
                auto it = w.live.find(rec.shader[i]);
                if (it == w.live.end() || !try_ref(it->second.back())) { ready = false; break; }
                bases[i] = it->second.back();
            }
            if (ready) r = rec;
        }
        WarmResult result = WarmResult::VariantFailed;
        if (ready) {
            prebuild_guard::Mark mark(3, recipe_hash(r), gettid());   /* slots 0-2: the prebuild's workers */
            result = warm_build(r, bases);
            std::lock_guard lock(w.m);
            if (w.records[index].generation == r.generation) {
                if (warm_prepared(result)) ++w.prepared;
                w.records[index].result = result;
            }
            if (r.priority) log("RDVK_WARM priority index=%u result=%d", index, int(result));
            if (trace_recipes() && result == WarmResult::Built) {
                auto payload = warm_serialize(r);
                log("RDVK_RECIPE warm=%016llx", (unsigned long long)fnv_bytes(payload.data(), payload.size()));
            }
            w.stats_dirty = true;
        }
        /* Final release may call warm_shader_destroyed; never hold w.m here. */
        for (Shader* base : bases) if (base) release(base);
        {
            std::lock_guard lock(w.m);
            w.in_flight = false;
            w.building[3] = -1;
            warm_publish(w);
        }
    }
}

void warm_thread() {
    native_worker("rdvk-warm");
    static const bool policy = property("debug.prey.rdvk_warmplay") == "1";
    constexpr int play_nice = 10;
    if (setpriority(PRIO_PROCESS, 0, 10) != 0) log("RDVK_WARM setpriority failed");
    log("RDVK_WARM play_policy=%s cpus=0x%llx nice=%d", policy ? "on" : "off",
        (unsigned long long)host->warm_little(0), play_nice);
    for (;;) {
        warm_jobs(policy, false);
        /* An app may lack permission to raise its priority again. Keep the
         * normal worker asleep while its lower-priority child handles play. */
        std::thread([] {
            if (setpriority(PRIO_PROCESS, 0, play_nice) != 0) log("RDVK_WARM setpriority failed");
            host->warm_little(1);
            warm_jobs(true, true);
        }).join();
    }
}

/* Under w.m: load the file once and start the thread. */
void warm_start(Warm& w) {
    if (w.started) return;
    w.started = true;
    std::string path = std::string(host->files_dir) + "/rdvk-pipeline-warm.bin";
    auto load = [&](const std::vector<uint8_t>& file, bool priority) {
        size_t pos = 0;
        while (pos + 16 <= file.size()) {
            uint32_t magic, bytes; uint64_t sum;
            memcpy(&magic, &file[pos], 4); memcpy(&bytes, &file[pos + 4], 4); memcpy(&sum, &file[pos + 8], 8);
            if (magic != kWarmMagic || bytes > file.size() - pos - 16 || fnv_bytes(file.data() + pos + 16, bytes) != sum) break;
            WarmRecord r;
            WarmCompute compute;
            if (warm_parse(file.data() + pos + 16, bytes, compute)) {
                if (w.known.insert(sum).second) w.computes.push_back(std::move(compute));
                else ++w.duplicates;
            } else if (warm_parse(file.data() + pos + 16, bytes, r)) {
                std::array<uint64_t, 5> stages;
                std::copy_n(r.shader, 5, stages.begin());
                if (priority) w.priority_stages.insert(stages);
                r.priority = priority || w.priority_stages.count(stages);
                VkPipelineColorBlendAttachmentState passes[2][8];
                const bool tile = gpu.caps.use_tile(gpu.caps.nodual) && r.has_blend && r.key.color_count == 1 &&
                                  r.shader[PS] && tile_target(r.key.color[0], r.key.samples, r.alpha_to_coverage);
                // The user warm list can contain a previous driver's tile recipes.
                if (!tile && tile_pass(dual_pass_of(r.attachments))) {
                    pos += 16 + bytes;
                    continue;
                }
                if (tile && tile_dual_source(r.attachments[0], r.attachments)) {
                    ++w.remapped;
                    r.key.blend = blend_attachment_key(r.attachments, 0);
                    auto payload = warm_serialize(r);
                    sum = fnv_bytes(payload.data(), payload.size());
                } else if (!gpu.caps.dual_src_blend && r.has_blend && r.key.color_count == 1 && split_dual_source(r.attachments[0], passes)) {
                    ++w.remapped;
                    for (auto& pass : passes) {
                        WarmRecord half = r;
                        memcpy(half.attachments, pass, sizeof pass);
                        half.key.blend = blend_attachment_key(half.attachments, half.alpha_to_coverage);
                        auto payload = warm_serialize(half);
                        if (w.known.insert(fnv_bytes(payload.data(), payload.size())).second) warm_add(w, std::move(half));
                        else ++w.duplicates;
                    }
                    pos += 16 + bytes;
                    continue;
                }
                if (!gpu.caps.dual_src_blend && r.has_blend) {
                    uint64_t key = blend_attachment_key(r.attachments, r.alpha_to_coverage);
                    if (key != r.key.blend) {
                        ++w.remapped;
                        r.key.blend = key;
                        auto payload = warm_serialize(r);
                        sum = fnv_bytes(payload.data(), payload.size());
                    }
                }
                if (w.known.insert(sum).second) warm_add(w, std::move(r));
                else ++w.duplicates;
            } else ++w.invalid;
            pos += 16 + bytes;
        }
        return pos;
    };
    uint64_t seeds = 0;
    for (const char* name : {"rdvk-pipeline-priority.bin", "rdvk-pipeline-warm.bin", "rdvk-pipeline-compute.bin"}) {
        const std::vector<uint8_t> file = read_shader_asset(name);
        load(file, !strcmp(name, "rdvk-pipeline-priority.bin"));
        seeds = seeds * 31 + cache_file::checksum(file.data(), file.size());
    }
    warm_forms(w);
    const size_t shipped = w.records.size();
    size_t good = 0, size = 0;
    if (FILE* f = fopen(path.c_str(), "rb")) {
        fseek(f, 0, SEEK_END);
        long n = ftell(f);
        fseek(f, 0, SEEK_SET);
        std::vector<uint8_t> file(size_t(n > 0 && n < (64l << 20) ? n : 0));
        if (fread(file.data(), 1, file.size(), f) != file.size()) file.clear();
        fclose(f);
        size = file.size();
        good = load(file, false);
        if (good != size) truncate(path.c_str(), off_t(good));
    }
    w.loaded = w.records.size();
    w.append.open(path);
    log("RDVK_PIPELINE_WARM loaded=%zu bytes=%zu dropped=%zu", w.records.size(), good, size - good);
    warm_guard(w, seeds, shipped);
    std::thread(warm_thread).detach();
    library_start(w, seeds);
}

/* Under w.m, on the render thread too: warm_jobs writes it, nobody who draws waits for the storage. */
void warm_append(Warm& w, const std::vector<uint8_t>& payload, uint64_t sum) {
    const uint32_t head[2] = {kWarmMagic, uint32_t(payload.size())};
    std::vector<uint8_t> record(16 + payload.size());
    memcpy(&record[0], head, 8);
    memcpy(&record[8], &sum, 8);
    std::copy(payload.begin(), payload.end(), record.begin() + 16);
    w.unwritten.push_back(std::move(record));
    w.wake.notify_one();
}

void warm_record(const GraphicsKey& key, const InputLayout* input, const BlendState* blend) {
    WarmRecord r;
    r.key = key;
    for (int i = 0; i < 5; ++i) {
        if (key.shader[i]) {
            r.shader[i] = key.shader[i]->hash;
            r.slots[i] = key.shader[i]->texel_slots;
        }
        r.key.shader[i] = nullptr;
    }
    if (input) { r.has_input = true; r.attributes = input->attributes; r.bindings = input->bindings; }
    if (blend) { r.has_blend = true; r.alpha_to_coverage = blend->desc.AlphaToCoverageEnable; memcpy(r.attachments, blend->attachments, sizeof(r.attachments)); }
    std::vector<uint8_t> payload = warm_serialize(r);
    uint64_t sum = fnv_bytes(payload.data(), payload.size());
    Warm& w = warm();
    std::lock_guard lock(w.m);
    warm_start(w);
    if (trace_recipes()) log("RDVK_RECIPE %s=%016llx", async_build ? "async" : "draw", (unsigned long long)sum);
    if (prebuild_guard::forgive(sum)) w.wake.notify_one();
    if (!w.known.insert(sum).second) return;
    r.result = WarmResult::Recorded;   /* built already in this session */
    warm_add(w, std::move(r));
    w.stats_dirty = true;
    w.wake.notify_one();
    warm_append(w, payload, sum);
}

/* The texel slots of some compute shaders depend on the size of the picture: no list can name them in advance. */
void warm_record_compute(const Shader* cs) {
    WarmCompute r{cs->hash, cs->texel_slots};
    const std::vector<uint8_t> payload = warm_serialize(r);
    const uint64_t sum = fnv_bytes(payload.data(), payload.size());
    Warm& w = warm();
    std::lock_guard lock(w.m);
    warm_start(w);
    /* The module has a mark of its own (library_compute). */
    const bool module = prebuild_guard::forgive(fnv_bytes(&cs->hash, sizeof cs->hash));
    if (prebuild_guard::forgive(sum) || module) w.wake.notify_one();
    if (w.known.insert(sum).second) warm_append(w, payload, sum);
}

}  // namespace

void warm_shader_destroyed(Shader* s) {
    if (!s->texel_slots.empty() || s->kind == Kind::ComputeShader) return;
    Warm& w = warm();
    std::lock_guard lock(w.m);
    auto it = w.live.find(s->hash);
    if (it == w.live.end()) return;
    auto& bases = it->second;
    bool preferred = bases.back() == s;
    bases.erase(std::remove(bases.begin(), bases.end(), s), bases.end());
    if (bases.empty()) w.live.erase(it);
    if (preferred) warm_refresh(w, s->hash);
}

void pipeline_warm_shader_created(Shader* s) {
    if (s->kind == Kind::ComputeShader) return;
    Warm& w = warm();
    std::lock_guard lock(w.m);
    warm_start(w);
    w.live[s->hash].push_back(s);
    w.arrival = std::chrono::steady_clock::now();
    warm_refresh(w, s->hash);
}
}  // namespace rdvk
