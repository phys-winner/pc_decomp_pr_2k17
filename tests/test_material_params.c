/* Built and run by test_material_params.py: the production kernel next to the lifted functions. */
#include "cpu64.h"
#include "localflags64.h"
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <windows.h>

typedef void (*PreyGuestFn)(CPU *);
PreyGuestFn oracle_lookup(uint64_t va);
static PreyGuestFn hot_raw(uint64_t va) { return oracle_lookup(va); }
enum { K_MATPARAM };
static int native_testing, native_on;
static int native_use(unsigned k) { (void)k; return native_on; }
#include "prey_material_params.inc"
void test_leaf(CPU *c, unsigned kind) { if (native_on) mat_entry(c, kind); else mat_lifted(kind)(c); }

#define CHECK(x) do { if (!(x)) { printf("FAILED line %d: %s\n", __LINE__, #x); fflush(stdout); exit(1); } } while (0)
#define G(p) ((void *)(uintptr_t)(p))
#define RET(c, v) do { uint64_t v_ = (uint64_t)(v); (c)->rax = v_; (c)->rsp += 8; } while (0)
static unsigned lower(unsigned a) { return a >= 'A' && a <= 'Z' ? a + 32 : a; }
static long compared, printed, allocated;
void oracle_stricmp(CPU *c) {
    const unsigned char *a = G(c->rcx), *b = G(c->rdx);
    ++compared;
    while (*a && lower(*a) == lower(*b)) ++a, ++b;
    RET(c, (uint32_t)((int)lower(*a) - (int)lower(*b)));
}
void oracle_sprintf(CPU *c) { CHECK(!strcmp(G(c->rdx), "__%u")); ++printed; RET(c, sprintf(G(c->rcx), "__%u", (uint32_t)c->r8)); }
void oracle_strstr(CPU *c) { RET(c, (uintptr_t)strstr(G(c->rcx), G(c->rdx))); }
void oracle_memcpy(CPU *c) { memcpy(G(c->rcx), G(c->rdx), c->r8); RET(c, c->rcx); }
void oracle_alloc(CPU *c) { ++allocated; RET(c, (uintptr_t)malloc(c->rcx)); }
void oracle_free(CPU *c) { free(G(c->rcx)); RET(c, 0); }

static uint64_t seed = 0x9E3779B97F4A7C15u;
static uint64_t rnd(void) { seed ^= seed << 13; seed ^= seed >> 7; seed ^= seed << 17; return seed; }
static uint8_t *stack;
static CPU start(uint64_t rcx, uint64_t rdx, uint64_t r8, uint64_t r9) {
    CPU c;
    memset(&c, 0, sizeof c);
    c.rbx = rnd(); c.rbp = rnd(); c.rsi = rnd(); c.rdi = rnd(); c.r12 = rnd(); c.r13 = rnd(); c.r14 = rnd(); c.r15 = rnd();
    for (int i = 0; i < 16; ++i) c.xmm[i].u64[0] = rnd(), c.xmm[i].u64[1] = rnd();
    c.rcx = rcx; c.rdx = rdx; c.r8 = r8; c.r9 = r9;
    c.rsp = (((uintptr_t)stack + (1 << 20) - 4096) & ~UINT64_C(15)) + 8;
    return c;
}
static int same_exit(const CPU *a, const CPU *b) {
    return a->rbx == b->rbx && a->rbp == b->rbp && a->rsi == b->rsi && a->rdi == b->rdi && a->r12 == b->r12 && a->r13 == b->r13 &&
           a->r14 == b->r14 && a->r15 == b->r15 && a->rsp == b->rsp && !memcmp(&a->xmm[6], &b->xmm[6], 10 * sizeof a->xmm[0]);
}

