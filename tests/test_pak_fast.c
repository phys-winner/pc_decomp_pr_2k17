/* See test_pak_fast.py. argv: mapped DLL image, optional file with real pack entries. */
#include "cpu64.h"
#include "localflags64.h"
#include <inttypes.h>
#include <stdatomic.h>
#include <stdio.h>
#include <time.h>
#include <zlib.h>

typedef void (*PreyGuestFn)(CPU *);
extern PreyGuestFn oracle_lookup(uint64_t va);
void (*prey_pak_reporter)(const char *);
static struct { struct { uint64_t native_twofish_block; } addresses; } edition = {{BLOCK_VA}};
#define prey_edition() (&edition)
static PreyGuestFn hot_raw(uint64_t va) { return oracle_lookup(va); }
static inline int hot_overlap(uint64_t a, uint64_t n, uint64_t b, uint64_t m) {
    return n && m && (a <= b ? b - a < n : a - b < m);
}
uint64_t prey_pt_now(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000000u + (uint64_t)t.tv_nsec;
}
enum { K_PAK };
static int native_testing, kernel_on = 1;
static int native_use(unsigned k) { (void)k; return kernel_on; }
static int test_same_exit(const CPU *a, const CPU *b) {
    return a->rsp == b->rsp && a->rbx == b->rbx && a->rbp == b->rbp && a->rsi == b->rsi && a->rdi == b->rdi &&
           a->r12 == b->r12 && a->r13 == b->r13 && a->r14 == b->r14 && a->r15 == b->r15 && !memcmp(&a->xmm[6], &b->xmm[6], 160);
}
#include "prey_pak_fast.inc"

/* Guest allocator behind the one-shot inflate; freed blocks are poisoned. New ones are zero: the
 * game's old zlib goes on after an "invalid bit length repeat" and builds a table from code lengths
 * it never set, so with garbage there the lifted code writes past its frame on damaged streams. */
static int allocations;
void oracle_zalloc(CPU *c) {
    const size_t n = (size_t)(uint32_t)c->rdx * (uint32_t)c->r8;
    uint64_t *p = malloc(n + 16);
    p[0] = n; memset(p + 2, 0, n); ++allocations;
    c->rax = (uintptr_t)(p + 2); c->rsp += 8;
}
void oracle_zfree(CPU *c) {
    uint64_t *p = (uint64_t *)(uintptr_t)c->rdx - 2;
    memset(p + 2, 0x5A, p[0]); free(p); --allocations;
    c->rsp += 8;
}

#define ORACLE_IMPORT(name, call) void oracle_##name(CPU *c) { \
    void *a = (void *)(uintptr_t)c->rcx; const void *b = (const void *)(uintptr_t)c->rdx; (void)b; c->rax = (uint64_t)(call); c->rsp += 8; }
ORACLE_IMPORT(memset, (uintptr_t)memset(a, (int)c->rdx, c->r8))
ORACLE_IMPORT(memcpy, (uintptr_t)memcpy(a, b, c->r8))
ORACLE_IMPORT(memmove, (uintptr_t)memmove(a, b, c->r8))
ORACLE_IMPORT(memcmp, memcmp(a, b, c->r8))

static uint64_t seed = 0x9E3779B97F4A7C15u;
static uint64_t rnd(void) { seed ^= seed << 13; seed ^= seed >> 7; seed ^= seed << 17; return seed; }
static void fill(void *p, size_t n) { for (size_t i = 0; i < n; ++i) ((uint8_t *)p)[i] = (uint8_t)(rnd() >> 24); }

enum { STACK = 1 << 20 };
static uint8_t *stack;
static CPU start(uint64_t rcx, uint64_t rdx, uint64_t r8, uint64_t r9) {
    CPU c;
    memset(&c, 0, sizeof c);
    uint64_t *r = &c.rbx; (void)r;
    c.rbx = rnd(); c.rbp = rnd(); c.rsi = rnd(); c.rdi = rnd(); c.r12 = rnd(); c.r13 = rnd(); c.r14 = rnd(); c.r15 = rnd();
    fill(&c.xmm[0], sizeof c.xmm);
    c.rcx = rcx; c.rdx = rdx; c.r8 = r8; c.r9 = r9;
    c.rsp = ((uintptr_t)stack + STACK - 4096) & ~UINT64_C(15);
    c.rsp += 8; /* as after a call */
    return c;
}
static void args(CPU *c, uint64_t fifth, uint64_t sixth) { wr64(c->rsp + 40, fifth); wr64(c->rsp + 48, sixth); wr64(c->rsp + 56, 0); }

