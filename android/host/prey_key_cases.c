/* Key-id table at 0x181914364. L_0001819120FD jumps through it with jmp rcx.
 * Slots that land past `dispatch(); return;` were deleted by -O2 and are not
 * function entries, so image lookup misses. Each body below is the owning
 * lifted function with a label at the hole. The switch enters there and does
 * not run the live prefix. Do not register a real function entry here. */
#include "win64.h"

void (*prey_switch_block(uint64_t target))(CPU *);

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static _Noreturn void key_miss(CPU *c) {
    fprintf(stderr, "STOP key case rip=0x%" PRIx64 "\n", c->rip);
    fflush(stderr);
    _Exit(73);
}

static void key_body_181913262(CPU *c);
static void key_body_181913952(CPU *c);
static void key_body_181914143(CPU *c);


void prey_key_case(CPU *c) {
    static unsigned n;
    if (n < 8) {
        ++n;
        fprintf(stderr, "PREY_KEY_CASE rip=0x%" PRIx64 " ebx=0x%" PRIx32 "\n",
                c->rip, (uint32_t)c->rbx);
    }
    switch (c->rip) {
    case 0x18191330Full: key_body_181913262(c); return;
    case 0x181913377ull: key_body_181913262(c); return;
    case 0x1819133FAull: key_body_181913262(c); return;
    case 0x18191343Eull: key_body_181913262(c); return;
    case 0x18191349Eull: key_body_181913262(c); return;
    case 0x1819134FEull: key_body_181913262(c); return;
    case 0x18191355Eull: key_body_181913262(c); return;
    case 0x181913596ull: key_body_181913262(c); return;
    case 0x1819135DAull: key_body_181913262(c); return;
    case 0x18191361Eull: key_body_181913262(c); return;
    case 0x181913688ull: key_body_181913262(c); return;
    case 0x1819136D2ull: key_body_181913262(c); return;
    case 0x181913740ull: key_body_181913262(c); return;
    case 0x1819137AEull: key_body_181913262(c); return;
    case 0x1819137F8ull: key_body_181913262(c); return;
    case 0x18191384Aull: key_body_181913262(c); return;
    case 0x18191389Cull: key_body_181913262(c); return;
    case 0x1819138E9ull: key_body_181913262(c); return;
    case 0x181913983ull: key_body_181913952(c); return;
    case 0x181913B45ull: key_body_181913952(c); return;
    case 0x181913B99ull: key_body_181913952(c); return;
    case 0x181913D18ull: key_body_181913952(c); return;
    case 0x181913E60ull: key_body_181913952(c); return;
    case 0x181913F02ull: key_body_181913952(c); return;
    case 0x181913F5Aull: key_body_181913952(c); return;
    case 0x181913FAEull: key_body_181913952(c); return;
    case 0x181914002ull: key_body_181913952(c); return;
    case 0x181914059ull: key_body_181913952(c); return;
    case 0x1819140B0ull: key_body_181913952(c); return;
    case 0x1819140F9ull: key_body_181913952(c); return;
    case 0x181914154ull: key_body_181914143(c); return;
    case 0x1819142A9ull: key_body_181914143(c); return;
    default: key_miss(c);
    }
}

int prey_key_is_hole(uint64_t target) {
    switch (target) {
    case 0x18191330Full:
    case 0x181913377ull:
    case 0x1819133FAull:
    case 0x18191343Eull:
    case 0x18191349Eull:
    case 0x1819134FEull:
    case 0x18191355Eull:
    case 0x181913596ull:
    case 0x1819135DAull:
    case 0x18191361Eull:
    case 0x181913688ull:
    case 0x1819136D2ull:
    case 0x181913740ull:
    case 0x1819137AEull:
    case 0x1819137F8ull:
    case 0x18191384Aull:
    case 0x18191389Cull:
    case 0x1819138E9ull:
    case 0x181913983ull:
    case 0x181913B45ull:
    case 0x181913B99ull:
    case 0x181913D18ull:
    case 0x181913E60ull:
    case 0x181913F02ull:
    case 0x181913F5Aull:
    case 0x181913FAEull:
    case 0x181914002ull:
    case 0x181914059ull:
    case 0x1819140B0ull:
    case 0x1819140F9ull:
    case 0x181914154ull:
    case 0x1819142A9ull:
        return 1;
    default:
        return 0;
    }
}

