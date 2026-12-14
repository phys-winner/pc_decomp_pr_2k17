/* Scoped Scaleform composition. CryEngine's 3D movie projection retains its
 * logical viewport; only the physical attachments/viewport are enlarged. */
#include "prey_edition.h"
#include "../vulkan/ui_scale.h"
#include <stdio.h>
#include <pthread.h>
#include <stdatomic.h>
#include <sys/system_properties.h>
static _Thread_local PreyUiScope ui_scope;
static int hook_valid;
extern int prey_screen_size(int *, int *);
extern int prey_render_scaled(int);
extern int64_t prey_last_present_ns;
static atomic_int ui_scaled_commands;
PreyUiScope prey_ui_scope_get(void) { return ui_scope; }
PreyUiScope prey_ui_scope_set(PreyUiScope value) { PreyUiScope old = ui_scope; ui_scope = value; return old; }
extern int prey_rdvk_ui_supported(void);
int prey_ui_hook_state(void) { return hook_valid && prey_rdvk_ui_supported(); }
int prey_ui_percent(void) {
    /* Each producer/render thread polls once per presented frame. */
    static _Thread_local int64_t cached_frame = -1;
    static _Thread_local int cached_percent;
    int64_t frame = __atomic_load_n(&prey_last_present_ns,__ATOMIC_RELAXED);
    if (frame == cached_frame) return cached_percent;
    char prop[PROP_VALUE_MAX] = {0};
    __system_property_get("debug.prey.ui_scale",prop);
    cached_frame = frame;
    return cached_percent = prey_ui_percent_value(getenv("PORT_OPTION_UI_RESOLUTION"),prop);
}
void prey_ui_init(void) {
    const PreyEditionDesc *e = prey_edition();
    static const unsigned char set[] = {0x48,0x8b,0xc4,0x48,0x89,0x58,0x08,0x48,0x89,0x68,0x10,0x48,0x89,0x70,0x18};
    static const unsigned char get[] = {0x0f,0x10,0x41,0x78,0x0f,0x11,0x02,0x0f,0x10,0x89,0x88,0,0,0,0x0f,0x11,0x4a,0x10,
        0x0f,0x10,0x81,0x98,0,0,0,0x0f,0x11,0x42,0x20,0x8b,0x81,0xa8,0,0,0,0x89,0x42,0x30,0xc3};
    static const unsigned char display[] = {0x40,0x55,0x56,0x48,0x81,0xec,0x68,0x03,0,0};
    static const unsigned char playback[] = {0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x6c,0x24,0x10,0x48,0x89,0x74,0x24,0x20,0x57,0x41,0x56,0x41,0x57,0x48,0x83,0xec,0x30};
    int addresses_valid = e->ui.flash_render_slot >= e->image_base && e->ui.flash_render_slot-e->image_base+16 <= e->image_bytes &&
        e->ui.playback >= e->image_base && e->ui.playback-e->image_base+sizeof playback <= e->image_bytes && e->ui.vtable >= e->image_base && e->ui.vtable-e->image_base+0x138 <= e->image_bytes &&
        e->ui.set_viewport >= e->image_base && e->ui.set_viewport-e->image_base+sizeof set <= e->image_bytes &&
        e->ui.get_viewport >= e->image_base && e->ui.get_viewport-e->image_base+sizeof get <= e->image_bytes &&
        e->ui.display >= e->image_base && e->ui.display-e->image_base+sizeof display <= e->image_bytes;
    const uint64_t *vt = addresses_valid ? (const uint64_t *)(uintptr_t)e->ui.vtable : NULL;
    int command_valid = e->ui.command_playback >= e->image_base &&
        e->ui.command_playback-e->image_base+5 <= e->image_bytes && e->ui.original_command_playback;
    if (command_valid) {
        const unsigned char *thunk = (const unsigned char *)(uintptr_t)e->ui.command_playback;
        int32_t displacement; memcpy(&displacement,thunk+1,4);
        command_valid = thunk[0] == 0xe9 && e->ui.command_playback+5+displacement == e->ui.interpreter;
    }
    hook_valid = command_valid && e->ui.original_display && e->ui.original_set_viewport && e->ui.original_playback && vt &&
        ((const uint64_t *)(uintptr_t)e->ui.flash_render_slot)[1] == e->ui.playback &&
        !memcmp((void *)(uintptr_t)e->ui.playback,playback,sizeof playback) &&
        vt[0x19] == e->ui.set_viewport && vt[0x1a] == e->ui.get_viewport && vt[0x26] == e->ui.display &&
        !memcmp((void *)(uintptr_t)e->ui.set_viewport,set,sizeof set) &&
        !memcmp((void *)(uintptr_t)e->ui.get_viewport,get,sizeof get) &&
        !memcmp((void *)(uintptr_t)e->ui.display,display,sizeof display);
    fprintf(stderr,"PREY_UISCALE_HOOK edition=%s valid=%d percent=%d%s\n",e->id,hook_valid,prey_ui_percent(),
            hook_valid ? "" : " fallback=prologue_or_vtable");
}
/* The lockless render callback consumes commands encoded by Display on another
 * thread. Raster dimensions, not current TLS, must cross that boundary as well.
 * A bounded cache retains the producer scope; a missing entry is reconstructed
 * from the restored movie viewport. Unknown preludes select the old path. */
