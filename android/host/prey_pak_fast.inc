/* Pack reading on whole buffers: Twofish-CTR (libtomcrypt ctr_encrypt), zlib crc32 and
 * CryPak's one-shot raw inflate. The guest runs CTR one byte at a time with an indirect
 * call per block; on a level load that alone was 2.5 s of the main thread.
 * debug.prey.native_off=PAK keeps the lifted functions.
 *
 * Every kernel refuses what it does not cover exactly (it returns 0 before it has written
 * anything the guest can see) and the lifted function does the whole call. */
#define PAK_CTR HOT_VA(0x181B6EFC0ull, 0x181C9E160ull)
#define PAK_CRC HOT_VA(0x180E65E40ull, 0x180E83C00ull)
#define PAK_RAW HOT_VA(0x180E77120ull, 0x180E95130ull)

extern uint64_t prey_pt_now(void);

typedef struct { uint32_t a, b, x, y; } PakBlock;

#define PAK_G0(s, v) ((s)[(v) & 255] ^ (s)[256 + (((v) >> 8) & 255)] ^ \
                      (s)[512 + (((v) >> 16) & 255)] ^ (s)[768 + ((v) >> 24)])
#define PAK_G1(s, v) ((s)[256 + ((v) & 255)] ^ (s)[512 + (((v) >> 8) & 255)] ^ \
                      (s)[768 + (((v) >> 16) & 255)] ^ (s)[(v) >> 24])
/* One Twofish round; the caller swaps the halves by naming them the other way round. */
#define PAK_ROUND(p, q, r, t, k0, k1) do { \
    uint32_t t1_ = PAK_G1(s, q), t0_ = PAK_G0(s, p) + t1_; \
    r ^= t0_ + (k0); r = (r >> 1) | (r << 31); \
    t = ((t << 1) | (t >> 31)) ^ (t0_ + t1_ + (k1)); \
} while (0)

/* Counter blocks to key stream. s = the four guest tables of 256 words, k = the 40 subkeys. */
static inline __attribute__((always_inline))
void pak_twofish(const uint32_t *restrict s, const uint32_t *restrict k, PakBlock *restrict v, unsigned lanes) {
#pragma clang loop unroll(full)
    for (unsigned n = 0; n < lanes; ++n) { v[n].a ^= k[0]; v[n].b ^= k[1]; v[n].x ^= k[2]; v[n].y ^= k[3]; }
    for (const uint32_t *r = k + 8; r != k + 40; r += 4) {
        const uint32_t k0 = r[0], k1 = r[1], k2 = r[2], k3 = r[3];
#pragma clang loop unroll(full)
        for (unsigned n = 0; n < lanes; ++n) PAK_ROUND(v[n].a, v[n].b, v[n].x, v[n].y, k0, k1);
#pragma clang loop unroll(full)
        for (unsigned n = 0; n < lanes; ++n) PAK_ROUND(v[n].x, v[n].y, v[n].a, v[n].b, k2, k3);
    }
#pragma clang loop unroll(full)
    for (unsigned n = 0; n < lanes; ++n) {
        const uint32_t a = v[n].x ^ k[4], b = v[n].y ^ k[5], x = v[n].a ^ k[6], y = v[n].b ^ k[7];
        v[n] = (PakBlock){a, b, x, y};
    }
}

typedef struct { uint64_t lo, hi; } PakCounter;
static inline PakBlock pak_next(PakCounter *c) {
    if (!++c->lo) ++c->hi;
    return (PakBlock){(uint32_t)c->lo, (uint32_t)(c->lo >> 32), (uint32_t)c->hi, (uint32_t)(c->hi >> 32)};
}
static inline void pak_xor(uint8_t *out, const uint8_t *in, const PakBlock *key) {
    uint64_t d[2], k[2];
    memcpy(d, in, 16); memcpy(k, key, 16);
    d[0] ^= k[0]; d[1] ^= k[1];
    memcpy(out, d, 16);
}

