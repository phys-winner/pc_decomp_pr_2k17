/* Jump-table tails inside the CRT code-page decoder. The lift kept these
 * addresses as unreachable bytes after an unconditional jmp, so the
 * `jmp rcx` at 0x181B6F524 could not enter them. Each entry is the original
 * block; edges that leave the block dispatch to an existing lifted function. */
#include "win64.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

__attribute__((weak)) void L_000181B6F6BF(CPU *c)  /* the lifter emits switch arms itself since relift2 */
{
    c->rip = 0x181B6F6BFull;
    SET32(c->rcx, R32(c->rdi));
    SET64(c->r9, (c->rbp + 0x28ull));
    SET64(c->rcx, flags_add(c, c->rcx, c->r12, 8));
    wr32((c->rbp + 0x30ull), (uint32_t)(R32(c->rbx)));
    SET64(c->r8, c->r14);
    SET32(c->rdx, R32(c->rbx));
    push64(c, 0x181B6F6D5ull); dispatch(c, 0x181B75ED0ull); c->rip = 0x181B6F6D5ull;
    flags_logicz(c, R32(c->rax) & R32(c->rax), 4);
    if (!c->zf) { dispatch(c, 0x181B6F7A7ull); return; }
    SET32(c->rdx, rd32((c->rbp + 0x28ull)));
    SET64(c->r8, (c->rbp + 0x30ull));
    SET64(c->rcx, c->r14);
    wr32((c->rsi + 0x10ull), (uint32_t)(R32(c->rdx)));
    push64(c, 0x181B6F6EFull); dispatch(c, 0x181B76030ull); c->rip = 0x181B6F6EFull;
    dispatch(c, 0x181B6F549ull); return;
}

__attribute__((weak)) void L_000181B6F6F4(CPU *c)  /* the lifter emits switch arms itself since relift2 */
{
    c->rip = 0x181B6F6F4ull;
    SET32(c->rcx, R32(c->rdi));
    SET64(c->r9, (c->rbp + 0x28ull));
    SET64(c->rcx, flags_add(c, c->rcx, c->r12, 8));
    wr32((c->rbp + 0x30ull), (uint32_t)(R32(c->rbx)));
    SET64(c->r8, c->r14);
    SET32(c->rdx, R32(c->rbx));
    push64(c, 0x181B6F70Aull); dispatch(c, 0x181B75C00ull); c->rip = 0x181B6F70Aull;
    flags_logicz(c, R32(c->rax) & R32(c->rax), 4);
    if (!c->zf) { dispatch(c, 0x181B6F7A7ull); return; }
    SET32(c->rdx, rd32((c->rbp + 0x28ull)));
    SET64(c->r8, (c->rbp + 0x30ull));
    SET64(c->rcx, c->r14);
    wr32((c->rsi + 0x10ull), (uint32_t)(R32(c->rdx)));
    push64(c, 0x181B6F724ull); dispatch(c, 0x181B75DA0ull); c->rip = 0x181B6F724ull;
    dispatch(c, 0x181B6F549ull); return;
}

__attribute__((weak)) void L_000181B6F729(CPU *c)  /* the lifter emits switch arms itself since relift2 */
{
    c->rip = 0x181B6F729ull;
    SET32(c->rcx, R32(c->rdi));
    SET64(c->r9, (c->rbp + 0x28ull));
    SET64(c->rcx, flags_add(c, c->rcx, c->r12, 8));
    wr32((c->rbp + 0x30ull), (uint32_t)(R32(c->rbx)));
    SET64(c->r8, c->r14);
    SET32(c->rdx, R32(c->rbx));
    push64(c, 0x181B6F73Full); dispatch(c, 0x181B761A0ull); c->rip = 0x181B6F73Full;
    flags_logicz(c, R32(c->rax) & R32(c->rax), 4);
    if (!c->zf) { dispatch(c, 0x181B6F7A7ull); return; }
    SET32(c->rdx, rd32((c->rbp + 0x28ull)));
    SET64(c->r8, (c->rbp + 0x30ull));
    SET64(c->rcx, c->r14);
    wr32((c->rsi + 0x10ull), (uint32_t)(R32(c->rdx)));
    push64(c, 0x181B6F755ull); dispatch(c, 0x181B76300ull); c->rip = 0x181B6F755ull;
    dispatch(c, 0x181B6F549ull); return;
}

__attribute__((weak)) void L_000181B6F75A(CPU *c)  /* the lifter emits switch arms itself since relift2 */
{
    c->rip = 0x181B6F75Aull;
    SET32(c->rcx, R32(c->rdi));
    SET64(c->r9, (c->rbp + 0x28ull));
    SET64(c->rcx, flags_add(c, c->rcx, c->r12, 8));
    wr32((c->rbp + 0x30ull), (uint32_t)(R32(c->rbx)));
    SET64(c->r8, c->r14);
    SET32(c->rdx, R32(c->rbx));
    push64(c, 0x181B6F770ull); dispatch(c, 0x181B76470ull); c->rip = 0x181B6F770ull;
    flags_logicz(c, R32(c->rax) & R32(c->rax), 4);
    if (!c->zf) { dispatch(c, 0x181B6F7A7ull); return; }
    SET32(c->rdx, rd32((c->rbp + 0x28ull)));
    SET64(c->r8, (c->rbp + 0x30ull));
    SET64(c->rcx, c->r14);
    wr32((c->rsi + 0x10ull), (uint32_t)(R32(c->rdx)));
    push64(c, 0x181B6F786ull); dispatch(c, 0x181B76630ull); c->rip = 0x181B6F786ull;
    dispatch(c, 0x181B6F549ull); return;
}

__attribute__((weak)) void L_000181B6F78B(CPU *c)  /* the lifter emits switch arms itself since relift2 */
{
    c->rip = 0x181B6F78Bull;
    SET32(c->rcx, R32(c->rdi));
    SET64(c->rdx, (c->rbp + 0x30ull));
    SET64(c->rcx, flags_add(c, c->rcx, c->r12, 8));
    wr32((c->rbp + 0x30ull), (uint32_t)(R32(c->rbx)));
    SET64(c->r8, c->r14);
    push64(c, 0x181B6F79Full); dispatch(c, 0x181B76C20ull); c->rip = 0x181B6F79Full;
    dispatch(c, 0x181B6F79Full); return;
}

__attribute__((weak)) void L_000181B6F7D7(CPU *c)  /* the lifter emits switch arms itself since relift2 */
{
    c->rip = 0x181B6F7D7ull;
    SET32(c->rcx, R32(c->rdi));
    SET64(c->rcx, flags_add(c, c->rcx, c->r12, 8));
    wr32((c->rsp + 0x20ull), (uint32_t)(R32(c->r10)));
    dispatch(c, 0x181B6F7E1ull); return;
}

__attribute__((weak)) void L_000181B6F7E1(CPU *c)  /* the lifter emits switch arms itself since relift2 */
{
    c->rip = 0x181B6F7E1ull;
    SET64(c->r8, c->r14);
    wr32((c->rbp + 0x30ull), (uint32_t)(R32(c->rbx)));
    SET32(c->rdx, R32(c->rbx));
    push64(c, 0x181B6F7EEull); dispatch(c, 0x181B6F3C0ull); c->rip = 0x181B6F7EEull;
    flags_logicz(c, R32(c->rax) & R32(c->rax), 4);
    if (!c->zf) { dispatch(c, 0x181B6F7A7ull); return; }
    SET32(c->rdx, rd32((c->rbp + 0x28ull)));
    SET64(c->r8, (c->rbp + 0x30ull));
    SET64(c->rcx, c->r14);
    push64(c, 0x181B6F801ull); dispatch(c, 0x181B6F910ull); c->rip = 0x181B6F801ull;
    dispatch(c, 0x181B6F549ull); return;
}

__attribute__((weak)) void L_000181B6F806(CPU *c)  /* the lifter emits switch arms itself since relift2 */
{
    c->rip = 0x181B6F806ull;
    SET32(c->rcx, R32(c->rdi));
    flags_sub(c, R32(c->rdx), 0xFu, 4);
    if (!c->zf) goto L_000181B6F81C;
    SET32(c->rax, (rd8((c->rcx + c->r12*1))));
    SET8L(c->rax, flags_logicz(c, R8L(c->rax) & 0x3Fu, 1));
    flags_sub(c, R8L(c->rax), 0x31u, 1);
    if (!c->zf) { dispatch(c, 0x181B6F676ull); return; }
L_000181B6F81C:
    c->rip = 0x181B6F81Cull;
    SET64(c->rcx, flags_add(c, c->rcx, c->r12, 8));
    flags_sub(c, R32(c->rdx), 0xDu, 4);
    if (!c->zf) goto L_000181B6F831;
    SET32(c->rax, (rd8((c->rcx))));
    SET8L(c->rax, flags_logicz(c, R8L(c->rax) & 0x3Fu, 1));
    flags_sub(c, R8L(c->rax), 0x30u, 1);
    if (!c->zf) { dispatch(c, 0x181B6F676ull); return; }
L_000181B6F831:
    c->rip = 0x181B6F831ull;
    wr32((c->rsp + 0x20ull), (uint32_t)(0x1u));
    dispatch(c, 0x181B6F7E1ull); return;
}

__attribute__((weak)) void L_000181B6F83B(CPU *c)  /* the lifter emits switch arms itself since relift2 */
{
    c->rip = 0x181B6F83Bull;
    SET32(c->rcx, R32(c->rdi));
    SET64(c->rdx, (c->rbp + 0x30ull));
    SET64(c->rcx, flags_add(c, c->rcx, c->r12, 8));
    wr32((c->rbp + 0x30ull), (uint32_t)(R32(c->rbx)));
    SET64(c->r8, c->r14);
    push64(c, 0x181B6F84Full); dispatch(c, 0x181B76730ull); c->rip = 0x181B6F84Full;
    dispatch(c, 0x181B6F79Full); return;
}

__attribute__((weak)) void L_000181B6F854(CPU *c)  /* the lifter emits switch arms itself since relift2 */
{
    c->rip = 0x181B6F854ull;
    SET64(c->r15, rd64((c->rsp + 0x48ull)));
    SET32(c->rax, 0x10u);
    SET64(c->r13, rd64((c->rsp + 0x50ull)));
    dispatch(c, 0x181B6F89Dull); return;
}

/* Lexer tails. The scanner at 0x180E5E635 computes these addresses, but the
 * lift split them into a later function, so the local switch never sees them.
 * Bytes checked against PreyDll .text: 48 FF C3 / B8 02 / 49 89 1E / E9, and
 * the sibling at 0x180E5E859. Both leave through the real epilogue entries. */
__attribute__((weak)) void L_000180E5E849(CPU *c)  /* the lifter emits switch arms itself since relift2 */
{
    c->rip = 0x180E5E849ull;
    SET64(c->rbx, flags_incs(c, c->rbx, 8));
    SET32(c->rax, 0x2u);
    wr64(c->r14, (uint64_t)c->rbx);
    dispatch(c, 0x180E5E75Cull); return;
}

__attribute__((weak)) void L_000180E5E859(CPU *c)  /* the lifter emits switch arms itself since relift2 */
{
    c->rip = 0x180E5E859ull;
    SET64(c->rbx, flags_incs(c, c->rbx, 8));
    flags_sub(c, c->rbx, c->r15, 8);
    if (c->zf) { dispatch(c, 0x180E5E759ull); return; }
    flags_sub(c, rd8(c->rbx), 0x3Eu, 1);
    if (!c->zf) { dispatch(c, 0x180E5E87Aull); return; }
    SET64(c->rbx, flags_incs(c, c->rbx, 8));
    SET32(c->rax, 0x4u);
    wr64(c->r14, (uint64_t)c->rbx);
    dispatch(c, 0x180E5E75Cull); return;
}

__attribute__((weak)) void L_000180E5E908(CPU *c)  /* the lifter emits switch arms itself since relift2 */
{
    c->rip = 0x180E5E908ull;
    SET64(c->rdx, flags_incs(c, c->rdx, 8));
    SET64(c->rcx, c->rsi);
    push64(c, 0x180E5E913ull); dispatch(c, 0x180E5ECA0ull); c->rip = 0x180E5E913ull;
    dispatch(c, 0x180E5E761ull); return;
}

__attribute__((weak)) void L_000180E5E918(CPU *c)  /* the lifter emits switch arms itself since relift2 */
{
    c->rip = 0x180E5E918ull;
    SET64(c->rdx, flags_incs(c, c->rdx, 8));
    SET64(c->rcx, c->rsi);
    push64(c, 0x180E5E923ull); dispatch(c, 0x180E5E0D0ull); c->rip = 0x180E5E923ull;
    dispatch(c, 0x180E5E761ull); return;
}

/* Cvar switch at 0x180FE1340. edx is already decremented; the dword table at
 * RVA 0xFE1E70 (49 entries, index 0..0x30) is image_base + rel32. Targets that
 * the lift left after an unconditional jmp are not dispatch entries. Real
 * entries (0x180FE1836, 0x180FE19B3, 0x180FE1CF6, 0x180FE1D11, 0x180FE1D80)
 * stay in the dispatch table and are intentionally absent here. */
__attribute__((weak)) void L_000180FE1898(CPU *c)  /* the lifter emits switch arms itself since relift2 */
{
    c->rip = 0x180FE1898ull;
    SET32(c->rdx, rd32(GVA(0x182B1C33C)));
    SET32(c->rdx, flags_add(c, R32(c->rdx), rd32(GVA(0x182B1C338)), 4));
    SET32(c->rdx, op_shl(c, R32(c->rdx), 0x14u, 4));
    wr32((c->r8), (uint32_t)(R32(c->rdx)));
    dispatch(c, 0x180FE1CF6ull); return;
}

__attribute__((weak)) void L_000180FE18AF(CPU *c)  /* the lifter emits switch arms itself since relift2 */
{
    c->rip = 0x180FE18AFull;
    SET32(c->rax, rd32(GVA(0x182B1C2AC)));
    SET32(c->rax, flags_add(c, R32(c->rax), 0x2u, 4));
    SET32(c->rax, op_shl(c, R32(c->rax), 0x14u, 4));
    wr32((c->r8), (uint32_t)(R32(c->rax)));
    dispatch(c, 0x180FE1CF6ull); return;
}

__attribute__((weak)) void L_000180FE18C3(CPU *c)  /* the lifter emits switch arms itself since relift2 */
{
    c->rip = 0x180FE18C3ull;
    flags_sub(c, rd32(GVA(0x182B1C3EC)), 0x0u, 4);
    if (c->zf) goto L_000180FE18F1;
    flags_sub(c, rd32(GVA(0x182B1C5F0)), 0x0u, 4);
    if (!c->zf) goto L_000180FE18F1;
    flags_sub(c, rd32((c->rdi + 0x95A8ull)), 0x0u, 4);
    if (c->zf) goto L_000180FE18E7;
    flags_sub(c, rd32((c->rdi + 0x805Cull)), 0x0u, 4);
    if ((c->zf || (c->sf != c->of))) goto L_000180FE18F1;
L_000180FE18E7:
    c->rip = 0x180FE18E7ull;
    SET8L(c->rax, 0x1u);
    wr8((c->r8), (uint8_t)(R8L(c->rax)));
    dispatch(c, 0x180FE1CF6ull); return;
L_000180FE18F1:
    c->rip = 0x180FE18F1ull;
    SET32(c->rax, flags_logicz(c, R32(c->rax) ^ R32(c->rax), 4));
    wr8((c->r8), (uint8_t)(R8L(c->rax)));
    dispatch(c, 0x180FE1CF6ull); return;
}

__attribute__((weak)) void L_000180FE18FB(CPU *c)  /* the lifter emits switch arms itself since relift2 */
{
    c->rip = 0x180FE18FBull;
    flags_logicz(c, rd8((c->rdi + 0x8088ull)) & 0x1u, 1);
    if (c->zf) { dispatch(c, 0x180FE1D80ull); return; }
    flags_sub(c, rd32(GVA(0x182B1C58C)), 0x0u, 4);
    if (c->zf) { dispatch(c, 0x180FE1D80ull); return; }
    SET8L(c->rax, 0x1u);
    wr8((c->r8), (uint8_t)(R8L(c->rax)));
    dispatch(c, 0x180FE1CF6ull); return;
}

__attribute__((weak)) void L_000180FE191F(CPU *c)  /* the lifter emits switch arms itself since relift2 */
{
    c->rip = 0x180FE191Full;
    SET32(c->rax, (rd8((c->rdi + 0x8088ull))));
    SET8L(c->rax, flags_logicz(c, R8L(c->rax) & 0x1u, 1));
    wr8((c->r8), (uint8_t)(R8L(c->rax)));
    dispatch(c, 0x180FE1CF6ull); return;
}

__attribute__((weak)) void L_000180FE1930(CPU *c)  /* the lifter emits switch arms itself since relift2 */
{
    c->rip = 0x180FE1930ull;
    SET64(c->rax, rd64((c->rdi)));
    SET64(c->rcx, c->rdi);
    { uint64_t _ct = rd64((c->rax + 0x7B0ull)); push64(c, 0x180FE193Cull); dispatch(c, _ct); } c->rip = 0x180FE193Cull;
    flags_sub(c, R32(c->rax), 0x1u, 4);
    SET8L(c->rax, (((!c->cf && !c->zf)) ? 1 : 0));
    wr8((c->rbx), (uint8_t)(R8L(c->rax)));
    dispatch(c, 0x180FE1CF6ull); return;
}

__attribute__((weak)) void L_000180FE1949(CPU *c)  /* the lifter emits switch arms itself since relift2 */
{
    c->rip = 0x180FE1949ull;
    wr8((c->r8), (uint8_t)(0x1u));
    dispatch(c, 0x180FE1CF6ull); return;
}

__attribute__((weak)) void L_000180FE1952(CPU *c)  /* the lifter emits switch arms itself since relift2 */
{
    c->rip = 0x180FE1952ull;
    sse_load_ss(&c->xmm[0], rdss((c->r8)));
    wrss(GVA(0x182B1C64C), c->xmm[0].f32[0]);
    dispatch(c, 0x180FE1CF6ull); return;
}

__attribute__((weak)) void L_000180FE1964(CPU *c)  /* the lifter emits switch arms itself since relift2 */
{
    c->rip = 0x180FE1964ull;
    sse_load_ss(&c->xmm[0], rdss(GVA(0x182B1C64C)));
    wrss((c->r8), c->xmm[0].f32[0]);
    dispatch(c, 0x180FE1CF6ull); return;
}

__attribute__((weak)) void L_000180FE1976(CPU *c)  /* the lifter emits switch arms itself since relift2 */
{
    c->rip = 0x180FE1976ull;
    flags_sub(c, rd32(GVA(0x182B1C4CC)), 0x0u, 4);
    SET8L(c->rax, ((!c->zf) ? 1 : 0));
    wr8((c->r8), (uint8_t)(R8L(c->rax)));
    dispatch(c, 0x180FE1CF6ull); return;
}

__attribute__((weak)) void L_000180FE1988(CPU *c)  /* the lifter emits switch arms itself since relift2 */
{
    c->rip = 0x180FE1988ull;
    wr8((c->r8), (uint8_t)(0x0u));
    dispatch(c, 0x180FE1CF6ull); return;
}

__attribute__((weak)) void L_000180FE1991(CPU *c)  /* the lifter emits switch arms itself since relift2 */
{
    c->rip = 0x180FE1991ull;
    SET32(c->rax, rd32(GVA(0x182B1C750)));
    SET64(c->rax, rd64((c->rcx + c->rax*8 + 0x227C230ull)));
    wr64((c->r8), (uint64_t)(c->rax));
    dispatch(c, 0x180FE1CF6ull); return;
}

__attribute__((weak)) void L_000180FE19A7(CPU *c)  /* the lifter emits switch arms itself since relift2 */
{
    c->rip = 0x180FE19A7ull;
    push64(c, 0x180FE19ACull); dispatch(c, 0x180F7D700ull); c->rip = 0x180FE19ACull;
    wr8((c->rbx), (uint8_t)(R8L(c->rax)));
    dispatch(c, 0x180FE1CF6ull); return;
}

__attribute__((weak)) void L_000180FE1D3D(CPU *c)  /* the lifter emits switch arms itself since relift2 */
{
    c->rip = 0x180FE1D3Dull;
    sse_load_ss(&c->xmm[0], rdss(GVA(0x182B1C8E0)));
    wrss((c->r8), c->xmm[0].f32[0]);
    sse_load_ss(&c->xmm[1], rdss(GVA(0x182B1C8E4)));
    wrss((c->r8 + 0x4ull), c->xmm[1].f32[0]);
    dispatch(c, 0x180FE1CF6ull); return;
}

__attribute__((weak)) void L_000180FE1D5A(CPU *c)  /* the lifter emits switch arms itself since relift2 */
{
    c->rip = 0x180FE1D5Aull;
    wr32((c->r8), (uint32_t)(0x4000u));
    dispatch(c, 0x180FE1CF6ull); return;
}

__attribute__((weak)) void L_000180FE1D63(CPU *c)  /* the lifter emits switch arms itself since relift2 */
{
    c->rip = 0x180FE1D63ull;
    SET64(c->rax, rd64((c->rdi + 0xD90ull)));
    flags_logicz(c, c->rax & c->rax, 8);
    if (c->zf) { dispatch(c, 0x180FE1D80ull); return; }
    flags_sub(c, rd64((c->rax + 0x8ull)), 0x0ull, 8);
    if (c->zf) { dispatch(c, 0x180FE1D80ull); return; }
    SET8L(c->rax, 0x1u);
    wr8((c->r8), (uint8_t)(R8L(c->rax)));
    dispatch(c, 0x180FE1CF6ull); return;
}

__attribute__((weak)) void L_000180FE1D8A(CPU *c)  /* the lifter emits switch arms itself since relift2 */
{
    c->rip = 0x180FE1D8Aull;
    { int64_t _p=(int64_t)(int32_t)(rd32(GVA(0x182B1C800)))*(int32_t)(0x2Cu); SET32(c->rax, (uint64_t)_p); c->cf=c->of=((int32_t)_p!=_p); }
    wr32((c->r8), (uint32_t)(R32(c->rax)));
    dispatch(c, 0x180FE1CF6ull); return;
}

__attribute__((weak)) void L_000180FE1D99(CPU *c)  /* the lifter emits switch arms itself since relift2 */
{
    c->rip = 0x180FE1D99ull;
    SET32(c->rax, rd32(GVA(0x182B1C800)));
    SET32(c->rcx, (c->rax + c->rax*2));
    SET32(c->rcx, flags_add(c, R32(c->rcx), R32(c->rcx), 4));
    wr32((c->r8), (uint32_t)(R32(c->rcx)));
    dispatch(c, 0x180FE1CF6ull); return;
}

__attribute__((weak)) void L_000180FE1DAC(CPU *c)  /* the lifter emits switch arms itself since relift2 */
{
    c->rip = 0x180FE1DACull;
    wr32((c->r8), (uint32_t)(0x2000u));
    dispatch(c, 0x180FE1CF6ull); return;
}

__attribute__((weak)) void L_000180FE1DB8(CPU *c)  /* the lifter emits switch arms itself since relift2 */
{
    c->rip = 0x180FE1DB8ull;
    SET32(c->rcx, rd32((c->rdi + 0x96D8ull)));
    SET32(c->rcx, flags_add(c, R32(c->rcx), rd32((c->rdi + 0x96C8ull)), 4));
    SET32(c->rcx, flags_add(c, R32(c->rcx), rd32((c->rdi + 0x96B0ull)), 4));
    SET32(c->rax, rd32((c->rdi + 0x9700ull)));
    SET32(c->rcx, flags_add(c, R32(c->rcx), rd32((c->rdi + 0x96A0ull)), 4));
    SET32(c->rax, flags_add(c, R32(c->rax), rd32((c->rdi + 0x96F0ull)), 4));
    SET32(c->rax, flags_add(c, R32(c->rax), R32(c->rcx), 4));
    wr32((c->r8), (uint32_t)(R32(c->rax)));
    dispatch(c, 0x180FE1CF6ull); return;
}

__attribute__((weak)) void L_000180FE1DE6(CPU *c)  /* the lifter emits switch arms itself since relift2 */
{
    c->rip = 0x180FE1DE6ull;
    flags_logicz(c, c->rbx & c->rbx, 8);
    if (c->zf) { dispatch(c, 0x180FE1CF6ull); return; }
    SET64(c->rcx, c->rbx);
    push64(c, 0x180FE1DF7ull); dispatch(c, 0x18102D310ull); c->rip = 0x180FE1DF7ull;
    dispatch(c, 0x180FE1CF6ull); return;
}

__attribute__((weak)) void L_000180FE1DFC(CPU *c)  /* the lifter emits switch arms itself since relift2 */
{
    c->rip = 0x180FE1DFCull;
    push64(c, 0x180FE1E01ull); dispatch(c, 0x181010240ull); c->rip = 0x180FE1E01ull;
    dispatch(c, 0x180FE1CF6ull); return;
}

__attribute__((weak)) void L_000180FE1E06(CPU *c)  /* the lifter emits switch arms itself since relift2 */
{
    c->rip = 0x180FE1E06ull;
    flags_logicz(c, c->rbx & c->rbx, 8);
    if (c->zf) { dispatch(c, 0x180FE1CF6ull); return; }
    SET64(c->rax, rd64((c->rsp + 0x90ull)));
    SET32(c->rcx, rd32((c->r8)));
    SET32(c->rdx, rd32((c->rax)));
    push64(c, 0x180FE1E21ull); dispatch(c, 0x181012ED0ull); c->rip = 0x180FE1E21ull;
    dispatch(c, 0x180FE1CF6ull); return;
}

__attribute__((weak)) void L_000180FE1E26(CPU *c)  /* the lifter emits switch arms itself since relift2 */
{
    c->rip = 0x180FE1E26ull;
    SET32(c->rax, rd32((c->rdi + 0x835Cull)));
    wr32((c->r8), (uint32_t)(R32(c->rax)));
    SET32(c->rax, rd32((c->rdi + 0x8360ull)));
    wr32((c->r8 + 0x4ull), (uint32_t)(R32(c->rax)));
    dispatch(c, 0x180FE1CF6ull); return;
}

__attribute__((weak)) void L_000180FE1E3E(CPU *c)  /* the lifter emits switch arms itself since relift2 */
{
    c->rip = 0x180FE1E3Eull;
    SET64(c->rcx, rd64((c->rdi + 0xD90ull)));
    push64(c, 0x180FE1E4Aull); dispatch(c, 0x180FE5760ull); c->rip = 0x180FE1E4Aull;
    SET32(c->rcx, R32(c->rax));
    SET64(c->rax, rd64(GVA(0x182B3E8E0)));
    { uint64_t _hi, _lo = muls64_128((int64_t)(c->rcx), (int64_t)(0x328ull), &_hi);
      SET64(c->rdx, _lo);
      c->cf=c->of=(_hi != (((int64_t)_lo < 0) ? ~(uint64_t)0 : (uint64_t)0)); }
    SET32(c->rcx, rd32((c->rdx + c->rax*1 + 0x49A0ull)));
    SET32(c->rcx, flags_logicz(c, R32(c->rcx) & 0x8000000u, 4));
    wr32((c->rbx), (uint32_t)(R32(c->rcx)));
    dispatch(c, 0x180FE1CF6ull); return;
}

/* Sibling links reached by `jmp rcx` at 0x180D3936C. The lift left these
 * addresses as unreachable bytes inside L_000180D393F3. Each one stores the
 * previous list head, then joins the shared tail at 0x180D39420. */
static void link_child(CPU *c, uint64_t rip, uint64_t slot) {
    c->rip = rip;
    SET64(c->rax, rd64((c->rdi + 0x38ull)));
    wr64((c->rbx + slot), (uint64_t)(c->rax));
    wr64((c->rdi + 0x38ull), (uint64_t)(c->rbx));
    dispatch(c, 0x180D39420ull);
}
static void block_180D393FD(CPU *c) { link_child(c, 0x180D393FDull, 0x30); }
static void block_180D39407(CPU *c) { link_child(c, 0x180D39407ull, 0xA0); }
static void block_180D39414(CPU *c) { link_child(c, 0x180D39414ull, 0x68); }

/* Allocator slot 0x182C39430 is this 10-byte thunk. Nothing calls it
 * directly, so the lift left it between L_000180D826AF and L_000180D826C0:
 *   BA 10 00 00 00     mov edx, 0x10
 *   E9 16 77 0A 00     jmp 0x180E29DD0
 * edx nonzero tells that free to subtract the header dword at [ptr-4]. */
static void block_180D826B0(CPU *c) {
    c->rip = 0x180D826B0ull;
    SET32(c->rdx, 0x10u);
    dispatch(c, 0x180E29DD0ull);
}

/* Deleter stored at object+0x38. The lift folded it into L_000180E6CA80,
 * whose entry is the imul thunk ten bytes earlier, so `call [rbx+0x38]`
 * from 0x180E6A368 misses. Bytes: mov rcx, rdx; jmp [free]. */
