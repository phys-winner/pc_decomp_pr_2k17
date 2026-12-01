/* Continue / load-game jump table at 0x1805C40D8.
 * The cmp/jbe at 0x1805C3D80 enters L_0001805C3E8E, whose `jmp rcx` targets
 * nine slots. Six of them are cases in that switch. Indices 1, 2, and 4/7
 * land in the straight-line body of L_0001805C3BD8 (0x1805C3DE7, 0x1805C3DA7,
 * 0x1805C3D86). The lift never split those addresses into L_ entries, so the
 * generated default calls dispatch_jmp and misses. Each block is that tail.
 * A call that returns to the next tail dispatches there; the last call returns
 * to the real lifted entry at 0x1805C3E4F, which owns the epilogue. */
#include "win64.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MENU_STUB 0xE5EC0018ull

static int menu_stub_armed;
static uint64_t menu_stub_object;
static unsigned menu_stub_calls;

static void menu_stop(const char *reason) {
    fprintf(stderr, "STOP menu jump %s\n", reason);
    fflush(stderr);
    _Exit(73);
}

static void menu_jump_stub(CPU *c) {
    if (!menu_stub_armed) menu_stop("stub disarmed");
    ++menu_stub_calls;
    c->rsp += 8;
    c->rax = menu_stub_object;
}

static void menu_jump_log(uint64_t rip) {
    static unsigned n;
    if (menu_stub_armed || n >= 8) return;
    ++n;
    fprintf(stderr, "PREY_MENU_JUMP rip=0x%" PRIx64 "\n", rip);
}

void (*prey_switch_block(uint64_t target))(CPU *);

#define VCALL(vt, slot, ret) do { \
    uint64_t _ct = rd64((vt) + (uint64_t)(slot)); \
    push64(c, (ret)); \
    dispatch(c, _ct); \
    c->rip = (ret); \
} while (0)

/* Index 1. Starts at the instruction after `call [r10+0x18]`. */
static void block_1805C3DE7(CPU *c) {
    c->rip = 0x1805C3DE7ull;
    menu_jump_log(c->rip);
    SET64(c->rax, rd64((c->rdi)));
    SET64(c->rcx, c->rdi);
    VCALL(c->rax, 0x90, 0x1805C3DF3ull);
    SET32(c->rdx, flags_logicz(c, R32(c->rdx) ^ R32(c->rdx), 4));
    SET64(c->rcx, c->rax);
    SET64(c->r8, rd64((c->rax)));
    VCALL(c->r8, 0xD0, 0x1805C3E02ull);
    SET64(c->rax, rd64((c->rdi)));
    SET64(c->rcx, c->rdi);
    VCALL(c->rax, 0x90, 0x1805C3E0Eull);
    SET64(c->rcx, c->rax);
    SET64(c->rdx, rd64((c->rax)));
    VCALL(c->rdx, 0x1C8, 0x1805C3E1Aull);
    SET32(c->r8, flags_logicz(c, R32(c->r8) | 0xFFFFFFFFu, 4));
    SET32(c->rdx, flags_logicz(c, R32(c->rdx) ^ R32(c->rdx), 4));
    SET64(c->rcx, c->rax);
    SET64(c->r9, rd64((c->rax)));
    VCALL(c->r9, 0x20, 0x1805C3E2Aull);
    SET64(c->rcx, rd64(GVA(0x18224DA60)));
    SET64(c->rax, rd64((c->rcx)));
    VCALL(c->rax, 0x268, 0x1805C3E3Aull);
    SET32(c->r9, flags_logicz(c, R32(c->r9) ^ R32(c->r9), 4));
    SET32(c->r8, flags_logicz(c, R32(c->r8) ^ R32(c->r8), 4));
    SET32(c->rdx, 0x1004u);
    SET64(c->rcx, c->rax);
    SET64(c->r10, rd64((c->rax)));
    VCALL(c->r10, 0x18, 0x1805C3E4Full);
    dispatch(c, 0x1805C3E4Full);
}

