/* Win64 guest COM -> native AAPCS64 DXVK. Guest data is RW/NX; only typed
 * compiled C++ functions execute. Unsupported slots abort with exact names.
 */
#include <d3d11_4.h>
#include <dxgi1_2.h>
#include <android/native_window.h>
#include <dlfcn.h>
#include <sys/system_properties.h>
#include <unistd.h>
#include <array>
#include <atomic>
#include <algorithm>
#include <cmath>
#include <condition_variable>
#include <deque>
#include <map>
#include <pthread.h>
#include <sys/resource.h>
#include <thread>
#include <cstdio>
#include <cerrno>
#include <cfenv>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <sched.h>
#include <memory>
#include <mutex>
#include <shared_mutex>
#include <string>
#include <tuple>
#include <type_traits>
#include <unordered_map>
#include <vector>
extern "C" void frostpunk_render_log(const char *line);
#include "win64.h"
#include "../host/texture_formats.h"
#include "bridge.h"
#include "bridge_metadata.h"
static_assert(sizeof(slot_counts)/sizeof(slot_counts[0]) == unsigned(Kind::Count), "slot_counts drift");
static_assert(sizeof(slot_names)/sizeof(slot_names[0]) == unsigned(Kind::Count), "slot_names drift");
static_assert(sizeof(kind_names)/sizeof(kind_names[0]) == unsigned(Kind::Count), "kind_names drift");
#include "buffer_map_count.h"
#include "meshoptimizer.h"   /* third_party/meshoptimizer v0.25: model detail (mobile_geometry.inc) */
extern "C" {
#include "win64_kernel.h"
}
#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STBI_WRITE_NO_STDIO
#include "stb_image_write.h"
extern "C" int frostpunk_android_photo_saved(const char*) __attribute__((weak));
extern "C" void frostpunk_android_frame_pace(void) __attribute__((weak));
extern "C" int frostpunk_dxvk_mobile_effects(void) __attribute__((weak));
extern "C" int frostpunk_mobile_graphics_pc(unsigned group) __attribute__((weak));  /* port_settings.h, FP_GFX_* */
extern "C" void frostpunk_thread_placement_frame(void) __attribute__((weak));