static void key_body_181913262(CPU *c)
{
    switch (c->rip) {
    case 0x18191330Full: goto L_key_18191330F;
    case 0x181913377ull: goto L_key_181913377;
    case 0x1819133FAull: goto L_key_1819133FA;
    case 0x18191343Eull: goto L_key_18191343E;
    case 0x18191349Eull: goto L_key_18191349E;
    case 0x1819134FEull: goto L_key_1819134FE;
    case 0x18191355Eull: goto L_key_18191355E;
    case 0x181913596ull: goto L_key_181913596;
    case 0x1819135DAull: goto L_key_1819135DA;
    case 0x18191361Eull: goto L_key_18191361E;
    case 0x181913688ull: goto L_key_181913688;
    case 0x1819136D2ull: goto L_key_1819136D2;
    case 0x181913740ull: goto L_key_181913740;
    case 0x1819137AEull: goto L_key_1819137AE;
    case 0x1819137F8ull: goto L_key_1819137F8;
    case 0x18191384Aull: goto L_key_18191384A;
    case 0x18191389Cull: goto L_key_18191389C;
    case 0x1819138E9ull: goto L_key_1819138E9;
    default: key_miss(c);
    }
    c->rip = 0x181913262ull;
    SET64(c->rax, rd64((c->r14 + 0xF0ull)));                     /* 000181913262: mov rax, qword ptr [r14 + 0xf0] */
    flags_sub(c, rd8((c->rax + 0x558ull)), 0x1u, 1);             /* 000181913269: cmp byte ptr [rax + 0x558], 1 */
    if (!c->zf) goto L_000181914323;                             /* 000181913270: jne 0x181914323 */
    SET64(c->rax, rd64((c->rsi)));                               /* 000181913276: mov rax, qword ptr [rsi] */
    SET64(c->rcx, c->rsi);                                       /* 000181913279: mov rcx, rsi */
    { uint64_t _ct = rd64((c->rax + 0xA8ull)); push64(c, 0x181913282ull); dispatch(c, _ct); } c->rip = 0x181913282ull; /* 00018191327C: call qword ptr [rax + 0xa8] */
    flags_logicz(c, c->rax & c->rax, 8);                         /* 000181913282: test rax, rax */
    if (c->zf) goto L_000181913292;                              /* 000181913285: je 0x181913292 */
    SET32(c->rcx, 0x400u);                                       /* 000181913287: mov ecx, 0x400 */
    wr32((c->rax + 0x25E8ull), (uint32_t)(flags_logicz(c, rd32((c->rax + 0x25E8ull)) | R32(c->rcx), 4))); /* 00018191328C: or dword ptr [rax + 0x25e8], ecx */
L_000181913292:
    c->rip = 0x181913292ull;
    SET64(c->rbx, rd64((c->r15 + 0x80ull)));                     /* 000181913292: mov rbx, qword ptr [r15 + 0x80] */
    SET64(c->rcx, (c->rsp + 0x30ull));                           /* 000181913299: lea rcx, [rsp + 0x30] */
    SET64(c->rdx, c->r14);                                       /* 00018191329E: mov rdx, r14 */
    push64(c, 0x1819132A6ull); dispatch(c, 0x18186F9C0ull); c->rip = 0x1819132A6ull; /* 0001819132A1: call 0x18186f9c0 */
    SET32(c->rcx, (rd8((c->rbx + 0x19Full))));                   /* 0001819132A6: movzx ecx, byte ptr [rbx + 0x19f] */
    SET32(c->rax, flags_logicz(c, R32(c->rax) & 0xFFFFFFu, 4));  /* 0001819132AD: and eax, 0xffffff */
    SET32(c->rcx, op_shl(c, R32(c->rcx), 0x18u, 4));             /* 0001819132B2: shl ecx, 0x18 */
    SET32(c->rcx, flags_logicz(c, R32(c->rcx) | R32(c->rax), 4)); /* 0001819132B5: or ecx, eax */
    wr32((c->rbx + 0x1ACull), (uint32_t)(R32(c->rcx)));          /* 0001819132B7: mov dword ptr [rbx + 0x1ac], ecx */
    SET64(c->rcx, rd64((c->r15 + 0x100ull)));                    /* 0001819132BD: mov rcx, qword ptr [r15 + 0x100] */
    flags_logicz(c, c->rcx & c->rcx, 8);                         /* 0001819132C4: test rcx, rcx */
    if (c->zf) goto L_000181914143;                              /* 0001819132C7: je 0x181914143 */
    SET64(c->rax, rd64((c->r15 + 0x80ull)));                     /* 0001819132CD: mov rax, qword ptr [r15 + 0x80] */
    SET32(c->rdx, rd32((c->rax + 0x1ACull)));                    /* 0001819132D4: mov edx, dword ptr [rax + 0x1ac] */
    SET32(c->rdx, flags_logicz(c, R32(c->rdx) & 0xFFFFFFu, 4));  /* 0001819132DA: and edx, 0xffffff */
    wr8((c->rcx), (uint8_t)(R8L(c->rdx)));                       /* 0001819132E0: mov byte ptr [rcx], dl */
    SET32(c->rcx, R32(c->rdx));                                  /* 0001819132E2: mov ecx, edx */
    SET64(c->rax, rd64((c->r15 + 0x100ull)));                    /* 0001819132E4: mov rax, qword ptr [r15 + 0x100] */
    SET32(c->rcx, op_shr(c, R32(c->rcx), 0x8u, 4));              /* 0001819132EB: shr ecx, 8 */
    SET32(c->rdx, op_shr(c, R32(c->rdx), 0x10u, 4));             /* 0001819132EE: shr edx, 0x10 */
    wr8((c->rax + 0x1ull), (uint8_t)(R8L(c->rcx)));              /* 0001819132F1: mov byte ptr [rax + 1], cl */
    SET64(c->rcx, (c->rsp + 0x30ull));                           /* 0001819132F4: lea rcx, [rsp + 0x30] */
    SET64(c->rax, rd64((c->r15 + 0x100ull)));                    /* 0001819132F9: mov rax, qword ptr [r15 + 0x100] */
    wr8((c->rax + 0x2ull), (uint8_t)(R8L(c->rdx)));              /* 000181913300: mov byte ptr [rax + 2], dl */
    push64(c, 0x181913308ull); dispatch(c, 0x18186EC60ull); c->rip = 0x181913308ull; /* 000181913303: call 0x18186ec60 */
    SET8L(c->rax, 0x1u);                                         /* 000181913308: mov al, 1 */
    dispatch(c, 0x181913231ull); return;                         /* 00018191330A: jmp 0x181913231 */
L_key_18191330F:
    SET64(c->rax, rd64((c->r14 + 0xF0ull)));                     /* 00018191330F: mov rax, qword ptr [r14 + 0xf0] */
    flags_sub(c, rd8((c->rax + 0x558ull)), 0x1u, 1);             /* 000181913316: cmp byte ptr [rax + 0x558], 1 */
    if (!c->zf) goto L_000181914323;                             /* 00018191331D: jne 0x181914323 */
    SET64(c->rax, rd64((c->rsi)));                               /* 000181913323: mov rax, qword ptr [rsi] */
    SET64(c->rcx, c->rsi);                                       /* 000181913326: mov rcx, rsi */
    { uint64_t _ct = rd64((c->rax + 0xE0ull)); push64(c, 0x18191332Full); dispatch(c, _ct); } c->rip = 0x18191332Full; /* 000181913329: call qword ptr [rax + 0xe0] */
    SET64(c->rdx, c->rax);                                       /* 00018191332F: mov rdx, rax */
    SET64(c->rcx, (c->rsp + 0x30ull));                           /* 000181913332: lea rcx, [rsp + 0x30] */
    push64(c, 0x18191333Cull); dispatch(c, 0x18186FAC0ull); c->rip = 0x18191333Cull; /* 000181913337: call 0x18186fac0 */
    flags_logicz(c, R8L(c->rax) & R8L(c->rax), 1);               /* 00018191333C: test al, al */
    if (c->zf) goto L_00018191335C;                              /* 00018191333E: je 0x18191335c */
    SET32(c->rax, 0x800u);                                       /* 000181913340: mov eax, 0x800 */
    SET64(c->rcx, (c->rsp + 0x30ull));                           /* 000181913345: lea rcx, [rsp + 0x30] */
    wr32((c->rsi + 0xE8ull), (uint32_t)(flags_logicz(c, rd32((c->rsi + 0xE8ull)) | R32(c->rax), 4))); /* 00018191334A: or dword ptr [rsi + 0xe8], eax */
    push64(c, 0x181913355ull); dispatch(c, 0x18186EC60ull); c->rip = 0x181913355ull; /* 000181913350: call 0x18186ec60 */
    SET8L(c->rax, 0x1u);                                         /* 000181913355: mov al, 1 */
    dispatch(c, 0x181913231ull); return;                         /* 000181913357: jmp 0x181913231 */
L_00018191335C:
    c->rip = 0x18191335Cull;
    wr32((c->rsi + 0xE8ull), (uint32_t)(flags_logicz(c, rd32((c->rsi + 0xE8ull)) & 0xFFFFF7FFu, 4))); /* 00018191335C: and dword ptr [rsi + 0xe8], 0xfffff7ff */
    SET64(c->rcx, (c->rsp + 0x30ull));                           /* 000181913366: lea rcx, [rsp + 0x30] */
    push64(c, 0x181913370ull); dispatch(c, 0x18186EC60ull); c->rip = 0x181913370ull; /* 00018191336B: call 0x18186ec60 */
    SET8L(c->rax, 0x1u);                                         /* 000181913370: mov al, 1 */
    dispatch(c, 0x181913231ull); return;                         /* 000181913372: jmp 0x181913231 */
L_key_181913377:
    SET64(c->rax, rd64((c->r14 + 0xF0ull)));                     /* 000181913377: mov rax, qword ptr [r14 + 0xf0] */
    flags_sub(c, rd8((c->rax + 0x558ull)), 0x1u, 1);             /* 00018191337E: cmp byte ptr [rax + 0x558], 1 */
    if (!c->zf) goto L_000181914323;                             /* 000181913385: jne 0x181914323 */
    SET64(c->rax, rd64((c->rsi)));                               /* 00018191338B: mov rax, qword ptr [rsi] */
    SET64(c->rcx, c->rsi);                                       /* 00018191338E: mov rcx, rsi */
    { uint64_t _ct = rd64((c->rax + 0xE0ull)); push64(c, 0x181913397ull); dispatch(c, _ct); } c->rip = 0x181913397ull; /* 000181913391: call qword ptr [rax + 0xe0] */
    SET64(c->rdx, c->rax);                                       /* 000181913397: mov rdx, rax */
    SET64(c->rcx, (c->rsp + 0x30ull));                           /* 00018191339A: lea rcx, [rsp + 0x30] */
    push64(c, 0x1819133A4ull); dispatch(c, 0x18186FAC0ull); c->rip = 0x1819133A4ull; /* 00018191339F: call 0x18186fac0 */
    flags_logicz(c, R8L(c->rax) & R8L(c->rax), 1);               /* 0001819133A4: test al, al */
    if (c->zf) goto L_0001819133CF;                              /* 0001819133A6: je 0x1819133cf */
    wr16((c->rsi + 0x160ull), (uint16_t)(flags_logicz(c, rd16((c->rsi + 0x160ull)) | 0x8u, 2))); /* 0001819133A8: or word ptr [rsi + 0x160], 8 */
    SET64(c->rcx, (c->rsp + 0x30ull));                           /* 0001819133B0: lea rcx, [rsp + 0x30] */
    SET64(c->rax, rd64((c->r15 + 0x80ull)));                     /* 0001819133B5: mov rax, qword ptr [r15 + 0x80] */
    wr8((c->rax + 0x1C8ull), (uint8_t)(flags_logicz(c, rd8((c->rax + 0x1C8ull)) | 0x2u, 1))); /* 0001819133BC: or byte ptr [rax + 0x1c8], 2 */
    push64(c, 0x1819133C8ull); dispatch(c, 0x18186EC60ull); c->rip = 0x1819133C8ull; /* 0001819133C3: call 0x18186ec60 */
    SET8L(c->rax, 0x1u);                                         /* 0001819133C8: mov al, 1 */
    dispatch(c, 0x181913231ull); return;                         /* 0001819133CA: jmp 0x181913231 */
L_0001819133CF:
    c->rip = 0x1819133CFull;
    SET32(c->rax, 0xFFF7u);                                      /* 0001819133CF: mov eax, 0xfff7 */
    SET64(c->rcx, (c->rsp + 0x30ull));                           /* 0001819133D4: lea rcx, [rsp + 0x30] */
    wr16((c->rsi + 0x160ull), (uint16_t)(flags_logicz(c, rd16((c->rsi + 0x160ull)) & R16(c->rax), 2))); /* 0001819133D9: and word ptr [rsi + 0x160], ax */
    SET64(c->rax, rd64((c->r15 + 0x80ull)));                     /* 0001819133E0: mov rax, qword ptr [r15 + 0x80] */
    wr8((c->rax + 0x1C8ull), (uint8_t)(flags_logicz(c, rd8((c->rax + 0x1C8ull)) | 0x2u, 1))); /* 0001819133E7: or byte ptr [rax + 0x1c8], 2 */
    push64(c, 0x1819133F3ull); dispatch(c, 0x18186EC60ull); c->rip = 0x1819133F3ull; /* 0001819133EE: call 0x18186ec60 */
    SET8L(c->rax, 0x1u);                                         /* 0001819133F3: mov al, 1 */
    dispatch(c, 0x181913231ull); return;                         /* 0001819133F5: jmp 0x181913231 */
L_key_1819133FA:
    SET64(c->rax, rd64((c->r14 + 0xF0ull)));                     /* 0001819133FA: mov rax, qword ptr [r14 + 0xf0] */
    flags_sub(c, rd8((c->rax + 0x558ull)), 0x1u, 1);             /* 000181913401: cmp byte ptr [rax + 0x558], 1 */
    if (!c->zf) goto L_000181914323;                             /* 000181913408: jne 0x181914323 */
    SET64(c->rdx, c->r14);                                       /* 00018191340E: mov rdx, r14 */
    SET64(c->rcx, (c->rsp + 0x30ull));                           /* 000181913411: lea rcx, [rsp + 0x30] */
    push64(c, 0x18191341Bull); dispatch(c, 0x18186FAC0ull); c->rip = 0x18191341Bull; /* 000181913416: call 0x18186fac0 */
    flags_logicz(c, R8L(c->rax) & R8L(c->rax), 1);               /* 00018191341B: test al, al */
    SET64(c->rax, rd64((c->r15 + 0x80ull)));                     /* 00018191341D: mov rax, qword ptr [r15 + 0x80] */
    if (c->zf) goto L_000181913432;                              /* 000181913424: je 0x181913432 */
    wr8((c->rax + 0x1C6ull), (uint8_t)(flags_logicz(c, rd8((c->rax + 0x1C6ull)) | 0x80u, 1))); /* 000181913426: or byte ptr [rax + 0x1c6], 0x80 */
    goto L_000181913952;                                         /* 00018191342D: jmp 0x181913952 */
L_000181913432:
    c->rip = 0x181913432ull;
    wr8((c->rax + 0x1C6ull), (uint8_t)(flags_logicz(c, rd8((c->rax + 0x1C6ull)) & 0x7Fu, 1))); /* 000181913432: and byte ptr [rax + 0x1c6], 0x7f */
    goto L_000181913952;                                         /* 000181913439: jmp 0x181913952 */
L_key_18191343E:
    SET64(c->rax, rd64((c->r14 + 0xF0ull)));                     /* 00018191343E: mov rax, qword ptr [r14 + 0xf0] */
    flags_sub(c, rd8((c->rax + 0x558ull)), 0x1u, 1);             /* 000181913445: cmp byte ptr [rax + 0x558], 1 */
    if (!c->zf) goto L_000181914323;                             /* 00018191344C: jne 0x181914323 */
    SET64(c->rbx, rd64((c->r15 + 0x80ull)));                     /* 000181913452: mov rbx, qword ptr [r15 + 0x80] */
    SET64(c->rcx, (c->rsp + 0x30ull));                           /* 000181913459: lea rcx, [rsp + 0x30] */
    SET64(c->rdx, c->r14);                                       /* 00018191345E: mov rdx, r14 */
    push64(c, 0x181913466ull); dispatch(c, 0x18186F580ull); c->rip = 0x181913466ull; /* 000181913461: call 0x18186f580 */
    { XMM _s = c->xmm[1]; c->xmm[1].u64[0] ^= _s.u64[0]; c->xmm[1].u64[1] ^= _s.u64[1]; } /* 000181913466: xorps xmm1, xmm1 */
    SET32(c->r8, 0xFFu);                                         /* 000181913469: mov r8d, 0xff */
    c->xmm[1].f32[0] = (float)(c->xmm[0].f64[0]);                /* 00018191346F: cvtsd2ss xmm1, xmm0 */
    c->xmm[1].f32[0] = guest_mulss(c->xmm[1].f32[0], rdss(GVA(0x181C82BE0))); /* 000181913473: mulss xmm1, dword ptr [rip + 0x36f765] */
    c->xmm[1].f32[0] = guest_addss(c->xmm[1].f32[0], rdss(GVA(0x181C7EB24))); /* 00018191347B: addss xmm1, dword ptr [rip + 0x36b6a1] */
    SET64(c->rcx, sse_cvtt_i64(c->xmm[1].f32[0]));               /* 000181913483: cvttss2si rcx, xmm1 */
    flags_sub(c, R32(c->rcx), R32(c->r8), 4);                    /* 000181913488: cmp ecx, r8d */
    SET32(c->rax, (R8L(c->rcx)));                                /* 00018191348B: movzx eax, cl */
    SET32(c->r8, (c->cf) ? (uint32_t)(R32(c->rax)) : R32(c->r8)); /* 00018191348E: cmovb r8d, eax */
    wr8((c->rbx + 0x198ull), (uint8_t)(R8L(c->r8)));             /* 000181913492: mov byte ptr [rbx + 0x198], r8b */
    goto L_000181913952;                                         /* 000181913499: jmp 0x181913952 */
L_key_18191349E:
    SET64(c->rax, rd64((c->r14 + 0xF0ull)));                     /* 00018191349E: mov rax, qword ptr [r14 + 0xf0] */
    flags_sub(c, rd8((c->rax + 0x558ull)), 0x1u, 1);             /* 0001819134A5: cmp byte ptr [rax + 0x558], 1 */
    if (!c->zf) goto L_000181914323;                             /* 0001819134AC: jne 0x181914323 */
    SET64(c->rbx, rd64((c->r15 + 0x80ull)));                     /* 0001819134B2: mov rbx, qword ptr [r15 + 0x80] */
    SET64(c->rcx, (c->rsp + 0x30ull));                           /* 0001819134B9: lea rcx, [rsp + 0x30] */
    SET64(c->rdx, c->r14);                                       /* 0001819134BE: mov rdx, r14 */
    push64(c, 0x1819134C6ull); dispatch(c, 0x18186F580ull); c->rip = 0x1819134C6ull; /* 0001819134C1: call 0x18186f580 */
    { XMM _s = c->xmm[1]; c->xmm[1].u64[0] ^= _s.u64[0]; c->xmm[1].u64[1] ^= _s.u64[1]; } /* 0001819134C6: xorps xmm1, xmm1 */
    SET32(c->r8, 0xFFu);                                         /* 0001819134C9: mov r8d, 0xff */
    c->xmm[1].f32[0] = (float)(c->xmm[0].f64[0]);                /* 0001819134CF: cvtsd2ss xmm1, xmm0 */
    c->xmm[1].f32[0] = guest_mulss(c->xmm[1].f32[0], rdss(GVA(0x181C82BE0))); /* 0001819134D3: mulss xmm1, dword ptr [rip + 0x36f705] */
    c->xmm[1].f32[0] = guest_addss(c->xmm[1].f32[0], rdss(GVA(0x181C7EB24))); /* 0001819134DB: addss xmm1, dword ptr [rip + 0x36b641] */
    SET64(c->rcx, sse_cvtt_i64(c->xmm[1].f32[0]));               /* 0001819134E3: cvttss2si rcx, xmm1 */
    flags_sub(c, R32(c->rcx), R32(c->r8), 4);                    /* 0001819134E8: cmp ecx, r8d */
    SET32(c->rax, (R8L(c->rcx)));                                /* 0001819134EB: movzx eax, cl */
    SET32(c->r8, (c->cf) ? (uint32_t)(R32(c->rax)) : R32(c->r8)); /* 0001819134EE: cmovb r8d, eax */
    wr8((c->rbx + 0x199ull), (uint8_t)(R8L(c->r8)));             /* 0001819134F2: mov byte ptr [rbx + 0x199], r8b */
    goto L_000181913952;                                         /* 0001819134F9: jmp 0x181913952 */
L_key_1819134FE:
    SET64(c->rax, rd64((c->r14 + 0xF0ull)));                     /* 0001819134FE: mov rax, qword ptr [r14 + 0xf0] */
    flags_sub(c, rd8((c->rax + 0x558ull)), 0x1u, 1);             /* 000181913505: cmp byte ptr [rax + 0x558], 1 */
    if (!c->zf) goto L_000181914323;                             /* 00018191350C: jne 0x181914323 */
    SET64(c->rbx, rd64((c->r15 + 0x80ull)));                     /* 000181913512: mov rbx, qword ptr [r15 + 0x80] */
    SET64(c->rcx, (c->rsp + 0x30ull));                           /* 000181913519: lea rcx, [rsp + 0x30] */
    SET64(c->rdx, c->r14);                                       /* 00018191351E: mov rdx, r14 */
    push64(c, 0x181913526ull); dispatch(c, 0x18186F580ull); c->rip = 0x181913526ull; /* 000181913521: call 0x18186f580 */
    { XMM _s = c->xmm[1]; c->xmm[1].u64[0] ^= _s.u64[0]; c->xmm[1].u64[1] ^= _s.u64[1]; } /* 000181913526: xorps xmm1, xmm1 */
    SET32(c->r8, 0xFFu);                                         /* 000181913529: mov r8d, 0xff */
    c->xmm[1].f32[0] = (float)(c->xmm[0].f64[0]);                /* 00018191352F: cvtsd2ss xmm1, xmm0 */
    c->xmm[1].f32[0] = guest_mulss(c->xmm[1].f32[0], rdss(GVA(0x181C82BE0))); /* 000181913533: mulss xmm1, dword ptr [rip + 0x36f6a5] */
    c->xmm[1].f32[0] = guest_addss(c->xmm[1].f32[0], rdss(GVA(0x181C7EB24))); /* 00018191353B: addss xmm1, dword ptr [rip + 0x36b5e1] */
    SET64(c->rcx, sse_cvtt_i64(c->xmm[1].f32[0]));               /* 000181913543: cvttss2si rcx, xmm1 */
    flags_sub(c, R32(c->rcx), R32(c->r8), 4);                    /* 000181913548: cmp ecx, r8d */
    SET32(c->rax, (R8L(c->rcx)));                                /* 00018191354B: movzx eax, cl */
    SET32(c->r8, (c->cf) ? (uint32_t)(R32(c->rax)) : R32(c->r8)); /* 00018191354E: cmovb r8d, eax */
    wr8((c->rbx + 0x19Aull), (uint8_t)(R8L(c->r8)));             /* 000181913552: mov byte ptr [rbx + 0x19a], r8b */
    goto L_000181913952;                                         /* 000181913559: jmp 0x181913952 */
L_key_18191355E:
    SET64(c->rax, rd64((c->r14 + 0xF0ull)));                     /* 00018191355E: mov rax, qword ptr [r14 + 0xf0] */
    flags_sub(c, rd8((c->rax + 0x558ull)), 0x1u, 1);             /* 000181913565: cmp byte ptr [rax + 0x558], 1 */
    if (!c->zf) goto L_000181914323;                             /* 00018191356C: jne 0x181914323 */
    SET64(c->rbx, rd64((c->r15 + 0x80ull)));                     /* 000181913572: mov rbx, qword ptr [r15 + 0x80] */
    SET64(c->rcx, (c->rsp + 0x30ull));                           /* 000181913579: lea rcx, [rsp + 0x30] */
    SET64(c->rdx, c->r14);                                       /* 00018191357E: mov rdx, r14 */
    push64(c, 0x181913586ull); dispatch(c, 0x18186F580ull); c->rip = 0x181913586ull; /* 000181913581: call 0x18186f580 */
    SET64(c->rax, sse_cvtt_i64(c->xmm[0].f64[0]));               /* 000181913586: cvttsd2si rax, xmm0 */
    wr8((c->rbx + 0x1C5ull), (uint8_t)(R8L(c->rax)));            /* 00018191358B: mov byte ptr [rbx + 0x1c5], al */
    goto L_000181913952;                                         /* 000181913591: jmp 0x181913952 */
L_key_181913596:
    SET64(c->rax, rd64((c->r14 + 0xF0ull)));                     /* 000181913596: mov rax, qword ptr [r14 + 0xf0] */
    flags_sub(c, rd8((c->rax + 0x558ull)), 0x1u, 1);             /* 00018191359D: cmp byte ptr [rax + 0x558], 1 */
    if (!c->zf) goto L_000181914323;                             /* 0001819135A4: jne 0x181914323 */
    SET64(c->rbx, rd64((c->r15 + 0x80ull)));                     /* 0001819135AA: mov rbx, qword ptr [r15 + 0x80] */
    SET64(c->rcx, (c->rsp + 0x30ull));                           /* 0001819135B1: lea rcx, [rsp + 0x30] */
    SET64(c->rdx, c->r14);                                       /* 0001819135B6: mov rdx, r14 */
    push64(c, 0x1819135BEull); dispatch(c, 0x18186FAC0ull); c->rip = 0x1819135BEull; /* 0001819135B9: call 0x18186fac0 */
    flags_logicz(c, R8L(c->rax) & R8L(c->rax), 1);               /* 0001819135BE: test al, al */
    if (c->zf) goto L_0001819135CE;                              /* 0001819135C0: je 0x1819135ce */
    wr8((c->rbx + 0x1C7ull), (uint8_t)(flags_logicz(c, rd8((c->rbx + 0x1C7ull)) | 0x1u, 1))); /* 0001819135C2: or byte ptr [rbx + 0x1c7], 1 */
    goto L_000181913952;                                         /* 0001819135C9: jmp 0x181913952 */
L_0001819135CE:
    c->rip = 0x1819135CEull;
    wr8((c->rbx + 0x1C7ull), (uint8_t)(flags_logicz(c, rd8((c->rbx + 0x1C7ull)) & 0xFEu, 1))); /* 0001819135CE: and byte ptr [rbx + 0x1c7], 0xfe */
    goto L_000181913952;                                         /* 0001819135D5: jmp 0x181913952 */
L_key_1819135DA:
    SET64(c->rax, rd64((c->r14 + 0xF0ull)));                     /* 0001819135DA: mov rax, qword ptr [r14 + 0xf0] */
    flags_sub(c, rd8((c->rax + 0x558ull)), 0x1u, 1);             /* 0001819135E1: cmp byte ptr [rax + 0x558], 1 */
    if (!c->zf) goto L_000181914323;                             /* 0001819135E8: jne 0x181914323 */
    SET64(c->rbx, rd64((c->r15 + 0x80ull)));                     /* 0001819135EE: mov rbx, qword ptr [r15 + 0x80] */
    SET64(c->rcx, (c->rsp + 0x30ull));                           /* 0001819135F5: lea rcx, [rsp + 0x30] */
    SET64(c->rdx, c->r14);                                       /* 0001819135FA: mov rdx, r14 */
    push64(c, 0x181913602ull); dispatch(c, 0x18186FAC0ull); c->rip = 0x181913602ull; /* 0001819135FD: call 0x18186fac0 */
    flags_logicz(c, R8L(c->rax) & R8L(c->rax), 1);               /* 000181913602: test al, al */
    if (c->zf) goto L_000181913612;                              /* 000181913604: je 0x181913612 */
    wr8((c->rbx + 0x1C7ull), (uint8_t)(flags_logicz(c, rd8((c->rbx + 0x1C7ull)) | 0x2u, 1))); /* 000181913606: or byte ptr [rbx + 0x1c7], 2 */
    goto L_000181913952;                                         /* 00018191360D: jmp 0x181913952 */
L_000181913612:
    c->rip = 0x181913612ull;
    wr8((c->rbx + 0x1C7ull), (uint8_t)(flags_logicz(c, rd8((c->rbx + 0x1C7ull)) & 0xFDu, 1))); /* 000181913612: and byte ptr [rbx + 0x1c7], 0xfd */
    goto L_000181913952;                                         /* 000181913619: jmp 0x181913952 */
L_key_18191361E:
    SET64(c->rax, rd64((c->r14 + 0xF0ull)));                     /* 00018191361E: mov rax, qword ptr [r14 + 0xf0] */
    flags_sub(c, rd8((c->rax + 0x558ull)), 0x1u, 1);             /* 000181913625: cmp byte ptr [rax + 0x558], 1 */
    if (!c->zf) goto L_000181914323;                             /* 00018191362C: jne 0x181914323 */
    SET64(c->rax, rd64((c->r15 + 0x80ull)));                     /* 000181913632: mov rax, qword ptr [r15 + 0x80] */
    SET64(c->rcx, (c->rsp + 0x30ull));                           /* 000181913639: lea rcx, [rsp + 0x30] */
    SET64(c->rdx, c->r14);                                       /* 00018191363E: mov rdx, r14 */
    wr8((c->rax + 0x19Bull), (uint8_t)(flags_logicz(c, rd8((c->rax + 0x19Bull)) & 0xFEu, 1))); /* 000181913641: and byte ptr [rax + 0x19b], 0xfe */
    SET64(c->rbx, rd64((c->r15 + 0x80ull)));                     /* 000181913648: mov rbx, qword ptr [r15 + 0x80] */
    push64(c, 0x181913654ull); dispatch(c, 0x18186F580ull); c->rip = 0x181913654ull; /* 00018191364F: call 0x18186f580 */
    { XMM _s = c->xmm[2]; c->xmm[2].u64[0] ^= _s.u64[0]; c->xmm[2].u64[1] ^= _s.u64[1]; } /* 000181913654: xorps xmm2, xmm2 */
    c->xmm[2].f32[0] = (float)(c->xmm[0].f64[0]);                /* 000181913657: cvtsd2ss xmm2, xmm0 */
    { XMM _s = c->xmm[0]; c->xmm[0].u64[0] ^= _s.u64[0]; c->xmm[0].u64[1] ^= _s.u64[1]; } /* 00018191365B: xorps xmm0, xmm0 */
    c->xmm[2].f32[0] = guest_mulss(c->xmm[2].f32[0], rdss(GVA(0x181C83C4C))); /* 00018191365E: mulss xmm2, dword ptr [rip + 0x3705e6] */
    c->xmm[2].f32[0] = sse_minf(c->xmm[2].f32[0], rdss(GVA(0x181C83C4C))); /* 000181913666: minss xmm2, dword ptr [rip + 0x3705de] */
    c->xmm[2].f32[0] = sse_maxf(c->xmm[2].f32[0], c->xmm[0].f32[0]); /* 00018191366E: maxss xmm2, xmm0 */
    SET64(c->rax, sse_cvtt_i64(c->xmm[2].f32[0]));               /* 000181913672: cvttss2si rax, xmm2 */
    wr8((c->rbx + 0x19Full), (uint8_t)(R8L(c->rax)));            /* 000181913677: mov byte ptr [rbx + 0x19f], al */
    wr8((c->rbx + 0x1AFull), (uint8_t)(R8L(c->rax)));            /* 00018191367D: mov byte ptr [rbx + 0x1af], al */
    goto L_000181913952;                                         /* 000181913683: jmp 0x181913952 */
L_key_181913688:
    SET64(c->rax, rd64((c->r14 + 0xF0ull)));                     /* 000181913688: mov rax, qword ptr [r14 + 0xf0] */
    flags_sub(c, rd8((c->rax + 0x558ull)), 0x1u, 1);             /* 00018191368F: cmp byte ptr [rax + 0x558], 1 */
    if (!c->zf) goto L_000181914323;                             /* 000181913696: jne 0x181914323 */
    SET64(c->rax, rd64((c->r15 + 0x80ull)));                     /* 00018191369C: mov rax, qword ptr [r15 + 0x80] */
    SET64(c->rcx, (c->rsp + 0x30ull));                           /* 0001819136A3: lea rcx, [rsp + 0x30] */
    SET64(c->rdx, c->r14);                                       /* 0001819136A8: mov rdx, r14 */
    wr8((c->rax + 0x19Bull), (uint8_t)(flags_logicz(c, rd8((c->rax + 0x19Bull)) & 0xFEu, 1))); /* 0001819136AB: and byte ptr [rax + 0x19b], 0xfe */
    SET64(c->rbx, rd64((c->r15 + 0x80ull)));                     /* 0001819136B2: mov rbx, qword ptr [r15 + 0x80] */
    push64(c, 0x1819136BEull); dispatch(c, 0x18186F580ull); c->rip = 0x1819136BEull; /* 0001819136B9: call 0x18186f580 */
    { XMM _s = c->xmm[1]; c->xmm[1].u64[0] ^= _s.u64[0]; c->xmm[1].u64[1] ^= _s.u64[1]; } /* 0001819136BE: xorps xmm1, xmm1 */
    SET64(c->rcx, c->rbx);                                       /* 0001819136C1: mov rcx, rbx */
    c->xmm[1].f32[0] = (float)(c->xmm[0].f64[0]);                /* 0001819136C4: cvtsd2ss xmm1, xmm0 */
    push64(c, 0x1819136CDull); dispatch(c, 0x181915040ull); c->rip = 0x1819136CDull; /* 0001819136C8: call 0x181915040 */
    goto L_000181913952;                                         /* 0001819136CD: jmp 0x181913952 */
L_key_1819136D2:
    SET64(c->rax, rd64((c->r14 + 0xF0ull)));                     /* 0001819136D2: mov rax, qword ptr [r14 + 0xf0] */
    flags_sub(c, rd8((c->rax + 0x558ull)), 0x1u, 1);             /* 0001819136D9: cmp byte ptr [rax + 0x558], 1 */
    if (!c->zf) goto L_000181914323;                             /* 0001819136E0: jne 0x181914323 */
    SET64(c->rax, rd64((c->r15 + 0x80ull)));                     /* 0001819136E6: mov rax, qword ptr [r15 + 0x80] */
    SET64(c->rcx, (c->rsp + 0x30ull));                           /* 0001819136ED: lea rcx, [rsp + 0x30] */
    SET64(c->rdx, c->r14);                                       /* 0001819136F2: mov rdx, r14 */
    wr8((c->rax + 0x19Bull), (uint8_t)(flags_logicz(c, rd8((c->rax + 0x19Bull)) & 0xFEu, 1))); /* 0001819136F5: and byte ptr [rax + 0x19b], 0xfe */
    SET64(c->rbx, rd64((c->r15 + 0x80ull)));                     /* 0001819136FC: mov rbx, qword ptr [r15 + 0x80] */
    push64(c, 0x181913708ull); dispatch(c, 0x18186F580ull); c->rip = 0x181913708ull; /* 000181913703: call 0x18186f580 */
    { XMM _s = c->xmm[1]; c->xmm[1].u64[0] ^= _s.u64[0]; c->xmm[1].u64[1] ^= _s.u64[1]; } /* 000181913708: xorps xmm1, xmm1 */
    SET32(c->r8, 0xFFu);                                         /* 00018191370B: mov r8d, 0xff */
    c->xmm[1].f32[0] = (float)(c->xmm[0].f64[0]);                /* 000181913711: cvtsd2ss xmm1, xmm0 */
    c->xmm[1].f32[0] = guest_mulss(c->xmm[1].f32[0], rdss(GVA(0x181C82BE0))); /* 000181913715: mulss xmm1, dword ptr [rip + 0x36f4c3] */
    c->xmm[1].f32[0] = guest_addss(c->xmm[1].f32[0], rdss(GVA(0x181C7EB24))); /* 00018191371D: addss xmm1, dword ptr [rip + 0x36b3ff] */
    SET64(c->rcx, sse_cvtt_i64(c->xmm[1].f32[0]));               /* 000181913725: cvttss2si rcx, xmm1 */
    flags_sub(c, R32(c->rcx), R32(c->r8), 4);                    /* 00018191372A: cmp ecx, r8d */
    SET32(c->rax, (R8L(c->rcx)));                                /* 00018191372D: movzx eax, cl */
    SET32(c->r8, (c->cf) ? (uint32_t)(R32(c->rax)) : R32(c->r8)); /* 000181913730: cmovb r8d, eax */
    wr8((c->rbx + 0x19Cull), (uint8_t)(R8L(c->r8)));             /* 000181913734: mov byte ptr [rbx + 0x19c], r8b */
    goto L_000181913952;                                         /* 00018191373B: jmp 0x181913952 */
L_key_181913740:
    SET64(c->rax, rd64((c->r14 + 0xF0ull)));                     /* 000181913740: mov rax, qword ptr [r14 + 0xf0] */
    flags_sub(c, rd8((c->rax + 0x558ull)), 0x1u, 1);             /* 000181913747: cmp byte ptr [rax + 0x558], 1 */
    if (!c->zf) goto L_000181914323;                             /* 00018191374E: jne 0x181914323 */
    SET64(c->rax, rd64((c->r15 + 0x80ull)));                     /* 000181913754: mov rax, qword ptr [r15 + 0x80] */
    SET64(c->rcx, (c->rsp + 0x30ull));                           /* 00018191375B: lea rcx, [rsp + 0x30] */
    SET64(c->rdx, c->r14);                                       /* 000181913760: mov rdx, r14 */
    wr8((c->rax + 0x19Bull), (uint8_t)(flags_logicz(c, rd8((c->rax + 0x19Bull)) & 0xFEu, 1))); /* 000181913763: and byte ptr [rax + 0x19b], 0xfe */
    SET64(c->rbx, rd64((c->r15 + 0x80ull)));                     /* 00018191376A: mov rbx, qword ptr [r15 + 0x80] */
    push64(c, 0x181913776ull); dispatch(c, 0x18186F580ull); c->rip = 0x181913776ull; /* 000181913771: call 0x18186f580 */
    { XMM _s = c->xmm[1]; c->xmm[1].u64[0] ^= _s.u64[0]; c->xmm[1].u64[1] ^= _s.u64[1]; } /* 000181913776: xorps xmm1, xmm1 */
    SET32(c->r8, 0xFFu);                                         /* 000181913779: mov r8d, 0xff */
    c->xmm[1].f32[0] = (float)(c->xmm[0].f64[0]);                /* 00018191377F: cvtsd2ss xmm1, xmm0 */
    c->xmm[1].f32[0] = guest_mulss(c->xmm[1].f32[0], rdss(GVA(0x181C82BE0))); /* 000181913783: mulss xmm1, dword ptr [rip + 0x36f455] */
    c->xmm[1].f32[0] = guest_addss(c->xmm[1].f32[0], rdss(GVA(0x181C7EB24))); /* 00018191378B: addss xmm1, dword ptr [rip + 0x36b391] */
    SET64(c->rcx, sse_cvtt_i64(c->xmm[1].f32[0]));               /* 000181913793: cvttss2si rcx, xmm1 */
    flags_sub(c, R32(c->rcx), R32(c->r8), 4);                    /* 000181913798: cmp ecx, r8d */
    SET32(c->rax, (R8L(c->rcx)));                                /* 00018191379B: movzx eax, cl */
    SET32(c->r8, (c->cf) ? (uint32_t)(R32(c->rax)) : R32(c->r8)); /* 00018191379E: cmovb r8d, eax */
    wr8((c->rbx + 0x19Dull), (uint8_t)(R8L(c->r8)));             /* 0001819137A2: mov byte ptr [rbx + 0x19d], r8b */
    goto L_000181913952;                                         /* 0001819137A9: jmp 0x181913952 */
L_key_1819137AE:
    SET64(c->rax, rd64((c->r14 + 0xF0ull)));                     /* 0001819137AE: mov rax, qword ptr [r14 + 0xf0] */
    flags_sub(c, rd8((c->rax + 0x558ull)), 0x1u, 1);             /* 0001819137B5: cmp byte ptr [rax + 0x558], 1 */
    if (!c->zf) goto L_000181914323;                             /* 0001819137BC: jne 0x181914323 */
    SET64(c->rax, rd64((c->r15 + 0x80ull)));                     /* 0001819137C2: mov rax, qword ptr [r15 + 0x80] */
    SET64(c->rcx, (c->rsp + 0x30ull));                           /* 0001819137C9: lea rcx, [rsp + 0x30] */
    SET64(c->rdx, c->r14);                                       /* 0001819137CE: mov rdx, r14 */
    wr8((c->rax + 0x19Bull), (uint8_t)(flags_logicz(c, rd8((c->rax + 0x19Bull)) & 0xFEu, 1))); /* 0001819137D1: and byte ptr [rax + 0x19b], 0xfe */
    SET64(c->rbx, rd64((c->r15 + 0x80ull)));                     /* 0001819137D8: mov rbx, qword ptr [r15 + 0x80] */
    push64(c, 0x1819137E4ull); dispatch(c, 0x18186F580ull); c->rip = 0x1819137E4ull; /* 0001819137DF: call 0x18186f580 */
    { XMM _s = c->xmm[1]; c->xmm[1].u64[0] ^= _s.u64[0]; c->xmm[1].u64[1] ^= _s.u64[1]; } /* 0001819137E4: xorps xmm1, xmm1 */
    SET64(c->rcx, c->rbx);                                       /* 0001819137E7: mov rcx, rbx */
    c->xmm[1].f32[0] = (float)(c->xmm[0].f64[0]);                /* 0001819137EA: cvtsd2ss xmm1, xmm0 */
    push64(c, 0x1819137F3ull); dispatch(c, 0x1819150E0ull); c->rip = 0x1819137F3ull; /* 0001819137EE: call 0x1819150e0 */
    goto L_000181913952;                                         /* 0001819137F3: jmp 0x181913952 */
L_key_1819137F8:
    SET64(c->rax, rd64((c->r14 + 0xF0ull)));                     /* 0001819137F8: mov rax, qword ptr [r14 + 0xf0] */
    flags_sub(c, rd8((c->rax + 0x558ull)), 0x1u, 1);             /* 0001819137FF: cmp byte ptr [rax + 0x558], 1 */
    if (!c->zf) goto L_000181914323;                             /* 000181913806: jne 0x181914323 */
    SET64(c->rax, rd64((c->r15 + 0x80ull)));                     /* 00018191380C: mov rax, qword ptr [r15 + 0x80] */
    SET64(c->rcx, (c->rsp + 0x30ull));                           /* 000181913813: lea rcx, [rsp + 0x30] */
    SET64(c->rdx, c->r14);                                       /* 000181913818: mov rdx, r14 */
    wr8((c->rax + 0x19Bull), (uint8_t)(flags_logicz(c, rd8((c->rax + 0x19Bull)) & 0xFEu, 1))); /* 00018191381B: and byte ptr [rax + 0x19b], 0xfe */
    SET64(c->rbx, rd64((c->r15 + 0x80ull)));                     /* 000181913822: mov rbx, qword ptr [r15 + 0x80] */
    push64(c, 0x18191382Eull); dispatch(c, 0x18186FAC0ull); c->rip = 0x18191382Eull; /* 000181913829: call 0x18186fac0 */
    flags_logicz(c, R8L(c->rax) & R8L(c->rax), 1);               /* 00018191382E: test al, al */
    if (c->zf) goto L_00018191383E;                              /* 000181913830: je 0x18191383e */
    wr8((c->rbx + 0x19Bull), (uint8_t)(flags_logicz(c, rd8((c->rbx + 0x19Bull)) | 0x40u, 1))); /* 000181913832: or byte ptr [rbx + 0x19b], 0x40 */
    goto L_000181913952;                                         /* 000181913839: jmp 0x181913952 */
L_00018191383E:
    c->rip = 0x18191383Eull;
    wr8((c->rbx + 0x19Bull), (uint8_t)(flags_logicz(c, rd8((c->rbx + 0x19Bull)) & 0xBFu, 1))); /* 00018191383E: and byte ptr [rbx + 0x19b], 0xbf */
    goto L_000181913952;                                         /* 000181913845: jmp 0x181913952 */
L_key_18191384A:
    SET64(c->rax, rd64((c->r14 + 0xF0ull)));                     /* 00018191384A: mov rax, qword ptr [r14 + 0xf0] */
    flags_sub(c, rd8((c->rax + 0x558ull)), 0x1u, 1);             /* 000181913851: cmp byte ptr [rax + 0x558], 1 */
    if (!c->zf) goto L_000181914323;                             /* 000181913858: jne 0x181914323 */
    SET64(c->rax, rd64((c->r15 + 0x80ull)));                     /* 00018191385E: mov rax, qword ptr [r15 + 0x80] */
    SET64(c->rcx, (c->rsp + 0x30ull));                           /* 000181913865: lea rcx, [rsp + 0x30] */
    SET64(c->rdx, c->r14);                                       /* 00018191386A: mov rdx, r14 */
    wr8((c->rax + 0x19Bull), (uint8_t)(flags_logicz(c, rd8((c->rax + 0x19Bull)) & 0xFEu, 1))); /* 00018191386D: and byte ptr [rax + 0x19b], 0xfe */
    SET64(c->rbx, rd64((c->r15 + 0x80ull)));                     /* 000181913874: mov rbx, qword ptr [r15 + 0x80] */
    push64(c, 0x181913880ull); dispatch(c, 0x18186FAC0ull); c->rip = 0x181913880ull; /* 00018191387B: call 0x18186fac0 */
    flags_logicz(c, R8L(c->rax) & R8L(c->rax), 1);               /* 000181913880: test al, al */
    if (c->zf) goto L_000181913890;                              /* 000181913882: je 0x181913890 */
    wr8((c->rbx + 0x19Bull), (uint8_t)(flags_logicz(c, rd8((c->rbx + 0x19Bull)) | 0x20u, 1))); /* 000181913884: or byte ptr [rbx + 0x19b], 0x20 */
    goto L_000181913952;                                         /* 00018191388B: jmp 0x181913952 */
L_000181913890:
    c->rip = 0x181913890ull;
    wr8((c->rbx + 0x19Bull), (uint8_t)(flags_logicz(c, rd8((c->rbx + 0x19Bull)) & 0xDFu, 1))); /* 000181913890: and byte ptr [rbx + 0x19b], 0xdf */
    goto L_000181913952;                                         /* 000181913897: jmp 0x181913952 */
L_key_18191389C:
    SET64(c->rax, rd64((c->r14 + 0xF0ull)));                     /* 00018191389C: mov rax, qword ptr [r14 + 0xf0] */
    flags_sub(c, rd8((c->rax + 0x558ull)), 0x1u, 1);             /* 0001819138A3: cmp byte ptr [rax + 0x558], 1 */
    if (!c->zf) goto L_000181914323;                             /* 0001819138AA: jne 0x181914323 */
    SET64(c->rax, rd64((c->r15 + 0x80ull)));                     /* 0001819138B0: mov rax, qword ptr [r15 + 0x80] */
    SET64(c->rcx, (c->rsp + 0x30ull));                           /* 0001819138B7: lea rcx, [rsp + 0x30] */
    SET64(c->rdx, c->r14);                                       /* 0001819138BC: mov rdx, r14 */
    wr8((c->rax + 0x19Bull), (uint8_t)(flags_logicz(c, rd8((c->rax + 0x19Bull)) & 0xFEu, 1))); /* 0001819138BF: and byte ptr [rax + 0x19b], 0xfe */
    SET64(c->rbx, rd64((c->r15 + 0x80ull)));                     /* 0001819138C6: mov rbx, qword ptr [r15 + 0x80] */
    push64(c, 0x1819138D2ull); dispatch(c, 0x18186F9C0ull); c->rip = 0x1819138D2ull; /* 0001819138CD: call 0x18186f9c0 */
    flags_sub(c, R32(c->rax), 0x1u, 4);                          /* 0001819138D2: cmp eax, 1 */
    if ((c->cf || c->zf)) goto L_0001819138E0;                   /* 0001819138D5: jbe 0x1819138e0 */
    wr8((c->rbx + 0x19Bull), (uint8_t)(flags_logicz(c, rd8((c->rbx + 0x19Bull)) | 0x80u, 1))); /* 0001819138D7: or byte ptr [rbx + 0x19b], 0x80 */
    goto L_000181913952;                                         /* 0001819138DE: jmp 0x181913952 */
L_0001819138E0:
    c->rip = 0x1819138E0ull;
    wr8((c->rbx + 0x19Bull), (uint8_t)(flags_logicz(c, rd8((c->rbx + 0x19Bull)) & 0x7Fu, 1))); /* 0001819138E0: and byte ptr [rbx + 0x19b], 0x7f */
    goto L_000181913952;                                         /* 0001819138E7: jmp 0x181913952 */
L_key_1819138E9:
    SET64(c->rax, rd64((c->r14 + 0xF0ull)));                     /* 0001819138E9: mov rax, qword ptr [r14 + 0xf0] */
    flags_sub(c, rd8((c->rax + 0x558ull)), 0x1u, 1);             /* 0001819138F0: cmp byte ptr [rax + 0x558], 1 */
    if (!c->zf) goto L_000181914323;                             /* 0001819138F7: jne 0x181914323 */
    SET64(c->rax, rd64((c->r15 + 0x80ull)));                     /* 0001819138FD: mov rax, qword ptr [r15 + 0x80] */
    SET64(c->rcx, (c->rsp + 0x30ull));                           /* 000181913904: lea rcx, [rsp + 0x30] */
    SET64(c->rdx, c->r14);                                       /* 000181913909: mov rdx, r14 */
    wr8((c->rax + 0x19Bull), (uint8_t)(flags_logicz(c, rd8((c->rax + 0x19Bull)) & 0xFEu, 1))); /* 00018191390C: and byte ptr [rax + 0x19b], 0xfe */
    SET64(c->rbx, rd64((c->r15 + 0x80ull)));                     /* 000181913913: mov rbx, qword ptr [r15 + 0x80] */
    push64(c, 0x18191391Full); dispatch(c, 0x18186F580ull); c->rip = 0x18191391Full; /* 00018191391A: call 0x18186f580 */
    { XMM _s = c->xmm[1]; c->xmm[1].u64[0] ^= _s.u64[0]; c->xmm[1].u64[1] ^= _s.u64[1]; } /* 00018191391F: xorps xmm1, xmm1 */
    SET32(c->r8, 0xFFu);                                         /* 000181913922: mov r8d, 0xff */
    c->xmm[1].f32[0] = (float)(c->xmm[0].f64[0]);                /* 000181913928: cvtsd2ss xmm1, xmm0 */
    c->xmm[1].f32[0] = guest_mulss(c->xmm[1].f32[0], rdss(GVA(0x181C82BE0))); /* 00018191392C: mulss xmm1, dword ptr [rip + 0x36f2ac] */
    c->xmm[1].f32[0] = guest_addss(c->xmm[1].f32[0], rdss(GVA(0x181C7EB24))); /* 000181913934: addss xmm1, dword ptr [rip + 0x36b1e8] */
    SET64(c->rdx, sse_cvtt_i64(c->xmm[1].f32[0]));               /* 00018191393C: cvttss2si rdx, xmm1 */
    flags_sub(c, R32(c->rdx), R32(c->r8), 4);                    /* 000181913941: cmp edx, r8d */
    SET32(c->rax, (R8L(c->rdx)));                                /* 000181913944: movzx eax, dl */
    SET32(c->r8, (c->cf) ? (uint32_t)(R32(c->rax)) : R32(c->r8)); /* 000181913947: cmovb r8d, eax */
    wr8((c->rbx + 0x19Eull), (uint8_t)(R8L(c->r8)));             /* 00018191394B: mov byte ptr [rbx + 0x19e], r8b */
L_000181913952:
    c->rip = 0x181913952ull;
    SET64(c->rax, rd64((c->rsi)));                               /* 000181913952: mov rax, qword ptr [rsi] */
    SET64(c->rcx, c->rsi);                                       /* 000181913955: mov rcx, rsi */
    { uint64_t _ct = rd64((c->rax + 0xA8ull)); push64(c, 0x18191395Eull); dispatch(c, _ct); } c->rip = 0x18191395Eull; /* 000181913958: call qword ptr [rax + 0xa8] */
    flags_logicz(c, c->rax & c->rax, 8);                         /* 00018191395E: test rax, rax */
    if (c->zf) goto L_000181914143;                              /* 000181913961: je 0x181914143 */
    SET32(c->rcx, 0x400u);                                       /* 000181913967: mov ecx, 0x400 */
    wr32((c->rax + 0x25E8ull), (uint32_t)(flags_logicz(c, rd32((c->rax + 0x25E8ull)) | R32(c->rcx), 4))); /* 00018191396C: or dword ptr [rax + 0x25e8], ecx */
    SET64(c->rcx, (c->rsp + 0x30ull));                           /* 000181913972: lea rcx, [rsp + 0x30] */
    push64(c, 0x18191397Cull); dispatch(c, 0x18186EC60ull); c->rip = 0x18191397Cull; /* 000181913977: call 0x18186ec60 */
    SET8L(c->rax, 0x1u);                                         /* 00018191397C: mov al, 1 */
    dispatch(c, 0x181913231ull); return;                         /* 00018191397E: jmp 0x181913231 */
    SET64(c->rax, rd64((c->r14 + 0xF0ull)));                     /* 000181913983: mov rax, qword ptr [r14 + 0xf0] */
    flags_sub(c, rd8((c->rax + 0x558ull)), 0x1u, 1);             /* 00018191398A: cmp byte ptr [rax + 0x558], 1 */
    if (!c->zf) goto L_000181914323;                             /* 000181913991: jne 0x181914323 */
    SET64(c->rbx, flags_logicz(c, c->rbx | 0xFFFFFFFFFFFFFFFFull, 8)); /* 000181913997: or rbx, 0xffffffffffffffff */
    wr8((c->rsp + 0x20ull), (uint8_t)(0x0u));                    /* 00018191399B: mov byte ptr [rsp + 0x20], 0 */
    SET32(c->r9, R32(c->rbx));                                   /* 0001819139A0: mov r9d, ebx */
    SET64(c->rdx, (c->rbp + (int64_t)(-40)));                    /* 0001819139A3: lea rdx, [rbp - 0x28] */
    SET64(c->r8, c->r14);                                        /* 0001819139A7: mov r8, r14 */
    SET64(c->rcx, (c->rsp + 0x30ull));                           /* 0001819139AA: lea rcx, [rsp + 0x30] */
    push64(c, 0x1819139B4ull); dispatch(c, 0x18186F0D0ull); c->rip = 0x1819139B4ull; /* 0001819139AF: call 0x18186f0d0 */
    SET64(c->rdx, rd64((c->rbp + (int64_t)(-40))));              /* 0001819139B4: mov rdx, qword ptr [rbp - 0x28] */
    SET64(c->rcx, (c->rsp + 0x78ull));                           /* 0001819139B8: lea rcx, [rsp + 0x78] */
    SET64(c->rdx, rd64((c->rdx)));                               /* 0001819139BD: mov rdx, qword ptr [rdx] */
    push64(c, 0x1819139C5ull); dispatch(c, 0x181843D50ull); c->rip = 0x1819139C5ull; /* 0001819139C0: call 0x181843d50 */
    SET64(c->rdx, rd64((c->rsp + 0x78ull)));                     /* 0001819139C5: mov rdx, qword ptr [rsp + 0x78] */
    SET64(c->rdi, GVA(0x181C85EBC));                             /* 0001819139CA: lea rdi, [rip + 0x3724eb] */
    SET64(c->rdx, flags_logicz(c, c->rdx & 0xFFFFFFFFFFFFFFFCull, 8)); /* 0001819139D1: and rdx, 0xfffffffffffffffc */
    SET32(c->r12, flags_logicz(c, R32(c->r12) ^ R32(c->r12), 4)); /* 0001819139D5: xor r12d, r12d */
    SET32(c->rcx, R32(c->r12));                                  /* 0001819139D8: mov ecx, r12d */
    /* nop */                                                    /* 0001819139DB: nop dword ptr [rax + rax] */
L_0001819139E0:
    c->rip = 0x1819139E0ull;
    SET32(c->rax, (rd8((c->rdx + c->rcx*1 + 0xCull))));          /* 0001819139E0: movzx eax, byte ptr [rdx + rcx + 0xc] */
    SET64(c->rcx, flags_incs(c, c->rcx, 8));                     /* 0001819139E5: inc rcx */
    flags_sub(c, R8L(c->rax), rd8((c->rdi + c->rcx*1 + (int64_t)(-1))), 1); /* 0001819139E8: cmp al, byte ptr [rdi + rcx - 1] */
    if (!c->zf) goto L_000181913A15;                             /* 0001819139EC: jne 0x181913a15 */
    flags_sub(c, c->rcx, 0x5ull, 8);                             /* 0001819139EE: cmp rcx, 5 */
    if (!c->zf) goto L_0001819139E0;                             /* 0001819139F2: jne 0x1819139e0 */
    SET64(c->rax, rd64((c->r15 + 0x80ull)));                     /* 0001819139F4: mov rax, qword ptr [r15 + 0x80] */
    wr8((c->rax + 0x1C6ull), (uint8_t)(flags_logicz(c, rd8((c->rax + 0x1C6ull)) & 0xFDu, 1))); /* 0001819139FB: and byte ptr [rax + 0x1c6], 0xfd */
    SET64(c->rax, rd64((c->r15 + 0x80ull)));                     /* 000181913A02: mov rax, qword ptr [r15 + 0x80] */
    wr8((c->rax + 0x1C4ull), (uint8_t)(flags_logicz(c, rd8((c->rax + 0x1C4ull)) & 0xF3u, 1))); /* 000181913A09: and byte ptr [rax + 0x1c4], 0xf3 */
    goto L_000181913AE4;                                         /* 000181913A10: jmp 0x181913ae4 */
L_000181913A15:
    c->rip = 0x181913A15ull;
    SET64(c->rcx, rd64((c->r15 + 0x80ull)));                     /* 000181913A15: mov rcx, qword ptr [r15 + 0x80] */
    push64(c, 0x181913A21ull); dispatch(c, 0x1819AE950ull); c->rip = 0x181913A21ull; /* 000181913A1C: call 0x1819ae950 */
    SET64(c->rdx, rd64((c->rsp + 0x78ull)));                     /* 000181913A21: mov rdx, qword ptr [rsp + 0x78] */
    SET64(c->r8, GVA(0x181CAA7B0));                              /* 000181913A26: lea r8, [rip + 0x396d83] */
    SET64(c->rdx, flags_logicz(c, c->rdx & 0xFFFFFFFFFFFFFFFCull, 8)); /* 000181913A2D: and rdx, 0xfffffffffffffffc */
    SET64(c->rcx, c->r12);                                       /* 000181913A31: mov rcx, r12 */
    /* nop */                                                    /* 000181913A34: nop dword ptr [rax] */
    /* nop */                                                    /* 000181913A38: nop dword ptr [rax + rax] */
L_000181913A40:
    c->rip = 0x181913A40ull;
    SET32(c->rax, (rd8((c->rdx + c->rcx*1 + 0xCull))));          /* 000181913A40: movzx eax, byte ptr [rdx + rcx + 0xc] */
    SET64(c->rcx, flags_incs(c, c->rcx, 8));                     /* 000181913A45: inc rcx */
    flags_sub(c, R8L(c->rax), rd8((c->r8 + c->rcx*1 + (int64_t)(-1))), 1); /* 000181913A48: cmp al, byte ptr [r8 + rcx - 1] */
    if (!c->zf) goto L_000181913A6B;                             /* 000181913A4D: jne 0x181913a6b */
    flags_sub(c, c->rcx, 0x4ull, 8);                             /* 000181913A4F: cmp rcx, 4 */
    if (!c->zf) goto L_000181913A40;                             /* 000181913A53: jne 0x181913a40 */
    SET64(c->rax, rd64((c->r15 + 0x80ull)));                     /* 000181913A55: mov rax, qword ptr [r15 + 0x80] */
    wr8((c->rax + 0x1C4ull), (uint8_t)(flags_logicz(c, rd8((c->rax + 0x1C4ull)) & 0xF7u, 1))); /* 000181913A5C: and byte ptr [rax + 0x1c4], 0xf7 */
    wr8((c->rax + 0x1C4ull), (uint8_t)(flags_logicz(c, rd8((c->rax + 0x1C4ull)) | R8L(c->rcx), 1))); /* 000181913A63: or byte ptr [rax + 0x1c4], cl */
    goto L_000181913AE4;                                         /* 000181913A69: jmp 0x181913ae4 */
L_000181913A6B:
    c->rip = 0x181913A6Bull;
    SET64(c->rcx, c->r12);                                       /* 000181913A6B: mov rcx, r12 */
    SET64(c->r8, GVA(0x181CAB984));                              /* 000181913A6E: lea r8, [rip + 0x397f0f] */
    /* nop */                                                    /* 000181913A75: nop word ptr [rax + rax] */
L_000181913A80:
    c->rip = 0x181913A80ull;
    SET32(c->rax, (rd8((c->rdx + c->rcx*1 + 0xCull))));          /* 000181913A80: movzx eax, byte ptr [rdx + rcx + 0xc] */
    SET64(c->rcx, flags_incs(c, c->rcx, 8));                     /* 000181913A85: inc rcx */
    flags_sub(c, R8L(c->rax), rd8((c->r8 + c->rcx*1 + (int64_t)(-1))), 1); /* 000181913A88: cmp al, byte ptr [r8 + rcx - 1] */
    if (!c->zf) goto L_000181913AAC;                             /* 000181913A8D: jne 0x181913aac */
    flags_sub(c, c->rcx, 0x7ull, 8);                             /* 000181913A8F: cmp rcx, 7 */
    if (!c->zf) goto L_000181913A80;                             /* 000181913A93: jne 0x181913a80 */
    SET64(c->rax, rd64((c->r15 + 0x80ull)));                     /* 000181913A95: mov rax, qword ptr [r15 + 0x80] */
    wr8((c->rax + 0x1C4ull), (uint8_t)(flags_logicz(c, rd8((c->rax + 0x1C4ull)) & 0xFBu, 1))); /* 000181913A9C: and byte ptr [rax + 0x1c4], 0xfb */
    wr8((c->rax + 0x1C4ull), (uint8_t)(flags_logicz(c, rd8((c->rax + 0x1C4ull)) | 0x8u, 1))); /* 000181913AA3: or byte ptr [rax + 0x1c4], 8 */
    goto L_000181913AE4;                                         /* 000181913AAA: jmp 0x181913ae4 */
L_000181913AAC:
    c->rip = 0x181913AACull;
    SET64(c->rcx, GVA(0x181C8596C));                             /* 000181913AAC: lea rcx, [rip + 0x371eb9] */
    /* nop */                                                    /* 000181913AB3: nop dword ptr [rax] */
    /* nop */                                                    /* 000181913AB7: nop word ptr [rax + rax] */
L_000181913AC0:
    c->rip = 0x181913AC0ull;
    SET32(c->rax, (rd8((c->rdx + c->r12*1 + 0xCull))));          /* 000181913AC0: movzx eax, byte ptr [rdx + r12 + 0xc] */
    SET64(c->r12, flags_incs(c, c->r12, 8));                     /* 000181913AC6: inc r12 */
    flags_sub(c, R8L(c->rax), rd8((c->rcx + c->r12*1 + (int64_t)(-1))), 1); /* 000181913AC9: cmp al, byte ptr [rcx + r12 - 1] */
    if (!c->zf) goto L_000181913AEB;                             /* 000181913ACE: jne 0x181913aeb */
    flags_sub(c, c->r12, 0x7ull, 8);                             /* 000181913AD0: cmp r12, 7 */
    if (!c->zf) goto L_000181913AC0;                             /* 000181913AD4: jne 0x181913ac0 */
    SET64(c->rax, rd64((c->r15 + 0x80ull)));                     /* 000181913AD6: mov rax, qword ptr [r15 + 0x80] */
    wr8((c->rax + 0x1C4ull), (uint8_t)(flags_logicz(c, rd8((c->rax + 0x1C4ull)) | 0xCu, 1))); /* 000181913ADD: or byte ptr [rax + 0x1c4], 0xc */
L_000181913AE4:
    c->rip = 0x181913AE4ull;
    wr8((c->rax + 0x1C8ull), (uint8_t)(flags_logicz(c, rd8((c->rax + 0x1C8ull)) | 0x1u, 1))); /* 000181913AE4: or byte ptr [rax + 0x1c8], 1 */
L_000181913AEB:
    c->rip = 0x181913AEBull;
    SET64(c->rax, rd64((c->rsi)));                               /* 000181913AEB: mov rax, qword ptr [rsi] */
    SET64(c->rcx, c->rsi);                                       /* 000181913AEE: mov rcx, rsi */
    { uint64_t _ct = rd64((c->rax + 0x2C0ull)); push64(c, 0x181913AF7ull); dispatch(c, _ct); } c->rip = 0x181913AF7ull; /* 000181913AF1: call qword ptr [rax + 0x2c0] */
    SET64(c->rcx, c->rsi);                                       /* 000181913AF7: mov rcx, rsi */
    push64(c, 0x181913AFFull); dispatch(c, 0x181911A70ull); c->rip = 0x181913AFFull; /* 000181913AFA: call 0x181911a70 */
    SET64(c->rdx, rd64((c->rsp + 0x78ull)));                     /* 000181913AFF: mov rdx, qword ptr [rsp + 0x78] */
    SET64(c->rdx, flags_logicz(c, c->rdx & 0xFFFFFFFFFFFFFFFCull, 8)); /* 000181913B04: and rdx, 0xfffffffffffffffc */
    { uint32_t _v = (uint32_t)(R32(c->rbx));                     /* 000181913B08: lock xadd dword ptr [rdx + 8], ebx */
      uint32_t _old = atomic_xadd32((c->rdx + 0x8ull), _v);      /* 000181913B08: lock xadd dword ptr [rdx + 8], ebx */
      SET32(c->rbx, _old);                                       /* 000181913B08: lock xadd dword ptr [rdx + 8], ebx */
      flags_add(c, _old, _v, 4); }                               /* 000181913B08: lock xadd dword ptr [rdx + 8], ebx */
    SET32(c->rax, (c->rbx + (int64_t)(-1)));                     /* 000181913B0D: lea eax, [rbx - 1] */
    flags_logicz(c, R32(c->rax) & R32(c->rax), 4);               /* 000181913B10: test eax, eax */
    if (!c->zf) goto L_000181913B21;                             /* 000181913B12: jne 0x181913b21 */
    SET64(c->rcx, rd64(GVA(0x182C25828)));                       /* 000181913B14: mov rcx, qword ptr [rip + 0x1311d0d] */
    SET64(c->rax, rd64((c->rcx)));                               /* 000181913B1B: mov rax, qword ptr [rcx] */
    { uint64_t _ct = rd64((c->rax + 0x60ull)); push64(c, 0x181913B21ull); dispatch(c, _ct); } c->rip = 0x181913B21ull; /* 000181913B1E: call qword ptr [rax + 0x60] */
L_000181913B21:
    c->rip = 0x181913B21ull;
    SET64(c->rcx, rd64((c->rbp + (int64_t)(-40))));              /* 000181913B21: mov rcx, qword ptr [rbp - 0x28] */
    wr32((c->rcx + 0x10ull), (uint32_t)(flags_add(c, rd32((c->rcx + 0x10ull)), 0xFFFFFFFFu, 4))); /* 000181913B25: add dword ptr [rcx + 0x10], -1 */
    if (!c->zf) goto L_000181914143;                             /* 000181913B29: jne 0x181914143 */
    push64(c, 0x181913B34ull); dispatch(c, 0x18186C650ull); c->rip = 0x181913B34ull; /* 000181913B2F: call 0x18186c650 */
    SET64(c->rcx, (c->rsp + 0x30ull));                           /* 000181913B34: lea rcx, [rsp + 0x30] */
    push64(c, 0x181913B3Eull); dispatch(c, 0x18186EC60ull); c->rip = 0x181913B3Eull; /* 000181913B39: call 0x18186ec60 */
    SET8L(c->rax, 0x1u);                                         /* 000181913B3E: mov al, 1 */
    dispatch(c, 0x181913231ull); return;                         /* 000181913B40: jmp 0x181913231 */
    SET64(c->rax, rd64((c->r14 + 0xF0ull)));                     /* 000181913B45: mov rax, qword ptr [r14 + 0xf0] */
    flags_sub(c, rd8((c->rax + 0x558ull)), 0x1u, 1);             /* 000181913B4C: cmp byte ptr [rax + 0x558], 1 */
    if (!c->zf) goto L_000181914323;                             /* 000181913B53: jne 0x181914323 */
    SET64(c->rdx, c->r14);                                       /* 000181913B59: mov rdx, r14 */
    SET64(c->rcx, (c->rsp + 0x30ull));                           /* 000181913B5C: lea rcx, [rsp + 0x30] */
    push64(c, 0x181913B66ull); dispatch(c, 0x18186F580ull); c->rip = 0x181913B66ull; /* 000181913B61: call 0x18186f580 */
    { XMM _s = c->xmm[1]; c->xmm[1].u64[0] ^= _s.u64[0]; c->xmm[1].u64[1] ^= _s.u64[1]; } /* 000181913B66: xorps xmm1, xmm1 */
    sse_compare(c, c->xmm[0].f64[0], c->xmm[1].f64[0]);          /* 000181913B69: comisd xmm0, xmm1 */
    if ((c->cf || c->zf)) goto L_000181913B8C;                   /* 000181913B6D: jbe 0x181913b8c */
    sse_compare(c, c->xmm[0].f64[0], rdsd(GVA(0x181EB8E58)));    /* 000181913B6F: comisd xmm0, xmmword ptr [rip + 0x5a52e1] */
    if (!c->cf) goto L_000181913B8C;                             /* 000181913B77: jae 0x181913b8c */
    SET64(c->rcx, rd64((c->r15 + 0x80ull)));                     /* 000181913B79: mov rcx, qword ptr [r15 + 0x80] */
    { XMM _s = c->xmm[1]; c->xmm[1].u64[0] ^= _s.u64[0]; c->xmm[1].u64[1] ^= _s.u64[1]; } /* 000181913B80: xorps xmm1, xmm1 */
    c->xmm[1].f32[0] = (float)(c->xmm[0].f64[0]);                /* 000181913B83: cvtsd2ss xmm1, xmm0 */
    push64(c, 0x181913B8Cull); dispatch(c, 0x1819AF3D0ull); c->rip = 0x181913B8Cull; /* 000181913B87: call 0x1819af3d0 */
L_000181913B8C:
    c->rip = 0x181913B8Cull;
    SET64(c->rcx, c->rsi);                                       /* 000181913B8C: mov rcx, rsi */
    push64(c, 0x181913B94ull); dispatch(c, 0x181911A70ull); c->rip = 0x181913B94ull; /* 000181913B8F: call 0x181911a70 */
    goto L_000181914323;                                         /* 000181913B94: jmp 0x181914323 */
    SET64(c->rax, rd64((c->r14 + 0xF0ull)));                     /* 000181913B99: mov rax, qword ptr [r14 + 0xf0] */
    flags_sub(c, rd8((c->rax + 0x558ull)), 0x1u, 1);             /* 000181913BA0: cmp byte ptr [rax + 0x558], 1 */
    if (!c->zf) goto L_000181914323;                             /* 000181913BA7: jne 0x181914323 */
    SET64(c->rbx, flags_logicz(c, c->rbx | 0xFFFFFFFFFFFFFFFFull, 8)); /* 000181913BAD: or rbx, 0xffffffffffffffff */
    wr8((c->rsp + 0x20ull), (uint8_t)(0x0u));                    /* 000181913BB1: mov byte ptr [rsp + 0x20], 0 */
    SET32(c->r9, R32(c->rbx));                                   /* 000181913BB6: mov r9d, ebx */
    SET64(c->rdx, (c->rbp + (int64_t)(-24)));                    /* 000181913BB9: lea rdx, [rbp - 0x18] */
    SET64(c->r8, c->r14);                                        /* 000181913BBD: mov r8, r14 */
    SET64(c->rcx, (c->rsp + 0x30ull));                           /* 000181913BC0: lea rcx, [rsp + 0x30] */
    push64(c, 0x181913BCAull); dispatch(c, 0x18186F0D0ull); c->rip = 0x181913BCAull; /* 000181913BC5: call 0x18186f0d0 */
    SET64(c->rdx, rd64((c->rbp + (int64_t)(-24))));              /* 000181913BCA: mov rdx, qword ptr [rbp - 0x18] */
    SET64(c->rcx, (c->rbp + (int64_t)(-32)));                    /* 000181913BCE: lea rcx, [rbp - 0x20] */
    SET64(c->rdx, rd64((c->rdx)));                               /* 000181913BD2: mov rdx, qword ptr [rdx] */
    push64(c, 0x181913BDAull); dispatch(c, 0x181843D50ull); c->rip = 0x181913BDAull; /* 000181913BD5: call 0x181843d50 */
    SET64(c->rdx, rd64((c->rbp + (int64_t)(-32))));              /* 000181913BDA: mov rdx, qword ptr [rbp - 0x20] */
    SET64(c->rdi, GVA(0x181C85EBC));                             /* 000181913BDE: lea rdi, [rip + 0x3722d7] */
    SET64(c->rdx, flags_logicz(c, c->rdx & 0xFFFFFFFFFFFFFFFCull, 8)); /* 000181913BE5: and rdx, 0xfffffffffffffffc */
    SET32(c->r12, flags_logicz(c, R32(c->r12) ^ R32(c->r12), 4)); /* 000181913BE9: xor r12d, r12d */
    SET32(c->rcx, R32(c->r12));                                  /* 000181913BEC: mov ecx, r12d */
    /* nop */                                                    /* 000181913BEF: nop  */
L_000181913BF0:
    c->rip = 0x181913BF0ull;
    SET32(c->rax, (rd8((c->rdx + c->rcx*1 + 0xCull))));          /* 000181913BF0: movzx eax, byte ptr [rdx + rcx + 0xc] */
    SET64(c->rcx, flags_incs(c, c->rcx, 8));                     /* 000181913BF5: inc rcx */
    flags_sub(c, R8L(c->rax), rd8((c->rdi + c->rcx*1 + (int64_t)(-1))), 1); /* 000181913BF8: cmp al, byte ptr [rdi + rcx - 1] */
    if (!c->zf) goto L_000181913C17;                             /* 000181913BFC: jne 0x181913c17 */
    flags_sub(c, c->rcx, 0x5ull, 8);                             /* 000181913BFE: cmp rcx, 5 */
    if (!c->zf) goto L_000181913BF0;                             /* 000181913C02: jne 0x181913bf0 */
    SET64(c->rax, rd64((c->r15 + 0x80ull)));                     /* 000181913C04: mov rax, qword ptr [r15 + 0x80] */
    wr8((c->rax + 0x1C4ull), (uint8_t)(flags_logicz(c, rd8((c->rax + 0x1C4ull)) & 0xF3u, 1))); /* 000181913C0B: and byte ptr [rax + 0x1c4], 0xf3 */
    goto L_000181913CC4;                                         /* 000181913C12: jmp 0x181913cc4 */
L_000181913C17:
    c->rip = 0x181913C17ull;
    SET64(c->rcx, c->r12);                                       /* 000181913C17: mov rcx, r12 */
    SET64(c->r8, GVA(0x181CAA7B0));                              /* 000181913C1A: lea r8, [rip + 0x396b8f] */
L_000181913C21:
    c->rip = 0x181913C21ull;
    SET32(c->rax, (rd8((c->rdx + c->rcx*1 + 0xCull))));          /* 000181913C21: movzx eax, byte ptr [rdx + rcx + 0xc] */
    SET64(c->rcx, flags_incs(c, c->rcx, 8));                     /* 000181913C26: inc rcx */
    flags_sub(c, R8L(c->rax), rd8((c->r8 + c->rcx*1 + (int64_t)(-1))), 1); /* 000181913C29: cmp al, byte ptr [r8 + rcx - 1] */
    if (!c->zf) goto L_000181913C4C;                             /* 000181913C2E: jne 0x181913c4c */
    flags_sub(c, c->rcx, 0x4ull, 8);                             /* 000181913C30: cmp rcx, 4 */
    if (!c->zf) goto L_000181913C21;                             /* 000181913C34: jne 0x181913c21 */
    SET64(c->rax, rd64((c->r15 + 0x80ull)));                     /* 000181913C36: mov rax, qword ptr [r15 + 0x80] */
    wr8((c->rax + 0x1C4ull), (uint8_t)(flags_logicz(c, rd8((c->rax + 0x1C4ull)) & 0xF7u, 1))); /* 000181913C3D: and byte ptr [rax + 0x1c4], 0xf7 */
    wr8((c->rax + 0x1C4ull), (uint8_t)(flags_logicz(c, rd8((c->rax + 0x1C4ull)) | R8L(c->rcx), 1))); /* 000181913C44: or byte ptr [rax + 0x1c4], cl */
    goto L_000181913CC4;                                         /* 000181913C4A: jmp 0x181913cc4 */
L_000181913C4C:
    c->rip = 0x181913C4Cull;
    SET64(c->rcx, c->r12);                                       /* 000181913C4C: mov rcx, r12 */
    SET64(c->r8, GVA(0x181CAB984));                              /* 000181913C4F: lea r8, [rip + 0x397d2e] */
    /* nop */                                                    /* 000181913C56: nop word ptr [rax + rax] */
L_000181913C60:
    c->rip = 0x181913C60ull;
    SET32(c->rax, (rd8((c->rdx + c->rcx*1 + 0xCull))));          /* 000181913C60: movzx eax, byte ptr [rdx + rcx + 0xc] */
    SET64(c->rcx, flags_incs(c, c->rcx, 8));                     /* 000181913C65: inc rcx */
    flags_sub(c, R8L(c->rax), rd8((c->r8 + c->rcx*1 + (int64_t)(-1))), 1); /* 000181913C68: cmp al, byte ptr [r8 + rcx - 1] */
    if (!c->zf) goto L_000181913C8C;                             /* 000181913C6D: jne 0x181913c8c */
    flags_sub(c, c->rcx, 0x7ull, 8);                             /* 000181913C6F: cmp rcx, 7 */
    if (!c->zf) goto L_000181913C60;                             /* 000181913C73: jne 0x181913c60 */
    SET64(c->rax, rd64((c->r15 + 0x80ull)));                     /* 000181913C75: mov rax, qword ptr [r15 + 0x80] */
    wr8((c->rax + 0x1C4ull), (uint8_t)(flags_logicz(c, rd8((c->rax + 0x1C4ull)) & 0xFBu, 1))); /* 000181913C7C: and byte ptr [rax + 0x1c4], 0xfb */
    wr8((c->rax + 0x1C4ull), (uint8_t)(flags_logicz(c, rd8((c->rax + 0x1C4ull)) | 0x8u, 1))); /* 000181913C83: or byte ptr [rax + 0x1c4], 8 */
    goto L_000181913CC4;                                         /* 000181913C8A: jmp 0x181913cc4 */
L_000181913C8C:
    c->rip = 0x181913C8Cull;
    SET64(c->rcx, GVA(0x181C8596C));                             /* 000181913C8C: lea rcx, [rip + 0x371cd9] */
    /* nop */                                                    /* 000181913C93: nop dword ptr [rax] */
    /* nop */                                                    /* 000181913C97: nop word ptr [rax + rax] */
L_000181913CA0:
    c->rip = 0x181913CA0ull;
    SET32(c->rax, (rd8((c->rdx + c->r12*1 + 0xCull))));          /* 000181913CA0: movzx eax, byte ptr [rdx + r12 + 0xc] */
    SET64(c->r12, flags_incs(c, c->r12, 8));                     /* 000181913CA6: inc r12 */
    flags_sub(c, R8L(c->rax), rd8((c->rcx + c->r12*1 + (int64_t)(-1))), 1); /* 000181913CA9: cmp al, byte ptr [rcx + r12 - 1] */
    if (!c->zf) goto L_000181913CCB;                             /* 000181913CAE: jne 0x181913ccb */
    flags_sub(c, c->r12, 0x7ull, 8);                             /* 000181913CB0: cmp r12, 7 */
    if (!c->zf) goto L_000181913CA0;                             /* 000181913CB4: jne 0x181913ca0 */
    SET64(c->rax, rd64((c->r15 + 0x80ull)));                     /* 000181913CB6: mov rax, qword ptr [r15 + 0x80] */
    wr8((c->rax + 0x1C4ull), (uint8_t)(flags_logicz(c, rd8((c->rax + 0x1C4ull)) | 0xCu, 1))); /* 000181913CBD: or byte ptr [rax + 0x1c4], 0xc */
L_000181913CC4:
    c->rip = 0x181913CC4ull;
    wr8((c->rax + 0x1C8ull), (uint8_t)(flags_logicz(c, rd8((c->rax + 0x1C8ull)) | 0x1u, 1))); /* 000181913CC4: or byte ptr [rax + 0x1c8], 1 */
L_000181913CCB:
    c->rip = 0x181913CCBull;
    SET64(c->rcx, c->rsi);                                       /* 000181913CCB: mov rcx, rsi */
    push64(c, 0x181913CD3ull); dispatch(c, 0x181911A70ull); c->rip = 0x181913CD3ull; /* 000181913CCE: call 0x181911a70 */
    SET64(c->rdx, rd64((c->rbp + (int64_t)(-32))));              /* 000181913CD3: mov rdx, qword ptr [rbp - 0x20] */
    SET64(c->rdx, flags_logicz(c, c->rdx & 0xFFFFFFFFFFFFFFFCull, 8)); /* 000181913CD7: and rdx, 0xfffffffffffffffc */
    { uint32_t _v = (uint32_t)(R32(c->rbx));                     /* 000181913CDB: lock xadd dword ptr [rdx + 8], ebx */
      uint32_t _old = atomic_xadd32((c->rdx + 0x8ull), _v);      /* 000181913CDB: lock xadd dword ptr [rdx + 8], ebx */
      SET32(c->rbx, _old);                                       /* 000181913CDB: lock xadd dword ptr [rdx + 8], ebx */
      flags_add(c, _old, _v, 4); }                               /* 000181913CDB: lock xadd dword ptr [rdx + 8], ebx */
    SET32(c->rax, (c->rbx + (int64_t)(-1)));                     /* 000181913CE0: lea eax, [rbx - 1] */
    flags_logicz(c, R32(c->rax) & R32(c->rax), 4);               /* 000181913CE3: test eax, eax */
    if (!c->zf) goto L_000181913CF4;                             /* 000181913CE5: jne 0x181913cf4 */
    SET64(c->rcx, rd64(GVA(0x182C25828)));                       /* 000181913CE7: mov rcx, qword ptr [rip + 0x1311b3a] */
    SET64(c->rax, rd64((c->rcx)));                               /* 000181913CEE: mov rax, qword ptr [rcx] */
    { uint64_t _ct = rd64((c->rax + 0x60ull)); push64(c, 0x181913CF4ull); dispatch(c, _ct); } c->rip = 0x181913CF4ull; /* 000181913CF1: call qword ptr [rax + 0x60] */
L_000181913CF4:
    c->rip = 0x181913CF4ull;
    SET64(c->rcx, rd64((c->rbp + (int64_t)(-24))));              /* 000181913CF4: mov rcx, qword ptr [rbp - 0x18] */
    wr32((c->rcx + 0x10ull), (uint32_t)(flags_add(c, rd32((c->rcx + 0x10ull)), 0xFFFFFFFFu, 4))); /* 000181913CF8: add dword ptr [rcx + 0x10], -1 */
    if (!c->zf) goto L_000181914143;                             /* 000181913CFC: jne 0x181914143 */
    push64(c, 0x181913D07ull); dispatch(c, 0x18186C650ull); c->rip = 0x181913D07ull; /* 000181913D02: call 0x18186c650 */
    SET64(c->rcx, (c->rsp + 0x30ull));                           /* 000181913D07: lea rcx, [rsp + 0x30] */
    push64(c, 0x181913D11ull); dispatch(c, 0x18186EC60ull); c->rip = 0x181913D11ull; /* 000181913D0C: call 0x18186ec60 */
    SET8L(c->rax, 0x1u);                                         /* 000181913D11: mov al, 1 */
    dispatch(c, 0x181913231ull); return;                         /* 000181913D13: jmp 0x181913231 */
    SET64(c->rax, rd64((c->r14 + 0xF0ull)));                     /* 000181913D18: mov rax, qword ptr [r14 + 0xf0] */
    flags_sub(c, rd8((c->rax + 0x558ull)), 0x1u, 1);             /* 000181913D1F: cmp byte ptr [rax + 0x558], 1 */
    if (!c->zf) goto L_000181914323;                             /* 000181913D26: jne 0x181914323 */
    SET64(c->rbx, flags_logicz(c, c->rbx | 0xFFFFFFFFFFFFFFFFull, 8)); /* 000181913D2C: or rbx, 0xffffffffffffffff */
    wr8((c->rsp + 0x20ull), (uint8_t)(0x0u));                    /* 000181913D30: mov byte ptr [rsp + 0x20], 0 */
    SET32(c->r9, R32(c->rbx));                                   /* 000181913D35: mov r9d, ebx */
    SET64(c->rdx, (c->rsp + 0x68ull));                           /* 000181913D38: lea rdx, [rsp + 0x68] */
    SET64(c->r8, c->r14);                                        /* 000181913D3D: mov r8, r14 */
    SET64(c->rcx, (c->rsp + 0x30ull));                           /* 000181913D40: lea rcx, [rsp + 0x30] */
    push64(c, 0x181913D4Aull); dispatch(c, 0x18186F0D0ull); c->rip = 0x181913D4Aull; /* 000181913D45: call 0x18186f0d0 */
    SET64(c->rdx, rd64((c->rsp + 0x68ull)));                     /* 000181913D4A: mov rdx, qword ptr [rsp + 0x68] */
    SET64(c->rcx, (c->rbp + (int64_t)(-16)));                    /* 000181913D4F: lea rcx, [rbp - 0x10] */
    SET64(c->rdx, rd64((c->rdx)));                               /* 000181913D53: mov rdx, qword ptr [rdx] */
    push64(c, 0x181913D5Bull); dispatch(c, 0x181843D50ull); c->rip = 0x181913D5Bull; /* 000181913D56: call 0x181843d50 */
    SET64(c->rdx, rd64((c->rbp + (int64_t)(-16))));              /* 000181913D5B: mov rdx, qword ptr [rbp - 0x10] */
    SET64(c->rdi, GVA(0x181C85EBC));                             /* 000181913D5F: lea rdi, [rip + 0x372156] */
    SET64(c->rdx, flags_logicz(c, c->rdx & 0xFFFFFFFFFFFFFFFCull, 8)); /* 000181913D66: and rdx, 0xfffffffffffffffc */
    SET32(c->r12, flags_logicz(c, R32(c->r12) ^ R32(c->r12), 4)); /* 000181913D6A: xor r12d, r12d */
    SET32(c->rcx, R32(c->r12));                                  /* 000181913D6D: mov ecx, r12d */
L_000181913D70:
    c->rip = 0x181913D70ull;
    SET32(c->rax, (rd8((c->rdx + c->rcx*1 + 0xCull))));          /* 000181913D70: movzx eax, byte ptr [rdx + rcx + 0xc] */
    SET64(c->rcx, flags_incs(c, c->rcx, 8));                     /* 000181913D75: inc rcx */
    flags_sub(c, R8L(c->rax), rd8((c->rdi + c->rcx*1 + (int64_t)(-1))), 1); /* 000181913D78: cmp al, byte ptr [rdi + rcx - 1] */
    if (!c->zf) goto L_000181913D94;                             /* 000181913D7C: jne 0x181913d94 */
    flags_sub(c, c->rcx, 0x5ull, 8);                             /* 000181913D7E: cmp rcx, 5 */
    if (!c->zf) goto L_000181913D70;                             /* 000181913D82: jne 0x181913d70 */
    SET64(c->rax, rd64((c->r15 + 0x80ull)));                     /* 000181913D84: mov rax, qword ptr [r15 + 0x80] */
    wr8((c->rax + 0x1C4ull), (uint8_t)(flags_logicz(c, rd8((c->rax + 0x1C4ull)) & 0xCFu, 1))); /* 000181913D8B: and byte ptr [rax + 0x1c4], 0xcf */
    goto L_000181913E0B;                                         /* 000181913D92: jmp 0x181913e0b */
L_000181913D94:
    c->rip = 0x181913D94ull;
    SET64(c->rcx, c->r12);                                       /* 000181913D94: mov rcx, r12 */
    SET64(c->r8, GVA(0x181EB8980));                              /* 000181913D97: lea r8, [rip + 0x5a4be2] */
    /* nop */                                                    /* 000181913D9E: nop  */
L_000181913DA0:
    c->rip = 0x181913DA0ull;
    SET32(c->rax, (rd8((c->rdx + c->rcx*1 + 0xCull))));          /* 000181913DA0: movzx eax, byte ptr [rdx + rcx + 0xc] */
    SET64(c->rcx, flags_incs(c, c->rcx, 8));                     /* 000181913DA5: inc rcx */
    flags_sub(c, R8L(c->rax), rd8((c->r8 + c->rcx*1 + (int64_t)(-1))), 1); /* 000181913DA8: cmp al, byte ptr [r8 + rcx - 1] */
    if (!c->zf) goto L_000181913DCC;                             /* 000181913DAD: jne 0x181913dcc */
    flags_sub(c, c->rcx, 0x7ull, 8);                             /* 000181913DAF: cmp rcx, 7 */
    if (!c->zf) goto L_000181913DA0;                             /* 000181913DB3: jne 0x181913da0 */
    SET64(c->rax, rd64((c->r15 + 0x80ull)));                     /* 000181913DB5: mov rax, qword ptr [r15 + 0x80] */
    wr8((c->rax + 0x1C4ull), (uint8_t)(flags_logicz(c, rd8((c->rax + 0x1C4ull)) & 0xDFu, 1))); /* 000181913DBC: and byte ptr [rax + 0x1c4], 0xdf */
    wr8((c->rax + 0x1C4ull), (uint8_t)(flags_logicz(c, rd8((c->rax + 0x1C4ull)) | 0x10u, 1))); /* 000181913DC3: or byte ptr [rax + 0x1c4], 0x10 */
    goto L_000181913E0B;                                         /* 000181913DCA: jmp 0x181913e0b */
L_000181913DCC:
    c->rip = 0x181913DCCull;
    SET64(c->rcx, GVA(0x181EB8988));                             /* 000181913DCC: lea rcx, [rip + 0x5a4bb5] */
    /* nop */                                                    /* 000181913DD3: nop dword ptr [rax] */
    /* nop */                                                    /* 000181913DD7: nop word ptr [rax + rax] */
L_000181913DE0:
    c->rip = 0x181913DE0ull;
    SET32(c->rax, (rd8((c->rdx + c->r12*1 + 0xCull))));          /* 000181913DE0: movzx eax, byte ptr [rdx + r12 + 0xc] */
    SET64(c->r12, flags_incs(c, c->r12, 8));                     /* 000181913DE6: inc r12 */
    flags_sub(c, R8L(c->rax), rd8((c->rcx + c->r12*1 + (int64_t)(-1))), 1); /* 000181913DE9: cmp al, byte ptr [rcx + r12 - 1] */
    if (!c->zf) goto L_000181913E12;                             /* 000181913DEE: jne 0x181913e12 */
    flags_sub(c, c->r12, 0x4ull, 8);                             /* 000181913DF0: cmp r12, 4 */
    if (!c->zf) goto L_000181913DE0;                             /* 000181913DF4: jne 0x181913de0 */
    SET64(c->rax, rd64((c->r15 + 0x80ull)));                     /* 000181913DF6: mov rax, qword ptr [r15 + 0x80] */
    wr8((c->rax + 0x1C4ull), (uint8_t)(flags_logicz(c, rd8((c->rax + 0x1C4ull)) & 0xEFu, 1))); /* 000181913DFD: and byte ptr [rax + 0x1c4], 0xef */
    wr8((c->rax + 0x1C4ull), (uint8_t)(flags_logicz(c, rd8((c->rax + 0x1C4ull)) | 0x20u, 1))); /* 000181913E04: or byte ptr [rax + 0x1c4], 0x20 */
L_000181913E0B:
    c->rip = 0x181913E0Bull;
    wr8((c->rax + 0x1C8ull), (uint8_t)(flags_logicz(c, rd8((c->rax + 0x1C8ull)) | 0x1u, 1))); /* 000181913E0B: or byte ptr [rax + 0x1c8], 1 */
L_000181913E12:
    c->rip = 0x181913E12ull;
    SET64(c->rcx, c->rsi);                                       /* 000181913E12: mov rcx, rsi */
    push64(c, 0x181913E1Aull); dispatch(c, 0x181911A70ull); c->rip = 0x181913E1Aull; /* 000181913E15: call 0x181911a70 */
    SET64(c->rdx, rd64((c->rbp + (int64_t)(-16))));              /* 000181913E1A: mov rdx, qword ptr [rbp - 0x10] */
    SET64(c->rdx, flags_logicz(c, c->rdx & 0xFFFFFFFFFFFFFFFCull, 8)); /* 000181913E1E: and rdx, 0xfffffffffffffffc */
    { uint32_t _v = (uint32_t)(R32(c->rbx));                     /* 000181913E22: lock xadd dword ptr [rdx + 8], ebx */
      uint32_t _old = atomic_xadd32((c->rdx + 0x8ull), _v);      /* 000181913E22: lock xadd dword ptr [rdx + 8], ebx */
      SET32(c->rbx, _old);                                       /* 000181913E22: lock xadd dword ptr [rdx + 8], ebx */
      flags_add(c, _old, _v, 4); }                               /* 000181913E22: lock xadd dword ptr [rdx + 8], ebx */
    SET32(c->rax, (c->rbx + (int64_t)(-1)));                     /* 000181913E27: lea eax, [rbx - 1] */
    flags_logicz(c, R32(c->rax) & R32(c->rax), 4);               /* 000181913E2A: test eax, eax */
    if (!c->zf) goto L_000181913E3B;                             /* 000181913E2C: jne 0x181913e3b */
    SET64(c->rcx, rd64(GVA(0x182C25828)));                       /* 000181913E2E: mov rcx, qword ptr [rip + 0x13119f3] */
    SET64(c->rax, rd64((c->rcx)));                               /* 000181913E35: mov rax, qword ptr [rcx] */
    { uint64_t _ct = rd64((c->rax + 0x60ull)); push64(c, 0x181913E3Bull); dispatch(c, _ct); } c->rip = 0x181913E3Bull; /* 000181913E38: call qword ptr [rax + 0x60] */
L_000181913E3B:
    c->rip = 0x181913E3Bull;
    SET64(c->rcx, rd64((c->rsp + 0x68ull)));                     /* 000181913E3B: mov rcx, qword ptr [rsp + 0x68] */
    wr32((c->rcx + 0x10ull), (uint32_t)(flags_add(c, rd32((c->rcx + 0x10ull)), 0xFFFFFFFFu, 4))); /* 000181913E40: add dword ptr [rcx + 0x10], -1 */
    if (!c->zf) goto L_000181914143;                             /* 000181913E44: jne 0x181914143 */
    push64(c, 0x181913E4Full); dispatch(c, 0x18186C650ull); c->rip = 0x181913E4Full; /* 000181913E4A: call 0x18186c650 */
    SET64(c->rcx, (c->rsp + 0x30ull));                           /* 000181913E4F: lea rcx, [rsp + 0x30] */
    push64(c, 0x181913E59ull); dispatch(c, 0x18186EC60ull); c->rip = 0x181913E59ull; /* 000181913E54: call 0x18186ec60 */
    SET8L(c->rax, 0x1u);                                         /* 000181913E59: mov al, 1 */
    dispatch(c, 0x181913231ull); return;                         /* 000181913E5B: jmp 0x181913231 */
    SET64(c->rax, rd64((c->r14 + 0xF0ull)));                     /* 000181913E60: mov rax, qword ptr [r14 + 0xf0] */
    flags_sub(c, rd8((c->rax + 0x558ull)), 0x1u, 1);             /* 000181913E67: cmp byte ptr [rax + 0x558], 1 */
    if (!c->zf) goto L_000181914323;                             /* 000181913E6E: jne 0x181914323 */
    SET64(c->rax, rd64((c->rsi)));                               /* 000181913E74: mov rax, qword ptr [rsi] */
    SET64(c->rcx, c->rsi);                                       /* 000181913E77: mov rcx, rsi */
    { uint64_t _ct = rd64((c->rax + 0xE0ull)); push64(c, 0x181913E80ull); dispatch(c, _ct); } c->rip = 0x181913E80ull; /* 000181913E7A: call qword ptr [rax + 0xe0] */
    SET64(c->rdx, c->rax);                                       /* 000181913E80: mov rdx, rax */
    SET64(c->rcx, (c->rsp + 0x30ull));                           /* 000181913E83: lea rcx, [rsp + 0x30] */
    push64(c, 0x181913E8Dull); dispatch(c, 0x18186FAC0ull); c->rip = 0x181913E8Dull; /* 000181913E88: call 0x18186fac0 */
    flags_logicz(c, R8L(c->rax) & R8L(c->rax), 1);               /* 000181913E8D: test al, al */
    if (c->zf) goto L_000181913E9F;                              /* 000181913E8F: je 0x181913e9f */
    SET32(c->rax, 0x100u);                                       /* 000181913E91: mov eax, 0x100 */
    wr16((c->rsi + 0x160ull), (uint16_t)(flags_logicz(c, rd16((c->rsi + 0x160ull)) | R16(c->rax), 2))); /* 000181913E96: or word ptr [rsi + 0x160], ax */
    goto L_000181913EAB;                                         /* 000181913E9D: jmp 0x181913eab */
L_000181913E9F:
    c->rip = 0x181913E9Full;
    SET32(c->rax, 0xFEFFu);                                      /* 000181913E9F: mov eax, 0xfeff */
    wr16((c->rsi + 0x160ull), (uint16_t)(flags_logicz(c, rd16((c->rsi + 0x160ull)) & R16(c->rax), 2))); /* 000181913EA4: and word ptr [rsi + 0x160], ax */
L_000181913EAB:
    c->rip = 0x181913EABull;
    SET64(c->rax, rd64((c->r15 + 0x80ull)));                     /* 000181913EAB: mov rax, qword ptr [r15 + 0x80] */
    SET64(c->rcx, rd64((c->rax + 0x180ull)));                    /* 000181913EB2: mov rcx, qword ptr [rax + 0x180] */
    flags_logicz(c, c->rcx & c->rcx, 8);                         /* 000181913EB9: test rcx, rcx */
    if (c->zf) goto L_000181914143;                              /* 000181913EBC: je 0x181914143 */
    flags_logicz(c, rd8((c->r15 + 0xC9ull)) & 0x1u, 1);          /* 000181913EC2: test byte ptr [r15 + 0xc9], 1 */
    if (c->zf) goto L_000181913EE5;                              /* 000181913ECA: je 0x181913ee5 */
    wr16((c->rcx + 0x88ull), (uint16_t)(flags_logicz(c, rd16((c->rcx + 0x88ull)) | 0x4u, 2))); /* 000181913ECC: or word ptr [rcx + 0x88], 4 */
    SET64(c->rcx, (c->rsp + 0x30ull));                           /* 000181913ED4: lea rcx, [rsp + 0x30] */
    push64(c, 0x181913EDEull); dispatch(c, 0x18186EC60ull); c->rip = 0x181913EDEull; /* 000181913ED9: call 0x18186ec60 */
    SET8L(c->rax, 0x1u);                                         /* 000181913EDE: mov al, 1 */
    dispatch(c, 0x181913231ull); return;                         /* 000181913EE0: jmp 0x181913231 */
L_000181913EE5:
    c->rip = 0x181913EE5ull;
    SET32(c->rax, 0xFFFBu);                                      /* 000181913EE5: mov eax, 0xfffb */
    wr16((c->rcx + 0x88ull), (uint16_t)(flags_logicz(c, rd16((c->rcx + 0x88ull)) & R16(c->rax), 2))); /* 000181913EEA: and word ptr [rcx + 0x88], ax */
    SET64(c->rcx, (c->rsp + 0x30ull));                           /* 000181913EF1: lea rcx, [rsp + 0x30] */
    push64(c, 0x181913EFBull); dispatch(c, 0x18186EC60ull); c->rip = 0x181913EFBull; /* 000181913EF6: call 0x18186ec60 */
    SET8L(c->rax, 0x1u);                                         /* 000181913EFB: mov al, 1 */
    dispatch(c, 0x181913231ull); return;                         /* 000181913EFD: jmp 0x181913231 */
    SET64(c->rax, rd64((c->r14 + 0xF0ull)));                     /* 000181913F02: mov rax, qword ptr [r14 + 0xf0] */
    flags_sub(c, rd8((c->rax + 0x558ull)), 0x1u, 1);             /* 000181913F09: cmp byte ptr [rax + 0x558], 1 */
    if (!c->zf) goto L_000181914323;                             /* 000181913F10: jne 0x181914323 */
    SET64(c->rax, rd64((c->rsi)));                               /* 000181913F16: mov rax, qword ptr [rsi] */
    SET64(c->rcx, c->rsi);                                       /* 000181913F19: mov rcx, rsi */
    { uint64_t _ct = rd64((c->rax + 0xE0ull)); push64(c, 0x181913F22ull); dispatch(c, _ct); } c->rip = 0x181913F22ull; /* 000181913F1C: call qword ptr [rax + 0xe0] */
    SET64(c->rdx, c->rax);                                       /* 000181913F22: mov rdx, rax */
    SET64(c->rcx, (c->rsp + 0x30ull));                           /* 000181913F25: lea rcx, [rsp + 0x30] */
    push64(c, 0x181913F2Full); dispatch(c, 0x18186FAC0ull); c->rip = 0x181913F2Full; /* 000181913F2A: call 0x18186fac0 */
    flags_logicz(c, R8L(c->rax) & R8L(c->rax), 1);               /* 000181913F2F: test al, al */
    if (c->zf) goto L_000181913F50;                              /* 000181913F31: je 0x181913f50 */
    SET32(c->rax, 0x200u);                                       /* 000181913F33: mov eax, 0x200 */
    SET64(c->rcx, (c->rsp + 0x30ull));                           /* 000181913F38: lea rcx, [rsp + 0x30] */
    wr16((c->rsi + 0x160ull), (uint16_t)(flags_logicz(c, rd16((c->rsi + 0x160ull)) | R16(c->rax), 2))); /* 000181913F3D: or word ptr [rsi + 0x160], ax */
    push64(c, 0x181913F49ull); dispatch(c, 0x18186EC60ull); c->rip = 0x181913F49ull; /* 000181913F44: call 0x18186ec60 */
    SET8L(c->rax, 0x1u);                                         /* 000181913F49: mov al, 1 */
    dispatch(c, 0x181913231ull); return;                         /* 000181913F4B: jmp 0x181913231 */
L_000181913F50:
    c->rip = 0x181913F50ull;
    SET32(c->rax, 0xFDFFu);                                      /* 000181913F50: mov eax, 0xfdff */
    goto L_00018191413C;                                         /* 000181913F55: jmp 0x18191413c */
    SET64(c->rax, rd64((c->r14 + 0xF0ull)));                     /* 000181913F5A: mov rax, qword ptr [r14 + 0xf0] */
    flags_sub(c, rd8((c->rax + 0x558ull)), 0x1u, 1);             /* 000181913F61: cmp byte ptr [rax + 0x558], 1 */
    if (!c->zf) goto L_000181914323;                             /* 000181913F68: jne 0x181914323 */
    SET64(c->rax, rd64((c->r15 + 0x80ull)));                     /* 000181913F6E: mov rax, qword ptr [r15 + 0x80] */
    SET64(c->rbx, rd64((c->rax + 0x180ull)));                    /* 000181913F75: mov rbx, qword ptr [rax + 0x180] */
    flags_logicz(c, c->rbx & c->rbx, 8);                         /* 000181913F7C: test rbx, rbx */
    if (c->zf) goto L_000181914323;                              /* 000181913F7F: je 0x181914323 */
    SET64(c->rdx, c->r14);                                       /* 000181913F85: mov rdx, r14 */
    SET64(c->rcx, (c->rsp + 0x30ull));                           /* 000181913F88: lea rcx, [rsp + 0x30] */
    push64(c, 0x181913F92ull); dispatch(c, 0x18186F9C0ull); c->rip = 0x181913F92ull; /* 000181913F8D: call 0x18186f9c0 */
    SET64(c->rcx, c->rbx);                                       /* 000181913F92: mov rcx, rbx */
    wr32((c->rbx + 0x7Cull), (uint32_t)(R32(c->rax)));           /* 000181913F95: mov dword ptr [rbx + 0x7c], eax */
    push64(c, 0x181913F9Dull); dispatch(c, 0x1819B5E70ull); c->rip = 0x181913F9Dull; /* 000181913F98: call 0x1819b5e70 */
    SET64(c->rcx, (c->rsp + 0x30ull));                           /* 000181913F9D: lea rcx, [rsp + 0x30] */
    push64(c, 0x181913FA7ull); dispatch(c, 0x18186EC60ull); c->rip = 0x181913FA7ull; /* 000181913FA2: call 0x18186ec60 */
    SET8L(c->rax, 0x1u);                                         /* 000181913FA7: mov al, 1 */
    dispatch(c, 0x181913231ull); return;                         /* 000181913FA9: jmp 0x181913231 */
    SET64(c->rax, rd64((c->r14 + 0xF0ull)));                     /* 000181913FAE: mov rax, qword ptr [r14 + 0xf0] */
    flags_sub(c, rd8((c->rax + 0x558ull)), 0x1u, 1);             /* 000181913FB5: cmp byte ptr [rax + 0x558], 1 */
    if (!c->zf) goto L_000181914323;                             /* 000181913FBC: jne 0x181914323 */
    SET64(c->rax, rd64((c->r15 + 0x80ull)));                     /* 000181913FC2: mov rax, qword ptr [r15 + 0x80] */
    SET64(c->rbx, rd64((c->rax + 0x180ull)));                    /* 000181913FC9: mov rbx, qword ptr [rax + 0x180] */
    flags_logicz(c, c->rbx & c->rbx, 8);                         /* 000181913FD0: test rbx, rbx */
    if (c->zf) goto L_000181914323;                              /* 000181913FD3: je 0x181914323 */
    SET64(c->rdx, c->r14);                                       /* 000181913FD9: mov rdx, r14 */
    SET64(c->rcx, (c->rsp + 0x30ull));                           /* 000181913FDC: lea rcx, [rsp + 0x30] */
    push64(c, 0x181913FE6ull); dispatch(c, 0x18186F9C0ull); c->rip = 0x181913FE6ull; /* 000181913FE1: call 0x18186f9c0 */
    SET64(c->rcx, c->rbx);                                       /* 000181913FE6: mov rcx, rbx */
    wr32((c->rbx + 0x78ull), (uint32_t)(R32(c->rax)));           /* 000181913FE9: mov dword ptr [rbx + 0x78], eax */
    push64(c, 0x181913FF1ull); dispatch(c, 0x1819B5E70ull); c->rip = 0x181913FF1ull; /* 000181913FEC: call 0x1819b5e70 */
    SET64(c->rcx, (c->rsp + 0x30ull));                           /* 000181913FF1: lea rcx, [rsp + 0x30] */
    push64(c, 0x181913FFBull); dispatch(c, 0x18186EC60ull); c->rip = 0x181913FFBull; /* 000181913FF6: call 0x18186ec60 */
    SET8L(c->rax, 0x1u);                                         /* 000181913FFB: mov al, 1 */
    dispatch(c, 0x181913231ull); return;                         /* 000181913FFD: jmp 0x181913231 */
    SET64(c->rax, rd64((c->r14 + 0xF0ull)));                     /* 000181914002: mov rax, qword ptr [r14 + 0xf0] */
    flags_sub(c, rd8((c->rax + 0x558ull)), 0x1u, 1);             /* 000181914009: cmp byte ptr [rax + 0x558], 1 */
    if (!c->zf) goto L_000181914323;                             /* 000181914010: jne 0x181914323 */
    SET64(c->rax, rd64((c->r15 + 0x80ull)));                     /* 000181914016: mov rax, qword ptr [r15 + 0x80] */
    SET64(c->rbx, rd64((c->rax + 0x180ull)));                    /* 00018191401D: mov rbx, qword ptr [rax + 0x180] */
    flags_logicz(c, c->rbx & c->rbx, 8);                         /* 000181914024: test rbx, rbx */
    if (c->zf) goto L_000181914323;                              /* 000181914027: je 0x181914323 */
    SET64(c->rdx, c->r14);                                       /* 00018191402D: mov rdx, r14 */
    SET64(c->rcx, (c->rsp + 0x30ull));                           /* 000181914030: lea rcx, [rsp + 0x30] */
    push64(c, 0x18191403Aull); dispatch(c, 0x18186F9C0ull); c->rip = 0x18191403Aull; /* 000181914035: call 0x18186f9c0 */
    SET64(c->rcx, c->rbx);                                       /* 00018191403A: mov rcx, rbx */
    wr32((c->rbx + 0x84ull), (uint32_t)(R32(c->rax)));           /* 00018191403D: mov dword ptr [rbx + 0x84], eax */
    push64(c, 0x181914048ull); dispatch(c, 0x1819B5E70ull); c->rip = 0x181914048ull; /* 000181914043: call 0x1819b5e70 */
    SET64(c->rcx, (c->rsp + 0x30ull));                           /* 000181914048: lea rcx, [rsp + 0x30] */
    push64(c, 0x181914052ull); dispatch(c, 0x18186EC60ull); c->rip = 0x181914052ull; /* 00018191404D: call 0x18186ec60 */
    SET8L(c->rax, 0x1u);                                         /* 000181914052: mov al, 1 */
    dispatch(c, 0x181913231ull); return;                         /* 000181914054: jmp 0x181913231 */
    SET64(c->rax, rd64((c->r14 + 0xF0ull)));                     /* 000181914059: mov rax, qword ptr [r14 + 0xf0] */
    flags_sub(c, rd8((c->rax + 0x558ull)), 0x1u, 1);             /* 000181914060: cmp byte ptr [rax + 0x558], 1 */
    if (!c->zf) goto L_000181914323;                             /* 000181914067: jne 0x181914323 */
    SET64(c->rax, rd64((c->r15 + 0x80ull)));                     /* 00018191406D: mov rax, qword ptr [r15 + 0x80] */
    SET64(c->rbx, rd64((c->rax + 0x180ull)));                    /* 000181914074: mov rbx, qword ptr [rax + 0x180] */
    flags_logicz(c, c->rbx & c->rbx, 8);                         /* 00018191407B: test rbx, rbx */
    if (c->zf) goto L_000181914323;                              /* 00018191407E: je 0x181914323 */
    SET64(c->rdx, c->r14);                                       /* 000181914084: mov rdx, r14 */
    SET64(c->rcx, (c->rsp + 0x30ull));                           /* 000181914087: lea rcx, [rsp + 0x30] */
    push64(c, 0x181914091ull); dispatch(c, 0x18186F9C0ull); c->rip = 0x181914091ull; /* 00018191408C: call 0x18186f9c0 */
    SET64(c->rcx, c->rbx);                                       /* 000181914091: mov rcx, rbx */
    wr32((c->rbx + 0x80ull), (uint32_t)(R32(c->rax)));           /* 000181914094: mov dword ptr [rbx + 0x80], eax */
    push64(c, 0x18191409Full); dispatch(c, 0x1819B5E70ull); c->rip = 0x18191409Full; /* 00018191409A: call 0x1819b5e70 */
    SET64(c->rcx, (c->rsp + 0x30ull));                           /* 00018191409F: lea rcx, [rsp + 0x30] */
    push64(c, 0x1819140A9ull); dispatch(c, 0x18186EC60ull); c->rip = 0x1819140A9ull; /* 0001819140A4: call 0x18186ec60 */
    SET8L(c->rax, 0x1u);                                         /* 0001819140A9: mov al, 1 */
    dispatch(c, 0x181913231ull); return;                         /* 0001819140AB: jmp 0x181913231 */
    SET64(c->rax, rd64((c->r14 + 0xF0ull)));                     /* 0001819140B0: mov rax, qword ptr [r14 + 0xf0] */
    flags_sub(c, rd8((c->rax + 0x558ull)), 0x1u, 1);             /* 0001819140B7: cmp byte ptr [rax + 0x558], 1 */
    if (!c->zf) goto L_000181914323;                             /* 0001819140BE: jne 0x181914323 */
    SET64(c->rdx, c->r14);                                       /* 0001819140C4: mov rdx, r14 */
    SET64(c->rcx, (c->rsp + 0x30ull));                           /* 0001819140C7: lea rcx, [rsp + 0x30] */
    push64(c, 0x1819140D1ull); dispatch(c, 0x18186FAC0ull); c->rip = 0x1819140D1ull; /* 0001819140CC: call 0x18186fac0 */
    flags_logicz(c, R8L(c->rax) & R8L(c->rax), 1);               /* 0001819140D1: test al, al */
    if (c->zf) goto L_0001819140F2;                              /* 0001819140D3: je 0x1819140f2 */
    SET32(c->rcx, 0x400u);                                       /* 0001819140D5: mov ecx, 0x400 */
    wr16((c->rsi + 0x160ull), (uint16_t)(flags_logicz(c, rd16((c->rsi + 0x160ull)) | R16(c->rcx), 2))); /* 0001819140DA: or word ptr [rsi + 0x160], cx */
    SET64(c->rcx, (c->rsp + 0x30ull));                           /* 0001819140E1: lea rcx, [rsp + 0x30] */
    push64(c, 0x1819140EBull); dispatch(c, 0x18186EC60ull); c->rip = 0x1819140EBull; /* 0001819140E6: call 0x18186ec60 */
    SET8L(c->rax, 0x1u);                                         /* 0001819140EB: mov al, 1 */
    dispatch(c, 0x181913231ull); return;                         /* 0001819140ED: jmp 0x181913231 */
L_0001819140F2:
    c->rip = 0x1819140F2ull;
    SET32(c->rax, 0xFBFFu);                                      /* 0001819140F2: mov eax, 0xfbff */
    goto L_00018191413C;                                         /* 0001819140F7: jmp 0x18191413c */
    SET64(c->rax, rd64((c->r14 + 0xF0ull)));                     /* 0001819140F9: mov rax, qword ptr [r14 + 0xf0] */
    flags_sub(c, rd8((c->rax + 0x558ull)), 0x1u, 1);             /* 000181914100: cmp byte ptr [rax + 0x558], 1 */
    if (!c->zf) goto L_000181914154;                             /* 000181914107: jne 0x181914154 */
    SET64(c->rdx, c->r14);                                       /* 000181914109: mov rdx, r14 */
    SET64(c->rcx, (c->rsp + 0x30ull));                           /* 00018191410C: lea rcx, [rsp + 0x30] */
    push64(c, 0x181914116ull); dispatch(c, 0x18186FAC0ull); c->rip = 0x181914116ull; /* 000181914111: call 0x18186fac0 */
    flags_logicz(c, R8L(c->rax) & R8L(c->rax), 1);               /* 000181914116: test al, al */
    if (c->zf) goto L_000181914137;                              /* 000181914118: je 0x181914137 */
    SET32(c->rax, 0x800u);                                       /* 00018191411A: mov eax, 0x800 */
    SET64(c->rcx, (c->rsp + 0x30ull));                           /* 00018191411F: lea rcx, [rsp + 0x30] */
    wr16((c->rsi + 0x160ull), (uint16_t)(flags_logicz(c, rd16((c->rsi + 0x160ull)) | R16(c->rax), 2))); /* 000181914124: or word ptr [rsi + 0x160], ax */
    push64(c, 0x181914130ull); dispatch(c, 0x18186EC60ull); c->rip = 0x181914130ull; /* 00018191412B: call 0x18186ec60 */
    SET8L(c->rax, 0x1u);                                         /* 000181914130: mov al, 1 */
    dispatch(c, 0x181913231ull); return;                         /* 000181914132: jmp 0x181913231 */
L_000181914137:
    c->rip = 0x181914137ull;
    SET32(c->rax, 0xF7FFu);                                      /* 000181914137: mov eax, 0xf7ff */
L_00018191413C:
    c->rip = 0x18191413Cull;
    wr16((c->rsi + 0x160ull), (uint16_t)(flags_logicz(c, rd16((c->rsi + 0x160ull)) & R16(c->rax), 2))); /* 00018191413C: and word ptr [rsi + 0x160], ax */
L_000181914143:
    c->rip = 0x181914143ull;
    SET64(c->rcx, (c->rsp + 0x30ull));                           /* 000181914143: lea rcx, [rsp + 0x30] */
    push64(c, 0x18191414Dull); dispatch(c, 0x18186EC60ull); c->rip = 0x18191414Dull; /* 000181914148: call 0x18186ec60 */
    SET8L(c->rax, 0x1u);                                         /* 00018191414D: mov al, 1 */
    dispatch(c, 0x181913231ull); return;                         /* 00018191414F: jmp 0x181913231 */
L_000181914154:
    c->rip = 0x181914154ull;
    SET64(c->rdx, c->r14);                                       /* 000181914154: mov rdx, r14 */
    SET64(c->rcx, (c->rsp + 0x30ull));                           /* 000181914157: lea rcx, [rsp + 0x30] */
    push64(c, 0x181914161ull); dispatch(c, 0x18186FC10ull); c->rip = 0x181914161ull; /* 00018191415C: call 0x18186fc10 */
    SET64(c->r15, c->rax);                                       /* 000181914161: mov r15, rax */
    flags_logicz(c, c->rax & c->rax, 8);                         /* 000181914164: test rax, rax */
    if (c->zf) goto L_000181914298;                              /* 000181914167: je 0x181914298 */
    SET64(c->rcx, rd64((c->r14 + 0xF0ull)));                     /* 00018191416D: mov rcx, qword ptr [r14 + 0xf0] */
    SET32(c->rdx, 0x2u);                                         /* 000181914174: mov edx, 2 */
    push64(c, 0x18191417Eull); dispatch(c, 0x181884FE0ull); c->rip = 0x18191417Eull; /* 000181914179: call 0x181884fe0 */
    SET64(c->r10, rd64((c->r15 + 0x20ull)));                     /* 00018191417E: mov r10, qword ptr [r15 + 0x20] */
    SET64(c->rcx, (c->r15 + 0x20ull));                           /* 000181914182: lea rcx, [r15 + 0x20] */
    SET8L(c->r9, 0x1u);                                          /* 000181914186: mov r9b, 1 */
    SET64(c->r8, c->rax);                                        /* 000181914189: mov r8, rax */
    SET64(c->rdx, c->r14);                                       /* 00018191418C: mov rdx, r14 */
    { uint64_t _ct = rd64((c->r10 + 0x90ull)); push64(c, 0x181914196ull); dispatch(c, _ct); } c->rip = 0x181914196ull; /* 00018191418F: call qword ptr [r10 + 0x90] */
    flags_logicz(c, R8L(c->rax) & R8L(c->rax), 1);               /* 000181914196: test al, al */
    if (c->zf) goto L_000181914298;                              /* 000181914198: je 0x181914298 */
    SET32(c->r13, 0x1u);                                         /* 00018191419E: mov r13d, 1 */
    wr32((c->rbp + (int64_t)(-112)), (uint32_t)(0x80100000u));   /* 0001819141A4: mov dword ptr [rbp - 0x70], 0x80100000 */
    SET32(c->r12, flags_logicz(c, R32(c->r12) ^ R32(c->r12), 4)); /* 0001819141AB: xor r12d, r12d */
    wr32((c->rbp + (int64_t)(-108)), (uint32_t)(0xFF104040u));   /* 0001819141AE: mov dword ptr [rbp - 0x6c], 0xff104040 */
    SET64(c->rax, GVA(0x181D96678));                             /* 0001819141B5: lea rax, [rip + 0x4824bc] */
    wr32((c->rbp + (int64_t)(-102)), (uint32_t)(0x5001C2u));     /* 0001819141BC: mov dword ptr [rbp - 0x66], 0x5001c2 */
    wr64((c->rbp + (int64_t)(-128)), (uint64_t)(c->rax));        /* 0001819141C3: mov qword ptr [rbp - 0x80], rax */
    SET64(c->rax, GVA(0x181EB7F90));                             /* 0001819141C7: lea rax, [rip + 0x5a3dc2] */
    wr64((c->rbp + (int64_t)(-128)), (uint64_t)(c->rax));        /* 0001819141CE: mov qword ptr [rbp - 0x80], rax */
    SET32(c->rax, (c->r13 + 0x38ull));                           /* 0001819141D2: lea eax, [r13 + 0x38] */
    wr32((c->rbp + (int64_t)(-120)), (uint32_t)(R32(c->r13)));   /* 0001819141D6: mov dword ptr [rbp - 0x78], r13d */
    SET8L(c->r13, flags_logicz(c, R8L(c->r13) ^ R8L(c->r13), 1)); /* 0001819141DA: xor r13b, r13b */
    wr32((c->rbp + (int64_t)(-98)), (uint32_t)(0x390039u));      /* 0001819141DD: mov dword ptr [rbp - 0x62], 0x390039 */
    wr64((c->rbp + (int64_t)(-92)), (uint64_t)(c->r12));         /* 0001819141E4: mov qword ptr [rbp - 0x5c], r12 */
    wr8((c->rbp + (int64_t)(-104)), (uint8_t)(R8L(c->r12)));     /* 0001819141E8: mov byte ptr [rbp - 0x68], r12b */
    flags_sub(c, rd32((c->r15 + 0x78ull)), R32(c->r12), 4);      /* 0001819141EC: cmp dword ptr [r15 + 0x78], r12d */
    if ((c->zf || (c->sf != c->of))) goto L_00018191428F;        /* 0001819141F0: jle 0x18191428f */
    SET32(c->rdi, R32(c->r12));                                  /* 0001819141F6: mov edi, r12d */
    /* nop */                                                    /* 0001819141F9: nop dword ptr [rax] */
L_000181914200:
    c->rip = 0x181914200ull;
    SET64(c->rax, rd64((c->r15 + 0x70ull)));                     /* 000181914200: mov rax, qword ptr [r15 + 0x70] */
    SET64(c->rcx, rd64((c->rdi + c->rax*1)));                    /* 000181914204: mov rcx, qword ptr [rdi + rax] */
    flags_logicz(c, c->rcx & c->rcx, 8);                         /* 000181914208: test rcx, rcx */
    if (c->zf) goto L_00018191425A;                              /* 00018191420B: je 0x18191425a */
    SET64(c->rdx, c->r14);                                       /* 00018191420D: mov rdx, r14 */
    push64(c, 0x181914215ull); dispatch(c, 0x18186FC10ull); c->rip = 0x181914215ull; /* 000181914210: call 0x18186fc10 */
    SET64(c->rbx, c->rax);                                       /* 000181914215: mov rbx, rax */
    flags_logicz(c, c->rax & c->rax, 8);                         /* 000181914218: test rax, rax */
    if (c->zf) goto L_00018191425A;                              /* 00018191421B: je 0x18191425a */
    SET64(c->rcx, rd64((c->r14 + 0xF0ull)));                     /* 00018191421D: mov rcx, qword ptr [r14 + 0xf0] */
    SET32(c->rdx, 0x25u);                                        /* 000181914224: mov edx, 0x25 */
    push64(c, 0x18191422Eull); dispatch(c, 0x181884FE0ull); c->rip = 0x18191422Eull; /* 000181914229: call 0x181884fe0 */
    SET64(c->r10, rd64((c->rbx + 0x20ull)));                     /* 00018191422E: mov r10, qword ptr [rbx + 0x20] */
    SET64(c->rcx, (c->rbx + 0x20ull));                           /* 000181914232: lea rcx, [rbx + 0x20] */
    SET8L(c->r9, 0x1u);                                          /* 000181914236: mov r9b, 1 */
    SET64(c->r8, c->rax);                                        /* 000181914239: mov r8, rax */
    SET64(c->rdx, c->r14);                                       /* 00018191423C: mov rdx, r14 */
    { uint64_t _ct = rd64((c->r10 + 0x90ull)); push64(c, 0x181914246ull); dispatch(c, _ct); } c->rip = 0x181914246ull; /* 00018191423F: call qword ptr [r10 + 0x90] */
    flags_logicz(c, R8L(c->rax) & R8L(c->rax), 1);               /* 000181914246: test al, al */
    if (c->zf) goto L_00018191425A;                              /* 000181914248: je 0x18191425a */
    SET64(c->rdx, (c->rbx + 0x68ull));                           /* 00018191424A: lea rdx, [rbx + 0x68] */
    SET64(c->rcx, (c->rbp + (int64_t)(-128)));                   /* 00018191424E: lea rcx, [rbp - 0x80] */
    push64(c, 0x181914257ull); dispatch(c, 0x18198C870ull); c->rip = 0x181914257ull; /* 000181914252: call 0x18198c870 */
    SET8L(c->r13, 0x1u);                                         /* 000181914257: mov r13b, 1 */
L_00018191425A:
    c->rip = 0x18191425Aull;
    SET32(c->r12, flags_incs(c, R32(c->r12), 4));                /* 00018191425A: inc r12d */
    SET64(c->rdi, flags_add(c, c->rdi, 0x8ull, 8));              /* 00018191425D: add rdi, 8 */
    flags_sub(c, R32(c->r12), rd32((c->r15 + 0x78ull)), 4);      /* 000181914261: cmp r12d, dword ptr [r15 + 0x78] */
    if ((c->sf != c->of)) goto L_000181914200;                   /* 000181914265: jl 0x181914200 */
    flags_logicz(c, R8L(c->r13) & R8L(c->r13), 1);               /* 000181914267: test r13b, r13b */
    if (c->zf) goto L_00018191428F;                              /* 00018191426A: je 0x18191428f */
    SET64(c->rax, rd64((c->rsi)));                               /* 00018191426C: mov rax, qword ptr [rsi] */
    SET64(c->rdx, (c->rbp + (int64_t)(-128)));                   /* 00018191426F: lea rdx, [rbp - 0x80] */
    SET64(c->rcx, c->rsi);                                       /* 000181914273: mov rcx, rsi */
    { uint64_t _ct = rd64((c->rax + 0x3A0ull)); push64(c, 0x18191427Cull); dispatch(c, _ct); } c->rip = 0x18191427Cull; /* 000181914276: call qword ptr [rax + 0x3a0] */
    SET64(c->rcx, c->rsi);                                       /* 00018191427C: mov rcx, rsi */
    push64(c, 0x181914284ull); dispatch(c, 0x181911A70ull); c->rip = 0x181914284ull; /* 00018191427F: call 0x181911a70 */
    SET64(c->rax, rd64((c->rsi)));                               /* 000181914284: mov rax, qword ptr [rsi] */
    SET32(c->rdx, flags_logicz(c, R32(c->rdx) ^ R32(c->rdx), 4)); /* 000181914287: xor edx, edx */
    SET64(c->rcx, c->rsi);                                       /* 000181914289: mov rcx, rsi */
    { uint64_t _ct = rd64((c->rax + 0x40ull)); push64(c, 0x18191428Full); dispatch(c, _ct); } c->rip = 0x18191428Full; /* 00018191428C: call qword ptr [rax + 0x40] */
L_00018191428F:
    c->rip = 0x18191428Full;
    SET64(c->rcx, (c->rbp + (int64_t)(-128)));                   /* 00018191428F: lea rcx, [rbp - 0x80] */
    push64(c, 0x181914298ull); dispatch(c, 0x181832E60ull); c->rip = 0x181914298ull; /* 000181914293: call 0x181832e60 */
L_000181914298:
    c->rip = 0x181914298ull;
    SET64(c->rcx, (c->rsp + 0x30ull));                           /* 000181914298: lea rcx, [rsp + 0x30] */
    push64(c, 0x1819142A2ull); dispatch(c, 0x18186EC60ull); c->rip = 0x1819142A2ull; /* 00018191429D: call 0x18186ec60 */
    SET8L(c->rax, 0x1u);                                         /* 0001819142A2: mov al, 1 */
    dispatch(c, 0x181913231ull); return;                         /* 0001819142A4: jmp 0x181913231 */
    SET32(c->rax, (rd8((c->rsp + 0x30ull))));                    /* 0001819142A9: movzx eax, byte ptr [rsp + 0x30] */
    flags_sub(c, R8L(c->rax), 0x1u, 1);                          /* 0001819142AE: cmp al, 1 */
    if ((c->cf || c->zf)) goto L_0001819142ED;                   /* 0001819142B0: jbe 0x1819142ed */
    flags_sub(c, R8L(c->rax), 0xAu, 1);                          /* 0001819142B2: cmp al, 0xa */
    if (c->zf) goto L_0001819142ED;                              /* 0001819142B4: je 0x1819142ed */
    SET64(c->r9, flags_logicz(c, c->r9 | 0xFFFFFFFFFFFFFFFFull, 8)); /* 0001819142B6: or r9, 0xffffffffffffffff */
    wr8((c->rsp + 0x20ull), (uint8_t)(0x0u));                    /* 0001819142BA: mov byte ptr [rsp + 0x20], 0 */
    SET64(c->r8, c->r14);                                        /* 0001819142BF: mov r8, r14 */
    SET64(c->rdx, (c->rbp + (int64_t)(-8)));                     /* 0001819142C2: lea rdx, [rbp - 8] */
    SET64(c->rcx, (c->rsp + 0x30ull));                           /* 0001819142C6: lea rcx, [rsp + 0x30] */
    push64(c, 0x1819142D0ull); dispatch(c, 0x18186F0D0ull); c->rip = 0x1819142D0ull; /* 0001819142CB: call 0x18186f0d0 */
    SET64(c->rdx, (c->rbp + (int64_t)(-8)));                     /* 0001819142D0: lea rdx, [rbp - 8] */
    SET64(c->rcx, c->rsi);                                       /* 0001819142D4: mov rcx, rsi */
    push64(c, 0x1819142DCull); dispatch(c, 0x181910BA0ull); c->rip = 0x1819142DCull; /* 0001819142D7: call 0x181910ba0 */
    SET64(c->rcx, rd64((c->rbp + (int64_t)(-8))));               /* 0001819142DC: mov rcx, qword ptr [rbp - 8] */
    wr32((c->rcx + 0x10ull), (uint32_t)(flags_add(c, rd32((c->rcx + 0x10ull)), 0xFFFFFFFFu, 4))); /* 0001819142E0: add dword ptr [rcx + 0x10], -1 */
    if (!c->zf) goto L_000181914323;                             /* 0001819142E4: jne 0x181914323 */
    push64(c, 0x1819142EBull); dispatch(c, 0x18186C650ull); c->rip = 0x1819142EBull; /* 0001819142E6: call 0x18186c650 */
    goto L_000181914323;                                         /* 0001819142EB: jmp 0x181914323 */
L_0001819142ED:
    c->rip = 0x1819142EDull;
    SET64(c->rbx, rd64((c->r15 + 0x108ull)));                    /* 0001819142ED: mov rbx, qword ptr [r15 + 0x108] */
    flags_logicz(c, c->rbx & c->rbx, 8);                         /* 0001819142F4: test rbx, rbx */
    if (c->zf) goto L_000181914319;                              /* 0001819142F7: je 0x181914319 */
    SET64(c->rcx, rd64(GVA(0x182C25828)));                       /* 0001819142F9: mov rcx, qword ptr [rip + 0x1311528] */
    SET64(c->rdx, rd64((c->rbx)));                               /* 000181914300: mov rdx, qword ptr [rbx] */
    SET64(c->rax, rd64((c->rcx)));                               /* 000181914303: mov rax, qword ptr [rcx] */
    { uint64_t _ct = rd64((c->rax + 0x60ull)); push64(c, 0x181914309ull); dispatch(c, _ct); } c->rip = 0x181914309ull; /* 000181914306: call qword ptr [rax + 0x60] */
    SET64(c->rcx, rd64(GVA(0x182C25828)));                       /* 000181914309: mov rcx, qword ptr [rip + 0x1311518] */
    SET64(c->rdx, c->rbx);                                       /* 000181914310: mov rdx, rbx */
    SET64(c->rax, rd64((c->rcx)));                               /* 000181914313: mov rax, qword ptr [rcx] */
    { uint64_t _ct = rd64((c->rax + 0x60ull)); push64(c, 0x181914319ull); dispatch(c, _ct); } c->rip = 0x181914319ull; /* 000181914316: call qword ptr [rax + 0x60] */
L_000181914319:
    c->rip = 0x181914319ull;
    SET32(c->r12, flags_logicz(c, R32(c->r12) ^ R32(c->r12), 4)); /* 000181914319: xor r12d, r12d */
    wr64((c->r15 + 0x108ull), (uint64_t)(c->r12));               /* 00018191431C: mov qword ptr [r15 + 0x108], r12 */
L_000181914323:
    c->rip = 0x181914323ull;
    SET64(c->rax, rd64((c->rsp + 0x68ull)));                     /* 000181914323: mov rax, qword ptr [rsp + 0x68] */
    SET64(c->r9, (c->rsp + 0x30ull));                            /* 000181914328: lea r9, [rsp + 0x30] */
    SET64(c->r8, c->r13);                                        /* 00018191432D: mov r8, r13 */
    wr64((c->rsp + 0x20ull), (uint64_t)(c->rax));                /* 000181914330: mov qword ptr [rsp + 0x20], rax */
    SET64(c->rdx, c->r14);                                       /* 000181914335: mov rdx, r14 */
    SET64(c->rcx, c->r15);                                       /* 000181914338: mov rcx, r15 */
    push64(c, 0x181914340ull); dispatch(c, 0x181898840ull); c->rip = 0x181914340ull; /* 00018191433B: call 0x181898840 */
    SET64(c->rcx, (c->rsp + 0x30ull));                           /* 000181914340: lea rcx, [rsp + 0x30] */
    SET32(c->rbx, (R8L(c->rax)));                                /* 000181914345: movzx ebx, al */
    push64(c, 0x18191434Dull); dispatch(c, 0x18186EC60ull); c->rip = 0x18191434Dull; /* 000181914348: call 0x18186ec60 */
    SET32(c->rax, (R8L(c->rbx)));                                /* 00018191434D: movzx eax, bl */
    dispatch(c, 0x181913231ull); return;                         /* 000181914350: jmp 0x181913231 */
}

