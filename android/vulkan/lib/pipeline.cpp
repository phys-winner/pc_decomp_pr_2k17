#include "native_worker.h"
#include "pipeline.h"
#include <algorithm>
#include <array>
#include <set>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <ctime>
#include <unistd.h>
#include <chrono>
#include <deque>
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
        const uint8_t* p = reinterpret_cast<const uint8_t*>(&k);
        uint64_t h = 1469598103934665603ull;
        for (size_t i = 0; i < sizeof(k); ++i) { h ^= p[i]; h *= 1099511628211ull; }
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
thread_local bool async_build = false;   /* draw-miss worker: not the render thread, still recorded in the warm list */
void warm_record(const GraphicsKey& key, const InputLayout* input, const BlendState* blend);
bool async_defer(const GraphicsKey& key, const PipelineLayout* layout, const InputLayout* input, const BlendState* blend);
void async_forget(const GraphicsKey& key);
void async_note_present();
void async_add_ms(double ms);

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

/* RDVK_PIPELINE_STATS: driver compile time of graphics pipelines the draw path had to build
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
std::string cache_path() { return std::string(host->files_dir) + "/rdvk-pipeline-cache.bin"; }
}  // namespace

void pipeline_warm_present(bool world) {
    std::lock_guard lock(pacing.mutex);
    pacing.available = !pacing.creating;
    if (!world || pacing.available) pacing.wake.notify_one();
    async_note_present();
}

void pipeline_cache_init() {
    std::vector<uint8_t> data;
    if (FILE* f = fopen(cache_path().c_str(), "rb")) {
        fseek(f, 0, SEEK_END);
        long n = ftell(f);
        fseek(f, 0, SEEK_SET);
        if (n > 0 && n < (256l << 20)) { data.resize(size_t(n)); if (fread(data.data(), 1, data.size(), f) != data.size()) data.clear(); }
        fclose(f);
    }
    VkPipelineCacheCreateInfo info{VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO};
    info.initialDataSize = data.size();
    info.pInitialData = data.empty() ? nullptr : data.data();
    if (vk.vkCreatePipelineCache(gpu.device, &info, nullptr, &cache) != VK_SUCCESS) {
        info.initialDataSize = 0; info.pInitialData = nullptr;
        vk_check(vk.vkCreatePipelineCache(gpu.device, &info, nullptr, &cache), "vkCreatePipelineCache");
    }
    size_t accepted = 0;
    vk.vkGetPipelineCacheData(gpu.device, cache, &accepted, nullptr);
    uint32_t header[8] = {};
    if (data.size() >= 32) memcpy(header, data.data(), 32);
    VkPhysicalDeviceProperties props{};
    vk.vkGetPhysicalDeviceProperties(gpu.physical, &props);
    uint32_t uuid[4]; memcpy(uuid, props.pipelineCacheUUID, 16);
    /* accepted_bytes ~ loaded_bytes: the driver took the data; a tiny value: it rejected it. */
    log("RDVK_PIPELINE_CACHE loaded_bytes=%zu accepted_bytes=%zu file_uuid=%08x%08x device_uuid=%08x%08x", data.size(), accepted,
        header[4], header[5], uuid[0], uuid[1]);
}

