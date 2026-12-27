/* The rendering context of the native Vulkan device: pipeline state, resource bindings, render
 * passes (dynamic rendering, clears folded into load ops), layout transitions, draws, dispatches,
 * uploads and maps.  Called directly by the native engine functions (engine.cpp); one recording
 * thread (the engine's renderer), uploads also from loader threads. */
#pragma once
#include <cstdint>
#include <cstring>
#include <deque>
#include <string>
#include <unordered_map>
#include <vector>
#include "equal_images.h"
#include "pipeline.h"
#include "ui_scope.h"

namespace rdvk {

enum Stage : uint32_t { VS = 0, HS = 1, DS = 2, GS = 3, PS = 4, CS = 5, STAGES = 6 };
constexpr uint32_t MAX_CB = 15, MAX_SRV = 32, MAX_SAMPLER = 16, MAX_UAV = 8, MAX_VB = 8, MAX_RT = 8;

struct StageBindings {
    Buffer* cb[MAX_CB] = {};
    View* srv[MAX_SRV] = {};
    Sampler* sampler[MAX_SAMPLER] = {};
};

struct PipelineLayout;
struct SwapChainObject;
Shader* shader_texel_variant(Shader* base, const std::vector<texel::Slot>& slots);
void pipelines_forget_shader(Shader* shader);
void swapchain_destroy(Object* o);

/* The D3D11 state of a context as one value (Prey): ExecuteCommandList(restore=TRUE) saves and
 * restores it around a command list, ClearState and every command list start from the default. */
struct SavedState {
    Shader* shader[STAGES] = {};
    InputLayout* layout = nullptr;
    BlendState* blend = nullptr;
    float blend_factor[4] = {1, 1, 1, 1};
    uint32_t sample_mask = 0xFFFFFFFFu;
    DepthState* depth = nullptr;
    uint32_t stencil_ref = 0;
    RasterState* raster = nullptr;
    uint32_t topology = 4;
    d3d::VIEWPORT viewport{0, 0, 1, 1, 0, 1};
    bool viewport_set = false;
    d3d::RECT scissor{};
    bool scissor_set = false;
    PreyUiScope viewport_scope{}, scissor_scope{};
    StageBindings stage[STAGES];
    View* uav[MAX_UAV] = {};
    View* uav_gfx[MAX_UAV] = {};
    struct { Buffer* buffer = nullptr; uint32_t offset = 0, stride = 0; } vb[MAX_VB];
    Buffer* ib = nullptr;
    uint32_t ib_format = 57, ib_offset = 0;
    View* rtv[MAX_RT] = {};
    View* dsv = nullptr;
    uint32_t rt_count = 0;
};

class Context {
public:
    void init();
    void save_state(SavedState& out) const;
    void restore_state(const SavedState& in);
    void clear_state() { restore_state(SavedState()); }
    /* ---- state */
    void set_shader(Stage stage, Shader* shader);
    void set_constant_buffer(Stage stage, uint32_t slot, Buffer* buffer);
    void set_srv(Stage stage, uint32_t slot, View* view);
    void set_sampler(Stage stage, uint32_t slot, Sampler* sampler);
    void bind_constant_buffers(Stage stage, uint32_t start, uint32_t n, uint64_t list);   /* list: the caller's array of pointers, or 0 */
    void bind_srvs(Stage stage, uint32_t start, uint32_t n, uint64_t list);
    void bind_samplers(Stage stage, uint32_t start, uint32_t n, uint64_t list);
    void set_uav(uint32_t slot, View* view);
    /* Pixel-shader UAVs of OMSetRenderTargetsAndUnorderedAccessViews (Prey), apart from the compute ones. */
    void set_uav_gfx(uint32_t slot, View* view);
    void set_vertex_buffer(uint32_t slot, Buffer* buffer, uint32_t offset, uint32_t stride);
    void set_index_buffer(Buffer* buffer, uint32_t dxgi, uint32_t offset);
    void set_input_layout(InputLayout* layout);
    void set_topology(uint32_t d3d_topology);
    void set_blend(BlendState* state, const float factor[4], uint32_t mask);
    void set_depth(DepthState* state, uint32_t ref);
    void set_raster(RasterState* state);
    void set_viewport(const d3d::VIEWPORT& viewport);
    void set_scissor(const d3d::RECT& rect);
    void set_targets(uint32_t count, View* const* rtvs, View* dsv);
    /* ---- commands */
    void clear_rtv(View* rtv, const float color[4]);
    void clear_dsv(View* dsv, uint32_t flags, float depth, uint8_t stencil);
    void clear_uav(View* uav, const uint32_t values[4], bool floats);
    void draw(uint32_t count, uint32_t first, uint32_t instances = 1, uint32_t first_instance = 0);
    void draw_indexed(uint32_t count, uint32_t first, int32_t base, uint32_t instances = 1, uint32_t first_instance = 0, bool instanced = false);
    void dispatch(uint32_t x, uint32_t y, uint32_t z) { run_dispatch(x, y, z, nullptr, 0); }
    /* Prey: Draw(Indexed)InstancedIndirect and DispatchIndirect (arguments in a DRAWINDIRECT_ARGS buffer). */
    void draw_indirect(Buffer* args, uint32_t offset, bool indexed);
    void dispatch_indirect(Buffer* args, uint32_t offset) { if (args && args->buffer) run_dispatch(1, 1, 1, args, offset); }
    void copy_resource(Resource* dst, Resource* src);
    void copy_region(Resource* dst, uint32_t dst_sub, uint32_t x, uint32_t y, uint32_t z, Resource* src, uint32_t src_sub, const d3d::BOX* box);
    void generate_mips(View* srv);
    void update_subresource(Resource* r, uint32_t sub, const d3d::BOX* box, const void* data, uint32_t row_pitch, uint32_t depth_pitch);
    uint32_t map(Resource* r, uint32_t sub, uint32_t type, uint32_t flags, d3d::MAPPED_SUBRESOURCE* out);
    void unmap(Resource* r, uint32_t sub);
    /* Fast path of the engine's constant/vertex buffer updates: a new slice with the data. */
    uint8_t* discard(Buffer* b, uint32_t bytes);
    void flush();
    void wait_for(Resource* r);
    bool staging_busy(Resource* r, uint32_t flags);
    void timed_wait_for(Resource* r, uint32_t type, uint32_t flags);
    static bool property_flag_wait();
    void compact_stream();
    bool discard_home(Buffer* b);
    uint64_t home_buffers_ = 0, home_bytes_ = 0;   /* moved by compact_stream (cumulative) */
    /* ---- mobile pass policy (policy.cpp) */
    bool fp_skip_draw();
    void fp_clamp_dispatch(uint32_t& x, uint32_t& y);
    void present(SwapChainObject* swapchain, uint32_t interval);
    void ui_read(Resource* resource);
    void ui_write(Resource* resource);
    void ui_drain_depth(SwapChainObject* chain);
    void ui_clear_depth_alias(View* view, uint32_t flags, float depth, uint8_t stencil);
    void ui_fallback(SwapChainObject* chain, const char* reason);
    void ui_frame_end(SwapChainObject* chain);
    void ui_poll(SwapChainObject* chain);
    void ui_trace(const char* operation, Resource* resource, bool write = false);
    bool ui_copy(Resource* dst, uint32_t dst_sub, uint32_t x, uint32_t y, uint32_t z,
                 Resource* src, uint32_t src_sub, const d3d::BOX* box);
    bool ui_resolve_scene(SwapChainObject* chain);

