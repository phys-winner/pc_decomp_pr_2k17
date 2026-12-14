#pragma once
#include <stdint.h>

typedef struct {
    uint64_t all, little, mid, prime, normal, main, render;
    int policy;
} PreySchedMasks;

/* Only allowed CPUs participate in topology decisions. Two-tier systems have
 * no dedicated prime: leave Android/guest placement in charge. */
static inline PreySchedMasks prey_sched_masks(const long *freq, int n, uint64_t allowed, int policy) {
    PreySchedMasks m = {0};
    long hi = 0, lo = 0;
    int count = 0, primes = 0;
    for (int i = 0; i < n && i < 64; ++i) {
        if (!(allowed & (UINT64_C(1) << i)) || freq[i] <= 0) continue;
        if (!lo || freq[i] < lo) lo = freq[i];
        if (freq[i] > hi) hi = freq[i];
    }
    for (int i = 0; i < n && i < 64; ++i) {
        uint64_t bit = UINT64_C(1) << i;
        if (!(allowed & bit) || freq[i] <= 0) continue;
        m.all |= bit; ++count;
        if (freq[i] == hi) { m.prime |= bit; ++primes; }
        else if (freq[i] == lo) m.little |= bit;
        else m.mid |= bit;
    }
    m.policy = policy;
    if (!m.mid || !m.prime || primes * 2 >= count || m.all != allowed) m.policy = 0;
    m.normal = m.all & ~m.prime;
    m.main = policy == 2 ? m.prime : (m.mid | m.prime);
    m.render = m.mid ? m.mid : m.prime;
    if (!m.normal || !m.main || !m.render) m.policy = 0;
    return m;
}