namespace {
constexpr uint64_t SENTINEL = 0xE5F00000;
constexpr unsigned STRIDE = 256;
std::atomic<PFN_vkGetInstanceProcAddr> provider{nullptr};
std::atomic<ANativeWindow*> window{nullptr};
std::atomic<uint64_t> display_extent{0};
std::atomic<uint32_t> display_refresh{0};
win64_d3d11_window_acquire_fn acquire_guest_window=nullptr;
win64_d3d11_window_release_fn release_guest_window=nullptr;
std::recursive_mutex mutex;
struct WindowLease {
    ANativeWindow *native;
    uint64_t guest,generation;
    win64_d3d11_window_release_fn release;
    ~WindowLease(){if(native)release(native);}
};
struct Proxy {
    uint64_t guest;
    IUnknown* native;
    IUnknown* identity;
    Kind kind;
    uint32_t refs;
    BufferMapCount* buffer_maps;
};
struct Identity {
    size_t refs=0;
    BufferMapCount buffer_maps;
    std::vector<uint64_t> proxies;
    std::unordered_map<std::string,bool> private_types;
    std::shared_ptr<std::recursive_mutex> private_mutex=std::make_shared<std::recursive_mutex>();
};
std::unordered_map<uint64_t, std::unique_ptr<Proxy>> proxies;
std::unordered_map<IUnknown*, Identity> identities;
std::array<uint64_t, unsigned(Kind::Count)> vtables = {};
bool identity_has_mapping(IUnknown* identity);
std::unique_ptr<WindowLease> identity_cleanup(IUnknown* identity);
void attach_lifetime_marker(IUnknown* object,IUnknown* identity);
const GUID LIFETIME_KEY={0xc24431d8,0x7933,0x46cb,{0x98,0xe7,0x1e,0x93,0xa5,0x40,0x18,0x53}};

[[noreturn]] void trap(const char* reason, Kind kind = Kind::IUnknown, unsigned slot = 0) {
    fprintf(stderr, "UNSUPPORTED_D3D11: %s interface=%s slot=%u method=%s\n", reason,
        kind_names[unsigned(kind)], slot, slot < slot_counts[unsigned(kind)] ? slot_names[unsigned(kind)][slot] : "out_of_range");
    abort();
}
void log_unwrapped_iid(const char* action, Kind parent, REFIID iid) {
    static int logged;
    if (logged >= 12) return;
    ++logged;
    const char* name = "other";
    if (iid == __uuidof(ID3D11Multithread)) name = "ID3D11Multithread";
    else if (iid == __uuidof(ID3DUserDefinedAnnotation)) name = "ID3DUserDefinedAnnotation";
    else if (iid == __uuidof(ID3D11VideoContext)) name = "ID3D11VideoContext";
    const unsigned char* b = reinterpret_cast<const unsigned char*>(&iid);
    fprintf(stderr, "D3D11_OPTIONAL_QI action=%s parent=%s name=%s iid=%08x-%04x-%04x-%02x%02x-%02x%02x%02x%02x%02x%02x\n",
        action, kind_names[unsigned(parent)], name, iid.Data1, iid.Data2, iid.Data3,
        b[8], b[9], b[10], b[11], b[12], b[13], b[14], b[15]);
}
size_t multiply(size_t a, size_t b) {
    if (b && a > SIZE_MAX / b) trap("size overflow");
    return a*b;
}
template<class T> T* ptr(uint64_t p, size_t count = 1, bool write = !std::is_const_v<T>) {
    if (!p) return nullptr;
    return static_cast<T*>(win64_pointer(p, multiply(sizeof(T), count), write));
}
template<class T> T& ref(uint64_t address) { T* p=ptr<T>(address); if(!p) trap("null required descriptor/reference"); return *p; }
/* Every COM call reads its arguments here: register arguments inline; stack arguments keep
 * win64_argument (and its guest-pointer check in checked builds). */
inline uint64_t arg(CPU* c, unsigned n) {
    switch (n) { case 0: return c->rcx; case 1: return c->rdx; case 2: return c->r8; case 3: return c->r9; default: break; }
    return win64_argument(c, n);
}
uint64_t read64(uint64_t p) { uint64_t v; memcpy(&v, win64_pointer(p, 8, 0), 8); return v; }
void write64(uint64_t p, uint64_t v) { memcpy(win64_pointer(p, 8, 1), &v, 8); }
/* A guest proxy object is [vtable][Proxy*][tag]; the guest only reads the
 * vtable. Proxy records live until the native object is destroyed, after the
 * last guest reference, so calls resolve them without the registry lock. */
constexpr uint64_t PROXY_TAG = UINT64_C(0x3152425958525050);
Proxy& proxy(uint64_t p) {
    uint64_t slots[3] = {};
    if (p) memcpy(slots, reinterpret_cast<const void*>(p), sizeof(slots));
    Proxy* record = reinterpret_cast<Proxy*>(slots[1]);
    if (!p || slots[2] != PROXY_TAG || !record || record->guest != p || !record->refs) trap("invalid/released guest COM object");
    return *record;
}
template<class T, class = void> struct HasKind : std::false_type {};
template<class T> struct HasKind<T, std::void_t<decltype(KindOf<T>::value)>> : std::true_type {};
/* Resource base interfaces share the typed proxy's inheritance path. */
template<class T> T* exact_native(const Proxy& record) {
    if constexpr (HasKind<T>::value) {
        if (record.kind == KindOf<T>::value) return static_cast<T*>(record.native);
    }
    if constexpr (std::is_same_v<T, ID3D11Resource>) {
        switch (record.kind) {
        case Kind::ID3D11Buffer: return static_cast<ID3D11Buffer*>(record.native);
        case Kind::ID3D11Texture1D: return static_cast<ID3D11Texture1D*>(record.native);
        case Kind::ID3D11Texture2D: return static_cast<ID3D11Texture2D*>(record.native);
        case Kind::ID3D11Texture3D: return static_cast<ID3D11Texture3D*>(record.native);
        default: break;
        }
    }
    return nullptr;
}
/* ID3D11Buffer and ID3D11Texture* add GetDesc at vtable slot 10. A real
 * COM object keeps that derived vtable when viewed as ID3D11Resource.
 * Publishing the 10-slot resource vtable makes call [rax+0x50] a null target. */
GUID resource_leaf_iid(Kind leaf) {
    switch (leaf) {
    case Kind::ID3D11Texture2D: return __uuidof(ID3D11Texture2D);
    case Kind::ID3D11Texture3D: return __uuidof(ID3D11Texture3D);
    case Kind::ID3D11Texture1D: return __uuidof(ID3D11Texture1D);
    case Kind::ID3D11Buffer: return __uuidof(ID3D11Buffer);
    default: trap("resource leaf iid", leaf);
    }
}
Kind promote_resource(IUnknown* object, Kind kind) {
    if (kind != Kind::ID3D11Resource) return kind;
    const Kind leaves[] = {
        Kind::ID3D11Texture2D, Kind::ID3D11Texture3D, Kind::ID3D11Texture1D, Kind::ID3D11Buffer
    };
    for (Kind leaf : leaves) {
        IUnknown* got = nullptr;
        GUID iid = resource_leaf_iid(leaf);
        if (FAILED(object->QueryInterface(iid, reinterpret_cast<void**>(&got))) || !got) continue;
        got->Release();
        static int logged;
        if (logged < 8) {
            ++logged;
            fprintf(stderr, "PREY_COM_PROMOTE from=ID3D11Resource leaf=%s\n", kind_names[unsigned(leaf)]);
        }
        return leaf;
    }
    return kind;
}
uint64_t wrap(IUnknown* object, Kind kind) {
    if (!object) return 0;
    std::lock_guard lock(mutex);
    if (kind == Kind::Count) trap("unrepresented native interface");
    kind = promote_resource(object, kind);
    IUnknown* identity = nullptr;
    if (FAILED(object->QueryInterface(__uuidof(IUnknown), reinterpret_cast<void**>(&identity))) || !identity)
        trap("native COM identity failure");
    identity->Release();
    auto insertion=identities.try_emplace(identity);
    auto& owner=insertion.first->second;
    if (insertion.second) attach_lifetime_marker(object,identity);
    for (uint64_t p : owner.proxies) {
        Proxy& old = *proxies.at(p);
        if (old.kind == kind && old.native == object) { ++old.refs; ++owner.refs; return p; }
    }
    unsigned k = unsigned(kind);
    if (!vtables[k]) {
        vtables[k] = win64_alloc(slot_counts[k]*8, 1);
        for (unsigned slot = 0; slot < slot_counts[k]; ++slot)
            write64(vtables[k] + slot*8, SENTINEL + (k*STRIDE + slot)*8);
    }
    uint64_t guest = win64_alloc(24, 1);
    write64(guest, vtables[k]);
    auto record = std::make_unique<Proxy>(Proxy{guest, object, identity, kind, 1, &owner.buffer_maps});
    write64(guest + 8, reinterpret_cast<uint64_t>(record.get()));
    write64(guest + 16, PROXY_TAG);
    proxies.emplace(guest, std::move(record));
    owner.proxies.push_back(guest); ++owner.refs;
    return guest;
}
template<class T> uint64_t wrap(T* p) { return wrap(static_cast<IUnknown*>(p), KindOf<T>::value); }
template<class T> struct Native {
    T* p = nullptr;
    bool owned = false;
    explicit Native(uint64_t guest) {
        if (!guest) return;
        Proxy& record = proxy(guest);
        if ((p = exact_native<T>(record))) return;
        if (FAILED(record.native->QueryInterface(__uuidof(T), reinterpret_cast<void**>(&p))))
            trap("guest object does not implement required interface");
        owned = true;
    }
    Native(const Native&) = delete;
    ~Native() { if (owned && p) p->Release(); }
    T* operator->() const { return p; }
};
using Counts = std::array<size_t, 16>;
Counts counts(std::initializer_list<std::pair<unsigned, size_t>> changes = {}) {
    Counts result; result.fill(1);
    for (auto change : changes) result.at(change.first) = change.second;
    return result;
}
template<class A> class Argument {
    using Raw = std::remove_reference_t<A>;
    using Pointed = std::remove_pointer_t<Raw>;
    using Inner = std::remove_cv_t<Pointed>;
    using Element = std::remove_cv_t<std::remove_pointer_t<Inner>>;
    using Storage = std::conditional_t<std::is_reference_v<A>, std::add_pointer_t<Raw>, Raw>;
    Storage value{};
    uint64_t guest = 0;
    std::vector<IUnknown*> held;
    std::vector<Element*> interfaces;
    std::array<Element*, 16> inline_items{};
    size_t item_count = 0;
public:
    Argument(const Argument&) = delete;
    // Inline array storage is self-referential: re-point it after a move.
    Argument(Argument&& o) noexcept
    : value(o.value), guest(o.guest), held(std::move(o.held)), interfaces(std::move(o.interfaces)),
      inline_items(o.inline_items), item_count(o.item_count) {
        o.held.clear();
        if constexpr (std::is_pointer_v<A> && std::is_pointer_v<Inner> && std::is_base_of_v<IUnknown, Element>) {
            if (item_count && item_count <= inline_items.size()) value = inline_items.data();
        }
    }
    Argument(CPU* cpu, unsigned index, size_t count) {
        uint64_t bits = arg(cpu, index); guest = bits;
        if constexpr (std::is_reference_v<A>) {
            value = ptr<Raw>(bits);
            if (!value) trap("null required reference argument");
        } else if constexpr (std::is_pointer_v<A> && std::is_base_of_v<IUnknown, std::remove_cv_t<Pointed>>) {
            if (bits) {
                using T = std::remove_cv_t<Pointed>;
                Proxy& record = proxy(bits);
                T* p = exact_native<T>(record);
                if (!p) {
                    if (FAILED(record.native->QueryInterface(__uuidof(T), reinterpret_cast<void**>(&p)))) trap("wrong COM input type");
                    held.push_back(p);
                }
                value = p;
            }
        } else if constexpr (std::is_pointer_v<A> && std::is_pointer_v<Inner> && std::is_base_of_v<IUnknown, Element>) {
            if (bits) {
                if (count > 4096) trap("COM array too large");
                ptr<uint64_t>(bits, count, !std::is_const_v<Pointed>);
                Element** items = count <= inline_items.size() ? inline_items.data() : (interfaces.resize(count, nullptr), interfaces.data());
                std::fill(items, items + count, nullptr);
                item_count = count;
                if constexpr (std::is_const_v<Pointed>) {
                    for (size_t i = 0; i < count; ++i) {
                        uint64_t p = read64(bits+i*8);
                        if (!p) continue;
                        Proxy& record = proxy(p);
                        if ((items[i] = exact_native<Element>(record))) continue;
                        if (FAILED(record.native->QueryInterface(__uuidof(Element), reinterpret_cast<void**>(&items[i])))) trap("wrong COM array type");
                        if (items[i]) held.push_back(items[i]);
                    }
                }
                value = items;
            }
        } else if constexpr (std::is_pointer_v<A>) {
            if constexpr (std::is_void_v<std::remove_cv_t<Pointed>>) {
                value = bits ? win64_pointer(bits, count, !std::is_const_v<Pointed>) : nullptr;
            } else if constexpr (std::is_same_v<A, const char*>) {
                value = bits ? win64_string_a(bits) : nullptr;
            } else value = ptr<Pointed>(bits, count);
        } else if constexpr (std::is_same_v<A, float>) {
            uint32_t v = index < 4 ? cpu->xmm[index].u32[0] : uint32_t(bits);
            memcpy(&value, &v, 4);
        } else value = static_cast<A>(bits);
    }
    ~Argument() { for (IUnknown* p : held) p->Release(); }
    A get() { if constexpr (std::is_reference_v<A>) return *value; else return value; }
    void commit() {
        if constexpr (std::is_pointer_v<A> && std::is_pointer_v<Inner> && std::is_base_of_v<IUnknown, Element> && !std::is_const_v<Pointed>) {
            if (guest) {
                Element** items = item_count <= inline_items.size() ? inline_items.data() : interfaces.data();
                for (size_t i = 0; i < item_count; ++i) write64(guest+i*8, wrap(items[i]));
            }
        }
    }
};
/* Bounded native D3D descriptor observation only. The existing bridge mutex
 * protects fixed storage. Full tables stop observing; no per-draw hooks.
 */
struct GfxDiagnosticErrors {
    int error=errno;
    fenv_t environment;
    bool saved=fegetenv(&environment)==0;
    ~GfxDiagnosticErrors() { if(saved)fesetenv(&environment);errno=error; }
};
static_assert(sizeof(D3D11_TEXTURE2D_DESC)==44,
    "D3D11 diagnostic descriptor layout");
std::array<D3D11_TEXTURE2D_DESC,64> gfx_textures;
std::array<D3D11_TEXTURE2D_DESC,16> gfx_backbuffers;
std::array<UINT,16> gfx_backbuffer_indices;
std::atomic<unsigned> gfx_texture_count{0},gfx_backbuffer_count{0};
/* Set when the 256 R32_TYPELESS shadow pool is created. c1-98 proved the
 * 4096 atlas is gone and the device is still lost on the next submits, and
 * the old logger never armed because it waited for a 4096 depth. */
std::atomic<int> prey_big_depth{0};
std::atomic<int> prey_shader_gs{0}, prey_shader_hs{0}, prey_shader_ds{0}, prey_shader_cs{0};
/* c1-100 skipped this 25672-byte compute (348x158) and the device was still
 * lost on the world draws. The skip stays; it is not the remaining killer. */
std::atomic<int> prey_bad_compute{0};
thread_local int prey_skip_dispatch_now = 0;
/* c1-101: the 5760-index mesh is drawn only into the 16-layer full-res R8
 * (format 61). The scene itself is the FP16 pass. Skip the R8 draws. */
std::atomic<uintptr_t> prey_r8_resource{0};
thread_local int prey_r8_bound = 0;
std::atomic<int> prey_r8_skips{0};
/* c1-107 skipped only the 20679-index draw and frame 2 still lost the
 * device. c1-108 also stripped the full-res R11G11B10 storage image and
 * the same frame-2 color work (max 9465 and 1380 indices) still lost it.
 * Skip every real indexed mesh into that FP16 target. Quads stay.
 * This is a confirmation, not the shipped image. */
thread_local int prey_fp16_bound = 0;
std::atomic<int> prey_fp16_skips{0};
/* c1-109 skipped every indexed FP16 mesh and the device was still lost.
 * Frame 1 of that boot did not draw the 512 RGBA target. Frame 2 did:
 * 46 draws, 4165 vertices, max 540 indices. */
thread_local int prey_rgba512_bound = 0;
std::atomic<int> prey_rgba512_skips{0};
thread_local uint64_t prey_bound_ps = 0;
struct PreyPsRec { std::atomic<uint64_t> shader{0}; std::atomic<uint64_t> hash{0}; std::atomic<uint32_t> bytes{0}; };
PreyPsRec prey_ps_tab[4096];
void prey_ps_store(uint64_t shader, uint64_t hash, uint32_t bytes) {
    if (!shader) return;
    size_t i = size_t(shader >> 4) & 4095u;
    for (int n = 0; n < 16; ++n) {
        auto& rec = prey_ps_tab[(i + n) & 4095u];
        uint64_t expected = 0;
        if (rec.shader.compare_exchange_strong(expected, shader, std::memory_order_acq_rel)) {
            rec.hash.store(hash, std::memory_order_release);
            rec.bytes.store(bytes, std::memory_order_release);
            return;
        }
        if (expected == shader) return;
    }
}
uint64_t prey_ps_hash(uint64_t shader, uint32_t* bytes_out) {
    if (bytes_out) *bytes_out = 0;
    if (!shader) return 0;
    size_t i = size_t(shader >> 4) & 4095u;
    for (int n = 0; n < 16; ++n) {
        auto& rec = prey_ps_tab[(i + n) & 4095u];
        if (rec.shader.load(std::memory_order_acquire) == shader) {
            if (bytes_out) *bytes_out = rec.bytes.load(std::memory_order_acquire);
            return rec.hash.load(std::memory_order_acquire);
        }
    }
    return 0;
}
/* Vertex shaders get the same name table, so a GPU-sync line can name both stages. */
thread_local uint64_t prey_bound_vs = 0;
PreyPsRec prey_vs_tab[4096];
void prey_vs_store(uint64_t shader, uint64_t hash, uint32_t bytes) {
    if (!shader) return;
    size_t i = size_t(shader >> 4) & 4095u;
    for (int n = 0; n < 16; ++n) {
        auto& rec = prey_vs_tab[(i + n) & 4095u];
        uint64_t expected = 0;
        if (rec.shader.compare_exchange_strong(expected, shader, std::memory_order_acq_rel)) {
            rec.hash.store(hash, std::memory_order_release);
            rec.bytes.store(bytes, std::memory_order_release);
            return;
        }
        if (expected == shader) return;
    }
}
uint64_t prey_vs_hash(uint64_t shader, uint32_t* bytes_out) {
    if (bytes_out) *bytes_out = 0;
    if (!shader) return 0;
    size_t i = size_t(shader >> 4) & 4095u;
    for (int n = 0; n < 16; ++n) {
        auto& rec = prey_vs_tab[(i + n) & 4095u];
        if (rec.shader.load(std::memory_order_acquire) == shader) {
            if (bytes_out) *bytes_out = rec.bytes.load(std::memory_order_acquire);
            return rec.hash.load(std::memory_order_acquire);
        }
    }
    return 0;
}
/* debug.prey.fp16mode picks what happens to indexed draws into the full-res HDR target:
 * 0 = the game's own draws and pixel shaders, 1 = constant-color pixel shader on every
 * such draw (gate98), 2 (default) = that shader plus no submit at 1000+ indices (gate99). */
/* The workarounds of the Qualcomm driver hunt (c1-102..c1-130: HDR UAV strip and FP16 remap, the
 * R8 layer skip, the compute skip after the 25672-byte shader, the FP16 pass variants) hid the
 * driver's GPU hang in the multithreaded command lists; Turnip does not hang (memory
 * prey-device-loss-invariant).  On Turnip they only remove content: the compute skip dropped the
 * full-screen tiled lighting (348x158 groups) and left the level black (c1-133..135).  They stay
 * on for the system-driver renderer "dxvk"; debug.prey.qcomfix=0/1 overrides. */
extern "C" const char* prey_renderer(void);
bool prey_qcom_workarounds() {
    static const bool on=[]{
        char value[PROP_VALUE_MAX]={0};
        bool result;
        if(__system_property_get("debug.prey.qcomfix",value)>0&&value[0]) result=value[0]=='1';
        else { const char* renderer=prey_renderer(); result=renderer&&!strcmp(renderer,"dxvk"); }
        fprintf(stderr,"PREY_QCOM_WORKAROUNDS on=%d\n",int(result));
        return result;
    }();
    return on;
}
/* The per-call bookkeeping of that hunt (prey_hot_note on every context call; draw_stats with
 * GetResource/GetDesc on every target change once the level is armed) ran on the render thread,
 * which c1-147 measured as the limit (~95% of a core).  It runs with the workarounds or with
 * debug.prey.diag=1 (the run scripts' world-frame lines need it). */
bool prey_diag() {
    static const bool on=[]{
        char value[PROP_VALUE_MAX]={0};
        bool forced=__system_property_get("debug.prey.diag",value)>0&&value[0]=='1';
        return forced||prey_qcom_workarounds();
    }();
    return on;
}
int prey_fp16_mode() {
    static const int mode=[]{char value[PROP_VALUE_MAX]={0};
        if(__system_property_get("debug.prey.fp16mode",value)>0&&value[0]>='0'&&value[0]<='2')return value[0]-'0';
        return 2;}();
    return mode;
}
/* debug.prey.gpusync (diagnostic, off by default): during the first eight world frames the
 * immediate context waits for the GPU (event query + Flush, 3 s limit) at every render-target
 * change (1) or after every draw as well (2). A GPU hang then names its pass and draw instead
 * of surfacing as VK_ERROR_DEVICE_LOST several frames later. */
int prey_gpu_sync_mode() {
    static const int mode=[]{char value[PROP_VALUE_MAX]={0};
        if(__system_property_get("debug.prey.gpusync",value)>0&&(value[0]=='1'||value[0]=='2'))return value[0]-'0';
        return 0;}();
    return mode;
}
void gfx_log_texture(const char* source,unsigned sequence,UINT index,const D3D11_TEXTURE2D_DESC& d) {
    fprintf(stderr,"BRIDGE_GFX_TEXTURE source=%s sequence=%u index=%u width=%u height=%u mips=%u layers=%u format=0x%08x samples=%u sample_quality=%u usage=%u bind=0x%08x cpu_access=0x%08x misc=0x%08x\n",
        source,sequence,index,d.Width,d.Height,d.MipLevels,d.ArraySize,unsigned(d.Format),
        d.SampleDesc.Count,d.SampleDesc.Quality,unsigned(d.Usage),d.BindFlags,d.CPUAccessFlags,d.MiscFlags);
}
void gfx_observe_created_texture(ID3D11Texture2D* texture) {
    if(!texture || gfx_texture_count.load(std::memory_order_relaxed)>=gfx_textures.size())return;
    GfxDiagnosticErrors errors;
    D3D11_TEXTURE2D_DESC d={};texture->GetDesc(&d);
    if(!(d.BindFlags&(D3D11_BIND_RENDER_TARGET|D3D11_BIND_DEPTH_STENCIL)))return;
    std::lock_guard lock(mutex);
    unsigned n=gfx_texture_count.load(std::memory_order_relaxed);
    for(unsigned i=0;i<n;++i)if(!memcmp(&gfx_textures[i],&d,sizeof(d)))return;
    if(n==gfx_textures.size())return;
    gfx_textures[n]=d;gfx_texture_count.store(n+1,std::memory_order_relaxed);
    gfx_log_texture("CreateTexture2D",n+1,0,d);
    if(n+1==gfx_textures.size())fprintf(stderr,"BRIDGE_GFX_LIMIT source=CreateTexture2D cap=64\n");
}
void gfx_observe_backbuffer(IUnknown* object,UINT index) {
    if(!object || gfx_backbuffer_count.load(std::memory_order_relaxed)>=gfx_backbuffers.size())return;
    GfxDiagnosticErrors errors;
    ID3D11Texture2D* texture=nullptr;
    HRESULT hr=object->QueryInterface(__uuidof(ID3D11Texture2D),reinterpret_cast<void**>(&texture));
    if(FAILED(hr)||!texture)return;
    D3D11_TEXTURE2D_DESC d={};texture->GetDesc(&d);texture->Release();
    std::lock_guard lock(mutex);
    unsigned n=gfx_backbuffer_count.load(std::memory_order_relaxed);
    for(unsigned i=0;i<n;++i)if(gfx_backbuffer_indices[i]==index&&!memcmp(&gfx_backbuffers[i],&d,sizeof(d)))return;
    if(n==gfx_backbuffers.size())return;
    gfx_backbuffers[n]=d;gfx_backbuffer_indices[n]=index;gfx_backbuffer_count.store(n+1,std::memory_order_relaxed);
    gfx_log_texture("GetBuffer",n+1,index,d);
    if(n+1==gfx_backbuffers.size())fprintf(stderr,"BRIDGE_GFX_LIMIT source=GetBuffer cap=16\n");
}

template<class T, class R, class... A, size_t... I>
void invoke_impl(CPU* cpu, T* object, R (T::*method)(A...), const Counts& n, std::index_sequence<I...>) {
    std::tuple<Argument<A>...> arguments{Argument<A>(cpu, I+1, n[I+1])...};
    if constexpr (std::is_void_v<R>) (object->*method)(std::get<I>(arguments).get()...);
    else {
        R result = (object->*method)(std::get<I>(arguments).get()...);
        if constexpr (std::is_same_v<R, float>) cpu->xmm[0].f32[0] = result;
        else if constexpr (sizeof(R) <= 4) cpu->rax = uint32_t(result);
        else cpu->rax = uint64_t(result);
        if constexpr (std::is_same_v<decltype(method),decltype(&ID3D11Device::CreateTexture2D)>) {
            if(method==&ID3D11Device::CreateTexture2D && SUCCEEDED(result)) {
                auto output=std::get<2>(arguments).get();
                if(output)gfx_observe_created_texture(*output);
            }
        }
    }
    (std::get<I>(arguments).commit(), ...);
}
template<class T, class R, class... A>
void invoke(CPU* cpu, R (T::*method)(A...), Counts n = counts()) {
    Native<T> object(arg(cpu, 0));
    if (!object.p) trap("null method this pointer");
    invoke_impl(cpu, object.p, method, n, std::index_sequence_for<A...>());
}
IUnknown* identity_of(uint64_t guest) { std::lock_guard lock(mutex); return proxy(guest).identity; }
void unknown(CPU* c, unsigned slot) {
    IUnknown* release_object=nullptr;
    {
        std::lock_guard lock(mutex);
        Proxy& p=proxy(arg(c,0));
        if (slot==0) {
            const IID& iid=ref<const IID>(arg(c,1)); write64(arg(c,2),0);
            IUnknown* result=nullptr;
            HRESULT hr=p.native->QueryInterface(iid,reinterpret_cast<void**>(&result));
            if (SUCCEEDED(hr) && result) {
                Kind kind=kind_for_iid(iid);
                if (kind==Kind::Count) {
                    result->Release();
                    log_unwrapped_iid("enointerface", p.kind, iid);
                    hr=E_NOINTERFACE;
                } else {
                    if (kind==Kind::ID3D11Multithread || kind==Kind::ID3DUserDefinedAnnotation)
                        log_unwrapped_iid("wrap", p.kind, iid);
                    write64(arg(c,2),wrap(result,kind));
                }
            }
            c->rax=uint32_t(hr);
        } else if (slot==1) {
            c->rax=p.native->AddRef(); ++p.refs; ++identities[p.identity].refs;
        } else {
            auto identity=p.identity;
            if (identities[identity].refs==1 && identity_has_mapping(identity))
                trap("final guest Release while native resource is still mapped",p.kind,slot);
            release_object=p.native; --p.refs;
            auto& owner=identities[identity];
            --owner.refs;
        }
    }
    // Final native Release may destroy a device or wait for its GPU work.
    // Guest metadata is already detached; no registry lock spans this call.
    if (release_object) c->rax=release_object->Release();
}
std::string guid_key(const GUID& guid) { return std::string(reinterpret_cast<const char*>(&guid), sizeof(guid)); }
template<class T> void private_data(CPU* c, unsigned operation) {
    Native<T> object(arg(c,0));
    const GUID& guid=ref<const GUID>(arg(c,1));
    if (guid==LIFETIME_KEY) trap("reserved native COM lifetime metadata");
    IUnknown* identity=identity_of(arg(c,0));
    std::string key=guid_key(guid);
    std::shared_ptr<std::recursive_mutex> private_mutex;
    { std::lock_guard lock(mutex); private_mutex=identities.at(identity).private_mutex; }
    // Serialize representation metadata with the matching native private-data
    // operation, without blocking unrelated objects or GPU Map/Draw calls.
    std::lock_guard private_lock(*private_mutex);
    if (operation==1 || operation==2) {
        if (operation==1) invoke(c,&T::SetPrivateData,counts({{3,uint32_t(arg(c,2))}}));
        else invoke(c,&T::SetPrivateDataInterface);
        if (SUCCEEDED(HRESULT(c->rax))) {
            std::lock_guard lock(mutex);
            identities.at(identity).private_types[key]=operation==2;
        }
    } else {
        UINT* size=ptr<UINT>(arg(c,2));
        if (!size) trap("GetPrivateData null size");
        bool found=false,is_interface=false;
        {
            std::lock_guard lock(mutex);
            const auto& known=identities.at(identity).private_types;
            auto it=known.find(key); found=it!=known.end();
            if (found) is_interface=it->second;
        }
        if (found && is_interface) {
            IUnknown* value=nullptr; UINT native_size=sizeof(value);
            void* output=arg(c,3)?win64_pointer(arg(c,3),*size,1):nullptr;
            if (!output || *size<8) c->rax=uint32_t(object->GetPrivateData(guid,size,nullptr));
            else {
                HRESULT hr=object->GetPrivateData(guid,&native_size,&value); *size=native_size;
                if (SUCCEEDED(hr)) write64(arg(c,3),wrap(value,Kind::IUnknown));
                c->rax=uint32_t(hr);
            }
        } else if (!found) {
            UINT native_size=0; HRESULT hr=object->GetPrivateData(guid,&native_size,nullptr);
            if (hr==DXGI_ERROR_NOT_FOUND) { *size=native_size; c->rax=uint32_t(hr); }
            else trap("untracked native private data representation");
        } else invoke(c,&T::GetPrivateData,counts({{3,*size}}));
    }
}

struct Extent { size_t row_bytes, rows, depth; unsigned width=0,height=0,block=1,block_bytes=1; };
Extent extent(DXGI_FORMAT format, unsigned width, unsigned height, unsigned depth) {
    unsigned f = unsigned(format), bytes = 0, block = 1;
    if (f-FP_ASTC4_DXGI_TYPELESS<3) { block=4;bytes=16; }
    else if (f-FP_ASTC6_DXGI_TYPELESS<3) { block=6;bytes=16; }
    else if (f >= 1 && f <= 4) bytes = 16;
    else if (f >= 5 && f <= 8) bytes = 12;
    else if (f >= 9 && f <= 22) bytes = 8;
    else if ((f >= 23 && f <= 47) || f == 67 || (f >= 87 && f <= 93)) bytes = 4;
    else if (f >= 48 && f <= 59) bytes = 2;
    else if (f >= 60 && f <= 65) bytes = 1;
    else if (f==85 || f==86) bytes=2;
    else if (f >= 70 && f <= 99) {
        block = 4; bytes = (f <= 72 || (f >= 79 && f <= 81)) ? 8 : 16;
        if ((f >= 85 && f <= 93)) trap("unhandled packed pixel format");
    } else trap("unhandled texture upload/map format");
    return {multiply((size_t(width) + block-1)/block, bytes), (size_t(height) + block-1)/block, depth, width,height,block,bytes};
}
Extent resource_extent(uint64_t guest, unsigned subresource) {
    Native<ID3D11Resource> resource(guest);
    D3D11_RESOURCE_DIMENSION dimension; resource->GetType(&dimension);
    unsigned mip = 0;
    if (dimension == D3D11_RESOURCE_DIMENSION_BUFFER) {
        Native<ID3D11Buffer> p(guest);
        if (!p.p || subresource) trap("invalid buffer/subresource");
        D3D11_BUFFER_DESC d; p->GetDesc(&d); return {d.ByteWidth, 1, 1,d.ByteWidth,1,1,1};
    }
    if (dimension == D3D11_RESOURCE_DIMENSION_TEXTURE2D) {
        Native<ID3D11Texture2D> p(guest);
        if (!p.p) trap("texture2D query failed");
        D3D11_TEXTURE2D_DESC d; p->GetDesc(&d);
        if (!d.MipLevels || subresource >= uint64_t(d.MipLevels)*d.ArraySize) trap("texture2D subresource out of range");
        mip = subresource%d.MipLevels;
        return extent(d.Format, std::max(1u, d.Width>>mip), std::max(1u, d.Height>>mip), 1);
    }
    if (dimension == D3D11_RESOURCE_DIMENSION_TEXTURE1D) {
        Native<ID3D11Texture1D> p(guest);
        if (!p.p) trap("texture1D query failed");
        D3D11_TEXTURE1D_DESC d; p->GetDesc(&d);
        if (!d.MipLevels || subresource >= uint64_t(d.MipLevels)*d.ArraySize) trap("texture1D subresource out of range");
        mip = subresource%d.MipLevels;
        return extent(d.Format, std::max(1u,d.Width>>mip), 1, 1);
    }
    if (dimension == D3D11_RESOURCE_DIMENSION_TEXTURE3D) {
        Native<ID3D11Texture3D> p(guest);
        if (!p.p) trap("texture3D query failed");
        D3D11_TEXTURE3D_DESC d; p->GetDesc(&d);
        if (subresource >= d.MipLevels) trap("texture3D subresource out of range");
        return extent(d.Format, std::max(1u,d.Width>>subresource), std::max(1u,d.Height>>subresource), std::max(1u,d.Depth>>subresource));
    }
    trap("unknown resource dimension");
}
size_t pitched_bytes(Extent e, size_t row_pitch, size_t slice_pitch) {
    if (!e.rows || !e.depth || row_pitch < e.row_bytes) trap("invalid resource pitch");
    size_t plane = multiply(row_pitch, e.rows-1);
    if (plane>SIZE_MAX-e.row_bytes) trap("resource plane overflow");
    plane += e.row_bytes;
    if (e.depth > 1 && slice_pitch < plane) trap("invalid resource slice pitch");
    size_t result = multiply(slice_pitch, e.depth-1);
    if (result > SIZE_MAX-plane) trap("resource size overflow");
    return result + plane;
}
void validate_initial_data(const D3D11_SUBRESOURCE_DATA* data, size_t count, const std::vector<Extent>& extents) {
    if (!data) return;
    for (size_t i = 0; i < count; ++i) {
        Extent e = extents.at(i);
        size_t row = e.rows == 1 ? e.row_bytes : data[i].SysMemPitch;
        win64_pointer(reinterpret_cast<uintptr_t>(data[i].pSysMem), pitched_bytes(e, row, data[i].SysMemSlicePitch), 0);
    }
}
unsigned full_mips(unsigned width, unsigned height = 1, unsigned depth = 1) {
    unsigned n = std::max(width, std::max(height,depth)), result = 0;
    while (n) { ++result; n >>= 1; }
    return result;
}
void validate_texture_data(CPU* c, unsigned dimension) {
    if (!arg(c,2)) return;
    unsigned levels, layers = 1, width, height = 1, depth = 1; DXGI_FORMAT format;
    if (dimension == 1) { auto& d = ref<const D3D11_TEXTURE1D_DESC>(arg(c,1)); levels=d.MipLevels; layers=d.ArraySize; width=d.Width; format=d.Format; }
    else if (dimension == 2) { auto& d = ref<const D3D11_TEXTURE2D_DESC>(arg(c,1)); levels=d.MipLevels; layers=d.ArraySize; width=d.Width; height=d.Height; format=d.Format; }
    else { auto& d = ref<const D3D11_TEXTURE3D_DESC>(arg(c,1)); levels=d.MipLevels; width=d.Width; height=d.Height; depth=d.Depth; format=d.Format; }
    if (!width || !height || !depth || !layers) trap("invalid texture dimensions");
    unsigned maximum = full_mips(width,height,depth);
    if (!levels) levels = maximum;
    if (levels > maximum || layers > 2048) trap("invalid texture mip/array count");
    size_t count = multiply(levels,layers);
    auto* data = ptr<const D3D11_SUBRESOURCE_DATA>(arg(c,2),count);
    std::vector<Extent> extents;
    for (unsigned layer=0; layer<layers; ++layer) for (unsigned mip=0; mip<levels; ++mip)
        extents.push_back(extent(format,std::max(1u,width>>mip),std::max(1u,height>>mip),std::max(1u,depth>>mip)));
    validate_initial_data(data,count,extents);
}
struct Mapping { IUnknown* identity; unsigned subresource; uint64_t pointer; };
std::vector<Mapping> mappings;
/* Tiny staging readbacks (the 1x1 auto-exposure luminance) are copied and
 * mapped for READ in the same frame, which drains the GPU mid-frame. Copies go
 * round-robin into private staging textures and Map returns the copy issued
 * two frames earlier, which the GPU has normally finished. The first copies
 * keep the exact wait. */
constexpr unsigned READBACK_RING = 3;
struct Readback {
    ID3D11Texture2D* ring[READBACK_RING] = {};
    D3D11_TEXTURE2D_DESC desc = {};
    unsigned next = 0, issued = 0;
    int mapped = -1;
};
std::unordered_map<IUnknown*, Readback> readbacks;
std::atomic<int> readbacks_mapped{0};
bool tiny_readback(ID3D11Resource* resource, D3D11_TEXTURE2D_DESC* out) {
    D3D11_RESOURCE_DIMENSION dim; resource->GetType(&dim);
    if (dim != D3D11_RESOURCE_DIMENSION_TEXTURE2D) return false;
    ID3D11Texture2D* texture = nullptr;
    if (FAILED(resource->QueryInterface(__uuidof(ID3D11Texture2D), reinterpret_cast<void**>(&texture))) || !texture) return false;
    D3D11_TEXTURE2D_DESC d = {}; texture->GetDesc(&d); texture->Release();
    if (out) *out = d;
    return d.Usage == D3D11_USAGE_STAGING && (d.CPUAccessFlags & D3D11_CPU_ACCESS_READ) && d.Width * d.Height <= 16
        && d.MipLevels == 1 && d.ArraySize == 1 && d.SampleDesc.Count == 1;
}
bool readback_copy(CPU* c) {
    Native<ID3D11DeviceContext> context(arg(c,0));
    Native<ID3D11Resource> dst(arg(c,1)), src(arg(c,2));
    D3D11_TEXTURE2D_DESC d;
    if (!context.p || !dst.p || !src.p || !tiny_readback(dst.p, &d)) return false;
    Readback* r;
    { std::lock_guard lock(mutex); r = &readbacks[proxy(arg(c,1)).identity]; }
    if (r->ring[0] && memcmp(&r->desc, &d, sizeof(d))) {
        if (r->mapped >= 0) return false;
        for (auto& slot : r->ring) { slot->Release(); slot = nullptr; }
        r->next = r->issued = 0;
    }
    if (!r->ring[0]) {
        r->desc = d;
        ID3D11Device* device = nullptr; context->GetDevice(&device);
        if (!device) return false;
        for (auto& slot : r->ring)
            if (FAILED(device->CreateTexture2D(&d, nullptr, &slot))) { device->Release(); trap("readback ring allocation"); }
        device->Release();
    }
    context->CopyResource(r->ring[r->next], src.p);
    r->next = (r->next + 1) % READBACK_RING; ++r->issued;
    return true;
}
bool readback_map(CPU* c) {
    if (uint32_t(arg(c,3)) != D3D11_MAP_READ) return false;
    Readback* r;
    { std::lock_guard lock(mutex); auto it = readbacks.find(proxy(arg(c,1)).identity); if (it == readbacks.end()) return false; r = &it->second; }
    if (!r->issued || r->mapped >= 0 || arg(c,2)) return false;
    Native<ID3D11DeviceContext> context(arg(c,0));
    unsigned index = r->issued >= READBACK_RING ? r->next : (r->next + READBACK_RING - 1) % READBACK_RING;
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    HRESULT hr = context->Map(r->ring[index], 0, D3D11_MAP_READ, uint32_t(arg(c,4)), &mapped);
    c->rax = uint32_t(hr);
    if (SUCCEEDED(hr)) { r->mapped = int(index); ++readbacks_mapped; ref<D3D11_MAPPED_SUBRESOURCE>(arg(c,5)) = mapped; }
    return true;
}
bool readback_unmap(CPU* c) {
    if (!readbacks_mapped.load(std::memory_order_relaxed)) return false;
    Readback* r;
    { std::lock_guard lock(mutex); auto it = readbacks.find(proxy(arg(c,1)).identity); if (it == readbacks.end() || it->second.mapped < 0) return false; r = &it->second; }
    Native<ID3D11DeviceContext> context(arg(c,0));
    context->Unmap(r->ring[r->mapped], 0); r->mapped = -1; --readbacks_mapped;
    return true;
}
namespace geometry { void mapped(IUnknown* identity,const void* data); }   /* mobile_geometry.inc */
void map_resource(CPU* c) {
    if (readback_map(c)) return;
    Native<ID3D11Resource> resource(arg(c,1));
    if (!resource.p) trap("Map null resource");
    invoke(c,&ID3D11DeviceContext::Map);
    if (SUCCEEDED(HRESULT(c->rax))) {
        auto& result = ref<D3D11_MAPPED_SUBRESOURCE>(arg(c,5));
        if (!result.pData) trap("Map succeeded without data");
        Proxy& record=proxy(arg(c,1));
        unsigned subresource=unsigned(arg(c,2));
        /* A buffer has one row of ByteWidth bytes: nothing to check about its pitches.  This is
         * the path of every per-draw constant and vertex upload. */
        /* Model detail: a staging buffer or dynamic ring mapped for writing holds the next upload
         * into a CryEngine pool (geometry::mapped ignores the buffers it does not know). */
        if(record.kind==Kind::ID3D11Buffer && !subresource && uint32_t(arg(c,3))!=D3D11_MAP_READ)
            geometry::mapped(record.identity,result.pData);
        if(record.kind==Kind::ID3D11Buffer && !subresource && record.buffer_maps->add())return;
        Extent e = resource_extent(arg(c,1),unsigned(arg(c,2)));
        size_t row = e.rows==1 ? e.row_bytes : result.RowPitch;
        size_t bytes = pitched_bytes(e,row,result.DepthPitch);
        uint64_t address = reinterpret_cast<uintptr_t>(result.pData);
        (void)bytes;
        std::lock_guard lock(mutex);
        mappings.push_back({record.identity,subresource,address});
    }
}
void unmap_resource(CPU* c) {
    if (readback_unmap(c)) return;
    Native<ID3D11Resource> resource(arg(c,1));
    Proxy& record=proxy(arg(c,1));
    unsigned subresource=unsigned(arg(c,2));
    bool found=!subresource && record.buffer_maps->remove();
    if(!found) {
        std::lock_guard lock(mutex);
        IUnknown* identity=record.identity;
        for (auto it=mappings.begin();it!=mappings.end();++it) if (it->identity==identity && it->subresource==subresource) {
            mappings.erase(it); found=true; break;
        }
    }
    if (!found) trap("Unmap without a successful tracked Map");
    invoke(c,&ID3D11DeviceContext::Unmap);
}
void update_resource(CPU* c) {
    Native<ID3D11Resource> resource(arg(c,1));
    if (!resource.p) trap("UpdateSubresource null resource");
    Extent e = resource_extent(arg(c,1),unsigned(arg(c,2)));
    if (arg(c,3)) {
        const auto& box=ref<const D3D11_BOX>(arg(c,3));
        if (box.left>e.width || box.right>e.width || box.top>e.height || box.bottom>e.height || box.front>e.depth || box.back>e.depth)
            trap("UpdateSubresource box outside resource");
        if (box.left>=box.right || box.top>=box.bottom || box.front>=box.back) {
            invoke(c,&ID3D11DeviceContext::UpdateSubresource,counts({{4,0}})); return;
        }
        if (box.left%e.block || box.top%e.block || (box.right%e.block && box.right!=e.width) || (box.bottom%e.block && box.bottom!=e.height))
            trap("UpdateSubresource compressed box alignment");
        e.row_bytes=multiply((box.right-box.left+e.block-1)/e.block,e.block_bytes);
        e.rows=(box.bottom-box.top+e.block-1)/e.block; e.depth=box.back-box.front;
    }
    // Win64 UINT stack arguments leave their upper slot bytes unspecified.
    size_t row = e.rows==1 ? e.row_bytes : uint32_t(arg(c,5));
    size_t bytes = pitched_bytes(e,row,uint32_t(arg(c,6)));
    invoke(c,&ID3D11DeviceContext::UpdateSubresource,counts({{4,bytes}}));
}
unsigned context_slot(const char* name) {
    unsigned k=unsigned(Kind::ID3D11DeviceContext);
    for(unsigned i=0;i<slot_counts[k];++i)if(!strcmp(slot_names[k][i],name))return i;
    trap("unknown ID3D11DeviceContext method name");
}
#include "mobile_geometry.inc"
/* Measurement only (debug.fp.degenerate=N, picture is wrong on purpose): in every static 16-bit
 * index buffer of 1000 triangles or more only one triangle in N keeps its indices, the others
 * become degenerate (a,a,a).  Together with debug.fp.knockout this separates the cost a tile-based
 * GPU pays for shading vertices from the cost of walking primitives that are rejected at once. */
unsigned buffer_degenerate() {
    static const unsigned keep=[]{char value[PROP_VALUE_MAX]={0};
        return __system_property_get("debug.fp.degenerate",value)>0?unsigned(strtoul(value,nullptr,0)):0u;}();
    return keep;
}
bool buffer_experiment(CPU* c,const D3D11_BUFFER_DESC* desc,const D3D11_SUBRESOURCE_DATA* data) {
    unsigned keep=buffer_degenerate();
    if(keep<2||!(desc->BindFlags&D3D11_BIND_INDEX_BUFFER)||desc->Usage==D3D11_USAGE_DYNAMIC||desc->ByteWidth<6000||desc->ByteWidth%2)return false;
    uint16_t* indices=static_cast<uint16_t*>(win64_pointer(reinterpret_cast<uintptr_t>(data->pSysMem),desc->ByteWidth,1));
    size_t triangles=desc->ByteWidth/6;
    std::vector<uint16_t> saved(indices,indices+triangles*3);
    for(size_t t=0;t<triangles;++t)if(t%keep){indices[t*3+1]=indices[t*3];indices[t*3+2]=indices[t*3];}
    invoke(c,&ID3D11Device::CreateBuffer);
    memcpy(indices,saved.data(),saved.size()*2);
    return true;
}
void create_resource(CPU* c, unsigned slot) {
    switch (slot) {
    case 3: {
        auto* desc = ptr<const D3D11_BUFFER_DESC>(arg(c,1));
        auto* data = ptr<const D3D11_SUBRESOURCE_DATA>(arg(c,2));
        if (data) {
            if (!desc || !desc->ByteWidth) trap("invalid buffer upload description");
            win64_pointer(reinterpret_cast<uintptr_t>(data->pSysMem),desc->ByteWidth,0);
        }
        if (data && buffer_experiment(c,desc,data)) break;
        geometry::BufferCreation creation(desc,data);
        invoke(c,&ID3D11Device::CreateBuffer);
        creation.created(c,desc,data); break;
    }
    case 4: validate_texture_data(c,1); invoke(c,&ID3D11Device::CreateTexture1D); break;
    case 5: {
        validate_texture_data(c,2);
        if (const auto* desc = ptr<const D3D11_TEXTURE2D_DESC>(arg(c,1))) {
            bool depth = (desc->BindFlags & D3D11_BIND_DEPTH_STENCIL) != 0;
            bool big = desc->Width >= 4096 || desc->Height >= 4096
                || (depth && desc->Width >= 1024 && desc->Height >= 1024);
            if (big) {
                static std::atomic<int> logged{0};
                int n = logged.fetch_add(1, std::memory_order_relaxed);
                if (n < 8)
                    fprintf(stderr, "PREY_BIGTEX width=%u height=%u format=0x%08x bind=0x%08x ret=0x%llx\n",
                        desc->Width, desc->Height, unsigned(desc->Format), desc->BindFlags,
                        (unsigned long long)rd64(c->rsp));
            }
            /* 256 square R32_TYPELESS is the shadow pool created as the level
             * becomes drawable. Startup 256 textures are RGBA, not this format. */
            if (depth && desc->Width == 256 && desc->Height == 256
                && unsigned(desc->Format) == 0x27) {
                int prev = prey_big_depth.exchange(1, std::memory_order_acq_rel);
                if (!prev)
                    fprintf(stderr, "PREY_ARM depth=256x256 format=0x27 gs=%d hs=%d ds=%d cs=%d ret=0x%llx\n",
                        prey_shader_gs.load(std::memory_order_relaxed),
                        prey_shader_hs.load(std::memory_order_relaxed),
                        prey_shader_ds.load(std::memory_order_relaxed),
                        prey_shader_cs.load(std::memory_order_relaxed),
                        (unsigned long long)rd64(c->rsp));
            }
            /* c1-102 lost the device on this full-res FP16 target while it was
             * also a UAV. c1-103 drew frame 1 into the color-only image and
             * then stalled because the UAV view was rejected. Keep the image
             * color-only; prey_create_uav supplies a separate storage view. */
            auto* writable = const_cast<D3D11_TEXTURE2D_DESC*>(desc);
            UINT saved_bind = writable->BindFlags;
            /* Format 10 is FP16. Format 26 is R11G11B10. Both are full-res
             * color targets that were also storage images. c1-107 skipped the
             * 20679-index FP16 draw and the device was still lost. */
            unsigned fmt = unsigned(writable->Format);
            bool strip = prey_qcom_workarounds() && (fmt==10 || fmt==26) && writable->Width>=2000 && writable->Height>=700
                && writable->ArraySize<=1
                && (saved_bind & D3D11_BIND_UNORDERED_ACCESS)
                && (saved_bind & D3D11_BIND_RENDER_TARGET);
            if (strip) {
                writable->BindFlags = saved_bind & ~UINT(D3D11_BIND_UNORDERED_ACCESS);
                fprintf(stderr, "PREY_HDR_STRIP width=%u height=%u format=0x%x bind=0x%x ret=0x%llx\n",
                    writable->Width, writable->Height, unsigned(writable->Format), writable->BindFlags,
                    (unsigned long long)rd64(c->rsp));
            }
            /* c1-114 still lost the device on indexed draws under 1000 indices
             * into this FP16 target. Create that target as R11G11B10. The
             * guest descriptor is restored; views of format 10 are rewritten. */
            DXGI_FORMAT saved_fmt = writable->Format;
            bool remap = prey_qcom_workarounds() && fmt==10 && writable->Width>=2000 && writable->Height>=700
                && writable->ArraySize<=1
                && (saved_bind & D3D11_BIND_RENDER_TARGET);
            if (remap) {
                writable->Format = DXGI_FORMAT_R11G11B10_FLOAT;
                fprintf(stderr, "PREY_FP16_REMAP width=%u height=%u to=26 ret=0x%llx\n",
                    writable->Width, writable->Height, (unsigned long long)rd64(c->rsp));
            }
            invoke(c,&ID3D11Device::CreateTexture2D);
            if (strip) writable->BindFlags = saved_bind;
            if (remap) writable->Format = saved_fmt;
            break;
        }
        invoke(c,&ID3D11Device::CreateTexture2D); break;
    }
    case 6: validate_texture_data(c,3); invoke(c,&ID3D11Device::CreateTexture3D); break;
    case 11: {
        size_t count = uint32_t(arg(c,2));
        auto* desc = ptr<const D3D11_INPUT_ELEMENT_DESC>(arg(c,1),count);
        if (count && !desc) trap("null input layout descriptors");
        for (size_t i=0; i<count; ++i) if (desc[i].SemanticName) win64_string_a(reinterpret_cast<uintptr_t>(desc[i].SemanticName));
        invoke(c,&ID3D11Device::CreateInputLayout,counts({{1,count},{3,arg(c,4)}}));
        geometry::layout_created(c,desc,count); break;
    }
    case 14: {
        size_t count = uint32_t(arg(c,4));
        auto* desc = ptr<const D3D11_SO_DECLARATION_ENTRY>(arg(c,3),count);
        if (count && !desc) trap("null stream output descriptors");
        for (size_t i=0; i<count; ++i) if (desc[i].SemanticName) win64_string_a(reinterpret_cast<uintptr_t>(desc[i].SemanticName));
        invoke(c,&ID3D11Device::CreateGeometryShaderWithStreamOutput,counts({{1,arg(c,2)},{3,count},{5,uint32_t(arg(c,6))}})); break;
    }
    default: trap("unknown resource creation slot");
    }
}
struct GuestAdapterDesc {
    uint16_t description[128]; uint32_t vendor,device,subsystem,revision;
    uint64_t video,system,shared; LUID luid;
};
struct GuestAdapterDesc1 { GuestAdapterDesc base; uint32_t flags; uint32_t padding; };
struct GuestOutputDesc { uint16_t name[32]; RECT coordinates; BOOL attached; DXGI_MODE_ROTATION rotation; uint64_t monitor; };
static_assert(sizeof(GuestAdapterDesc)==304 && sizeof(GuestAdapterDesc1)==312 && sizeof(GuestOutputDesc)==96);
template<size_t N> void utf16(uint16_t (&out)[N], const WCHAR* in) {
    size_t n=0;
    while (*in && n+1<N) {
        uint32_t ch=uint32_t(*in++);
        if (ch<=0xffff) out[n++]=uint16_t(ch);
        else if (ch<=0x10ffff && n+2<N) { ch-=0x10000; out[n++]=uint16_t(0xd800+(ch>>10)); out[n++]=uint16_t(0xdc00+(ch&1023)); }
        else out[n++]=0xfffd;
    }
    out[n]=0;
}
template<class D> void adapter_desc(GuestAdapterDesc& out, const D& in) {
    utf16(out.description,in.Description);
    out.vendor=in.VendorId; out.device=in.DeviceId; out.subsystem=in.SubSysId; out.revision=in.Revision;
    out.video=in.DedicatedVideoMemory; out.system=in.DedicatedSystemMemory; out.shared=in.SharedSystemMemory; out.luid=in.AdapterLuid;
}
struct WindowBinding {uint64_t guest;std::unique_ptr<WindowLease> lease;};
std::unordered_map<IUnknown*, WindowBinding> swapchain_windows;
bool identity_has_mapping(IUnknown* identity) {
    auto owner=identities.find(identity);
    return (owner!=identities.end() && owner->second.buffer_maps.any()) ||
        std::any_of(mappings.begin(),mappings.end(),[&](const Mapping& m){return m.identity==identity;});
}
std::unique_ptr<WindowLease> identity_cleanup(IUnknown* identity) {
    geometry::forget(identity);
    auto it=swapchain_windows.find(identity);
    if(it==swapchain_windows.end())return {};
    auto lease=std::move(it->second.lease);swapchain_windows.erase(it);return lease;
}
/* The native context can retain an object after every guest ref is released.
 * A marker stored on the native object preserves canonical guest addresses
 * until the actual native lifetime ends. It holds no reference back to the
 * object, so it cannot create a resource/device reference cycle. */
class LifetimeMarker final : public IUnknown {
    std::atomic<ULONG> refs{1};
    IUnknown* identity;
public:
    explicit LifetimeMarker(IUnknown* key):identity(key) {}
    HRESULT QueryInterface(REFIID iid,void** result) override {
        if (!result) return E_POINTER;
        *result=nullptr;
        if (!(iid==__uuidof(IUnknown))) return E_NOINTERFACE;
        *result=static_cast<IUnknown*>(this); AddRef(); return S_OK;
    }
    ULONG AddRef() override { return ++refs; }
    ULONG Release() override {
        ULONG remaining=--refs;
        if (!remaining) {
            std::unique_ptr<WindowLease> window_lease;
            {
                std::lock_guard lock(mutex);
                auto it=identities.find(identity);
                if (it!=identities.end()) {
                    if (it->second.refs || identity_has_mapping(identity)) trap("native destruction with live guest COM references/maps");
                    window_lease=identity_cleanup(identity);
                    for (uint64_t p:it->second.proxies) { win64_free(p); proxies.erase(p); }
                    identities.erase(it);
                }
            }
            /* Host callbacks never run under the bridge metadata mutex. */
            window_lease.reset();
            delete this;
        }
        return remaining;
    }
};
void attach_lifetime_marker(IUnknown* object,IUnknown* identity) {
    auto* marker=new LifetimeMarker(identity);
    HRESULT hr=E_NOINTERFACE;
    ID3D11Device* device=nullptr;
    ID3D11DeviceChild* child=nullptr;
    IDXGIObject* dxgi=nullptr;
    if (SUCCEEDED(object->QueryInterface(__uuidof(ID3D11Device),reinterpret_cast<void**>(&device)))) {
        hr=device->SetPrivateDataInterface(LIFETIME_KEY,marker); device->Release();
    } else if (SUCCEEDED(object->QueryInterface(__uuidof(ID3D11DeviceChild),reinterpret_cast<void**>(&child)))) {
        hr=child->SetPrivateDataInterface(LIFETIME_KEY,marker); child->Release();
    } else if (SUCCEEDED(object->QueryInterface(__uuidof(IDXGIObject),reinterpret_cast<void**>(&dxgi)))) {
        hr=dxgi->SetPrivateDataInterface(LIFETIME_KEY,marker); dxgi->Release();
    }
    if (FAILED(hr)) trap("native COM object lacks required lifetime attachment");
    marker->Release();
}
uint64_t associated_window = 0;
void dxgi_description(CPU* c, Kind kind, bool version1 = false) {
    HRESULT hr;
    if (kind==Kind::IDXGIOutput) {
        Native<IDXGIOutput> object(arg(c,0)); DXGI_OUTPUT_DESC desc = {};
        hr=object->GetDesc(&desc);
        if (SUCCEEDED(hr)) { GuestOutputDesc out={}; utf16(out.name,desc.DeviceName); out.coordinates=desc.DesktopCoordinates;
            out.attached=desc.AttachedToDesktop; out.rotation=desc.Rotation; out.monitor=reinterpret_cast<uintptr_t>(desc.Monitor);
            memcpy(win64_pointer(arg(c,1),sizeof(out),1),&out,sizeof(out)); }
    } else if (kind==Kind::IDXGISwapChain || kind==Kind::IDXGISwapChain1) {
        Native<IDXGISwapChain> object(arg(c,0)); DXGI_SWAP_CHAIN_DESC desc = {};
        hr=object->GetDesc(&desc);
        if (SUCCEEDED(hr)) { std::lock_guard lock(mutex); auto it=swapchain_windows.find(proxy(arg(c,0)).identity);
            if(it==swapchain_windows.end())trap("swapchain lacks its guest HWND binding");desc.OutputWindow=reinterpret_cast<HWND>(it->second.guest);
            memcpy(win64_pointer(arg(c,1),sizeof(desc),1),&desc,sizeof(desc)); }
    } else if (version1) {
        Native<IDXGIAdapter1> object(arg(c,0)); DXGI_ADAPTER_DESC1 desc={};
        hr=object->GetDesc1(&desc);
        if (SUCCEEDED(hr)) { GuestAdapterDesc1 out={}; adapter_desc(out.base,desc); out.flags=desc.Flags;
            memcpy(win64_pointer(arg(c,1),sizeof(out),1),&out,sizeof(out)); }
    } else {
        Native<IDXGIAdapter> object(arg(c,0)); DXGI_ADAPTER_DESC desc={};
        hr=object->GetDesc(&desc);
        if (SUCCEEDED(hr)) { GuestAdapterDesc out={}; adapter_desc(out,desc);
            memcpy(win64_pointer(arg(c,1),sizeof(out),1),&out,sizeof(out)); }
    }
    c->rax=uint32_t(hr);
}
/* IDXGIAdapter::EnumOutputs. Output 0 is the one logical monitor published by
 * frostpunk_dxvk_get_display_mode. A later index is DXGI_ERROR_NOT_FOUND and
 * a NULL guest pointer. The native reference is owned by wrap. */
void dxgi_enum_outputs(CPU* c) {
    uint64_t out=arg(c,2);
    if(!out){c->rax=uint32_t(E_INVALIDARG);return;}
    write64(out,0);
    Native<IDXGIAdapter> adapter(arg(c,0));
    if(!adapter.p)trap("null method this pointer");
    IDXGIOutput* output=nullptr;
    HRESULT hr=adapter->EnumOutputs(UINT(arg(c,1)),&output);
    if(SUCCEEDED(hr)&&output)write64(out,wrap(output));
    else if(output)output->Release();
    static int logged;
    if(logged<8){fprintf(stderr,"DXGI_ENUM_OUTPUTS index=%u hr=0x%08x output=%d\n",unsigned(arg(c,1)),unsigned(hr),SUCCEEDED(hr)&&output?1:0);++logged;}
    c->rax=uint32_t(hr);
}
static_assert(sizeof(DXGI_MODE_DESC)==28&&offsetof(DXGI_MODE_DESC,RefreshRate)==8&&offsetof(DXGI_MODE_DESC,Format)==16,"Win64 DXGI_MODE_DESC layout");
void dxgi_mode_list(CPU* c) {
    Native<IDXGIOutput> output(arg(c,0));
    if(!output.p)trap("null method this pointer");
    UINT* count=ptr<UINT>(arg(c,3));
    if(!count){c->rax=uint32_t(DXGI_ERROR_INVALID_CALL);return;}
    DXGI_MODE_DESC* modes=arg(c,4)?ptr<DXGI_MODE_DESC>(arg(c,4)):nullptr;
    HRESULT hr=output->GetDisplayModeList(DXGI_FORMAT(arg(c,1)),UINT(arg(c,2)),count,modes);
    static int logged;
    if(logged<8){fprintf(stderr,"DXGI_MODE_LIST format=0x%x flags=0x%x modes=%u listed=%d hr=0x%08x\n",unsigned(arg(c,1)),unsigned(arg(c,2)),*count,modes?1:0,unsigned(hr));++logged;}
    c->rax=uint32_t(hr);
}
void dxgi_closest_mode(CPU* c) {
    Native<IDXGIOutput> output(arg(c,0));
    if(!output.p)trap("null method this pointer");
    auto* request=ptr<const DXGI_MODE_DESC>(arg(c,1));
    auto* closest=ptr<DXGI_MODE_DESC>(arg(c,2));
    if(!request||!closest){c->rax=uint32_t(DXGI_ERROR_INVALID_CALL);return;}
    Native<IUnknown> device(arg(c,3));
    HRESULT hr=output->FindClosestMatchingMode(request,closest,device.p);
    static int logged;
    if(logged<8){
        unsigned width=SUCCEEDED(hr)?closest->Width:0,height=SUCCEEDED(hr)?closest->Height:0;
        fprintf(stderr,"DXGI_CLOSEST_MODE hr=0x%08x width=%u height=%u\n",unsigned(hr),width,height);++logged;
    }
    c->rax=uint32_t(hr);
}
template<class F> void iid_output(CPU* c, unsigned iid_arg, unsigned out_arg, F function) {
    const IID* iid=ptr<const IID>(arg(c,iid_arg));
    if (!iid) trap("null IID argument");
    write64(arg(c,out_arg),0);
    IUnknown* result=nullptr;
    HRESULT hr=function(*iid,reinterpret_cast<void**>(&result));
    if (SUCCEEDED(hr) && result) {
        Kind kind=kind_for_iid(*iid);
        if (kind==Kind::Count) {
            result->Release();
            log_unwrapped_iid("output_enointerface", Kind::IUnknown, *iid);
            hr=E_NOINTERFACE;
        } else write64(arg(c,out_arg),wrap(result,kind));
    }
    c->rax=uint32_t(hr);
}
void dxgi_parent(CPU* c) {
    Native<IDXGIObject> object(arg(c,0));
    iid_output(c,1,2,[&](REFIID iid,void** p) { return object->GetParent(iid,p); });
}
void dxgi_get_device(CPU* c) {
    Native<IDXGIDeviceSubObject> object(arg(c,0));
    iid_output(c,1,2,[&](REFIID iid,void** p) { return object->GetDevice(iid,p); });
}
void dxgi_get_buffer(CPU* c) {
    Native<IDXGISwapChain> object(arg(c,0));
    iid_output(c,2,3,[&](REFIID iid,void** p) {
        UINT index=unsigned(arg(c,1));HRESULT hr=object->GetBuffer(index,iid,p);
        if(SUCCEEDED(hr)&&*p)gfx_observe_backbuffer(static_cast<IUnknown*>(*p),index);
        return hr;
    });
}
void direct_window_release(void *p){ANativeWindow_release(static_cast<ANativeWindow *>(p));}
std::unique_ptr<WindowLease> resolve_window(uint64_t guest) {
    if(!guest)return {};
    win64_d3d11_window_acquire_fn acquire;
    win64_d3d11_window_release_fn release;
    {std::lock_guard lock(mutex);acquire=acquire_guest_window;release=release_guest_window;}
    uint64_t generation=0;ANativeWindow *native=nullptr;
    if(acquire)native=static_cast<ANativeWindow *>(acquire(guest,&generation));
    else{native=window.load(std::memory_order_acquire);if(native)ANativeWindow_acquire(native);release=direct_window_release;}
    if(!native)return {};
    return std::unique_ptr<WindowLease>(new WindowLease{native,guest,generation,release});
}
bool swapchain_desc(uint64_t address,DXGI_SWAP_CHAIN_DESC &desc,std::unique_ptr<WindowLease> &lease) {
    auto* p=ptr<const DXGI_SWAP_CHAIN_DESC>(address);
    if (!p) trap("null swapchain description");
    desc=*p;lease=resolve_window(reinterpret_cast<uintptr_t>(desc.OutputWindow));
    static int logged;
    if(logged<4){++logged;fprintf(stderr,"PREY_SWAPCHAIN w=%u h=%u format=%u buffers=%u windowed=%d\n",desc.BufferDesc.Width,
        desc.BufferDesc.Height,unsigned(desc.BufferDesc.Format),desc.BufferCount,int(desc.Windowed));}
    if(!lease)return false;
    desc.OutputWindow=lease->native;return true;
}
void dxgi_create_swapchain(CPU* c) {
    Native<IDXGIFactory> factory(arg(c,0)); Native<IUnknown> device(arg(c,1));
    write64(arg(c,3),0);
    DXGI_SWAP_CHAIN_DESC desc={};std::unique_ptr<WindowLease> lease;
    if(!swapchain_desc(arg(c,2),desc,lease)){c->rax=uint32_t(DXGI_ERROR_INVALID_CALL);return;}
    IDXGISwapChain* result=nullptr;
    HRESULT hr=factory->CreateSwapChain(device.p,&desc,&result);
    if (SUCCEEDED(hr) && result) {
        uint64_t guest=wrap(result); write64(arg(c,3),guest);
        std::lock_guard lock(mutex);
        uint64_t hwnd=lease->guest;swapchain_windows.emplace(proxy(guest).identity,WindowBinding{hwnd,std::move(lease)});
    }
    c->rax=uint32_t(hr);
}
static_assert(sizeof(DXGI_SWAP_CHAIN_DESC1)==48 && offsetof(DXGI_SWAP_CHAIN_DESC1,SampleDesc)==16
    && offsetof(DXGI_SWAP_CHAIN_DESC1,BufferUsage)==24 && offsetof(DXGI_SWAP_CHAIN_DESC1,Flags)==44,
    "Win64/native DXGI_SWAP_CHAIN_DESC1 layout");
static_assert(sizeof(DXGI_SWAP_CHAIN_FULLSCREEN_DESC)==20 && offsetof(DXGI_SWAP_CHAIN_FULLSCREEN_DESC,Windowed)==16,
    "Win64/native DXGI_SWAP_CHAIN_FULLSCREEN_DESC layout");
void dxgi_create_swapchain_for_hwnd(CPU* c) {
    Native<IDXGIFactory2> factory(arg(c,0));
    if(!arg(c,6)){c->rax=uint32_t(DXGI_ERROR_INVALID_CALL);return;}
    write64(arg(c,6),0);
    if(!arg(c,1) || !arg(c,2) || !arg(c,3)){c->rax=uint32_t(DXGI_ERROR_INVALID_CALL);return;}
    Native<IUnknown> device(arg(c,1));
    auto* input=ptr<const DXGI_SWAP_CHAIN_DESC1>(arg(c,3));
    DXGI_SWAP_CHAIN_DESC1 desc=*input;
    auto* fullscreen=ptr<const DXGI_SWAP_CHAIN_FULLSCREEN_DESC>(arg(c,4));
    DXGI_SWAP_CHAIN_FULLSCREEN_DESC fullscreen_copy={};
    if(fullscreen){fullscreen_copy=*fullscreen;fullscreen=&fullscreen_copy;}
    auto lease=resolve_window(arg(c,2));
    if(!lease){c->rax=uint32_t(DXGI_ERROR_INVALID_CALL);return;}
    Native<IDXGIOutput> restrict_output(arg(c,5));
    IDXGISwapChain1* result=nullptr;
    HRESULT hr=factory->CreateSwapChainForHwnd(device.p,lease->native,&desc,fullscreen,restrict_output.p,&result);
    if(SUCCEEDED(hr) && result){
        uint64_t guest=wrap(result);write64(arg(c,6),guest);
        std::lock_guard lock(mutex);uint64_t hwnd=lease->guest;
        swapchain_windows.emplace(proxy(guest).identity,WindowBinding{hwnd,std::move(lease)});
    }
    c->rax=uint32_t(hr);
}
void dxgi_window_association(CPU* c) {
    auto lease=arg(c,1)?resolve_window(arg(c,1)):nullptr;
    if(arg(c,1)&&!lease){c->rax=uint32_t(DXGI_ERROR_INVALID_CALL);return;}
    Native<IDXGIFactory> factory(arg(c,0));
    HRESULT hr=factory->MakeWindowAssociation(lease?lease->native:nullptr,unsigned(arg(c,2)));
    if (SUCCEEDED(hr)) { std::lock_guard lock(mutex); associated_window=arg(c,1); }
    c->rax=uint32_t(hr);
}
void dxgi_get_window_association(CPU* c) {
    Native<IDXGIFactory> factory(arg(c,0)); HWND native=nullptr;
    HRESULT hr=factory->GetWindowAssociation(&native);
    if (SUCCEEDED(hr)) { std::lock_guard lock(mutex); write64(arg(c,1),native ? associated_window : 0); }
    c->rax=uint32_t(hr);
}
using CreateDevice = HRESULT (*)(IDXGIAdapter*,D3D_DRIVER_TYPE,HMODULE,UINT,const D3D_FEATURE_LEVEL*,UINT,UINT,
                                ID3D11Device**,D3D_FEATURE_LEVEL*,ID3D11DeviceContext**);
using CreateDeviceSwapchain = HRESULT (*)(IDXGIAdapter*,D3D_DRIVER_TYPE,HMODULE,UINT,const D3D_FEATURE_LEVEL*,UINT,UINT,
    const DXGI_SWAP_CHAIN_DESC*,IDXGISwapChain**,ID3D11Device**,D3D_FEATURE_LEVEL*,ID3D11DeviceContext**);
void* load_library(const char* name) {
    if (!provider.load(std::memory_order_acquire)) trap("D3D import before native provider configure");
    void* library=dlopen(name,RTLD_NOW|RTLD_LOCAL);
    if (!library) { fprintf(stderr,"DXVK dlopen: %s\n",dlerror()); trap("missing native DXVK shared library"); }
    return library;
}
void create_device(CPU* c, bool swapchain) {
    static void* lib=load_library("libdxvk_d3d11.so");
    Native<IDXGIAdapter> adapter(arg(c,0));
    auto type=static_cast<D3D_DRIVER_TYPE>(arg(c,1));
    if (type!=D3D_DRIVER_TYPE_HARDWARE && type!=D3D_DRIVER_TYPE_UNKNOWN) trap("only native hardware/explicit-adapter D3D driver accepted");
    if (arg(c,2)) trap("software rasterizer module unsupported");
    auto* levels=ptr<const D3D_FEATURE_LEVEL>(arg(c,4),uint32_t(arg(c,5)));
    ID3D11Device* device=nullptr; ID3D11DeviceContext* context=nullptr; IDXGISwapChain* chain=nullptr;
    D3D_FEATURE_LEVEL chosen=D3D_FEATURE_LEVEL();
    unsigned device_out=swapchain ? 9 : 7, feature_out=swapchain ? 10 : 8, context_out=swapchain ? 11 : 9;
    if (arg(c,device_out)) write64(arg(c,device_out),0);
    if (arg(c,context_out)) write64(arg(c,context_out),0);
    if (arg(c,feature_out)) *ptr<D3D_FEATURE_LEVEL>(arg(c,feature_out))=D3D_FEATURE_LEVEL();
    HRESULT hr;
    if (swapchain) {
        auto function=reinterpret_cast<CreateDeviceSwapchain>(dlsym(lib,"D3D11CreateDeviceAndSwapChain"));
        if (!function) trap("D3D11CreateDeviceAndSwapChain export absent");
        if (arg(c,8)) write64(arg(c,8),0);
        DXGI_SWAP_CHAIN_DESC desc={};std::unique_ptr<WindowLease> lease;
        if(!swapchain_desc(arg(c,7),desc,lease)){c->rax=uint32_t(DXGI_ERROR_INVALID_CALL);return;}
        hr=function(adapter.p,type,nullptr,unsigned(arg(c,3)),levels,unsigned(arg(c,5)),unsigned(arg(c,6)),
            &desc,arg(c,8) ? &chain : nullptr,arg(c,device_out) ? &device : nullptr,
            arg(c,feature_out) ? &chosen : nullptr,arg(c,context_out) ? &context : nullptr);
        if(chain){uint64_t guest=wrap(chain);write64(arg(c,8),guest);std::lock_guard lock(mutex);uint64_t hwnd=lease->guest;
            swapchain_windows.emplace(proxy(guest).identity,WindowBinding{hwnd,std::move(lease)});}
    } else {
        auto function=reinterpret_cast<CreateDevice>(dlsym(lib,"D3D11CreateDevice"));
        if (!function) trap("D3D11CreateDevice export absent");
        hr=function(adapter.p,type,nullptr,unsigned(arg(c,3)),levels,unsigned(arg(c,5)),unsigned(arg(c,6)),
            arg(c,device_out) ? &device : nullptr,arg(c,feature_out) ? &chosen : nullptr,arg(c,context_out) ? &context : nullptr);
    }
    if (device) write64(arg(c,device_out),wrap(device));
    if (context) write64(arg(c,context_out),wrap(context));
    if (arg(c,feature_out)) *ptr<D3D_FEATURE_LEVEL>(arg(c,feature_out))=chosen;
    c->rax=uint32_t(hr);
}
void create_factory(CPU* c, bool flags) {
    static void* lib=load_library("libdxvk_dxgi.so");
    using Function=HRESULT (*)(REFIID,void**);
    using Function2=HRESULT (*)(UINT,REFIID,void**);
    if (flags) {
        auto function=reinterpret_cast<Function2>(dlsym(lib,"CreateDXGIFactory2"));
        if (!function) trap("CreateDXGIFactory2 export absent");
        iid_output(c,1,2,[&](REFIID iid,void** p){ return function(unsigned(arg(c,0)),iid,p); });
    } else {
        auto function=reinterpret_cast<Function>(dlsym(lib,"CreateDXGIFactory1"));
        if (!function) trap("CreateDXGIFactory1 export absent");
        iid_output(c,0,1,[&](REFIID iid,void** p){ return function(iid,p); });
    }
}
} // namespace

