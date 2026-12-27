/* Vulkan device, memory, frames and uploads of the native rendering device. */
#pragma once
#include <unordered_map>
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>
#include "vk.h"

namespace rdvk {

struct Allocation {
    VkDeviceMemory memory = VK_NULL_HANDLE;
    VkDeviceSize offset = 0, size = 0;
    uint8_t* mapped = nullptr;  /* host pointer of offset 0 when the memory is host visible */
    int32_t block = -1;         /* -1: dedicated allocation */
    uint32_t type = 0;
};

/* Sub-allocates 64 MiB blocks per memory type with a sorted free list; big requests get their
 * own allocation.  Thread safe. */
class Allocator {
public:
    ~Allocator();
    void init(const VkPhysicalDeviceMemoryProperties& properties, VkDeviceSize granularity);
    Allocation allocate(const VkMemoryRequirements& requirements, VkMemoryPropertyFlags required,
                        VkMemoryPropertyFlags preferred, bool dedicated = false);
    Allocation try_allocate(const VkMemoryRequirements& requirements);
    void release(const Allocation& allocation);
    void dump_blocks();
    void destroy();
    uint64_t allocated_bytes() const { return allocated_.load(std::memory_order_relaxed); }
    uint64_t used_bytes() const { return used_.load(std::memory_order_relaxed); }
private:
    void reap();
    void stop_reaper();
    void free_dedicated(const Allocation& a);
    VkResult allocate_backing(const VkMemoryAllocateInfo& info, VkDeviceMemory* out);
    std::mutex retire_mutex_;
    std::condition_variable retire_wake_;
    std::thread reaper_;
    Allocation retired_[8];
    unsigned retire_head_ = 0, retire_count_ = 0;
    VkDeviceSize pending_bytes_ = 0; // includes a free in progress
    bool stopping_ = false, running_ = false;
    struct Range { VkDeviceSize offset, size; };
    struct Block { VkDeviceMemory memory = VK_NULL_HANDLE; uint8_t* mapped = nullptr; VkDeviceSize size = 0; uint32_t type = 0; std::vector<Range> free; };
    int choose(uint32_t bits, VkMemoryPropertyFlags required, VkMemoryPropertyFlags preferred) const;
    std::mutex mutex_;
    VkPhysicalDeviceMemoryProperties properties_{};
    VkDeviceSize granularity_ = 1;
    std::vector<Block> blocks_;
    std::atomic<uint32_t> dedicated_count_{0};
    std::atomic<uint64_t> allocated_{0}, used_{0};
};

/* Linear host-visible ring for per-frame data (constant buffers, dynamic vertices, uploads):
 * chunks are recycled after the frame that used them completed on the GPU. */
struct Slice {
    VkBuffer buffer = VK_NULL_HANDLE;
    VkDeviceSize offset = 0, size = 0;
    uint8_t* data = nullptr;
    int32_t chunk = -1;
};
/* Chunks are recycled when the GPU finished the last frame that wrote them and no dynamic buffer
 * still keeps its contents there (retain/release: a D3D11 DISCARD buffer stays valid until its
 * next Map, possibly for many frames). */
class Ring {
public:
    void init(VkBufferUsageFlags usage, VkDeviceSize chunk, VkDeviceSize alignment);
    Slice allocate(VkDeviceSize size, VkDeviceSize alignment = 0, bool pin = false);
    /* The contents in `chunk` are no longer kept from now on; commands recorded up to `serial` may
     * still read them, so the chunk is not reused before that submission completed. */
    void release(int32_t chunk, uint64_t serial);
    /* Retired chunks whose frames completed but that dynamic contents still keep. */
    void pinned(uint64_t completed, std::vector<int32_t>& out);
    struct Stats { uint32_t chunks = 0, idle = 0, pinned = 0; uint64_t bytes = 0; };
    Stats stats();
    VkBufferUsageFlags usage() const { return usage_; }
    void log_chunks();   /* diagnostics: RDVK_RING line with every chunk's size and state */
    void frame_done(uint64_t completed_serial);  /* recycle chunks of completed frames */
    void frame_end(uint64_t serial);             /* chunks used so far belong to this serial */
    void destroy();
    uint64_t bytes() const { return bytes_; }
private:
    struct Chunk {
        VkBuffer buffer = VK_NULL_HANDLE; Allocation memory; VkDeviceSize size = 0, used = 0;
        uint64_t generation = 0;
        bool recyclable = false;
        uint64_t idle_since = 0;   /* completed serial when the chunk became idle */
        std::atomic<uint64_t> serial{0};
        std::atomic<int32_t> refs{0};
    };
    int32_t make(VkDeviceSize size);
    VkDeviceSize missed_capacity_ = 0;  /* size that had no reusable idle chunk this submission */
    std::mutex mutex_;
    VkBufferUsageFlags usage_ = 0;
    VkDeviceSize chunk_ = 0, alignment_ = 16;
    std::deque<Chunk> chunks_;
    int32_t active_ = -1;
    std::vector<int32_t> retired_, idle_, empty_;   /* empty_: slots whose chunk was freed */
    uint64_t bytes_ = 0, rejected_pins_ = 0;
};

struct Features {
    bool push_descriptor = false, extended_dynamic_state3_clamp = false, extended_dynamic_state3_clip = false;
    bool shader_float16 = false;   /* FP16 arithmetic (the FP16 FSR 1 EASU shader) */
    bool robustness2_null = false, tessellation = false, geometry = false, bc = false, astc = true;
    bool compact_bc_cache = false;
    bool etc2 = false, astc_hdr = false;   /* textureCompressionETC2 (EAC included), textureCompressionASTC_HDR: the texture cache's formats */
    bool depth_clamp = false, sampler_anisotropy = false, independent_blend = false, index_uint8 = false;
    bool depth_bias_clamp = false, dual_src_blend = false, depth_clip = false;
    bool tile_color = false;
    int nodual = 0; // boot mode, also used by background pipeline warmup
    bool use_tile(int mode) const {
        return tile_color && (mode == 3 || (!dual_src_blend && mode != 1 && mode != 2));
    }
    bool host_query_reset = false, occlusion_precise = false;
    bool timeline_semaphore = false;   /* enabled on the device (Vulkan 1.2 timelineSemaphore) */
    bool reset_dynamic_per_pass = false;   /* re-set all dynamic state after each vkCmdBeginRendering (Mali) */
    bool defer_attachment_transitions = false;
    bool split_submits = false;
    /* vkCmdDispatchBase: Vulkan 1.1 core, or VK_KHR_device_group. False when the entry point did not load. */
    bool dispatch_base = false;
    uint32_t vendor = 0, device_id = 0, driver_id = 0, api = 0;
    uint32_t max_push_descriptors = 0, max_texel_elements = 0, max_storage_range = 0;
    uint32_t max_stage_storage_buffers = 0;
    uint32_t max_r32_uint_uav_elements = 0;
    VkDeviceSize min_uniform_offset = 256, min_storage_offset = 256, non_coherent_atom = 64;
    VkDeviceSize min_texel_offset = 1;
    float timestamp_period = 1.0f, max_anisotropy = 1.0f;
    char name[256] = {};
};

class Gpu {
public:
    ~Gpu();
    bool init();
    void destroy();

