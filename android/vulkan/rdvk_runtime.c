/* Runtime side of the native Vulkan rendering device (see rdvk_abi.h).
 *
 * Bootstrap selects the Vulkan driver and loads this backend before running guest code.
 * There is no alternative rendering backend.
 *
 * Development builds load files/rdvk-dev/libprey_rdvk.so instead of the APK copy when
 * debug.prey.rdvk_dev=1 (tools/build_rdvk.py push SERIAL).
 */
#include <dlfcn.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/system_properties.h>
#include <unistd.h>
#include "rdvk_abi.h"
#include "rdvk_runtime.h"
#include "prey_playtest.h"
#include "win64.h"
#include "win64_window.h"
#include "prey_screenshot.h"

struct VkPresentInfoKHR;
void (*frostpunk_static_target(uint64_t target))(CPU *);
void dispatch(CPU *c, uint64_t target);
void frostpunk_render_log(const char *line);
void frostpunk_render_present_result(int32_t result);
void prey_present_ok(const struct VkPresentInfoKHR *info);
_Noreturn void prey_renderer_failed(const char *reason, int device_lost);   /* android/host/prey_platform.c */
void prey_texture_cache_limits(uint32_t classes, uint32_t skip_mips);        /* android/host/prey_texture_limit.c */
uint64_t prey_sched_warm_little(int pin);
static const rdvk_library *library;
void prey_rdvk_screenshot_retire(void) { if(library && library->screenshot_retire)library->screenshot_retire(); }
void prey_rdvk_clean_exit(void) { if (library && library->clean_exit) library->clean_exit(); }
static int (*gpu_is_adreno8xx)(void);
static int (*ui_supported)(void);
int prey_rdvk_ui_supported(void) { return ui_supported ? ui_supported() : 0; }
/* Optional additive export: the checked rdvk_library ABI is unchanged. */
int rdvk_gpu_is_adreno8xx(void) {
    return gpu_is_adreno8xx ? gpu_is_adreno8xx() : 0;
}
static rdvk_host host;
static PFN_vkGetInstanceProcAddr gipa;
static uint32_t display_width, display_height;

static int host_display_mode(uint32_t *width, uint32_t *height, uint32_t *refresh) {
    *width = display_width;
    *height = display_height;
    *refresh = 60;
    return display_width && display_height;
}

static void host_log(const char *line) { fprintf(stderr, "%s\n", line); fflush(stderr); }
static void host_render_log(const char *line) { frostpunk_render_log(line); }
static void *host_gipa(void) { return (void *)gipa; }
static rdvk_fn host_static_target(uint64_t va) { return frostpunk_static_target(va); }
static void host_dispatch(CPU *c, uint64_t va) { dispatch(c, va); }
static void host_present_result(int32_t result) { frostpunk_render_present_result(result); }
static void host_present_accepted(void) { prey_present_ok(NULL); }
static void *host_window_acquire(uint64_t hwnd, uint64_t *generation) { return win64_window_acquire(hwnd, generation); }
static void host_window_release(void *window) { win64_window_release((ANativeWindow *)window); }

/* Model detail of the launcher (PORT_OPTION_MODEL_DETAIL), debug.prey.geometry overrides it. */
static int host_geometry_detail(void) {
    static int level = -1;
    if (level >= 0) return level;
    char value[PROP_VALUE_MAX] = {0};
    const char *text = __system_property_get("debug.prey.geometry", value) > 0 && value[0] ? value : getenv("PORT_OPTION_MODEL_DETAIL");
    static const char *const names[] = {"auto", "full", "high", "medium", "low", "lowest"};
    int found = 1;
    if (text && *text) {
        for (int i = 0; i < 6; ++i) if (!strcasecmp(text, names[i])) found = i;
        if (text[0] >= '0' && text[0] <= '5' && !text[1]) found = text[0] - '0';
    }
    level = found;
    return level;
}

void prey_ui_frame_draws(uint32_t draws);   /* android/app/app.c */
typedef uint64_t (*shader_progress_fn)(void);
static shader_progress_fn shader_progress_read;
uint64_t prey_shader_progress_snapshot(void) {
    shader_progress_fn read = __atomic_load_n(&shader_progress_read, __ATOMIC_ACQUIRE);
    return read ? read() : 0;
}
static const rdvk_library *entry_of(void *handle) {
    const rdvk_library *(*entry)(void) = handle ? (const rdvk_library *(*)(void))dlsym(handle, "prey_rdvk_library") : NULL;
    const rdvk_library *candidate = entry ? entry() : NULL;
    if (candidate && candidate->abi == RDVK_ABI && candidate->size == sizeof(rdvk_library)) {
        ui_supported = (int (*)(void))dlsym(handle,"rdvk_ui_supported");
        if (!ui_supported) fprintf(stderr,"RDVK_UISCALE_FALLBACK reason=backend_export old_path=1\n");
        gpu_is_adreno8xx = (int (*)(void))dlsym(handle, "rdvk_gpu_is_adreno8xx");
        __atomic_store_n(&shader_progress_read, (shader_progress_fn)dlsym(handle, "rdvk_shader_progress"), __ATOMIC_RELEASE);
    }
    return candidate && candidate->abi == RDVK_ABI && candidate->size == sizeof(rdvk_library) ? candidate : NULL;
}

