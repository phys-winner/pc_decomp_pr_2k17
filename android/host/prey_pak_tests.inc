#include <zlib.h>


static int test_pak_twofish(void) {
    static const uint8_t kat[16] = {0x9f,0x58,0x9f,0x5c,0xf6,0x12,0x2c,0x32,
                                     0xb6,0xbf,0xec,0x2f,0x2a,0xe8,0xc3,0x5a};
    unsigned failed = 0;
    uint8_t key[32] = {0}, schedule[4256], io[64], initial[64], expected[64];
    uint64_t stack[1024] = {0}, sp = (uintptr_t)&stack[1001];
    for (unsigned i = 0; i < 64; ++i) {
        CPU cpu = {0};
        if (i < 4) {
            cpu.rcx = (uintptr_t)key; cpu.rdx = 16 + (i % 3) * 8;
            cpu.r9 = (uintptr_t)schedule; cpu.rsp = sp;
            (prey_edition()->originals.twofish_schedule)(&cpu);
            if (cpu.rax) { ++failed; break; }
        } else for (unsigned j = 0; j < sizeof schedule; ++j) schedule[j] = test_next();
        for (unsigned j = 0; j < sizeof io; ++j) initial[j] = i ? test_next() : 0;
        for (unsigned j = 0; j < sizeof key; ++j) key[j] = test_next();
        test_regs(&cpu);
        cpu.rcx = (uintptr_t)(io + 11);
        cpu.rdx = (uintptr_t)(io + (i % 3 == 0 ? 11 : i % 3 == 1 ? 15 : 32));
        cpu.rsp = sp; cpu.r8 = (uintptr_t)schedule;
        CPU a = cpu, b = cpu;
        memcpy(io, initial, sizeof io);
        (prey_edition()->originals.twofish_block)(&a);
        memcpy(expected, io, sizeof io);
        memcpy(io, initial, sizeof io);
        native_181B68450(&b);
        if (memcmp(io, expected, sizeof io) || memcmp(&a, &b, sizeof a) ||
            (!i && memcmp(io + 11, kat, 16))) ++failed;
    }
    fprintf(stderr, "PREY_NATIVE_SELF_TEST kernel=0x181B68450 cases=64 failed=%u %s\n", failed, failed ? "FAILED" : "PASS");
    return !failed;
}

/* Drive the original outer inflate with Android zlib's real raw streams. At each
 * fast call replay the same input, tables, circular history and output address.
 * Resume the outer machine with the lifted result even on a disagreement. */
enum { PAK_OUT = 768, PAK_STATE = 0x1bc0, PAK_STREAM = 0x58 };
typedef struct { unsigned calls, failed; } PakTest;
static _Thread_local PakTest *pak_test_active;

static void pak_test_compare(CPU *c) {
    uint8_t zsave[PAK_STREAM], ssave[PAK_STATE], osave[PAK_OUT];
    uint8_t zref[PAK_STREAM], sref[PAK_STATE], oref[PAK_OUT];
    void *z = (void *)(uintptr_t)c->rcx;
    void *s = (void *)(uintptr_t)rd64(c->rcx + 40);
    void *o = (void *)(uintptr_t)rd64(c->rcx + 16);
    size_t n = rd32(c->rcx + 24);
    CPU b = *c;
    if (n > sizeof osave) { ++pak_test_active->failed; (prey_edition()->originals.inflate_fast)(c); return; }
    memcpy(zsave,z,sizeof zsave); memcpy(ssave,s,sizeof ssave); memcpy(osave,o,n);
    (prey_edition()->originals.inflate_fast)(c);
    memcpy(zref,z,sizeof zref); memcpy(sref,s,sizeof sref); memcpy(oref,o,n);
    memcpy(z,zsave,sizeof zsave); memcpy(s,ssave,sizeof ssave); memcpy(o,osave,n);
    native_180E68A40(&b);
    /* r10 is reloaded by the caller immediately after the fast loop. */
    b.r10 = c->r10;
    if (memcmp(z,zref,sizeof zref) || memcmp(s,sref,sizeof sref) || memcmp(o,oref,n) || memcmp(c,&b,sizeof b))
        ++pak_test_active->failed;
    memcpy(z,zref,sizeof zref); memcpy(s,sref,sizeof sref); memcpy(o,oref,n);
    ++pak_test_active->calls;
}

