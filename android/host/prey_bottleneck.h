#ifndef PREY_BOTTLENECK_H
#define PREY_BOTTLENECK_H
#include <stdint.h>
/* Heuristic from measured thread CPU time and GPU duration, in the same frame window.
 * 0 unavailable, 1 CPU, 2 GPU, 3 balanced or cap limited. */
static inline unsigned prey_bottleneck(uint64_t main_ns, uint64_t render_ns, uint64_t gpu_ns, uint64_t period_ns) {
    if (main_ns == UINT64_MAX || render_ns == UINT64_MAX || gpu_ns == UINT64_MAX || !gpu_ns || !period_ns) return 0;
    uint64_t cpu = main_ns > render_ns ? main_ns : render_ns;
    if ((double)cpu < period_ns * .7 && (double)gpu_ns < period_ns * .7) return 3;
    if ((double)cpu > gpu_ns * 1.2) return 1;
    if ((double)gpu_ns > cpu * 1.2) return 2;
    return 3;
}
#endif