static pthread_mutex_t ui_capture_lock = PTHREAD_MUTEX_INITIALIZER;
static struct { uint64_t movie; PreyUiScope scope; } ui_captures[1024];
static PreyUiScope ui_capture_movie(uint64_t movie, const PreyUiScope *capture) {
    size_t index = (size_t)((movie >> 4) ^ (movie >> 14)) & 1023;
    pthread_mutex_lock(&ui_capture_lock);
    PreyUiScope scope = {0};
    if (capture) { ui_captures[index].movie = movie; ui_captures[index].scope = *capture; }
    else if (ui_captures[index].movie == movie) scope = ui_captures[index].scope;
    pthread_mutex_unlock(&ui_capture_lock);
    return scope;
}
void prey_ui_playback(CPU *cpu) {
    PreyUiScope old = ui_scope;
    ui_scope = (PreyUiScope){0};
    int gate_w = 0, gate_h = 0, gate_percent = prey_ui_percent();
    int effective = gate_percent && prey_screen_size(&gate_w,&gate_h) &&
        (prey_ui_extent(gate_w,prey_render_scaled(gate_w),gate_percent) > (uint32_t)prey_render_scaled(gate_w) ||
         prey_ui_extent(gate_h,prey_render_scaled(gate_h),gate_percent) > (uint32_t)prey_render_scaled(gate_h));
    if (!effective) {
        prey_edition()->ui.original_playback(cpu); ui_scope = old; return;
    }
    if (prey_ui_hook_state() && cpu->rcx) {
        uint64_t movie = *(uint64_t *)(uintptr_t)(cpu->rcx+0xa8);
        PreyUiScope capture = movie ? ui_capture_movie(movie,NULL) : (PreyUiScope){0};
        if (!(capture.flags & PREY_UI_ACTIVE) && movie && *(uint64_t *)(uintptr_t)movie == prey_edition()->ui.vtable) {
            int nw = 0, nh = 0; PreyGViewport original;
            memcpy(&original,(const void *)(uintptr_t)(movie+0x78),sizeof original);
            if (prey_screen_size(&nw,&nh)) {
                uint32_t rw = (uint32_t)prey_render_scaled(nw), rh = (uint32_t)prey_render_scaled(nh);
                if (prey_ui_fullscreen(&original,rw,rh))
                    capture = (PreyUiScope){PREY_UI_ACTIVE|PREY_UI_VIEWPORT,rw,rh,rw,rh};
            }
        }
        int32_t index = (int32_t)cpu->rdx;
        uint64_t buffers = *(uint64_t *)(uintptr_t)(cpu->rcx+0x110);
        PreyGViewport viewport;
        int decoded = 0;
        if (buffers && index >= 0 && index < 4) {
            const uint64_t *buffer = (const uint64_t *)(uintptr_t)(buffers+(uint64_t)index*0x38);
            decoded = prey_ui_command_viewport((const void *)(uintptr_t)buffer[4],buffer[1],&viewport);
        }
        if (!(capture.flags & PREY_UI_ACTIVE) && decoded) {
            int nw = 0, nh = 0;
            if (prey_screen_size(&nw,&nh)) {
                uint32_t rw = (uint32_t)prey_render_scaled(nw), rh = (uint32_t)prey_render_scaled(nh);
                uint32_t w = prey_ui_extent((uint32_t)nw,rw,prey_ui_percent()), h = prey_ui_extent((uint32_t)nh,rh,prey_ui_percent());
                if ((viewport.buffer_width == (int32_t)rw && viewport.buffer_height == (int32_t)rh) ||
                    (viewport.buffer_width == (int32_t)w && viewport.buffer_height == (int32_t)h))
                    capture = (PreyUiScope){PREY_UI_ACTIVE|PREY_UI_VIEWPORT,rw,rh,w,h};
            }
        }
        if ((capture.flags & PREY_UI_ACTIVE) && decoded) {
            /* Read the dimensions of THIS buffer: the other slot may have been
             * encoded before a debug-property change, resize or rotation. */
            ui_scope = capture;
            ui_scope.width = prey_ui_canvas_width(&viewport);
            ui_scope.height = prey_ui_canvas_height(&viewport);
            if (!prey_ui_percent()) ui_scope.flags &= ~PREY_UI_ACTIVE;
            static atomic_flag noted = ATOMIC_FLAG_INIT;
            if ((ui_scope.flags & PREY_UI_ACTIVE) && !atomic_flag_test_and_set(&noted))
                fprintf(stderr,"PREY_UISCALE_PLAYBACK tagged=1 source=command_viewport edition=%s\n",prey_edition()->id);
        } else if (capture.flags & PREY_UI_ACTIVE) {
            /* Preserve a complete old-path picture even for an unknown prelude. */
            ui_scope = capture; ui_scope.flags = PREY_UI_VIEWPORT|PREY_UI_FALLBACK;
            static atomic_flag noted = ATOMIC_FLAG_INIT;
            if (!atomic_flag_test_and_set(&noted)) fprintf(stderr,"PREY_UISCALE_FALLBACK reason=command_prelude old_path=1\n");
        }
    }
    prey_edition()->ui.original_playback(cpu);
    ui_scope = old;
}
void prey_ui_display(CPU *cpu) {
    const PreyEditionDesc *e = prey_edition();
    uint64_t movie = cpu->rcx;
    int percent = prey_ui_percent(), nw = 0, nh = 0;
    PreyGViewport original;
    PreyUiScope old = ui_scope;
    int changed = 0;
    if (prey_ui_hook_state() && percent && movie && *(uint64_t *)(uintptr_t)movie == e->ui.vtable && prey_screen_size(&nw,&nh)) {
        memcpy(&original,(void *)(uintptr_t)(movie+0x78),sizeof original);
        uint32_t rw = (uint32_t)prey_render_scaled(nw), rh = (uint32_t)prey_render_scaled(nh);
        if (prey_ui_fullscreen(&original,rw,rh)) {
            uint32_t w = prey_ui_extent((uint32_t)nw,rw,percent), h = prey_ui_extent((uint32_t)nh,rh,percent);
            changed = w != rw || h != rh;
            /* GFx's 3D movie matrix is normalized against CryEngine's render
             * canvas. Mutating GViewport expands clip coordinates and clips
             * menus before Vulkan's viewport transform can compensate. */
            ui_scope = changed ? (PreyUiScope){PREY_UI_ACTIVE|PREY_UI_VIEWPORT,rw,rh,rw,rh} : (PreyUiScope){0};
        } else ui_scope = (PreyUiScope){0}; /* nested render textures never inherit the outer scope */
    } else ui_scope = (PreyUiScope){0};
    if (changed) atomic_store_explicit(&ui_scaled_commands,1,memory_order_relaxed);
    if (changed) ui_capture_movie(movie,&ui_scope);
    e->ui.original_display(cpu);
    ui_scope = old;
}