extern "C" PFN_vkGetInstanceProcAddr frostpunk_dxvk_get_instance_proc_addr() { return provider.load(std::memory_order_acquire); }
extern "C" __attribute__((visibility("default"))) ANativeWindow* frostpunk_dxvk_acquire_window(void* original, uint64_t* generation) {
    uint64_t guest=0;
    win64_d3d11_window_acquire_fn acquire=nullptr;
    {
        std::lock_guard lock(mutex);
        for(const auto& entry:swapchain_windows)
            if(entry.second.lease->native==original){guest=entry.second.guest;break;}
        acquire=acquire_guest_window;
    }
    if(guest && acquire)return static_cast<ANativeWindow*>(acquire(guest,generation));
    // Initial CreateSurface runs before the swapchain's binding is registered.
    auto* native=static_cast<ANativeWindow*>(original);
    if(native)ANativeWindow_acquire(native);
    if(generation)*generation=0;
    return native;
}
extern "C" __attribute__((visibility("default"))) int frostpunk_dxvk_surface_state(uint64_t surface, void* original, uint64_t generation, unsigned action) {
    struct Binding {void* original;uint64_t generation;};
    static std::unordered_map<uint64_t,Binding> surfaces;
    Binding binding{};
    {
        std::lock_guard lock(mutex);
        if(action==0){surfaces[surface]={original,generation};return 0;}
        if(action==2){surfaces.erase(surface);return 0;}
        auto found=surfaces.find(surface);
        if(found==surfaces.end())return 0;
        binding=found->second;
    }
    uint64_t current_generation=0;
    ANativeWindow* native=frostpunk_dxvk_acquire_window(binding.original,&current_generation);
    if(native)ANativeWindow_release(native);
    static unsigned notices=0;
    if((!native || current_generation!=binding.generation) && notices++<12) {
        fprintf(stderr,"FP_SURFACE_STALE surface=%llx original=%p stored=%llu current=%llu available=%d\n",
            (unsigned long long)surface,binding.original,(unsigned long long)binding.generation,
            (unsigned long long)current_generation,native!=nullptr);
        char line[160];
        snprintf(line,sizeof(line),"surface stale stored=%llu current=%llu available=%d",
            (unsigned long long)binding.generation,(unsigned long long)current_generation,native!=nullptr);
        frostpunk_render_log(line);
    }
    return !native || current_generation!=binding.generation;
}
extern "C" void win64_d3d11_set_display_mode(uint32_t width,uint32_t height,uint32_t refresh) {
    if(!width||!height||width>16384||height>16384||!refresh||refresh>1000)trap("invalid guest virtual display mode");
    uint64_t extent=(uint64_t(width)<<32)|height;
    std::lock_guard lock(mutex);
    display_extent.store(extent,std::memory_order_relaxed);display_refresh.store(refresh,std::memory_order_release);
}
extern "C" int frostpunk_dxvk_get_display_mode(uint32_t *width,uint32_t *height,uint32_t *refresh) {
    if(!width||!height||!refresh)return 0;
    uint32_t rate=display_refresh.load(std::memory_order_acquire);if(!rate)return 0;
    uint64_t extent=display_extent.load(std::memory_order_relaxed);
    *width=uint32_t(extent>>32);*height=uint32_t(extent);*refresh=rate;return 1;
}
extern "C" void win64_d3d11_set_window_resolver(win64_d3d11_window_acquire_fn acquire,win64_d3d11_window_release_fn release) {
    if(bool(acquire)!=bool(release))trap("incomplete HWND resolver callbacks");
    std::lock_guard lock(mutex);
    if(acquire_guest_window&&(acquire_guest_window!=acquire||release_guest_window!=release))trap("changing live HWND resolver callbacks");
    acquire_guest_window=acquire;release_guest_window=release;
}
extern "C" void frostpunk_render_log(const char *line);
extern "C" void frostpunk_render_present_result(int32_t result);
extern "C" void prey_present_ok(const VkPresentInfoKHR *info);
static PFN_vkGetInstanceProcAddr raw_gipa;
static PFN_vkGetDeviceProcAddr raw_gdpa;
static PFN_vkQueuePresentKHR raw_present;
static PFN_vkAcquireNextImageKHR raw_acquire;
static PFN_vkCreateSwapchainKHR raw_swapchain;
static PFN_vkDestroySwapchainKHR raw_destroy_swapchain;