static void block_180E6CA90(CPU *c) {
    static unsigned n;
    uint64_t dest;
    c->rip = 0x180E6CA90ull;
    c->rcx = c->rdx;
    dest = rd64(GVA(0x181C740B8));
    if (n < 4) {
        ++n;
        fprintf(stderr, "PREY_FREE_ARG rip=0x180e6ca90 ptr=0x%" PRIx64 " dest=0x%" PRIx64 "\n", c->rcx, dest);
    }
    if (!dest) {
        fprintf(stderr, "STOP free-arg empty\n");
        fflush(stderr);
        _Exit(73);
    }
    dispatch(c, dest);
}

/* `jmp rcx` at 0x18187085D indexes a 7-entry table at 0x181870B3C.
 * Index 4 and 6 are 0x181870A7B; index 5 is 0x181870ADC. The lift left both
 * as unreachable bytes after `return` in L_000181870A3A, so -O2 deleted them
 * and they are not dispatch entries. The other four destinations are live
 * (0x181870866 and 0x18187085F are cases in that function; 0x18187095A and
 * 0x181870A3A are real functions) and must stay out of this table. */
static int cmp_tail_log_on;
static void cmp_tail_hit(CPU *c, uint64_t rip) {
    static unsigned n;
    if (!cmp_tail_log_on || n >= 4) return;
    ++n;
    fprintf(stderr, "PREY_CMP_TAIL rip=0x%" PRIx64 " rdx=0x%" PRIx64 " r8=0x%" PRIx64 "\n", rip, c->rdx, c->r8);
}

static void cmp_tail_false(CPU *c) {
    c->rip = 0x181870AA8ull;
    SET8L(c->rax, flags_logicz(c, R8L(c->rax) ^ R8L(c->rax), 1));
    dispatch(c, 0x1818709FFull);
}

static void block_181870A7B(CPU *c) {
    c->rip = 0x181870A7Bull;
    cmp_tail_hit(c, 0x181870A7Bull);
    SET32(c->rax, (c->rdx + (int64_t)(-2)));                     /* lea eax, [rdx - 2] */
    flags_sub(c, R8L(c->rax), 0x3u, 1);                          /* cmp al, 3 */
    if (c->cf || c->zf) goto cmp_aaf;                            /* jbe 0x181870aaf */
    flags_sub(c, R8L(c->r8), 0x6u, 1);                           /* cmp r8b, 6 */
    if (!c->zf) goto cmp_a9d;                                    /* jne 0x181870a9d */
    flags_sub(c, R8L(c->rdx), R8L(c->r8), 1);                    /* cmp dl, r8b */
    if (!c->zf) goto cmp_a9d;                                    /* jne 0x181870a9d */
cmp_a8d:
    c->rip = 0x181870A8Dull;
    SET64(c->rax, rd64((c->rbx + 0x8ull)));                      /* mov rax, [rbx + 8] */
    flags_sub(c, rd64((c->rsi + 0x8ull)), c->rax, 8);            /* cmp [rsi + 8], rax */
    SET8L(c->rax, ((c->zf) ? 1 : 0));                            /* sete al */
    dispatch(c, 0x1818709FFull);                                 /* jmp 0x1818709ff */
    return;
cmp_a9d:
    c->rip = 0x181870A9Dull;
    flags_sub(c, R8L(c->r8), 0x8u, 1);                           /* cmp r8b, 8 */
    if (!c->zf) { cmp_tail_false(c); return; }                   /* jne 0x181870aa8 */
    flags_sub(c, R8L(c->rdx), R8L(c->r8), 1);                    /* cmp dl, r8b */
    if (c->zf) goto cmp_a8d;                                     /* je 0x181870a8d */
    cmp_tail_false(c);
    return;
cmp_aaf:
    c->rip = 0x181870AAFull;
    SET32(c->r9, flags_logicz(c, R32(c->r9) ^ R32(c->r9), 4));   /* xor r9d, r9d */
    SET64(c->rdx, (c->rbp + (int64_t)(-64)));                    /* lea rdx, [rbp - 0x40] */
    SET64(c->r8, c->rdi);                                        /* mov r8, rdi */
    SET64(c->rcx, c->rsi);                                       /* mov rcx, rsi */
    push64(c, 0x181870AC1ull); dispatch(c, 0x18186FFC0ull); c->rip = 0x181870AC1ull;
    SET32(c->rcx, (rd8((c->rbp + (int64_t)(-64)))));             /* movzx ecx, byte [rbp - 0x40] */
    SET32(c->rax, (c->rcx + (int64_t)(-1)));                     /* lea eax, [rcx - 1] */
    flags_sub(c, R8L(c->rax), 0x4u, 1);                          /* cmp al, 4 */
    if (!c->cf && !c->zf) { dispatch(c, 0x181870906ull); return; } /* ja 0x181870906 */
    SET64(c->r8, c->rbx);                                        /* mov r8, rbx */
    SET64(c->rcx, (c->rbp + (int64_t)(-64)));                    /* lea rcx, [rbp - 0x40] */
    dispatch(c, 0x1818708F2ull);                                 /* jmp 0x1818708f2 */
}

static void block_181870ADC(CPU *c) {
    c->rip = 0x181870ADCull;
    cmp_tail_hit(c, 0x181870ADCull);
    flags_sub(c, R8L(c->rdx), 0x7u, 1);                          /* cmp dl, 7 */
    if (!c->zf) { cmp_tail_false(c); return; }                   /* jne 0x181870aa8 */
    SET64(c->rax, rd64((c->rsi + 0x8ull)));                      /* mov rax, [rsi + 8] */
    flags_logicz(c, c->rax & c->rax, 8);                         /* test rax, rax */
    if (c->zf) goto cmp_b1b;                                     /* je 0x181870b1b */
    flags_sub(c, rd64((c->rbx + 0x8ull)), 0x0ull, 8);            /* cmp qword [rbx + 8], 0 */
    if (c->zf) goto cmp_b1b;                                     /* je 0x181870b1b */
    SET64(c->rdx, c->rdi);                                       /* mov rdx, rdi */
    SET64(c->rcx, c->rbx);                                       /* mov rcx, rbx */
    push64(c, 0x181870AFCull); dispatch(c, 0x181871760ull); c->rip = 0x181870AFCull;
    SET64(c->rdx, c->rdi);                                       /* mov rdx, rdi */
    SET64(c->rcx, c->rsi);                                       /* mov rcx, rsi */
    SET64(c->rbx, c->rax);                                       /* mov rbx, rax */
    push64(c, 0x181870B0Aull); dispatch(c, 0x181871760ull); c->rip = 0x181870B0Aull;
    SET64(c->rcx, c->rax);                                       /* mov rcx, rax */
    SET64(c->rax, rd64((c->rbx)));                               /* mov rax, [rbx] */
    flags_sub(c, rd64((c->rcx)), c->rax, 8);                     /* cmp qword [rcx], rax */
    SET8L(c->rax, ((c->zf) ? 1 : 0));                            /* sete al */
    dispatch(c, 0x1818709FFull);                                 /* jmp 0x1818709ff */
    return;
cmp_b1b:
    c->rip = 0x181870B1Bull;
    flags_sub(c, c->rax, rd64((c->rbx + 0x8ull)), 8);            /* cmp rax, [rbx + 8] */
    SET8L(c->rax, ((c->zf) ? 1 : 0));                            /* sete al */
    dispatch(c, 0x1818709FFull);                                 /* jmp 0x1818709ff */
}

/* Tag jump at 0x18183F527 indexes the table at 0x18183F654. Eight of the
 * nine slots are lifted. Index 5 (0x18183F5B6) was left after an
 * unconditional jmp inside L_00018183F58A, so `jmp r9` could not enter it.
 * Both exits are real functions: 0x18183F649 (shared epilogue) and
 * 0x18186C650. Do not register the live siblings. */
static int tag_log_on;
static void tag_tail_hit(CPU *c) {
    static unsigned n;
    if (!tag_log_on || n >= 8) return;
    ++n;
    fprintf(stderr, "PREY_TAG_TAIL rip=0x%" PRIx64 " r8=0x%" PRIx64 " rax=0x%" PRIx64 "\n",
            c->rip, c->r8, c->rax);
}

static void block_18183F5B6(CPU *c) {
    c->rip = 0x18183F5B6ull;
    tag_tail_hit(c);
    SET32(c->r8, op_shr(c, R32(c->r8), 0x6u, 4));                /* 00018183F5B6: shr r8d, 6 */
    flags_logicz(c, R8L(c->r8) & 0x1u, 1);                       /* 00018183F5BA: test r8b, 1 */
    if (c->zf) goto L_00018183F5CD;                              /* 00018183F5BE: je 0x18183f5cd */
    SET64(c->rbx, rd64((c->rdx + 0x10ull)));                     /* 00018183F5C0: mov rbx, qword ptr [rdx + 0x10] */
    SET64(c->rbx, rd64((c->rbx + (int64_t)(-8))));               /* 00018183F5C4: mov rbx, qword ptr [rbx - 8] */
    wr32((c->rbx + 0x10ull), (uint32_t)(flags_incs(c, rd32((c->rbx + 0x10ull)), 4))); /* 00018183F5C8: inc dword ptr [rbx + 0x10] */
    goto L_00018183F5EA;                                         /* 00018183F5CB: jmp 0x18183f5ea */
L_00018183F5CD:
    c->rip = 0x18183F5CDull;
    SET64(c->rax, rd64((c->rcx + 0x24A8ull)));                   /* 00018183F5CD: mov rax, qword ptr [rcx + 0x24a8] */
    SET64(c->rdx, rd64((c->rdx + 0x10ull)));                     /* 00018183F5D4: mov rdx, qword ptr [rdx + 0x10] */
    SET64(c->rcx, rd64((c->rax + 0x4F8ull)));                    /* 00018183F5D8: mov rcx, qword ptr [rax + 0x4f8] */
    push64(c, 0x18183F5E4ull); dispatch(c, 0x18186D790ull); c->rip = 0x18183F5E4ull; /* 00018183F5DF: call 0x18186d790 */
L_00018183F5E4:
    c->rip = 0x18183F5E4ull;
    wr32((c->rax + 0x10ull), (uint32_t)(flags_incs(c, rd32((c->rax + 0x10ull)), 4))); /* 00018183F5E4: inc dword ptr [rax + 0x10] */
    SET64(c->rbx, c->rax);                                       /* 00018183F5E7: mov rbx, rax */
L_00018183F5EA:
    c->rip = 0x18183F5EAull;
    flags_sub(c, rd8((c->rdi)), 0x5u, 1);                        /* 00018183F5EA: cmp byte ptr [rdi], 5 */
    if (c->cf) goto L_00018183F5F7;                              /* 00018183F5ED: jb 0x18183f5f7 */
    SET64(c->rcx, c->rdi);                                       /* 00018183F5EF: mov rcx, rdi */
    push64(c, 0x18183F5F7ull); dispatch(c, 0x18186EC90ull); c->rip = 0x18183F5F7ull; /* 00018183F5F2: call 0x18186ec90 */
L_00018183F5F7:
    c->rip = 0x18183F5F7ull;
    wr8((c->rdi), (uint8_t)(0x5u));                              /* 00018183F5F7: mov byte ptr [rdi], 5 */
    wr64((c->rdi + 0x8ull), (uint64_t)(c->rbx));                 /* 00018183F5FA: mov qword ptr [rdi + 8], rbx */
    SET32(c->rax, rd32((c->rbx + 0x10ull)));                     /* 00018183F5FE: mov eax, dword ptr [rbx + 0x10] */
    wr32((c->rbx + 0x10ull), (uint32_t)(R32(c->rax)));           /* 00018183F601: mov dword ptr [rbx + 0x10], eax */
    flags_logicz(c, R32(c->rax) & R32(c->rax), 4);               /* 00018183F604: test eax, eax */
    if (!c->zf) { dispatch(c, 0x18183F649ull); return; }         /* 00018183F606: jne 0x18183f649 */
    SET64(c->rcx, c->rbx);                                       /* 00018183F608: mov rcx, rbx */
    SET64(c->rbx, rd64((c->rsp + 0x30ull)));                     /* 00018183F60B: mov rbx, qword ptr [rsp + 0x30] */
    SET64(c->rsp, flags_add(c, c->rsp, 0x20ull, 8));             /* 00018183F610: add rsp, 0x20 */
    SET64(c->rdi, pop64(c));                                     /* 00018183F614: pop rdi */
    dispatch(c, 0x18186C650ull); return;                         /* 00018183F615: jmp 0x18186c650 */
}

static void switch_return_two(CPU *c);
void prey_variant_tail(CPU *c);
void prey_variant_tail_self_test(void);
void prey_kind_tail(CPU *c);
void prey_kind_tail_self_test(void);
void prey_search_tail(CPU *c);
void prey_search_tail_self_test(void);
void prey_render_tail(CPU *c);
void prey_render_tail_self_test(void);
void prey_char_case(CPU *c);
int prey_key_is_hole(uint64_t target);
void prey_key_case(CPU *c);
void prey_key_case_self_test(void);

/* Jump at 0x18034A721 indexes 0x18034A920. Slots 0, 1, 3, and 4 are lifted.
 * Slot 5 (0x18034A895) and slot 2 (0x18034A8A5) sit after a ret. */
static int case_log;

static void case_hit(CPU *c) {
    static unsigned n;
    if (!case_log || n >= 8) return;
    ++n;
    fprintf(stderr, "PREY_CASE_TAIL rip=0x%" PRIx64 "\n", c->rip);
}

static void block_18034A895(CPU *c) {
    c->rip = 0x18034A895ull;
    case_hit(c);
    wr8((c->rbp + (int64_t)(-24)), (uint8_t)(0u));
    wr32((c->rbp + (int64_t)(-32)), (uint32_t)(0x6u));
    dispatch(c, 0x18034A73Eull);
}

static void block_18034A8A5(CPU *c) {
    c->rip = 0x18034A8A5ull;
    case_hit(c);
    wr32((c->rbp + (int64_t)(-32)), (uint32_t)(0x3u));
    dispatch(c, 0x18034A8ACull);
}

/* MSVC getters the lift skipped. Each is `lea rax, [rcx+disp]; ret` plus int3.
 * The caller at 0x1810EB860 already push64'd the return, so this is a real ret. */
static int lea_log;

static void lea_ret(CPU *c, uint64_t rip, uint64_t disp) {
    static unsigned n;
    c->rip = rip;
    SET64(c->rax, (c->rcx + disp));
    if (lea_log && n < 8) {
        ++n;
        fprintf(stderr, "PREY_LEA_TAIL rip=0x%" PRIx64 " disp=0x%" PRIx64 " rax=0x%" PRIx64 "\n",
                rip, disp, c->rax);
    }
    c->rsp += 8;
}

static void block_1810EA180(CPU *c) { lea_ret(c, 0x1810EA180ull, 0x11Cull); }
static void block_1810EA190(CPU *c) { lea_ret(c, 0x1810EA190ull, 0x124ull); }
static void block_1810EA670(CPU *c) { lea_ret(c, 0x1810EA670ull, 0x12Cull); }
static void block_1810EA680(CPU *c) { lea_ret(c, 0x1810EA680ull, 0x1A0ull); }

/* Factory switch at 0x180EBE71C. edx is decremented, then
 * cmp edx, 0xb / mov ecx, [base+rax*4+0xEBE71C] / jmp rcx at 0x180EBDF5C.
 * Indices 0-4 land in L_000180EBDF30 or a real function. Indices 5-11 except
 * the already-real 4 were pasted after returns, so dispatch_jmp misses them.
 * c1-20 ran index 9, then stopped on index 7 (0x180EBE4BC). The other dead
 * arms of this same table are hosted from those same pasted bytes.
 * 0x180EBE081, 0x180EBE07D, 0x180EBE0C7, 0x180EBE0C9 stay real functions. */
static unsigned factory_logs;

static void factory_log(uint64_t rip) {
    if (factory_logs < 24) {
        ++factory_logs;
        fprintf(stderr, "PREY_FACTORY rip=0x%" PRIx64 "\n", rip);
    }
}

static void block_180EBE33C(CPU *c) {
    c->rip = 0x180EBE33Cull;
    factory_log(c->rip);
    SET32(c->rcx, 0x1B0u);
    push64(c, 0x180EBE346ull); dispatch(c, 0x181B77290ull); c->rip = 0x180EBE346ull;
    SET64(c->rdi, c->rax);
    flags_logicz(c, c->rax & c->rax, 8);
    if (c->zf) { dispatch(c, 0x180EBE07Dull); return; }
    sse_load_ss(&c->xmm[3], rdss(GVA(0x181C7EB28)));
    SET64(c->rbp, GVA(0x182278078));
    sse_load_ss(&c->xmm[2], rdss(GVA(0x181C7EB24)));
    SET64(c->rdx, GVA(0x181DBA330));
    SET64(c->rcx, c->rax);
    wr64((c->rsp + 0x20ull), (uint64_t)(c->rbp));
    push64(c, 0x180EBE37Dull); dispatch(c, 0x180EB1350ull); c->rip = 0x180EBE37Dull;
    SET32(c->rbx, flags_logicz(c, R32(c->rbx) ^ R32(c->rbx), 4));
    SET64(c->rax, GVA(0x181DBB230));
    wr64((c->rdi + 0x120ull), (uint64_t)(c->rbx));
    wr64((c->rdi + 0x128ull), (uint64_t)(c->rbx));
    wr64((c->rdi + 0x130ull), (uint64_t)(c->rbx));
    wr64((c->rdi + 0x138ull), (uint64_t)(c->rbx));
    wr64((c->rdi + 0x140ull), (uint64_t)(c->rbx));
    wr64((c->rdi + 0x148ull), (uint64_t)(c->rbx));
    wr8((c->rdi + 0x150ull), (uint8_t)(0x1u));
    wr64((c->rdi), (uint64_t)(c->rax));
    SET64(c->rax, GVA(0x181DBB2F0));
    wr64((c->rdi + 0x118ull), (uint64_t)(c->rax));
    wr64((c->rdi + 0x158ull), (uint64_t)(c->rbx));
    wr64((c->rdi + 0x160ull), (uint64_t)(c->rbx));
    wr8((c->rdi + 0x168ull), (uint8_t)(flags_logicz(c, rd8((c->rdi + 0x168ull)) & 0xFEu, 1)));
    wr8((c->rdi + 0x100ull), (uint8_t)(flags_logicz(c, rd8((c->rdi + 0x100ull)) & 0xFEu, 1)));
    wr8((c->rdi + 0x100ull), (uint8_t)(flags_logicz(c, rd8((c->rdi + 0x100ull)) | 0x2u, 1)));
    wr32((c->rdi + 0x170ull), (uint32_t)(0x2u));
    wr32((c->rdi + 0x178ull), (uint32_t)(0xBF800000u));
    wr32((c->rdi + 0x17Cull), (uint32_t)(R32(c->rbx)));
    wr64((c->rdi + 0x180ull), (uint64_t)(0x3F800000ull));
    wr32((c->rdi + 0x188ull), (uint32_t)(R32(c->rbx)));
    wr32((c->rdi + 0x18Cull), (uint32_t)(0x3F4CCCCDu));
    wr64((c->rdi + 0x190ull), (uint64_t)(0x3F19999Aull));
    wr32((c->rdi + 0x198ull), (uint32_t)(0x3E4CCCCDu));
    wr32((c->rdi + 0x19Cull), (uint32_t)(0x3E4CCCCDu));
    wr32((c->rdi + 0x1A0ull), (uint32_t)(0x3E99999Au));
    wr64((c->rdi + 0x1A4ull), (uint64_t)(0x51ull));
    wr32((c->rdi + 0xDCull), (uint32_t)(0x3F800000u));
    wr32((c->rdi + 0xE0ull), (uint32_t)(0x3F800000u));
    wr32((c->rdi + 0xD4ull), (uint32_t)(0x3F800000u));
    wr32((c->rdi + 0x174ull), (uint32_t)(0x2u));
    wr32((c->rdi + 0x16Cull), (uint32_t)(0x20u));
    wr8((c->rdi + 0x150ull), (uint8_t)(0x1u));
    dispatch(c, 0x180EBE081ull);
}

static void block_180EBE492(CPU *c) {
    c->rip = 0x180EBE492ull;
    factory_log(c->rip);
    SET32(c->rcx, 0x190u);
    push64(c, 0x180EBE49Cull); dispatch(c, 0x181B77290ull); c->rip = 0x180EBE49Cull;
    flags_logicz(c, c->rax & c->rax, 8);
    if (c->zf) { dispatch(c, 0x180EBE0C7ull); return; }
    SET64(c->rdx, GVA(0x181DB9928));
    SET64(c->rcx, c->rax);
    push64(c, 0x180EBE4B4ull); dispatch(c, 0x180EBD8C0ull); c->rip = 0x180EBE4B4ull;
    SET64(c->rbx, c->rax);
    dispatch(c, 0x180EBE0C9ull);
}

static void block_180EBE4BC(CPU *c) {
    c->rip = 0x180EBE4BCull;
    factory_log(c->rip);
    SET32(c->rcx, 0x1D0u);
    push64(c, 0x180EBE4C6ull); dispatch(c, 0x181B77290ull); c->rip = 0x180EBE4C6ull;
    flags_logicz(c, c->rax & c->rax, 8);
    if (c->zf) { dispatch(c, 0x180EBE0C7ull); return; }
    SET32(c->r8, 0x64u);
    SET64(c->rdx, GVA(0x181DBB4E8));
    SET64(c->rcx, c->rax);
    push64(c, 0x180EBE4E4ull); dispatch(c, 0x180EBD6F0ull); c->rip = 0x180EBE4E4ull;
    SET64(c->rbx, c->rax);
    dispatch(c, 0x180EBE0C9ull);
}

static void block_180EBE4EC(CPU *c) {
    c->rip = 0x180EBE4ECull;
    factory_log(c->rip);
    SET32(c->rcx, 0x128u);
    push64(c, 0x180EBE4F6ull); dispatch(c, 0x181B77290ull); c->rip = 0x180EBE4F6ull;
    SET64(c->rdi, c->rax);
    flags_logicz(c, c->rax & c->rax, 8);
    if (c->zf) { dispatch(c, 0x180EBE07Dull); return; }
    sse_load_ss(&c->xmm[3], rdss(GVA(0x181C7EB28)));
    SET64(c->rbp, GVA(0x182278078));
    sse_load_ss(&c->xmm[2], rdss(GVA(0x181C85B58)));
    SET64(c->rdx, GVA(0x181C82AD8));
    SET64(c->rcx, c->rax);
    wr64((c->rsp + 0x20ull), (uint64_t)(c->rbp));
    push64(c, 0x180EBE52Dull); dispatch(c, 0x180EB1350ull); c->rip = 0x180EBE52Dull;
    SET64(c->rax, GVA(0x181DBB420));
    wr16((c->rdi + 0x118ull), (uint16_t)(0x100u));
    SET32(c->rbx, flags_logicz(c, R32(c->rbx) ^ R32(c->rbx), 4));
    wr64((c->rdi), (uint64_t)(c->rax));
    wr64((c->rdi + 0x120ull), (uint64_t)(c->rbx));
    wr32((c->rdi + 0xD4ull), (uint32_t)(0x3F800000u));
    wr32((c->rdi + 0xBCull), (uint32_t)(0x3F333333u));
    dispatch(c, 0x180EBE081ull);
}

static void block_180EBE6B2(CPU *c) {
    c->rip = 0x180EBE6B2ull;
    factory_log(c->rip);
    SET32(c->rcx, 0x30u);
    push64(c, 0x180EBE6BCull); dispatch(c, 0x181B77290ull); c->rip = 0x180EBE6BCull;
    flags_logicz(c, c->rax & c->rax, 8);
    if (c->zf) { dispatch(c, 0x180EBE0C7ull); return; }
    SET64(c->rdx, GVA(0x181DBB4F8));
    SET64(c->rcx, c->rax);
    push64(c, 0x180EBE6D4ull); dispatch(c, 0x180EBF750ull); c->rip = 0x180EBE6D4ull;
    SET64(c->rbx, c->rax);
    dispatch(c, 0x180EBE0C9ull);
}

static void block_180EBE6DC(CPU *c) {
    c->rip = 0x180EBE6DCull;
    factory_log(c->rip);
    SET32(c->rcx, 0x28u);
    push64(c, 0x180EBE6E6ull); dispatch(c, 0x181B77290ull); c->rip = 0x180EBE6E6ull;
    flags_logicz(c, c->rax & c->rax, 8);
    if (c->zf) { dispatch(c, 0x180EBE0C7ull); return; }
    SET64(c->rdx, GVA(0x181D312D4));
    SET64(c->rcx, c->rax);
    push64(c, 0x180EBE6FEull); dispatch(c, 0x180EBF410ull); c->rip = 0x180EBE6FEull;
    SET64(c->rbx, c->rax);
    dispatch(c, 0x180EBE0C9ull);
}

static void block_180EBE562(CPU *c) {
    c->rip = 0x180EBE562ull;
    factory_log(c->rip);
    SET32(c->rcx, 0x1B0u);
    push64(c, 0x180EBE56Cull); dispatch(c, 0x181B77290ull); c->rip = 0x180EBE56Cull;
    SET64(c->rdi, c->rax);
    flags_logicz(c, c->rax & c->rax, 8);
    if (c->zf) { dispatch(c, 0x180EBE07Dull); return; }
    sse_load_ss(&c->xmm[3], rdss(GVA(0x181C7EB28)));
    SET64(c->rbp, GVA(0x182278078));
    sse_load_ss(&c->xmm[2], rdss(GVA(0x181C7EB24)));
    SET64(c->rdx, GVA(0x181C82B20));
    SET64(c->rcx, c->rax);
    wr64((c->rsp + 0x20ull), (uint64_t)(c->rbp));
    push64(c, 0x180EBE5A3ull); dispatch(c, 0x180EB1350ull); c->rip = 0x180EBE5A3ull;
    SET32(c->rbx, flags_logicz(c, R32(c->rbx) ^ R32(c->rbx), 4));
    SET64(c->rcx, (c->rdi + 0x180ull));
    wr64((c->rdi + 0x120ull), (uint64_t)(c->rbx));
    SET64(c->rax, GVA(0x181DBB320));
    wr64((c->rdi + 0x128ull), (uint64_t)(c->rbx));
    SET64(c->r8, c->rcx);
    wr64((c->rdi + 0x130ull), (uint64_t)(c->rbx));
    wr64((c->rdi + 0x138ull), (uint64_t)(c->rbx));
    SET32(c->rdx, (c->rbx + 0x1ull));
    wr64((c->rdi + 0x140ull), (uint64_t)(c->rbx));
    wr64((c->rdi + 0x148ull), (uint64_t)(c->rbx));
    wr8((c->rdi + 0x150ull), (uint8_t)(0x1u));
    wr64((c->rdi), (uint64_t)(c->rax));
    SET64(c->rax, GVA(0x181DBB3F0));
    wr64((c->rdi + 0x118ull), (uint64_t)(c->rax));
    wr64((c->rdi + 0x158ull), (uint64_t)(c->rbx));
    wr8((c->rdi + 0x160ull), (uint8_t)(R8L(c->rbx)));
    wr32((c->rdi + 0x16Cull), (uint32_t)(0x3F4CCCCDu));
    wr32((c->rdi + 0x170ull), (uint32_t)(0x3F19999Au));
    wr32((c->rdi + 0x174ull), (uint32_t)(0x3E4CCCCDu));
    wr32((c->rdi + 0x178ull), (uint32_t)(0x3E99999Au));
    wr32((c->rdi + 0x17Cull), (uint32_t)(0x51u));
    wr64((c->rcx), (uint64_t)(c->rbx));
    wr64((c->rcx + 0x8ull), (uint64_t)(c->rbx));
    wr64((c->rcx + 0x10ull), (uint64_t)(c->rbx));
    wr64((c->rdi + 0x198ull), (uint64_t)(c->rbx));
    wr64((c->rdi + 0x1A0ull), (uint64_t)(c->rbx));
    wr64((c->rdi + 0x1A8ull), (uint64_t)(c->rbx));
    wr8((c->rdi + 0x100ull), (uint8_t)(flags_logicz(c, rd8((c->rdi + 0x100ull)) & 0xFEu, 1)));
    wr8((c->rdi + 0x100ull), (uint8_t)(flags_logicz(c, rd8((c->rdi + 0x100ull)) | 0x2u, 1)));
    wr32((c->rdi + 0xDCull), (uint32_t)(0x3F800000u));
    wr32((c->rdi + 0xE0ull), (uint32_t)(0x3F800000u));
    wr32((c->rdi + 0xD4ull), (uint32_t)(0x3F800000u));
    wr32((c->rdi + 0x168ull), (uint32_t)(0x2u));
    wr8((c->rdi + 0x150ull), (uint8_t)(0x1u));
    wr32((c->rdi + 0x164ull), (uint32_t)(0x1u));
    push64(c, 0x180EBE6A6ull); dispatch(c, 0x180EBD340ull); c->rip = 0x180EBE6A6ull;
    wr8((c->rdi + 0x150ull), (uint8_t)(0x1u));
    dispatch(c, 0x180EBE081ull);
}