#define CHECK(x) do { if (!(x)) { printf("FAILED line %d: %s\n", __LINE__, #x); exit(1); } } while (0)

typedef struct { uint8_t bytes[CTR_KEY + 4256]; } Ctr;
static void set_key(Ctr *s, const uint8_t *key, unsigned bytes, const uint8_t *iv) {
    fill(s, sizeof *s);
    CPU c = start((uintptr_t)key, bytes, 0, (uintptr_t)s->bytes + CTR_KEY);
    hot_raw(KEY_VA)(&c);
    CHECK(!c.rax);
    wr32((uintptr_t)s->bytes, 3); wr32((uintptr_t)s->bytes + CTR_BLOCK, 16); wr32((uintptr_t)s->bytes + CTR_PADLEN, 16);
    wr32((uintptr_t)s->bytes + CTR_MODE, 0); wr32((uintptr_t)s->bytes + CTR_WIDTH, 16);
    memcpy(s->bytes + CTR_COUNTER, iv, 16);
}

/* ctr_start(): the first key stream block is the encrypted IV itself. */
static void set_iv(Ctr *s) {
    CPU c = start((uintptr_t)s->bytes + CTR_COUNTER, (uintptr_t)s->bytes + CTR_PAD, (uintptr_t)s->bytes + CTR_KEY, 0);
    hot_raw(BLOCK_VA)(&c);
    wr32((uintptr_t)s->bytes + CTR_PADLEN, 0);
}

static uint64_t lifted_ns, native_ns, ctr_bytes;
/* One call on two copies; returns whether the kernel took it. */
static int ctr_case(Ctr *state, const uint8_t *in, uint32_t n, int in_place) {
    uint8_t *a = malloc(n + 32), *b = malloc(n + 32);
    memset(a, 0xCC, n + 32); memset(b, 0xCC, n + 32);
    if (in_place) { memcpy(a, in, n); memcpy(b, in, n); }
    Ctr other = *state;
    CPU x = start((uintptr_t)(in_place ? a : in), (uintptr_t)a, n, (uintptr_t)state), y = x;
    y.rcx = (uintptr_t)(in_place ? b : in); y.rdx = (uintptr_t)b; y.r9 = (uintptr_t)&other;
    uint64_t t0 = prey_pt_now();
    hot_raw(PAK_CTR)(&x);
    uint64_t t1 = prey_pt_now();
    const int took = native_pak_ctr(&y);
    uint64_t t2 = prey_pt_now();
    if (took) {
        CHECK(!memcmp(a, b, n + 32));
        CHECK(!memcmp(state, &other, sizeof other));
        CHECK((uint32_t)x.rax == (uint32_t)y.rax && test_same_exit(&x, &y));
        lifted_ns += t1 - t0; native_ns += t2 - t1; ctr_bytes += n;
    } else CHECK(!memcmp(&other, &other, sizeof other) && y.rsp == x.rsp - 8);
    free(a); free(b);
    return took;
}

static uint64_t raw_lifted_ns, raw_native_ns, raw_bytes;
static int raw_case(const uint8_t *in, uint32_t in_bytes, uint32_t room, uint32_t *produced, uint32_t *code) {
    uint8_t *a = malloc(room + 64), *b = malloc(room + 64);
    memset(a, 0xCC, room + 64); memset(b, 0xCC, room + 64);
    uint32_t size_a = room, size_b = room, res_a = 77, res_b = 77;
    CPU x = start((uintptr_t)in, (uintptr_t)a, in_bytes, room), y = x;
    y.rdx = (uintptr_t)b;
    args(&x, (uintptr_t)&size_b, (uintptr_t)&res_b);
    uint64_t t0 = prey_pt_now();
    const int took = native_pak_raw(&y);
    uint64_t t1 = prey_pt_now();
    if (!took) CHECK(size_b == room && res_b == 77 && y.rsp == x.rsp);
    args(&x, (uintptr_t)&size_a, (uintptr_t)&res_a);
    uint64_t t2 = prey_pt_now();
    hot_raw(PAK_RAW)(&x);
    uint64_t t3 = prey_pt_now();
    CHECK(!allocations);
    if (took) {
        CHECK(size_a == size_b && res_a == res_b && test_same_exit(&x, &y));
        CHECK(!memcmp(a, b, room + 64));
        raw_native_ns += t1 - t0; raw_lifted_ns += t3 - t2; raw_bytes += size_a;
    }
    /* What the game calls: refusal included, the caller must see the guest's result. */
    static int trials_done;
    if (!trials_done) { pak_trials[PAK_KIND_RAW] = PAK_TRIALS; trials_done = 1; }
    memset(b, 0xCC, room + 64); size_b = room; res_b = 77;
    CPU z = start((uintptr_t)in, (uintptr_t)b, in_bytes, room);
    args(&z, (uintptr_t)&size_b, (uintptr_t)&res_b);
    pak_entry(&z, PAK_KIND_RAW);
    CHECK(size_a == size_b && res_a == res_b);
    if (!res_a) CHECK(!memcmp(a, b, room + 64));
    if (produced) *produced = size_a;
    if (code) *code = res_a;
    free(a); free(b);
    return took;
}