static const char* vk_result_name(VkResult result) {
    if (result == VK_SUCCESS) return "SUCCESS";
    if (result == VK_NOT_READY) return "NOT_READY";
    if (result == VK_TIMEOUT) return "TIMEOUT";
    if (result == VK_SUBOPTIMAL_KHR) return "SUBOPTIMAL";
    if (result == VK_ERROR_DEVICE_LOST) return "DEVICE_LOST";
    if (result == VK_ERROR_OUT_OF_DATE_KHR) return "OUT_OF_DATE";
    if (result == VK_ERROR_SURFACE_LOST_KHR) return "SURFACE_LOST";
    return "OTHER";
}
static VkResult VKAPI_CALL logged_present(VkQueue queue, const VkPresentInfoKHR* info) {
    VkResult result = raw_present(queue, info);
    if (result == VK_SUCCESS || result == VK_SUBOPTIMAL_KHR) prey_present_ok(info);
    else frostpunk_render_present_result((int32_t)result);
    return result;
}
static VkResult VKAPI_CALL logged_acquire(VkDevice device, VkSwapchainKHR swapchain, uint64_t timeout, VkSemaphore semaphore, VkFence fence, uint32_t* index) {
    VkResult result = raw_acquire(device, swapchain, timeout, semaphore, fence, index);
    if (result != VK_SUCCESS && result != VK_SUBOPTIMAL_KHR) {
        char line[96];
        snprintf(line, sizeof(line), "acquire result=%d %s", (int)result, vk_result_name(result));
        frostpunk_render_log(line);
    }
    return result;
}
static VkResult VKAPI_CALL logged_swapchain(VkDevice device, const VkSwapchainCreateInfoKHR* info, const VkAllocationCallbacks* callbacks, VkSwapchainKHR* swapchain) {
    VkResult result = raw_swapchain(device, info, callbacks, swapchain);
    char line[192];
    unsigned width = info ? info->imageExtent.width : 0, height = info ? info->imageExtent.height : 0;
    snprintf(line, sizeof(line), "swapchain create result=%d %s %ux%u format=%d images=%u alpha=%d transform=%d",
        (int)result, vk_result_name(result), width, height, info ? (int)info->imageFormat : 0,
        info ? info->minImageCount : 0, info ? (int)info->compositeAlpha : 0, info ? (int)info->preTransform : 0);
    frostpunk_render_log(line);
    return result;
}
static void VKAPI_CALL logged_destroy_swapchain(VkDevice device, VkSwapchainKHR swapchain, const VkAllocationCallbacks* callbacks) {
    frostpunk_render_log("swapchain destroy");
    raw_destroy_swapchain(device, swapchain, callbacks);
}
static PFN_vkVoidFunction wrap_device_fn(const char* name, PFN_vkVoidFunction fn) {
    if (!fn || !name) return fn;
    if (!strcmp(name, "vkQueuePresentKHR")) { raw_present = reinterpret_cast<PFN_vkQueuePresentKHR>(fn); return reinterpret_cast<PFN_vkVoidFunction>(logged_present); }
    if (!strcmp(name, "vkAcquireNextImageKHR")) { raw_acquire = reinterpret_cast<PFN_vkAcquireNextImageKHR>(fn); return reinterpret_cast<PFN_vkVoidFunction>(logged_acquire); }
    if (!strcmp(name, "vkCreateSwapchainKHR")) { raw_swapchain = reinterpret_cast<PFN_vkCreateSwapchainKHR>(fn); return reinterpret_cast<PFN_vkVoidFunction>(logged_swapchain); }
    if (!strcmp(name, "vkDestroySwapchainKHR")) { raw_destroy_swapchain = reinterpret_cast<PFN_vkDestroySwapchainKHR>(fn); return reinterpret_cast<PFN_vkVoidFunction>(logged_destroy_swapchain); }
    return fn;
}
static PFN_vkVoidFunction VKAPI_CALL logged_gdpa(VkDevice device, const char* name) {
    return wrap_device_fn(name, raw_gdpa ? raw_gdpa(device, name) : nullptr);
}
static PFN_vkVoidFunction VKAPI_CALL logged_gipa(VkInstance instance, const char* name) {
    PFN_vkVoidFunction fn = raw_gipa ? raw_gipa(instance, name) : nullptr;
    if (name && fn && !strcmp(name, "vkGetDeviceProcAddr")) {
        raw_gdpa = reinterpret_cast<PFN_vkGetDeviceProcAddr>(fn);
        return reinterpret_cast<PFN_vkVoidFunction>(logged_gdpa);
    }
    /* DXVK loads vkCreateSwapchainKHR through the instance loader, not only the device one. */
    return wrap_device_fn(name, fn);
}
extern "C" void win64_d3d11_configure(PFN_vkGetInstanceProcAddr get, void* native_window) {
    std::lock_guard lock(mutex);
    if (!get) trap("missing native Vulkan provider");
    if (raw_gipa && raw_gipa != get) trap("changing Vulkan provider after configure");
    raw_gipa = get;
    provider.store(logged_gipa,std::memory_order_release); window.store(static_cast<ANativeWindow*>(native_window),std::memory_order_release);
    setenv("DXVK_WSI_DRIVER","Android",1);
    setenv("DXVK_LOG_PATH","none",1);
    { char value[PROP_VALUE_MAX]={0}; if(__system_property_get("debug.fp.dxvk_config",value)>0&&value[0])setenv("DXVK_CONFIG",value,1); }
}
/* The driver bootstrap chose (system or Turnip), unwrapped: the native Vulkan library (rdvk_runtime.c). */
extern "C" void* prey_vk_raw_gipa(void) { std::lock_guard lock(mutex); return reinterpret_cast<void*>(raw_gipa); }
extern "C" int win64_d3d11_import(CPU* c, const char* dll, const char* name) {
    if (!strcasecmp(dll,"d3d11.dll")) {
        if (!strcmp(name,"D3D11CreateDevice")) { create_device(c,false); return 1; }
        if (!strcmp(name,"D3D11CreateDeviceAndSwapChain")) { create_device(c,true); return 1; }
    } else if (!strcasecmp(dll,"dxgi.dll")) {
        if (!strcmp(name,"CreateDXGIFactory") || !strcmp(name,"CreateDXGIFactory1")) { create_factory(c,false); return 1; }
        if (!strcmp(name,"CreateDXGIFactory2")) { create_factory(c,true); return 1; }
    }
    return 0;
}
extern "C" void win64_d3d11_save_photo(CPU* c) {
    GfxDiagnosticErrors errors;
    uint32_t saved_error=win64_get_error();
    HRESULT hr=E_INVALIDARG;
    if(c->rcx && c->rdx && c->r9) {
        Native<ID3D11DeviceContext> context(c->rcx);
        Native<ID3D11Texture2D> source(c->rdx);
        D3D11_TEXTURE2D_DESC desc;source->GetDesc(&desc);
        bool bgra=desc.Format==DXGI_FORMAT_B8G8R8A8_UNORM || desc.Format==DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;
        bool rgba=desc.Format==DXGI_FORMAT_R8G8B8A8_UNORM || desc.Format==DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
        hr=HRESULT(0x80070032u);
        if((bgra||rgba) && desc.Width && desc.Height && desc.Width<=16384 && desc.Height<=16384 && desc.SampleDesc.Count==1) {
            ID3D11Device* device=nullptr;source->GetDevice(&device);
            ID3D11Texture2D* staging=nullptr;
            desc.Usage=D3D11_USAGE_STAGING;desc.BindFlags=0;desc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;desc.MiscFlags=0;
            hr=device->CreateTexture2D(&desc,nullptr,&staging);
            if(SUCCEEDED(hr)) {
                context->CopyResource(staging,source.p);
                D3D11_MAPPED_SUBRESOURCE mapped={};hr=context->Map(staging,0,D3D11_MAP_READ,0,&mapped);
                if(SUCCEEDED(hr)) {
                    std::vector<uint8_t> pixels(size_t(desc.Width)*desc.Height*4);
                    for(unsigned y=0;y<desc.Height;++y) {
                        auto* row=pixels.data()+size_t(y)*desc.Width*4;
                        memcpy(row,static_cast<const uint8_t*>(mapped.pData)+size_t(y)*mapped.RowPitch,size_t(desc.Width)*4);
                        if(bgra)for(unsigned x=0;x<desc.Width;++x)std::swap(row[x*4],row[x*4+2]);
                    }
                    context->Unmap(staging,0);
                    int fd=-1;void* token=nullptr;
                    int error=win64_kernel_stream_open(c->r9,1,1,0,-1,&fd,&token);
                    hr=HRESULT(0x80070000u|unsigned(error));
                    if(!error) {
                        char link[64],saved[4096]={};
                        snprintf(link,sizeof(link),"/proc/self/fd/%d",fd);
                        ssize_t path_size=readlink(link,saved,sizeof(saved)-1);
                        if(path_size>0)saved[path_size]=0;
                        FILE* file=fdopen(fd,"wb");
                        hr=E_FAIL;
                        if(file) {
                            auto write=[](void* out,void* data,int size){fwrite(data,1,size,static_cast<FILE*>(out));};
                            int encoded=stbi_write_png_to_func(write,file,desc.Width,desc.Height,4,pixels.data(),desc.Width*4);
                            bool ok=encoded && !ferror(file) && fflush(file)==0;
                            if(fclose(file)!=0)ok=false;
                            if(ok){hr=S_OK;if(frostpunk_android_photo_saved&&(path_size<=0||!frostpunk_android_photo_saved(saved)))hr=E_FAIL;}
                        } else close(fd);
                        win64_kernel_stream_close(token);
                    }
                }
                staging->Release();
            }
            device->Release();
        }
        fprintf(stderr,"FP_PHOTO_SAVED size=%ux%u format=%u status=%08x\n",desc.Width,desc.Height,unsigned(desc.Format),unsigned(hr));
    }
    win64_set_error(saved_error);c->rax=uint32_t(hr);
}
namespace {
/* Diagnostic, off unless debug.fp.drawstats=1 when the game starts: how much geometry every
 * render-target binding of a frame receives.  On a tile-based GPU the vertex side of a frame is
 * the sum over all passes that draw the scene again (shadow cascades, depth, G-buffer), and it
 * does not shrink with the output resolution; this shows which passes carry it.  One frame in
 * 600 is written to the log at Present: FP_DRAW_FRAME, then one FP_DRAW_PASS per binding. */
struct DrawPass {
    unsigned width=0,height=0,format=0,views=0,depth_width=0,depth_height=0,depth_format=0,bind=0,layers=0;
    uint32_t max_indices=0;
    uint64_t draws=0,vertices=0,instances=0,patch_draws=0,indirect=0,clears=0;
};
struct DrawSlots {
    unsigned draw_indexed=~0u,draw=~0u,draw_indexed_instanced=~0u,draw_instanced=~0u,indexed_indirect=~0u,indirect=~0u,
        targets=~0u,targets_uav=~0u,topology=~0u,clear_depth=~0u,dispatch=~0u;
};
struct DrawMesh { uint64_t draws=0,instances=0; };
struct DrawFrame {
    std::vector<DrawPass> passes;
    /* Draws of the frame by index count of one instance: the meshes that carry the vertex load. */
    std::unordered_map<uint32_t,DrawMesh> meshes;
    uint64_t frame=0,dispatches=0;
    unsigned topology=0;
};
thread_local DrawFrame draw_frame;
/* Measurement only (debug.fp.knockout=N, picture is wrong on purpose): draws of more than N
 * indices per instance into a four-target binding (the G-buffer) are dropped, which shows how
 * much of the GPU frame is vertex work of the big meshes. */
unsigned draw_knockout() {
    static const unsigned limit=[]{char value[PROP_VALUE_MAX]={0};
        return __system_property_get("debug.fp.knockout",value)>0?unsigned(strtoul(value,nullptr,0)):0u;}();
    return limit;
}
int draw_stats_enabled() {
    static const int enabled=[]{char value[PROP_VALUE_MAX]={0};
        return (__system_property_get("debug.fp.drawstats",value)>0&&value[0]=='1')||draw_knockout();}();
    return enabled;
}
void draw_pass_begin(uint64_t count,uint64_t views,uint64_t depth) {
    DrawPass pass;
    if(count!=UINT32_MAX) {
        pass.views=unsigned(count);
        uint64_t first=count&&views?read64(views):0;
        if(first) {
            Native<ID3D11RenderTargetView> view(first);ID3D11Resource* resource=nullptr;view->GetResource(&resource);
            ID3D11Texture2D* texture=nullptr;
            if(resource&&SUCCEEDED(resource->QueryInterface(__uuidof(ID3D11Texture2D),reinterpret_cast<void**>(&texture)))&&texture) {
                D3D11_TEXTURE2D_DESC d={};texture->GetDesc(&d);
                pass.width=d.Width;pass.height=d.Height;pass.format=unsigned(d.Format);
                pass.bind=d.BindFlags;pass.layers=d.ArraySize;
                if(unsigned(d.Format)==61 && d.Width>=1024 && d.ArraySize>=2 && resource) {
                    uintptr_t expected=0;
                    if(prey_r8_resource.compare_exchange_strong(expected, reinterpret_cast<uintptr_t>(resource), std::memory_order_release, std::memory_order_relaxed))
                        resource->AddRef();
                }
                texture->Release();
            }
            if(resource)resource->Release();
        }
        if(depth) {
            Native<ID3D11DepthStencilView> view(depth);ID3D11Resource* resource=nullptr;view->GetResource(&resource);
            ID3D11Texture2D* texture=nullptr;
            if(resource&&SUCCEEDED(resource->QueryInterface(__uuidof(ID3D11Texture2D),reinterpret_cast<void**>(&texture)))&&texture) {
                D3D11_TEXTURE2D_DESC d={};texture->GetDesc(&d);
                pass.depth_width=d.Width;pass.depth_height=d.Height;pass.depth_format=unsigned(d.Format);
                texture->Release();
            }
            if(resource)resource->Release();
        }
    } else if(!draw_frame.passes.empty()) {
        /* D3D11_KEEP_RENDER_TARGETS_AND_DEPTH_STENCIL: the binding stays, only UAVs change. */
        DrawPass& last=draw_frame.passes.back();
        pass.width=last.width;pass.height=last.height;pass.format=last.format;pass.views=last.views;
        pass.depth_width=last.depth_width;pass.depth_height=last.depth_height;pass.depth_format=last.depth_format;
        pass.bind=last.bind;pass.layers=last.layers;
    }
    prey_r8_bound = pass.format==61 && pass.width>=1024 && pass.layers>=2;
    prey_fp16_bound = (pass.format==10 || pass.format==26) && pass.width>=2000 && pass.height>=700 && pass.layers<=1;
    prey_rgba512_bound = pass.format==27 && pass.width==512 && pass.height==512;
    draw_frame.passes.push_back(pass);
}
/* c1-119: the albedo SampleLevel stand-in still lost the device on the
 * full-res HDR target. This stand-in writes a constant color and samples
 * nothing, so a later loss is not a texture fetch. */
static const unsigned char kPreySafePs[] = {
    0x44, 0x58, 0x42, 0x43, 0x49, 0xaa, 0xf3, 0x06, 0x01, 0xf9, 0x04, 0x1e, 0x56, 0x0a, 0x00, 0x58,
    0xab, 0xa1, 0xb4, 0x8f, 0x01, 0x00, 0x00, 0x00, 0xe8, 0x01, 0x00, 0x00, 0x05, 0x00, 0x00, 0x00,
    0x34, 0x00, 0x00, 0x00, 0xa0, 0x00, 0x00, 0x00, 0xd4, 0x00, 0x00, 0x00, 0x08, 0x01, 0x00, 0x00,
    0x4c, 0x01, 0x00, 0x00, 0x52, 0x44, 0x45, 0x46, 0x64, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x3c, 0x00, 0x00, 0x00, 0x00, 0x05, 0xff, 0xff,
    0x00, 0x81, 0x00, 0x00, 0x3c, 0x00, 0x00, 0x00, 0x52, 0x44, 0x31, 0x31, 0x3c, 0x00, 0x00, 0x00,
    0x18, 0x00, 0x00, 0x00, 0x20, 0x00, 0x00, 0x00, 0x28, 0x00, 0x00, 0x00, 0x24, 0x00, 0x00, 0x00,
    0x0c, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x4d, 0x69, 0x63, 0x72, 0x6f, 0x73, 0x6f, 0x66,
    0x74, 0x20, 0x28, 0x52, 0x29, 0x20, 0x48, 0x4c, 0x53, 0x4c, 0x20, 0x53, 0x68, 0x61, 0x64, 0x65,
    0x72, 0x20, 0x43, 0x6f, 0x6d, 0x70, 0x69, 0x6c, 0x65, 0x72, 0x20, 0x31, 0x30, 0x2e, 0x31, 0x00,
    0x49, 0x53, 0x47, 0x4e, 0x2c, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x08, 0x00, 0x00, 0x00,
    0x20, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x03, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x0f, 0x00, 0x00, 0x00, 0x53, 0x56, 0x5f, 0x50, 0x6f, 0x73, 0x69, 0x74,
    0x69, 0x6f, 0x6e, 0x00, 0x4f, 0x53, 0x47, 0x4e, 0x2c, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00,
    0x08, 0x00, 0x00, 0x00, 0x20, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x03, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x0f, 0x00, 0x00, 0x00, 0x53, 0x56, 0x5f, 0x54,
    0x61, 0x72, 0x67, 0x65, 0x74, 0x00, 0xab, 0xab, 0x53, 0x48, 0x45, 0x58, 0x3c, 0x00, 0x00, 0x00,
    0x50, 0x00, 0x00, 0x00, 0x0f, 0x00, 0x00, 0x00, 0x6a, 0x08, 0x00, 0x01, 0x65, 0x00, 0x00, 0x03,
    0xf2, 0x20, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x36, 0x00, 0x00, 0x08, 0xf2, 0x20, 0x10, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x02, 0x40, 0x00, 0x00, 0x52, 0xb8, 0x1e, 0x3f, 0x52, 0xb8, 0x1e, 0x3f,
    0x0a, 0xd7, 0x23, 0x3f, 0x00, 0x00, 0x80, 0x3f, 0x3e, 0x00, 0x00, 0x01, 0x53, 0x54, 0x41, 0x54,
    0x94, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
};
ID3D11PixelShader* prey_safe_pixel_shader(ID3D11DeviceContext* ctx) {
    static ID3D11PixelShader* ps = nullptr;
    static std::once_flag once;
    std::call_once(once, [&] {
        if (!ctx) return;
        ID3D11Device* device = nullptr;
        ctx->GetDevice(&device);
        if (!device) return;
        ID3D11PixelShader* created = nullptr;
        HRESULT hr = device->CreatePixelShader(kPreySafePs, sizeof kPreySafePs, nullptr, &created);
        device->Release();
        if (FAILED(hr) || !created) {
            fprintf(stderr, "PREY_FP16_FLAT_FAIL hr=0x%08x\n", unsigned(hr));
            return;
        }
        ps = created;
        fprintf(stderr, "PREY_FP16_FLAT created bytes=%u\n", unsigned(sizeof kPreySafePs));
    });
    return ps;
}
/* GPU-sync diagnostic (debug.prey.gpusync). Only the immediate context waits; the op that
 * was submitted last before a wait is charged with the GPU time of that wait. */
struct PreySyncOp {
    int kind=0;   /* 0 none, 1 render-target change, 2 draw, 3 dispatch, 4 command list */
    uint64_t frame=0;
    unsigned pass=0, draw=0, slot=0, topo=0;
    uint32_t count=0, instances=0, start=0;
    int32_t base=0;
    uint64_t vs_hash=0, ps_hash=0;
    uint32_t vs_bytes=0, ps_bytes=0;
    unsigned w=0, h=0, fmt=0, views=0, dw=0, dh=0, dfmt=0;
};
struct PreySyncState {
    std::mutex mu;
    ID3D11Query* query=nullptr;
    ID3D11DeviceContext* ctx=nullptr;
    pid_t tid=0;
    bool dead=false, announced=false;
    int slow_logs=0;
    unsigned draws_in_pass=0;
    PreySyncOp pending;
    uint64_t frame_ops=0, frame_us=0, frame_max_us=0;
    PreySyncOp frame_max;
};
PreySyncState prey_sync;
uint64_t prey_sync_now_ns() {
    timespec t{};
    clock_gettime(CLOCK_MONOTONIC, &t);
    return uint64_t(t.tv_sec)*1000000000ull + uint64_t(t.tv_nsec);
}
const char* prey_sync_op_name(const PreySyncOp& op, const DrawSlots& s) {
    if (op.kind==1) return "targets";
    if (op.kind==3) return "dispatch";
    if (op.kind==4) return "cmdlist";
    if (op.slot==s.draw_indexed) return "DrawIndexed";
    if (op.slot==s.draw_indexed_instanced) return "DrawIndexedInstanced";
    if (op.slot==s.draw) return "Draw";
    if (op.slot==s.draw_instanced) return "DrawInstanced";
    if (op.slot==s.indexed_indirect) return "DrawIndexedInstancedIndirect";
    if (op.slot==s.indirect) return "DrawInstancedIndirect";
    return "draw?";
}
void prey_sync_log(const char* tag, const PreySyncOp& op, const DrawSlots& s, uint64_t us, HRESULT hr) {
    fprintf(stderr, "PREY_GPU_%s frame=%llu pass=%u draw=%u op=%s count=%u inst=%u start=%u base=%d topo=%u"
        " target=%ux%u fmt=%u views=%u depth=%ux%u dfmt=%u vs=0x%llx/%u ps=0x%llx/%u us=%llu hr=0x%08x\n",
        tag, (unsigned long long)op.frame, op.pass, op.draw, prey_sync_op_name(op, s), op.count, op.instances,
        op.start, op.base, op.topo, op.w, op.h, op.fmt, op.views, op.dw, op.dh, op.dfmt,
        (unsigned long long)op.vs_hash, op.vs_bytes, (unsigned long long)op.ps_hash, op.ps_bytes,
        (unsigned long long)us, unsigned(hr));
}
/* Waits until the GPU has finished all work submitted so far. Caller holds prey_sync.mu. */
void prey_sync_wait_locked(ID3D11DeviceContext* ctx, const DrawSlots& s) {
    PreySyncState& st=prey_sync;
    if (st.dead || !st.pending.kind || !ctx) return;
    if (!st.query) {
        ID3D11Device* device=nullptr;
        ctx->GetDevice(&device);
        D3D11_QUERY_DESC desc{D3D11_QUERY_EVENT, 0};
        HRESULT hr=device ? device->CreateQuery(&desc, &st.query) : E_FAIL;
        if (device) device->Release();
        if (FAILED(hr) || !st.query) {
            st.query=nullptr; st.dead=true;
            fprintf(stderr, "PREY_GPU_SYNC_FAIL hr=0x%08x\n", unsigned(hr));
            return;
        }
    }
    uint64_t t0=prey_sync_now_ns();
    ctx->End(st.query);
    ctx->Flush();
    BOOL done=FALSE;
    HRESULT hr=S_FALSE;
    for (;;) {
        hr=ctx->GetData(st.query, &done, sizeof done, 0);
        if (hr!=S_FALSE) break;
        if (prey_sync_now_ns()-t0 > 3000000000ull) break;
        usleep(100);
    }
    uint64_t us=(prey_sync_now_ns()-t0)/1000ull;
    const PreySyncOp& op=st.pending;
    ++st.frame_ops; st.frame_us+=us;
    if (us>=st.frame_max_us) { st.frame_max_us=us; st.frame_max=op; }
    if (hr!=S_OK) {
        prey_sync_log("STUCK", op, s, us, hr);
        st.dead=true;
    } else if (us>=8000 && st.slow_logs<400) {
        ++st.slow_logs;
        prey_sync_log("SLOW", op, s, us, hr);
    }
    st.pending=PreySyncOp{};
}
/* One sync point of the diagnostic. kind: 1 render-target change (after draw_pass_begin),
 * 2 draw, 3 dispatch, 4 command list. Mode 1 waits only at render-target changes. */
void prey_sync_point(CPU* c, const DrawSlots& s, const DrawFrame& f, int kind, unsigned slot, unsigned topo) {
    int mode=prey_gpu_sync_mode();
    if (!mode || f.frame>=8) return;
    if (mode==1 && kind!=1) return;
    Native<ID3D11DeviceContext> ctx(arg(c,0));
    if (!ctx.p || ctx->GetType()!=D3D11_DEVICE_CONTEXT_IMMEDIATE) return;
    PreySyncState& st=prey_sync;
    std::lock_guard<std::mutex> lock(st.mu);
    if (st.dead) return;
    if (!st.announced) {
        st.announced=true;
        fprintf(stderr, "PREY_GPU_SYNC_ON mode=%d fp16mode=%d tid=%d\n", mode, prey_fp16_mode(), int(gettid()));
    }
    st.ctx=ctx.p; st.tid=gettid();
    prey_sync_wait_locked(ctx.p, s);
    if (st.dead) return;
    PreySyncOp op;
    op.kind=kind; op.frame=f.frame+1; op.slot=slot; op.topo=topo;
    op.pass=unsigned(f.passes.empty() ? 0 : f.passes.size()-1);
    if (kind==1) st.draws_in_pass=0;
    op.draw=st.draws_in_pass;
    if (kind==2) {
        ++st.draws_in_pass;
        bool instanced=slot==s.draw_indexed_instanced||slot==s.draw_instanced;
        bool indexed=slot==s.draw_indexed||slot==s.draw_indexed_instanced;
        op.count=uint32_t(arg(c,1));
        op.instances=instanced ? uint32_t(arg(c,2)) : 1u;
        if (slot==s.draw_indexed) { op.start=uint32_t(arg(c,2)); op.base=int32_t(uint32_t(arg(c,3))); }
        else if (slot==s.draw_indexed_instanced) { op.start=uint32_t(arg(c,3)); op.base=int32_t(uint32_t(arg(c,4))); }
        else if (slot==s.draw) op.start=uint32_t(arg(c,2));
        else if (slot==s.draw_instanced) op.start=uint32_t(arg(c,3));
        (void)indexed;
        op.vs_hash=prey_vs_hash(prey_bound_vs, &op.vs_bytes);
        op.ps_hash=prey_ps_hash(prey_bound_ps, &op.ps_bytes);
    } else if (kind==3) {
        op.count=uint32_t(arg(c,1)); op.instances=uint32_t(arg(c,2)); op.start=uint32_t(arg(c,3));
    }
    if (!f.passes.empty()) {
        const DrawPass& p=f.passes.back();
        op.w=p.width; op.h=p.height; op.fmt=p.format; op.views=p.views;
        op.dw=p.depth_width; op.dh=p.depth_height; op.dfmt=p.depth_format;
    }
    st.pending=op;
}
/* debug.prey.gputrace=1 (diagnostic): the first 8000 context operations after the world is
 * armed are written as PREY_TRACE lines with context kind (I immediate, D deferred), thread,
 * targets, draw sizes, shader names, copies, maps, FinishCommandList and ExecuteCommandList.
 * c1-122/123 hung the GPU inside the third command list of world frame 1; this names its content.
 * debug.prey.dcskip (diagnostic): 1 = draws recorded on deferred contexts are not recorded,
 * 2 = also their clears, copies, UpdateSubresource and dispatches. */
int prey_gpu_trace_on() {
    static const int on=[]{char value[PROP_VALUE_MAX]={0};
        return __system_property_get("debug.prey.gputrace",value)>0&&value[0]=='1';}();
    return on;
}
int prey_dc_skip_mode() {
    static const int mode=[]{char value[PROP_VALUE_MAX]={0};
        if(__system_property_get("debug.prey.dcskip",value)>0&&(value[0]=='1'||value[0]=='2'))return value[0]-'0';
        return 0;}();
    return mode;
}
void prey_trace_res(char* out, size_t n, ID3D11Resource* r) {
    if (!r) { snprintf(out, n, "null"); return; }
    D3D11_RESOURCE_DIMENSION dim=D3D11_RESOURCE_DIMENSION_UNKNOWN;
    r->GetType(&dim);
    if (dim==D3D11_RESOURCE_DIMENSION_BUFFER) {
        ID3D11Buffer* b=nullptr;
        if (SUCCEEDED(r->QueryInterface(__uuidof(ID3D11Buffer), reinterpret_cast<void**>(&b))) && b) {
            D3D11_BUFFER_DESC d{}; b->GetDesc(&d); b->Release();
            snprintf(out, n, "buf:%u:u%u:b%x:m%x", d.ByteWidth, unsigned(d.Usage), d.BindFlags, d.MiscFlags);
            return;
        }
    } else if (dim==D3D11_RESOURCE_DIMENSION_TEXTURE2D) {
        ID3D11Texture2D* t=nullptr;
        if (SUCCEEDED(r->QueryInterface(__uuidof(ID3D11Texture2D), reinterpret_cast<void**>(&t))) && t) {
            D3D11_TEXTURE2D_DESC d{}; t->GetDesc(&d); t->Release();
            snprintf(out, n, "t2d:%ux%u:f%u:m%u:a%u:u%u:b%x", d.Width, d.Height, unsigned(d.Format), d.MipLevels,
                d.ArraySize, unsigned(d.Usage), d.BindFlags);
            return;
        }
    } else if (dim==D3D11_RESOURCE_DIMENSION_TEXTURE3D) {
        ID3D11Texture3D* t=nullptr;
        if (SUCCEEDED(r->QueryInterface(__uuidof(ID3D11Texture3D), reinterpret_cast<void**>(&t))) && t) {
            D3D11_TEXTURE3D_DESC d{}; t->GetDesc(&d); t->Release();
            snprintf(out, n, "t3d:%ux%ux%u:f%u:m%u", d.Width, d.Height, d.Depth, unsigned(d.Format), d.MipLevels);
            return;
        }
    }
    snprintf(out, n, "dim%d", int(dim));
}
void prey_trace_guest_res(char* out, size_t n, uint64_t guest) {
    if (!guest) { snprintf(out, n, "null"); return; }
    Native<ID3D11Resource> r(guest);
    prey_trace_res(out, n, r.p);
}
template<class View> void prey_trace_view(char* out, size_t n, uint64_t guest) {
    if (!guest) { snprintf(out, n, "null"); return; }
    Native<View> v(guest);
    ID3D11Resource* r=nullptr;
    if (v.p) v->GetResource(&r);
    prey_trace_res(out, n, r);
    if (r) r->Release();
}
/* Returns true when dcskip drops this deferred-context operation. */
bool prey_trace_or_skip(CPU* c, unsigned slot, const DrawSlots& s, bool is_draw) {
    int skip=prey_dc_skip_mode();
    bool trace=prey_gpu_trace_on();
    if (!skip && !trace) return false;
    static const unsigned clear_rtv=context_slot("ClearRenderTargetView");
    static const unsigned clear_uav_u=context_slot("ClearUnorderedAccessViewUint");
    static const unsigned clear_uav_f=context_slot("ClearUnorderedAccessViewFloat");
    static const unsigned copy_res=context_slot("CopyResource");
    static const unsigned copy_sub=context_slot("CopySubresourceRegion");
    static const unsigned update=context_slot("UpdateSubresource");
    static const unsigned map=context_slot("Map");
    static const unsigned finish=context_slot("FinishCommandList");
    static const unsigned execute=context_slot("ExecuteCommandList");
    static const unsigned clear_state=context_slot("ClearState");
    static const unsigned gen_mips=context_slot("GenerateMips");
    static const unsigned resolve=context_slot("ResolveSubresource");
    static const unsigned dispatch_ind=context_slot("DispatchIndirect");
    bool work=slot==clear_rtv||slot==clear_uav_u||slot==clear_uav_f||slot==copy_res||slot==copy_sub||slot==update
        ||slot==gen_mips||slot==resolve||slot==s.dispatch||slot==dispatch_ind||slot==s.clear_depth;
    bool interesting=is_draw||work||slot==s.targets||slot==s.targets_uav||slot==map||slot==finish||slot==execute||slot==clear_state;
    if (!interesting) return false;
    Native<ID3D11DeviceContext> ctx(arg(c,0));
    bool deferred=ctx.p && ctx->GetType()==D3D11_DEVICE_CONTEXT_DEFERRED;
    bool drop=deferred && ((skip>=1 && is_draw) || (skip>=2 && work));
    static std::atomic<int> lines{0};
    if (trace) {
        int n=lines.fetch_add(1, std::memory_order_relaxed);
        if (n<8000) {
            char a[96]="", b[96]="", d[160]="";
            const char* name="?";
            if (is_draw) {
                name = slot==s.draw_indexed?"DrawIndexed":slot==s.draw?"Draw":slot==s.draw_indexed_instanced?"DrawIndexedInstanced"
                    :slot==s.draw_instanced?"DrawInstanced":slot==s.indexed_indirect?"DrawIndexedInstancedIndirect":"DrawInstancedIndirect";
                uint32_t vb=0, pb=0;
                uint64_t vh=prey_vs_hash(prey_bound_vs, &vb), ph=prey_ps_hash(prey_bound_ps, &pb);
                if (slot==s.draw_indexed_instanced)
                    snprintf(d, sizeof d, "count=%u inst=%u start=%u base=%d vs=0x%llx/%u ps=0x%llx/%u", uint32_t(arg(c,1)), uint32_t(arg(c,2)),
                        uint32_t(arg(c,3)), int32_t(uint32_t(arg(c,4))), (unsigned long long)vh, vb, (unsigned long long)ph, pb);
                else if (slot==s.draw_indexed)
                    snprintf(d, sizeof d, "count=%u start=%u base=%d vs=0x%llx/%u ps=0x%llx/%u", uint32_t(arg(c,1)), uint32_t(arg(c,2)),
                        int32_t(uint32_t(arg(c,3))), (unsigned long long)vh, vb, (unsigned long long)ph, pb);
                else if (slot==s.draw_instanced)
                    snprintf(d, sizeof d, "count=%u inst=%u start=%u vs=0x%llx/%u ps=0x%llx/%u", uint32_t(arg(c,1)), uint32_t(arg(c,2)),
                        uint32_t(arg(c,3)), (unsigned long long)vh, vb, (unsigned long long)ph, pb);
                else if (slot==s.draw)
                    snprintf(d, sizeof d, "count=%u start=%u vs=0x%llx/%u ps=0x%llx/%u", uint32_t(arg(c,1)), uint32_t(arg(c,2)),
                        (unsigned long long)vh, vb, (unsigned long long)ph, pb);
                else
                    snprintf(d, sizeof d, "args=%s vs=0x%llx/%u ps=0x%llx/%u", "indirect", (unsigned long long)vh, vb, (unsigned long long)ph, pb);
            } else if (slot==s.targets || slot==s.targets_uav) {
                name = slot==s.targets?"OMSetRenderTargets":"OMSetRenderTargetsAndUAVs";
                uint32_t count=uint32_t(arg(c,1));
                if (count!=UINT32_MAX && count && arg(c,2)) prey_trace_view<ID3D11RenderTargetView>(a, sizeof a, read64(arg(c,2)));
                else snprintf(a, sizeof a, count==UINT32_MAX?"keep":"none");
                prey_trace_view<ID3D11DepthStencilView>(b, sizeof b, arg(c,3));
                snprintf(d, sizeof d, "n=%u rt0=%s ds=%s", count, a, b);
            } else if (slot==clear_rtv) {
                name="ClearRTV"; prey_trace_view<ID3D11RenderTargetView>(a, sizeof a, arg(c,1)); snprintf(d, sizeof d, "rt=%s", a);
            } else if (slot==s.clear_depth) {
                name="ClearDSV"; prey_trace_view<ID3D11DepthStencilView>(a, sizeof a, arg(c,1)); snprintf(d, sizeof d, "ds=%s flags=%u", a, uint32_t(arg(c,2)));
            } else if (slot==clear_uav_u || slot==clear_uav_f) {
                name= slot==clear_uav_u?"ClearUAVUint":"ClearUAVFloat"; prey_trace_view<ID3D11UnorderedAccessView>(a, sizeof a, arg(c,1)); snprintf(d, sizeof d, "uav=%s", a);
            } else if (slot==copy_res) {
                name="CopyResource"; prey_trace_guest_res(a, sizeof a, arg(c,1)); prey_trace_guest_res(b, sizeof b, arg(c,2));
                snprintf(d, sizeof d, "dst=%s src=%s", a, b);
            } else if (slot==copy_sub) {
                name="CopySubresourceRegion"; prey_trace_guest_res(a, sizeof a, arg(c,1)); prey_trace_guest_res(b, sizeof b, arg(c,6));
                snprintf(d, sizeof d, "dst=%s sub=%u at=%u,%u,%u src=%s srcsub=%u box=%d", a, uint32_t(arg(c,2)), uint32_t(arg(c,3)),
                    uint32_t(arg(c,4)), uint32_t(arg(c,5)), b, uint32_t(arg(c,7)), arg(c,8)?1:0);
            } else if (slot==update) {
                name="UpdateSubresource"; prey_trace_guest_res(a, sizeof a, arg(c,1));
                snprintf(d, sizeof d, "dst=%s sub=%u box=%d rowpitch=%u depthpitch=%u", a, uint32_t(arg(c,2)), arg(c,3)?1:0,
                    uint32_t(arg(c,5)), uint32_t(arg(c,6)));
            } else if (slot==map) {
                name="Map"; prey_trace_guest_res(a, sizeof a, arg(c,1));
                snprintf(d, sizeof d, "res=%s sub=%u type=%u flags=%u", a, uint32_t(arg(c,2)), uint32_t(arg(c,3)), uint32_t(arg(c,4)));
            } else if (slot==s.dispatch) {
                name="Dispatch"; snprintf(d, sizeof d, "x=%u y=%u z=%u skip=%d", uint32_t(arg(c,1)), uint32_t(arg(c,2)), uint32_t(arg(c,3)), int(prey_skip_dispatch_now));
            } else if (slot==dispatch_ind) {
                name="DispatchIndirect";
            } else if (slot==finish) {
                name="FinishCommandList"; snprintf(d, sizeof d, "restore=%u out=0x%llx", uint32_t(arg(c,1)), (unsigned long long)arg(c,2));
            } else if (slot==execute) {
                name="ExecuteCommandList"; snprintf(d, sizeof d, "list=0x%llx restore=%u", (unsigned long long)arg(c,1), uint32_t(arg(c,2)));
            } else if (slot==clear_state) {
                name="ClearState";
            } else if (slot==gen_mips) {
                name="GenerateMips";
            } else if (slot==resolve) {
                name="ResolveSubresource"; prey_trace_guest_res(a, sizeof a, arg(c,1)); snprintf(d, sizeof d, "dst=%s", a);
            }
            fprintf(stderr, "PREY_TRACE n=%d tid=%d ctx=%c:%llx op=%s %s%s\n", n, int(gettid()), deferred?'D':'I',
                (unsigned long long)(uintptr_t)ctx.p, name, d, drop?" DROPPED":"");
        }
    }
    return drop;
}
/* After FinishCommandList: names the guest command-list proxy the trace's Execute lines use. */
void prey_trace_finish_done(CPU* c) {
    if (!prey_gpu_trace_on()) return;
    static std::atomic<int> n{0};
    if (n.fetch_add(1, std::memory_order_relaxed) >= 400) return;
    uint64_t out=arg(c,2);
    uint64_t list=out ? read64(out) : 0;
    Native<ID3D11DeviceContext> ctx(arg(c,0));
    fprintf(stderr, "PREY_TRACE_FINISHED tid=%d ctx=D:%llx list=0x%llx hr=0x%08x\n", int(gettid()),
        (unsigned long long)(uintptr_t)ctx.p, (unsigned long long)list, unsigned(uint32_t(c->rax)));
}
/* At Present of a synced frame: wait for the frame's tail and write the frame summary. */
void prey_sync_present(const DrawSlots& s, const DrawFrame& f) {
    if (!prey_gpu_sync_mode() || f.frame>=8) return;
    PreySyncState& st=prey_sync;
    std::lock_guard<std::mutex> lock(st.mu);
    if (st.ctx && st.tid==gettid()) prey_sync_wait_locked(st.ctx, s);
    if (!st.frame_ops) return;
    fprintf(stderr, "PREY_GPU_FRAME frame=%llu ops=%llu gpu_ms=%.1f dead=%d max_us=%llu max_pass=%u max_draw=%u max_op=%s max_count=%u max_vs=0x%llx max_ps=0x%llx\n",
        (unsigned long long)(f.frame+1), (unsigned long long)st.frame_ops, double(st.frame_us)/1000.0, int(st.dead),
        (unsigned long long)st.frame_max_us, st.frame_max.pass, st.frame_max.draw, prey_sync_op_name(st.frame_max, s),
        st.frame_max.count, (unsigned long long)st.frame_max.vs_hash, (unsigned long long)st.frame_max.ps_hash);
    st.frame_ops=0; st.frame_us=0; st.frame_max_us=0; st.frame_max=PreySyncOp{};
}
bool draw_stats(CPU* c,Kind kind,unsigned slot) {
    static const DrawSlots slots=[]{DrawSlots s;
        s.draw_indexed=context_slot("DrawIndexed");s.draw=context_slot("Draw");
        s.draw_indexed_instanced=context_slot("DrawIndexedInstanced");s.draw_instanced=context_slot("DrawInstanced");
        s.indexed_indirect=context_slot("DrawIndexedInstancedIndirect");s.indirect=context_slot("DrawInstancedIndirect");
        s.targets=context_slot("OMSetRenderTargets");s.targets_uav=context_slot("OMSetRenderTargetsAndUnorderedAccessViews");
        s.topology=context_slot("IASetPrimitiveTopology");s.clear_depth=context_slot("ClearDepthStencilView");
        s.dispatch=context_slot("Dispatch");return s;}();
    DrawFrame& f=draw_frame;
    bool armed_now=prey_big_depth.load(std::memory_order_acquire)!=0;
    bool presenting=(kind==Kind::IDXGISwapChain||kind==Kind::IDXGISwapChain1)&&slot==8&&!(uint32_t(arg(c,2))&DXGI_PRESENT_TEST);
    bool context_kind = kind==Kind::ID3D11DeviceContext || kind==Kind::ID3D11DeviceContext1
        || kind==Kind::ID3D11DeviceContext2 || kind==Kind::ID3D11DeviceContext3
        || kind==Kind::ID3D11DeviceContext4;
    auto draw_slot=[&]{return slot==slots.draw_indexed||slot==slots.draw||slot==slots.draw_indexed_instanced
        ||slot==slots.draw_instanced||slot==slots.indexed_indirect||slot==slots.indirect;};
    if(context_kind && prey_trace_or_skip(c,slot,slots,draw_slot())) return true;
    if(presenting && prey_gpu_trace_on() && f.frame<10)
        fprintf(stderr,"PREY_TRACE_PRESENT tid=%d frame=%llu\n",int(gettid()),(unsigned long long)f.frame);
    auto skip_fp16=[&](uint32_t indices)->bool {
        bool indexed=slot==slots.draw_indexed||slot==slots.draw_indexed_instanced;
        if(!prey_fp16_bound || !indexed || prey_fp16_mode()==0 || !prey_qcom_workarounds()) return false;
        /* c1-120: the constant-color shader still lost the device with every
         * indexed draw running. Keep that bind; draws of 1000 or more indices
         * are not submitted, smaller ones still run with the flat shader.
         * c1-121: that also lost the device after world frame 5, like every
         * earlier variant of this class, so fp16mode 0 runs the game's draws. */
        Native<ID3D11DeviceContext> ctx(arg(c,0));
        ID3D11PixelShader* safe = ctx.p ? prey_safe_pixel_shader(ctx.p) : nullptr;
        if (!safe) return false;
        ctx->PSSetShader(safe, nullptr, 0);
        if (indices >= 1000 && prey_fp16_mode()==2) {
            static std::atomic<int> drops{0};
            int d = drops.fetch_add(1, std::memory_order_relaxed);
            if (d < 8) {
                uint32_t bytes = 0;
                uint64_t hash = prey_ps_hash(prey_bound_ps, &bytes);
                fprintf(stderr, "PREY_FP16_DROP n=%d indices=%u bytes=%u hash=0x%llx\n",
                    d, indices, bytes, (unsigned long long)hash);
            }
            return true;
        }
        static std::atomic<int> swaps{0};
        int s = swaps.fetch_add(1, std::memory_order_relaxed);
        if (s < 8) {
            uint32_t bytes = 0;
            uint64_t hash = prey_ps_hash(prey_bound_ps, &bytes);
            fprintf(stderr, "PREY_FP16_FLAT n=%d indices=%u bytes=%u hash=0x%llx\n",
                s, indices, bytes, (unsigned long long)hash);
        }
        return false;
    };
    auto skip_rgba512=[&](uint32_t indices)->bool {
        bool indexed=slot==slots.draw_indexed||slot==slots.draw_indexed_instanced;
        if(!prey_rgba512_bound || !indexed || indices<64) return false;
        int n=prey_rgba512_skips.fetch_add(1, std::memory_order_relaxed);
        /* c1-110 skipped these draws: the device lived, and the load froze
         * on the Neuromod card. Let them run and name the pixel shader. */
        uint32_t bytes = 0;
        uint64_t hash = prey_ps_hash(prey_bound_ps, &bytes);
        if(n<16)
            fprintf(stderr,"PREY_RGBA512 n=%d indices=%u ps=0x%llx bytes=%u hash=0x%llx ret=0x%llx\n",
                n, indices, (unsigned long long)prey_bound_ps, bytes, (unsigned long long)hash,
                (unsigned long long)rd64(c->rsp));
        return false;
    };
    /* Eight presents name the submit. The R8 skip stays after that, or frame 9
     * would put the 16-layer target back into the command stream. */
    if(armed_now && f.frame>=8 && !presenting) {
        if(context_kind && (slot==slots.targets||slot==slots.targets_uav)) {
            prey_r8_bound=0;
            uint32_t count=uint32_t(arg(c,1));
            if(count!=UINT32_MAX) {
                prey_fp16_bound=0;
                prey_rgba512_bound=0;
                if(count && arg(c,2)) {
                    uint64_t guest=read64(arg(c,2));
                    if(guest) {
                        Native<ID3D11RenderTargetView> view(guest);
                        ID3D11Resource* resource=nullptr;
                        if(view.p) view->GetResource(&resource);
                        ID3D11Texture2D* texture=nullptr;
                        if(resource&&SUCCEEDED(resource->QueryInterface(__uuidof(ID3D11Texture2D),reinterpret_cast<void**>(&texture)))&&texture) {
                            D3D11_TEXTURE2D_DESC d={};texture->GetDesc(&d);
                            prey_fp16_bound=(unsigned(d.Format)==10 || unsigned(d.Format)==26) && d.Width>=2000 && d.Height>=700 && d.ArraySize<=1;
                            prey_rgba512_bound=unsigned(d.Format)==27 && d.Width==512 && d.Height==512;
                            texture->Release();
                        }
                        if(resource) resource->Release();
                    }
                }
            }
            uintptr_t want=prey_r8_resource.load(std::memory_order_acquire);
            if(count!=UINT32_MAX && count && arg(c,2) && want) {
                uint64_t first=read64(arg(c,2));
                if(first) {
                    Native<ID3D11RenderTargetView> view(first);ID3D11Resource* resource=nullptr;view->GetResource(&resource);
                    if(resource){prey_r8_bound=reinterpret_cast<uintptr_t>(resource)==want;resource->Release();}
                }
            }
            return false;
        }
        if(context_kind && prey_r8_bound && prey_qcom_workarounds() && draw_slot()) {
            int n=prey_r8_skips.fetch_add(1, std::memory_order_relaxed);
            if(n<8)
                fprintf(stderr,"PREY_R8_SKIP n=%d vertices=%u ret=0x%llx\n",n,uint32_t(arg(c,1)),(unsigned long long)rd64(c->rsp));
            return true;
        }
        if(context_kind && draw_slot() && skip_fp16(uint32_t(arg(c,1)))) return true;
        if(context_kind && draw_slot() && skip_rgba512(uint32_t(arg(c,1)))) return true;
        return false;
    }
    if(context_kind) {
        static const unsigned execute_slot=context_slot("ExecuteCommandList");
        if(slot==slots.targets||slot==slots.targets_uav){
            draw_pass_begin(uint32_t(arg(c,1)),arg(c,2),arg(c,3));
            prey_sync_point(c,slots,f,1,slot,f.topology);
            return false;
        }
        if(slot==slots.topology){f.topology=unsigned(arg(c,1));return false;}
        if(slot==slots.dispatch){
            ++f.dispatches;
            if(!prey_skip_dispatch_now)prey_sync_point(c,slots,f,3,slot,0);
            return false;
        }
        if(slot==execute_slot){prey_sync_point(c,slots,f,4,slot,0);return false;}
        uint64_t vertices=0,instances=1;bool counted=true,indirect=false;
        if(slot==slots.draw_indexed||slot==slots.draw)vertices=uint32_t(arg(c,1));
        else if(slot==slots.draw_indexed_instanced||slot==slots.draw_instanced){instances=uint32_t(arg(c,2));vertices=uint64_t(uint32_t(arg(c,1)))*instances;}
        else if(slot==slots.indexed_indirect||slot==slots.indirect)indirect=true;
        else counted=false;
        if(counted||slot==slots.clear_depth) {
            if(f.passes.empty())f.passes.emplace_back();
            DrawPass& pass=f.passes.back();
            if(slot==slots.clear_depth){++pass.clears;return false;}
            if(draw_knockout()&&pass.views==4&&!indirect&&instances&&vertices/instances>draw_knockout())return true;
            if(prey_r8_bound && prey_qcom_workarounds()) {
                int n=prey_r8_skips.fetch_add(1, std::memory_order_relaxed);
                if(n<8)
                    fprintf(stderr,"PREY_R8_SKIP n=%d vertices=%u ret=0x%llx\n",n,uint32_t(vertices),(unsigned long long)rd64(c->rsp));
                return true;
            }
            if(instances && skip_fp16(uint32_t(vertices/instances))) return true;
            if(instances && skip_rgba512(uint32_t(vertices/instances))) return true;
            if(slot!=slots.clear_depth)prey_sync_point(c,slots,f,2,slot,f.topology);
            ++pass.draws;pass.vertices+=vertices;pass.instances+=instances;pass.indirect+=indirect;
            if(!indirect&&instances){
                uint32_t per=uint32_t(vertices/instances);
                if(per>pass.max_indices)pass.max_indices=per;
                DrawMesh& mesh=f.meshes[per];++mesh.draws;mesh.instances+=instances;
            }
            /* D3D11_PRIMITIVE_TOPOLOGY_1_CONTROL_POINT_PATCHLIST = 33: drawn through the tessellator. */
            if(f.topology>=33)++pass.patch_draws;
        }
        return false;
    }
    if((kind==Kind::IDXGISwapChain||kind==Kind::IDXGISwapChain1)&&slot==8&&!(uint32_t(arg(c,2))&DXGI_PRESENT_TEST)) {
        prey_sync_present(slots,f);
        ++f.frame;
        bool armed=prey_big_depth.load(std::memory_order_acquire)!=0;
        bool dump=armed ? f.frame<=8 : (f.frame%600==300);
        if(dump) {
            uint64_t draws=0,vertices=0,patches=0;unsigned used=0;
            for(const DrawPass& pass:f.passes){draws+=pass.draws;vertices+=pass.vertices;patches+=pass.patch_draws;used+=pass.draws!=0;}
            if(armed)
                fprintf(stderr,"PREY_WORLD_FRAME frame=%llu bindings=%zu with_draws=%u draws=%llu vertices=%llu patch_draws=%llu compute_dispatches=%llu\n",
                    (unsigned long long)f.frame,f.passes.size(),used,(unsigned long long)draws,(unsigned long long)vertices,
                    (unsigned long long)patches,(unsigned long long)f.dispatches);
            fprintf(stderr,"FP_DRAW_FRAME frame=%llu bindings=%zu with_draws=%u draws=%llu vertices=%llu compute_dispatches=%llu\n",
                (unsigned long long)f.frame,f.passes.size(),used,(unsigned long long)draws,(unsigned long long)vertices,(unsigned long long)f.dispatches);
            unsigned index=0, printed=0;
            if(armed) {
                /* c1-100's first-64 cap printed only the quad prefix. Rank by
                 * vertices so the g-buffer meshes (the unprinted tail) come out,
                 * then a short sample of unusual targets. */
                struct Hit { unsigned index; uint64_t vertices; };
                std::vector<Hit> hits;
                hits.reserve(f.passes.size());
                for(const DrawPass& pass:f.passes) {
                    bool heavy=pass.vertices>=1000;
                    bool odd_depth=pass.depth_width && !(pass.depth_width==2780 && pass.depth_height==1264);
                    bool unusual=pass.format==41 || pass.format==10 || odd_depth || (pass.views>=3 && pass.draws>1);
                    if((pass.draws||pass.clears) && (heavy||unusual))
                        hits.push_back(Hit{index, pass.vertices});
                    ++index;
                }
                std::sort(hits.begin(), hits.end(), [](const Hit& a, const Hit& b){ return a.vertices>b.vertices; });
                unsigned heavy_n=0;
                for(const Hit& h: hits) if(f.passes[h.index].vertices>=1000) ++heavy_n;
                for(const Hit& h: hits) {
                    const DrawPass& pass=f.passes[h.index];
                    if(printed>=40) break;
                    if(printed>=24 && pass.vertices<1000) break;
                    fprintf(stderr,"FP_DRAW_PASS frame=%llu index=%u target=%ux%u format=%u views=%u depth=%ux%u dfmt=%u bind=0x%x layers=%u depth_clears=%llu draws=%llu vertices=%llu instances=%llu patch_draws=%llu indirect=%llu max_indices=%u\n",
                        (unsigned long long)f.frame,h.index,pass.width,pass.height,pass.format,pass.views,pass.depth_width,pass.depth_height,pass.depth_format,pass.bind,pass.layers,
                        (unsigned long long)pass.clears,(unsigned long long)pass.draws,(unsigned long long)pass.vertices,
                        (unsigned long long)pass.instances,(unsigned long long)pass.patch_draws,(unsigned long long)pass.indirect,pass.max_indices);
                    ++printed;
                }
                fprintf(stderr,"PREY_WORLD_MORE frame=%llu bindings=%zu hits=%zu heavy=%u printed=%u\n",
                    (unsigned long long)f.frame,f.passes.size(),hits.size(),heavy_n,printed);
            } else {
                for(const DrawPass& pass:f.passes) {
                    if((pass.draws||pass.clears) && printed<64) {
                        fprintf(stderr,"FP_DRAW_PASS frame=%llu index=%u target=%ux%u format=%u views=%u depth=%ux%u depth_clears=%llu draws=%llu vertices=%llu instances=%llu patch_draws=%llu indirect=%llu\n",
                            (unsigned long long)f.frame,index,pass.width,pass.height,pass.format,pass.views,pass.depth_width,pass.depth_height,
                            (unsigned long long)pass.clears,(unsigned long long)pass.draws,(unsigned long long)pass.vertices,
                            (unsigned long long)pass.instances,(unsigned long long)pass.patch_draws,(unsigned long long)pass.indirect);
                        ++printed;
                    }
                    ++index;
                }
            }
            std::vector<std::pair<uint64_t,uint32_t>> order;
            for(const auto& mesh:f.meshes)order.emplace_back(uint64_t(mesh.first)*mesh.second.instances,mesh.first);
            std::sort(order.begin(),order.end(),[](const auto& a,const auto& b){return a.first>b.first;});
            for(size_t i=0;i<order.size()&&i<40;++i) {
                const DrawMesh& mesh=f.meshes[order[i].second];
                fprintf(stderr,"FP_DRAW_MESH frame=%llu rank=%zu indices=%u draws=%llu instances=%llu vertices=%llu\n",(unsigned long long)f.frame,i,
                    order[i].second,(unsigned long long)mesh.draws,(unsigned long long)mesh.instances,(unsigned long long)order[i].first);
            }
        }
        f.passes.clear();f.meshes.clear();f.dispatches=0;
    }
    return false;
}
}
namespace {
/* Diagnostic (debug.fp.frames=1): where a long frame comes from, seen from the render thread.
 * interval = time between two Present calls; present = time inside the previous Present (DXVK,
 * frame latency, swap chain); pace = sleep of the frame limiter; the rest is the frame itself, of
 * which cpu is the render thread's own CPU time - a frame whose rest is much longer than cpu was
 * waiting for the main thread.  Frames over 19 ms are logged one by one, a histogram every 600. */
struct FrameTimer {
    uint64_t begin=0,present=0,pace=0,cpu=0,frame=0,histogram[6]={0},sum_present=0,sum_pace=0,sum_cpu=0,sum_interval=0;
    static uint64_t clock(clockid_t id){struct timespec t;clock_gettime(id,&t);return uint64_t(t.tv_sec)*1000000000ull+uint64_t(t.tv_nsec);}
    static bool enabled() {
        static const bool on=[]{char value[PROP_VALUE_MAX]={0};return __system_property_get("debug.fp.frames",value)>0&&value[0]=='1';}();
        return on;
    }
    /* Called when Present is entered, before the frame limiter. */
    void enter() {
        uint64_t now=clock(CLOCK_MONOTONIC),cpu_now=clock(CLOCK_THREAD_CPUTIME_ID);
        if(begin) {
            uint64_t interval=now-begin,used=cpu_now-cpu,rest=interval>present+pace?interval-present-pace:0;
            ++frame;sum_interval+=interval;sum_present+=present;sum_pace+=pace;sum_cpu+=used;
            unsigned bucket=interval<15000000?0:interval<17500000?1:interval<20000000?2:interval<25000000?3:interval<33400000?4:5;
            ++histogram[bucket];
            if(interval>=19000000&&frame>300)
                fprintf(stderr,"FP_FRAME_SPIKE frame=%llu interval_ms=%.1f present_ms=%.1f pace_ms=%.1f rest_ms=%.1f render_cpu_ms=%.1f\n",
                    (unsigned long long)frame,interval/1e6,present/1e6,pace/1e6,rest/1e6,used/1e6);
            if(frame%600==0) {
                fprintf(stderr,"FP_FRAME_TIMES frames=%llu mean_interval_ms=%.2f mean_present_ms=%.2f mean_pace_ms=%.2f mean_render_cpu_ms=%.2f "
                    "under15=%llu to17_5=%llu to20=%llu to25=%llu to33=%llu over33=%llu\n",(unsigned long long)frame,sum_interval/6e8,sum_present/6e8,
                    sum_pace/6e8,sum_cpu/6e8,(unsigned long long)histogram[0],(unsigned long long)histogram[1],(unsigned long long)histogram[2],
                    (unsigned long long)histogram[3],(unsigned long long)histogram[4],(unsigned long long)histogram[5]);
                for(uint64_t& h:histogram)h=0;
                sum_interval=sum_present=sum_pace=sum_cpu=0;
            }
        }
        begin=now;cpu=cpu_now;present=pace=0;
    }
};
thread_local FrameTimer frame_timer;
struct PresentScope {
    uint64_t start=0;
    explicit PresentScope(bool active){if(active)start=FrameTimer::clock(CLOCK_MONOTONIC);}
    ~PresentScope(){if(start)frame_timer.present=FrameTimer::clock(CLOCK_MONOTONIC)-start;}
};
}
void optional_interface_call(CPU* c, Kind kind, unsigned slot) {
    Proxy& object=proxy(arg(c,0));
    if (kind==Kind::ID3D11Multithread) {
        /* DXVK returns ID3D10Multithread. The four methods share ID3D11Multithread's slots. */
        auto* mt=reinterpret_cast<ID3D11Multithread*>(object.native);
        switch (slot) {
        case 3: mt->Enter(); c->rax=0; return;
        case 4: mt->Leave(); c->rax=0; return;
        case 5: {
            int enable=arg(c,1)!=0;
            int previous=mt->SetMultithreadProtected(enable)!=0;
            static int logged;
            if (logged<4) { fprintf(stderr,"D3D11_MULTITHREAD enable=%d previous=%d\n",enable,previous); ++logged; }
            c->rax=uint64_t(previous); return;
        }
        case 6: c->rax=mt->GetMultithreadProtected()?1u:0u; return;
        default: trap("unimplemented COM method",kind,slot);
        }
    }
    /* Guest BeginEvent/SetMarker take only a name. DXVK's native methods take a color too,
     * so calling them would read a garbage wide string. Markers are optional; report inactive. */
    if (kind==Kind::ID3DUserDefinedAnnotation) {
        static int logged;
        if (logged<4) { fprintf(stderr,"D3D11_ANNOTATION slot=%u method=%s\n",slot,slot_names[unsigned(kind)][slot]); ++logged; }
        c->rax=0; return;
    }
    trap("unimplemented COM method",kind,slot);
}
/* save-c1-90: RenderThread sat at 0x181082925, which is GetData in a loop that
 * retries every non-zero HRESULT. The caller passes a 4-byte buffer and only
 * tests eax, so a timestamp/occlusion query (data size 8) comes back
 * E_INVALIDARG forever, and a Vulkan event that never signals comes back
 * S_FALSE forever. Either one freezes the loading card with present delta 0.
 * Ask DXVK for the real size, flush once, and if that query type still has
 * not completed after a short wait, report it done so the frame can end.
 * Map still waits on the resource, so an early event does not skip that sync. */