/* Unlifted forwarding thunk in the int3 gap between L_0001806347E0's ret
 * and L_000180634960. The live thunk at 0x1815657C7 jumps here. */
static unsigned vt_logs;

static void block_180634940(CPU *c) {
    uint64_t slot;
    c->rip = 0x180634940ull;
    if (vt_logs < 4) {
        ++vt_logs;
        fprintf(stderr, "PREY_VTHUNK rip=0x180634940\n");
    }
    SET64(c->rcx, rd64(GVA(0x18224DAC0)));
    SET64(c->rdx, flags_add(c, c->rdx, 0x2A0ull, 8));
    SET64(c->rax, rd64(c->rcx));
    slot = rd64(c->rax + 0x20ull);
    dispatch(c, slot);
}

/* Same gap: pasted after L_0001816E6CD3's ret. Forwards through a global
 * object's +0x130 field into the real function L_0001816E6B40. */
static void block_1816E6CE0(CPU *c) {
    c->rip = 0x1816E6CE0ull;
    if (vt_logs < 8) {
        ++vt_logs;
        fprintf(stderr, "PREY_VTHUNK rip=0x1816e6ce0\n");
    }
    SET64(c->rcx, rd64(GVA(0x182C16840)));
    SET64(c->rcx, rd64((c->rcx + 0x130ull)));
    dispatch(c, 0x1816E6B40ull);
}

/* Index 0 of the tag switch at 0x18056A0F8. byte[r8]-1 is the index;
 * jmp rcx is 0x180569CE6. The lift left 0x18056A096 after jmp 0x18056A0DE
 * inside L_00018056A04E. 0x18056A0DE is a real epilogue. */
static unsigned tag_logs;

static void block_18056A096(CPU *c) {
    uint64_t slot;
    c->rip = 0x18056A096ull;
    if (tag_logs < 4) {
        ++tag_logs;
        fprintf(stderr, "PREY_TAG rip=0x18056a096\n");
    }
    SET64(c->rcx, (c->rsi + 0x38ull));
    wr8((c->rsi + 0x30ull), (uint8_t)(R8L(c->rbp)));
    push64(c, 0x18056A0A3ull); dispatch(c, 0x18056F370ull); c->rip = 0x18056A0A3ull;
    SET64(c->rdx, rd64((c->rsi + 0x48ull)));
    SET64(c->rcx, (c->rsi + 0x48ull));
    SET64(c->rdx, rd64((c->rdx + 0x8ull)));
    push64(c, 0x18056A0B4ull); dispatch(c, 0x18056F300ull); c->rip = 0x18056A0B4ull;
    SET64(c->rax, rd64((c->rsi + 0x48ull)));
    wr64((c->rax + 0x8ull), (uint64_t)(c->rax));
    SET64(c->rax, rd64((c->rsi + 0x48ull)));
    wr64((c->rax), (uint64_t)(c->rax));
    SET64(c->rax, rd64((c->rsi + 0x48ull)));
    wr64((c->rax + 0x10ull), (uint64_t)(c->rax));
    wr64((c->rsi + 0x50ull), (uint64_t)(c->rbp));
    SET64(c->rcx, rd64((c->rsi + 0x58ull)));
    flags_logicz(c, c->rcx & c->rcx, 8);
    if (c->zf) { dispatch(c, 0x18056A0DEull); return; }
    SET64(c->rax, rd64((c->rcx)));
    slot = rd64((c->rax + 0x48ull));
    push64(c, 0x18056A0DEull); dispatch(c, slot); c->rip = 0x18056A0DEull;
    dispatch(c, 0x18056A0DEull);
}

/* Index 12 of the dword switch at 0x180965490 (cmp eax, 0x2b; jmp r8 at
 * 0x180964654). Pasted after jmp 0x18096497A. That label and 0x180964998
 * are not functions; 0x18096546D is. */
static unsigned flow_logs;

static void block_18096493D(CPU *c) {
    uint64_t slot;
    c->rip = 0x18096493Dull;
    if (flow_logs < 4) {
        ++flow_logs;
        fprintf(stderr, "PREY_FLOW rip=0x18096493d\n");
    }
    SET64(c->rcx, rd64(GVA(0x18276ED48)));
    SET32(c->rdx, rd32((c->rdx + 0x8ull)));
    SET64(c->rax, rd64((c->rcx)));
    slot = rd64((c->rax + 0x70ull));
    push64(c, 0x18096494Dull); dispatch(c, slot); c->rip = 0x18096494Dull;
    flags_logicz(c, c->rax & c->rax, 8);
    if (c->zf) { dispatch(c, 0x18096546Dull); return; }
    SET64(c->rcx, c->rax);
    push64(c, 0x18096495Eull); dispatch(c, 0x1803EC200ull); c->rip = 0x18096495Eull;
    SET32(c->rdx, rd8((c->rdi + 0x50ull)));
    SET64(c->rcx, rd64((c->rdi + 0x30ull)));
    wr64((c->rbp + 0x28ull), (uint64_t)(c->rax));
    flags_logicz(c, c->rax & c->rax, 8);
    if (c->zf) {
        push64(c, 0x18096499Dull); dispatch(c, 0x18092C940ull); c->rip = 0x18096499Dull;
        SET32(c->r9, 0x1Bu);
        SET64(c->r8, rd64((c->rdi + 0x38ull)));
        SET64(c->rdx, c->rax);
        SET64(c->rcx, rd64((c->rdi + 0x30ull)));
        push64(c, 0x18096545Eull); dispatch(c, 0x180963120ull); c->rip = 0x18096545Eull;
        dispatch(c, 0x18096546Dull);
        return;
    }
    push64(c, 0x180964974ull); dispatch(c, 0x18092C940ull); c->rip = 0x180964974ull;
    SET32(c->r9, 0x1Bu);
    SET64(c->r8, rd64((c->rdi + 0x38ull)));
    SET64(c->rcx, (c->rbp + 0x28ull));
    wr64((c->rsp + 0x20ull), (uint64_t)(c->rcx));
    SET64(c->rdx, c->rax);
    SET64(c->rcx, rd64((c->rdi + 0x30ull)));
    push64(c, 0x180964993ull); dispatch(c, 0x180962110ull); c->rip = 0x180964993ull;
    dispatch(c, 0x18096546Dull);
}

/* Shared tails of the 0x180965490 switch. Neither address is a function. */
static void flow_join_97A(CPU *c) {
    SET64(c->r8, rd64((c->rdi + 0x38ull)));
    SET64(c->rcx, (c->rbp + 0x28ull));
    wr64((c->rsp + 0x20ull), (uint64_t)(c->rcx));
    SET64(c->rdx, c->rax);
    SET64(c->rcx, rd64((c->rdi + 0x30ull)));
    push64(c, 0x180964993ull); dispatch(c, 0x180962110ull); c->rip = 0x180964993ull;
    dispatch(c, 0x18096546Dull);
}

static void flow_join_44E(CPU *c) {
    SET64(c->r8, rd64((c->rdi + 0x38ull)));
    SET64(c->rdx, c->rax);
    SET64(c->rcx, rd64((c->rdi + 0x30ull)));
    push64(c, 0x18096545Eull); dispatch(c, 0x180963120ull); c->rip = 0x18096545Eull;
    dispatch(c, 0x18096546Dull);
}

/* Indexes 9, 10 and 11. Pasted after jumps inside L_00018096484A.
 * c1-27 stopped on index 9 (0x180964862). 10 and 11 are the same shape. */
static unsigned flow862_logs;

static void block_180964862(CPU *c) {
    uint64_t slot;
    c->rip = 0x180964862ull;
    if (flow862_logs < 4) {
        ++flow862_logs;
        fprintf(stderr, "PREY_FLOW rip=0x180964862\n");
    }
    SET64(c->rcx, rd64(GVA(0x18276ED48)));
    SET32(c->rdx, rd32((c->rdx + 0x8ull)));
    SET64(c->rax, rd64((c->rcx)));
    slot = rd64((c->rax + 0x70ull));
    push64(c, 0x180964872ull); dispatch(c, slot); c->rip = 0x180964872ull;
    flags_logicz(c, c->rax & c->rax, 8);
    if (c->zf) { dispatch(c, 0x18096546Dull); return; }
    SET64(c->rcx, c->rax);
    push64(c, 0x180964883ull); dispatch(c, 0x1803EC200ull); c->rip = 0x180964883ull;
    wr64((c->rbp + 0x28ull), (uint64_t)(c->rax));
    flags_logicz(c, c->rax & c->rax, 8);
    if (c->zf) { dispatch(c, 0x18096546Dull); return; }
    SET32(c->rdx, rd8((c->rdi + 0x50ull)));
    SET64(c->rcx, rd64((c->rdi + 0x30ull)));
    push64(c, 0x18096489Dull); dispatch(c, 0x18092C940ull); c->rip = 0x18096489Dull;
    SET32(c->r9, 0x18u);
    flow_join_97A(c);
}

static unsigned flow8a8_logs;

static void block_1809648A8(CPU *c) {
    uint64_t slot;
    c->rip = 0x1809648A8ull;
    if (flow8a8_logs < 4) {
        ++flow8a8_logs;
        fprintf(stderr, "PREY_FLOW rip=0x1809648a8\n");
    }
    SET64(c->rcx, rd64(GVA(0x18276ED48)));
    SET32(c->rdx, rd32((c->rdx + 0x8ull)));
    SET64(c->rax, rd64((c->rcx)));
    slot = rd64((c->rax + 0x70ull));
    push64(c, 0x1809648B8ull); dispatch(c, slot); c->rip = 0x1809648B8ull;
    flags_logicz(c, c->rax & c->rax, 8);
    if (c->zf) { dispatch(c, 0x18096546Dull); return; }
    SET64(c->rcx, c->rax);
    push64(c, 0x1809648C9ull); dispatch(c, 0x1803EC200ull); c->rip = 0x1809648C9ull;
    SET32(c->rdx, rd8((c->rdi + 0x50ull)));
    SET64(c->rcx, rd64((c->rdi + 0x30ull)));
    wr64((c->rbp + 0x28ull), (uint64_t)(c->rax));
    flags_logicz(c, c->rax & c->rax, 8);
    if (c->zf) goto L_0001809648EA;
    push64(c, 0x1809648DFull); dispatch(c, 0x18092C940ull); c->rip = 0x1809648DFull;
    SET32(c->r9, 0x19u);
    flow_join_97A(c);
    return;
L_0001809648EA:
    c->rip = 0x1809648EAull;
    push64(c, 0x1809648EFull); dispatch(c, 0x18092C940ull); c->rip = 0x1809648EFull;
    SET32(c->r9, 0x19u);
    flow_join_44E(c);
}

static unsigned flow8fa_logs;

static void block_1809648FA(CPU *c) {
    uint64_t slot;
    c->rip = 0x1809648FAull;
    if (flow8fa_logs < 4) {
        ++flow8fa_logs;
        fprintf(stderr, "PREY_FLOW rip=0x1809648fa\n");
    }
    SET64(c->rcx, rd64(GVA(0x18276ED48)));
    SET32(c->rdx, rd32((c->rdx + 0x8ull)));
    SET64(c->rax, rd64((c->rcx)));
    slot = rd64((c->rax + 0x70ull));
    push64(c, 0x18096490Aull); dispatch(c, slot); c->rip = 0x18096490Aull;
    flags_logicz(c, c->rax & c->rax, 8);
    if (c->zf) { dispatch(c, 0x18096546Dull); return; }
    SET64(c->rcx, c->rax);
    push64(c, 0x18096491Bull); dispatch(c, 0x1803EC200ull); c->rip = 0x18096491Bull;
    wr64((c->rbp + 0x28ull), (uint64_t)(c->rax));
    flags_logicz(c, c->rax & c->rax, 8);
    if (c->zf) { dispatch(c, 0x18096546Dull); return; }
    SET32(c->rdx, rd8((c->rdi + 0x50ull)));
    SET64(c->rcx, rd64((c->rdi + 0x30ull)));
    push64(c, 0x180964935ull); dispatch(c, 0x18092C940ull); c->rip = 0x180964935ull;
    SET32(c->r9, 0x1Au);
    flow_join_97A(c);
}

/* Index 15 of the same switch (rax=0xf at the jmp 0x180964654). The arm is
 * the shared tail at 0x180965426, which the lift left inside another
 * function, so the direct jmp cannot enter it. r9d=0x24 is the flow kind. */
static unsigned flow5426_logs;

static void block_180965426(CPU *c) {
    c->rip = 0x180965426ull;
    if (flow5426_logs < 4) {
        ++flow5426_logs;
        fprintf(stderr, "PREY_FLOW rip=0x180965426\n");
    }
    SET32(c->rdx, rd8((c->rdi + 0x50ull)));
    SET64(c->rcx, rd64((c->rdi + 0x30ull)));
    push64(c, 0x180965433ull); dispatch(c, 0x18092C940ull); c->rip = 0x180965433ull;
    SET32(c->r9, 0x24u);
    flow_join_44E(c);
}

/* Index 0x10 of the same switch (rax=0x10 at jmp r8 0x180964654, r8=0x18096543B).
 * Same tail as index 15 with flow kind 0x25. 0x180965460 stays unhosted. */
static unsigned flow543b_logs;

static void block_18096543B(CPU *c) {
    c->rip = 0x18096543Bull;
    if (flow543b_logs < 4) {
        ++flow543b_logs;
        fprintf(stderr, "PREY_FLOW rip=0x18096543b\n");
    }
    SET32(c->rdx, rd8((c->rdi + 0x50ull)));
    SET64(c->rcx, rd64((c->rdi + 0x30ull)));
    push64(c, 0x180965448ull); dispatch(c, 0x18092C940ull); c->rip = 0x180965448ull;
    SET32(c->r9, 0x25u);
    flow_join_44E(c);
}

/* Indexes 0x23, 0x24 and 0x26 of the same switch. c1-55 died at the jmp
 * r8 with rax=0x23 and r8=0x18096530c. Each arm is the index-15 tail with
 * a different flow kind. 0x180965460 stays unhosted. */
static unsigned flow530c_logs;
static unsigned flow5324_logs;
static unsigned flow533c_logs;

static void block_18096530C(CPU *c) {
    c->rip = 0x18096530Cull;
    if (flow530c_logs < 4) {
        ++flow530c_logs;
        fprintf(stderr, "PREY_FLOW rip=0x18096530c\n");
    }
    SET32(c->rdx, rd8((c->rdi + 0x50ull)));
    SET64(c->rcx, rd64((c->rdi + 0x30ull)));
    push64(c, 0x180965319ull); dispatch(c, 0x18092C940ull); c->rip = 0x180965319ull;
    SET32(c->r9, 0x21u);
    flow_join_44E(c);
}

static void block_180965324(CPU *c) {
    c->rip = 0x180965324ull;
    if (flow5324_logs < 4) {
        ++flow5324_logs;
        fprintf(stderr, "PREY_FLOW rip=0x180965324\n");
    }
    SET32(c->rdx, rd8((c->rdi + 0x50ull)));
    SET64(c->rcx, rd64((c->rdi + 0x30ull)));
    push64(c, 0x180965331ull); dispatch(c, 0x18092C940ull); c->rip = 0x180965331ull;
    SET32(c->r9, 0x22u);
    flow_join_44E(c);
}

static void block_18096533C(CPU *c) {
    c->rip = 0x18096533Cull;
    if (flow533c_logs < 4) {
        ++flow533c_logs;
        fprintf(stderr, "PREY_FLOW rip=0x18096533c\n");
    }
    SET32(c->rdx, rd8((c->rdi + 0x50ull)));
    SET64(c->rcx, rd64((c->rdi + 0x30ull)));
    push64(c, 0x180965349ull); dispatch(c, 0x18092C940ull); c->rip = 0x180965349ull;
    SET32(c->r9, 0x23u);
    flow_join_44E(c);
}

/* Index 0x2a of the same switch (rax=0x2a at jmp r8 0x180964654, r8=0x180965354).
 * mov rcx, [rdi+0x28]; or edx, -1; call [rax+0x1A0]; mov byte [rdi+0x50], 0;
 * jmp 0x18096546D. Index 0x2b is hosted separately. */
static unsigned flow5354_logs;

static void block_180965354(CPU *c) {
    uint64_t slot;
    c->rip = 0x180965354ull;
    if (flow5354_logs < 4) {
        ++flow5354_logs;
        fprintf(stderr, "PREY_FLOW rip=0x180965354\n");
    }
    SET64(c->rcx, rd64((c->rdi + 0x28ull)));
    SET32(c->rdx, flags_logicz(c, R32(c->rdx) | 0xFFFFFFFFu, 4));
    SET64(c->rax, rd64((c->rcx)));
    slot = rd64((c->rax + 0x1A0ull));
    push64(c, 0x180965364ull); dispatch(c, slot); c->rip = 0x180965364ull;
    wr8((c->rdi + 0x50ull), (uint8_t)0);
    dispatch(c, 0x18096546Dull);
}

/* Index 0x2b of the same switch (rax=0x2b at jmp r8 0x180964654, r8=0x18096536D).
 * return was 0, so this is the jmp target. Joins the real epilogue 0x18096546D. */
static unsigned flow536d_logs;

static void block_18096536D(CPU *c) {
    uint64_t slot;
    c->rip = 0x18096536Dull;
    if (flow536d_logs < 4) {
        ++flow536d_logs;
        fprintf(stderr, "PREY_FLOW rip=0x18096536d\n");
    }
    SET64(c->rcx, rd64((c->rdi + 0x38ull)));
    SET64(c->rdx, GVA(0x181D3AFB8));
    push64(c, 0x18096537Dull); dispatch(c, 0x1803FBB30ull); c->rip = 0x18096537Dull;
    flags_logicz(c, R8L(c->rax) & R8L(c->rax), 1);
    if (c->zf) { dispatch(c, 0x18096546Dull); return; }
    SET64(c->rdi, rd64((c->rdi + 0x38ull)));
    SET64(c->rcx, c->rdi);
    SET64(c->rax, rd64((c->rdi)));
    slot = rd64((c->rax + 0x8ull));
    push64(c, 0x180965392ull); dispatch(c, slot); c->rip = 0x180965392ull;
    SET64(c->r8, GVA(0x181D3AFB8));
    SET64(c->rdx, c->rdi);
    SET64(c->rcx, c->rax);
    SET64(c->rbx, c->rax);
    SET64(c->r9, rd64((c->rax)));
    slot = rd64((c->r9 + 0x68ull));
    push64(c, 0x1809653A9ull); dispatch(c, slot); c->rip = 0x1809653A9ull;
    flags_logicz(c, R32(c->rax) & R32(c->rax), 4);
    if (c->zf) { dispatch(c, 0x18096546Dull); return; }
    wr32((c->rbp + (int64_t)(-64)), (uint32_t)(0x6u));
    SET64(c->rcx, c->rdi);
    wr64((c->rbp + (int64_t)(-56)), (uint64_t)(c->rdi));
    SET64(c->rdx, rd64((c->rdi)));
    slot = rd64((c->rdx + 0x10ull));
    push64(c, 0x1809653C5ull); dispatch(c, slot); c->rip = 0x1809653C5ull;
    SET64(c->rax, rd64((c->rbx)));
    SET64(c->rdx, (c->rbp + (int64_t)(-64)));
    SET64(c->rcx, c->rbx);
    slot = rd64((c->rax + 0xD8ull));
    push64(c, 0x1809653D5ull); dispatch(c, slot); c->rip = 0x1809653D5ull;
    SET32(c->rax, rd32((c->rbp + (int64_t)(-64))));
    flags_sub(c, R32(c->rax), 0x6u, 4);
    if (!c->zf) goto L_0001809653FA;
    SET64(c->rcx, rd64((c->rbp + (int64_t)(-56))));
    flags_logicz(c, c->rcx & c->rcx, 8);
    if (c->zf) goto L_000180965418;
    SET64(c->rax, rd64((c->rcx)));
    slot = rd64((c->rax + 0x18ull));
    push64(c, 0x1809653ECull); dispatch(c, slot); c->rip = 0x1809653ECull;
    SET64(c->rax, rd64((c->rbx)));
    SET64(c->rcx, c->rbx);
    slot = rd64((c->rax + 0x88ull));
    push64(c, 0x1809653F8ull); dispatch(c, slot); c->rip = 0x1809653F8ull;
    dispatch(c, 0x18096546Dull);
    return;
L_0001809653FA:
    c->rip = 0x1809653FAull;
    flags_sub(c, R32(c->rax), 0x7u, 4);
    if (!c->zf) goto L_000180965418;
    SET64(c->rdx, rd64((c->rbp + (int64_t)(-56))));
    flags_logicz(c, c->rdx & c->rdx, 8);
    if (c->zf) goto L_000180965418;
    SET64(c->rcx, rd64(GVA(0x18224D9C0)));
    SET64(c->rax, rd64((c->rcx)));
    slot = rd64((c->rax + 0xC0ull));
    push64(c, 0x180965418ull); dispatch(c, slot); c->rip = 0x180965418ull;
L_000180965418:
    c->rip = 0x180965418ull;
    SET64(c->rax, rd64((c->rbx)));
    SET64(c->rcx, c->rbx);
    slot = rd64((c->rax + 0x88ull));
    push64(c, 0x180965424ull); dispatch(c, slot); c->rip = 0x180965424ull;
    dispatch(c, 0x18096546Dull);
}

/* Local tail at 0x1809650CF. It is not a dispatch entry: the next byte
 * 0x180965108 is table index 28. Call 0x180962410, then the real epilogue. */
static void flow_join_50CF(CPU *c) {
    c->rip = 0x1809650CFull;
    SET64(c->r8, rd64((c->rdi + 0x38ull)));                      /* 0001809650CF: mov r8, qword ptr [rdi + 0x38] */
    SET64(c->rcx, (c->rbx + 0x2Cull));                           /* 0001809650D3: lea rcx, [rbx + 0x2c] */
    wr64((c->rsp + 0x38ull), (uint64_t)(c->rcx));                /* 0001809650D7: mov qword ptr [rsp + 0x38], rcx */
    SET64(c->rdx, (c->rbx + 0x28ull));                           /* 0001809650DC: lea rdx, [rbx + 0x28] */
    wr64((c->rsp + 0x30ull), (uint64_t)(c->rdx));                /* 0001809650E0: mov qword ptr [rsp + 0x30], rdx */
    SET64(c->rcx, (c->rbp + 0x28ull));                           /* 0001809650E5: lea rcx, [rbp + 0x28] */
    wr64((c->rsp + 0x28ull), (uint64_t)(c->rcx));                /* 0001809650E9: mov qword ptr [rsp + 0x28], rcx */
    SET64(c->rdx, c->rax);                                       /* 0001809650EE: mov rdx, rax */
    SET64(c->rcx, (c->rbp + 0x30ull));                           /* 0001809650F1: lea rcx, [rbp + 0x30] */
    wr64((c->rsp + 0x20ull), (uint64_t)(c->rcx));                /* 0001809650F5: mov qword ptr [rsp + 0x20], rcx */
    SET64(c->rcx, rd64((c->rdi + 0x30ull)));                     /* 0001809650FA: mov rcx, qword ptr [rdi + 0x30] */
    push64(c, 0x180965103ull); dispatch(c, 0x180962410ull); c->rip = 0x180965103ull; /* 0001809650FE: call 0x180962410 */
    dispatch(c, 0x18096546Dull);                                 /* 000180965103: jmp 0x18096546d */
}

/* Index 0x14 of the 0x180965490 switch. save-c1-85 stopped at jmp r8
 * 0x180964654 with rax=0x14 and r8=0x1809649A8. The arm ends at
 * 0x180964B34. 0x180964B39 is the next slot, hosted on its own. */
static unsigned flow49a8_logs;