    /* Raw barriers for the presenter; reset of the per-command-buffer caches after a submission. */
    void barrier(const VkImageMemoryBarrier& b, VkPipelineStageFlags src, VkPipelineStageFlags dst);
    void flush_barriers();
    void reset_command_state();
    /* ---- uploads (any thread) */
    void upload_texture_initial(Texture* t, const d3d::SUBRESOURCE_DATA* data);
    void upload_texture_blank(Texture* t);   /* an atlas before its first tile: black */
    void upload_buffer(Buffer* b, uint32_t offset, const void* data, uint32_t bytes, bool in_stream, bool staged_host_write = false);
    Slice stream_slice(VkDeviceSize bytes);
    /* An object is being destroyed: drop it from the bindings. */
    void forget(Object* o);
    /* ---- current input assembler bindings (saved/restored by the engine) */
    uint32_t vertex_stride(uint32_t slot) const { return slot < MAX_VB ? vb_[slot].stride : 0; }
    uint32_t index_format() const { return ib_format_; }
    Buffer* index_buffer() const { return ib_; }
    uint32_t index_offset() const { return ib_offset_; }
    InputLayout* input_layout() const { return layout_; }
    uint32_t topology() const { return topology_; }
    void vertex_binding(uint32_t slot, Buffer** buffer, uint32_t* offset, uint32_t* stride) const {
        const VertexBinding& b = vb_[slot < MAX_VB ? slot : 0];
        *buffer = slot < MAX_VB ? b.buffer : nullptr; *offset = b.offset; *stride = b.stride;
    }
    /* A world pass (mobile geometry): the G-buffer (two or more colour targets) or depth only. */
    bool world_pass() const {
        uint32_t colour = 0;
        for (uint32_t i = 0; i < rt_count_ && i < MAX_RT; ++i) colour += rtv_[i] != nullptr;
        return colour >= 2 || (colour == 0 && dsv_);
    }
    /* ---- statistics */
    uint64_t draws = 0, passes = 0, pipelines_created = 0, frames = 0;
    uint64_t diag_dummy_binds = 0;
    uint64_t frame_draws_mark_ = 0;   /* draws at the previous present */
    uint64_t pipelines_saved_ = 0;    /* pipelines_created at the last cache write */
    /* Why render passes ended (index = PassEnd), for RDVK_PASSES. */
    enum PassEnd : uint8_t { PE_OTHER, PE_TARGETS, PE_CLEAR_RTV, PE_CLEAR_DSV, PE_CLEAR_UAV, PE_SPLIT, PE_DISPATCH, PE_UNMAP,
                             PE_UPDATE_BUFFER, PE_UPDATE_TEXTURE, PE_COPY, PE_COPY_REGION, PE_MIPS, PE_WAIT, PE_FLUSH, PE_FORGET,
                             PE_POLICY, PE_PRESENT, PE_COUNT };
    uint64_t pass_ends[PE_COUNT] = {};
    uint64_t carried_clears = 0, geometry_barriers = 0;   /* RDVK_LEVER_STATS */
    bool direct_lists() const;                    /* command lists are played without the COM frame (deferred.cpp) */
    /* Occlusion queries.  A D3D11 Begin/End may span render passes, a Vulkan query may not: one
     * Vulkan query per render pass of the interval, summed by GetData (as DXVK does).  The first
     * native device answered every occlusion query with 0 samples, so content the engine culls by
     * occlusion (the HUD's scout portraits on the Mali tablet) vanished whenever the answer was
     * already complete.  debug.fp.rdvk_occlusion=stub|visible: old answer / always visible. */
    void query_begin(Query* q);
    void query_end(Query* q);
    int query_samples(Query* q, uint64_t* samples);   /* 1 ready, 0 not yet */
    void query_forget(Query* q);
    uint64_t query_stats[6] = {};   /* begins, ends, getdata, ready, not ready, ready and visible */
    /* One-frame draw trace (debug.fp.rdvk_trace=N: each new N traces the next frame). */
    bool tracing = false;
    Texture* dump_pending = nullptr;
    Texture* capture_copy_ = nullptr;   /* debug.fp.rdvk_capture=FI: rt0 right after draw FI of the traced frame */
    void capture_after_draw();
    uint64_t frame_draw_ = 0, skip_lo_ = 0, skip_hi_ = 0;   /* debug.fp.rdvk_skip=A-B: skip draws A..B-1 of each frame */
    bool skip_draw() { uint64_t i = frame_draw_++; return i >= skip_lo_ && i < skip_hi_; }   /* debug.fp.rdvk_debug bit 1: draws of the 1000x1334 texture opaque */   /* debug.fp.rdvk_dump=WxH: first such texture of the traced frame */
    void trace_draw(const char* kind, uint32_t count, uint32_t instances, bool skipped);
    void trace_poll();
    const char* last_diag_draw_ = nullptr;
    uint32_t diag_indexed_draws_ = 0;
    void record_draw(const char* kind);
    void sample_indices(uint32_t count, uint32_t first, int32_t base);
    /* GPU-hang hunt (debug.prey.rdvk_hunt=MODE[:FROM_FRAME], re-read every 30 frames): after the
     * immediate context's work calls, submit and wait for the GPU with a time limit.  MODE 1 syncs
     * after every non-draw operation and the first draw of each pass, MODE 2 after every call.
     * A wait that times out or loses the device logs the calls since the last completed sync
     * (RDVK_HUNT_STUCK / RDVK_HUNT_LOST) and writes their shaders to files/rdvk-hang-*. */
    int hunt_mode = 0;
    uint64_t hunt_from = 0;
    void hunt_after(unsigned slot, uint64_t a1, uint64_t a2, uint64_t a3);
    void hunt_present();

private:
    friend struct PipelineCache;
    struct UiOperation {
        Context& c;
        View* rt[MAX_RT]; View* ds;
        d3d::VIEWPORT viewport; d3d::RECT scissor;
        bool engaged = false, mapped = false, depth_write = false, draw = false, emitted = false;
        explicit UiOperation(Context& context, const char* operation, View** explicit_view = nullptr, const uint32_t* depth_clear = nullptr);
        ~UiOperation();
    };
    template<typename Command>
    __attribute__((always_inline)) void with_ui(const char* operation, View** view, Command&& command, const uint32_t* depth_clear = nullptr) {
        /* Disabled draws execute the original body after one branch, without
         * constructing/restoring a UI transaction on the command hot path. */
        if (ui_enabled.load(std::memory_order_relaxed)) {
            UiOperation ui(*this,operation,view,depth_clear);
            command();
        } else command();
    }
    template<typename Command>
    __attribute__((always_inline)) void with_ui_draw(const char* operation, Command&& command) {
        /* Specialize the outlined command for a real callback or an empty one.
         * The disabled specialization retains the original draw instructions. */
        if (ui_enabled.load(std::memory_order_relaxed)) {
            UiOperation ui(*this,operation);
            command([&] { ui.emitted = true; });
        } else command([] {});
    }
    bool ui_prepare(SwapChainObject* chain, View* color, View* depth, bool full_clear = false);
    View* ui_depth_view(SwapChainObject* chain, View* depth);
    bool ui_depth_writes(const View* view) const;
    bool ui_blit(Texture* dst, Texture* src, VkImageAspectFlags aspect);
    View* ui_pass_rt_[MAX_RT] = {};
    View* ui_pass_ds_ = nullptr;

