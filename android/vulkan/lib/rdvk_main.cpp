/* libprey_rdvk.so: native Vulkan rendering device of the Prey port (fork of Frostpunk's library,
 * wiki note 22).  Entry point, the guest's d3d11.dll / dxgi.dll exports, and the photo readback.
 *
 * The device is created once at the guest's first D3D11/DXGI call. */
#include <atomic>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <strings.h>
#include <utility>
#include <dlfcn.h>
#include <sys/system_properties.h>
#include "context.h"
#include "geometry.h"
#include "pipeline.h"
#include "prebuild_guard.h"
#include "present.h"
#include "rdvk.h"
#include "stability.h"

namespace rdvk {
const rdvk_host* host = nullptr;
SwapChainObject* swapchain_create_desc0(uint64_t desc);   /* com.cpp */

namespace {
char gpu_line[512];
std::atomic<bool> presented_once{false};
}

void log(const char* format, ...) {
    char line[1024];
    va_list args;
    va_start(args, format);
    vsnprintf(line, sizeof(line), format, args);
    va_end(args);
    if (!strncmp(line, "RDVK_GPU ", 9)) snprintf(gpu_line, sizeof gpu_line, "%s", line + 9);
    if (host && host->log) host->log(line);
}

const char* last_gpu_line() { return gpu_line; }
bool any_present() { return presented_once.load(std::memory_order_relaxed); }
void note_present() { presented_once.store(true, std::memory_order_relaxed); }

[[noreturn]] void stop(const char* format, ...) {
    char line[1024];
    va_list args;
    va_start(args, format);
    vsnprintf(line, sizeof(line), format, args);
    va_end(args);
    if (host && host->log) host->log(line);
    fprintf(stderr, "STOP rdvk %s\n", line);
    fflush(stderr);
    guard_fatal();
    /* Before the first frame the player saw only black: the launcher says why. It does not offer another renderer
     * for it: what the driver refuses goes through renderer_failure (vk_check, ensure_device, present). */
    auto report = reinterpret_cast<void (*)(const char*)>(dlsym(RTLD_DEFAULT, "prey_start_stopped"));
    if (report && !any_present()) report(line);
    _Exit(73);
}

[[noreturn]] void renderer_failure(bool device_lost, const char* format, ...) {
    /* A lost device can reach the render thread and the queue thread together: one report. The second
     * thread leaves by itself only if the first one is stuck. */
    static std::recursive_timed_mutex reporting;
    (void)reporting.try_lock_for(std::chrono::seconds(10));
    char line[480];
    va_list args;
    va_start(args, format);
    vsnprintf(line, sizeof(line), format, args);
    va_end(args);
    if (host && host->log) host->log(line);
    fprintf(stderr, "STOP rdvk renderer failure (%s): %s\n", device_lost ? "device lost" : "did not start", line);
    if (device_lost) pipeline_cache_drop();
    fflush(stderr);
    guard_fatal();
    if (device_lost && !strstr(line, "TIMEOUT")) diag_failure(Diag::Lost, line, VK_ERROR_DEVICE_LOST);
    /* the runtime records it, opens the launcher and ends the process (it does not return) */
    if (host && host->renderer_failed) host->renderer_failed(line, device_lost ? 1 : 0);
    _Exit(73);
}

std::string property(const char* name) {
    char value[PROP_VALUE_MAX] = {0};
    __system_property_get(name, value);
    return value;
}

const RdvkGuards& rdvk_guards() {
    static const RdvkGuards g{
        property("debug.prey.rdvk_swapfull") == "1",
        property("debug.prey.rdvk_scissorclamp") == "1",
        property("debug.prey.rdvk_copyclamp") == "1"};
    return g;
}

uint32_t read_texture(uint64_t guest, uint32_t* width, uint32_t* height, uint32_t* format, uint8_t** rgba) {
    *rgba = nullptr;
    Object* o = guest ? object_of(guest) : nullptr;
    if (!o || o->kind != Kind::Texture2D) return d3d::HR_E_INVALIDARG;
    auto* src = static_cast<Texture*>(o);
    *width = src->width; *height = src->height; *format = src->dxgi;
    bool bgra = src->dxgi == 87 || src->dxgi == 91, rgba8 = src->dxgi == 28 || src->dxgi == 29;
    if (!(bgra || rgba8) || !src->width || !src->height || src->width > 16384 || src->height > 16384 || src->samples != 1)
        return 0x80070032u;   /* HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED) */
    d3d::TEXTURE2D_DESC desc{src->width, src->height, src->mips, src->layers, src->dxgi, {1, 0}, d3d::USAGE_STAGING, 0, d3d::CPU_ACCESS_READ, 0};
    Texture* staging = nullptr;
    uint32_t hr = create_texture(2, &desc, nullptr, &staging);
    if (hr != d3d::HR_S_OK) return hr;
    g_ctx.copy_resource(staging, src);
    d3d::MAPPED_SUBRESOURCE mapped{};
    hr = g_ctx.map(staging, 0, d3d::MAP_READ, 0, &mapped);
    if (hr == d3d::HR_S_OK) {
        size_t row = size_t(src->width) * 4;
        auto* pixels = static_cast<uint8_t*>(malloc(row * src->height));
        if (!pixels) hr = d3d::HR_E_OUTOFMEMORY;
        else {
            for (uint32_t y = 0; y < src->height; ++y) {
                uint8_t* out = pixels + row * y;
                memcpy(out, reinterpret_cast<const uint8_t*>(mapped.pData) + size_t(y) * mapped.RowPitch, row);
                if (bgra) for (uint32_t x = 0; x < src->width; ++x) std::swap(out[x * 4], out[x * 4 + 2]);
            }
            *rgba = pixels;
        }
        g_ctx.unmap(staging, 0);
    }
    release(staging);
    return hr;
}

namespace {
void ensure_device() {
    static std::once_flag once;
    std::call_once(once, [] {
        if (!gpu.init())
            renderer_failure(false, "Vulkan device initialisation failed: %s", last_gpu_line()[0] ? last_gpu_line() : "see the driver diagnostics");
        /* The shader library has variants for these alignments of storage buffers only (tools/build_shaderlib.py).
         * A GPU in between uses the next stricter one, here and in the views; without a variant nothing is drawn. */
        for (VkDeviceSize variant : {4, 16, 64, 256})
            if (gpu.caps.min_storage_offset <= variant) {
                if (gpu.caps.min_storage_offset != variant)
                    log("RDVK_STORAGE_ALIGNMENT device=%llu used=%llu", (unsigned long long)gpu.caps.min_storage_offset, (unsigned long long)variant);
                gpu.caps.min_storage_offset = variant;
                break;
            }
        objects_init();
        g_ctx.init();
        pipeline_cache_init();
        geometry::init();
        log("RDVK_DEVICE ready device=%s feature_level=11_0 bc=%d", gpu.caps.name, int(gpu.caps.bc));
    });
}

void out_object(uint64_t address, Object* o) {
    if (!address) return;
    if (o) add_ref(o);
    wr64(address, guest_of(o));
}

/* D3D11CreateDevice(adapter, type, software, flags, levels, count, sdk, device, level, context) and
 * D3D11CreateDeviceAndSwapChain(..., sdk, swap chain desc, swap chain, device, level, context). */
void create_device(CPU* c, bool with_swapchain) {
    unsigned base = with_swapchain ? 9 : 7;
    uint64_t levels = arg(c, 4);
    uint32_t count = uint32_t(arg(c, 5));
    uint32_t level = 0xb000;   /* 11_0: what the device implements */
    bool accepted = !levels || !count;
    for (uint32_t i = 0; levels && i < count; ++i) {
        uint32_t want = rd32(levels + 4 * uint64_t(i));
        if (want <= 0xb000) { accepted = true; level = want >= 0xb000 ? 0xb000 : want; break; }
    }
    if (!accepted) {
        log("RDVK_CREATE_DEVICE no acceptable feature level (first 0x%x)", count ? rd32(levels) : 0);
        c->rax = 0x887A0004u;   /* DXGI_ERROR_UNSUPPORTED */
        return;
    }
    if (with_swapchain && arg(c, 7) && arg(c, 8)) {
        SwapChainObject* s = swapchain_create_desc0(arg(c, 7));
        wr64(arg(c, 8), guest_of(s));
    }
    out_object(arg(c, base), g_device);
    if (arg(c, base + 1)) wr32(arg(c, base + 1), level);
    out_object(arg(c, base + 2), g_context);
    log("RDVK_CREATE_DEVICE level=0x%x flags=0x%x swapchain=%d", level, uint32_t(arg(c, 3)), int(with_swapchain));
    c->rax = d3d::HR_S_OK;
}

/* CreateDXGIFactory(riid, out), CreateDXGIFactory1(riid, out), CreateDXGIFactory2(flags, riid, out). */
void create_factory(CPU* c, bool version2) {
    uint64_t riid = arg(c, version2 ? 1 : 0), out = arg(c, version2 ? 2 : 1);
    if (!out) { c->rax = d3d::HR_E_INVALIDARG; return; }
    /* The factory answers its own interfaces through the COM layer's QueryInterface. */
    CPU q = *c;
    q.rcx = guest_of(g_factory); q.rdx = riid; q.r8 = out;
    uint64_t target = RDVK_SENTINEL + (uint64_t(Kind::Factory) * 256 + 0) * 8;
    com_call(&q, target);
    c->rax = q.rax;
}

int init(const rdvk_host* h) {
    if (!h || h->abi != RDVK_ABI || h->size != sizeof(rdvk_host)) return 0;
    host = h;
    if (!guard_init()) return 0;
    log("RDVK_LIBRARY prey abi=%u", RDVK_ABI);
    return 1;
}

int com_dispatch(CPU* c, uint64_t target) { return com_call(c, target); }

int import_entry(CPU* c, const char* dll, const char* name) {
    bool d3d11 = !strcasecmp(dll, "d3d11.dll"), dxgi = !strcasecmp(dll, "dxgi.dll");
    if (!d3d11 && !dxgi) return 0;
    ensure_device();
    if (d3d11 && !strcmp(name, "D3D11CreateDevice")) { create_device(c, false); return 1; }
    if (d3d11 && !strcmp(name, "D3D11CreateDeviceAndSwapChain")) { create_device(c, true); return 1; }
    if (dxgi && (!strcmp(name, "CreateDXGIFactory") || !strcmp(name, "CreateDXGIFactory1"))) { create_factory(c, false); return 1; }
    if (dxgi && !strcmp(name, "CreateDXGIFactory2")) { create_factory(c, true); return 1; }
    stop("unimplemented export %s!%s (return 0x%llx)", dll, name, (unsigned long long)rd64(c->rsp));
}

void clean_exit() { pipeline_cache_save(); prebuild_guard::leave(); guard_clean_exit(); }
const rdvk_library library = {RDVK_ABI, sizeof(rdvk_library), init, com_dispatch, import_entry, clean_exit, screenshot_retire};
}  // namespace

int import_call(CPU* c, const char* dll, const char* name) { return import_entry(c, dll, name); }
}  // namespace rdvk

extern "C" __attribute__((visibility("default"))) const rdvk_library* prey_rdvk_library(void) { return &rdvk::library; }