static void block_1809649A8(CPU *c) {
    c->rip = 0x1809649A8ull;
    if (flow49a8_logs < 4) {
        ++flow49a8_logs;
        fprintf(stderr, "PREY_FLOW rip=0x1809649a8\n");
    }
    flags_logicz(c, rd8((c->rdi + 0x54ull)) & 0x1u, 1);          /* 0001809649A8: test byte ptr [rdi + 0x54], 1 */
    if (c->zf) { dispatch(c, 0x18096546Dull); return; }          /* 0001809649AC: je 0x18096546d */
    SET64(c->rcx, rd64(GVA(0x18276ED48)));                       /* 0001809649B2: mov rcx, qword ptr [rip + 0x1e0a38f] */
    SET32(c->rdx, rd32((c->rdx + 0x8ull)));                      /* 0001809649B9: mov edx, dword ptr [rdx + 8] */
    SET64(c->rax, rd64((c->rcx)));                               /* 0001809649BC: mov rax, qword ptr [rcx] */
    { uint64_t _ct = rd64((c->rax + 0x70ull)); push64(c, 0x1809649C2ull); dispatch(c, _ct); } c->rip = 0x1809649C2ull; /* 0001809649BF: call qword ptr [rax + 0x70] */
    SET64(c->r14, c->rax);                                       /* 0001809649C2: mov r14, rax */
    flags_logicz(c, c->rax & c->rax, 8);                         /* 0001809649C5: test rax, rax */
    if (c->zf) { dispatch(c, 0x18096546Dull); return; }          /* 0001809649C8: je 0x18096546d */
    SET64(c->rcx, rd64(GVA(0x18276ED48)));                       /* 0001809649CE: mov rcx, qword ptr [rip + 0x1e0a373] */
    SET32(c->rdx, rd32((c->rbx + 0x18ull)));                     /* 0001809649D5: mov edx, dword ptr [rbx + 0x18] */
    SET64(c->r8, rd64((c->rcx)));                                /* 0001809649D8: mov r8, qword ptr [rcx] */
    { uint64_t _ct = rd64((c->r8 + 0x70ull)); push64(c, 0x1809649DFull); dispatch(c, _ct); } c->rip = 0x1809649DFull; /* 0001809649DB: call qword ptr [r8 + 0x70] */
    flags_logicz(c, c->rax & c->rax, 8);                         /* 0001809649DF: test rax, rax */
    if (c->zf) goto L_0001809649F5;                              /* 0001809649E2: je 0x1809649f5 */
    SET64(c->rcx, c->rax);                                       /* 0001809649E4: mov rcx, rax */
    push64(c, 0x1809649ECull); dispatch(c, 0x1803EC200ull); c->rip = 0x1809649ECull; /* 0001809649E7: call 0x1803ec200 */
    SET64(c->rsi, c->rax);                                       /* 0001809649EC: mov rsi, rax */
    wr64((c->rbp + 0x38ull), (uint64_t)(c->rax));                /* 0001809649EF: mov qword ptr [rbp + 0x38], rax */
    goto L_0001809649FB;                                         /* 0001809649F3: jmp 0x1809649fb */
L_0001809649F5:
    c->rip = 0x1809649F5ull;
    SET32(c->rsi, flags_logicz(c, R32(c->rsi) ^ R32(c->rsi), 4)); /* 0001809649F5: xor esi, esi */
    wr64((c->rbp + 0x38ull), (uint64_t)(c->rsi));                /* 0001809649F7: mov qword ptr [rbp + 0x38], rsi */
L_0001809649FB:
    c->rip = 0x1809649FBull;
    SET64(c->rcx, c->r14);                                       /* 0001809649FB: mov rcx, r14 */
    push64(c, 0x180964A03ull); dispatch(c, 0x1803EC200ull); c->rip = 0x180964A03ull; /* 0001809649FE: call 0x1803ec200 */
    wr64((c->rbp + 0x30ull), (uint64_t)(c->rax));                /* 000180964A03: mov qword ptr [rbp + 0x30], rax */
    flags_logicz(c, c->rax & c->rax, 8);                         /* 000180964A07: test rax, rax */
    if (c->zf) goto L_000180964A83;                              /* 000180964A0A: je 0x180964a83 */
    SET32(c->rax, rd32((c->rbx + 0x10ull)));                     /* 000180964A0C: mov eax, dword ptr [rbx + 0x10] */
    SET32(c->rdx, (rd8((c->rdi + 0x50ull))));                    /* 000180964A0F: movzx edx, byte ptr [rdi + 0x50] */
    SET64(c->rcx, rd64((c->rdi + 0x30ull)));                     /* 000180964A13: mov rcx, qword ptr [rdi + 0x30] */
    wr32((c->rbp + 0x28ull), (uint32_t)(R32(c->rax)));           /* 000180964A17: mov dword ptr [rbp + 0x28], eax */
    push64(c, 0x180964A1Full); dispatch(c, 0x18092C940ull); c->rip = 0x180964A1Full; /* 000180964A1A: call 0x18092c940 */
    SET64(c->r8, rd64((c->rdi + 0x38ull)));                      /* 000180964A1F: mov r8, qword ptr [rdi + 0x38] */
    SET64(c->rcx, (c->rbx + 0x28ull));                           /* 000180964A23: lea rcx, [rbx + 0x28] */
    SET32(c->r9, 0x6u);                                          /* 000180964A27: mov r9d, 6 */
    flags_logicz(c, c->rsi & c->rsi, 8);                         /* 000180964A2D: test rsi, rsi */
    if (c->zf) goto L_000180964A60;                              /* 000180964A30: je 0x180964a60 */
    SET64(c->rdx, (c->rbp + 0x38ull));                           /* 000180964A32: lea rdx, [rbp + 0x38] */
    wr64((c->rsp + 0x38ull), (uint64_t)(c->rdx));                /* 000180964A36: mov qword ptr [rsp + 0x38], rdx */
    SET64(c->rdx, c->rax);                                       /* 000180964A3B: mov rdx, rax */
    wr64((c->rsp + 0x30ull), (uint64_t)(c->rcx));                /* 000180964A3E: mov qword ptr [rsp + 0x30], rcx */
    SET64(c->rcx, (c->rbp + 0x28ull));                           /* 000180964A43: lea rcx, [rbp + 0x28] */
    wr64((c->rsp + 0x28ull), (uint64_t)(c->rcx));                /* 000180964A47: mov qword ptr [rsp + 0x28], rcx */
    SET64(c->rcx, (c->rbp + 0x30ull));                           /* 000180964A4C: lea rcx, [rbp + 0x30] */
    wr64((c->rsp + 0x20ull), (uint64_t)(c->rcx));                /* 000180964A50: mov qword ptr [rsp + 0x20], rcx */
    SET64(c->rcx, rd64((c->rdi + 0x30ull)));                     /* 000180964A55: mov rcx, qword ptr [rdi + 0x30] */
    push64(c, 0x180964A5Eull); dispatch(c, 0x180962630ull); c->rip = 0x180964A5Eull; /* 000180964A59: call 0x180962630 */
    goto L_000180964A83;                                         /* 000180964A5E: jmp 0x180964a83 */
L_000180964A60:
    c->rip = 0x180964A60ull;
    wr64((c->rsp + 0x30ull), (uint64_t)(c->rcx));                /* 000180964A60: mov qword ptr [rsp + 0x30], rcx */
    SET64(c->rdx, c->rax);                                       /* 000180964A65: mov rdx, rax */
    SET64(c->rcx, (c->rbp + 0x28ull));                           /* 000180964A68: lea rcx, [rbp + 0x28] */
    wr64((c->rsp + 0x28ull), (uint64_t)(c->rcx));                /* 000180964A6C: mov qword ptr [rsp + 0x28], rcx */
    SET64(c->rcx, (c->rbp + 0x30ull));                           /* 000180964A71: lea rcx, [rbp + 0x30] */
    wr64((c->rsp + 0x20ull), (uint64_t)(c->rcx));                /* 000180964A75: mov qword ptr [rsp + 0x20], rcx */
    SET64(c->rcx, rd64((c->rdi + 0x30ull)));                     /* 000180964A7A: mov rcx, qword ptr [rdi + 0x30] */
    push64(c, 0x180964A83ull); dispatch(c, 0x180962250ull); c->rip = 0x180964A83ull; /* 000180964A7E: call 0x180962250 */
L_000180964A83:
    c->rip = 0x180964A83ull;
    SET64(c->rax, rd64((c->r14)));                               /* 000180964A83: mov rax, qword ptr [r14] */
    SET64(c->rcx, c->r14);                                       /* 000180964A86: mov rcx, r14 */
    { uint64_t _ct = rd64((c->rax + 0x38ull)); push64(c, 0x180964A8Cull); dispatch(c, _ct); } c->rip = 0x180964A8Cull; /* 000180964A89: call qword ptr [rax + 0x38] */
    flags_logicz(c, R32(c->rax) & 0x40010000u, 4);               /* 000180964A8C: test eax, 0x40010000 */
    if (c->zf) goto L_000180964B0A;                              /* 000180964A91: je 0x180964b0a */
    SET32(c->rax, rd32((c->rbx + 0x10ull)));                     /* 000180964A93: mov eax, dword ptr [rbx + 0x10] */
    SET32(c->rdx, (rd8((c->rdi + 0x50ull))));                    /* 000180964A96: movzx edx, byte ptr [rdi + 0x50] */
    SET64(c->rcx, rd64((c->rdi + 0x30ull)));                     /* 000180964A9A: mov rcx, qword ptr [rdi + 0x30] */
    wr32((c->rbp + 0x28ull), (uint32_t)(R32(c->rax)));           /* 000180964A9E: mov dword ptr [rbp + 0x28], eax */
    push64(c, 0x180964AA6ull); dispatch(c, 0x18092C940ull); c->rip = 0x180964AA6ull; /* 000180964AA1: call 0x18092c940 */
    SET64(c->r8, rd64((c->rdi + 0x38ull)));                      /* 000180964AA6: mov r8, qword ptr [rdi + 0x38] */
    SET64(c->rcx, (c->rbx + 0x28ull));                           /* 000180964AAA: lea rcx, [rbx + 0x28] */
    SET32(c->r9, 0xCu);                                          /* 000180964AAE: mov r9d, 0xc */
    flags_logicz(c, c->rsi & c->rsi, 8);                         /* 000180964AB4: test rsi, rsi */
    if (c->zf) goto L_000180964AE7;                              /* 000180964AB7: je 0x180964ae7 */
    SET64(c->rdx, (c->rbp + 0x38ull));                           /* 000180964AB9: lea rdx, [rbp + 0x38] */
    wr64((c->rsp + 0x38ull), (uint64_t)(c->rdx));                /* 000180964ABD: mov qword ptr [rsp + 0x38], rdx */
    SET64(c->rdx, c->rax);                                       /* 000180964AC2: mov rdx, rax */
    wr64((c->rsp + 0x30ull), (uint64_t)(c->rcx));                /* 000180964AC5: mov qword ptr [rsp + 0x30], rcx */
    SET64(c->rcx, (c->rbp + 0x28ull));                           /* 000180964ACA: lea rcx, [rbp + 0x28] */
    wr64((c->rsp + 0x28ull), (uint64_t)(c->rcx));                /* 000180964ACE: mov qword ptr [rsp + 0x28], rcx */
    SET64(c->rcx, (c->rbp + 0x30ull));                           /* 000180964AD3: lea rcx, [rbp + 0x30] */
    wr64((c->rsp + 0x20ull), (uint64_t)(c->rcx));                /* 000180964AD7: mov qword ptr [rsp + 0x20], rcx */
    SET64(c->rcx, rd64((c->rdi + 0x30ull)));                     /* 000180964ADC: mov rcx, qword ptr [rdi + 0x30] */
    push64(c, 0x180964AE5ull); dispatch(c, 0x180962630ull); c->rip = 0x180964AE5ull; /* 000180964AE0: call 0x180962630 */
    goto L_000180964B0A;                                         /* 000180964AE5: jmp 0x180964b0a */
L_000180964AE7:
    c->rip = 0x180964AE7ull;
    wr64((c->rsp + 0x30ull), (uint64_t)(c->rcx));                /* 000180964AE7: mov qword ptr [rsp + 0x30], rcx */
    SET64(c->rdx, c->rax);                                       /* 000180964AEC: mov rdx, rax */
    SET64(c->rcx, (c->rbp + 0x28ull));                           /* 000180964AEF: lea rcx, [rbp + 0x28] */
    wr64((c->rsp + 0x28ull), (uint64_t)(c->rcx));                /* 000180964AF3: mov qword ptr [rsp + 0x28], rcx */
    SET64(c->rcx, (c->rbp + 0x30ull));                           /* 000180964AF8: lea rcx, [rbp + 0x30] */
    wr64((c->rsp + 0x20ull), (uint64_t)(c->rcx));                /* 000180964AFC: mov qword ptr [rsp + 0x20], rcx */
    SET64(c->rcx, rd64((c->rdi + 0x30ull)));                     /* 000180964B01: mov rcx, qword ptr [rdi + 0x30] */
    push64(c, 0x180964B0Aull); dispatch(c, 0x180962250ull); c->rip = 0x180964B0Aull; /* 000180964B05: call 0x180962250 */
L_000180964B0A:
    c->rip = 0x180964B0Aull;
    SET64(c->rax, rd64((c->r14)));                               /* 000180964B0A: mov rax, qword ptr [r14] */
    SET64(c->rcx, c->r14);                                       /* 000180964B0D: mov rcx, r14 */
    { uint64_t _ct = rd64((c->rax + 0x60ull)); push64(c, 0x180964B13ull); dispatch(c, _ct); } c->rip = 0x180964B13ull; /* 000180964B10: call qword ptr [rax + 0x60] */
    flags_logicz(c, R8L(c->rax) & 0x1u, 1);                      /* 000180964B13: test al, 1 */
    if (c->zf) { dispatch(c, 0x18096546Dull); return; }          /* 000180964B15: je 0x18096546d */
    SET32(c->rax, rd32((c->rbx + 0x10ull)));                     /* 000180964B1B: mov eax, dword ptr [rbx + 0x10] */
    SET32(c->rdx, (rd8((c->rdi + 0x50ull))));                    /* 000180964B1E: movzx edx, byte ptr [rdi + 0x50] */
    SET64(c->rcx, rd64((c->rdi + 0x30ull)));                     /* 000180964B22: mov rcx, qword ptr [rdi + 0x30] */
    wr32((c->rbp + 0x28ull), (uint32_t)(R32(c->rax)));           /* 000180964B26: mov dword ptr [rbp + 0x28], eax */
    push64(c, 0x180964B2Eull); dispatch(c, 0x18092C940ull); c->rip = 0x180964B2Eull; /* 000180964B29: call 0x18092c940 */
    SET32(c->r9, 0x12u);                                         /* 000180964B2E: mov r9d, 0x12 */
    flow_join_50CF(c);                                           /* 000180964B34: jmp 0x1809650cf */
}

/* Index 0x18 of the same switch. save-c1-86 stopped at jmp r8
 * 0x180964654 with rax=0x18 and r8=0x180964B39. Ends at 0x180964C32.
 * 0x180964C37 is the next slot and stays unhosted. */
static unsigned flow4b39_logs;

static void block_180964B39(CPU *c) {
    c->rip = 0x180964B39ull;
    if (flow4b39_logs < 4) {
        ++flow4b39_logs;
        fprintf(stderr, "PREY_FLOW rip=0x180964b39\n");
    }
    flags_logicz(c, rd8((c->rdi + 0x54ull)) & 0x1u, 1);          /* 000180964B39: test byte ptr [rdi + 0x54], 1 */
    if (c->zf) { dispatch(c, 0x18096546Dull); return; }          /* 000180964B3D: je 0x18096546d */
    SET64(c->rcx, rd64(GVA(0x18276ED48)));                       /* 000180964B43: mov rcx, qword ptr [rip + 0x1e0a1fe] */
    SET32(c->rdx, rd32((c->rdx + 0x8ull)));                      /* 000180964B4A: mov edx, dword ptr [rdx + 8] */
    SET64(c->rax, rd64((c->rcx)));                               /* 000180964B4D: mov rax, qword ptr [rcx] */
    { uint64_t _ct = rd64((c->rax + 0x70ull)); push64(c, 0x180964B53ull); dispatch(c, _ct); } c->rip = 0x180964B53ull; /* 000180964B50: call qword ptr [rax + 0x70] */
    SET64(c->rsi, c->rax);                                       /* 000180964B53: mov rsi, rax */
    flags_logicz(c, c->rax & c->rax, 8);                         /* 000180964B56: test rax, rax */
    if (c->zf) { dispatch(c, 0x18096546Dull); return; }          /* 000180964B59: je 0x18096546d */
    SET64(c->rcx, c->rax);                                       /* 000180964B5F: mov rcx, rax */
    push64(c, 0x180964B67ull); dispatch(c, 0x1803EC200ull); c->rip = 0x180964B67ull; /* 000180964B62: call 0x1803ec200 */
    wr64((c->rbp + 0x30ull), (uint64_t)(c->rax));                /* 000180964B67: mov qword ptr [rbp + 0x30], rax */
    flags_logicz(c, c->rax & c->rax, 8);                         /* 000180964B6B: test rax, rax */
    if (c->zf) goto L_000180964BB4;                              /* 000180964B6E: je 0x180964bb4 */
    SET32(c->rcx, rd32((c->rbx + 0x10ull)));                     /* 000180964B70: mov ecx, dword ptr [rbx + 0x10] */
    SET32(c->rdx, (rd8((c->rdi + 0x50ull))));                    /* 000180964B73: movzx edx, byte ptr [rdi + 0x50] */
    wr32((c->rbp + 0x28ull), (uint32_t)(R32(c->rcx)));           /* 000180964B77: mov dword ptr [rbp + 0x28], ecx */
    SET64(c->rcx, rd64((c->rdi + 0x30ull)));                     /* 000180964B7A: mov rcx, qword ptr [rdi + 0x30] */
    push64(c, 0x180964B83ull); dispatch(c, 0x18092C940ull); c->rip = 0x180964B83ull; /* 000180964B7E: call 0x18092c940 */
    SET64(c->r8, rd64((c->rdi + 0x38ull)));                      /* 000180964B83: mov r8, qword ptr [rdi + 0x38] */
    SET64(c->rcx, (c->rbx + 0x28ull));                           /* 000180964B87: lea rcx, [rbx + 0x28] */
    wr64((c->rsp + 0x30ull), (uint64_t)(c->rcx));                /* 000180964B8B: mov qword ptr [rsp + 0x30], rcx */
    SET32(c->r9, 0xAu);                                          /* 000180964B90: mov r9d, 0xa */
    SET64(c->rcx, (c->rbp + 0x28ull));                           /* 000180964B96: lea rcx, [rbp + 0x28] */
    SET64(c->rdx, c->rax);                                       /* 000180964B9A: mov rdx, rax */
    wr64((c->rsp + 0x28ull), (uint64_t)(c->rcx));                /* 000180964B9D: mov qword ptr [rsp + 0x28], rcx */
    SET64(c->rcx, (c->rbp + 0x30ull));                           /* 000180964BA2: lea rcx, [rbp + 0x30] */
    wr64((c->rsp + 0x20ull), (uint64_t)(c->rcx));                /* 000180964BA6: mov qword ptr [rsp + 0x20], rcx */
    SET64(c->rcx, rd64((c->rdi + 0x30ull)));                     /* 000180964BAB: mov rcx, qword ptr [rdi + 0x30] */
    push64(c, 0x180964BB4ull); dispatch(c, 0x180962250ull); c->rip = 0x180964BB4ull; /* 000180964BAF: call 0x180962250 */
L_000180964BB4:
    c->rip = 0x180964BB4ull;
    SET64(c->rax, rd64((c->rsi)));                               /* 000180964BB4: mov rax, qword ptr [rsi] */
    SET64(c->rcx, c->rsi);                                       /* 000180964BB7: mov rcx, rsi */
    { uint64_t _ct = rd64((c->rax + 0x38ull)); push64(c, 0x180964BBDull); dispatch(c, _ct); } c->rip = 0x180964BBDull; /* 000180964BBA: call qword ptr [rax + 0x38] */
    flags_logicz(c, R32(c->rax) & 0x40010000u, 4);               /* 000180964BBD: test eax, 0x40010000 */
    if (c->zf) goto L_000180964C08;                              /* 000180964BC2: je 0x180964c08 */
    SET32(c->rax, rd32((c->rbx + 0x10ull)));                     /* 000180964BC4: mov eax, dword ptr [rbx + 0x10] */
    SET32(c->rdx, (rd8((c->rdi + 0x50ull))));                    /* 000180964BC7: movzx edx, byte ptr [rdi + 0x50] */
    SET64(c->rcx, rd64((c->rdi + 0x30ull)));                     /* 000180964BCB: mov rcx, qword ptr [rdi + 0x30] */
    wr32((c->rbp + 0x28ull), (uint32_t)(R32(c->rax)));           /* 000180964BCF: mov dword ptr [rbp + 0x28], eax */
    push64(c, 0x180964BD7ull); dispatch(c, 0x18092C940ull); c->rip = 0x180964BD7ull; /* 000180964BD2: call 0x18092c940 */
    SET64(c->r8, rd64((c->rdi + 0x38ull)));                      /* 000180964BD7: mov r8, qword ptr [rdi + 0x38] */
    SET64(c->rcx, (c->rbx + 0x28ull));                           /* 000180964BDB: lea rcx, [rbx + 0x28] */
    wr64((c->rsp + 0x30ull), (uint64_t)(c->rcx));                /* 000180964BDF: mov qword ptr [rsp + 0x30], rcx */
    SET32(c->r9, 0x10u);                                         /* 000180964BE4: mov r9d, 0x10 */
    SET64(c->rcx, (c->rbp + 0x28ull));                           /* 000180964BEA: lea rcx, [rbp + 0x28] */
    SET64(c->rdx, c->rax);                                       /* 000180964BEE: mov rdx, rax */
    wr64((c->rsp + 0x28ull), (uint64_t)(c->rcx));                /* 000180964BF1: mov qword ptr [rsp + 0x28], rcx */
    SET64(c->rcx, (c->rbp + 0x30ull));                           /* 000180964BF6: lea rcx, [rbp + 0x30] */
    wr64((c->rsp + 0x20ull), (uint64_t)(c->rcx));                /* 000180964BFA: mov qword ptr [rsp + 0x20], rcx */
    SET64(c->rcx, rd64((c->rdi + 0x30ull)));                     /* 000180964BFF: mov rcx, qword ptr [rdi + 0x30] */
    push64(c, 0x180964C08ull); dispatch(c, 0x180962250ull); c->rip = 0x180964C08ull; /* 000180964C03: call 0x180962250 */
L_000180964C08:
    c->rip = 0x180964C08ull;
    SET64(c->rax, rd64((c->rsi)));                               /* 000180964C08: mov rax, qword ptr [rsi] */
    SET64(c->rcx, c->rsi);                                       /* 000180964C0B: mov rcx, rsi */
    { uint64_t _ct = rd64((c->rax + 0x60ull)); push64(c, 0x180964C11ull); dispatch(c, _ct); } c->rip = 0x180964C11ull; /* 000180964C0E: call qword ptr [rax + 0x60] */
    flags_logicz(c, R8L(c->rax) & 0x1u, 1);                      /* 000180964C11: test al, 1 */
    if (c->zf) { dispatch(c, 0x18096546Dull); return; }          /* 000180964C13: je 0x18096546d */
    SET32(c->rax, rd32((c->rbx + 0x10ull)));                     /* 000180964C19: mov eax, dword ptr [rbx + 0x10] */
    SET32(c->rdx, (rd8((c->rdi + 0x50ull))));                    /* 000180964C1C: movzx edx, byte ptr [rdi + 0x50] */
    SET64(c->rcx, rd64((c->rdi + 0x30ull)));                     /* 000180964C20: mov rcx, qword ptr [rdi + 0x30] */
    wr32((c->rbp + 0x28ull), (uint32_t)(R32(c->rax)));           /* 000180964C24: mov dword ptr [rbp + 0x28], eax */
    push64(c, 0x180964C2Cull); dispatch(c, 0x18092C940ull); c->rip = 0x180964C2Cull; /* 000180964C27: call 0x18092c940 */
    SET32(c->r9, 0x16u);                                         /* 000180964C2C: mov r9d, 0x16 */
    flow_join_50CF(c);                                           /* 000180964C32: jmp 0x1809650cf */
}

/* Index 0x1e of the same switch. save-c1-87 stopped at jmp r8
 * 0x180964654 with rax=0x1e and r8=0x1809651BA. The arm loops rsi
 * from 0 to 1 and joins the real epilogue. 0x18096530C is the next
 * slot and is already hosted on its own. */
static unsigned flow51ba_logs;

static void block_1809651BA(CPU *c) {
    c->rip = 0x1809651BAull;
    if (flow51ba_logs < 4) {
        ++flow51ba_logs;
        fprintf(stderr, "PREY_FLOW rip=0x1809651ba\n");
    }
    SET64(c->rbx, rd64((c->rdx + 0x10ull)));                     /* 0001809651BA: mov rbx, qword ptr [rdx + 0x10] */
    SET32(c->rdx, (rd8((c->rdi + 0x50ull))));                    /* 0001809651BE: movzx edx, byte ptr [rdi + 0x50] */
    SET64(c->rcx, rd64((c->rdi + 0x30ull)));                     /* 0001809651C2: mov rcx, qword ptr [rdi + 0x30] */
    push64(c, 0x1809651CBull); dispatch(c, 0x18092C940ull); c->rip = 0x1809651CBull; /* 0001809651C6: call 0x18092c940 */
    SET64(c->r14, rd64((c->rdi + 0x38ull)));                     /* 0001809651CB: mov r14, qword ptr [rdi + 0x38] */
    SET64(c->r12, c->rax);                                       /* 0001809651CF: mov r12, rax */
    SET64(c->r15, rd64((c->rdi + 0x30ull)));                     /* 0001809651D2: mov r15, qword ptr [rdi + 0x30] */
    SET32(c->rsi, flags_logicz(c, R32(c->rsi) ^ R32(c->rsi), 4)); /* 0001809651D6: xor esi, esi */
L_0001809651D8:
    c->rip = 0x1809651D8ull;
    flags_sub(c, c->rsi, 0x1ull, 8);                             /* 0001809651D8: cmp rsi, 1 */
    if (!c->zf) goto L_0001809651E7;                             /* 0001809651DC: jne 0x1809651e7 */
    flags_sub(c, rd8(GVA(0x18224DC2A)), 0x0u, 1);                /* 0001809651DE: cmp byte ptr [rip + 0x18e8a45], 0 */
    goto L_000180965200;                                         /* 0001809651E5: jmp 0x180965200 */
L_0001809651E7:
    c->rip = 0x1809651E7ull;
    flags_logicz(c, c->rsi & c->rsi, 8);                         /* 0001809651E7: test rsi, rsi */
    if (!c->zf) goto L_0001809652FA;                             /* 0001809651EA: jne 0x1809652fa */
    flags_sub(c, rd8((c->r15 + 0xB9ull)), R8L(c->rsi), 1);       /* 0001809651F0: cmp byte ptr [r15 + 0xb9], sil */
    if (!c->zf) goto L_000180965206;                             /* 0001809651F7: jne 0x180965206 */
    flags_sub(c, rd8(GVA(0x18224DB80)), R8L(c->rsi), 1);         /* 0001809651F9: cmp byte ptr [rip + 0x18e8980], sil */
L_000180965200:
    c->rip = 0x180965200ull;
    if (c->zf) goto L_0001809652FA;                              /* 000180965200: je 0x1809652fa */
L_000180965206:
    c->rip = 0x180965206ull;
    SET64(c->rax, rd64((c->r12 + c->rsi*8 + 0x8ull)));           /* 000180965206: mov rax, qword ptr [r12 + rsi*8 + 8] */
    flags_logicz(c, c->rax & c->rax, 8);                         /* 00018096520B: test rax, rax */
    if (c->zf) goto L_0001809652FA;                              /* 00018096520E: je 0x1809652fa */
    SET64(c->rdx, rd64((c->rax + 0x100ull)));                    /* 000180965214: mov rdx, qword ptr [rax + 0x100] */
    flags_logicz(c, c->rdx & c->rdx, 8);                         /* 00018096521B: test rdx, rdx */
    if (c->zf) goto L_0001809652FA;                              /* 00018096521E: je 0x1809652fa */
    SET64(c->rdi, rd64((c->r15 + 0x8ull)));                      /* 000180965224: mov rdi, qword ptr [r15 + 8] */
    SET64(c->rcx, c->rdi);                                       /* 000180965228: mov rcx, rdi */
    SET64(c->rax, rd64((c->rdi)));                               /* 00018096522B: mov rax, qword ptr [rdi] */
    { uint64_t _ct = rd64((c->rax + 0x80ull)); push64(c, 0x180965234ull); dispatch(c, _ct); } c->rip = 0x180965234ull; /* 00018096522E: call qword ptr [rax + 0x80] */
    flags_logicz(c, R32(c->rax) & R32(c->rax), 4);               /* 000180965234: test eax, eax */
    if (c->zf) goto L_0001809652FA;                              /* 000180965236: je 0x1809652fa */
    wr32((c->rbp + (int64_t)(-64)), (uint32_t)(0x6u));           /* 00018096523C: mov dword ptr [rbp - 0x40], 6 */
    wr64((c->rbp + (int64_t)(-56)), (uint64_t)(c->r14));         /* 000180965243: mov qword ptr [rbp - 0x38], r14 */
    flags_logicz(c, c->r14 & c->r14, 8);                         /* 000180965247: test r14, r14 */
    if (c->zf) goto L_000180965255;                              /* 00018096524A: je 0x180965255 */
    SET64(c->rax, rd64((c->r14)));                               /* 00018096524C: mov rax, qword ptr [r14] */
    SET64(c->rcx, c->r14);                                       /* 00018096524F: mov rcx, r14 */
    { uint64_t _ct = rd64((c->rax + 0x10ull)); push64(c, 0x180965255ull); dispatch(c, _ct); } c->rip = 0x180965255ull; /* 000180965252: call qword ptr [rax + 0x10] */
L_000180965255:
    c->rip = 0x180965255ull;
    SET64(c->rax, rd64((c->rdi)));                               /* 000180965255: mov rax, qword ptr [rdi] */
    SET64(c->rdx, (c->rbp + (int64_t)(-64)));                    /* 000180965258: lea rdx, [rbp - 0x40] */
    SET64(c->rcx, c->rdi);                                       /* 00018096525C: mov rcx, rdi */
    { uint64_t _ct = rd64((c->rax + 0xD8ull)); push64(c, 0x180965265ull); dispatch(c, _ct); } c->rip = 0x180965265ull; /* 00018096525F: call qword ptr [rax + 0xd8] */
    SET32(c->rax, rd32((c->rbp + (int64_t)(-64))));              /* 000180965265: mov eax, dword ptr [rbp - 0x40] */
    flags_sub(c, R32(c->rax), 0x6u, 4);                          /* 000180965268: cmp eax, 6 */
    if (!c->zf) goto L_00018096527E;                             /* 00018096526B: jne 0x18096527e */
    SET64(c->rcx, rd64((c->rbp + (int64_t)(-56))));              /* 00018096526D: mov rcx, qword ptr [rbp - 0x38] */
    flags_logicz(c, c->rcx & c->rcx, 8);                         /* 000180965271: test rcx, rcx */
    if (c->zf) goto L_00018096529C;                              /* 000180965274: je 0x18096529c */
    SET64(c->rax, rd64((c->rcx)));                               /* 000180965276: mov rax, qword ptr [rcx] */
    { uint64_t _ct = rd64((c->rax + 0x18ull)); push64(c, 0x18096527Cull); dispatch(c, _ct); } c->rip = 0x18096527Cull; /* 000180965279: call qword ptr [rax + 0x18] */
    goto L_00018096529C;                                         /* 00018096527C: jmp 0x18096529c */
L_00018096527E:
    c->rip = 0x18096527Eull;
    flags_sub(c, R32(c->rax), 0x7u, 4);                          /* 00018096527E: cmp eax, 7 */
    if (!c->zf) goto L_00018096529C;                             /* 000180965281: jne 0x18096529c */
    SET64(c->rdx, rd64((c->rbp + (int64_t)(-56))));              /* 000180965283: mov rdx, qword ptr [rbp - 0x38] */
    flags_logicz(c, c->rdx & c->rdx, 8);                         /* 000180965287: test rdx, rdx */
    if (c->zf) goto L_00018096529C;                              /* 00018096528A: je 0x18096529c */
    SET64(c->rcx, rd64(GVA(0x18224D9C0)));                       /* 00018096528C: mov rcx, qword ptr [rip + 0x18e872d] */
    SET64(c->rax, rd64((c->rcx)));                               /* 000180965293: mov rax, qword ptr [rcx] */
    { uint64_t _ct = rd64((c->rax + 0xC0ull)); push64(c, 0x18096529Cull); dispatch(c, _ct); } c->rip = 0x18096529Cull; /* 000180965296: call qword ptr [rax + 0xc0] */
L_00018096529C:
    c->rip = 0x18096529Cull;
    SET64(c->rax, rd64((c->rdi)));                               /* 00018096529C: mov rax, qword ptr [rdi] */
    SET64(c->rdx, (c->rbp + (int64_t)(-64)));                    /* 00018096529F: lea rdx, [rbp - 0x40] */
    SET64(c->rcx, c->rdi);                                       /* 0001809652A3: mov rcx, rdi */
    wr32((c->rbp + (int64_t)(-64)), (uint32_t)(0x3u));           /* 0001809652A6: mov dword ptr [rbp - 0x40], 3 */
    wr64((c->rbp + (int64_t)(-56)), (uint64_t)(c->rbx));         /* 0001809652AD: mov qword ptr [rbp - 0x38], rbx */
    { uint64_t _ct = rd64((c->rax + 0xD8ull)); push64(c, 0x1809652B7ull); dispatch(c, _ct); } c->rip = 0x1809652B7ull; /* 0001809652B1: call qword ptr [rax + 0xd8] */
    SET32(c->rax, rd32((c->rbp + (int64_t)(-64))));              /* 0001809652B7: mov eax, dword ptr [rbp - 0x40] */
    flags_sub(c, R32(c->rax), 0x6u, 4);                          /* 0001809652BA: cmp eax, 6 */
    if (!c->zf) goto L_0001809652D0;                             /* 0001809652BD: jne 0x1809652d0 */
    SET64(c->rcx, rd64((c->rbp + (int64_t)(-56))));              /* 0001809652BF: mov rcx, qword ptr [rbp - 0x38] */
    flags_logicz(c, c->rcx & c->rcx, 8);                         /* 0001809652C3: test rcx, rcx */
    if (c->zf) goto L_0001809652EE;                              /* 0001809652C6: je 0x1809652ee */
    SET64(c->rax, rd64((c->rcx)));                               /* 0001809652C8: mov rax, qword ptr [rcx] */
    { uint64_t _ct = rd64((c->rax + 0x18ull)); push64(c, 0x1809652CEull); dispatch(c, _ct); } c->rip = 0x1809652CEull; /* 0001809652CB: call qword ptr [rax + 0x18] */
    goto L_0001809652EE;                                         /* 0001809652CE: jmp 0x1809652ee */
L_0001809652D0:
    c->rip = 0x1809652D0ull;
    flags_sub(c, R32(c->rax), 0x7u, 4);                          /* 0001809652D0: cmp eax, 7 */
    if (!c->zf) goto L_0001809652EE;                             /* 0001809652D3: jne 0x1809652ee */
    SET64(c->rdx, rd64((c->rbp + (int64_t)(-56))));              /* 0001809652D5: mov rdx, qword ptr [rbp - 0x38] */
    flags_logicz(c, c->rdx & c->rdx, 8);                         /* 0001809652D9: test rdx, rdx */
    if (c->zf) goto L_0001809652EE;                              /* 0001809652DC: je 0x1809652ee */
    SET64(c->rcx, rd64(GVA(0x18224D9C0)));                       /* 0001809652DE: mov rcx, qword ptr [rip + 0x18e86db] */
    SET64(c->rax, rd64((c->rcx)));                               /* 0001809652E5: mov rax, qword ptr [rcx] */
    { uint64_t _ct = rd64((c->rax + 0xC0ull)); push64(c, 0x1809652EEull); dispatch(c, _ct); } c->rip = 0x1809652EEull; /* 0001809652E8: call qword ptr [rax + 0xc0] */
L_0001809652EE:
    c->rip = 0x1809652EEull;
    SET64(c->rax, rd64((c->rdi)));                               /* 0001809652EE: mov rax, qword ptr [rdi] */
    SET64(c->rcx, c->rdi);                                       /* 0001809652F1: mov rcx, rdi */
    { uint64_t _ct = rd64((c->rax + 0x88ull)); push64(c, 0x1809652FAull); dispatch(c, _ct); } c->rip = 0x1809652FAull; /* 0001809652F4: call qword ptr [rax + 0x88] */
L_0001809652FA:
    c->rip = 0x1809652FAull;
    SET64(c->rsi, flags_incs(c, c->rsi, 8));                     /* 0001809652FA: inc rsi */
    flags_sub(c, c->rsi, 0x2ull, 8);                             /* 0001809652FD: cmp rsi, 2 */
    if ((c->sf != c->of)) goto L_0001809651D8;                   /* 000180965301: jl 0x1809651d8 */
    dispatch(c, 0x18096546Dull);                                 /* 000180965307: jmp 0x18096546d */
}