    void hunt_sync();
    void hunt_dump();
    void hunt_state();
    std::deque<std::string> hunt_ops_, hunt_done_;
    std::vector<Shader*> hunt_shaders_;
    uint64_t hunt_pass_ = UINT64_MAX, hunt_syncs_ = 0, hunt_slow_ = 0;
    void begin_pass(bool clear_only = false);
    void maybe_split_submit();
    void geometry_visible();
    /* The screen rectangle of a decal box draw, set by draw_indexed for prepare_draw. */
    bool decal_box(uint32_t count, uint32_t first, int32_t base, uint32_t instances);
    bool decal_corners(uint32_t first, int32_t base);
    bool decal_draw(uint32_t count, uint32_t first, int32_t base, uint32_t instances);   /* before prepare_draw; true: a decal box */
    void decal_drawn();
    bool draw_box_on_ = false;          /* draw_box_ holds every pixel of the current draw */
    equal_images::Rect draw_box_;
    /* The cube of the decals, read once from the engine's buffers: where it came from and its extent. */
    struct DecalMesh {
        struct Key {
            const Buffer *vertices = nullptr, *indices = nullptr;
            uint64_t vertex_generation = 0, index_generation = 0;
            uint32_t vertex_offset = 0, stride = 0, position_offset = 0, position_format = 0, index_offset = 0, index_format = 0, first = 0;
            int32_t base = 0;
            bool operator==(const Key& o) const { return !memcmp(this, &o, sizeof o); }
        } key;
        static_assert(std::has_unique_object_representations_v<Key>);
        uint64_t vertex_at = 0, index_at = 0;   /* the bytes read */
        uint32_t vertex_bytes = 0, index_bytes = 0;
        bool ok = false;
        float lo[3] = {}, hi[3] = {};
    } decal_mesh_;
    void decal_mesh_written(const Buffer* b, uint64_t at, uint64_t size);
    uint32_t decal_reads_ = 0;
    uint64_t decal_read_frame_ = 0;
    uint32_t decal_draws_ = 0;          /* in the open pass */
    /* debug.prey.rdvk_decalmerge: the last whole copy of a colour target, and the views of its two images that the
     * decal draws used.  A joined draw has its bindings replaced from decal_join to decal_leave. */
    equal_images::Pair equal_;
    View *equal_rtv_[2] = {}, *equal_srv_[2] = {};
    View *joined_rtv_ = nullptr, *joined_srv_ = nullptr;
    bool joined_ = false, decal_current_ = false;   /* decal_current_: between decal_draw and decal_drawn */
    void equal_copied(Texture* dst, Texture* src);
    void equal_lost(const Object* image) { if (__builtin_expect(equal_.active(), 0)) equal_.wrote(image); }
    void equal_draw();
    void decal_join();
    void decal_leave();
    struct MergeStats { uint64_t frames = 0, passes = 0, draws = 0, merged = 0, whole = 0, overlap = 0, unknown = 0, other = 0; } merge_stats_;
    bool srv_ready(const View& view, VkImageLayout want) const;
    bool reads_compute_buffers() const;
    bool geometry_writes_buffers() const;
    bool compute_hidden_ = false;   /* a dispatch wrote buffers its barrier did not show to the geometry stages */
    bool compute_reads_ = false;    /* a dispatch read buffers that a geometry stage could overwrite: its barrier does not make those wait */
    void sync_pass();
    bool carry_clears();
    bool pass_stale_ = false;       /* the bound targets are not those of the open pass */
    uint32_t pass_rt_count_ = 0;
    void submit_commands();
    uint64_t batch_start_passes_ = 0, batch_start_draws_ = 0;
    uint32_t batch_dispatches_ = 0, frame_splits_ = 0, peak_splits_ = 0;
    uint64_t interval_splits_ = 0;
    void run_dispatch(uint32_t x, uint32_t y, uint32_t z, Buffer* indirect, uint32_t offset);
    void end_pass(uint8_t why = PE_OTHER);
    void open_query(Query* q);
    void close_query(Query* q);
    std::vector<Query*> active_queries_;
    Shader* graphics_stages_[5] = {};
    void backing_changed(Buffer* buffer);
    GraphicsKey draw_key_;
    VkPrimitiveTopology draw_topology_ = VK_PRIMITIVE_TOPOLOGY_MAX_ENUM;
    bool retry_pipeline_ = false;
    uint64_t reads_uploads_ = 0;      /* uploaded_layout_epoch before that check */
    uint64_t reads_checked_ = ~0ull;   /* the pass in which the last draw found every texture it samples ready (prepare_draw) */
    uint64_t prepared_draws_ = 0, keys_rebuilt_ = 0, descriptor_writes_skipped_ = 0, skipped_binds_ = 0, skipped_checks_ = 0;
    void prepare_draw();
    void prepare_dispatch();
    void bind_descriptors(VkPipelineBindPoint point, const PipelineLayout* layout, const Shader* const* shaders, uint32_t count);
    void transition(Texture* t, const VkImageSubresourceRange& range, VkImageLayout layout, bool rebind = false);
    void transition_view(View* v, VkImageLayout layout);
    void sweep_attachments(Texture* present_source = nullptr);
    VkImageLayout srv_layout(const View* v) const;
    void use(Resource* r) { r->last_use = gpu.serial(); }
    Shader* shader_for_views(Stage stage);
    const PipelineLayout* layout_for(const Shader* const* shaders, uint32_t count, bool compute);
    struct LayoutKey {
        const Shader* shader[5]; bool compute;
        bool operator==(const LayoutKey& o) const { return !memcmp(shader, o.shader, sizeof(shader)) && compute == o.compute; }
    };
    struct LayoutKeyHash {
        size_t operator()(const LayoutKey& k) const {
            uint64_t h = k.compute ? 7 : 3;
            for (const Shader* s : k.shader) { h ^= uint64_t(uintptr_t(s)); h *= 1099511628211ull; }
            return size_t(h ^ (h >> 29));
        }
    };
    std::unordered_map<LayoutKey, const PipelineLayout*, LayoutKeyHash> layout_cache_;
    bool fp_opaque_full_target() const;
    bool fp_outline_mask_target() const;
    bool fp_begin_lowres();
    void fp_finish_lowres();
    uint32_t fp_mode_ = 0, fp_stage_ = 0, fp_mask_draws_ = 0;
    bool fp_skip_outline_ = false, fp_lowres_ = false;
    Texture* fp_lowres_image_ = nullptr;
    View* fp_lowres_view_ = nullptr;
    View* fp_lowres_out_ = nullptr;
    struct {
        uint32_t count = 0; View* rtv[MAX_RT] = {}; View* dsv = nullptr;
        d3d::VIEWPORT viewport{}; bool viewport_set = false; d3d::RECT scissor{}; bool scissor_set = false;
    } fp_saved_;
    uint64_t fp_minmax_key_ = 0;
    const PipelineLayout* graphics_layout_ = nullptr;

