/* Kind jump at 0x181897A4F indexes the table at 0x1818987AC.
 * Twenty-three destinations were left after a return inside L_000181897BA7.
 * Live slots stay on the real functions: 0x181897A51, 0x181897AA2,
 * 0x181897B09, 0x181897BA7, and 0x1818987A2. dispatch() sets rip first. */
#include "win64.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int kind_log;

void prey_kind_tail(CPU *c)
{
    static unsigned n;
    if (kind_log && n < 8) {
        ++n;
        fprintf(stderr, "PREY_KIND_TAIL rip=0x%" PRIx64 " rdx=0x%" PRIx64 " rax=0x%" PRIx64 "\n",
                c->rip, c->rdx, c->rax);
    }
    switch (c->rip) {
    case 0x181897C05ull: goto L_000181897C05;
    case 0x181897C24ull: goto L_000181897C24;
    case 0x181897C8Bull: goto L_000181897C8B;
    case 0x181897CE9ull: goto L_000181897CE9;
    case 0x181897CFEull: goto L_000181897CFE;
    case 0x181897D1Dull: goto L_000181897D1D;
    case 0x181897D88ull: goto L_000181897D88;
    case 0x181897DC5ull: goto L_000181897DC5;
    case 0x181897DE4ull: goto L_000181897DE4;
    case 0x181897E03ull: goto L_000181897E03;
    case 0x181897F1Bull: goto L_000181897F1B;
    case 0x181897F35ull: goto L_000181897F35;
    case 0x18189807Aull: goto L_00018189807A;
    case 0x181898269ull: goto L_000181898269;
    case 0x18189827Dull: goto L_00018189827D;
    case 0x181898295ull: goto L_000181898295;
    case 0x1818982CAull: goto L_0001818982CA;
    case 0x1818982D2ull: goto L_0001818982D2;
    case 0x18189847Bull: goto L_00018189847B;
    case 0x181898624ull: goto L_000181898624;
    case 0x181898655ull: goto L_000181898655;
    case 0x181898669ull: goto L_000181898669;
    case 0x181898695ull: goto L_000181898695;
    default:
        fprintf(stderr, "STOP kind tail rip=0x%" PRIx64 "\n", c->rip);
        fflush(stderr);
        _Exit(73);
    }
L_000181897C05:
    SET64(c->rax, rd64((c->rdi)));                               /* 000181897C05: mov rax, qword ptr [rdi] */
    SET64(c->r8, (c->rdi + 0x58ull));                            /* 000181897C08: lea r8, [rdi + 0x58] */
    SET64(c->rdx, (c->rsp + 0x78ull));                           /* 000181897C0C: lea rdx, [rsp + 0x78] */
    SET64(c->rcx, c->rdi);                                       /* 000181897C11: mov rcx, rdi */
    { uint64_t _ct = rd64((c->rax + 0x68ull)); push64(c, 0x181897C17ull); dispatch(c, _ct); } c->rip = 0x181897C17ull; /* 000181897C14: call qword ptr [rax + 0x68] */
    sse_load_ss(&c->xmm[0], rdss((c->rbp + (int64_t)(-128))));   /* 000181897C17: movss xmm0, dword ptr [rbp - 0x80] */
    c->xmm[0].f32[0] = c->xmm[0].f32[0] - rdss((c->rsp + 0x78ull)); /* 000181897C1C: subss xmm0, dword ptr [rsp + 0x78] */
    goto L_000181897C3F;                                         /* 000181897C22: jmp 0x181897c3f */
L_000181897C24:
    SET64(c->rax, rd64((c->rdi)));                               /* 000181897C24: mov rax, qword ptr [rdi] */
    SET64(c->r8, (c->rdi + 0x58ull));                            /* 000181897C27: lea r8, [rdi + 0x58] */
    SET64(c->rdx, (c->rbp + (int64_t)(-120)));                   /* 000181897C2B: lea rdx, [rbp - 0x78] */
    SET64(c->rcx, c->rdi);                                       /* 000181897C2F: mov rcx, rdi */
    { uint64_t _ct = rd64((c->rax + 0x68ull)); push64(c, 0x181897C35ull); dispatch(c, _ct); } c->rip = 0x181897C35ull; /* 000181897C32: call qword ptr [rax + 0x68] */
    sse_load_ss(&c->xmm[0], rdss((c->rbp + (int64_t)(-108))));   /* 000181897C35: movss xmm0, dword ptr [rbp - 0x6c] */
    c->xmm[0].f32[0] = c->xmm[0].f32[0] - rdss((c->rbp + (int64_t)(-116))); /* 000181897C3A: subss xmm0, dword ptr [rbp - 0x74] */
L_000181897C3F:
    c->rip = 0x181897C3Full;
    { float _a = c->xmm[0].f32[0], _b = c->xmm[0].f32[1]; c->xmm[1].f64[0] = _a; c->xmm[1].f64[1] = _b; } /* 000181897C3F: cvtps2pd xmm1, xmm0 */
    SET64(c->rax, 0x8000000000000000ull);                        /* 000181897C42: movabs rax, 0x8000000000000000 */
    { XMM _s = c->xmm[2]; c->xmm[2].u64[0] ^= _s.u64[0]; c->xmm[2].u64[1] ^= _s.u64[1]; } /* 000181897C4C: xorps xmm2, xmm2 */
    SET64(c->rcx, sse_cvtt_i64(c->xmm[1].f64[0]));               /* 000181897C4F: cvttsd2si rcx, xmm1 */
    flags_sub(c, c->rcx, c->rax, 8);                             /* 000181897C54: cmp rcx, rax */
    if (c->zf) goto L_000181897C7E;                              /* 000181897C57: je 0x181897c7e */
    { XMM _s = c->xmm[2]; c->xmm[2].u64[0] ^= _s.u64[0]; c->xmm[2].u64[1] ^= _s.u64[1]; } /* 000181897C59: xorps xmm2, xmm2 */
    c->xmm[2].f64[0] = (double)(int64_t)(c->rcx);                /* 000181897C5C: cvtsi2sd xmm2, rcx */
    sse_compare(c, c->xmm[2].f64[0], c->xmm[1].f64[0]);          /* 000181897C61: ucomisd xmm2, xmm1 */
    if (c->zf) goto L_000181897C7E;                              /* 000181897C65: je 0x181897c7e */
    { XMM _d = c->xmm[1], _s = c->xmm[1]; c->xmm[1].u64[0] = _d.u64[0]; c->xmm[1].u64[1] = _s.u64[0]; } /* 000181897C67: unpcklpd xmm1, xmm1 */
    SET32(c->rax, sse_movmskpd(&c->xmm[1]));                     /* 000181897C6B: movmskpd eax, xmm1 */
    { XMM _s = c->xmm[1]; c->xmm[1].u64[0] ^= _s.u64[0]; c->xmm[1].u64[1] ^= _s.u64[1]; } /* 000181897C70: xorps xmm1, xmm1 */
    SET32(c->rax, flags_logicz(c, R32(c->rax) & 0x1u, 4));       /* 000181897C73: and eax, 1 */
    SET64(c->rcx, flags_sub(c, c->rcx, c->rax, 8));              /* 000181897C76: sub rcx, rax */
    c->xmm[1].f64[0] = (double)(int64_t)(c->rcx);                /* 000181897C79: cvtsi2sd xmm1, rcx */
L_000181897C7E:
    c->rip = 0x181897C7Eull;
    c->xmm[1].f64[0] = c->xmm[1].f64[0] * rdsd(GVA(0x181CB1E80)); /* 000181897C7E: mulsd xmm1, qword ptr [rip + 0x41a1fa] */
    dispatch(c, 0x181897B62ull); return;                         /* 000181897C86: jmp 0x181897b62 */
L_000181897C8B:
    SET64(c->rcx, (c->rbp + 0x1C0ull));                          /* 000181897C8B: lea rcx, [rbp + 0x1c0] */
    push64(c, 0x181897C97ull); dispatch(c, 0x181833E60ull); c->rip = 0x181897C97ull; /* 000181897C92: call 0x181833e60 */
    c->xmm[0] = rdxm(GVA(0x181EAD940));                          /* 000181897C97: movaps xmm0, xmmword ptr [rip + 0x615ca2] */
    SET64(c->rdx, (c->rbp + 0x1A0ull));                          /* 000181897C9E: lea rdx, [rbp + 0x1a0] */
    { XMM _s = c->xmm[1]; c->xmm[1].u64[0] ^= _s.u64[0]; c->xmm[1].u64[1] ^= _s.u64[1]; } /* 000181897CA5: xorps xmm1, xmm1 */
    wrsd((c->rbp + 0x1E0ull), c->xmm[0].f64[0]);                 /* 000181897CA8: movsd qword ptr [rbp + 0x1e0], xmm0 */
    SET32(c->rbx, flags_logicz(c, R32(c->rbx) ^ R32(c->rbx), 4)); /* 000181897CB0: xor ebx, ebx */
    wrsd((c->rbp + 0x1B8ull), c->xmm[1].f64[0]);                 /* 000181897CB2: movsd qword ptr [rbp + 0x1b8], xmm1 */
    SET64(c->rcx, c->rdi);                                       /* 000181897CBA: mov rcx, rdi */
    wrsd((c->rbp + 0x1D8ull), c->xmm[1].f64[0]);                 /* 000181897CBD: movsd qword ptr [rbp + 0x1d8], xmm1 */
    wrxm((c->rbp + 0x1A8ull), c->xmm[0]);                        /* 000181897CC5: movups xmmword ptr [rbp + 0x1a8], xmm0 */
    wr64((c->rbp + 0x1A0ull), (uint64_t)(c->rbx));               /* 000181897CCC: mov qword ptr [rbp + 0x1a0], rbx */
    wrxm((c->rbp + 0x1E8ull), c->xmm[1]);                        /* 000181897CD3: movups xmmword ptr [rbp + 0x1e8], xmm1 */
    push64(c, 0x181897CDFull); dispatch(c, 0x181894C00ull); c->rip = 0x181897CDFull; /* 000181897CDA: call 0x181894c00 */
    sse_load_sd(&c->xmm[1], rdsd((c->rax + 0x18ull)));           /* 000181897CDF: movsd xmm1, qword ptr [rax + 0x18] */
    dispatch(c, 0x181897B62ull); return;                         /* 000181897CE4: jmp 0x181897b62 */
L_000181897CE9:
    sse_load_ss(&c->xmm[0], rdss((c->rdi + 0x50ull)));           /* 000181897CE9: movss xmm0, dword ptr [rdi + 0x50] */
    c->xmm[0].f32[0] = guest_mulss(c->xmm[0].f32[0], rdss(GVA(0x181C7F7A8))); /* 000181897CEE: mulss xmm0, dword ptr [rip + 0x3e7ab2] */
    { float _a = c->xmm[0].f32[0], _b = c->xmm[0].f32[1]; c->xmm[1].f64[0] = _a; c->xmm[1].f64[1] = _b; } /* 000181897CF6: cvtps2pd xmm1, xmm0 */
    dispatch(c, 0x181897B62ull); return;                         /* 000181897CF9: jmp 0x181897b62 */
L_000181897CFE:
    SET64(c->rax, rd64((c->rdi)));                               /* 000181897CFE: mov rax, qword ptr [rdi] */
    SET64(c->rcx, c->rdi);                                       /* 000181897D01: mov rcx, rdi */
    { uint64_t _ct = rd64((c->rax + 0x20ull)); push64(c, 0x181897D07ull); dispatch(c, _ct); } c->rip = 0x181897D07ull; /* 000181897D04: call qword ptr [rax + 0x20] */
    SET64(c->rcx, c->rsi);                                       /* 000181897D07: mov rcx, rsi */
    SET32(c->rbx, (R8L(c->rax)));                                /* 000181897D0A: movzx ebx, al */
    push64(c, 0x181897D12ull); dispatch(c, 0x18186EC90ull); c->rip = 0x181897D12ull; /* 000181897D0D: call 0x18186ec90 */
    wr8((c->rsi), (uint8_t)(0x2u));                              /* 000181897D12: mov byte ptr [rsi], 2 */
    wr8((c->rsi + 0x8ull), (uint8_t)(R8L(c->rbx)));              /* 000181897D15: mov byte ptr [rsi + 8], bl */
    dispatch(c, 0x181897B6Aull); return;                         /* 000181897D18: jmp 0x181897b6a */
L_000181897D1D:
    SET64(c->rax, rd64((c->rdi)));                               /* 000181897D1D: mov rax, qword ptr [rdi] */
    SET64(c->rcx, c->rdi);                                       /* 000181897D20: mov rcx, rdi */
    { uint64_t _ct = rd64((c->rax + 0x28ull)); push64(c, 0x181897D26ull); dispatch(c, _ct); } c->rip = 0x181897D26ull; /* 000181897D23: call qword ptr [rax + 0x28] */
    SET64(c->rcx, (uint64_t)(int64_t)(int32_t)(R32(c->rax)));    /* 000181897D26: movsxd rcx, eax */
    SET64(c->rax, rd64((c->rdi)));                               /* 000181897D29: mov rax, qword ptr [rdi] */
    SET64(c->rbx, rd64((c->rbx + c->rcx*8 + 0x2291790ull)));     /* 000181897D2C: mov rbx, qword ptr [rbx + rcx*8 + 0x2291790] */
    SET64(c->rcx, c->rdi);                                       /* 000181897D34: mov rcx, rdi */
    { uint64_t _ct = rd64((c->rax + 0xD8ull)); push64(c, 0x181897D3Dull); dispatch(c, _ct); } c->rip = 0x181897D3Dull; /* 000181897D37: call qword ptr [rax + 0xd8] */
    SET64(c->rdx, c->rbx);                                       /* 000181897D3D: mov rdx, rbx */
L_000181897D40:
    c->rip = 0x181897D40ull;
    SET64(c->rcx, rd64((c->rax + 0xF0ull)));                     /* 000181897D40: mov rcx, qword ptr [rax + 0xf0] */
    SET64(c->rcx, rd64((c->rcx + 0x4F8ull)));                    /* 000181897D47: mov rcx, qword ptr [rcx + 0x4f8] */
    push64(c, 0x181897D53ull); dispatch(c, 0x18186D240ull); c->rip = 0x181897D53ull; /* 000181897D4E: call 0x18186d240 */
    SET64(c->rbx, c->rax);                                       /* 000181897D53: mov rbx, rax */
    wr32((c->rax + 0x10ull), (uint32_t)(flags_incs(c, rd32((c->rax + 0x10ull)), 4))); /* 000181897D56: inc dword ptr [rax + 0x10] */
    flags_sub(c, rd8((c->rsi)), 0x5u, 1);                        /* 000181897D59: cmp byte ptr [rsi], 5 */
    if (c->cf) goto L_000181897D66;                              /* 000181897D5C: jb 0x181897d66 */
    SET64(c->rcx, c->rsi);                                       /* 000181897D5E: mov rcx, rsi */
    push64(c, 0x181897D66ull); dispatch(c, 0x18186EC90ull); c->rip = 0x181897D66ull; /* 000181897D61: call 0x18186ec90 */
L_000181897D66:
    c->rip = 0x181897D66ull;
    wr8((c->rsi), (uint8_t)(0x5u));                              /* 000181897D66: mov byte ptr [rsi], 5 */
    wr64((c->rsi + 0x8ull), (uint64_t)(c->rbx));                 /* 000181897D69: mov qword ptr [rsi + 8], rbx */
    SET32(c->rax, rd32((c->rbx + 0x10ull)));                     /* 000181897D6D: mov eax, dword ptr [rbx + 0x10] */
    wr32((c->rbx + 0x10ull), (uint32_t)(R32(c->rax)));           /* 000181897D70: mov dword ptr [rbx + 0x10], eax */
    flags_logicz(c, R32(c->rax) & R32(c->rax), 4);               /* 000181897D73: test eax, eax */
    if (!c->zf) { dispatch(c, 0x181897B6Aull); return; }         /* 000181897D75: jne 0x181897b6a */
    SET64(c->rcx, c->rbx);                                       /* 000181897D7B: mov rcx, rbx */
    push64(c, 0x181897D83ull); dispatch(c, 0x18186C650ull); c->rip = 0x181897D83ull; /* 000181897D7E: call 0x18186c650 */
    dispatch(c, 0x181897B6Aull); return;                         /* 000181897D83: jmp 0x181897b6a */
L_000181897D88:
    SET64(c->rax, rd64((c->rdi + 0xD0ull)));                     /* 000181897D88: mov rax, qword ptr [rdi + 0xd0] */
    flags_logicz(c, c->rax & c->rax, 8);                         /* 000181897D8F: test rax, rax */
    if (!c->zf) goto L_000181897DB4;                             /* 000181897D92: jne 0x181897db4 */
    SET64(c->rcx, c->rdi);                                       /* 000181897D94: mov rcx, rdi */
    push64(c, 0x181897D9Cull); dispatch(c, 0x181894A30ull); c->rip = 0x181897D9Cull; /* 000181897D97: call 0x181894a30 */
    flags_logicz(c, c->rax & c->rax, 8);                         /* 000181897D9C: test rax, rax */
    if (!c->zf) goto L_000181897DB4;                             /* 000181897D9F: jne 0x181897db4 */
    SET64(c->rax, rd64((c->rdi)));                               /* 000181897DA1: mov rax, qword ptr [rdi] */
    SET64(c->rcx, c->rdi);                                       /* 000181897DA4: mov rcx, rdi */
    { uint64_t _ct = rd64((c->rax + 0xD8ull)); push64(c, 0x181897DADull); dispatch(c, _ct); } c->rip = 0x181897DADull; /* 000181897DA7: call qword ptr [rax + 0xd8] */
    SET64(c->rax, rd64((c->rax + 0xF0ull)));                     /* 000181897DAD: mov rax, qword ptr [rax + 0xf0] */
L_000181897DB4:
    c->rip = 0x181897DB4ull;
    SET64(c->rdx, (c->rax + 0x10ull));                           /* 000181897DB4: lea rdx, [rax + 0x10] */
    SET64(c->rcx, c->rsi);                                       /* 000181897DB8: mov rcx, rsi */
    push64(c, 0x181897DC0ull); dispatch(c, 0x1818927E0ull); c->rip = 0x181897DC0ull; /* 000181897DBB: call 0x1818927e0 */
    dispatch(c, 0x181897B6Aull); return;                         /* 000181897DC0: jmp 0x181897b6a */
L_000181897DC5:
    SET32(c->rbx, rd32((c->rdi + 0xE8ull)));                     /* 000181897DC5: mov ebx, dword ptr [rdi + 0xe8] */
    SET64(c->rcx, c->rsi);                                       /* 000181897DCB: mov rcx, rsi */
    SET32(c->rbx, op_shr(c, R32(c->rbx), 0x4u, 4));              /* 000181897DCE: shr ebx, 4 */
    SET8L(c->rbx, flags_logicz(c, R8L(c->rbx) & 0x1u, 1));       /* 000181897DD1: and bl, 1 */
    push64(c, 0x181897DD9ull); dispatch(c, 0x18186EC90ull); c->rip = 0x181897DD9ull; /* 000181897DD4: call 0x18186ec90 */
    wr8((c->rsi), (uint8_t)(0x2u));                              /* 000181897DD9: mov byte ptr [rsi], 2 */
    wr8((c->rsi + 0x8ull), (uint8_t)(R8L(c->rbx)));              /* 000181897DDC: mov byte ptr [rsi + 8], bl */
    dispatch(c, 0x181897B6Aull); return;                         /* 000181897DDF: jmp 0x181897b6a */
L_000181897DE4:
    SET32(c->rbx, rd32((c->rdi + 0xE8ull)));                     /* 000181897DE4: mov ebx, dword ptr [rdi + 0xe8] */
    SET64(c->rcx, c->rsi);                                       /* 000181897DEA: mov rcx, rsi */
    SET32(c->rbx, op_shr(c, R32(c->rbx), 0xDu, 4));              /* 000181897DED: shr ebx, 0xd */
    SET8L(c->rbx, flags_logicz(c, R8L(c->rbx) & 0x1u, 1));       /* 000181897DF0: and bl, 1 */
    push64(c, 0x181897DF8ull); dispatch(c, 0x18186EC90ull); c->rip = 0x181897DF8ull; /* 000181897DF3: call 0x18186ec90 */
    wr8((c->rsi), (uint8_t)(0x2u));                              /* 000181897DF8: mov byte ptr [rsi], 2 */
    wr8((c->rsi + 0x8ull), (uint8_t)(R8L(c->rbx)));              /* 000181897DFB: mov byte ptr [rsi + 8], bl */
    dispatch(c, 0x181897B6Aull); return;                         /* 000181897DFE: jmp 0x181897b6a */
L_000181897E03:
    SET64(c->rdx, rd64(GVA(0x182C25828)));                       /* 000181897E03: mov rdx, qword ptr [rip + 0x138da1e] */
    SET64(c->rcx, (c->rbp + (int64_t)(-104)));                   /* 000181897E0A: lea rcx, [rbp - 0x68] */
    push64(c, 0x181897E13ull); dispatch(c, 0x181846580ull); c->rip = 0x181897E13ull; /* 000181897E0E: call 0x181846580 */
    SET64(c->rax, rd64((c->rdi)));                               /* 000181897E13: mov rax, qword ptr [rdi] */
    SET32(c->rdx, flags_logicz(c, R32(c->rdx) ^ R32(c->rdx), 4)); /* 000181897E16: xor edx, edx */
    SET64(c->rcx, c->rdi);                                       /* 000181897E18: mov rcx, rdi */
    { uint64_t _ct = rd64((c->rax + 0xD0ull)); push64(c, 0x181897E21ull); dispatch(c, _ct); } c->rip = 0x181897E21ull; /* 000181897E1B: call qword ptr [rax + 0xd0] */
    SET64(c->r14, c->rax);                                       /* 000181897E21: mov r14, rax */
    flags_logicz(c, c->rax & c->rax, 8);                         /* 000181897E24: test rax, rax */
    if (c->zf) goto L_000181897E2C;                              /* 000181897E27: je 0x181897e2c */
    wr32((c->rax + 0x8ull), (uint32_t)(flags_incs(c, rd32((c->rax + 0x8ull)), 4))); /* 000181897E29: inc dword ptr [rax + 8] */
L_000181897E2C:
    c->rip = 0x181897E2Cull;
    SET64(c->rbx, c->rdi);                                       /* 000181897E2C: mov rbx, rdi */
    SET64(c->r15, flags_logicz(c, c->r15 | 0xFFFFFFFFFFFFFFFFull, 8)); /* 000181897E2F: or r15, 0xffffffffffffffff */
L_000181897E33:
    c->rip = 0x181897E33ull;
    flags_sub(c, c->rbx, c->r14, 8);                             /* 000181897E33: cmp rbx, r14 */
    if (c->zf) goto L_000181897E99;                              /* 000181897E36: je 0x181897e99 */
    SET64(c->rax, rd64((c->rbx + 0xD0ull)));                     /* 000181897E38: mov rax, qword ptr [rbx + 0xd0] */
    flags_logicz(c, c->rax & c->rax, 8);                         /* 000181897E3F: test rax, rax */
    if (!c->zf) goto L_000181897E64;                             /* 000181897E42: jne 0x181897e64 */
    SET64(c->rcx, c->rbx);                                       /* 000181897E44: mov rcx, rbx */
    push64(c, 0x181897E4Cull); dispatch(c, 0x181894A30ull); c->rip = 0x181897E4Cull; /* 000181897E47: call 0x181894a30 */
    flags_logicz(c, c->rax & c->rax, 8);                         /* 000181897E4C: test rax, rax */
    if (!c->zf) goto L_000181897E64;                             /* 000181897E4F: jne 0x181897e64 */
    SET64(c->rax, rd64((c->rbx)));                               /* 000181897E51: mov rax, qword ptr [rbx] */
    SET64(c->rcx, c->rbx);                                       /* 000181897E54: mov rcx, rbx */
    { uint64_t _ct = rd64((c->rax + 0xD8ull)); push64(c, 0x181897E5Dull); dispatch(c, _ct); } c->rip = 0x181897E5Dull; /* 000181897E57: call qword ptr [rax + 0xd8] */
    SET64(c->rax, rd64((c->rax + 0xF0ull)));                     /* 000181897E5D: mov rax, qword ptr [rax + 0xf0] */
L_000181897E64:
    c->rip = 0x181897E64ull;
    SET64(c->rdx, rd64((c->rax + 0x10ull)));                     /* 000181897E64: mov rdx, qword ptr [rax + 0x10] */
    SET64(c->rcx, (c->rbp + (int64_t)(-104)));                   /* 000181897E68: lea rcx, [rbp - 0x68] */
    SET64(c->r9, c->r15);                                        /* 000181897E6C: mov r9, r15 */
    SET32(c->r8, flags_logicz(c, R32(c->r8) ^ R32(c->r8), 4));   /* 000181897E6F: xor r8d, r8d */
    SET64(c->rdx, rd64((c->rdx)));                               /* 000181897E72: mov rdx, qword ptr [rdx] */
    push64(c, 0x181897E7Aull); dispatch(c, 0x181846C60ull); c->rip = 0x181897E7Aull; /* 000181897E75: call 0x181846c60 */
    SET64(c->r9, c->r15);                                        /* 000181897E7A: mov r9, r15 */
    SET64(c->rdx, GVA(0x181C7CF74));                             /* 000181897E7D: lea rdx, [rip + 0x3e50f0] */
    SET32(c->r8, flags_logicz(c, R32(c->r8) ^ R32(c->r8), 4));   /* 000181897E84: xor r8d, r8d */
    SET64(c->rcx, (c->rbp + (int64_t)(-104)));                   /* 000181897E87: lea rcx, [rbp - 0x68] */
    push64(c, 0x181897E90ull); dispatch(c, 0x181846C60ull); c->rip = 0x181897E90ull; /* 000181897E8B: call 0x181846c60 */
    SET64(c->rbx, rd64((c->rbx + 0x30ull)));                     /* 000181897E90: mov rbx, qword ptr [rbx + 0x30] */
    flags_logicz(c, c->rbx & c->rbx, 8);                         /* 000181897E94: test rbx, rbx */
    if (!c->zf) goto L_000181897E33;                             /* 000181897E97: jne 0x181897e33 */
L_000181897E99:
    c->rip = 0x181897E99ull;
    SET64(c->rax, rd64((c->rbp + (int64_t)(-104))));             /* 000181897E99: mov rax, qword ptr [rbp - 0x68] */
    SET64(c->r15, GVA(0x181C7CE7B));                             /* 000181897E9D: lea r15, [rip + 0x3e4fd7] */
    SET64(c->rbx, rd64((c->rbp + (int64_t)(-96))));              /* 000181897EA4: mov rbx, qword ptr [rbp - 0x60] */
    flags_logicz(c, c->rax & c->rax, 8);                         /* 000181897EA8: test rax, rax */
    SET64(c->rcx, c->rdi);                                       /* 000181897EAB: mov rcx, rdi */
    if (!c->zf) { SET64(c->r15, c->rax); }                       /* 000181897EAE: cmovne r15, rax */
    SET64(c->rax, rd64((c->rdi)));                               /* 000181897EB2: mov rax, qword ptr [rdi] */
    { uint64_t _ct = rd64((c->rax + 0xD8ull)); push64(c, 0x181897EBBull); dispatch(c, _ct); } c->rip = 0x181897EBBull; /* 000181897EB5: call qword ptr [rax + 0xd8] */
    SET64(c->r8, c->rbx);                                        /* 000181897EBB: mov r8, rbx */
    SET64(c->rdx, c->r15);                                       /* 000181897EBE: mov rdx, r15 */
    SET64(c->rcx, rd64((c->rax + 0xF0ull)));                     /* 000181897EC1: mov rcx, qword ptr [rax + 0xf0] */
    SET64(c->rcx, rd64((c->rcx + 0x4F8ull)));                    /* 000181897EC8: mov rcx, qword ptr [rcx + 0x4f8] */
    push64(c, 0x181897ED4ull); dispatch(c, 0x18186D270ull); c->rip = 0x181897ED4ull; /* 000181897ECF: call 0x18186d270 */
    SET64(c->rbx, c->rax);                                       /* 000181897ED4: mov rbx, rax */
    wr32((c->rax + 0x10ull), (uint32_t)(flags_incs(c, rd32((c->rax + 0x10ull)), 4))); /* 000181897ED7: inc dword ptr [rax + 0x10] */
    flags_sub(c, rd8((c->rsi)), 0x5u, 1);                        /* 000181897EDA: cmp byte ptr [rsi], 5 */
    if (c->cf) goto L_000181897EE7;                              /* 000181897EDD: jb 0x181897ee7 */
    SET64(c->rcx, c->rsi);                                       /* 000181897EDF: mov rcx, rsi */
    push64(c, 0x181897EE7ull); dispatch(c, 0x18186EC90ull); c->rip = 0x181897EE7ull; /* 000181897EE2: call 0x18186ec90 */
L_000181897EE7:
    c->rip = 0x181897EE7ull;
    wr8((c->rsi), (uint8_t)(0x5u));                              /* 000181897EE7: mov byte ptr [rsi], 5 */
    wr64((c->rsi + 0x8ull), (uint64_t)(c->rbx));                 /* 000181897EEA: mov qword ptr [rsi + 8], rbx */
    SET32(c->rax, rd32((c->rbx + 0x10ull)));                     /* 000181897EEE: mov eax, dword ptr [rbx + 0x10] */
    wr32((c->rbx + 0x10ull), (uint32_t)(R32(c->rax)));           /* 000181897EF1: mov dword ptr [rbx + 0x10], eax */
    flags_logicz(c, R32(c->rax) & R32(c->rax), 4);               /* 000181897EF4: test eax, eax */
    if (!c->zf) goto L_000181897F00;                             /* 000181897EF6: jne 0x181897f00 */
    SET64(c->rcx, c->rbx);                                       /* 000181897EF8: mov rcx, rbx */
    push64(c, 0x181897F00ull); dispatch(c, 0x18186C650ull); c->rip = 0x181897F00ull; /* 000181897EFB: call 0x18186c650 */
L_000181897F00:
    c->rip = 0x181897F00ull;
    flags_logicz(c, c->r14 & c->r14, 8);                         /* 000181897F00: test r14, r14 */
    if (c->zf) goto L_000181897F0D;                              /* 000181897F03: je 0x181897f0d */
    SET64(c->rcx, c->r14);                                       /* 000181897F05: mov rcx, r14 */
    push64(c, 0x181897F0Dull); dispatch(c, 0x181832ED0ull); c->rip = 0x181897F0Dull; /* 000181897F08: call 0x181832ed0 */
L_000181897F0D:
    c->rip = 0x181897F0Dull;
    SET64(c->rcx, (c->rbp + (int64_t)(-104)));                   /* 000181897F0D: lea rcx, [rbp - 0x68] */
    push64(c, 0x181897F16ull); dispatch(c, 0x181846800ull); c->rip = 0x181897F16ull; /* 000181897F11: call 0x181846800 */
    dispatch(c, 0x181897B6Aull); return;                         /* 000181897F16: jmp 0x181897b6a */
L_000181897F1B:
    SET64(c->rdx, rd64((c->rdi + 0x30ull)));                     /* 000181897F1B: mov rdx, qword ptr [rdi + 0x30] */
    SET64(c->rcx, c->rsi);                                       /* 000181897F1F: mov rcx, rsi */
    flags_logicz(c, c->rdx & c->rdx, 8);                         /* 000181897F22: test rdx, rdx */
    if (c->zf) goto L_000181898648;                              /* 000181897F25: je 0x181898648 */
    push64(c, 0x181897F30ull); dispatch(c, 0x181870600ull); c->rip = 0x181897F30ull; /* 000181897F2B: call 0x181870600 */
    dispatch(c, 0x181897B6Aull); return;                         /* 000181897F30: jmp 0x181897b6a */
L_000181897F35:
    SET64(c->rcx, c->rsi);                                       /* 000181897F35: mov rcx, rsi */
    push64(c, 0x181897F3Dull); dispatch(c, 0x18186EC90ull); c->rip = 0x181897F3Dull; /* 000181897F38: call 0x18186ec90 */
    wr8((c->rsi), (uint8_t)(0x0u));                              /* 000181897F3D: mov byte ptr [rsi], 0 */
    SET64(c->rcx, c->rdi);                                       /* 000181897F40: mov rcx, rdi */
    SET64(c->rax, rd64((c->rdi)));                               /* 000181897F43: mov rax, qword ptr [rdi] */
    { uint64_t _ct = rd64((c->rax + 0xD8ull)); push64(c, 0x181897F4Cull); dispatch(c, _ct); } c->rip = 0x181897F4Cull; /* 000181897F46: call qword ptr [rax + 0xd8] */
    SET64(c->rcx, c->rax);                                       /* 000181897F4C: mov rcx, rax */
    push64(c, 0x181897F54ull); dispatch(c, 0x181881290ull); c->rip = 0x181897F54ull; /* 000181897F4F: call 0x181881290 */
    SET8L(c->r9, 0x1u);                                          /* 000181897F54: mov r9b, 1 */
    wr64((c->rsp + 0x20ull), (uint64_t)(c->rdi));                /* 000181897F57: mov qword ptr [rsp + 0x20], rdi */
    SET32(c->r8, flags_logicz(c, R32(c->r8) ^ R32(c->r8), 4));   /* 000181897F5C: xor r8d, r8d */
    SET64(c->rdx, (c->rsp + 0x38ull));                           /* 000181897F5F: lea rdx, [rsp + 0x38] */
    SET64(c->rcx, c->rax);                                       /* 000181897F64: mov rcx, rax */
    sse_load_ss(&c->xmm[1], rdss((c->rax + 0x9D4ull)));          /* 000181897F67: movss xmm1, dword ptr [rax + 0x9d4] */
    sse_load_ss(&c->xmm[0], rdss((c->rax + 0x9D0ull)));          /* 000181897F6F: movss xmm0, dword ptr [rax + 0x9d0] */
    wrss((c->rsp + 0x38ull), c->xmm[0].f32[0]);                  /* 000181897F77: movss dword ptr [rsp + 0x38], xmm0 */
    wrss((c->rsp + 0x3Cull), c->xmm[1].f32[0]);                  /* 000181897F7D: movss dword ptr [rsp + 0x3c], xmm1 */
    push64(c, 0x181897F88ull); dispatch(c, 0x1818AD810ull); c->rip = 0x181897F88ull; /* 000181897F83: call 0x1818ad810 */
    SET64(c->rdx, rd64(GVA(0x182C25828)));                       /* 000181897F88: mov rdx, qword ptr [rip + 0x138d899] */
    SET64(c->rcx, (c->rbp + (int64_t)(-56)));                    /* 000181897F8F: lea rcx, [rbp - 0x38] */
    SET64(c->rbx, c->rax);                                       /* 000181897F93: mov rbx, rax */
    push64(c, 0x181897F9Bull); dispatch(c, 0x181846580ull); c->rip = 0x181897F9Bull; /* 000181897F96: call 0x181846580 */
    flags_logicz(c, c->rbx & c->rbx, 8);                         /* 000181897F9B: test rbx, rbx */
    if (c->zf) goto L_000181898005;                              /* 000181897F9E: je 0x181898005 */
    SET64(c->r15, flags_logicz(c, c->r15 | 0xFFFFFFFFFFFFFFFFull, 8)); /* 000181897FA0: or r15, 0xffffffffffffffff */
L_000181897FA4:
    c->rip = 0x181897FA4ull;
    SET64(c->rax, rd64((c->rbx + 0xD0ull)));                     /* 000181897FA4: mov rax, qword ptr [rbx + 0xd0] */
    flags_logicz(c, c->rax & c->rax, 8);                         /* 000181897FAB: test rax, rax */
    if (!c->zf) goto L_000181897FD0;                             /* 000181897FAE: jne 0x181897fd0 */
    SET64(c->rcx, c->rbx);                                       /* 000181897FB0: mov rcx, rbx */
    push64(c, 0x181897FB8ull); dispatch(c, 0x181894A30ull); c->rip = 0x181897FB8ull; /* 000181897FB3: call 0x181894a30 */
    flags_logicz(c, c->rax & c->rax, 8);                         /* 000181897FB8: test rax, rax */
    if (!c->zf) goto L_000181897FD0;                             /* 000181897FBB: jne 0x181897fd0 */
    SET64(c->rax, rd64((c->rbx)));                               /* 000181897FBD: mov rax, qword ptr [rbx] */
    SET64(c->rcx, c->rbx);                                       /* 000181897FC0: mov rcx, rbx */
    { uint64_t _ct = rd64((c->rax + 0xD8ull)); push64(c, 0x181897FC9ull); dispatch(c, _ct); } c->rip = 0x181897FC9ull; /* 000181897FC3: call qword ptr [rax + 0xd8] */
    SET64(c->rax, rd64((c->rax + 0xF0ull)));                     /* 000181897FC9: mov rax, qword ptr [rax + 0xf0] */
L_000181897FD0:
    c->rip = 0x181897FD0ull;
    SET64(c->rdx, rd64((c->rax + 0x10ull)));                     /* 000181897FD0: mov rdx, qword ptr [rax + 0x10] */
    SET64(c->rcx, (c->rbp + (int64_t)(-56)));                    /* 000181897FD4: lea rcx, [rbp - 0x38] */
    SET64(c->r9, c->r15);                                        /* 000181897FD8: mov r9, r15 */
    SET32(c->r8, flags_logicz(c, R32(c->r8) ^ R32(c->r8), 4));   /* 000181897FDB: xor r8d, r8d */
    SET64(c->rdx, rd64((c->rdx)));                               /* 000181897FDE: mov rdx, qword ptr [rdx] */
    push64(c, 0x181897FE6ull); dispatch(c, 0x181846C60ull); c->rip = 0x181897FE6ull; /* 000181897FE1: call 0x181846c60 */
    SET64(c->r9, c->r15);                                        /* 000181897FE6: mov r9, r15 */
    SET64(c->rdx, GVA(0x181C7CF74));                             /* 000181897FE9: lea rdx, [rip + 0x3e4f84] */
    SET32(c->r8, flags_logicz(c, R32(c->r8) ^ R32(c->r8), 4));   /* 000181897FF0: xor r8d, r8d */
    SET64(c->rcx, (c->rbp + (int64_t)(-56)));                    /* 000181897FF3: lea rcx, [rbp - 0x38] */
    push64(c, 0x181897FFCull); dispatch(c, 0x181846C60ull); c->rip = 0x181897FFCull; /* 000181897FF7: call 0x181846c60 */
    SET64(c->rbx, rd64((c->rbx + 0x30ull)));                     /* 000181897FFC: mov rbx, qword ptr [rbx + 0x30] */
    flags_logicz(c, c->rbx & c->rbx, 8);                         /* 000181898000: test rbx, rbx */
    if (!c->zf) goto L_000181897FA4;                             /* 000181898003: jne 0x181897fa4 */
L_000181898005:
    c->rip = 0x181898005ull;
    SET64(c->rax, rd64((c->rbp + (int64_t)(-56))));              /* 000181898005: mov rax, qword ptr [rbp - 0x38] */
    SET64(c->r15, GVA(0x181C7CE7B));                             /* 000181898009: lea r15, [rip + 0x3e4e6b] */
    SET64(c->rbx, rd64((c->rbp + (int64_t)(-48))));              /* 000181898010: mov rbx, qword ptr [rbp - 0x30] */
    flags_logicz(c, c->rax & c->rax, 8);                         /* 000181898014: test rax, rax */
    SET64(c->rcx, c->rdi);                                       /* 000181898017: mov rcx, rdi */
    if (!c->zf) { SET64(c->r15, c->rax); }                       /* 00018189801A: cmovne r15, rax */
    SET64(c->rax, rd64((c->rdi)));                               /* 00018189801E: mov rax, qword ptr [rdi] */
    { uint64_t _ct = rd64((c->rax + 0xD8ull)); push64(c, 0x181898027ull); dispatch(c, _ct); } c->rip = 0x181898027ull; /* 000181898021: call qword ptr [rax + 0xd8] */
    SET64(c->r8, c->rbx);                                        /* 000181898027: mov r8, rbx */
    SET64(c->rdx, c->r15);                                       /* 00018189802A: mov rdx, r15 */
    SET64(c->rcx, rd64((c->rax + 0xF0ull)));                     /* 00018189802D: mov rcx, qword ptr [rax + 0xf0] */
    SET64(c->rcx, rd64((c->rcx + 0x4F8ull)));                    /* 000181898034: mov rcx, qword ptr [rcx + 0x4f8] */
    push64(c, 0x181898040ull); dispatch(c, 0x18186D270ull); c->rip = 0x181898040ull; /* 00018189803B: call 0x18186d270 */
    SET64(c->rbx, c->rax);                                       /* 000181898040: mov rbx, rax */
    wr32((c->rax + 0x10ull), (uint32_t)(flags_incs(c, rd32((c->rax + 0x10ull)), 4))); /* 000181898043: inc dword ptr [rax + 0x10] */
    flags_sub(c, rd8((c->rsi)), 0x5u, 1);                        /* 000181898046: cmp byte ptr [rsi], 5 */
    if (c->cf) goto L_000181898053;                              /* 000181898049: jb 0x181898053 */
    SET64(c->rcx, c->rsi);                                       /* 00018189804B: mov rcx, rsi */
    push64(c, 0x181898053ull); dispatch(c, 0x18186EC90ull); c->rip = 0x181898053ull; /* 00018189804E: call 0x18186ec90 */
L_000181898053:
    c->rip = 0x181898053ull;
    wr8((c->rsi), (uint8_t)(0x5u));                              /* 000181898053: mov byte ptr [rsi], 5 */
    wr64((c->rsi + 0x8ull), (uint64_t)(c->rbx));                 /* 000181898056: mov qword ptr [rsi + 8], rbx */
    SET32(c->rax, rd32((c->rbx + 0x10ull)));                     /* 00018189805A: mov eax, dword ptr [rbx + 0x10] */
    wr32((c->rbx + 0x10ull), (uint32_t)(R32(c->rax)));           /* 00018189805D: mov dword ptr [rbx + 0x10], eax */
    flags_logicz(c, R32(c->rax) & R32(c->rax), 4);               /* 000181898060: test eax, eax */
    if (!c->zf) goto L_00018189806C;                             /* 000181898062: jne 0x18189806c */
    SET64(c->rcx, c->rbx);                                       /* 000181898064: mov rcx, rbx */
    push64(c, 0x18189806Cull); dispatch(c, 0x18186C650ull); c->rip = 0x18189806Cull; /* 000181898067: call 0x18186c650 */
L_00018189806C:
    c->rip = 0x18189806Cull;
    SET64(c->rcx, (c->rbp + (int64_t)(-56)));                    /* 00018189806C: lea rcx, [rbp - 0x38] */
    push64(c, 0x181898075ull); dispatch(c, 0x181846800ull); c->rip = 0x181898075ull; /* 000181898070: call 0x181846800 */
    dispatch(c, 0x181897B6Aull); return;                         /* 000181898075: jmp 0x181897b6a */
L_00018189807A:
    SET64(c->rax, rd64((c->rdi)));                               /* 00018189807A: mov rax, qword ptr [rdi] */
    SET32(c->rbx, flags_logicz(c, R32(c->rbx) ^ R32(c->rbx), 4)); /* 00018189807D: xor ebx, ebx */
    SET64(c->rcx, c->rdi);                                       /* 00018189807F: mov rcx, rdi */
    wr64((c->rsp + 0x60ull), (uint64_t)(c->rbx));                /* 000181898082: mov qword ptr [rsp + 0x60], rbx */
    wr64((c->rsp + 0x68ull), (uint64_t)(c->rbx));                /* 000181898087: mov qword ptr [rsp + 0x68], rbx */
    wr64((c->rsp + 0x70ull), (uint64_t)(c->rbx));                /* 00018189808C: mov qword ptr [rsp + 0x70], rbx */
    { uint64_t _ct = rd64((c->rax + 0xB8ull)); push64(c, 0x181898097ull); dispatch(c, _ct); } c->rip = 0x181898097ull; /* 000181898091: call qword ptr [rax + 0xb8] */
    SET64(c->rcx, c->rax);                                       /* 000181898097: mov rcx, rax */
    SET64(c->rdx, rd64((c->rax)));                               /* 00018189809A: mov rdx, qword ptr [rax] */
    { uint64_t _ct = rd64((c->rdx + 0x60ull)); push64(c, 0x1818980A0ull); dispatch(c, _ct); } c->rip = 0x1818980A0ull; /* 00018189809D: call qword ptr [rdx + 0x60] */
    SET64(c->r15, flags_logicz(c, c->r15 | 0xFFFFFFFFFFFFFFFFull, 8)); /* 0001818980A0: or r15, 0xffffffffffffffff */
    SET64(c->r12, c->rax);                                       /* 0001818980A4: mov r12, rax */
    flags_logicz(c, c->rax & c->rax, 8);                         /* 0001818980A7: test rax, rax */
    if (c->zf) goto L_0001818980BB;                              /* 0001818980AA: je 0x1818980bb */
    SET64(c->r14, c->r15);                                       /* 0001818980AC: mov r14, r15 */
    /* nop */                                                    /* 0001818980AF: nop  */
L_0001818980B0:
    c->rip = 0x1818980B0ull;
    SET64(c->r14, flags_incs(c, c->r14, 8));                     /* 0001818980B0: inc r14 */
    flags_sub(c, rd8((c->rax + c->r14*1)), R8L(c->rbx), 1);      /* 0001818980B3: cmp byte ptr [rax + r14], bl */
    if (!c->zf) goto L_0001818980B0;                             /* 0001818980B7: jne 0x1818980b0 */
    goto L_0001818980BE;                                         /* 0001818980B9: jmp 0x1818980be */
L_0001818980BB:
    c->rip = 0x1818980BBull;
    SET64(c->r14, c->rbx);                                       /* 0001818980BB: mov r14, rbx */
L_0001818980BE:
    c->rip = 0x1818980BEull;
    SET64(c->rdx, (c->r14 + 0x1ull));                            /* 0001818980BE: lea rdx, [r14 + 1] */
    SET64(c->rcx, (c->rsp + 0x60ull));                           /* 0001818980C2: lea rcx, [rsp + 0x60] */
    push64(c, 0x1818980CCull); dispatch(c, 0x18186BEC0ull); c->rip = 0x1818980CCull; /* 0001818980C7: call 0x18186bec0 */
    SET64(c->r13, rd64((c->rsp + 0x60ull)));                     /* 0001818980CC: mov r13, qword ptr [rsp + 0x60] */
    flags_logicz(c, c->r14 & c->r14, 8);                         /* 0001818980D1: test r14, r14 */
    if (c->zf) goto L_0001818981A7;                              /* 0001818980D4: je 0x1818981a7 */
    flags_sub(c, c->r14, 0x20ull, 8);                            /* 0001818980DA: cmp r14, 0x20 */
    if (c->cf) goto L_000181898172;                              /* 0001818980DE: jb 0x181898172 */
    SET64(c->rcx, (c->r13 + (int64_t)(-1)));                     /* 0001818980E4: lea rcx, [r13 - 1] */
    SET64(c->rax, (c->r12 + (int64_t)(-1)));                     /* 0001818980E8: lea rax, [r12 - 1] */
    SET64(c->rcx, flags_add(c, c->rcx, c->r14, 8));              /* 0001818980ED: add rcx, r14 */
    SET64(c->rax, flags_add(c, c->rax, c->r14, 8));              /* 0001818980F0: add rax, r14 */
    flags_sub(c, c->r13, c->rax, 8);                             /* 0001818980F3: cmp r13, rax */
    if ((!c->cf && !c->zf)) goto L_0001818980FD;                 /* 0001818980F6: ja 0x1818980fd */
    flags_sub(c, c->rcx, c->r12, 8);                             /* 0001818980F8: cmp rcx, r12 */
    if (!c->cf) goto L_000181898172;                             /* 0001818980FB: jae 0x181898172 */
L_0001818980FD:
    c->rip = 0x1818980FDull;
    c->xmm[3] = rdxm(GVA(0x181CA7520));                          /* 0001818980FD: movdqa xmm3, xmmword ptr [rip + 0x40f41b] */
    SET64(c->rdx, c->r14);                                       /* 000181898105: mov rdx, r14 */
    c->xmm[4] = rdxm(GVA(0x181CA7510));                          /* 000181898108: movdqa xmm4, xmmword ptr [rip + 0x40f400] */
    SET64(c->rdx, flags_logicz(c, c->rdx & 0xFFFFFFFFFFFFFFE0ull, 8)); /* 000181898110: and rdx, 0xffffffffffffffe0 */
    SET64(c->rcx, c->r13);                                       /* 000181898114: mov rcx, r13 */
    SET64(c->rax, c->r12);                                       /* 000181898117: mov rax, r12 */
    SET64(c->rcx, flags_sub(c, c->rcx, c->r12, 8));              /* 00018189811A: sub rcx, r12 */
    /* nop */                                                    /* 00018189811D: nop dword ptr [rax] */
L_000181898120:
    c->rip = 0x181898120ull;
    c->xmm[0] = rdxm((c->rax));                                  /* 000181898120: movdqu xmm0, xmmword ptr [rax] */
    SET64(c->rax, (c->rax + 0x20ull));                           /* 000181898124: lea rax, [rax + 0x20] */
    SET64(c->rbx, flags_add(c, c->rbx, 0x20ull, 8));             /* 000181898128: add rbx, 0x20 */
    c->xmm[2] = c->xmm[3];                                       /* 00018189812C: movdqa xmm2, xmm3 */
    c->xmm[1] = c->xmm[4];                                       /* 000181898130: movdqa xmm1, xmm4 */
    { XMM _d = c->xmm[2], _s = c->xmm[0]; c->xmm[2].u8[0] = (_d.u8[0] == _s.u8[0]) ? UINT64_C(255) : 0; c->xmm[2].u8[1] = (_d.u8[1] == _s.u8[1]) ? UINT64_C(255) : 0; c->xmm[2].u8[2] = (_d.u8[2] == _s.u8[2]) ? UINT64_C(255) : 0; c->xmm[2].u8[3] = (_d.u8[3] == _s.u8[3]) ? UINT64_C(255) : 0; c->xmm[2].u8[4] = (_d.u8[4] == _s.u8[4]) ? UINT64_C(255) : 0; c->xmm[2].u8[5] = (_d.u8[5] == _s.u8[5]) ? UINT64_C(255) : 0; c->xmm[2].u8[6] = (_d.u8[6] == _s.u8[6]) ? UINT64_C(255) : 0; c->xmm[2].u8[7] = (_d.u8[7] == _s.u8[7]) ? UINT64_C(255) : 0; c->xmm[2].u8[8] = (_d.u8[8] == _s.u8[8]) ? UINT64_C(255) : 0; c->xmm[2].u8[9] = (_d.u8[9] == _s.u8[9]) ? UINT64_C(255) : 0; c->xmm[2].u8[10] = (_d.u8[10] == _s.u8[10]) ? UINT64_C(255) : 0; c->xmm[2].u8[11] = (_d.u8[11] == _s.u8[11]) ? UINT64_C(255) : 0; c->xmm[2].u8[12] = (_d.u8[12] == _s.u8[12]) ? UINT64_C(255) : 0; c->xmm[2].u8[13] = (_d.u8[13] == _s.u8[13]) ? UINT64_C(255) : 0; c->xmm[2].u8[14] = (_d.u8[14] == _s.u8[14]) ? UINT64_C(255) : 0; c->xmm[2].u8[15] = (_d.u8[15] == _s.u8[15]) ? UINT64_C(255) : 0; } /* 000181898134: pcmpeqb xmm2, xmm0 */
    { XMM _s = c->xmm[2]; c->xmm[1].u64[0] &= _s.u64[0]; c->xmm[1].u64[1] &= _s.u64[1]; } /* 000181898138: pand xmm1, xmm2 */
    { XMM _s = c->xmm[0]; c->xmm[2].u64[0] = ~c->xmm[2].u64[0] & _s.u64[0]; c->xmm[2].u64[1] = ~c->xmm[2].u64[1] & _s.u64[1]; } /* 00018189813C: pandn xmm2, xmm0 */
    { XMM _s = c->xmm[2]; c->xmm[1].u64[0] |= _s.u64[0]; c->xmm[1].u64[1] |= _s.u64[1]; } /* 000181898140: por xmm1, xmm2 */
    wrxm((c->rcx + c->rax*1 + (int64_t)(-32)), c->xmm[1]);       /* 000181898144: movdqu xmmword ptr [rcx + rax - 0x20], xmm1 */
    c->xmm[0] = rdxm((c->rax + (int64_t)(-16)));                 /* 00018189814A: movdqu xmm0, xmmword ptr [rax - 0x10] */
    c->xmm[2] = c->xmm[0];                                       /* 00018189814F: movdqa xmm2, xmm0 */
    { XMM _d = c->xmm[2], _s = c->xmm[3]; c->xmm[2].u8[0] = (_d.u8[0] == _s.u8[0]) ? UINT64_C(255) : 0; c->xmm[2].u8[1] = (_d.u8[1] == _s.u8[1]) ? UINT64_C(255) : 0; c->xmm[2].u8[2] = (_d.u8[2] == _s.u8[2]) ? UINT64_C(255) : 0; c->xmm[2].u8[3] = (_d.u8[3] == _s.u8[3]) ? UINT64_C(255) : 0; c->xmm[2].u8[4] = (_d.u8[4] == _s.u8[4]) ? UINT64_C(255) : 0; c->xmm[2].u8[5] = (_d.u8[5] == _s.u8[5]) ? UINT64_C(255) : 0; c->xmm[2].u8[6] = (_d.u8[6] == _s.u8[6]) ? UINT64_C(255) : 0; c->xmm[2].u8[7] = (_d.u8[7] == _s.u8[7]) ? UINT64_C(255) : 0; c->xmm[2].u8[8] = (_d.u8[8] == _s.u8[8]) ? UINT64_C(255) : 0; c->xmm[2].u8[9] = (_d.u8[9] == _s.u8[9]) ? UINT64_C(255) : 0; c->xmm[2].u8[10] = (_d.u8[10] == _s.u8[10]) ? UINT64_C(255) : 0; c->xmm[2].u8[11] = (_d.u8[11] == _s.u8[11]) ? UINT64_C(255) : 0; c->xmm[2].u8[12] = (_d.u8[12] == _s.u8[12]) ? UINT64_C(255) : 0; c->xmm[2].u8[13] = (_d.u8[13] == _s.u8[13]) ? UINT64_C(255) : 0; c->xmm[2].u8[14] = (_d.u8[14] == _s.u8[14]) ? UINT64_C(255) : 0; c->xmm[2].u8[15] = (_d.u8[15] == _s.u8[15]) ? UINT64_C(255) : 0; } /* 000181898153: pcmpeqb xmm2, xmm3 */
    c->xmm[1] = c->xmm[2];                                       /* 000181898157: movdqa xmm1, xmm2 */
    { XMM _s = c->xmm[4]; c->xmm[2].u64[0] &= _s.u64[0]; c->xmm[2].u64[1] &= _s.u64[1]; } /* 00018189815B: pand xmm2, xmm4 */
    { XMM _s = c->xmm[0]; c->xmm[1].u64[0] = ~c->xmm[1].u64[0] & _s.u64[0]; c->xmm[1].u64[1] = ~c->xmm[1].u64[1] & _s.u64[1]; } /* 00018189815F: pandn xmm1, xmm0 */
    { XMM _s = c->xmm[2]; c->xmm[1].u64[0] |= _s.u64[0]; c->xmm[1].u64[1] |= _s.u64[1]; } /* 000181898163: por xmm1, xmm2 */
    wrxm((c->rcx + c->rax*1 + (int64_t)(-16)), c->xmm[1]);       /* 000181898167: movdqu xmmword ptr [rcx + rax - 0x10], xmm1 */
    flags_sub(c, c->rbx, c->rdx, 8);                             /* 00018189816D: cmp rbx, rdx */
    if (c->cf) goto L_000181898120;                              /* 000181898170: jb 0x181898120 */
L_000181898172:
    c->rip = 0x181898172ull;
    flags_sub(c, c->rbx, c->r14, 8);                             /* 000181898172: cmp rbx, r14 */
    if (!c->cf) goto L_0001818981A7;                             /* 000181898175: jae 0x1818981a7 */
    SET64(c->r9, c->r13);                                        /* 000181898177: mov r9, r13 */
    SET64(c->rdx, (c->rbx + c->r12*1));                          /* 00018189817A: lea rdx, [rbx + r12] */
    SET64(c->r9, flags_sub(c, c->r9, c->r12, 8));                /* 00018189817E: sub r9, r12 */
    SET64(c->r8, c->r14);                                        /* 000181898181: mov r8, r14 */
    SET64(c->r8, flags_sub(c, c->r8, c->rbx, 8));                /* 000181898184: sub r8, rbx */
    SET32(c->rcx, 0x2Fu);                                        /* 000181898187: mov ecx, 0x2f */
    /* nop */                                                    /* 00018189818C: nop dword ptr [rax] */
L_000181898190:
    c->rip = 0x181898190ull;
    SET32(c->rax, (rd8((c->rdx))));                              /* 000181898190: movzx eax, byte ptr [rdx] */
    SET64(c->rdx, (c->rdx + 0x1ull));                            /* 000181898193: lea rdx, [rdx + 1] */
    flags_sub(c, R8L(c->rax), 0x5Cu, 1);                         /* 000181898197: cmp al, 0x5c */
    SET32(c->rax, (c->zf) ? (uint32_t)(R32(c->rcx)) : R32(c->rax)); /* 000181898199: cmove eax, ecx */
    wr8((c->rdx + c->r9*1 + (int64_t)(-1)), (uint8_t)(R8L(c->rax))); /* 00018189819C: mov byte ptr [rdx + r9 - 1], al */
    SET64(c->r8, flags_sub(c, c->r8, 0x1ull, 8));                /* 0001818981A1: sub r8, 1 */
    if (!c->zf) goto L_000181898190;                             /* 0001818981A5: jne 0x181898190 */
L_0001818981A7:
    c->rip = 0x1818981A7ull;
    SET64(c->rcx, (c->rsp + 0x30ull));                           /* 0001818981A7: lea rcx, [rsp + 0x30] */
    wr8((c->r14 + c->r13*1), (uint8_t)(0x0u));                   /* 0001818981AC: mov byte ptr [r14 + r13], 0 */
    push64(c, 0x1818981B6ull); dispatch(c, 0x181843D20ull); c->rip = 0x1818981B6ull; /* 0001818981B1: call 0x181843d20 */
    SET64(c->r8, (c->rsp + 0x30ull));                            /* 0001818981B6: lea r8, [rsp + 0x30] */
    SET64(c->rdx, c->r14);                                       /* 0001818981BB: mov rdx, r14 */
    SET64(c->rcx, c->r13);                                       /* 0001818981BE: mov rcx, r13 */
    push64(c, 0x1818981C6ull); dispatch(c, 0x1818855C0ull); c->rip = 0x1818981C6ull; /* 0001818981C1: call 0x1818855c0 */
    SET64(c->rax, rd64((c->rdi)));                               /* 0001818981C6: mov rax, qword ptr [rdi] */
    SET64(c->rcx, c->rdi);                                       /* 0001818981C9: mov rcx, rdi */
    { uint64_t _ct = rd64((c->rax + 0xD8ull)); push64(c, 0x1818981D2ull); dispatch(c, _ct); } c->rip = 0x1818981D2ull; /* 0001818981CC: call qword ptr [rax + 0xd8] */
    SET64(c->rdx, rd64((c->rsp + 0x30ull)));                     /* 0001818981D2: mov rdx, qword ptr [rsp + 0x30] */
    SET64(c->rdx, flags_logicz(c, c->rdx & 0xFFFFFFFFFFFFFFFCull, 8)); /* 0001818981D7: and rdx, 0xfffffffffffffffc */
    SET64(c->rcx, rd64((c->rax + 0xF0ull)));                     /* 0001818981DB: mov rcx, qword ptr [rax + 0xf0] */
    SET64(c->rax, 0x7FFFFFFFFFFFFFFFull);                        /* 0001818981E2: movabs rax, 0x7fffffffffffffff */
    SET64(c->r8, rd64((c->rdx)));                                /* 0001818981EC: mov r8, qword ptr [rdx] */
    SET64(c->rdx, flags_add(c, c->rdx, 0xCull, 8));              /* 0001818981EF: add rdx, 0xc */
    SET64(c->r8, flags_logicz(c, c->r8 & c->rax, 8));            /* 0001818981F3: and r8, rax */
    SET64(c->rcx, rd64((c->rcx + 0x4F8ull)));                    /* 0001818981F6: mov rcx, qword ptr [rcx + 0x4f8] */
    push64(c, 0x181898202ull); dispatch(c, 0x18186D270ull); c->rip = 0x181898202ull; /* 0001818981FD: call 0x18186d270 */
    SET64(c->rbx, c->rax);                                       /* 000181898202: mov rbx, rax */
    wr32((c->rax + 0x10ull), (uint32_t)(flags_incs(c, rd32((c->rax + 0x10ull)), 4))); /* 000181898205: inc dword ptr [rax + 0x10] */
    flags_sub(c, rd8((c->rsi)), 0x5u, 1);                        /* 000181898208: cmp byte ptr [rsi], 5 */
    if (c->cf) goto L_000181898215;                              /* 00018189820B: jb 0x181898215 */
    SET64(c->rcx, c->rsi);                                       /* 00018189820D: mov rcx, rsi */
    push64(c, 0x181898215ull); dispatch(c, 0x18186EC90ull); c->rip = 0x181898215ull; /* 000181898210: call 0x18186ec90 */
L_000181898215:
    c->rip = 0x181898215ull;
    wr8((c->rsi), (uint8_t)(0x5u));                              /* 000181898215: mov byte ptr [rsi], 5 */
    wr64((c->rsi + 0x8ull), (uint64_t)(c->rbx));                 /* 000181898218: mov qword ptr [rsi + 8], rbx */
    SET32(c->rax, rd32((c->rbx + 0x10ull)));                     /* 00018189821C: mov eax, dword ptr [rbx + 0x10] */
    wr32((c->rbx + 0x10ull), (uint32_t)(R32(c->rax)));           /* 00018189821F: mov dword ptr [rbx + 0x10], eax */
    flags_logicz(c, R32(c->rax) & R32(c->rax), 4);               /* 000181898222: test eax, eax */
    if (!c->zf) goto L_00018189822E;                             /* 000181898224: jne 0x18189822e */
    SET64(c->rcx, c->rbx);                                       /* 000181898226: mov rcx, rbx */
    push64(c, 0x18189822Eull); dispatch(c, 0x18186C650ull); c->rip = 0x18189822Eull; /* 000181898229: call 0x18186c650 */
L_00018189822E:
    c->rip = 0x18189822Eull;
    SET64(c->rdx, rd64((c->rsp + 0x30ull)));                     /* 00018189822E: mov rdx, qword ptr [rsp + 0x30] */
    SET64(c->rdx, flags_logicz(c, c->rdx & 0xFFFFFFFFFFFFFFFCull, 8)); /* 000181898233: and rdx, 0xfffffffffffffffc */
    { uint32_t _v = (uint32_t)(R32(c->r15));                     /* 000181898237: lock xadd dword ptr [rdx + 8], r15d */
      uint32_t _old = atomic_xadd32((c->rdx + 0x8ull), _v);      /* 000181898237: lock xadd dword ptr [rdx + 8], r15d */
      SET32(c->r15, _old);                                       /* 000181898237: lock xadd dword ptr [rdx + 8], r15d */
      flags_add(c, _old, _v, 4); }                               /* 000181898237: lock xadd dword ptr [rdx + 8], r15d */
    SET32(c->rax, (c->r15 + (int64_t)(-1)));                     /* 00018189823D: lea eax, [r15 - 1] */
    flags_logicz(c, R32(c->rax) & R32(c->rax), 4);               /* 000181898241: test eax, eax */
    if (!c->zf) goto L_000181898252;                             /* 000181898243: jne 0x181898252 */
    SET64(c->rcx, rd64(GVA(0x182C25828)));                       /* 000181898245: mov rcx, qword ptr [rip + 0x138d5dc] */
    SET64(c->rax, rd64((c->rcx)));                               /* 00018189824C: mov rax, qword ptr [rcx] */
    { uint64_t _ct = rd64((c->rax + 0x60ull)); push64(c, 0x181898252ull); dispatch(c, _ct); } c->rip = 0x181898252ull; /* 00018189824F: call qword ptr [rax + 0x60] */
L_000181898252:
    c->rip = 0x181898252ull;
    SET64(c->rcx, rd64(GVA(0x182C25828)));                       /* 000181898252: mov rcx, qword ptr [rip + 0x138d5cf] */
    SET64(c->rdx, rd64((c->rsp + 0x60ull)));                     /* 000181898259: mov rdx, qword ptr [rsp + 0x60] */
    SET64(c->rax, rd64((c->rcx)));                               /* 00018189825E: mov rax, qword ptr [rcx] */
    { uint64_t _ct = rd64((c->rax + 0x60ull)); push64(c, 0x181898264ull); dispatch(c, _ct); } c->rip = 0x181898264ull; /* 000181898261: call qword ptr [rax + 0x60] */
    dispatch(c, 0x181897B6Aull); return;                         /* 000181898264: jmp 0x181897b6a */
L_000181898269:
    SET64(c->rcx, c->rsi);                                       /* 000181898269: mov rcx, rsi */
    push64(c, 0x181898271ull); dispatch(c, 0x18186EC90ull); c->rip = 0x181898271ull; /* 00018189826C: call 0x18186ec90 */
    wr8((c->rsi), (uint8_t)(0x2u));                              /* 000181898271: mov byte ptr [rsi], 2 */
    wr8((c->rsi + 0x8ull), (uint8_t)(0x1u));                     /* 000181898274: mov byte ptr [rsi + 8], 1 */
    dispatch(c, 0x181897B6Aull); return;                         /* 000181898278: jmp 0x181897b6a */
L_00018189827D:
    SET64(c->rax, rd64((c->rdi)));                               /* 00018189827D: mov rax, qword ptr [rdi] */
    SET64(c->rcx, c->rdi);                                       /* 000181898280: mov rcx, rdi */
    { uint64_t _ct = rd64((c->rax + 0xD8ull)); push64(c, 0x181898289ull); dispatch(c, _ct); } c->rip = 0x181898289ull; /* 000181898283: call qword ptr [rax + 0xd8] */
    SET64(c->rdx, GVA(0x181EB48D0));                             /* 000181898289: lea rdx, [rip + 0x61c640] */
    goto L_000181897D40;                                         /* 000181898290: jmp 0x181897d40 */
L_000181898295:
    SET32(c->rax, rd32((c->rdi + 0xE8ull)));                     /* 000181898295: mov eax, dword ptr [rdi + 0xe8] */
    SET64(c->rcx, c->rsi);                                       /* 00018189829B: mov rcx, rsi */
    SET32(c->rax, flags_logicz(c, R32(c->rax) & 0x180u, 4));     /* 00018189829E: and eax, 0x180 */
    if (c->zf) goto L_0001818982BD;                              /* 0001818982A3: je 0x1818982bd */
    flags_sub(c, R32(c->rax), 0x180u, 4);                        /* 0001818982A5: cmp eax, 0x180 */
    SET8L(c->rbx, ((c->zf) ? 1 : 0));                            /* 0001818982AA: sete bl */
    push64(c, 0x1818982B2ull); dispatch(c, 0x18186EC90ull); c->rip = 0x1818982B2ull; /* 0001818982AD: call 0x18186ec90 */
    wr8((c->rsi), (uint8_t)(0x2u));                              /* 0001818982B2: mov byte ptr [rsi], 2 */
    wr8((c->rsi + 0x8ull), (uint8_t)(R8L(c->rbx)));              /* 0001818982B5: mov byte ptr [rsi + 8], bl */
    dispatch(c, 0x181897B6Aull); return;                         /* 0001818982B8: jmp 0x181897b6a */
L_0001818982BD:
    c->rip = 0x1818982BDull;
    push64(c, 0x1818982C2ull); dispatch(c, 0x18186EC90ull); c->rip = 0x1818982C2ull; /* 0001818982BD: call 0x18186ec90 */
    wr8((c->rsi), (uint8_t)(0x1u));                              /* 0001818982C2: mov byte ptr [rsi], 1 */
    dispatch(c, 0x181897B6Aull); return;                         /* 0001818982C5: jmp 0x181897b6a */
L_0001818982CA:
    { XMM _s = c->xmm[1]; c->xmm[1].u64[0] ^= _s.u64[0]; c->xmm[1].u64[1] ^= _s.u64[1]; } /* 0001818982CA: xorps xmm1, xmm1 */
    dispatch(c, 0x181897B62ull); return;                         /* 0001818982CD: jmp 0x181897b62 */
L_0001818982D2:
    SET64(c->rax, rd64((c->rdi)));                               /* 0001818982D2: mov rax, qword ptr [rdi] */
    SET64(c->rcx, c->rdi);                                       /* 0001818982D5: mov rcx, rdi */
    { uint64_t _ct = rd64((c->rax + 0xA8ull)); push64(c, 0x1818982DEull); dispatch(c, _ct); } c->rip = 0x1818982DEull; /* 0001818982D8: call qword ptr [rax + 0xa8] */
    flags_sub(c, rd64((c->rdi + 0x70ull)), 0x0ull, 8);           /* 0001818982DE: cmp qword ptr [rdi + 0x70], 0 */
    sse_load_ss(&c->xmm[1], rdss((c->rax + 0x9D4ull)));          /* 0001818982E3: movss xmm1, dword ptr [rax + 0x9d4] */
    sse_load_ss(&c->xmm[0], rdss((c->rax + 0x9D0ull)));          /* 0001818982EB: movss xmm0, dword ptr [rax + 0x9d0] */
    wrss((c->rsp + 0x40ull), c->xmm[0].f32[0]);                  /* 0001818982F3: movss dword ptr [rsp + 0x40], xmm0 */
    wrss((c->rsp + 0x44ull), c->xmm[1].f32[0]);                  /* 0001818982F9: movss dword ptr [rsp + 0x44], xmm1 */
    if (!c->zf) goto L_00018189834D;                             /* 0001818982FF: jne 0x18189834d */
    SET64(c->rcx, rd64((c->rdi + 0x30ull)));                     /* 000181898301: mov rcx, qword ptr [rdi + 0x30] */
    flags_logicz(c, c->rcx & c->rcx, 8);                         /* 000181898305: test rcx, rcx */
    if (c->zf) goto L_000181898315;                              /* 000181898308: je 0x181898315 */
    SET8L(c->rdx, 0x1u);                                         /* 00018189830A: mov dl, 1 */
    push64(c, 0x181898311ull); dispatch(c, 0x1818937E0ull); c->rip = 0x181898311ull; /* 00018189830C: call 0x1818937e0 */
    flags_logicz(c, R8L(c->rax) & R8L(c->rax), 1);               /* 000181898311: test al, al */
    if (!c->zf) goto L_00018189834D;                             /* 000181898313: jne 0x18189834d */
L_000181898315:
    c->rip = 0x181898315ull;
    SET64(c->rdx, (c->rbp + 0x200ull));                          /* 000181898315: lea rdx, [rbp + 0x200] */
    SET64(c->rcx, c->rdi);                                       /* 00018189831C: mov rcx, rdi */
    push64(c, 0x181898324ull); dispatch(c, 0x18189CC90ull); c->rip = 0x181898324ull; /* 00018189831F: call 0x18189cc90 */
    SET64(c->r8, (c->rsp + 0x40ull));                            /* 000181898324: lea r8, [rsp + 0x40] */
    SET64(c->rdx, (c->rsp + 0x48ull));                           /* 000181898329: lea rdx, [rsp + 0x48] */
    SET64(c->rcx, (c->rbp + 0x200ull));                          /* 00018189832E: lea rcx, [rbp + 0x200] */
    push64(c, 0x18189833Aull); dispatch(c, 0x181834670ull); c->rip = 0x18189833Aull; /* 000181898335: call 0x181834670 */
    sse_load_ss(&c->xmm[0], rdss((c->rsp + 0x48ull)));           /* 00018189833A: movss xmm0, dword ptr [rsp + 0x48] */
    c->xmm[0].f32[0] = guest_addss(c->xmm[0].f32[0], rdss(GVA(0x181C7EB24))); /* 000181898340: addss xmm0, dword ptr [rip + 0x3e67dc] */
    goto L_000181897C3F;                                         /* 000181898348: jmp 0x181897c3f */
L_00018189834D:
    c->rip = 0x18189834Dull;
    SET64(c->r14, rd64((c->rdi + 0x78ull)));                     /* 00018189834D: mov r14, qword ptr [rdi + 0x78] */
    SET32(c->rbx, flags_logicz(c, R32(c->rbx) ^ R32(c->rbx), 4)); /* 000181898351: xor ebx, ebx */
    flags_logicz(c, c->r14 & c->r14, 8);                         /* 000181898353: test r14, r14 */
    if (!c->zf) goto L_000181898396;                             /* 000181898356: jne 0x181898396 */
    SET64(c->rcx, rd64((c->rdi + 0x30ull)));                     /* 000181898358: mov rcx, qword ptr [rdi + 0x30] */
    flags_logicz(c, c->rcx & c->rcx, 8);                         /* 00018189835C: test rcx, rcx */
    if (c->zf) goto L_00018189836D;                              /* 00018189835F: je 0x18189836d */
    SET8L(c->rdx, 0x1u);                                         /* 000181898361: mov dl, 1 */
    push64(c, 0x181898368ull); dispatch(c, 0x1818933F0ull); c->rip = 0x181898368ull; /* 000181898363: call 0x1818933f0 */
    SET64(c->r14, c->rax);                                       /* 000181898368: mov r14, rax */
    goto L_000181898396;                                         /* 00018189836B: jmp 0x181898396 */
L_00018189836D:
    c->rip = 0x18189836Dull;
    SET64(c->rax, rd64((c->rdi)));                               /* 00018189836D: mov rax, qword ptr [rdi] */
    SET64(c->rcx, c->rdi);                                       /* 000181898370: mov rcx, rdi */
    { uint64_t _ct = rd64((c->rax + 0xA8ull)); push64(c, 0x181898379ull); dispatch(c, _ct); } c->rip = 0x181898379ull; /* 000181898373: call qword ptr [rax + 0xa8] */
    flags_logicz(c, c->rax & c->rax, 8);                         /* 000181898379: test rax, rax */
    if (c->zf) goto L_000181898393;                              /* 00018189837C: je 0x181898393 */
    SET64(c->rax, rd64((c->rdi)));                               /* 00018189837E: mov rax, qword ptr [rdi] */
    SET64(c->rcx, c->rdi);                                       /* 000181898381: mov rcx, rdi */
    { uint64_t _ct = rd64((c->rax + 0xA8ull)); push64(c, 0x18189838Aull); dispatch(c, _ct); } c->rip = 0x18189838Aull; /* 000181898384: call qword ptr [rax + 0xa8] */
    SET64(c->r14, rd64((c->rax + 0x100ull)));                    /* 00018189838A: mov r14, qword ptr [rax + 0x100] */
    goto L_000181898396;                                         /* 000181898391: jmp 0x181898396 */
L_000181898393:
    c->rip = 0x181898393ull;
    SET64(c->r14, c->rbx);                                       /* 000181898393: mov r14, rbx */
L_000181898396:
    c->rip = 0x181898396ull;
    SET64(c->rax, rd64((c->rdi + 0x80ull)));                     /* 000181898396: mov rax, qword ptr [rdi + 0x80] */
    flags_logicz(c, c->rax & c->rax, 8);                         /* 00018189839D: test rax, rax */
    if (!c->zf) goto L_0001818983B6;                             /* 0001818983A0: jne 0x1818983b6 */
    SET64(c->rcx, rd64((c->rdi + 0x30ull)));                     /* 0001818983A2: mov rcx, qword ptr [rdi + 0x30] */
    flags_logicz(c, c->rcx & c->rcx, 8);                         /* 0001818983A6: test rcx, rcx */
    if (c->zf) goto L_00018189844E;                              /* 0001818983A9: je 0x18189844e */
    SET8L(c->rdx, 0x1u);                                         /* 0001818983AF: mov dl, 1 */
    push64(c, 0x1818983B6ull); dispatch(c, 0x181893460ull); c->rip = 0x1818983B6ull; /* 0001818983B1: call 0x181893460 */
L_0001818983B6:
    c->rip = 0x1818983B6ull;
    SET64(c->rbx, c->rax);                                       /* 0001818983B6: mov rbx, rax */
L_0001818983B9:
    c->rip = 0x1818983B9ull;
    flags_logicz(c, c->r14 & c->r14, 8);                         /* 0001818983B9: test r14, r14 */
    if (c->zf) goto L_0001818983D1;                              /* 0001818983BC: je 0x1818983d1 */
    SET64(c->rax, rd64((c->rdi)));                               /* 0001818983BE: mov rax, qword ptr [rdi] */
    SET64(c->rcx, c->rdi);                                       /* 0001818983C1: mov rcx, rdi */
    { uint64_t _ct = rd64((c->rax + 0xA8ull)); push64(c, 0x1818983CAull); dispatch(c, _ct); } c->rip = 0x1818983CAull; /* 0001818983C4: call qword ptr [rax + 0xa8] */
    wr64((c->rax + 0x120ull), (uint64_t)(c->r14));               /* 0001818983CA: mov qword ptr [rax + 0x120], r14 */
L_0001818983D1:
    c->rip = 0x1818983D1ull;
    flags_logicz(c, c->rbx & c->rbx, 8);                         /* 0001818983D1: test rbx, rbx */
    if (c->zf) goto L_0001818983E9;                              /* 0001818983D4: je 0x1818983e9 */
    SET64(c->rax, rd64((c->rdi)));                               /* 0001818983D6: mov rax, qword ptr [rdi] */
    SET64(c->rcx, c->rdi);                                       /* 0001818983D9: mov rcx, rdi */
    { uint64_t _ct = rd64((c->rax + 0xA8ull)); push64(c, 0x1818983E2ull); dispatch(c, _ct); } c->rip = 0x1818983E2ull; /* 0001818983DC: call qword ptr [rax + 0xa8] */
    wr64((c->rax + 0x128ull), (uint64_t)(c->rbx));               /* 0001818983E2: mov qword ptr [rax + 0x128], rbx */
L_0001818983E9:
    c->rip = 0x1818983E9ull;
    SET64(c->rcx, (c->rbp + 0x230ull));                          /* 0001818983E9: lea rcx, [rbp + 0x230] */
    push64(c, 0x1818983F5ull); dispatch(c, 0x181834E60ull); c->rip = 0x1818983F5ull; /* 0001818983F0: call 0x181834e60 */
    SET64(c->rdx, (c->rbp + 0x230ull));                          /* 0001818983F5: lea rdx, [rbp + 0x230] */
    SET64(c->rcx, c->rdi);                                       /* 0001818983FC: mov rcx, rdi */
    push64(c, 0x181898404ull); dispatch(c, 0x181893810ull); c->rip = 0x181898404ull; /* 0001818983FF: call 0x181893810 */
    SET64(c->rax, rd64((c->rdi)));                               /* 000181898404: mov rax, qword ptr [rdi] */
    SET64(c->rcx, c->rdi);                                       /* 000181898407: mov rcx, rdi */
    { uint64_t _ct = rd64((c->rax + 0xA8ull)); push64(c, 0x181898410ull); dispatch(c, _ct); } c->rip = 0x181898410ull; /* 00018189840A: call qword ptr [rax + 0xa8] */
    SET64(c->rcx, (c->rbp + 0x230ull));                          /* 000181898410: lea rcx, [rbp + 0x230] */
    wr64((c->rax + 0x130ull), (uint64_t)(c->rcx));               /* 000181898417: mov qword ptr [rax + 0x130], rcx */
    SET64(c->rcx, c->rdi);                                       /* 00018189841E: mov rcx, rdi */
    SET64(c->rax, rd64((c->rdi)));                               /* 000181898421: mov rax, qword ptr [rdi] */
    { uint64_t _ct = rd64((c->rax + 0xA8ull)); push64(c, 0x18189842Aull); dispatch(c, _ct); } c->rip = 0x18189842Aull; /* 000181898424: call qword ptr [rax + 0xa8] */
    SET64(c->rdx, (c->rsp + 0x48ull));                           /* 00018189842A: lea rdx, [rsp + 0x48] */
    SET64(c->rcx, (c->rax + 0x110ull));                          /* 00018189842F: lea rcx, [rax + 0x110] */
    push64(c, 0x18189843Bull); dispatch(c, 0x1819864C0ull); c->rip = 0x18189843Bull; /* 000181898436: call 0x1819864c0 */
    sse_load_ss(&c->xmm[0], rdss((c->rsp + 0x48ull)));           /* 00018189843B: movss xmm0, dword ptr [rsp + 0x48] */
    c->xmm[0].f32[0] = guest_addss(c->xmm[0].f32[0], rdss(GVA(0x181C7EB24))); /* 000181898441: addss xmm0, dword ptr [rip + 0x3e66db] */
    goto L_000181897C3F;                                         /* 000181898449: jmp 0x181897c3f */
L_00018189844E:
    c->rip = 0x18189844Eull;
    SET64(c->rax, rd64((c->rdi)));                               /* 00018189844E: mov rax, qword ptr [rdi] */
    SET64(c->rcx, c->rdi);                                       /* 000181898451: mov rcx, rdi */
    { uint64_t _ct = rd64((c->rax + 0xA8ull)); push64(c, 0x18189845Aull); dispatch(c, _ct); } c->rip = 0x18189845Aull; /* 000181898454: call qword ptr [rax + 0xa8] */
    flags_logicz(c, c->rax & c->rax, 8);                         /* 00018189845A: test rax, rax */
    if (c->zf) goto L_0001818983B9;                              /* 00018189845D: je 0x1818983b9 */
    SET64(c->rax, rd64((c->rdi)));                               /* 000181898463: mov rax, qword ptr [rdi] */
    SET64(c->rcx, c->rdi);                                       /* 000181898466: mov rcx, rdi */
    { uint64_t _ct = rd64((c->rax + 0xA8ull)); push64(c, 0x18189846Full); dispatch(c, _ct); } c->rip = 0x18189846Full; /* 000181898469: call qword ptr [rax + 0xa8] */
    SET64(c->rbx, rd64((c->rax + 0x108ull)));                    /* 00018189846F: mov rbx, qword ptr [rax + 0x108] */
    goto L_0001818983B9;                                         /* 000181898476: jmp 0x1818983b9 */
L_00018189847B:
    SET64(c->rax, rd64((c->rdi)));                               /* 00018189847B: mov rax, qword ptr [rdi] */
    SET64(c->rcx, c->rdi);                                       /* 00018189847E: mov rcx, rdi */
    { uint64_t _ct = rd64((c->rax + 0xA8ull)); push64(c, 0x181898487ull); dispatch(c, _ct); } c->rip = 0x181898487ull; /* 000181898481: call qword ptr [rax + 0xa8] */
    flags_sub(c, rd64((c->rdi + 0x70ull)), 0x0ull, 8);           /* 000181898487: cmp qword ptr [rdi + 0x70], 0 */
    sse_load_ss(&c->xmm[1], rdss((c->rax + 0x9D4ull)));          /* 00018189848C: movss xmm1, dword ptr [rax + 0x9d4] */
    sse_load_ss(&c->xmm[0], rdss((c->rax + 0x9D0ull)));          /* 000181898494: movss xmm0, dword ptr [rax + 0x9d0] */
    wrss((c->rsp + 0x50ull), c->xmm[0].f32[0]);                  /* 00018189849C: movss dword ptr [rsp + 0x50], xmm0 */
    wrss((c->rsp + 0x54ull), c->xmm[1].f32[0]);                  /* 0001818984A2: movss dword ptr [rsp + 0x54], xmm1 */
    if (!c->zf) goto L_0001818984F6;                             /* 0001818984A8: jne 0x1818984f6 */
    SET64(c->rcx, rd64((c->rdi + 0x30ull)));                     /* 0001818984AA: mov rcx, qword ptr [rdi + 0x30] */
    flags_logicz(c, c->rcx & c->rcx, 8);                         /* 0001818984AE: test rcx, rcx */
    if (c->zf) goto L_0001818984BE;                              /* 0001818984B1: je 0x1818984be */
    SET8L(c->rdx, 0x1u);                                         /* 0001818984B3: mov dl, 1 */
    push64(c, 0x1818984BAull); dispatch(c, 0x1818937E0ull); c->rip = 0x1818984BAull; /* 0001818984B5: call 0x1818937e0 */
    flags_logicz(c, R8L(c->rax) & R8L(c->rax), 1);               /* 0001818984BA: test al, al */
    if (!c->zf) goto L_0001818984F6;                             /* 0001818984BC: jne 0x1818984f6 */
L_0001818984BE:
    c->rip = 0x1818984BEull;
    SET64(c->rdx, (c->rbp + 0x218ull));                          /* 0001818984BE: lea rdx, [rbp + 0x218] */
    SET64(c->rcx, c->rdi);                                       /* 0001818984C5: mov rcx, rdi */
    push64(c, 0x1818984CDull); dispatch(c, 0x18189CC90ull); c->rip = 0x1818984CDull; /* 0001818984C8: call 0x18189cc90 */
    SET64(c->r8, (c->rsp + 0x50ull));                            /* 0001818984CD: lea r8, [rsp + 0x50] */
    SET64(c->rdx, (c->rsp + 0x58ull));                           /* 0001818984D2: lea rdx, [rsp + 0x58] */
    SET64(c->rcx, (c->rbp + 0x218ull));                          /* 0001818984D7: lea rcx, [rbp + 0x218] */
    push64(c, 0x1818984E3ull); dispatch(c, 0x181834670ull); c->rip = 0x1818984E3ull; /* 0001818984DE: call 0x181834670 */
    sse_load_ss(&c->xmm[0], rdss((c->rsp + 0x5Cull)));           /* 0001818984E3: movss xmm0, dword ptr [rsp + 0x5c] */
    c->xmm[0].f32[0] = guest_addss(c->xmm[0].f32[0], rdss(GVA(0x181C7EB24))); /* 0001818984E9: addss xmm0, dword ptr [rip + 0x3e6633] */
    goto L_000181897C3F;                                         /* 0001818984F1: jmp 0x181897c3f */
L_0001818984F6:
    c->rip = 0x1818984F6ull;
    SET64(c->r14, rd64((c->rdi + 0x78ull)));                     /* 0001818984F6: mov r14, qword ptr [rdi + 0x78] */
    SET32(c->rbx, flags_logicz(c, R32(c->rbx) ^ R32(c->rbx), 4)); /* 0001818984FA: xor ebx, ebx */
    flags_logicz(c, c->r14 & c->r14, 8);                         /* 0001818984FC: test r14, r14 */
    if (!c->zf) goto L_00018189853F;                             /* 0001818984FF: jne 0x18189853f */
    SET64(c->rcx, rd64((c->rdi + 0x30ull)));                     /* 000181898501: mov rcx, qword ptr [rdi + 0x30] */
    flags_logicz(c, c->rcx & c->rcx, 8);                         /* 000181898505: test rcx, rcx */
    if (c->zf) goto L_000181898516;                              /* 000181898508: je 0x181898516 */
    SET8L(c->rdx, 0x1u);                                         /* 00018189850A: mov dl, 1 */
    push64(c, 0x181898511ull); dispatch(c, 0x1818933F0ull); c->rip = 0x181898511ull; /* 00018189850C: call 0x1818933f0 */
    SET64(c->r14, c->rax);                                       /* 000181898511: mov r14, rax */
    goto L_00018189853F;                                         /* 000181898514: jmp 0x18189853f */
L_000181898516:
    c->rip = 0x181898516ull;
    SET64(c->rax, rd64((c->rdi)));                               /* 000181898516: mov rax, qword ptr [rdi] */
    SET64(c->rcx, c->rdi);                                       /* 000181898519: mov rcx, rdi */
    { uint64_t _ct = rd64((c->rax + 0xA8ull)); push64(c, 0x181898522ull); dispatch(c, _ct); } c->rip = 0x181898522ull; /* 00018189851C: call qword ptr [rax + 0xa8] */
    flags_logicz(c, c->rax & c->rax, 8);                         /* 000181898522: test rax, rax */
    if (c->zf) goto L_00018189853C;                              /* 000181898525: je 0x18189853c */
    SET64(c->rax, rd64((c->rdi)));                               /* 000181898527: mov rax, qword ptr [rdi] */
    SET64(c->rcx, c->rdi);                                       /* 00018189852A: mov rcx, rdi */
    { uint64_t _ct = rd64((c->rax + 0xA8ull)); push64(c, 0x181898533ull); dispatch(c, _ct); } c->rip = 0x181898533ull; /* 00018189852D: call qword ptr [rax + 0xa8] */
    SET64(c->r14, rd64((c->rax + 0x100ull)));                    /* 000181898533: mov r14, qword ptr [rax + 0x100] */
    goto L_00018189853F;                                         /* 00018189853A: jmp 0x18189853f */
L_00018189853C:
    c->rip = 0x18189853Cull;
    SET64(c->r14, c->rbx);                                       /* 00018189853C: mov r14, rbx */
L_00018189853F:
    c->rip = 0x18189853Full;
    SET64(c->rax, rd64((c->rdi + 0x80ull)));                     /* 00018189853F: mov rax, qword ptr [rdi + 0x80] */
    flags_logicz(c, c->rax & c->rax, 8);                         /* 000181898546: test rax, rax */
    if (!c->zf) goto L_00018189855F;                             /* 000181898549: jne 0x18189855f */
    SET64(c->rcx, rd64((c->rdi + 0x30ull)));                     /* 00018189854B: mov rcx, qword ptr [rdi + 0x30] */
    flags_logicz(c, c->rcx & c->rcx, 8);                         /* 00018189854F: test rcx, rcx */
    if (c->zf) goto L_0001818985F7;                              /* 000181898552: je 0x1818985f7 */
    SET8L(c->rdx, 0x1u);                                         /* 000181898558: mov dl, 1 */
    push64(c, 0x18189855Full); dispatch(c, 0x181893460ull); c->rip = 0x18189855Full; /* 00018189855A: call 0x181893460 */
L_00018189855F:
    c->rip = 0x18189855Full;
    SET64(c->rbx, c->rax);                                       /* 00018189855F: mov rbx, rax */
L_000181898562:
    c->rip = 0x181898562ull;
    flags_logicz(c, c->r14 & c->r14, 8);                         /* 000181898562: test r14, r14 */
    if (c->zf) goto L_00018189857A;                              /* 000181898565: je 0x18189857a */
    SET64(c->rax, rd64((c->rdi)));                               /* 000181898567: mov rax, qword ptr [rdi] */
    SET64(c->rcx, c->rdi);                                       /* 00018189856A: mov rcx, rdi */
    { uint64_t _ct = rd64((c->rax + 0xA8ull)); push64(c, 0x181898573ull); dispatch(c, _ct); } c->rip = 0x181898573ull; /* 00018189856D: call qword ptr [rax + 0xa8] */
    wr64((c->rax + 0x120ull), (uint64_t)(c->r14));               /* 000181898573: mov qword ptr [rax + 0x120], r14 */
L_00018189857A:
    c->rip = 0x18189857Aull;
    flags_logicz(c, c->rbx & c->rbx, 8);                         /* 00018189857A: test rbx, rbx */
    if (c->zf) goto L_000181898592;                              /* 00018189857D: je 0x181898592 */
    SET64(c->rax, rd64((c->rdi)));                               /* 00018189857F: mov rax, qword ptr [rdi] */
    SET64(c->rcx, c->rdi);                                       /* 000181898582: mov rcx, rdi */
    { uint64_t _ct = rd64((c->rax + 0xA8ull)); push64(c, 0x18189858Bull); dispatch(c, _ct); } c->rip = 0x18189858Bull; /* 000181898585: call qword ptr [rax + 0xa8] */
    wr64((c->rax + 0x128ull), (uint64_t)(c->rbx));               /* 00018189858B: mov qword ptr [rax + 0x128], rbx */
L_000181898592:
    c->rip = 0x181898592ull;
    SET64(c->rcx, (c->rbp + 0x270ull));                          /* 000181898592: lea rcx, [rbp + 0x270] */
    push64(c, 0x18189859Eull); dispatch(c, 0x181834E60ull); c->rip = 0x18189859Eull; /* 000181898599: call 0x181834e60 */
    SET64(c->rdx, (c->rbp + 0x270ull));                          /* 00018189859E: lea rdx, [rbp + 0x270] */
    SET64(c->rcx, c->rdi);                                       /* 0001818985A5: mov rcx, rdi */
    push64(c, 0x1818985ADull); dispatch(c, 0x181893810ull); c->rip = 0x1818985ADull; /* 0001818985A8: call 0x181893810 */
    SET64(c->rax, rd64((c->rdi)));                               /* 0001818985AD: mov rax, qword ptr [rdi] */
    SET64(c->rcx, c->rdi);                                       /* 0001818985B0: mov rcx, rdi */
    { uint64_t _ct = rd64((c->rax + 0xA8ull)); push64(c, 0x1818985B9ull); dispatch(c, _ct); } c->rip = 0x1818985B9ull; /* 0001818985B3: call qword ptr [rax + 0xa8] */
    SET64(c->rcx, (c->rbp + 0x270ull));                          /* 0001818985B9: lea rcx, [rbp + 0x270] */
    wr64((c->rax + 0x130ull), (uint64_t)(c->rcx));               /* 0001818985C0: mov qword ptr [rax + 0x130], rcx */
    SET64(c->rcx, c->rdi);                                       /* 0001818985C7: mov rcx, rdi */
    SET64(c->rax, rd64((c->rdi)));                               /* 0001818985CA: mov rax, qword ptr [rdi] */
    { uint64_t _ct = rd64((c->rax + 0xA8ull)); push64(c, 0x1818985D3ull); dispatch(c, _ct); } c->rip = 0x1818985D3ull; /* 0001818985CD: call qword ptr [rax + 0xa8] */
    SET64(c->rdx, (c->rsp + 0x58ull));                           /* 0001818985D3: lea rdx, [rsp + 0x58] */
    SET64(c->rcx, (c->rax + 0x110ull));                          /* 0001818985D8: lea rcx, [rax + 0x110] */
    push64(c, 0x1818985E4ull); dispatch(c, 0x1819864C0ull); c->rip = 0x1818985E4ull; /* 0001818985DF: call 0x1819864c0 */
    sse_load_ss(&c->xmm[0], rdss((c->rsp + 0x5Cull)));           /* 0001818985E4: movss xmm0, dword ptr [rsp + 0x5c] */
    c->xmm[0].f32[0] = guest_addss(c->xmm[0].f32[0], rdss(GVA(0x181C7EB24))); /* 0001818985EA: addss xmm0, dword ptr [rip + 0x3e6532] */
    goto L_000181897C3F;                                         /* 0001818985F2: jmp 0x181897c3f */
L_0001818985F7:
    c->rip = 0x1818985F7ull;
    SET64(c->rax, rd64((c->rdi)));                               /* 0001818985F7: mov rax, qword ptr [rdi] */
    SET64(c->rcx, c->rdi);                                       /* 0001818985FA: mov rcx, rdi */
    { uint64_t _ct = rd64((c->rax + 0xA8ull)); push64(c, 0x181898603ull); dispatch(c, _ct); } c->rip = 0x181898603ull; /* 0001818985FD: call qword ptr [rax + 0xa8] */
    flags_logicz(c, c->rax & c->rax, 8);                         /* 000181898603: test rax, rax */
    if (c->zf) goto L_000181898562;                              /* 000181898606: je 0x181898562 */
    SET64(c->rax, rd64((c->rdi)));                               /* 00018189860C: mov rax, qword ptr [rdi] */
    SET64(c->rcx, c->rdi);                                       /* 00018189860F: mov rcx, rdi */
    { uint64_t _ct = rd64((c->rax + 0xA8ull)); push64(c, 0x181898618ull); dispatch(c, _ct); } c->rip = 0x181898618ull; /* 000181898612: call qword ptr [rax + 0xa8] */
    SET64(c->rbx, rd64((c->rax + 0x108ull)));                    /* 000181898618: mov rbx, qword ptr [rax + 0x108] */
    goto L_000181898562;                                         /* 00018189861F: jmp 0x181898562 */
L_000181898624:
    SET32(c->rax, rd32((c->rdi + 0xE8ull)));                     /* 000181898624: mov eax, dword ptr [rdi + 0xe8] */
    SET64(c->rcx, c->rsi);                                       /* 00018189862A: mov rcx, rsi */
    SET32(c->rax, flags_logicz(c, R32(c->rax) & 0x60u, 4));      /* 00018189862D: and eax, 0x60 */
    if (c->zf) goto L_000181898648;                              /* 000181898630: je 0x181898648 */
    flags_sub(c, R32(c->rax), 0x60u, 4);                         /* 000181898632: cmp eax, 0x60 */
    SET8L(c->rbx, ((c->zf) ? 1 : 0));                            /* 000181898635: sete bl */
    push64(c, 0x18189863Dull); dispatch(c, 0x18186EC90ull); c->rip = 0x18189863Dull; /* 000181898638: call 0x18186ec90 */
    wr8((c->rsi), (uint8_t)(0x2u));                              /* 00018189863D: mov byte ptr [rsi], 2 */
    wr8((c->rsi + 0x8ull), (uint8_t)(R8L(c->rbx)));              /* 000181898640: mov byte ptr [rsi + 8], bl */
    dispatch(c, 0x181897B6Aull); return;                         /* 000181898643: jmp 0x181897b6a */
L_000181898648:
    c->rip = 0x181898648ull;
    push64(c, 0x18189864Dull); dispatch(c, 0x18186EC90ull); c->rip = 0x18189864Dull; /* 000181898648: call 0x18186ec90 */
    wr8((c->rsi), (uint8_t)(0x0u));                              /* 00018189864D: mov byte ptr [rsi], 0 */
    dispatch(c, 0x181897B6Aull); return;                         /* 000181898650: jmp 0x181897b6a */
L_000181898655:
    SET32(c->rax, (uint64_t)(int32_t)(int16_t)(rd16((c->rdi + 0xECull)))); /* 000181898655: movsx eax, word ptr [rdi + 0xec] */
    c->xmm[1].u64[0] = (uint32_t)(R32(c->rax)); c->xmm[1].u64[1] = 0; /* 00018189865C: movd xmm1, eax */
    { XMM _s = c->xmm[1]; int32_t _a = _s.i32[0], _b = _s.i32[1]; c->xmm[1].f64[0] = _a; c->xmm[1].f64[1] = _b; } /* 000181898660: cvtdq2pd xmm1, xmm1 */
    dispatch(c, 0x181897B62ull); return;                         /* 000181898664: jmp 0x181897b62 */
L_000181898669:
    SET32(c->rax, rd32((c->rdi + 0xE8ull)));                     /* 000181898669: mov eax, dword ptr [rdi + 0xe8] */
    SET32(c->rax, flags_logicz(c, R32(c->rax) & 0x600u, 4));     /* 00018189866F: and eax, 0x600 */
    if (c->zf) goto L_0001818987A2;                              /* 000181898674: je 0x1818987a2 */
    flags_sub(c, R32(c->rax), 0x600u, 4);                        /* 00018189867A: cmp eax, 0x600 */
    SET64(c->rcx, c->rsi);                                       /* 00018189867F: mov rcx, rsi */
    SET8L(c->rbx, ((c->zf) ? 1 : 0));                            /* 000181898682: sete bl */
    push64(c, 0x18189868Aull); dispatch(c, 0x18186EC90ull); c->rip = 0x18189868Aull; /* 000181898685: call 0x18186ec90 */
    wr8((c->rsi), (uint8_t)(0x2u));                              /* 00018189868A: mov byte ptr [rsi], 2 */
    wr8((c->rsi + 0x8ull), (uint8_t)(R8L(c->rbx)));              /* 00018189868D: mov byte ptr [rsi + 8], bl */
    dispatch(c, 0x181897B6Aull); return;                         /* 000181898690: jmp 0x181897b6a */
L_000181898695:
    SET64(c->rax, rd64((c->rdi)));                               /* 000181898695: mov rax, qword ptr [rdi] */
    SET64(c->rcx, c->rdi);                                       /* 000181898698: mov rcx, rdi */
    { uint64_t _ct = rd64((c->rax + 0xD8ull)); push64(c, 0x1818986A1ull); dispatch(c, _ct); } c->rip = 0x1818986A1ull; /* 00018189869B: call qword ptr [rax + 0xd8] */
    SET32(c->r8, flags_logicz(c, R32(c->r8) ^ R32(c->r8), 4));   /* 0001818986A1: xor r8d, r8d */
    SET32(c->rdx, 0x98u);                                        /* 0001818986A4: mov edx, 0x98 */
    SET64(c->r13, c->rax);                                       /* 0001818986A9: mov r13, rax */
    SET64(c->rcx, rd64((c->rax + 0xF0ull)));                     /* 0001818986AC: mov rcx, qword ptr [rax + 0xf0] */
    SET64(c->rcx, rd64((c->rcx + 0x520ull)));                    /* 0001818986B3: mov rcx, qword ptr [rcx + 0x520] */
    SET64(c->r9, rd64((c->rcx)));                                /* 0001818986BA: mov r9, qword ptr [rcx] */
    { uint64_t _ct = rd64((c->r9 + 0x50ull)); push64(c, 0x1818986C1ull); dispatch(c, _ct); } c->rip = 0x1818986C1ull; /* 0001818986BD: call qword ptr [r9 + 0x50] */
    SET32(c->rbx, flags_logicz(c, R32(c->rbx) ^ R32(c->rbx), 4)); /* 0001818986C1: xor ebx, ebx */
    flags_logicz(c, c->rax & c->rax, 8);                         /* 0001818986C3: test rax, rax */
    if (c->zf) goto L_0001818986D8;                              /* 0001818986C6: je 0x1818986d8 */
    SET64(c->rdx, c->r13);                                       /* 0001818986C8: mov rdx, r13 */
    SET64(c->rcx, c->rax);                                       /* 0001818986CB: mov rcx, rax */
    push64(c, 0x1818986D3ull); dispatch(c, 0x1818C89C0ull); c->rip = 0x1818986D3ull; /* 0001818986CE: call 0x1818c89c0 */
    SET64(c->r14, c->rax);                                       /* 0001818986D3: mov r14, rax */
    goto L_0001818986DB;                                         /* 0001818986D6: jmp 0x1818986db */
L_0001818986D8:
    c->rip = 0x1818986D8ull;
    SET64(c->r14, c->rbx);                                       /* 0001818986D8: mov r14, rbx */
L_0001818986DB:
    c->rip = 0x1818986DBull;
    SET64(c->r12, rd64((c->rdi + 0xF8ull)));                     /* 0001818986DB: mov r12, qword ptr [rdi + 0xf8] */
    flags_logicz(c, c->r12 & c->r12, 8);                         /* 0001818986E2: test r12, r12 */
    if (c->zf) goto L_00018189876C;                              /* 0001818986E5: je 0x18189876c */
    flags_sub(c, rd8((c->r12 + 0x18ull)), R8L(c->rbx), 1);       /* 0001818986EB: cmp byte ptr [r12 + 0x18], bl */
    if (c->zf) goto L_00018189876C;                              /* 0001818986F0: je 0x18189876c */
    SET32(c->rax, rd32((c->r12 + 0x8ull)));                      /* 0001818986F2: mov eax, dword ptr [r12 + 8] */
    flags_sub(c, rd8((c->r12 + 0x19ull)), R8L(c->rbx), 1);       /* 0001818986F7: cmp byte ptr [r12 + 0x19], bl */
    if (c->zf) goto L_000181898700;                              /* 0001818986FC: je 0x181898700 */
    SET32(c->rax, flags_decs(c, R32(c->rax), 4));                /* 0001818986FE: dec eax */
L_000181898700:
    c->rip = 0x181898700ull;
    flags_logicz(c, R32(c->rax) & R32(c->rax), 4);               /* 000181898700: test eax, eax */
    if (c->zf) goto L_00018189876C;                              /* 000181898702: je 0x18189876c */
    SET32(c->r15, R32(c->rax));                                  /* 000181898704: mov r15d, eax */
    /* nop */                                                    /* 000181898707: nop word ptr [rax + rax] */
L_000181898710:
    c->rip = 0x181898710ull;
    SET64(c->rdx, rd64((c->r12)));                               /* 000181898710: mov rdx, qword ptr [r12] */
    SET64(c->rcx, c->r13);                                       /* 000181898714: mov rcx, r13 */
    SET64(c->rdx, flags_add(c, c->rdx, c->rbx, 8));              /* 000181898717: add rdx, rbx */
    push64(c, 0x18189871Full); dispatch(c, 0x18197AC70ull); c->rip = 0x18189871Full; /* 00018189871A: call 0x18197ac70 */
    SET64(c->rdi, c->rax);                                       /* 00018189871F: mov rdi, rax */
    flags_logicz(c, c->rax & c->rax, 8);                         /* 000181898722: test rax, rax */
    if (c->zf) goto L_00018189875F;                              /* 000181898725: je 0x18189875f */
    SET64(c->rdx, c->rax);                                       /* 000181898727: mov rdx, rax */
    SET64(c->rcx, (c->rbp + (int64_t)(-8)));                     /* 00018189872A: lea rcx, [rbp - 8] */
    push64(c, 0x181898733ull); dispatch(c, 0x18186E740ull); c->rip = 0x181898733ull; /* 00018189872E: call 0x18186e740 */
    SET64(c->rdx, (c->rbp + (int64_t)(-8)));                     /* 000181898733: lea rdx, [rbp - 8] */
    SET64(c->rcx, c->r14);                                       /* 000181898737: mov rcx, r14 */
    push64(c, 0x18189873Full); dispatch(c, 0x1818C9420ull); c->rip = 0x18189873Full; /* 00018189873A: call 0x1818c9420 */
    SET64(c->rcx, (c->rbp + (int64_t)(-8)));                     /* 00018189873F: lea rcx, [rbp - 8] */
    push64(c, 0x181898748ull); dispatch(c, 0x18186EC60ull); c->rip = 0x181898748ull; /* 000181898743: call 0x18186ec60 */
    SET32(c->rax, rd32((c->rdi + 0x10ull)));                     /* 000181898748: mov eax, dword ptr [rdi + 0x10] */
    flags_logicz(c, R32(c->rax) & 0x3FFFFFFu, 4);                /* 00018189874B: test eax, 0x3ffffff */
L_000181898750:
    c->rip = 0x181898750ull;
    if (c->zf) goto L_00018189875F;                              /* 000181898750: je 0x18189875f */
    SET32(c->rax, flags_decs(c, R32(c->rax), 4));                /* 000181898752: dec eax */
L_000181898754:
    c->rip = 0x181898754ull;
    SET64(c->rcx, c->rdi);                                       /* 000181898754: mov rcx, rdi */
    wr32((c->rdi + 0x10ull), (uint32_t)(R32(c->rax)));           /* 000181898757: mov dword ptr [rdi + 0x10], eax */
    push64(c, 0x18189875Full); dispatch(c, 0x181840C70ull); c->rip = 0x18189875Full; /* 00018189875A: call 0x181840c70 */
L_00018189875F:
    c->rip = 0x18189875Full;
    SET64(c->rbx, flags_add(c, c->rbx, 0x9Cull, 8));             /* 00018189875F: add rbx, 0x9c */
    SET64(c->r15, flags_sub(c, c->r15, 0x1ull, 8));              /* 000181898766: sub r15, 1 */
    if (!c->zf) goto L_000181898710;                             /* 00018189876A: jne 0x181898710 */
L_00018189876C:
    c->rip = 0x18189876Cull;
    SET64(c->rdx, c->r14);                                       /* 00018189876C: mov rdx, r14 */
    SET64(c->rcx, c->rsi);                                       /* 00018189876F: mov rcx, rsi */
    push64(c, 0x181898777ull); dispatch(c, 0x1818704C0ull); c->rip = 0x181898777ull; /* 000181898772: call 0x1818704c0 */
    flags_logicz(c, c->r14 & c->r14, 8);                         /* 000181898777: test r14, r14 */
    if (c->zf) { dispatch(c, 0x181897B6Aull); return; }          /* 00018189877A: je 0x181897b6a */
    SET32(c->rax, rd32((c->r14 + 0x10ull)));                     /* 000181898780: mov eax, dword ptr [r14 + 0x10] */
    flags_logicz(c, R32(c->rax) & 0x3FFFFFFu, 4);                /* 000181898784: test eax, 0x3ffffff */
    if (c->zf) { dispatch(c, 0x181897B6Aull); return; }          /* 000181898789: je 0x181897b6a */
    SET32(c->rax, flags_decs(c, R32(c->rax), 4));                /* 00018189878F: dec eax */
    SET64(c->rcx, c->r14);                                       /* 000181898791: mov rcx, r14 */
    wr32((c->r14 + 0x10ull), (uint32_t)(R32(c->rax)));           /* 000181898794: mov dword ptr [r14 + 0x10], eax */
    push64(c, 0x18189879Dull); dispatch(c, 0x181840C70ull); c->rip = 0x18189879Dull; /* 000181898798: call 0x181840c70 */
    dispatch(c, 0x181897B6Aull); return;                         /* 00018189879D: jmp 0x181897b6a */
L_0001818987A2:
    c->rip = 0x1818987A2ull;
    SET8L(c->rax, flags_logicz(c, R8L(c->rax) ^ R8L(c->rax), 1)); /* 0001818987A2: xor al, al */
    dispatch(c, 0x181897B6Cull); return;                         /* 0001818987A4: jmp 0x181897b6c */
    /* nop */                                                    /* 0001818987A9: nop dword ptr [rax] */
    push64(c, c->rcx);                                           /* 0001818987AC: push rcx */
    if (c->pf) { dispatch(c, 0x181898738ull); return; }          /* 0001818987AD: jp 0x181898738 */
    wr32((c->rdx + 0x901897Aull), (uint32_t)(flags_add(c, rd32((c->rdx + 0x901897Aull)), R32(c->rsp), 4))); /* 0001818987AF: add dword ptr [rdx + 0x901897a], esp */
    if (!c->pf) { dispatch(c, 0x181898740ull); return; }         /* 0001818987B5: jnp 0x181898740 */
    wr32((c->rdi + (int64_t)(-1576957573)), (uint32_t)(flags_add(c, rd32((c->rdi + (int64_t)(-1576957573))), R32(c->rsp), 4))); /* 0001818987B7: add dword ptr [rdi - 0x5dfe7685], esp */
    { uint64_t _t = rd32((c->rcx + (int64_t)(-1987599871))); wr32((c->rcx + (int64_t)(-1987599871)), (uint32_t)(R32(c->rcx))); SET32(c->rcx, _t); } /* 0001818987BD: xchg dword ptr [rcx - 0x76785dff], ecx */
    SET32(c->rcx, flags_add(c, R32(c->rcx), R32(c->rbp), 4));    /* 0001818987C3: add ecx, ebp */
    if ((c->sf != c->of)) goto L_000181898750;                   /* 0001818987C5: jl 0x181898750 */
    SET32(c->rsi, flags_add(c, R32(c->rsi), R32(c->rdi), 4));    /* 0001818987C7: add esi, edi */
    if ((c->sf != c->of)) goto L_000181898754;                   /* 0001818987C9: jl 0x181898754 */
    wr32(GVA(0x1A58B114D), (uint32_t)(flags_add(c, rd32(GVA(0x1A58B114D)), R32(c->rax), 4))); /* 0001818987CB: add dword ptr [rip + 0x2401897c], eax */
    if ((c->sf != c->of)) { dispatch(c, 0x18189875Cull); return; } /* 0001818987D1: jl 0x18189875c */
    wr32((c->rbx + 0x301897Cull), (uint32_t)(flags_add(c, rd32((c->rbx + 0x301897Cull)), R32(c->rcx), 4))); /* 0001818987D3: add dword ptr [rbx + 0x301897c], ecx */
    if ((c->zf || (c->sf != c->of))) { dispatch(c, 0x181898764ull); return; } /* 0001818987D9: jle 0x181898764 */
    wr32((c->rdx + (int64_t)(-2013165177)), (uint32_t)(flags_add(c, rd32((c->rdx + (int64_t)(-2013165177))), R32(c->rsp), 4))); /* 0001818987DB: add dword ptr [rdx - 0x77fe7679], esp */
    if ((c->sf == c->of)) goto L_00018189876C;                   /* 0001818987E1: jge 0x18189876c */
    wr32(GVA(0x1FB8B1168), (uint32_t)(flags_add(c, rd32(GVA(0x1FB8B1168)), R32(c->rsi), 4))); /* 0001818987E3: add dword ptr [rip + 0x7a01897f], esi */
    wr8((c->rcx + (int64_t)(-1987942143)), (uint8_t)(flags_logicz(c, rd8((c->rcx + (int64_t)(-1987942143))) | 0x1u, 1))); /* 0001818987E9: or byte ptr [rcx - 0x767d96ff], 1 */
    { uint64_t _t = R32(c->rbp); SET32(c->rbp, R32(c->rax)); SET32(c->rax, _t); } /* 0001818987F0: xchg ebp, eax */
    /* extent ends mid-function: fall through */
    dispatch(c, 0x1818987F1ull); return;
}

