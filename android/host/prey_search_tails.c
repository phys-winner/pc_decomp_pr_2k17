/* Binary search at 0x18041490C..0x180414A90 was split into live entries that
 * tail-call each other. Each hop still allocates dispatch's frame, so a long
 * node walk overflows the thread stack. One body turns those edges into
 * gotos. The call at 0x181B9AE44 stays a real dispatch. 0x180414860,
 * 0x180414AA0, and 0x180414ACE stay on their lifted functions. */
#include "win64.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int search_log;
static unsigned search_hops;

static void search_edge(void) {
    if (++search_hops <= 0x400000u) return;
    fprintf(stderr, "STOP search tail hops=%u\n", search_hops);
    fflush(stderr);
    _Exit(73);
}

void prey_search_tail(CPU *c) {
    static unsigned n;
    if (search_log && n < 8) {
        ++n;
        fprintf(stderr, "PREY_SEARCH_TAIL rip=0x%" PRIx64 " rcx=0x%" PRIx64 " r8=0x%" PRIx64 "\n",
                c->rip, c->rcx, c->r8);
    }
    switch (c->rip) {
    case 0x18041490Cull: goto L_00018041490C;
    case 0x180414950ull: goto L_000180414950;
    case 0x180414966ull: goto L_000180414966;
    case 0x1804149A1ull: goto L_0001804149A1;
    case 0x1804149CEull: goto L_0001804149CE;
    case 0x180414A1Dull: goto L_000180414A1D;
    case 0x180414A2Bull: goto L_000180414A2B;
    case 0x180414A34ull: goto L_000180414A34;
    case 0x180414A64ull: goto L_000180414A64;
    case 0x180414A75ull: goto L_000180414A75;
    default:
        fprintf(stderr, "STOP search tail rip=0x%" PRIx64 "\n", c->rip);
        fflush(stderr);
        _Exit(73);
    }

L_00018041490C:
    c->rip = 0x18041490Cull;
    wr64((c->rsp + 0x38ull), (uint64_t)(c->rbx));
    flags_sub(c, c->rdi, c->r9, 8);
    if (c->zf) goto L_000180414939;
    SET64(c->rbx, rd64((c->rsi + 0xB8ull)));
    SET64(c->rdx, c->r9);
    SET64(c->rbx, flags_sub(c, c->rbx, c->r9, 8));
    SET64(c->rcx, c->rdi);
    SET64(c->r8, c->rbx);
    push64(c, 0x18041492Eull); dispatch(c, 0x181B9AE44ull); c->rip = 0x18041492Eull;
    SET64(c->rax, (c->rbx + c->rdi*1));
    wr64((c->rsi + 0xB8ull), (uint64_t)(c->rax));
L_000180414939:
    c->rip = 0x180414939ull;
    SET64(c->rcx, rd64((c->rsi + 0x80ull)));
    flags_sub(c, c->rcx, rd64((c->rsi + 0x88ull)), 8);
    if (c->zf) { search_edge(); goto L_000180414A75; }
L_000180414950:
    c->rip = 0x180414950ull;
    flags_sub(c, rd64((c->rcx + 0x18ull)), 0x0ull, 8);
    if (c->zf) { search_edge(); goto L_000180414A64; }
    SET32(c->rbx, flags_logicz(c, R32(c->rbx) ^ R32(c->rbx), 4));
    flags_sub(c, rd8((c->rcx + 0x31ull)), R8L(c->rbx), 1);
    if ((c->cf || c->zf)) { search_edge(); goto L_000180414A64; }
L_000180414966:
    c->rip = 0x180414966ull;
    SET64(c->rdi, rd64((c->rsi + 0xB0ull)));
    SET32(c->r10, R32(c->rcx));
    SET32(c->r10, flags_sub(c, R32(c->r10), rd32((c->rsi + 0x80ull)), 4));
    SET64(c->rax, c->rbp);
    SET64(c->rdx, rd64((c->rsi + 0xB8ull)));
    SET64(c->r11, c->rdi);
    SET64(c->rdx, flags_sub(c, c->rdx, c->rdi, 8));
    SET64(c->r10, op_sar(c, c->r10, 0x6u, 8));
    { uint64_t _hi, _lo = muls64_128((int64_t)c->rax, (int64_t)(c->rdx), &_hi);
      c->rax = _lo; c->rdx = _hi;
      c->cf = c->of = (_hi != (((int64_t)_lo < 0) ? ~(uint64_t)0 : (uint64_t)0)); }
    SET64(c->r8, c->rdx);
    SET64(c->r8, op_shr(c, c->r8, 0x3Fu, 8));
    SET64(c->r8, flags_add(c, c->r8, c->rdx, 8));
    flags_logicz(c, c->r8 & c->r8, 8);
    if ((c->zf || (c->sf != c->of))) { search_edge(); goto L_000180414A34; }
L_0001804149A1:
    c->rip = 0x1804149A1ull;
    SET64(c->rax, c->r8);
    c->rdx = ((int64_t)c->rax < 0) ? ~(uint64_t)0 : (uint64_t)0;
    SET64(c->rax, flags_sub(c, c->rax, c->rdx, 8));
    SET64(c->rax, op_sar(c, c->rax, 0x1ull, 8));
    SET64(c->r9, c->rax);
    SET64(c->rdx, (c->rax + c->rax*2));
    SET64(c->rax, (c->r11 + c->rdx*2));
    SET32(c->rdx, (rd16((c->r11 + c->rdx*2))));
    flags_sub(c, R16(c->rdx), R16(c->r10), 2);
    if (c->cf) { search_edge(); goto L_000180414A1D; }
    if ((!c->cf && !c->zf)) goto L_0001804149C9;
    flags_sub(c, rd8((c->rax + 0x4ull)), R8L(c->rbx), 1);
    if (c->cf) { search_edge(); goto L_000180414A1D; }
L_0001804149C9:
    c->rip = 0x1804149C9ull;
    SET64(c->r8, c->r9);
    search_edge();
    goto L_000180414A2B;

L_000180414A1D:
    c->rip = 0x180414A1Dull;
    SET64(c->r11, (c->rax + 0x6ull));
    SET64(c->rax, flags_logicz(c, c->rax | 0xFFFFFFFFFFFFFFFFull, 8));
    SET64(c->rax, flags_sub(c, c->rax, c->r9, 8));
    SET64(c->r8, flags_add(c, c->r8, c->rax, 8));
L_000180414A2B:
    c->rip = 0x180414A2Bull;
    flags_logicz(c, c->r8 & c->r8, 8);
    if ((!c->zf && (c->sf == c->of))) { search_edge(); goto L_0001804149A1; }
L_000180414A34:
    c->rip = 0x180414A34ull;
    SET64(c->r11, flags_sub(c, c->r11, c->rdi, 8));
    SET64(c->rax, c->rbp);
    { uint64_t _hi, _lo = muls64_128((int64_t)c->rax, (int64_t)(c->r11), &_hi);
      c->rax = _lo; c->rdx = _hi;
      c->cf = c->of = (_hi != (((int64_t)_lo < 0) ? ~(uint64_t)0 : (uint64_t)0)); }
    SET64(c->rax, c->rdx);
    SET64(c->rax, op_shr(c, c->rax, 0x3Fu, 8));
    SET64(c->rdx, flags_add(c, c->rdx, c->rax, 8));
    SET64(c->rax, rd64((c->rcx + 0x10ull)));
    SET32(c->r8, (R16(c->rdx)));
    SET64(c->rdx, (uint64_t)(int64_t)(int32_t)(R32(c->rbx)));
    SET32(c->rbx, flags_incs(c, R32(c->rbx), 4));
    wr32((c->rax + c->rdx*4), (uint32_t)(R32(c->r8)));
    SET32(c->rax, (rd8((c->rcx + 0x31ull))));
    flags_sub(c, R32(c->rbx), R32(c->rax), 4);
    if ((c->sf != c->of)) { search_edge(); goto L_000180414966; }
L_000180414A64:
    c->rip = 0x180414A64ull;
    SET64(c->rcx, flags_add(c, c->rcx, 0x40ull, 8));
    flags_sub(c, c->rcx, rd64((c->rsi + 0x88ull)), 8);
    if (!c->zf) { search_edge(); goto L_000180414950; }
L_000180414A75:
    c->rip = 0x180414A75ull;
    SET64(c->rbx, rd64((c->rsp + 0x38ull)));
    SET64(c->rbp, rd64((c->rsp + 0x40ull)));
    wr8((c->rsi + 0xCAull), (uint8_t)(0x1u));
    SET64(c->rsi, rd64((c->rsp + 0x48ull)));
    SET64(c->rsp, flags_add(c, c->rsp, 0x20ull, 8));
    SET64(c->rdi, pop64(c));
    c->rsp += 8;
    return;

L_0001804149CE:
    c->rip = 0x1804149CEull;
    SET64(c->rcx, flags_add(c, c->rcx, 0x6ull, 8));
    flags_sub(c, c->rcx, c->r9, 8);
    if (c->zf) goto L_000180414A14;
L_0001804149D7:
    c->rip = 0x1804149D7ull;
    SET32(c->rax, (rd16((c->rcx))));
    flags_sub(c, rd16((c->rdx)), R16(c->rax), 2);
    if (!c->zf) goto L_0001804149FB;
    SET32(c->rax, (rd8((c->rcx + 0x4ull))));
    flags_sub(c, rd8((c->rdx + 0x4ull)), R8L(c->rax), 1);
    if (!c->zf) goto L_0001804149FB;
    SET32(c->rax, (rd16((c->rcx + 0x2ull))));
    flags_sub(c, rd16((c->rdx + 0x2ull)), R16(c->rax), 2);
    if (!c->zf) goto L_0001804149FB;
    SET32(c->rax, (rd8((c->rcx + 0x5ull))));
    flags_sub(c, rd8((c->rdx + 0x5ull)), R8L(c->rax), 1);
    if (c->zf) goto L_000180414A0B;
L_0001804149FB:
    c->rip = 0x1804149FBull;
    SET32(c->rax, rd32((c->rcx)));
    SET64(c->rdx, flags_add(c, c->rdx, 0x6ull, 8));
    wr32((c->rdx), (uint32_t)(R32(c->rax)));
    SET32(c->rax, (rd16((c->rcx + 0x4ull))));
    wr16((c->rdx + 0x4ull), (uint16_t)(R16(c->rax)));
L_000180414A0B:
    c->rip = 0x180414A0Bull;
    SET64(c->rcx, flags_add(c, c->rcx, 0x6ull, 8));
    flags_sub(c, c->rcx, c->r9, 8);
    if (!c->zf) goto L_0001804149D7;
L_000180414A14:
    c->rip = 0x180414A14ull;
    SET64(c->rdi, (c->rdx + 0x6ull));
    search_edge();
    goto L_00018041490C;
}