/* Index 2. Falls into index 1 after its trailing virtual call returns. */
static void block_1805C3DA7(CPU *c) {
    c->rip = 0x1805C3DA7ull;
    menu_jump_log(c->rip);
    SET64(c->rdx, c->rbp);
    SET64(c->rcx, GVA(0x181CF4D28));
    push64(c, 0x1805C3DB6ull);
    dispatch(c, 0x1802B17F0ull);
    c->rip = 0x1805C3DB6ull;
    SET64(c->rax, rd64((c->rdi)));
    SET64(c->rcx, c->rdi);
    VCALL(c->rax, 0x188, 0x1805C3DC2ull);
    SET64(c->rcx, rd64(GVA(0x18224DA60)));
    SET64(c->rax, rd64((c->rcx)));
    VCALL(c->rax, 0x268, 0x1805C3DD2ull);
    SET32(c->r9, flags_logicz(c, R32(c->r9) ^ R32(c->r9), 4));
    SET32(c->r8, flags_logicz(c, R32(c->r8) ^ R32(c->r8), 4));
    SET32(c->rdx, 0x1004u);
    SET64(c->rcx, c->rax);
    SET64(c->r10, rd64((c->rax)));
    VCALL(c->r10, 0x18, 0x1805C3DE7ull);
    dispatch(c, 0x1805C3DE7ull);
}

/* Indices 4 and 7. Falls into index 2. */
static void block_1805C3D86(CPU *c) {
    c->rip = 0x1805C3D86ull;
    menu_jump_log(c->rip);
    SET64(c->rcx, rd64(GVA(0x18224DA38)));
    SET32(c->r8, flags_logicz(c, R32(c->r8) ^ R32(c->r8), 4));
    SET32(c->rdx, flags_logicz(c, R32(c->rdx) ^ R32(c->rdx), 4));
    SET64(c->rax, rd64((c->rcx)));
    VCALL(c->rax, 0xF8, 0x1805C3D9Bull);
    SET64(c->rcx, GVA(0x181CF4CF0));
    push64(c, 0x1805C3DA7ull);
    dispatch(c, 0x1802B17F0ull);
    c->rip = 0x1805C3DA7ull;
    dispatch(c, 0x1805C3DA7ull);
}

/* `call rax` at 0x181376C1E. The pointer is the address of a two-byte
 * function the lift left after int3 padding inside L_000181631B00:
 * mov byte [rcx+0xa1], 1; ret. The caller continues at 0x181376C20. */
static void block_181631B20(CPU *c) {
    static unsigned n;
    c->rip = 0x181631B20ull;
    if (n < 4) {
        ++n;
        fprintf(stderr, "PREY_FLAG_SET rip=0x181631b20 rcx=0x%" PRIx64 "\n", c->rcx);
    }
    wr8(c->rcx + 0xA1ull, 1u);
    c->rsp += 8;
}

void (*prey_menu_jump_block(uint64_t target))(CPU *) {
    switch (target) {
    case 0x1805C3DE7ull: return block_1805C3DE7;
    case 0x1805C3DA7ull: return block_1805C3DA7;
    case 0x1805C3D86ull: return block_1805C3D86;
    case 0x181631B20ull: return block_181631B20;
    case MENU_STUB: return menu_jump_stub;
    default: return NULL;
    }
}

/* Drive dispatch_jmp, the generated `jmp rcx` default, through the real
 * epilogue at 0x1805C3E79. Virtual targets and the log object are the stub,
 * which is armed only for this call. */