static int kind_run(void)
{
    CPU cpu;
    uint64_t frame[176];
    uint64_t rbpbuf[96];
    uint64_t objw[4];
    uint8_t *obj = (uint8_t *)objw;
    uint64_t cookie, rsp0, rolled, object;
    uint64_t saved_rdi = 0xD1D1D1D1ull;
    uint64_t saved_rsi = 0x51515151ull;
    uint64_t saved_rbx = 0xB0B0B0B0ull;
    uint64_t saved_rbp = 0xA5A5A5A5ull;
    memset(&cpu, 0, sizeof cpu);
    memset(frame, 0, sizeof frame);
    memset(rbpbuf, 0, sizeof rbpbuf);
    memset(objw, 0, sizeof objw);
    object = (uint64_t)(uintptr_t)obj;
    cpu.rsp = (uint64_t)(uintptr_t)&frame[16];
    rsp0 = cpu.rsp;
    cpu.rbp = (uint64_t)(uintptr_t)rbpbuf;
    cookie = rd64(GVA(0x182413AC8));
    rolled = (cookie << 16) | (cookie >> 48);
    if (!cookie || (rolled & 0xffffu)) {
        fprintf(stderr, "KIND cookie=0x%" PRIx64 " rolled=0x%" PRIx64 "\n", cookie, rolled);
        return -1;
    }
    wr64(cpu.rbp + 0x2B0ull, cookie ^ cpu.rsp);
    wr64(cpu.rsp + 0x3D8ull, saved_rdi);
    wr64(cpu.rsp + 0x3E0ull, saved_rsi);
    wr64(cpu.rsp + 0x3E8ull, saved_rbx);
    wr64(cpu.rsp + 0x3F0ull, saved_rbp);
    cpu.rsi = object;
    cpu.rip = 0x181898269ull;
    prey_kind_tail(&cpu);
    if (obj[0] != 2 || obj[8] != 1 || (cpu.rax & 0xffu) != 1
        || cpu.rsp != rsp0 + 0x400ull || cpu.rdi != saved_rdi
        || cpu.rsi != saved_rsi || cpu.rbx != saved_rbx || cpu.rbp != saved_rbp) {
        fprintf(stderr,
                "KIND tag=%u plus=%u rax=0x%" PRIx64 " rsp_delta=0x%" PRIx64
                " rdi=0x%" PRIx64 " rsi=0x%" PRIx64 " rbx=0x%" PRIx64 " rbp=0x%" PRIx64 "\n",
                obj[0], obj[8], cpu.rax, cpu.rsp - rsp0, cpu.rdi, cpu.rsi, cpu.rbx, cpu.rbp);
        return 0;
    }
    return 1;
}

void prey_kind_tail_self_test(void)
{
    int ran = kind_run();
    if (ran != 1) {
        fprintf(stderr, "STOP kind tail ran=%d\n", ran);
        fflush(stderr);
        _Exit(73);
    }
    kind_log = 1;
    fprintf(stderr, "PREY_KIND_SELF_TEST byte=2 plus=1 epilogue=1 passed\n");
}