static uint32_t deflate_raw(const uint8_t *in, uint32_t n, uint8_t *out, uint32_t room, int level, int strategy) {
    z_stream z = {.next_in = (Bytef *)in, .avail_in = n, .next_out = out, .avail_out = room};
    CHECK(deflateInit2(&z, level, Z_DEFLATED, -15, 8, strategy) == Z_OK);
    CHECK(deflate(&z, Z_FINISH) == Z_STREAM_END);
    const uint32_t done = (uint32_t)z.total_out;
    deflateEnd(&z);
    return done;
}

static uint32_t crc_case(uint32_t crc, const uint8_t *p, uint32_t n) {
    CPU x = start(crc | (rnd() << 32), (uintptr_t)p, n | (rnd() << 32), rnd()), y = x;
    hot_raw(PAK_CRC)(&x);
    CHECK(native_pak_crc(&y));
    CHECK(x.rax == y.rax && test_same_exit(&x, &y));
    return (uint32_t)x.rax;
}

#ifdef _WIN32
#include <windows.h>
static void *place(size_t n) { return VirtualAlloc((void *)0x180000000u, n, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE); }
#else
#include <sys/mman.h>
static void *place(size_t n) { return mmap((void *)0x180000000u, n, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0); }
#endif

int main(int argc, char **argv) {
    setvbuf(stdout, NULL, _IONBF, 0);
    FILE *f = fopen(argv[1], "rb");
    CHECK(f);
    fseek(f, 0, SEEK_END); const long size = ftell(f); rewind(f);
    /* At its own base: the pointers inside the image are not relocated. */
    uint8_t *image = place(size), *data;
    CHECK((uintptr_t)image == 0x180000000u);
    CHECK(fread(image, 1, size, f) == (size_t)size); fclose(f);
    stack = calloc(1, STACK);
    /* register_cipher() of the game: name and ecb_encrypt in slot 3. */
    const uint64_t slot = GVA(TABLE_VA) + 192 * 3;
    wr64(slot, slot); wr64(slot + 0x28, GVA(BLOCK_VA));

    enum { BIG = 3 << 20 };
    data = malloc(BIG); fill(data, BIG);
    uint8_t key[32], iv[16];
    Ctr state;
    unsigned took = 0, cases = 0;
    for (unsigned i = 0; i < 400; ++i) {
        fill(key, sizeof key); fill(iv, sizeof iv);
        if (i % 4 == 1) memset(iv, 0xFF, 8 + i % 9);         /* carries out of 32, 64 and 128 bits */
        if (i % 4 == 2) { memset(iv, 0xFF, 16); iv[0] = (uint8_t)(0xFE - i % 7); }
        if (i % 4 == 3) { memset(iv, 0, 16); memset(iv, 0xFF, 4); iv[0] = 0xF0; }
        set_key(&state, key, 16 + 8 * (i % 3), iv);
        for (unsigned part = 0; part < 6; ++part) {          /* one stream in pieces: every pad position */
            uint32_t n = (uint32_t)(rnd() % (part % 2 ? 40 : 700));
            if (part == 5 && i % 50 == 0) n = 200000 + (uint32_t)(rnd() % 1000);
            took += ctr_case(&state, data + rnd() % 64, n, (int)(i & 1)); ++cases;
        }
    }
    CHECK(took == cases);
    /* What the kernel must leave to the guest. */
    set_key(&state, key, 16, iv);
    {
        const unsigned at[] = {0, CTR_BLOCK, CTR_MODE, CTR_WIDTH};
        const uint32_t bad[] = {4, 8, 0x1000, 8};
        for (unsigned i = 0; i < 4; ++i) {
            Ctr s = state; wr32((uintptr_t)s.bytes + at[i], bad[i]);
            CPU c = start((uintptr_t)data, (uintptr_t)data, 64, (uintptr_t)&s);
            CHECK(!native_pak_ctr(&c));
        }
        CPU c = start((uintptr_t)data, (uintptr_t)data + 5, 64, (uintptr_t)&state);
        CHECK(!native_pak_ctr(&c));
        c = start((uintptr_t)data, 0, 64, (uintptr_t)&state); CHECK(!native_pak_ctr(&c));
        wr64(slot + 0x70, 1);
        c = start((uintptr_t)data, (uintptr_t)data, 64, (uintptr_t)&state); CHECK(!native_pak_ctr(&c));
        wr64(slot + 0x70, 0);
        Ctr s = state; wr32((uintptr_t)s.bytes + CTR_PADLEN, 17);
        c = start((uintptr_t)data, (uintptr_t)data, 64, (uintptr_t)&s); CHECK(!native_pak_ctr(&c));
    }
    printf("ctr cases=%u bytes=%" PRIu64 " lifted=%.1f MB/s native=%.1f MB/s\n", cases, ctr_bytes,
           ctr_bytes * 1e3 / lifted_ns, ctr_bytes * 1e3 / native_ns);

    for (unsigned i = 0; i < 3000; ++i) crc_case(i % 3 ? (uint32_t)rnd() : 0, data + rnd() % 64, (uint32_t)(rnd() % (i % 100 ? 300 : 70000)));
    CHECK(!crc_case(5, NULL, 9));

    /* Raw deflate: every block type, then cut, damaged and too small or too large targets. */
    uint8_t *plain = malloc(BIG), *packed = malloc(BIG + (BIG >> 6) + 4096), *hurt = malloc(BIG + (BIG >> 6) + 4096);
    unsigned good = 0, refused = 0, errors = 0;
    for (unsigned i = 0; i < 260; ++i) {
        const uint32_t n = i < 8 ? i : (uint32_t)(rnd() % (i % 20 ? 60000 : 900000));
        for (uint32_t k = 0; k < n;) { /* mixed literals and runs at short and long distances */
            uint32_t run = 1 + (uint32_t)(rnd() % 300), kind = (uint32_t)(rnd() % 4);
            if (run > n - k) run = n - k;
            const uint32_t back = k ? 1 + (uint32_t)(rnd() % (kind == 1 ? 20 < k ? 20 : k : k < 32768 ? k : 32768)) : 0;
            for (uint32_t j = 0; j < run; ++j, ++k) plain[k] = kind && back ? plain[k - back] : (uint8_t)(rnd() % (i % 3 ? 256 : 12) + 40);
        }
        const uint32_t m = deflate_raw(plain, n, packed, BIG + (BIG >> 6) + 4096, (int)(i % 10), (int)(i % 5 == 4 ? Z_FIXED : i % 5 == 3 ? Z_HUFFMAN_ONLY : 0));
        uint32_t produced, code;
        CHECK(raw_case(packed, m, n, &produced, &code) || !n);
        CHECK(produced == n && !code); ++good;
        raw_case(packed, m, n + 1 + (uint32_t)(rnd() % 400), &produced, &code);
        CHECK(produced == n && !code);
        if (n) raw_case(packed, m, (uint32_t)(rnd() % n), NULL, &code);
        if (m > 1) raw_case(packed, (uint32_t)(rnd() % m), n, NULL, &code);
        for (unsigned h = 0; h < 6; ++h) {
            memcpy(hurt, packed, m);
            for (unsigned b = 0; b <= h; ++b) hurt[rnd() % m] ^= (uint8_t)(1u << (rnd() & 7));
            if (!raw_case(hurt, m, n, NULL, &code)) ++refused;
            if (code) ++errors;
        }
        fill(hurt, 256); raw_case(hurt, 256, 4096, NULL, &code);
    }
    /* Overlapping source and target stay with the guest. */
    {
        CPU c = start((uintptr_t)data, (uintptr_t)data + 100, 200, 300);
        uint32_t x = 300, y = 0; args(&c, (uintptr_t)&x, (uintptr_t)&y);
        CHECK(!native_pak_raw(&c));
    }
    printf("inflate good=%u damaged refused=%u errors=%u lifted=%.1f MB/s native=%.1f MB/s\n", good, refused, errors,
           raw_bytes * 1e3 / raw_lifted_ns, raw_bytes * 1e3 / raw_native_ns);
    CHECK(refused && errors);

    /* The entry the game calls, from the first call on: comparison, then production. */
    memset(pak_trials, 0, sizeof pak_trials);
    set_key(&state, key, 16, iv);
    Ctr twin = state;
    for (unsigned i = 0; i < 60; ++i) {
        const uint32_t n = 1 + (uint32_t)(rnd() % 5000);
        uint8_t *a = malloc(n), *b = malloc(n); memcpy(a, data, n); memcpy(b, data, n);
        CPU x = start((uintptr_t)a, (uintptr_t)a, n, (uintptr_t)&state), y = start((uintptr_t)b, (uintptr_t)b, n, (uintptr_t)&twin);
        hot_raw(PAK_CTR)(&x); pak_entry(&y, PAK_KIND_CTR);
        CHECK(!memcmp(a, b, n) && !memcmp(&state, &twin, sizeof twin) && !pak_failed);
        x = start(0, (uintptr_t)a, n, 0); y = x; hot_raw(PAK_CRC)(&x); pak_entry(&y, PAK_KIND_CRC); CHECK(x.rax == y.rax);
        const uint32_t m = deflate_raw(plain, n, packed, 100000, 6, 0);
        uint32_t s = n, r = 1; x = start((uintptr_t)packed, (uintptr_t)a, m, n); args(&x, (uintptr_t)&s, (uintptr_t)&r);
        pak_entry(&x, PAK_KIND_RAW); CHECK(s == n && !r && !memcmp(a, plain, n));
        free(a); free(b);
    }
    CHECK(pak_trials[0] == PAK_TRIALS && pak_trials[1] == PAK_TRIALS && pak_trials[2] == PAK_TRIALS && !pak_failed);

    if (argc > 2) {
        struct { uint8_t key[16], iv[16]; uint32_t method, crc, packed, unpacked; } e;
        lifted_ns = native_ns = ctr_bytes = raw_lifted_ns = raw_native_ns = raw_bytes = 0;
        unsigned entries = 0, inflated = 0;
        f = fopen(argv[2], "rb"); CHECK(f);
        while (fread(&e, 1, sizeof e, f) == sizeof e) {
            uint8_t *in = malloc(e.packed + 64);
            CHECK(fread(in, 1, e.packed, f) == e.packed);
            set_key(&state, e.key, 16, e.iv); set_iv(&state);
            CHECK(ctr_case(&state, in, e.packed, 1));
            set_key(&state, e.key, 16, e.iv); set_iv(&state);
            CPU c = start((uintptr_t)in, (uintptr_t)in, e.packed, (uintptr_t)&state);
            CHECK(native_pak_ctr(&c));
            if (e.method == 14) {
                uint32_t produced, code;
                if (!raw_case(in, e.packed, e.unpacked, &produced, &code) || produced != e.unpacked || code) {
                    printf("FAILED entry %u: packed %u, %u of %u bytes, code %d\n", entries, e.packed, produced, e.unpacked, (int)code);
                    return 1;
                }
                uint8_t *out = malloc(e.unpacked + 64); uint32_t n;
                CHECK(pak_inflate((uintptr_t)in, (uintptr_t)out, e.packed, e.unpacked, &n));
                CHECK(crc_case(0, out, n) == e.crc);
                free(out); ++inflated;
            } else CHECK(crc_case(0, in, e.packed) == e.crc);
            free(in); ++entries;
        }
        printf("real entries=%u inflated=%u ctr=%.1f MB lifted=%.1f MB/s native=%.1f MB/s; inflate=%.1f MB lifted=%.1f MB/s native=%.1f MB/s\n",
               entries, inflated, ctr_bytes / 1e6, ctr_bytes * 1e3 / lifted_ns, ctr_bytes * 1e3 / native_ns,
               raw_bytes / 1e6, raw_bytes * 1e3 / raw_lifted_ns, raw_bytes * 1e3 / raw_native_ns);
        CHECK(entries && inflated);
    }
    prey_pak_reporter("test");
    puts("PAK_FAST_OK");
    return 0;
}
