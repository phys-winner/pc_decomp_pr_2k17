#include "formats.h"
#include "stability.h"
#include "texcache.h"
#include "device.h"
#include <algorithm>
#include <cassert>
#include <cstdlib>
#include <dlfcn.h>
#include <cstring>
#include <pthread.h>
#include <system_error>
#include "rdvk.h"

namespace rdvk {
Vk vk;
Gpu gpu;
Gpu::~Gpu() { stop_submit_thread(); }

const char* vk_result(VkResult r) {
    switch (r) {
    case VK_SUCCESS: return "SUCCESS"; case VK_NOT_READY: return "NOT_READY"; case VK_TIMEOUT: return "TIMEOUT";
    case VK_SUBOPTIMAL_KHR: return "SUBOPTIMAL"; case VK_ERROR_OUT_OF_HOST_MEMORY: return "OUT_OF_HOST_MEMORY";
    case VK_ERROR_OUT_OF_DEVICE_MEMORY: return "OUT_OF_DEVICE_MEMORY"; case VK_ERROR_DEVICE_LOST: return "DEVICE_LOST";
    case VK_ERROR_OUT_OF_DATE_KHR: return "OUT_OF_DATE"; case VK_ERROR_SURFACE_LOST_KHR: return "SURFACE_LOST";
    case VK_ERROR_INITIALIZATION_FAILED: return "INITIALIZATION_FAILED"; case VK_ERROR_FEATURE_NOT_PRESENT: return "FEATURE_NOT_PRESENT";
    case VK_ERROR_EXTENSION_NOT_PRESENT: return "EXTENSION_NOT_PRESENT"; default: return "OTHER";
    }
}
void (*device_lost_hook)() = nullptr;
static void note_device_lost(VkResult r) {
    static bool once = false;
    if (r == VK_ERROR_DEVICE_LOST && device_lost_hook && !once) { once = true; device_lost_hook(); }
}
void vk_check(VkResult r, const char* what) {
    if (r == VK_SUCCESS) return;
    diag_failure(Diag::VkError, what, int(r));
    note_device_lost(r);
    /* the launcher's renderer failure policy: a lost device, or a failure before the first presented frame */
    if (r == VK_ERROR_DEVICE_LOST) renderer_failure(true, "%s: VK_ERROR_DEVICE_LOST (%d)", what, int(r));
    if (!any_present()) renderer_failure(false, "%s failed: %d %s", what, int(r), vk_result(r));
    stop("%s failed: %d %s", what, int(r), vk_result(r));
}

/* Count backing VkDeviceMemory allocations rather than suballocation requests. */
static void memory_add(uint32_t type, VkDeviceSize bytes) {
    __atomic_fetch_add(&host->memory_stats->type_bytes[type], bytes, __ATOMIC_RELAXED);
}
static void memory_remove(uint32_t type, VkDeviceSize bytes) {
    __atomic_fetch_sub(&host->memory_stats->type_bytes[type], bytes, __ATOMIC_RELAXED);
}

template<class Info, class Handle>
struct CountedObjects {
    using Create = VkResult (*)(VkDevice, const Info*, const VkAllocationCallbacks*, Handle*);
    using Destroy = void (*)(VkDevice, Handle, const VkAllocationCallbacks*);
    static inline Create create_driver;
    static inline Destroy destroy_driver;
    static inline uint64_t* count;