static uint64_t query_now_ns() {
    timespec t{};
    clock_gettime(CLOCK_MONOTONIC, &t);
    return uint64_t(t.tv_sec) * 1000000000ull + uint64_t(t.tv_nsec);
}
static int query_type_of(ID3D11Asynchronous* async, UINT* want) {
    *want = async->GetDataSize();
    ID3D11Query* query = nullptr;
    if (FAILED(async->QueryInterface(__uuidof(ID3D11Query), reinterpret_cast<void**>(&query))) || !query)
        return -1;
    D3D11_QUERY_DESC desc{};
    query->GetDesc(&desc);
    query->Release();
    return int(desc.Query);
}
static void query_synthesize(int type, void* dst, UINT size) {
    uint8_t buf[128] = {};
    switch (type) {
    case D3D11_QUERY_OCCLUSION:
        *reinterpret_cast<uint64_t*>(buf) = uint64_t(1) << 20;
        break;
    case D3D11_QUERY_TIMESTAMP: {
        /* Back-to-back reads must not share a tick. A zero delta makes the
         * engine divide by zero when it turns the pair into a duration. */
        static uint64_t last_tick;
        uint64_t now = query_now_ns();
        if (now <= last_tick) now = last_tick + 1000000ull;
        last_tick = now;
        *reinterpret_cast<uint64_t*>(buf) = now;
        break;
    }
    case D3D11_QUERY_TIMESTAMP_DISJOINT: {
        auto* data = reinterpret_cast<D3D11_QUERY_DATA_TIMESTAMP_DISJOINT*>(buf);
        data->Frequency = 1000000000ull;
        data->Disjoint = FALSE;
        break;
    }
    case D3D11_QUERY_SO_OVERFLOW_PREDICATE:
    case D3D11_QUERY_SO_OVERFLOW_PREDICATE_STREAM0:
    case D3D11_QUERY_SO_OVERFLOW_PREDICATE_STREAM1:
    case D3D11_QUERY_SO_OVERFLOW_PREDICATE_STREAM2:
    case D3D11_QUERY_SO_OVERFLOW_PREDICATE_STREAM3:
        *reinterpret_cast<BOOL*>(buf) = FALSE;
        break;
    default:
        /* EVENT and occlusion predicates: signaled / visible. */
        *reinterpret_cast<BOOL*>(buf) = TRUE;
        break;
    }
    if (dst && size) memcpy(dst, buf, size < sizeof buf ? size : sizeof buf);
}
static HRESULT query_read(ID3D11DeviceContext* context, ID3D11Asynchronous* async,
                          void* guest, UINT guest_size, UINT flags, UINT want) {
    if (want && guest_size && want != guest_size && want <= 256) {
        uint8_t local[256] = {};
        HRESULT hr = context->GetData(async, local, want, flags);
        if (hr == S_OK && guest) memcpy(guest, local, guest_size < want ? guest_size : want);
        return hr;
    }
    return context->GetData(async, guest_size ? guest : nullptr, guest_size, flags);
}
/* Begin/End of a non-event query must not reach Vulkan. GetData for the
 * same types is answered in prey_context_get_data. Returning 0 leaves the
 * real DXVK method in place for EVENT queries. */