/* Mapped slot 5 of the byte-map switch whose jmp r8 is at 0x181611854.
 * Pasted after jmp 0x181611C4A inside L_000181611997. 0x181611B09 belongs
 * to this arm. 0x181611B39 is the next case. 0x181611C4A is real. */
static unsigned kind9ef_logs;

static void block_1816119EF(CPU *c) {
    c->rip = 0x1816119EFull;
    if (kind9ef_logs < 4) {
        ++kind9ef_logs;
        fprintf(stderr, "PREY_KIND rip=0x1816119ef\n");
    }
    SET64(c->rbx, rd64((c->rdx + 0x8ull)));
    SET64(c->rdx, GVA(0x181CCA590));
    SET64(c->rcx, c->rbx);
    { uint64_t _ct = rd64(GVA(0x181C744A8)); push64(c, 0x181611A03ull); dispatch(c, _ct); } c->rip = 0x181611A03ull;
    flags_logicz(c, R32(c->rax) & R32(c->rax), 4);
    if (!c->zf) goto L_000181611A26;
    SET64(c->rcx, rd64((c->rdi + 0x38ull)));
    SET64(c->rdx, GVA(0x181E01FD8));
    SET8L(c->r8, 0x1u);
    wr8((c->rdi + 0xE7Dull), (uint8_t)(0x1u));
    push64(c, 0x181611A21ull); dispatch(c, 0x18147DF50ull); c->rip = 0x181611A21ull;
    goto L_000181611B09;
L_000181611A26:
    c->rip = 0x181611A26ull;
    SET64(c->rdx, GVA(0x181E62EF8));
    SET64(c->rcx, c->rbx);
    { uint64_t _ct = rd64(GVA(0x181C744A8)); push64(c, 0x181611A36ull); dispatch(c, _ct); } c->rip = 0x181611A36ull;
    flags_logicz(c, R32(c->rax) & R32(c->rax), 4);
    if (!c->zf) goto L_000181611A45;
    wr8((c->rdi + 0xE7Dull), (uint8_t)(R8L(c->rax)));
    goto L_000181611B09;
L_000181611A45:
    c->rip = 0x181611A45ull;
    SET64(c->rdx, GVA(0x181E62F08));
    SET64(c->rcx, c->rbx);
    { uint64_t _ct = rd64(GVA(0x181C744A8)); push64(c, 0x181611A55ull); dispatch(c, _ct); } c->rip = 0x181611A55ull;
    flags_logicz(c, R32(c->rax) & R32(c->rax), 4);
    if (!c->zf) goto L_000181611A65;
    wr8((c->rdi + 0xE7Aull), (uint8_t)(0x1u));
    goto L_000181611B09;
L_000181611A65:
    c->rip = 0x181611A65ull;
    SET64(c->rdx, GVA(0x181E62F18));
    SET64(c->rcx, c->rbx);
    { uint64_t _ct = rd64(GVA(0x181C744A8)); push64(c, 0x181611A75ull); dispatch(c, _ct); } c->rip = 0x181611A75ull;
    flags_logicz(c, R32(c->rax) & R32(c->rax), 4);
    if (!c->zf) goto L_000181611A84;
    wr8((c->rdi + 0xE7Aull), (uint8_t)(R8L(c->rax)));
    goto L_000181611B09;
L_000181611A84:
    c->rip = 0x181611A84ull;
    SET64(c->rdx, GVA(0x181CB0F18));
    SET64(c->rcx, c->rbx);
    { uint64_t _ct = rd64(GVA(0x181C744A8)); push64(c, 0x181611A94ull); dispatch(c, _ct); } c->rip = 0x181611A94ull;
    flags_logicz(c, R32(c->rax) & R32(c->rax), 4);
    if (!c->zf) goto L_000181611AA4;
    SET32(c->rdx, flags_logicz(c, R32(c->rdx) ^ R32(c->rdx), 4));
    SET64(c->rcx, c->rdi);
    push64(c, 0x181611AA2ull); dispatch(c, 0x181611FD0ull); c->rip = 0x181611AA2ull;
    goto L_000181611B09;
L_000181611AA4:
    c->rip = 0x181611AA4ull;
    SET64(c->rdx, GVA(0x181E62F28));
    SET64(c->rcx, c->rbx);
    { uint64_t _ct = rd64(GVA(0x181C744A8)); push64(c, 0x181611AB4ull); dispatch(c, _ct); } c->rip = 0x181611AB4ull;
    flags_logicz(c, R32(c->rax) & R32(c->rax), 4);
    if (!c->zf) goto L_000181611AC2;
    SET64(c->rcx, c->rdi);
    push64(c, 0x181611AC0ull); dispatch(c, 0x181610870ull); c->rip = 0x181611AC0ull;
    goto L_000181611B09;
L_000181611AC2:
    c->rip = 0x181611AC2ull;
    SET64(c->rdx, GVA(0x181E62F38));
    SET64(c->rcx, c->rbx);
    { uint64_t _ct = rd64(GVA(0x181C744A8)); push64(c, 0x181611AD2ull); dispatch(c, _ct); } c->rip = 0x181611AD2ull;
    flags_logicz(c, R32(c->rax) & R32(c->rax), 4);
    if (!c->zf) goto L_000181611AEA;
    SET64(c->rcx, (c->rdi + 0x1B0ull));
    wr8((c->rdi + 0xE81ull), (uint8_t)(R8L(c->rax)));
    push64(c, 0x181611AE8ull); dispatch(c, 0x181370370ull); c->rip = 0x181611AE8ull;
    goto L_000181611B09;
L_000181611AEA:
    c->rip = 0x181611AEAull;
    SET64(c->rdx, GVA(0x181CADF50));
    SET64(c->rcx, c->rbx);
    { uint64_t _ct = rd64(GVA(0x181C744A8)); push64(c, 0x181611AFAull); dispatch(c, _ct); } c->rip = 0x181611AFAull;
    flags_logicz(c, R32(c->rax) & R32(c->rax), 4);
    if (!c->zf) goto L_000181611B09;
    { XMM _s = c->xmm[1]; c->xmm[1].u64[0] ^= _s.u64[0]; c->xmm[1].u64[1] ^= _s.u64[1]; }
    SET64(c->rcx, c->rdi);
    push64(c, 0x181611B09ull); dispatch(c, 0x181614380ull); c->rip = 0x181611B09ull;
L_000181611B09:
    c->rip = 0x181611B09ull;
    SET64(c->rdx, GVA(0x181CA410C));
    SET64(c->rcx, c->rbx);
    { uint64_t _ct = rd64(GVA(0x181C744A8)); push64(c, 0x181611B19ull); dispatch(c, _ct); } c->rip = 0x181611B19ull;
    flags_logicz(c, R32(c->rax) & R32(c->rax), 4);
    if (c->zf) { dispatch(c, 0x181611C4Aull); return; }
    SET64(c->rcx, rd64((c->rdi + 0x38ull)));
    SET64(c->rdx, GVA(0x181CA410C));
    SET8L(c->r8, 0x1u);
    push64(c, 0x181611B34ull); dispatch(c, 0x18147DF50ull); c->rip = 0x181611B34ull;
    dispatch(c, 0x181611C4Aull);
}

/* Mapped slot 0xA of the byte-map switch whose jmp r8 is at 0x18096E954.
 * Pasted after jmp 0x180970BF5 inside L_0001809705D6. The 0x1809709DE tail
 * belongs to this arm. 0x1809709FD is the next case. 0x180970BF5 is real. */
static unsigned ent878_logs;

static void block_180970878(CPU *c) {
    c->rip = 0x180970878ull;
    if (ent878_logs < 4) {
        ++ent878_logs;
        fprintf(stderr, "PREY_ENT rip=0x180970878\n");
    }
    SET64(c->rcx, rd64((c->rdx + 0x8ull)));
    flags_logicz(c, c->rcx & c->rcx, 8);
    if (c->zf) { dispatch(c, 0x180970BF5ull); return; }
    c->xmm[0] = rdxm(GVA(0x181C7EB10));
    SET64(c->rax, (c->rbp + 0x100ull));
    SET32(c->rbx, flags_logicz(c, R32(c->rbx) ^ R32(c->rbx), 4));
    wr64((c->rbp + 0xE8ull), (uint64_t)(c->rax));
    SET64(c->rax, rd64((c->rcx)));
    SET64(c->rdx, (c->rbp + 0x100ull));
    wrxm((c->rbp + 0xC0ull), c->xmm[0]);
    SET32(c->r12, 0x1u);
    { XMM _s = c->xmm[0]; c->xmm[0].u64[0] ^= _s.u64[0]; c->xmm[0].u64[1] ^= _s.u64[1]; }
    wr32((c->rbp + 0x60ull), (uint32_t)(0x6u));
    wr32((c->rbp + 0x70ull), (uint32_t)(0xFFBFFFFFu));
    wr32((c->rbp + 0x88ull), (uint32_t)(0xFFBFFFFFu));
    wr32((c->rbp + 0x8Cull), (uint32_t)(0xFFBFFFFFu));
    wr32((c->rbp + 0x64ull), (uint32_t)(0x80000000u));
    wr32((c->rbp + 0x68ull), (uint32_t)(0x80000000u));
    wr32((c->rbp + 0xB4ull), (uint32_t)(0xFFBFFFFFu));
    wr32((c->rbp + 0xB8ull), (uint32_t)(0xFFBFFFFFu));
    wr32((c->rbp + 0xD0ull), (uint32_t)(0x80000000u));
    wr64((c->rbp + 0xD8ull), (uint64_t)(0xFFFFFFFFFFFFFFFFull));
    wr32((c->rbp + 0xBCull), (uint32_t)(0xFFBFFFFFu));
    wr32((c->rbp + 0xA0ull), (uint32_t)(0x80000000u));
    wr32((c->rbp + 0xE0ull), (uint32_t)(0x80000000u));
    wr32((c->rbp + 0xF4ull), (uint32_t)(0xFFBFFFFFu));
    wr32((c->rbp + 0xFCull), (uint32_t)(0x80000000u));
    wrxm((c->rbp + 0x90ull), c->xmm[0]);
    wr32((c->rbp + 0x6Cull), (uint32_t)(R32(c->r12)));
    wr32((c->rbp + 0xF8ull), (uint32_t)(R32(c->rbx)));
    wr32((c->rbp + 0xACull), (uint32_t)(R32(c->rbx)));
    wr32((c->rbp + 0xA4ull), (uint32_t)(R32(c->rbx)));
    wr32((c->rbp + 0xB0ull), (uint32_t)(0xFFFFFFFFu));
    wr32((c->rbp + 0xA8ull), (uint32_t)(0xFFFFFFFFu));
    { uint64_t _ct = rd64((c->rax + 0xE8ull)); push64(c, 0x18097097Bull); dispatch(c, _ct); } c->rip = 0x18097097Bull;
    SET64(c->rcx, rd64((c->rsi + 0x30ull)));
    wr32((c->rbp + 0xF0ull), (uint32_t)(R32(c->rax)));
    SET64(c->rax, rd64((c->rcx)));
    { uint64_t _ct = rd64((c->rax + 0x3E0ull)); push64(c, 0x18097098Eull); dispatch(c, _ct); } c->rip = 0x18097098Eull;
    flags_sub(c, rd32((c->rsi + 0x48ull)), 0x7530u, 4);
    SET64(c->rbx, c->rax);
    if ((c->sf != c->of)) goto L_0001809709DE;
    flags_logicz(c, c->rax & c->rax, 8);
    if (c->zf) goto L_0001809709DE;
    flags_sub(c, c->rax, rd64((c->rsi + 0x30ull)), 8);
    if (c->zf) goto L_0001809709DE;
    SET64(c->rdx, rd64((c->rax)));
    SET64(c->rcx, c->rax);
    { uint64_t _ct = rd64((c->rdx + 0x228ull)); push64(c, 0x1809709B1ull); dispatch(c, _ct); } c->rip = 0x1809709B1ull;
    flags_logicz(c, c->rax & c->rax, 8);
    if (c->zf) goto L_0001809709DE;
    SET32(c->rax, rd32((c->rsi + 0x48ull)));
    SET64(c->rcx, c->rbx);
    wr32((c->rbp + 0x64ull), (uint32_t)(R32(c->rax)));
    SET64(c->rax, rd64((c->rbx)));
    { uint64_t _ct = rd64((c->rax + 0x228ull)); push64(c, 0x1809709C8ull); dispatch(c, _ct); } c->rip = 0x1809709C8ull;
    SET32(c->r8, flags_logicz(c, R32(c->r8) ^ R32(c->r8), 4));
    SET64(c->rdx, (c->rbp + 0x60ull));
    SET64(c->rcx, c->rax);
    SET64(c->r9, rd64((c->rax)));
    { uint64_t _ct = rd64((c->r9 + 0x20ull)); push64(c, 0x1809709D9ull); dispatch(c, _ct); } c->rip = 0x1809709D9ull;
    dispatch(c, 0x180970BF5ull);
    return;
L_0001809709DE:
    c->rip = 0x1809709DEull;
    SET64(c->rcx, rd64((c->rsi + 0x38ull)));
    flags_logicz(c, c->rcx & c->rcx, 8);
    if (c->zf) { dispatch(c, 0x180970BF5ull); return; }
    SET64(c->rax, rd64((c->rcx)));
    SET64(c->rdx, (c->rbp + 0x60ull));
    SET32(c->r8, flags_logicz(c, R32(c->r8) ^ R32(c->r8), 4));
    { uint64_t _ct = rd64((c->rax + 0x20ull)); push64(c, 0x1809709F8ull); dispatch(c, _ct); } c->rip = 0x1809709F8ull;
    dispatch(c, 0x180970BF5ull);
}

/* Mapped slot 9 of the same byte-map switch. Pasted after jmp 0x180970BF5
 * inside L_0001809705D6. 0x180970BF5 is the real epilogue; do not rehost it. */
static unsigned ent9fd_logs;

static void block_1809709FD(CPU *c) {
    c->rip = 0x1809709FDull;
    if (ent9fd_logs < 4) {
        ++ent9fd_logs;
        fprintf(stderr, "PREY_ENT rip=0x1809709fd\n");
    }
    SET64(c->rcx, rd64((c->rsi + 0x38ull)));
    flags_logicz(c, c->rcx & c->rcx, 8);
    if (c->zf) { dispatch(c, 0x180970BF5ull); return; }
    sse_load_ss(&c->xmm[1], rdss(GVA(0x181C7F774)));
    SET64(c->r8, (c->rbp + 0x100ull));
    SET32(c->rbx, flags_logicz(c, R32(c->rbx) ^ R32(c->rbx), 4));
    wr32((c->rbp + 0x100ull), (uint32_t)(0xCu));
    wr32((c->rbp + 0x144ull), (uint32_t)(R32(c->rbx)));
    wr32((c->rbp + 0x18Cull), (uint32_t)(R32(c->rbx)));
    wr32((c->rbp + 0x1D4ull), (uint32_t)(R32(c->rbx)));
    wr32((c->rbp + 0x21Cull), (uint32_t)(R32(c->rbx)));
    SET32(c->r9, (c->rbx + 0x4ull));
    wr32((c->rbp + 0x104ull), (uint32_t)(0xFFBFFFFFu));
    wr32((c->rbp + 0x108ull), (uint32_t)(0xFFBFFFFFu));
    wr32((c->rbp + 0x10Cull), (uint32_t)(0xFFBFFFFFu));
    wr32((c->rbp + 0x128ull), (uint32_t)(0xFFBFFFFFu));
    wr32((c->rbp + 0x134ull), (uint32_t)(0xFFBFFFFFu));
    wr32((c->rbp + 0x140ull), (uint32_t)(0xFFBFFFFFu));
    wr32((c->rbp + 0x110ull), (uint32_t)(0xFFBFFFFFu));
    wr32((c->rbp + 0x114ull), (uint32_t)(0xFFBFFFFFu));
    wr32((c->rbp + 0x118ull), (uint32_t)(0xFFBFFFFFu));
    wr32((c->rbp + 0x124ull), (uint32_t)(0xFFBFFFFFu));
    wr32((c->rbp + 0x148ull), (uint32_t)(0xCu));
    wr32((c->rbp + 0x14Cull), (uint32_t)(0xFFBFFFFFu));
    wr32((c->rbp + 0x150ull), (uint32_t)(0xFFBFFFFFu));
    wr32((c->rbp + 0x154ull), (uint32_t)(0xFFBFFFFFu));
    wr32((c->rbp + 0x170ull), (uint32_t)(0xFFBFFFFFu));
    wr32((c->rbp + 0x17Cull), (uint32_t)(0xFFBFFFFFu));
    wr32((c->rbp + 0x188ull), (uint32_t)(0xFFBFFFFFu));
    wr32((c->rbp + 0x158ull), (uint32_t)(0xFFBFFFFFu));
    wr32((c->rbp + 0x15Cull), (uint32_t)(0xFFBFFFFFu));
    wr32((c->rbp + 0x160ull), (uint32_t)(0xFFBFFFFFu));
    wr32((c->rbp + 0x16Cull), (uint32_t)(0xFFBFFFFFu));
    wr32((c->rbp + 0x190ull), (uint32_t)(0xCu));
    wr32((c->rbp + 0x194ull), (uint32_t)(0xFFBFFFFFu));
    wr32((c->rbp + 0x198ull), (uint32_t)(0xFFBFFFFFu));
    wr32((c->rbp + 0x19Cull), (uint32_t)(0xFFBFFFFFu));
    wr32((c->rbp + 0x1B8ull), (uint32_t)(0xFFBFFFFFu));
    wr32((c->rbp + 0x1C4ull), (uint32_t)(0xFFBFFFFFu));
    wr32((c->rbp + 0x1D0ull), (uint32_t)(0xFFBFFFFFu));
    wr32((c->rbp + 0x1A0ull), (uint32_t)(0xFFBFFFFFu));
    wr32((c->rbp + 0x1A4ull), (uint32_t)(0xFFBFFFFFu));
    wr32((c->rbp + 0x1A8ull), (uint32_t)(0xFFBFFFFFu));
    wr32((c->rbp + 0x1B4ull), (uint32_t)(0xFFBFFFFFu));
    wr32((c->rbp + 0x1D8ull), (uint32_t)(0xCu));
    wr32((c->rbp + 0x1DCull), (uint32_t)(0xFFBFFFFFu));
    wr32((c->rbp + 0x1E0ull), (uint32_t)(0xFFBFFFFFu));
    wr32((c->rbp + 0x1E4ull), (uint32_t)(0xFFBFFFFFu));
    wr32((c->rbp + 0x200ull), (uint32_t)(0xFFBFFFFFu));
    wr32((c->rbp + 0x20Cull), (uint32_t)(0xFFBFFFFFu));
    wr32((c->rbp + 0x218ull), (uint32_t)(0xFFBFFFFFu));
    wr32((c->rbp + 0x1E8ull), (uint32_t)(0xFFBFFFFFu));
    wr32((c->rbp + 0x1ECull), (uint32_t)(0xFFBFFFFFu));
    wr32((c->rbp + 0x1F0ull), (uint32_t)(0xFFBFFFFFu));
    wr32((c->rbp + 0x1FCull), (uint32_t)(0xFFBFFFFFu));
    SET64(c->rax, rd64((c->rcx)));
    { uint64_t _ct = rd64((c->rax + 0x50ull)); push64(c, 0x180970BF5ull); dispatch(c, _ct); } c->rip = 0x180970BF5ull;
    dispatch(c, 0x180970BF5ull);
}

/* Slot rax=5 of the message switch (jmp r8 at 0x1814697FD, r8=0x181469972).
 * mov byte [rdi+0x1F8], 1; jmp 0x181469E94. save-c1-73 stopped here.
 * The epilogue and slot 6 at 0x18146997E stay separate. */
static unsigned msg972_logs;

static void block_181469972(CPU *c) {
    c->rip = 0x181469972ull;
    if (msg972_logs < 4) {
        ++msg972_logs;
        fprintf(stderr, "PREY_MSG rip=0x181469972\n");
    }
    wr8((c->rdi + 0x1F8ull), (uint8_t)(0x1u));
    dispatch(c, 0x181469E94ull);
}

/* Mapped slot 6 of the byte-map switch whose jmp r8 is at 0x1814697FD.
 * Pasted after jmp 0x181469E94 inside L_000181469941. 0x181469E94 is the
 * real epilogue; do not rehost it. save-c1-57 stopped here with rax=6. */
static unsigned msg97e_logs;

static void block_18146997E(CPU *c) {
    c->rip = 0x18146997Eull;
    if (msg97e_logs < 4) {
        ++msg97e_logs;
        fprintf(stderr, "PREY_MSG rip=0x18146997e\n");
    }
    SET64(c->rax, rd64((c->rdi + 0x58ull)));
    SET64(c->rcx, (c->rdi + 0x58ull));
    { uint64_t _ct = rd64((c->rax)); push64(c, 0x181469988ull); dispatch(c, _ct); } c->rip = 0x181469988ull;
    flags_logicz(c, R8L(c->rax) & R8L(c->rax), 1);
    if (c->zf) goto L_0001814699C3;
    SET64(c->rax, rd64((c->rdi + 0x58ull)));
    SET64(c->rcx, (c->rdi + 0x58ull));
    SET64(c->rsi, rd64((c->rdi + 0x38ull)));
    { uint64_t _ct = rd64((c->rax)); push64(c, 0x18146999Aull); dispatch(c, _ct); } c->rip = 0x18146999Aull;
    SET64(c->rdx, c->rsi);
    flags_logicz(c, R8L(c->rax) & R8L(c->rax), 1);
    if (c->zf) goto L_0001814699B2;
    SET64(c->rcx, (c->rdi + 0x19Cull));
    push64(c, 0x1814699ADull); dispatch(c, 0x1810DE6D0ull); c->rip = 0x1814699ADull;
    dispatch(c, 0x181469E94ull);
    return;
L_0001814699B2:
    c->rip = 0x1814699B2ull;
    SET64(c->rcx, (c->rdi + 0x1A0ull));
    push64(c, 0x1814699BEull); dispatch(c, 0x1810DE6D0ull); c->rip = 0x1814699BEull;
    dispatch(c, 0x181469E94ull);
    return;
L_0001814699C3:
    c->rip = 0x1814699C3ull;
    SET64(c->rbx, rd64((c->rdi + 0x38ull)));
    SET64(c->rcx, (c->rdi + 0x19Cull));
    SET64(c->rdx, c->rbx);
    push64(c, 0x1814699D6ull); dispatch(c, 0x181262C30ull); c->rip = 0x1814699D6ull;
    SET64(c->rcx, (c->rdi + 0x1A0ull));
    SET64(c->rdx, c->rbx);
    push64(c, 0x1814699E5ull); dispatch(c, 0x181262C30ull); c->rip = 0x1814699E5ull;
    dispatch(c, 0x181469E94ull);
}

/* Mapped slot 7 of the same switch (rax=7 at jmp r8 0x1814697FD, r8=0x181469AA8).
 * mov rcx, rdi; call 0x18146B410; jmp 0x181469E94. The next case 0x181469AB5
 * stays unhosted. 0x181469E94 and 0x18146B410 are real. */
static unsigned msgaa8_logs;

static void block_181469AA8(CPU *c) {
    c->rip = 0x181469AA8ull;
    if (msgaa8_logs < 4) {
        ++msgaa8_logs;
        fprintf(stderr, "PREY_MSG rip=0x181469aa8\n");
    }
    SET64(c->rcx, c->rdi);
    push64(c, 0x181469AB0ull); dispatch(c, 0x18146B410ull); c->rip = 0x181469AB0ull;
    dispatch(c, 0x181469E94ull);
}

/* Slot rax=3 of the switch whose jmp r8 is at 0x18145578C (r8=0x181455AA4).
 * lea rcx, [rbp+0x58]; call 0x181450960; jmp 0x181455A0A. save-c1-74 stopped
 * here. The epilogue and the call target are still lifted normally. */
static unsigned caseaa4_logs;

static void block_181455AA4(CPU *c) {
    c->rip = 0x181455AA4ull;
    if (caseaa4_logs < 4) {
        ++caseaa4_logs;
        fprintf(stderr, "PREY_CASE rip=0x181455aa4\n");
    }
    SET64(c->rcx, (c->rbp + 0x58ull));
    push64(c, 0x181455AADull); dispatch(c, 0x181450960ull); c->rip = 0x181455AADull;
    dispatch(c, 0x181455A0Aull);
}

/* Slot 1 of the same switch, reached when the full reload tears down the map. */
static void block_181455AB2(CPU *c) {
    c->rip = 0x181455AB2ull;
    SET64(c->rcx, c->rsi + 0xf8u);
    SET32(c->rdx, flags_logicz(c, 0, 4));
    push64(c, 0x181455AC0ull); dispatch(c, 0x181180BC0ull); c->rip = 0x181455AC0ull;
    dispatch(c, 0x181455A0Aull);
}

/* PrepareOcclusion_RasterizeZBuffer. save-c1-77 SIGSEGV'd at 0x18023BF23
 * because the screen Y was 0xF771 against the 256x128 Z buffer at
 * 0x18245AF00. The clamp lives in the 16 bytes at [rcx] and the only legal
 * value the init at 0x180240B24 stores is (256, 128, 256, 128). A zero or a
 * huge header lets cvttps2dq walk off the 128 KB grid. Rewrite that header
 * before the real body, and sentinel-fill the static grid once if it is
 * still zero. 0x18023B596 stays a real lifted entry. */
void L_00018023B510(CPU *c);
void L_00018023C080(CPU *c);

static const uint32_t occl_dim[4] = {
    0x43800000u, 0x43000000u, 0x43800000u, 0x43000000u
};
static const uint64_t occl_grid_va = 0x18245AF00ull;
static const uint64_t occl_obj_va = 0x18243AE00ull;
static unsigned occl_logs;
static int occl_grid_filled;
static int occl_quiet;
volatile int prey_occl_depth;
static unsigned occl_oob_logs;