    static void install(Create& create, Destroy& destroy, uint64_t* counter) {
        create_driver = create;
        destroy_driver = destroy;
        count = counter;
        create = [](VkDevice device, const Info* info, const VkAllocationCallbacks* alloc, Handle* out) {
            VkResult result = create_driver(device, info, alloc, out);
            if (result == VK_SUCCESS) __atomic_fetch_add(count, 1, __ATOMIC_RELAXED);
            return result;
        };
        destroy = [](VkDevice device, Handle object, const VkAllocationCallbacks* alloc) {
            destroy_driver(device, object, alloc);
            if (object) __atomic_fetch_sub(count, 1, __ATOMIC_RELAXED);
        };
    }
};

/* ------------------------------------------------------------------ allocator */
void Allocator::init(const VkPhysicalDeviceMemoryProperties& properties, VkDeviceSize granularity) {
    if (gpu.bo_reaper) {
        stopping_ = false;
        try {
            reaper_ = std::thread([this] { reap(); });
            running_ = true;
        } catch (const std::system_error&) {
            log("RDVK dedicated reaper unavailable, freeing inline");
        }
    }
    properties_ = properties;
    granularity_ = std::max<VkDeviceSize>(granularity, 1);
}
int Allocator::choose(uint32_t bits, VkMemoryPropertyFlags required, VkMemoryPropertyFlags preferred) const {
    int fallback = -1;
    for (uint32_t i = 0; i < properties_.memoryTypeCount; ++i) {
        if (!(bits & (1u << i))) continue;
        VkMemoryPropertyFlags f = properties_.memoryTypes[i].propertyFlags;
        if ((f & required) != required) continue;
        if ((f & preferred) == preferred) return int(i);
        if (fallback < 0) fallback = int(i);
    }
    return fallback;
}
Allocation Allocator::allocate(const VkMemoryRequirements& req, VkMemoryPropertyFlags required, VkMemoryPropertyFlags preferred, bool dedicated) {
    int type = choose(req.memoryTypeBits, required, preferred | required);
    if (type < 0) stop("no memory type for bits=0x%x required=0x%x", req.memoryTypeBits, required);
    bool host = properties_.memoryTypes[type].propertyFlags & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT;
    constexpr VkDeviceSize BLOCK = 64ull << 20;
    Allocation out;
    out.type = uint32_t(type);
    if (dedicated || req.size >= BLOCK / 2) {
        VkMemoryAllocateInfo info{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        info.allocationSize = req.size;
        info.memoryTypeIndex = uint32_t(type);
        vk_check(allocate_backing(info, &out.memory), "vkAllocateMemory(dedicated)");
        out.size = req.size;
        if (host) { void* p = nullptr; vk_check(vk.vkMapMemory(gpu.device, out.memory, 0, VK_WHOLE_SIZE, 0, &p), "vkMapMemory"); out.mapped = static_cast<uint8_t*>(p); }
        memory_add(out.type, req.size);
        ++dedicated_count_;
        allocated_ += req.size; used_ += req.size;
        return out;
    }
    VkDeviceSize alignment = std::max(req.alignment, granularity_);
    std::lock_guard lock(mutex_);
    for (int pass = 0; pass < 2; ++pass) {
        for (size_t b = 0; b < blocks_.size(); ++b) {
            Block& block = blocks_[b];
            if (block.type != uint32_t(type) || !block.memory) continue;
            for (size_t r = 0; r < block.free.size(); ++r) {
                Range range = block.free[r];
                VkDeviceSize start = (range.offset + alignment - 1) / alignment * alignment;
                if (start + req.size > range.offset + range.size) continue;
                VkDeviceSize end = start + req.size;
                block.free.erase(block.free.begin() + long(r));
                if (end < range.offset + range.size) block.free.insert(block.free.begin() + long(r), Range{end, range.offset + range.size - end});
                if (start > range.offset) block.free.insert(block.free.begin() + long(r), Range{range.offset, start - range.offset});
                out.memory = block.memory; out.offset = start; out.size = req.size; out.block = int32_t(b);
                out.mapped = block.mapped ? block.mapped + start : nullptr;
                used_ += req.size;
                return out;
            }
        }
        Block block;
        VkMemoryAllocateInfo info{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        info.allocationSize = BLOCK;
        info.memoryTypeIndex = uint32_t(type);
        vk_check(allocate_backing(info, &block.memory), "vkAllocateMemory(block)");
        if (host) { void* p = nullptr; vk_check(vk.vkMapMemory(gpu.device, block.memory, 0, VK_WHOLE_SIZE, 0, &p), "vkMapMemory"); block.mapped = static_cast<uint8_t*>(p); }
        block.size = BLOCK; block.type = uint32_t(type); block.free.push_back(Range{0, BLOCK});
        memory_add(block.type, BLOCK);
        allocated_ += BLOCK;
        auto empty = std::find_if(blocks_.begin(), blocks_.end(), [](const Block& b) { return !b.memory; });
        if (empty != blocks_.end()) *empty = std::move(block); else blocks_.push_back(std::move(block));
    }
    stop("allocator: no space for %llu bytes", (unsigned long long)req.size);
}
VkResult Allocator::allocate_backing(const VkMemoryAllocateInfo& info, VkDeviceMemory* out) {
    VkResult r = vk.vkAllocateMemory(gpu.device, &info, nullptr, out);
    if (!running_ || (r != VK_ERROR_OUT_OF_DEVICE_MEMORY && r != VK_ERROR_OUT_OF_HOST_MEMORY &&
                      r != VK_ERROR_TOO_MANY_OBJECTS)) return r;
    // A concurrent free may have completed just after the failed allocation.
    std::unique_lock lock(retire_mutex_);
    retire_wake_.wait(lock, [this] { return !pending_bytes_; });
    lock.unlock();
    return vk.vkAllocateMemory(gpu.device, &info, nullptr, out);
}
void Allocator::free_dedicated(const Allocation& a) {
    vk.vkFreeMemory(gpu.device, a.memory, nullptr);
    memory_remove(a.type, a.size);
    --dedicated_count_;
    allocated_ -= a.size;
}
void Allocator::reap() {
    pthread_setname_np(pthread_self(), "RDVKMemFree");
    std::unique_lock lock(retire_mutex_);
    for (;;) {
        retire_wake_.wait(lock, [this] { return stopping_ || retire_count_; });
        if (!retire_count_) return;
        Allocation a = retired_[retire_head_];
        retire_head_ = (retire_head_ + 1) % std::size(retired_);
        --retire_count_;
        lock.unlock();
        free_dedicated(a);
        lock.lock();
        pending_bytes_ -= a.size;
        if (!pending_bytes_) retire_wake_.notify_all();
    }
}
Allocator::~Allocator() { stop_reaper(); }
void Allocator::stop_reaper() {
    if (!running_) return;
    {
        std::lock_guard lock(retire_mutex_);
        stopping_ = true;
    }
    retire_wake_.notify_all();
    reaper_.join();
    running_ = false;
}
void Allocator::release(const Allocation& a) {
    if (!a.memory) return;
    if (a.block < 0) {
        used_ -= a.size;
        if (running_) {
            constexpr VkDeviceSize budget = 128ull << 20;
            std::lock_guard lock(retire_mutex_);
            if (!stopping_ && retire_count_ < std::size(retired_) && a.size <= budget - pending_bytes_) {
                retired_[(retire_head_ + retire_count_++) % std::size(retired_)] = a;
                pending_bytes_ += a.size;
                retire_wake_.notify_all();
                return;
            }
        }
        free_dedicated(a);
        return;
    }
    std::lock_guard lock(mutex_);
    Block& block = blocks_.at(size_t(a.block));
    used_ -= a.size;
    auto it = std::lower_bound(block.free.begin(), block.free.end(), a.offset, [](const Range& r, VkDeviceSize o) { return r.offset < o; });
    it = block.free.insert(it, Range{a.offset, a.size});
    if (it + 1 != block.free.end() && it->offset + it->size == (it + 1)->offset) { it->size += (it + 1)->size; block.free.erase(it + 1); }
    if (it != block.free.begin() && (it - 1)->offset + (it - 1)->size == it->offset) { (it - 1)->size += it->size; block.free.erase(it); }
}
void Allocator::dump_blocks() {
    std::lock_guard lock(mutex_);
    uint64_t bytes = 0, free_bytes = 0;
    uint32_t blocks = 0, empty = 0;
    for (const Block& b : blocks_) if (b.memory) {
        ++blocks;
        bytes += b.size;
        for (const Range& r : b.free) free_bytes += r.size;
        if (b.free.size() == 1 && b.free.front().size == b.size) ++empty;
    }
    log("RDVK_MEM_BLOCK blocks=%u empty=%u backing=%llu used=%llu dedicated=%u dedicated_bytes=%llu",
        blocks, empty, (unsigned long long)bytes, (unsigned long long)(bytes - free_bytes),
        dedicated_count_.load(), (unsigned long long)(allocated_bytes() - bytes));
}

void Gpu::dump_memory() {
    size_t pending = 0;
    {
        std::lock_guard lock(garbage_mutex_);
        for (const Frame& f : frames_) pending += f.garbage.size();
    }
    memory.dump_blocks();
    log("RDVK_MEM_QUEUE pending=%zu stream=%llu staging=%llu", pending,
        (unsigned long long)stream.stats().bytes, (unsigned long long)staging.stats().bytes);
}
void Allocator::destroy() {
    stop_reaper();
    for (Block& b : blocks_) if (b.memory) {
        vk.vkFreeMemory(gpu.device, b.memory, nullptr);
        memory_remove(b.type, b.size);
    }
    blocks_.clear();
}

/* ------------------------------------------------------------------ ring */
void Ring::init(VkBufferUsageFlags usage, VkDeviceSize chunk, VkDeviceSize alignment) { usage_ = usage; chunk_ = chunk; alignment_ = alignment; }
int32_t Ring::make(VkDeviceSize size) {
    int32_t index;
    if (!empty_.empty()) { index = empty_.back(); empty_.pop_back(); }
    else { chunks_.emplace_back(); index = int32_t(chunks_.size() - 1); }
    Chunk& c = chunks_[size_t(index)];
    c.used = 0;
    c.refs.store(0, std::memory_order_relaxed);
    c.serial.store(0, std::memory_order_relaxed);
    VkBufferCreateInfo info{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    info.size = size; info.usage = usage_; info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    vk_check(vk.vkCreateBuffer(gpu.device, &info, nullptr, &c.buffer), "vkCreateBuffer(ring)");
    VkMemoryRequirements req; vk.vkGetBufferMemoryRequirements(gpu.device, c.buffer, &req);
    c.memory = gpu.memory.allocate(req, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, 0, true);
    vk_check(vk.vkBindBufferMemory(gpu.device, c.buffer, c.memory.memory, c.memory.offset), "vkBindBufferMemory(ring)");
    c.size = size;
    bytes_ += size;
    return index;
}
Slice Ring::allocate(VkDeviceSize size, VkDeviceSize alignment, bool pin) {
    if (!alignment) alignment = alignment_;
    std::unique_lock lock(mutex_);
    for (;;) {
        if (active_ < 0 || (chunks_[size_t(active_)].used + alignment - 1) / alignment * alignment + size > chunks_[size_t(active_)].size) {
            if (active_ >= 0) {
                if (this == &gpu.stream) diag(Diag::StreamWrap, "chunk=%d used=%llu request=%llu", active_, (unsigned long long)chunks_[active_].used, (unsigned long long)size);
                retired_.push_back(active_);
            }   /* serial set at frame_end */
            VkDeviceSize want = std::max(chunk_, (size + chunk_ - 1) / chunk_ * chunk_);
            /* Most recently idled first: chunks that stay idle age out and are freed (frame_done). */
            auto it = std::find_if(idle_.rbegin(), idle_.rend(), [&](int32_t i) { return chunks_[size_t(i)].size >= want; });
            if (it != idle_.rend()) { active_ = *it; idle_.erase(std::next(it).base()); }
            else {
                missed_capacity_ = std::max(missed_capacity_, want);
                active_ = make(want);
            }
            Chunk& next = chunks_[size_t(active_)];
            next.used = 0;
            next.recyclable = false;
            ++next.generation;
        }
        Chunk& c = chunks_[size_t(active_)];
        c.serial.store(UINT64_MAX, std::memory_order_relaxed);   /* used by the commands being recorded */
        VkDeviceSize offset = (c.used + alignment - 1) / alignment * alignment;
        c.used = offset + size;
        Slice slice{c.buffer, offset, size, c.memory.mapped + offset, active_};
        if (pin) {
            if (!gpu.fix_pin) {
                // Control arm preserves the split pin window. Never hand a stale slice to the caller.
                uint64_t generation = c.generation;
                lock.unlock();
                lock.lock();
                if (c.recyclable || generation != c.generation) {
                    ++rejected_pins_;
                    if (rejected_pins_ <= 5 || (rejected_pins_ & (rejected_pins_ - 1)) == 0)
                        log("RDVK_STREAM_RACE rejected=%llu chunk=%d", (unsigned long long)rejected_pins_, slice.chunk);
                    continue;
                }
            }
            c.refs.fetch_add(1, std::memory_order_relaxed);
        }
        return slice;
    }
}
void Ring::frame_end(uint64_t serial) {
    std::lock_guard lock(mutex_);
    for (int32_t i : retired_) if (chunks_[size_t(i)].serial == UINT64_MAX) chunks_[size_t(i)].serial = serial;
    /* The active chunk stays active across submissions until it is full; its serial is the last
     * submission that used it. */
    if (active_ >= 0 && chunks_[size_t(active_)].serial == UINT64_MAX) chunks_[size_t(active_)].serial = serial;
}
void Ring::frame_done(uint64_t completed) {
    std::lock_guard lock(mutex_);
    for (size_t i = 0; i < retired_.size();) {
        Chunk& c = chunks_[size_t(retired_[i])];
        /* refs first: a release bumps the serial before it drops its reference. */
        bool pressure = missed_capacity_ && c.size >= missed_capacity_;
        if (c.refs.load(std::memory_order_acquire) <= 0 && gpu.can_retire(c.serial.load(std::memory_order_acquire), pressure)) {
            if (pressure) missed_capacity_ = 0;
            c.recyclable = true;
            c.idle_since = completed;
            idle_.push_back(retired_[i]); retired_.erase(retired_.begin() + long(i));
        } else ++i;
    }
    /* Chunks idle for 600 submissions go back to the allocator (load-time peaks, the chunks of
     * big DISCARDs); two stay for the next spike. */
    missed_capacity_ = 0;
    size_t keep = 2;
    for (size_t i = 0; i < idle_.size();) {
        Chunk& c = chunks_[size_t(idle_[i])];
        if (c.size > chunk_ || (idle_.size() > keep && completed > c.idle_since + 600)) {
            vk.vkDestroyBuffer(gpu.device, c.buffer, nullptr);
            gpu.memory.release(c.memory);
            cb_forget(c.buffer);
            bytes_ -= c.size;
            c.buffer = VK_NULL_HANDLE; c.memory = Allocation{}; c.size = 0; c.used = 0;
            empty_.push_back(idle_[i]);
            idle_.erase(idle_.begin() + long(i));
        } else ++i;
    }
}
void Ring::release(int32_t chunk, uint64_t serial) {
    if (chunk < 0) return;
    std::lock_guard lock(mutex_);
    Chunk& c = chunks_[size_t(chunk)];
    uint64_t current = c.serial.load(std::memory_order_relaxed);
    while (current < serial && !c.serial.compare_exchange_weak(current, serial, std::memory_order_release, std::memory_order_relaxed)) {}
    c.refs.fetch_sub(1, std::memory_order_release);
}
void Ring::pinned(uint64_t completed, std::vector<int32_t>& out) {
    std::lock_guard lock(mutex_);
    for (int32_t i : retired_) {
        const Chunk& c = chunks_[size_t(i)];
        if (c.refs.load(std::memory_order_acquire) > 0 && c.serial.load(std::memory_order_acquire) <= completed) out.push_back(i);
    }
}
void Ring::log_chunks() {
    std::lock_guard lock(mutex_);
    std::string text;
    char item[64];
    for (size_t i = 0; i < chunks_.size(); ++i) {
        const Chunk& c = chunks_[i];
        if (!c.size) continue;
        bool idle = std::find(idle_.begin(), idle_.end(), int32_t(i)) != idle_.end();
        snprintf(item, sizeof(item), " %zu:%lluMB/%s/r%d", i, (unsigned long long)(c.size >> 20),
                 int32_t(i) == active_ ? "active" : idle ? "idle" : "retired", c.refs.load(std::memory_order_relaxed));
        text += item;
    }
    log("RDVK_RING%s", text.c_str());
}
Ring::Stats Ring::stats() {
    std::lock_guard lock(mutex_);
    Stats s;
    s.bytes = bytes_;
    s.chunks = uint32_t(chunks_.size() - empty_.size());
    s.idle = uint32_t(idle_.size());
    for (int32_t i : retired_) s.pinned += chunks_[size_t(i)].refs.load(std::memory_order_relaxed) > 0;
    return s;
}
void Ring::destroy() {
    for (Chunk& c : chunks_) { vk.vkDestroyBuffer(gpu.device, c.buffer, nullptr); gpu.memory.release(c.memory); }
    chunks_.clear();
}

/* ------------------------------------------------------------------ device */
static bool has_extension(const std::vector<VkExtensionProperties>& list, const char* name) {
    return std::any_of(list.begin(), list.end(), [&](const VkExtensionProperties& e) { return !strcmp(e.extensionName, name); });
}

static bool bio_option(const char* name) {
    bool on = property((std::string("debug.prey.bo_") + name).c_str()) != "0";
    log("PREY_BIOOPT %s=%s", name, on ? "on" : "off");
    return on;
}
bool Gpu::init() {
    static const bool depthstore = bio_option("depthstore"), reaper = bio_option("reaper");
    statecache = property("debug.prey.rdvk_statecache") != "0";
    descskip = property("debug.prey.rdvk_descskip") != "0";
    log("RDVK_DRAW_CACHE statecache=%d descskip=%d", statecache, descskip);
    fix_pin = property("debug.prey.rdvk_fix_pin") != "0";
    fix_copy = property("debug.prey.rdvk_fix_copy") != "0";
    fix_compact = property("debug.prey.rdvk_fix_compact") != "0";
    fix_update = property("debug.prey.rdvk_fix_update") != "0";
    fix_retire = property("debug.prey.rdvk_fix_retire") != "0";
    log("RDVK_FIXES pin=%d copy=%d compact=%d update=%d retire=%d",
        fix_pin, fix_copy, fix_compact, fix_update, fix_retire);
    bo_depthstore = depthstore;
    bo_reaper = reaper;
    auto get = reinterpret_cast<PFN_vkGetInstanceProcAddr>(host->vk_get_instance_proc_addr());
    bool device_created = false;
    if (init_provider(get, device_created)) return true;
    if (device_created || !std::getenv("PREY_PANVK_CAN_RETRY")) return false;

    // Before logical-device creation the instance is the only owned Vulkan object.
    if (instance) vk.vkDestroyInstance(instance, nullptr);
    instance = VK_NULL_HANDLE;
    physical = VK_NULL_HANDLE;
    caps = {};
    vk = {};
    setenv("PREY_ACTIVE_VULKAN_PROVIDER", "system", 1);
    log("RDVK_GPU fallback=system previous=panvk stage=device_init");
    void* loader = dlopen("libvulkan.so", RTLD_NOW | RTLD_LOCAL);
    auto stock = loader ? reinterpret_cast<PFN_vkGetInstanceProcAddr>(dlsym(loader, "vkGetInstanceProcAddr")) : nullptr;
    return init_provider(stock, device_created);
}

bool Gpu::init_provider(PFN_vkGetInstanceProcAddr get, bool& device_created) {
    vk.vkGetInstanceProcAddr = get;
    if (!vk.vkGetInstanceProcAddr) { log("RDVK_GPU no Vulkan provider"); return false; }
    vk.vkCreateInstance = reinterpret_cast<PFN_vkCreateInstance>(vk.vkGetInstanceProcAddr(VK_NULL_HANDLE, "vkCreateInstance"));
    vk.vkEnumerateInstanceExtensionProperties = reinterpret_cast<PFN_vkEnumerateInstanceExtensionProperties>(
        vk.vkGetInstanceProcAddr(VK_NULL_HANDLE, "vkEnumerateInstanceExtensionProperties"));
    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.pApplicationName = "Frostpunk";
    app.pEngineName = "Liquid Engine Vulkan (static recompilation port)";
    app.apiVersion = VK_API_VERSION_1_3;
    const char* instance_extensions[] = {"VK_KHR_surface", "VK_KHR_android_surface"};
    VkInstanceCreateInfo info{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    info.pApplicationInfo = &app;
    info.enabledExtensionCount = 2;
    info.ppEnabledExtensionNames = instance_extensions;
    VkInstance created_instance = VK_NULL_HANDLE;
    VkResult r = vk.vkCreateInstance ? vk.vkCreateInstance(&info, nullptr, &created_instance) : VK_ERROR_INITIALIZATION_FAILED;
    if (r != VK_SUCCESS) { diag_failure(Diag::VkError, "device_initialization", int(r)); log("RDVK_GPU vkCreateInstance %s", vk_result(r)); return false; }
    instance = created_instance;
#define RDVK_LOAD_I(name) vk.name = reinterpret_cast<PFN_##name>(vk.vkGetInstanceProcAddr(instance, #name));
    RDVK_VK_INSTANCE(RDVK_LOAD_I)
#undef RDVK_LOAD_I
    uint32_t count = 0;
    vk.vkEnumeratePhysicalDevices(instance, &count, nullptr);
    if (!count) { log("RDVK_GPU no physical device"); return false; }
    std::vector<VkPhysicalDevice> devices(count);
    vk.vkEnumeratePhysicalDevices(instance, &count, devices.data());
    physical = devices[0];

    VkPhysicalDevicePushDescriptorPropertiesKHR push{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PUSH_DESCRIPTOR_PROPERTIES_KHR};
    VkPhysicalDeviceDriverProperties driver{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES, &push};
    VkPhysicalDeviceProperties2 props{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, &driver};
    vk.vkGetPhysicalDeviceProperties2(physical, &props);
    const VkPhysicalDeviceLimits& limits = props.properties.limits;
    caps.vendor = props.properties.vendorID; caps.device_id = props.properties.deviceID;
    caps.driver_id = driver.driverID; caps.api = props.properties.apiVersion;
    const std::string split = property("debug.prey.rdvk_split");
    // PowerVR returns OUT_OF_HOST_MEMORY ending a split batch during Lobby load.
    caps.split_submits = split == "1";
    caps.min_uniform_offset = limits.minUniformBufferOffsetAlignment;
    caps.min_storage_offset = limits.minStorageBufferOffsetAlignment;
    caps.min_texel_offset = limits.minTexelBufferOffsetAlignment;
    caps.max_texel_elements = limits.maxTexelBufferElements;
    caps.max_r32_uint_uav_elements = caps.max_texel_elements;
    // G615 r44p1 advertises R32_UINT buffer atomics and 2^28 texels, but the
    // fragment shader's atomic OR stops updating the light mask at texel 65536.
    if (driver.driverID == VK_DRIVER_ID_ARM_PROPRIETARY && caps.device_id == 0xb8a31030 &&
        props.properties.driverVersion == VK_MAKE_VERSION(44, 1, 0))
        caps.max_r32_uint_uav_elements = std::min(caps.max_texel_elements, 65536u);
    caps.max_storage_range = limits.maxStorageBufferRange;
    caps.max_stage_storage_buffers = limits.maxPerStageDescriptorStorageBuffers;
    caps.non_coherent_atom = limits.nonCoherentAtomSize;
    caps.timestamp_period = limits.timestampPeriod;
    // Adreno timestamps tick at 19.2 MHz; some Turnip builds advertise 33.1 ns (W125: GPU ms read 1.57x low).
    if (driver.driverID == VK_DRIVER_ID_MESA_TURNIP) caps.timestamp_period = float(1e9 / 19.2e6);
    caps.max_anisotropy = limits.maxSamplerAnisotropy;
    caps.max_dynamic_ubo = limits.maxDescriptorSetUniformBuffersDynamic;
    snprintf(caps.name, sizeof(caps.name), "%s", props.properties.deviceName);
    if (props.properties.apiVersion < VK_API_VERSION_1_3) { log("RDVK_GPU needs Vulkan 1.3 (%s)", caps.name); return false; }

    std::vector<VkExtensionProperties> extensions;
    vk.vkEnumerateDeviceExtensionProperties(physical, nullptr, &count, nullptr);
    extensions.resize(count);
    vk.vkEnumerateDeviceExtensionProperties(physical, nullptr, &count, extensions.data());

    VkPhysicalDeviceExtendedDynamicState3FeaturesEXT eds3{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTENDED_DYNAMIC_STATE_3_FEATURES_EXT};
    VkPhysicalDeviceRobustness2FeaturesEXT robust2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ROBUSTNESS_2_FEATURES_EXT, &eds3};
    VkPhysicalDeviceDepthClipEnableFeaturesEXT clip{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DEPTH_CLIP_ENABLE_FEATURES_EXT, &robust2};
    VkPhysicalDeviceVulkan13Features f13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES, &clip};
    VkPhysicalDeviceVulkan12Features f12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES, &f13};
    VkPhysicalDeviceVulkan11Features f11{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES, &f12};
    VkPhysicalDeviceFeatures2 features{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &f11};
    vk.vkGetPhysicalDeviceFeatures2(physical, &features);
    if (!f13.dynamicRendering || !f13.synchronization2) { log("RDVK_GPU missing dynamic rendering/synchronization2"); return false; }

    /* Enable exactly what the port uses. */
    VkPhysicalDeviceFeatures& core = features.features;
    VkPhysicalDeviceFeatures want{};
    want.robustBufferAccess = core.robustBufferAccess;
    want.tessellationShader = core.tessellationShader;
    want.geometryShader = core.geometryShader;
    want.depthClamp = core.depthClamp;
    want.depthBiasClamp = core.depthBiasClamp;
    want.samplerAnisotropy = core.samplerAnisotropy;
    want.independentBlend = core.independentBlend;
    want.dualSrcBlend = core.dualSrcBlend;
    want.imageCubeArray = core.imageCubeArray;
    want.fragmentStoresAndAtomics = core.fragmentStoresAndAtomics;
    want.shaderStorageImageWriteWithoutFormat = core.shaderStorageImageWriteWithoutFormat;
    want.shaderStorageImageReadWithoutFormat = core.shaderStorageImageReadWithoutFormat;
    want.shaderImageGatherExtended = core.shaderImageGatherExtended;
    want.textureCompressionASTC_LDR = core.textureCompressionASTC_LDR;
    want.textureCompressionBC = core.textureCompressionBC;
    want.textureCompressionETC2 = core.textureCompressionETC2;
    want.occlusionQueryPrecise = core.occlusionQueryPrecise;
    want.fullDrawIndexUint32 = core.fullDrawIndexUint32;
    want.drawIndirectFirstInstance = core.drawIndirectFirstInstance;
    want.multiDrawIndirect = core.multiDrawIndirect;
    want.shaderSampledImageArrayDynamicIndexing = core.shaderSampledImageArrayDynamicIndexing;
    want.shaderInt16 = core.shaderInt16;
    want.vertexPipelineStoresAndAtomics = core.vertexPipelineStoresAndAtomics;
    caps.tessellation = want.tessellationShader; caps.geometry = want.geometryShader; caps.bc = want.textureCompressionBC;
    auto env = [](const char* key) { const char* v=getenv(key); return v ? v : "default"; };
    if (caps.vendor == 0x1010) {
        if (strcmp(env("PORT_OPTION_PVR_TESSELLATION"), "1") != 0) {
            caps.tessellation = false;
            log("RDVK_PVR_TESS off (launcher option pvr_tessellation=0)");
        } else {
            log("RDVK_PVR_TESS on (launcher option)");
        }
    }
    /* Diagnostics (W142): debug.prey.rdvk_notess=1 treats tessellation as unsupported, so tessellated draws are
     * skipped (pipeline.cpp RDVK_FALLBACK). Tests the PowerVR GEOM lockup. Off by default. */
    if (property("debug.prey.rdvk_notess") == "1") { caps.tessellation = false; log("RDVK_NOTESS tessellation draws skipped"); }
    caps.astc = want.textureCompressionASTC_LDR; caps.depth_clamp = want.depthClamp; caps.sampler_anisotropy = want.samplerAnisotropy;
    caps.independent_blend = want.independentBlend;
    caps.depth_bias_clamp = want.depthBiasClamp; caps.dual_src_blend = want.dualSrcBlend;
    caps.occlusion_precise = want.occlusionQueryPrecise;
    caps.etc2 = want.textureCompressionETC2;
    caps.astc_hdr = f13.textureCompressionASTC_HDR;
    core = want;
    VkPhysicalDeviceVulkan11Features w11{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES};
    w11.shaderDrawParameters = f11.shaderDrawParameters;
    VkPhysicalDeviceVulkan12Features w12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES};
    w12.hostQueryReset = f12.hostQueryReset;
    caps.host_query_reset = f12.hostQueryReset;
    w12.timelineSemaphore = f12.timelineSemaphore;
    caps.timeline_semaphore = w12.timelineSemaphore == VK_TRUE;
    w12.shaderFloat16 = f12.shaderFloat16;
    caps.shader_float16 = f12.shaderFloat16;
    w12.uniformBufferStandardLayout = f12.uniformBufferStandardLayout;
    w12.scalarBlockLayout = f12.scalarBlockLayout;
    w12.vulkanMemoryModel = f12.vulkanMemoryModel;
    w12.descriptorBindingPartiallyBound = f12.descriptorBindingPartiallyBound;
    w12.samplerFilterMinmax = f12.samplerFilterMinmax;
    VkPhysicalDeviceVulkan13Features w13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
    w13.dynamicRendering = VK_TRUE;
    w13.synchronization2 = VK_TRUE;
    w13.maintenance4 = f13.maintenance4;
    w13.shaderDemoteToHelperInvocation = f13.shaderDemoteToHelperInvocation;
    w13.shaderTerminateInvocation = f13.shaderTerminateInvocation;
    w13.robustImageAccess = f13.robustImageAccess;
    w13.shaderZeroInitializeWorkgroupMemory = f13.shaderZeroInitializeWorkgroupMemory;
    w13.textureCompressionASTC_HDR = f13.textureCompressionASTC_HDR;   /* BC6H of the texture cache (texcache.h) */
    features.pNext = &w11; w11.pNext = &w12; w12.pNext = &w13; w13.pNext = nullptr;

    std::vector<const char*> device_extensions = {"VK_KHR_swapchain"};
    const bool request_amd_marker = property("debug.prey.rdvk_marker") == "amd" &&
        has_extension(extensions, "VK_AMD_buffer_marker");
    if (request_amd_marker) device_extensions.push_back("VK_AMD_buffer_marker");
    void** chain = &w13.pNext;
    VkPhysicalDeviceRobustness2FeaturesEXT wr2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ROBUSTNESS_2_FEATURES_EXT};
    if (has_extension(extensions, "VK_EXT_robustness2") && robust2.nullDescriptor) {
        device_extensions.push_back("VK_EXT_robustness2");
        wr2.nullDescriptor = VK_TRUE;
        /* Diagnostics (W141): debug.prey.rdvk_robust2=1 also turns on robustBufferAccess2 (bounds-checked
         * vertex/index/storage fetches) to test the PowerVR GEOM lockup. Off by default. */
        if (property("debug.prey.rdvk_robust2") == "1" && robust2.robustBufferAccess2) {
            wr2.robustBufferAccess2 = VK_TRUE;
            want.robustBufferAccess = VK_TRUE;   /* robustBufferAccess2 requires robustBufferAccess */
        }
        *chain = &wr2; chain = &wr2.pNext;
        caps.robustness2_null = true;
    }
    VkPhysicalDeviceDepthClipEnableFeaturesEXT wclip{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DEPTH_CLIP_ENABLE_FEATURES_EXT};
    if (has_extension(extensions, "VK_EXT_depth_clip_enable") && clip.depthClipEnable) {
        device_extensions.push_back("VK_EXT_depth_clip_enable");
        wclip.depthClipEnable = VK_TRUE;
        caps.depth_clip = true;
        *chain = &wclip; chain = &wclip.pNext;
    }
    VkPhysicalDeviceExtendedDynamicState3FeaturesEXT weds3{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTENDED_DYNAMIC_STATE_3_FEATURES_EXT};
    if (has_extension(extensions, "VK_EXT_extended_dynamic_state3") && (eds3.extendedDynamicState3DepthClampEnable || eds3.extendedDynamicState3DepthClipEnable)) {
        device_extensions.push_back("VK_EXT_extended_dynamic_state3");
        weds3.extendedDynamicState3DepthClampEnable = eds3.extendedDynamicState3DepthClampEnable && want.depthClamp;
        weds3.extendedDynamicState3DepthClipEnable = eds3.extendedDynamicState3DepthClipEnable && wclip.depthClipEnable;
        caps.extended_dynamic_state3_clamp = weds3.extendedDynamicState3DepthClampEnable;
        caps.extended_dynamic_state3_clip = weds3.extendedDynamicState3DepthClipEnable;
        *chain = &weds3; chain = &weds3.pNext;
    }
    if (has_extension(extensions, "VK_KHR_push_descriptor")) {
        device_extensions.push_back("VK_KHR_push_descriptor");
        caps.push_descriptor = true;
        caps.max_push_descriptors = push.maxPushDescriptors;
    }
    for (const char* name : {"VK_EXT_index_type_uint8", "VK_KHR_index_type_uint8"})
        if (has_extension(extensions, name)) { caps.index_uint8 = false; }  /* not needed by the engine */