/* Whole blocks. The counter is increased before each block; *last is the last key stream. */
static void pak_ctr_blocks(const uint32_t *restrict s, const uint32_t *restrict k, PakCounter *restrict counter,
                           PakBlock *restrict last, uint8_t *out, const uint8_t *in, uint64_t blocks) {
    PakCounter c = *counter;
    PakBlock v[3] = {{0}};
    unsigned newest = 0;
    for (; blocks >= 3; blocks -= 3, in += 48, out += 48) {
        for (unsigned n = 0; n < 3; ++n) v[n] = pak_next(&c);
        pak_twofish(s, k, v, 3);
        for (unsigned n = 0; n < 3; ++n) pak_xor(out + 16 * n, in + 16 * n, &v[n]);
        newest = 2;
    }
    for (; blocks; --blocks, in += 16, out += 16) {
        v[0] = pak_next(&c);
        pak_twofish(s, k, v, 1);
        pak_xor(out, in, &v[0]);
        newest = 0;
    }
    *counter = c;
    *last = v[newest];
}

/* symmetric_CTR of the guest: cipher, blocklen, padlen, mode, ctrlen, ctr[128], pad[128], key. */
enum { CTR_BLOCK = 4, CTR_PADLEN = 8, CTR_MODE = 12, CTR_WIDTH = 16, CTR_COUNTER = 0x14, CTR_PAD = 0x94, CTR_KEY = 0x118 };

/* in = out, or no overlap: anything else depends on the order of the guest's byte loop. */
static void pak_ctr(uint64_t in, uint64_t out, uint32_t len, uint64_t state) {
    const uint8_t *src = (const uint8_t *)(uintptr_t)in;
    uint8_t *dst = (uint8_t *)(uintptr_t)out, *pad = (uint8_t *)(uintptr_t)(state + CTR_PAD);
    const uint32_t *s = (const uint32_t *)(uintptr_t)(state + CTR_KEY), *k = s + 1024;
    uint32_t used = rd32(state + CTR_PADLEN);
    while (len && used < 16) { *dst++ = *src++ ^ pad[used++]; --len; }
    if (len) {
        PakCounter counter;
        PakBlock key;
        memcpy(&counter, (const void *)(uintptr_t)(state + CTR_COUNTER), 16);
        const uint32_t blocks = len / 16;
        if (blocks) {
            pak_ctr_blocks(s, k, &counter, &key, dst, src, blocks);
            src += (uint64_t)blocks * 16; dst += (uint64_t)blocks * 16; len %= 16;
        }
        if (len) {
            key = pak_next(&counter);
            pak_twofish(s, k, &key, 1);
            uint8_t bytes[16];
            memcpy(bytes, &key, 16);
            for (used = 0; used < len; ++used) dst[used] = src[used] ^ bytes[used];
        }
        memcpy(pad, &key, 16);
        memcpy((void *)(uintptr_t)(state + CTR_COUNTER), &counter, 16);
    }
    wr32(state + CTR_PADLEN, used);
}

static int pak_ctr_accepts(const CPU *c) {
    const uint64_t in = c->rcx, out = c->rdx, state = c->r9;
    const uint32_t len = (uint32_t)c->r8;
    if (!in || !out || !state || (in != out && hot_overlap(in, len, out, len))) return 0;
    const uint32_t cipher = rd32(state);
    if (cipher > 31 || rd32(state + CTR_BLOCK) != 16 || rd32(state + CTR_PADLEN) > 16 ||
        rd32(state + CTR_MODE) || rd32(state + CTR_WIDTH) != 16) return 0;
    /* cipher_descriptor[cipher]: name, ecb_encrypt, accel_ctr_encrypt. */
    const uint64_t entry = GVA(HOT_VA(0x182C3A470ull, 0x182DC01F0ull)) + 192 * cipher;
    return rd64(entry) && rd64(entry + 0x28) == GVA(prey_edition()->addresses.native_twofish_block) && !rd64(entry + 0x70);
}

