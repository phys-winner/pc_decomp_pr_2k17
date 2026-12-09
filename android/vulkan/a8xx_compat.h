/* Adreno 8xx detection and TU_DEBUG token handling; no Android calls. */
#pragma once
#include "rdvk_gpu_policy.h"

/* Legacy pure parsers retained for host callers; runtime policy does not read choices.
 * 1 = on, 0 = off, -1 = auto / unset / unknown. */
static inline int a8xx_tri(const char *value) {
    if (!value || !*value || !strcmp(value, "auto")) return -1;
    if (!strcmp(value, "on") || !strcmp(value, "1")) return 1;
    if (!strcmp(value, "off") || !strcmp(value, "0")) return 0;
    return -1;
}

/* auto (and unset) follows a8xx. on/off are explicit. */
static inline int rdvk_a8xx_switch(const char *option, int a8xx) {
    int v = a8xx_tri(option);
    if (v < 0) return a8xx ? 1 : 0;
    return v;
}

/* A set on/off prop wins. Empty or "auto" follows the launcher option. */
static inline int rdvk_a8xx_switch_prop(const char *prop, const char *option, int a8xx) {
    int p = a8xx_tri(prop);
    if (prop && *prop && p >= 0 && strcmp(prop, "auto") != 0) return p;
    return rdvk_a8xx_switch(option, a8xx);
}

static inline void a8xx_detect(int *a8xx, int *forced, const char **source,
    const char *force_prop, const char *gles, const char *kgsl) {
    if (force_prop && !strcmp(force_prop, "1")) {
        *a8xx = 1; *forced = 1; *source = "force";
        return;
    }
    *forced = 0;
    if (rdvk_name_is_adreno8xx(gles)) { *a8xx = 1; *source = "gles"; return; }
    if (kgsl && !strncmp(kgsl, "Adreno8", 7)) { *a8xx = 1; *source = "kgsl"; return; }
    *a8xx = 0; *source = "none";
}

static inline int a8xx_token_present(const char *list, const char *tok) {
    if (!list || !tok || !*tok) return 0;
    size_t n = strlen(tok);
    const char *p = list;
    while (*p) {
        while (*p == ',' || *p == ' ') ++p;
        if (!*p) break;
        const char *s = p;
        while (*p && *p != ',' && *p != ' ') ++p;
        if ((size_t)(p - s) == n && !memcmp(s, tok, n)) return 1;
    }
    return 0;
}

/* existing tokens first, then flags[i] when on[i], comma-separated, no duplicates. */
static inline void a8xx_tu_debug_build(char *dst, size_t cap, const char *existing,
    const char *const *flags, const int *on, int count) {
    if (!dst || cap == 0) return;
    dst[0] = 0;
    char tok[48];
    const char *p = existing ? existing : "";
    while (*p) {
        while (*p == ',' || *p == ' ') ++p;
        if (!*p) break;
        const char *s = p;
        while (*p && *p != ',' && *p != ' ') ++p;
        size_t n = (size_t)(p - s);
        if (!n) break;
        if (n >= sizeof tok) n = sizeof tok - 1;
        memcpy(tok, s, n);
        tok[n] = 0;
        if (a8xx_token_present(dst, tok)) continue;
        size_t used = strlen(dst);
        if (used + (used ? 1 : 0) + n + 1 > cap) return;
        if (used) dst[used++] = ',';
        memcpy(dst + used, tok, n);
        dst[used + n] = 0;
    }
    for (int i = 0; i < count; ++i) {
        if (!on || !on[i] || !flags || !flags[i] || !*flags[i]) continue;
        if (a8xx_token_present(dst, flags[i])) continue;
        size_t n = strlen(flags[i]);
        size_t used = strlen(dst);
        if (used + (used ? 1 : 0) + n + 1 > cap) break;
        if (used) dst[used++] = ',';
        memcpy(dst + used, flags[i], n);
        dst[used + n] = 0;
    }
}

static inline int a8xx_driver_turnip(const char *renderer) {
    if (!renderer || !*renderer) return 0;
    return !strcmp(renderer, "vulkan-turnip") || !strcmp(renderer, "native_turnip") || !strcmp(renderer, "turnip");
}

/* Fixed device policy (launcher choices are ignored).
 * out[5] is nolrz, noubwc, nocb, sysmem, flushall: on Adreno 8xx + Turnip,
 * nolrz+nocb+sysmem; otherwise all off. The other knobs are never enabled
 * by policy: gpu_sync and map_wait stay 0; clear_fold and fsr_full follow a8xx. */
static inline void a8xx_policy_flags(int *tu, int a8xx, int turnip,
    int *gpu_sync, int *map_wait, int *clear_fold, int *fsr_full, int *diagnostics) {
    int on = a8xx && turnip;
    if (tu) {
        tu[0] = on;
        tu[1] = 0;
        tu[2] = on;
        tu[3] = on;
        tu[4] = 0;
    }
    if (gpu_sync) *gpu_sync = 0;
    if (map_wait) *map_wait = 0;
    if (clear_fold) *clear_fold = a8xx ? 1 : 0;
    if (fsr_full) *fsr_full = a8xx ? 1 : 0;
    if (diagnostics) *diagnostics = 0;
}