static int prey_query_skip_gpu(CPU* c) {
    if (!arg(c, 1)) return 0;
    Native<ID3D11Asynchronous> async(arg(c, 1));
    if (!async.p) return 0;
    UINT want = 0;
    int type = query_type_of(async.p, &want);
    if (type <= 0 || type > 15) return 0;
    static int logged[16];
    if (logged[type] < 2) {
        ++logged[type];
        fprintf(stderr, "PREY_QUERY_SKIP type=%d\n", type);
    }
    c->rax = 0;
    return 1;
}
static void prey_context_get_data(CPU* c) {
    static int entered;
    static int resize_logs;
    static int unstick_logs;
    static std::atomic<int> unstick_total{0};
    static int gave_up[16];
    static int real_ok[16];
    static std::mutex stall_mu;
    struct Stall { void* key; uint64_t start_ns; int spins; int flushed; };
    static Stall stalls[8] = {};
    if (entered < 1) {
        ++entered;
        fprintf(stderr, "PREY_GETDATA enter\n");
    }
    Native<ID3D11DeviceContext> context(arg(c, 0));
    if (!context.p || !arg(c, 1)) {
        c->rax = uint32_t(E_INVALIDARG);
        return;
    }
    Native<ID3D11Asynchronous> async(arg(c, 1));
    if (!async.p) {
        c->rax = uint32_t(E_INVALIDARG);
        return;
    }
    UINT guest_size = uint32_t(arg(c, 3));
    UINT want_cpu = 0;
    int type_cpu = query_type_of(async.p, &want_cpu);
    /* Adreno 735 lost the device while occlusion and timestamp queries were
     * in flight (save-c1-91, VK_ERROR_DEVICE_LOST). Those results are not
     * fences. Answer them on the CPU and never record them on the GPU.
     * EVENT stays a real Vulkan event; that is the loading-card wait. */
    if (type_cpu > 0 && type_cpu <= 15) {
        static int cpu_logs[16];
        void* out = guest_size ? win64_pointer(arg(c, 2), guest_size, 1) : nullptr;
        uint8_t local[128] = {};
        query_synthesize(type_cpu, local, sizeof local);
        if (out && guest_size) memcpy(out, local, guest_size < sizeof local ? guest_size : sizeof local);
        if (type_cpu < 16 && cpu_logs[type_cpu] < 2) {
            ++cpu_logs[type_cpu];
            fprintf(stderr, "PREY_GETDATA_CPU type=%d want=%u guest=%u\n", type_cpu, want_cpu, guest_size);
        }
        c->rax = 0;
        return;
    }
    UINT flags = uint32_t(arg(c, 4));
    void* guest = guest_size ? win64_pointer(arg(c, 2), guest_size, 1) : nullptr;
    /* Matching sizes return here with no QueryInterface. The stall path pays for the type. */
    uint64_t t0 = query_now_ns();
    HRESULT hr = context->GetData(async.p, guest_size ? guest : nullptr, guest_size, flags);
    UINT want = 0;
    int type = -1;
    if (hr != S_OK) {
        type = query_type_of(async.p, &want);
        if (want && guest_size && want != guest_size) {
            if (resize_logs < 4) {
                ++resize_logs;
                fprintf(stderr, "PREY_GETDATA resize type=%d want=%u guest=%u\n", type, want, guest_size);
            }
            hr = query_read(context.p, async.p, guest, guest_size, flags, want);
        }
    }
    if (hr == S_OK && unstick_total.load(std::memory_order_relaxed) > 0 && type < 0)
        type = query_type_of(async.p, &want);
    if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_HUNG || hr == DXGI_ERROR_DEVICE_RESET) {
        c->rax = uint32_t(hr);
        return;
    }
    bool flush_now = false;
    bool synthesize = false;
    int spins = 0;
    uint64_t waited_ns = 0;
    {
        std::lock_guard<std::mutex> lock(stall_mu);
        if (hr == S_OK) {
            if (type >= 0 && type < 16) { real_ok[type] = 1; gave_up[type] = 0; }
            for (Stall& s : stalls) if (s.key == async.p) s = Stall{};
        } else {
            Stall* slot = nullptr;
            Stall* spare = nullptr;
            for (Stall& s : stalls) {
                if (s.key == async.p) { slot = &s; break; }
                if (!s.key && !spare) spare = &s;
            }
            if (!slot) {
                slot = spare ? spare : &stalls[0];
                *slot = Stall{async.p, t0, 0, 0};
            }
            ++slot->spins;
            spins = slot->spins;
            waited_ns = t0 - slot->start_ns;
            uint64_t limit = (type >= 0 && type < 16 && gave_up[type] && !real_ok[type])
                ? 5000000ull : 50000000ull;
            if (!slot->flushed) flush_now = true;
            else if (waited_ns >= limit) synthesize = true;
        }
    }
    if (hr == S_OK) { c->rax = 0; return; }
    if (flush_now) {
        context->Flush();
        {
            std::lock_guard<std::mutex> lock(stall_mu);
            for (Stall& s : stalls) if (s.key == async.p) s.flushed = 1;
        }
        hr = query_read(context.p, async.p, guest, guest_size, flags, want);
        if (hr == S_OK) {
            std::lock_guard<std::mutex> lock(stall_mu);
            if (type >= 0 && type < 16) { real_ok[type] = 1; gave_up[type] = 0; }
            for (Stall& s : stalls) if (s.key == async.p) s = Stall{};
            c->rax = 0;
            return;
        }
    }
    if (synthesize && hr != DXGI_ERROR_DEVICE_REMOVED && hr != DXGI_ERROR_DEVICE_HUNG && hr != DXGI_ERROR_DEVICE_RESET) {
        query_synthesize(type, guest, guest_size);
        int n;
        {
            std::lock_guard<std::mutex> lock(stall_mu);
            if (type >= 0 && type < 16 && !real_ok[type]) gave_up[type] = 1;
            for (Stall& s : stalls) if (s.key == async.p) s = Stall{};
            n = unstick_total.fetch_add(1, std::memory_order_relaxed) + 1;
        }
        if (unstick_logs < 8 || (n % 64) == 0) {
            ++unstick_logs;
            fprintf(stderr, "PREY_GETDATA_UNSTICK type=%d prev=0x%08x spins=%d us=%llu n=%d\n",
                type, unsigned(hr), spins, (unsigned long long)(waited_ns / 1000ull), n);
        }
        c->rax = 0;
        return;
    }
    sched_yield();
    c->rax = uint32_t(hr);
}
/* Log the world pass that starts once the 256 shadow pool exists. Lines are
 * written before the D3D call so a DEVICE_LOST still leaves the last submit. */