static int menu_jump_run(uint64_t target, uint64_t object, unsigned want_calls) {
    CPU cpu;
    uint64_t frame[256];
    uint64_t rsp0;
    const uint64_t saved_r14 = 0x14ull;
    const uint64_t saved_rdi = 0xD1ull;
    const uint64_t saved_rsi = 0x51ull;
    const uint64_t saved_rbp = 0xB9ull;
    const uint64_t saved_rbx = 0xBBull;
    const uint64_t saved_ret = 0xA11CEull;
    const uint64_t saved_r12 = 0x12ull;
    const uint64_t saved_r15 = 0x15ull;
    int ok;
    menu_stub_object = object;
    memset(&cpu, 0, sizeof cpu);
    memset(frame, 0, sizeof frame);
    cpu.rsp = (uint64_t)(uintptr_t)&frame[64];
    rsp0 = cpu.rsp;
    wr64(rsp0 + 0x60ull, saved_r14);
    wr64(rsp0 + 0x68ull, saved_rdi);
    wr64(rsp0 + 0x70ull, saved_rsi);
    wr64(rsp0 + 0x78ull, saved_rbp);
    wr64(rsp0 + 0x80ull, saved_rbx);
    wr64(rsp0 + 0x88ull, saved_ret);
    wr64(rsp0 + 0x98ull, saved_r12);
    wr64(rsp0 + 0xA0ull, saved_r15);
    cpu.rdi = menu_stub_object;
    cpu.rsi = 0x11ull;
    cpu.rbp = 0x5050ull;
    cpu.r15 = 0x99ull;
    cpu.rax = 1;
    cpu.rcx = target;
    cpu.rdx = GVA(0x180000000);
    menu_stub_calls = 0;
    menu_stub_armed = 1;
    dispatch_jmp(&cpu, target);
    menu_stub_armed = 0;
    ok = menu_stub_calls == want_calls
        && (cpu.rax & 0xFFFFFFFFu) == 0x11u
        && cpu.r14 == saved_r14 && cpu.rdi == saved_rdi && cpu.rsi == saved_rsi
        && cpu.rbp == saved_rbp && cpu.rbx == saved_rbx
        && cpu.r12 == saved_r12 && cpu.r15 == saved_r15
        && cpu.rsp == rsp0 + 0x90ull
        && rd64(rsp0 + 0x88ull) == saved_ret;
    if (!ok) {
        fprintf(stderr,
                "MENU_JUMP fail target=0x%" PRIx64 " calls=%u want=%u rax=0x%" PRIx64
                " rsp_delta=0x%" PRIx64 " r14=0x%" PRIx64 " rdi=0x%" PRIx64
                " rsi=0x%" PRIx64 " rbp=0x%" PRIx64 " rbx=0x%" PRIx64
                " r12=0x%" PRIx64 " r15=0x%" PRIx64 "\n",
                target, menu_stub_calls, want_calls, cpu.rax, cpu.rsp - rsp0,
                cpu.r14, cpu.rdi, cpu.rsi, cpu.rbp, cpu.rbx, cpu.r12, cpu.r15);
    }
    return ok;
}

