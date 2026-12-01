/* Switch slot rcx=1 of the jmp rdx at 0x1807DD40B.
 * save-c1-79 stopped at target 0x1807DE257. The lift left that case as
 * unreachable bytes after jmp 0x1807DD9F0. This block is that case. Its
 * edges dispatch to the real entries 0x1807DD9F9 and 0x1807DD9F0.
 * The jmp site and those entries stay unhosted. */
#include "win64.h"

#include <inttypes.h>
#include <stdio.h>

static unsigned de257_logs;

void block_1807DE257(CPU *c) {
    c->rip = 0x1807DE257ull;
    if (de257_logs < 4) {
        ++de257_logs;
        fprintf(stderr, "PREY_CASE rip=0x1807de257 r15d=0x%x word=0x%x\n",
                (unsigned)(uint32_t)c->r15, (unsigned)rd16(c->rsp + 0x2Cull));
    }
    SET32(c->rcx, (rd16((c->rsp + 0x2Cull))));                   /* 0001807DE257: movzx ecx, word ptr [rsp + 0x2c] */
    flags_logicz(c, R32(c->rcx) & R32(c->rcx), 4);               /* 0001807DE25C: test ecx, ecx */
    if (c->zf) goto L_0001807DE27F;                              /* 0001807DE25E: je 0x1807de27f */
    flags_sub(c, R32(c->rcx), 0x1u, 4);                          /* 0001807DE260: cmp ecx, 1 */
    if (!c->zf) goto L_0001807DE2AF;                             /* 0001807DE263: jne 0x1807de2af */
    c->xmm[0] = rdxm((c->rsp + 0x30ull));                        /* 0001807DE265: movups xmm0, xmmword ptr [rsp + 0x30] */
    SET64(c->rax, rd64((c->rsi)));                               /* 0001807DE26A: mov rax, qword ptr [rsi] */
    SET64(c->r8, (c->rbp + (int64_t)(-52)));                     /* 0001807DE26D: lea r8, [rbp - 0x34] */
    SET32(c->rdx, R32(c->rdi));                                  /* 0001807DE271: mov edx, edi */
    SET64(c->rcx, c->rsi);                                       /* 0001807DE273: mov rcx, rsi */
    wrxm((c->rbp + (int64_t)(-52)), c->xmm[0]);                  /* 0001807DE276: movups xmmword ptr [rbp - 0x34], xmm0 */
    { uint64_t _ct = rd64((c->rax + 0x20ull)); push64(c, 0x1807DE27Dull); dispatch(c, _ct); } c->rip = 0x1807DE27Dull; /* 0001807DE27A: call qword ptr [rax + 0x20] */
    goto L_0001807DE2AF;                                         /* 0001807DE27D: jmp 0x1807de2af */
L_0001807DE27F:
    c->rip = 0x1807DE27Full;
    sse_load_ss(&c->xmm[0], rdss((c->rsp + 0x30ull)));           /* 0001807DE27F: movss xmm0, dword ptr [rsp + 0x30] */
    SET64(c->r8, (c->rbp + (int64_t)(-120)));                    /* 0001807DE285: lea r8, [rbp - 0x78] */
    sse_load_ss(&c->xmm[1], rdss((c->rsp + 0x34ull)));           /* 0001807DE289: movss xmm1, dword ptr [rsp + 0x34] */
    SET32(c->rdx, R32(c->rdi));                                  /* 0001807DE28F: mov edx, edi */
    SET64(c->rax, rd64((c->rsi)));                               /* 0001807DE291: mov rax, qword ptr [rsi] */
    SET64(c->rcx, c->rsi);                                       /* 0001807DE294: mov rcx, rsi */
    wrss((c->rbp + (int64_t)(-120)), c->xmm[0].f32[0]);          /* 0001807DE297: movss dword ptr [rbp - 0x78], xmm0 */
    sse_load_ss(&c->xmm[0], rdss((c->rsp + 0x38ull)));           /* 0001807DE29C: movss xmm0, dword ptr [rsp + 0x38] */
    wrss((c->rbp + (int64_t)(-112)), c->xmm[0].f32[0]);          /* 0001807DE2A2: movss dword ptr [rbp - 0x70], xmm0 */
    wrss((c->rbp + (int64_t)(-116)), c->xmm[1].f32[0]);          /* 0001807DE2A7: movss dword ptr [rbp - 0x74], xmm1 */
    { uint64_t _ct = rd64((c->rax + 0x18ull)); push64(c, 0x1807DE2AFull); dispatch(c, _ct); } c->rip = 0x1807DE2AFull; /* 0001807DE2AC: call qword ptr [rax + 0x18] */
L_0001807DE2AF:
    c->rip = 0x1807DE2AFull;
    SET32(c->rdx, R32(c->rdi));                                  /* 0001807DE2AF: mov edx, edi */
    SET64(c->rcx, c->rsi);                                       /* 0001807DE2B1: mov rcx, rsi */
    flags_logicz(c, R32(c->r15) & R32(c->r15), 4);               /* 0001807DE2B4: test r15d, r15d */
    if (!c->sf) goto L_0001807DE2CF;                             /* 0001807DE2B7: jns 0x1807de2cf */
L_0001807DE2B9:
    c->rip = 0x1807DE2B9ull;
    SET64(c->rbx, rd64((c->rsi)));                               /* 0001807DE2B9: mov rbx, qword ptr [rsi] */
    { uint64_t _ct = rd64((c->rbx + 0x28ull)); push64(c, 0x1807DE2BFull); dispatch(c, _ct); } c->rip = 0x1807DE2BFull; /* 0001807DE2BC: call qword ptr [rbx + 0x28] */
    SET32(c->rdx, R32(c->rdi));                                  /* 0001807DE2BF: mov edx, edi */
    SET64(c->rcx, c->rsi);                                       /* 0001807DE2C1: mov rcx, rsi */
    SET64(c->r8, c->rax);                                        /* 0001807DE2C4: mov r8, rax */
    { uint64_t _ct = rd64((c->rbx + 0x30ull)); push64(c, 0x1807DE2CAull); dispatch(c, _ct); } c->rip = 0x1807DE2CAull; /* 0001807DE2C7: call qword ptr [rbx + 0x30] */
    dispatch(c, 0x1807DD9F9ull); return;                         /* 0001807DE2CA: jmp 0x1807dd9f9 */
L_0001807DE2CF:
    c->rip = 0x1807DE2CFull;
    SET64(c->rax, rd64((c->rsi)));                               /* 0001807DE2CF: mov rax, qword ptr [rsi] */
    { uint64_t _ct = rd64((c->rax + 0x28ull)); push64(c, 0x1807DE2D5ull); dispatch(c, _ct); } c->rip = 0x1807DE2D5ull; /* 0001807DE2D2: call qword ptr [rax + 0x28] */
    SET64(c->r8, rd64((c->rsi)));                                /* 0001807DE2D5: mov r8, qword ptr [rsi] */
    SET32(c->rdx, R32(c->r15));                                  /* 0001807DE2D8: mov edx, r15d */
    SET64(c->rcx, c->rsi);                                       /* 0001807DE2DB: mov rcx, rsi */
    SET64(c->rbx, c->rax);                                       /* 0001807DE2DE: mov rbx, rax */
    { uint64_t _ct = rd64((c->r8 + 0x48ull)); push64(c, 0x1807DE2E5ull); dispatch(c, _ct); } c->rip = 0x1807DE2E5ull; /* 0001807DE2E1: call qword ptr [r8 + 0x48] */
    sse_load_ss(&c->xmm[7], rdss((c->rbx + 0x18ull)));           /* 0001807DE2E5: movss xmm7, dword ptr [rbx + 0x18] */
    sse_load_ss(&c->xmm[5], rdss((c->rbx + 0x14ull)));           /* 0001807DE2EA: movss xmm5, dword ptr [rbx + 0x14] */
    sse_load_ss(&c->xmm[4], rdss((c->rbx + 0x10ull)));           /* 0001807DE2EF: movss xmm4, dword ptr [rbx + 0x10] */
    sse_load_ss(&c->xmm[12], rdss((c->rax + 0x4ull)));           /* 0001807DE2F4: movss xmm12, dword ptr [rax + 4] */
    sse_load_ss(&c->xmm[14], rdss((c->rax + 0x8ull)));           /* 0001807DE2FA: movss xmm14, dword ptr [rax + 8] */
    c->xmm[6] = c->xmm[12];                                      /* 0001807DE300: movaps xmm6, xmm12 */
    sse_load_ss(&c->xmm[11], rdss((c->rax)));                    /* 0001807DE304: movss xmm11, dword ptr [rax] */
    c->xmm[0] = c->xmm[14];                                      /* 0001807DE309: movaps xmm0, xmm14 */
    sse_load_ss(&c->xmm[13], rdss((c->rax + 0xCull)));           /* 0001807DE30D: movss xmm13, dword ptr [rax + 0xc] */
    c->xmm[3] = c->xmm[14];                                      /* 0001807DE313: movaps xmm3, xmm14 */
    sse_load_ss(&c->xmm[8], rdss((c->rbx + 0x4ull)));            /* 0001807DE317: movss xmm8, dword ptr [rbx + 4] */
    c->xmm[1] = c->xmm[13];                                      /* 0001807DE31D: movaps xmm1, xmm13 */
    c->xmm[0].f32[0] = guest_mulss(c->xmm[0].f32[0], c->xmm[5].f32[0]); /* 0001807DE321: mulss xmm0, xmm5 */
    c->xmm[2] = c->xmm[11];                                      /* 0001807DE325: movaps xmm2, xmm11 */
    c->xmm[1].f32[0] = guest_mulss(c->xmm[1].f32[0], c->xmm[4].f32[0]); /* 0001807DE329: mulss xmm1, xmm4 */
    c->xmm[10] = c->xmm[12];                                     /* 0001807DE32D: movaps xmm10, xmm12 */
    c->xmm[2].f32[0] = guest_mulss(c->xmm[2].f32[0], c->xmm[5].f32[0]); /* 0001807DE331: mulss xmm2, xmm5 */
    c->xmm[9] = c->xmm[14];                                      /* 0001807DE335: movaps xmm9, xmm14 */
    c->xmm[6].f32[0] = guest_mulss(c->xmm[6].f32[0], c->xmm[7].f32[0]); /* 0001807DE339: mulss xmm6, xmm7 */
    c->xmm[3].f32[0] = guest_mulss(c->xmm[3].f32[0], c->xmm[4].f32[0]); /* 0001807DE33D: mulss xmm3, xmm4 */
    c->xmm[6].f32[0] = c->xmm[6].f32[0] - c->xmm[0].f32[0];      /* 0001807DE341: subss xmm6, xmm0 */
    c->xmm[0] = c->xmm[11];                                      /* 0001807DE345: movaps xmm0, xmm11 */
    c->xmm[0].f32[0] = guest_mulss(c->xmm[0].f32[0], c->xmm[7].f32[0]); /* 0001807DE349: mulss xmm0, xmm7 */
    c->xmm[3].f32[0] = c->xmm[3].f32[0] - c->xmm[0].f32[0];      /* 0001807DE34D: subss xmm3, xmm0 */
    c->xmm[0] = c->xmm[12];                                      /* 0001807DE351: movaps xmm0, xmm12 */
    c->xmm[6].f32[0] = guest_addss(c->xmm[6].f32[0], c->xmm[1].f32[0]); /* 0001807DE355: addss xmm6, xmm1 */
    c->xmm[0].f32[0] = guest_mulss(c->xmm[0].f32[0], c->xmm[4].f32[0]); /* 0001807DE359: mulss xmm0, xmm4 */
    c->xmm[1] = c->xmm[13];                                      /* 0001807DE35D: movaps xmm1, xmm13 */
    c->xmm[1].f32[0] = guest_mulss(c->xmm[1].f32[0], c->xmm[5].f32[0]); /* 0001807DE361: mulss xmm1, xmm5 */
    c->xmm[2].f32[0] = c->xmm[2].f32[0] - c->xmm[0].f32[0];      /* 0001807DE365: subss xmm2, xmm0 */
    c->xmm[9].f32[0] = guest_mulss(c->xmm[9].f32[0], c->xmm[6].f32[0]); /* 0001807DE369: mulss xmm9, xmm6 */
    c->xmm[3].f32[0] = guest_addss(c->xmm[3].f32[0], c->xmm[1].f32[0]); /* 0001807DE36E: addss xmm3, xmm1 */
    c->xmm[0] = c->xmm[14];                                      /* 0001807DE372: movaps xmm0, xmm14 */
    c->xmm[1] = c->xmm[13];                                      /* 0001807DE376: movaps xmm1, xmm13 */
    c->xmm[1].f32[0] = guest_mulss(c->xmm[1].f32[0], c->xmm[7].f32[0]); /* 0001807DE37A: mulss xmm1, xmm7 */
    c->xmm[0].f32[0] = guest_mulss(c->xmm[0].f32[0], c->xmm[3].f32[0]); /* 0001807DE37E: mulss xmm0, xmm3 */
    c->xmm[2].f32[0] = guest_addss(c->xmm[2].f32[0], c->xmm[1].f32[0]); /* 0001807DE382: addss xmm2, xmm1 */
    c->xmm[1] = c->xmm[11];                                      /* 0001807DE386: movaps xmm1, xmm11 */
    c->xmm[1].f32[0] = guest_mulss(c->xmm[1].f32[0], c->xmm[3].f32[0]); /* 0001807DE38A: mulss xmm1, xmm3 */
    c->xmm[10].f32[0] = guest_mulss(c->xmm[10].f32[0], c->xmm[2].f32[0]); /* 0001807DE38E: mulss xmm10, xmm2 */
    c->xmm[10].f32[0] = c->xmm[10].f32[0] - c->xmm[0].f32[0];    /* 0001807DE393: subss xmm10, xmm0 */
    c->xmm[0] = c->xmm[11];                                      /* 0001807DE398: movaps xmm0, xmm11 */
    c->xmm[0].f32[0] = guest_mulss(c->xmm[0].f32[0], c->xmm[2].f32[0]); /* 0001807DE39C: mulss xmm0, xmm2 */
    c->xmm[9].f32[0] = c->xmm[9].f32[0] - c->xmm[0].f32[0];      /* 0001807DE3A0: subss xmm9, xmm0 */
    c->xmm[0] = c->xmm[12];                                      /* 0001807DE3A5: movaps xmm0, xmm12 */
    c->xmm[0].f32[0] = guest_mulss(c->xmm[0].f32[0], c->xmm[6].f32[0]); /* 0001807DE3A9: mulss xmm0, xmm6 */
    c->xmm[4].f32[0] = guest_addss(c->xmm[4].f32[0], c->xmm[10].f32[0]); /* 0001807DE3AD: addss xmm4, xmm10 */
    sse_load_ss(&c->xmm[6], rdss((c->rbx + 0xCull)));            /* 0001807DE3B2: movss xmm6, dword ptr [rbx + 0xc] */
    c->xmm[1].f32[0] = c->xmm[1].f32[0] - c->xmm[0].f32[0];      /* 0001807DE3B7: subss xmm1, xmm0 */
    c->xmm[5].f32[0] = guest_addss(c->xmm[5].f32[0], c->xmm[9].f32[0]); /* 0001807DE3BB: addss xmm5, xmm9 */
    c->xmm[10].f32[0] = guest_addss(c->xmm[10].f32[0], c->xmm[4].f32[0]); /* 0001807DE3C0: addss xmm10, xmm4 */
    sse_load_ss(&c->xmm[4], rdss((c->rbx)));                     /* 0001807DE3C5: movss xmm4, dword ptr [rbx] */
    c->xmm[2] = c->xmm[4];                                       /* 0001807DE3C9: movaps xmm2, xmm4 */
    c->xmm[2].f32[0] = guest_mulss(c->xmm[2].f32[0], c->xmm[11].f32[0]); /* 0001807DE3CC: mulss xmm2, xmm11 */
    c->xmm[0] = c->xmm[1];                                       /* 0001807DE3D1: movaps xmm0, xmm1 */
    c->xmm[9].f32[0] = guest_addss(c->xmm[9].f32[0], c->xmm[5].f32[0]); /* 0001807DE3D4: addss xmm9, xmm5 */
    sse_load_ss(&c->xmm[5], rdss((c->rbx + 0x8ull)));            /* 0001807DE3D9: movss xmm5, dword ptr [rbx + 8] */
    c->xmm[0].f32[0] = guest_addss(c->xmm[0].f32[0], c->xmm[7].f32[0]); /* 0001807DE3DE: addss xmm0, xmm7 */
    c->xmm[10].f32[0] = guest_addss(c->xmm[10].f32[0], rdss((c->rax + 0x10ull))); /* 0001807DE3E2: addss xmm10, dword ptr [rax + 0x10] */
    c->xmm[7] = c->xmm[6];                                       /* 0001807DE3E8: movaps xmm7, xmm6 */
    c->xmm[3] = c->xmm[5];                                       /* 0001807DE3EB: movaps xmm3, xmm5 */
    c->xmm[7].f32[0] = guest_mulss(c->xmm[7].f32[0], c->xmm[13].f32[0]); /* 0001807DE3EE: mulss xmm7, xmm13 */
    c->xmm[9].f32[0] = guest_addss(c->xmm[9].f32[0], rdss((c->rax + 0x14ull))); /* 0001807DE3F3: addss xmm9, dword ptr [rax + 0x14] */
    c->xmm[1].f32[0] = guest_addss(c->xmm[1].f32[0], c->xmm[0].f32[0]); /* 0001807DE3F9: addss xmm1, xmm0 */
    c->xmm[3].f32[0] = guest_mulss(c->xmm[3].f32[0], c->xmm[12].f32[0]); /* 0001807DE3FD: mulss xmm3, xmm12 */
    c->xmm[0] = c->xmm[8];                                       /* 0001807DE402: movaps xmm0, xmm8 */
    c->xmm[0].f32[0] = guest_mulss(c->xmm[0].f32[0], c->xmm[12].f32[0]); /* 0001807DE406: mulss xmm0, xmm12 */
    c->xmm[1].f32[0] = guest_addss(c->xmm[1].f32[0], rdss((c->rax + 0x18ull))); /* 0001807DE40B: addss xmm1, dword ptr [rax + 0x18] */
    c->xmm[2].f32[0] = guest_addss(c->xmm[2].f32[0], c->xmm[0].f32[0]); /* 0001807DE410: addss xmm2, xmm0 */
    wrss((c->rbp + 0x40ull), c->xmm[1].f32[0]);                  /* 0001807DE414: movss dword ptr [rbp + 0x40], xmm1 */
    c->xmm[1] = c->xmm[5];                                       /* 0001807DE419: movaps xmm1, xmm5 */
    c->xmm[1].f32[0] = guest_mulss(c->xmm[1].f32[0], c->xmm[14].f32[0]); /* 0001807DE41C: mulss xmm1, xmm14 */
    c->xmm[2].f32[0] = guest_addss(c->xmm[2].f32[0], c->xmm[1].f32[0]); /* 0001807DE421: addss xmm2, xmm1 */
    c->xmm[7].f32[0] = c->xmm[7].f32[0] - c->xmm[2].f32[0];      /* 0001807DE425: subss xmm7, xmm2 */
    SET32(c->rax, rd32((c->rbp + 0x40ull)));                     /* 0001807DE429: mov eax, dword ptr [rbp + 0x40] */
    SET64(c->r8, (c->rsp + 0x48ull));                            /* 0001807DE42C: lea r8, [rsp + 0x48] */
    c->xmm[0] = c->xmm[8];                                       /* 0001807DE431: movaps xmm0, xmm8 */
    wr32((c->rsp + 0x60ull), (uint32_t)(R32(c->rax)));           /* 0001807DE435: mov dword ptr [rsp + 0x60], eax */
    SET64(c->rax, rd64((c->rsi)));                               /* 0001807DE439: mov rax, qword ptr [rsi] */
    c->xmm[1] = c->xmm[4];                                       /* 0001807DE43C: movaps xmm1, xmm4 */
    c->xmm[0].f32[0] = guest_mulss(c->xmm[0].f32[0], c->xmm[14].f32[0]); /* 0001807DE43F: mulss xmm0, xmm14 */
    c->xmm[2] = c->xmm[4];                                       /* 0001807DE444: movaps xmm2, xmm4 */
    SET32(c->rdx, R32(c->rdi));                                  /* 0001807DE447: mov edx, edi */
    SET64(c->rcx, c->rsi);                                       /* 0001807DE449: mov rcx, rsi */
    c->xmm[1].f32[0] = guest_mulss(c->xmm[1].f32[0], c->xmm[13].f32[0]); /* 0001807DE44C: mulss xmm1, xmm13 */
    c->xmm[3].f32[0] = c->xmm[3].f32[0] - c->xmm[0].f32[0];      /* 0001807DE451: subss xmm3, xmm0 */
    c->xmm[2].f32[0] = guest_mulss(c->xmm[2].f32[0], c->xmm[14].f32[0]); /* 0001807DE455: mulss xmm2, xmm14 */
    c->xmm[0] = c->xmm[6];                                       /* 0001807DE45A: movaps xmm0, xmm6 */
    c->xmm[4].f32[0] = guest_mulss(c->xmm[4].f32[0], c->xmm[12].f32[0]); /* 0001807DE45D: mulss xmm4, xmm12 */
    c->xmm[0].f32[0] = guest_mulss(c->xmm[0].f32[0], c->xmm[11].f32[0]); /* 0001807DE462: mulss xmm0, xmm11 */
    c->xmm[3].f32[0] = guest_addss(c->xmm[3].f32[0], c->xmm[1].f32[0]); /* 0001807DE467: addss xmm3, xmm1 */
    wrss((c->rsp + 0x54ull), c->xmm[7].f32[0]);                  /* 0001807DE46B: movss dword ptr [rsp + 0x54], xmm7 */
    c->xmm[1] = c->xmm[8];                                       /* 0001807DE471: movaps xmm1, xmm8 */
    c->xmm[8].f32[0] = guest_mulss(c->xmm[8].f32[0], c->xmm[11].f32[0]); /* 0001807DE475: mulss xmm8, xmm11 */
    c->xmm[1].f32[0] = guest_mulss(c->xmm[1].f32[0], c->xmm[13].f32[0]); /* 0001807DE47A: mulss xmm1, xmm13 */
    c->xmm[3].f32[0] = guest_addss(c->xmm[3].f32[0], c->xmm[0].f32[0]); /* 0001807DE47F: addss xmm3, xmm0 */
    c->xmm[0] = c->xmm[5];                                       /* 0001807DE483: movaps xmm0, xmm5 */
    c->xmm[0].f32[0] = guest_mulss(c->xmm[0].f32[0], c->xmm[11].f32[0]); /* 0001807DE486: mulss xmm0, xmm11 */
    c->xmm[8].f32[0] = c->xmm[8].f32[0] - c->xmm[4].f32[0];      /* 0001807DE48B: subss xmm8, xmm4 */
    c->xmm[5].f32[0] = guest_mulss(c->xmm[5].f32[0], c->xmm[13].f32[0]); /* 0001807DE490: mulss xmm5, xmm13 */
    c->xmm[2].f32[0] = c->xmm[2].f32[0] - c->xmm[0].f32[0];      /* 0001807DE495: subss xmm2, xmm0 */
    wrss((c->rsp + 0x48ull), c->xmm[3].f32[0]);                  /* 0001807DE499: movss dword ptr [rsp + 0x48], xmm3 */
    c->xmm[0] = c->xmm[6];                                       /* 0001807DE49F: movaps xmm0, xmm6 */
    c->xmm[6].f32[0] = guest_mulss(c->xmm[6].f32[0], c->xmm[14].f32[0]); /* 0001807DE4A2: mulss xmm6, xmm14 */
    c->xmm[0].f32[0] = guest_mulss(c->xmm[0].f32[0], c->xmm[12].f32[0]); /* 0001807DE4A7: mulss xmm0, xmm12 */
    c->xmm[8].f32[0] = guest_addss(c->xmm[8].f32[0], c->xmm[5].f32[0]); /* 0001807DE4AC: addss xmm8, xmm5 */
    c->xmm[2].f32[0] = guest_addss(c->xmm[2].f32[0], c->xmm[1].f32[0]); /* 0001807DE4B1: addss xmm2, xmm1 */
    c->xmm[8].f32[0] = guest_addss(c->xmm[8].f32[0], c->xmm[6].f32[0]); /* 0001807DE4B5: addss xmm8, xmm6 */
    c->xmm[2].f32[0] = guest_addss(c->xmm[2].f32[0], c->xmm[0].f32[0]); /* 0001807DE4BA: addss xmm2, xmm0 */
    c->xmm[0] = c->xmm[10];                                      /* 0001807DE4BE: movaps xmm0, xmm10 */
    { XMM _d = c->xmm[0], _s = c->xmm[9]; c->xmm[0].u32[0] = _d.u32[0]; c->xmm[0].u32[1] = _s.u32[0]; c->xmm[0].u32[2] = _d.u32[1]; c->xmm[0].u32[3] = _s.u32[1]; } /* 0001807DE4C2: unpcklps xmm0, xmm9 */
    wrsd((c->rsp + 0x58ull), c->xmm[0].f64[0]);                  /* 0001807DE4C6: movsd qword ptr [rsp + 0x58], xmm0 */
    wrss((c->rsp + 0x50ull), c->xmm[8].f32[0]);                  /* 0001807DE4CC: movss dword ptr [rsp + 0x50], xmm8 */
    wrss((c->rsp + 0x4Cull), c->xmm[2].f32[0]);                  /* 0001807DE4D3: movss dword ptr [rsp + 0x4c], xmm2 */
    { uint64_t _ct = rd64((c->rax + 0x30ull)); push64(c, 0x1807DE4DCull); dispatch(c, _ct); } c->rip = 0x1807DE4DCull; /* 0001807DE4D9: call qword ptr [rax + 0x30] */
    SET64(c->rax, rd64((c->rsp + 0x68ull)));                     /* 0001807DE4DC: mov rax, qword ptr [rsp + 0x68] */
    SET32(c->rax, flags_decs(c, R32(c->rax), 4));                /* 0001807DE4E1: dec eax */
    flags_sub(c, R32(c->r12), R32(c->rax), 4);                   /* 0001807DE4E3: cmp r12d, eax */
    if (c->zf) { dispatch(c, 0x1807DD9F0ull); return; }          /* 0001807DE4E6: je 0x1807dd9f0 */
    SET64(c->r15, rd64((c->r14 + 0x8ull)));                      /* 0001807DE4EC: mov r15, qword ptr [r14 + 8] */
    flags_logicz(c, c->r15 & c->r15, 8);                         /* 0001807DE4F0: test r15, r15 */
    if (c->zf) { dispatch(c, 0x1807DD9F0ull); return; }          /* 0001807DE4F3: je 0x1807dd9f0 */
    SET64(c->rax, rd64((c->r14)));                               /* 0001807DE4F9: mov rax, qword ptr [r14] */
    SET64(c->rcx, c->r15);                                       /* 0001807DE4FC: mov rcx, r15 */
    SET64(c->rbx, rd64((c->rax + 0x10ull)));                     /* 0001807DE4FF: mov rbx, qword ptr [rax + 0x10] */
    SET64(c->rax, rd64((c->r15)));                               /* 0001807DE503: mov rax, qword ptr [r15] */
    { uint64_t _ct = rd64((c->rax + 0x8ull)); push64(c, 0x1807DE509ull); dispatch(c, _ct); } c->rip = 0x1807DE509ull; /* 0001807DE506: call qword ptr [rax + 8] */
    SET64(c->r9, rd64((c->r15 + 0x18ull)));                      /* 0001807DE509: mov r9, qword ptr [r15 + 0x18] */
    SET32(c->r10, R32(c->rax));                                  /* 0001807DE50D: mov r10d, eax */
    SET64(c->rax, rd64((c->r15 + 0x10ull)));                     /* 0001807DE510: mov rax, qword ptr [r15 + 0x10] */
    flags_sub(c, R32(c->rdi), R32(c->r10), 4);                   /* 0001807DE514: cmp edi, r10d */
    if (!c->cf) { dispatch(c, 0x1807DD9F0ull); return; }         /* 0001807DE517: jae 0x1807dd9f0 */
    SET32(c->rcx, R32(c->rdi));                                  /* 0001807DE51D: mov ecx, edi */
    SET64(c->rdx, (c->rax + 0x14ull));                           /* 0001807DE51F: lea rdx, [rax + 0x14] */
    { uint64_t _hi, _lo = muls64_128((int64_t)(c->rcx), (int64_t)(0x1Cull), &_hi); /* 0001807DE523: imul rcx, rcx, 0x1c */
      SET64(c->rcx, _lo);                                        /* 0001807DE523: imul rcx, rcx, 0x1c */
      c->cf=c->of=(_hi != (((int64_t)_lo < 0) ? ~(uint64_t)0 : (uint64_t)0)); } /* 0001807DE523: imul rcx, rcx, 0x1c */
    SET64(c->r8, c->r9);                                         /* 0001807DE527: mov r8, r9 */
    SET64(c->rdx, flags_add(c, c->rdx, c->rcx, 8));              /* 0001807DE52A: add rdx, rcx */
    SET64(c->r8, flags_sub(c, c->r8, c->rax, 8));                /* 0001807DE52D: sub r8, rax */
L_0001807DE530:
    c->rip = 0x1807DE530ull;
    sse_load_ss(&c->xmm[7], rdss((c->rdx + 0x4ull)));            /* 0001807DE530: movss xmm7, dword ptr [rdx + 4] */
    sse_load_ss(&c->xmm[5], rdss((c->rdx)));                     /* 0001807DE535: movss xmm5, dword ptr [rdx] */
    sse_load_ss(&c->xmm[3], rdss((c->rdx + (int64_t)(-4))));     /* 0001807DE539: movss xmm3, dword ptr [rdx - 4] */
    SET64(c->rax, (uint64_t)(int64_t)(int32_t)(R32(c->rdi)));    /* 0001807DE53E: movsxd rax, edi */
    { uint64_t _hi, _lo = muls64_128((int64_t)(c->rax), (int64_t)(0xA8ull), &_hi); /* 0001807DE541: imul rcx, rax, 0xa8 */
      SET64(c->rcx, _lo);                                        /* 0001807DE541: imul rcx, rax, 0xa8 */
      c->cf=c->of=(_hi != (((int64_t)_lo < 0) ? ~(uint64_t)0 : (uint64_t)0)); } /* 0001807DE541: imul rcx, rax, 0xa8 */
    SET64(c->rax, rd64((c->rbx + 0x8ull)));                      /* 0001807DE548: mov rax, qword ptr [rbx + 8] */
    SET32(c->rax, (uint64_t)(int32_t)(int16_t)(rd16((c->rcx + c->rax*1 + 0x18ull)))); /* 0001807DE54C: movsx eax, word ptr [rcx + rax + 0x18] */
    { uint64_t _hi, _lo = muls64_128((int64_t)(c->rax), (int64_t)(0x1Cull), &_hi); /* 0001807DE551: imul rcx, rax, 0x1c */
      SET64(c->rcx, _lo);                                        /* 0001807DE551: imul rcx, rax, 0x1c */
      c->cf=c->of=(_hi != (((int64_t)_lo < 0) ? ~(uint64_t)0 : (uint64_t)0)); } /* 0001807DE551: imul rcx, rax, 0x1c */
    SET64(c->rcx, flags_add(c, c->rcx, c->r9, 8));               /* 0001807DE555: add rcx, r9 */
    sse_load_ss(&c->xmm[12], rdss((c->rcx + 0x4ull)));           /* 0001807DE558: movss xmm12, dword ptr [rcx + 4] */
    sse_load_ss(&c->xmm[14], rdss((c->rcx + 0x8ull)));           /* 0001807DE55E: movss xmm14, dword ptr [rcx + 8] */
    c->xmm[6] = c->xmm[12];                                      /* 0001807DE564: movaps xmm6, xmm12 */
    sse_load_ss(&c->xmm[11], rdss((c->rcx)));                    /* 0001807DE568: movss xmm11, dword ptr [rcx] */
    c->xmm[0] = c->xmm[14];                                      /* 0001807DE56D: movaps xmm0, xmm14 */
    sse_load_ss(&c->xmm[13], rdss((c->rcx + 0xCull)));           /* 0001807DE571: movss xmm13, dword ptr [rcx + 0xc] */
    c->xmm[4] = c->xmm[14];                                      /* 0001807DE577: movaps xmm4, xmm14 */
    c->xmm[0].f32[0] = guest_mulss(c->xmm[0].f32[0], c->xmm[5].f32[0]); /* 0001807DE57B: mulss xmm0, xmm5 */
    c->xmm[1] = c->xmm[13];                                      /* 0001807DE57F: movaps xmm1, xmm13 */
    c->xmm[1].f32[0] = guest_mulss(c->xmm[1].f32[0], c->xmm[3].f32[0]); /* 0001807DE583: mulss xmm1, xmm3 */
    c->xmm[2] = c->xmm[11];                                      /* 0001807DE587: movaps xmm2, xmm11 */
    c->xmm[2].f32[0] = guest_mulss(c->xmm[2].f32[0], c->xmm[5].f32[0]); /* 0001807DE58B: mulss xmm2, xmm5 */
    c->xmm[10] = c->xmm[12];                                     /* 0001807DE58F: movaps xmm10, xmm12 */
    c->xmm[6].f32[0] = guest_mulss(c->xmm[6].f32[0], c->xmm[7].f32[0]); /* 0001807DE593: mulss xmm6, xmm7 */
    c->xmm[9] = c->xmm[14];                                      /* 0001807DE597: movaps xmm9, xmm14 */
    c->xmm[4].f32[0] = guest_mulss(c->xmm[4].f32[0], c->xmm[3].f32[0]); /* 0001807DE59B: mulss xmm4, xmm3 */
    c->xmm[8] = c->xmm[13];                                      /* 0001807DE59F: movaps xmm8, xmm13 */
    c->xmm[6].f32[0] = c->xmm[6].f32[0] - c->xmm[0].f32[0];      /* 0001807DE5A3: subss xmm6, xmm0 */
    c->xmm[0] = c->xmm[11];                                      /* 0001807DE5A7: movaps xmm0, xmm11 */
    c->xmm[0].f32[0] = guest_mulss(c->xmm[0].f32[0], c->xmm[7].f32[0]); /* 0001807DE5AB: mulss xmm0, xmm7 */
    c->xmm[4].f32[0] = c->xmm[4].f32[0] - c->xmm[0].f32[0];      /* 0001807DE5AF: subss xmm4, xmm0 */
    c->xmm[0] = c->xmm[12];                                      /* 0001807DE5B3: movaps xmm0, xmm12 */
    c->xmm[6].f32[0] = guest_addss(c->xmm[6].f32[0], c->xmm[1].f32[0]); /* 0001807DE5B7: addss xmm6, xmm1 */
    c->xmm[0].f32[0] = guest_mulss(c->xmm[0].f32[0], c->xmm[3].f32[0]); /* 0001807DE5BB: mulss xmm0, xmm3 */
    c->xmm[1] = c->xmm[13];                                      /* 0001807DE5BF: movaps xmm1, xmm13 */
    c->xmm[1].f32[0] = guest_mulss(c->xmm[1].f32[0], c->xmm[5].f32[0]); /* 0001807DE5C3: mulss xmm1, xmm5 */
    c->xmm[2].f32[0] = c->xmm[2].f32[0] - c->xmm[0].f32[0];      /* 0001807DE5C7: subss xmm2, xmm0 */
    c->xmm[9].f32[0] = guest_mulss(c->xmm[9].f32[0], c->xmm[6].f32[0]); /* 0001807DE5CB: mulss xmm9, xmm6 */
    c->xmm[4].f32[0] = guest_addss(c->xmm[4].f32[0], c->xmm[1].f32[0]); /* 0001807DE5D0: addss xmm4, xmm1 */
    c->xmm[0] = c->xmm[14];                                      /* 0001807DE5D4: movaps xmm0, xmm14 */
    c->xmm[1] = c->xmm[13];                                      /* 0001807DE5D8: movaps xmm1, xmm13 */
    c->xmm[1].f32[0] = guest_mulss(c->xmm[1].f32[0], c->xmm[7].f32[0]); /* 0001807DE5DC: mulss xmm1, xmm7 */
    c->xmm[0].f32[0] = guest_mulss(c->xmm[0].f32[0], c->xmm[4].f32[0]); /* 0001807DE5E0: mulss xmm0, xmm4 */
    c->xmm[2].f32[0] = guest_addss(c->xmm[2].f32[0], c->xmm[1].f32[0]); /* 0001807DE5E4: addss xmm2, xmm1 */
    c->xmm[1] = c->xmm[11];                                      /* 0001807DE5E8: movaps xmm1, xmm11 */
    c->xmm[1].f32[0] = guest_mulss(c->xmm[1].f32[0], c->xmm[4].f32[0]); /* 0001807DE5EC: mulss xmm1, xmm4 */
    sse_load_ss(&c->xmm[4], rdss((c->rdx + (int64_t)(-16))));    /* 0001807DE5F0: movss xmm4, dword ptr [rdx - 0x10] */
    c->xmm[10].f32[0] = guest_mulss(c->xmm[10].f32[0], c->xmm[2].f32[0]); /* 0001807DE5F5: mulss xmm10, xmm2 */
    c->xmm[10].f32[0] = c->xmm[10].f32[0] - c->xmm[0].f32[0];    /* 0001807DE5FA: subss xmm10, xmm0 */
    c->xmm[0] = c->xmm[10];                                      /* 0001807DE5FF: movaps xmm0, xmm10 */
    c->xmm[0].f32[0] = guest_addss(c->xmm[0].f32[0], c->xmm[3].f32[0]); /* 0001807DE603: addss xmm0, xmm3 */
    c->xmm[3] = c->xmm[12];                                      /* 0001807DE607: movaps xmm3, xmm12 */
    c->xmm[10].f32[0] = guest_addss(c->xmm[10].f32[0], c->xmm[0].f32[0]); /* 0001807DE60B: addss xmm10, xmm0 */
    c->xmm[0] = c->xmm[11];                                      /* 0001807DE610: movaps xmm0, xmm11 */
    c->xmm[0].f32[0] = guest_mulss(c->xmm[0].f32[0], c->xmm[2].f32[0]); /* 0001807DE614: mulss xmm0, xmm2 */
    c->xmm[2] = c->xmm[11];                                      /* 0001807DE618: movaps xmm2, xmm11 */
    c->xmm[10].f32[0] = guest_addss(c->xmm[10].f32[0], rdss((c->rcx + 0x10ull))); /* 0001807DE61C: addss xmm10, dword ptr [rcx + 0x10] */
    c->xmm[9].f32[0] = c->xmm[9].f32[0] - c->xmm[0].f32[0];      /* 0001807DE622: subss xmm9, xmm0 */
    c->xmm[0] = c->xmm[12];                                      /* 0001807DE627: movaps xmm0, xmm12 */
    c->xmm[0].f32[0] = guest_mulss(c->xmm[0].f32[0], c->xmm[6].f32[0]); /* 0001807DE62B: mulss xmm0, xmm6 */
    sse_load_ss(&c->xmm[6], rdss((c->rdx + (int64_t)(-12))));    /* 0001807DE62F: movss xmm6, dword ptr [rdx - 0xc] */
    c->xmm[3].f32[0] = guest_mulss(c->xmm[3].f32[0], c->xmm[6].f32[0]); /* 0001807DE634: mulss xmm3, xmm6 */
    c->xmm[1].f32[0] = c->xmm[1].f32[0] - c->xmm[0].f32[0];      /* 0001807DE638: subss xmm1, xmm0 */
    c->xmm[0] = c->xmm[12];                                      /* 0001807DE63C: movaps xmm0, xmm12 */
    c->xmm[5].f32[0] = guest_addss(c->xmm[5].f32[0], c->xmm[9].f32[0]); /* 0001807DE640: addss xmm5, xmm9 */
    c->xmm[0].f32[0] = guest_mulss(c->xmm[0].f32[0], c->xmm[4].f32[0]); /* 0001807DE645: mulss xmm0, xmm4 */
    c->xmm[7].f32[0] = guest_addss(c->xmm[7].f32[0], c->xmm[1].f32[0]); /* 0001807DE649: addss xmm7, xmm1 */
    c->xmm[9].f32[0] = guest_addss(c->xmm[9].f32[0], c->xmm[5].f32[0]); /* 0001807DE64D: addss xmm9, xmm5 */
    sse_load_ss(&c->xmm[5], rdss((c->rdx + (int64_t)(-20))));    /* 0001807DE652: movss xmm5, dword ptr [rdx - 0x14] */
    c->xmm[2].f32[0] = guest_mulss(c->xmm[2].f32[0], c->xmm[5].f32[0]); /* 0001807DE657: mulss xmm2, xmm5 */
    c->xmm[1].f32[0] = guest_addss(c->xmm[1].f32[0], c->xmm[7].f32[0]); /* 0001807DE65B: addss xmm1, xmm7 */
    sse_load_ss(&c->xmm[7], rdss((c->rdx + (int64_t)(-8))));     /* 0001807DE65F: movss xmm7, dword ptr [rdx - 8] */
    c->xmm[9].f32[0] = guest_addss(c->xmm[9].f32[0], rdss((c->rcx + 0x14ull))); /* 0001807DE664: addss xmm9, dword ptr [rcx + 0x14] */
    c->xmm[2].f32[0] = guest_addss(c->xmm[2].f32[0], c->xmm[0].f32[0]); /* 0001807DE66A: addss xmm2, xmm0 */
    c->xmm[8].f32[0] = guest_mulss(c->xmm[8].f32[0], c->xmm[7].f32[0]); /* 0001807DE66E: mulss xmm8, xmm7 */
    c->xmm[0] = c->xmm[14];                                      /* 0001807DE673: movaps xmm0, xmm14 */
    c->xmm[1].f32[0] = guest_addss(c->xmm[1].f32[0], rdss((c->rcx + 0x18ull))); /* 0001807DE677: addss xmm1, dword ptr [rcx + 0x18] */
    wrss((c->rbp + 0x4Cull), c->xmm[1].f32[0]);                  /* 0001807DE67C: movss dword ptr [rbp + 0x4c], xmm1 */
    c->xmm[1] = c->xmm[14];                                      /* 0001807DE681: movaps xmm1, xmm14 */
    c->xmm[1].f32[0] = guest_mulss(c->xmm[1].f32[0], c->xmm[6].f32[0]); /* 0001807DE685: mulss xmm1, xmm6 */
    c->xmm[2].f32[0] = guest_addss(c->xmm[2].f32[0], c->xmm[1].f32[0]); /* 0001807DE689: addss xmm2, xmm1 */
    c->xmm[8].f32[0] = c->xmm[8].f32[0] - c->xmm[2].f32[0];      /* 0001807DE68D: subss xmm8, xmm2 */
    SET32(c->rax, rd32((c->rbp + 0x4Cull)));                     /* 0001807DE692: mov eax, dword ptr [rbp + 0x4c] */
    c->xmm[1] = c->xmm[13];                                      /* 0001807DE695: movaps xmm1, xmm13 */
    c->xmm[0].f32[0] = guest_mulss(c->xmm[0].f32[0], c->xmm[4].f32[0]); /* 0001807DE699: mulss xmm0, xmm4 */
    c->xmm[2] = c->xmm[14];                                      /* 0001807DE69D: movaps xmm2, xmm14 */
    SET32(c->rdi, flags_incs(c, R32(c->rdi), 4));                /* 0001807DE6A1: inc edi */
    c->xmm[1].f32[0] = guest_mulss(c->xmm[1].f32[0], c->xmm[5].f32[0]); /* 0001807DE6A3: mulss xmm1, xmm5 */
    c->xmm[3].f32[0] = c->xmm[3].f32[0] - c->xmm[0].f32[0];      /* 0001807DE6A7: subss xmm3, xmm0 */
    c->xmm[2].f32[0] = guest_mulss(c->xmm[2].f32[0], c->xmm[5].f32[0]); /* 0001807DE6AB: mulss xmm2, xmm5 */
    c->xmm[0] = c->xmm[11];                                      /* 0001807DE6AF: movaps xmm0, xmm11 */
    wrss((c->r8 + c->rdx*1 + (int64_t)(-8)), c->xmm[8].f32[0]);  /* 0001807DE6B3: movss dword ptr [r8 + rdx - 8], xmm8 */
    c->xmm[0].f32[0] = guest_mulss(c->xmm[0].f32[0], c->xmm[7].f32[0]); /* 0001807DE6BA: mulss xmm0, xmm7 */
    c->xmm[3].f32[0] = guest_addss(c->xmm[3].f32[0], c->xmm[1].f32[0]); /* 0001807DE6BE: addss xmm3, xmm1 */
    c->xmm[14].f32[0] = guest_mulss(c->xmm[14].f32[0], c->xmm[7].f32[0]); /* 0001807DE6C2: mulss xmm14, xmm7 */
    c->xmm[1] = c->xmm[13];                                      /* 0001807DE6C7: movaps xmm1, xmm13 */
    c->xmm[13].f32[0] = guest_mulss(c->xmm[13].f32[0], c->xmm[6].f32[0]); /* 0001807DE6CB: mulss xmm13, xmm6 */
    c->xmm[1].f32[0] = guest_mulss(c->xmm[1].f32[0], c->xmm[4].f32[0]); /* 0001807DE6D0: mulss xmm1, xmm4 */
    c->xmm[3].f32[0] = guest_addss(c->xmm[3].f32[0], c->xmm[0].f32[0]); /* 0001807DE6D4: addss xmm3, xmm0 */
    c->xmm[0] = c->xmm[11];                                      /* 0001807DE6D8: movaps xmm0, xmm11 */
    c->xmm[0].f32[0] = guest_mulss(c->xmm[0].f32[0], c->xmm[6].f32[0]); /* 0001807DE6DC: mulss xmm0, xmm6 */
    c->xmm[11].f32[0] = guest_mulss(c->xmm[11].f32[0], c->xmm[4].f32[0]); /* 0001807DE6E0: mulss xmm11, xmm4 */
    c->xmm[2].f32[0] = c->xmm[2].f32[0] - c->xmm[0].f32[0];      /* 0001807DE6E5: subss xmm2, xmm0 */
    wrss((c->r8 + c->rdx*1 + (int64_t)(-20)), c->xmm[3].f32[0]); /* 0001807DE6E9: movss dword ptr [r8 + rdx - 0x14], xmm3 */
    c->xmm[0] = c->xmm[12];                                      /* 0001807DE6F0: movaps xmm0, xmm12 */
    c->xmm[12].f32[0] = guest_mulss(c->xmm[12].f32[0], c->xmm[5].f32[0]); /* 0001807DE6F4: mulss xmm12, xmm5 */
    c->xmm[0].f32[0] = guest_mulss(c->xmm[0].f32[0], c->xmm[7].f32[0]); /* 0001807DE6F9: mulss xmm0, xmm7 */
    c->xmm[11].f32[0] = c->xmm[11].f32[0] - c->xmm[12].f32[0];   /* 0001807DE6FD: subss xmm11, xmm12 */
    c->xmm[2].f32[0] = guest_addss(c->xmm[2].f32[0], c->xmm[1].f32[0]); /* 0001807DE702: addss xmm2, xmm1 */
    c->xmm[11].f32[0] = guest_addss(c->xmm[11].f32[0], c->xmm[13].f32[0]); /* 0001807DE706: addss xmm11, xmm13 */
    c->xmm[2].f32[0] = guest_addss(c->xmm[2].f32[0], c->xmm[0].f32[0]); /* 0001807DE70B: addss xmm2, xmm0 */
    c->xmm[0] = c->xmm[10];                                      /* 0001807DE70F: movaps xmm0, xmm10 */
    { XMM _d = c->xmm[0], _s = c->xmm[9]; c->xmm[0].u32[0] = _d.u32[0]; c->xmm[0].u32[1] = _s.u32[0]; c->xmm[0].u32[2] = _d.u32[1]; c->xmm[0].u32[3] = _s.u32[1]; } /* 0001807DE713: unpcklps xmm0, xmm9 */
    c->xmm[11].f32[0] = guest_addss(c->xmm[11].f32[0], c->xmm[14].f32[0]); /* 0001807DE717: addss xmm11, xmm14 */
    wrss((c->r8 + c->rdx*1 + (int64_t)(-16)), c->xmm[2].f32[0]); /* 0001807DE71C: movss dword ptr [r8 + rdx - 0x10], xmm2 */
    wrss((c->r8 + c->rdx*1 + (int64_t)(-12)), c->xmm[11].f32[0]); /* 0001807DE723: movss dword ptr [r8 + rdx - 0xc], xmm11 */
    wrsd((c->r8 + c->rdx*1 + (int64_t)(-4)), c->xmm[0].f64[0]);  /* 0001807DE72A: movsd qword ptr [r8 + rdx - 4], xmm0 */
    wr32((c->r8 + c->rdx*1 + 0x4ull), (uint32_t)(R32(c->rax)));  /* 0001807DE731: mov dword ptr [r8 + rdx + 4], eax */
    SET64(c->rdx, flags_add(c, c->rdx, 0x1Cull, 8));             /* 0001807DE736: add rdx, 0x1c */
    flags_sub(c, R32(c->rdi), R32(c->r10), 4);                   /* 0001807DE73A: cmp edi, r10d */
    if (c->cf) goto L_0001807DE530;                              /* 0001807DE73D: jb 0x1807de530 */
    dispatch(c, 0x1807DD9F0ull); return;                         /* 0001807DE743: jmp 0x1807dd9f0 */

}