/* A span whose end is the setup's "invalid vertex" marker (the cvttps2dq result OR-ed with an
 * all-ones w <= 0 mask: 0xFFFF in 16 bits) never ends: X steps by 4 up to 0xFFFC and wraps, so the
 * row walks off the grid until it reaches unmapped memory (c1-162 at 0x1864B0000, c1-164 at the
 * widened guard end 0x19245AF00).  At the first access past the grid the guard ends the span: the
 * bounds this loop compares with are set to 0, so the inner loop (X < end) and the row loop
 * (Y < end) both stop after the current iteration, whose read was far-Z and whose write was
 * skipped.  BF20/C9F0 compare ax with r9w and r8w with bx (reloaded per triangle from its record);
 * CD90 compares eax with r11d and r10d (loaded once per box, dead after the loops).  The coverage
 * buffer only misses that invalid primitive. */
static unsigned occl_stops;
void prey_occl_note(uint64_t addr) {
    unsigned n;
    CPU *c = prey_cpu;
    if (c) {
        if (c->rip == 0x18023CD90ull) {
            c->r11 &= ~UINT64_C(0xFFFFFFFF);
            c->r10 &= ~UINT64_C(0xFFFFFFFF);
        } else {
            c->r9 &= ~UINT64_C(0xFFFF);
            c->rbx &= ~UINT64_C(0xFFFF);
        }
        n = __atomic_add_fetch(&occl_stops, 1u, __ATOMIC_RELAXED);
        if (!occl_quiet && (n <= 4 || (n & (n - 1)) == 0))
            fprintf(stderr, "PREY_OCCL_STOP n=%u addr=0x%" PRIx64 " rip=0x%" PRIx64 "\n", n, addr, c->rip);
    }
    if (occl_quiet) return;
    n = occl_oob_logs;
    if (n >= 4) return;
    occl_oob_logs = n + 1;
    fprintf(stderr, "PREY_OCCL_OOB addr=0x%" PRIx64 " rip=0x%" PRIx64 "\n",
            addr, prey_cpu ? prey_cpu->rip : 0);
}

static void occl_prepare(CPU *c) {
    uint64_t obj = c->rcx;
    uint32_t hdr[4];
    uint64_t grid;
    int differ;
    int filled = 0;
    if (!obj) return;
    memcpy(hdr, (const void *)(uintptr_t)obj, sizeof hdr);
    differ = memcmp(hdr, occl_dim, sizeof hdr) != 0;
    grid = rd64(obj + 0x68ull);
    if (!grid) {
        grid = occl_grid_va;
        wr64(obj + 0x68ull, grid);
    }
    if (!occl_grid_filled && grid == occl_grid_va) {
        if (rd32(grid) == 0) {
            uint32_t i;
            for (i = 0; i < 0x8000u; ++i)
                wr32(grid + (uint64_t)i * 4u, 0x501502F9u);
            filled = 1;
        }
        occl_grid_filled = 1;
    }
    if (differ)
        memcpy((void *)(uintptr_t)obj, occl_dim, sizeof occl_dim);
    if (!occl_quiet && obj == occl_obj_va && occl_logs < 4) {
        ++occl_logs;
        fprintf(stderr,
                "PREY_OCCL obj=0x%" PRIx64
                " hdr=%08" PRIx32 " %08" PRIx32 " %08" PRIx32 " %08" PRIx32
                " grid=0x%" PRIx64 " differ=%d fill=%d\n",
                obj, hdr[0], hdr[1], hdr[2], hdr[3], grid, differ, filled);
    }
}

static void block_18023B510(CPU *c) {
    occl_prepare(c);
    __atomic_add_fetch(&prey_occl_depth, 1, __ATOMIC_RELAXED);
    L_00018023B510(c);
    __atomic_sub_fetch(&prey_occl_depth, 1, __ATOMIC_RELAXED);
}

static void block_18023C080(CPU *c) {
    occl_prepare(c);
    __atomic_add_fetch(&prey_occl_depth, 1, __ATOMIC_RELAXED);
    L_00018023C080(c);
    __atomic_sub_fetch(&prey_occl_depth, 1, __ATOMIC_RELAXED);
}

/* Mapped slot 5 of the byte-map switch whose jmp r8 is at 0x1804F87D9.
 * rax=5 at the jmp, r8=0x1804F8A4D. Original index 0x34. Tail-jumps
 * [vtable+0x270] after restoring the frame, so the callee ret pops the
 * original caller. 0x1804F8A3C and the sibling hole 0x1804F8A74 stay unhosted. */
static unsigned node8a4d_logs;

static void block_1804F8A4D(CPU *c) {
    uint64_t slot;
    c->rip = 0x1804F8A4Dull;
    if (node8a4d_logs < 4) {
        ++node8a4d_logs;
        fprintf(stderr, "PREY_NODE rip=0x1804f8a4d\n");
    }
    SET64(c->rax, rd64((c->rdi)));
    SET32(c->r9, flags_logicz(c, R32(c->r9) ^ R32(c->r9), 4));
    SET32(c->rdx, rd32((c->rdx + 0x8ull)));
    SET64(c->rcx, c->rdi);
    SET32(c->r8, (c->r9 + 0x2ull));
    SET64(c->rdi, rd64((c->rsp + 0xA8ull)));
    SET64(c->rsp, flags_add(c, c->rsp, 0x80ull, 8));
    SET64(c->rbp, pop64(c));
    slot = rd64((c->rax + 0x270ull));
    dispatch(c, slot);
}

/* Adjusted slot 8 of the switch whose jmp r8 is at 0x1804F6D69.
 * rax=8 there, r8=0x1804F7012, original index 10. Tail-jumps
 * [vtable+0x270] after add rsp,0x40 / pop rbx. The real epilogue
 * 0x1804F6FD2 and the other slot labels stay unhosted. */
static unsigned arm7012_logs;

static void block_1804F7012(CPU *c) {
    uint64_t slot;
    c->rip = 0x1804F7012ull;
    if (arm7012_logs < 4) {
        ++arm7012_logs;
        fprintf(stderr, "PREY_ARM rip=0x1804f7012\n");
    }
    SET64(c->rax, rd64((c->rbx)));
    SET64(c->r9, GVA(0x181CDE208));
    SET32(c->rdx, 0x1u);
    SET64(c->rcx, c->rbx);
    SET32(c->r8, (c->rdx + 0x4ull));
    SET64(c->rsp, flags_add(c, c->rsp, 0x40ull, 8));
    SET64(c->rbx, pop64(c));
    slot = rd64((c->rax + 0x270ull));
    dispatch(c, slot);
}

/* Adjusted slot 9 of the same switch (rax=9 at jmp r8 0x1804F6D69, r8=0x1804F6FF3).
 * Original index 11. xor edx,edx; lea r8d,[rdx+5]; tail-jmp [vtable+0x270].
 * Sibling labels stay unhosted. */
static unsigned tail6ff3_logs;

static void block_1804F6FF3(CPU *c) {
    uint64_t slot;
    c->rip = 0x1804F6FF3ull;
    if (tail6ff3_logs < 4) {
        ++tail6ff3_logs;
        fprintf(stderr, "PREY_TAIL rip=0x1804f6ff3\n");
    }
    SET64(c->rax, rd64((c->rbx)));
    SET64(c->r9, GVA(0x181CDE1F0));
    SET32(c->rdx, flags_logicz(c, R32(c->rdx) ^ R32(c->rdx), 4));
    SET64(c->rcx, c->rbx);
    SET32(c->r8, (c->rdx + 0x5ull));
    SET64(c->rsp, flags_add(c, c->rsp, 0x40ull, 8));
    SET64(c->rbx, pop64(c));
    slot = rd64((c->rax + 0x270ull));
    dispatch(c, slot);
}

/* Type 0 of the level-metadata switch at 0x1802F8C98. The lift pasted this
 * arm into L_0001802F8BBC after that function's return, so the jmp rcx at
 * 0x1802F8A98 never reaches it. 0x1802F8BBC itself is a real function. */
static unsigned lvltype_logs;

static void block_1802F8C12(CPU *c) {
    c->rip = 0x1802F8C12ull;
    if (lvltype_logs < 8) {
        ++lvltype_logs;
        fprintf(stderr, "PREY_LVLTYPE rip=0x1802f8c12\n");
    }
    SET32(c->rdx, 0x2u);
    SET32(c->rcx, (c->rdx + 0x14ull));
    SET32(c->r8, (c->rdx + (int64_t)(-1)));
    push64(c, 0x1802F8C23ull); dispatch(c, 0x1800A8B30ull); c->rip = 0x1802F8C23ull;
    wr32((c->rax), (uint32_t)(0x1u));
    SET64(c->rbp, (c->rax + 0xCull));
    wr32((c->rax + 0x4ull), (uint32_t)(0x9u));
    wr32((c->rax + 0x8ull), (uint32_t)(0x9u));
    wr8((c->rbp + 0x9ull), (uint8_t)(0x0u));
    wr64((c->rsp + 0x70ull), (uint64_t)(c->rbp));
    flags_sub(c, c->rbp, c->r14, 8);
    if (!c->zf) {
        sse_load_sd(&c->xmm[0], rdsd(GVA(0x181CAAFD0)));
        wrsd((c->rbp), c->xmm[0].f64[0]);
        SET32(c->rax, (rd8(GVA(0x181CAAFD8))));
        wr8((c->rbp + 0x8ull), (uint8_t)(R8L(c->rax)));
    }
    c->rip = 0x1802F8C60ull;
    SET32(c->r8, 0x4u);
    SET64(c->rdx, (c->rsp + 0x70ull));
    SET64(c->rcx, c->rdi);
    push64(c, 0x1802F8C73ull); dispatch(c, 0x1802D0FD0ull); c->rip = 0x1802F8C73ull;
    SET32(c->rax, rd32((c->rbp + (int64_t)(-12))));
    SET64(c->rcx, (c->rbp + (int64_t)(-12)));
    flags_logicz(c, R32(c->rax) & R32(c->rax), 4);
    if (c->sf) { dispatch(c, 0x1802F8B94ull); return; }
    SET32(c->rax, flags_decs(c, R32(c->rax), 4));
    wr32((c->rcx), (uint32_t)(R32(c->rax)));
    flags_logicz(c, R32(c->rax) & R32(c->rax), 4);
    if ((!c->zf && (c->sf == c->of))) { dispatch(c, 0x1802F8B94ull); return; }
    push64(c, 0x1802F8C93ull); dispatch(c, 0x1800A8B20ull); c->rip = 0x1802F8C93ull;
    dispatch(c, 0x1802F8B94ull);
}

void (*prey_menu_jump_block(uint64_t target))(CPU *);
void prey_menu_jump_self_test(void);
void (*prey_aea_block(uint64_t target))(CPU *);
void prey_aea_self_test(void);
void block_1807DE257(CPU *c);
void block_1807DE748(CPU *c);
void block_18097BB0F(CPU *c);
void block_1817C88CB(CPU *c);

/* 0x18027F450 launches a render job that feeds the CheckOcclusion output queue and first
 * registers it as a producer with `lock inc [owner+0x4b0]`. The lift drops `lock` from inc
 * (a plain load/add/store), while finishing producers on job workers decrement the same
 * counter with an atomic `lock xadd -1` (0x18027E5C0, 0x18027F944). The caller is the
 * CheckOcclusion job itself (0x18023ED9E), so the two race: a decrement that lands between
 * the load and the store is lost, the count never returns to 0, running (+0x4ac) stays 1,
 * and Main waits in RenderBufferedRenderMeshes forever (c1-126/127: count 1, running 1,
 * input drained, every worker idle). This is the lifted body with that one increment made
 * atomic; every other instruction and edge is the original. */
static void prey_block_18027F450(CPU *c)
{
    c->rip = 0x18027F450ull;
    wr64((c->rsp + 0x8ull), (uint64_t)(c->rbx));
    push64(c, c->rbp);
    SET64(c->rsp, flags_sub(c, c->rsp, 0x320ull, 8));
    SET64(c->rbp, (c->rsp + 0xA0ull));
    SET64(c->rbp, flags_logicz(c, c->rbp & 0xFFFFFFFFFFFFFF80ull, 8));
    SET64(c->rax, rd64(GVA(0x18243A688)));
    SET64(c->rbx, c->rcx);
    SET64(c->r10, rd64((c->rsp + 0x358ull)));
    flags_sub(c, rd32((c->rax + 0x1A4ull)), 0x1u, 4);
    if (!c->zf) goto L_00018027F499;
    flags_sub(c, rd8((c->r10 + 0x1ull)), 0x0u, 1);
    if (!c->zf) goto L_00018027F499;
    SET64(c->rax, rd64(GVA(0x18243A698)));
    {   /* 0x18027F492: lock inc dword ptr [rax + 0x4b0] */
        uint32_t old = __atomic_fetch_add((uint32_t *)(uintptr_t)(c->rax + 0x4B0ull), 1u, __ATOMIC_SEQ_CST);
        (void)flags_incs(c, old, 4);
    }
L_00018027F499:
    c->rip = 0x18027F499ull;
    SET32(c->rax, flags_logicz(c, R32(c->rax) ^ R32(c->rax), 4));
    wrss((c->rbp + 0x90ull), c->xmm[3].f32[0]);
    wr32((c->rbp + 0x28ull), (uint32_t)(R32(c->rax)));
    SET64(c->r9, GVA(0x18027CCE0));
    wr64((c->rbp + 0x70ull), (uint64_t)(c->rax));
    wr64((c->rbp + 0x18ull), (uint64_t)(c->rax));
    wr64((c->rbp + 0x10ull), (uint64_t)(c->rax));
    wr8((c->rbp + 0x24ull), (uint8_t)(R8L(c->rax)));
    wr64((c->rbp + 0x78ull), (uint64_t)(c->rax));
    SET64(c->rax, rd64((c->rsp + 0x350ull)));
    wr32((c->rbp + 0x2Cull), (uint32_t)(0xFFFFFFFFu));
    wr32((c->rbp + 0x20ull), (uint32_t)(0x1u));
    wr64((c->rbp + 0x240ull), (uint64_t)(c->r9));
    sse_load_ss(&c->xmm[0], rdss((c->rax)));
    sse_load_ss(&c->xmm[1], rdss((c->rax + 0x4ull)));
    wrss((c->rbp + 0x94ull), c->xmm[0].f32[0]);
    sse_load_ss(&c->xmm[0], rdss((c->rax + 0x8ull)));
    wrss((c->rbp + 0x9Cull), c->xmm[0].f32[0]);
    c->xmm[0] = rdxm((c->r10));
    wr32((c->rbp + 0x88ull), (uint32_t)(R32(c->rdx)));
    wrss((c->rbp + 0x98ull), c->xmm[1].f32[0]);
    c->xmm[1] = rdxm((c->r10 + 0x10ull));
    wr8((c->rbp + 0x8Cull), (uint8_t)(R8L(c->r8)));
    wrxm((c->rbp + 0xA0ull), c->xmm[0]);
    c->xmm[0] = rdxm((c->r10 + 0x20ull));
    wrxm((c->rbp + 0xB0ull), c->xmm[1]);
    c->xmm[1] = rdxm((c->r10 + 0x30ull));
    wrxm((c->rbp + 0xC0ull), c->xmm[0]);
    wrxm((c->rbp + 0xD0ull), c->xmm[1]);
    SET64(c->r8, rd64(GVA(0x18247B9E0)));
    SET64(c->rax, (c->rbp + 0x80ull));
    wr64((c->rbp), (uint64_t)(c->rax));
    SET64(c->rax, rd64((c->rbp + 0x240ull)));
    wr64((c->rbp + 0x30ull), (uint64_t)(c->rax));
    wr32((c->rbp + 0x28ull), (uint32_t)(0x60u));
    flags_logicz(c, c->r8 & c->r8, 8);
    if (!c->zf) goto L_00018027F58C;
    SET64(c->rcx, rd64(GVA(0x18224DAC0)));
    SET64(c->rdx, GVA(0x181CA0760));
    SET32(c->r8, 0x10u);
    SET64(c->rax, rd64((c->rcx)));
    { uint64_t _ct = rd64((c->rax + 0x30ull)); push64(c, 0x18027F582ull); dispatch(c, _ct); } c->rip = 0x18027F582ull;
    SET64(c->r8, c->rax);
    wr64(GVA(0x18247B9E0), (uint64_t)(c->rax));
L_00018027F58C:
    c->rip = 0x18027F58Cull;
    SET64(c->rcx, rd64(GVA(0x18224DAC0)));
    SET64(c->rdx, (c->rbp));
    wr64((c->rbp + 0x78ull), (uint64_t)(c->r8));
    wr64((c->rbp + 0x80ull), (uint64_t)(c->rbx));
    SET64(c->rax, rd64((c->rcx)));
    { uint64_t _ct = rd64((c->rax + 0x10ull)); push64(c, 0x18027F5A8ull); dispatch(c, _ct); } c->rip = 0x18027F5A8ull;
    SET64(c->rcx, rd64((c->rbp + 0x70ull)));
    flags_logicz(c, c->rcx & c->rcx, 8);
    if (c->zf) goto L_00018027F5C1;
    SET64(c->rax, rd64((c->rcx)));
    SET64(c->rdx, (c->rbp + 0x38ull));
    flags_sub(c, c->rcx, c->rdx, 8);
    SET8L(c->rdx, ((!c->zf) ? 1 : 0));
    { uint64_t _ct = rd64((c->rax + 0x20ull)); push64(c, 0x18027F5C1ull); dispatch(c, _ct); } c->rip = 0x18027F5C1ull;
L_00018027F5C1:
    c->rip = 0x18027F5C1ull;
    SET64(c->rbx, rd64((c->rsp + 0x330ull)));
    SET64(c->rsp, flags_add(c, c->rsp, 0x320ull, 8));
    SET64(c->rbp, pop64(c));
    c->rsp += 8; return;
}

/* Address-taken completion thunk embedded after the preceding function's
 * padding, not lifted as a separate entry. Keep its flag-neutral tail call. */
static void prey_block_1805E7100(CPU *c)
{
    c->rip = UINT64_C(0x1805E7100);
    c->rdx = c->r8;
    wr32(c->rcx + 0x338, 0);
    dispatch(c, UINT64_C(0x1805E6790));
}

/* Address-taken job callbacks; these entries lie in padding omitted by the
 * lift. 0x18067C680 was reached immediately after confirming a loaded save. */
static void prey_block_18067C680(CPU *c)
{
    c->rip = UINT64_C(0x18067C680);
    SET32(c->rcx, rd32(c->rcx));
    dispatch(c, UINT64_C(0x180677BF0));
}

static void prey_block_18067C690(CPU *c)
{
    c->rip = UINT64_C(0x18067C690);
    c->r9 = (uint64_t)(int64_t)(int32_t)rd32(c->rcx);
    c->rax = rd64(GVA(0x1824B7900));
    c->rcx = flags_add(c, c->r9 * UINT64_C(0x8910), rd64(c->rax + 0x128), 8);
    SET32(c->rax, rd16(c->rcx + 0x78));
    flags_sub(c, c->rax, 3, 2);
    if (c->zf) { c->rsp += 8; return; }
    c->r8 = c->rcx + 0x68;
    c->rdx = c->rcx + 0x20;
    c->rcx = flags_sub(c, c->rcx, UINT64_C(0xffffffffffffff80), 8);
    dispatch(c, UINT64_C(0x180655400));
}

static void prey_block_18067C6D0(CPU *c)
{
    c->rip = UINT64_C(0x18067C6D0);
    SET32(c->rcx, rd32(c->rcx));
    dispatch(c, UINT64_C(0x180677DD0));
}

static void prey_block_18067C6E0(CPU *c)
{
    c->rip = UINT64_C(0x18067C6E0);
    SET32(c->rcx, rd32(c->rcx));
    dispatch(c, UINT64_C(0x180677F40));
}

/* Registered completion callback reached in Exterior after loading. */
static void prey_block_181554570(CPU *c)
{
    c->rip = UINT64_C(0x181554570);
    wr32(c->rcx + 0x34, 0);
    c->rsp += 8;
}

void (*prey_switch_block(uint64_t target))(CPU *)
{
    void (*menu)(CPU *);
    void (*aea)(CPU *);
    if (prey_key_is_hole(target)) return prey_key_case;
    menu = prey_menu_jump_block(target);
    if (menu) return menu;
    aea = prey_aea_block(target);
    if (aea) return aea;
    switch (target) {
    case 0x18027F450ull: return prey_block_18027F450;
    case 0x1805E7100ull: return prey_block_1805E7100;
    case 0x18067C680ull: return prey_block_18067C680;
    case 0x18067C690ull: return prey_block_18067C690;
    case 0x18067C6D0ull: return prey_block_18067C6D0;
    case 0x18067C6E0ull: return prey_block_18067C6E0;
    case 0x181554570ull: return prey_block_181554570;
    case 0x181B6F6BFull: return L_000181B6F6BF;
    case 0x181B6F6F4ull: return L_000181B6F6F4;
    case 0x181B6F729ull: return L_000181B6F729;
    case 0x181B6F75Aull: return L_000181B6F75A;
    case 0x181B6F78Bull: return L_000181B6F78B;
    case 0x181B6F7D7ull: return L_000181B6F7D7;
    case 0x181B6F7E1ull: return L_000181B6F7E1;
    case 0x181B6F806ull: return L_000181B6F806;
    case 0x181B6F83Bull: return L_000181B6F83B;
    case 0x181B6F854ull: return L_000181B6F854;
    case 0x180E5E849ull: return L_000180E5E849;
    case 0x180E5E859ull: return L_000180E5E859;
    case 0x180E5E908ull: return L_000180E5E908;
    case 0x180E5E918ull: return L_000180E5E918;
    case 0x180FE1898ull: return L_000180FE1898;
    case 0x180FE18AFull: return L_000180FE18AF;
    case 0x180FE18C3ull: return L_000180FE18C3;
    case 0x180FE18FBull: return L_000180FE18FB;
    case 0x180FE191Full: return L_000180FE191F;
    case 0x180FE1930ull: return L_000180FE1930;
    case 0x180FE1949ull: return L_000180FE1949;
    case 0x180FE1952ull: return L_000180FE1952;
    case 0x180FE1964ull: return L_000180FE1964;
    case 0x180FE1976ull: return L_000180FE1976;
    case 0x180FE1988ull: return L_000180FE1988;
    case 0x180FE1991ull: return L_000180FE1991;
    case 0x180FE19A7ull: return L_000180FE19A7;
    case 0x180FE1D3Dull: return L_000180FE1D3D;
    case 0x180FE1D5Aull: return L_000180FE1D5A;
    case 0x180FE1D63ull: return L_000180FE1D63;
    case 0x180FE1D8Aull: return L_000180FE1D8A;
    case 0x180FE1D99ull: return L_000180FE1D99;
    case 0x180FE1DACull: return L_000180FE1DAC;
    case 0x180FE1DB8ull: return L_000180FE1DB8;
    case 0x180FE1DE6ull: return L_000180FE1DE6;
    case 0x180FE1DFCull: return L_000180FE1DFC;
    case 0x180FE1E06ull: return L_000180FE1E06;
    case 0x180FE1E26ull: return L_000180FE1E26;
    case 0x180FE1E3Eull: return L_000180FE1E3E;
    case 0x180D393FDull: return block_180D393FD;
    case 0x180D39407ull: return block_180D39407;
    case 0x180D39414ull: return block_180D39414;
    case 0x180D826B0ull: return block_180D826B0;
    case 0x180E6CA90ull: return block_180E6CA90;
    case 0x1802F8C12ull: return block_1802F8C12;
    case 0x180EBE33Cull: return block_180EBE33C;
    case 0x180EBE492ull: return block_180EBE492;
    case 0x180EBE4BCull: return block_180EBE4BC;
    case 0x180EBE4ECull: return block_180EBE4EC;
    case 0x180EBE562ull: return block_180EBE562;
    case 0x180EBE6B2ull: return block_180EBE6B2;
    case 0x180EBE6DCull: return block_180EBE6DC;
    case 0x180634940ull: return block_180634940;
    case 0x1816E6CE0ull: return block_1816E6CE0;
    case 0x18056A096ull: return block_18056A096;
    case 0x18096493Dull: return block_18096493D;
    case 0x180964862ull: return block_180964862;
    case 0x1809648A8ull: return block_1809648A8;
    case 0x1809648FAull: return block_1809648FA;
    case 0x1809649A8ull: return block_1809649A8;
    case 0x180964B39ull: return block_180964B39;
    case 0x1809651BAull: return block_1809651BA;
    case 0x180965426ull: return block_180965426;
    case 0x18096543Bull: return block_18096543B;
    case 0x18096530Cull: return block_18096530C;
    case 0x180965324ull: return block_180965324;
    case 0x18096533Cull: return block_18096533C;
    case 0x180965354ull: return block_180965354;
    case 0x18096536Dull: return block_18096536D;
    case 0x1816119EFull: return block_1816119EF;
    case 0x180970878ull: return block_180970878;
    case 0x1809709FDull: return block_1809709FD;
    case 0x181469972ull: return block_181469972;
    case 0x181455AA4ull: return block_181455AA4;
    case 0x181455AB2ull: return block_181455AB2;
    case 0x1807DE257ull: return block_1807DE257;
    case 0x1807DE748ull: return block_1807DE748;
    case 0x18097BB0Full: return block_18097BB0F;
    case 0x1817C88CBull: return block_1817C88CB;
    case 0x18023B510ull: return block_18023B510;
    case 0x18023C080ull: return block_18023C080;
    case 0x18146997Eull: return block_18146997E;
    case 0x181469AA8ull: return block_181469AA8;
    case 0x1804F8A4Dull: return block_1804F8A4D;
    case 0x1804F7012ull: return block_1804F7012;
    case 0x1804F6FF3ull: return block_1804F6FF3;
    case 0x181870A7Bull: return block_181870A7B;
    case 0x181870ADCull: return block_181870ADC;
    case 0x18183F5B6ull: return block_18183F5B6;
    case 0x1818969A9ull:
    case 0x181896B36ull:
    case 0x181896CC3ull:
    case 0x181896E45ull:
    case 0x1818970F5ull:
    case 0x1818973B1ull:
    case 0x181897423ull:
    case 0x181897442ull:
    case 0x181897558ull:
    case 0x181897598ull:
    case 0x1818975BFull:
    case 0x1818975ECull:
    case 0x181897641ull:
    case 0x181897692ull:
    case 0x1818976B9ull:
    case 0x181897728ull:
    case 0x181897785ull: return prey_variant_tail;
    case 0x181897C05ull:
    case 0x181897C24ull:
    case 0x181897C8Bull:
    case 0x181897CE9ull:
    case 0x181897CFEull:
    case 0x181897D1Dull:
    case 0x181897D88ull:
    case 0x181897DC5ull:
    case 0x181897DE4ull:
    case 0x181897E03ull:
    case 0x181897F1Bull:
    case 0x181897F35ull:
    case 0x18189807Aull:
    case 0x181898269ull:
    case 0x18189827Dull:
    case 0x181898295ull:
    case 0x1818982CAull:
    case 0x1818982D2ull:
    case 0x18189847Bull:
    case 0x181898624ull:
    case 0x181898655ull:
    case 0x181898669ull:
    case 0x181898695ull: return prey_kind_tail;
    case 0x18041490Cull:
    case 0x180414950ull:
    case 0x180414966ull:
    case 0x1804149A1ull:
    case 0x1804149CEull:
    case 0x180414A1Dull:
    case 0x180414A2Bull:
    case 0x180414A34ull:
    case 0x180414A64ull:
    case 0x180414A75ull: return prey_search_tail;
    case 0x18034A895ull: return block_18034A895;
    case 0x18034A8A5ull: return block_18034A8A5;
    case 0x1810EA180ull: return block_1810EA180;
    case 0x1810EA190ull: return block_1810EA190;
    case 0x1810EA670ull: return block_1810EA670;
    case 0x1810EA680ull: return block_1810EA680;
    case 0x181055390ull:
    case 0x1810553C0ull:
    case 0x181055431ull:
    case 0x181055439ull:
    case 0x181055469ull:
    case 0x1810554A6ull: return prey_render_tail;
    case 0x181898DE4ull: return prey_char_case;
    case 0xE5EC0008ull: return switch_return_two;
    default: return NULL;
    }
}

static _Noreturn void switch_stop(const char *reason) {
    fprintf(stderr, "STOP switch tail %s\n", reason);
    fflush(stderr);
    _Exit(73);
}

/* Self-test callee for the virtual call at 0x180FE1930. Armed only while that
 * test runs; a stray guest jump stops instead of returning a fake success. */
static int switch_ret_armed;
static void switch_return_two(CPU *c) {
    if (!switch_ret_armed) switch_stop("ret2 disarmed");
    c->rsp += 8;
    SET32(c->rax, 2u);
}

static void prepare_cvar(CPU *cpu, uint64_t *stack) {
    memset(cpu, 0, sizeof *cpu);
    memset(stack, 0, 40 * sizeof *stack);
    cpu->rsp = (uint64_t)(uintptr_t)&stack[4];
}