    VkInstance instance = VK_NULL_HANDLE;
    VkPhysicalDevice physical = VK_NULL_HANDLE;
    VkDevice device = VK_NULL_HANDLE;
    VkQueue queue = VK_NULL_HANDLE;
    uint32_t family = 0;
    Features caps;
    bool bo_depthstore = false, bo_reaper = false;
    VkPhysicalDeviceMemoryProperties memory_properties{};
    Allocator memory;
    Ring stream;   /* constant buffers, dynamic vertex/index data, small uploads */
    Ring staging;  /* texture and buffer uploads */

    /* Frames: one command buffer recorded by the render thread per submission.  A presented frame
     * often takes several submissions (a query GetData or a staging Map flushes mid-frame), so the
     * slots cover more than the two frames in flight: with 3, reusing the slot of three submissions
     * ago waited for the previous frame's GPU work and the CPU and the GPU ran in turn. */
    static constexpr unsigned FRAMES = 8;
    VkCommandBuffer cmd() { return frame().cmd; }
    /* Uploads from any thread, queued under upload_lock(): the render thread records them into the
     * frame's upload command buffer at the next submit, before cmd().  No two threads ever record
     * into one command pool (the PowerVR driver corrupted its heap when loader threads recorded
     * the upload buffer while the render thread recorded the frame from the same pool). */
    void upload(std::function<void(VkCommandBuffer)> record);
    void upload_copy(VkBuffer src, VkBuffer dst, const VkBufferCopy& region, uint64_t prior_use);
    static void before_buffer_copy(VkCommandBuffer cmd);
    std::unique_lock<std::mutex> upload_lock() { return std::unique_lock<std::mutex>(upload_mutex_); }
    /* vkWaitForFences without a timeout; retries waits a signal interrupted (Mali). */
    void wait_fence(VkFence fence, const char* what);
    /* Submits the frame's command buffers and queues any presentation behind them. */
    void submit(VkSemaphore wait = VK_NULL_HANDLE, VkPipelineStageFlags wait_stage = 0, VkSemaphore signal = VK_NULL_HANDLE,
                std::function<void()> present = {});
    void wait_idle();
    void queue_handed_over();   /* the queue thread has given every submission and present to the driver */
    void retire_completed(); /* Shutdown drain: prove fences and release work without slot reuse. */
    void wait_serial(uint64_t serial);       /* CPU wait until that submission completed */
    /* Bounded wait for one submitted serial (the GPU-hang hunt): VK_SUCCESS, VK_TIMEOUT or the error. */
    VkResult wait_serial_for(uint64_t serial, uint64_t timeout_ns);
    uint64_t serial() const { return serial_; }             /* serial of the commands being recorded */
    uint64_t completed() const { return completed_.load(std::memory_order_acquire); }
    bool statecache = true, descskip = true;
    bool fix_pin = true, fix_copy = true, fix_compact = true, fix_update = true, fix_retire = true;
    uint64_t proven() const { return fence_done_.load(std::memory_order_acquire); }
    bool can_retire(uint64_t serial, bool pressure);
    bool staged_write_ready(uint64_t serial, bool blocking);
    void defer(std::function<void()> destroy);              /* runs after the current serial completed */
    void poll();
    /* debug.prey.rdvk_fencegate=1: every 600 presented frames, RDVK_FENCEGATE marker_ahead_max / waits /
     * RDVK_FENCEGATE_POLL. No-op when the property is unset. */
    void dump_memory();
    void fencegate_periodic();
    void throttle_periodic();
    void throttle_present();
    bool fencegate() const { return fencegate_; }
    int diag_enabled = 0;
    int diag_shadow = 0;   /* 1: fence mode also records a buffer marker that completion ignores */
    uint32_t diag_ahead_n = 0, diag_checks_n = 0;
    void diag_boot();
    void diag_sample_fence();
    /* Completion marker (wiki note 24): every submission ends with a write of its serial into a small
     * host-visible buffer, so "is it done" is a memory read.  vkGetFenceStatus of Turnip on KGSL waits
     * for the GPU (KGSL_IOCTL_DEVICE_WAITTIMESTAMP_CTXTID); fences stay for the waits that must block.
     * debug.prey.rdvk_marker selects the mode. Unset/unknown uses the buffer fill marker; "timeline",
     * "query", "amd", "write", and "0" select their named modes. "write" records the fill but readers
     * ignore it; timeline signals the submission serial without commands in the stream. */
    uint64_t marker_done();
    bool has_marker() const { return marker_on_; }
    /* debug.prey.gputime=1 (PERF-PLAN 0.3): GPU time of every render pass and dispatch from timestamps
     * around them, read back when the frame slot is reused; RDVK_GPU_PASSES every 600 frames. */
    bool gputime = false;
    uint32_t timestamp(VkCommandBuffer cmd);   /* next query of the slot; UINT32_MAX when off or full */
    void timing_note(uint32_t q0, uint32_t q1, uint64_t key, const char* label, uint32_t draws);
    void timing_report(uint64_t frames);
    /* Render-thread sync statistics, printed as RDVK_SYNC every 600 frames. */
    struct SyncStats {
        uint64_t fence_waits = 0, fence_wait_ns = 0;     /* vkWaitForFences that blocked (> 50 us) */
        uint64_t status_calls = 0, status_ns = 0;        /* vkGetFenceStatus (fallback without the marker) */
        uint64_t submits = 0, submit_ns = 0;             /* vkQueueSubmit (+ present) */
        uint64_t slot_waits = 0, slot_wait_ns = 0;       /* begin_frame: waits for a free frame slot */
        uint64_t map_waits = 0, map_wait_ns = 0;         /* Map of a staging resource the GPU still used */
        uint64_t map_busy = 0;                           /* Map(DO_NOT_WAIT) answered WAS_STILL_DRAWING */
        uint64_t present_ns = 0;                         /* vkQueuePresentKHR */
        uint64_t stage_skip = 0, dynamic_keep = 0, busy_update = 0, replay = 0, compact_open = 0;
        uint64_t copy_dep = 0, upload_dep = 0, retire_checks = 0, retire_ready = 0;
        uint64_t acquire_ns = 0;                         /* vkAcquireNextImageKHR */
    } sync;

private:
    bool init_provider(PFN_vkGetInstanceProcAddr get, bool& device_created);
    struct Frame {
        VkCommandPool pool = VK_NULL_HANDLE;
        VkCommandBuffer cmd = VK_NULL_HANDLE, upload = VK_NULL_HANDLE;
        VkFence fence = VK_NULL_HANDLE;
        uint64_t serial = 0;   /* after submit, the serial this slot's fence covers; equals serial_ while recording */
        std::vector<std::function<void()>> garbage;
        bool ends_present = false, timed_upload = false;
        VkQueryPool timing = VK_NULL_HANDLE;
        uint32_t timing_used = 0;
        struct Timed { uint32_t q0, q1; uint64_t key; uint32_t draws; char label[72]; };
        std::vector<Timed> timed;
    };
    static constexpr uint32_t TIMING_QUERIES = 768;
    struct TimingStat { double ns = 0; uint64_t count = 0, draws = 0; char label[72] = {}; };
    std::unordered_map<uint64_t, TimingStat> timing_stats_;
    double timing_slot_ns_ = 0;
    uint64_t timing_slots_ = 0;
    void timing_harvest(Frame& f);
    Frame& frame() { return frames_[serial_ % FRAMES]; }
    void begin_frame();
    Frame frames_[FRAMES];
    struct UploadJob {
        VkBuffer src = VK_NULL_HANDLE, dst = VK_NULL_HANDLE;
        VkBufferCopy region{};
        std::function<void(VkCommandBuffer)> record;   /* or a buffer copy */
        uint64_t prior_use = 0;
    };
    std::vector<UploadJob> uploads_;                   /* under upload_mutex_ */
    struct Submission {
        VkCommandBuffer buffers[2]{};
        uint32_t count = 0;
        VkSemaphore wait = VK_NULL_HANDLE, signal = VK_NULL_HANDLE;
        VkPipelineStageFlags wait_stage = 0;
        VkFence fence = VK_NULL_HANDLE;
        std::function<void()> present;
        uint64_t serial = 0;   /* serial marker_record wrote, and the timeline signal value */
    };
    void submit_now(Submission& job);
    void submit_loop();
    void stop_submit_thread();
    std::deque<Submission> submissions_;
    std::thread submit_thread_;
    std::mutex submissions_mutex_;
    std::condition_variable submissions_ready_;
    bool submitting_ = false, submission_stop_ = false;
    /* Newest serial whose vkQueueSubmit returned. A fence of a later one is the queue thread's. */
    std::atomic<uint64_t> handed_{0};
    bool handed_over(uint64_t serial) const {
        return !submit_thread_.joinable() || serial <= handed_.load(std::memory_order_acquire);
    }
    uint64_t handover_waits_ = 0, handover_wait_ns_ = 0;   /* render thread waited for the queue thread */
    uint64_t serial_ = 1;
    std::atomic<uint64_t> completed_{0};
    /* debug.prey.rdvk_fencegate, read once in init. When on, marker updates of completed_ cannot pass
     * fence_done_ (the newest serial a vkGetFenceStatus / vkWaitForFences success has proven). Turnip's
     * completion marker can become host-visible before the submit fence is signaled. Default off. */
    uint64_t retirement_probe_frame_ = 0;
    bool fencegate_ = false;
    uint32_t inflight_limit_ = 0, presentlag_limit_ = 0;
    bool presentlag_dxgi_ = false;
    uint64_t inflight_waits_ = 0, inflight_wait_ns_ = 0;
    uint64_t presentlag_waits_ = 0, presentlag_wait_ns_ = 0;
    uint64_t throttle_submits_ = 0, throttle_presents_ = 0;
    std::deque<uint64_t> present_serials_;
    std::atomic<uint64_t> fence_done_{0};
    uint64_t marker_ahead_max_ = 0;    /* max(marker - fence_done_) while the gate is on */
    uint64_t fencegate_waits_ = 0;     /* wait_serial calls that issued a fence wait because of the gate */
    std::atomic<uint64_t> fencegate_polls_{0}; /* vkGetFenceStatus calls from poll while the gate is on */
    void note_fence(uint64_t serial);
    void note_marker_gap(uint64_t marker);
    void cap_marker(uint64_t at_least);
    void wait_serial_gated(uint64_t serial);
    void marker_init();
    void marker_init_timeline();
    void marker_record(VkCommandBuffer cmd, uint64_t serial);
    void shadow_init();
    uint64_t shadow_done();
    bool shadow_on_ = false;
    VkBuffer shadow_buf_ = VK_NULL_HANDLE;
    VkDeviceMemory shadow_mem_ = VK_NULL_HANDLE;
    volatile uint32_t* shadow_map_ = nullptr;
    bool shadow_coherent_ = true;
    uint32_t shadow_type_ = 0;
    VkDeviceSize shadow_bytes_ = 0;
    /* True for completion-reporting marker modes; false for off and diagnostic write. */
    bool marker_on_ = false;
    VkBuffer done_buf_ = VK_NULL_HANDLE;
    uint32_t done_type_ = 0;
    VkDeviceSize done_bytes_ = 0;
    VkDeviceMemory done_mem_ = VK_NULL_HANDLE;
    volatile uint32_t* done_map_ = nullptr;
    volatile uint32_t* write_map_ = nullptr;   /* "write": mapping kept, done_map_ left null */
    bool done_coherent_ = true;
    VkSemaphore timeline_ = VK_NULL_HANDLE;
    uint64_t timeline_last_ = 0;   /* highest serial signaled; 0 = none yet */
    VkQueryPool marker_queries_ = VK_NULL_HANDLE;
    std::atomic<uint64_t> query_serial_[FRAMES]{};
    std::atomic<uint64_t> query_done_{0};
    VkQueryPool playtest_queries_ = VK_NULL_HANDLE;
    uint64_t playtest_ns_ = 0;
    bool playtest_complete_ = true;
    uint32_t timestamp_valid_bits_ = 0;
    bool marker_query_ = false, marker_amd_ = false;
    std::mutex upload_mutex_, queue_mutex_, garbage_mutex_;
};

extern Gpu gpu;
uint32_t dxgi_frame_latency();
const char* vk_result(VkResult result);
void vk_check(VkResult result, const char* what);
/* Called once before a STOP for VK_ERROR_DEVICE_LOST (the GPU-hang hunt prints its pending operations). */
extern void (*device_lost_hook)();
}  // namespace rdvk