struct PreyViewDesc { unsigned w=0, h=0, fmt=0; };
PreyViewDesc prey_view_desc(uint64_t guest, bool depth) {
    PreyViewDesc t;
    if (!guest) return t;
    ID3D11Resource* resource=nullptr;
    if (depth) {
        Native<ID3D11DepthStencilView> view(guest);
        if (view.p) view->GetResource(&resource);
    } else {
        Native<ID3D11RenderTargetView> view(guest);
        if (view.p) view->GetResource(&resource);
    }
    ID3D11Texture2D* texture=nullptr;
    if (resource && SUCCEEDED(resource->QueryInterface(__uuidof(ID3D11Texture2D), reinterpret_cast<void**>(&texture))) && texture) {
        D3D11_TEXTURE2D_DESC d={};
        texture->GetDesc(&d);
        t.w=d.Width; t.h=d.Height; t.fmt=unsigned(d.Format);
        texture->Release();
    }
    if (resource) resource->Release();
    return t;
}
void prey_hot_note(CPU* c, Kind kind, unsigned slot) {
    bool context = kind==Kind::ID3D11DeviceContext || kind==Kind::ID3D11DeviceContext1
        || kind==Kind::ID3D11DeviceContext2 || kind==Kind::ID3D11DeviceContext3
        || kind==Kind::ID3D11DeviceContext4;
    if (!context) return;
    static const unsigned topo_slot=context_slot("IASetPrimitiveTopology");
    static const unsigned targets=context_slot("OMSetRenderTargets");
    static const unsigned targets_uav=context_slot("OMSetRenderTargetsAndUnorderedAccessViews");
    static const unsigned draw_indexed=context_slot("DrawIndexed");
    static const unsigned draw=context_slot("Draw");
    static const unsigned draw_indexed_instanced=context_slot("DrawIndexedInstanced");
    static const unsigned draw_instanced=context_slot("DrawInstanced");
    static const unsigned dispatch_slot=context_slot("Dispatch");
    static const unsigned dispatch_indirect=context_slot("DispatchIndirect");
    static const unsigned ps_slot=context_slot("PSSetShader");
    static const unsigned hs_slot=context_slot("HSSetShader");
    static const unsigned ds_slot=context_slot("DSSetShader");
    static const unsigned gs_slot=context_slot("GSSetShader");
    static const unsigned cs_slot=context_slot("CSSetShader");
    static const unsigned execute_slot=context_slot("ExecuteCommandList");
    static const unsigned clear_depth=context_slot("ClearDepthStencilView");
    static const unsigned clear_uav_u=context_slot("ClearUnorderedAccessViewUint");
    static const unsigned clear_uav_f=context_slot("ClearUnorderedAccessViewFloat");
    struct Hot {
        unsigned depth_w=0, depth_h=0, depth_fmt=0;
        unsigned rt_w=0, rt_h=0, rt_fmt=0, rt_n=0, uav_n=0, topo=0, draws=0;
        uint64_t hs=0, ds=0, gs=0, cs=0;
        unsigned sig=0, logged_sig=~0u;
    };
    static thread_local Hot hot;
    auto guest_ret = [&]() { return (unsigned long long)rd64(c->rsp); };
    if (slot==ps_slot) {
        prey_bound_ps = arg(c,1);
        return;
    }
    static const unsigned vs_slot=context_slot("VSSetShader");
    if (slot==vs_slot) {
        prey_bound_vs = arg(c,1);
        return;
    }
    if (slot==topo_slot) {
        hot.topo=unsigned(arg(c,1));
        if (hot.topo>=33) {
            static std::atomic<int> n{0};
            int k=n.fetch_add(1, std::memory_order_relaxed);
            if (k<8)
                fprintf(stderr,"PREY_TOPO topology=%u ret=0x%llx\n", hot.topo, guest_ret());
        }
        return;
    }
    if (slot==hs_slot || slot==ds_slot || slot==gs_slot || slot==cs_slot) {
        uint64_t shader=arg(c,1);
        uint64_t* dest = slot==hs_slot ? &hot.hs : slot==ds_slot ? &hot.ds : slot==gs_slot ? &hot.gs : &hot.cs;
        if (*dest != shader) {
            *dest = shader;
            if (shader && prey_big_depth.load(std::memory_order_acquire)) {
                static std::atomic<int> n{0};
                int k=n.fetch_add(1, std::memory_order_relaxed);
                if (k<24)
                    fprintf(stderr,"PREY_STAGE slot=%u shader=0x%llx ret=0x%llx\n", slot, (unsigned long long)shader, guest_ret());
            }
        }
        return;
    }
    if (slot==dispatch_slot || slot==dispatch_indirect) {
        if (hot.cs && prey_bad_compute.load(std::memory_order_acquire)) {
            static std::atomic<int> n{0};
            int k=n.fetch_add(1, std::memory_order_relaxed);
            if (k<4)
                fprintf(stderr,"PREY_DISPATCH_SKIP n=%d x=%u y=%u z=%u indirect=%d ret=0x%llx\n",
                    k, unsigned(arg(c,1)), unsigned(arg(c,2)), unsigned(arg(c,3)),
                    slot==dispatch_indirect, guest_ret());
            prey_skip_dispatch_now = 1;
        }
        return;
    }
    if (!prey_big_depth.load(std::memory_order_acquire)) return;
    if (slot==execute_slot) {
        static std::atomic<int> n{0};
        int k=n.fetch_add(1, std::memory_order_relaxed);
        if (k<12)
            fprintf(stderr,"PREY_CMDLIST n=%d ret=0x%llx\n", k, guest_ret());
        return;
    }
}
void prey_note_special_shader(CPU* c, Kind kind, unsigned slot) {
    bool device = kind==Kind::ID3D11Device || kind==Kind::ID3D11Device1 || kind==Kind::ID3D11Device2
        || kind==Kind::ID3D11Device3 || kind==Kind::ID3D11Device4 || kind==Kind::ID3D11Device5;
    if (!device) return;
    const char* tag = slot==13 ? "gs" : slot==14 ? "gsso" : slot==16 ? "hs" : slot==17 ? "ds" : slot==18 ? "cs" : nullptr;
    if (!tag) return;
    std::atomic<int>* total = slot==16 ? &prey_shader_hs : slot==17 ? &prey_shader_ds : slot==18 ? &prey_shader_cs : &prey_shader_gs;
    int n = total->fetch_add(1, std::memory_order_relaxed);
    if (n>=6 && n!=50 && n!=500) return;
    uint64_t bytes = arg(c,2);
    uint64_t guest = arg(c,1);
    uint64_t hash = 1469598103934665603ull;
    size_t take = 0;
    if (bytes>=16 && bytes<64ull*1024ull*1024ull) take = bytes>64 ? 64 : size_t(bytes);
    if (guest && take) {
        if (const auto* p = ptr<const uint8_t>(guest, take, false)) {
            for (size_t i=0;i<take;++i) { hash ^= p[i]; hash *= 1099511628211ull; }
        }
    }
    if (slot==18 && bytes==25672 && hash==0xd9bbc6e9a150187full && prey_qcom_workarounds())
        prey_bad_compute.store(1, std::memory_order_release);
    int armed = prey_big_depth.load(std::memory_order_relaxed);
    fprintf(stderr,"PREY_SHADER kind=%s when=%s n=%d bytes=%llu hash=0x%llx ret=0x%llx\n",
        tag, armed?"late":"early", n, (unsigned long long)bytes, (unsigned long long)hash,
        (unsigned long long)rd64(c->rsp));
}
/* c1-104 reached frame 2 (62439 verts, max index 20679, bind 0x28) and
 * then lost the device. The stand-in was its own full-res storage image.
 * Keep a view so CreateUAV succeeds, but do not submit that image: the
 * stand-in is 1x1, clears of it are dropped, and binds are nulled.
 * wrap() does not AddRef; the view's create ref is the proxy ref. */
