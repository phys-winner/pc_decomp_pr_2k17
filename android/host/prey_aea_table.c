/* Jump table at 0x180AEA6B8. Index 0 lands in L_000180AEA1C0. Indices 1..19
 * were bytes after `ret` in L_000180AEA2E1, so -O2 deleted them. The load of
 * a campaign save takes index 1 (`%s:%d`). w+ is unrelated and stays rejected. */
#include "win64.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned aea_logs;

static void aea_log(CPU *c, uint64_t rip) {
    if (aea_logs >= 8) return;
    ++aea_logs;
    fprintf(stderr, "PREY_AEA rip=0x%" PRIx64 " rdx=0x%" PRIx64 " r9=0x%" PRIx64 "\n", rip, c->rdx, c->r9);
}

static void block_180AEA2F9(CPU *c) {
    c->rip = 0x180AEA2F9ull;
    aea_log(c, c->rip);
    SET32(c->rax, (rd16((c->r9))));
    SET64(c->rcx, (c->rsp + 0x40ull));
    SET64(c->r14, rd64((c->r8)));
    SET32(c->rdx, 0x80u);
    SET64(c->r9, rd64(GVA(0x18225E090)));
    SET64(c->r8, GVA(0x181CF1720));
    wr32((c->rsp + 0x20ull), (uint32_t)(R32(c->rax)));
    push64(c, 0x180AEA321ull); dispatch(c, 0x180139550ull); c->rip = 0x180AEA321ull;
    SET32(c->rcx, flags_logicz(c, R32(c->rcx) ^ R32(c->rcx), 4));
    wr8((c->rbp + (int64_t)(-8)), (uint8_t)(0x0u));
    SET64(c->rdi, flags_logicz(c, c->rdi | 0xFFFFFFFFFFFFFFFFull, 8));
    wr64((c->rbp + (int64_t)(-32)), (uint64_t)(c->rcx));
    SET64(c->rdx, (c->rbp + (int64_t)(-8)));
    wr64((c->rbp + (int64_t)(-24)), (uint64_t)(0x7Full));
    SET64(c->rbx, c->rdi);
    wr64((c->rbp + (int64_t)(-16)), (uint64_t)(c->rdx));
    SET64(c->rax, (c->rsp + 0x40ull));
aea347:
    c->rip = 0x180AEA347ull;
    SET64(c->rbx, flags_incs(c, c->rbx, 8));
    flags_sub(c, rd8((c->rax + c->rbx*1)), R8L(c->rcx), 1);
    if (!c->zf) goto aea347;
    flags_logicz(c, c->rbx & c->rbx, 8);
    if (c->zf) goto aea3ae;
    SET64(c->rsi, (c->rbx + 0x1ull));
    SET64(c->rax, (c->rbp + (int64_t)(-8)));
    flags_sub(c, c->rsi, 0x80ull, 8);
    if ((c->cf || c->zf)) goto aea381;
    SET32(c->r8, flags_logicz(c, R32(c->r8) ^ R32(c->r8), 4));
    SET64(c->rcx, c->rsi);
    SET32(c->rdx, (c->r8 + 0x9ull));
    push64(c, 0x180AEA374ull); dispatch(c, 0x1800A8B30ull); c->rip = 0x180AEA374ull;
    wr64(GVA(0x18247AF60), (uint64_t)(flags_add(c, rd64(GVA(0x18247AF60)), c->rsi, 8)));
    wr64((c->rbp + (int64_t)(-24)), (uint64_t)(c->rbx));
    goto aea389;
aea381:
    c->rip = 0x180AEA381ull;
    wr64((c->rbp + (int64_t)(-24)), (uint64_t)(0x7Full));
aea389:
    c->rip = 0x180AEA389ull;
    wr64((c->rbp + (int64_t)(-16)), (uint64_t)(c->rax));
    SET64(c->rdx, (c->rsp + 0x40ull));
    wr64((c->rbp + (int64_t)(-32)), (uint64_t)(c->rbx));
    SET64(c->r8, c->rbx);
    wr8((c->rax + c->rbx*1), (uint8_t)(0x0u));
    SET64(c->rcx, rd64((c->rbp + (int64_t)(-16))));
    push64(c, 0x180AEA3A6ull); dispatch(c, 0x181B9AE56ull); c->rip = 0x180AEA3A6ull;
    SET64(c->rdx, rd64((c->rbp + (int64_t)(-16))));
    SET64(c->rcx, rd64((c->rbp + (int64_t)(-32))));
aea3ae:
    c->rip = 0x180AEA3AEull;
    SET64(c->r8, c->rcx);
    SET64(c->rcx, rd64((c->r14)));
    push64(c, 0x180AEA3B9ull); dispatch(c, 0x180AED740ull); c->rip = 0x180AEA3B9ull;
    SET64(c->rcx, rd64((c->rbp + (int64_t)(-16))));
    SET64(c->rax, (c->rbp + (int64_t)(-8)));
    flags_sub(c, c->rcx, c->rax, 8);
    if (c->zf) { dispatch(c, 0x180AEA2E1ull); return; }
    SET64(c->rdi, flags_sub(c, c->rdi, rd64((c->rbp + (int64_t)(-24))), 8));
    dispatch(c, 0x180AEA2D5ull);
}

