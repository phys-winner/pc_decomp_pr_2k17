/* Host-testable pieces of the Adreno diagnostics: pattern bytes and memory-type names. */
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static inline void rdvk_diag_pattern(uint8_t *dst, size_t n, unsigned iter) {
    for (size_t i = 0; i < n; ++i)
        dst[i] = (uint8_t)((iter * 131u + (unsigned)i * 17u + 3u) & 255u);
}

/* 0 match. On mismatch writes the first offset and returns 1. */
static inline int rdvk_diag_compare(const uint8_t *got, size_t n, unsigned iter, size_t *bad_offset) {
    for (size_t i = 0; i < n; ++i) {
        uint8_t want = (uint8_t)((iter * 131u + (unsigned)i * 17u + 3u) & 255u);
        if (got[i] != want) {
            if (bad_offset) *bad_offset = i;
            return 1;
        }
    }
    return 0;
}

/* DL device-local, HV host-visible, HC host-coherent, HCACHED host-cached, LAZY lazily allocated. */
static inline void rdvk_diag_memflags(unsigned flags, char *out, size_t cap) {
    if (!out || !cap) return;
    out[0] = 0;
    static const struct { unsigned bit; const char *name; } k[] = {
        {0x1u, "DL"}, {0x2u, "HV"}, {0x4u, "HC"}, {0x8u, "HCACHED"}, {0x10u, "LAZY"}, {0x20u, "PROTECTED"},
    };
    for (unsigned i = 0; i < sizeof k / sizeof k[0]; ++i) {
        if (!(flags & k[i].bit)) continue;
        size_t used = strlen(out), n = strlen(k[i].name);
        if (used + (used ? 1 : 0) + n + 1 > cap) return;
        if (used) out[used++] = '|';
        memcpy(out + used, k[i].name, n + 1);
    }
    if (!out[0] && cap > 1) memcpy(out, "-", 2);
}

/* Little-endian R,G,B,A as vkCmdCopyImageToBuffer writes R8G8B8A8_UNORM. Each channel is 0 or 1. */
static inline uint32_t rdvk_diag_rgba8(int r, int g, int b, int a) {
    return (r ? 0x000000FFu : 0u) | (g ? 0x0000FF00u : 0u) | (b ? 0x00FF0000u : 0u) | (a ? 0xFF000000u : 0u);
}

/* Skip tokens for RDVK_SELFTEST. 0 is not a skip. */
static inline const char *rdvk_diag_skip_name(int code) {
    switch (code) {
    case 1: return "alloc_heavy";
    case 2: return "alloc_heavy2";
    case 3: return "alloc_result";
    case 4: return "alloc_mark";
    case 5: return "alloc_image";
    case 6: return "budget";
    case 7: return "no_pool";
    case 8: return "unsupported";
    case 9: return "vk_error";
    default: return "vk_error";
    }
}
