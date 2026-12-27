/* The recipes of the warm list, built once from the shader objects the game creates (DXBC) and once from the shader
 * library alone (debug.prey.rdvk_library): the driver must be asked for the same pipelines.  The library's real
 * pipeline.cpp, shaders.cpp, shader_library.cpp and texel_specialize.cpp run against a driver that notes the whole
 * content of every vkCreateGraphicsPipelines.  See test_library_pipelines.py. */
#include "context.h"
#include "pipeline.h"
#include "prebuild_guard.h"
#include "shader_library.h"
#include "rdvk.h"
#include "rdvk_abi.h"
#include <android/asset_manager.h>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <algorithm>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <thread>
#define CHECK(x) do { if (!(x)) { printf("line %d: %s\n", __LINE__, #x); fflush(stdout); _Exit(1); } } while (0)

static std::string assets_dir;
struct AAsset { std::vector<uint8_t> bytes; };
static std::vector<uint8_t> read_file(const std::string& p) {
    std::vector<uint8_t> v; FILE* f = fopen(p.c_str(), "rb"); if (!f) return v;
    fseek(f, 0, SEEK_END); v.resize(size_t(ftell(f))); fseek(f, 0, SEEK_SET); CHECK(fread(v.data(), 1, v.size(), f) == v.size()); fclose(f); return v;
}
static AAsset* last_asset; static std::vector<uint8_t> library_bytes;
AAsset* AAssetManager_open(AAssetManager*, const char* name, int) { auto* a = new AAsset{read_file(assets_dir + "/" + name)}; if (a->bytes.empty()) { delete a; return nullptr; } return last_asset = a; }
int AAsset_openFileDescriptor64(AAsset* a, int64_t* start, int64_t* bytes) { *start = 0; *bytes = int64_t(a->bytes.size()); library_bytes.swap(a->bytes); return _open("NUL", 0); }
void AAsset_close(AAsset* a) { delete a; }
int64_t AAsset_getLength64(AAsset* a) { return int64_t(a->bytes.size()); }
const void* AAsset_getBuffer(AAsset* a) { return a->bytes.data(); }
void* mmap(void*, size_t n, int, int, int, int64_t) { CHECK(n == library_bytes.size()); return library_bytes.data(); }
static AAssetManager* manager() { return reinterpret_cast<AAssetManager*>(1); }
static void worker_cores(const char* name, int cores) { if (!strcmp(name, "rdvk-pipeline") || !strcmp(name, "rdvk-library")) printf("cores %s %d\n", name, cores); }
static std::atomic<int> in_front{1}; static int resumed() { return in_front; }
void* dlsym(void*, const char* n) { return !strcmp(n, "prey_android_resumed") ? reinterpret_cast<void*>(resumed) : !strcmp(n, "prey_shader_asset_manager") ? reinterpret_cast<void*>(manager) : !strcmp(n, "prey_sched_native_worker") ? reinterpret_cast<void*>(worker_cores) : nullptr; }