static void block_180AEA3D3(CPU *c) {
    c->rip = 0x180AEA3D3ull;
    aea_log(c, c->rip);
    SET64(c->rax, rd64((c->r9)));
    SET32(c->r8, (R8L(c->rax)));
    SET64(c->rcx, c->rax);
    SET64(c->rcx, op_shr(c, c->rcx, 0x20u, 8));
    SET32(c->r10, (R16(c->rcx)));
    SET32(c->rcx, R32(c->rax));
    SET32(c->rcx, op_shr(c, R32(c->rcx), 0x8u, 4));
    SET32(c->rdx, (R8L(c->rcx)));
    SET32(c->rcx, R32(c->rax));
    SET32(c->rcx, op_shr(c, R32(c->rcx), 0x10u, 4));
    SET32(c->r9, (R8L(c->rcx)));
    SET64(c->rcx, rd64((c->rbx)));
    wr32((c->rsp + 0x30ull), (uint32_t)(R32(c->r10)));
    wr32((c->rsp + 0x28ull), (uint32_t)(R32(c->r8)));
    SET32(c->rax, op_shr(c, R32(c->rax), 0x18u, 4));
    SET64(c->rcx, rd64((c->rcx)));
    SET32(c->r8, R32(c->rax));
    wr32((c->rsp + 0x20ull), (uint32_t)(R32(c->rdx)));
    SET64(c->rdx, GVA(0x181D7CD08));
    push64(c, 0x180AEA41Cull); dispatch(c, 0x18035DE20ull); c->rip = 0x180AEA41Cull;
    dispatch(c, 0x180AEA2E1ull);
}

static void block_180AEA421(CPU *c) {
    c->rip = 0x180AEA421ull;
    aea_log(c, c->rip);
    SET64(c->rcx, rd64((c->r8)));
    SET64(c->rdx, GVA(0x181CF3850));
    SET64(c->r8, rd64((c->r9)));
    SET64(c->rcx, rd64((c->rcx)));
    push64(c, 0x180AEA436ull); dispatch(c, 0x18035DE20ull); c->rip = 0x180AEA436ull;
    dispatch(c, 0x180AEA2E1ull);
}

static void aea_report(CPU *c, uint64_t rip, uint64_t ret) {
    c->rip = rip;
    aea_log(c, rip);
    SET32(c->rax, (rd8((c->rbp + 0xC8ull))));
    SET32(c->r9, flags_logicz(c, R32(c->r9) ^ R32(c->r9), 4));
    wr32((c->rsp + 0x28ull), (uint32_t)(0x1u));
    SET64(c->r8, c->rdi);
    SET64(c->rdx, c->rbx);
    wr8((c->rsp + 0x20ull), (uint8_t)(R8L(c->rax)));
    SET32(c->rcx, R32(c->rsi));
    push64(c, ret);
    dispatch(c, 0x180AF60B0ull);
    fprintf(stderr, "PREY_AEA_INT3 rip=0x%" PRIx64 "\n", rip);
}

static void block_180AEA43B(CPU *c) { aea_report(c, 0x180AEA43Bull, 0x180AEA45Eull); }
static void block_180AEA45F(CPU *c) { aea_report(c, 0x180AEA45Full, 0x180AEA482ull); }
static void block_180AEA483(CPU *c) { aea_report(c, 0x180AEA483ull, 0x180AEA4A6ull); }
static void block_180AEA4A7(CPU *c) { aea_report(c, 0x180AEA4A7ull, 0x180AEA4CAull); }
static void block_180AEA4CB(CPU *c) { aea_report(c, 0x180AEA4CBull, 0x180AEA4EEull); }
static void block_180AEA4EF(CPU *c) { aea_report(c, 0x180AEA4EFull, 0x180AEA512ull); }
static void block_180AEA513(CPU *c) { aea_report(c, 0x180AEA513ull, 0x180AEA536ull); }
static void block_180AEA537(CPU *c) { aea_report(c, 0x180AEA537ull, 0x180AEA55Aull); }
static void block_180AEA55B(CPU *c) { aea_report(c, 0x180AEA55Bull, 0x180AEA57Eull); }
static void block_180AEA57F(CPU *c) { aea_report(c, 0x180AEA57Full, 0x180AEA5A2ull); }
static void block_180AEA5A3(CPU *c) { aea_report(c, 0x180AEA5A3ull, 0x180AEA5C6ull); }
static void block_180AEA5C7(CPU *c) { aea_report(c, 0x180AEA5C7ull, 0x180AEA5EAull); }
static void block_180AEA5EB(CPU *c) { aea_report(c, 0x180AEA5EBull, 0x180AEA60Eull); }
static void block_180AEA60F(CPU *c) { aea_report(c, 0x180AEA60Full, 0x180AEA632ull); }
static void block_180AEA633(CPU *c) { aea_report(c, 0x180AEA633ull, 0x180AEA656ull); }
static void block_180AEA657(CPU *c) { aea_report(c, 0x180AEA657ull, 0x180AEA67Aull); }