/* Both editions' command-playback thunk tail-calls the same stream interpreter.
 * It survives the inlined CFlashPlayer::RenderPlaybackLockless HUD route and
 * scopes BeginDisplay's first command (art and stencil preceding A8 glyphs).
 * RDVK still requires a single backbuffer RTV before redirecting any draw. */
void prey_ui_command_playback(CPU *cpu) {
    const PreyEditionDesc *e = prey_edition();
    PreyUiScope old = ui_scope;
    ui_scope = (PreyUiScope){0};
    int nw = 0, nh = 0, percent = prey_ui_percent();
    if (percent && prey_ui_hook_state() && cpu->rcx && prey_screen_size(&nw,&nh)) {
        uint32_t rw = prey_render_scaled(nw), rh = prey_render_scaled(nh);
        if (prey_ui_extent(nw,rw,percent) > rw || prey_ui_extent(nh,rh,percent) > rh) {
            const uint64_t *buffer = (const uint64_t *)(uintptr_t)cpu->rcx;
            PreyGViewport viewport;
            /* The interpreter resets its read cursor (+0) to zero before
             * decoding. On entry it can still equal the previous stream end. */
            if (buffer[4] && buffer[1] <= (64u<<20) &&
                prey_ui_command_viewport((const void *)(uintptr_t)buffer[4],buffer[1],&viewport) &&
                prey_ui_fullscreen(&viewport,rw,rh)) {
                ui_scope = (PreyUiScope){PREY_UI_ACTIVE|PREY_UI_VIEWPORT,rw,rh,rw,rh};
                static atomic_flag noted = ATOMIC_FLAG_INIT;
                if (!atomic_flag_test_and_set(&noted))
                    fprintf(stderr,"PREY_UISCALE_COMMAND tagged=1 source=BeginDisplay edition=%s\n",e->id);
            } else if (old.flags & (PREY_UI_ACTIVE|PREY_UI_FALLBACK)) {
                ui_scope = old;
                ui_scope.flags = (old.flags & PREY_UI_VIEWPORT) | PREY_UI_FALLBACK;
            }
        }
    }
    e->ui.original_command_playback(cpu);
    ui_scope = old;
}
