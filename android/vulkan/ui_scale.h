/* Shared POD scope and pure resolution/coordinate policy. No D3D/Vulkan/Android dependencies. */
#pragma once
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct {
    uint32_t flags, render_width, render_height, width, height;
} PreyUiScope;
enum { PREY_UI_ACTIVE = 1, PREY_UI_VIEWPORT = 2, PREY_UI_FALLBACK = 4 };
static inline PreyUiScope prey_ui_coordinate_scope(PreyUiScope scope, float width, float height) {
    /* CryEngine's Scaleform backend often keeps the D3D viewport in render
     * pixels even when GFx tessellation/rasterization uses a larger canvas. */
    if ((scope.flags & PREY_UI_VIEWPORT) && width > 0 && height > 0 &&
        width <= scope.render_width && height <= scope.render_height) {
        scope.width = scope.render_width; scope.height = scope.render_height;
    }
    return scope;
}
typedef struct {
    int32_t buffer_width, buffer_height, left, top, width, height;
    int32_t scissor_left, scissor_top, scissor_width, scissor_height;
    float scale, aspect;
    uint32_t flags;
} PreyGViewport;
static inline int prey_ui_percent_value(const char *option, const char *override) {
    if (override && *override) {
        char *end; long value = strtol(override, &end, 10);
        if (!*end && value >= 0 && value <= 100) return (int)value;
    }
    if (option && (!strcmp(option,"25") || !strcmp(option,"35") || !strcmp(option,"50") ||
                   !strcmp(option,"75") || !strcmp(option,"100"))) return atoi(option);
    /* Unset / auto matches the 3D image. 75 and 100 stay available as an
     * explicit larger interface target; that path is extra GPU work. */
    return 0;
}
static inline uint32_t prey_ui_extent(uint32_t native_size, uint32_t render_size, int percent) {
    uint32_t value = (uint32_t)(((uint64_t)native_size * (unsigned)percent + 50) / 100) & ~1u;
    return value > render_size ? value : render_size;
}
static inline int32_t prey_ui_coord(int32_t value, uint32_t to, uint32_t from, int upper) {
    if (!from) return value;
    (void)upper;
    /* An edge covers output pixel centers x+0.5 < edge. The same edge
     * maps identically on either side, including negative and empty clips. */
    return (int32_t)ceil((double)value * to / from - 0.5);
}
static inline int prey_ui_fullscreen(const PreyGViewport *v, uint32_t w, uint32_t h) {
    /* VP_RenderTexture=1. Flags verified against both edition SetViewport bodies. */
    return !(v->flags & 1u) && w && h && v->width > 0 && v->height > 0 && v->left >= 0 && v->top >= 0 &&
        (v->buffer_width == (int32_t)w || v->buffer_width == v->width) &&
        (v->buffer_height == (int32_t)h || v->buffer_height == v->height) &&
        llabs((int64_t)v->left*2+v->width-w) <= 1 && llabs((int64_t)v->top*2+v->height-h) <= 1 &&
        ((!v->top && v->height == (int32_t)h) || (!v->left && v->width == (int32_t)w));
}
static inline uint32_t prey_ui_canvas_width(const PreyGViewport *v) { return (uint32_t)((int64_t)v->left*2+v->width); }
static inline uint32_t prey_ui_canvas_height(const PreyGViewport *v) { return (uint32_t)((int64_t)v->top*2+v->height); }
static inline PreyGViewport prey_ui_viewport_canvas(PreyGViewport v, uint32_t oldw, uint32_t oldh, uint32_t w, uint32_t h) {
    int32_t right = prey_ui_coord(v.scissor_left + v.scissor_width,w,oldw,1);
    int32_t bottom = prey_ui_coord(v.scissor_top + v.scissor_height,h,oldh,1);
    v.scissor_left = prey_ui_coord(v.scissor_left,w,oldw,0);
    v.scissor_top = prey_ui_coord(v.scissor_top,h,oldh,0);
    v.scissor_width = right-v.scissor_left; v.scissor_height = bottom-v.scissor_top;
    v.buffer_width = prey_ui_coord(v.buffer_width,w,oldw,0); v.buffer_height = prey_ui_coord(v.buffer_height,h,oldh,0);
    v.left = prey_ui_coord(v.left,w,oldw,0); v.top = prey_ui_coord(v.top,h,oldh,0);
    v.width = (int32_t)w-v.left*2; v.height = (int32_t)h-v.top*2;
    return v;
}
static inline PreyGViewport prey_ui_viewport(PreyGViewport v, uint32_t w, uint32_t h) {
    return prey_ui_viewport_canvas(v,(uint32_t)v.buffer_width,(uint32_t)v.buffer_height,w,h);
}
/* CScaleformCommandBuffer prelude in both pinned editions: 1=reset (4),
 * 2=create texture (36), 3=BeginDisplay (colour then the 52-byte GViewport).
 * Do not scan arbitrary payload bytes for a viewport-shaped pattern. */
static inline int prey_ui_command_viewport(const void *commands, uint64_t bytes, PreyGViewport *out) {
    const unsigned char *data = (const unsigned char *)commands;
    uint64_t offset = 0;
    if (!data || bytes > (64u << 20)) return 0;
    while (offset + 4 <= bytes) {
        uint32_t opcode; memcpy(&opcode,data+offset,4);
        if (opcode == 3) {
            if (offset+8+sizeof(*out) > bytes) return 0;
            memcpy(out,data+offset+8,sizeof(*out));
            return out->buffer_width > 0 && out->buffer_height > 0 &&
                prey_ui_fullscreen(out,prey_ui_canvas_width(out),prey_ui_canvas_height(out));
        }
        uint32_t skip = opcode == 1 ? 4 : opcode == 2 ? 36 : 0;
        if (!skip || offset+skip > bytes) return 0;
        offset += skip;
    }
    return 0;
}
#ifdef __cplusplus
}
#endif