static int native_pak_ctr(CPU *c) {
    if (!pak_ctr_accepts(c)) return 0;
    pak_ctr(c->rcx, c->rdx, (uint32_t)c->r8, c->r9);
    c->rax = 0;
    c->rsp += 8;
    return 1;
}

#ifdef __aarch64__
#include <arm_acle.h>
#include <sys/auxv.h>
#ifndef HWCAP_CRC32
#define HWCAP_CRC32 (1 << 7)
#endif
static __attribute__((target("crc"))) uint32_t pak_crc32(uint32_t crc, const uint8_t *p, uint32_t n) {
    crc = ~crc;
    for (; n && ((uintptr_t)p & 7); --n) crc = __crc32b(crc, *p++);
    for (; n >= 32; n -= 32, p += 32) {
        uint64_t d[4];
        memcpy(d, p, 32);
        crc = __crc32d(__crc32d(__crc32d(__crc32d(crc, d[0]), d[1]), d[2]), d[3]);
    }
    for (; n >= 8; n -= 8, p += 8) { uint64_t d; memcpy(&d, p, 8); crc = __crc32d(crc, d); }
    for (; n; --n) crc = __crc32b(crc, *p++);
    return ~crc;
}
static int pak_crc_ready(void) { return (getauxval(AT_HWCAP) & HWCAP_CRC32) != 0; }
#else
static uint32_t pak_crc32(uint32_t crc, const uint8_t *p, uint32_t n) { return (uint32_t)crc32(crc, p, n); }
static int pak_crc_ready(void) { return 1; }
#endif

static int native_pak_crc(CPU *c) {
    if (c->rdx) c->rax = pak_crc32((uint32_t)c->rcx, (const uint8_t *)(uintptr_t)c->rdx, (uint32_t)c->r8);
    else c->rax = 0;
    c->rsp += 8;
    return 1;
}

/* rcx = source, rdx = target, r8d = source bytes, r9d = room; fifth argument = where the produced
 * size goes, sixth = where the result goes. Only a stream that ends inside the source counts.
 * An unfinished or damaged one is left to the guest, which starts again from the first byte
 * (source and target do not overlap here) and reports its own error. The target of a damaged stream
 * can differ behind the good beginning: zlib and the lifted code may stop at different bytes. All three
 * callers test the result: base 0x180E6D494 and 0x180E71F59 return error 15, 0x180E714B0 only checks
 * an entry, in a buffer of its own, and prints a message. */
static int pak_inflate(uint64_t in, uint64_t out, uint32_t in_bytes, uint32_t room, uint32_t *produced) {
    z_stream z = {.next_in = (Bytef *)(uintptr_t)in, .avail_in = in_bytes, .next_out = (Bytef *)(uintptr_t)out, .avail_out = room};
    if (inflateInit2(&z, -15) != Z_OK) return 0;
    const int result = inflate(&z, Z_FINISH);
    *produced = (uint32_t)z.total_out;
    inflateEnd(&z);
    return result == Z_STREAM_END;
}

static int native_pak_raw(CPU *c) {
    const uint64_t in = c->rcx, out = c->rdx, size = rd64(c->rsp + 40), result = rd64(c->rsp + 48);
    const uint32_t in_bytes = (uint32_t)c->r8, room = (uint32_t)c->r9;
    uint32_t produced;
    if (!in || !out || !size || !result || (in + in_bytes > out && in < out + room) ||
        !pak_inflate(in, out, in_bytes, room, &produced)) return 0;
    wr32(size, produced);
    wr32(result, 0);
    c->rax = 0;
    c->rsp += 8;
    return 1;
}

/* The first real calls of each entry run the lifted function and compare. The guest's cipher
 * table and allocator do not exist yet when the other self-tests run. One disagreement turns
 * all three off for this process. While another thread verifies, a call takes the lifted body. */
enum { PAK_KIND_CTR, PAK_KIND_CRC, PAK_KIND_RAW, PAK_KINDS, PAK_TRIALS = 24, PAK_TRIAL_BYTES = 4 << 20 };
static int pak_trials[PAK_KINDS], pak_failed;
static _Atomic uint64_t pak_calls[PAK_KINDS], pak_done_bytes[PAK_KINDS], pak_ns[PAK_KINDS], pak_refused[PAK_KINDS];