static void search_frame(CPU *cpu, uint64_t *frame, uint64_t saved_rdi, uint64_t saved_rsi,
                         uint64_t saved_rbx, uint64_t saved_rbp) {
    memset(cpu, 0, sizeof *cpu);
    memset(frame, 0, 16 * sizeof *frame);
    cpu->rsp = (uint64_t)(uintptr_t)frame;
    wr64(cpu->rsp + 0x20ull, saved_rdi);
    wr64(cpu->rsp + 0x38ull, saved_rbx);
    wr64(cpu->rsp + 0x40ull, saved_rbp);
    wr64(cpu->rsp + 0x48ull, saved_rsi);
}

static int search_restored(const CPU *cpu, uint64_t rsp0, uint64_t saved_rdi, uint64_t saved_rsi,
                           uint64_t saved_rbx, uint64_t saved_rbp, const uint8_t *obj) {
    return cpu->rdi == saved_rdi && cpu->rsi == saved_rsi && cpu->rbx == saved_rbx
        && cpu->rbp == saved_rbp && cpu->rsp == rsp0 + 0x30ull && obj[0xca] == 1;
}

void prey_search_tail_self_test(void) {
    CPU cpu;
    uint64_t frame[16];
    uint8_t obj[0x100];
    uint8_t nodes[0x80];
    uint8_t keys[12];
    uint32_t out[2];
    uint64_t rsp0;
    uint64_t saved_rdi = 0xD1D1D1D1ull;
    uint64_t saved_rsi = 0x51515151ull;
    uint64_t saved_rbp = 0xA5A5A5A5ull;
    uint64_t saved_rbx = 0xB0B0B0B0ull;
    unsigned hops_empty;
    unsigned hops_right;
    int empty_ok;
    int right_ok;

    memset(obj, 0, sizeof obj);
    wr64((uint64_t)(uintptr_t)obj + 0x80ull, (uint64_t)(uintptr_t)obj);
    wr64((uint64_t)(uintptr_t)obj + 0x88ull, (uint64_t)(uintptr_t)obj);
    search_hops = 0;
    search_frame(&cpu, frame, saved_rdi, saved_rsi, 0xDEADDEADDEADDEADull, saved_rbp);
    rsp0 = cpu.rsp;
    cpu.rsi = (uint64_t)(uintptr_t)obj;
    cpu.rbx = saved_rbx;
    cpu.rbp = 0x1111;
    cpu.rdi = 0;
    cpu.rcx = 0x1000;
    cpu.r9 = 0x1006;
    cpu.rdx = 0x1000;
    cpu.rip = 0x1804149CEull;
    prey_search_tail(&cpu);
    hops_empty = search_hops;
    empty_ok = search_restored(&cpu, rsp0, saved_rdi, saved_rsi, saved_rbx, saved_rbp, obj)
        && hops_empty == 2u;

    memset(obj, 0, sizeof obj);
    memset(nodes, 0, sizeof nodes);
    memset(keys, 0, sizeof keys);
    memset(out, 0, sizeof out);
    wr16((uint64_t)(uintptr_t)keys + 6ull, 1u);
    wr64((uint64_t)(uintptr_t)nodes + 0x40ull + 0x10ull, (uint64_t)(uintptr_t)out);
    wr64((uint64_t)(uintptr_t)nodes + 0x40ull + 0x18ull, 1ull);
    nodes[0x40 + 0x31] = 1;
    wr64((uint64_t)(uintptr_t)obj + 0x80ull, (uint64_t)(uintptr_t)nodes);
    wr64((uint64_t)(uintptr_t)obj + 0x88ull, (uint64_t)(uintptr_t)nodes + 0x80ull);
    wr64((uint64_t)(uintptr_t)obj + 0xB0ull, (uint64_t)(uintptr_t)keys);
    wr64((uint64_t)(uintptr_t)obj + 0xB8ull, (uint64_t)(uintptr_t)keys + 12ull);
    search_hops = 0;
    search_frame(&cpu, frame, saved_rdi, saved_rsi, saved_rbx, saved_rbp);
    rsp0 = cpu.rsp;
    cpu.rsi = (uint64_t)(uintptr_t)obj;
    cpu.rcx = (uint64_t)(uintptr_t)nodes + 0x40ull;
    cpu.rbp = 0x2AAAAAAAAAAAAAABull;
    cpu.rbx = 0x1111;
    cpu.rip = 0x180414950ull;
    prey_search_tail(&cpu);
    hops_right = search_hops;
    right_ok = search_restored(&cpu, rsp0, saved_rdi, saved_rsi, saved_rbx, saved_rbp, obj)
        && out[0] == 1u && out[1] == 0u && hops_right == 3u && hops_right < 64u;

    if (!empty_ok || !right_ok) {
        fprintf(stderr,
                "STOP search tail empty=%d hops_empty=%u right=%d hops_right=%u out=%u tag=%u rsp_empty_ok=%d\n",
                empty_ok, hops_empty, right_ok, hops_right, out[0], obj[0xca],
                (int)(cpu.rsp == rsp0 + 0x30ull));
        fflush(stderr);
        _Exit(73);
    }
    search_log = 1;
    fprintf(stderr, "PREY_SEARCH_SELF_TEST empty=1 right=1 hops_empty=2 hops_right=3 epilogue=1 passed\n");
}