typedef struct { char name[32]; uint32_t type, pad; uint32_t value[4]; uint32_t rest[4]; } Param;      /* 72 bytes */
static struct { uint32_t pad, count; Param p[300]; } table;
static uint64_t table_at;
/* Names that differ late, early, only in the case, not at all, or in the bytes beside the letters. */
static const char *const words[] = {"", "a", "TilingU", "tilingu", "TILINGV", "EmissiveMultiplier", "EmissiveMultiplieR2", "EmissiveMultipliea",
    "Emissive", "Emissiv", "@mount", "`mount", "[x", "{x", "\xC4ngle", "\xE4ngle", "BlendFactor", "blendfactor", "BlendFacto_", "ScaleX", "scale x"};
enum { WORDS = sizeof words / sizeof *words };
static void word(char *to, int noise) {
    strcpy(to, words[rnd() % WORDS]);
    for (char *p = to; *p; ++p) if (rnd() % 100 < (unsigned)noise) *p = rnd() % 2 ? (char)(*p ^ 0x20) : (char)(1 + rnd() % 255);
}
static void fill_table(uint32_t count) {
    table.count = count | (rnd() % 2 ? 0x80000000u : 0);
    for (uint32_t i = 0; i < count; ++i) {
        for (unsigned k = 0; k < sizeof(Param) / 8; ++k) ((uint64_t *)&table.p[i])[k] = rnd();
        word(table.p[i].name, 5);
        table.p[i].type = rnd() % 20 ? (uint32_t)(rnd() % 12) : (uint32_t)rnd();
    }
    table_at = (uintptr_t)table.p;
}

