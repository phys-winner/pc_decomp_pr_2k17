/* Native Vulkan rendering device of the Prey port: ABI between the runtime (libprey_app.so,
 * android/vulkan/rdvk_runtime.c) and the backend library (libprey_rdvk.so, android/vulkan/lib).
 *
 * The library is a fork of Frostpunk's (frostpunk/android/vulkan, wiki note 22).  Prey reaches it
 * through the COM layer only, in the order the note recommends: D3D11CreateDevice and
 * CreateDXGIFactory of the guest return objects of the library, and every call through their
 * vtables (sentinel addresses RDVK_SENTINEL + (kind * 256 + slot) * 8) comes to
 * prey_rdvk_dispatch at the top of win64_dispatch_dynamic.  CryEngine's deferred contexts
 * (r_MultiThreadedDrawing) record into command lists that the immediate context replays.
 * Hooks on CryEngine's own render functions can come later through the same library.
 */
#pragma once
#include <stdint.h>
#include <stddef.h>
#include "cpu64.h"

#include "rdvk_memory.h"

#define RDVK_ABI 110
#define RDVK_HOOK_MAX 256
#define RDVK_SENTINEL UINT64_C(0xE6100000)
#define RDVK_SENTINEL_BYTES UINT64_C(0x100000)

typedef void (*rdvk_fn)(CPU *);

enum rdvk_playtest_work { RDVK_PT_DRAW, RDVK_PT_WARM, RDVK_PT_TEX };
typedef struct rdvk_host {
    uint32_t abi, size;
    /* Services of the runtime. */
    void (*log)(const char *line);
    void (*render_log)(const char *line);
    void *(*vk_get_instance_proc_addr)(void);           /* PFN_vkGetInstanceProcAddr of the chosen driver */
    void *(*window_acquire)(uint64_t hwnd, uint64_t *generation); /* ANativeWindow*, acquired */
    void (*window_release)(void *window);
    rdvk_fn (*static_target)(uint64_t va);               /* lifted function of a guest VA */
    void (*dispatch)(CPU *c, uint64_t va);               /* full guest call dispatch */
    uint64_t (*guest_alloc)(size_t bytes, int zero);
    void (*guest_free)(uint64_t address);
    const char *files_dir;
    int (*display_mode)(uint32_t *width, uint32_t *height, uint32_t *refresh);
    void (*frame_pace)(void);
    void (*present_result)(int32_t result);
    void (*present_accepted)(void);                      /* a frame reached the window */
    int (*geometry_detail)(void);                        /* "Model detail": 0 auto, 1 full, 2..5 coarser */
    void (*frame_draws)(uint32_t draws);                 /* draws of the frame just presented (GameActivity's play detection) */
    /* The selected renderer failed (the launcher's renderer failure policy, renderer_failure.h): it did not
     * start (device_lost 0) or the GPU device was lost (1). Records it, hands it to the launcher, ends the process. */
    void (*renderer_failed)(const char *reason, int device_lost);
    /* The texture cache (texcache.h): the BC source classes (1 << prey_texcache::Src) served from it and the
     * top mips its files leave out; the runtime gives those textures that many skipped mips (prey_texture_skip_mips). */
    void (*texture_limits)(uint32_t classes, uint32_t skip_mips);
    void (*present_serial)(uint64_t serial);
    void (*gpu_time)(uint64_t present_serial, uint64_t ns);
    void (*playtest_work)(uint32_t kind, uint64_t ns);
    int (*in_gameplay)(void);
    void (*level_name)(char*, size_t);
    int (*render_percent)(void);
    void (*graphics_snapshot)(char*, size_t);
    const prey_memory_budget *budget;
    rdvk_memory_stats *memory_stats;
    uint64_t (*warm_little)(int pin);
    int (*world_drawing)(void);   /* 1 while recent frames drew the world */
    uint32_t (*screenshot_take)(void);
    int (*screenshot_valid)(uint32_t);
    void (*screenshot_pixels)(uint32_t, const unsigned char*, size_t, unsigned, unsigned, unsigned, const char*);
} rdvk_host;

typedef struct rdvk_library {
    uint32_t abi, size;
    /* 0 keeps the D3D11 path (DXVK). */
    int (*init)(const rdvk_host *host);
    /* COM call on a library object (target in the sentinel range); 1 when handled. */
    int (*com_dispatch)(CPU *c, uint64_t target);
    /* A d3d11.dll / dxgi.dll export called by the guest (D3D11CreateDevice, CreateDXGIFactory1...):
     * 1 when handled, the result in rax. */
    int (*import_call)(CPU *c, const char *dll, const char *name);
    void (*clean_exit)(void);
    void (*screenshot_retire)(void);
} rdvk_library;

#ifdef __cplusplus
extern "C" {
#endif
/* Exported by libprey_rdvk.so. */
const rdvk_library *prey_rdvk_library(void);
/* Runtime side (libprey_app.so). */
int prey_rdvk_active(void);
int prey_rdvk_dispatch(CPU *c, uint64_t target);
int prey_rdvk_import(CPU *c, const char *dll, const char *name);
void prey_rdvk_clean_exit(void);
void prey_rdvk_screenshot_retire(void);
#ifdef __cplusplus
}
#endif