namespace rdvk {
static std::map<std::string, std::string> props;
static std::mutex out_mutex; static std::atomic<bool> library_done{false}; static std::string last_library, last_warm;
void log(const char* f, ...) {
    char line[1024]; va_list a; va_start(a, f); vsnprintf(line, sizeof line, f, a); va_end(a);
    std::lock_guard lock(out_mutex);
    if (!strncmp(line, "RDVK_COMPUTE", 12)) { puts(line); fflush(stdout); }
    if (!strncmp(line, "RDVK_LIBRARY", 12)) { puts(line); fflush(stdout); last_library = line; if (strstr(line, " done ") || strstr(line, " off ") || strstr(line, " complete ")) library_done = true; }
    if (!strncmp(line, "RDVK_WARM_STATS", 15) || !strncmp(line, "RDVK_PIPELINE_WARM", 18)) last_warm = line;
}
static std::atomic<unsigned> diags{0};
void diag(Diag, const char*, ...) { ++diags; }
void diag_failure(Diag, const char*, int) { CHECK(false); }
void stop(const char* f, ...) { printf("STOP %s\n", f); fflush(stdout); _Exit(2); }
std::string property(const char* n) { auto i = props.find(n); return i == props.end() ? "" : i->second; }
bool first_time(const char* n) { static std::mutex m; static std::set<std::string> s; std::lock_guard l(m); return s.insert(n).second; }
void vk_check(VkResult r, const char* w) { if (r != VK_SUCCESS) { printf("vk %s %d\n", w, r); _Exit(3); } }
const char* vk_result(VkResult) { return "?"; }
const char* kind_name(Kind) { return "Shader"; }
Object::Object(Kind k) : vtable(0), kind(k) {}
void add_ref(Object* o) { if (o) o->refs.fetch_add(1); }
void release(Object* o) { if (o) o->refs.fetch_sub(1); }
uint8_t pass_role(Kind, const uint8_t*, size_t) { return 0; }
Allocation Allocator::allocate(const VkMemoryRequirements& r, uint32_t, uint32_t, bool) { Allocation a{}; a.mapped = decltype(a.mapped)(malloc(size_t(r.size))); return a; }
void Gpu::defer(std::function<void()> f) { f(); }
namespace geometry { void layout_created(InputLayout*, const d3d::INPUT_ELEMENT_DESC*, uint32_t) {} }
Vk vk;
static std::atomic<int> playing{0};
static bool serial = false; bool driver_serialized() { return serial; }
/* Mode hold: a compile lasts until the render loop has gone `until` frames without the pipeline, or until one of its calls has stood
 * for 0.5 s: that call waits for the compile.  Counted in frames, so a busy PC changes nothing. */
static struct Hold {
    std::atomic<int> until{0}, frames{0}, begun{0}, rank{0}; std::atomic<uint32_t> asked{0}; std::atomic<bool> waited{false}; std::atomic<int64_t> call{0};
    static int64_t now() { return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
    void compile(uint32_t mask) {
        const int n = ++begun; if (mask == asked) rank = n;
        for (int64_t since; frames < until; std::this_thread::sleep_for(std::chrono::milliseconds(1))) if ((since = call) && now() - since >= 500) { waited = true; break; }
    }
} hold;
static std::atomic<int> lost_after{-1};   /* the device is lost in this vkCreateGraphicsPipelines */
static rdvk_host host_storage; const rdvk_host* host = &host_storage;

struct Digest { uint64_t h = 1469598103934665603ull;
    void bytes(const void* p, size_t n) { auto* b = static_cast<const uint8_t*>(p); for (size_t i = 0; i < n; ++i) { h ^= b[i]; h *= 1099511628211ull; } }
    template <class T> void v(const T& t) { static_assert(std::is_arithmetic_v<T> || std::is_enum_v<T>); bytes(&t, sizeof t); } };
struct Module { uint64_t digest; std::atomic<bool> live{true}; };
static std::atomic<int> modules_live{0}, pipelines_live{0}, compiles_now{0}, compiles_peak{0}, compile_us{0}, layouts_made{0}; static unsigned slow_from = ~0u;   /* from this new pipeline on 300 ms each */
static std::mutex seen_mutex; static std::multiset<uint64_t> seen, in_work; static unsigned twice = 0; static std::set<uint64_t> driver_cache; static std::atomic<unsigned> not_in_cache{0};
static std::atomic<unsigned> graphics_made{0}, computes_made{0}, graphics_before_compute{0}, render_compiles{0};
/* What a prebuild thread asks for, and what of it without a note of the prebuild that has reached the storage (in play: that is written). */
static std::atomic<unsigned> in_advance{0}, no_note{0};
static void count_in_advance() { for (auto& t : prebuild_guard::guard.thread) if (t == gettid()) { ++in_advance; no_note += !prebuild_guard::guard.at_work || (!playing && !syncs); } }
/* The compiler dies in these pipelines: LIBRARY_DEADLY = digests; LIBRARY_END = crash (the signal handler runs) or kill. */
static void maybe_die(uint64_t digest) {
    static const std::set<uint64_t> deadly = [] { std::set<uint64_t> s; const char* e = getenv("LIBRARY_DEADLY"); while (e && *e) { char* end; s.insert(strtoull(e, &end, 16)); e = *end ? end + 1 : end; } return s; }();
    if (!deadly.count(digest)) return;
    if (!strcmp(getenv("LIBRARY_END"), "crash")) prebuild_guard::crashed(gettid());
    _Exit(9);
}
static VKAPI_ATTR VkResult VKAPI_CALL create_module(VkDevice, const VkShaderModuleCreateInfo* i, const VkAllocationCallbacks*, VkShaderModule* o) {
    Digest d; d.bytes(i->pCode, i->codeSize); maybe_die(d.h); ++modules_live; *o = VkShaderModule(new Module{d.h}); return VK_SUCCESS; }
static VKAPI_ATTR void VKAPI_CALL destroy_module(VkDevice, VkShaderModule m, const VkAllocationCallbacks*) { auto* x = reinterpret_cast<Module*>(m); CHECK(x && x->live.exchange(false)); --modules_live; }
static VKAPI_ATTR VkResult VKAPI_CALL set_layout(VkDevice, const VkDescriptorSetLayoutCreateInfo* i, const VkAllocationCallbacks*, VkDescriptorSetLayout* o) {
    Digest d; d.v(i->flags); for (uint32_t k = 0; k < i->bindingCount; ++k) { auto& b = i->pBindings[k]; d.v(b.binding); d.v(b.descriptorType); d.v(b.descriptorCount); d.v(b.stageFlags); } *o = VkDescriptorSetLayout(d.h); return VK_SUCCESS; }
static VKAPI_ATTR VkResult VKAPI_CALL layout(VkDevice, const VkPipelineLayoutCreateInfo* i, const VkAllocationCallbacks*, VkPipelineLayout* o) {
    ++layouts_made; Digest d; d.bytes(i->pSetLayouts, i->setLayoutCount * 8); d.bytes(i->pPushConstantRanges, i->pushConstantRangeCount * sizeof(VkPushConstantRange)); *o = VkPipelineLayout(d.h); return VK_SUCCESS; }
static VKAPI_ATTR VkResult VKAPI_CALL create_pipeline(VkDevice, VkPipelineCache, uint32_t n, const VkGraphicsPipelineCreateInfo* i, const VkAllocationCallbacks*, VkPipeline* o) {
    if (lost_after >= 0 && !lost_after--) return VK_ERROR_DEVICE_LOST;
    CHECK(n == 1); Digest d; VkPipelineCreationFeedback* feedback = nullptr;
    d.v(i->flags);
    for (auto* p = static_cast<const VkBaseInStructure*>(i->pNext); p; p = p->pNext) {
        if (p->sType == VK_STRUCTURE_TYPE_PIPELINE_CREATION_FEEDBACK_CREATE_INFO) feedback = reinterpret_cast<const VkPipelineCreationFeedbackCreateInfo*>(p)->pPipelineCreationFeedback;
        else { CHECK(p->sType == VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO); auto& r = *reinterpret_cast<const VkPipelineRenderingCreateInfo*>(p);
            d.v(r.viewMask); d.v(r.colorAttachmentCount); d.bytes(r.pColorAttachmentFormats, r.colorAttachmentCount * 4); d.v(r.depthAttachmentFormat); d.v(r.stencilAttachmentFormat); }
    }
    for (uint32_t k = 0; k < i->stageCount; ++k) { auto& s = i->pStages[k]; auto* m = reinterpret_cast<Module*>(s.module); CHECK(m->live && !s.pNext && !s.flags);
        d.v(s.stage); d.v(m->digest); d.bytes(s.pName, strlen(s.pName)); if (auto* z = s.pSpecializationInfo) { d.bytes(z->pMapEntries, z->mapEntryCount * sizeof(VkSpecializationMapEntry)); d.bytes(z->pData, z->dataSize); } }
    auto& vi = *i->pVertexInputState; d.bytes(vi.pVertexBindingDescriptions, vi.vertexBindingDescriptionCount * sizeof(VkVertexInputBindingDescription)); d.bytes(vi.pVertexAttributeDescriptions, vi.vertexAttributeDescriptionCount * sizeof(VkVertexInputAttributeDescription));
    d.v(i->pInputAssemblyState->topology); if (i->pTessellationState) d.v(i->pTessellationState->patchControlPoints);
    auto& r = *i->pRasterizationState; d.v(r.depthClampEnable); d.v(r.polygonMode); d.v(r.cullMode); d.v(r.frontFace); if (r.pNext) d.v(static_cast<const VkPipelineRasterizationDepthClipStateCreateInfoEXT*>(r.pNext)->depthClipEnable);
    auto& ms = *i->pMultisampleState; d.v(ms.rasterizationSamples); d.v(*ms.pSampleMask); d.v(ms.alphaToCoverageEnable); d.v(ms.sampleShadingEnable);
    auto& ds = *i->pDepthStencilState; d.v(ds.flags); d.v(ds.depthTestEnable); d.v(ds.depthCompareOp); d.v(ds.stencilTestEnable);
    auto& cb = *i->pColorBlendState; d.v(cb.flags); d.v(cb.attachmentCount); d.bytes(cb.pAttachments, cb.attachmentCount * sizeof(VkPipelineColorBlendAttachmentState));
    d.bytes(i->pDynamicState->pDynamicStates, i->pDynamicState->dynamicStateCount * 4); d.v(uint64_t(i->layout)); maybe_die(d.h);
    const int now = ++compiles_now; int peak = compiles_peak; while (now > peak && !compiles_peak.compare_exchange_weak(peak, now)) {}
    bool hit; { std::lock_guard l(seen_mutex); seen.insert(d.h); twice += in_work.count(d.h) != 0; in_work.insert(d.h); hit = driver_cache.count(d.h); if (!hit) ++not_in_cache; driver_cache.insert(d.h); }
    if (!hit && compile_us) std::this_thread::sleep_for(std::chrono::microseconds(not_in_cache >= slow_from ? 300000 : compile_us.load()));
    if (hold.until) hold.compile(*i->pMultisampleState->pSampleMask);
    { std::lock_guard l(seen_mutex); in_work.erase(in_work.find(d.h)); }
    if (feedback) { feedback->flags = VK_PIPELINE_CREATION_FEEDBACK_VALID_BIT | (hit ? VK_PIPELINE_CREATION_FEEDBACK_APPLICATION_PIPELINE_CACHE_HIT_BIT : 0); feedback->duration = 1; }
    count_in_advance(); --compiles_now; ++graphics_made; ++pipelines_live; *o = VkPipeline(d.h | 1); return VK_SUCCESS; }
static VKAPI_ATTR VkResult VKAPI_CALL create_compute(VkDevice, VkPipelineCache, uint32_t n, const VkComputePipelineCreateInfo* i, const VkAllocationCallbacks*, VkPipeline* o) {
    CHECK(n == 1 && i->pNext && !i->stage.pNext && !i->stage.flags && !i->stage.pSpecializationInfo && i->stage.stage == VK_SHADER_STAGE_COMPUTE_BIT);
    auto* f = static_cast<const VkPipelineCreationFeedbackCreateInfo*>(i->pNext); CHECK(f->sType == VK_STRUCTURE_TYPE_PIPELINE_CREATION_FEEDBACK_CREATE_INFO && !f->pNext && f->pipelineStageCreationFeedbackCount == 1 && f->pPipelineStageCreationFeedbacks);   /* r44p1 writes to the stage entry unasked */
    auto* m = reinterpret_cast<Module*>(i->stage.module); CHECK(m->live);
    Digest d; d.v(uint32_t(0xC0)); d.v(i->flags); d.v(m->digest); d.bytes(i->stage.pName, strlen(i->stage.pName)); d.v(uint64_t(i->layout)); maybe_die(d.h);
    bool hit; { std::lock_guard l(seen_mutex); seen.insert(d.h); hit = driver_cache.count(d.h); if (!hit) ++not_in_cache; driver_cache.insert(d.h); }
    const int now = ++compiles_now; int peak = compiles_peak; while (now > peak && !compiles_peak.compare_exchange_weak(peak, now)) {}
    if (!hit && compile_us) std::this_thread::sleep_for(std::chrono::microseconds(compile_us));
    --compiles_now; ++computes_made; graphics_before_compute = graphics_made.load();
    f->pPipelineCreationFeedback->flags = VK_PIPELINE_CREATION_FEEDBACK_VALID_BIT | (hit ? VK_PIPELINE_CREATION_FEEDBACK_APPLICATION_PIPELINE_CACHE_HIT_BIT : 0);
    ++pipelines_live; *o = VkPipeline(d.h | 1); return VK_SUCCESS; }
static VKAPI_ATTR void VKAPI_CALL destroy_pipeline(VkDevice, VkPipeline p, const VkAllocationCallbacks*) { CHECK(p); --pipelines_live; }
static VKAPI_ATTR VkResult VKAPI_CALL cache_data(VkDevice, VkPipelineCache, size_t* n, void* p) { *n = 4096; if (p) memset(p, 7, 4096); return VK_SUCCESS; }
static VKAPI_ATTR VkResult VKAPI_CALL create_cache(VkDevice, const VkPipelineCacheCreateInfo*, const VkAllocationCallbacks*, VkPipelineCache* o) { *o = VkPipelineCache(1); return VK_SUCCESS; }
static VKAPI_ATTR void VKAPI_CALL properties(VkPhysicalDevice, VkPhysicalDeviceProperties* p) { memset(p, 0, sizeof *p); p->vendorID = 0x13b5; }
static VKAPI_ATTR VkResult VKAPI_CALL create_buffer(VkDevice, const VkBufferCreateInfo*, const VkAllocationCallbacks*, VkBuffer* o) { *o = VkBuffer(1); return VK_SUCCESS; }
static VKAPI_ATTR void VKAPI_CALL requirements(VkDevice, VkBuffer, VkMemoryRequirements* r) { *r = {65536, 256, 1}; }
static VKAPI_ATTR VkResult VKAPI_CALL bind_buffer(VkDevice, VkBuffer, VkDeviceMemory, VkDeviceSize) { return VK_SUCCESS; }
}

/* main MODE ASSETS DXBC_DIR SHADER_LIST CAPS OUT [CACHE] */
int main(int argc, char** argv) {
    using namespace rdvk;
    CHECK(argc >= 7);
    const std::string mode = argv[1]; assets_dir = argv[2]; const std::string dxbc = argv[3];
    static std::string files = getenv("LIBRARY_FILES") ? getenv("LIBRARY_FILES") : std::string(argv[6]) + ".files"; mkdir(files.c_str(), 0700); if (mode != "again" && !getenv("LIBRARY_OWN")) remove((files + "/rdvk-pipeline-warm.bin").c_str());
    host_storage.files_dir = files.c_str(); host_storage.in_gameplay = [] { return playing.load(); }; host_storage.warm_little = [](int) { return uint64_t(0); };
    vk.vkCreateShaderModule = create_module; vk.vkDestroyShaderModule = destroy_module; vk.vkCreateDescriptorSetLayout = set_layout; vk.vkCreatePipelineLayout = layout;
    vk.vkCreateGraphicsPipelines = create_pipeline; vk.vkCreateComputePipelines = create_compute;
    host_storage.playtest_work = [](uint32_t kind, uint64_t) { if (kind == RDVK_PT_DRAW) ++render_compiles; }; vk.vkDestroyPipeline = destroy_pipeline; vk.vkGetPipelineCacheData = cache_data;
    vk.vkCreateBuffer = create_buffer; vk.vkGetBufferMemoryRequirements = requirements; vk.vkBindBufferMemory = bind_buffer;
    vk.vkCreatePipelineCache = create_cache; vk.vkGetPhysicalDeviceProperties = properties;
    if (mode == "bare") {   /* the APK's seed: 32 bytes of Vulkan's header for this device, then data */
        const std::string path = files + "/rdvk-pipeline-cache.bin"; uint32_t head[1024] = {32, 1, 0x13b5, 0}; auto look = [&] { return read_file(path); };
        FILE* f = fopen(path.c_str(), "wb"); CHECK(f && fwrite(head, 1, sizeof head, f) == sizeof head && !fclose(f));
        gpu.device = VkDevice(1); pipeline_cache_init();
        for (int i = 0; i < 100 && look().size() != 4096 + 32; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(20));
        auto saved = look(); CHECK(saved.size() == 4096 + 32 && !memcmp(saved.data(), "RDVKPC01", 8) && saved[32] == 7 && saved.back() == 7);
        puts("bare file saved with a header"); fflush(stdout); _Exit(0);
    }
    gpu.device = VkDevice(1); pipeline_cache_init(); auto& c = gpu.caps; c.geometry = c.tessellation = c.depth_clip = c.depth_clamp = c.independent_blend = true;
    c.min_storage_offset = 64; c.max_stage_storage_buffers = 1u << 20; c.max_push_descriptors = 32;
    const std::string caps = argv[5];   /* mali: one draw that blends in the shader; panvk: two draws; turnip: dual source */
    if (caps == "mali") { c.tile_color = true; c.push_descriptor = true; c.min_storage_offset = 256; } else if (caps == "turnip") { c.dual_src_blend = true; c.push_descriptor = true; } else CHECK(caps == "panvk");
    const bool game = mode == "game" || mode == "compute";   /* only what the game itself asks for */
    if (mode != "play-default") props["debug.prey.rdvk_library"] = game ? "0" : "1";
    if (mode == "play-menu") props["debug.prey.rdvk_library"] = "menu";
    if (mode == "play-default" || caps == "turnip") c.driver_id = caps == "turnip" ? VK_DRIVER_ID_MESA_TURNIP : caps == "panvk" ? VK_DRIVER_ID_MESA_PANVK : VK_DRIVER_ID_ARM_PROPRIETARY;
    if (argc > 7 && !strncmp(argv[7], "driver", 6)) c.driver_id = VkDriverId(atoi(argv[7] + 6));
    if (argc > 7 && mode != "hold" && strncmp(argv[7], "driver", 6)) for (auto line : [&] { std::vector<uint64_t> v; FILE* f = fopen(argv[7], "r"); CHECK(f); unsigned long long x; while (fscanf(f, "%llx", &x) == 1) v.push_back(x); fclose(f); return v; }()) driver_cache.insert(line);
    if (!mode.compare(0, 4, "play") || mode == "lost") { playing = 1; compile_us = 2000; }
    if (!mode.compare(0, 4, "play") && mode != "play-rest") props["debug.prey.library_rest"] = "1";
    const bool quiet = mode == "play-serial" || mode == "play-menu" || (mode == "play-default" && argc > 7);
    serial = mode == "play-serial" || (argc > 9 && !strcmp(argv[9], "serial"));
    if (mode == "lost") lost_after = 5;
    struct Item { int stage; std::string hash; }; std::vector<Item> list;
    { FILE* f = fopen(argv[4], "r"); CHECK(f); int s; char h[32]; while (fscanf(f, "%d %31s", &s, h) == 2) list.push_back({s, h}); fclose(f); }
    const Kind kinds[] = {Kind::VertexShader, Kind::HullShader, Kind::DomainShader, Kind::GeometryShader, Kind::PixelShader, Kind::ComputeShader};
    /* The library run has one shader of the game that no recipe names as its only trigger: a compute shader does not count, so the first of the list starts it. */
    if (mode == "hold") {   /* CACHE is the switch here: 0 or 1 */
        playing = 1; props["debug.prey.rdvk_library"] = "0"; props["debug.prey.async_hold"] = argv[8];
        Shader* sh[5] = {};
        for (int st : {int(VS), int(PS)}) for (auto& it : list) if (it.stage == st) { auto b = read_file(dxbc + "/" + it.hash + ".dxbc"); CHECK(!create_shader(kinds[st], b.data(), b.size(), &sh[st])); break; }
        std::this_thread::sleep_for(std::chrono::milliseconds(300));
        const PipelineLayout* lay = pipeline_layout(sh, 5, false);
        InputLayout input; for (uint32_t i = 0; i < 6; ++i) input.attributes.push_back({i, 0, 2, 16 * i, VK_FORMAT_R32G32B32A32_SFLOAT}); input.bindings.push_back({0, false, 0});
        /* One pipeline asked for every 5 ms as by a frame. waited: a call stood until the compile ended; began: when that last call was made; rank: its place among the compiles; longest_call: without the one that waited. */
        auto scenario = [&](const char* name, uint32_t colors, size_t attributes, int until, uint32_t mask, int others) {
            InputLayout in; in.attributes.assign(input.attributes.begin(), input.attributes.begin() + attributes); in.bindings = input.bindings; in.key = attributes;
            auto key_of = [&](uint32_t m) { GraphicsKey k{}; k.shader[VS] = sh[VS]; k.shader[PS] = colors ? sh[PS] : nullptr; k.color_count = colors; for (uint32_t i = 0; i < colors; ++i) k.color[i] = VK_FORMAT_R8G8B8A8_UNORM; k.depth = VK_FORMAT_D32_SFLOAT; k.topology_class = 2; k.sample_mask = m; k.input = in.key; return k; };
            hold.frames = hold.begun = hold.rank = 0; hold.asked = mask; hold.waited = false; hold.until = until; double longest = 0, frame = 0, began = 0, last = 0; int left_out = 0; const auto t0 = std::chrono::steady_clock::now(); auto ms = [](auto d) { return std::chrono::duration<double, std::milli>(d).count(); };
            for (int o = 0; o < others; ++o) { bool later; hold.call = Hold::now(); graphics_pipeline(key_of(mask + 100 + o), lay, &in, nullptr, nullptr, true, &later); hold.call = 0; }
            for (;;) { bool later = false; const auto a = std::chrono::steady_clock::now(); began = ms(a - t0); frame = std::max(frame, began - last); last = began;
                hold.call = Hold::now(); VkPipeline p = graphics_pipeline(key_of(mask), lay, &in, nullptr, nullptr, true, &later); hold.call = 0;
                if (!p || !hold.waited) longest = std::max(longest, ms(std::chrono::steady_clock::now() - a)); CHECK(p || later); if (p) break; hold.frames = ++left_out; pipeline_warm_present(true); std::this_thread::sleep_for(std::chrono::milliseconds(5)); }
            printf("%s waited=%d frames=%d longest_call=%.0f began=%.0f longest_frame=%.0f rank=%d\n", name, int(hold.waited), left_out, longest, began, frame, hold.rank.load()); fflush(stdout);
        };
        scenario("mesh", 1, 5, 40, 1, 0); scenario("fullscreen", 1, 3, 40, 2, 0); scenario("shadow", 0, 5, 40, 3, 0);
        scenario("too_long", 4, 6, 1 << 30, 4, 0); scenario("queued", 1, 6, 12, 5, 8);
        _Exit(0);
    }
    if (mode == "ready" && getenv("LIBRARY_SLOW_FROM")) slow_from = atoi(getenv("LIBRARY_SLOW_FROM"));
    if (mode == "ready") compile_us = 5000;   /* the menu after a first start: every shader is there and the driver knows nothing */
    size_t made = 0; if (mode == "compute") { list.erase(std::remove_if(list.begin(), list.end(), [](auto& it) { return it.stage != 5; }), list.end()); compile_us = 25000; }
    FILE* names = game ? fopen((std::string(argv[6]) + ".modules").c_str(), "w") : nullptr;   /* stage, shader, digest of its module */
    for (auto& it : list) { auto b = read_file(dxbc + "/" + it.hash + ".dxbc"); CHECK(!b.empty()); Shader* s = nullptr; CHECK(!create_shader(kinds[it.stage], b.data(), b.size(), &s) && s && s->hash == strtoull(it.hash.c_str(), nullptr, 16)); ++made; if (names) { Digest d; d.bytes(s->spirv().data(), s->spirv().size() * 4); fprintf(names, "%d %s %016llx\n", it.stage, it.hash.c_str(), (unsigned long long)d.h); } if (!game && mode != "ready") break;
        if (it.stage != 5) continue;
        /* Context::run_dispatch: a dynamic structured buffer that a texel declaration reads is bound as words; t23 of the light shaders has 64 of 4 bytes, t0 of the culling 255 of 80. */
        std::vector<texel::Slot> slots;
        for (auto& b : s->bindings) {
            if (b.type == VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER && b.binding == 855) slots.push_back({855, 42, 0, 64, 0});
            if (b.type == VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER && b.binding == 832 && s->hash == 0x7b24c3da429b10f6ull) slots.push_back({832, 42, 0, 5100, 0});
            if (mode == "compute" && b.type == VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER) slots.push_back({b.binding, 42, 0, 169280, 0});   /* the light lists of 1472x736 on Mali */
        }
        const Shader* cs = shader_texel_variant(s, slots); CHECK(cs); CHECK(compute_pipeline(cs, pipeline_layout(&cs, 1, true))); CHECK(compute_pipeline(cs, pipeline_layout(&cs, 1, true))); }
    if (names) fclose(names);
    auto settle = [&] { size_t last = ~size_t(0); for (int same = 0; same < 12;) { std::this_thread::sleep_for(std::chrono::milliseconds(250)); size_t n; { std::lock_guard l(seen_mutex); n = seen.size(); } same = n == last ? same + 1 : 0; last = n; } };
    if (game) settle();
    else if (mode == "cut") {   /* the app is killed after a save in the middle of the list */
        for (size_t n = 0; n < 300;) { std::this_thread::sleep_for(std::chrono::milliseconds(1)); std::lock_guard l(seen_mutex); n = seen.size(); }
        CHECK(!library_done && pipeline_cache_save());
    }
    else {
        if (mode == "play-rest") {   /* 60 ms a build: a rest of 180 ms after each; the pause menu ends it and lets all three work */
            compile_us = 60000; std::this_thread::sleep_for(std::chrono::seconds(4)); size_t n; { std::lock_guard l(seen_mutex); n = seen.size(); }
            printf("built_in_play=%zu\n", n); compile_us = 0; playing = 0; }
        if (quiet) {   /* nothing in play, everything afterwards */
            std::this_thread::sleep_for(std::chrono::seconds(2)); { std::lock_guard l(seen_mutex); CHECK(seen.empty() && !library_done); }
            playing = 0; compile_us = 0; }
        if (mode == "home") {   /* the player leaves the app in the middle of the list and comes back */
            auto count = [&] { std::lock_guard l(seen_mutex); return seen.size(); };
            auto note = [&] { auto b = read_file(files + "/rdvk-prebuild-guard-" + std::to_string(uint32_t(c.driver_id)) + ".bin"); uint64_t at = 0; CHECK(b.size() > 16); memcpy(&at, &b[b.size() - 16], 8); return at != 0; };
            auto pause = [] { std::this_thread::sleep_for(std::chrono::milliseconds(700)); };
            compile_us = 10000; while (count() < 300) std::this_thread::sleep_for(std::chrono::milliseconds(1));
            const bool before = note(); in_front = 0; pause(); const size_t n = count(); const bool away = note(); pause(); const size_t m = count(); in_front = 1; pause();
            printf("home note=%d away=%d built_away=%zu back=%d\n", before, away, m - n, note()); fflush(stdout); compile_us = 0;
        }
        const auto t0 = std::chrono::steady_clock::now();
        while (!library_done) { std::this_thread::sleep_for(std::chrono::milliseconds(20)); if (playing) pipeline_warm_present(true); CHECK(std::chrono::steady_clock::now() - t0 < std::chrono::seconds(240)); }
        std::this_thread::sleep_for(std::chrono::milliseconds(300));
    }
    std::lock_guard l(seen_mutex);
    printf("twice_at_once=%u\nin_advance=%u no_note=%u syncs=%d\n", twice, in_advance.load(), no_note.load(), syncs);
    printf("computes=%u after_graphics=%u render_compiles=%u\n", computes_made.load(), graphics_before_compute.load(), render_compiles.load());
    printf("shaders=%zu pipelines=%zu distinct=%zu not_in_cache=%u live_pipelines=%d live_modules=%d peak=%d layouts=%d diags=%u\n%s\n", made, seen.size(), std::set<uint64_t>(seen.begin(), seen.end()).size(), not_in_cache.load(), pipelines_live.load(), modules_live.load(), compiles_peak.load(), layouts_made.load(), diags.load(), last_warm.c_str());
    FILE* f = fopen(argv[6], "w"); CHECK(f); for (uint64_t h : seen) fprintf(f, "%016llx\n", (unsigned long long)h); fclose(f);
    fflush(stdout); _Exit(0);
}