/* Second copy of the same formatter. Frame uses rsp+0x50/0x68 and rbp-0x10.
 * The epilogue at 0x180AEA82A is a real function and must stay unshadowed. */
static void block_180AEA842(CPU *c) {
    c->rip = 0x180AEA842ull;
    aea_log(c, c->rip);
    SET32(c->rax, (rd16((c->r9))));
    SET64(c->rcx, (c->rbp + (int64_t)(-16)));
    SET64(c->r14, rd64((c->r8)));
    SET32(c->rdx, 0x80u);
    SET64(c->r9, rd64(GVA(0x18225E090)));
    SET64(c->r8, GVA(0x181CF1720));
    wr32((c->rsp + 0x20ull), (uint32_t)(R32(c->rax)));
    push64(c, 0x180AEA869ull); dispatch(c, 0x180139550ull); c->rip = 0x180AEA869ull;
    SET32(c->rcx, flags_logicz(c, R32(c->rcx) ^ R32(c->rcx), 4));
    wr8((c->rsp + 0x68ull), (uint8_t)(0x0u));
    SET64(c->rdi, flags_logicz(c, c->rdi | 0xFFFFFFFFFFFFFFFFull, 8));
    wr64((c->rsp + 0x50ull), (uint64_t)(c->rcx));
    SET64(c->rdx, (c->rsp + 0x68ull));
    wr64((c->rsp + 0x58ull), (uint64_t)(0x7Full));
    SET64(c->rbx, c->rdi);
    wr64((c->rsp + 0x60ull), (uint64_t)(c->rdx));
    SET64(c->rax, (c->rbp + (int64_t)(-16)));
aea893:
    c->rip = 0x180AEA893ull;
    SET64(c->rbx, flags_incs(c, c->rbx, 8));
    flags_sub(c, rd8((c->rax + c->rbx*1)), R8L(c->rcx), 1);
    if (!c->zf) goto aea893;
    c->rip = 0x180AEA89Bull;
    flags_logicz(c, c->rbx & c->rbx, 8);
    if (c->zf) goto aea901;
    SET64(c->rsi, (c->rbx + 0x1ull));
    SET64(c->rax, (c->rsp + 0x68ull));
    flags_sub(c, c->rsi, 0x80ull, 8);
    if ((c->cf || c->zf)) goto aea8cf;
    SET32(c->r8, flags_logicz(c, R32(c->r8) ^ R32(c->r8), 4));
    SET64(c->rcx, c->rsi);
    SET32(c->rdx, (c->r8 + 0x9ull));
    push64(c, 0x180AEA8C1ull); dispatch(c, 0x1800A8B30ull); c->rip = 0x180AEA8C1ull;
    wr64(GVA(0x18247AF60), (uint64_t)(flags_add(c, rd64(GVA(0x18247AF60)), c->rsi, 8)));
    wr64((c->rsp + 0x58ull), (uint64_t)(c->rbx));
    goto aea8d8;
aea8cf:
    c->rip = 0x180AEA8CFull;
    wr64((c->rsp + 0x58ull), (uint64_t)(0x7Full));
aea8d8:
    c->rip = 0x180AEA8D8ull;
    wr64((c->rsp + 0x60ull), (uint64_t)(c->rax));
    SET64(c->rdx, (c->rbp + (int64_t)(-16)));
    wr64((c->rsp + 0x50ull), (uint64_t)(c->rbx));
    SET64(c->r8, c->rbx);
    wr8((c->rax + c->rbx*1), (uint8_t)(0x0u));
    SET64(c->rcx, rd64((c->rsp + 0x60ull)));
    push64(c, 0x180AEA8F7ull); dispatch(c, 0x181B9AE56ull); c->rip = 0x180AEA8F7ull;
    SET64(c->rdx, rd64((c->rsp + 0x60ull)));
    SET64(c->rcx, rd64((c->rsp + 0x50ull)));
aea901:
    c->rip = 0x180AEA901ull;
    SET64(c->r8, c->rcx);
    SET64(c->rcx, rd64((c->r14)));
    push64(c, 0x180AEA90Cull); dispatch(c, 0x180AED740ull); c->rip = 0x180AEA90Cull;
    SET64(c->rcx, rd64((c->rsp + 0x60ull)));
    SET64(c->rax, (c->rsp + 0x68ull));
    flags_sub(c, c->rcx, c->rax, 8);
    if (!c->zf) {
        SET64(c->rdi, flags_sub(c, c->rdi, rd64((c->rsp + 0x58ull)), 8));
        wr64(GVA(0x18247AF60), (uint64_t)(flags_add(c, rd64(GVA(0x18247AF60)), c->rdi, 8)));
        push64(c, 0x180AEA92Cull); dispatch(c, 0x1800A8B20ull); c->rip = 0x180AEA92Cull;
    }
    c->rip = 0x180AEA92Cull;
    wr8((c->r14 + 0x8ull), (uint8_t)(0x1u));
    dispatch(c, 0x180AEA82Aull);
}