    uint32_t families = 0;
    vk.vkGetPhysicalDeviceQueueFamilyProperties(physical, &families, nullptr);
    std::vector<VkQueueFamilyProperties> fam(families);
    vk.vkGetPhysicalDeviceQueueFamilyProperties(physical, &families, fam.data());
    family = UINT32_MAX;
    timestamp_valid_bits_ = 0;
    for (uint32_t i = 0; i < families; ++i)
        if ((fam[i].queueFlags & (VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT)) == (VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT)) {
            family = i; timestamp_valid_bits_ = fam[i].timestampValidBits; break;
        }
    if (family == UINT32_MAX) { log("RDVK_GPU no graphics+compute queue"); return false; }
    float priority = 1.0f;
    VkDeviceQueueCreateInfo queue_info{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    queue_info.queueFamilyIndex = family; queue_info.queueCount = 1; queue_info.pQueuePriorities = &priority;
    VkDeviceCreateInfo device_info{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, &features};
    device_info.queueCreateInfoCount = 1; device_info.pQueueCreateInfos = &queue_info;
    device_info.enabledExtensionCount = uint32_t(device_extensions.size());
    device_info.ppEnabledExtensionNames = device_extensions.data();
    VkDevice created_device = VK_NULL_HANDLE;
    r = vk.vkCreateDevice(physical, &device_info, nullptr, &created_device);
    if (r != VK_SUCCESS) { diag_failure(Diag::VkError, "device_initialization", int(r)); log("RDVK_GPU vkCreateDevice %s", vk_result(r)); return false; }
    device = created_device;
    device_created = true;
#define RDVK_LOAD_D(name) vk.name = reinterpret_cast<PFN_##name>(vk.vkGetDeviceProcAddr(device, #name));
    RDVK_VK_DEVICE(RDVK_LOAD_D)
#undef RDVK_LOAD_D
    if (!vk.vkCmdDispatchBase)
        vk.vkCmdDispatchBase = reinterpret_cast<PFN_vkCmdDispatchBase>(vk.vkGetDeviceProcAddr(device, "vkCmdDispatchBaseKHR"));
    /* Core since Vulkan 1.1 (promoted from VK_KHR_device_group). This device is created at 1.3; the
     * extension check covers a loader that only exports the KHR name on an older promoted device. */
    bool device_group = false;
    for (const VkExtensionProperties& e : extensions)
        device_group |= std::strcmp(e.extensionName, "VK_KHR_device_group") == 0;
    caps.dispatch_base = vk.vkCmdDispatchBase &&
        (caps.api >= VK_API_VERSION_1_1 || device_group);
    if (!caps.dispatch_base)
        log("RDVK_DISPATCH_BASE unavailable api=%u.%u device_group=%d proc=%d",
            VK_API_VERSION_MAJOR(caps.api), VK_API_VERSION_MINOR(caps.api), int(device_group), int(vk.vkCmdDispatchBase != nullptr));
    if (!caps.dispatch_base) vk.vkCmdDispatchBase = nullptr;
    if (!vk.vkGetSemaphoreCounterValue)
        vk.vkGetSemaphoreCounterValue = reinterpret_cast<PFN_vkGetSemaphoreCounterValue>(
            vk.vkGetDeviceProcAddr(device, "vkGetSemaphoreCounterValueKHR"));
    marker_amd_ = request_amd_marker && vk.vkCmdWriteBufferMarkerAMD;
    {
        /* Experiments: run the paths of drivers without push descriptors (4) or nullDescriptor (8). */
        int flags = atoi(property("debug.fp.rdvk_debug").c_str());
        if (flags & 4) { caps.push_descriptor = false; log("RDVK_DEBUG push descriptors off"); }
        if (flags & 8) { caps.robustness2_null = false; log("RDVK_DEBUG null descriptors off (stand-ins)"); }
        caps.dyncb = property("debug.prey.rdvk_dyncb") == "1" && caps.max_dynamic_ubo >= 8;
        log("RDVK_DYNCB on=%d max_dynamic_ubo=%u", int(caps.dyncb), caps.max_dynamic_ubo);
        /* The Mali-G615 driver (r?? on Vulkan 1.3.247) did not keep dynamic state (cull mode, front
         * face...) across vkCmdBeginRendering: the first draw of a pass that inherited them from the
         * previous pass was culled.  The HUD's mask draws are single draws in their own pass, so the
         * scout portraits vanished and a masked arc showed in the temperature dial.  Re-set the
         * state at every pass on Mali; debug.fp.rdvk_dynamic_reset=0|1 overrides. */
        std::string reset = property("debug.fp.rdvk_dynamic_reset");
        caps.reset_dynamic_per_pass = reset == "1" || (reset != "0" && caps.vendor == 0x13b5);
    }
    if (!caps.push_descriptor) vk.vkCmdPushDescriptorSetKHR = nullptr;
    {
        /* PowerVR: the compiler is not thread safe (external-theories T05 e); everywhere after a
         * crashed native session (safe mode level 1). debug.fp.rdvk_serialize=0|1 overrides. */
        std::string serial = property("debug.fp.rdvk_serialize");
        if (serial != "0" && (serial == "1" || caps.vendor == 0x1010 || guard_level() >= 1))
            serialize_driver(serial == "1" ? "debug.fp.rdvk_serialize=1" : caps.vendor == 0x1010 ? "PowerVR" : "safe mode level 1");
    }
    vk.vkCmdSetDepthClampEnableEXT = reinterpret_cast<PFN_vkCmdSetDepthClampEnableEXT>(vk.vkGetDeviceProcAddr(device, "vkCmdSetDepthClampEnableEXT"));
    vk.vkCmdSetDepthClipEnableEXT = reinterpret_cast<PFN_vkCmdSetDepthClipEnableEXT>(vk.vkGetDeviceProcAddr(device, "vkCmdSetDepthClipEnableEXT"));
    vk.vkGetDeviceQueue(device, family, 0, &queue);
    vk.vkGetPhysicalDeviceMemoryProperties(physical, &memory_properties);
    auto* stats = host->memory_stats;
    static_assert(RDVK_MEMORY_TYPES == VK_MAX_MEMORY_TYPES && RDVK_MEMORY_HEAPS == VK_MAX_MEMORY_HEAPS);
    for (uint32_t i = 0; i < memory_properties.memoryTypeCount; ++i)
        stats->heap_of[i] = memory_properties.memoryTypes[i].heapIndex;
    stats->heap_count = memory_properties.memoryHeapCount;
    __atomic_store_n(&stats->type_count, memory_properties.memoryTypeCount, __ATOMIC_RELEASE);
    CountedObjects<VkImageCreateInfo, VkImage>::install(vk.vkCreateImage, vk.vkDestroyImage, &stats->images);
    CountedObjects<VkBufferCreateInfo, VkBuffer>::install(vk.vkCreateBuffer, vk.vkDestroyBuffer, &stats->buffers);
    memory.init(memory_properties, limits.bufferImageGranularity);
    stream.init(VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT |
                VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, 8ull << 20,
                std::max<VkDeviceSize>({caps.min_uniform_offset, caps.min_storage_offset, 16}));
    staging.init(VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, 32ull << 20, 64);
    for (Frame& f : frames_) {
        VkCommandPoolCreateInfo pool{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
        pool.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;
        pool.queueFamilyIndex = family;
        vk_check(vk.vkCreateCommandPool(device, &pool, nullptr, &f.pool), "vkCreateCommandPool");
        VkCommandBufferAllocateInfo alloc{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        alloc.commandPool = f.pool; alloc.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY; alloc.commandBufferCount = 2;
        VkCommandBuffer buffers[2];
        vk_check(vk.vkAllocateCommandBuffers(device, &alloc, buffers), "vkAllocateCommandBuffers");
        f.cmd = buffers[0]; f.upload = buffers[1];
        VkFenceCreateInfo fence{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        fence.flags = VK_FENCE_CREATE_SIGNALED_BIT;
        vk_check(vk.vkCreateFence(device, &fence, nullptr, &f.fence), "vkCreateFence");
    }
    if (host->gpu_time && timestamp_valid_bits_ && caps.timestamp_period > 0 && caps.host_query_reset) {
        VkQueryPoolCreateInfo qp{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
        qp.queryType = VK_QUERY_TYPE_TIMESTAMP; qp.queryCount = 3 * FRAMES;
        if (vk.vkCreateQueryPool(device, &qp, nullptr, &playtest_queries_) != VK_SUCCESS) playtest_queries_ = VK_NULL_HANDLE;
    }
    if (property("debug.prey.gputime") == "1" && caps.host_query_reset && caps.timestamp_period > 0) {
        gputime = true;
        for (Frame& f : frames_) {
            VkQueryPoolCreateInfo qp{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
            qp.queryType = VK_QUERY_TYPE_TIMESTAMP; qp.queryCount = TIMING_QUERIES;
            if (vk.vkCreateQueryPool(device, &qp, nullptr, &f.timing) != VK_SUCCESS) { gputime = false; break; }
            vk.vkResetQueryPool(device, f.timing, 0, TIMING_QUERIES);
        }
        log("RDVK_GPU_TIMING on=%d period_ns=%.3f", gputime, double(caps.timestamp_period));
    }
    formats_fallbacks();
    texcache_init();
    marker_init();
    fencegate_ = property("debug.prey.rdvk_fencegate") == "1";
    log("RDVK_FENCEGATE on=%d", int(fencegate_));
    auto throttle_value = [](const std::string& text, uint32_t max) {
        if (text.empty()) return 0u;
        char* end = nullptr;
        unsigned long value = strtoul(text.c_str(), &end, 10);
        return end != text.c_str() && *end == '\0' && value >= 1 && value <= max ? uint32_t(value) : 0u;
    };
    inflight_limit_ = throttle_value(property("debug.prey.rdvk_inflight"), 7);
    std::string lag = property("debug.prey.rdvk_presentlag");
    presentlag_dxgi_ = lag == "dxgi";
    presentlag_limit_ = presentlag_dxgi_ ? std::min(std::max(dxgi_frame_latency(), 1u), 4u) : throttle_value(lag, 4);
    // Adreno (Turnip/KGSL): unbounded queue depth with the fast buffer marker loses the device
    // (2026-12-02 W105: presentlag=1 0/10 losses at equal FPS vs ~30 % without). "0" disables.
    if (lag.empty() && caps.vendor == 0x5143) presentlag_limit_ = 1;
    log("RDVK_FRAME_LATENCY game=%u presentlag=%u", dxgi_frame_latency(), presentlag_limit_);
    begin_frame();
    if (caps.vendor == 0x1010 && guard_level() == 0) {
        caps.defer_attachment_transitions = true;
        try {
            submit_thread_ = std::thread([this] { submit_loop(); });
            log("RDVK_QUEUE async=1");
        } catch (const std::system_error& e) {
            log("RDVK_QUEUE synchronous fallback: %s", e.what());
        }
    }
    log("RDVK_FEATURES depth_bias_clamp=%d dual_src_blend=%d depth_clip=%d independent_blend=%d depth_clamp=%d dynamic_reset_per_pass=%d",
        caps.depth_bias_clamp, caps.dual_src_blend, caps.depth_clip, caps.independent_blend, caps.depth_clamp, caps.reset_dynamic_per_pass);
    {
        const RdvkGuards& g = rdvk_guards();
        log("RDVK_GUARDS swapfull=%d scissorclamp=%d copyclamp=%d", int(g.swapfull), int(g.scissorclamp), int(g.copyclamp));
    }
    /* robustImageAccess is enabled with the 1.3 features. The robustness2 *2 bits are queried and not
     * turned on; nullDescriptor is the bit actually enabled on the device. */
    log("RDVK_ROBUST robustImageAccess=%d robustBufferAccess2=%d robustImageAccess2=%d nullDescriptor=%d rba2_enabled=%d",
        int(w13.robustImageAccess), int(robust2.robustBufferAccess2), int(robust2.robustImageAccess2), int(wr2.nullDescriptor),
        int(wr2.robustBufferAccess2));
    std::string extensions_used = "extensions VK_KHR_surface VK_KHR_android_surface";
    for (auto ext : device_extensions) extensions_used += " " + std::string(ext);
    std::string soc = property("ro.soc.model");
    if (soc.empty()) soc = property("ro.board.platform");
    char line[1024];
    snprintf(line,sizeof line,"device model=%s soc=%s gpu=%s vendor=0x%x device_id=0x%x driver=%s driver_id=%u driver_version=0x%x info=%s provider=%s api=%u.%u.%u",
        property("ro.product.model").c_str(),soc.c_str(),caps.name,caps.vendor,caps.device_id,driver.driverName,caps.driver_id,props.properties.driverVersion,
        driver.driverInfo, env("PREY_ACTIVE_VULKAN_PROVIDER"),
        VK_API_VERSION_MAJOR(caps.api),VK_API_VERSION_MINOR(caps.api),VK_API_VERSION_PATCH(caps.api));
    std::string block = std::string(line)+"\n"+extensions_used+"\n";
    snprintf(line,sizeof line,"features dynamicRendering=1 synchronization2=1 nullDescriptor=%d pushDescriptor=%d tessellation=%d geometry=%d robustImageAccess=%u",
        caps.robustness2_null,caps.push_descriptor,caps.tessellation,caps.geometry,w13.robustImageAccess);
    block += std::string(line)+"\n";
    for (unsigned i=0;i<memory_properties.memoryHeapCount;++i) {
        const auto& heap=memory_properties.memoryHeaps[i];
        snprintf(line,sizeof line,"heap index=%u bytes=%llu flags=0x%x",i,(unsigned long long)heap.size,heap.flags);
        block += std::string(line)+"\n";
    }
    snprintf(line,sizeof line,"build version=%s apk_sha256=%s",env("PREY_PORT_VERSION"),env("PREY_APK_SHA256"));
    block += std::string(line)+"\n";
    const char* marker = timeline_ ? "timeline" : marker_query_ ? "query" : write_map_ ? "write" :
        !has_marker() ? "off" : marker_amd_ ? "amd" : "buffer";
    std::string preset = property("debug.prey.gpu_preset");
    if (preset.empty()) preset = getenv("PORT_OPTION_GPU_PRESET") ? getenv("PORT_OPTION_GPU_PRESET") : "game";
    std::string potato = property("debug.prey.potato");
    if (potato.empty()) potato = env("PORT_OPTION_POTATO_GRAPHICS");
    snprintf(line,sizeof line,"effective render_scale=%d model_detail=%d potato=%s preset=%s pvr_tessellation=%s presentlag=%u inflight=%u marker=%s marker_prop=%s presentlag_prop=%s inflight_prop=%s",
        host->render_percent(),host->geometry_detail(),potato.c_str(),preset.c_str(),env("PORT_OPTION_PVR_TESSELLATION"),presentlag_limit_,inflight_limit_,marker,
        property("debug.prey.rdvk_marker").c_str(),lag.c_str(),property("debug.prey.rdvk_inflight").c_str());
    block += std::string(line)+"\n";
    diag_snapshot(block);
    log("RDVK_GPU driver_name=%s driver_version=0x%x driver_info=%s", driver.driverName, props.properties.driverVersion, driver.driverInfo);
    log("RDVK_GPU device=%s vendor=0x%x driver_id=%u api=%u.%u.%u push_descriptors=%d(%u) null_descriptor=%d tessellation=%d "
        "geometry=%d bc_all=%d astc=%d eds3_clamp=%d eds3_clip=%d maxTexelBufferElements=%u minStorageBufferOffsetAlignment=%llu",
        caps.name, caps.vendor, caps.driver_id, VK_API_VERSION_MAJOR(caps.api), VK_API_VERSION_MINOR(caps.api), VK_API_VERSION_PATCH(caps.api),
        caps.push_descriptor, caps.max_push_descriptors, caps.robustness2_null, caps.tessellation, caps.geometry, caps.bc, caps.astc,
        caps.extended_dynamic_state3_clamp, caps.extended_dynamic_state3_clip, caps.max_texel_elements, (unsigned long long)caps.min_storage_offset);
    return true;
}

namespace {
uint64_t mono_ns() { timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return uint64_t(t.tv_sec) * 1000000000ull + uint64_t(t.tv_nsec); }
}

void Gpu::marker_init_timeline() {
    /* Device creation chained VkPhysicalDeviceVulkan12Features with timelineSemaphore set from the
     * physical-device query (init, above vkCreateDevice). Without that bit, or without the 1.2
     * counter entry point, stay on fence polling. */
    if (!caps.timeline_semaphore || !vk.vkGetSemaphoreCounterValue) {
        log("RDVK_MARKER timeline unavailable");
        return;
    }
    VkSemaphoreTypeCreateInfo type{VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO};
    type.semaphoreType = VK_SEMAPHORE_TYPE_TIMELINE;
    type.initialValue = 0;
    VkSemaphoreCreateInfo si{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO, &type};
    if (vk.vkCreateSemaphore(device, &si, nullptr, &timeline_) != VK_SUCCESS || !timeline_) {
        timeline_ = VK_NULL_HANDLE;
        log("RDVK_MARKER timeline unavailable");
        return;
    }
    marker_on_ = true;
    log("RDVK_MARKER mode=timeline");
}

/* PowerVR defaults to fence polling to avoid GPU timeouts. Other vendors use the buffer fill.
 * An explicit debug.prey.rdvk_marker overrides the default; unknown values select the buffer fill.
 * Unavailable optional modes leave marker_on_ false (or use the buffer marker for amd). */
void Gpu::marker_init() {
    std::string mode = property("debug.prey.rdvk_marker");
    const bool from_prop = !mode.empty();
    if (!from_prop) mode = caps.vendor == 0x1010 ? "0" : "buffer";
    else if (mode != "0" && mode != "timeline" && mode != "query" && mode != "amd" && mode != "write")
        mode = "buffer";
    log("RDVK_MARKER_DEFAULT vendor=0x%x mode=%s source=%s", caps.vendor,
        mode == "0" ? "off" : mode.c_str(), from_prop ? "prop" : "vendor");
    if (mode == "0") { log("RDVK_MARKER off (fence status polling)"); return; }
    if (mode == "timeline") { marker_init_timeline(); return; }
    if (mode == "query") {
        if (!caps.host_query_reset || !timestamp_valid_bits_ || !vk.vkCmdWriteTimestamp ||
            !vk.vkGetQueryPoolResults || !vk.vkResetQueryPool) {
            log("RDVK_MARKER query unavailable"); return;
        }
        VkQueryPoolCreateInfo qp{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
        qp.queryType = VK_QUERY_TYPE_TIMESTAMP; qp.queryCount = FRAMES;
        if (vk.vkCreateQueryPool(device, &qp, nullptr, &marker_queries_) != VK_SUCCESS || !marker_queries_) {
            marker_queries_ = VK_NULL_HANDLE; log("RDVK_MARKER query unavailable"); return;
        }
        vk.vkResetQueryPool(device, marker_queries_, 0, FRAMES);
        marker_query_ = true; marker_on_ = true;
        log("RDVK_MARKER mode=query"); return;
    }
    if (mode == "amd") {
        if (!marker_amd_) { log("RDVK_MARKER amd unavailable"); mode = "buffer"; }
    }
    VkBufferCreateInfo bi{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bi.size = 64; bi.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT; bi.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    if (vk.vkCreateBuffer(device, &bi, nullptr, &done_buf_) != VK_SUCCESS) { done_buf_ = VK_NULL_HANDLE; return; }
    VkMemoryRequirements req;
    vk.vkGetBufferMemoryRequirements(device, done_buf_, &req);
    const VkMemoryPropertyFlags vis = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT, coh = VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                                cached = VK_MEMORY_PROPERTY_HOST_CACHED_BIT;
    int type = -1;
    const VkMemoryPropertyFlags wants[3] = {vis | coh | cached, vis | coh, vis};
    for (VkMemoryPropertyFlags want : wants) {
        for (uint32_t i = 0; i < memory_properties.memoryTypeCount && type < 0; ++i)
            if ((req.memoryTypeBits & (1u << i)) && (memory_properties.memoryTypes[i].propertyFlags & want) == want) type = int(i);
        if (type >= 0) break;
    }
    VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    ai.allocationSize = req.size; ai.memoryTypeIndex = uint32_t(type < 0 ? 0 : type);
    void* map = nullptr;
    if (type < 0 || vk.vkAllocateMemory(device, &ai, nullptr, &done_mem_) != VK_SUCCESS ||
        vk.vkBindBufferMemory(device, done_buf_, done_mem_, 0) != VK_SUCCESS ||
        vk.vkMapMemory(device, done_mem_, 0, VK_WHOLE_SIZE, 0, &map) != VK_SUCCESS) {
        log("RDVK_MARKER unavailable (fence status polling)");
        vk.vkDestroyBuffer(device, done_buf_, nullptr); done_buf_ = VK_NULL_HANDLE;
        if (done_mem_) { vk.vkFreeMemory(device, done_mem_, nullptr); done_mem_ = VK_NULL_HANDLE; }
        return;
    }
    done_type_ = ai.memoryTypeIndex;
    done_bytes_ = ai.allocationSize;
    memory_add(done_type_, done_bytes_);
    done_coherent_ = (memory_properties.memoryTypes[type].propertyFlags & coh) != 0;
    done_map_ = static_cast<volatile uint32_t*>(map);
    *done_map_ = 0;
    log("RDVK_MARKER memory_type=%d %s", type, done_coherent_ ? "coherent" : "invalidated");
    if (mode == "write") {
        /* Same fill as the buffer marker. Readers see a null done_map_ and marker_on_ stays false,
         * which is the fence-polling path. */
        write_map_ = done_map_;
        done_map_ = nullptr;
        log("RDVK_MARKER mode=write");
        return;
    }
    marker_on_ = true;
    if (mode == "amd") log("RDVK_MARKER mode=amd");
    else log("RDVK_MARKER mode=buffer");
}

/* After every command of the submission: its serial (low 32 bits). */
void Gpu::marker_record(VkCommandBuffer cmd, uint64_t serial) {
    if (timeline_) return;   /* timeline mode: the submit signals the semaphore; no fill, no barriers */
    if (marker_query_) {
        const uint32_t slot = uint32_t(serial % FRAMES);
        vk.vkCmdWriteTimestamp(cmd, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, marker_queries_, slot);
        return;
    }
    if (!done_buf_) return;
    if (marker_amd_) {
        vk.vkCmdWriteBufferMarkerAMD(cmd, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, done_buf_, 0, uint32_t(serial));
        return;
    }
    VkMemoryBarrier before{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
    before.srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT; before.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    vk.vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 1, &before, 0, nullptr, 0, nullptr);
    vk.vkCmdFillBuffer(cmd, done_buf_, 0, 4, uint32_t(serial));
    VkMemoryBarrier after{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
    after.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT; after.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
    vk.vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &after, 0, nullptr, 0, nullptr);
}

uint64_t Gpu::marker_done() {
    if (marker_query_) {
        uint64_t done = query_done_.load(std::memory_order_acquire);
        for (uint32_t slot = 0; slot < FRAMES; ++slot) {
            const uint64_t s1 = query_serial_[slot].load(std::memory_order_acquire);
            if (!s1) continue;
            uint64_t ts = 0;
            const VkResult r = vk.vkGetQueryPoolResults(device, marker_queries_, slot, 1, sizeof(ts), &ts, sizeof(ts), VK_QUERY_RESULT_64_BIT);
            const uint64_t s2 = query_serial_[slot].load(std::memory_order_acquire);
            if (r == VK_SUCCESS && s1 == s2) done = std::max(done, s1);
        }
        uint64_t old = query_done_.load(std::memory_order_relaxed);
        while (old < done && !query_done_.compare_exchange_weak(old, done, std::memory_order_release, std::memory_order_relaxed)) {}
        return std::max(done, query_done_.load(std::memory_order_acquire));
    }
    if (timeline_) {
        uint64_t value = 0;
        if (vk.vkGetSemaphoreCounterValue(device, timeline_, &value) != VK_SUCCESS) return 0;
        return value;
    }
    if (!done_map_) return 0;
    if (!done_coherent_) {
        VkMappedMemoryRange range{VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE};
        range.memory = done_mem_; range.size = VK_WHOLE_SIZE;
        vk.vkInvalidateMappedMemoryRanges(device, 1, &range);
    }
    uint32_t low = __atomic_load_n(done_map_, __ATOMIC_ACQUIRE);
    /* Widen against the serial being recorded: every serial in flight is within 2^32 of it. */
    const uint64_t wrap = uint64_t(1) << 32;
    uint64_t done = (serial_ & ~uint64_t(0xFFFFFFFFu)) | low;
    if (done >= serial_) done = done >= wrap ? done - wrap : 0;
    return done;
}

void Gpu::begin_frame() {
    Frame& f = frame();
    /* The slot's previous submission must be complete before its pool is reset.  A signalled fence
     * returns at once; only a real wait is counted.  Same Vulkan calls when the fence gate is off. */
    bool signaled = false;
    uint64_t marker = 0;
    if (marker_on_) {
        marker = marker_done();
        signaled = marker >= f.serial && vk.vkGetFenceStatus(device, f.fence) == VK_SUCCESS;
    }
    if (!signaled) {
        uint64_t t0 = mono_ns();
        wait_fence(f.fence, "vkWaitForFences(frame)");
        uint64_t dt = mono_ns() - t0;
        if (dt > 50000) { ++sync.slot_waits; sync.slot_wait_ns += dt; }
        if (fencegate_ && marker_on_) marker = marker_done();
    }
    note_fence(f.serial);
    if (fencegate_ && marker_on_) note_marker_gap(marker);
    if (f.serial > completed_.load()) completed_.store(f.serial, std::memory_order_release);
    if (gputime && f.timing) {
        if (f.timing_used) timing_harvest(f);
        f.timing_used = 0; f.timed.clear();
        vk.vkResetQueryPool(device, f.timing, 0, TIMING_QUERIES);
    }
    std::vector<std::function<void()>> garbage;
    { std::lock_guard lock(garbage_mutex_); garbage.swap(f.garbage); }
    for (auto& g : garbage) g();
    stream.frame_done(completed());
    staging.frame_done(completed());
    vk_check(vk.vkResetCommandPool(device, f.pool, 0), "vkResetCommandPool");
    if (marker_query_) {
        const uint32_t slot = uint32_t(serial_ % FRAMES);
        query_serial_[slot].store(0, std::memory_order_release);
        vk.vkResetQueryPool(device, marker_queries_, slot, 1);
        query_serial_[slot].store(serial_, std::memory_order_release);
    }
    const uint32_t query = 3 * uint32_t(serial_ % FRAMES);
    if (playtest_queries_) {
        if (f.serial) {
            // [optional upload start, draw start, submit end]. Each slot's fence is already signaled.
            uint64_t ticks[3];
            const uint32_t first = f.timed_upload ? 0 : 1;
            if (vk.vkGetQueryPoolResults(device, playtest_queries_, query + first, 3 - first, sizeof ticks, ticks, 8, VK_QUERY_RESULT_64_BIT) == VK_SUCCESS) {
                uint64_t mask = UINT64_MAX >> (64 - timestamp_valid_bits_);
                playtest_ns_ += uint64_t(double((ticks[2 - first] - ticks[0]) & mask) * caps.timestamp_period);
            } else playtest_complete_ = false;
            if (f.ends_present) {
                if (playtest_complete_) host->gpu_time(f.serial, playtest_ns_);
                playtest_ns_ = 0;
                playtest_complete_ = true;
            }
        }
        vk.vkResetQueryPool(device, playtest_queries_, query, 3);
    }
    f.serial = serial_;
    VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    vk_check(vk.vkBeginCommandBuffer(f.cmd, &begin), "vkBeginCommandBuffer");
    if (playtest_queries_) vk.vkCmdWriteTimestamp(f.cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, playtest_queries_, query + 1);
}

uint32_t Gpu::timestamp(VkCommandBuffer cmd) {
    if (!gputime) return UINT32_MAX;
    Frame& f = frame();
    if (!f.timing || f.timing_used >= TIMING_QUERIES) return UINT32_MAX;
    uint32_t q = f.timing_used++;
    vk.vkCmdWriteTimestamp(cmd, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, f.timing, q);
    return q;
}

void Gpu::timing_note(uint32_t q0, uint32_t q1, uint64_t key, const char* label, uint32_t draws) {
    if (q0 == UINT32_MAX || q1 == UINT32_MAX) return;
    Frame::Timed t{q0, q1, key, draws, {}};
    snprintf(t.label, sizeof t.label, "%s", label);
    frame().timed.push_back(t);
}

void Gpu::timing_harvest(Frame& f) {
    std::vector<uint64_t> ts(f.timing_used);
    if (vk.vkGetQueryPoolResults(device, f.timing, 0, f.timing_used, ts.size() * 8, ts.data(), 8, VK_QUERY_RESULT_64_BIT) != VK_SUCCESS) return;
    const double period = caps.timestamp_period;
    for (const Frame::Timed& t : f.timed) {
        if (t.q1 >= f.timing_used || ts[t.q1] < ts[t.q0]) continue;
        TimingStat& s = timing_stats_[t.key];
        s.ns += double(ts[t.q1] - ts[t.q0]) * period; ++s.count; s.draws += t.draws;
        if (!s.label[0]) memcpy(s.label, t.label, sizeof s.label);
    }
    uint64_t lo = UINT64_MAX, hi = 0;
    for (uint32_t i = 0; i < f.timing_used; ++i) { lo = std::min(lo, ts[i]); hi = std::max(hi, ts[i]); }
    if (hi > lo) { timing_slot_ns_ += double(hi - lo) * period; ++timing_slots_; }
}

void Gpu::timing_report(uint64_t frames) {
    if (!gputime || !frames) return;
    std::vector<std::pair<double, const TimingStat*>> order;
    double total = 0;
    for (auto& kv : timing_stats_) { order.push_back({kv.second.ns, &kv.second}); total += kv.second.ns; }
    std::sort(order.begin(), order.end(), [](const std::pair<double, const TimingStat*>& a, const std::pair<double, const TimingStat*>& b) { return a.first > b.first; });
    log("RDVK_GPU_FRAME frames=%llu timed_ms_per_frame=%.2f span_ms_per_frame=%.2f kinds=%zu",
        (unsigned long long)frames, total / 1e6 / double(frames), timing_slot_ns_ / 1e6 / double(frames), order.size());
    for (size_t i = 0; i < order.size(); ++i) {
        const TimingStat& s = *order[i].second;
        // Keep SSDO A/B measurable even when the half-size pass falls below
        // the general top-18 budget. This is only active with GPU timing.
        if (i >= 18 && !strstr(s.label, "a448d9af5b6d18ab") && !strstr(s.label, "535b800e21eed30f")) continue;
        log("RDVK_GPU_PASS rank=%zu ms_per_frame=%.3f share=%.1f%% per_frame=%.2f draws_per=%.1f %s", i + 1,
            s.ns / 1e6 / double(frames), total > 0 ? 100.0 * s.ns / total : 0.0, double(s.count) / double(frames),
            s.count ? double(s.draws) / double(s.count) : 0.0, s.label);
    }
    timing_stats_.clear(); timing_slot_ns_ = 0; timing_slots_ = 0;
}

void Gpu::upload(std::function<void(VkCommandBuffer)> record) {
    uploads_.push_back(UploadJob{VK_NULL_HANDLE, VK_NULL_HANDLE, VkBufferCopy{}, std::move(record)});
}

void Gpu::upload_copy(VkBuffer src, VkBuffer dst, const VkBufferCopy& region, uint64_t prior_use) {
    uploads_.push_back(UploadJob{src, dst, region, nullptr, prior_use});
}

void Gpu::wait_fence(VkFence fence, const char* what) {
    unsigned interrupted = 0, timeouts = 0;
    for (;;) {
        VkResult r = vk.vkWaitForFences(device, 1, &fence, VK_TRUE, UINT64_MAX);
        if (r == VK_SUCCESS) return;
        /* Mali returns VK_ERROR_INITIALIZATION_FAILED when a signal interrupts the wait (ppoll is
         * not restarted; external-theories T05 a, from Skyline's fence_cycle.h via doom-port). */
        if (r == VK_ERROR_INITIALIZATION_FAILED && ++interrupted <= 1000) {
            if (interrupted <= 4) log("RDVK_WAIT_RETRY %s interrupted (VK_ERROR_INITIALIZATION_FAILED) retry=%u", what, interrupted);
            continue;
        }
        /* An unbounded wait that times out: a GPU hang (Turnip/KGSL) unless it clears. */
        if (r == VK_TIMEOUT) diag_failure(Diag::Fence, what, int(r));
        if (r == VK_TIMEOUT && ++timeouts <= 3 && vk.vkGetFenceStatus(device, fence) != VK_ERROR_DEVICE_LOST) {
            log("RDVK_WAIT_RETRY %s VK_TIMEOUT retry=%u", what, timeouts);
            continue;
        }
        note_device_lost(r);
        if (r == VK_ERROR_DEVICE_LOST || r == VK_TIMEOUT)
            renderer_failure(true, "%s: %s (%d), GPU hang or device lost", what, vk_result(r), int(r));
        stop("%s failed: %d %s (GPU hang or device lost)", what, int(r), vk_result(r));
    }
}

void Gpu::submit(VkSemaphore wait, VkPipelineStageFlags wait_stage, VkSemaphore signal, std::function<void()> present) {
    const uint64_t serial = serial_;
    if (inflight_limit_ && serial > inflight_limit_) {
        uint64_t target = serial - inflight_limit_;
        if (completed() < target) {
            uint64_t t0 = mono_ns();
            ++inflight_waits_;
            wait_serial(target);
            inflight_wait_ns_ += mono_ns() - t0;
        }
    }
    if (present) throttle_present();
    ++throttle_submits_;
    Frame& f = frame();
    Submission job;
    job.wait = wait; job.wait_stage = wait_stage; job.signal = signal; job.fence = f.fence;
    job.present = std::move(present);
    {
        std::lock_guard lock(upload_mutex_);
        f.timed_upload = !uploads_.empty();
        if (f.timed_upload) {
            VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
            begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
            vk_check(vk.vkBeginCommandBuffer(f.upload, &begin), "vkBeginCommandBuffer(upload)");
            if (playtest_queries_) vk.vkCmdWriteTimestamp(f.upload, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                playtest_queries_, 3 * uint32_t(serial_ % FRAMES));
            for (UploadJob& job : uploads_) {
                if (job.record) job.record(f.upload);
                else {
                    if (fix_copy && job.prior_use > proven()) {
                        before_buffer_copy(f.upload);
                        ++sync.upload_dep;
                    }
                    vk.vkCmdCopyBuffer(f.upload, job.src, job.dst, 1, &job.region);
                }
            }
            uploads_.clear();
            /* Uploads finish before any command of the frame reads them. */
            VkMemoryBarrier barrier{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
            barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
            barrier.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT;
            vk.vkCmdPipelineBarrier(f.upload, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 1, &barrier, 0, nullptr, 0, nullptr);
            vk_check(vk.vkEndCommandBuffer(f.upload), "vkEndCommandBuffer(upload)");
            job.buffers[job.count++] = f.upload;
        }
        job.serial = serial_;
        if (job.present) {
            present_serials_.push_back(job.serial);
            while (present_serials_.size() > 4) present_serials_.pop_front();
        }
        f.ends_present = bool(job.present);
        if (playtest_queries_) vk.vkCmdWriteTimestamp(f.cmd, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,
            playtest_queries_, 3 * uint32_t(serial_ % FRAMES) + 2);
        marker_record(f.cmd, serial_);
        vk_check(vk.vkEndCommandBuffer(f.cmd), "vkEndCommandBuffer");
        job.buffers[job.count++] = f.cmd;
        stream.frame_end(serial_);
        staging.frame_end(serial_);
        /* A frame slot may be waited on before the worker enters the driver. */
        vk_check(vk.vkResetFences(device, 1, &f.fence), "vkResetFences");
        if (submit_thread_.joinable()) {
            {
                std::lock_guard queue_lock(submissions_mutex_);
                assert(submissions_.size() < FRAMES);
                submissions_.push_back(std::move(job));
            }
            submissions_ready_.notify_all();
        } else submit_now(job);
        ++serial_;
        begin_frame();
    }
}

void Gpu::submit_now(Submission& job) {
    VkSubmitInfo info{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    info.commandBufferCount = job.count; info.pCommandBuffers = job.buffers;
    if (job.wait) {
        info.waitSemaphoreCount = 1; info.pWaitSemaphores = &job.wait; info.pWaitDstStageMask = &job.wait_stage;
    }
    if (job.signal) { info.signalSemaphoreCount = 1; info.pSignalSemaphores = &job.signal; }
    /* Timeline mode only. Binary wait/signal semaphores stay; their timeline values are 0.
     * serial_ starts at 1 and Gpu::submit assigns job.serial then increments, so frame serials
     * are strictly increasing. A reused serial is not signaled again. */
    VkSemaphore signals[2];
    uint64_t wait_values[1] = {};
    uint64_t signal_values[2] = {};
    VkTimelineSemaphoreSubmitInfo timeline_info{VK_STRUCTURE_TYPE_TIMELINE_SEMAPHORE_SUBMIT_INFO};
    if (timeline_ && job.serial > timeline_last_) {
        uint32_t n = 0;
        if (job.signal) { signals[n] = job.signal; signal_values[n] = 0; ++n; }
        signals[n] = timeline_;
        signal_values[n] = job.serial;
        ++n;
        info.signalSemaphoreCount = n;
        info.pSignalSemaphores = signals;
        timeline_info.signalSemaphoreValueCount = n;
        timeline_info.pSignalSemaphoreValues = signal_values;
        if (info.waitSemaphoreCount) {
            wait_values[0] = 0;
            timeline_info.waitSemaphoreValueCount = info.waitSemaphoreCount;
            timeline_info.pWaitSemaphoreValues = wait_values;
        }
        info.pNext = &timeline_info;
        timeline_last_ = job.serial;
    }
    std::lock_guard lock(queue_mutex_);
    uint64_t t0 = mono_ns();
    vk_check(vk.vkQueueSubmit(queue, 1, &info, job.fence), "vkQueueSubmit");
    uint64_t t1 = mono_ns();
    ++sync.submits; sync.submit_ns += t1 - t0;
    if (job.present) { job.present(); sync.present_ns += mono_ns() - t1; }
}

void Gpu::submit_loop() {
    pthread_setname_np(pthread_self(), "rdvk-queue");
    std::unique_lock lock(submissions_mutex_);
    for (;;) {
        submissions_ready_.wait(lock, [&] { return submission_stop_ || !submissions_.empty(); });
        if (submissions_.empty()) return;
        Submission job = std::move(submissions_.front());
        submissions_.pop_front();
        submitting_ = true;
        lock.unlock();
        submit_now(job);
        lock.lock();
        submitting_ = false;
        submissions_ready_.notify_all();
    }
}

void Gpu::wait_idle() {
    /* The queue can look idle to Vulkan while recorded work is still waiting on the CPU. */
    std::unique_lock submissions_lock(submissions_mutex_);
    submissions_ready_.wait(submissions_lock, [&] { return submissions_.empty() && !submitting_; });
    std::lock_guard lock(queue_mutex_);
    vk_check(vk.vkDeviceWaitIdle(device), "vkDeviceWaitIdle");
}

void Gpu::stop_submit_thread() {
    if (!submit_thread_.joinable()) return;
    { std::lock_guard lock(submissions_mutex_); submission_stop_ = true; }
    submissions_ready_.notify_all();
    submit_thread_.join();
    submission_stop_ = false;
}

void Gpu::before_buffer_copy(VkCommandBuffer cmd) {
    VkMemoryBarrier dep{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
    dep.srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT;
    dep.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_TRANSFER_WRITE_BIT;
    vk.vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                            0, 1, &dep, 0, nullptr, 0, nullptr);
}

bool Gpu::can_retire(uint64_t serial, bool pressure) {
    if (!fix_retire) return serial <= completed();
    if (serial <= proven()) return true;
    if (!pressure || serial > completed() || serial >= serial_ || retirement_probe_frame_ == serial_) return false;
    Frame& slot = frames_[serial % FRAMES];
    if (slot.serial != serial) return false;
    retirement_probe_frame_ = serial_;
    ++sync.retire_checks;
    uint64_t start = mono_ns();
    VkResult status = vk.vkGetFenceStatus(device, slot.fence);
    ++sync.status_calls;
    sync.status_ns += mono_ns() - start;
    if (status == VK_NOT_READY) return false;
    vk_check(status, "vkGetFenceStatus(retire)");
    note_fence(serial);
    ++sync.retire_ready;
    return true;
}

bool Gpu::staged_write_ready(uint64_t serial, bool blocking) {
    if (serial <= proven()) return true;
    Frame& slot = frames_[serial % FRAMES];
    if (slot.serial != serial) stop("rdvk: missing staged write fence");
    if (blocking) wait_fence(slot.fence, "vkWaitForFences(staged write)");
    else {
        VkResult status = vk.vkGetFenceStatus(device, slot.fence);
        if (status == VK_NOT_READY) return false;
        vk_check(status, "vkGetFenceStatus(staged write)");
    }
    note_fence(serial);
    return true;
}

void Gpu::note_fence(uint64_t serial) {
    if (!serial) return;
    uint64_t prev = fence_done_.load(std::memory_order_relaxed);
    while (serial > prev && !fence_done_.compare_exchange_weak(
               prev, serial, std::memory_order_release, std::memory_order_relaxed)) {}
}

void Gpu::note_marker_gap(uint64_t marker) {
    uint64_t proven = fence_done_.load(std::memory_order_acquire);
    if (marker > proven && marker - proven > marker_ahead_max_) marker_ahead_max_ = marker - proven;
}

/* Publish a marker reading capped at fence_done_, then a fence-proven serial. Never decreases. */
void Gpu::cap_marker(uint64_t at_least) {
    uint64_t proven = fence_done_.load(std::memory_order_acquire);
    uint64_t done = completed_.load(std::memory_order_acquire);
    if (marker_on_) {
        uint64_t m = marker_done();
        note_marker_gap(m);
        uint64_t capped = m < proven ? m : proven;
        if (capped > done) done = capped;
    }
    if (at_least && at_least <= proven && at_least > done) done = at_least;
    uint64_t cur = completed_.load(std::memory_order_relaxed);
    while (done > cur && !completed_.compare_exchange_weak(
               cur, done, std::memory_order_release, std::memory_order_relaxed)) {}
}

void Gpu::wait_serial_gated(uint64_t serial) {
    uint64_t proven = fence_done_.load(std::memory_order_acquire);
    if (serial > proven) {
        /* frames_[serial % FRAMES] is the slot whose fence covers serial, until begin_frame reuses it. */
        Frame& slot = frames_[serial % FRAMES];
        if (slot.serial == serial && serial < serial_) {
            ++fencegate_waits_;
            uint64_t t0 = mono_ns();
            wait_fence(slot.fence, "vkWaitForFences(serial)");
            uint64_t dt = mono_ns() - t0;
            if (dt > 50000) { ++sync.fence_waits; sync.fence_wait_ns += dt; }
            note_fence(serial);
        } else if (slot.serial > serial) {
            /* Reused. begin_frame waited this fence before the slot took a later serial. */
            note_fence(serial);
        } else {
            /* Slot does not hold serial. Wait every submitted fence whose serial is still <= serial. */
            uint64_t t0 = mono_ns();
            bool waited = false;
            for (Frame& f : frames_) {
                if (f.serial == 0 || f.serial >= serial_ || f.serial > serial || f.serial <= proven) continue;
                if (!waited) { ++fencegate_waits_; waited = true; }
                wait_fence(f.fence, "vkWaitForFences(serial)");
                note_fence(f.serial);
            }
            if (waited) {
                uint64_t dt = mono_ns() - t0;
                if (dt > 50000) { ++sync.fence_waits; sync.fence_wait_ns += dt; }
            }
        }
    }
    proven = fence_done_.load(std::memory_order_acquire);
    cap_marker(serial <= proven ? serial : 0);
}

void Gpu::throttle_present() {
    if (presentlag_dxgi_) presentlag_limit_ = std::min(std::max(dxgi_frame_latency(), 1u), 4u);
    ++throttle_presents_;
    if (!presentlag_limit_ || present_serials_.size() < presentlag_limit_) return;
    uint64_t target = present_serials_[present_serials_.size() - presentlag_limit_];
    if (completed() < target) {
        uint64_t t0 = mono_ns();
        ++presentlag_waits_;
        wait_serial(target);
        presentlag_wait_ns_ += mono_ns() - t0;
    }
}

void Gpu::throttle_periodic() {
    log("RDVK_PRESENTLAG n=%u src=%s waits=%llu wait_ms=%.1f", presentlag_limit_,
        presentlag_dxgi_ ? "dxgi" : presentlag_limit_ ? "prop" : "off",
        (unsigned long long)presentlag_waits_, double(presentlag_wait_ns_) / 1e6);
    log("RDVK_INFLIGHT n=%u waits=%llu wait_ms=%.1f", inflight_limit_, (unsigned long long)inflight_waits_,
        double(inflight_wait_ns_) / 1e6);
    log("RDVK_SUBMITS_PER_PRESENT %.2f", throttle_presents_ ? double(throttle_submits_) / throttle_presents_ : 0.0);
    inflight_waits_ = inflight_wait_ns_ = presentlag_waits_ = presentlag_wait_ns_ = 0;
    throttle_submits_ = throttle_presents_ = 0;
}

void Gpu::fencegate_periodic() {
    if (!fencegate_) return;
    log("RDVK_FENCEGATE marker_ahead_max=%llu waits=%llu RDVK_FENCEGATE_POLL=%llu",
        (unsigned long long)marker_ahead_max_, (unsigned long long)fencegate_waits_,
        (unsigned long long)fencegate_polls_.load(std::memory_order_relaxed));
}

void Gpu::wait_serial(uint64_t serial) {
    if (serial <= completed()) return;
    if (serial >= serial_) submit();  /* the commands are still being recorded */
    if (fencegate_) { wait_serial_gated(serial); return; }
    if (marker_on_) {
        uint64_t m = marker_done();
        if (m >= serial) { if (m > completed()) completed_.store(m, std::memory_order_release); return; }
    }
    uint64_t t0 = mono_ns();
    for (Frame& f : frames_)
        if (f.serial == serial || (f.serial > completed() && f.serial <= serial)) {
            wait_fence(f.fence, "vkWaitForFences(serial)");
            note_fence(f.serial);
        }
    uint64_t dt = mono_ns() - t0;
    if (dt > 50000) { ++sync.fence_waits; sync.fence_wait_ns += dt; }
    uint64_t done = completed();
    if (marker_on_) done = std::max(done, marker_done());
    else for (Frame& f : frames_) if (f.serial < serial_ && vk.vkGetFenceStatus(device, f.fence) == VK_SUCCESS) done = std::max(done, f.serial);
    completed_.store(std::max(done, serial), std::memory_order_release);
}

VkResult Gpu::wait_serial_for(uint64_t serial, uint64_t timeout_ns) {
    if (serial <= completed()) return VK_SUCCESS;
    if (fencegate_) {
        /* Same match as the ungated wait. Success publishes through note_fence (a real
         * vkWaitForFences), which is what wait_serial_gated does for the blocking path. */
        for (Frame& f : frames_) {
            if (f.serial != serial) continue;
            VkResult r = vk.vkWaitForFences(device, 1, &f.fence, VK_TRUE, timeout_ns);
        if (r == VK_TIMEOUT) diag_failure(Diag::Fence, "vkWaitForFences(serial)", int(r));
            if (r == VK_SUCCESS) { note_fence(serial); cap_marker(serial); }
            return r;
        }
        if (serial < serial_) { note_fence(serial); cap_marker(serial); }
        return VK_SUCCESS;   /* the slot was reused: that submission completed */
    }
    for (Frame& f : frames_) {
        if (f.serial != serial) continue;
        VkResult r = vk.vkWaitForFences(device, 1, &f.fence, VK_TRUE, timeout_ns);
        if (r == VK_TIMEOUT) diag_failure(Diag::Fence, "vkWaitForFences(serial)", int(r));
        if (r == VK_SUCCESS) {
            note_fence(serial);
            if (serial > completed()) completed_.store(serial, std::memory_order_release);
        }
        return r;
    }
    return VK_SUCCESS;   /* the slot was reused: that submission completed */
}

void Gpu::defer(std::function<void()> destroy) {
    std::lock_guard lock(garbage_mutex_);
    frame().garbage.push_back(std::move(destroy));
}

void Gpu::poll() {
    uint64_t done = completed();
    if (marker_on_) {
        if (fencegate_) {
            /* GetData / staging DO_NOT_WAIT spin on poll and never call begin_frame or wait_serial.
             * fence_done_ would stay put, cap_marker would keep completed_ behind the marker, and
             * the spin would never see progress. One status of the newest submitted serial the
             * marker claims is done: at most one vkGetFenceStatus per call, and per thread at most
             * once per 0.5 ms unless that serial changed. */
            uint64_t noted = 0;
            uint64_t proven = fence_done_.load(std::memory_order_acquire);
            uint64_t m = marker_done();
            if (m > proven && serial_ > 0) {
                static thread_local uint64_t last_ns = 0, last_x = 0;
                uint64_t now = mono_ns();
                uint64_t x = m < serial_ ? m : serial_ - 1;
                /* Same serial: at most once per 0.5 ms. A newer marker or submission checks immediately. */
                if (last_ns == 0 || now - last_ns >= 500000ull || x != last_x) {
                    last_ns = now;
                    last_x = x;
                    VkFence fence = VK_NULL_HANDLE;
                    uint64_t held = 0;
                    if (x > proven && x < serial_) {
                        Frame& slot = frames_[x % FRAMES];
                        if (slot.serial == x) { held = x; fence = slot.fence; }
                    }
                    /* The direct slot was reused. The newest serial <= m that a slot still holds. */
                    if (!fence) {
                        for (Frame& f : frames_) {
                            uint64_t s = f.serial;
                            if (s > held && s > proven && s <= m && s < serial_) { held = s; fence = f.fence; }
                        }
                    }
                    if (fence) {
                        fencegate_polls_.fetch_add(1, std::memory_order_relaxed);
                        ++sync.status_calls;
                        uint64_t t0 = mono_ns();
                        VkResult st = vk.vkGetFenceStatus(device, fence);
                        sync.status_ns += mono_ns() - t0;
                        if (st == VK_SUCCESS) { note_fence(held); noted = held; }
                        else if (st == VK_ERROR_DEVICE_LOST) note_device_lost(st);
                    }
                }
            }
            cap_marker(noted);
            return;
        }
        uint64_t m = marker_done();
        if (m > done) completed_.store(m, std::memory_order_release);
        return;
    }
    uint64_t t0 = mono_ns();
    for (Frame& f : frames_)
        if (f.serial > done && f.serial < serial_) {
            ++sync.status_calls;
            if (vk.vkGetFenceStatus(device, f.fence) == VK_SUCCESS) {
                done = std::max(done, f.serial);
                note_fence(f.serial);
            }
        }
    sync.status_ns += mono_ns() - t0;
    if (done > completed()) completed_.store(done, std::memory_order_release);
}

void Gpu::destroy() {
    if (!device) return;
    stop_submit_thread();
    wait_idle();
    for (Frame& f : frames_) {
        for (auto& g : f.garbage) g();
        f.garbage.clear();
        vk.vkDestroyFence(device, f.fence, nullptr);
        vk.vkDestroyCommandPool(device, f.pool, nullptr);
    }
    stream.destroy();
    staging.destroy();
    memory.destroy();
    if (done_buf_) { vk.vkDestroyBuffer(device, done_buf_, nullptr); done_buf_ = VK_NULL_HANDLE; }
    if (done_mem_) { vk.vkFreeMemory(device, done_mem_, nullptr); memory_remove(done_type_, done_bytes_); done_mem_ = VK_NULL_HANDLE; }
    done_map_ = nullptr;
    if (write_map_) write_map_ = nullptr;
    marker_on_ = false;
    timeline_last_ = 0;
    if (playtest_queries_) { vk.vkDestroyQueryPool(device, playtest_queries_, nullptr); playtest_queries_ = VK_NULL_HANDLE; }
    if (marker_queries_) { vk.vkDestroyQueryPool(device, marker_queries_, nullptr); marker_queries_ = VK_NULL_HANDLE; }
    marker_query_ = marker_amd_ = false;
    if (timeline_) { vk.vkDestroySemaphore(device, timeline_, nullptr); timeline_ = VK_NULL_HANDLE; }
    vk.vkDestroyDevice(device, nullptr);
    vk.vkDestroyInstance(instance, nullptr);
    device = VK_NULL_HANDLE;
}
}  // namespace rdvk