static void key_body_181913952(CPU *c)
{
    switch (c->rip) {
    case 0x181913983ull: goto L_key_181913983;
    case 0x181913B45ull: goto L_key_181913B45;
    case 0x181913B99ull: goto L_key_181913B99;
    case 0x181913D18ull: goto L_key_181913D18;
    case 0x181913E60ull: goto L_key_181913E60;
    case 0x181913F02ull: goto L_key_181913F02;
    case 0x181913FAEull: goto L_key_181913FAE;
    case 0x181913F5Aull: goto L_key_181913F5A;
    case 0x181914059ull: goto L_key_181914059;
    case 0x181914002ull: goto L_key_181914002;
    case 0x1819140B0ull: goto L_key_1819140B0;
    case 0x1819140F9ull: goto L_key_1819140F9;
    default: key_miss(c);
    }
    c->rip = 0x181913952ull;
    SET64(c->rax, rd64((c->rsi)));                               /* 000181913952: mov rax, qword ptr [rsi] */
    SET64(c->rcx, c->rsi);                                       /* 000181913955: mov rcx, rsi */
    { uint64_t _ct = rd64((c->rax + 0xA8ull)); push64(c, 0x18191395Eull); dispatch(c, _ct); } c->rip = 0x18191395Eull; /* 000181913958: call qword ptr [rax + 0xa8] */
    flags_logicz(c, c->rax & c->rax, 8);                         /* 00018191395E: test rax, rax */
    if (c->zf) goto L_000181914143;                              /* 000181913961: je 0x181914143 */
    SET32(c->rcx, 0x400u);                                       /* 000181913967: mov ecx, 0x400 */
    wr32((c->rax + 0x25E8ull), (uint32_t)(flags_logicz(c, rd32((c->rax + 0x25E8ull)) | R32(c->rcx), 4))); /* 00018191396C: or dword ptr [rax + 0x25e8], ecx */
    SET64(c->rcx, (c->rsp + 0x30ull));                           /* 000181913972: lea rcx, [rsp + 0x30] */
    push64(c, 0x18191397Cull); dispatch(c, 0x18186EC60ull); c->rip = 0x18191397Cull; /* 000181913977: call 0x18186ec60 */
    SET8L(c->rax, 0x1u);                                         /* 00018191397C: mov al, 1 */
    dispatch(c, 0x181913231ull); return;                         /* 00018191397E: jmp 0x181913231 */
L_key_181913983:
    SET64(c->rax, rd64((c->r14 + 0xF0ull)));                     /* 000181913983: mov rax, qword ptr [r14 + 0xf0] */
    flags_sub(c, rd8((c->rax + 0x558ull)), 0x1u, 1);             /* 00018191398A: cmp byte ptr [rax + 0x558], 1 */
    if (!c->zf) goto L_000181914323;                             /* 000181913991: jne 0x181914323 */
    SET64(c->rbx, flags_logicz(c, c->rbx | 0xFFFFFFFFFFFFFFFFull, 8)); /* 000181913997: or rbx, 0xffffffffffffffff */
    wr8((c->rsp + 0x20ull), (uint8_t)(0x0u));                    /* 00018191399B: mov byte ptr [rsp + 0x20], 0 */
    SET32(c->r9, R32(c->rbx));                                   /* 0001819139A0: mov r9d, ebx */
    SET64(c->rdx, (c->rbp + (int64_t)(-40)));                    /* 0001819139A3: lea rdx, [rbp - 0x28] */
    SET64(c->r8, c->r14);                                        /* 0001819139A7: mov r8, r14 */
    SET64(c->rcx, (c->rsp + 0x30ull));                           /* 0001819139AA: lea rcx, [rsp + 0x30] */
    push64(c, 0x1819139B4ull); dispatch(c, 0x18186F0D0ull); c->rip = 0x1819139B4ull; /* 0001819139AF: call 0x18186f0d0 */
    SET64(c->rdx, rd64((c->rbp + (int64_t)(-40))));              /* 0001819139B4: mov rdx, qword ptr [rbp - 0x28] */
    SET64(c->rcx, (c->rsp + 0x78ull));                           /* 0001819139B8: lea rcx, [rsp + 0x78] */
    SET64(c->rdx, rd64((c->rdx)));                               /* 0001819139BD: mov rdx, qword ptr [rdx] */
    push64(c, 0x1819139C5ull); dispatch(c, 0x181843D50ull); c->rip = 0x1819139C5ull; /* 0001819139C0: call 0x181843d50 */
    SET64(c->rdx, rd64((c->rsp + 0x78ull)));                     /* 0001819139C5: mov rdx, qword ptr [rsp + 0x78] */
    SET64(c->rdi, GVA(0x181C85EBC));                             /* 0001819139CA: lea rdi, [rip + 0x3724eb] */
    SET64(c->rdx, flags_logicz(c, c->rdx & 0xFFFFFFFFFFFFFFFCull, 8)); /* 0001819139D1: and rdx, 0xfffffffffffffffc */
    SET32(c->r12, flags_logicz(c, R32(c->r12) ^ R32(c->r12), 4)); /* 0001819139D5: xor r12d, r12d */
    SET32(c->rcx, R32(c->r12));                                  /* 0001819139D8: mov ecx, r12d */
    /* nop */                                                    /* 0001819139DB: nop dword ptr [rax + rax] */
L_0001819139E0:
    c->rip = 0x1819139E0ull;
    SET32(c->rax, (rd8((c->rdx + c->rcx*1 + 0xCull))));          /* 0001819139E0: movzx eax, byte ptr [rdx + rcx + 0xc] */
    SET64(c->rcx, flags_incs(c, c->rcx, 8));                     /* 0001819139E5: inc rcx */
    flags_sub(c, R8L(c->rax), rd8((c->rdi + c->rcx*1 + (int64_t)(-1))), 1); /* 0001819139E8: cmp al, byte ptr [rdi + rcx - 1] */
    if (!c->zf) goto L_000181913A15;                             /* 0001819139EC: jne 0x181913a15 */
    flags_sub(c, c->rcx, 0x5ull, 8);                             /* 0001819139EE: cmp rcx, 5 */
    if (!c->zf) goto L_0001819139E0;                             /* 0001819139F2: jne 0x1819139e0 */
    SET64(c->rax, rd64((c->r15 + 0x80ull)));                     /* 0001819139F4: mov rax, qword ptr [r15 + 0x80] */
    wr8((c->rax + 0x1C6ull), (uint8_t)(flags_logicz(c, rd8((c->rax + 0x1C6ull)) & 0xFDu, 1))); /* 0001819139FB: and byte ptr [rax + 0x1c6], 0xfd */
    SET64(c->rax, rd64((c->r15 + 0x80ull)));                     /* 000181913A02: mov rax, qword ptr [r15 + 0x80] */
    wr8((c->rax + 0x1C4ull), (uint8_t)(flags_logicz(c, rd8((c->rax + 0x1C4ull)) & 0xF3u, 1))); /* 000181913A09: and byte ptr [rax + 0x1c4], 0xf3 */
    goto L_000181913AE4;                                         /* 000181913A10: jmp 0x181913ae4 */
L_000181913A15:
    c->rip = 0x181913A15ull;
    SET64(c->rcx, rd64((c->r15 + 0x80ull)));                     /* 000181913A15: mov rcx, qword ptr [r15 + 0x80] */
    push64(c, 0x181913A21ull); dispatch(c, 0x1819AE950ull); c->rip = 0x181913A21ull; /* 000181913A1C: call 0x1819ae950 */
    SET64(c->rdx, rd64((c->rsp + 0x78ull)));                     /* 000181913A21: mov rdx, qword ptr [rsp + 0x78] */
    SET64(c->r8, GVA(0x181CAA7B0));                              /* 000181913A26: lea r8, [rip + 0x396d83] */
    SET64(c->rdx, flags_logicz(c, c->rdx & 0xFFFFFFFFFFFFFFFCull, 8)); /* 000181913A2D: and rdx, 0xfffffffffffffffc */
    SET64(c->rcx, c->r12);                                       /* 000181913A31: mov rcx, r12 */
    /* nop */                                                    /* 000181913A34: nop dword ptr [rax] */
    /* nop */                                                    /* 000181913A38: nop dword ptr [rax + rax] */
L_000181913A40:
    c->rip = 0x181913A40ull;
    SET32(c->rax, (rd8((c->rdx + c->rcx*1 + 0xCull))));          /* 000181913A40: movzx eax, byte ptr [rdx + rcx + 0xc] */
    SET64(c->rcx, flags_incs(c, c->rcx, 8));                     /* 000181913A45: inc rcx */
    flags_sub(c, R8L(c->rax), rd8((c->r8 + c->rcx*1 + (int64_t)(-1))), 1); /* 000181913A48: cmp al, byte ptr [r8 + rcx - 1] */
    if (!c->zf) goto L_000181913A6B;                             /* 000181913A4D: jne 0x181913a6b */
    flags_sub(c, c->rcx, 0x4ull, 8);                             /* 000181913A4F: cmp rcx, 4 */
    if (!c->zf) goto L_000181913A40;                             /* 000181913A53: jne 0x181913a40 */
    SET64(c->rax, rd64((c->r15 + 0x80ull)));                     /* 000181913A55: mov rax, qword ptr [r15 + 0x80] */
    wr8((c->rax + 0x1C4ull), (uint8_t)(flags_logicz(c, rd8((c->rax + 0x1C4ull)) & 0xF7u, 1))); /* 000181913A5C: and byte ptr [rax + 0x1c4], 0xf7 */
    wr8((c->rax + 0x1C4ull), (uint8_t)(flags_logicz(c, rd8((c->rax + 0x1C4ull)) | R8L(c->rcx), 1))); /* 000181913A63: or byte ptr [rax + 0x1c4], cl */
    goto L_000181913AE4;                                         /* 000181913A69: jmp 0x181913ae4 */
L_000181913A6B:
    c->rip = 0x181913A6Bull;
    SET64(c->rcx, c->r12);                                       /* 000181913A6B: mov rcx, r12 */
    SET64(c->r8, GVA(0x181CAB984));                              /* 000181913A6E: lea r8, [rip + 0x397f0f] */
    /* nop */                                                    /* 000181913A75: nop word ptr [rax + rax] */
L_000181913A80:
    c->rip = 0x181913A80ull;
    SET32(c->rax, (rd8((c->rdx + c->rcx*1 + 0xCull))));          /* 000181913A80: movzx eax, byte ptr [rdx + rcx + 0xc] */
    SET64(c->rcx, flags_incs(c, c->rcx, 8));                     /* 000181913A85: inc rcx */
    flags_sub(c, R8L(c->rax), rd8((c->r8 + c->rcx*1 + (int64_t)(-1))), 1); /* 000181913A88: cmp al, byte ptr [r8 + rcx - 1] */
    if (!c->zf) goto L_000181913AAC;                             /* 000181913A8D: jne 0x181913aac */
    flags_sub(c, c->rcx, 0x7ull, 8);                             /* 000181913A8F: cmp rcx, 7 */
    if (!c->zf) goto L_000181913A80;                             /* 000181913A93: jne 0x181913a80 */
    SET64(c->rax, rd64((c->r15 + 0x80ull)));                     /* 000181913A95: mov rax, qword ptr [r15 + 0x80] */
    wr8((c->rax + 0x1C4ull), (uint8_t)(flags_logicz(c, rd8((c->rax + 0x1C4ull)) & 0xFBu, 1))); /* 000181913A9C: and byte ptr [rax + 0x1c4], 0xfb */
    wr8((c->rax + 0x1C4ull), (uint8_t)(flags_logicz(c, rd8((c->rax + 0x1C4ull)) | 0x8u, 1))); /* 000181913AA3: or byte ptr [rax + 0x1c4], 8 */
    goto L_000181913AE4;                                         /* 000181913AAA: jmp 0x181913ae4 */
L_000181913AAC:
    c->rip = 0x181913AACull;
    SET64(c->rcx, GVA(0x181C8596C));                             /* 000181913AAC: lea rcx, [rip + 0x371eb9] */
    /* nop */                                                    /* 000181913AB3: nop dword ptr [rax] */
    /* nop */                                                    /* 000181913AB7: nop word ptr [rax + rax] */
L_000181913AC0:
    c->rip = 0x181913AC0ull;
    SET32(c->rax, (rd8((c->rdx + c->r12*1 + 0xCull))));          /* 000181913AC0: movzx eax, byte ptr [rdx + r12 + 0xc] */
    SET64(c->r12, flags_incs(c, c->r12, 8));                     /* 000181913AC6: inc r12 */
    flags_sub(c, R8L(c->rax), rd8((c->rcx + c->r12*1 + (int64_t)(-1))), 1); /* 000181913AC9: cmp al, byte ptr [rcx + r12 - 1] */
    if (!c->zf) goto L_000181913AEB;                             /* 000181913ACE: jne 0x181913aeb */
    flags_sub(c, c->r12, 0x7ull, 8);                             /* 000181913AD0: cmp r12, 7 */
    if (!c->zf) goto L_000181913AC0;                             /* 000181913AD4: jne 0x181913ac0 */
    SET64(c->rax, rd64((c->r15 + 0x80ull)));                     /* 000181913AD6: mov rax, qword ptr [r15 + 0x80] */
    wr8((c->rax + 0x1C4ull), (uint8_t)(flags_logicz(c, rd8((c->rax + 0x1C4ull)) | 0xCu, 1))); /* 000181913ADD: or byte ptr [rax + 0x1c4], 0xc */
L_000181913AE4:
    c->rip = 0x181913AE4ull;
    wr8((c->rax + 0x1C8ull), (uint8_t)(flags_logicz(c, rd8((c->rax + 0x1C8ull)) | 0x1u, 1))); /* 000181913AE4: or byte ptr [rax + 0x1c8], 1 */
L_000181913AEB:
    c->rip = 0x181913AEBull;
    SET64(c->rax, rd64((c->rsi)));                               /* 000181913AEB: mov rax, qword ptr [rsi] */
    SET64(c->rcx, c->rsi);                                       /* 000181913AEE: mov rcx, rsi */
    { uint64_t _ct = rd64((c->rax + 0x2C0ull)); push64(c, 0x181913AF7ull); dispatch(c, _ct); } c->rip = 0x181913AF7ull; /* 000181913AF1: call qword ptr [rax + 0x2c0] */
    SET64(c->rcx, c->rsi);                                       /* 000181913AF7: mov rcx, rsi */
    push64(c, 0x181913AFFull); dispatch(c, 0x181911A70ull); c->rip = 0x181913AFFull; /* 000181913AFA: call 0x181911a70 */
    SET64(c->rdx, rd64((c->rsp + 0x78ull)));                     /* 000181913AFF: mov rdx, qword ptr [rsp + 0x78] */
    SET64(c->rdx, flags_logicz(c, c->rdx & 0xFFFFFFFFFFFFFFFCull, 8)); /* 000181913B04: and rdx, 0xfffffffffffffffc */
    { uint32_t _v = (uint32_t)(R32(c->rbx));                     /* 000181913B08: lock xadd dword ptr [rdx + 8], ebx */
      uint32_t _old = atomic_xadd32((c->rdx + 0x8ull), _v);      /* 000181913B08: lock xadd dword ptr [rdx + 8], ebx */
      SET32(c->rbx, _old);                                       /* 000181913B08: lock xadd dword ptr [rdx + 8], ebx */
      flags_add(c, _old, _v, 4); }                               /* 000181913B08: lock xadd dword ptr [rdx + 8], ebx */
    SET32(c->rax, (c->rbx + (int64_t)(-1)));                     /* 000181913B0D: lea eax, [rbx - 1] */
    flags_logicz(c, R32(c->rax) & R32(c->rax), 4);               /* 000181913B10: test eax, eax */
    if (!c->zf) goto L_000181913B21;                             /* 000181913B12: jne 0x181913b21 */
    SET64(c->rcx, rd64(GVA(0x182C25828)));                       /* 000181913B14: mov rcx, qword ptr [rip + 0x1311d0d] */
    SET64(c->rax, rd64((c->rcx)));                               /* 000181913B1B: mov rax, qword ptr [rcx] */
    { uint64_t _ct = rd64((c->rax + 0x60ull)); push64(c, 0x181913B21ull); dispatch(c, _ct); } c->rip = 0x181913B21ull; /* 000181913B1E: call qword ptr [rax + 0x60] */
L_000181913B21:
    c->rip = 0x181913B21ull;
    SET64(c->rcx, rd64((c->rbp + (int64_t)(-40))));              /* 000181913B21: mov rcx, qword ptr [rbp - 0x28] */
    wr32((c->rcx + 0x10ull), (uint32_t)(flags_add(c, rd32((c->rcx + 0x10ull)), 0xFFFFFFFFu, 4))); /* 000181913B25: add dword ptr [rcx + 0x10], -1 */
    if (!c->zf) goto L_000181914143;                             /* 000181913B29: jne 0x181914143 */
    push64(c, 0x181913B34ull); dispatch(c, 0x18186C650ull); c->rip = 0x181913B34ull; /* 000181913B2F: call 0x18186c650 */
    SET64(c->rcx, (c->rsp + 0x30ull));                           /* 000181913B34: lea rcx, [rsp + 0x30] */
    push64(c, 0x181913B3Eull); dispatch(c, 0x18186EC60ull); c->rip = 0x181913B3Eull; /* 000181913B39: call 0x18186ec60 */
    SET8L(c->rax, 0x1u);                                         /* 000181913B3E: mov al, 1 */
    dispatch(c, 0x181913231ull); return;                         /* 000181913B40: jmp 0x181913231 */
L_key_181913B45:
    SET64(c->rax, rd64((c->r14 + 0xF0ull)));                     /* 000181913B45: mov rax, qword ptr [r14 + 0xf0] */
    flags_sub(c, rd8((c->rax + 0x558ull)), 0x1u, 1);             /* 000181913B4C: cmp byte ptr [rax + 0x558], 1 */
    if (!c->zf) goto L_000181914323;                             /* 000181913B53: jne 0x181914323 */
    SET64(c->rdx, c->r14);                                       /* 000181913B59: mov rdx, r14 */
    SET64(c->rcx, (c->rsp + 0x30ull));                           /* 000181913B5C: lea rcx, [rsp + 0x30] */
    push64(c, 0x181913B66ull); dispatch(c, 0x18186F580ull); c->rip = 0x181913B66ull; /* 000181913B61: call 0x18186f580 */
    { XMM _s = c->xmm[1]; c->xmm[1].u64[0] ^= _s.u64[0]; c->xmm[1].u64[1] ^= _s.u64[1]; } /* 000181913B66: xorps xmm1, xmm1 */
    sse_compare(c, c->xmm[0].f64[0], c->xmm[1].f64[0]);          /* 000181913B69: comisd xmm0, xmm1 */
    if ((c->cf || c->zf)) goto L_000181913B8C;                   /* 000181913B6D: jbe 0x181913b8c */
    sse_compare(c, c->xmm[0].f64[0], rdsd(GVA(0x181EB8E58)));    /* 000181913B6F: comisd xmm0, xmmword ptr [rip + 0x5a52e1] */
    if (!c->cf) goto L_000181913B8C;                             /* 000181913B77: jae 0x181913b8c */
    SET64(c->rcx, rd64((c->r15 + 0x80ull)));                     /* 000181913B79: mov rcx, qword ptr [r15 + 0x80] */
    { XMM _s = c->xmm[1]; c->xmm[1].u64[0] ^= _s.u64[0]; c->xmm[1].u64[1] ^= _s.u64[1]; } /* 000181913B80: xorps xmm1, xmm1 */
    c->xmm[1].f32[0] = (float)(c->xmm[0].f64[0]);                /* 000181913B83: cvtsd2ss xmm1, xmm0 */
    push64(c, 0x181913B8Cull); dispatch(c, 0x1819AF3D0ull); c->rip = 0x181913B8Cull; /* 000181913B87: call 0x1819af3d0 */
L_000181913B8C:
    c->rip = 0x181913B8Cull;
    SET64(c->rcx, c->rsi);                                       /* 000181913B8C: mov rcx, rsi */
    push64(c, 0x181913B94ull); dispatch(c, 0x181911A70ull); c->rip = 0x181913B94ull; /* 000181913B8F: call 0x181911a70 */
    goto L_000181914323;                                         /* 000181913B94: jmp 0x181914323 */
L_key_181913B99:
    SET64(c->rax, rd64((c->r14 + 0xF0ull)));                     /* 000181913B99: mov rax, qword ptr [r14 + 0xf0] */
    flags_sub(c, rd8((c->rax + 0x558ull)), 0x1u, 1);             /* 000181913BA0: cmp byte ptr [rax + 0x558], 1 */
    if (!c->zf) goto L_000181914323;                             /* 000181913BA7: jne 0x181914323 */
    SET64(c->rbx, flags_logicz(c, c->rbx | 0xFFFFFFFFFFFFFFFFull, 8)); /* 000181913BAD: or rbx, 0xffffffffffffffff */
    wr8((c->rsp + 0x20ull), (uint8_t)(0x0u));                    /* 000181913BB1: mov byte ptr [rsp + 0x20], 0 */
    SET32(c->r9, R32(c->rbx));                                   /* 000181913BB6: mov r9d, ebx */
    SET64(c->rdx, (c->rbp + (int64_t)(-24)));                    /* 000181913BB9: lea rdx, [rbp - 0x18] */
    SET64(c->r8, c->r14);                                        /* 000181913BBD: mov r8, r14 */
    SET64(c->rcx, (c->rsp + 0x30ull));                           /* 000181913BC0: lea rcx, [rsp + 0x30] */
    push64(c, 0x181913BCAull); dispatch(c, 0x18186F0D0ull); c->rip = 0x181913BCAull; /* 000181913BC5: call 0x18186f0d0 */
    SET64(c->rdx, rd64((c->rbp + (int64_t)(-24))));              /* 000181913BCA: mov rdx, qword ptr [rbp - 0x18] */
    SET64(c->rcx, (c->rbp + (int64_t)(-32)));                    /* 000181913BCE: lea rcx, [rbp - 0x20] */
    SET64(c->rdx, rd64((c->rdx)));                               /* 000181913BD2: mov rdx, qword ptr [rdx] */
    push64(c, 0x181913BDAull); dispatch(c, 0x181843D50ull); c->rip = 0x181913BDAull; /* 000181913BD5: call 0x181843d50 */
    SET64(c->rdx, rd64((c->rbp + (int64_t)(-32))));              /* 000181913BDA: mov rdx, qword ptr [rbp - 0x20] */
    SET64(c->rdi, GVA(0x181C85EBC));                             /* 000181913BDE: lea rdi, [rip + 0x3722d7] */
    SET64(c->rdx, flags_logicz(c, c->rdx & 0xFFFFFFFFFFFFFFFCull, 8)); /* 000181913BE5: and rdx, 0xfffffffffffffffc */
    SET32(c->r12, flags_logicz(c, R32(c->r12) ^ R32(c->r12), 4)); /* 000181913BE9: xor r12d, r12d */
    SET32(c->rcx, R32(c->r12));                                  /* 000181913BEC: mov ecx, r12d */
    /* nop */                                                    /* 000181913BEF: nop  */
L_000181913BF0:
    c->rip = 0x181913BF0ull;
    SET32(c->rax, (rd8((c->rdx + c->rcx*1 + 0xCull))));          /* 000181913BF0: movzx eax, byte ptr [rdx + rcx + 0xc] */
    SET64(c->rcx, flags_incs(c, c->rcx, 8));                     /* 000181913BF5: inc rcx */
    flags_sub(c, R8L(c->rax), rd8((c->rdi + c->rcx*1 + (int64_t)(-1))), 1); /* 000181913BF8: cmp al, byte ptr [rdi + rcx - 1] */
    if (!c->zf) goto L_000181913C17;                             /* 000181913BFC: jne 0x181913c17 */
    flags_sub(c, c->rcx, 0x5ull, 8);                             /* 000181913BFE: cmp rcx, 5 */
    if (!c->zf) goto L_000181913BF0;                             /* 000181913C02: jne 0x181913bf0 */
    SET64(c->rax, rd64((c->r15 + 0x80ull)));                     /* 000181913C04: mov rax, qword ptr [r15 + 0x80] */
    wr8((c->rax + 0x1C4ull), (uint8_t)(flags_logicz(c, rd8((c->rax + 0x1C4ull)) & 0xF3u, 1))); /* 000181913C0B: and byte ptr [rax + 0x1c4], 0xf3 */
    goto L_000181913CC4;                                         /* 000181913C12: jmp 0x181913cc4 */
L_000181913C17:
    c->rip = 0x181913C17ull;
    SET64(c->rcx, c->r12);                                       /* 000181913C17: mov rcx, r12 */
    SET64(c->r8, GVA(0x181CAA7B0));                              /* 000181913C1A: lea r8, [rip + 0x396b8f] */
L_000181913C21:
    c->rip = 0x181913C21ull;
    SET32(c->rax, (rd8((c->rdx + c->rcx*1 + 0xCull))));          /* 000181913C21: movzx eax, byte ptr [rdx + rcx + 0xc] */
    SET64(c->rcx, flags_incs(c, c->rcx, 8));                     /* 000181913C26: inc rcx */
    flags_sub(c, R8L(c->rax), rd8((c->r8 + c->rcx*1 + (int64_t)(-1))), 1); /* 000181913C29: cmp al, byte ptr [r8 + rcx - 1] */
    if (!c->zf) goto L_000181913C4C;                             /* 000181913C2E: jne 0x181913c4c */
    flags_sub(c, c->rcx, 0x4ull, 8);                             /* 000181913C30: cmp rcx, 4 */
    if (!c->zf) goto L_000181913C21;                             /* 000181913C34: jne 0x181913c21 */
    SET64(c->rax, rd64((c->r15 + 0x80ull)));                     /* 000181913C36: mov rax, qword ptr [r15 + 0x80] */
    wr8((c->rax + 0x1C4ull), (uint8_t)(flags_logicz(c, rd8((c->rax + 0x1C4ull)) & 0xF7u, 1))); /* 000181913C3D: and byte ptr [rax + 0x1c4], 0xf7 */
    wr8((c->rax + 0x1C4ull), (uint8_t)(flags_logicz(c, rd8((c->rax + 0x1C4ull)) | R8L(c->rcx), 1))); /* 000181913C44: or byte ptr [rax + 0x1c4], cl */
    goto L_000181913CC4;                                         /* 000181913C4A: jmp 0x181913cc4 */
L_000181913C4C:
    c->rip = 0x181913C4Cull;
    SET64(c->rcx, c->r12);                                       /* 000181913C4C: mov rcx, r12 */
    SET64(c->r8, GVA(0x181CAB984));                              /* 000181913C4F: lea r8, [rip + 0x397d2e] */
    /* nop */                                                    /* 000181913C56: nop word ptr [rax + rax] */
L_000181913C60:
    c->rip = 0x181913C60ull;
    SET32(c->rax, (rd8((c->rdx + c->rcx*1 + 0xCull))));          /* 000181913C60: movzx eax, byte ptr [rdx + rcx + 0xc] */
    SET64(c->rcx, flags_incs(c, c->rcx, 8));                     /* 000181913C65: inc rcx */
    flags_sub(c, R8L(c->rax), rd8((c->r8 + c->rcx*1 + (int64_t)(-1))), 1); /* 000181913C68: cmp al, byte ptr [r8 + rcx - 1] */
    if (!c->zf) goto L_000181913C8C;                             /* 000181913C6D: jne 0x181913c8c */
    flags_sub(c, c->rcx, 0x7ull, 8);                             /* 000181913C6F: cmp rcx, 7 */
    if (!c->zf) goto L_000181913C60;                             /* 000181913C73: jne 0x181913c60 */
    SET64(c->rax, rd64((c->r15 + 0x80ull)));                     /* 000181913C75: mov rax, qword ptr [r15 + 0x80] */
    wr8((c->rax + 0x1C4ull), (uint8_t)(flags_logicz(c, rd8((c->rax + 0x1C4ull)) & 0xFBu, 1))); /* 000181913C7C: and byte ptr [rax + 0x1c4], 0xfb */
    wr8((c->rax + 0x1C4ull), (uint8_t)(flags_logicz(c, rd8((c->rax + 0x1C4ull)) | 0x8u, 1))); /* 000181913C83: or byte ptr [rax + 0x1c4], 8 */
    goto L_000181913CC4;                                         /* 000181913C8A: jmp 0x181913cc4 */
L_000181913C8C:
    c->rip = 0x181913C8Cull;
    SET64(c->rcx, GVA(0x181C8596C));                             /* 000181913C8C: lea rcx, [rip + 0x371cd9] */
    /* nop */                                                    /* 000181913C93: nop dword ptr [rax] */
    /* nop */                                                    /* 000181913C97: nop word ptr [rax + rax] */
L_000181913CA0:
    c->rip = 0x181913CA0ull;
    SET32(c->rax, (rd8((c->rdx + c->r12*1 + 0xCull))));          /* 000181913CA0: movzx eax, byte ptr [rdx + r12 + 0xc] */
    SET64(c->r12, flags_incs(c, c->r12, 8));                     /* 000181913CA6: inc r12 */
    flags_sub(c, R8L(c->rax), rd8((c->rcx + c->r12*1 + (int64_t)(-1))), 1); /* 000181913CA9: cmp al, byte ptr [rcx + r12 - 1] */
    if (!c->zf) goto L_000181913CCB;                             /* 000181913CAE: jne 0x181913ccb */
    flags_sub(c, c->r12, 0x7ull, 8);                             /* 000181913CB0: cmp r12, 7 */
    if (!c->zf) goto L_000181913CA0;                             /* 000181913CB4: jne 0x181913ca0 */
    SET64(c->rax, rd64((c->r15 + 0x80ull)));                     /* 000181913CB6: mov rax, qword ptr [r15 + 0x80] */
    wr8((c->rax + 0x1C4ull), (uint8_t)(flags_logicz(c, rd8((c->rax + 0x1C4ull)) | 0xCu, 1))); /* 000181913CBD: or byte ptr [rax + 0x1c4], 0xc */
L_000181913CC4:
    c->rip = 0x181913CC4ull;
    wr8((c->rax + 0x1C8ull), (uint8_t)(flags_logicz(c, rd8((c->rax + 0x1C8ull)) | 0x1u, 1))); /* 000181913CC4: or byte ptr [rax + 0x1c8], 1 */
L_000181913CCB:
    c->rip = 0x181913CCBull;
    SET64(c->rcx, c->rsi);                                       /* 000181913CCB: mov rcx, rsi */
    push64(c, 0x181913CD3ull); dispatch(c, 0x181911A70ull); c->rip = 0x181913CD3ull; /* 000181913CCE: call 0x181911a70 */
    SET64(c->rdx, rd64((c->rbp + (int64_t)(-32))));              /* 000181913CD3: mov rdx, qword ptr [rbp - 0x20] */
    SET64(c->rdx, flags_logicz(c, c->rdx & 0xFFFFFFFFFFFFFFFCull, 8)); /* 000181913CD7: and rdx, 0xfffffffffffffffc */
    { uint32_t _v = (uint32_t)(R32(c->rbx));                     /* 000181913CDB: lock xadd dword ptr [rdx + 8], ebx */
      uint32_t _old = atomic_xadd32((c->rdx + 0x8ull), _v);      /* 000181913CDB: lock xadd dword ptr [rdx + 8], ebx */
      SET32(c->rbx, _old);                                       /* 000181913CDB: lock xadd dword ptr [rdx + 8], ebx */
      flags_add(c, _old, _v, 4); }                               /* 000181913CDB: lock xadd dword ptr [rdx + 8], ebx */
    SET32(c->rax, (c->rbx + (int64_t)(-1)));                     /* 000181913CE0: lea eax, [rbx - 1] */
    flags_logicz(c, R32(c->rax) & R32(c->rax), 4);               /* 000181913CE3: test eax, eax */
    if (!c->zf) goto L_000181913CF4;                             /* 000181913CE5: jne 0x181913cf4 */
    SET64(c->rcx, rd64(GVA(0x182C25828)));                       /* 000181913CE7: mov rcx, qword ptr [rip + 0x1311b3a] */
    SET64(c->rax, rd64((c->rcx)));                               /* 000181913CEE: mov rax, qword ptr [rcx] */
    { uint64_t _ct = rd64((c->rax + 0x60ull)); push64(c, 0x181913CF4ull); dispatch(c, _ct); } c->rip = 0x181913CF4ull; /* 000181913CF1: call qword ptr [rax + 0x60] */
L_000181913CF4:
    c->rip = 0x181913CF4ull;
    SET64(c->rcx, rd64((c->rbp + (int64_t)(-24))));              /* 000181913CF4: mov rcx, qword ptr [rbp - 0x18] */
    wr32((c->rcx + 0x10ull), (uint32_t)(flags_add(c, rd32((c->rcx + 0x10ull)), 0xFFFFFFFFu, 4))); /* 000181913CF8: add dword ptr [rcx + 0x10], -1 */
    if (!c->zf) goto L_000181914143;                             /* 000181913CFC: jne 0x181914143 */
    push64(c, 0x181913D07ull); dispatch(c, 0x18186C650ull); c->rip = 0x181913D07ull; /* 000181913D02: call 0x18186c650 */
    SET64(c->rcx, (c->rsp + 0x30ull));                           /* 000181913D07: lea rcx, [rsp + 0x30] */
    push64(c, 0x181913D11ull); dispatch(c, 0x18186EC60ull); c->rip = 0x181913D11ull; /* 000181913D0C: call 0x18186ec60 */
    SET8L(c->rax, 0x1u);                                         /* 000181913D11: mov al, 1 */
    dispatch(c, 0x181913231ull); return;                         /* 000181913D13: jmp 0x181913231 */
L_key_181913D18:
    SET64(c->rax, rd64((c->r14 + 0xF0ull)));                     /* 000181913D18: mov rax, qword ptr [r14 + 0xf0] */
    flags_sub(c, rd8((c->rax + 0x558ull)), 0x1u, 1);             /* 000181913D1F: cmp byte ptr [rax + 0x558], 1 */
    if (!c->zf) goto L_000181914323;                             /* 000181913D26: jne 0x181914323 */
    SET64(c->rbx, flags_logicz(c, c->rbx | 0xFFFFFFFFFFFFFFFFull, 8)); /* 000181913D2C: or rbx, 0xffffffffffffffff */
    wr8((c->rsp + 0x20ull), (uint8_t)(0x0u));                    /* 000181913D30: mov byte ptr [rsp + 0x20], 0 */
    SET32(c->r9, R32(c->rbx));                                   /* 000181913D35: mov r9d, ebx */
    SET64(c->rdx, (c->rsp + 0x68ull));                           /* 000181913D38: lea rdx, [rsp + 0x68] */
    SET64(c->r8, c->r14);                                        /* 000181913D3D: mov r8, r14 */
    SET64(c->rcx, (c->rsp + 0x30ull));                           /* 000181913D40: lea rcx, [rsp + 0x30] */
    push64(c, 0x181913D4Aull); dispatch(c, 0x18186F0D0ull); c->rip = 0x181913D4Aull; /* 000181913D45: call 0x18186f0d0 */
    SET64(c->rdx, rd64((c->rsp + 0x68ull)));                     /* 000181913D4A: mov rdx, qword ptr [rsp + 0x68] */
    SET64(c->rcx, (c->rbp + (int64_t)(-16)));                    /* 000181913D4F: lea rcx, [rbp - 0x10] */
    SET64(c->rdx, rd64((c->rdx)));                               /* 000181913D53: mov rdx, qword ptr [rdx] */
    push64(c, 0x181913D5Bull); dispatch(c, 0x181843D50ull); c->rip = 0x181913D5Bull; /* 000181913D56: call 0x181843d50 */
    SET64(c->rdx, rd64((c->rbp + (int64_t)(-16))));              /* 000181913D5B: mov rdx, qword ptr [rbp - 0x10] */
    SET64(c->rdi, GVA(0x181C85EBC));                             /* 000181913D5F: lea rdi, [rip + 0x372156] */
    SET64(c->rdx, flags_logicz(c, c->rdx & 0xFFFFFFFFFFFFFFFCull, 8)); /* 000181913D66: and rdx, 0xfffffffffffffffc */
    SET32(c->r12, flags_logicz(c, R32(c->r12) ^ R32(c->r12), 4)); /* 000181913D6A: xor r12d, r12d */
    SET32(c->rcx, R32(c->r12));                                  /* 000181913D6D: mov ecx, r12d */
L_000181913D70:
    c->rip = 0x181913D70ull;
    SET32(c->rax, (rd8((c->rdx + c->rcx*1 + 0xCull))));          /* 000181913D70: movzx eax, byte ptr [rdx + rcx + 0xc] */
    SET64(c->rcx, flags_incs(c, c->rcx, 8));                     /* 000181913D75: inc rcx */
    flags_sub(c, R8L(c->rax), rd8((c->rdi + c->rcx*1 + (int64_t)(-1))), 1); /* 000181913D78: cmp al, byte ptr [rdi + rcx - 1] */
    if (!c->zf) goto L_000181913D94;                             /* 000181913D7C: jne 0x181913d94 */
    flags_sub(c, c->rcx, 0x5ull, 8);                             /* 000181913D7E: cmp rcx, 5 */
    if (!c->zf) goto L_000181913D70;                             /* 000181913D82: jne 0x181913d70 */
    SET64(c->rax, rd64((c->r15 + 0x80ull)));                     /* 000181913D84: mov rax, qword ptr [r15 + 0x80] */
    wr8((c->rax + 0x1C4ull), (uint8_t)(flags_logicz(c, rd8((c->rax + 0x1C4ull)) & 0xCFu, 1))); /* 000181913D8B: and byte ptr [rax + 0x1c4], 0xcf */
    goto L_000181913E0B;                                         /* 000181913D92: jmp 0x181913e0b */
L_000181913D94:
    c->rip = 0x181913D94ull;
    SET64(c->rcx, c->r12);                                       /* 000181913D94: mov rcx, r12 */
    SET64(c->r8, GVA(0x181EB8980));                              /* 000181913D97: lea r8, [rip + 0x5a4be2] */
    /* nop */                                                    /* 000181913D9E: nop  */
L_000181913DA0:
    c->rip = 0x181913DA0ull;
    SET32(c->rax, (rd8((c->rdx + c->rcx*1 + 0xCull))));          /* 000181913DA0: movzx eax, byte ptr [rdx + rcx + 0xc] */
    SET64(c->rcx, flags_incs(c, c->rcx, 8));                     /* 000181913DA5: inc rcx */
    flags_sub(c, R8L(c->rax), rd8((c->r8 + c->rcx*1 + (int64_t)(-1))), 1); /* 000181913DA8: cmp al, byte ptr [r8 + rcx - 1] */
    if (!c->zf) goto L_000181913DCC;                             /* 000181913DAD: jne 0x181913dcc */
    flags_sub(c, c->rcx, 0x7ull, 8);                             /* 000181913DAF: cmp rcx, 7 */
    if (!c->zf) goto L_000181913DA0;                             /* 000181913DB3: jne 0x181913da0 */
    SET64(c->rax, rd64((c->r15 + 0x80ull)));                     /* 000181913DB5: mov rax, qword ptr [r15 + 0x80] */
    wr8((c->rax + 0x1C4ull), (uint8_t)(flags_logicz(c, rd8((c->rax + 0x1C4ull)) & 0xDFu, 1))); /* 000181913DBC: and byte ptr [rax + 0x1c4], 0xdf */
    wr8((c->rax + 0x1C4ull), (uint8_t)(flags_logicz(c, rd8((c->rax + 0x1C4ull)) | 0x10u, 1))); /* 000181913DC3: or byte ptr [rax + 0x1c4], 0x10 */
    goto L_000181913E0B;                                         /* 000181913DCA: jmp 0x181913e0b */
L_000181913DCC:
    c->rip = 0x181913DCCull;
    SET64(c->rcx, GVA(0x181EB8988));                             /* 000181913DCC: lea rcx, [rip + 0x5a4bb5] */
    /* nop */                                                    /* 000181913DD3: nop dword ptr [rax] */
    /* nop */                                                    /* 000181913DD7: nop word ptr [rax + rax] */
L_000181913DE0:
    c->rip = 0x181913DE0ull;
    SET32(c->rax, (rd8((c->rdx + c->r12*1 + 0xCull))));          /* 000181913DE0: movzx eax, byte ptr [rdx + r12 + 0xc] */
    SET64(c->r12, flags_incs(c, c->r12, 8));                     /* 000181913DE6: inc r12 */
    flags_sub(c, R8L(c->rax), rd8((c->rcx + c->r12*1 + (int64_t)(-1))), 1); /* 000181913DE9: cmp al, byte ptr [rcx + r12 - 1] */
    if (!c->zf) goto L_000181913E12;                             /* 000181913DEE: jne 0x181913e12 */
    flags_sub(c, c->r12, 0x4ull, 8);                             /* 000181913DF0: cmp r12, 4 */
    if (!c->zf) goto L_000181913DE0;                             /* 000181913DF4: jne 0x181913de0 */
    SET64(c->rax, rd64((c->r15 + 0x80ull)));                     /* 000181913DF6: mov rax, qword ptr [r15 + 0x80] */
    wr8((c->rax + 0x1C4ull), (uint8_t)(flags_logicz(c, rd8((c->rax + 0x1C4ull)) & 0xEFu, 1))); /* 000181913DFD: and byte ptr [rax + 0x1c4], 0xef */
    wr8((c->rax + 0x1C4ull), (uint8_t)(flags_logicz(c, rd8((c->rax + 0x1C4ull)) | 0x20u, 1))); /* 000181913E04: or byte ptr [rax + 0x1c4], 0x20 */
L_000181913E0B:
    c->rip = 0x181913E0Bull;
    wr8((c->rax + 0x1C8ull), (uint8_t)(flags_logicz(c, rd8((c->rax + 0x1C8ull)) | 0x1u, 1))); /* 000181913E0B: or byte ptr [rax + 0x1c8], 1 */
L_000181913E12:
    c->rip = 0x181913E12ull;
    SET64(c->rcx, c->rsi);                                       /* 000181913E12: mov rcx, rsi */
    push64(c, 0x181913E1Aull); dispatch(c, 0x181911A70ull); c->rip = 0x181913E1Aull; /* 000181913E15: call 0x181911a70 */
    SET64(c->rdx, rd64((c->rbp + (int64_t)(-16))));              /* 000181913E1A: mov rdx, qword ptr [rbp - 0x10] */
    SET64(c->rdx, flags_logicz(c, c->rdx & 0xFFFFFFFFFFFFFFFCull, 8)); /* 000181913E1E: and rdx, 0xfffffffffffffffc */
    { uint32_t _v = (uint32_t)(R32(c->rbx));                     /* 000181913E22: lock xadd dword ptr [rdx + 8], ebx */
      uint32_t _old = atomic_xadd32((c->rdx + 0x8ull), _v);      /* 000181913E22: lock xadd dword ptr [rdx + 8], ebx */
      SET32(c->rbx, _old);                                       /* 000181913E22: lock xadd dword ptr [rdx + 8], ebx */
      flags_add(c, _old, _v, 4); }                               /* 000181913E22: lock xadd dword ptr [rdx + 8], ebx */
    SET32(c->rax, (c->rbx + (int64_t)(-1)));                     /* 000181913E27: lea eax, [rbx - 1] */
    flags_logicz(c, R32(c->rax) & R32(c->rax), 4);               /* 000181913E2A: test eax, eax */
    if (!c->zf) goto L_000181913E3B;                             /* 000181913E2C: jne 0x181913e3b */
    SET64(c->rcx, rd64(GVA(0x182C25828)));                       /* 000181913E2E: mov rcx, qword ptr [rip + 0x13119f3] */
    SET64(c->rax, rd64((c->rcx)));                               /* 000181913E35: mov rax, qword ptr [rcx] */
    { uint64_t _ct = rd64((c->rax + 0x60ull)); push64(c, 0x181913E3Bull); dispatch(c, _ct); } c->rip = 0x181913E3Bull; /* 000181913E38: call qword ptr [rax + 0x60] */
L_000181913E3B:
    c->rip = 0x181913E3Bull;
    SET64(c->rcx, rd64((c->rsp + 0x68ull)));                     /* 000181913E3B: mov rcx, qword ptr [rsp + 0x68] */
    wr32((c->rcx + 0x10ull), (uint32_t)(flags_add(c, rd32((c->rcx + 0x10ull)), 0xFFFFFFFFu, 4))); /* 000181913E40: add dword ptr [rcx + 0x10], -1 */
    if (!c->zf) goto L_000181914143;                             /* 000181913E44: jne 0x181914143 */
    push64(c, 0x181913E4Full); dispatch(c, 0x18186C650ull); c->rip = 0x181913E4Full; /* 000181913E4A: call 0x18186c650 */
    SET64(c->rcx, (c->rsp + 0x30ull));                           /* 000181913E4F: lea rcx, [rsp + 0x30] */
    push64(c, 0x181913E59ull); dispatch(c, 0x18186EC60ull); c->rip = 0x181913E59ull; /* 000181913E54: call 0x18186ec60 */
    SET8L(c->rax, 0x1u);                                         /* 000181913E59: mov al, 1 */
    dispatch(c, 0x181913231ull); return;                         /* 000181913E5B: jmp 0x181913231 */
L_key_181913E60:
    SET64(c->rax, rd64((c->r14 + 0xF0ull)));                     /* 000181913E60: mov rax, qword ptr [r14 + 0xf0] */
    flags_sub(c, rd8((c->rax + 0x558ull)), 0x1u, 1);             /* 000181913E67: cmp byte ptr [rax + 0x558], 1 */
    if (!c->zf) goto L_000181914323;                             /* 000181913E6E: jne 0x181914323 */
    SET64(c->rax, rd64((c->rsi)));                               /* 000181913E74: mov rax, qword ptr [rsi] */
    SET64(c->rcx, c->rsi);                                       /* 000181913E77: mov rcx, rsi */
    { uint64_t _ct = rd64((c->rax + 0xE0ull)); push64(c, 0x181913E80ull); dispatch(c, _ct); } c->rip = 0x181913E80ull; /* 000181913E7A: call qword ptr [rax + 0xe0] */
    SET64(c->rdx, c->rax);                                       /* 000181913E80: mov rdx, rax */
    SET64(c->rcx, (c->rsp + 0x30ull));                           /* 000181913E83: lea rcx, [rsp + 0x30] */
    push64(c, 0x181913E8Dull); dispatch(c, 0x18186FAC0ull); c->rip = 0x181913E8Dull; /* 000181913E88: call 0x18186fac0 */
    flags_logicz(c, R8L(c->rax) & R8L(c->rax), 1);               /* 000181913E8D: test al, al */
    if (c->zf) goto L_000181913E9F;                              /* 000181913E8F: je 0x181913e9f */
    SET32(c->rax, 0x100u);                                       /* 000181913E91: mov eax, 0x100 */
    wr16((c->rsi + 0x160ull), (uint16_t)(flags_logicz(c, rd16((c->rsi + 0x160ull)) | R16(c->rax), 2))); /* 000181913E96: or word ptr [rsi + 0x160], ax */
    goto L_000181913EAB;                                         /* 000181913E9D: jmp 0x181913eab */
L_000181913E9F:
    c->rip = 0x181913E9Full;
    SET32(c->rax, 0xFEFFu);                                      /* 000181913E9F: mov eax, 0xfeff */
    wr16((c->rsi + 0x160ull), (uint16_t)(flags_logicz(c, rd16((c->rsi + 0x160ull)) & R16(c->rax), 2))); /* 000181913EA4: and word ptr [rsi + 0x160], ax */
L_000181913EAB:
    c->rip = 0x181913EABull;
    SET64(c->rax, rd64((c->r15 + 0x80ull)));                     /* 000181913EAB: mov rax, qword ptr [r15 + 0x80] */
    SET64(c->rcx, rd64((c->rax + 0x180ull)));                    /* 000181913EB2: mov rcx, qword ptr [rax + 0x180] */
    flags_logicz(c, c->rcx & c->rcx, 8);                         /* 000181913EB9: test rcx, rcx */
    if (c->zf) goto L_000181914143;                              /* 000181913EBC: je 0x181914143 */
    flags_logicz(c, rd8((c->r15 + 0xC9ull)) & 0x1u, 1);          /* 000181913EC2: test byte ptr [r15 + 0xc9], 1 */
    if (c->zf) goto L_000181913EE5;                              /* 000181913ECA: je 0x181913ee5 */
    wr16((c->rcx + 0x88ull), (uint16_t)(flags_logicz(c, rd16((c->rcx + 0x88ull)) | 0x4u, 2))); /* 000181913ECC: or word ptr [rcx + 0x88], 4 */
    SET64(c->rcx, (c->rsp + 0x30ull));                           /* 000181913ED4: lea rcx, [rsp + 0x30] */
    push64(c, 0x181913EDEull); dispatch(c, 0x18186EC60ull); c->rip = 0x181913EDEull; /* 000181913ED9: call 0x18186ec60 */
    SET8L(c->rax, 0x1u);                                         /* 000181913EDE: mov al, 1 */
    dispatch(c, 0x181913231ull); return;                         /* 000181913EE0: jmp 0x181913231 */
L_000181913EE5:
    c->rip = 0x181913EE5ull;
    SET32(c->rax, 0xFFFBu);                                      /* 000181913EE5: mov eax, 0xfffb */
    wr16((c->rcx + 0x88ull), (uint16_t)(flags_logicz(c, rd16((c->rcx + 0x88ull)) & R16(c->rax), 2))); /* 000181913EEA: and word ptr [rcx + 0x88], ax */
    SET64(c->rcx, (c->rsp + 0x30ull));                           /* 000181913EF1: lea rcx, [rsp + 0x30] */
    push64(c, 0x181913EFBull); dispatch(c, 0x18186EC60ull); c->rip = 0x181913EFBull; /* 000181913EF6: call 0x18186ec60 */
    SET8L(c->rax, 0x1u);                                         /* 000181913EFB: mov al, 1 */
    dispatch(c, 0x181913231ull); return;                         /* 000181913EFD: jmp 0x181913231 */
L_key_181913F02:
    SET64(c->rax, rd64((c->r14 + 0xF0ull)));                     /* 000181913F02: mov rax, qword ptr [r14 + 0xf0] */
    flags_sub(c, rd8((c->rax + 0x558ull)), 0x1u, 1);             /* 000181913F09: cmp byte ptr [rax + 0x558], 1 */
    if (!c->zf) goto L_000181914323;                             /* 000181913F10: jne 0x181914323 */
    SET64(c->rax, rd64((c->rsi)));                               /* 000181913F16: mov rax, qword ptr [rsi] */
    SET64(c->rcx, c->rsi);                                       /* 000181913F19: mov rcx, rsi */
    { uint64_t _ct = rd64((c->rax + 0xE0ull)); push64(c, 0x181913F22ull); dispatch(c, _ct); } c->rip = 0x181913F22ull; /* 000181913F1C: call qword ptr [rax + 0xe0] */
    SET64(c->rdx, c->rax);                                       /* 000181913F22: mov rdx, rax */
    SET64(c->rcx, (c->rsp + 0x30ull));                           /* 000181913F25: lea rcx, [rsp + 0x30] */
    push64(c, 0x181913F2Full); dispatch(c, 0x18186FAC0ull); c->rip = 0x181913F2Full; /* 000181913F2A: call 0x18186fac0 */
    flags_logicz(c, R8L(c->rax) & R8L(c->rax), 1);               /* 000181913F2F: test al, al */
    if (c->zf) goto L_000181913F50;                              /* 000181913F31: je 0x181913f50 */
    SET32(c->rax, 0x200u);                                       /* 000181913F33: mov eax, 0x200 */
    SET64(c->rcx, (c->rsp + 0x30ull));                           /* 000181913F38: lea rcx, [rsp + 0x30] */
    wr16((c->rsi + 0x160ull), (uint16_t)(flags_logicz(c, rd16((c->rsi + 0x160ull)) | R16(c->rax), 2))); /* 000181913F3D: or word ptr [rsi + 0x160], ax */
    push64(c, 0x181913F49ull); dispatch(c, 0x18186EC60ull); c->rip = 0x181913F49ull; /* 000181913F44: call 0x18186ec60 */
    SET8L(c->rax, 0x1u);                                         /* 000181913F49: mov al, 1 */
    dispatch(c, 0x181913231ull); return;                         /* 000181913F4B: jmp 0x181913231 */
L_000181913F50:
    c->rip = 0x181913F50ull;
    SET32(c->rax, 0xFDFFu);                                      /* 000181913F50: mov eax, 0xfdff */
    goto L_00018191413C;                                         /* 000181913F55: jmp 0x18191413c */
L_key_181913F5A:
    SET64(c->rax, rd64((c->r14 + 0xF0ull)));                     /* 000181913F5A: mov rax, qword ptr [r14 + 0xf0] */
    flags_sub(c, rd8((c->rax + 0x558ull)), 0x1u, 1);             /* 000181913F61: cmp byte ptr [rax + 0x558], 1 */
    if (!c->zf) goto L_000181914323;                             /* 000181913F68: jne 0x181914323 */
    SET64(c->rax, rd64((c->r15 + 0x80ull)));                     /* 000181913F6E: mov rax, qword ptr [r15 + 0x80] */
    SET64(c->rbx, rd64((c->rax + 0x180ull)));                    /* 000181913F75: mov rbx, qword ptr [rax + 0x180] */
    flags_logicz(c, c->rbx & c->rbx, 8);                         /* 000181913F7C: test rbx, rbx */
    if (c->zf) goto L_000181914323;                              /* 000181913F7F: je 0x181914323 */
    SET64(c->rdx, c->r14);                                       /* 000181913F85: mov rdx, r14 */
    SET64(c->rcx, (c->rsp + 0x30ull));                           /* 000181913F88: lea rcx, [rsp + 0x30] */
    push64(c, 0x181913F92ull); dispatch(c, 0x18186F9C0ull); c->rip = 0x181913F92ull; /* 000181913F8D: call 0x18186f9c0 */
    SET64(c->rcx, c->rbx);                                       /* 000181913F92: mov rcx, rbx */
    wr32((c->rbx + 0x7Cull), (uint32_t)(R32(c->rax)));           /* 000181913F95: mov dword ptr [rbx + 0x7c], eax */
    push64(c, 0x181913F9Dull); dispatch(c, 0x1819B5E70ull); c->rip = 0x181913F9Dull; /* 000181913F98: call 0x1819b5e70 */
    SET64(c->rcx, (c->rsp + 0x30ull));                           /* 000181913F9D: lea rcx, [rsp + 0x30] */
    push64(c, 0x181913FA7ull); dispatch(c, 0x18186EC60ull); c->rip = 0x181913FA7ull; /* 000181913FA2: call 0x18186ec60 */
    SET8L(c->rax, 0x1u);                                         /* 000181913FA7: mov al, 1 */
    dispatch(c, 0x181913231ull); return;                         /* 000181913FA9: jmp 0x181913231 */
L_key_181913FAE:
    SET64(c->rax, rd64((c->r14 + 0xF0ull)));                     /* 000181913FAE: mov rax, qword ptr [r14 + 0xf0] */
    flags_sub(c, rd8((c->rax + 0x558ull)), 0x1u, 1);             /* 000181913FB5: cmp byte ptr [rax + 0x558], 1 */
    if (!c->zf) goto L_000181914323;                             /* 000181913FBC: jne 0x181914323 */
    SET64(c->rax, rd64((c->r15 + 0x80ull)));                     /* 000181913FC2: mov rax, qword ptr [r15 + 0x80] */
    SET64(c->rbx, rd64((c->rax + 0x180ull)));                    /* 000181913FC9: mov rbx, qword ptr [rax + 0x180] */
    flags_logicz(c, c->rbx & c->rbx, 8);                         /* 000181913FD0: test rbx, rbx */
    if (c->zf) goto L_000181914323;                              /* 000181913FD3: je 0x181914323 */
    SET64(c->rdx, c->r14);                                       /* 000181913FD9: mov rdx, r14 */
    SET64(c->rcx, (c->rsp + 0x30ull));                           /* 000181913FDC: lea rcx, [rsp + 0x30] */
    push64(c, 0x181913FE6ull); dispatch(c, 0x18186F9C0ull); c->rip = 0x181913FE6ull; /* 000181913FE1: call 0x18186f9c0 */
    SET64(c->rcx, c->rbx);                                       /* 000181913FE6: mov rcx, rbx */
    wr32((c->rbx + 0x78ull), (uint32_t)(R32(c->rax)));           /* 000181913FE9: mov dword ptr [rbx + 0x78], eax */
    push64(c, 0x181913FF1ull); dispatch(c, 0x1819B5E70ull); c->rip = 0x181913FF1ull; /* 000181913FEC: call 0x1819b5e70 */
    SET64(c->rcx, (c->rsp + 0x30ull));                           /* 000181913FF1: lea rcx, [rsp + 0x30] */
    push64(c, 0x181913FFBull); dispatch(c, 0x18186EC60ull); c->rip = 0x181913FFBull; /* 000181913FF6: call 0x18186ec60 */
    SET8L(c->rax, 0x1u);                                         /* 000181913FFB: mov al, 1 */
    dispatch(c, 0x181913231ull); return;                         /* 000181913FFD: jmp 0x181913231 */
L_key_181914002:
    SET64(c->rax, rd64((c->r14 + 0xF0ull)));                     /* 000181914002: mov rax, qword ptr [r14 + 0xf0] */
    flags_sub(c, rd8((c->rax + 0x558ull)), 0x1u, 1);             /* 000181914009: cmp byte ptr [rax + 0x558], 1 */
    if (!c->zf) goto L_000181914323;                             /* 000181914010: jne 0x181914323 */
    SET64(c->rax, rd64((c->r15 + 0x80ull)));                     /* 000181914016: mov rax, qword ptr [r15 + 0x80] */
    SET64(c->rbx, rd64((c->rax + 0x180ull)));                    /* 00018191401D: mov rbx, qword ptr [rax + 0x180] */
    flags_logicz(c, c->rbx & c->rbx, 8);                         /* 000181914024: test rbx, rbx */
    if (c->zf) goto L_000181914323;                              /* 000181914027: je 0x181914323 */
    SET64(c->rdx, c->r14);                                       /* 00018191402D: mov rdx, r14 */
    SET64(c->rcx, (c->rsp + 0x30ull));                           /* 000181914030: lea rcx, [rsp + 0x30] */
    push64(c, 0x18191403Aull); dispatch(c, 0x18186F9C0ull); c->rip = 0x18191403Aull; /* 000181914035: call 0x18186f9c0 */
    SET64(c->rcx, c->rbx);                                       /* 00018191403A: mov rcx, rbx */
    wr32((c->rbx + 0x84ull), (uint32_t)(R32(c->rax)));           /* 00018191403D: mov dword ptr [rbx + 0x84], eax */
    push64(c, 0x181914048ull); dispatch(c, 0x1819B5E70ull); c->rip = 0x181914048ull; /* 000181914043: call 0x1819b5e70 */
    SET64(c->rcx, (c->rsp + 0x30ull));                           /* 000181914048: lea rcx, [rsp + 0x30] */
    push64(c, 0x181914052ull); dispatch(c, 0x18186EC60ull); c->rip = 0x181914052ull; /* 00018191404D: call 0x18186ec60 */
    SET8L(c->rax, 0x1u);                                         /* 000181914052: mov al, 1 */
    dispatch(c, 0x181913231ull); return;                         /* 000181914054: jmp 0x181913231 */
L_key_181914059:
    SET64(c->rax, rd64((c->r14 + 0xF0ull)));                     /* 000181914059: mov rax, qword ptr [r14 + 0xf0] */
    flags_sub(c, rd8((c->rax + 0x558ull)), 0x1u, 1);             /* 000181914060: cmp byte ptr [rax + 0x558], 1 */
    if (!c->zf) goto L_000181914323;                             /* 000181914067: jne 0x181914323 */
    SET64(c->rax, rd64((c->r15 + 0x80ull)));                     /* 00018191406D: mov rax, qword ptr [r15 + 0x80] */
    SET64(c->rbx, rd64((c->rax + 0x180ull)));                    /* 000181914074: mov rbx, qword ptr [rax + 0x180] */
    flags_logicz(c, c->rbx & c->rbx, 8);                         /* 00018191407B: test rbx, rbx */
    if (c->zf) goto L_000181914323;                              /* 00018191407E: je 0x181914323 */
    SET64(c->rdx, c->r14);                                       /* 000181914084: mov rdx, r14 */
    SET64(c->rcx, (c->rsp + 0x30ull));                           /* 000181914087: lea rcx, [rsp + 0x30] */
    push64(c, 0x181914091ull); dispatch(c, 0x18186F9C0ull); c->rip = 0x181914091ull; /* 00018191408C: call 0x18186f9c0 */
    SET64(c->rcx, c->rbx);                                       /* 000181914091: mov rcx, rbx */
    wr32((c->rbx + 0x80ull), (uint32_t)(R32(c->rax)));           /* 000181914094: mov dword ptr [rbx + 0x80], eax */
    push64(c, 0x18191409Full); dispatch(c, 0x1819B5E70ull); c->rip = 0x18191409Full; /* 00018191409A: call 0x1819b5e70 */
    SET64(c->rcx, (c->rsp + 0x30ull));                           /* 00018191409F: lea rcx, [rsp + 0x30] */
    push64(c, 0x1819140A9ull); dispatch(c, 0x18186EC60ull); c->rip = 0x1819140A9ull; /* 0001819140A4: call 0x18186ec60 */
    SET8L(c->rax, 0x1u);                                         /* 0001819140A9: mov al, 1 */
    dispatch(c, 0x181913231ull); return;                         /* 0001819140AB: jmp 0x181913231 */
L_key_1819140B0:
    SET64(c->rax, rd64((c->r14 + 0xF0ull)));                     /* 0001819140B0: mov rax, qword ptr [r14 + 0xf0] */
    flags_sub(c, rd8((c->rax + 0x558ull)), 0x1u, 1);             /* 0001819140B7: cmp byte ptr [rax + 0x558], 1 */
    if (!c->zf) goto L_000181914323;                             /* 0001819140BE: jne 0x181914323 */
    SET64(c->rdx, c->r14);                                       /* 0001819140C4: mov rdx, r14 */
    SET64(c->rcx, (c->rsp + 0x30ull));                           /* 0001819140C7: lea rcx, [rsp + 0x30] */
    push64(c, 0x1819140D1ull); dispatch(c, 0x18186FAC0ull); c->rip = 0x1819140D1ull; /* 0001819140CC: call 0x18186fac0 */
    flags_logicz(c, R8L(c->rax) & R8L(c->rax), 1);               /* 0001819140D1: test al, al */
    if (c->zf) goto L_0001819140F2;                              /* 0001819140D3: je 0x1819140f2 */
    SET32(c->rcx, 0x400u);                                       /* 0001819140D5: mov ecx, 0x400 */
    wr16((c->rsi + 0x160ull), (uint16_t)(flags_logicz(c, rd16((c->rsi + 0x160ull)) | R16(c->rcx), 2))); /* 0001819140DA: or word ptr [rsi + 0x160], cx */
    SET64(c->rcx, (c->rsp + 0x30ull));                           /* 0001819140E1: lea rcx, [rsp + 0x30] */
    push64(c, 0x1819140EBull); dispatch(c, 0x18186EC60ull); c->rip = 0x1819140EBull; /* 0001819140E6: call 0x18186ec60 */
    SET8L(c->rax, 0x1u);                                         /* 0001819140EB: mov al, 1 */
    dispatch(c, 0x181913231ull); return;                         /* 0001819140ED: jmp 0x181913231 */
L_0001819140F2:
    c->rip = 0x1819140F2ull;
    SET32(c->rax, 0xFBFFu);                                      /* 0001819140F2: mov eax, 0xfbff */
    goto L_00018191413C;                                         /* 0001819140F7: jmp 0x18191413c */
L_key_1819140F9:
    SET64(c->rax, rd64((c->r14 + 0xF0ull)));                     /* 0001819140F9: mov rax, qword ptr [r14 + 0xf0] */
    flags_sub(c, rd8((c->rax + 0x558ull)), 0x1u, 1);             /* 000181914100: cmp byte ptr [rax + 0x558], 1 */
    if (!c->zf) goto L_000181914154;                             /* 000181914107: jne 0x181914154 */
    SET64(c->rdx, c->r14);                                       /* 000181914109: mov rdx, r14 */
    SET64(c->rcx, (c->rsp + 0x30ull));                           /* 00018191410C: lea rcx, [rsp + 0x30] */
    push64(c, 0x181914116ull); dispatch(c, 0x18186FAC0ull); c->rip = 0x181914116ull; /* 000181914111: call 0x18186fac0 */
    flags_logicz(c, R8L(c->rax) & R8L(c->rax), 1);               /* 000181914116: test al, al */
    if (c->zf) goto L_000181914137;                              /* 000181914118: je 0x181914137 */
    SET32(c->rax, 0x800u);                                       /* 00018191411A: mov eax, 0x800 */
    SET64(c->rcx, (c->rsp + 0x30ull));                           /* 00018191411F: lea rcx, [rsp + 0x30] */
    wr16((c->rsi + 0x160ull), (uint16_t)(flags_logicz(c, rd16((c->rsi + 0x160ull)) | R16(c->rax), 2))); /* 000181914124: or word ptr [rsi + 0x160], ax */
    push64(c, 0x181914130ull); dispatch(c, 0x18186EC60ull); c->rip = 0x181914130ull; /* 00018191412B: call 0x18186ec60 */
    SET8L(c->rax, 0x1u);                                         /* 000181914130: mov al, 1 */
    dispatch(c, 0x181913231ull); return;                         /* 000181914132: jmp 0x181913231 */
L_000181914137:
    c->rip = 0x181914137ull;
    SET32(c->rax, 0xF7FFu);                                      /* 000181914137: mov eax, 0xf7ff */
L_00018191413C:
    c->rip = 0x18191413Cull;
    wr16((c->rsi + 0x160ull), (uint16_t)(flags_logicz(c, rd16((c->rsi + 0x160ull)) & R16(c->rax), 2))); /* 00018191413C: and word ptr [rsi + 0x160], ax */
L_000181914143:
    c->rip = 0x181914143ull;
    SET64(c->rcx, (c->rsp + 0x30ull));                           /* 000181914143: lea rcx, [rsp + 0x30] */
    push64(c, 0x18191414Dull); dispatch(c, 0x18186EC60ull); c->rip = 0x18191414Dull; /* 000181914148: call 0x18186ec60 */
    SET8L(c->rax, 0x1u);                                         /* 00018191414D: mov al, 1 */
    dispatch(c, 0x181913231ull); return;                         /* 00018191414F: jmp 0x181913231 */
L_000181914154:
    c->rip = 0x181914154ull;
    SET64(c->rdx, c->r14);                                       /* 000181914154: mov rdx, r14 */
    SET64(c->rcx, (c->rsp + 0x30ull));                           /* 000181914157: lea rcx, [rsp + 0x30] */
    push64(c, 0x181914161ull); dispatch(c, 0x18186FC10ull); c->rip = 0x181914161ull; /* 00018191415C: call 0x18186fc10 */
    SET64(c->r15, c->rax);                                       /* 000181914161: mov r15, rax */
    flags_logicz(c, c->rax & c->rax, 8);                         /* 000181914164: test rax, rax */
    if (c->zf) goto L_000181914298;                              /* 000181914167: je 0x181914298 */
    SET64(c->rcx, rd64((c->r14 + 0xF0ull)));                     /* 00018191416D: mov rcx, qword ptr [r14 + 0xf0] */
    SET32(c->rdx, 0x2u);                                         /* 000181914174: mov edx, 2 */
    push64(c, 0x18191417Eull); dispatch(c, 0x181884FE0ull); c->rip = 0x18191417Eull; /* 000181914179: call 0x181884fe0 */
    SET64(c->r10, rd64((c->r15 + 0x20ull)));                     /* 00018191417E: mov r10, qword ptr [r15 + 0x20] */
    SET64(c->rcx, (c->r15 + 0x20ull));                           /* 000181914182: lea rcx, [r15 + 0x20] */
    SET8L(c->r9, 0x1u);                                          /* 000181914186: mov r9b, 1 */
    SET64(c->r8, c->rax);                                        /* 000181914189: mov r8, rax */
    SET64(c->rdx, c->r14);                                       /* 00018191418C: mov rdx, r14 */
    { uint64_t _ct = rd64((c->r10 + 0x90ull)); push64(c, 0x181914196ull); dispatch(c, _ct); } c->rip = 0x181914196ull; /* 00018191418F: call qword ptr [r10 + 0x90] */
    flags_logicz(c, R8L(c->rax) & R8L(c->rax), 1);               /* 000181914196: test al, al */
    if (c->zf) goto L_000181914298;                              /* 000181914198: je 0x181914298 */
    SET32(c->r13, 0x1u);                                         /* 00018191419E: mov r13d, 1 */
    wr32((c->rbp + (int64_t)(-112)), (uint32_t)(0x80100000u));   /* 0001819141A4: mov dword ptr [rbp - 0x70], 0x80100000 */
    SET32(c->r12, flags_logicz(c, R32(c->r12) ^ R32(c->r12), 4)); /* 0001819141AB: xor r12d, r12d */
    wr32((c->rbp + (int64_t)(-108)), (uint32_t)(0xFF104040u));   /* 0001819141AE: mov dword ptr [rbp - 0x6c], 0xff104040 */
    SET64(c->rax, GVA(0x181D96678));                             /* 0001819141B5: lea rax, [rip + 0x4824bc] */
    wr32((c->rbp + (int64_t)(-102)), (uint32_t)(0x5001C2u));     /* 0001819141BC: mov dword ptr [rbp - 0x66], 0x5001c2 */
    wr64((c->rbp + (int64_t)(-128)), (uint64_t)(c->rax));        /* 0001819141C3: mov qword ptr [rbp - 0x80], rax */
    SET64(c->rax, GVA(0x181EB7F90));                             /* 0001819141C7: lea rax, [rip + 0x5a3dc2] */
    wr64((c->rbp + (int64_t)(-128)), (uint64_t)(c->rax));        /* 0001819141CE: mov qword ptr [rbp - 0x80], rax */
    SET32(c->rax, (c->r13 + 0x38ull));                           /* 0001819141D2: lea eax, [r13 + 0x38] */
    wr32((c->rbp + (int64_t)(-120)), (uint32_t)(R32(c->r13)));   /* 0001819141D6: mov dword ptr [rbp - 0x78], r13d */
    SET8L(c->r13, flags_logicz(c, R8L(c->r13) ^ R8L(c->r13), 1)); /* 0001819141DA: xor r13b, r13b */
    wr32((c->rbp + (int64_t)(-98)), (uint32_t)(0x390039u));      /* 0001819141DD: mov dword ptr [rbp - 0x62], 0x390039 */
    wr64((c->rbp + (int64_t)(-92)), (uint64_t)(c->r12));         /* 0001819141E4: mov qword ptr [rbp - 0x5c], r12 */
    wr8((c->rbp + (int64_t)(-104)), (uint8_t)(R8L(c->r12)));     /* 0001819141E8: mov byte ptr [rbp - 0x68], r12b */
    flags_sub(c, rd32((c->r15 + 0x78ull)), R32(c->r12), 4);      /* 0001819141EC: cmp dword ptr [r15 + 0x78], r12d */
    if ((c->zf || (c->sf != c->of))) goto L_00018191428F;        /* 0001819141F0: jle 0x18191428f */
    SET32(c->rdi, R32(c->r12));                                  /* 0001819141F6: mov edi, r12d */
    /* nop */                                                    /* 0001819141F9: nop dword ptr [rax] */
L_000181914200:
    c->rip = 0x181914200ull;
    SET64(c->rax, rd64((c->r15 + 0x70ull)));                     /* 000181914200: mov rax, qword ptr [r15 + 0x70] */
    SET64(c->rcx, rd64((c->rdi + c->rax*1)));                    /* 000181914204: mov rcx, qword ptr [rdi + rax] */
    flags_logicz(c, c->rcx & c->rcx, 8);                         /* 000181914208: test rcx, rcx */
    if (c->zf) goto L_00018191425A;                              /* 00018191420B: je 0x18191425a */
    SET64(c->rdx, c->r14);                                       /* 00018191420D: mov rdx, r14 */
    push64(c, 0x181914215ull); dispatch(c, 0x18186FC10ull); c->rip = 0x181914215ull; /* 000181914210: call 0x18186fc10 */
    SET64(c->rbx, c->rax);                                       /* 000181914215: mov rbx, rax */
    flags_logicz(c, c->rax & c->rax, 8);                         /* 000181914218: test rax, rax */
    if (c->zf) goto L_00018191425A;                              /* 00018191421B: je 0x18191425a */
    SET64(c->rcx, rd64((c->r14 + 0xF0ull)));                     /* 00018191421D: mov rcx, qword ptr [r14 + 0xf0] */
    SET32(c->rdx, 0x25u);                                        /* 000181914224: mov edx, 0x25 */
    push64(c, 0x18191422Eull); dispatch(c, 0x181884FE0ull); c->rip = 0x18191422Eull; /* 000181914229: call 0x181884fe0 */
    SET64(c->r10, rd64((c->rbx + 0x20ull)));                     /* 00018191422E: mov r10, qword ptr [rbx + 0x20] */
    SET64(c->rcx, (c->rbx + 0x20ull));                           /* 000181914232: lea rcx, [rbx + 0x20] */
    SET8L(c->r9, 0x1u);                                          /* 000181914236: mov r9b, 1 */
    SET64(c->r8, c->rax);                                        /* 000181914239: mov r8, rax */
    SET64(c->rdx, c->r14);                                       /* 00018191423C: mov rdx, r14 */
    { uint64_t _ct = rd64((c->r10 + 0x90ull)); push64(c, 0x181914246ull); dispatch(c, _ct); } c->rip = 0x181914246ull; /* 00018191423F: call qword ptr [r10 + 0x90] */
    flags_logicz(c, R8L(c->rax) & R8L(c->rax), 1);               /* 000181914246: test al, al */
    if (c->zf) goto L_00018191425A;                              /* 000181914248: je 0x18191425a */
    SET64(c->rdx, (c->rbx + 0x68ull));                           /* 00018191424A: lea rdx, [rbx + 0x68] */
    SET64(c->rcx, (c->rbp + (int64_t)(-128)));                   /* 00018191424E: lea rcx, [rbp - 0x80] */
    push64(c, 0x181914257ull); dispatch(c, 0x18198C870ull); c->rip = 0x181914257ull; /* 000181914252: call 0x18198c870 */
    SET8L(c->r13, 0x1u);                                         /* 000181914257: mov r13b, 1 */
L_00018191425A:
    c->rip = 0x18191425Aull;
    SET32(c->r12, flags_incs(c, R32(c->r12), 4));                /* 00018191425A: inc r12d */
    SET64(c->rdi, flags_add(c, c->rdi, 0x8ull, 8));              /* 00018191425D: add rdi, 8 */
    flags_sub(c, R32(c->r12), rd32((c->r15 + 0x78ull)), 4);      /* 000181914261: cmp r12d, dword ptr [r15 + 0x78] */
    if ((c->sf != c->of)) goto L_000181914200;                   /* 000181914265: jl 0x181914200 */
    flags_logicz(c, R8L(c->r13) & R8L(c->r13), 1);               /* 000181914267: test r13b, r13b */
    if (c->zf) goto L_00018191428F;                              /* 00018191426A: je 0x18191428f */
    SET64(c->rax, rd64((c->rsi)));                               /* 00018191426C: mov rax, qword ptr [rsi] */
    SET64(c->rdx, (c->rbp + (int64_t)(-128)));                   /* 00018191426F: lea rdx, [rbp - 0x80] */
    SET64(c->rcx, c->rsi);                                       /* 000181914273: mov rcx, rsi */
    { uint64_t _ct = rd64((c->rax + 0x3A0ull)); push64(c, 0x18191427Cull); dispatch(c, _ct); } c->rip = 0x18191427Cull; /* 000181914276: call qword ptr [rax + 0x3a0] */
    SET64(c->rcx, c->rsi);                                       /* 00018191427C: mov rcx, rsi */
    push64(c, 0x181914284ull); dispatch(c, 0x181911A70ull); c->rip = 0x181914284ull; /* 00018191427F: call 0x181911a70 */
    SET64(c->rax, rd64((c->rsi)));                               /* 000181914284: mov rax, qword ptr [rsi] */
    SET32(c->rdx, flags_logicz(c, R32(c->rdx) ^ R32(c->rdx), 4)); /* 000181914287: xor edx, edx */
    SET64(c->rcx, c->rsi);                                       /* 000181914289: mov rcx, rsi */
    { uint64_t _ct = rd64((c->rax + 0x40ull)); push64(c, 0x18191428Full); dispatch(c, _ct); } c->rip = 0x18191428Full; /* 00018191428C: call qword ptr [rax + 0x40] */
L_00018191428F:
    c->rip = 0x18191428Full;
    SET64(c->rcx, (c->rbp + (int64_t)(-128)));                   /* 00018191428F: lea rcx, [rbp - 0x80] */
    push64(c, 0x181914298ull); dispatch(c, 0x181832E60ull); c->rip = 0x181914298ull; /* 000181914293: call 0x181832e60 */
L_000181914298:
    c->rip = 0x181914298ull;
    SET64(c->rcx, (c->rsp + 0x30ull));                           /* 000181914298: lea rcx, [rsp + 0x30] */
    push64(c, 0x1819142A2ull); dispatch(c, 0x18186EC60ull); c->rip = 0x1819142A2ull; /* 00018191429D: call 0x18186ec60 */
    SET8L(c->rax, 0x1u);                                         /* 0001819142A2: mov al, 1 */
    dispatch(c, 0x181913231ull); return;                         /* 0001819142A4: jmp 0x181913231 */
    SET32(c->rax, (rd8((c->rsp + 0x30ull))));                    /* 0001819142A9: movzx eax, byte ptr [rsp + 0x30] */
    flags_sub(c, R8L(c->rax), 0x1u, 1);                          /* 0001819142AE: cmp al, 1 */
    if ((c->cf || c->zf)) goto L_0001819142ED;                   /* 0001819142B0: jbe 0x1819142ed */
    flags_sub(c, R8L(c->rax), 0xAu, 1);                          /* 0001819142B2: cmp al, 0xa */
    if (c->zf) goto L_0001819142ED;                              /* 0001819142B4: je 0x1819142ed */
    SET64(c->r9, flags_logicz(c, c->r9 | 0xFFFFFFFFFFFFFFFFull, 8)); /* 0001819142B6: or r9, 0xffffffffffffffff */
    wr8((c->rsp + 0x20ull), (uint8_t)(0x0u));                    /* 0001819142BA: mov byte ptr [rsp + 0x20], 0 */
    SET64(c->r8, c->r14);                                        /* 0001819142BF: mov r8, r14 */
    SET64(c->rdx, (c->rbp + (int64_t)(-8)));                     /* 0001819142C2: lea rdx, [rbp - 8] */
    SET64(c->rcx, (c->rsp + 0x30ull));                           /* 0001819142C6: lea rcx, [rsp + 0x30] */
    push64(c, 0x1819142D0ull); dispatch(c, 0x18186F0D0ull); c->rip = 0x1819142D0ull; /* 0001819142CB: call 0x18186f0d0 */
    SET64(c->rdx, (c->rbp + (int64_t)(-8)));                     /* 0001819142D0: lea rdx, [rbp - 8] */
    SET64(c->rcx, c->rsi);                                       /* 0001819142D4: mov rcx, rsi */
    push64(c, 0x1819142DCull); dispatch(c, 0x181910BA0ull); c->rip = 0x1819142DCull; /* 0001819142D7: call 0x181910ba0 */
    SET64(c->rcx, rd64((c->rbp + (int64_t)(-8))));               /* 0001819142DC: mov rcx, qword ptr [rbp - 8] */
    wr32((c->rcx + 0x10ull), (uint32_t)(flags_add(c, rd32((c->rcx + 0x10ull)), 0xFFFFFFFFu, 4))); /* 0001819142E0: add dword ptr [rcx + 0x10], -1 */
    if (!c->zf) goto L_000181914323;                             /* 0001819142E4: jne 0x181914323 */
    push64(c, 0x1819142EBull); dispatch(c, 0x18186C650ull); c->rip = 0x1819142EBull; /* 0001819142E6: call 0x18186c650 */
    goto L_000181914323;                                         /* 0001819142EB: jmp 0x181914323 */
L_0001819142ED:
    c->rip = 0x1819142EDull;
    SET64(c->rbx, rd64((c->r15 + 0x108ull)));                    /* 0001819142ED: mov rbx, qword ptr [r15 + 0x108] */
    flags_logicz(c, c->rbx & c->rbx, 8);                         /* 0001819142F4: test rbx, rbx */
    if (c->zf) goto L_000181914319;                              /* 0001819142F7: je 0x181914319 */
    SET64(c->rcx, rd64(GVA(0x182C25828)));                       /* 0001819142F9: mov rcx, qword ptr [rip + 0x1311528] */
    SET64(c->rdx, rd64((c->rbx)));                               /* 000181914300: mov rdx, qword ptr [rbx] */
    SET64(c->rax, rd64((c->rcx)));                               /* 000181914303: mov rax, qword ptr [rcx] */
    { uint64_t _ct = rd64((c->rax + 0x60ull)); push64(c, 0x181914309ull); dispatch(c, _ct); } c->rip = 0x181914309ull; /* 000181914306: call qword ptr [rax + 0x60] */
    SET64(c->rcx, rd64(GVA(0x182C25828)));                       /* 000181914309: mov rcx, qword ptr [rip + 0x1311518] */
    SET64(c->rdx, c->rbx);                                       /* 000181914310: mov rdx, rbx */
    SET64(c->rax, rd64((c->rcx)));                               /* 000181914313: mov rax, qword ptr [rcx] */
    { uint64_t _ct = rd64((c->rax + 0x60ull)); push64(c, 0x181914319ull); dispatch(c, _ct); } c->rip = 0x181914319ull; /* 000181914316: call qword ptr [rax + 0x60] */
L_000181914319:
    c->rip = 0x181914319ull;
    SET32(c->r12, flags_logicz(c, R32(c->r12) ^ R32(c->r12), 4)); /* 000181914319: xor r12d, r12d */
    wr64((c->r15 + 0x108ull), (uint64_t)(c->r12));               /* 00018191431C: mov qword ptr [r15 + 0x108], r12 */
L_000181914323:
    c->rip = 0x181914323ull;
    SET64(c->rax, rd64((c->rsp + 0x68ull)));                     /* 000181914323: mov rax, qword ptr [rsp + 0x68] */
    SET64(c->r9, (c->rsp + 0x30ull));                            /* 000181914328: lea r9, [rsp + 0x30] */
    SET64(c->r8, c->r13);                                        /* 00018191432D: mov r8, r13 */
    wr64((c->rsp + 0x20ull), (uint64_t)(c->rax));                /* 000181914330: mov qword ptr [rsp + 0x20], rax */
    SET64(c->rdx, c->r14);                                       /* 000181914335: mov rdx, r14 */
    SET64(c->rcx, c->r15);                                       /* 000181914338: mov rcx, r15 */
    push64(c, 0x181914340ull); dispatch(c, 0x181898840ull); c->rip = 0x181914340ull; /* 00018191433B: call 0x181898840 */
    SET64(c->rcx, (c->rsp + 0x30ull));                           /* 000181914340: lea rcx, [rsp + 0x30] */
    SET32(c->rbx, (R8L(c->rax)));                                /* 000181914345: movzx ebx, al */
    push64(c, 0x18191434Dull); dispatch(c, 0x18186EC60ull); c->rip = 0x18191434Dull; /* 000181914348: call 0x18186ec60 */
    SET32(c->rax, (R8L(c->rbx)));                                /* 00018191434D: movzx eax, bl */
    dispatch(c, 0x181913231ull); return;                         /* 000181914350: jmp 0x181913231 */
}

