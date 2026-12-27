/* Pipeline layouts (one descriptor set, DXVK binding numbers) and graphics/compute pipelines. */
#pragma once
#include <cstdint>
#include <vector>
#include "objects.h"

namespace rdvk {
struct LayoutEntry {
    uint32_t binding;
    VkDescriptorType type;
    VkShaderStageFlags stages;
    uint8_t stage;   /* engine stage (rdvk::Stage) whose bindings feed it */
    uint8_t space;   /* 0 CB, 1 sampler, 2 SRV, 3 UAV, 4 UAV counter */
    uint8_t slot;
    VkImageViewType view;
    const Shader* icb = nullptr;  /* immediate constant buffer of this shader (CB slot 14) */
    bool oversized = false;
    uint32_t page = 0;
};

struct PipelineLayout {
    VkDescriptorSetLayout set_layout = VK_NULL_HANDLE;
    VkPipelineLayout layout = VK_NULL_HANDLE;
    std::vector<LayoutEntry> entries;
    bool push = false;
    uint64_t key = 0;
    uint32_t spaces = 0;   /* one bit per stage and D3D binding space of the entries (descriptor_bit in context.cpp) */
};

struct GraphicsKey {
    const Shader* shader[5] = {};   /* VS HS DS GS PS */
    uint64_t input = 0, blend = 0;
    VkFormat color[8] = {};
    VkFormat depth = VK_FORMAT_UNDEFINED;
    uint32_t color_count = 0, samples = 1, topology_class = 0, patch_points = 0, sample_mask = ~0u;
    uint32_t depth_clamp = 0, depth_clip = 1, stencil = 0;
    uint32_t reserved = 0;   /* legacy reserved word; keep zero for memcmp/hash */
    uint32_t ssdo_scale[2] = {}; // float bits; zero selects the stock ratio 1
    bool operator==(const GraphicsKey& o) const { return !memcmp(this, &o, sizeof(*this)); }
};

const PipelineLayout* pipeline_layout(const Shader* const* shaders, uint32_t count, bool compute);
/* `defer`: the draw may skip this frame instead of compiling here. The worker builds the pipeline
 * unless it has already been pending for 8 presents, the switch is off, or this is not gameplay.
 * *deferred is set when the draw should be skipped. Passes without depth, occlusion queries and
 * loading/menus call with defer false. */
VkPipeline graphics_pipeline(const GraphicsKey& key, const PipelineLayout* layout, const InputLayout* input, const BlendState* blend, bool* created = nullptr, bool defer = false, bool* deferred = nullptr);
VkResult tile_light_module(const Shader* cs, VkShaderModule* module);
VkPipeline compute_pipeline(const Shader* cs, const PipelineLayout* layout);
void pipeline_cache_init();
/* Shaders from the APK's library for pipeline builds without the game's objects (shaders.cpp). */
Shader* library_shader(uint64_t key);
void library_shader_free(Shader* s);
/* Pipeline warm list (files/rdvk-pipeline-warm.bin): every graphics pipeline a session needed is
 * recorded; in later sessions a background thread builds it as soon as its shaders exist (level
 * loading), so the render thread finds it ready instead of compiling it in play. */
void pipeline_warm_shader_created(Shader* shader);
void pipeline_warm_present(bool world);
bool pipeline_cache_save();
bool pipeline_cache_save_later();   /* waits; for a thread of its own */
/* The device was lost: the next start compiles anew instead of trusting this session's data. */
void pipeline_cache_drop();
}  // namespace rdvk
