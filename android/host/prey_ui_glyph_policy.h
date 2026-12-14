/* Experimental glyph density policy. Guest layout and viewport are unchanged. */
#pragma once
#include "../vulkan/ui_scale.h"
#include <stddef.h>

static inline int prey_ui_glyph_enabled(const char *override) {
    /* Empty Android properties have the same meaning as an absent override.
     * The scope/extent policy below still requires an enlarged UI target. */
    return !override || !*override || !strcmp(override,"1");
}
static inline float prey_ui_glyph_factor(PreyUiScope s, int enabled) {
    if (!enabled || s.flags != (PREY_UI_ACTIVE | PREY_UI_VIEWPORT) ||
        !s.render_height || !s.render_width || s.height < s.render_height ||
        s.width < s.render_width) return 1.0f;
    float f = (float)s.height / (float)s.render_height;
    /* A render-height override can exceed the normal render20 ratio. Saturate
     * valid density requests instead of disabling enlargement above the cap. */
    return isfinite(f) && f >= 1.0f ? fminf(f,6.0f) : 1.0f;
}
static inline unsigned prey_ui_glyph_size(unsigned old, float factor) {
    if (!old || old > 255 || !isfinite(factor) || factor <= 1.0f) return old;
    float n = floorf((float)old * factor + 0.5f);
    return n >= 255.0f ? 255u : (unsigned)n;
}
static inline int prey_ui_glyph_plain(const unsigned char *p) {
    uint32_t shadow, colour_override;
    if (!p) return 0;
    memcpy(&shadow,p+0x20,4); memcpy(&colour_override,p+0x28,4);
    return !p[0x0c] && !p[0x0d] && !shadow && !colour_override;
}
static inline uint64_t prey_ui_glyph_signature(const unsigned char *p, size_t n) {
    uint64_t h = UINT64_C(0xcbf29ce484222325);
    while (n--) { h ^= *p++; h *= UINT64_C(0x100000001b3); }
    return h;
}