static void key_body_181914143(CPU *c)
{
    switch (c->rip) {
    case 0x181914154ull: goto L_key_181914154;
    case 0x1819142A9ull: goto L_key_1819142A9;
    default: key_miss(c);
    }
    c->rip = 0x181914143ull;
    SET64(c->rcx, (c->rsp + 0x30ull));                           /* 000181914143: lea rcx, [rsp + 0x30] */
    push64(c, 0x18191414Dull); dispatch(c, 0x18186EC60ull); c->rip = 0x18191414Dull; /* 000181914148: call 0x18186ec60 */
    SET8L(c->rax, 0x1u);                                         /* 00018191414D: mov al, 1 */
    dispatch(c, 0x181913231ull); return;                         /* 00018191414F: jmp 0x181913231 */
L_key_181914154:
    SET64(c->rdx, c->r14);                                       /* 000181914154: mov rdx, r14 */
    SET64(c->rcx, (c->rsp + 0x30ull));                           /* 000181914157: lea rcx, [rsp + 0x30] */
    push64(c, 0x181914161ull); dispatch(c, 0x18186FC10ull); c->rip = 0x181914161ull; /* 00018191415C: call 0x18186fc10 */
    SET64(c->r15, c->rax);                                       /* 000181914161: mov r15, rax */
    flags_logicz(c, c->rax & c->rax, 8);                         /* 000181914164: test rax, rax */
    if (c->zf) goto L_000181914298;                              /* 000181914167: je 0x181914298 */
    SET64(c->rcx, rd64((c->r14 + 0xF0ull)));                     /* 00018191416D: mov rcx, qword ptr [r14 + 0xf0] */
    SET32(c->rdx, 0x2u);                                         /* 000181914174: mov edx, 2 */
    push64(c, 0x18191417Eull); dispatch(c, 0x181884FE0ull); c->rip = 0x18191417Eull; /* 000181914179: call 0x181884fe0 */
    SET64(c->r10, rd64((c->r15 + 0x20ull)));                     /* 00018191417E: mov r10, qword ptr [r15 + 0x20] */
    SET64(c->rcx, (c->r15 + 0x20ull));                           /* 000181914182: lea rcx, [r15 + 0x20] */
    SET8L(c->r9, 0x1u);                                          /* 000181914186: mov r9b, 1 */
    SET64(c->r8, c->rax);                                        /* 000181914189: mov r8, rax */
    SET64(c->rdx, c->r14);                                       /* 00018191418C: mov rdx, r14 */
    { uint64_t _ct = rd64((c->r10 + 0x90ull)); push64(c, 0x181914196ull); dispatch(c, _ct); } c->rip = 0x181914196ull; /* 00018191418F: call qword ptr [r10 + 0x90] */
    flags_logicz(c, R8L(c->rax) & R8L(c->rax), 1);               /* 000181914196: test al, al */
    if (c->zf) goto L_000181914298;                              /* 000181914198: je 0x181914298 */
    SET32(c->r13, 0x1u);                                         /* 00018191419E: mov r13d, 1 */
    wr32((c->rbp + (int64_t)(-112)), (uint32_t)(0x80100000u));   /* 0001819141A4: mov dword ptr [rbp - 0x70], 0x80100000 */
    SET32(c->r12, flags_logicz(c, R32(c->r12) ^ R32(c->r12), 4)); /* 0001819141AB: xor r12d, r12d */
    wr32((c->rbp + (int64_t)(-108)), (uint32_t)(0xFF104040u));   /* 0001819141AE: mov dword ptr [rbp - 0x6c], 0xff104040 */
    SET64(c->rax, GVA(0x181D96678));                             /* 0001819141B5: lea rax, [rip + 0x4824bc] */
    wr32((c->rbp + (int64_t)(-102)), (uint32_t)(0x5001C2u));     /* 0001819141BC: mov dword ptr [rbp - 0x66], 0x5001c2 */
    wr64((c->rbp + (int64_t)(-128)), (uint64_t)(c->rax));        /* 0001819141C3: mov qword ptr [rbp - 0x80], rax */
    SET64(c->rax, GVA(0x181EB7F90));                             /* 0001819141C7: lea rax, [rip + 0x5a3dc2] */
    wr64((c->rbp + (int64_t)(-128)), (uint64_t)(c->rax));        /* 0001819141CE: mov qword ptr [rbp - 0x80], rax */
    SET32(c->rax, (c->r13 + 0x38ull));                           /* 0001819141D2: lea eax, [r13 + 0x38] */
    wr32((c->rbp + (int64_t)(-120)), (uint32_t)(R32(c->r13)));   /* 0001819141D6: mov dword ptr [rbp - 0x78], r13d */
    SET8L(c->r13, flags_logicz(c, R8L(c->r13) ^ R8L(c->r13), 1)); /* 0001819141DA: xor r13b, r13b */
    wr32((c->rbp + (int64_t)(-98)), (uint32_t)(0x390039u));      /* 0001819141DD: mov dword ptr [rbp - 0x62], 0x390039 */
    wr64((c->rbp + (int64_t)(-92)), (uint64_t)(c->r12));         /* 0001819141E4: mov qword ptr [rbp - 0x5c], r12 */
    wr8((c->rbp + (int64_t)(-104)), (uint8_t)(R8L(c->r12)));     /* 0001819141E8: mov byte ptr [rbp - 0x68], r12b */
    flags_sub(c, rd32((c->r15 + 0x78ull)), R32(c->r12), 4);      /* 0001819141EC: cmp dword ptr [r15 + 0x78], r12d */
    if ((c->zf || (c->sf != c->of))) goto L_00018191428F;        /* 0001819141F0: jle 0x18191428f */
    SET32(c->rdi, R32(c->r12));                                  /* 0001819141F6: mov edi, r12d */
    /* nop */                                                    /* 0001819141F9: nop dword ptr [rax] */
L_000181914200:
    c->rip = 0x181914200ull;
    SET64(c->rax, rd64((c->r15 + 0x70ull)));                     /* 000181914200: mov rax, qword ptr [r15 + 0x70] */
    SET64(c->rcx, rd64((c->rdi + c->rax*1)));                    /* 000181914204: mov rcx, qword ptr [rdi + rax] */
    flags_logicz(c, c->rcx & c->rcx, 8);                         /* 000181914208: test rcx, rcx */
    if (c->zf) goto L_00018191425A;                              /* 00018191420B: je 0x18191425a */
    SET64(c->rdx, c->r14);                                       /* 00018191420D: mov rdx, r14 */
    push64(c, 0x181914215ull); dispatch(c, 0x18186FC10ull); c->rip = 0x181914215ull; /* 000181914210: call 0x18186fc10 */
    SET64(c->rbx, c->rax);                                       /* 000181914215: mov rbx, rax */
    flags_logicz(c, c->rax & c->rax, 8);                         /* 000181914218: test rax, rax */
    if (c->zf) goto L_00018191425A;                              /* 00018191421B: je 0x18191425a */
    SET64(c->rcx, rd64((c->r14 + 0xF0ull)));                     /* 00018191421D: mov rcx, qword ptr [r14 + 0xf0] */
    SET32(c->rdx, 0x25u);                                        /* 000181914224: mov edx, 0x25 */
    push64(c, 0x18191422Eull); dispatch(c, 0x181884FE0ull); c->rip = 0x18191422Eull; /* 000181914229: call 0x181884fe0 */
    SET64(c->r10, rd64((c->rbx + 0x20ull)));                     /* 00018191422E: mov r10, qword ptr [rbx + 0x20] */
    SET64(c->rcx, (c->rbx + 0x20ull));                           /* 000181914232: lea rcx, [rbx + 0x20] */
    SET8L(c->r9, 0x1u);                                          /* 000181914236: mov r9b, 1 */
    SET64(c->r8, c->rax);                                        /* 000181914239: mov r8, rax */
    SET64(c->rdx, c->r14);                                       /* 00018191423C: mov rdx, r14 */
    { uint64_t _ct = rd64((c->r10 + 0x90ull)); push64(c, 0x181914246ull); dispatch(c, _ct); } c->rip = 0x181914246ull; /* 00018191423F: call qword ptr [r10 + 0x90] */
    flags_logicz(c, R8L(c->rax) & R8L(c->rax), 1);               /* 000181914246: test al, al */
    if (c->zf) goto L_00018191425A;                              /* 000181914248: je 0x18191425a */
    SET64(c->rdx, (c->rbx + 0x68ull));                           /* 00018191424A: lea rdx, [rbx + 0x68] */
    SET64(c->rcx, (c->rbp + (int64_t)(-128)));                   /* 00018191424E: lea rcx, [rbp - 0x80] */
    push64(c, 0x181914257ull); dispatch(c, 0x18198C870ull); c->rip = 0x181914257ull; /* 000181914252: call 0x18198c870 */
    SET8L(c->r13, 0x1u);                                         /* 000181914257: mov r13b, 1 */
L_00018191425A:
    c->rip = 0x18191425Aull;
    SET32(c->r12, flags_incs(c, R32(c->r12), 4));                /* 00018191425A: inc r12d */
    SET64(c->rdi, flags_add(c, c->rdi, 0x8ull, 8));              /* 00018191425D: add rdi, 8 */
    flags_sub(c, R32(c->r12), rd32((c->r15 + 0x78ull)), 4);      /* 000181914261: cmp r12d, dword ptr [r15 + 0x78] */
    if ((c->sf != c->of)) goto L_000181914200;                   /* 000181914265: jl 0x181914200 */
    flags_logicz(c, R8L(c->r13) & R8L(c->r13), 1);               /* 000181914267: test r13b, r13b */
    if (c->zf) goto L_00018191428F;                              /* 00018191426A: je 0x18191428f */
    SET64(c->rax, rd64((c->rsi)));                               /* 00018191426C: mov rax, qword ptr [rsi] */
    SET64(c->rdx, (c->rbp + (int64_t)(-128)));                   /* 00018191426F: lea rdx, [rbp - 0x80] */
    SET64(c->rcx, c->rsi);                                       /* 000181914273: mov rcx, rsi */
    { uint64_t _ct = rd64((c->rax + 0x3A0ull)); push64(c, 0x18191427Cull); dispatch(c, _ct); } c->rip = 0x18191427Cull; /* 000181914276: call qword ptr [rax + 0x3a0] */
    SET64(c->rcx, c->rsi);                                       /* 00018191427C: mov rcx, rsi */
    push64(c, 0x181914284ull); dispatch(c, 0x181911A70ull); c->rip = 0x181914284ull; /* 00018191427F: call 0x181911a70 */
    SET64(c->rax, rd64((c->rsi)));                               /* 000181914284: mov rax, qword ptr [rsi] */
    SET32(c->rdx, flags_logicz(c, R32(c->rdx) ^ R32(c->rdx), 4)); /* 000181914287: xor edx, edx */
    SET64(c->rcx, c->rsi);                                       /* 000181914289: mov rcx, rsi */
    { uint64_t _ct = rd64((c->rax + 0x40ull)); push64(c, 0x18191428Full); dispatch(c, _ct); } c->rip = 0x18191428Full; /* 00018191428C: call qword ptr [rax + 0x40] */
L_00018191428F:
    c->rip = 0x18191428Full;
    SET64(c->rcx, (c->rbp + (int64_t)(-128)));                   /* 00018191428F: lea rcx, [rbp - 0x80] */
    push64(c, 0x181914298ull); dispatch(c, 0x181832E60ull); c->rip = 0x181914298ull; /* 000181914293: call 0x181832e60 */
L_000181914298:
    c->rip = 0x181914298ull;
    SET64(c->rcx, (c->rsp + 0x30ull));                           /* 000181914298: lea rcx, [rsp + 0x30] */
    push64(c, 0x1819142A2ull); dispatch(c, 0x18186EC60ull); c->rip = 0x1819142A2ull; /* 00018191429D: call 0x18186ec60 */
    SET8L(c->rax, 0x1u);                                         /* 0001819142A2: mov al, 1 */
    dispatch(c, 0x181913231ull); return;                         /* 0001819142A4: jmp 0x181913231 */
L_key_1819142A9:
    SET32(c->rax, (rd8((c->rsp + 0x30ull))));                    /* 0001819142A9: movzx eax, byte ptr [rsp + 0x30] */
    flags_sub(c, R8L(c->rax), 0x1u, 1);                          /* 0001819142AE: cmp al, 1 */
    if ((c->cf || c->zf)) goto L_0001819142ED;                   /* 0001819142B0: jbe 0x1819142ed */
    flags_sub(c, R8L(c->rax), 0xAu, 1);                          /* 0001819142B2: cmp al, 0xa */
    if (c->zf) goto L_0001819142ED;                              /* 0001819142B4: je 0x1819142ed */
    SET64(c->r9, flags_logicz(c, c->r9 | 0xFFFFFFFFFFFFFFFFull, 8)); /* 0001819142B6: or r9, 0xffffffffffffffff */
    wr8((c->rsp + 0x20ull), (uint8_t)(0x0u));                    /* 0001819142BA: mov byte ptr [rsp + 0x20], 0 */
    SET64(c->r8, c->r14);                                        /* 0001819142BF: mov r8, r14 */
    SET64(c->rdx, (c->rbp + (int64_t)(-8)));                     /* 0001819142C2: lea rdx, [rbp - 8] */
    SET64(c->rcx, (c->rsp + 0x30ull));                           /* 0001819142C6: lea rcx, [rsp + 0x30] */
    push64(c, 0x1819142D0ull); dispatch(c, 0x18186F0D0ull); c->rip = 0x1819142D0ull; /* 0001819142CB: call 0x18186f0d0 */
    SET64(c->rdx, (c->rbp + (int64_t)(-8)));                     /* 0001819142D0: lea rdx, [rbp - 8] */
    SET64(c->rcx, c->rsi);                                       /* 0001819142D4: mov rcx, rsi */
    push64(c, 0x1819142DCull); dispatch(c, 0x181910BA0ull); c->rip = 0x1819142DCull; /* 0001819142D7: call 0x181910ba0 */
    SET64(c->rcx, rd64((c->rbp + (int64_t)(-8))));               /* 0001819142DC: mov rcx, qword ptr [rbp - 8] */
    wr32((c->rcx + 0x10ull), (uint32_t)(flags_add(c, rd32((c->rcx + 0x10ull)), 0xFFFFFFFFu, 4))); /* 0001819142E0: add dword ptr [rcx + 0x10], -1 */
    if (!c->zf) goto L_000181914323;                             /* 0001819142E4: jne 0x181914323 */
    push64(c, 0x1819142EBull); dispatch(c, 0x18186C650ull); c->rip = 0x1819142EBull; /* 0001819142E6: call 0x18186c650 */
    goto L_000181914323;                                         /* 0001819142EB: jmp 0x181914323 */
L_0001819142ED:
    c->rip = 0x1819142EDull;
    SET64(c->rbx, rd64((c->r15 + 0x108ull)));                    /* 0001819142ED: mov rbx, qword ptr [r15 + 0x108] */
    flags_logicz(c, c->rbx & c->rbx, 8);                         /* 0001819142F4: test rbx, rbx */
    if (c->zf) goto L_000181914319;                              /* 0001819142F7: je 0x181914319 */
    SET64(c->rcx, rd64(GVA(0x182C25828)));                       /* 0001819142F9: mov rcx, qword ptr [rip + 0x1311528] */
    SET64(c->rdx, rd64((c->rbx)));                               /* 000181914300: mov rdx, qword ptr [rbx] */
    SET64(c->rax, rd64((c->rcx)));                               /* 000181914303: mov rax, qword ptr [rcx] */
    { uint64_t _ct = rd64((c->rax + 0x60ull)); push64(c, 0x181914309ull); dispatch(c, _ct); } c->rip = 0x181914309ull; /* 000181914306: call qword ptr [rax + 0x60] */
    SET64(c->rcx, rd64(GVA(0x182C25828)));                       /* 000181914309: mov rcx, qword ptr [rip + 0x1311518] */
    SET64(c->rdx, c->rbx);                                       /* 000181914310: mov rdx, rbx */
    SET64(c->rax, rd64((c->rcx)));                               /* 000181914313: mov rax, qword ptr [rcx] */
    { uint64_t _ct = rd64((c->rax + 0x60ull)); push64(c, 0x181914319ull); dispatch(c, _ct); } c->rip = 0x181914319ull; /* 000181914316: call qword ptr [rax + 0x60] */
L_000181914319:
    c->rip = 0x181914319ull;
    SET32(c->r12, flags_logicz(c, R32(c->r12) ^ R32(c->r12), 4)); /* 000181914319: xor r12d, r12d */
    wr64((c->r15 + 0x108ull), (uint64_t)(c->r12));               /* 00018191431C: mov qword ptr [r15 + 0x108], r12 */
L_000181914323:
    c->rip = 0x181914323ull;
    SET64(c->rax, rd64((c->rsp + 0x68ull)));                     /* 000181914323: mov rax, qword ptr [rsp + 0x68] */
    SET64(c->r9, (c->rsp + 0x30ull));                            /* 000181914328: lea r9, [rsp + 0x30] */
    SET64(c->r8, c->r13);                                        /* 00018191432D: mov r8, r13 */
    wr64((c->rsp + 0x20ull), (uint64_t)(c->rax));                /* 000181914330: mov qword ptr [rsp + 0x20], rax */
    SET64(c->rdx, c->r14);                                       /* 000181914335: mov rdx, r14 */
    SET64(c->rcx, c->r15);                                       /* 000181914338: mov rcx, r15 */
    push64(c, 0x181914340ull); dispatch(c, 0x181898840ull); c->rip = 0x181914340ull; /* 00018191433B: call 0x181898840 */
    SET64(c->rcx, (c->rsp + 0x30ull));                           /* 000181914340: lea rcx, [rsp + 0x30] */
    SET32(c->rbx, (R8L(c->rax)));                                /* 000181914345: movzx ebx, al */
    push64(c, 0x18191434Dull); dispatch(c, 0x18186EC60ull); c->rip = 0x18191434Dull; /* 000181914348: call 0x18186ec60 */
    SET32(c->rax, (R8L(c->rbx)));                                /* 00018191434D: movzx eax, bl */
    dispatch(c, 0x181913231ull); return;                         /* 000181914350: jmp 0x181913231 */
}


