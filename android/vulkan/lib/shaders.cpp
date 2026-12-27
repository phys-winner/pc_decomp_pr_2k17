/* Native shader creation and input layouts. */
#include <algorithm>
#include <cstring>
#include <cstdio>
#include <sys/stat.h>
#include <vector>
#include <unordered_map>
#include "input_signature.h"
#ifdef PREY_SHADER_MODS
#include "dxbc/dxbc_module.h"
#endif
#include "geometry.h"
#include "objects.h"
#include "pipeline.h"
#include "rdvk.h"
#include "stability.h"
#include "ssdo_specialize.h"
#include "tile_light.h"
#include "lever.h"

namespace rdvk {
namespace {
#ifdef PREY_SHADER_MODS
dxvk::DxbcOptions compiler_options() {
    dxvk::DxbcOptions o;
    o.useDepthClipWorkaround = false;
    o.supportsClipDistance = false;   /* Mali: no shaderClipDistance */
    o.supportsCullDistance = false;
    o.supportsTypedUavLoadR32 = true;
    o.supportsRawAccessChains = false;
    o.emulateRobustness2 = false;
    o.zeroInitWorkgroupMemory = true;
    o.invariantPosition = true;
    o.forceVolatileTgsmAccess = false;
    o.disableMsaa = false;
    o.forceSampleRateShading = false;
    o.enableSampleShadingInterlock = false;
    o.minSsboAlignment = gpu.caps.min_storage_offset ? gpu.caps.min_storage_offset : 16;
    return o;
}

#endif

uint64_t fnv(const uint8_t* data, size_t size) {
    uint64_t h = 1469598103934665603ull;
    for (size_t i = 0; i < size; ++i) { h ^= data[i]; h *= 1099511628211ull; }
    return h;
}

uint64_t kind_hash(Kind kind) { return (uint64_t(kind) + 1) * 0x9E3779B97F4A7C15ull; }
uint64_t fnv_seed(const uint8_t* data, size_t size, uint64_t h) {
    for (size_t i = 0; i < size; ++i) { h ^= data[i]; h *= 1099511628211ull; }
    return h;
}
constexpr uint32_t kSamplerStart = 16, kResourceStart = 32, kStageBindings = 160;
constexpr uint32_t kUavStart = 6 * kStageBindings, kUavCount = 64;

// The offline compiler emits two distinct modules for this shader (alignment 4 and
// alignment 16/64/256). Only move instructions in a byte-identical translation.
bool fix_tile_light_count(const std::vector<uint32_t>& base, std::vector<uint32_t>& fixed) {
    struct Layout {
        uint64_t fingerprint;
        size_t lane_zero_branch, count_clear_begin, count_clear_end;
        uint32_t workgroup, acquire_release_workgroup_memory; // existing OpConstant IDs
    };
    static constexpr Layout layouts[] = {
        {0x9275a906e850380aull, 2598, 2804, 2822, 229, 315},
        {0x1d781e75776cf46cull, 2574, 2780, 2798, 227, 313},
    };
    uint64_t fingerprint = fnv(reinterpret_cast<const uint8_t*>(base.data()), base.size() * sizeof(uint32_t));
    for (const Layout& layout : layouts) {
        if (fingerprint != layout.fingerprint) continue;
        fixed = base;
        // Move the address calculation and store for g0 into the earlier lane-zero
        // block that clears g2. Its merge is uniform across all 64 invocations.
        auto branch = fixed.begin() + layout.lane_zero_branch;
        auto clear_begin = fixed.begin() + layout.count_clear_begin;
        auto clear_end = fixed.begin() + layout.count_clear_end;
        auto moved_branch = std::rotate(branch, clear_begin, clear_end);
        // Skip OpBranch (2 words) and its merge OpLabel (2 words). A control barrier
        // at the original clear would be inside the divergent first-eight-lanes path.
        fixed.insert(moved_branch + 4, {(4u << 16) | 224u, layout.workgroup,
                     layout.workgroup, layout.acquire_release_workgroup_memory});
        return true;
    }
    return false;
}
}  // namespace

static void attach_bytecode(Shader* s, const uint8_t* bytecode, size_t size) {
    s->bytecode.assign(bytecode, bytecode + size);
    {   /* Declared constant buffer sizes: dcl_constantbuffer cbN[size] in the SHDR/SHEX chunk. */
        auto u32 = [&](size_t at) { uint32_t v = 0; if (at + 4 <= size) memcpy(&v, bytecode + at, 4); return v; };
        uint32_t chunks = u32(28);
        for (uint32_t c = 0; c < chunks && c < 32; ++c) {
            uint32_t at = u32(32 + 4 * c);
            uint32_t fourcc = u32(at), length = u32(at + 4);
            if (fourcc != 0x58454853u && fourcc != 0x52444853u) continue;   /* "SHEX" / "SHDR" */
            size_t pos = at + 8 + 8, end = std::min<size_t>(size, at + 8 + length);
            while (pos + 4 <= end) {
                uint32_t token = u32(pos), opcode = token & 0x7ff, len = (token >> 24) & 0x7f;
                if (opcode == 0x35) len = u32(pos + 4);   /* customdata: length in the next token */
                if (!len) break;
                if (opcode == 0x59 && len >= 4) {          /* dcl_constantbuffer */
                    uint32_t operand = u32(pos + 4);
                    size_t idx = pos + 8 + ((operand >> 31) ? 4 : 0);
                    uint32_t slot = u32(idx), vec4 = u32(idx + 4);
                    if (slot < 16) s->cb_vec4[slot] = uint16_t(std::min<uint32_t>(vec4, 4096));
                }
                pos += size_t(len) * 4;
            }
        }
    }
    s->role = pass_role(s->kind, bytecode, size);
}

static void init_module(Shader* s, bool cache_only = false);

static uint32_t build_shader(Kind kind, const uint8_t* bytecode, size_t size, uint64_t hash, Shader** out) {
    auto* s = new Shader(kind);
    attach_bytecode(s, bytecode, size);
    s->hash = hash;
    snprintf(s->name, sizeof(s->name), "%s_%016llx", kind_name(kind), (unsigned long long)s->hash);
    if (s->role != ROLE_NONE) log("RDVK_PASS_ROLE %s role=%u", s->name, unsigned(s->role));
    const uint64_t hash2 = fnv_seed(bytecode, size, 0x84222325cbf29ce4ull) ^ kind_hash(kind);
    s->translation = lookup_shader(s->hash, hash2, size);
    if (!s->translation) {
#ifdef PREY_SHADER_MODS
        auto mod = std::make_shared<Compiled>();
        auto& compiled = *mod;
        try {
            dxvk::DxbcReader reader(reinterpret_cast<const char*>(s->bytecode.data()), size);
            dxvk::DxbcModule module(reader);
            dxvk::DxbcModuleInfo info{};
            info.options = compiler_options();
            dxvk::DxbcTessInfo tess{64.0f};
            info.tess = &tess;
            info.xfb = nullptr;
            dxvk::Rc<dxvk::DxvkShader> shader = module.compile(info, s->name);
            const dxvk::DxvkShaderCreateInfo& ci = shader->info();
            compiled.stage = uint32_t(ci.stage);
            compiled.input_mask = ci.inputMask;
            compiled.output_mask = ci.outputMask;
            compiled.patch_vertices = ci.patchVertexCount;
            dxvk::SpirvCodeBuffer code = shader->code();
            compiled.spirv.assign(code.data(), code.data() + code.dwords());
            for (const dxvk::DxvkBindingInfo& b : shader->bindings())
                compiled.bindings.push_back(Compiled::Binding{uint32_t(b.descriptorType), b.resourceBinding, uint32_t(b.viewType)});
            if (ci.uniformSize) compiled.uniform.assign(ci.uniformData, ci.uniformData + ci.uniformSize);
        } catch (const dxvk::DxvkError& e) {
            diag(Diag::Shader, "RDVK_SHADER_FAILED %s %s", s->name, e.message().c_str());
            delete s;
            return d3d::HR_E_INVALIDARG;
        }
        s->translation = std::move(mod);
#else
        diag(Diag::Shader, "RDVK_SHADER_MISSING key=%016llx stage=%s size=%zu", (unsigned long long)s->hash, kind_name(kind), size);
        char path[512];
        snprintf(path, sizeof(path), "%s/rdvk-missing", diagnostics_dir());
        mkdir(path, 0700);
        snprintf(path, sizeof(path), "%s/rdvk-missing/%016llx.dxbc", diagnostics_dir(), (unsigned long long)s->hash);
        if (FILE* f = fopen(path, "wb")) { fwrite(bytecode, 1, size, f); fclose(f); }
        delete s;
        return d3d::HR_E_INVALIDARG;
#endif
    }
    init_module(s);
    *out = s;
    return d3d::HR_S_OK;
}

/* Only try the replacement once we know the exact texel bindings of this dispatch. */
VkResult tile_light_module(const Shader* cs, VkShaderModule* module) {
    if (!tile_light::known(cs->hash)) return VK_SUCCESS;
    const Shader* base = cs->texel_base ? cs->texel_base : cs;
    if (property("debug.prey.rdvk_spvdir") == "1") {
        char path[512];
        snprintf(path, sizeof(path), "%s/rdvk-spv/%s.spv", host->files_dir, base->name);
        if (FILE* f = fopen(path, "rb")) { fclose(f); return VK_SUCCESS; }
    }
    const bool wanted = tile_light::wanted(property("debug.prey.tilelight"), gpu.caps.vendor, gpu.caps.driver_id);
    const auto ours = wanted ? tile_light::module(cs->hash, *base->translation, gpu.caps.driver_id) : tile_light::Words{};
    if (!base->bytecode.empty())   /* the prebuild asks for all 19 of them (library_shader has no bytecode) */
        log("RDVK_TILELIGHT shader=%s wanted=%d applied=%d variant=%s words=%zu", cs->name, int(wanted), int(ours.size != 0),
            ours.variant, ours.size);
    if (!ours.size) return VK_SUCCESS;
    std::vector<uint32_t> words(ours.data, ours.data + ours.size), specialized;
    if (!cs->texel_slots.empty()) {
        if (!texel::specialize(words, cs->texel_slots, specialized)) return VK_ERROR_INITIALIZATION_FAILED;
        words.swap(specialized);
    }
    VkShaderModuleCreateInfo mi{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    mi.codeSize = words.size() * 4;
    mi.pCode = words.data();
    return vk.vkCreateShaderModule(gpu.device, &mi, nullptr, module);
}

/* cache_only: the module feeds the driver's pipeline cache and never a draw (library_shader). */
static void init_module(Shader* s, bool cache_only) {
    const auto& compiled = *s->translation;
    s->stage = VkShaderStageFlagBits(compiled.stage);
    s->input_mask = compiled.input_mask;
    s->output_mask = compiled.output_mask;
    s->patch_vertices = compiled.patch_vertices;
    s->uniform_data = compiled.uniform;
    if (ssdo::shader(s->hash)) {
        if (!ssdo::specialize(compiled.spirv, s->override_words))
            stop("RDVK_SSDO_SPECIALIZE_FAILED shader=%s", s->name);
        log("RDVK_SSDO_SPECIALIZE shader=%s spec_ids=4000,4001,4002", s->name);
    }
    /* Keep the translated module ready, including its repair and any texel variants. */
    if (s->stage == VK_SHADER_STAGE_COMPUTE_BIT && s->hash == tile_light::kSkinHash && s->override_words.empty()) {
        const bool enabled = property("debug.prey.tilefix") != "0";
        const bool applied = enabled && fix_tile_light_count(compiled.spirv, s->override_words);
        log("RDVK_TILEFIX shader=%s enabled=%d applied=%d", s->name, int(enabled), int(applied));
    }
        {   /* Diagnostics: debug.prey.rdvk_spvdir=1 replaces the SPIR-V with files/rdvk-spv/<name>.spv when present. */
            static const bool replace = property("debug.prey.rdvk_spvdir") == "1";
            if (replace) {
                char path[512];
                snprintf(path, sizeof(path), "%s/rdvk-spv/%s.spv", host->files_dir, s->name);
                if (FILE* f = fopen(path, "rb")) {
                    fseek(f, 0, SEEK_END);
                    long n = ftell(f);
                    fseek(f, 0, SEEK_SET);
                    std::vector<uint32_t> words(size_t(n > 0 ? n : 0) / 4);
                    if (!words.empty() && fread(words.data(), 4, words.size(), f) == words.size() && words[0] == 0x07230203u) {
                        s->override_words.swap(words);
                        static int logged = 0;
                        if (logged++ < 8) log("RDVK_SPV_REPLACED %s words=%zu", s->name, s->spirv().size());
                    }
                    fclose(f);
                }
            }
        }
        {   /* Diagnostics: debug.prey.rdvk_dumpall=1 writes every shader to files/rdvk-shaders/. */
            static const bool dump = property("debug.prey.rdvk_dumpall") == "1";
            if (dump && !s->bytecode.empty()) {
                char path[512];
                snprintf(path, sizeof(path), "%s/rdvk-shaders", diagnostics_dir());
                mkdir(path, 0700);
                snprintf(path, sizeof(path), "%s/rdvk-shaders/%s.spv", diagnostics_dir(), s->name);
                if (FILE* f = fopen(path, "wb")) { fwrite(s->spirv().data(), 4, s->spirv().size(), f); fclose(f); }
                snprintf(path, sizeof(path), "%s/rdvk-shaders/%s.dxbc", diagnostics_dir(), s->name);
                if (FILE* f = fopen(path, "wb")) { fwrite(s->bytecode.data(), 1, s->bytecode.size(), f); fclose(f); }
            }
        }
    for (const Compiled::Binding& b : compiled.bindings) {
        Shader::BindingInfo bi{VkDescriptorType(b.type), b.binding, VkImageViewType(b.view), 0, 0};
        uint32_t base = b.binding;
        if (base >= kUavStart) {
            uint32_t u = base - kUavStart;
            if (u >= 2 * kUavCount) u -= 2 * kUavCount;  /* compute UAV range */
            bi.space = u >= kUavCount ? 4 : 3;  /* 3 UAV, 4 UAV counter */
            bi.slot = u % kUavCount;
        } else {
            uint32_t r = base % kStageBindings;
            if (r < kSamplerStart) { bi.space = 0; bi.slot = r; }                       /* CB (14 = icb) */
            else if (r < kResourceStart) { bi.space = 1; bi.slot = r - kSamplerStart; }
            else { bi.space = 2; bi.slot = r - kResourceStart; }
        }
        s->has_texel_bindings |= bi.type == VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER || bi.type == VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER;
        s->bindings.push_back(bi);
    }
    VkShaderModuleCreateInfo mi{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    mi.codeSize = s->spirv().size() * 4;
    mi.pCode = s->spirv().data();
    vk_check(vk.vkCreateShaderModule(gpu.device, &mi, nullptr, &s->module), "vkCreateShaderModule");
    if (cache_only) return;
    if (!s->uniform_data.empty()) {
        VkBufferCreateInfo bi{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        bi.size = (s->uniform_data.size() + 255) & ~size_t(255);
        bi.usage = VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT;
        vk_check(vk.vkCreateBuffer(gpu.device, &bi, nullptr, &s->uniform), "vkCreateBuffer(icb)");
        VkMemoryRequirements req;
        vk.vkGetBufferMemoryRequirements(gpu.device, s->uniform, &req);
        s->uniform_memory = gpu.memory.allocate(req, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, 0);
        vk_check(vk.vkBindBufferMemory(gpu.device, s->uniform, s->uniform_memory.memory, s->uniform_memory.offset), "bind icb");
        memcpy(s->uniform_memory.mapped, s->uniform_data.data(), s->uniform_data.size());
    }
    pipeline_warm_shader_created(s);
}

/* The shader object the game would get for this bytecode key, made from the APK's shader library alone. It has the
 * same SPIR-V, bindings and masks (one code path, init_module); bytecode, role and constant buffer sizes stay empty,
 * the pipeline build does not read them. Not known to the warm list and free of COM references. */
Shader* library_shader(uint64_t key) {
    auto translation = lookup_shader(key);
    if (!translation) return nullptr;
    Kind kind;
    switch (translation->stage) {
    case VK_SHADER_STAGE_VERTEX_BIT: kind = Kind::VertexShader; break;
    case VK_SHADER_STAGE_TESSELLATION_CONTROL_BIT: kind = Kind::HullShader; break;
    case VK_SHADER_STAGE_TESSELLATION_EVALUATION_BIT: kind = Kind::DomainShader; break;
    case VK_SHADER_STAGE_GEOMETRY_BIT: kind = Kind::GeometryShader; break;
    case VK_SHADER_STAGE_FRAGMENT_BIT: kind = Kind::PixelShader; break;
    case VK_SHADER_STAGE_COMPUTE_BIT: kind = Kind::ComputeShader; break;
    default: return nullptr;
    }
    auto* s = new Shader(kind);
    s->translation = std::move(translation);
    s->hash = key;
    snprintf(s->name, sizeof(s->name), "%s_%016llx", kind_name(kind), (unsigned long long)key);
    init_module(s, true);
    return s;
}
void library_shader_free(Shader* s) {
    if (!s) return;
    for (auto& variant : s->texel_variants) vk.vkDestroyShaderModule(gpu.device, variant->module, nullptr);
    vk.vkDestroyShaderModule(gpu.device, s->module, nullptr);
    delete s;
}

/* Keep the small set of ride-start shaders alive. A later Create*Shader of the
 * same bytecode reuses the object, including its device-specific texel variants
 * and the VkPipelines already indexed by those exact pointers. */
uint32_t create_shader(Kind kind, const uint8_t* bytecode, size_t size, Shader** out) {
    *out = nullptr;
    if (!bytecode || size < 32) return d3d::HR_E_INVALIDARG;
    struct Identity { uint64_t key, second; uint32_t size, stage; };
    static_assert(sizeof(Identity) == 24);
    struct Pinned { Shader* shader; Identity id; };
    static const auto priority = [] {
        std::unordered_map<uint64_t, Pinned> pinned;
        const auto data = read_shader_asset("rdvk-priority-shaders.bin");
        const Kind kinds[] = {Kind::VertexShader, Kind::HullShader, Kind::DomainShader,
                              Kind::GeometryShader, Kind::PixelShader};
        for (size_t pos = 0; pos + sizeof(Identity) <= data.size(); pos += sizeof(Identity)) {
            Identity id;
            memcpy(&id, data.data() + pos, sizeof id);
            if (id.stage >= 5) continue;
            auto translation = lookup_shader(id.key, id.second, id.size);
            if (!translation) continue;
            auto* s = new Shader(kinds[id.stage]);
            s->translation = std::move(translation);
            s->hash = id.key;
            snprintf(s->name, sizeof(s->name), "%s_%016llx", kind_name(s->kind), (unsigned long long)s->hash);
            init_module(s);
            pinned.emplace(id.key, Pinned{s, id});
        }
        log("RDVK_WARM priority_shaders=%zu", pinned.size());
        return pinned;
    }();
    const uint64_t hash = fnv(bytecode, size);
    auto it = priority.find(hash);
    if (it != priority.end() && it->second.shader->kind == kind && it->second.id.size == size &&
        (fnv_seed(bytecode, size, 0x84222325cbf29ce4ull) ^ kind_hash(kind)) == it->second.id.second) {
        Shader* s = it->second.shader;
        std::lock_guard lock(s->variant_mutex);
        if (s->bytecode.empty()) attach_bytecode(s, bytecode, size);
        add_ref(s);
        *out = s;
        return d3d::HR_S_OK;
    }
    return build_shader(kind, bytecode, size, hash, out);
}

uint32_t create_input_layout(const d3d::INPUT_ELEMENT_DESC* elements, uint32_t count, const uint8_t* vs, size_t vs_size, InputLayout** out) {
    *out = nullptr;
    auto* layout = new InputLayout();
    InputSignature isgn;
    if (!isgn.read(vs, vs_size)) {
        log("RDVK_INPUT_LAYOUT_FAILED invalid input signature");
        delete layout;
        return d3d::HR_E_INVALIDARG;
    }
    uint32_t next_offset[16] = {};   /* D3D11_APPEND_ALIGNED_ELEMENT: after the previous element, 4-byte aligned */
    uint64_t key = 1469598103934665603ull;
    for (uint32_t i = 0; i < count; ++i) {
        const d3d::INPUT_ELEMENT_DESC& e = elements[i];
        const char* semantic = reinterpret_cast<const char*>(e.SemanticName);
        uint32_t offset = e.AlignedByteOffset == 0xFFFFFFFFu ? (next_offset[e.InputSlot & 15] + 3u) & ~3u : e.AlignedByteOffset;
        const Format& f = format(e.Format);
        next_offset[e.InputSlot & 15] = offset + f.bytes;
        const auto* entry = isgn.find(semantic ? semantic : "", e.SemanticIndex, 0);
        if (!entry) continue;  /* not consumed by the shader */
        layout->attributes.push_back(InputLayout::Attribute{entry->registerId, e.InputSlot, e.Format, offset, f.view});
        check_vertex_format(f.view);
        bool found = false;
        for (auto& b : layout->bindings) if (b.binding == e.InputSlot) found = true;
        if (!found) layout->bindings.push_back(InputLayout::Binding{e.InputSlot, e.InputSlotClass == 1, e.InstanceDataStepRate});
        uint32_t words[4] = {entry->registerId, e.InputSlot, e.Format, offset};
        for (uint32_t w : words) { key ^= w; key *= 1099511628211ull; }
        key ^= e.InputSlotClass; key *= 1099511628211ull;
    }
    layout->key = key;
    geometry::layout_created(layout, elements, count);
    *out = layout;
    return d3d::HR_S_OK;
}
}  // namespace rdvk
