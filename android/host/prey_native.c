#include "prey_edition.h"
#ifdef PREY_NATIVE_BASE
#include "../editions/base_native_bindings.inc"
#define prey_edition() (&prey_base_native_edition)
#define prey_edition_is_base() 1
#endif
/* Hand-written native kernels for hot lifted functions (wiki note 19).
 *
 * A kernel keeps the call contract of the function it stands for, not a replica of its scratch:
 * guest memory, RSP after the return and every register the original leaves alone.  The scratch
 * registers and flags the lifted body would leave behind are not written, so a caller that keeps a
 * value in a volatile register the original does not touch (MSVC link-time register allocation
 * does that) still has it.
 *
 * Routing: image_lookup() (bootstrap.c) asks prey_native_block() before the dispatch table, so
 * dispatch() and the cache of image_lookup reach a kernel.  Every address here is a literal in a host
 * source, which tools/direct_calls.py reads: call sites of these addresses keep dispatch() and
 * dispatch_site() never caches them, so no direct C call skips the switch below.  Direct C calls and
 * fall-through jumps into a .pdata fragment go through prey_native_call_<va> (tools/localflags.py
 * NATIVE_CALLS), regions inside a function through prey_native_region_<va> (NATIVE_REGIONS, which
 * also moves the region into the lifted function R_<va>).  A fragment kernel ends by running the
 * lifted epilogue fragment, as the original falls through into it.
 *
 * debug.prey.native: '0' runs the lifted bodies; anything else (or no property) the kernels.
 * debug.prey.native_off: kernel addresses (hex, e.g. "181AD10CC,1802423CD") that stay lifted.
 * Both are read once. Kernels compare against lifted bodies on synthetic
 * state at startup, or on real calls for MESH, PATHFINDER, PAK and MATPARAM (PREY_NATIVE_SELF_TEST).
 * A kernel whose test fails keeps its lifted body. */
#include "win64.h"

#include <arm_neon.h>
#include <inttypes.h>
#include <math.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/system_properties.h>
#include <unistd.h>

/* One relaxed counter per site. No heap and no lock around the log. */
enum { PREY_ZS_SLOTS = 8 };
static uint64_t prey_zs_site[PREY_ZS_SLOTS];
static unsigned prey_zs_n[PREY_ZS_SLOTS];