void prey_menu_jump_self_test(void) {
    static const uint64_t live[] = {
        0x1805C3BD8ull, 0x1805C3E4Full, 0x1805C3E79ull, 0x1805C3E8Cull, 0x1805C3E8Eull,
        0x1805C3EA3ull, 0x1805C3F34ull, 0x1805C3FF3ull, 0x1805C3F81ull, 0x1805C4065ull,
        0x1802B17F0ull
    };
    static const uint64_t holes[3] = { 0x1805C3DE7ull, 0x1805C3DA7ull, 0x1805C3D86ull };
    static const unsigned want_calls[3] = { 9u, 13u, 15u };
    static const unsigned char want_bytes[3][3] = {
        { 0x48, 0x8B, 0x07 },
        { 0x48, 0x8B, 0xD5 },
        { 0x48, 0x8B, 0x0D }
    };
    static const unsigned table_index[3] = { 1u, 2u, 4u };
    uint64_t base = GVA(0x180000000);
    uint64_t saved38 = rd64(GVA(0x18224DA38));
    uint64_t saved60 = rd64(GVA(0x18224DA60));
    uint64_t object;
    static uint64_t vt[80];
    static uint64_t object_word;
    int shadow = 0;
    int ran = 1;
    unsigned i;
    for (i = 0; i < sizeof live / sizeof live[0]; ++i)
        if (prey_switch_block(live[i])) {
            fprintf(stderr, "MENU_JUMP shadow live=0x%" PRIx64 "\n", live[i]);
            shadow = 1;
        }
    for (i = 0; i < 3; ++i) {
        const unsigned char *code = (const unsigned char *)(uintptr_t)holes[i];
        uint32_t rel = rd32(base + 0x5C40D8ull + (uint64_t)table_index[i] * 4u);
        uint64_t dest = base + (uint64_t)(int32_t)rel;
        uint32_t rel7 = rd32(base + 0x5C40D8ull + 7u * 4u);
        if (prey_switch_block(holes[i]) != prey_menu_jump_block(holes[i]) || !prey_switch_block(holes[i]))
            shadow = 1;
        if (dest != holes[i] || code[0] != want_bytes[i][0] || code[1] != want_bytes[i][1]
            || code[2] != want_bytes[i][2]) {
            fprintf(stderr, "MENU_JUMP table i=%u dest=0x%" PRIx64 " bytes=%02x %02x %02x\n",
                    table_index[i], dest, code[0], code[1], code[2]);
            shadow = 1;
        }
        if (i == 2 && base + (uint64_t)(int32_t)rel7 != holes[2]) shadow = 1;
    }
    if (prey_switch_block(MENU_STUB) != menu_jump_stub) shadow = 1;
    for (i = 0; i < 80; ++i) vt[i] = MENU_STUB;
    object_word = (uint64_t)(uintptr_t)vt;
    object = (uint64_t)(uintptr_t)&object_word;
    wr64(GVA(0x18224DA38), object);
    wr64(GVA(0x18224DA60), object);
    for (i = 0; i < 3; ++i)
        if (!menu_jump_run(holes[i], object, want_calls[i])) ran = 0;
    menu_stub_armed = 0;
    wr64(GVA(0x18224DA38), saved38);
    wr64(GVA(0x18224DA60), saved60);
    if (shadow || !ran) menu_stop(shadow ? "shadow" : "run");
    fprintf(stderr, "PREY_MENU_JUMP_SELF_TEST de7=1 da7=1 d86=1 shadow=0 passed\n");
    {
        uint8_t obj[0xC0];
        CPU cpu;
        uint64_t stack[8];
        uint64_t rsp0;
        const unsigned char *code = (const unsigned char *)(uintptr_t)0x181631B20ull;
        int ok;
        if (prey_switch_block(0x181631B00ull) || prey_switch_block(0x181631B30ull)
            || prey_switch_block(0x181631B20ull) != block_181631B20
            || code[0] != 0xC6 || code[1] != 0x81 || code[2] != 0xA1 || code[7] != 0xC3) {
            fprintf(stderr, "FLAG_SET shadow b=%02x %02x %02x %02x\n", code[0], code[1], code[2], code[7]);
            menu_stop("flag shadow");
        }
        memset(obj, 0, sizeof obj);
        memset(&cpu, 0, sizeof cpu);
        memset(stack, 0, sizeof stack);
        cpu.rsp = (uint64_t)(uintptr_t)&stack[2];
        rsp0 = cpu.rsp;
        wr64(cpu.rsp, 0x181376C20ull);
        cpu.rcx = (uint64_t)(uintptr_t)obj;
        dispatch(&cpu, 0x181631B20ull);
        ok = obj[0xA1] == 1 && cpu.rsp == rsp0 + 8ull && rd64(rsp0) == 0x181376C20ull
            && cpu.rcx == (uint64_t)(uintptr_t)obj;
        if (!ok) {
            fprintf(stderr, "FLAG_SET fail byte=%u rsp_delta=0x%" PRIx64 " ret=0x%" PRIx64 "\n",
                    obj[0xA1], cpu.rsp - rsp0, rd64(rsp0));
            menu_stop("flag");
        }
        fprintf(stderr, "PREY_FLAG_SET_SELF_TEST byte=1 ret=1 shadow=0 passed\n");
    }
}