static int test_pak_stream(unsigned kind, PakTest *test) {
    enum { N = 45056, CAP = N + 128 };
    uint8_t plain[N], compressed[CAP], state[PAK_STATE] = {0}, stream[PAK_STREAM] = {0};
    uint8_t window[32768], chunk[PAK_OUT];
    uint64_t stack[1024] = {0}, sp = (uintptr_t)&stack[1001];
    uint64_t z = (uintptr_t)stream, s = (uintptr_t)state;
    for (unsigned i = 0; i < N; ++i)
        plain[i] = (i < 600 || i % 1201 < 40) ? test_next() : plain[i - 591];
    z_stream enc = {0};
    if (deflateInit2(&enc, kind == 0 ? 0 : 6, Z_DEFLATED, -15, 8,
                     kind == 1 ? Z_FIXED : Z_DEFAULT_STRATEGY) != Z_OK) return 0;
    enc.next_in = plain; enc.avail_in = N; enc.next_out = compressed; enc.avail_out = CAP;
    int done = deflate(&enc, Z_FINISH);
    unsigned size = enc.total_out;
    deflateEnd(&enc);
    if (done != Z_STREAM_END) return 0;
    if (kind == 3) size -= 7;
    if (kind == 4) {
        /* Final fixed block beginning with length 3 / distance 1, before any output. */
        memset(compressed, 0, 16); compressed[0] = 3; compressed[1] = 2; size = 16;
    }
    CPU cpu = {0};
    wr64(z + 40, s); wr32(s + 28, 15); wr64(s + 48, (uintptr_t)window);
    cpu.rcx = z; cpu.rsp = sp; (prey_edition()->originals.inflate_reset)(&cpu);
    unsigned sent = 0, produced = 0, calls = test->calls;
    pak_test_active = test;
    int ok = 0;
    for (unsigned i = 0; i < 2048; ++i) {
        if (!rd32(z + 8) && sent < size) {
            unsigned n = 16 + test_next() % 320;
            if (n > size - sent) n = size - sent;
            wr64(z, (uintptr_t)(compressed + sent)); wr32(z + 8, n); sent += n;
        }
        unsigned room = 258 + test_next() % (PAK_OUT - 257);
        memset(chunk, 0xa5, sizeof chunk);
        wr64(z + 16, (uintptr_t)chunk); wr32(z + 24, room);
        cpu.rsp = sp; cpu.rcx = z; cpu.rdx = 0;
        (prey_edition()->originals.inflate)(&cpu);
        unsigned n = room - rd32(z + 24);
        if (n > N - produced || memcmp(chunk, plain + produced, n)) break;
        produced += n;
        if (kind == 4 && (int32_t)cpu.rax == Z_DATA_ERROR) { ok = 1; break; }
        if (kind == 3 && sent == size && !rd32(z + 8) && !n) { ok = 1; break; }
        if (cpu.rax) { ok = cpu.rax == Z_STREAM_END && kind < 3 && produced == N; break; }
    }
    pak_test_active = NULL;
    return ok && (kind == 0 || test->calls > calls);
}

static int test_pak_inflate(void) {
    PakTest t = {0};
    for (unsigned kind = 0; kind < 5; ++kind) {
        unsigned prev = t.calls;
        if (!test_pak_stream(kind, &t)) ++t.failed;
        fprintf(stderr, "PREY_NATIVE_INFLATE_CASE kind=%u calls=%u cumulative_failed=%u\n", kind, t.calls-prev, t.failed);
    }
    fprintf(stderr, "PREY_NATIVE_SELF_TEST kernel=0x180E68A40 streams=5 calls=%u failed=%u %s\n",
            t.calls, t.failed, t.failed ? "FAILED" : "PASS");
    return !t.failed;
}