void prey_key_case_self_test(void) {
    static const uint64_t holes[] = {

        0x18191330Full,
        0x181913377ull,
        0x1819133FAull,
        0x18191343Eull,
        0x18191349Eull,
        0x1819134FEull,
        0x18191355Eull,
        0x181913596ull,
        0x1819135DAull,
        0x18191361Eull,
        0x181913688ull,
        0x1819136D2ull,
        0x181913740ull,
        0x1819137AEull,
        0x1819137F8ull,
        0x18191384Aull,
        0x18191389Cull,
        0x1819138E9ull,
        0x181913983ull,
        0x181913B45ull,
        0x181913B99ull,
        0x181913D18ull,
        0x181913E60ull,
        0x181913F02ull,
        0x181913F5Aull,
        0x181913FAEull,
        0x181914002ull,
        0x181914059ull,
        0x1819140B0ull,
        0x1819140F9ull,
        0x181914154ull,
        0x1819142A9ull
    };
    static const uint64_t live[] = {
        0x1819120FDull,
        0x18191212Aull,
        0x181912EC8ull,
        0x181913231ull,
        0x181913262ull,
        0x181913952ull,
        0x18191413Cull,
        0x181914143ull,
        0x181914323ull
    };
    static const struct {
        uint64_t va;
        unsigned char b[4];
    } expect[] = {
    { 0x18191330Full, { 0x49, 0x8b, 0x86, 0xf0 } },
    { 0x181913377ull, { 0x49, 0x8b, 0x86, 0xf0 } },
    { 0x1819133FAull, { 0x49, 0x8b, 0x86, 0xf0 } },
    { 0x18191343Eull, { 0x49, 0x8b, 0x86, 0xf0 } },
    { 0x18191349Eull, { 0x49, 0x8b, 0x86, 0xf0 } },
    { 0x1819134FEull, { 0x49, 0x8b, 0x86, 0xf0 } },
    { 0x18191355Eull, { 0x49, 0x8b, 0x86, 0xf0 } },
    { 0x181913596ull, { 0x49, 0x8b, 0x86, 0xf0 } },
    { 0x1819135DAull, { 0x49, 0x8b, 0x86, 0xf0 } },
    { 0x18191361Eull, { 0x49, 0x8b, 0x86, 0xf0 } },
    { 0x181913688ull, { 0x49, 0x8b, 0x86, 0xf0 } },
    { 0x1819136D2ull, { 0x49, 0x8b, 0x86, 0xf0 } },
    { 0x181913740ull, { 0x49, 0x8b, 0x86, 0xf0 } },
    { 0x1819137AEull, { 0x49, 0x8b, 0x86, 0xf0 } },
    { 0x1819137F8ull, { 0x49, 0x8b, 0x86, 0xf0 } },
    { 0x18191384Aull, { 0x49, 0x8b, 0x86, 0xf0 } },
    { 0x18191389Cull, { 0x49, 0x8b, 0x86, 0xf0 } },
    { 0x1819138E9ull, { 0x49, 0x8b, 0x86, 0xf0 } },
    { 0x181913983ull, { 0x49, 0x8b, 0x86, 0xf0 } },
    { 0x181913B45ull, { 0x49, 0x8b, 0x86, 0xf0 } },
    { 0x181913B99ull, { 0x49, 0x8b, 0x86, 0xf0 } },
    { 0x181913D18ull, { 0x49, 0x8b, 0x86, 0xf0 } },
    { 0x181913E60ull, { 0x49, 0x8b, 0x86, 0xf0 } },
    { 0x181913F02ull, { 0x49, 0x8b, 0x86, 0xf0 } },
    { 0x181913F5Aull, { 0x49, 0x8b, 0x86, 0xf0 } },
    { 0x181913FAEull, { 0x49, 0x8b, 0x86, 0xf0 } },
    { 0x181914002ull, { 0x49, 0x8b, 0x86, 0xf0 } },
    { 0x181914059ull, { 0x49, 0x8b, 0x86, 0xf0 } },
    { 0x1819140B0ull, { 0x49, 0x8b, 0x86, 0xf0 } },
    { 0x1819140F9ull, { 0x49, 0x8b, 0x86, 0xf0 } },
    { 0x181914154ull, { 0x49, 0x8b, 0xd6, 0x48 } },
    { 0x1819142A9ull, { 0x0f, 0xb6, 0x44, 0x24 } }
    };
    unsigned found = 0;
    int shadow = 0;
    int bytes_ok = 1;
    for (unsigned i = 0; i < sizeof holes / sizeof holes[0]; ++i)
        if (prey_switch_block(holes[i]) == prey_key_case) ++found;
    for (unsigned i = 0; i < sizeof live / sizeof live[0]; ++i)
        if (prey_switch_block(live[i])) shadow = 1;
    for (unsigned i = 0; i < sizeof expect / sizeof expect[0]; ++i) {
        const unsigned char *code = (const unsigned char *)(uintptr_t)expect[i].va;
        if (memcmp(code, expect[i].b, 4) != 0) bytes_ok = 0;
    }
    if (found != 32 || shadow || !bytes_ok ||
        prey_key_is_hole(0x181913D18ull) != 1 || prey_key_is_hole(0x181913262ull) != 0) {
        const unsigned char *space = (const unsigned char *)(uintptr_t)0x181913D18ull;
        fprintf(stderr, "SWITCH key found=%u shadow=%d bytes=%d space=%02x %02x %02x %02x\n",
                found, shadow, bytes_ok, space[0], space[1], space[2], space[3]);
        fprintf(stderr, "STOP key case self-test\n");
        fflush(stderr);
        _Exit(73);
    }
    fprintf(stderr, "PREY_KEY_CASE_SELF_TEST holes=32 shadow=0 space=1 passed\n");
}