    /* pipeline state */
    Shader* shader_[STAGES] = {};
    InputLayout* layout_ = nullptr;
    BlendState* blend_ = nullptr;
    float blend_factor_[4] = {1, 1, 1, 1};
    uint32_t sample_mask_ = 0xFFFFFFFFu;
    DepthState* depth_ = nullptr;
    uint32_t stencil_ref_ = 0;
    RasterState* raster_ = nullptr;
    uint32_t topology_ = 4;
    d3d::VIEWPORT viewport_{};
    d3d::RECT scissor_{};
    bool viewport_set_ = false, scissor_set_ = false;
    PreyUiScope viewport_scope_{}, scissor_scope_{};
    StageBindings stage_[STAGES];
    View* uav_[MAX_UAV] = {};
    View* uav_gfx_[MAX_UAV] = {};
    struct VertexBinding { Buffer* buffer = nullptr; uint32_t offset = 0, stride = 0; } vb_[MAX_VB];
    Buffer* ib_ = nullptr; uint32_t ib_format_ = 57, ib_offset_ = 0;

    /* render targets */
    View* rtv_[MAX_RT] = {};
    View* dsv_ = nullptr;
    uint32_t rt_count_ = 0;
    bool in_pass_ = false;
    /* Render area of the open pass: the first draw's viewport when it covers at most half of the
     * attachments (shadow atlas tiles); a draw outside it or a clear splits the pass. */
    VkRect2D pass_area_{};
    bool pass_area_limited_ = false;
    /* Diagnostics for >= 2048x2048 passes (RDVK_BIG_DRAW): what the shadow pool pass draws. */
    bool pass_big_ = false;
    uint32_t pass_vk_draws_ = 0;   /* vkCmdDraw* issued in the open pass (debug.prey.rdvk_bigpad) */
    void note_big_draw(const char* kind, uint32_t count, uint32_t instances, uint32_t first);
    bool viewport_rect(uint32_t width, uint32_t height, VkRect2D& out) const;
    /* debug.prey.gputime: first timestamp, signature and draw count of the open pass. */
    uint32_t pass_q0_ = UINT32_MAX;
    uint64_t pass_key_ = 0, pass_draws0_ = 0;
    char pass_label_[72] = {};
    struct PendingClear { bool color = false, depth = false, stencil = false, discard = false; VkClearValue value{}; };
    PendingClear clear_[MAX_RT + 1];
    std::vector<Texture*> attachment_layouts_;   /* textures left in attachment layout */
    /* Held clears (Texture::HeldClear, debug.prey.rdvk_foldclear): textures that hold one, and how they
     * ended (RDVK_PASSES folded_clears / settled_clears per frame). */
    std::vector<Texture*> held_;
    uint64_t held_folded_ = 0, held_settled_ = 0;
    bool hold_clear(View* v, bool color, bool depth, bool stencil, const VkClearValue& value);
    void fold_held_clears(uint32_t width, uint32_t height);
    void drop_held(Texture* t);
public:
    void settle(Texture* t);   /* records t's held clear now (ends an open pass) */
    void settle_all();
private:

    /* dynamic state already set in the current command buffer */
    VkPipeline bound_pipeline_ = VK_NULL_HANDLE;
    /* No dualSrcBlend: the pipeline of the second draw (dual_source.h), set together with bound_pipeline_. */
    VkPipeline dual_second_ = VK_NULL_HANDLE;
    uint64_t dual_draws_ = 0, tile_draws_ = 0;
    template <class Draw> void dual_draw(Draw&& draw);
    uint64_t dirty_ = ~0ull;
    VkCommandBuffer cmd_ = VK_NULL_HANDLE;
    VkSampler default_sampler_ = VK_NULL_HANDLE;
};

extern Context g_ctx;
VkCompareOp compare_of(uint32_t func);

/* Copy/blit bounds. width 0 means the side is a buffer (no image dimensions). */
struct CopySpan { uint32_t width = 0, height = 0, depth = 0, block = 1; };
CopySpan copy_span(const Texture* t);
/* Logs RDVK_COPY_OOB when the region misses either subresource. debug.prey.rdvk_copyclamp=1
 * also clamps it to both; false means the region became empty and the caller skips the copy. */
bool guard_copy(const char* site, CopySpan src, uint32_t src_mip, CopySpan dst, uint32_t dst_mip,
                VkOffset3D& src_off, VkOffset3D& dst_off, VkExtent3D& extent);
bool guard_blit(const char* site, CopySpan src, uint32_t src_mip, CopySpan dst, uint32_t dst_mip, VkImageBlit& region);
void rdvk_diag_present(uint64_t presented, int gameplay);
void rdvk_diag_loadstore();
void rdvk_diag_note_discard();
}  // namespace rdvk
