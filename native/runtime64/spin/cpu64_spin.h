/* Selective x86 polling/publication ordering for ARM. Included only at audited sites.
 * Kept below runtime64/spin/ so unrelated unit/header stamps remain unchanged. */
#ifndef RECOMP_CPU64_SPIN_H
#define RECOMP_CPU64_SPIN_H
#include "cpu64.h"

static inline uint8_t rd8_acq(uint64_t a) {
    return __atomic_load_n((const uint8_t *)(uintptr_t)a, __ATOMIC_ACQUIRE);
}
static inline void wr8_rel(uint64_t a, uint8_t v) {
    __atomic_store_n((uint8_t *)(uintptr_t)a, v, __ATOMIC_RELEASE);
}
/* memcpy gives the fallback alignment 1 and avoids C's unaligned-access UB.
 * The fallback preserves the original plain-load/store atomicity limitations. */
#define SPIN_ORDERED(W, T) \
static inline T rd##W##_acq(uint64_t a) { \
    if ((a & (sizeof(T) - 1)) == 0) \
        return __atomic_load_n((const T *)(uintptr_t)a, __ATOMIC_ACQUIRE); \
    T v; memcpy(&v, (const void *)(uintptr_t)a, sizeof(v)); \
    __atomic_thread_fence(__ATOMIC_ACQUIRE); return v; \
} \
static inline void wr##W##_rel(uint64_t a, T v) { \
    if ((a & (sizeof(T) - 1)) == 0) { \
        __atomic_store_n((T *)(uintptr_t)a, v, __ATOMIC_RELEASE); return; \
    } \
    __atomic_thread_fence(__ATOMIC_RELEASE); \
    memcpy((void *)(uintptr_t)a, &v, sizeof(v)); \
}
SPIN_ORDERED(16, uint16_t)
SPIN_ORDERED(32, uint32_t)
SPIN_ORDERED(64, uint64_t)
#undef SPIN_ORDERED
#endif
