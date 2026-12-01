/* Switch slot rcx=3 of the jmp rdx at 0x1807DD40B.
 * save-c1-80 stopped at target 0x1807DE748 after slot 1 returned.
 * The lift left this case after jmp 0x1807DD9F0. Edges dispatch to
 * the real entries 0x1807DD471 and 0x1807DD9F0. */
#include "win64.h"

#include <inttypes.h>
#include <stdio.h>

static unsigned de748_logs;

void block_1807DE748(CPU *c) {
    c->rip = 0x1807DE748ull;
    if (de748_logs < 4) {
        ++de748_logs;
        fprintf(stderr, "PREY_CASE rip=0x1807de748 r15d=0x%x word=0x%x\n",
                (unsigned)(uint32_t)c->r15, (unsigned)rd16(c->rsp + 0x2Cull));
    }
    SET32(c->rcx, (rd16((c->rsp + 0x2Cull))));                   /* 0001807DE748: movzx ecx, word ptr [rsp + 0x2c] */
    flags_logicz(c, R32(c->rcx) & R32(c->rcx), 4);               /* 0001807DE74D: test ecx, ecx */
    if (c->zf) goto L_0001807DE865;                              /* 0001807DE74F: je 0x1807de865 */
    flags_sub(c, R32(c->rcx), 0x1u, 4);                          /* 0001807DE755: cmp ecx, 1 */
    if (!c->zf) goto L_0001807DE8AF;                             /* 0001807DE758: jne 0x1807de8af */
    SET64(c->rax, rd64((c->rsi)));                               /* 0001807DE75E: mov rax, qword ptr [rsi] */
    SET32(c->rdx, R32(c->rdi));                                  /* 0001807DE761: mov edx, edi */
    SET64(c->rcx, c->rsi);                                       /* 0001807DE763: mov rcx, rsi */
    { uint64_t _ct = rd64((c->rax + 0x48ull)); push64(c, 0x1807DE769ull); dispatch(c, _ct); } c->rip = 0x1807DE769ull; /* 0001807DE766: call qword ptr [rax + 0x48] */
    sse_load_ss(&c->xmm[4], rdss((c->rsp + 0x34ull)));           /* 0001807DE769: movss xmm4, dword ptr [rsp + 0x34] */
    SET64(c->r8, (c->rbp + (int64_t)(-36)));                     /* 0001807DE76F: lea r8, [rbp - 0x24] */
    sse_load_ss(&c->xmm[5], rdss((c->rsp + 0x38ull)));           /* 0001807DE773: movss xmm5, dword ptr [rsp + 0x38] */
    c->xmm[0] = c->xmm[4];                                       /* 0001807DE779: movaps xmm0, xmm4 */
    sse_load_ss(&c->xmm[9], rdss((c->rsp + 0x30ull)));           /* 0001807DE77C: movss xmm9, dword ptr [rsp + 0x30] */
    c->xmm[1] = c->xmm[5];                                       /* 0001807DE783: movaps xmm1, xmm5 */
    sse_load_ss(&c->xmm[7], rdss((c->rax + 0x4ull)));            /* 0001807DE786: movss xmm7, dword ptr [rax + 4] */
    c->xmm[2] = c->xmm[9];                                       /* 0001807DE78B: movaps xmm2, xmm9 */
    sse_load_ss(&c->xmm[8], rdss((c->rax)));                     /* 0001807DE78F: movss xmm8, dword ptr [rax] */
    SET32(c->rdx, R32(c->rdi));                                  /* 0001807DE794: mov edx, edi */
    sse_load_ss(&c->xmm[10], rdss((c->rax + 0x8ull)));           /* 0001807DE796: movss xmm10, dword ptr [rax + 8] */
    SET64(c->rcx, c->rsi);                                       /* 0001807DE79C: mov rcx, rsi */
    sse_load_ss(&c->xmm[11], rdss((c->rax + 0xCull)));           /* 0001807DE79F: movss xmm11, dword ptr [rax + 0xc] */
    sse_load_ss(&c->xmm[6], rdss((c->rsp + 0x3Cull)));           /* 0001807DE7A5: movss xmm6, dword ptr [rsp + 0x3c] */
    SET64(c->rax, rd64((c->rsi)));                               /* 0001807DE7AB: mov rax, qword ptr [rsi] */
    c->xmm[3] = c->xmm[6];                                       /* 0001807DE7AE: movaps xmm3, xmm6 */
    c->xmm[0].f32[0] = guest_mulss(c->xmm[0].f32[0], c->xmm[7].f32[0]); /* 0001807DE7B1: mulss xmm0, xmm7 */
    c->xmm[2].f32[0] = guest_mulss(c->xmm[2].f32[0], c->xmm[8].f32[0]); /* 0001807DE7B5: mulss xmm2, xmm8 */
    c->xmm[3].f32[0] = guest_mulss(c->xmm[3].f32[0], c->xmm[11].f32[0]); /* 0001807DE7BA: mulss xmm3, xmm11 */
    c->xmm[2].f32[0] = guest_addss(c->xmm[2].f32[0], c->xmm[0].f32[0]); /* 0001807DE7BF: addss xmm2, xmm0 */
    c->xmm[1].f32[0] = guest_mulss(c->xmm[1].f32[0], c->xmm[10].f32[0]); /* 0001807DE7C3: mulss xmm1, xmm10 */
    c->xmm[0] = c->xmm[5];                                       /* 0001807DE7C8: movaps xmm0, xmm5 */
    c->xmm[0].f32[0] = guest_mulss(c->xmm[0].f32[0], c->xmm[7].f32[0]); /* 0001807DE7CB: mulss xmm0, xmm7 */
    c->xmm[2].f32[0] = guest_addss(c->xmm[2].f32[0], c->xmm[1].f32[0]); /* 0001807DE7CF: addss xmm2, xmm1 */
    c->xmm[1] = c->xmm[6];                                       /* 0001807DE7D3: movaps xmm1, xmm6 */
    c->xmm[1].f32[0] = guest_mulss(c->xmm[1].f32[0], c->xmm[8].f32[0]); /* 0001807DE7D6: mulss xmm1, xmm8 */
    c->xmm[3].f32[0] = c->xmm[3].f32[0] - c->xmm[2].f32[0];      /* 0001807DE7DB: subss xmm3, xmm2 */
    c->xmm[2] = c->xmm[5];                                       /* 0001807DE7DF: movaps xmm2, xmm5 */
    c->xmm[2].f32[0] = guest_mulss(c->xmm[2].f32[0], c->xmm[8].f32[0]); /* 0001807DE7E2: mulss xmm2, xmm8 */
    wrss((c->rbp + (int64_t)(-24)), c->xmm[3].f32[0]);           /* 0001807DE7E7: movss dword ptr [rbp - 0x18], xmm3 */
    c->xmm[3] = c->xmm[4];                                       /* 0001807DE7EC: movaps xmm3, xmm4 */
    c->xmm[3].f32[0] = guest_mulss(c->xmm[3].f32[0], c->xmm[10].f32[0]); /* 0001807DE7EF: mulss xmm3, xmm10 */
    c->xmm[3].f32[0] = c->xmm[3].f32[0] - c->xmm[0].f32[0];      /* 0001807DE7F4: subss xmm3, xmm0 */
    c->xmm[0] = c->xmm[9];                                       /* 0001807DE7F8: movaps xmm0, xmm9 */
    c->xmm[0].f32[0] = guest_mulss(c->xmm[0].f32[0], c->xmm[11].f32[0]); /* 0001807DE7FC: mulss xmm0, xmm11 */
    c->xmm[3].f32[0] = guest_addss(c->xmm[3].f32[0], c->xmm[1].f32[0]); /* 0001807DE801: addss xmm3, xmm1 */
    c->xmm[1] = c->xmm[6];                                       /* 0001807DE805: movaps xmm1, xmm6 */
    c->xmm[1].f32[0] = guest_mulss(c->xmm[1].f32[0], c->xmm[7].f32[0]); /* 0001807DE808: mulss xmm1, xmm7 */
    c->xmm[3].f32[0] = guest_addss(c->xmm[3].f32[0], c->xmm[0].f32[0]); /* 0001807DE80C: addss xmm3, xmm0 */
    c->xmm[0] = c->xmm[10];                                      /* 0001807DE810: movaps xmm0, xmm10 */
    c->xmm[0].f32[0] = guest_mulss(c->xmm[0].f32[0], c->xmm[9].f32[0]); /* 0001807DE814: mulss xmm0, xmm9 */
    c->xmm[9].f32[0] = guest_mulss(c->xmm[9].f32[0], c->xmm[7].f32[0]); /* 0001807DE819: mulss xmm9, xmm7 */
    c->xmm[2].f32[0] = c->xmm[2].f32[0] - c->xmm[0].f32[0];      /* 0001807DE81E: subss xmm2, xmm0 */
    c->xmm[10].f32[0] = guest_mulss(c->xmm[10].f32[0], c->xmm[6].f32[0]); /* 0001807DE822: mulss xmm10, xmm6 */
    c->xmm[0] = c->xmm[11];                                      /* 0001807DE827: movaps xmm0, xmm11 */
    wrss((c->rbp + (int64_t)(-36)), c->xmm[3].f32[0]);           /* 0001807DE82B: movss dword ptr [rbp - 0x24], xmm3 */
    c->xmm[0].f32[0] = guest_mulss(c->xmm[0].f32[0], c->xmm[4].f32[0]); /* 0001807DE830: mulss xmm0, xmm4 */
    c->xmm[4].f32[0] = guest_mulss(c->xmm[4].f32[0], c->xmm[8].f32[0]); /* 0001807DE834: mulss xmm4, xmm8 */
    c->xmm[2].f32[0] = guest_addss(c->xmm[2].f32[0], c->xmm[1].f32[0]); /* 0001807DE839: addss xmm2, xmm1 */
    c->xmm[11].f32[0] = guest_mulss(c->xmm[11].f32[0], c->xmm[5].f32[0]); /* 0001807DE83D: mulss xmm11, xmm5 */
    c->xmm[9].f32[0] = c->xmm[9].f32[0] - c->xmm[4].f32[0];      /* 0001807DE842: subss xmm9, xmm4 */
    c->xmm[2].f32[0] = guest_addss(c->xmm[2].f32[0], c->xmm[0].f32[0]); /* 0001807DE847: addss xmm2, xmm0 */
    c->xmm[9].f32[0] = guest_addss(c->xmm[9].f32[0], c->xmm[10].f32[0]); /* 0001807DE84B: addss xmm9, xmm10 */
    wrss((c->rbp + (int64_t)(-32)), c->xmm[2].f32[0]);           /* 0001807DE850: movss dword ptr [rbp - 0x20], xmm2 */
    c->xmm[9].f32[0] = guest_addss(c->xmm[9].f32[0], c->xmm[11].f32[0]); /* 0001807DE855: addss xmm9, xmm11 */
    wrss((c->rbp + (int64_t)(-28)), c->xmm[9].f32[0]);           /* 0001807DE85A: movss dword ptr [rbp - 0x1c], xmm9 */
    { uint64_t _ct = rd64((c->rax + 0x40ull)); push64(c, 0x1807DE863ull); dispatch(c, _ct); } c->rip = 0x1807DE863ull; /* 0001807DE860: call qword ptr [rax + 0x40] */
    goto L_0001807DE8AF;                                         /* 0001807DE863: jmp 0x1807de8af */
L_0001807DE865:
    c->rip = 0x1807DE865ull;
    SET64(c->rax, rd64((c->rsi)));                               /* 0001807DE865: mov rax, qword ptr [rsi] */
    SET32(c->rdx, R32(c->rdi));                                  /* 0001807DE868: mov edx, edi */
    SET64(c->rcx, c->rsi);                                       /* 0001807DE86A: mov rcx, rsi */
    { uint64_t _ct = rd64((c->rax + 0x48ull)); push64(c, 0x1807DE870ull); dispatch(c, _ct); } c->rip = 0x1807DE870ull; /* 0001807DE86D: call qword ptr [rax + 0x48] */
    sse_load_ss(&c->xmm[2], rdss((c->rsp + 0x38ull)));           /* 0001807DE870: movss xmm2, dword ptr [rsp + 0x38] */
    SET64(c->r8, (c->rbp + (int64_t)(-108)));                    /* 0001807DE876: lea r8, [rbp - 0x6c] */
    sse_load_ss(&c->xmm[1], rdss((c->rsp + 0x34ull)));           /* 0001807DE87A: movss xmm1, dword ptr [rsp + 0x34] */
    SET32(c->rdx, R32(c->rdi));                                  /* 0001807DE880: mov edx, edi */
    sse_load_ss(&c->xmm[0], rdss((c->rsp + 0x30ull)));           /* 0001807DE882: movss xmm0, dword ptr [rsp + 0x30] */
    SET64(c->rcx, c->rsi);                                       /* 0001807DE888: mov rcx, rsi */
    c->xmm[2].f32[0] = guest_addss(c->xmm[2].f32[0], rdss((c->rax + 0x18ull))); /* 0001807DE88B: addss xmm2, dword ptr [rax + 0x18] */
    c->xmm[1].f32[0] = guest_addss(c->xmm[1].f32[0], rdss((c->rax + 0x14ull))); /* 0001807DE890: addss xmm1, dword ptr [rax + 0x14] */
    c->xmm[0].f32[0] = guest_addss(c->xmm[0].f32[0], rdss((c->rax + 0x10ull))); /* 0001807DE895: addss xmm0, dword ptr [rax + 0x10] */
    SET64(c->rax, rd64((c->rsi)));                               /* 0001807DE89A: mov rax, qword ptr [rsi] */
    wrss((c->rbp + (int64_t)(-100)), c->xmm[2].f32[0]);          /* 0001807DE89D: movss dword ptr [rbp - 0x64], xmm2 */
    wrss((c->rbp + (int64_t)(-104)), c->xmm[1].f32[0]);          /* 0001807DE8A2: movss dword ptr [rbp - 0x68], xmm1 */
    wrss((c->rbp + (int64_t)(-108)), c->xmm[0].f32[0]);          /* 0001807DE8A7: movss dword ptr [rbp - 0x6c], xmm0 */
    { uint64_t _ct = rd64((c->rax + 0x38ull)); push64(c, 0x1807DE8AFull); dispatch(c, _ct); } c->rip = 0x1807DE8AFull; /* 0001807DE8AC: call qword ptr [rax + 0x38] */
L_0001807DE8AF:
    c->rip = 0x1807DE8AFull;
    SET64(c->rcx, c->rsi);                                       /* 0001807DE8AF: mov rcx, rsi */
    flags_logicz(c, R32(c->r15) & R32(c->r15), 4);               /* 0001807DE8B2: test r15d, r15d */
    if (c->sf) { dispatch(c, 0x1807DD471ull); return; }          /* 0001807DE8B5: js 0x1807dd471 */
    SET64(c->rax, rd64((c->rsi)));                               /* 0001807DE8BB: mov rax, qword ptr [rsi] */
    SET32(c->rdx, R32(c->r15));                                  /* 0001807DE8BE: mov edx, r15d */
    { uint64_t _ct = rd64((c->rax + 0x48ull)); push64(c, 0x1807DE8C4ull); dispatch(c, _ct); } c->rip = 0x1807DE8C4ull; /* 0001807DE8C1: call qword ptr [rax + 0x48] */
    SET32(c->rdx, R32(c->rdi));                                  /* 0001807DE8C4: mov edx, edi */
    SET64(c->rcx, c->rsi);                                       /* 0001807DE8C6: mov rcx, rsi */
    sse_load_ss(&c->xmm[10], rdss((c->rax + 0x4ull)));           /* 0001807DE8C9: movss xmm10, dword ptr [rax + 4] */
    sse_load_ss(&c->xmm[9], rdss((c->rax)));                     /* 0001807DE8CF: movss xmm9, dword ptr [rax] */
    c->xmm[2] = c->xmm[10];                                      /* 0001807DE8D4: movaps xmm2, xmm10 */
    sse_load_ss(&c->xmm[8], rdss((c->rax + 0x8ull)));            /* 0001807DE8D8: movss xmm8, dword ptr [rax + 8] */
    c->xmm[0] = c->xmm[9];                                       /* 0001807DE8DE: movaps xmm0, xmm9 */
    sse_load_ss(&c->xmm[13], rdss((c->rax + 0xCull)));           /* 0001807DE8E2: movss xmm13, dword ptr [rax + 0xc] */
    { XMM _s = c->xmm[12]; c->xmm[0].u64[0] ^= _s.u64[0]; c->xmm[0].u64[1] ^= _s.u64[1]; } /* 0001807DE8E8: xorps xmm0, xmm12 */
    sse_load_ss(&c->xmm[6], rdss((c->rax + 0x14ull)));           /* 0001807DE8EC: movss xmm6, dword ptr [rax + 0x14] */
    c->xmm[14] = c->xmm[10];                                     /* 0001807DE8F1: movaps xmm14, xmm10 */
    sse_load_ss(&c->xmm[7], rdss((c->rax + 0x18ull)));           /* 0001807DE8F5: movss xmm7, dword ptr [rax + 0x18] */
    { XMM _s = c->xmm[12]; c->xmm[6].u64[0] ^= _s.u64[0]; c->xmm[6].u64[1] ^= _s.u64[1]; } /* 0001807DE8FA: xorps xmm6, xmm12 */
    sse_load_ss(&c->xmm[4], rdss((c->rax + 0x10ull)));           /* 0001807DE8FE: movss xmm4, dword ptr [rax + 0x10] */
    { XMM _s = c->xmm[12]; c->xmm[7].u64[0] ^= _s.u64[0]; c->xmm[7].u64[1] ^= _s.u64[1]; } /* 0001807DE903: xorps xmm7, xmm12 */
    SET64(c->rax, rd64((c->rsi)));                               /* 0001807DE907: mov rax, qword ptr [rsi] */
    { XMM _s = c->xmm[12]; c->xmm[4].u64[0] ^= _s.u64[0]; c->xmm[4].u64[1] ^= _s.u64[1]; } /* 0001807DE90A: xorps xmm4, xmm12 */
    wrss((c->rbp + 0x180ull), c->xmm[0].f32[0]);                 /* 0001807DE90E: movss dword ptr [rbp + 0x180], xmm0 */
    { XMM _s = c->xmm[12]; c->xmm[14].u64[0] ^= _s.u64[0]; c->xmm[14].u64[1] ^= _s.u64[1]; } /* 0001807DE916: xorps xmm14, xmm12 */
    c->xmm[0] = c->xmm[10];                                      /* 0001807DE91A: movaps xmm0, xmm10 */
    c->xmm[2].f32[0] = guest_mulss(c->xmm[2].f32[0], c->xmm[4].f32[0]); /* 0001807DE91E: mulss xmm2, xmm4 */
    c->xmm[0].f32[0] = guest_mulss(c->xmm[0].f32[0], c->xmm[7].f32[0]); /* 0001807DE922: mulss xmm0, xmm7 */
    c->xmm[5] = c->xmm[8];                                       /* 0001807DE926: movaps xmm5, xmm8 */
    c->xmm[5].f32[0] = guest_mulss(c->xmm[5].f32[0], c->xmm[6].f32[0]); /* 0001807DE92A: mulss xmm5, xmm6 */
    c->xmm[1] = c->xmm[13];                                      /* 0001807DE92E: movaps xmm1, xmm13 */
    c->xmm[1].f32[0] = guest_mulss(c->xmm[1].f32[0], c->xmm[4].f32[0]); /* 0001807DE932: mulss xmm1, xmm4 */
    c->xmm[3] = c->xmm[9];                                       /* 0001807DE936: movaps xmm3, xmm9 */
    c->xmm[5].f32[0] = c->xmm[5].f32[0] - c->xmm[0].f32[0];      /* 0001807DE93A: subss xmm5, xmm0 */
    c->xmm[3].f32[0] = guest_mulss(c->xmm[3].f32[0], c->xmm[7].f32[0]); /* 0001807DE93E: mulss xmm3, xmm7 */
    c->xmm[0] = c->xmm[8];                                       /* 0001807DE942: movaps xmm0, xmm8 */
    c->xmm[15] = c->xmm[8];                                      /* 0001807DE946: movaps xmm15, xmm8 */
    c->xmm[0].f32[0] = guest_mulss(c->xmm[0].f32[0], c->xmm[4].f32[0]); /* 0001807DE94A: mulss xmm0, xmm4 */
    { XMM _s = c->xmm[12]; c->xmm[15].u64[0] ^= _s.u64[0]; c->xmm[15].u64[1] ^= _s.u64[1]; } /* 0001807DE94E: xorps xmm15, xmm12 */
    c->xmm[5].f32[0] = guest_addss(c->xmm[5].f32[0], c->xmm[1].f32[0]); /* 0001807DE952: addss xmm5, xmm1 */
    c->xmm[11] = c->xmm[9];                                      /* 0001807DE956: movaps xmm11, xmm9 */
    c->xmm[1] = c->xmm[13];                                      /* 0001807DE95A: movaps xmm1, xmm13 */
    c->xmm[12] = c->xmm[8];                                      /* 0001807DE95E: movaps xmm12, xmm8 */
    c->xmm[3].f32[0] = c->xmm[3].f32[0] - c->xmm[0].f32[0];      /* 0001807DE962: subss xmm3, xmm0 */
    c->xmm[1].f32[0] = guest_mulss(c->xmm[1].f32[0], c->xmm[6].f32[0]); /* 0001807DE966: mulss xmm1, xmm6 */
    c->xmm[0] = c->xmm[9];                                       /* 0001807DE96A: movaps xmm0, xmm9 */
    c->xmm[0].f32[0] = guest_mulss(c->xmm[0].f32[0], c->xmm[6].f32[0]); /* 0001807DE96E: mulss xmm0, xmm6 */
    c->xmm[3].f32[0] = guest_addss(c->xmm[3].f32[0], c->xmm[1].f32[0]); /* 0001807DE972: addss xmm3, xmm1 */
    c->xmm[8].f32[0] = guest_mulss(c->xmm[8].f32[0], c->xmm[5].f32[0]); /* 0001807DE976: mulss xmm8, xmm5 */
    c->xmm[2].f32[0] = c->xmm[2].f32[0] - c->xmm[0].f32[0];      /* 0001807DE97B: subss xmm2, xmm0 */
    c->xmm[1] = c->xmm[13];                                      /* 0001807DE97F: movaps xmm1, xmm13 */
    c->xmm[0] = c->xmm[10];                                      /* 0001807DE983: movaps xmm0, xmm10 */
    c->xmm[1].f32[0] = guest_mulss(c->xmm[1].f32[0], c->xmm[7].f32[0]); /* 0001807DE987: mulss xmm1, xmm7 */
    c->xmm[10].f32[0] = guest_mulss(c->xmm[10].f32[0], c->xmm[5].f32[0]); /* 0001807DE98B: mulss xmm10, xmm5 */
    c->xmm[2].f32[0] = guest_addss(c->xmm[2].f32[0], c->xmm[1].f32[0]); /* 0001807DE990: addss xmm2, xmm1 */
    c->xmm[12].f32[0] = guest_mulss(c->xmm[12].f32[0], c->xmm[3].f32[0]); /* 0001807DE994: mulss xmm12, xmm3 */
    c->xmm[9].f32[0] = guest_mulss(c->xmm[9].f32[0], c->xmm[3].f32[0]); /* 0001807DE999: mulss xmm9, xmm3 */
    c->xmm[0].f32[0] = guest_mulss(c->xmm[0].f32[0], c->xmm[2].f32[0]); /* 0001807DE99E: mulss xmm0, xmm2 */
    c->xmm[11].f32[0] = guest_mulss(c->xmm[11].f32[0], c->xmm[2].f32[0]); /* 0001807DE9A2: mulss xmm11, xmm2 */
    c->xmm[10].f32[0] = c->xmm[10].f32[0] - c->xmm[9].f32[0];    /* 0001807DE9A7: subss xmm10, xmm9 */
    c->xmm[12].f32[0] = c->xmm[12].f32[0] - c->xmm[0].f32[0];    /* 0001807DE9AC: subss xmm12, xmm0 */
    c->xmm[11].f32[0] = c->xmm[11].f32[0] - c->xmm[8].f32[0];    /* 0001807DE9B1: subss xmm11, xmm8 */
    c->xmm[0] = c->xmm[10];                                      /* 0001807DE9B6: movaps xmm0, xmm10 */
    c->xmm[0].f32[0] = guest_addss(c->xmm[0].f32[0], c->xmm[7].f32[0]); /* 0001807DE9BA: addss xmm0, xmm7 */
    c->xmm[4].f32[0] = guest_addss(c->xmm[4].f32[0], c->xmm[12].f32[0]); /* 0001807DE9BE: addss xmm4, xmm12 */
    c->xmm[6].f32[0] = guest_addss(c->xmm[6].f32[0], c->xmm[11].f32[0]); /* 0001807DE9C3: addss xmm6, xmm11 */
    c->xmm[10].f32[0] = guest_addss(c->xmm[10].f32[0], c->xmm[0].f32[0]); /* 0001807DE9C8: addss xmm10, xmm0 */
    c->xmm[12].f32[0] = guest_addss(c->xmm[12].f32[0], c->xmm[4].f32[0]); /* 0001807DE9CD: addss xmm12, xmm4 */
    c->xmm[11].f32[0] = guest_addss(c->xmm[11].f32[0], c->xmm[6].f32[0]); /* 0001807DE9D2: addss xmm11, xmm6 */
    { uint64_t _ct = rd64((c->rax + 0x48ull)); push64(c, 0x1807DE9DAull); dispatch(c, _ct); } c->rip = 0x1807DE9DAull; /* 0001807DE9D7: call qword ptr [rax + 0x48] */
    sse_load_ss(&c->xmm[8], rdss((c->rax + 0x18ull)));           /* 0001807DE9DA: movss xmm8, dword ptr [rax + 0x18] */
    sse_load_ss(&c->xmm[2], rdss((c->rax + 0x10ull)));           /* 0001807DE9E0: movss xmm2, dword ptr [rax + 0x10] */
    c->xmm[7] = c->xmm[8];                                       /* 0001807DE9E5: movaps xmm7, xmm8 */
    sse_load_ss(&c->xmm[6], rdss((c->rax + 0x14ull)));           /* 0001807DE9E9: movss xmm6, dword ptr [rax + 0x14] */
    c->xmm[1] = c->xmm[2];                                       /* 0001807DE9EE: movaps xmm1, xmm2 */
    c->xmm[0] = c->xmm[6];                                       /* 0001807DE9F1: movaps xmm0, xmm6 */
    c->xmm[7].f32[0] = guest_mulss(c->xmm[7].f32[0], c->xmm[14].f32[0]); /* 0001807DE9F4: mulss xmm7, xmm14 */
    c->xmm[0].f32[0] = guest_mulss(c->xmm[0].f32[0], c->xmm[15].f32[0]); /* 0001807DE9F9: mulss xmm0, xmm15 */
    c->xmm[5] = c->xmm[2];                                       /* 0001807DE9FE: movaps xmm5, xmm2 */
    c->xmm[1].f32[0] = guest_mulss(c->xmm[1].f32[0], c->xmm[13].f32[0]); /* 0001807DEA01: mulss xmm1, xmm13 */
    c->xmm[7].f32[0] = c->xmm[7].f32[0] - c->xmm[0].f32[0];      /* 0001807DEA06: subss xmm7, xmm0 */
    c->xmm[5].f32[0] = guest_mulss(c->xmm[5].f32[0], c->xmm[15].f32[0]); /* 0001807DEA0A: mulss xmm5, xmm15 */
    c->xmm[0] = c->xmm[8];                                       /* 0001807DEA0F: movaps xmm0, xmm8 */
    c->xmm[7].f32[0] = guest_addss(c->xmm[7].f32[0], c->xmm[1].f32[0]); /* 0001807DEA13: addss xmm7, xmm1 */
    sse_load_ss(&c->xmm[9], rdss((c->rbp + 0x180ull)));          /* 0001807DEA17: movss xmm9, dword ptr [rbp + 0x180] */
    c->xmm[3] = c->xmm[6];                                       /* 0001807DEA20: movaps xmm3, xmm6 */
    c->xmm[0].f32[0] = guest_mulss(c->xmm[0].f32[0], c->xmm[9].f32[0]); /* 0001807DEA23: mulss xmm0, xmm9 */
    c->xmm[1] = c->xmm[6];                                       /* 0001807DEA28: movaps xmm1, xmm6 */
    c->xmm[1].f32[0] = guest_mulss(c->xmm[1].f32[0], c->xmm[13].f32[0]); /* 0001807DEA2B: mulss xmm1, xmm13 */
    c->xmm[5].f32[0] = c->xmm[5].f32[0] - c->xmm[0].f32[0];      /* 0001807DEA30: subss xmm5, xmm0 */
    c->xmm[3].f32[0] = guest_mulss(c->xmm[3].f32[0], c->xmm[9].f32[0]); /* 0001807DEA34: mulss xmm3, xmm9 */
    c->xmm[0] = c->xmm[2];                                       /* 0001807DEA39: movaps xmm0, xmm2 */
    c->xmm[0].f32[0] = guest_mulss(c->xmm[0].f32[0], c->xmm[14].f32[0]); /* 0001807DEA3C: mulss xmm0, xmm14 */
    c->xmm[5].f32[0] = guest_addss(c->xmm[5].f32[0], c->xmm[1].f32[0]); /* 0001807DEA41: addss xmm5, xmm1 */
    c->xmm[1] = c->xmm[8];                                       /* 0001807DEA45: movaps xmm1, xmm8 */
    c->xmm[1].f32[0] = guest_mulss(c->xmm[1].f32[0], c->xmm[13].f32[0]); /* 0001807DEA49: mulss xmm1, xmm13 */
    c->xmm[3].f32[0] = c->xmm[3].f32[0] - c->xmm[0].f32[0];      /* 0001807DEA4E: subss xmm3, xmm0 */
    c->xmm[0] = c->xmm[15];                                      /* 0001807DEA52: movaps xmm0, xmm15 */
    c->xmm[0].f32[0] = guest_mulss(c->xmm[0].f32[0], c->xmm[5].f32[0]); /* 0001807DEA56: mulss xmm0, xmm5 */
    c->xmm[3].f32[0] = guest_addss(c->xmm[3].f32[0], c->xmm[1].f32[0]); /* 0001807DEA5A: addss xmm3, xmm1 */
    c->xmm[1] = c->xmm[9];                                       /* 0001807DEA5E: movaps xmm1, xmm9 */
    c->xmm[1].f32[0] = guest_mulss(c->xmm[1].f32[0], c->xmm[5].f32[0]); /* 0001807DEA62: mulss xmm1, xmm5 */
    sse_load_ss(&c->xmm[5], rdss((c->rax)));                     /* 0001807DEA66: movss xmm5, dword ptr [rax] */
    c->xmm[4] = c->xmm[3];                                       /* 0001807DEA6A: movaps xmm4, xmm3 */
    c->xmm[3].f32[0] = guest_mulss(c->xmm[3].f32[0], c->xmm[9].f32[0]); /* 0001807DEA6D: mulss xmm3, xmm9 */
    c->xmm[4].f32[0] = guest_mulss(c->xmm[4].f32[0], c->xmm[14].f32[0]); /* 0001807DEA72: mulss xmm4, xmm14 */
    c->xmm[4].f32[0] = c->xmm[4].f32[0] - c->xmm[0].f32[0];      /* 0001807DEA77: subss xmm4, xmm0 */
    c->xmm[0] = c->xmm[14];                                      /* 0001807DEA7B: movaps xmm0, xmm14 */
    c->xmm[0].f32[0] = guest_mulss(c->xmm[0].f32[0], c->xmm[7].f32[0]); /* 0001807DEA7F: mulss xmm0, xmm7 */
    c->xmm[1].f32[0] = c->xmm[1].f32[0] - c->xmm[0].f32[0];      /* 0001807DEA83: subss xmm1, xmm0 */
    c->xmm[0] = c->xmm[14];                                      /* 0001807DEA87: movaps xmm0, xmm14 */
    c->xmm[2].f32[0] = guest_addss(c->xmm[2].f32[0], c->xmm[4].f32[0]); /* 0001807DEA8B: addss xmm2, xmm4 */
    c->xmm[8].f32[0] = guest_addss(c->xmm[8].f32[0], c->xmm[1].f32[0]); /* 0001807DEA8F: addss xmm8, xmm1 */
    c->xmm[4].f32[0] = guest_addss(c->xmm[4].f32[0], c->xmm[2].f32[0]); /* 0001807DEA94: addss xmm4, xmm2 */
    c->xmm[2] = c->xmm[15];                                      /* 0001807DEA98: movaps xmm2, xmm15 */
    c->xmm[2].f32[0] = guest_mulss(c->xmm[2].f32[0], c->xmm[7].f32[0]); /* 0001807DEA9C: mulss xmm2, xmm7 */
    sse_load_ss(&c->xmm[7], rdss((c->rax + 0xCull)));            /* 0001807DEAA0: movss xmm7, dword ptr [rax + 0xc] */
    c->xmm[1].f32[0] = guest_addss(c->xmm[1].f32[0], c->xmm[8].f32[0]); /* 0001807DEAA5: addss xmm1, xmm8 */
    c->xmm[8] = c->xmm[13];                                      /* 0001807DEAAA: movaps xmm8, xmm13 */
    c->xmm[2].f32[0] = c->xmm[2].f32[0] - c->xmm[3].f32[0];      /* 0001807DEAAE: subss xmm2, xmm3 */
    c->xmm[8].f32[0] = guest_mulss(c->xmm[8].f32[0], c->xmm[7].f32[0]); /* 0001807DEAB2: mulss xmm8, xmm7 */
    c->xmm[3] = c->xmm[14];                                      /* 0001807DEAB7: movaps xmm3, xmm14 */
    c->xmm[12].f32[0] = guest_addss(c->xmm[12].f32[0], c->xmm[4].f32[0]); /* 0001807DEABB: addss xmm12, xmm4 */
    sse_load_ss(&c->xmm[4], rdss((c->rax + 0x4ull)));            /* 0001807DEAC0: movss xmm4, dword ptr [rax + 4] */
    c->xmm[0].f32[0] = guest_mulss(c->xmm[0].f32[0], c->xmm[4].f32[0]); /* 0001807DEAC5: mulss xmm0, xmm4 */
    c->xmm[10].f32[0] = guest_addss(c->xmm[10].f32[0], c->xmm[1].f32[0]); /* 0001807DEAC9: addss xmm10, xmm1 */
    c->xmm[6].f32[0] = guest_addss(c->xmm[6].f32[0], c->xmm[2].f32[0]); /* 0001807DEACE: addss xmm6, xmm2 */
    c->xmm[1] = c->xmm[15];                                      /* 0001807DEAD2: movaps xmm1, xmm15 */
    wrss((c->rbp + 0x58ull), c->xmm[10].f32[0]);                 /* 0001807DEAD6: movss dword ptr [rbp + 0x58], xmm10 */
    c->xmm[2].f32[0] = guest_addss(c->xmm[2].f32[0], c->xmm[6].f32[0]); /* 0001807DEADC: addss xmm2, xmm6 */
    sse_load_ss(&c->xmm[6], rdss((c->rax + 0x8ull)));            /* 0001807DEAE0: movss xmm6, dword ptr [rax + 8] */
    c->xmm[1].f32[0] = guest_mulss(c->xmm[1].f32[0], c->xmm[6].f32[0]); /* 0001807DEAE5: mulss xmm1, xmm6 */
    c->xmm[3].f32[0] = guest_mulss(c->xmm[3].f32[0], c->xmm[6].f32[0]); /* 0001807DEAE9: mulss xmm3, xmm6 */
    c->xmm[11].f32[0] = guest_addss(c->xmm[11].f32[0], c->xmm[2].f32[0]); /* 0001807DEAED: addss xmm11, xmm2 */
    c->xmm[2] = c->xmm[9];                                       /* 0001807DEAF2: movaps xmm2, xmm9 */
    c->xmm[2].f32[0] = guest_mulss(c->xmm[2].f32[0], c->xmm[5].f32[0]); /* 0001807DEAF6: mulss xmm2, xmm5 */
    c->xmm[2].f32[0] = guest_addss(c->xmm[2].f32[0], c->xmm[0].f32[0]); /* 0001807DEAFA: addss xmm2, xmm0 */
    c->xmm[0] = c->xmm[15];                                      /* 0001807DEAFE: movaps xmm0, xmm15 */
    c->xmm[0].f32[0] = guest_mulss(c->xmm[0].f32[0], c->xmm[4].f32[0]); /* 0001807DEB02: mulss xmm0, xmm4 */
    c->xmm[2].f32[0] = guest_addss(c->xmm[2].f32[0], c->xmm[1].f32[0]); /* 0001807DEB06: addss xmm2, xmm1 */
    c->xmm[1] = c->xmm[13];                                      /* 0001807DEB0A: movaps xmm1, xmm13 */
    c->xmm[3].f32[0] = c->xmm[3].f32[0] - c->xmm[0].f32[0];      /* 0001807DEB0E: subss xmm3, xmm0 */
    c->xmm[1].f32[0] = guest_mulss(c->xmm[1].f32[0], c->xmm[5].f32[0]); /* 0001807DEB12: mulss xmm1, xmm5 */
    c->xmm[0] = c->xmm[9];                                       /* 0001807DEB16: movaps xmm0, xmm9 */
    c->xmm[0].f32[0] = guest_mulss(c->xmm[0].f32[0], c->xmm[7].f32[0]); /* 0001807DEB1A: mulss xmm0, xmm7 */
    c->xmm[8].f32[0] = c->xmm[8].f32[0] - c->xmm[2].f32[0];      /* 0001807DEB1E: subss xmm8, xmm2 */
    c->xmm[2] = c->xmm[15];                                      /* 0001807DEB23: movaps xmm2, xmm15 */
    c->xmm[3].f32[0] = guest_addss(c->xmm[3].f32[0], c->xmm[1].f32[0]); /* 0001807DEB27: addss xmm3, xmm1 */
    c->xmm[2].f32[0] = guest_mulss(c->xmm[2].f32[0], c->xmm[5].f32[0]); /* 0001807DEB2B: mulss xmm2, xmm5 */
    c->xmm[1] = c->xmm[13];                                      /* 0001807DEB2F: movaps xmm1, xmm13 */
    c->xmm[15].f32[0] = guest_mulss(c->xmm[15].f32[0], c->xmm[7].f32[0]); /* 0001807DEB33: mulss xmm15, xmm7 */
    c->xmm[1].f32[0] = guest_mulss(c->xmm[1].f32[0], c->xmm[4].f32[0]); /* 0001807DEB38: mulss xmm1, xmm4 */
    c->xmm[3].f32[0] = guest_addss(c->xmm[3].f32[0], c->xmm[0].f32[0]); /* 0001807DEB3C: addss xmm3, xmm0 */
    c->xmm[13].f32[0] = guest_mulss(c->xmm[13].f32[0], c->xmm[6].f32[0]); /* 0001807DEB40: mulss xmm13, xmm6 */
    c->xmm[0] = c->xmm[9];                                       /* 0001807DEB45: movaps xmm0, xmm9 */
    c->xmm[9].f32[0] = guest_mulss(c->xmm[9].f32[0], c->xmm[4].f32[0]); /* 0001807DEB49: mulss xmm9, xmm4 */
    c->xmm[0].f32[0] = guest_mulss(c->xmm[0].f32[0], c->xmm[6].f32[0]); /* 0001807DEB4E: mulss xmm0, xmm6 */
    c->xmm[2].f32[0] = c->xmm[2].f32[0] - c->xmm[0].f32[0];      /* 0001807DEB52: subss xmm2, xmm0 */
    c->xmm[0] = c->xmm[14];                                      /* 0001807DEB56: movaps xmm0, xmm14 */
    c->xmm[14].f32[0] = guest_mulss(c->xmm[14].f32[0], c->xmm[5].f32[0]); /* 0001807DEB5A: mulss xmm14, xmm5 */
    c->xmm[0].f32[0] = guest_mulss(c->xmm[0].f32[0], c->xmm[7].f32[0]); /* 0001807DEB5F: mulss xmm0, xmm7 */
    c->xmm[9].f32[0] = c->xmm[9].f32[0] - c->xmm[14].f32[0];     /* 0001807DEB63: subss xmm9, xmm14 */
    c->xmm[2].f32[0] = guest_addss(c->xmm[2].f32[0], c->xmm[1].f32[0]); /* 0001807DEB68: addss xmm2, xmm1 */
    c->xmm[9].f32[0] = guest_addss(c->xmm[9].f32[0], c->xmm[13].f32[0]); /* 0001807DEB6C: addss xmm9, xmm13 */
    c->xmm[2].f32[0] = guest_addss(c->xmm[2].f32[0], c->xmm[0].f32[0]); /* 0001807DEB71: addss xmm2, xmm0 */
    SET32(c->rax, rd32((c->rbp + 0x58ull)));                     /* 0001807DEB75: mov eax, dword ptr [rbp + 0x58] */
    c->xmm[9].f32[0] = guest_addss(c->xmm[9].f32[0], c->xmm[15].f32[0]); /* 0001807DEB78: addss xmm9, xmm15 */
    wr32((c->rsp + 0x60ull), (uint32_t)(R32(c->rax)));           /* 0001807DEB7D: mov dword ptr [rsp + 0x60], eax */
    SET64(c->r8, (c->rsp + 0x48ull));                            /* 0001807DEB81: lea r8, [rsp + 0x48] */
    SET64(c->rax, rd64((c->rsi)));                               /* 0001807DEB86: mov rax, qword ptr [rsi] */
    c->xmm[0] = c->xmm[12];                                      /* 0001807DEB89: movaps xmm0, xmm12 */
    { XMM _d = c->xmm[0], _s = c->xmm[11]; c->xmm[0].u32[0] = _d.u32[0]; c->xmm[0].u32[1] = _s.u32[0]; c->xmm[0].u32[2] = _d.u32[1]; c->xmm[0].u32[3] = _s.u32[1]; } /* 0001807DEB8D: unpcklps xmm0, xmm11 */
    SET32(c->rdx, R32(c->rdi));                                  /* 0001807DEB91: mov edx, edi */
    SET64(c->rcx, c->rsi);                                       /* 0001807DEB93: mov rcx, rsi */
    wrss((c->rsp + 0x48ull), c->xmm[3].f32[0]);                  /* 0001807DEB96: movss dword ptr [rsp + 0x48], xmm3 */
    wrss((c->rsp + 0x50ull), c->xmm[9].f32[0]);                  /* 0001807DEB9C: movss dword ptr [rsp + 0x50], xmm9 */
    wrss((c->rsp + 0x4Cull), c->xmm[2].f32[0]);                  /* 0001807DEBA3: movss dword ptr [rsp + 0x4c], xmm2 */
    wrss((c->rsp + 0x54ull), c->xmm[8].f32[0]);                  /* 0001807DEBA9: movss dword ptr [rsp + 0x54], xmm8 */
    wrsd((c->rsp + 0x58ull), c->xmm[0].f64[0]);                  /* 0001807DEBB0: movsd qword ptr [rsp + 0x58], xmm0 */
    { uint64_t _ct = rd64((c->rax + 0x10ull)); push64(c, 0x1807DEBB9ull); dispatch(c, _ct); } c->rip = 0x1807DEBB9ull; /* 0001807DEBB6: call qword ptr [rax + 0x10] */
    flags_sub(c, R32(c->r12), R32(c->rbx), 4);                   /* 0001807DEBB9: cmp r12d, ebx */
    if (c->zf) { dispatch(c, 0x1807DD9F0ull); return; }          /* 0001807DEBBC: je 0x1807dd9f0 */
    SET64(c->r15, rd64((c->r14 + 0x8ull)));                      /* 0001807DEBC2: mov r15, qword ptr [r14 + 8] */
    flags_logicz(c, c->r15 & c->r15, 8);                         /* 0001807DEBC6: test r15, r15 */
    if (c->zf) { dispatch(c, 0x1807DD9F0ull); return; }          /* 0001807DEBC9: je 0x1807dd9f0 */
    SET64(c->rax, rd64((c->r14)));                               /* 0001807DEBCF: mov rax, qword ptr [r14] */
    SET64(c->rcx, c->r15);                                       /* 0001807DEBD2: mov rcx, r15 */
    SET64(c->rbx, rd64((c->rax + 0x10ull)));                     /* 0001807DEBD5: mov rbx, qword ptr [rax + 0x10] */
    SET64(c->rax, rd64((c->r15)));                               /* 0001807DEBD9: mov rax, qword ptr [r15] */
    { uint64_t _ct = rd64((c->rax + 0x8ull)); push64(c, 0x1807DEBDFull); dispatch(c, _ct); } c->rip = 0x1807DEBDFull; /* 0001807DEBDC: call qword ptr [rax + 8] */
    SET64(c->r9, rd64((c->r15 + 0x18ull)));                      /* 0001807DEBDF: mov r9, qword ptr [r15 + 0x18] */
    SET32(c->r10, R32(c->rax));                                  /* 0001807DEBE3: mov r10d, eax */
    SET64(c->rax, rd64((c->r15 + 0x10ull)));                     /* 0001807DEBE6: mov rax, qword ptr [r15 + 0x10] */
    flags_sub(c, R32(c->rdi), R32(c->r10), 4);                   /* 0001807DEBEA: cmp edi, r10d */
    if (!c->cf) { dispatch(c, 0x1807DD9F0ull); return; }         /* 0001807DEBED: jae 0x1807dd9f0 */
    SET32(c->rcx, R32(c->rdi));                                  /* 0001807DEBF3: mov ecx, edi */
    SET64(c->rdx, (c->rax + 0x14ull));                           /* 0001807DEBF5: lea rdx, [rax + 0x14] */
    { uint64_t _hi, _lo = muls64_128((int64_t)(c->rcx), (int64_t)(0x1Cull), &_hi); /* 0001807DEBF9: imul rcx, rcx, 0x1c */
      SET64(c->rcx, _lo);                                        /* 0001807DEBF9: imul rcx, rcx, 0x1c */
      c->cf=c->of=(_hi != (((int64_t)_lo < 0) ? ~(uint64_t)0 : (uint64_t)0)); } /* 0001807DEBF9: imul rcx, rcx, 0x1c */
    SET64(c->r8, c->r9);                                         /* 0001807DEBFD: mov r8, r9 */
    SET64(c->rdx, flags_add(c, c->rdx, c->rcx, 8));              /* 0001807DEC00: add rdx, rcx */
    SET64(c->r8, flags_sub(c, c->r8, c->rax, 8));                /* 0001807DEC03: sub r8, rax */
    /* nop */                                                    /* 0001807DEC06: nop word ptr [rax + rax] */
L_0001807DEC10:
    c->rip = 0x1807DEC10ull;
    sse_load_ss(&c->xmm[7], rdss((c->rdx + 0x4ull)));            /* 0001807DEC10: movss xmm7, dword ptr [rdx + 4] */
    sse_load_ss(&c->xmm[5], rdss((c->rdx)));                     /* 0001807DEC15: movss xmm5, dword ptr [rdx] */
    c->xmm[6] = c->xmm[7];                                       /* 0001807DEC19: movaps xmm6, xmm7 */
    sse_load_ss(&c->xmm[4], rdss((c->rdx + (int64_t)(-4))));     /* 0001807DEC1C: movss xmm4, dword ptr [rdx - 4] */
    c->xmm[0] = c->xmm[5];                                       /* 0001807DEC21: movaps xmm0, xmm5 */
    sse_load_ss(&c->xmm[8], rdss((c->rdx + (int64_t)(-16))));    /* 0001807DEC24: movss xmm8, dword ptr [rdx - 0x10] */
    c->xmm[1] = c->xmm[4];                                       /* 0001807DEC2A: movaps xmm1, xmm4 */
    c->xmm[3] = c->xmm[4];                                       /* 0001807DEC2D: movaps xmm3, xmm4 */
    SET64(c->rax, (uint64_t)(int64_t)(int32_t)(R32(c->rdi)));    /* 0001807DEC30: movsxd rax, edi */
    { uint64_t _hi, _lo = muls64_128((int64_t)(c->rax), (int64_t)(0xA8ull), &_hi); /* 0001807DEC33: imul rcx, rax, 0xa8 */
      SET64(c->rcx, _lo);                                        /* 0001807DEC33: imul rcx, rax, 0xa8 */
      c->cf=c->of=(_hi != (((int64_t)_lo < 0) ? ~(uint64_t)0 : (uint64_t)0)); } /* 0001807DEC33: imul rcx, rax, 0xa8 */
    c->xmm[2] = c->xmm[5];                                       /* 0001807DEC3A: movaps xmm2, xmm5 */
    SET64(c->rax, rd64((c->rbx + 0x8ull)));                      /* 0001807DEC3D: mov rax, qword ptr [rbx + 8] */
    SET32(c->rax, (uint64_t)(int32_t)(int16_t)(rd16((c->rcx + c->rax*1 + 0x18ull)))); /* 0001807DEC41: movsx eax, word ptr [rcx + rax + 0x18] */
    { uint64_t _hi, _lo = muls64_128((int64_t)(c->rax), (int64_t)(0x1Cull), &_hi); /* 0001807DEC46: imul rcx, rax, 0x1c */
      SET64(c->rcx, _lo);                                        /* 0001807DEC46: imul rcx, rax, 0x1c */
      c->cf=c->of=(_hi != (((int64_t)_lo < 0) ? ~(uint64_t)0 : (uint64_t)0)); } /* 0001807DEC46: imul rcx, rax, 0x1c */
    SET64(c->rcx, flags_add(c, c->rcx, c->r9, 8));               /* 0001807DEC4A: add rcx, r9 */
    sse_load_ss(&c->xmm[12], rdss((c->rcx + 0x4ull)));           /* 0001807DEC4D: movss xmm12, dword ptr [rcx + 4] */
    sse_load_ss(&c->xmm[14], rdss((c->rcx + 0x8ull)));           /* 0001807DEC53: movss xmm14, dword ptr [rcx + 8] */
    c->xmm[10] = c->xmm[12];                                     /* 0001807DEC59: movaps xmm10, xmm12 */
    sse_load_ss(&c->xmm[11], rdss((c->rcx)));                    /* 0001807DEC5D: movss xmm11, dword ptr [rcx] */
    c->xmm[9] = c->xmm[14];                                      /* 0001807DEC62: movaps xmm9, xmm14 */
    sse_load_ss(&c->xmm[13], rdss((c->rcx + 0xCull)));           /* 0001807DEC66: movss xmm13, dword ptr [rcx + 0xc] */
    c->xmm[0].f32[0] = guest_mulss(c->xmm[0].f32[0], c->xmm[14].f32[0]); /* 0001807DEC6C: mulss xmm0, xmm14 */
    c->xmm[1].f32[0] = guest_mulss(c->xmm[1].f32[0], c->xmm[13].f32[0]); /* 0001807DEC71: mulss xmm1, xmm13 */
    c->xmm[2].f32[0] = guest_mulss(c->xmm[2].f32[0], c->xmm[11].f32[0]); /* 0001807DEC76: mulss xmm2, xmm11 */
    c->xmm[3].f32[0] = guest_mulss(c->xmm[3].f32[0], c->xmm[14].f32[0]); /* 0001807DEC7B: mulss xmm3, xmm14 */
    c->xmm[6].f32[0] = guest_mulss(c->xmm[6].f32[0], c->xmm[12].f32[0]); /* 0001807DEC80: mulss xmm6, xmm12 */
    c->xmm[6].f32[0] = c->xmm[6].f32[0] - c->xmm[0].f32[0];      /* 0001807DEC85: subss xmm6, xmm0 */
    c->xmm[0] = c->xmm[7];                                       /* 0001807DEC89: movaps xmm0, xmm7 */
    c->xmm[0].f32[0] = guest_mulss(c->xmm[0].f32[0], c->xmm[11].f32[0]); /* 0001807DEC8C: mulss xmm0, xmm11 */
    c->xmm[3].f32[0] = c->xmm[3].f32[0] - c->xmm[0].f32[0];      /* 0001807DEC91: subss xmm3, xmm0 */
    c->xmm[0] = c->xmm[4];                                       /* 0001807DEC95: movaps xmm0, xmm4 */
    c->xmm[6].f32[0] = guest_addss(c->xmm[6].f32[0], c->xmm[1].f32[0]); /* 0001807DEC98: addss xmm6, xmm1 */
    c->xmm[0].f32[0] = guest_mulss(c->xmm[0].f32[0], c->xmm[12].f32[0]); /* 0001807DEC9C: mulss xmm0, xmm12 */
    c->xmm[1] = c->xmm[5];                                       /* 0001807DECA1: movaps xmm1, xmm5 */
    c->xmm[1].f32[0] = guest_mulss(c->xmm[1].f32[0], c->xmm[13].f32[0]); /* 0001807DECA4: mulss xmm1, xmm13 */
    c->xmm[2].f32[0] = c->xmm[2].f32[0] - c->xmm[0].f32[0];      /* 0001807DECA9: subss xmm2, xmm0 */
    c->xmm[9].f32[0] = guest_mulss(c->xmm[9].f32[0], c->xmm[6].f32[0]); /* 0001807DECAD: mulss xmm9, xmm6 */
    c->xmm[3].f32[0] = guest_addss(c->xmm[3].f32[0], c->xmm[1].f32[0]); /* 0001807DECB2: addss xmm3, xmm1 */
    c->xmm[0] = c->xmm[14];                                      /* 0001807DECB6: movaps xmm0, xmm14 */
    c->xmm[1] = c->xmm[7];                                       /* 0001807DECBA: movaps xmm1, xmm7 */
    c->xmm[1].f32[0] = guest_mulss(c->xmm[1].f32[0], c->xmm[13].f32[0]); /* 0001807DECBD: mulss xmm1, xmm13 */
    c->xmm[0].f32[0] = guest_mulss(c->xmm[0].f32[0], c->xmm[3].f32[0]); /* 0001807DECC2: mulss xmm0, xmm3 */
    c->xmm[2].f32[0] = guest_addss(c->xmm[2].f32[0], c->xmm[1].f32[0]); /* 0001807DECC6: addss xmm2, xmm1 */
    c->xmm[1] = c->xmm[11];                                      /* 0001807DECCA: movaps xmm1, xmm11 */
    c->xmm[1].f32[0] = guest_mulss(c->xmm[1].f32[0], c->xmm[3].f32[0]); /* 0001807DECCE: mulss xmm1, xmm3 */
    c->xmm[10].f32[0] = guest_mulss(c->xmm[10].f32[0], c->xmm[2].f32[0]); /* 0001807DECD2: mulss xmm10, xmm2 */
    c->xmm[10].f32[0] = c->xmm[10].f32[0] - c->xmm[0].f32[0];    /* 0001807DECD7: subss xmm10, xmm0 */
    c->xmm[0] = c->xmm[11];                                      /* 0001807DECDC: movaps xmm0, xmm11 */
    c->xmm[0].f32[0] = guest_mulss(c->xmm[0].f32[0], c->xmm[2].f32[0]); /* 0001807DECE0: mulss xmm0, xmm2 */
    c->xmm[9].f32[0] = c->xmm[9].f32[0] - c->xmm[0].f32[0];      /* 0001807DECE4: subss xmm9, xmm0 */
    c->xmm[0] = c->xmm[12];                                      /* 0001807DECE9: movaps xmm0, xmm12 */
    c->xmm[0].f32[0] = guest_mulss(c->xmm[0].f32[0], c->xmm[6].f32[0]); /* 0001807DECED: mulss xmm0, xmm6 */
    c->xmm[4].f32[0] = guest_addss(c->xmm[4].f32[0], c->xmm[10].f32[0]); /* 0001807DECF1: addss xmm4, xmm10 */
    sse_load_ss(&c->xmm[6], rdss((c->rdx + (int64_t)(-8))));     /* 0001807DECF6: movss xmm6, dword ptr [rdx - 8] */
    c->xmm[1].f32[0] = c->xmm[1].f32[0] - c->xmm[0].f32[0];      /* 0001807DECFB: subss xmm1, xmm0 */
    c->xmm[0] = c->xmm[8];                                       /* 0001807DECFF: movaps xmm0, xmm8 */
    c->xmm[5].f32[0] = guest_addss(c->xmm[5].f32[0], c->xmm[9].f32[0]); /* 0001807DED03: addss xmm5, xmm9 */
    c->xmm[0].f32[0] = guest_mulss(c->xmm[0].f32[0], c->xmm[12].f32[0]); /* 0001807DED08: mulss xmm0, xmm12 */
    c->xmm[10].f32[0] = guest_addss(c->xmm[10].f32[0], c->xmm[4].f32[0]); /* 0001807DED0D: addss xmm10, xmm4 */
    sse_load_ss(&c->xmm[4], rdss((c->rdx + (int64_t)(-20))));    /* 0001807DED12: movss xmm4, dword ptr [rdx - 0x14] */
    c->xmm[2] = c->xmm[4];                                       /* 0001807DED17: movaps xmm2, xmm4 */
    c->xmm[7].f32[0] = guest_addss(c->xmm[7].f32[0], c->xmm[1].f32[0]); /* 0001807DED1A: addss xmm7, xmm1 */
    c->xmm[2].f32[0] = guest_mulss(c->xmm[2].f32[0], c->xmm[11].f32[0]); /* 0001807DED1E: mulss xmm2, xmm11 */
    c->xmm[9].f32[0] = guest_addss(c->xmm[9].f32[0], c->xmm[5].f32[0]); /* 0001807DED23: addss xmm9, xmm5 */
    sse_load_ss(&c->xmm[5], rdss((c->rdx + (int64_t)(-12))));    /* 0001807DED28: movss xmm5, dword ptr [rdx - 0xc] */
    c->xmm[10].f32[0] = guest_addss(c->xmm[10].f32[0], rdss((c->rcx + 0x10ull))); /* 0001807DED2D: addss xmm10, dword ptr [rcx + 0x10] */
    c->xmm[2].f32[0] = guest_addss(c->xmm[2].f32[0], c->xmm[0].f32[0]); /* 0001807DED33: addss xmm2, xmm0 */
    c->xmm[3] = c->xmm[5];                                       /* 0001807DED37: movaps xmm3, xmm5 */
    c->xmm[1].f32[0] = guest_addss(c->xmm[1].f32[0], c->xmm[7].f32[0]); /* 0001807DED3A: addss xmm1, xmm7 */
    c->xmm[3].f32[0] = guest_mulss(c->xmm[3].f32[0], c->xmm[12].f32[0]); /* 0001807DED3E: mulss xmm3, xmm12 */
    c->xmm[7] = c->xmm[6];                                       /* 0001807DED43: movaps xmm7, xmm6 */
    c->xmm[0] = c->xmm[8];                                       /* 0001807DED46: movaps xmm0, xmm8 */
    c->xmm[9].f32[0] = guest_addss(c->xmm[9].f32[0], rdss((c->rcx + 0x14ull))); /* 0001807DED4A: addss xmm9, dword ptr [rcx + 0x14] */
    c->xmm[7].f32[0] = guest_mulss(c->xmm[7].f32[0], c->xmm[13].f32[0]); /* 0001807DED50: mulss xmm7, xmm13 */
    c->xmm[1].f32[0] = guest_addss(c->xmm[1].f32[0], rdss((c->rcx + 0x18ull))); /* 0001807DED55: addss xmm1, dword ptr [rcx + 0x18] */
    c->xmm[0].f32[0] = guest_mulss(c->xmm[0].f32[0], c->xmm[14].f32[0]); /* 0001807DED5A: mulss xmm0, xmm14 */
    wrss((c->rbp + 0x64ull), c->xmm[1].f32[0]);                  /* 0001807DED5F: movss dword ptr [rbp + 0x64], xmm1 */
    c->xmm[1] = c->xmm[5];                                       /* 0001807DED64: movaps xmm1, xmm5 */
    c->xmm[1].f32[0] = guest_mulss(c->xmm[1].f32[0], c->xmm[14].f32[0]); /* 0001807DED67: mulss xmm1, xmm14 */
    c->xmm[2].f32[0] = guest_addss(c->xmm[2].f32[0], c->xmm[1].f32[0]); /* 0001807DED6C: addss xmm2, xmm1 */
    c->xmm[7].f32[0] = c->xmm[7].f32[0] - c->xmm[2].f32[0];      /* 0001807DED70: subss xmm7, xmm2 */
    SET32(c->rax, rd32((c->rbp + 0x64ull)));                     /* 0001807DED74: mov eax, dword ptr [rbp + 0x64] */
    c->xmm[3].f32[0] = c->xmm[3].f32[0] - c->xmm[0].f32[0];      /* 0001807DED77: subss xmm3, xmm0 */
    c->xmm[1] = c->xmm[4];                                       /* 0001807DED7B: movaps xmm1, xmm4 */
    wrss((c->r8 + c->rdx*1 + (int64_t)(-8)), c->xmm[7].f32[0]);  /* 0001807DED7E: movss dword ptr [r8 + rdx - 8], xmm7 */
    c->xmm[1].f32[0] = guest_mulss(c->xmm[1].f32[0], c->xmm[13].f32[0]); /* 0001807DED85: mulss xmm1, xmm13 */
    c->xmm[0] = c->xmm[6];                                       /* 0001807DED8A: movaps xmm0, xmm6 */
    SET32(c->rdi, flags_incs(c, R32(c->rdi), 4));                /* 0001807DED8D: inc edi */
    c->xmm[0].f32[0] = guest_mulss(c->xmm[0].f32[0], c->xmm[11].f32[0]); /* 0001807DED8F: mulss xmm0, xmm11 */
    c->xmm[2] = c->xmm[4];                                       /* 0001807DED94: movaps xmm2, xmm4 */
    c->xmm[3].f32[0] = guest_addss(c->xmm[3].f32[0], c->xmm[1].f32[0]); /* 0001807DED97: addss xmm3, xmm1 */
    c->xmm[2].f32[0] = guest_mulss(c->xmm[2].f32[0], c->xmm[14].f32[0]); /* 0001807DED9B: mulss xmm2, xmm14 */
    c->xmm[1] = c->xmm[8];                                       /* 0001807DEDA0: movaps xmm1, xmm8 */
    c->xmm[4].f32[0] = guest_mulss(c->xmm[4].f32[0], c->xmm[12].f32[0]); /* 0001807DEDA4: mulss xmm4, xmm12 */
    c->xmm[8].f32[0] = guest_mulss(c->xmm[8].f32[0], c->xmm[11].f32[0]); /* 0001807DEDA9: mulss xmm8, xmm11 */
    c->xmm[3].f32[0] = guest_addss(c->xmm[3].f32[0], c->xmm[0].f32[0]); /* 0001807DEDAE: addss xmm3, xmm0 */
    c->xmm[1].f32[0] = guest_mulss(c->xmm[1].f32[0], c->xmm[13].f32[0]); /* 0001807DEDB2: mulss xmm1, xmm13 */
    c->xmm[0] = c->xmm[5];                                       /* 0001807DEDB7: movaps xmm0, xmm5 */
    c->xmm[8].f32[0] = c->xmm[8].f32[0] - c->xmm[4].f32[0];      /* 0001807DEDBA: subss xmm8, xmm4 */
    c->xmm[5].f32[0] = guest_mulss(c->xmm[5].f32[0], c->xmm[13].f32[0]); /* 0001807DEDBF: mulss xmm5, xmm13 */
    c->xmm[0].f32[0] = guest_mulss(c->xmm[0].f32[0], c->xmm[11].f32[0]); /* 0001807DEDC4: mulss xmm0, xmm11 */
    wrss((c->r8 + c->rdx*1 + (int64_t)(-20)), c->xmm[3].f32[0]); /* 0001807DEDC9: movss dword ptr [r8 + rdx - 0x14], xmm3 */
    c->xmm[8].f32[0] = guest_addss(c->xmm[8].f32[0], c->xmm[5].f32[0]); /* 0001807DEDD0: addss xmm8, xmm5 */
    c->xmm[2].f32[0] = c->xmm[2].f32[0] - c->xmm[0].f32[0];      /* 0001807DEDD5: subss xmm2, xmm0 */
    c->xmm[0] = c->xmm[6];                                       /* 0001807DEDD9: movaps xmm0, xmm6 */
    c->xmm[0].f32[0] = guest_mulss(c->xmm[0].f32[0], c->xmm[12].f32[0]); /* 0001807DEDDC: mulss xmm0, xmm12 */
    c->xmm[6].f32[0] = guest_mulss(c->xmm[6].f32[0], c->xmm[14].f32[0]); /* 0001807DEDE1: mulss xmm6, xmm14 */
    c->xmm[2].f32[0] = guest_addss(c->xmm[2].f32[0], c->xmm[1].f32[0]); /* 0001807DEDE6: addss xmm2, xmm1 */
    c->xmm[8].f32[0] = guest_addss(c->xmm[8].f32[0], c->xmm[6].f32[0]); /* 0001807DEDEA: addss xmm8, xmm6 */
    c->xmm[2].f32[0] = guest_addss(c->xmm[2].f32[0], c->xmm[0].f32[0]); /* 0001807DEDEF: addss xmm2, xmm0 */
    c->xmm[0] = c->xmm[10];                                      /* 0001807DEDF3: movaps xmm0, xmm10 */
    { XMM _d = c->xmm[0], _s = c->xmm[9]; c->xmm[0].u32[0] = _d.u32[0]; c->xmm[0].u32[1] = _s.u32[0]; c->xmm[0].u32[2] = _d.u32[1]; c->xmm[0].u32[3] = _s.u32[1]; } /* 0001807DEDF7: unpcklps xmm0, xmm9 */
    wrss((c->r8 + c->rdx*1 + (int64_t)(-12)), c->xmm[8].f32[0]); /* 0001807DEDFB: movss dword ptr [r8 + rdx - 0xc], xmm8 */
    wrss((c->r8 + c->rdx*1 + (int64_t)(-16)), c->xmm[2].f32[0]); /* 0001807DEE02: movss dword ptr [r8 + rdx - 0x10], xmm2 */
    wrsd((c->r8 + c->rdx*1 + (int64_t)(-4)), c->xmm[0].f64[0]);  /* 0001807DEE09: movsd qword ptr [r8 + rdx - 4], xmm0 */
    wr32((c->r8 + c->rdx*1 + 0x4ull), (uint32_t)(R32(c->rax)));  /* 0001807DEE10: mov dword ptr [r8 + rdx + 4], eax */
    SET64(c->rdx, flags_add(c, c->rdx, 0x1Cull, 8));             /* 0001807DEE15: add rdx, 0x1c */
    flags_sub(c, R32(c->rdi), R32(c->r10), 4);                   /* 0001807DEE19: cmp edi, r10d */
    if (c->cf) goto L_0001807DEC10;                              /* 0001807DEE1C: jb 0x1807dec10 */
    dispatch(c, 0x1807DD9F0ull); return;                         /* 0001807DEE22: jmp 0x1807dd9f0 */
}