static const char *files_dir(void) {
    const char *files = getenv("PREY_FILES_DIR");
    return files && *files ? files : "/data/data/com.prey.staticrecomp/files";
}

static const rdvk_library *open_library(char *where, size_t size) {
    char value[PROP_VALUE_MAX] = {0};
    if (__system_property_get("debug.prey.rdvk_dev", value) > 0 && value[0] == '1') {
        char path[512];
        snprintf(path, sizeof(path), "%s/rdvk-dev/libprey_rdvk.so", files_dir());
        if (!access(path, R_OK)) {
            void *handle = dlopen(path, RTLD_NOW | RTLD_LOCAL);
            const rdvk_library *candidate = entry_of(handle);
            if (candidate) { snprintf(where, size, "%s", path); return candidate; }
            fprintf(stderr, "RDVK_DEV_LIBRARY_UNUSABLE %s %s; trying the APK library\n", path, handle ? "abi/entry" : dlerror());
            if (handle) dlclose(handle);
        }
    }
    snprintf(where, size, "libprey_rdvk.so");
    void *handle = dlopen("libprey_rdvk.so", RTLD_NOW | RTLD_LOCAL);
    const rdvk_library *candidate = entry_of(handle);
    if (!candidate) {
        fprintf(stderr, "RDVK_UNAVAILABLE library=%s error=%s\n", where, handle ? "abi/entry" : dlerror());
        if (handle) dlclose(handle);
    }
    return candidate;
}

int prey_rdvk_configure(PFN_vkGetInstanceProcAddr get, uint32_t width, uint32_t height) {
    if (!get) return 0;
    gipa = get;
    display_width = width;
    display_height = height;
    char where[600] = {0};
    const rdvk_library *candidate = open_library(where, sizeof(where));
    if (!candidate) return 0;
    host.budget = &prey_budget;
    host.memory_stats = &prey_gpu_memory;
    host.abi = RDVK_ABI;
    host.size = sizeof(host);
    host.log = host_log;
    host.render_log = host_render_log;
    host.vk_get_instance_proc_addr = host_gipa;
    host.window_acquire = host_window_acquire;
    host.window_release = host_window_release;
    host.static_target = host_static_target;
    host.dispatch = host_dispatch;
    host.guest_alloc = win64_alloc;
    host.guest_free = win64_free;
    host.files_dir = files_dir();
    host.display_mode = host_display_mode;
    host.frame_pace = NULL;
    host.present_result = host_present_result;
    host.present_accepted = host_present_accepted;
    host.geometry_detail = host_geometry_detail;
    host.frame_draws = prey_ui_frame_draws;
    host.renderer_failed = prey_renderer_failed;
    host.texture_limits = prey_texture_cache_limits;
    host.present_serial = prey_present_serial;
    host.gpu_time = prey_pt_gpu_time;
    host.playtest_work = prey_pt_work;
    extern void prey_diag_level_name(char*, size_t);
    extern int prey_render_percent(void);
    host.level_name = prey_diag_level_name;
    extern void prey_diag_graphics(char*, size_t);
    host.graphics_snapshot = prey_diag_graphics;
    host.render_percent = prey_render_percent;
    host.in_gameplay = prey_pt_in_gameplay;
    extern int prey_world_drawing(void);
    host.world_drawing = prey_world_drawing;
    host.screenshot_take = prey_screenshot_take;
    host.screenshot_valid = prey_screenshot_valid;
    host.screenshot_pixels = prey_screenshot_pixels;
    host.warm_little = prey_sched_warm_little;
    if (!candidate->init(&host)) {
        fprintf(stderr, "RDVK_DECLINED library=%s\n", where);
        return 0;
    }
    library = candidate;
    fprintf(stderr, "RDVK_ACTIVE library=%s\n", where);
    fflush(stderr);
    return 1;
}

int prey_rdvk_import(CPU *c, const char *dll, const char *name) {
    if (strcasecmp(dll, "d3d11.dll") && strcasecmp(dll, "dxgi.dll")) return 0;
    if (!library) return 0;
    return library->import_call(c, dll, name);
}

int prey_rdvk_dispatch(CPU *c, uint64_t target) {
    if (target < RDVK_SENTINEL || target - RDVK_SENTINEL >= RDVK_SENTINEL_BYTES) return 0;
    if (!library) {
        fprintf(stderr, "STOP rdvk COM call without the library target=0x%" PRIx64 "\n", target);
        fflush(stderr);
        _Exit(73);
    }
    return library->com_dispatch(c, target);
}
