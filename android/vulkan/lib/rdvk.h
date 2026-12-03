/* libprey_rdvk.so internals shared by all translation units (fork of Frostpunk's libfrostpunk_rdvk.so). */
#pragma once
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>
#include "rdvk_abi.h"

namespace rdvk {
extern const rdvk_host* host;
inline const char* diagnostics_dir() {
    const char* dir = std::getenv("PREY_PORT_DIR");
    return dir ? dir : host->files_dir;
}
enum class Diag { IndexRange, Position, CopyBusy, UpdateBusy, StreamWrap, Pipeline, PipelineFallback, Shader, Texel, Src1, Dummy, VkError, Fence, Lost, Count };
void diag(Diag kind, const char* format, ...) __attribute__((format(printf, 2, 3)));
void diag_example(Diag kind, uint64_t n, const char* format, ...) __attribute__((format(printf, 3, 4)));
void diag_snapshot(const std::string& hardware);
void diag_poll();
void diag_level(bool periodic);
void diag_pass(const char* name);
void diag_draw(uint64_t vs, uint64_t ps, uint64_t pass, const char* kind);
void diag_failure(Diag kind, const char* what, int result);
void log(const char* format, ...) __attribute__((format(printf, 1, 2)));
[[noreturn]] void stop(const char* format, ...) __attribute__((format(printf, 1, 2)));
/* The selected renderer failed (launcher policy, renderer_failure.h): did not start before the first presented
 * frame (device_lost false) or VK_ERROR_DEVICE_LOST.  No fallback: the runtime records it, the launcher
 * offers the next renderer; the process ends. */
[[noreturn]] void renderer_failure(bool device_lost, const char* format, ...) __attribute__((format(printf, 2, 3)));
/* A frame reached the window (present accepted): later start-type failures are ordinary STOPs. */
bool any_present();
void note_present();
/* The last RDVK_GPU line (why Gpu::init refused the driver). */
const char* last_gpu_line();
std::string property(const char* name);
/* debug.prey.rdvk_swapfull / rdvk_scissorclamp / rdvk_copyclamp, each read once. Defaults off. */
struct RdvkGuards { bool swapfull = false, scissorclamp = false, copyclamp = false; };
const RdvkGuards& rdvk_guards();

/* d3d11.dll / dxgi.dll exports of the guest (D3D11CreateDevice, CreateDXGIFactory1...): 1 when handled. */
int import_call(CPU* c, const char* dll, const char* name);
/* COM call on one of our guest proxies; 1 when handled (the caller pops the return address). */
int com_call(CPU* c, uint64_t target);
void com_census_frame();
/* RGBA8 copy of a 2D texture for the game's photo (render thread); 0 or an HRESULT. */
uint32_t read_texture(uint64_t texture, uint32_t* width, uint32_t* height, uint32_t* format, uint8_t** rgba);

/* Guest memory is identity mapped (win64_pointer): guest addresses are host addresses. */
template <class T> inline T rd(uint64_t address) { T v; memcpy(&v, reinterpret_cast<const void*>(address), sizeof(T)); return v; }
template <class T> inline void wr(uint64_t address, T v) { memcpy(reinterpret_cast<void*>(address), &v, sizeof(T)); }
inline uint64_t rd64(uint64_t a) { return rd<uint64_t>(a); }
inline uint32_t rd32(uint64_t a) { return rd<uint32_t>(a); }
inline uint16_t rd16(uint64_t a) { return rd<uint16_t>(a); }
inline uint8_t rd8(uint64_t a) { return rd<uint8_t>(a); }
inline void wr64(uint64_t a, uint64_t v) { wr<uint64_t>(a, v); }
inline void wr32(uint64_t a, uint32_t v) { wr<uint32_t>(a, v); }
inline void wr8(uint64_t a, uint8_t v) { wr<uint8_t>(a, v); }

/* Win64 arguments of a hooked function: rcx, rdx, r8, r9, then the stack above the return
 * address and the 32-byte shadow space. */
inline uint64_t arg(CPU* c, unsigned i) {
    switch (i) { case 0: return c->rcx; case 1: return c->rdx; case 2: return c->r8; case 3: return c->r9; default: break; }
    return rd64(c->rsp + 40 + (i - 4) * 8);
}
inline float argf(CPU* c, unsigned i) {
    if (i < 4) { float f; memcpy(&f, &c->xmm[i], 4); return f; }
    uint32_t bits = uint32_t(arg(c, i)); float f; memcpy(&f, &bits, 4); return f;
}
/* Return from the hooked function: value in rax, pop the guest return address. */
inline void ret(CPU* c, uint64_t value) { c->rax = value; c->rsp += 8; }
inline void ret(CPU* c) { c->rsp += 8; }
inline void retf(CPU* c, float value) { memset(&c->xmm[0], 0, 16); memcpy(&c->xmm[0], &value, 4); c->rsp += 8; }

/* Call a guest function (engine allocator, engine helpers) from native code on the caller's
 * guest stack.  Volatile registers follow the Win64 ABI; the result is rax. */
uint64_t guest_call(CPU* c, uint64_t va, uint64_t a0 = 0, uint64_t a1 = 0, uint64_t a2 = 0, uint64_t a3 = 0);
}  // namespace rdvk
