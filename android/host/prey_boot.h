#pragma once
#include "../app/host_api.h"

/* Map PreyDll, run DllMain, then EntryMain. Returns only if EntryMain returns. */
int prey_android_main(const FrostpunkAndroidHost *host);
/* After the guest saved and shut down: flush caches/logs, record normal launcher exit, _exit. */
_Noreturn void prey_android_clean_exit(uint32_t code);
/* Host/common entry, also callable by edition switching without linking against libprey_app. */
_Noreturn void prey_process_exit(uint32_t code);
int prey_qualcomm_vulkan(void);
enum {
    /* Retail Low and 50% render scale on every GPU and panel. */
    PREY_DEFAULT_SPEC = 1,
    PREY_DEFAULT_RENDER_SCALE = 50
};
int prey_render_percent(void);
int prey_resolution_height(void);
/* Landscape pixels the activity should cover, including the display cutout. */
void prey_note_display_target(int width, int height);
struct ANativeWindow;
void prey_render_scale_apply(struct ANativeWindow *window);   /* android/app/app.c */
int prey_render_scaled(int value);                           /* the window size the game is told */
/* Last physical surface size from prey_render_scale_apply. Returns 0 until a window exists. */
int prey_screen_size(int *width, int *height);