int main(int argc, char **argv) {
    CHECK(sizeof(Param) == MAT_PARAM_BYTES && argc == 2);
    FILE *f = fopen(argv[1], "rb");
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    void *image = VirtualAlloc((void *)0x180000000u, size, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    CHECK(image == (void *)0x180000000u);
    rewind(f);
    CHECK(fread(image, 1, size, f) == (size_t)size);
    stack = malloc(1 << 20);

    long found = 0;
    for (int n = 0; n < 120000; ++n) {
        if (n % 8 == 0) fill_table(n % 64 ? rnd() % 24 : 0);
        char name[64]; word(name, 3);
        uint32_t a[8], b[8];
        for (int i = 0; i < 8; ++i) a[i] = b[i] = (uint32_t)rnd();
        const uint64_t component = (uint32_t)(rnd() % 4);
        CPU x = start((uintptr_t)name, (uintptr_t)&table_at, (uintptr_t)a, component), y = x;
        y.r8 = (uintptr_t)b;
        mat_lifted(MAT_KIND_FIND)(&x);
        CHECK(native_mat_find(&y));
        CHECK(x.rax == y.rax && !memcmp(a, b, sizeof a) && same_exit(&x, &y));
        found += (long)x.rax;
    }
    CHECK(found > 20000 && found < 110000);

    typedef struct { uint64_t length, capacity, text; char inside[128 + 8]; } String;
    long texts = 0, refused = 0;
    for (int n = 0; n < 120000; ++n) {
        char name[700]; size_t at = 0;
        for (int parts = rnd() % 7; parts > 0; --parts) {
            static const char *const joint[] = {"__0", "__1", "__2", "__3", "__4", "__", "_", " ", "___0", "\t", "\x81"};
            strcpy(name + at, joint[rnd() % (sizeof joint / sizeof *joint)]); at += strlen(name + at);
            if (rnd() % 60 == 0) { size_t w = 100 + rnd() % 60; memset(name + at, 'q', w); at += w; }
            word(name + at, 3); at += strlen(name + at);
        }
        name[at] = 0;
        uint64_t holder[2] = {rnd() % 50 ? (uintptr_t)name : 0, 0};
        String s = {0, 127, 0}, t;
        memset(s.inside, 0x55, sizeof s.inside);
        s.length = rnd() % 4 ? 0 : rnd() % 20; s.inside[s.length] = 0;
        t = s; s.text = (uintptr_t)s.inside; t.text = (uintptr_t)t.inside;
        const uint64_t component = (uint32_t)(rnd() % 40 ? rnd() % 4 : rnd() % 9);
        CPU x = start((uintptr_t)holder, component, (uintptr_t)&s, rnd()), y = x;
        y.r8 = (uintptr_t)&t;
        const String was = t;
        mat_lifted(MAT_KIND_NAME)(&x);
        if (native_mat_name(&y)) {
            CHECK(same_exit(&x, &y) && s.length == t.length && s.capacity == t.capacity && s.text == (uintptr_t)s.inside && !memcmp(s.inside, t.inside, sizeof s.inside));
            texts += t.length > 0;
        } else {
            CHECK(!memcmp(&was, &t, sizeof t) && (component > 3 || s.text != (uintptr_t)s.inside));     /* nothing touched: the guest does it all */
            ++refused;
        }
        if (s.text != (uintptr_t)s.inside) free(G(s.text));
    }
    CHECK(texts > 20000 && refused > 1000);

    /* The caller, once with the lifted leaves and once with the kernel behind its entry and self-test. */
    long set = 0;
    for (int n = 0; n < 40000; ++n) {
        if (n % 8 == 0) fill_table(rnd() % 24);
        char name[600] = "", note[100] = ""; size_t at = 0;
        if (rnd() % 4) for (int i = 0; i < 4; ++i) if (rnd() % 5) { at += sprintf(name + at, "__%d", i); word(name + at, 1); at += strlen(name + at); }
        if (!at) word(name, 2);
        if (rnd() % 3 == 0) strcpy(note, rnd() % 2 ? "{ 1.0, x ,;}" : "2;");
        struct { uint64_t name, pad[3]; uint32_t flags, pad2[5]; uint64_t note; uint16_t pad3; int16_t reg[4]; } param = {0};
        CHECK((char *)&param.reg - (char *)&param == 0x42 && (char *)&param.note - (char *)&param == 56);
        param.name = rnd() % 60 ? (uintptr_t)name : 0; param.flags = rnd() % 5 ? 0x4000000 | (uint32_t)rnd() : (uint32_t)rnd() & ~0x4000000u; param.note = (uintptr_t)note;
        for (int i = 0; i < 4; ++i) param.reg[i] = (int16_t)(2 + rnd() % 6);
        uint32_t a[64], b[64];
        for (int i = 0; i < 64; ++i) a[i] = b[i] = (uint32_t)rnd();
        const uint32_t from = rnd() % 3, stage = rnd() % 4;
        CPU x = start((uintptr_t)&param, (uintptr_t)a, (uintptr_t)&table_at, from), y = x;
        y.rdx = (uintptr_t)b;
        native_on = 0; wr32(x.rsp + 40, stage); oracle_lookup(CALLER_VA)(&x);
        native_on = 1; wr32(y.rsp + 40, stage); oracle_lookup(CALLER_VA)(&y);
        CHECK(x.rax == y.rax && !memcmp(a, b, sizeof a) && same_exit(&x, &y));
        set += (long)x.rax;
    }
    CHECK(set > 10000 && !mat_failed && mat_trials[0] == MAT_TRIALS && mat_trials[1] == MAT_TRIALS);
    const long prints = printed;

    /* Cost: a name that is not there, 300 parameters. Checks added later must not make this a walk of anything else. */
    fill_table(300);
    for (int i = 0; i < 300; ++i) sprintf(table.p[i].name, "Parameter%03d", i);
    double ns[2];
    for (int k = 0; k < 2; ++k) {
        uint32_t out[4];
        clock_t t0 = clock();
        for (int n = 0; n < 60000; ++n) { CPU x = start((uintptr_t)"Parameter299x", (uintptr_t)&table_at, (uintptr_t)out, 0); if (k) native_mat_find(&x); else mat_lifted(MAT_KIND_FIND)(&x); }
        ns[k] = (double)(clock() - t0) / CLOCKS_PER_SEC * 1e9 / 60000;
    }
    printf("find=%ld names=%ld refused=%ld caller=%ld prints=%ld; 300 parameters: lifted %.0f ns, native %.0f ns\n", found, texts, refused, set, prints, ns[0], ns[1]);
    CHECK(ns[1] < ns[0]);
    puts("MATERIAL_OK");
    return 0;
}