std::atomic<uintptr_t> prey_uav_stub_view[4]{};
void prey_remember_stub_view(ID3D11UnorderedAccessView* view) {
    uintptr_t p = reinterpret_cast<uintptr_t>(view);
    for (auto& slot : prey_uav_stub_view) {
        uintptr_t expected = 0;
        if (slot.compare_exchange_strong(expected, p, std::memory_order_release)) return;
        if (expected == p) return;
    }
}
bool prey_guest_is_stub_uav(uint64_t guest) {
    if (!guest) return false;
    Native<ID3D11UnorderedAccessView> view(guest);
    if (!view.p) return false;
    uintptr_t p = reinterpret_cast<uintptr_t>(view.p);
    for (auto& slot : prey_uav_stub_view)
        if (slot.load(std::memory_order_acquire) == p) return true;
    return false;
}
bool prey_rewrite_fp16_view(uint64_t resource_guest, uint64_t desc_guest) {
    if (!resource_guest || !desc_guest) return false;
    auto* fmt = ptr<uint32_t>(desc_guest);
    if (!fmt || *fmt != 10) return false;
    Native<ID3D11Texture2D> tex(resource_guest);
    if (!tex.p) return false;
    D3D11_TEXTURE2D_DESC d{};
    tex->GetDesc(&d);
    if (unsigned(d.Format) != 26) return false;
    *fmt = 26;
    static std::atomic<int> n{0};
    int k = n.fetch_add(1, std::memory_order_relaxed);
    if (k < 8)
        fprintf(stderr, "PREY_FP16_VIEW width=%u height=%u ret=0x%llx\n", d.Width, d.Height, 0ull);
    return true;
}
template<class Device>
void prey_create_rtv(CPU* c) {
    uint32_t saved = 0;
    if (auto* fmt = ptr<uint32_t>(arg(c, 2))) saved = *fmt;
    bool changed = prey_rewrite_fp16_view(arg(c, 1), arg(c, 2));
    invoke(c, &Device::CreateRenderTargetView);
    if (changed) {
        if (auto* fmt = ptr<uint32_t>(arg(c, 2))) *fmt = saved;
    }
}
template<class Device>
void prey_create_srv(CPU* c) {
    uint32_t saved = 0;
    if (auto* fmt = ptr<uint32_t>(arg(c, 2))) saved = *fmt;
    bool changed = prey_rewrite_fp16_view(arg(c, 1), arg(c, 2));
    invoke(c, &Device::CreateShaderResourceView);
    if (changed) {
        if (auto* fmt = ptr<uint32_t>(arg(c, 2))) *fmt = saved;
    }
}
template<class Device>
void prey_create_ps(CPU* c) {
    uint64_t nbytes = arg(c, 2);
    uint64_t bc = arg(c, 1);
    uint64_t hash = 1469598103934665603ull;
    size_t take = 0;
    if (nbytes >= 16 && nbytes < 1024ull * 1024ull) take = size_t(nbytes);
    if (bc && take) {
        if (const auto* p = ptr<const uint8_t>(bc, take, false)) {
            for (size_t i = 0; i < take; ++i) { hash ^= p[i]; hash *= 1099511628211ull; }
        }
    }
    invoke(c, &Device::CreatePixelShader, counts({{1, size_t(arg(c, 2))}}));
    uint64_t outp = arg(c, 4);
    uint64_t shader = outp ? read64(outp) : 0;
    if (SUCCEEDED(static_cast<HRESULT>(uint32_t(c->rax))) && shader)
        prey_ps_store(shader, hash, uint32_t(nbytes > 0xffffffffull ? 0 : nbytes));
}
template<class Device>
void prey_create_vs(CPU* c) {
    uint64_t nbytes = arg(c, 2);
    uint64_t bc = arg(c, 1);
    uint64_t hash = 1469598103934665603ull;
    size_t take = 0;
    if (nbytes >= 16 && nbytes < 1024ull * 1024ull) take = size_t(nbytes);
    if (bc && take) {
        if (const auto* p = ptr<const uint8_t>(bc, take, false)) {
            for (size_t i = 0; i < take; ++i) { hash ^= p[i]; hash *= 1099511628211ull; }
        }
    }
    invoke(c, &Device::CreateVertexShader, counts({{1, size_t(arg(c, 2))}}));
    uint64_t outp = arg(c, 4);
    uint64_t shader = outp ? read64(outp) : 0;
    if (SUCCEEDED(static_cast<HRESULT>(uint32_t(c->rax))) && shader)
        prey_vs_store(shader, hash, uint32_t(nbytes > 0xffffffffull ? 0 : nbytes));
}
template<class Device>
void prey_create_uav(CPU* c) {
    invoke(c, &Device::CreateUnorderedAccessView);
    if (SUCCEEDED(static_cast<HRESULT>(uint32_t(c->rax)))) return;
    uint64_t resource_guest = arg(c, 1);
    uint64_t out_guest = arg(c, 3);
    if (!resource_guest || !out_guest) return;
    Native<ID3D11Texture2D> tex(resource_guest);
    if (!tex.p) return;
    D3D11_TEXTURE2D_DESC d{};
    tex->GetDesc(&d);
    unsigned scene_fmt = unsigned(d.Format);
    if ((scene_fmt != 10 && scene_fmt != 26) || d.Width < 2000 || d.Height < 700) return;
    if (d.BindFlags & D3D11_BIND_UNORDERED_ACCESS) return;
    ID3D11Device* device = nullptr;
    tex->GetDevice(&device);
    if (!device) return;
    D3D11_TEXTURE2D_DESC stub{};
    stub.Width = 1;
    stub.Height = 1;
    stub.MipLevels = 1;
    stub.ArraySize = 1;
    stub.Format = d.Format;
    stub.SampleDesc.Count = 1;
    stub.Usage = D3D11_USAGE_DEFAULT;
    stub.BindFlags = D3D11_BIND_UNORDERED_ACCESS | D3D11_BIND_SHADER_RESOURCE;
    ID3D11Texture2D* scratch = nullptr;
    HRESULT hr = device->CreateTexture2D(&stub, nullptr, &scratch);
    if (FAILED(hr) || !scratch) {
        device->Release();
        static std::atomic<int> fails{0};
        if (fails.fetch_add(1, std::memory_order_relaxed) < 4)
            fprintf(stderr, "PREY_UAV_STUB_FAIL stage=tex hr=0x%08x\n", unsigned(hr));
        return;
    }
    ID3D11UnorderedAccessView* view = nullptr;
    const auto* desc = ptr<const D3D11_UNORDERED_ACCESS_VIEW_DESC>(arg(c, 2));
    hr = device->CreateUnorderedAccessView(scratch, desc, &view);
    if (FAILED(hr) || !view) {
        view = nullptr;
        hr = device->CreateUnorderedAccessView(scratch, nullptr, &view);
    }
    scratch->Release();
    device->Release();
    if (FAILED(hr) || !view) {
        if (view) view->Release();
        static std::atomic<int> fails{0};
        if (fails.fetch_add(1, std::memory_order_relaxed) < 4)
            fprintf(stderr, "PREY_UAV_STUB_FAIL stage=view hr=0x%08x\n", unsigned(hr));
        return;
    }
    prey_remember_stub_view(view);
    uint64_t guest = wrap(static_cast<IUnknown*>(view), Kind::ID3D11UnorderedAccessView);
    write64(out_guest, guest);
    c->rax = 0;
    static std::atomic<int> logged{0};
    if (logged.fetch_add(1, std::memory_order_relaxed) < 8)
        fprintf(stderr, "PREY_UAV_STUB width=%u height=%u format=%u stub=%ux%u guest=0x%llx ret=0x%llx\n",
            d.Width, d.Height, scene_fmt, stub.Width, stub.Height,
            (unsigned long long)guest, (unsigned long long)rd64(c->rsp));
}
extern "C" int win64_d3d11_dispatch(CPU* c, uint64_t target) {
    if (target<SENTINEL || target>=SENTINEL+unsigned(Kind::Count)*STRIDE*8 || (target-SENTINEL)%8) return 0;
    unsigned number=unsigned((target-SENTINEL)/8), slot=number%STRIDE;
    Kind kind=static_cast<Kind>(number/STRIDE);
    { Proxy& object=proxy(arg(c,0));
      if (kind!=object.kind || slot>=slot_counts[unsigned(kind)]) trap("sentinel/vtable kind mismatch",kind,slot);
    }
    if (prey_diag()) {
        prey_hot_note(c, kind, slot);
        prey_note_special_shader(c, kind, slot);
    }
    if (geometry::draws_active() || geometry::census_enabled()) {
        if (kind>=Kind::ID3D11DeviceContext1&&kind<=Kind::ID3D11DeviceContext4) geometry::context_call(c,slot);
        else if (kind==Kind::ID3D11DeviceContext) geometry::context_call(c,slot);
    }
    /* Present always: model detail can turn simplification back on after a frame of full meshes. */
    if ((kind==Kind::IDXGISwapChain||kind==Kind::IDXGISwapChain1)&&slot==8&&!(uint32_t(arg(c,2))&DXGI_PRESENT_TEST))
        geometry::present();
    if ((draw_stats_enabled() || (prey_diag() && prey_big_depth.load(std::memory_order_acquire))) && draw_stats(c,kind,slot)) return 1;
    if (prey_skip_dispatch_now) { prey_skip_dispatch_now = 0; c->rax = 0; return 1; }
    if (slot<3) { unknown(c,slot); return 1; }
    if (kind==Kind::ID3D11Multithread || kind==Kind::ID3DUserDefinedAnnotation) {
        optional_interface_call(c,kind,slot); return 1;
    }
    static const unsigned copy_slot=[]{unsigned k=unsigned(Kind::ID3D11DeviceContext);
        for(unsigned i=0;i<slot_counts[k];++i)if(!strcmp(slot_names[k][i],"CopyResource"))return i;return ~0u;}();
    if (kind==Kind::ID3D11DeviceContext && slot==copy_slot && readback_copy(c)) return 1;
    bool presenting=(kind==Kind::IDXGISwapChain||kind==Kind::IDXGISwapChain1)&&slot==8&&!(uint32_t(arg(c,2))&DXGI_PRESENT_TEST);
    bool timed=presenting&&FrameTimer::enabled();
    if (presenting) {
        if (timed) frame_timer.enter();
        if (frostpunk_thread_placement_frame) frostpunk_thread_placement_frame();
        uint64_t before=timed?FrameTimer::clock(CLOCK_MONOTONIC):0;
        if (frostpunk_android_frame_pace) frostpunk_android_frame_pace();
        if (timed) frame_timer.pace=FrameTimer::clock(CLOCK_MONOTONIC)-before;
    }
    PresentScope present_scope(timed);
    static const unsigned get_data_slot = []{unsigned k=unsigned(Kind::ID3D11DeviceContext);
        for(unsigned i=0;i<slot_counts[k];++i)if(!strcmp(slot_names[k][i],"GetData"))return i;return ~0u;}();
    static const unsigned begin_slot = []{unsigned k=unsigned(Kind::ID3D11DeviceContext);
        for(unsigned i=0;i<slot_counts[k];++i)if(!strcmp(slot_names[k][i],"Begin"))return i;return ~0u;}();
    static const unsigned end_slot = []{unsigned k=unsigned(Kind::ID3D11DeviceContext);
        for(unsigned i=0;i<slot_counts[k];++i)if(!strcmp(slot_names[k][i],"End"))return i;return ~0u;}();
    bool device_context = kind == Kind::ID3D11DeviceContext || kind == Kind::ID3D11DeviceContext1
        || kind == Kind::ID3D11DeviceContext2 || kind == Kind::ID3D11DeviceContext3
        || kind == Kind::ID3D11DeviceContext4;
    if (device_context && (slot == begin_slot || slot == end_slot) && prey_query_skip_gpu(c)) return 1;
    if (device_context && slot == get_data_slot) {
        prey_context_get_data(c);
        return 1;
    }
    struct UavBlankRestore {
        struct Item { uint64_t addr, value; };
        Item items[8]{};
        unsigned n = 0;
        void consider(uint64_t list, uint32_t count) {
            if (!list || !count || count > 64) return;
            for (uint32_t i = 0; i < count && n < 8; ++i) {
                uint64_t guest = read64(list + uint64_t(i) * 8ull);
                if (!guest || !prey_guest_is_stub_uav(guest)) continue;
                uint64_t addr = list + uint64_t(i) * 8ull;
                items[n++] = Item{addr, guest};
                write64(addr, 0);
            }
        }
        ~UavBlankRestore() {
            for (unsigned i = 0; i < n; ++i) write64(items[i].addr, items[i].value);
        }
    };
    if (device_context) {
        static const unsigned cs_uav = context_slot("CSSetUnorderedAccessViews");
        static const unsigned om_uav = context_slot("OMSetRenderTargetsAndUnorderedAccessViews");
        static const unsigned clear_u = context_slot("ClearUnorderedAccessViewUint");
        static const unsigned clear_f = context_slot("ClearUnorderedAccessViewFloat");
        if ((slot == clear_u || slot == clear_f) && prey_guest_is_stub_uav(arg(c, 1))) {
            static std::atomic<int> logs{0};
            if (logs.fetch_add(1, std::memory_order_relaxed) < 8)
                fprintf(stderr, "PREY_UAV_HOLD op=clear slot=%u ret=0x%llx\n",
                    slot, (unsigned long long)rd64(c->rsp));
            c->rax = 0;
            return 1;
        }
    }
    UavBlankRestore uav_hold;
    if (device_context) {
        static const unsigned cs_uav = context_slot("CSSetUnorderedAccessViews");
        static const unsigned om_uav = context_slot("OMSetRenderTargetsAndUnorderedAccessViews");
        if (slot == cs_uav) uav_hold.consider(arg(c, 3), uint32_t(arg(c, 2)));
        if (slot == om_uav) uav_hold.consider(arg(c, 6), uint32_t(arg(c, 5)));
        if (uav_hold.n) {
            static std::atomic<int> logs{0};
            if (logs.fetch_add(1, std::memory_order_relaxed) < 8)
                fprintf(stderr, "PREY_UAV_HOLD op=unbind n=%u slot=%u ret=0x%llx\n",
                    uav_hold.n, slot, (unsigned long long)rd64(c->rsp));
        }
    }
    switch (kind) {
#include "bridge_dispatch.inc"
    case Kind::Count: break;
    }
    trap("unimplemented COM method",kind,slot);
}