void pipeline_cache_save() {
    static std::mutex save_mutex;
    std::lock_guard save_lock(save_mutex);
    if (!cache) return;
    size_t size = 0;
    if (vk.vkGetPipelineCacheData(gpu.device, cache, &size, nullptr) != VK_SUCCESS || !size) return;
    std::vector<uint8_t> data(size);
    if (vk.vkGetPipelineCacheData(gpu.device, cache, &size, data.data()) != VK_SUCCESS) return;
    std::string path = cache_path(), part = path + ".part";
    if (FILE* f = fopen(part.c_str(), "wb")) {
        bool ok = fwrite(data.data(), 1, size, f) == size;
        ok = fclose(f) == 0 && ok;
        if (ok) rename(part.c_str(), path.c_str());
    }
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
    std::vector<VkDescriptorSetLayoutBinding> bindings, cb_bindings;
    for (size_t i = 0; i < entries.size(); ++i) {
        const LayoutEntry& e = entries[i];
        VkDescriptorSetLayoutBinding b{};
        b.binding = e.binding; b.descriptorType = e.type; b.descriptorCount = 1; b.stageFlags = e.stages;
        if (gpu.caps.dyncb && e.space == 0 && i < 64) { cb_bindings.push_back(b); layout->cb_index.push_back(uint8_t(i)); }
        else bindings.push_back(b);
    }
    if (gpu.caps.dyncb) {
        layout->cb_dynamic = cb_bindings.size() <= std::min<uint32_t>(gpu.caps.max_dynamic_ubo, 16);
        for (VkDescriptorSetLayoutBinding& b : cb_bindings)
            b.descriptorType = layout->cb_dynamic ? VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC : VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
        for (uint8_t i : layout->cb_index)
            layout->entries[i].type = layout->cb_dynamic ? VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC : VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
        VkDescriptorSetLayoutCreateInfo cb{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        cb.bindingCount = uint32_t(cb_bindings.size());
        cb.pBindings = cb_bindings.data();
        vk_check(vk.vkCreateDescriptorSetLayout(gpu.device, &cb, nullptr, &layout->cb_set_layout), "vkCreateDescriptorSetLayout(cb)");
        static unsigned logged = 0;
        if (!layout->cb_dynamic && logged++ < 8) log("RDVK_DYNCB layout with %zu constant buffers: plain uniform buffers", cb_bindings.size());
    }
    layout->push = gpu.caps.push_descriptor && bindings.size() <= gpu.caps.max_push_descriptors;
    VkDescriptorSetLayoutCreateInfo set{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    set.flags = layout->push ? VK_DESCRIPTOR_SET_LAYOUT_CREATE_PUSH_DESCRIPTOR_BIT_KHR : 0;
    set.bindingCount = uint32_t(bindings.size());
    set.pBindings = bindings.data();
    vk_check(vk.vkCreateDescriptorSetLayout(gpu.device, &set, nullptr, &layout->set_layout), "vkCreateDescriptorSetLayout");
    VkPushConstantRange push{VK_SHADER_STAGE_FRAGMENT_BIT, 0, 4};
    VkPipelineLayoutCreateInfo info{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    VkDescriptorSetLayout sets[2] = {layout->set_layout, layout->cb_set_layout};
    info.setLayoutCount = gpu.caps.dyncb ? 2 : 1;
    info.pSetLayouts = sets;
    info.pushConstantRangeCount = compute ? 0 : 1;
    info.pPushConstantRanges = &push;
    vk_check(vk.vkCreatePipelineLayout(gpu.device, &info, nullptr, &layout->layout), "vkCreatePipelineLayout");
    layouts.emplace(key, layout);
    return layout;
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
    VkShaderModule dual_module = VK_NULL_HANDLE;
    if (dual_source) {
        const Shader* ps = key.shader[PS];
        if (key.color_count == 1 && ps) {
            auto code = ps->spirv();
            if (remap_dual_source(code)) {
                VkShaderModuleCreateInfo ci{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
                ci.codeSize = code.size() * sizeof(uint32_t);
                ci.pCode = code.data();
                vk_check(vk.vkCreateShaderModule(gpu.device, &ci, nullptr, &dual_module), "vkCreateShaderModule(dual source)");
                for (uint32_t i = 0; i < stage_count; ++i)
                    if (stages[i].stage == VK_SHADER_STAGE_FRAGMENT_BIT) stages[i].module = dual_module;
                diag(Diag::Src1, "shader=%s o1_location=0 index=1", ps->name);
            }
        }
        if (!dual_module) {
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
    if (warming) warm_begin_create();
    {
        std::unique_lock lock(mutex);
        // A draw that exhausted its deferral budget may already have a worker in the driver.
        // Reuse its result. A failed warm build leaves the key free for the draw to retry.
        compile_finished.wait(lock, [&] { return !compiling.count(key); });
        auto found = graphics.find(key);
        if (found != graphics.end()) {
            lock.unlock();
            if (dual_module) vk.vkDestroyShaderModule(gpu.device, dual_module, nullptr);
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
    if (warming) warm_end_create();
    if (dual_module) vk.vkDestroyShaderModule(gpu.device, dual_module, nullptr);
    /* Mali can return VK_INCOMPLETE with a valid pipeline (external-theories T05 b): accepted. */
    if (r > VK_SUCCESS && pipeline && first_time("pipeline_result")) log("RDVK_PIPELINE_RESULT %s with a valid pipeline: accepted", vk_result(r));
    if (r < VK_SUCCESS || !pipeline) {
        diag(Diag::Pipeline, "RDVK_PIPELINE_FAILED %s vs=%s ps=%s colors=%u depth=%d", vk_result(r), key.shader[0] ? key.shader[0]->name : "-",
            key.shader[4] ? key.shader[4]->name : "-", key.color_count, int(key.depth));
        pipeline = VK_NULL_HANDLE;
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

VkPipeline compute_pipeline(const Shader* cs, const PipelineLayout* layout) {
    {
        std::lock_guard lock(mutex);
        auto it = computes.find(cs);
        if (it != computes.end()) return it->second;
    }
    VkComputePipelineCreateInfo info{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
    /* debug.prey.rdvk_tile_rows: vkCmdDispatchBase needs this bit so SV_GroupID includes the base.
     * Only the tiled-lighting hash; other compute pipelines stay without it. */
    if (cs->hash == 0x2288b5fdd3cc0304ull && gpu.caps.dispatch_base)
        info.flags |= VK_PIPELINE_CREATE_DISPATCH_BASE_BIT;
    info.stage = VkPipelineShaderStageCreateInfo{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};
    info.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT; info.stage.module = cs->module; info.stage.pName = "main";
    info.layout = layout->layout;
    VkPipeline pipeline = VK_NULL_HANDLE;
    VkResult r = vk.vkCreateComputePipelines(gpu.device, cache, 1, &info, nullptr, &pipeline);
    if (r < VK_SUCCESS || !pipeline) { diag(Diag::Pipeline, "RDVK_COMPUTE_PIPELINE_FAILED %s %s", vk_result(r), cs->name); pipeline = VK_NULL_HANDLE; }
    std::lock_guard lock(mutex);
    computes.emplace(cs, pipeline);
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
    uint64_t generation = 0;
};
struct Warm {
    std::mutex m;
    std::condition_variable wake;
    bool started = false;
    std::vector<WarmRecord> records;
    std::unordered_map<uint64_t, std::vector<uint32_t>> by_shader;   /* shader hash -> records */
    std::unordered_set<uint64_t> known;                               /* payload hashes on file */
    std::unordered_map<uint64_t, std::vector<Shader*>> live;  /* base objects only, newest first choice */
    std::set<std::array<uint64_t, 5>> priority_stages;
    std::deque<uint32_t> queue;
    FILE* append = nullptr;
    size_t loaded = 0, duplicates = 0, invalid = 0, remapped = 0;
    bool stats_dirty = true;
    size_t prepared = 0;
    bool in_flight = false;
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
    bool queued = false;
};
struct AsyncState {
    std::mutex m;
    std::condition_variable wake;
    std::deque<AsyncJob> queue;
    std::unordered_map<GraphicsKey, AsyncPending, KeyHash> pending;
    bool started = false;
    uint64_t queued = 0, skipped = 0, fallbacks = 0, max_pending_frames = 0;
    double worker_ms = 0;
    uint64_t logged_queued = 0, logged_skipped = 0, logged_fallbacks = 0;
    double logged_worker_ms = 0;
    std::chrono::steady_clock::time_point next_log{};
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
    log("RDVK_ASYNC_PIPE queued=%llu skipped=%llu sync_fallback=%llu max_pending_frames=%llu worker_ms=%.1f",
        (unsigned long long)a.queued, (unsigned long long)a.skipped, (unsigned long long)a.fallbacks,
        (unsigned long long)a.max_pending_frames, a.worker_ms);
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
    a.pending.erase(key);
}

Shader* async_hold(const Shader* s) {
    if (!s) return nullptr;
    /* GraphicsKey stores const Shader*. The refcount is the object's, and a texel variant is owned by its base. */
    Shader* base = const_cast<Shader*>(s->texel_base ? s->texel_base : s);
    return try_ref(base) ? base : nullptr;
}

void async_thread() {
    native_worker("rdvk-pipeline");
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

/* True: the draw should skip. False: compile on this thread (switch off, not gameplay, too old, or the shader is going away). */
bool async_defer(const GraphicsKey& key, const PipelineLayout* layout, const InputLayout* input, const BlendState* blend) {
    static bool announced = false;
    if (!announced) {
        announced = true;
        log("RDVK_ASYNC_PIPE enabled=%d threads=2 pending_frames=%llu", int(async_pipe_on()), (unsigned long long)kAsyncPendingFrames);
    }
    if (!async_pipe_on() || !host->in_gameplay()) return false;
    uint64_t frame = async_frame.load(std::memory_order_relaxed);
    AsyncState& a = async_state();
    std::lock_guard lock(a.m);
    async_start(a);
    auto it = a.pending.find(key);
    if (it != a.pending.end()) {
        uint64_t age = frame - it->second.frame;
        if (age > a.max_pending_frames) a.max_pending_frames = age;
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
    pend.generation = a.queued + 1;   /* unique for this enqueue; a finished job must not clear a later one */
    pend.queued = true;
    job.generation = pend.generation;
    a.pending.emplace(key, pend);
    a.queue.push_back(std::move(job));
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
        if (r.queued) continue;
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

void warm_jobs(bool policy, bool play) {
    warming = true;
    Warm& w = warm();
    using Clock = std::chrono::steady_clock;
    auto next_stats = Clock::now();
    for (;;) {
        WarmRecord r;
        Shader* bases[5] = {};
        uint32_t index;
        bool ready = true;
        {
            std::unique_lock lock(w.m);
            if (w.stats_dirty && Clock::now() >= next_stats) {
                warm_stats(w);
                next_stats = Clock::now() + std::chrono::seconds(5);
            }
            if (w.queue.empty()) {
                if (w.stats_dirty) w.wake.wait_until(lock, next_stats);
                else w.wake.wait(lock);
                continue;
            }
            if (policy && bool(host->in_gameplay()) != play) return;
            index = w.queue.front();
            w.queue.pop_front();
            w.in_flight = true;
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
            Shader* shaders[5] = {};
            bool resolved = true;
            for (int i = 0; i < 5; ++i) {
                if (!bases[i]) continue;
                if (!replay_slots_supported(*bases[i], r.slots[i])) { resolved = false; break; }
                shaders[i] = shader_texel_variant(bases[i], r.slots[i]);
                if (!shaders[i]) { resolved = false; break; }
                r.key.shader[i] = shaders[i];
            }
            if (resolved) {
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
                result = !p ? WarmResult::PipelineFailed : created ? WarmResult::Built : WarmResult::Cached;
                input.magic = 0; blend.magic = 0;
            }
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
            if (warm_parse(file.data() + pos + 16, bytes, r)) {
                std::array<uint64_t, 5> stages;
                std::copy_n(r.shader, 5, stages.begin());
                if (priority) w.priority_stages.insert(stages);
                r.priority = priority || w.priority_stages.count(stages);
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
    load(read_shader_asset("rdvk-pipeline-priority.bin"), true);
    load(read_shader_asset("rdvk-pipeline-warm.bin"), false);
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
    w.append = fopen(path.c_str(), "ab");
    log("RDVK_PIPELINE_WARM loaded=%zu bytes=%zu dropped=%zu", w.records.size(), good, size - good);
    std::thread(warm_thread).detach();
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
    if (!w.known.insert(sum).second) return;
    r.result = WarmResult::Recorded;   /* built already in this session */
    warm_add(w, std::move(r));
    w.stats_dirty = true;
    w.wake.notify_one();
    if (!w.append) return;
    uint32_t head[2] = {kWarmMagic, uint32_t(payload.size())};
    fwrite(head, 4, 2, w.append); fwrite(&sum, 8, 1, w.append);
    fwrite(payload.data(), 1, payload.size(), w.append);
    fflush(w.append);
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
    warm_refresh(w, s->hash);
}
}  // namespace rdvk