void (*prey_aea_block(uint64_t target))(CPU *) {
    switch (target) {
    case 0x180AEA2F9ull: return block_180AEA2F9;
    case 0x180AEA842ull: return block_180AEA842;
    case 0x180AEA3D3ull: return block_180AEA3D3;
    case 0x180AEA421ull: return block_180AEA421;
    case 0x180AEA43Bull: return block_180AEA43B;
    case 0x180AEA45Full: return block_180AEA45F;
    case 0x180AEA483ull: return block_180AEA483;
    case 0x180AEA4A7ull: return block_180AEA4A7;
    case 0x180AEA4CBull: return block_180AEA4CB;
    case 0x180AEA4EFull: return block_180AEA4EF;
    case 0x180AEA513ull: return block_180AEA513;
    case 0x180AEA537ull: return block_180AEA537;
    case 0x180AEA55Bull: return block_180AEA55B;
    case 0x180AEA57Full: return block_180AEA57F;
    case 0x180AEA5A3ull: return block_180AEA5A3;
    case 0x180AEA5C7ull: return block_180AEA5C7;
    case 0x180AEA5EBull: return block_180AEA5EB;
    case 0x180AEA60Full: return block_180AEA60F;
    case 0x180AEA633ull: return block_180AEA633;
    case 0x180AEA657ull: return block_180AEA657;
    default: return NULL;
    }
}

void (*prey_switch_block(uint64_t target))(CPU *);

static void aea_stop(const char *reason) {
    fprintf(stderr, "STOP aea self-test %s\n", reason);
    fflush(stderr);
    _Exit(73);
}

void prey_aea_self_test(void) {
    const uint32_t *table = (const uint32_t *)(uintptr_t)0x180AEA6B8ull;
    static const uint32_t rel[20] = {
        0xaea204u, 0xaea2f9u, 0xaea3d3u, 0xaea421u, 0xaea43bu, 0xaea45fu, 0xaea483u, 0xaea4a7u,
        0xaea4cbu, 0xaea4efu, 0xaea513u, 0xaea537u, 0xaea55bu, 0xaea57fu, 0xaea5a3u, 0xaea5c7u,
        0xaea5ebu, 0xaea60fu, 0xaea633u, 0xaea657u
    };
    int i;
    const uint32_t *table2 = (const uint32_t *)(uintptr_t)0x180AEAC5Cull;
    int shadow = prey_switch_block(0x180AEA204ull) || prey_switch_block(0x180AEA1C0ull)
        || prey_switch_block(0x180AEA2E1ull) || prey_switch_block(0x180AEA2D5ull)
        || prey_switch_block(0x180AEA67Bull) || prey_switch_block(0x180AEA82Aull)
        || prey_switch_block(0x180AEA757ull) || prey_switch_block(0x180AEA710ull);
    if (shadow || !prey_aea_block(0x180AEA2F9ull) || !prey_aea_block(0x180AEA842ull)
        || prey_aea_block(0x180AEA204ull) || prey_aea_block(0x180AEA757ull)) aea_stop("shadow");
    if (table2[1] != 0xaea842u) aea_stop("table2");
    for (i = 0; i < 20; ++i) {
        uint64_t va = 0x180000000ull + rel[i];
        int hosted = prey_aea_block(va) != NULL;
        if (table[i] != rel[i]) aea_stop("table");
        if (i == 0 && hosted) aea_stop("index0");
        if (i != 0 && !hosted) aea_stop("missing");
    }
    fprintf(stderr, "PREY_AEA_SELF_TEST index1=1 holes=19 sibling=1 shadow=0 passed\n");
}