/* Drive one shipped tail through the real epilogue at 0x1818709FF.
 * left/right are the qwords at [rbx+8] and [rsi+8]. The epilogue adds 0x80 to rsp. */
static int cmp_tail_check(void (*fn)(CPU *), uint64_t rdx, uint64_t r8,
                          uint64_t left, uint64_t right, unsigned want) {
    CPU cpu;
    uint64_t frame[40];
    uint64_t a[4], b[4];
    uint64_t rsp0;
    if (!fn) return 0;
    memset(&cpu, 0, sizeof cpu);
    memset(frame, 0, sizeof frame);
    memset(a, 0, sizeof a);
    memset(b, 0, sizeof b);
    a[1] = left;
    b[1] = right;
    cpu.rsp = (uint64_t)(uintptr_t)frame;
    rsp0 = cpu.rsp;
    cpu.rdx = rdx;
    cpu.r8 = r8;
    cpu.rbx = (uint64_t)(uintptr_t)a;
    cpu.rsi = (uint64_t)(uintptr_t)b;
    cpu.rax = 0xABCDEF;
    fn(&cpu);
    return (cpu.rax & 0xFFu) == want && cpu.rsp == rsp0 + 0x80ull;
}

static void prepare_tail(CPU *cpu, uint64_t *stack) {
    memset(cpu, 0, sizeof *cpu);
    memset(stack, 0, 32 * sizeof *stack);
    cpu->rsp = (uint64_t)(uintptr_t)stack;
    cpu->r14 = (uint64_t)(uintptr_t)&stack[24];
    stack[24] = UINT64_C(0x111);
}

static int case_run(void (*fn)(CPU *), uint64_t rip, uint32_t tag) {
    CPU cpu;
    uint64_t frame[64];
    uint8_t slot[0x80];
    uint64_t rbp_va;
    uint64_t rsp0;
    uint64_t saved_rdi = 0xD1D1D1D1ull;
    uint64_t saved_rsi = 0x51515151ull;
    uint64_t saved_rbx = 0xB0B0B0B0ull;
    uint64_t saved_rbp = 0xA5A5A5A5ull;
    int tail_ok;
    memset(&cpu, 0, sizeof cpu);
    memset(frame, 0, sizeof frame);
    memset(slot, 0xFF, sizeof slot);
    rbp_va = (uint64_t)(uintptr_t)slot + 0x30ull;
    cpu.rsp = (uint64_t)(uintptr_t)&frame[24];
    rsp0 = cpu.rsp;
    wr64(cpu.rsp + 0x60ull, saved_rdi);
    wr64(cpu.rsp + 0x68ull, saved_rsi);
    wr64(cpu.rsp + 0x70ull, saved_rbp);
    wr64(cpu.rsp + 0x98ull, saved_rbx);
    cpu.rbp = rbp_va;
    cpu.rsi = rbp_va - 0x20ull;
    cpu.rbx = 0x1111;
    cpu.rip = rip;
    fn(&cpu);
    tail_ok = (cpu.rax & 0xffu) == 1u && cpu.rdi == saved_rdi && cpu.rsi == saved_rsi
        && cpu.rbx == saved_rbx && cpu.rbp == saved_rbp && cpu.rsp == rsp0 + 0x80ull
        && rd8(rbp_va - 8ull) == 0xFEu && rd32(rbp_va - 0x20ull) == tag;
    if (tag == 6u) tail_ok = tail_ok && rd8(rbp_va - 0x18ull) == 0 && rd8(rbp_va - 0x17ull) == 0xFFu;
    else tail_ok = tail_ok && rd32(rbp_va - 0x18ull) == 0u;
    if (!tail_ok) {
        fprintf(stderr,
                "CASE tag=%u got=%u byte=%u next=%u al=0x%" PRIx64 " rsp_delta=0x%" PRIx64
                " rdi=0x%" PRIx64 " rsi=0x%" PRIx64 " rbx=0x%" PRIx64 " rbp=0x%" PRIx64 "\n",
                tag, rd32(rbp_va - 0x20ull), rd8(rbp_va - 8ull), rd8(rbp_va - 0x18ull),
                cpu.rax, cpu.rsp - rsp0, cpu.rdi, cpu.rsi, cpu.rbx, cpu.rbp);
    }
    return tail_ok;
}

/* Call the shipped getter through dispatch. The live neighbor at 0x1810EA170
 * is the lifted `lea rax, [rcx+0xf4]; ret`, so a shadow would return the wrong disp. */
static int lea_run(uint64_t va, uint64_t disp) {
    CPU cpu;
    uint64_t stack[8];
    uint64_t rsp0;
    const uint64_t object = 0x7788EE0000ull;
    memset(&cpu, 0, sizeof cpu);
    memset(stack, 0, sizeof stack);
    cpu.rsp = (uint64_t)(uintptr_t)&stack[2];
    rsp0 = cpu.rsp;
    wr64(cpu.rsp, 0x1810EB874ull);
    cpu.rcx = object;
    cpu.rax = 0xDEAD;
    dispatch(&cpu, va);
    return cpu.rax == object + disp && cpu.rcx == object
        && cpu.rsp == rsp0 + 8ull && rd64(rsp0) == 0x1810EB874ull;
}