#ifdef PREY_NATIVE_BASE
extern void L_000181B6EFC0(CPU *), L_000180E65E40(CPU *), L_000180E77120(CPU *);
extern void __real_L_000181B6EFC0(CPU *) __attribute__((weak));
extern void __real_L_000180E65E40(CPU *) __attribute__((weak));
extern void __real_L_000180E77120(CPU *) __attribute__((weak));
static PreyGuestFn pak_lifted(unsigned kind) {
    if (kind == PAK_KIND_CTR) return __real_L_000181B6EFC0 ? __real_L_000181B6EFC0 : L_000181B6EFC0;
    if (kind == PAK_KIND_CRC) return __real_L_000180E65E40 ? __real_L_000180E65E40 : L_000180E65E40;
    return __real_L_000180E77120 ? __real_L_000180E77120 : L_000180E77120;
}
#else
static PreyGuestFn pak_lifted(unsigned kind) {
    return hot_raw(kind == PAK_KIND_CTR ? PAK_CTR : kind == PAK_KIND_CRC ? PAK_CRC : PAK_RAW);
}
#endif
static void pak_original(CPU *c, unsigned kind) { pak_lifted(kind)(c); }
static int pak_native(CPU *c, unsigned kind) {
    return kind == PAK_KIND_CTR ? native_pak_ctr(c) : kind == PAK_KIND_CRC ? native_pak_crc(c) : native_pak_raw(c);
}
static uint32_t pak_size(const CPU *c, unsigned kind) { return (uint32_t)(kind == PAK_KIND_RAW ? c->r9 : c->r8); }

/* Totals of this process, all threads: calls/MB/ms per kernel and the calls left to the guest.
 * The base edition has its own copy of this file, so prey_playtest.c calls through a pointer. */
extern void (*prey_pak_reporter)(const char *);
static void pak_report(const char *event) {
    static const char *const name[PAK_KINDS] = {"ctr", "crc", "inflate"};
    char line[256];
    size_t at = 0;
    for (unsigned k = 0; k < PAK_KINDS && at < sizeof line; ++k)
        at += (size_t)snprintf(line + at, sizeof line - at, " %s=%llu/%.1f/%.1f refused=%llu", name[k],
                               (unsigned long long)atomic_load(&pak_calls[k]), (double)atomic_load(&pak_done_bytes[k]) / 1e6,
                               (double)atomic_load(&pak_ns[k]) / 1e6, (unsigned long long)atomic_load(&pak_refused[k]));
    fprintf(stderr, "PREY_PAK event=%s failed=%d%s\n", event, __atomic_load_n(&pak_failed, __ATOMIC_ACQUIRE), line);
}

