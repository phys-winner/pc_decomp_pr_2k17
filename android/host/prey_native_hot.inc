/* Hot job/DSP kernels shared by the two edition-specific address sets. */
#include "localflags64.h"
#define HOT_VA(base, moon) (prey_edition_is_base() ? (base) : (moon))
static inline int hot_overlap(uint64_t a, uint64_t n, uint64_t b, uint64_t m) {
    return n && m && (a <= b ? b - a < n : a - b < m);
}
static inline float hot_addss(float a, float b) {
    float r = a + b;
    return __builtin_expect(__builtin_isnan(r), 0) ? guest_sse_result(a, b, r) : r;
}
static inline float hot_mulss(float a, float b) {
    float r = a * b;
    return __builtin_expect(__builtin_isnan(r), 0) ? guest_sse_result(a, b, r) : r;
}
#ifdef __aarch64__
#include <arm_neon.h>
/* Four consecutive z cells, rejected only when every lane fails a real
 * bounding/edge test. This is a conservative prefilter: surviving groups still
 * run the original scalar SAT and span edits in their original order.
 * COMISS/JB rejects unordered operands, hence >= rather than an inverted <.
 * The operations below deliberately keep each multiply and add separate.
 * No rejected iteration writes guest memory or changes a nonvolatile XMM.
 * Only xmm0..xmm3 (documented scratch) may differ when a group is skipped. */
static inline __attribute__((always_inline)) int hot_reject4(CPU *p) {
    int32_t first = (int32_t)p->rbx, last = (int32_t)p->r11;
    if ((int64_t)last - first < 4) return 0;
    const uint64_t sp = p->rsp, bp = p->rbp;
    /* Each scalar iteration reloads these at its tail. On the first iteration
     * require the incoming coefficients to match those of the next three. */
    if (p->xmm[4].u32[0] != rd32(sp+0x38) || p->xmm[5].u32[0] != rd32(sp+0x3c)) return 0;
    const int32_t indices[4] = {first, first+1, first+2, first+3};
    float32x4_t z = vaddq_f32(vmulq_f32(vcvtq_f32_s32(vld1q_s32(indices)),
                                      vdupq_n_f32(p->xmm[11].f32[0])), vdupq_n_f32(rdss(sp+0x6c)));
    uint32x4_t in_bounds = vandq_u32(
        vcgeq_f32(vaddq_f32(vdupq_n_f32(p->xmm[11].f32[0]), z), vdupq_n_f32(p->xmm[1].f32[0])),
        vmvnq_u32(vcgtq_f32(z, vdupq_n_f32(rdss(bp-0x7c)))));
    uint32x4_t live = in_bounds;
    const float32x4_t zero = vdupq_n_f32(p->xmm[9].f32[0]);
    const float x = p->xmm[6].f32[0], y = p->xmm[7].f32[0];
    float32x4_t d;
    if (!vmaxvq_u32(live)) goto rejected;
    d = vaddq_f32(vaddq_f32(vdupq_n_f32(hot_mulss(x, rdss(bp-0x74))),
                            vmulq_f32(z, vdupq_n_f32(rdss(bp-0x70)))), vdupq_n_f32(rdss(bp-0x6c)));
    live = vandq_u32(live, vcgeq_f32(d, zero));
    if (!vmaxvq_u32(live)) goto rejected;
    d = vaddq_f32(vaddq_f32(vmulq_f32(z, vdupq_n_f32(rdss(sp+0x54))),
                            vdupq_n_f32(hot_mulss(x, rdss(bp-0x68)))), vdupq_n_f32(p->xmm[12].f32[0]));
    live = vandq_u32(live, vcgeq_f32(d, zero));
    if (!vmaxvq_u32(live)) goto rejected;
    d = vaddq_f32(vaddq_f32(vdupq_n_f32(hot_mulss(p->xmm[4].f32[0], x)),
                            vmulq_f32(z, vdupq_n_f32(p->xmm[5].f32[0]))), vdupq_n_f32(p->xmm[10].f32[0]));
    live = vandq_u32(live, vcgeq_f32(d, zero));
    if (!vmaxvq_u32(live)) goto rejected;
    d = vaddq_f32(vaddq_f32(vmulq_f32(z, vdupq_n_f32(rdss(bp-0x64))),
                            vdupq_n_f32(hot_mulss(y, rdss(bp-0x60)))), vdupq_n_f32(p->xmm[15].f32[0]));
    live = vandq_u32(live, vcgeq_f32(d, zero));
    if (!vmaxvq_u32(live)) goto rejected;
    d = vaddq_f32(vaddq_f32(vmulq_f32(z, vdupq_n_f32(rdss(bp-0x5c))),
                            vdupq_n_f32(hot_mulss(rdss(bp-0x58), y))), vdupq_n_f32(rdss(sp+0x40)));
    live = vandq_u32(live, vcgeq_f32(d, zero));
    if (!vmaxvq_u32(live)) goto rejected;
    d = vaddq_f32(vaddq_f32(vdupq_n_f32(hot_mulss(y, p->xmm[13].f32[0])),
                            vmulq_f32(vdupq_n_f32(p->xmm[14].f32[0]), z)), vdupq_n_f32(p->xmm[8].f32[0]));
    live = vandq_u32(live, vcgeq_f32(d, zero));
    if (vmaxvq_u32(live)) return 0;
rejected:
    /* The first bounded cell clears the one-shot plane-crossing flag even
     * when a later edge rejects it. Preserve that state for the next group. */
    if (vmaxvq_u32(in_bounds)) {
        SET8L(p->rsi, 0);
        sse_load_ss(&p->xmm[1], rdss(bp+0x100));
    }
    SET32(p->rbx, (uint32_t)first+4u);
    p->rdi += 4u;
    sse_load_ss(&p->xmm[4], rdss(sp+0x38));
    sse_load_ss(&p->xmm[5], rdss(sp+0x3c));
    return 1;
}
#endif
#include "prey_native_hot_kernels.inc"