void prey_zero_stride_note(uint64_t site) {
    unsigned i, n = 0;
    for (i = 0; i < PREY_ZS_SLOTS; ++i) {
        uint64_t cur = __atomic_load_n(&prey_zs_site[i], __ATOMIC_ACQUIRE);
        if (cur == site) {
            n = __atomic_add_fetch(&prey_zs_n[i], 1u, __ATOMIC_RELAXED);
            break;
        }
        if (cur == 0) {
            uint64_t zero = 0;
            if (__atomic_compare_exchange_n(&prey_zs_site[i], &zero, site, 0,
                                            __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
                n = __atomic_add_fetch(&prey_zs_n[i], 1u, __ATOMIC_RELAXED);
                break;
            }
            if (zero == site) {
                n = __atomic_add_fetch(&prey_zs_n[i], 1u, __ATOMIC_RELAXED);
                break;
            }
        }
    }
    if (n == 0 || (n > 16u && (n % 256u) != 0u)) return;
    fprintf(stderr, "PREY_ZERO_STRIDE_GUARD site=0x%llx n=%u thread=%d\n",
            (unsigned long long)site, n, (int)gettid());
}

/* Init.bnk STMG reads its 16-bit physical voice limit at 0x1819F542B.
 * Keep Wwise's source-priority check and preserve the setter's input registers. */
void prey_native_voice_limit(CPU *c) {
    char value[PROP_VALUE_MAX];
    uint64_t original = c->rcx;
    unsigned requested = (uint16_t)original;
    unsigned long limit = 0;
    if (!__system_property_get("debug.prey.ak_voices", value)) {
        limit = 32;
    } else if (value[0] >= '1' && value[0] <= '9') {
        char *end;
        unsigned long parsed = strtoul(value, &end, 10);
        if (!*end && parsed <= UINT16_MAX) limit = parsed;
    }
    if (limit && requested > limit)
        c->rcx = (original & ~UINT64_C(0xffff)) | limit;
    (prey_edition()->originals.set_voice_limit)(c);
    static int logged;
    if (!__atomic_exchange_n(&logged, 1, __ATOMIC_RELAXED))
        fprintf(stderr, "PREY_AK_VOICES requested=%u effective=%u priority=%u\n",
                requested, (unsigned)rd16(GVA(prey_edition()->addresses.voice_limit)), (unsigned)c->rdx);
    c->rcx = original;
}

/* tools/localflags.py NATIVE_REGIONS (absent from the canonical lift: the region kernel stays off). */

/* 0x180A94700: the profile-event name of JobManager::AddJob (0x180DD4EC0 calls it with "AddJob_%s"
 * at 0x181D992E8 and the job name in rdx).  It formats into a 256-byte buffer of its own frame that
 * nothing reads (no profiler) and returns the length; past 255 characters it logs a truncation
 * warning instead.  Every job paid for a guest vsprintf through the stdio HLE.  The kernel returns
 * the same length (7 + strlen(name), "(null)" for NULL) without formatting; any other format, or
 * a name long enough for the warning, runs the lifted body. */
static void native_180A94700(CPU *c) {
    if (c->rcx == GVA(prey_edition()->addresses.job_name_format)) {
        size_t n = c->rdx ? strlen((const char *)(uintptr_t)c->rdx) : 6u;
        if (n <= 255u - 7u) { c->rax = (uint32_t)(7u + n); c->rsp += 8; return; }
    }
    (prey_edition()->originals.format_job_name)(c);
}

/* 0x1810826D0: CryEngine's cryMemcpy(dst=rcx, src=rdx, n=r8), the copy of constant-buffer and
 * dynamic-buffer data into mapped GPU memory (render thread, ~2% of its samples in the lifted
 * 16-byte movups/movntps loop).  Two paths, as in the original:
 *   (cl|dl|r8b) & 15 == 0: n/16 blocks of 16 bytes with streaming stores, sfence, al = 0
 *   otherwise:             the 32-bit signed size r9d: 16 KB blocks while > 0x4000, then the CRT
 *                          memcpy of the rest (rax = its return value, the advanced dst), al = 1
 * Both copy exactly n bytes forward.  The kernel does the same copy with the host memcpy and leaves
 * the registers the original only uses as scratch (rcx, rdx, r8-r11, xmm0-xmm7) alone; xmm6/xmm7
 * are restored by the original anyway.  Overlapping buffers and negative 32-bit sizes (the
 * original's memcpy would get a sign-extended huge size) run the lifted body. */
static void native_1810826D0(CPU *c) {
    const uint64_t dst = c->rcx, src = c->rdx, n = c->r8;
    if (!(((uint8_t)dst | (uint8_t)src | (uint8_t)n) & 15u)) {
        const uint64_t bytes = (n >> 4) << 4;
        if (bytes && ((dst < src && dst + bytes > src) || (src < dst && src + bytes > dst))) { (prey_edition()->originals.vector_copy)(c); return; }
        if (bytes) memcpy((void *)(uintptr_t)dst, (const void *)(uintptr_t)src, (size_t)bytes);
        __atomic_thread_fence(__ATOMIC_SEQ_CST);   /* the sfence after the streaming stores */
        c->rax &= ~UINT64_C(0xFF);
    } else {
        const int32_t len = (int32_t)(uint32_t)n;
        if (len < 0) { (prey_edition()->originals.vector_copy)(c); return; }
        const uint64_t bytes = (uint64_t)(uint32_t)len;
        if (bytes && ((dst < src && dst + bytes > src) || (src < dst && src + bytes > dst))) { (prey_edition()->originals.vector_copy)(c); return; }
        if (bytes) memcpy((void *)(uintptr_t)dst, (const void *)(uintptr_t)src, (size_t)bytes);
        /* The 16 KB blocks advance r10 (the destination) before the CRT memcpy of the rest, whose
         * return value is that pointer; then `mov al, 1`. */
        const uint64_t blocks = len > 0x4000 ? ((uint64_t)(uint32_t)(len - 0x4001) >> 14) + 1u : 0u;
        c->rax = ((dst + blocks * 0x4000u) & ~UINT64_C(0xFF)) | 1u;
    }
    c->rsp += 8;
}

/* 0x18036FA20 (called from 0x180369B36): for every std::vector<float> {begin, end, capacity} in
 * [this+0x48, this+0x50), 0x18 bytes apart, subtract xmm1's low float from each element.
 *   count = begin > end ? 0 : (end - begin + 3) >> 2       (cmp; cmova r8, r11)
 * The original does blocks of 16 with subps and the rest with subss; every element is an independent
 * IEEE subtraction, and the lifted subps is the same per-lane C subtraction (ARM FSUB under the
 * thread's FPCR), so the NEON form is bit-exact with the lifted body.  The outer loop reads both
 * header words of each vector when it reaches it and the end pointer once, as the original does.
 * c1-152 main thread: 5.7% of its samples in the lifted body. */
static void native_18036FA20(CPU *c) {
    const float x = c->xmm[1].f32[0];
    const float32x4_t vx = vdupq_n_f32(x);
    uint64_t it = rd64(c->rcx + 0x48ull), end = rd64(c->rcx + 0x50ull);
    for (; it != end; it += 0x18ull) {
        uint64_t begin = rd64(it), stop = rd64(it + 8ull);
        uint64_t count = begin > stop ? 0 : (stop - begin + 3ull) >> 2;
        float *p = (float *)(uintptr_t)begin;
        uint64_t i = 0;
        for (; i + 4u <= count; i += 4u) vst1q_f32(p + i, vsubq_f32(vld1q_f32(p + i), vx));
        for (; i < count; ++i) p[i] = p[i] - x;
    }
    c->rsp += 8;
}

/* ---- NEON forms of the SSE semantics of cpu64.h, bit-exact with the lifted C ----
 * maxps/minps are sse_maxf/sse_minf per lane, (d OP s) ? d : s (equal operands and NaN give s);
 * cmpleps is (a <= b) ? ~0 : 0; packed add/mul/div are the plain IEEE lane operations the lifted C
 * does under the same FPCR; cvttps2dq/cvttss2si give 0x80000000 outside the int32 range (NEON's
 * FCVTZS saturates and gives 0 for NaN, so it is guarded). */
static inline float32x4_t sse_maxps4(float32x4_t d, float32x4_t s) { return vbslq_f32(vcgtq_f32(d, s), d, s); }
static inline float32x4_t sse_minps4(float32x4_t d, float32x4_t s) { return vbslq_f32(vcltq_f32(d, s), d, s); }
static inline float32x4_t shuf_4E(float32x4_t v) { return vextq_f32(v, v, 2); }                       /* {2,3,0,1} */
static inline float32x4_t shuf_1B(float32x4_t v) { float32x4_t r = vrev64q_f32(v); return vextq_f32(r, r, 2); } /* {3,2,1,0} */
static inline float32x4_t f_and(float32x4_t a, uint32x4_t m) { return vreinterpretq_f32_u32(vandq_u32(vreinterpretq_u32_f32(a), m)); }
static inline float32x4_t f_or(float32x4_t a, float32x4_t b) { return vreinterpretq_f32_u32(vorrq_u32(vreinterpretq_u32_f32(a), vreinterpretq_u32_f32(b))); }
static inline float32x4_t f_andnot(uint32x4_t m, float32x4_t a) { return vreinterpretq_f32_u32(vbicq_u32(vreinterpretq_u32_f32(a), m)); } /* pandn m, a */
static inline float32x4_t ldq(uint64_t a) { return vld1q_f32((const float *)(uintptr_t)a); }
static inline void stq(uint64_t a, float32x4_t v) { vst1q_f32((float *)(uintptr_t)a, v); }
static inline float32x4_t xmmq(const XMM *x) { return vld1q_f32(x->f32); }
static inline void xmm_set(XMM *x, float32x4_t v) { vst1q_f32(x->f32, v); }
static inline int32_t cvtt_i32(float v) { return (v >= -2147483648.0f && v < 2147483648.0f) ? (int32_t)v : INT32_MIN; }
static inline float abs_bits(float x, uint32_t mask) { uint32_t b; memcpy(&b, &x, 4); b &= mask; memcpy(&x, &b, 4); return x; }

/* 0x1802413A0..0x180241460, the merge loop of the coverage-buffer job 0x180241360 (tools/localflags.py
 * NATIVE_REGIONS; the lifted region is R_0001802413A0).  For every per-thread buffer t below
 * [r10+0x60] and every row in [r12, sext32(r12d + r8d)), each 4-float vector d of the main grid
 * (r10+0x80, 256 floats a row) becomes, with s the same vector of buffer t (the table at [r10+0x70]):
 *     a = (d <= 0) ? s : d;   b = (s <= 0) ? a : s;   d = minps(b, a)
 * (cmpleps against xmm4 = 0, pand/pandn/por, minps).  JobSystem workers: ~12% of their samples in the
 * lifted loop.  The region continues the function, so the kernel leaves every register as the region
 * does: esi = the buffer count, r15, rax, rdx, r8, r9, r11 and xmm0-xmm3 of the last vector, r10
 * reloaded from 0x18245AEC0, rip of the last block.  The table entry is read once a row instead of
 * once a vector: the loop writes only the grid rows of this job. */
static void native_region_1802413A0(CPU *c) {
    const uint64_t r10 = c->r10;
    uint32_t esi = (uint32_t)c->rsi;
    if (!(rd32(r10 + 0x60u) > esi)) return;                  /* cmp [r10+60h], esi; jbe exit */
    const uint32_t eax = (uint32_t)(c->r12 + c->r8);
    const int64_t r12 = (int64_t)c->r12, r15 = (int64_t)(int32_t)eax;
    const float32x4_t zero = xmmq(&c->xmm[4]);
    uint64_t rax = eax, rdx = c->rdx, r8 = c->r8, r9 = c->r9, r11 = c->r11;
    float32x4_t x0 = xmmq(&c->xmm[0]), x1 = xmmq(&c->xmm[1]), x2 = xmmq(&c->xmm[2]), x3 = xmmq(&c->xmm[3]);
    do {
        if (r12 < r15) {
            rdx = r10 + 0x80u + ((uint64_t)r12 << 10);
            r11 = UINT64_C(0xFFFFFFFFFFFFFF80) - r10;
            for (r8 = (uint64_t)(r15 - r12); r8; --r8) {
                rax = rd64(rd64(r10 + 0x70u) + (uint64_t)esi * 8u) + r11;
                for (r9 = 64; r9; --r9, rdx += 16u) {
                    const float32x4_t d = ldq(rdx), s = ldq(rax + rdx);
                    const uint32x4_t m1 = vcleq_f32(d, zero), m2 = vcleq_f32(s, zero);
                    const float32x4_t a = vbslq_f32(m1, s, d), b = vbslq_f32(m2, a, s);
                    x0 = sse_minps4(b, a);
                    stq(rdx, x0);
                    x1 = f_andnot(m2, s); x2 = a; x3 = s;
                }
            }
        }
        ++esi;
    } while (esi < rd32(r10 + 0x60u));
    c->rsi = esi; c->r15 = (uint64_t)r15; c->rax = rax; c->rdx = rdx; c->r8 = r8; c->r9 = r9; c->r11 = r11;
    xmm_set(&c->xmm[0], x0); xmm_set(&c->xmm[1], x1); xmm_set(&c->xmm[2], x2); xmm_set(&c->xmm[3], x3);
    c->r10 = rd64(GVA(prey_edition()->addresses.occlusion_context));
    c->rip = prey_edition()->addresses.native_merge_rip;
}

/* 0x1802423CD, the loop fragment of the coverage-buffer reprojection 0x180242150 (JobSystem workers:
 * ~14% of their samples).  For every row in [r10d, ebx) and every pixel x of the 256-pixel row with
 * the previous frame's depth D (r11, 4 at a time) and x vector X (xmm4, += [0x181C9C830] per group):
 *     P = D*v54 + v55 + v53*row + X*v52      (4 lanes, in this order; v52 [rsp+60h], v53 [rsp+70h],
 *     Q = P / maxps(P.w, eps)                  v54 [rbp-80h], v55 [rbp-70h], eps xmm6)
 *     R = Q.z*m2 + m3 + Q.y*m1 + Q.x*m0      (m0 [rbp-40h], m1 [rbp-60h], m2 [rbp-30h], m3 [rbp-20h])
 *     if R.z > a7: (x', y', z) = D >= a5 ? (cvtt(R.x / maxps(R.w, eps)), cvtt(R.y / ...), R.z)
 *                                        : (x, row, xmm7)
 *                  if 0 <= x' < 256 and 0 <= y' < 128: t = dst[y'*256 + x'] (rsi);
 *                                                     dst[..] = minss(t > 0 ? t : a4, z)
 * The original computes one pixel at a time with the lanes as the x/y/z/w components; the kernel does
 * the same lane operations for the four pixels of a group at once (one NEON register per component)
 * and scatters in pixel order.  It then runs the lifted epilogue 0x180242615 like the original's
 * fall-through; scratch registers and the dead frame slots are not written. */
static void native_1802423CD(CPU *c) {
    const uint64_t rsp = c->rsp, rbp = c->rbp, dst = c->rsi;
    int32_t row = (int32_t)c->r10;
    const int32_t end = (int32_t)c->rbx;
    if (!(row < end)) { (prey_edition()->originals.raster_rows)(c); return; }         /* the original only falls through with rows */
    const float a7 = rdss(rbp + 0x110u), a5 = c->xmm[8].f32[0], a4 = c->xmm[9].f32[0], near_z = c->xmm[7].f32[0];
    const float one = rdss(GVA(prey_edition()->addresses.float_one));
    float v52[4], v54[4], v55[4], m0[4], m1[4], m2[4], m3[4], eps[4];
    memcpy(v52, (const void *)(uintptr_t)(rsp + 0x60u), 16);
    memcpy(v54, (const void *)(uintptr_t)(rbp - 0x80u), 16);
    memcpy(v55, (const void *)(uintptr_t)(rbp - 0x70u), 16);
    memcpy(m0, (const void *)(uintptr_t)(rbp - 0x40u), 16);
    memcpy(m1, (const void *)(uintptr_t)(rbp - 0x60u), 16);
    memcpy(m2, (const void *)(uintptr_t)(rbp - 0x30u), 16);
    memcpy(m3, (const void *)(uintptr_t)(rbp - 0x20u), 16);
    memcpy(eps, c->xmm[6].f32, 16);
    const float32x4_t v53 = ldq(rsp + 0x70u), xreset = ldq(GVA(prey_edition()->addresses.raster_x_start)), xstep = ldq(GVA(prey_edition()->addresses.raster_x_step));
    const float32x4_t a7q = vdupq_n_f32(a7), a5q = vdupq_n_f32(a5);
    float32x4_t xv = xmmq(&c->xmm[4]);
    float rowf = c->xmm[0].f32[0];
    uint64_t src = c->r11;
    do {
        float rt[4];
        vst1q_f32(rt, vmulq_f32(v53, vdupq_n_f32(rowf)));    /* mulps xmm11, bcast(row) */
        for (int32_t gx = 0; gx < 256; gx += 4, src += 16u) {
            const float32x4_t d = ldq(src);
            float32x4_t P[4], Q[3], R[4];
            for (int j = 0; j < 4; ++j)
                P[j] = vaddq_f32(vaddq_f32(vaddq_f32(vmulq_n_f32(d, v54[j]), vdupq_n_f32(v55[j])), vdupq_n_f32(rt[j])),
                                 vmulq_n_f32(xv, v52[j]));
            for (int j = 0; j < 3; ++j) Q[j] = vdivq_f32(P[j], sse_maxps4(P[3], vdupq_n_f32(eps[j])));
            for (int j = 0; j < 4; ++j)
                R[j] = vaddq_f32(vaddq_f32(vaddq_f32(vmulq_n_f32(Q[2], m2[j]), vdupq_n_f32(m3[j])), vmulq_n_f32(Q[1], m1[j])),
                                 vmulq_n_f32(Q[0], m0[j]));
            const uint32x4_t zpass = vcgtq_f32(R[2], a7q);
            if (vmaxvq_u32(zpass)) {
                const uint32x4_t far = vcgeq_f32(d, a5q);
                const float32x4_t X = vdivq_f32(R[0], sse_maxps4(R[3], vdupq_n_f32(eps[0])));
                const float32x4_t Y = vdivq_f32(R[1], sse_maxps4(R[3], vdupq_n_f32(eps[1])));
                float xs[4], ys[4], zs[4];
                uint32_t zp[4], fp[4];
                vst1q_f32(xs, X); vst1q_f32(ys, Y); vst1q_f32(zs, R[2]); vst1q_u32(zp, zpass); vst1q_u32(fp, far);
                for (int k = 0; k < 4; ++k) {
                    if (!zp[k]) continue;
                    int32_t ix, iy;
                    float z;
                    if (fp[k]) { ix = cvtt_i32(xs[k]); iy = cvtt_i32(ys[k]); z = zs[k]; }
                    else { ix = gx + k; iy = row; z = near_z; }
                    if (ix < 0 || iy < 0 || ix >= 256 || iy >= 128) continue;
                    const uint64_t at = dst + (uint64_t)(int64_t)(int32_t)(((uint32_t)iy << 8) + (uint32_t)ix) * 4u;
                    float t = rdss(at);
                    if (!(t > 0.0f)) t = a4;
                    wrss(at, sse_minf(t, z));
                }
            }
            xv = vaddq_f32(xv, xstep);
        }
        rowf = guest_addss(rowf, one);
        wrss(rbp + 0x100u, rowf);
        ++row;
        xv = xreset;
    } while (row < end);
    (prey_edition()->originals.raster_rows_epilogue)(c);
}

/* 0x18023CFC8, the scan fragment of the coverage-buffer triangle test 0x18023CE80 (called per occluder
 * triangle by 0x18023D860/0x180242BD0; JobSystem workers ~10% since the packed compares are lifted
 * right: with lane 0 only, its all-ones start mask cmpeqps xmm6, xmm6 had three zero lanes and the
 * test answered "visible" after the first row).  Over the rows [r8w, r11d) and the 4-pixel groups
 * [r10w, r9d) of the bounding box, with the edge functions e0 = y*E0 - x*E1, e1 = x*E3 - y*E2 and
 * e2 = 1 - e0 - e1 stepped per group (E = a10 in xmm2, x/y from the box start a9 = cvtdq2ps - v13):
 *     m &= ((e0 | e1 | e2) bit patterns) | (depth <= min z of the three vertices)
 * and the triangle is visible (al = 1) as soon as a row leaves a lane of m without its sign bit;
 * al = 0 when every row is covered.  The kernel writes a9 as the original does, sets al (the upper
 * rax bits as the original leaves them) and runs the lifted tail 0x18023D154 (xmm6, epilogue). */
static void native_18023CFC8(CPU *c) {
    const uint64_t a9 = c->rax;
    const float32x4_t E = xmmq(&c->xmm[2]), one = xmmq(&c->xmm[12]), zero = vdupq_n_f32(0.0f);
    const float32x4_t v28 = vsubq_f32(xmmq(&c->xmm[7]), xmmq(&c->xmm[5]));
    const float32x4_t vmin = sse_minps4(sse_minps4(ldq(c->rdx), ldq(c->rsi)), ldq(c->rdi));
    stq(a9, v28);
    const uint64_t buf = rd64(c->rbx + 0x68u);
    const float32x4_t E0 = vdupq_laneq_f32(E, 0), E1 = vdupq_laneq_f32(E, 1), E3 = vdupq_laneq_f32(E, 3);
    const float32x4_t nE2 = vsubq_f32(zero, vdupq_laneq_f32(E, 2));
    const float32x4_t x0 = vaddq_f32(vdupq_laneq_f32(v28, 0), ldq(GVA(prey_edition()->addresses.raster_x_start)));
    const float32x4_t zmin = vdupq_laneq_f32(vmin, 2), four = ldq(GVA(prey_edition()->addresses.raster_x_step));
    const float32x4_t v38 = vmulq_f32(x0, E3), v40 = vsubq_f32(zero, vmulq_f32(x0, E1));
    const float32x4_t v42 = vsubq_f32(zero, vmulq_f32(four, E1)), v41 = vmulq_f32(four, E3);
    const float32x4_t v44 = vaddq_f32(v42, v41);
    uint32x4_t m = vceqq_f32(xmmq(&c->xmm[6]), xmmq(&c->xmm[6]));
    float32x4_t y = vdupq_laneq_f32(v28, 1);
    const uint32_t x_start = (uint32_t)c->r10, x_end = (uint32_t)c->r9, y_end = (uint32_t)c->r11;
    uint16_t row = (uint16_t)c->r8;
    for (;;) {
        const uint32_t at = ((uint32_t)row << 8) + x_start;
        ++row;
        float32x4_t e0 = vaddq_f32(vmulq_f32(y, E0), v40), e1 = vaddq_f32(vmulq_f32(y, nE2), v38);
        float32x4_t e2 = vsubq_f32(vsubq_f32(one, e0), e1);
        const float *p = (const float *)(uintptr_t)(buf + (uint64_t)at * 4u);
        uint16_t x = (uint16_t)x_start;
        do {
            const uint32x4_t t = vorrq_u32(vreinterpretq_u32_f32(e2), vorrq_u32(vreinterpretq_u32_f32(e0), vreinterpretq_u32_f32(e1)));
            e0 = vaddq_f32(e0, v42); e1 = vaddq_f32(e1, v41); e2 = vsubq_f32(e2, v44);
            x = (uint16_t)(x + 4u);
            m = vandq_u32(vorrq_u32(vcleq_f32(vld1q_f32(p), zmin), t), m);
            p += 4;
        } while ((uint32_t)x < x_end);
        if (vminvq_u32(vshrq_n_u32(m, 31)) == 0) { c->rax = 1; break; }     /* movmskps & 15 != 15: visible */
        y = vaddq_f32(y, one);
        if (!((uint32_t)row < y_end)) { c->rax = (uint32_t)row & 0xFFFFFF00u; break; }
    }
    (prey_edition()->originals.paint_spans_epilogue)(c);
}

/* 0x1802426E5, the loop fragment of 0x180242640: the coverage buffer's 3x3 dilation into the output
 * buffer (JobSystem workers: ~6%).  For every row in [rdx, rbp) of the grid r11 (256 floats a row) and
 * every 4-pixel group: V = maxps of the group in the rows above/at/below (clamped to 0..127), and the
 * horizontal neighbours through lane masks and shufps 4E/1B maxps reductions (the left neighbour of
 * the first group is xmm6 = 0, the right one of the last group is the last group again); then
 *     D = (dilated <= 0) ? a4 : dilated;   v = ((center <= 0) ? D : center) + off;
 *     out = v*scale + scale + v                 (a4 xmm10, off xmm11, scale xmm9, output r12)
 * Every operation is the original's, in its order (see dil_group); the kernel then runs the lifted
 * epilogue 0x180242BA6. */
struct dil_k {
    uint32x4_t m7D0, m7F0, m890, m860, m7E0, m7B0, m880, m7C0;
    float32x4_t z6, z158, z148, z138, z108, zE8, z168, a4v, offv, scalev;
};
static inline float32x4_t dil_group(float32x4_t Vp, float32x4_t V, float32x4_t Vn, float32x4_t C, const struct dil_k *k) {
    float32x4_t x2 = f_or(k->z168, f_and(Vp, k->m860));
    float32x4_t x1 = f_or(k->z158, f_and(V, k->m7D0));
    x2 = sse_maxps4(x2, x1);
    x2 = sse_maxps4(x2, shuf_4E(x2));
    x1 = f_or(k->z148, f_and(V, k->m7F0));
    x1 = sse_maxps4(x1, shuf_4E(x1));
    x1 = sse_maxps4(x1, shuf_1B(x1));
    float32x4_t x0 = shuf_1B(x2);
    x1 = f_and(x1, k->m7C0);
    x2 = sse_maxps4(x2, x0);
    x1 = f_or(x1, f_andnot(k->m7C0, x2));
    float32x4_t x3 = f_or(k->z138, f_and(V, k->m890));
    x3 = sse_maxps4(x3, shuf_4E(x3));
    x3 = sse_maxps4(x3, shuf_1B(x3));
    x3 = f_or(f_and(x3, k->m7E0), f_andnot(k->m7E0, x1));
    x2 = f_or(k->z108, f_and(Vn, k->m7B0));
    x1 = f_or(k->zE8, f_and(V, k->m880));
    x2 = sse_maxps4(x2, x1);
    x2 = sse_maxps4(x2, shuf_4E(x2));
    x2 = sse_maxps4(x2, shuf_1B(x2));
    x2 = f_or(f_and(x2, k->m860), f_andnot(k->m860, x3));
    x1 = vbslq_f32(vcleq_f32(x2, k->z6), k->a4v, x2);
    x1 = vbslq_f32(vcleq_f32(C, k->z6), x1, C);
    x1 = vaddq_f32(x1, k->offv);
    return vaddq_f32(vaddq_f32(vmulq_f32(x1, k->scalev), k->scalev), x1);
}
static inline uint32x4_t dil_mask(uint32x4_t raw) { return vreinterpretq_u32_s32(vshrq_n_s32(vreinterpretq_s32_u32(raw), 31)); }
static void native_1802426E5(CPU *c) {
    int64_t rows = (int64_t)c->rbp - (int64_t)c->rdx;
    if (rows <= 0) { (prey_edition()->originals.dilate_coverage)(c); return; }            /* the original only falls through with rows */
    struct dil_k k;
    k.m7D0 = dil_mask(vld1q_u32((const uint32_t *)(uintptr_t)GVA(prey_edition()->addresses.dilation_mask_first)));
    k.m7F0 = dil_mask(vld1q_u32((const uint32_t *)(uintptr_t)GVA(prey_edition()->addresses.dilation_mask_second)));
    k.m890 = dil_mask(vld1q_u32((const uint32_t *)(uintptr_t)GVA(prey_edition()->addresses.dilation_mask_third)));
    k.m860 = dil_mask(vld1q_u32((const uint32_t *)(uintptr_t)GVA(prey_edition()->addresses.dilation_mask_fourth)));
    k.m7E0 = dil_mask(vld1q_u32((const uint32_t *)(uintptr_t)GVA(prey_edition()->addresses.dilation_mask_fifth)));
    k.m7B0 = dil_mask(vld1q_u32((const uint32_t *)(uintptr_t)GVA(prey_edition()->addresses.dilation_mask_sixth)));
    k.m880 = dil_mask(vld1q_u32((const uint32_t *)(uintptr_t)GVA(prey_edition()->addresses.dilation_mask_seventh)));
    k.m7C0 = dil_mask(vld1q_u32(c->xmm[3].u32));
    k.z6 = xmmq(&c->xmm[6]);
    k.z158 = f_andnot(k.m7D0, k.z6); k.z148 = f_andnot(k.m7F0, k.z6); k.z138 = f_andnot(k.m890, k.z6);
    k.z108 = f_andnot(k.m7B0, k.z6); k.zE8 = f_andnot(k.m880, k.z6); k.z168 = f_andnot(k.m860, k.z6);
    k.a4v = xmmq(&c->xmm[10]); k.offv = xmmq(&c->xmm[11]); k.scalev = xmmq(&c->xmm[9]);
    const uint64_t r11 = c->r11;
    uint64_t out = c->r12, rdi = c->r9 + 1u, rbx = (c->rdx << 10) + r11, rsi = c->rdx << 6;
    uint32_t r9d = (uint32_t)c->r9 - 1u;
    do {
        uint64_t up64 = rdi - 2u, dn64;
        uint32_t up32 = r9d, dn32 = r9d + 2u;
        if ((int32_t)r9d <= 0) { up64 = 0; up32 = 0; }
        if ((int32_t)dn32 >= 127) { dn32 = 127; dn64 = 127; } else dn64 = rdi;
        float32x4_t C = ldq(rbx), Cn = ldq(rbx + 16u), Vp = k.z6;
        float32x4_t V = sse_maxps4(sse_maxps4(ldq(r11 + (up64 << 10)), C), ldq(r11 + (dn64 << 10)));
        float32x4_t Vn = sse_maxps4(sse_maxps4(ldq(r11 + (uint64_t)(int64_t)(int32_t)((up32 << 6) + 1u) * 16u), Cn),
                                    ldq(r11 + (uint64_t)(int64_t)(int32_t)((dn32 << 6) + 1u) * 16u));
        const uint64_t r8 = up64 << 6, r10 = dn64 << 6;
        uint64_t r14 = 1;
        for (int32_t edx = 1; edx <= 64; ) {
            stq(out, dil_group(Vp, V, Vn, C, &k));
            out += 16u;
            ++r14; ++edx;
            const uint64_t g = edx < 63 ? r14 : 63u;
            Vp = V; V = Vn; C = Cn;
            const float32x4_t U = ldq(r11 + (g + r8) * 16u);
            Cn = ldq(r11 + (rsi + g) * 16u);
            Vn = sse_maxps4(sse_maxps4(U, Cn), ldq(r11 + (r10 + g) * 16u));
        }
        ++r9d; ++rdi; rbx += 0x400u; rsi += 0x40u;
    } while (--rows);
    (prey_edition()->originals.dilate_coverage_epilogue)(c);
}

/* 0x181AD10CC, the sample loop of Wwise's look-ahead peak limiter 0x181AD1040 (AK::EventManager: ~27%
 * of that thread).  Per stereo frame: both inputs * -12 dB clamped to [-1, 1] go into the delay lines
 * (A/B at a1 + 4*v89 + 4*i), the larger magnitude into the peak window (B[v15 + i]); the window's peak
 * |max| (an O(window) scan), a hold/attack/release envelope, its moving average over the FIR buffer
 * (an O(length) sum with the coefficient A[v90]) and a 600-entry gain curve give the gain of the
 * delayed samples.  The kernel does every scalar step as the lifted C does (mulss/addss through
 * guest_mulss/guest_addss, subss plain, comiss as sse_compare); the two scans differ in form only:
 *   - window: |best| is the largest abs-bit pattern of the non-NaN entries (the original keeps an
 *     entry when |e| > |best|, NaN never; only |best| is used afterwards), so an integer NEON max;
 *   - FIR: the same products added one by one in the same order with plain float operations, which
 *     equal guest_* when no step is NaN; a NaN sum is redone with the guest_* operations.
 * Then the lifted epilogue 0x181AD1719 (hold counter, window and FIR positions back into the object). */
static uint32_t lim_absmax_bits(uint64_t p, int32_t n) {
    const uint32_t *q = (const uint32_t *)(uintptr_t)p;
    const uint32x4_t am = vdupq_n_u32(0x7FFFFFFFu), inf = vdupq_n_u32(0x7F800000u);
    uint32x4_t m0 = vdupq_n_u32(0), m1 = m0;
    int32_t i = 0;
    for (; i + 8 <= n; i += 8) {
        const uint32x4_t u0 = vandq_u32(vld1q_u32(q + i), am), u1 = vandq_u32(vld1q_u32(q + i + 4), am);
        m0 = vmaxq_u32(m0, vandq_u32(u0, vcleq_u32(u0, inf)));
        m1 = vmaxq_u32(m1, vandq_u32(u1, vcleq_u32(u1, inf)));
    }
    uint32_t r = vmaxvq_u32(vmaxq_u32(m0, m1));
    for (; i < n; ++i) {
        const uint32_t u = q[i] & 0x7FFFFFFFu;
        if (u <= 0x7F800000u && u > r) r = u;
    }
    return r;
}
static float lim_fir_exact(uint64_t a1, int64_t v90, uint32_t v87, int32_t n16, float coef) {
    float acc = 0.0f, xp = rdss(a1 + 0xF08u + (uint64_t)v90 * 4u);
    uint64_t r11 = (uint64_t)(int64_t)(int32_t)v87;
    uint32_t r10d = 0;
    if (n16 >= 4) {
        uint32_t nb = ((uint32_t)(n16 - 4) >> 2) + 1u;
        uint64_t p = a1 + (r11 + 0x3C4u) * 4u;
        r10d = nb * 4u;
        r11 = (uint32_t)r11 + r10d;
        for (; nb; --nb, p += 16u) {
            float t1 = guest_mulss(xp, coef), t0 = guest_mulss(coef, rdss(p - 8u));
            acc = guest_addss(t1, acc);
            t1 = guest_mulss(coef, rdss(p - 4u));
            acc = guest_addss(acc, t0);
            t0 = guest_mulss(coef, rdss(p));
            acc = guest_addss(acc, t1);
            xp = rdss(p + 4u);
            acc = guest_addss(acc, t0);
        }
    }
    if ((int32_t)r10d < n16) {
        uint64_t p = a1 + ((uint64_t)(int64_t)(int32_t)(uint32_t)r11 + 0x3C2u) * 4u;
        for (uint32_t k = (uint32_t)n16 - r10d; k; --k, p += 4u) {
            acc = guest_addss(acc, guest_mulss(xp, coef));
            xp = rdss(p);
        }
    }
    return acc;
}
static float lim_fir(uint64_t a1, int64_t v90, uint32_t v87, int32_t n16, float coef) {
    if (n16 <= 0) return 0.0f;
    if ((int64_t)(int32_t)v87 != v90 + 1 || v90 + 1 + (int64_t)n16 > INT32_MAX) return lim_fir_exact(a1, v90, v87, n16, coef);
    const float *b = (const float *)(uintptr_t)(a1 + 0xF08u + (uint64_t)v90 * 4u);
    const float32x4_t cq = vdupq_n_f32(coef);
    float acc = 0.0f;
    int32_t k = 0;
    for (; k + 4 <= n16; k += 4) {
        float p[4];
        vst1q_f32(p, vmulq_f32(cq, vld1q_f32(b + k)));
        acc += p[0]; acc += p[1]; acc += p[2]; acc += p[3];
    }
    for (; k < n16; ++k) acc += coef * b[k];
    return acc == acc ? acc : lim_fir_exact(a1, v90, v87, n16, coef);
}
static inline float lim_clamp(float x, float hi, float lo) {
    if (!(x >= hi)) { if (!(x > lo)) x = lo; }                  /* comiss x, 1; jb -> comiss x, -1; ja */
    else x = hi;
    return x;
}
static void native_181AD10CC(CPU *c) {
    const uint32_t am = c->xmm[3].u32[0];
    if (am != 0x7FFFFFFFu) { (prey_edition()->originals.audio_limiter)(c); return; }    /* xmm3 is always the abs mask of 0x181C7EB60 */
    const uint64_t a1 = c->rbx, S = a1 + 8u, T = a1 + 0xF10u, B = a1 + 0xF08u, rsp = c->rsp;
    const float one = rdss(GVA(prey_edition()->addresses.float_one)), mone = rdss(GVA(prey_edition()->addresses.float_negative_one)), K = rdss(GVA(prey_edition()->addresses.limiter_coefficient));
    const float two = rdss(GVA(prey_edition()->addresses.float_two)), k599 = rdss(GVA(prey_edition()->addresses.limiter_secondary_coefficient));
    const uint64_t dmask = rd64(GVA(prey_edition()->addresses.limiter_double_mask));
    const int64_t v89 = (int64_t)(int32_t)c->r10, v15 = (int64_t)(int32_t)c->rbp, v90 = (int64_t)(int32_t)c->rax;
    const uint32_t v87 = (uint32_t)c->rax + 1u;
    const uint64_t delta = c->r8 - c->r14;
    const int32_t n1 = (int32_t)c->rsi, n16 = (int32_t)c->r13, hold_reload = (int32_t)rd32(rsp + 4u);
    int64_t fir_w = (int64_t)(int32_t)c->r12, widx64 = (int64_t)(int32_t)c->r9;
    uint32_t widx = (uint32_t)c->r9, fidx = (uint32_t)c->r12, count = (uint32_t)c->rcx;
    int32_t hold = (int32_t)c->rdi;
    uint64_t in = c->r14, outA = rd64(rsp + 0x118u), outB = rd64(rsp + 0x120u);
    do {
        float x0 = rdss(in + delta), x1;
        --count;
        x1 = rdss(in); in += 4u;
        x0 = lim_clamp(guest_mulss(x0, K), one, mone);
        x1 = lim_clamp(guest_mulss(x1, K), one, mone);
        uint32_t next = widx + 1u;
        uint64_t next64 = (uint64_t)widx64 + 1u;
        if (!((int32_t)next < n1)) { next = 0; next64 = 0; }
        const uint64_t line = (uint64_t)v89 + (uint64_t)widx64, win = (uint64_t)widx64 + (uint64_t)v15;
        const float oldA = rdss(a1 + line * 4u);
        wrss(a1 + line * 4u, x0);
        const float oldB = rdss(a1 + line * 4u + 0xF08u);
        wrss(a1 + line * 4u + 0xF08u, x1);
        wrss(T + 4u, oldA);
        wrss(T + 8u, oldB);
        wrss(T + 0xCu, abs_bits(oldA, am) > abs_bits(oldB, am) ? oldA : oldB);
        const float ax1 = abs_bits(x1, am), ax0 = abs_bits(x0, am);
        wrss(B + win * 4u, ax1 > ax0 ? x1 : x0);
        uint32_t best_bits = lim_absmax_bits(B + (uint64_t)v15 * 4u, n1);
        float ab;
        memcpy(&ab, &best_bits, 4);                           /* |best| */
        float pk = ax1 > ax0 ? ax1 : ax0;
        const float thr = rdss(S + 0xCu), env = rdss(S + 0x10u);
        if (pk >= one) pk = one;
        if (!(abs_bits(thr, am) > abs_bits(pk, am))) pk = thr;
        float hv = rdss(T + 0x14u);
        {
            double dp = (double)pk, dh = (double)hv;
            uint64_t bp, bh;
            memcpy(&bp, &dp, 8); memcpy(&bh, &dh, 8); bp &= dmask; bh &= dmask; memcpy(&dp, &bp, 8); memcpy(&dh, &bh, 8);
            if (dp > dh) { hold = hold_reload; hv = pk; }
        }
        hv = abs_bits(hv, am);
        wrss(T + 0x14u, hv);
        float d = hv - env;
        const float q = rdss(T + 0x18u);
        if (abs_bits(q, am) > abs_bits(d, am)) d = q;
        hold = (int32_t)((uint32_t)hold - 1u);
        wrss(T + 0x18u, d);
        float c6 = rdss(S + 0x18u), c7 = rdss(S + 0x1Cu), z5 = 0.0f;
        if (hold < 0) hold = 0;
        if (!(hold > 0)) { z5 = c6; c7 = 0.0f; }
        const float h6 = rdss(T + 0x14u);
        d = guest_mulss(d, c7);
        float t0 = ab - rdss(S + 0x10u);
        d = guest_addss(d, rdss(S + 0x10u));
        t0 = guest_mulss(t0, z5);
        d = guest_addss(d, t0);
        if (!(abs_bits(h6, am) > abs_bits(d, am))) d = h6;
        wrss(T + 0x18u, hold > 0 ? rdss(T + 0x18u) : 0.0f);
        const float big = rdss(T + 0xCu), abig = abs_bits(big, am);
        if (abig > abs_bits(d, am)) d = big;
        d = abs_bits(d, am);
        wrss(S + 0x10u, d);
        float h2 = rdss(T + 0x14u);
        if (abig > d) h2 = big;
        wrss(T + 0x14u, abs_bits(h2, am));
        const float sm = rdss(T + 0x1Cu), rel = rdss(S + 0x20u), att = rdss(S + 0x24u);
        const float ce = abs_bits(sm, am) >= ab ? rel : att;
        const float e = rdss(S + 0x10u);
        float t = guest_addss(guest_mulss(ab - sm, ce), sm);
        wrss(T + 0x1Cu, t);
        if (e > t) t = e;
        wrss(S + 0x10u, t);
        const float h3 = hold > 0 ? rdss(T + 0x14u) : t;
        /* the moving average */
        ++fidx;
        int64_t fnext = fir_w + 1;
        wrss(T + 0x14u, h3);
        if (!(fnext < (int64_t)n16)) { fidx = 0; fnext = 0; }
        wrss(B + (uint64_t)(fir_w + v90) * 4u, t);
        fir_w = fnext;
        const float acc = lim_fir(a1, v90, v87, n16, rdss(a1 + (uint64_t)v90 * 4u));   /* coefficient A[v90] */
        /* the gain curve */
        float u = guest_mulss(acc, two) - guest_mulss(acc, acc);
        float v = guest_mulss(u, two) - guest_mulss(u, u);
        v = guest_mulss(v, k599);
        const int32_t ki = cvtt_i32(v);
        const uint64_t ta = T + (uint64_t)(int64_t)ki * 4u;
        const float diff = guest_mulss(rdss(ta + 0x28u) - rdss(ta + 0x24u), v - (float)ki);
        const float g = guest_addss(diff, rdss(ta + 0x24u));
        const float m13 = rdss(S + 0x34u);
        wrss(S + 0x34u, abs_bits(m13, am) > abs_bits(g, am) ? m13 : g);
        /* channel A, then B */
        const float oA = rdss(T + 4u), pA = rdss(S + 0x38u);
        const float yA = guest_mulss(guest_mulss(oA, g), rdss(S + 0x3Cu));
        wrss(S + 0x38u, abs_bits(oA, am) > abs_bits(pA, am) ? oA : pA);
        const float qA = rdss(S + 0x44u);
        wrss(S + 0x44u, abs_bits(yA, am) > abs_bits(qA, am) ? yA : qA);
        wrss(outA, yA); outA += 4u;
        const float oB = rdss(T + 8u), pB = rdss(S + 0x48u);
        const float yB = guest_mulss(guest_mulss(oB, g), rdss(S + 0x4Cu));
        wrss(S + 0x48u, abs_bits(oB, am) > abs_bits(pB, am) ? oB : pB);
        const float qB = rdss(S + 0x54u);
        wrss(S + 0x54u, abs_bits(yB, am) > abs_bits(qB, am) ? yB : qB);
        wrss(outB, yB); outB += 4u;
        widx = next; widx64 = (int64_t)next64;
    } while (count);
    c->rdi = (uint32_t)hold; c->r9 = widx; c->r12 = fidx; c->rdx = T;
    (prey_edition()->originals.audio_limiter_epilogue)(c);
}

/* ---- self test: lifted body and kernel on the same synthetic state ---- */

static uint32_t test_rng = 0x9E3779B9u;
static uint32_t test_next(void) {
    test_rng ^= test_rng << 13; test_rng ^= test_rng >> 17; test_rng ^= test_rng << 5;
    return test_rng;
}
static float test_float(void) {
    static const uint32_t special[] = {
        0x00000000u, 0x80000000u, 0x7F800000u, 0xFF800000u, 0x7FC00000u, 0xFFC00001u, 0x7FA00000u,
        0x7F800001u, 0x00000001u, 0x807FFFFFu, 0x00400000u, 0x7F7FFFFFu, 0xFF7FFFFFu, 0x3F800000u,
    };
    uint32_t r = test_next(), bits;
    if (r % 5u == 0) bits = special[test_next() % (sizeof special / sizeof special[0])];
    else bits = test_next();
    float f;
    memcpy(&f, &bits, 4);
    return f;
}

/* One case: `vectors` headers, sizes 0..40 floats, some begin > end, in one arena; both runs get
 * byte-identical arenas.  Compares the arena, RSP and the registers the kernel must not change. */
static int test_18036FA20_case(unsigned vectors, float x, unsigned *floats_checked) {
    enum { OBJ = 0x60, HDR = 0x18, MAXF = 40 };
    size_t floats_bytes = (size_t)vectors * MAXF * 4u + 64u;
    size_t arena = OBJ + (size_t)vectors * HDR + floats_bytes + 64u;
    unsigned char *a = calloc(1, arena), *b = calloc(1, arena);
    uint64_t stack_a[8] = {0}, stack_b[8] = {0};
    int ok = 1;
    if (!a || !b) { free(a); free(b); return 0; }
    uint64_t base = (uintptr_t)a, hdr = base + OBJ, data = hdr + (uint64_t)vectors * HDR;
    data = (data + 15u) & ~UINT64_C(15);
    wr64(base + 0x48, hdr);
    wr64(base + 0x50, hdr + (uint64_t)vectors * HDR);
    for (unsigned v = 0; v < vectors; ++v) {
        unsigned n = test_next() % (MAXF + 1u);
        uint64_t begin = data + (uint64_t)v * MAXF * 4u + (test_next() % 4u) * 4u;
        if (n > MAXF - 5u) n = MAXF - 5u;
        uint64_t stop = begin + (uint64_t)n * 4u;
        if (test_next() % 7u == 0) stop += 1u + test_next() % 3u;   /* count rounds up */
        if (test_next() % 13u == 0) { uint64_t t = begin; begin = stop; stop = t; }  /* begin > end */
        wr64(hdr + (uint64_t)v * HDR, begin);
        wr64(hdr + (uint64_t)v * HDR + 8, stop);
        wr64(hdr + (uint64_t)v * HDR + 16, stop);
        for (unsigned i = 0; i < MAXF; ++i) {
            float f = test_float();
            memcpy((void *)(uintptr_t)(data + (uint64_t)v * MAXF * 4u + i * 4u), &f, 4);
        }
        *floats_checked += n;
    }
    /* Same layout at b: relocate every pointer by the arena delta. */
    memcpy(b, a, arena);
    uint64_t delta = (uintptr_t)b - (uintptr_t)a;
    wr64((uintptr_t)b + 0x48, rd64(base + 0x48) + delta);
    wr64((uintptr_t)b + 0x50, rd64(base + 0x50) + delta);
    for (unsigned v = 0; v < vectors; ++v)
        for (unsigned k = 0; k < 3; ++k) {
            uint64_t at = (uintptr_t)b + OBJ + (uint64_t)v * HDR + k * 8u;
            wr64(at, rd64(at) + delta);
        }

    CPU *ca = calloc(1, sizeof(CPU)), *cb = calloc(1, sizeof(CPU));
    if (!ca || !cb) { free(ca); free(cb); free(a); free(b); return 0; }
    for (unsigned r = 0; r < 16; ++r)
        for (unsigned k = 0; k < 4; ++k) cb->xmm[r].u32[k] = ca->xmm[r].u32[k] = test_next();
    ca->rbx = cb->rbx = 0x1111; ca->rbp = cb->rbp = 0x2222; ca->rsi = cb->rsi = 0x3333;
    ca->rdi = cb->rdi = 0x4444; ca->r12 = cb->r12 = 0x5555; ca->r13 = cb->r13 = 0x6666;
    ca->r14 = cb->r14 = 0x7777; ca->r15 = cb->r15 = 0x8888;
    ca->xmm[1].f32[0] = x; cb->xmm[1].f32[0] = x;
    ca->rcx = base; cb->rcx = (uintptr_t)b;
    stack_a[4] = stack_b[4] = UINT64_C(0x180369B3B);
    ca->rsp = (uintptr_t)&stack_a[4]; cb->rsp = (uintptr_t)&stack_b[4];
    CPU before;
    memcpy(&before, cb, sizeof(CPU));
    unsigned char *headers = malloc((size_t)vectors * HDR + 1u);
    if (headers) memcpy(headers, b + OBJ, (size_t)vectors * HDR);

    (prey_edition()->originals.subtract_vector_elements)(ca);
    native_18036FA20(cb);

    /* Floats: compare the bits of every slot; headers must be unchanged in both. */
    for (unsigned v = 0; v < vectors && ok; ++v)
        for (unsigned i = 0; i < MAXF; ++i) {
            uint64_t off = (data - base) + (uint64_t)v * MAXF * 4u + i * 4u;
            if (memcmp(a + off, b + off, 4)) { ok = 0; break; }
        }
    /* Neither run writes the object or the vector headers. */
    if (rd64(base + 0x48) != hdr || rd64((uintptr_t)b + 0x48) != hdr + delta) ok = 0;
    if (rd64(base + 0x50) != hdr + (uint64_t)vectors * HDR || rd64((uintptr_t)b + 0x50) != hdr + delta + (uint64_t)vectors * HDR) ok = 0;
    if (!headers || memcmp(headers, b + OBJ, (size_t)vectors * HDR)) ok = 0;
    free(headers);
    if (ca->rsp - (uintptr_t)&stack_a[4] != 8 || cb->rsp - (uintptr_t)&stack_b[4] != 8) ok = 0;
    /* The kernel leaves every register except RSP as it found them. */
    before.rsp = cb->rsp;
    if (memcmp(&before, cb, sizeof(CPU))) ok = 0;
    /* And the original did not touch the callee-saved ones either. */
    if (ca->rbx != 0x1111 || ca->rbp != 0x2222 || ca->rsi != 0x3333 || ca->rdi != 0x4444 ||
        ca->r12 != 0x5555 || ca->r13 != 0x6666 || ca->r14 != 0x7777 || ca->r15 != 0x8888) ok = 0;
    for (unsigned r = 6; r < 16; ++r)
        if (memcmp(&ca->xmm[r], &before.xmm[r], sizeof(XMM))) ok = 0;
    free(ca); free(cb); free(a); free(b);
    return ok;
}

/* cryMemcpy: random sizes (aligned multiples of 16 and odd sizes, up to 48 KB so the 16 KB block
 * loop runs), random alignments; the lifted body and the kernel must leave identical destination
 * bytes, the same al, RSP + 8 and untouched callee-saved registers. */
static int test_1810826D0_case(unsigned *bytes_checked) {
    enum { CAP = 48 * 1024 };
    unsigned char *src = malloc(CAP + 64), *da = malloc(CAP + 64), *db = malloc(CAP + 64);
    uint64_t stack_a[24] = {0}, stack_b[24] = {0};
    int ok = 1;
    if (!src || !da || !db) { free(src); free(da); free(db); return 0; }
    for (unsigned i = 0; i < CAP + 64; ++i) { src[i] = (unsigned char)test_next(); da[i] = db[i] = (unsigned char)test_next(); }
    unsigned kind = test_next() % 4u;
    uint64_t n;
    unsigned so = 0, doff = 0;
    if (kind == 0) n = (uint64_t)(test_next() % 64u) * 16u;                  /* small aligned */
    else if (kind == 1) n = (uint64_t)(test_next() % (CAP / 16u)) * 16u;     /* large aligned */
    else { n = test_next() % (kind == 2 ? 512u : (unsigned)CAP); so = test_next() % 16u; doff = test_next() % 16u; }
    if (n + 32u > CAP) n = CAP - 32u;
    uint64_t s0 = ((uintptr_t)src + 15u) & ~UINT64_C(15), a0 = ((uintptr_t)da + 15u) & ~UINT64_C(15), b0 = ((uintptr_t)db + 15u) & ~UINT64_C(15);
    memcpy((void *)(uintptr_t)b0, (void *)(uintptr_t)a0, CAP);
    CPU *ca = calloc(1, sizeof(CPU)), *cb = calloc(1, sizeof(CPU));
    if (!ca || !cb) { free(ca); free(cb); free(src); free(da); free(db); return 0; }
    for (unsigned r = 0; r < 16; ++r)
        for (unsigned k = 0; k < 4; ++k) cb->xmm[r].u32[k] = ca->xmm[r].u32[k] = test_next();
    ca->rbx = cb->rbx = 0x1111; ca->rbp = cb->rbp = 0x2222; ca->rsi = cb->rsi = 0x3333;
    ca->rdi = cb->rdi = 0x4444; ca->r12 = cb->r12 = 0x5555; ca->r13 = cb->r13 = 0x6666;
    ca->r14 = cb->r14 = 0x7777; ca->r15 = cb->r15 = 0x8888;
    ca->rcx = a0 + doff; cb->rcx = b0 + doff;
    ca->rdx = cb->rdx = s0 + so;
    ca->r8 = cb->r8 = n;
    stack_a[20] = stack_b[20] = UINT64_C(0x18107FBF6);
    ca->rsp = (uintptr_t)&stack_a[20]; cb->rsp = (uintptr_t)&stack_b[20];
    CPU before;
    memcpy(&before, cb, sizeof(CPU));
    (prey_edition()->originals.vector_copy)(ca);
    native_1810826D0(cb);
    if (memcmp((void *)(uintptr_t)a0, (void *)(uintptr_t)b0, CAP)) ok = 0;
    if ((uint8_t)ca->rax != (uint8_t)cb->rax) ok = 0;
    if (ca->rsp - (uintptr_t)&stack_a[20] != 8 || cb->rsp - (uintptr_t)&stack_b[20] != 8) ok = 0;
    if (ca->rbx != 0x1111 || ca->rbp != 0x2222 || ca->rsi != 0x3333 || ca->rdi != 0x4444 ||
        ca->r12 != 0x5555 || ca->r13 != 0x6666 || ca->r14 != 0x7777 || ca->r15 != 0x8888) ok = 0;
    for (unsigned r = 6; r < 16; ++r)
        if (memcmp(&ca->xmm[r], &before.xmm[r], sizeof(XMM)) || memcmp(&cb->xmm[r], &before.xmm[r], sizeof(XMM))) ok = 0;
    before.rsp = cb->rsp; before.rax = cb->rax;
    if (memcmp(&before, cb, sizeof(CPU))) ok = 0;
    if (!ok) fprintf(stderr, "PREY_NATIVE_SELF_TEST kernel=0x1810826D0 mismatch n=%llu so=%u do=%u al=%u/%u\n",
                     (unsigned long long)n, so, doff, (unsigned)(uint8_t)ca->rax, (unsigned)(uint8_t)cb->rax);
    *bytes_checked += (unsigned)n;
    free(ca); free(cb); free(src); free(da); free(db);
    return ok;
}

static float test_range(float lo, float hi) { return lo + (hi - lo) * (float)(test_next() & 0xFFFFFF) / 16777216.0f; }
/* Depth-like values: mostly in (0, 1], sometimes zero, negative or one of test_float's specials. */
static float test_depth(void) {
    const unsigned r = test_next() % 16u;
    if (r == 0) return 0.0f;
    if (r == 1) return -0.0f;
    if (r == 2) return test_range(-1.0f, 0.0f);
    if (r == 3) return test_float();
    return test_range(0.0f, 1.0f);
}
static void test_regs(CPU *c) {
    for (unsigned r = 0; r < 16; ++r)
        for (unsigned k = 0; k < 4; ++k) c->xmm[r].u32[k] = test_next();
    c->rax = test_next(); c->rcx = test_next(); c->rdx = test_next(); c->r8 = test_next(); c->r9 = test_next();
    c->r10 = test_next(); c->r11 = test_next();
    c->rbx = 0x1111; c->rbp = 0x2222; c->rsi = 0x3333; c->rdi = 0x4444; c->r12 = 0x5555; c->r13 = 0x6666;
    c->r14 = 0x7777; c->r15 = 0x8888;
}
static void test_set_lane0(XMM *x, float v) { memset(x, 0, sizeof *x); x->f32[0] = v; }
static void test_bcast(XMM *x, float v) { for (unsigned k = 0; k < 4; ++k) x->f32[k] = v; }
/* After a fragment and its epilogue: callee-saved registers, RSP and xmm6-xmm15 as in the lifted run. */
static int test_same_exit(const CPU *a, const CPU *b) {
    if (a->rbx != b->rbx || a->rbp != b->rbp || a->rsi != b->rsi || a->rdi != b->rdi || a->r12 != b->r12 ||
        a->r13 != b->r13 || a->r14 != b->r14 || a->r15 != b->r15 || a->rsp != b->rsp) return 0;
    return !memcmp(&a->xmm[6], &b->xmm[6], 10 * sizeof(XMM));
}

/* Coverage merge region: 0..6 thread buffers, a row range (sometimes empty), random high bits in r8
 * (the original adds r12d + r8d in 32 bits).  The whole CPU must match R_0001802413A0's except the
 * flags (the lifted region spills its locals there). */
static int test_region_1802413A0_case(unsigned *vectors) {
    enum { GRID = 256 * 128 * 4, OBJ = 0x80 + GRID, THREADS = 6 };
    unsigned char *obj = malloc(OBJ), *save = malloc(OBJ), *res = malloc(OBJ);
    float *bufs = malloc((size_t)THREADS * GRID);
    uint64_t *table = malloc(THREADS * 8);
    CPU *c0 = calloc(1, sizeof(CPU)), *ca = calloc(1, sizeof(CPU)), *cb = calloc(1, sizeof(CPU));
    int ok = 1;
    if (!obj || !save || !res || !bufs || !table || !c0 || !ca || !cb) { ok = 0; goto out; }
    const unsigned threads = test_next() % (THREADS + 1u);
    int32_t start = (int32_t)(test_next() % 128u), count = 1 + (int32_t)(test_next() % 5u);
    if (test_next() % 6u == 0) count = -(int32_t)(test_next() % 3u);
    if (start + count > 128) count = 128 - start;
    memset(obj, 0, 0x80);
    for (uint32_t i = 0; i < 256u * 128u; ++i) {
        const int row = (int)(i >> 8);
        const int used = row >= start && row < start + (count > 0 ? count : 0);
        float f = used ? test_depth() : 0.5f;
        memcpy(obj + 0x80 + i * 4u, &f, 4);
        for (unsigned t = 0; t < THREADS; ++t) bufs[(size_t)t * 256u * 128u + i] = used ? test_depth() : 0.25f;
    }
    for (unsigned t = 0; t < THREADS; ++t) table[t] = (uintptr_t)(bufs + (size_t)t * 256u * 128u);
    wr32((uintptr_t)obj + 0x60, threads);
    wr64((uintptr_t)obj + 0x70, (uintptr_t)table);
    test_regs(c0);
    c0->r10 = (uintptr_t)obj; c0->rsi = 0; c0->r12 = (uint64_t)(int64_t)start;
    c0->r8 = ((uint64_t)test_next() << 32) | (uint32_t)count; c0->r13 = (uint32_t)count;
    memset(&c0->xmm[4], 0, sizeof(XMM));
    c0->rip = prey_edition()->addresses.native_merge_entry;
    memcpy(save, obj, OBJ);
    *ca = *c0; (prey_edition()->originals.raster_region)(ca); memcpy(res, obj, OBJ);
    memcpy(obj, save, OBJ);
    *cb = *c0; native_region_1802413A0(cb);
    if (memcmp(res, obj, OBJ)) ok = 0;
    ca->cf = cb->cf; ca->zf = cb->zf; ca->sf = cb->sf; ca->of = cb->of; ca->pf = cb->pf; ca->af = cb->af;
    if (memcmp(ca, cb, sizeof(CPU))) ok = 0;
    if (!ok) fprintf(stderr, "PREY_NATIVE_SELF_TEST kernel=0x1802413A0 mismatch threads=%u start=%d count=%d mem=%d\n",
                     threads, start, count, memcmp(res, obj, OBJ) != 0);
    *vectors += threads * (unsigned)(count > 0 ? count : 0) * 64u;
out:
    free(obj); free(save); free(res); free(bufs); free(table); free(c0); free(ca); free(cb);
    return ok;
}

/* Reprojection fragment: a frame laid out as 0x180242150 builds it (E = its entry RSP), matrices that
 * map most pixels into the grid (with noise, or fully random), depths around both thresholds and a
 * pre-filled target; 1-3 rows.  The lifted fragment and the kernel both end in the lifted epilogue. */
static int test_1802423CD_case(unsigned *pixels) {
    enum { GRID = 256 * 128 * 4, TSTACK = 16384 };
    unsigned char *stack = malloc(TSTACK), *stack_save = malloc(TSTACK);
    float *srcb = malloc(GRID), *dstb = malloc(GRID), *dsave = malloc(GRID), *dres = malloc(GRID);
    CPU *c0 = calloc(1, sizeof(CPU)), *ca = calloc(1, sizeof(CPU)), *cb = calloc(1, sizeof(CPU));
    int ok = 1;
    if (!stack || !stack_save || !srcb || !dstb || !dsave || !dres || !c0 || !ca || !cb) { ok = 0; goto out; }
    for (unsigned i = 0; i < TSTACK; ++i) stack[i] = (unsigned char)test_next();
    const uint64_t E = ((uintptr_t)stack + TSTACK - 0x400u) & ~UINT64_C(15), rsp = E - 0x1D8u, rbp = E - 0xD8u;
    const int32_t start = (int32_t)(test_next() % 128u);
    int32_t rows = 1 + (int32_t)(test_next() % 3u);
    if (start + rows > 128) rows = 128 - start;
    float v52[4] = {1, 0, 0, 0}, v53[4] = {0, 1, 0, 0}, v54[4] = {0, 0, 1, 0}, v55[4] = {0, 0, 0, 1};
    float m0[4] = {1, 0, 0, 0}, m1[4] = {0, 1, 0, 0}, m2[4] = {0, 0, 1, 0}, m3[4] = {0, 0, 0, 1};
    float *mats[8] = {v52, v53, v54, v55, m0, m1, m2, m3};
    const int random_mats = test_next() % 4u == 0;
    for (unsigned m = 0; m < 8; ++m)
        for (unsigned j = 0; j < 4; ++j)
            mats[m][j] = random_mats ? (test_next() % 9u ? test_range(-2.0f, 2.0f) : test_float()) : mats[m][j] + test_range(-0.02f, 0.02f);
    if (!random_mats) { m3[0] += test_range(-8.0f, 8.0f); m3[1] += test_range(-6.0f, 6.0f); }
    for (unsigned i = 0; i < 256u * 128u; ++i) { srcb[i] = test_depth(); dstb[i] = test_next() % 8u ? test_depth() : 0.0f; }
    const float a5 = test_range(0.0f, 0.3f), a4 = test_range(0.5f, 1.5f), a7 = test_range(-0.1f, 0.2f), near_z = test_range(0.0f, 1.0f);
    memcpy((void *)(uintptr_t)(rsp + 0x60u), v52, 16); memcpy((void *)(uintptr_t)(rsp + 0x70u), v53, 16);
    memcpy((void *)(uintptr_t)(rbp - 0x80u), v54, 16); memcpy((void *)(uintptr_t)(rbp - 0x70u), v55, 16);
    memcpy((void *)(uintptr_t)(rbp - 0x40u), m0, 16); memcpy((void *)(uintptr_t)(rbp - 0x60u), m1, 16);
    memcpy((void *)(uintptr_t)(rbp - 0x30u), m2, 16); memcpy((void *)(uintptr_t)(rbp - 0x20u), m3, 16);
    wrss(rbp + 0x100u, (float)start); wrss(rbp + 0x110u, a7);
    wr64(E - 8u, 0x2222); wr64(E + 0x10u, 0x1111); wr64(E + 0x18u, 0x3333); wr64(E, UINT64_C(0x18024121C));
    test_regs(c0);
    c0->rsp = rsp; c0->rbp = rbp; c0->r10 = (uint32_t)start; c0->rbx = (uint32_t)(start + rows);
    c0->r11 = (uintptr_t)(srcb + (size_t)start * 256u); c0->rsi = (uintptr_t)dstb;
    test_set_lane0(&c0->xmm[0], (float)start);
    memcpy(c0->xmm[3].f32, m1, 16);
    memcpy(c0->xmm[4].f32, (const void *)(uintptr_t)GVA(prey_edition()->addresses.raster_x_start), 16);
    memcpy(c0->xmm[6].f32, (const void *)(uintptr_t)GVA(prey_edition()->addresses.raster_test_increment), 16);
    c0->xmm[7].f32[0] = near_z; test_set_lane0(&c0->xmm[8], a5); c0->xmm[9].f32[0] = a4;
    memcpy(stack_save, stack, TSTACK); memcpy(dsave, dstb, GRID);
    *ca = *c0; (prey_edition()->originals.raster_rows)(ca); memcpy(dres, dstb, GRID);
    memcpy(stack, stack_save, TSTACK); memcpy(dstb, dsave, GRID);
    *cb = *c0; native_1802423CD(cb);
    if (memcmp(dres, dstb, GRID) || !test_same_exit(ca, cb) || ca->rbx != 0x1111 || ca->rsi != 0x3333 || ca->rsp != E + 8u) ok = 0;
    if (!ok) fprintf(stderr, "PREY_NATIVE_SELF_TEST kernel=0x1802423CD mismatch start=%d rows=%d random=%d mem=%d\n",
                     start, rows, random_mats, memcmp(dres, dstb, GRID) != 0);
    *pixels += (unsigned)rows * 256u;
out:
    free(stack); free(stack_save); free(srcb); free(dstb); free(dsave); free(dres); free(c0); free(ca); free(cb);
    return ok;
}

/* Triangle-test fragment: the frame of 0x18023CE80 (E = its entry RSP), a box inside the 256x128 grid,
 * random edge coefficients and depths (visible answers) and covered boxes (every row scanned). */
static int test_18023CFC8_case(unsigned *visible) {
    enum { GRID = 256 * 128 * 4, TSTACK = 16384 };
    unsigned char *stack = malloc(TSTACK), *stack_save = malloc(TSTACK), *obj = calloc(1, 0x100);
    float *grid = malloc(GRID), *vec = malloc(6 * 16);
    CPU *c0 = calloc(1, sizeof(CPU)), *ca = calloc(1, sizeof(CPU)), *cb = calloc(1, sizeof(CPU));
    int ok = 1;
    if (!stack || !stack_save || !obj || !grid || !vec || !c0 || !ca || !cb) { ok = 0; goto out; }
    for (unsigned i = 0; i < TSTACK; ++i) stack[i] = (unsigned char)test_next();
    const uint64_t E = ((uintptr_t)stack + TSTACK - 0x400u) & ~UINT64_C(15), rsp = E - 0xB8u;
    /* 0: covered (every depth <= min z), 1: random, 2: a triangle with inside pixels behind it
     * (small barycentric-like coefficients from the box corner, depths past the vertices) */
    const int covered = (int)(test_next() % 3u);
    for (unsigned i = 0; i < 256u * 128u; ++i)
        grid[i] = covered == 0 ? (test_next() % 5u ? 0.0f : -0.5f) : covered == 2 ? test_range(0.0f, 2.0f) : test_depth();
    const uint32_t x0 = test_next() % 252u, x1 = x0 + 1u + test_next() % (256u - x0);
    const uint32_t y0 = test_next() % 127u, y1 = y0 + 1u + test_next() % (y0 + 6u < 128u ? 6u : 128u - y0 - 1u + 1u);
    float *v0 = vec, *v1 = vec + 4, *v2 = vec + 8, *a9 = vec + 12, *a10 = vec + 16;
    for (unsigned k = 0; k < 4; ++k) {
        v0[k] = test_range(0.2f, 1.0f); v1[k] = test_range(0.2f, 1.0f); v2[k] = test_range(0.2f, 1.0f);
        a9[k] = test_float(); a10[k] = test_next() % 13u ? test_range(-0.6f, 0.6f) : test_float();
    }
    wr64((uintptr_t)obj + 0x68, (uintptr_t)grid);
    wr64(E + 8u, 0x1111); wr64(E + 0x10u, 0x3333); wr64(E - 8u, 0x4444); wr64(E, UINT64_C(0x18023D973));
    test_regs(c0);
    c0->rsp = rsp; c0->rbx = (uintptr_t)obj; c0->rdx = (uintptr_t)v0; c0->rsi = (uintptr_t)v1; c0->rdi = (uintptr_t)v2;
    c0->rax = (uintptr_t)a9; c0->rcx = (uintptr_t)a10;
    c0->r10 = x0 & ~3u; c0->r9 = x1; c0->r8 = y0; c0->r11 = y1;
    memcpy(c0->xmm[2].f32, a10, 16);
    c0->xmm[7].f32[0] = (float)(x0 & ~3u); c0->xmm[7].f32[1] = (float)y0; c0->xmm[7].f32[2] = (float)x1; c0->xmm[7].f32[3] = (float)y1;
    for (unsigned k = 0; k < 4; ++k) { c0->xmm[5].f32[k] = test_range(-4.0f, 4.0f); c0->xmm[12].f32[k] = 1.0f; }
    if (covered == 2) {
        /* e0 = y*E0 - x*E1 and e1 = x*E3 - y*E2 grow from 0 at the corner, their sum stays below 1 for
         * a few pixels; x and y start just past the corner (v13 a little below the box start). */
        const float a = test_range(0.001f, 0.05f), b = test_range(0.001f, 0.05f), cc = test_range(0.001f, 0.05f), d = test_range(0.001f, 0.05f);
        a10[0] = a; a10[1] = -b; a10[2] = -d; a10[3] = cc;
        memcpy(c0->xmm[2].f32, a10, 16);
        c0->xmm[5].f32[0] = (float)(x0 & ~3u) - test_range(0.0f, 2.0f);
        c0->xmm[5].f32[1] = (float)y0 - test_range(0.0f, 2.0f);
    }
    memset(&c0->xmm[6], 0, sizeof(XMM));
    float vec_save[24];
    memcpy(stack_save, stack, TSTACK); memcpy(vec_save, vec, sizeof vec_save);
    *ca = *c0; (prey_edition()->originals.paint_spans)(ca);
    float a9_lifted[4];
    memcpy(a9_lifted, a9, 16);
    memcpy(stack, stack_save, TSTACK); memcpy(vec, vec_save, sizeof vec_save);
    *cb = *c0; native_18023CFC8(cb);
    if (memcmp(a9_lifted, a9, 16) || ca->rax != cb->rax || !test_same_exit(ca, cb) || ca->rbx != 0x1111 ||
        ca->rsi != 0x3333 || ca->rdi != 0x4444 || ca->rsp != E + 8u) ok = 0;
    if (!ok) fprintf(stderr, "PREY_NATIVE_SELF_TEST kernel=0x18023CFC8 mismatch box=%u..%u,%u..%u covered=%d al=%u/%u\n",
                     x0, x1, y0, y1, covered, (unsigned)(uint8_t)ca->rax, (unsigned)(uint8_t)cb->rax);
    if ((uint8_t)ca->rax) ++*visible;
out:
    free(stack); free(stack_save); free(obj); free(grid); free(vec); free(c0); free(ca); free(cb);
    return ok;
}

/* Dilation fragment: the frame of 0x180242640 (E = its entry RSP), a grid with signed zeros, NaN and
 * negatives, rows at the clamped edges included. */
static int test_1802426E5_case(unsigned *groups) {
    enum { GRID = 256 * 128 * 4, TSTACK = 16384 };
    unsigned char *stack = malloc(TSTACK), *stack_save = malloc(TSTACK);
    float *grid = malloc(GRID), *outb = malloc(GRID), *osave = malloc(GRID), *ores = malloc(GRID);
    CPU *c0 = calloc(1, sizeof(CPU)), *ca = calloc(1, sizeof(CPU)), *cb = calloc(1, sizeof(CPU));
    int ok = 1;
    if (!stack || !stack_save || !grid || !outb || !osave || !ores || !c0 || !ca || !cb) { ok = 0; goto out; }
    for (unsigned i = 0; i < TSTACK; ++i) stack[i] = (unsigned char)test_next();
    const uint64_t E = ((uintptr_t)stack + TSTACK - 0x400u) & ~UINT64_C(15), rsp = E - 0x178u;
    const unsigned pick = test_next() % 4u;
    int32_t start = pick == 0 ? 0 : pick == 1 ? 125 + (int32_t)(test_next() % 3u) : (int32_t)(test_next() % 128u);
    int32_t rows = 1 + (int32_t)(test_next() % 3u);
    if (start + rows > 128) rows = 128 - start;
    for (unsigned i = 0; i < 256u * 128u; ++i) { grid[i] = test_depth(); outb[i] = test_float(); }
    const float a4 = test_range(0.5f, 1.5f), off = test_range(-0.2f, 0.2f), scale = test_range(0.0f, 0.3f);
    wr64(E - 0x10u, 0x5555); wr64(E - 8u, 0x2222); wr64(E, UINT64_C(0x18024154C));
    test_regs(c0);
    c0->rsp = rsp; c0->r9 = (uint64_t)(int64_t)start; c0->rdx = c0->r9; c0->rbp = (uint64_t)(int64_t)(start + rows);
    c0->r11 = (uintptr_t)grid; c0->r12 = (uintptr_t)(outb + (size_t)start * 256u);
    test_bcast(&c0->xmm[10], a4); test_bcast(&c0->xmm[11], off); test_bcast(&c0->xmm[9], scale);
    memset(&c0->xmm[6], 0, sizeof(XMM));
    memcpy(c0->xmm[3].f32, (const void *)(uintptr_t)GVA(prey_edition()->addresses.dilation_test_mask), 16);
    memcpy(stack_save, stack, TSTACK); memcpy(osave, outb, GRID);
    *ca = *c0; (prey_edition()->originals.dilate_coverage)(ca); memcpy(ores, outb, GRID);
    memcpy(stack, stack_save, TSTACK); memcpy(outb, osave, GRID);
    *cb = *c0; native_1802426E5(cb);
    if (memcmp(ores, outb, GRID) || !test_same_exit(ca, cb) || ca->r12 != 0x5555 || ca->rbp != 0x2222 || ca->rsp != E + 8u) ok = 0;
    if (!ok) fprintf(stderr, "PREY_NATIVE_SELF_TEST kernel=0x1802426E5 mismatch start=%d rows=%d mem=%d\n",
                     start, rows, memcmp(ores, outb, GRID) != 0);
    *groups += (unsigned)rows * 64u;
out:
    free(stack); free(stack_save); free(grid); free(outb); free(osave); free(ores); free(c0); free(ca); free(cb);
    return ok;
}

/* Limiter fragment: an object with the layout the loop indexes (window, delay lines and FIR buffer
 * past the gain table), finite envelope state, samples with NaN/Inf/denormals, the frame of the
 * prologue 0x181AD1040 (E = its entry RSP) and the registers it leaves. */
static int test_181AD10CC_case(unsigned *frames) {
    enum { OBJ = 0x2400, TSTACK = 16384, MAXN = 64 };
    unsigned char *obj = malloc(OBJ), *osave = malloc(OBJ), *ores = malloc(OBJ);
    unsigned char *stack = malloc(TSTACK), *stack_save = malloc(TSTACK);
    float *in = malloc(2 * MAXN * 4), *out = malloc(2 * MAXN * 4), *out_save = malloc(2 * MAXN * 4), *out_res = malloc(2 * MAXN * 4);
    CPU *c0 = calloc(1, sizeof(CPU)), *ca = calloc(1, sizeof(CPU)), *cb = calloc(1, sizeof(CPU));
    int ok = 1;
    if (!obj || !osave || !ores || !stack || !stack_save || !in || !out || !out_save || !out_res || !c0 || !ca || !cb) { ok = 0; goto out; }
    const uint64_t a1 = (uintptr_t)obj;
    for (unsigned i = 0; i < OBJ; i += 4) { float f = test_range(0.0f, 1.0f); memcpy(obj + i, &f, 4); }
    const int32_t n1 = 1 + (int32_t)(test_next() % 90u), n16 = 1 + (int32_t)(test_next() % 70u);
    const int32_t v89 = 620 + (int32_t)(test_next() % 8u), v15 = v89 + n1 + (int32_t)(test_next() % 4u);
    const int32_t v90 = v15 + n1 + (int32_t)(test_next() % 4u);
    const unsigned count = 1 + test_next() % MAXN;
    wrss(a1 + 0x8, (float)n1); wrss(a1 + 0xC, (float)v89); wrss(a1 + 0x10, (float)v15);
    wrss(a1 + 0x14, test_range(0.05f, 1.0f)); wrss(a1 + 0x1C, (float)(1 + test_next() % 40u));
    wrss(a1 + 0x20, test_range(0.0f, 1.0f)); wrss(a1 + 0x24, test_range(0.0f, 1.0f));
    wrss(a1 + 0x28, test_range(0.0f, 0.5f)); wrss(a1 + 0x2C, test_range(0.0f, 0.5f));
    wrss(a1 + 0x30, (float)v90); wrss(a1 + 0x34, (float)n16); wrss(a1 + 0x38, (float)(test_next() % (unsigned)n16));
    wrss(a1 + 0xF10, (float)(test_next() % (unsigned)n1)); wrss(a1 + 0xF20, (float)(test_next() % 30u));
    for (int k = 0; k < 601; ++k) wrss(a1 + 0xF34 + (uint64_t)k * 4u, 1.0f - (float)k / 700.0f + test_range(-0.001f, 0.001f));
    wrss(a1 + (uint64_t)v90 * 4u, 1.0f / (float)n16);
    /* The window holds clamped samples: |x| <= 1 plus NaN, signed zeros and denormals (an Inf would
     * drive the envelope, the FIR sum and the gain-curve index out of the object in both runs). */
    static const uint32_t window_special[] = {0x7FC00000u, 0xFFC00001u, 0x7FA00000u, 0x00000000u, 0x80000000u, 0x00000001u, 0x807FFFFFu};
    for (int k = 0; k < n1; ++k) {
        float f = test_range(-1.0f, 1.0f);
        if (test_next() % 9u == 0) memcpy(&f, &window_special[test_next() % 7u], 4);
        memcpy(obj + 0xF08 + (size_t)(v15 + k) * 4u, &f, 4);
    }
    for (unsigned i = 0; i < 2 * MAXN; ++i) {
        const unsigned r = test_next() % 10u;
        in[i] = r == 0 ? test_float() : test_range(r < 3 ? -8.0f : -1.0f, r < 3 ? 8.0f : 1.0f);
        out[i] = test_float();
    }
    for (unsigned i = 0; i < TSTACK; ++i) stack[i] = (unsigned char)test_next();
    const uint64_t E = ((uintptr_t)stack + TSTACK - 0x400u) & ~UINT64_C(15), rsp = E - 0xF8u;
    /* the prologue: home slots, pushes of the caller's registers, the stack arguments */
    wr64(E + 0x18u, 0x1111); wr64(E + 0x20u, (uintptr_t)out); wr64(E + 0x28u, (uintptr_t)(out + MAXN)); wr32(E + 0x30u, count);
    wr64(E - 8u, 0x2222); wr64(E - 0x10u, 0x3333); wr64(E - 0x18u, 0x4444); wr64(E - 0x20u, 0x5555);
    wr64(E - 0x28u, 0x6666); wr64(E - 0x30u, 0x7777); wr64(E - 0x38u, 0x8888); wr64(E, UINT64_C(0x181AD1B0B));
    test_regs(c0);
    c0->rsp = rsp; c0->r11 = E; c0->rbx = a1; c0->r15 = a1 + 8u; c0->r14 = (uintptr_t)(in + MAXN); c0->r8 = (uintptr_t)in;
    c0->rdx = a1 + 0xF10u;
    c0->rdi = (uint32_t)sse_cvtt_i32(rdss(a1 + 0xF20)); wr32(rsp + 4u, (uint32_t)sse_cvtt_i32(rdss(a1 + 0x1C)));
    c0->r9 = (uint32_t)sse_cvtt_i32(rdss(a1 + 0xF10)); c0->rax = (uint32_t)sse_cvtt_i32(rdss(a1 + 0x30));
    c0->r10 = (uint32_t)sse_cvtt_i32(rdss(a1 + 0xC)); c0->rbp = (uint32_t)sse_cvtt_i32(rdss(a1 + 0x10));
    c0->r13 = (uint32_t)sse_cvtt_i32(rdss(a1 + 0x34)); c0->r12 = (uint32_t)sse_cvtt_i32(rdss(a1 + 0x38));
    wr64(a1 + 0x3C, 0); wr64(a1 + 0x4C, 0); wr32(a1 + 0x5C, 0);
    c0->rcx = count; c0->rsi = (uint32_t)sse_cvtt_i32(rdss(a1 + 8));
    memset(&c0->xmm[3], 0, sizeof(XMM)); c0->xmm[3].u32[0] = 0x7FFFFFFFu;
    /* a2 = in[0..count) (channel A), a3 = in[MAXN..MAXN+count) (channel B) */
    memcpy(osave, obj, OBJ); memcpy(stack_save, stack, TSTACK); memcpy(out_save, out, 2 * MAXN * 4);
    *ca = *c0; (prey_edition()->originals.audio_limiter)(ca); memcpy(ores, obj, OBJ); memcpy(out_res, out, 2 * MAXN * 4);
    memcpy(obj, osave, OBJ); memcpy(stack, stack_save, TSTACK); memcpy(out, out_save, 2 * MAXN * 4);
    *cb = *c0; native_181AD10CC(cb);
    if (memcmp(ores, obj, OBJ) || memcmp(out_res, out, 2 * MAXN * 4) || !test_same_exit(ca, cb) || ca->rbx != 0x1111 ||
        ca->rbp != 0x2222 || ca->r15 != 0x8888 || ca->rsp != E + 8u) ok = 0;
    if (!ok) fprintf(stderr, "PREY_NATIVE_SELF_TEST kernel=0x181AD10CC mismatch n1=%d n16=%d count=%u obj=%d out=%d\n",
                     n1, n16, count, memcmp(ores, obj, OBJ) != 0, memcmp(out_res, out, 2 * MAXN * 4) != 0);
    *frames += count;
out:
    free(obj); free(osave); free(ores); free(stack); free(stack_save); free(in); free(out); free(out_save); free(out_res);
    free(c0); free(ca); free(cb);
    return ok;
}
/* The limiter's FIR sum: the fast form against the guest_* form, NaN and Inf terms included. */
static int test_lim_fir(unsigned *sums) {
    enum { OBJ = 0x2400 };
    unsigned char *obj = malloc(OBJ);
    int ok = 1;
    if (!obj) return 0;
    for (unsigned rep = 0; rep < 400 && ok; ++rep) {
        const int32_t n16 = (int32_t)(test_next() % 80u), v90 = 620 + (int32_t)(test_next() % 200u);
        for (unsigned i = 0; i < OBJ; i += 4) { float f = test_next() % 23u ? test_range(-1.0f, 1.0f) : test_float(); memcpy(obj + i, &f, 4); }
        const float coef = rep % 7u ? test_range(0.0f, 0.1f) : test_float();
        const float a = lim_fir((uintptr_t)obj, v90, (uint32_t)(v90 + 1), n16, coef);
        const float b = lim_fir_exact((uintptr_t)obj, v90, (uint32_t)(v90 + 1), n16, coef);
        if (memcmp(&a, &b, 4)) { ok = 0; fprintf(stderr, "PREY_NATIVE_SELF_TEST lim_fir mismatch n16=%d\n", n16); }
        ++*sums;
    }
    free(obj);
    return ok;
}

#include "prey_pak_kernels.inc"
#include "prey_pak_tests.inc"
#include "prey_native_hot.inc"
#include "prey_native_nav.inc"

/* Kernels, in the order of kernel_va[]; each is used only when its own self-test passes. */
enum { K_18036FA20, K_1810826D0, K_180A94700, K_1802413A0, K_1802423CD, K_1802426E5, K_181AD10CC, K_18023CFC8, K_181B68450, K_180E68A40, K_180F373B0, K_180C4FEE0, K_180661C2E, K_HOT_SPAN, K_HOT_VOXEL, K_HOT_DSP, K_MESH, K_PATHFINDER, K_PAK, K_MATPARAM, K_COUNT };
static const uint64_t kernel_va[K_COUNT] = {
    0x18036FA20ull, 0x1810826D0ull, 0x180A94700ull, 0x1802413A0ull, 0x1802423CDull, 0x1802426E5ull, 0x181AD10CCull,
    0x18023CFC8ull, 0x181B68450ull, 0x180E68A40ull, 0x180F373B0ull, 0x180C4FEE0ull, 0x180661C2Eull,
    0x180638F50ull, 0x180661AB0ull, 0x181AC1500ull,
};
static int kernel_on[K_COUNT];
/* Wrapped raw oracles can call another wrapped function. During initialization
 * those calls must stay raw instead of reentering the same pthread_once. */
static _Thread_local int native_testing;

static inline int native_use(unsigned k);
#include "prey_native_mesh.inc"
#include "prey_native_pathfinder.inc"
#include "prey_pak_fast.inc"
#include "prey_material_params.inc"
/* 0 for production, -1 for the reference lift, 1 for the candidate. */
static _Thread_local int depth_test_mode;
static _Thread_local unsigned depth_test_hits;

static inline float32x4_t depth_max(float32x4_t a, float32x4_t b) {
    return vbslq_f32(vcgtq_f32(a, b), a, b);
}

static int depth_overlaps(uint64_t a, uint64_t n, uint64_t b, uint64_t m) {
    return a <= b ? b - a < n : a - b < m;
}

/* Called after the lift sets up each unrolled loop. rdi is the input
 * plane. The packed mode consumes its first sample separately in the lift.
 * Keep the guest's sequential stores if they can affect subsequent loads. */
void prey_native_depth_groups(CPU *c, int packed) {
    uint64_t groups = packed ? c->rsi : c->rbp;
    if (groups <= 1 || (depth_test_mode ? depth_test_mode < 0 : !native_use(K_180F373B0))) return;
    uint64_t bytes = (groups - 1) * 16;
    uint64_t src = c->rdi + 4u * packed;
    uint64_t header = rd64(c->rbx + 0x10) + 0xac68;
    uint64_t dst = rd64(header) + 4u * packed;
    if ((src != dst && depth_overlaps(src, bytes, dst, bytes)) ||
        depth_overlaps(dst, bytes, c->rbx + 0x10, 10) || depth_overlaps(dst, bytes, header, 8)) return;
    const int invert = packed && rd8(c->rbx + 0x19);
    const float32x4_t floor = vdupq_n_f32(c->xmm[2].f32[0]);
    const float32x4_t one = vdupq_n_f32(c->xmm[1].f32[0]);
    const float32x4_t scale = vdupq_n_f32(c->xmm[3].f32[0]);
    const float32x4_t bias = vdupq_n_f32(c->xmm[4].f32[0]);
    for (uint64_t i = 0; i < bytes; i += 16) {
        float32x4_t x;
        memcpy(&x, (const void *)(uintptr_t)(src + i), 16);
        if (!packed) x = vaddq_f32(vdivq_f32(scale, depth_max(x, floor)), bias);
        else if (invert) x = vsubq_f32(one, x);
        x = depth_max(x, floor);
        memcpy((void *)(uintptr_t)(dst + i), &x, 16);
    }
    if (packed) { c->rdx += bytes; c->rsi = 1; }
    else { c->r9 += bytes; c->rbp = 1; }
    if (depth_test_mode) ++depth_test_hits;
}

static int test_180F373B0(void) {
    static const uint32_t bits[] = {0, 0x80000000, 0x7f800000, 0xff800000, 0x7fc12345,
        0xff812345, 1, 0x80000001, 0x3f800000, 0x3e800000, 0xbf000000, 0x40000000};
    uint8_t *state = calloc(1, 0xae00);
    uint64_t obj[16] = {0}, ids[16] = {0}, stack[32] = {0};
    uint32_t plane[100], expected[100], flag, expected_flag = 0;
    uint32_t metadata[16];
    CPU ref = {0};
    unsigned cases = 0, bad = 0;
    if (!state) return 0;
    obj[1] = (uintptr_t)&flag;
    obj[2] = (uintptr_t)state;
    wr64((uintptr_t)state + 0xd90, (uintptr_t)ids);
    for (unsigned i = 0; i < 16; ++i) wr32((uintptr_t)obj + 0x1c + 4*i, test_next());
    depth_test_hits = 0;
    for (unsigned mode = 0; mode < 3; ++mode)
    for (unsigned count = 0; count <= 36; ++count)
    for (unsigned alias = 0; alias < 3; ++alias) {
        wr16((uintptr_t)state + 0xac58, count);
        wr16((uintptr_t)state + 0xac5a, 1);
        wr64((uintptr_t)state + 0xac68, (uintptr_t)&plane[alias == 0 ? 53 : alias == 1 ? 1 : 2]);
        wr32((uintptr_t)state + 0x4c88, bits[(count + 7) % 12]);
        wr32((uintptr_t)state + 0x4c8c, bits[(count + 1) % 12]);
        wr8((uintptr_t)obj + 0x18, mode != 0);
        wr8((uintptr_t)obj + 0x19, mode == 2);
        for (int run = 0; run < 2; ++run) {
            CPU c = {0};
            c.rcx = (uintptr_t)obj; c.rdx = (uintptr_t)&plane[1]; c.rsp = (uintptr_t)&stack[16];
            c.rdi = 13; c.rsi = 19; c.rbp = 5; c.rbx = 11;
            for (unsigned i = 0; i < 100; ++i) plane[i] = bits[(i + count) % 12];
            flag = 0xdeadbeef;
            memset(state + 0xad80, 0, 64);
            depth_test_mode = run ? 1 : -1;
            (prey_edition()->originals.render_depth)(&c);
            if (!run) {
                ref = c; expected_flag = flag;
                memcpy(expected, plane, sizeof plane); memcpy(metadata, state + 0xad80, 64);
            } else if (memcmp(&ref, &c, offsetof(CPU, mxcsr) + sizeof(c.mxcsr)) ||
                       flag != expected_flag || memcmp(expected, plane, sizeof plane) ||
                       memcmp(metadata, state + 0xad80, 64)) ++bad;
        }
        ++cases;
    }
    depth_test_mode = 0;
    free(state);
    if (!depth_test_hits) ++bad;
    fprintf(stderr, "PREY_NATIVE_SELF_TEST kernel=0x180F373B0 cases=%u vector_calls=%u failed=%u %s\n",
            cases, depth_test_hits, bad, bad ? "FAILED" : "passed");
    return !bad;
}

static _Thread_local int fit_test_mode;
static _Thread_local unsigned fit_test_calls;

int prey_native_fit_enabled(void) {
    if (!fit_test_mode) return native_use(K_180C4FEE0);
    if (fit_test_mode > 0) ++fit_test_calls;
    return fit_test_mode > 0;
}

static int test_180C4FEE0(void) {
    // All four primitive masks and combinations. Keep identical guest addresses on both runs.
    const unsigned flags[] = {1u << 11, 1u << 21, 1u << 12, 1u << 13};
    const uint32_t special[] = {0, 0x80000000, 1, 0x7f800000, 0xff800000, 0x7fc12345, 0xff801234};
    uint8_t stack[896], expected_stack[896];
    float vertices[16][4];
    uint16_t indices[48];
    uint64_t vd[] = {(uintptr_t)vertices, sizeof vertices[0]};
    uint64_t id[] = {(uintptr_t)indices, sizeof indices[0]};
    double axes[9] = {1,0,0, 0,1,0, 0,0,1}, center[3] = {0,0,0};
    uint64_t output, expected_output = 0;
    uint8_t *globals = (void *)(uintptr_t)GVA(prey_edition()->addresses.primitive_fit_globals);
    uint8_t saved[128], expected[128];
    memcpy(saved, globals, sizeof saved);
    unsigned bad = 0, cases = 0;
    for (unsigned mask = 0; mask < 16; ++mask) {
        unsigned arg = 0;
        for (unsigned j = 0; j < 4; ++j) if (mask & (1u << j)) arg |= flags[j];
        for (unsigned shape = 0; shape < 5; ++shape) {
            for (unsigned i = 0; i < 16; ++i) {
                for (unsigned j = 0; j < 3; ++j) {
                    vertices[i][j] = shape == 0 ? 0 : (float)((int)((i >> j) & 1) * 2 - 1);
                    if (shape == 3) vertices[i][j] = (float)((int)(test_next() % 101) - 50) / 17.f;
                    if (shape == 4) memcpy(&vertices[i][j], &special[(i+j)%7], 4);
                }
            }
            for (unsigned i = 0; i < 48; ++i) indices[i] = (5*i + i/3) % 16;
            CPU ref = {0};
            for (int run = 0; run < 2; ++run) {
                CPU c = {0};
                memset(stack, 0xa5, sizeof stack);
                memset(globals, 0x5a, sizeof saved);
                memset(c.xmm, 0x3c, sizeof c.xmm);
                c.rsp = (uintptr_t)(stack + 728);
                c.rcx = (uintptr_t)vd; c.rdx = (uintptr_t)id;
                c.r8 = shape == 1 ? 1 : 16; c.r9 = (uintptr_t)axes;
                wr64(c.rsp+0x28, (uintptr_t)center);
                wr32(c.rsp+0x30, arg);
                wrss(c.rsp+0x38, shape == 2 ? 10.f : 0.1f);
                output = 0; wr64(c.rsp+0x40, (uintptr_t)&output);
                fit_test_mode = run ? 1 : -1;
                (prey_edition()->originals.fit_primitives)(&c);
                if (!run) {
                    ref = c; expected_output = output;
                    memcpy(expected_stack, stack, sizeof stack);
                    memcpy(expected, globals, sizeof expected);
                } else if (memcmp(&ref, &c, offsetof(CPU, mxcsr) + sizeof(c.mxcsr)) ||
                           memcmp(expected_stack, stack, sizeof stack) || expected_output != output ||
                           memcmp(expected, globals, sizeof expected)) ++bad;
            }
            ++cases;
        }
    }
    fit_test_mode = 0;
    memcpy(globals, saved, sizeof saved);
    if (fit_test_calls != cases) ++bad;
    fprintf(stderr, "PREY_NATIVE_SELF_TEST kernel=0x180C4FEE0 cases=%u native_calls=%u failed=%u %s\n",
            cases, fit_test_calls, bad, bad ? "FAILED" : "passed");
    return !bad;
}

static _Thread_local int voxel_test_mode;
static _Thread_local unsigned voxel_test_calls;

int prey_native_voxel_enabled(void) {
    if (!voxel_test_mode) return native_use(K_180661C2E);
    if (voxel_test_mode > 0) ++voxel_test_calls;
    return voxel_test_mode > 0;
}

static int test_180661C2E(void) {
    // Pre-populated columns span the test volume so the real callback can run
    // without the engine's allocator. Compare every byte, including guest spills.
    struct fixture {
        uint8_t stack[2048];
        float bounds[12];
        int32_t dims[3];
        float v[3][3];
        uint64_t dest[12], columns[16], spans[16][2];
    } mem, expected;
    const uint32_t edges[] = {0, 0x80000000, 1, 0x7f800000, 0xff800000, 0x7fc12345, 0xff801234};
    unsigned bad = 0, cases = 48;
    voxel_test_calls = 0;
    for (unsigned i = 0; i < cases; ++i) {
        CPU ref = {0};
        unsigned before = voxel_test_calls;
        for (int run = 0; run < 2; ++run) {
            CPU c = {0};
            memset(&mem, 0, sizeof mem);
            memset(mem.stack, 0xa5, sizeof mem.stack);
            memset(c.xmm, 0x3c, sizeof c.xmm);
            for (int axis = 0; axis < 3; ++axis) {
                mem.bounds[axis+3] = 4;
                mem.bounds[axis+6] = mem.bounds[axis+9] = 1;
                mem.dims[axis] = 4;
                for (int k = 0; k < 3; ++k)
                    mem.v[k][axis] = ((i & 1 ? 2-k : k) == axis ? 3.75f : 0.25f);
            }
            if (i & 2) mem.v[2][2] = mem.v[0][2];
            if (i >= 4) memcpy(&mem.v[(i/7)%3][i%3], &edges[i%7], 4);
            mem.dest[0] = 4;
            mem.dest[3] = (uintptr_t)mem.columns;
            for (int j = 0; j < 16; ++j) {
                mem.columns[j] = (uintptr_t)mem.spans[j];
                mem.spans[j][0] = 511u << 13;
            }
            c.rsp = (uintptr_t)(mem.stack + 1608);
            c.rcx = (uintptr_t)mem.bounds;
            c.rdx = (uintptr_t)mem.v[0];
            c.r8 = (uintptr_t)mem.v[1];
            c.r9 = (uintptr_t)mem.v[2];
            wr64(c.rsp+0x28, (uintptr_t)mem.dest);
            voxel_test_mode = run ? 1 : -1;
            (prey_edition()->originals.voxelize_geometry)(&c);
            if (!run) { ref = c; memcpy(&expected, &mem, sizeof mem); }
            else if (memcmp(&ref, &c, offsetof(CPU, mxcsr) + sizeof(c.mxcsr)) ||
                     memcmp(&expected, &mem, sizeof mem)) ++bad;
        }
        if (i < 4 && voxel_test_calls == before) ++bad;
    }
    voxel_test_mode = 0;
    fprintf(stderr, "PREY_NATIVE_SELF_TEST kernel=0x180661C2E cases=%u native_calls=%u failed=%u %s\n",
            cases, voxel_test_calls, bad, bad ? "FAILED" : "passed");
    return !bad;
}

#include "prey_native_hot_tests.inc"

static unsigned native_self_test(void) {
    unsigned passed = 0;
    unsigned hot_passed = hot_self_test();
    if (!(hot_passed & 1u)) hot_passed &= ~2u; /* Voxelizer inlines the span kernel. */
    passed |= hot_passed << K_HOT_SPAN;
    if (prey_edition()->originals.voxelize_geometry && test_180661C2E()) passed |= 1u << K_180661C2E;
    if (prey_edition()->originals.fit_primitives && test_180C4FEE0()) passed |= 1u << K_180C4FEE0;
    if (prey_edition()->originals.render_depth && test_180F373B0()) passed |= 1u << K_180F373B0;
    unsigned cases = 0, floats = 0, failed = 0;
    for (unsigned vectors = 0; prey_edition()->originals.subtract_vector_elements && vectors <= 9; ++vectors)
        for (unsigned rep = 0; rep < 40; ++rep) {
            float x = rep % 3 == 0 ? test_float() : (float)((int)(test_next() % 2001u) - 1000) / 7.0f;
            if (!test_18036FA20_case(vectors, x, &floats)) ++failed;
            ++cases;
        }
    fprintf(stderr, "PREY_NATIVE_SELF_TEST kernel=0x18036FA20 cases=%u floats=%u failed=%u %s\n",
            cases, floats, failed, failed ? "FAILED" : "passed");
    if (!failed && cases) passed |= 1u << K_18036FA20;
    {
        /* AddJob_%s: names of 0..248 characters and NULL; eax and RSP must match the lifted body. */
        unsigned jcases = 0, jfailed = 0;
        static const char fmt_expected[] = "AddJob_%s";
        if (memcmp((const void *)(uintptr_t)GVA(prey_edition()->addresses.job_name_format), fmt_expected, sizeof fmt_expected)) ++jfailed;
        /* Only the lengths the kernel answers itself: a longer name runs the lifted body in both
         * (and its truncation warning goes through the game's logger, which needs a real stack). */
        char *name = malloc(320);
        enum { TEST_STACK = 256 * 1024 };
        uint64_t *stack_a = malloc(TEST_STACK), *stack_b = malloc(TEST_STACK);
        const size_t top = TEST_STACK / 8 - 64;
        if (!stack_a || !stack_b) { free(name); name = NULL; ++jfailed; }
        for (unsigned len = 0; name && len <= 248; len += (len < 20 ? 1u : 7u)) {
            for (unsigned i = 0; i < len; ++i) name[i] = (char)('a' + (test_next() % 26u));
            name[len] = 0;
            for (int null_name = 0; null_name < (len == 0 ? 2 : 1); ++null_name) {
                memset(stack_a, 0, TEST_STACK); memset(stack_b, 0, TEST_STACK);
                CPU *ca = calloc(1, sizeof(CPU)), *cb = calloc(1, sizeof(CPU));
                if (!ca || !cb) { free(ca); free(cb); ++jfailed; continue; }
                ca->rcx = cb->rcx = GVA(prey_edition()->addresses.job_name_format);
                ca->rdx = cb->rdx = null_name ? 0 : (uintptr_t)name;
                ca->rbx = cb->rbx = 0x1111; ca->rsi = cb->rsi = 0x3333; ca->rdi = cb->rdi = 0x4444;
                stack_a[top] = stack_b[top] = UINT64_C(0x180DD4EFF);
                ca->rsp = (uintptr_t)&stack_a[top]; cb->rsp = (uintptr_t)&stack_b[top];
                (prey_edition()->originals.format_job_name)(ca);
                native_180A94700(cb);
                if ((uint32_t)ca->rax != (uint32_t)cb->rax || ca->rsp != (uintptr_t)&stack_a[top + 1] || cb->rsp != (uintptr_t)&stack_b[top + 1] ||
                    ca->rbx != 0x1111 || ca->rsi != 0x3333 || ca->rdi != 0x4444) {
                    ++jfailed;
                    fprintf(stderr, "PREY_NATIVE_SELF_TEST kernel=0x180A94700 mismatch len=%u null=%d eax=%u/%u\n", len, null_name,
                            (unsigned)ca->rax, (unsigned)cb->rax);
                }
                ++jcases;
                free(ca); free(cb);
            }
        }
        free(name); free(stack_a); free(stack_b);
        fprintf(stderr, "PREY_NATIVE_SELF_TEST kernel=0x180A94700 cases=%u failed=%u %s\n", jcases, jfailed, jfailed ? "FAILED" : "passed");
        if (!jfailed) passed |= 1u << K_180A94700;
    }
    unsigned mcases = 0, mbytes = 0, mfailed = 0;
    for (unsigned rep = 0; rep < 160; ++rep) { if (!test_1810826D0_case(&mbytes)) ++mfailed; ++mcases; }
    fprintf(stderr, "PREY_NATIVE_SELF_TEST kernel=0x1810826D0 cases=%u bytes=%u failed=%u %s\n",
            mcases, mbytes, mfailed, mfailed ? "FAILED" : "passed");
    if (!mfailed) passed |= 1u << K_1810826D0;
    if ((prey_edition()->originals.raster_region)) {
        unsigned n = 0, vectors = 0, bad = 0;
        for (; n < 24; ++n) if (!test_region_1802413A0_case(&vectors)) ++bad;
        fprintf(stderr, "PREY_NATIVE_SELF_TEST kernel=0x1802413A0 cases=%u vectors=%u failed=%u %s\n", n, vectors, bad, bad ? "FAILED" : "passed");
        if (!bad) passed |= 1u << K_1802413A0;
    } else {
        fprintf(stderr, "PREY_NATIVE_SELF_TEST kernel=0x1802413A0 skipped (no R_0001802413A0: not the localflags shape)\n");
    }
    {
        unsigned n = 0, pixels = 0, bad = 0;
        for (; n < 40; ++n) if (!test_1802423CD_case(&pixels)) ++bad;
        fprintf(stderr, "PREY_NATIVE_SELF_TEST kernel=0x1802423CD cases=%u pixels=%u failed=%u %s\n", n, pixels, bad, bad ? "FAILED" : "passed");
        if (!bad) passed |= 1u << K_1802423CD;
    }
    {
        unsigned n = 0, groups = 0, bad = 0;
        for (; n < 24; ++n) if (!test_1802426E5_case(&groups)) ++bad;
        fprintf(stderr, "PREY_NATIVE_SELF_TEST kernel=0x1802426E5 cases=%u groups=%u failed=%u %s\n", n, groups, bad, bad ? "FAILED" : "passed");
        if (!bad) passed |= 1u << K_1802426E5;
    }
    {
        unsigned n = 0, frames = 0, sums = 0, bad = 0;
        if (!test_lim_fir(&sums)) ++bad;
        for (; n < 120; ++n) if (!test_181AD10CC_case(&frames)) ++bad;
        fprintf(stderr, "PREY_NATIVE_SELF_TEST kernel=0x181AD10CC cases=%u frames=%u fir_sums=%u failed=%u %s\n", n, frames, sums, bad,
                bad ? "FAILED" : "passed");
        if (!bad) passed |= 1u << K_181AD10CC;
    }
    {
        unsigned n = 0, visible = 0, bad = 0;
        for (; n < 160; ++n) if (!test_18023CFC8_case(&visible)) ++bad;
        fprintf(stderr, "PREY_NATIVE_SELF_TEST kernel=0x18023CFC8 cases=%u visible=%u failed=%u %s\n", n, visible, bad, bad ? "FAILED" : "passed");
        if (!bad) passed |= 1u << K_18023CFC8;
    }
    if (prey_edition()->originals.twofish_schedule && test_pak_twofish()) passed |= 1u << K_181B68450;
    if (prey_edition()->originals.inflate && prey_edition()->originals.inflate_reset && test_pak_inflate()) passed |= 1u << K_180E68A40;
    return passed;
}

/* On by default since 2026-11-21 (in-game A/B c1-162/163 for 0x18036FA20); debug.prey.native=0
 * runs the lifted bodies, debug.prey.native_off lists kernels that stay lifted.  The self-test
 * decides for every kernel either way. */
static pthread_once_t native_once = PTHREAD_ONCE_INIT;
static void native_init(void) {
    char value[PROP_VALUE_MAX] = {0}, off[PROP_VALUE_MAX] = {0};
    const int wanted = !(__system_property_get("debug.prey.native", value) > 0 && value[0] == '0');
    __system_property_get("debug.prey.native_off", off);
    for (char *p = off; *p; ++p) if (*p >= 'a' && *p <= 'z') *p = (char)(*p - 'a' + 'A');
    path_trace = __system_property_get("debug.prey.pathtrace", value) > 0 && !strcmp(value, "1");
    native_testing = 1;
    const unsigned passed = native_self_test();
    native_testing = 0;
    /* No scalar job gain against the installed lift shape on the host. Keep
     * those candidates opt-in; enable the separately verified DSP kernel.
     * Placement is also opt-in pending the owner's matched phone A/B. */
    char hot_jobs[PROP_VALUE_MAX] = {0}, nav_little[PROP_VALUE_MAX] = {0};
    int jobs_wanted = __system_property_get("debug.prey.native_hot_jobs", hot_jobs) > 0 && !strcmp(hot_jobs,"1");
    if (wanted && __system_property_get("debug.prey.native_nav_little", nav_little) > 0 && !strcmp(nav_little,"1"))
        hot_nav_little_mask = prey_sched_warm_little(0);
    char nav_nice[PROP_VALUE_MAX] = {0};
    /* Default nice 5 for the navigation jobs (t5, 2026-12-13, Mooncrash Continue, 4 runs per arm):
     * +6..15 s 36.9 -> 42.7 FPS, +7..22 s p95 43 -> 34 ms, steady FPS unchanged. 0 disables. */
    int nice_value = __system_property_get("debug.prey.native_nav_nice", nav_nice) > 0 ? atoi(nav_nice) : 5;
    hot_nav_nice = wanted && hot_nav_nice_allowed(nice_value) ? nice_value : 0;
    fprintf(stderr,"PREY_NATIVE_NAV job_kernels=%d little_mask=0x%" PRIx64 " nice=%d\n", wanted && jobs_wanted, hot_nav_little_mask, hot_nav_nice);
    char line[384];
    size_t at = 0;
    for (unsigned k = 0; k < K_COUNT; ++k) {
        char hex[24];
        uint64_t va = k == K_HOT_SPAN ? HOT_SPAN_ENTRY : k == K_HOT_VOXEL ? HOT_VOXEL_ENTRY :
                      k == K_HOT_DSP ? HOT_DSP_WRAPPER_ENTRY : k == K_MESH ? MESH_CLOSEST :
                      k == K_PATHFINDER ? PATH_WALK : k == K_PAK ? PAK_CTR : k == K_MATPARAM ? MAT_FIND : kernel_va[k];
        snprintf(hex, sizeof hex, "%" PRIX64, va);
        const int disabled = off[0] && strstr(off, hex) != NULL;
        kernel_on[k] = wanted && !disabled && ((passed >> k) & 1u);
        if (k == K_PAK) {
            /* Compared with the lifted functions on the first real calls. */
            strcpy(hex, "PAK");
            kernel_on[k] = wanted && !disabled && !strstr(off, hex) && pak_crc_ready();
        }
        if (k == K_MATPARAM) {
            strcpy(hex, "MATPARAM");
            kernel_on[k] = wanted && !disabled && !strstr(off, hex);
        }
        if (k == K_MESH || k == K_PATHFINDER) {
            /* Real-input tests are deferred until the first queries. */
            char other[24];
            snprintf(other, sizeof other, "%llX", (unsigned long long)(k == K_MESH ? MESH_IDS : PATH_INSERT));
            strcpy(hex, k == K_MESH ? "MESH" : "PATHFINDER");
            kernel_on[k] = wanted && !disabled && !strstr(off, other) && !strstr(off, hex);
        }
        if ((k == K_HOT_SPAN || k == K_HOT_VOXEL) && !jobs_wanted) kernel_on[k] = 0;
        if (k == K_HOT_VOXEL && !kernel_on[K_HOT_SPAN]) kernel_on[k] = 0;
        at += (size_t)snprintf(line + at, at < sizeof line ? sizeof line - at : 0, " %s=%d", hex, kernel_on[k]);
    }
    fprintf(stderr, "PREY_NATIVE wanted=%d off=\"%s\" self_test=0x%X%s\n", wanted, off, passed, line);
}

void prey_native_hot_entry(CPU *, unsigned);
/* Stable dispatch targets: lookup/site caches must never retain a test-only raw
 * body. The entry's TLS guard bypasses pthread_once during recursive self-tests,
 * just as the link wrappers do for already-compiled direct-call objects. */
static void hot_dispatch_span(CPU *c) { prey_native_hot_entry(c, 0); }
static void hot_dispatch_voxel(CPU *c) { prey_native_hot_entry(c, 1); }
static void hot_dispatch_dsp(CPU *c) { prey_native_hot_entry(c, 2); }
static void hot_dispatch_wrapper(CPU *c) { prey_native_hot_entry(c, 3); }
static void hot_dispatch_nav(CPU *c) { prey_native_hot_entry(c, 4); }
static void hot_dispatch_ids(CPU *c) { mesh_entry(c, 0); }
static void hot_dispatch_closest(CPU *c) { mesh_entry(c, 1); }
static void hot_dispatch_pak_ctr(CPU *c) { pak_entry(c, PAK_KIND_CTR); }
static void hot_dispatch_pak_crc(CPU *c) { pak_entry(c, PAK_KIND_CRC); }
static void hot_dispatch_pak_raw(CPU *c) { pak_entry(c, PAK_KIND_RAW); }
static void hot_dispatch_mat_name(CPU *c) { mat_entry(c, MAT_KIND_NAME); }
static void hot_dispatch_mat_find(CPU *c) { mat_entry(c, MAT_KIND_FIND); }
void (*prey_native_block(uint64_t target))(CPU *) {
    if (target == PATH_WALK) return path_walk_entry;
    if (target == PATH_INSERT) return path_insert_entry;
    if (target == PAK_CTR) return hot_dispatch_pak_ctr;
    if (target == PAK_CRC) return hot_dispatch_pak_crc;
    if (target == PAK_RAW) return hot_dispatch_pak_raw;
    if (target == MAT_NAME) return hot_dispatch_mat_name;
    if (target == MAT_FIND) return hot_dispatch_mat_find;
    if (target == MESH_IDS) return hot_dispatch_ids;
    if (target == MESH_CLOSEST) return hot_dispatch_closest;
    if (target == HOT_SPAN_ENTRY) return hot_dispatch_span;
    if (target == HOT_VOXEL_ENTRY) return hot_dispatch_voxel;
    if (target == HOT_DSP_ENTRY) return hot_dispatch_dsp;
    if (target == HOT_DSP_WRAPPER_ENTRY) return hot_dispatch_wrapper;
    if (target == HOT_NAV_JOB_ENTRY) return hot_dispatch_nav;
    if (!prey_edition_is_base()) {
        const PreyEditionAddresses *a = &prey_edition()->addresses;
        if (target == a->native_vector_copy) target = UINT64_C(0x1810826D0);
        else if (target == a->native_format_job_name) target = UINT64_C(0x180A94700);
        else if (target == a->native_subtract_vector_elements) target = UINT64_C(0x18036FA20);
        else if (target == a->native_twofish_block) target = UINT64_C(0x181B68450);
        else return NULL;
    }
    switch (target) {
    case 0x18036FA20ull: case 0x1810826D0ull: case 0x180A94700ull: case 0x181B68450ull: break;
    default: return NULL;
    }
    pthread_once(&native_once, native_init);
    switch (target) {
    case 0x181B68450ull: return kernel_on[K_181B68450] ? native_181B68450 : NULL;
    case 0x18036FA20ull: return kernel_on[K_18036FA20] ? native_18036FA20 : NULL;
    case 0x1810826D0ull: return kernel_on[K_1810826D0] ? native_1810826D0 : NULL;
    case 0x180A94700ull: return kernel_on[K_180A94700] ? native_180A94700 : NULL;
    default: return NULL;
    }
}

/* Direct call sites, fragment fall-throughs and regions that tools/localflags.py redirects here
 * (NATIVE_CALLS, NATIVE_REGIONS): the kernel when it is on, the lifted body otherwise.  native_ready
 * is set (release) after native_init has decided kernel_on[]. */
static int native_ready;
static inline int native_use(unsigned k) {
    if (__builtin_expect(!__atomic_load_n(&native_ready, __ATOMIC_ACQUIRE), 0)) {
        pthread_once(&native_once, native_init);
        __atomic_store_n(&native_ready, 1, __ATOMIC_RELEASE);
    }
    return kernel_on[k];
}
void prey_native_hot_entry(CPU *c, unsigned kind) {
    if (kind == 7) { path_walk_entry(c); return; }
    if (kind == 8) { path_insert_entry(c); return; }
    if (kind == 5 || kind == 6) { mesh_entry(c, kind == 6); return; }
    if (kind >= 9 && kind <= 11) { pak_entry(c, kind - 9); return; }
    if (kind == 12 || kind == 13) { mat_entry(c, kind - 12); return; }
    if (native_testing) {
        uint64_t va = kind == 0 ? HOT_SPAN_ENTRY : kind == 1 ? HOT_VOXEL_ENTRY :
                      kind == 2 ? HOT_DSP_ENTRY : kind == 3 ? HOT_DSP_WRAPPER_ENTRY : HOT_NAV_JOB_ENTRY;
        hot_raw(va)(c);
        return;
    }
    switch (kind) {
    case 0: if (native_use(K_HOT_SPAN)) hot_span(c); else hot_raw(HOT_SPAN_ENTRY)(c); break;
    case 1: if (native_use(K_HOT_VOXEL)) hot_voxel(c); else hot_raw(HOT_VOXEL_ENTRY)(c); break;
    case 2: if (native_use(K_HOT_DSP)) hot_dsp(c); else hot_raw(HOT_DSP_ENTRY)(c); break;
    case 3: if (native_use(K_HOT_DSP)) hot_dsp_wrapper(c); else hot_raw(HOT_DSP_WRAPPER_ENTRY)(c); break;
    case 4: (void)native_use(K_HOT_DSP); hot_nav_job(c); break;
    default: abort();
    }
}
void prey_native_call_1810826D0(CPU *c) { if (native_use(K_1810826D0)) native_1810826D0(c); else (prey_edition()->originals.vector_copy)(c); }
void prey_native_call_180A94700(CPU *c) { if (native_use(K_180A94700)) native_180A94700(c); else (prey_edition()->originals.format_job_name)(c); }
void prey_native_call_1802423CD(CPU *c) { if (native_use(K_1802423CD)) native_1802423CD(c); else (prey_edition()->originals.raster_rows)(c); }
void prey_native_call_1802426E5(CPU *c) { if (native_use(K_1802426E5)) native_1802426E5(c); else (prey_edition()->originals.dilate_coverage)(c); }
void prey_native_call_181AD10CC(CPU *c) { if (native_use(K_181AD10CC)) native_181AD10CC(c); else (prey_edition()->originals.audio_limiter)(c); }
void prey_native_call_18023CFC8(CPU *c) { if (native_use(K_18023CFC8)) native_18023CFC8(c); else (prey_edition()->originals.paint_spans)(c); }
void prey_native_region_1802413A0(CPU *c) { if (native_use(K_1802413A0)) native_region_1802413A0(c); else (prey_edition()->originals.raster_region)(c); }

/* The caller and fallback share a lifted translation unit. lld wraps the
 * function-section relocation without modifying that unit or its PGO object. */
void prey_native_inflate_fast(CPU *c) {
    if (__builtin_expect(pak_test_active != NULL, 0)) pak_test_compare(c);
    else if (native_use(K_180E68A40)) native_180E68A40(c);
    else (prey_edition()->originals.inflate_fast)(c);
}