static __attribute__((noinline)) void pak_verify(CPU *c, unsigned kind, int done) {
    const uint32_t bytes = pak_size(c, kind);
    const uint64_t out = c->rdx, state = c->r9;
    uint64_t native_ns = 0, lifted_ns = 0;
    int ran = 0, ok = 1;
    uint8_t *copy = NULL;
    __atomic_store_n(&prey_pak_reporter, pak_report, __ATOMIC_RELEASE);
    if (kind == PAK_KIND_CRC) {
        CPU trial = *c;
        uint64_t t0 = prey_pt_now();
        ran = native_pak_crc(&trial);
        uint64_t t1 = prey_pt_now();
        pak_original(c, kind);
        native_ns = t1 - t0; lifted_ns = prey_pt_now() - t1;
        ok = trial.rax == c->rax && test_same_exit(&trial, c);
    } else if (bytes && bytes <= PAK_TRIAL_BYTES && (copy = malloc(bytes)) != NULL) {
        uint64_t t0 = 0, t1 = 0;
        if (kind == PAK_KIND_CTR) {
            uint64_t shadow[(CTR_KEY + 4256) / 8];
            if (pak_ctr_accepts(c)) {
                memcpy(shadow, (void *)(uintptr_t)state, sizeof shadow);
                memcpy(copy, (void *)(uintptr_t)c->rcx, bytes);
                t0 = prey_pt_now();
                pak_ctr((uintptr_t)copy, (uintptr_t)copy, bytes, (uintptr_t)shadow);
                t1 = prey_pt_now();
                ran = 1;
            }
            const uint64_t sp = c->rsp;
            pak_original(c, kind);
            lifted_ns = prey_pt_now() - t1;
            if (ran) ok = !(uint32_t)c->rax && c->rsp == sp + 8 && !memcmp(copy, (void *)(uintptr_t)out, bytes) &&
                          !memcmp(shadow, (void *)(uintptr_t)state, sizeof shadow);
        } else {
            const uint64_t in = c->rcx, size = rd64(c->rsp + 40), result = rd64(c->rsp + 48), sp = c->rsp;
            const uint32_t in_bytes = (uint32_t)c->r8;
            uint32_t produced = 0;
            t0 = prey_pt_now();
            ran = in && out && size && result && !(in + in_bytes > out && in < out + bytes) &&
                  pak_inflate(in, (uintptr_t)copy, in_bytes, bytes, &produced);
            t1 = prey_pt_now();
            pak_original(c, kind);
            lifted_ns = prey_pt_now() - t1;
            if (ran) ok = c->rsp == sp + 8 && !rd32(result) && rd32(size) == produced && !memcmp(copy, (void *)(uintptr_t)out, produced);
        }
        native_ns = t1 - t0;
        free(copy);
    } else pak_original(c, kind);
    if (ran) {
        static uint64_t sum_bytes[PAK_KINDS], sum_native[PAK_KINDS], sum_lifted[PAK_KINDS]; /* one verifier per kind */
        sum_bytes[kind] += bytes; sum_native[kind] += native_ns; sum_lifted[kind] += lifted_ns;
        ++done;
        if (!ok) __atomic_store_n(&pak_failed, 1, __ATOMIC_RELEASE);
        if (!ok || done == PAK_TRIALS)
            fprintf(stderr, "PREY_NATIVE_SELF_TEST kernel=PAK entry=0x%llX cases=%d %s bytes=%llu native_us=%llu lifted_us=%llu\n",
                    (unsigned long long)(kind == PAK_KIND_CTR ? PAK_CTR : kind == PAK_KIND_CRC ? PAK_CRC : PAK_RAW), done,
                    ok ? "PASS" : "FAIL disabled", (unsigned long long)sum_bytes[kind],
                    (unsigned long long)(sum_native[kind] / 1000), (unsigned long long)(sum_lifted[kind] / 1000));
    }
    __atomic_store_n(&pak_trials[kind], done, __ATOMIC_RELEASE);
}

static void pak_entry(CPU *c, unsigned kind) {
    if (native_testing || !native_use(K_PAK) || __atomic_load_n(&pak_failed, __ATOMIC_ACQUIRE)) { pak_original(c, kind); return; }
    int done = __atomic_load_n(&pak_trials[kind], __ATOMIC_ACQUIRE);
    if (__builtin_expect(done != PAK_TRIALS, 0)) {
        if (done >= 0 && __atomic_compare_exchange_n(&pak_trials[kind], &done, -1, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
            pak_verify(c, kind, done);
        else pak_original(c, kind);
        return;
    }
    const uint32_t bytes = pak_size(c, kind);
    const uint64_t begin = prey_pt_now();
    if (pak_native(c, kind)) {
        atomic_fetch_add_explicit(&pak_calls[kind], 1, memory_order_relaxed);
        atomic_fetch_add_explicit(&pak_done_bytes[kind], bytes, memory_order_relaxed);
        atomic_fetch_add_explicit(&pak_ns[kind], prey_pt_now() - begin, memory_order_relaxed);
    } else {
        atomic_fetch_add_explicit(&pak_refused[kind], 1, memory_order_relaxed);
        pak_original(c, kind);
    }
}