void prey_switch_tail_self_test(void) {
    uint32_t saved = win64_get_error();
    CPU cpu;
    uint64_t stack[32];
    unsigned char text[4];
    uint64_t origin;
    void (*block)(CPU *);
    int tail849, end, plain, gt, holes;
    prepare_tail(&cpu, stack);
    cpu.rbx = 0x1000;
    block = prey_switch_block(0x180E5E849ull);
    if (!block) switch_stop("849 absent");
    block(&cpu);
    tail849 = stack[24] == 0x1001 && cpu.rax == 2;

    prepare_tail(&cpu, stack);
    cpu.rbx = 0x2000;
    cpu.r15 = 0x2001;
    block = prey_switch_block(0x180E5E859ull);
    if (!block) switch_stop("859 absent");
    block(&cpu);
    end = stack[24] == UINT64_C(0x111) && cpu.rax == 0xFFFFFFFFull;

    text[0] = 0;
    text[1] = 0x20;
    text[2] = 0;
    text[3] = 0;
    origin = (uint64_t)(uintptr_t)text;
    prepare_tail(&cpu, stack);
    cpu.rbx = origin;
    cpu.r15 = origin + 8;
    block(&cpu);
    plain = stack[24] == origin + 1 && cpu.rax == 0;

    text[1] = 0x3e;
    prepare_tail(&cpu, stack);
    cpu.rbx = origin;
    cpu.r15 = origin + 8;
    block(&cpu);
    gt = stack[24] == origin + 2 && cpu.rax == 4;

    holes = prey_switch_block(0x180E5E908ull) && prey_switch_block(0x180E5E918ull)
        && !prey_switch_block(0x180E5E75Cull) && !prey_switch_block(1);
    win64_set_error(saved);
    if (!tail849 || !end || !plain || !gt || !holes) {
        fprintf(stderr, "SWITCH case 849=%d end=%d plain=%d gt=%d holes=%d rax=0x%" PRIx64 " slot=0x%" PRIx64 "\n",
                tail849, end, plain, gt, holes, cpu.rax, stack[24]);
        switch_stop("value");
    }
    fprintf(stderr, "PREY_SWITCH_SELF_TEST tail849=1 tail859_end=1 tail859_plain=1 tail859_gt=1 holes=1 passed\n");
    {
        static const uint64_t cvar_holes[] = {
            0x180FE1898ull, 0x180FE18AFull, 0x180FE18C3ull, 0x180FE18FBull,
            0x180FE191Full, 0x180FE1930ull, 0x180FE1949ull, 0x180FE1952ull,
            0x180FE1964ull, 0x180FE1976ull, 0x180FE1988ull, 0x180FE1991ull,
            0x180FE19A7ull, 0x180FE1D3Dull, 0x180FE1D5Aull, 0x180FE1D63ull,
            0x180FE1D8Aull, 0x180FE1D99ull, 0x180FE1DACull, 0x180FE1DB8ull,
            0x180FE1DE6ull, 0x180FE1DFCull, 0x180FE1E06ull, 0x180FE1E26ull,
            0x180FE1E3Eull
        };
        uint64_t frame[40];
        uint64_t vtable[0x7B0 / 8 + 1];
        uint64_t object;
        uint8_t byte;
        uint32_t dword;
        void (*cvar)(CPU *);
        unsigned i, found = 0;
        int store1, store0, dword4000, dword2000, ret2, shadow;
        for (i = 0; i < sizeof cvar_holes / sizeof cvar_holes[0]; ++i)
            if (prey_switch_block(cvar_holes[i])) ++found;
        shadow = prey_switch_block(0x180FE1836ull) || prey_switch_block(0x180FE19B3ull)
            || prey_switch_block(0x180FE1CF6ull) || prey_switch_block(0x180FE1D11ull)
            || prey_switch_block(0x180FE1D80ull) || prey_switch_block(0x180FE18E7ull)
            || prey_switch_block(0x180FE18F1ull) || !prey_switch_block(0xE5EC0008ull);
        byte = 0;
        store1 = 0;
        cvar = prey_switch_block(0x180FE1949ull);
        if (cvar) {
            prepare_cvar(&cpu, frame);
            cpu.r8 = (uint64_t)(uintptr_t)&byte;
            cvar(&cpu);
            store1 = byte == 1;
        }
        byte = 1;
        store0 = 0;
        cvar = prey_switch_block(0x180FE1988ull);
        if (cvar) {
            prepare_cvar(&cpu, frame);
            cpu.r8 = (uint64_t)(uintptr_t)&byte;
            cvar(&cpu);
            store0 = byte == 0;
        }
        dword = 0;
        dword4000 = 0;
        cvar = prey_switch_block(0x180FE1D5Aull);
        if (cvar) {
            prepare_cvar(&cpu, frame);
            cpu.r8 = (uint64_t)(uintptr_t)&dword;
            cvar(&cpu);
            dword4000 = dword == 0x4000u;
        }
        dword = 0;
        dword2000 = 0;
        cvar = prey_switch_block(0x180FE1DACull);
        if (cvar) {
            prepare_cvar(&cpu, frame);
            cpu.r8 = (uint64_t)(uintptr_t)&dword;
            cvar(&cpu);
            dword2000 = dword == 0x2000u;
        }
        memset(vtable, 0, sizeof vtable);
        vtable[0x7B0 / 8] = 0xE5EC0008ull;
        object = (uint64_t)(uintptr_t)vtable;
        byte = 0x5a;
        ret2 = 0;
        cvar = prey_switch_block(0x180FE1930ull);
        if (cvar) {
            prepare_cvar(&cpu, frame);
            cpu.rdi = (uint64_t)(uintptr_t)&object;
            cpu.rbx = (uint64_t)(uintptr_t)&byte;
            switch_ret_armed = 1;
            cvar(&cpu);
            switch_ret_armed = 0;
            ret2 = byte == 1;
        }
        if (found != 25 || shadow || !store1 || !store0 || !dword4000 || !dword2000 || !ret2) {
            fprintf(stderr, "SWITCH cvar found=%u shadow=%d store1=%d store0=%d d4000=%d d2000=%d ret2=%d byte=%u\n",
                    found, shadow, store1, store0, dword4000, dword2000, ret2, byte);
            switch_stop("cvar");
        }
        win64_set_error(saved);
        fprintf(stderr, "PREY_SWITCH_CVAR holes=25 store1=1 store0=1 dword4000=1 dword2000=1 ret2=1 shadow=0 passed\n");
    }
    {
        static const struct { uint64_t va, slot; } holes[] = {
            { 0x180D393FDull, 0x30 }, { 0x180D39407ull, 0xA0 }, { 0x180D39414ull, 0x68 }
        };
        int ok = !prey_switch_block(0x180D393F3ull) && !prey_switch_block(0x180D39420ull)
            && !prey_switch_block(0x180D393BAull) && !prey_switch_block(0x180D3936Eull);
        for (unsigned i = 0; i < 3 && ok; ++i) {
            void (*fn)(CPU *) = prey_switch_block(holes[i].va);
            uint64_t parent[16], child[32], frame[16];
            if (!fn) { ok = 0; break; }
            memset(parent, 0, sizeof parent);
            memset(child, 0, sizeof child);
            memset(frame, 0, sizeof frame);
            parent[0x38 / 8] = 0xA11A;
            memset(&cpu, 0, sizeof cpu);
            cpu.rdi = (uint64_t)(uintptr_t)parent;
            cpu.rbx = (uint64_t)(uintptr_t)child;
            cpu.rsp = (uint64_t)(uintptr_t)frame;
            fn(&cpu);
            ok = parent[0x38 / 8] == (uint64_t)(uintptr_t)child
                && child[holes[i].slot / 8] == 0xA11A
                && cpu.rsp == (uint64_t)(uintptr_t)frame + 0x30;
            if (!ok) fprintf(stderr, "SWITCH link va=0x%" PRIx64 " parent=0x%" PRIx64 " slot=0x%" PRIx64 " rsp_delta=0x%" PRIx64 "\n",
                holes[i].va, parent[0x38 / 8], child[holes[i].slot / 8],
                cpu.rsp - (uint64_t)(uintptr_t)frame);
        }
        if (!ok) switch_stop("link");
        fprintf(stderr, "PREY_SWITCH_LINK holes=3 shadow=0 passed\n");
    }
    {
        uint64_t frame[8];
        void (*fn)(CPU *) = prey_switch_block(0x180D826B0ull);
        int shadow = prey_switch_block(0x180D826C0ull) != NULL;
        int thunk = 0;
        if (!fn || shadow) switch_stop("free thunk");
        memset(frame, 0, sizeof frame);
        memset(&cpu, 0, sizeof cpu);
        cpu.rsp = (uint64_t)(uintptr_t)&frame[4];
        cpu.rcx = 0;
        cpu.rdx = 0x99;
        cpu.rdi = 0xABCDEF;
        fn(&cpu);
        thunk = cpu.rdx == 0x10 && cpu.rdi == 0xABCDEF && cpu.rax == 0
            && cpu.rsp == (uint64_t)(uintptr_t)&frame[5];
        if (!thunk) {
            fprintf(stderr, "SWITCH free rdx=0x%" PRIx64 " rdi=0x%" PRIx64 " rax=0x%" PRIx64 " rsp=0x%" PRIx64 "\n",
                    cpu.rdx, cpu.rdi, cpu.rax, cpu.rsp);
            switch_stop("free thunk");
        }
        fprintf(stderr, "PREY_SWITCH_FREE thunk=1 edx=0x10 null_return=1 shadow=0 passed\n");
    }
    {
        static const unsigned char expect[] = { 0x48, 0x8B, 0xCA, 0x48, 0xFF, 0x25, 0x1E, 0x76, 0xE0, 0x00 };
        const unsigned char *code = (const unsigned char *)(uintptr_t)0x180E6CA90ull;
        void (*fn)(CPU *) = prey_switch_block(0x180E6CA90ull);
        int shadow = prey_switch_block(0x180E6CA80ull) || prey_switch_block(0x180E6CAA0ull)
            || prey_switch_block(0x180E6CA93ull);
        uint64_t frame[8];
        uint64_t block;
        uint64_t ptr;
        uint64_t rsp_after;
        if (!fn || shadow || memcmp(code, expect, sizeof expect)) switch_stop("free arg bytes");
        block = win64_alloc(32, 1);
        if (!block) switch_stop("free arg alloc");
        memset(frame, 0, sizeof frame);
        memset(&cpu, 0, sizeof cpu);
        cpu.rsp = (uint64_t)(uintptr_t)&frame[4];
        cpu.rcx = 0x111;
        cpu.rdx = block;
        fn(&cpu);
        ptr = cpu.rcx;
        rsp_after = cpu.rsp;
        memset(&cpu, 0, sizeof cpu);
        cpu.rsp = (uint64_t)(uintptr_t)&frame[4];
        cpu.rcx = 0x222;
        cpu.rdx = 0;
        fn(&cpu);
        if (ptr != block || rsp_after != (uint64_t)(uintptr_t)&frame[5]
            || cpu.rcx != 0 || cpu.rsp != (uint64_t)(uintptr_t)&frame[5]) {
            fprintf(stderr, "SWITCH free-arg ptr=0x%" PRIx64 " block=0x%" PRIx64 " rcx=0x%" PRIx64 " rsp_delta=0x%" PRIx64 "\n",
                    ptr, block, cpu.rcx, cpu.rsp - (uint64_t)(uintptr_t)&frame[4]);
            switch_stop("free arg");
        }
        fprintf(stderr, "PREY_FREE_ARG moved=1 null=1 shadow=0 passed\n");
    }
    prey_aea_self_test();
    {
        void (*a7b)(CPU *) = prey_switch_block(0x181870A7Bull);
        void (*adc)(CPU *) = prey_switch_block(0x181870ADCull);
        int shadow = prey_switch_block(0x181870A3Aull) || prey_switch_block(0x181870866ull)
            || prey_switch_block(0x18187095Aull) || prey_switch_block(0x18187085Full)
            || prey_switch_block(0x1818709FFull) || prey_switch_block(0x181870906ull)
            || prey_switch_block(0x1818708F2ull) || prey_switch_block(0x181870B27ull)
            || prey_switch_block(0x181870B32ull);
        int equal, differ, miss, adc_skip, adc_zero, adc_live;
        if (!a7b || !adc || a7b == adc || shadow) switch_stop("cmp holes");
        equal = cmp_tail_check(a7b, 8, 8, 0x1111, 0x1111, 1);
        differ = cmp_tail_check(a7b, 8, 8, 0x1111, 0x2222, 0);
        miss = cmp_tail_check(a7b, 9, 5, 0, 0, 0);
        adc_skip = cmp_tail_check(adc, 3, 0, 0, 0, 0);
        adc_zero = cmp_tail_check(adc, 7, 0, 0, 0, 1);
        adc_live = cmp_tail_check(adc, 7, 0, 5, 0, 0);
        if (!equal || !differ || !miss || !adc_skip || !adc_zero || !adc_live) {
            fprintf(stderr, "SWITCH cmp equal=%d differ=%d miss=%d adc_skip=%d adc_zero=%d adc_live=%d\n",
                    equal, differ, miss, adc_skip, adc_zero, adc_live);
            switch_stop("cmp");
        }
        cmp_tail_log_on = 1;
        fprintf(stderr, "PREY_SWITCH_CMP equal=1 differ=1 miss=1 adc_skip=1 adc_zero=1 adc_live=1 shadow=0 passed\n");
    }
    {
        static const uint64_t holes[] = {
            0x1818969A9ull, 0x181896B36ull, 0x181896CC3ull, 0x181896E45ull, 0x1818970F5ull,
            0x1818973B1ull, 0x181897423ull, 0x181897442ull, 0x181897558ull, 0x181897598ull,
            0x1818975BFull, 0x1818975ECull, 0x181897641ull, 0x181897692ull, 0x1818976B9ull,
            0x181897728ull, 0x181897785ull
        };
        static const uint64_t live[] = {
            0x181896731ull, 0x18189689Cull, 0x181896844ull, 0x18189790Dull, 0x181897788ull, 0x1818966D0ull
        };
        unsigned found = 0;
        int shadow = 0;
        for (unsigned i = 0; i < sizeof holes / sizeof holes[0]; ++i)
            if (prey_switch_block(holes[i]) == prey_variant_tail) ++found;
        for (unsigned i = 0; i < sizeof live / sizeof live[0]; ++i)
            if (prey_switch_block(live[i])) shadow = 1;
        if (found != 17 || shadow) {
            fprintf(stderr, "SWITCH variant found=%u shadow=%d\n", found, shadow);
            switch_stop("variant");
        }
        fprintf(stderr, "PREY_SWITCH_VARIANT holes=17 shadow=0 passed\n");
        prey_variant_tail_self_test();
    }
    {
        static const uint64_t live[] = {
            0x18183F52Aull, 0x18183F540ull, 0x18183F55Dull, 0x18183F573ull,
            0x18183F58Aull, 0x18183F61Aull, 0x18183F63Dull, 0x18183F649ull,
            0x18183F64Eull, 0x18183F517ull, 0x18183F4F0ull
        };
        void (*fn)(CPU *) = prey_switch_block(0x18183F5B6ull);
        int shadow = 0;
        uint64_t frame[16];
        uint64_t rdx_obj[4];
        uint64_t node[4];
        uint64_t counter[8];
        uint64_t out_words[2];
        uint8_t *out = (uint8_t *)out_words;
        uint64_t rsp0;
        uint64_t saved_rbx = 0xB0B0B0B0ull;
        uint64_t saved_rdi = 0xD1D1D1D1ull;
        uint64_t counter_va;
        CPU cpu;
        int ok;
        for (unsigned i = 0; i < sizeof live / sizeof live[0]; ++i)
            if (prey_switch_block(live[i])) shadow = 1;
        if (!fn || shadow) switch_stop("tag hole");
        memset(&cpu, 0, sizeof cpu);
        memset(frame, 0, sizeof frame);
        memset(rdx_obj, 0, sizeof rdx_obj);
        memset(node, 0, sizeof node);
        memset(counter, 0, sizeof counter);
        memset(out_words, 0, sizeof out_words);
        counter_va = (uint64_t)(uintptr_t)counter;
        node[0] = counter_va;
        rdx_obj[2] = (uint64_t)(uintptr_t)&node[1];
        cpu.rsp = (uint64_t)(uintptr_t)&frame[2];
        rsp0 = cpu.rsp;
        wr64(cpu.rsp + 0x20ull, saved_rdi);
        wr64(cpu.rsp + 0x30ull, saved_rbx);
        cpu.rdi = (uint64_t)(uintptr_t)out;
        cpu.rdx = (uint64_t)(uintptr_t)rdx_obj;
        cpu.r8 = 0x40;
        cpu.rbx = 0x1111;
        fn(&cpu);
        ok = out[0] == 5
            && rd64((uint64_t)(uintptr_t)out + 8ull) == counter_va
            && rd32(counter_va + 0x10ull) == 1u
            && cpu.rbx == saved_rbx
            && cpu.rdi == saved_rdi
            && cpu.rsp == rsp0 + 0x30ull
            && R32(cpu.r8) == 1u
            && cpu.rax == 1u;
        if (!ok) {
            fprintf(stderr,
                    "SWITCH tag out=%u slot=0x%" PRIx64 " count=%u rbx=0x%" PRIx64
                    " rdi=0x%" PRIx64 " rsp_delta=0x%" PRIx64 " r8=0x%" PRIx64 " rax=0x%" PRIx64 "\n",
                    out[0], rd64((uint64_t)(uintptr_t)out + 8ull), rd32(counter_va + 0x10ull),
                    cpu.rbx, cpu.rdi, cpu.rsp - rsp0, cpu.r8, cpu.rax);
            switch_stop("tag");
        }
        tag_log_on = 1;
        fprintf(stderr, "PREY_TAG_SELF_TEST hole=1 shadow=0 inc=1 epilogue=1 passed\n");
    }
    {
        static const uint64_t holes[] = {
            0x181897C05ull, 0x181897C24ull, 0x181897C8Bull, 0x181897CE9ull, 0x181897CFEull,
            0x181897D1Dull, 0x181897D88ull, 0x181897DC5ull, 0x181897DE4ull, 0x181897E03ull,
            0x181897F1Bull, 0x181897F35ull, 0x18189807Aull, 0x181898269ull, 0x18189827Dull,
            0x181898295ull, 0x1818982CAull, 0x1818982D2ull, 0x18189847Bull, 0x181898624ull,
            0x181898655ull, 0x181898669ull, 0x181898695ull
        };
        static const uint64_t live[] = {
            0x181897A51ull, 0x181897AA2ull, 0x181897B09ull, 0x181897BA7ull, 0x1818987A2ull,
            0x181897A12ull, 0x1818979A0ull, 0x181897B8Cull, 0x181897B62ull, 0x181897B6Aull,
            0x181897B6Cull
        };
        unsigned found = 0;
        int shadow = 0;
        for (unsigned i = 0; i < sizeof holes / sizeof holes[0]; ++i)
            if (prey_switch_block(holes[i]) == prey_kind_tail) ++found;
        for (unsigned i = 0; i < sizeof live / sizeof live[0]; ++i)
            if (prey_switch_block(live[i])) shadow = 1;
        if (found != 23 || shadow) {
            fprintf(stderr, "SWITCH kind found=%u shadow=%d\n", found, shadow);
            switch_stop("kind");
        }
        fprintf(stderr, "PREY_SWITCH_KIND holes=23 shadow=0 passed\n");
        prey_kind_tail_self_test();
    }
    {
        static const uint64_t entries[] = {
            0x18041490Cull, 0x180414950ull, 0x180414966ull, 0x1804149A1ull, 0x1804149CEull,
            0x180414A1Dull, 0x180414A2Bull, 0x180414A34ull, 0x180414A64ull, 0x180414A75ull
        };
        static const uint64_t live[] = {
            0x180414860ull, 0x180414AA0ull, 0x180414ACEull, 0x180414690ull, 0x181B9AE44ull
        };
        unsigned found = 0;
        int shadow = 0;
        for (unsigned i = 0; i < sizeof entries / sizeof entries[0]; ++i)
            if (prey_switch_block(entries[i]) == prey_search_tail) ++found;
        for (unsigned i = 0; i < sizeof live / sizeof live[0]; ++i)
            if (prey_switch_block(live[i])) shadow = 1;
        if (found != 10 || shadow) {
            fprintf(stderr, "SWITCH search found=%u shadow=%d\n", found, shadow);
            switch_stop("search");
        }
        fprintf(stderr, "PREY_SWITCH_SEARCH entries=10 shadow=0 passed\n");
        prey_search_tail_self_test();
    }
    {
        static const uint64_t live[] = {
            0x18034A6F0ull, 0x18034A723ull, 0x18034A72Full, 0x18034A767ull, 0x18034A77Full,
            0x18034A73Eull, 0x18034A8ACull, 0x18034A8D3ull, 0x18034A90Cull
        };
        int shadow = 0;
        int six;
        int three;
        for (unsigned i = 0; i < sizeof live / sizeof live[0]; ++i)
            if (prey_switch_block(live[i])) shadow = 1;
        if (prey_switch_block(0x18034A895ull) != block_18034A895
            || prey_switch_block(0x18034A8A5ull) != block_18034A8A5 || shadow)
            switch_stop("case hole");
        six = case_run(block_18034A895, 0x18034A895ull, 6u);
        three = case_run(block_18034A8A5, 0x18034A8A5ull, 3u);
        if (!six || !three) switch_stop("case");
        case_log = 1;
        fprintf(stderr, "PREY_SWITCH_CASE holes=2 shadow=0 passed\n");
        fprintf(stderr, "PREY_CASE_SELF_TEST six=1 three=1 epilogue=1 passed\n");
    }
    {
        static const uint64_t live[] = {
            0x1810EA170ull, 0x1810EA1A0ull, 0x1810EA690ull, 0x1810EA6B0ull, 0x1810EB860ull
        };
        struct { uint64_t va; uint64_t disp; void (*fn)(CPU *); } holes[4] = {
            { 0x1810EA180ull, 0x11Cull, block_1810EA180 },
            { 0x1810EA190ull, 0x124ull, block_1810EA190 },
            { 0x1810EA670ull, 0x12Cull, block_1810EA670 },
            { 0x1810EA680ull, 0x1A0ull, block_1810EA680 }
        };
        int shadow = 0;
        int ok = 1;
        int live_ok;
        unsigned i;
        for (i = 0; i < sizeof live / sizeof live[0]; ++i)
            if (prey_switch_block(live[i])) shadow = 1;
        for (i = 0; i < 4; ++i) {
            if (prey_switch_block(holes[i].va) != holes[i].fn) shadow = 1;
            if (!lea_run(holes[i].va, holes[i].disp)) ok = 0;
        }
        live_ok = lea_run(0x1810EA170ull, 0xF4ull);
        if (shadow || !ok || !live_ok) {
            fprintf(stderr, "LEA shadow=%d holes=%d live=%d\n", shadow, ok, live_ok);
            switch_stop("lea");
        }
        lea_log = 1;
        fprintf(stderr, "PREY_SWITCH_LEA holes=4 shadow=0 passed\n");
        fprintf(stderr, "PREY_LEA_SELF_TEST disp11c=1 disp124=1 disp12c=1 disp1a0=1 live_f4=1 passed\n");
    }
    {
        static const uint64_t entries[] = {
            0x181055390ull, 0x1810553C0ull, 0x181055431ull, 0x181055439ull, 0x181055469ull, 0x1810554A6ull
        };
        static const uint64_t live[] = {
            0x181055330ull, 0x181055362ull, 0x18105549Dull, 0x181055550ull, 0x18105558Cull,
            0x1810556ABull, 0x1800A8C70ull, 0x181039020ull
        };
        unsigned found = 0;
        int shadow = 0;
        for (unsigned i = 0; i < sizeof entries / sizeof entries[0]; ++i)
            if (prey_switch_block(entries[i]) == prey_render_tail) ++found;
        for (unsigned i = 0; i < sizeof live / sizeof live[0]; ++i)
            if (prey_switch_block(live[i])) shadow = 1;
        if (found != 6 || shadow) {
            fprintf(stderr, "SWITCH render found=%u shadow=%d\n", found, shadow);
            switch_stop("render");
        }
        fprintf(stderr, "PREY_SWITCH_RENDER entries=6 shadow=0 passed\n");
        prey_render_tail_self_test();
    }
    {
        static const uint64_t live[] = {
            0x181898938ull, 0x181898D8Full, 0x181898DBCull, 0x181898D97ull
        };
        const unsigned char *code = (const unsigned char *)(uintptr_t)0x181898DE4ull;
        int shadow = 0;
        for (unsigned i = 0; i < sizeof live / sizeof live[0]; ++i)
            if (prey_switch_block(live[i])) shadow = 1;
        if (prey_switch_block(0x181898DE4ull) != prey_char_case || shadow ||
            code[0] != 0x48 || code[1] != 0x8B || code[2] != 0x03) {
            fprintf(stderr, "SWITCH char shadow=%d b=%02x %02x %02x\n", shadow, code[0], code[1], code[2]);
            switch_stop("char");
        }
        fprintf(stderr, "PREY_CHAR_CASE_SELF_TEST entry=0x181898de4 shadow=0 passed\n");
    }
    {
        static const uint64_t live[] = {
            0x1802F8BBCull, 0x1802F8B61ull, 0x1802F8B94ull, 0x1802F8BB1ull,
            0x1802F8A9Aull, 0x1802F8B20ull, 0x1802F8A46ull
        };
        int shadow = 0;
        unsigned i;
        for (i = 0; i < sizeof live / sizeof live[0]; ++i)
            if (prey_switch_block(live[i])) shadow = 1;
        if (shadow || prey_switch_block(0x1802F8C12ull) != block_1802F8C12)
            switch_stop("lvltype");
        fprintf(stderr, "PREY_LVLTYPE_SELF_TEST hole=0x1802f8c12 shadow=0 passed\n");
    }
    {
        static const uint64_t live[] = {
            0x180EBDF30ull, 0x180EBDF5Eull, 0x180EBE095ull, 0x180EBE0DDull,
            0x180EBE132ull, 0x180EBE137ull, 0x180EBE312ull, 0x180EBE081ull,
            0x180EBE07Dull, 0x180EBE0C7ull, 0x180EBE0C9ull, 0x180EBE706ull
        };
        static const struct { uint64_t va; void (*fn)(CPU *); } holes[] = {
            {0x180EBE33Cull, block_180EBE33C}, {0x180EBE492ull, block_180EBE492},
            {0x180EBE4BCull, block_180EBE4BC}, {0x180EBE4ECull, block_180EBE4EC},
            {0x180EBE562ull, block_180EBE562}, {0x180EBE6B2ull, block_180EBE6B2},
            {0x180EBE6DCull, block_180EBE6DC}
        };
        int shadow = 0;
        unsigned i;
        for (i = 0; i < sizeof live / sizeof live[0]; ++i)
            if (prey_switch_block(live[i])) shadow = 1;
        for (i = 0; i < sizeof holes / sizeof holes[0]; ++i)
            if (prey_switch_block(holes[i].va) != holes[i].fn) shadow = 1;
        if (shadow) switch_stop("factory");
        fprintf(stderr, "PREY_FACTORY_SELF_TEST holes=7 shadow=0 passed\n");
    }
    {
        static const uint64_t live[] = {
            0x1806347E0ull, 0x180634960ull, 0x1815657C0ull, 0x180632AD0ull
        };
        int shadow = 0;
        unsigned i;
        for (i = 0; i < sizeof live / sizeof live[0]; ++i)
            if (prey_switch_block(live[i])) shadow = 1;
        if (shadow || prey_switch_block(0x180634940ull) != block_180634940)
            switch_stop("vthunk");
        fprintf(stderr, "PREY_VTHUNK_SELF_TEST hole=0x180634940 shadow=0 passed\n");
    }
    {
        static const uint64_t live[] = {
            0x1816E6CD3ull, 0x1816E6CCDull, 0x1816E6B40ull, 0x1816E6CBEull
        };
        int shadow = 0;
        unsigned i;
        for (i = 0; i < sizeof live / sizeof live[0]; ++i)
            if (prey_switch_block(live[i])) shadow = 1;
        if (shadow || prey_switch_block(0x1816E6CE0ull) != block_1816E6CE0)
            switch_stop("vthunk2");
        fprintf(stderr, "PREY_VTHUNK_SELF_TEST hole=0x1816e6ce0 shadow=0 passed\n");
    }
    {
        static const uint64_t live[] = {
            0x180569C90ull, 0x180569CE8ull, 0x18056A04Eull, 0x18056A0DEull,
            0x18056A0E2ull, 0x18056F370ull, 0x18056F300ull
        };
        int shadow = 0;
        unsigned i;
        for (i = 0; i < sizeof live / sizeof live[0]; ++i)
            if (prey_switch_block(live[i])) shadow = 1;
        if (shadow || prey_switch_block(0x18056A096ull) != block_18056A096)
            switch_stop("tag");
        fprintf(stderr, "PREY_TAG_SELF_TEST hole=0x18056a096 shadow=0 passed\n");
    }
    {
        static const uint64_t live[] = {
            0x180964610ull, 0x180964657ull, 0x18096546Dull, 0x1803EC200ull,
            0x18092C940ull, 0x180962110ull, 0x180963120ull
        };
        int shadow = 0;
        unsigned i;
        for (i = 0; i < sizeof live / sizeof live[0]; ++i)
            if (prey_switch_block(live[i])) shadow = 1;
        if (shadow || prey_switch_block(0x18096493Dull) != block_18096493D)
            switch_stop("flow");
        fprintf(stderr, "PREY_FLOW_SELF_TEST hole=0x18096493d shadow=0 passed\n");
    }
    {
        static const uint64_t live[] = {
            0x18096E8E6ull, 0x18096E954ull, 0x1809705D6ull, 0x180970BF5ull,
            0x180970C6Dull
        };
        int shadow = 0;
        unsigned i;
        for (i = 0; i < sizeof live / sizeof live[0]; ++i)
            if (prey_switch_block(live[i])) shadow = 1;
        if (shadow || prey_switch_block(0x180970878ull) != block_180970878
            || prey_switch_block(0x1809709FDull) != block_1809709FD)
            switch_stop("ent878");
        fprintf(stderr, "PREY_ENT_SELF_TEST holes=0x180970878,0x1809709fd shadow=0 passed\n");
    }
    {
        static const uint64_t live[] = {
            0x1814697B0ull, 0x1814697CFull, 0x1814697FDull, 0x181469941ull,
            0x181469E94ull, 0x181469EBCull, 0x181469F08ull, 0x1810DE6D0ull,
            0x181262C30ull, 0x18146B410ull
        };
        const unsigned char *code972 = (const unsigned char *)(uintptr_t)0x181469972ull;
        int shadow = 0;
        unsigned i;
        for (i = 0; i < sizeof live / sizeof live[0]; ++i)
            if (prey_switch_block(live[i])) shadow = 1;
        if (shadow || prey_switch_block(0x18146997Eull) != block_18146997E
            || prey_switch_block(0x181469AA8ull) != block_181469AA8
            || prey_switch_block(0x181469972ull) != block_181469972
            || code972[0] != 0xC6 || code972[1] != 0x87 || code972[6] != 0x01
            || code972[7] != 0xE9 || code972[8] != 0x16 || code972[9] != 0x05)
            switch_stop("msg97e");
        fprintf(stderr, "PREY_MSG_SELF_TEST holes=0x181469972,0x18146997e,0x181469aa8 shadow=0 passed\n");
    }
    {
        static const uint64_t live[] = {
            0x18145578Cull, 0x181455A0Aull, 0x181455A12ull, 0x181450960ull,
            0x181180BC0ull, 0x181455A1Dull
        };
        static const unsigned char ab2[] = {
            0x48,0x8d,0x8e,0xf8,0,0,0,0x33,0xd2,0xe8,0,0xb1,0xd2,0xff,0xe9,0x45,0xff,0xff,0xff
        };
        const unsigned char *code = (const unsigned char *)(uintptr_t)0x181455AA4ull;
        int shadow = 0;
        unsigned i;
        for (i = 0; i < sizeof live / sizeof live[0]; ++i)
            if (prey_switch_block(live[i])) shadow = 1;
        if (shadow || prey_switch_block(0x181455AA4ull) != block_181455AA4
            || prey_switch_block(0x181455AB2ull) != block_181455AB2
            || memcmp((const void *)(uintptr_t)0x181455AB2ull, ab2, sizeof ab2)
            || code[0] != 0x48 || code[1] != 0x8D || code[2] != 0x4D || code[3] != 0x58
            || code[4] != 0xE8 || code[5] != 0xB3 || code[6] != 0xAE
            || code[7] != 0xFF || code[8] != 0xFF || code[9] != 0xE9
            || code[10] != 0x58 || code[11] != 0xFF || code[12] != 0xFF || code[13] != 0xFF)
            switch_stop("caseaa4");
        fprintf(stderr, "PREY_CASE_SELF_TEST holes=0x181455aa4,0x181455ab2 shadow=0 passed\n");
    }
    {
        static const uint64_t live[] = {
            0x1807DD40Bull, 0x1807DD9F0ull, 0x1807DD9F9ull, 0x1807DDA98ull,
            0x1807DE27Full, 0x1807DE2AFull, 0x1807DE2CFull
        };
        const unsigned char *code = (const unsigned char *)(uintptr_t)0x1807DE257ull;
        int shadow = 0;
        unsigned i;
        for (i = 0; i < sizeof live / sizeof live[0]; ++i)
            if (prey_switch_block(live[i])) shadow = 1;
        if (shadow || prey_switch_block(0x1807DE257ull) != block_1807DE257
            || code[0] != 0x0F || code[1] != 0xB7 || code[2] != 0x4C
            || code[3] != 0x24 || code[4] != 0x2C || code[5] != 0x85
            || code[6] != 0xC9 || code[7] != 0x74 || code[8] != 0x1F
            || code[9] != 0x83 || code[10] != 0xF9 || code[11] != 0x01
            || code[12] != 0x75 || code[13] != 0x4A)
            switch_stop("de257");
        fprintf(stderr, "PREY_DE257_SELF_TEST hole=0x1807de257 shadow=0 passed\n");
    }
    {
        static const uint64_t live[] = {
            0x1807DD40Bull, 0x1807DD471ull, 0x1807DD9F0ull, 0x1807DDA98ull,
            0x1807DE865ull, 0x1807DE8AFull, 0x1807DEC10ull, 0x1807DEE27ull
        };
        const unsigned char *code = (const unsigned char *)(uintptr_t)0x1807DE748ull;
        int shadow = 0;
        unsigned i;
        for (i = 0; i < sizeof live / sizeof live[0]; ++i)
            if (prey_switch_block(live[i])) shadow = 1;
        if (shadow || prey_switch_block(0x1807DE748ull) != block_1807DE748
            || prey_switch_block(0x1807DE257ull) != block_1807DE257
            || code[0] != 0x0F || code[1] != 0xB7 || code[2] != 0x4C
            || code[3] != 0x24 || code[4] != 0x2C || code[5] != 0x85
            || code[6] != 0xC9 || code[7] != 0x0F || code[8] != 0x84
            || code[9] != 0x10 || code[10] != 0x01 || code[11] != 0x00
            || code[12] != 0x00 || code[13] != 0x83)
            switch_stop("de748");
        fprintf(stderr, "PREY_DE748_SELF_TEST hole=0x1807de748 shadow=0 passed\n");
    }
    {
        static const uint64_t live[] = {
            0x18097B229ull, 0x18097B22Bull, 0x18097BA8Bull, 0x18097BB24ull
        };
        const unsigned char *code = (const unsigned char *)(uintptr_t)0x18097BB0Full;
        int shadow = 0;
        unsigned i;
        for (i = 0; i < sizeof live / sizeof live[0]; ++i)
            if (prey_switch_block(live[i])) shadow = 1;
        if (shadow || prey_switch_block(0x18097BB0Full) != block_18097BB0F
            || code[0] != 0x81 || code[1] != 0x65 || code[2] != 0x78
            || code[3] != 0xFF || code[4] != 0xFF || code[5] != 0xFF
            || code[6] != 0x7F || code[7] != 0x48 || code[8] != 0x81
            || code[9] != 0xC4 || code[13] != 0x00 || code[14] != 0x41
            || code[15] != 0x5E || code[19] != 0x5B || code[20] != 0xC3)
            switch_stop("bb0f");
        fprintf(stderr, "PREY_BB0F_SELF_TEST hole=0x18097bb0f shadow=0 passed\n");
    }
    {
        static const uint64_t live[] = {
            0x1817C8330ull, 0x1817C8372ull, 0x1817C8375ull, 0x1817C83C9ull,
            0x1817C841Full, 0x1817C8444ull, 0x1817C8606ull, 0x1817C865Aull,
            0x1817C86B7ull, 0x1817C870Cull, 0x1817C88DCull, 0x1817C8900ull
        };
        const unsigned char *code = (const unsigned char *)(uintptr_t)0x1817C88CBull;
        int shadow = 0;
        unsigned i;
        for (i = 0; i < sizeof live / sizeof live[0]; ++i)
            if (prey_switch_block(live[i])) shadow = 1;
        if (shadow || prey_switch_block(0x1817C88CBull) != block_1817C88CB
            || code[0] != 0x48 || code[1] != 0x81 || code[2] != 0xC4
            || code[3] != 0xD0 || code[7] != 0x41 || code[8] != 0x5C
            || code[9] != 0x5F || code[10] != 0x5E || code[11] != 0x5B
            || code[12] != 0x5D || code[13] != 0xC3)
            switch_stop("c88cb");
        fprintf(stderr, "PREY_C88CB_SELF_TEST hole=0x1817c88cb shadow=0 passed\n");
    }
    {
        static const uint64_t live[] = {
            0x1804F87A0ull, 0x1804F87D9ull, 0x1804F8A3Cull
        };
        const unsigned char *code = (const unsigned char *)(uintptr_t)0x1804F8A4Dull;
        int shadow = 0;
        unsigned i;
        for (i = 0; i < sizeof live / sizeof live[0]; ++i)
            if (prey_switch_block(live[i])) shadow = 1;
        if (shadow || prey_switch_block(0x1804F8A4Dull) != block_1804F8A4D ||
            code[0] != 0x48 || code[1] != 0x8B || code[2] != 0x07 ||
            code[0x20] != 0x48 || code[0x21] != 0xFF || code[0x22] != 0xA0 ||
            code[0x23] != 0x70 || code[0x24] != 0x02) {
            fprintf(stderr, "NODE8A4D shadow=%d b20=%02x %02x %02x %02x %02x\n",
                    shadow, code[0x20], code[0x21], code[0x22], code[0x23], code[0x24]);
            switch_stop("node8a4d");
        }
        fprintf(stderr, "PREY_NODE_SELF_TEST hole=0x1804f8a4d shadow=0 passed\n");
    }
    {
        static const uint64_t live[] = {
            0x1804F6D40ull, 0x1804F6D69ull, 0x1804F6FD2ull
        };
        const unsigned char *code = (const unsigned char *)(uintptr_t)0x1804F7012ull;
        int shadow = 0;
        unsigned i;
        for (i = 0; i < sizeof live / sizeof live[0]; ++i)
            if (prey_switch_block(live[i])) shadow = 1;
        if (shadow || prey_switch_block(0x1804F7012ull) != block_1804F7012 ||
            code[0] != 0x48 || code[1] != 0x8B || code[2] != 0x03 ||
            code[0x0A] != 0xBA || code[0x0B] != 0x01 ||
            code[0x1B] != 0x48 || code[0x1C] != 0xFF || code[0x1D] != 0xA0 ||
            code[0x1E] != 0x70 || code[0x1F] != 0x02) {
            fprintf(stderr, "ARM7012 shadow=%d b0=%02x %02x %02x b1b=%02x %02x %02x %02x %02x\n",
                    shadow, code[0], code[1], code[2],
                    code[0x1B], code[0x1C], code[0x1D], code[0x1E], code[0x1F]);
            switch_stop("arm7012");
        }
        fprintf(stderr, "PREY_ARM_SELF_TEST hole=0x1804f7012 shadow=0 passed\n");
    }
    {
        static const uint64_t live[] = {
            0x1804F6D40ull, 0x1804F6D69ull, 0x1804F6FD2ull
        };
        const unsigned char *code = (const unsigned char *)(uintptr_t)0x1804F6FF3ull;
        int shadow = 0;
        unsigned i;
        for (i = 0; i < sizeof live / sizeof live[0]; ++i)
            if (prey_switch_block(live[i])) shadow = 1;
        if (shadow || prey_switch_block(0x1804F6FF3ull) != block_1804F6FF3 ||
            code[0] != 0x48 || code[1] != 0x8B || code[2] != 0x03 ||
            code[0x0A] != 0x33 || code[0x0B] != 0xD2 ||
            code[0x18] != 0x48 || code[0x19] != 0xFF || code[0x1A] != 0xA0 ||
            code[0x1B] != 0x70 || code[0x1C] != 0x02) {
            fprintf(stderr, "TAIL6FF3 shadow=%d b0=%02x %02x %02x b0a=%02x %02x b18=%02x %02x %02x\n",
                    shadow, code[0], code[1], code[2], code[0x0A], code[0x0B],
                    code[0x18], code[0x19], code[0x1A]);
            switch_stop("tail6ff3");
        }
        fprintf(stderr, "PREY_TAIL_SELF_TEST hole=0x1804f6ff3 shadow=0 passed\n");
    }
    {
        static const uint64_t live[] = {
            0x180964610ull, 0x180964654ull, 0x180964657ull, 0x180964672ull, 0x180964687ull,
            0x18096484Aull, 0x1809648EAull, 0x18096497Aull, 0x180964C37ull,
            0x1809650CFull, 0x18096544Eull, 0x180965460ull,
            0x18096546Dull, 0x1803EC200ull, 0x18092C940ull, 0x180962110ull,
            0x180962250ull, 0x180962410ull, 0x180962630ull,
            0x180963120ull, 0x1803FBB30ull
        };
        static const struct { uint64_t va; void (*fn)(CPU *); } holes[] = {
            {0x180964862ull, block_180964862},
            {0x1809648A8ull, block_1809648A8},
            {0x1809648FAull, block_1809648FA},
            {0x1809649A8ull, block_1809649A8},
            {0x180964B39ull, block_180964B39},
            {0x1809651BAull, block_1809651BA},
            {0x180965426ull, block_180965426},
            {0x18096530Cull, block_18096530C},
            {0x180965324ull, block_180965324},
            {0x18096533Cull, block_18096533C},
            {0x180965354ull, block_180965354},
            {0x18096543Bull, block_18096543B},
            {0x18096536Dull, block_18096536D}
        };
        const unsigned char *code36d = (const unsigned char *)(uintptr_t)0x18096536Dull;
        const unsigned char *code9a8 = (const unsigned char *)(uintptr_t)0x1809649A8ull;
        const unsigned char *codeb39 = (const unsigned char *)(uintptr_t)0x180964B39ull;
        const unsigned char *code51ba = (const unsigned char *)(uintptr_t)0x1809651BAull;
        int shadow = 0;
        unsigned i;
        for (i = 0; i < sizeof live / sizeof live[0]; ++i)
            if (prey_switch_block(live[i])) shadow = 1;
        for (i = 0; i < sizeof holes / sizeof holes[0]; ++i)
            if (prey_switch_block(holes[i].va) != holes[i].fn) shadow = 1;
        if (code36d[0] != 0x48 || code36d[1] != 0x8B || code36d[2] != 0x4F || code36d[3] != 0x38)
            shadow = 1;
        if (code9a8[0] != 0xF6 || code9a8[1] != 0x47 || code9a8[2] != 0x54 || code9a8[3] != 0x01 ||
            code9a8[6] != 0xBB || code9a8[7] != 0x0A)
            shadow = 1;
        if (codeb39[0] != 0xF6 || codeb39[1] != 0x47 || codeb39[2] != 0x54 || codeb39[3] != 0x01 ||
            codeb39[6] != 0x2A || codeb39[7] != 0x09)
            shadow = 1;
        if (code51ba[0] != 0x48 || code51ba[1] != 0x8B || code51ba[2] != 0x5A || code51ba[3] != 0x10)
            shadow = 1;
        if (shadow) switch_stop("flow9");
        fprintf(stderr, "PREY_FLOW_SELF_TEST holes=0x180964862,0x1809648a8,0x1809648fa,0x1809649a8,0x180964b39,0x1809651ba,0x180965426,0x18096530c,0x180965324,0x18096533c,0x180965354,0x18096543b,0x18096536d shadow=0 passed\n");
    }
    {
        static const uint64_t live[] = {
            0x181611830ull, 0x181611854ull, 0x181611997ull, 0x181611B39ull,
            0x181611B4Full, 0x181611C4Aull, 0x181611C5Aull, 0x18147DF50ull,
            0x181611FD0ull, 0x181610870ull, 0x181370370ull, 0x181614380ull
        };
        int shadow = 0;
        unsigned i;
        for (i = 0; i < sizeof live / sizeof live[0]; ++i)
            if (prey_switch_block(live[i])) shadow = 1;
        if (shadow || prey_switch_block(0x1816119EFull) != block_1816119EF)
            switch_stop("kind9ef");
        fprintf(stderr, "PREY_KIND_SELF_TEST hole=0x1816119ef shadow=0 passed\n");
    }
    {
        /* r9=0 takes the real early-out, so this drives the shipped repair
         * and the lifted prologue without painting a triangle. The grid is a
         * private buffer, never the static 128 KB image. */
        static const uint64_t live[] = {
            0x18023B596ull, 0x18023C04Eull, 0x18023C0FBull, 0x18023CB20ull
        };
        const unsigned char *b510 = (const unsigned char *)(uintptr_t)0x18023B510ull;
        const unsigned char *c080 = (const unsigned char *)(uintptr_t)0x18023C080ull;
        uint8_t *obj = (uint8_t *)calloc(1, 0x20100u);
        uint8_t *grid = (uint8_t *)calloc(1, 16u);
        uint8_t *mat = (uint8_t *)calloc(1, 64u);
        uint8_t *stack = (uint8_t *)calloc(1, 0x2000u);
        void (*fn510)(CPU *) = prey_switch_block(0x18023B510ull);
        void (*fn080)(CPU *) = prey_switch_block(0x18023C080ull);
        int shadow = 0;
        unsigned i;
        uintptr_t entry;
        for (i = 0; i < sizeof live / sizeof live[0]; ++i)
            if (prey_switch_block(live[i])) shadow = 1;
        if (!obj || !grid || !mat || !stack || !fn510 || !fn080 || shadow
            || fn510 == fn080
            || b510[0] != 0x4C || b510[1] != 0x8B || b510[2] != 0xDC
            || b510[3] != 0x56 || b510[7] != 0x48 || b510[8] != 0x81
            || b510[9] != 0xEC || b510[10] != 0x70 || b510[11] != 0x07
            || c080[0] != 0x48 || c080[1] != 0x8B || c080[2] != 0xC4
            || c080[3] != 0x55 || c080[8] != 0x81 || c080[9] != 0xEC
            || c080[10] != 0x50 || c080[11] != 0x07) {
            fprintf(stderr, "OCCL setup shadow=%d fn=%p %p b0=%02x c0=%02x\n",
                    shadow, (void *)fn510, (void *)fn080,
                    b510 ? b510[0] : 0, c080 ? c080[0] : 0);
            switch_stop("occlude");
        }
        entry = ((uintptr_t)stack + 0x1800u + 8u) & ~(uintptr_t)15u;
        entry += 8u;
        wr32((uint64_t)(uintptr_t)grid, 0xA5A5A5A5u);
        wr64((uint64_t)(uintptr_t)obj + 0x68ull, (uint64_t)(uintptr_t)grid);
        obj[16] = 0x5A;
        occl_quiet = 1;
        for (i = 0; i < 2; ++i) {
            CPU cpu;
            void (*fn)(CPU *) = i ? fn080 : fn510;
            uint32_t counter = 40u + i;
            memset(&cpu, 0, sizeof cpu);
            memset(obj, 0, 16);
            if (i) {
                wr32((uint64_t)(uintptr_t)obj + 0, 0xFFFFFFFFu);
                wr32((uint64_t)(uintptr_t)obj + 4, 0xFFFFFFFFu);
                wr32((uint64_t)(uintptr_t)obj + 8, 0xFFFFFFFFu);
                wr32((uint64_t)(uintptr_t)obj + 12, 0xFFFFFFFFu);
            }
            wr32((uint64_t)(uintptr_t)obj + 0x20080ull, counter);
            cpu.rcx = (uint64_t)(uintptr_t)obj;
            cpu.rdx = (uint64_t)(uintptr_t)mat;
            cpu.r8 = (uint64_t)(uintptr_t)grid;
            cpu.r9 = 0;
            cpu.rsp = (uint64_t)entry;
            fn(&cpu);
            if (memcmp(obj, occl_dim, 16) != 0 || obj[16] != 0x5A
                || rd64((uint64_t)(uintptr_t)obj + 0x68ull) != (uint64_t)(uintptr_t)grid
                || rd32((uint64_t)(uintptr_t)grid) != 0xA5A5A5A5u
                || rd32((uint64_t)(uintptr_t)obj + 0x20080ull) != counter + 1u
                || (uint64_t)(uintptr_t)grid == occl_grid_va) {
                fprintf(stderr,
                        "OCCL run=%u ctr=%08" PRIx32 " hdr=%08" PRIx32 " guard=%02x\n",
                        i, rd32((uint64_t)(uintptr_t)obj + 0x20080ull),
                        rd32((uint64_t)(uintptr_t)obj), obj[16]);
                switch_stop("occlude");
            }
        }
        {
            CPU cpu;
            memset(&cpu, 0, sizeof cpu);
            memcpy(obj, occl_dim, 16);
            wr32((uint64_t)(uintptr_t)obj + 0x20080ull, 7u);
            cpu.rcx = (uint64_t)(uintptr_t)obj;
            cpu.rdx = (uint64_t)(uintptr_t)mat;
            cpu.r8 = (uint64_t)(uintptr_t)grid;
            cpu.r9 = 0;
            cpu.rsp = (uint64_t)entry;
            fn510(&cpu);
            if (memcmp(obj, occl_dim, 16) != 0
                || rd32((uint64_t)(uintptr_t)obj + 0x20080ull) != 8u)
                switch_stop("occlude");
        }
        {
            /* The paint site must substitute far-Z for a hole past the
             * 128 KB grid and must still read the grid and the host stack. */
            CPU cpu;
            CPU *saved = prey_cpu;
            uint32_t hole_before[4];
            uint32_t grid_before;
            uint32_t stackv[4] = { 1u, 2u, 3u, 4u };
            const uint64_t hole = 0x182480000ull;
            const uint64_t grid_va = 0x18245AF00ull;
            XMM got;
            XMM poison;
            memcpy(hole_before, (const void *)(uintptr_t)hole, 16);
            grid_before = rd32(grid_va);
            memset(&cpu, 0, sizeof cpu);
            memset(&poison, 0, sizeof poison);
            poison.u32[0] = poison.u32[1] = poison.u32[2] = poison.u32[3] = 0x11111111u;
            cpu.rip = 0x18023BF20ull;
            prey_cpu = &cpu;
            __atomic_store_n(&prey_occl_depth, 1, __ATOMIC_RELAXED);
            got = rdxm(hole);
            wrxm(hole, poison);
            if (got.u32[0] != 0x501502F9u || got.u32[3] != 0x501502F9u
                || memcmp((const void *)(uintptr_t)hole, hole_before, 16) != 0)
                switch_stop("occlude");
            got = rdxm(grid_va);
            if (got.u32[0] != grid_before) switch_stop("occlude");
            got = rdxm((uint64_t)(uintptr_t)stackv);
            if (memcmp(&got, stackv, 16) != 0) switch_stop("occlude");
            cpu.rip = 0x18023C9F0ull;
            got = rdxm(hole);
            if (got.u32[0] != 0x501502F9u) switch_stop("occlude");
            cpu.rip = 0x18023CD90ull;
            got = rdxm(hole);
            if (got.u32[0] != 0x501502F9u) switch_stop("occlude");
            cpu.rip = 0;
            got = rdxm(hole);
            if (memcmp(&got, hole_before, 16) != 0) switch_stop("occlude");
            __atomic_store_n(&prey_occl_depth, 0, __ATOMIC_RELAXED);
            cpu.rip = 0x18023BF20ull;
            got = rdxm(hole);
            if (memcmp(&got, hole_before, 16) != 0) switch_stop("occlude");
            prey_cpu = saved;
        }
        occl_quiet = 0;
        free(obj);
        free(grid);
        free(mat);
        free(stack);
        fprintf(stderr, "PREY_OCCL_SELF_TEST holes=0x18023b510,0x18023c080 shadow=0 passed\n");
    }
    prey_key_case_self_test();
    prey_menu_jump_self_test();
}
