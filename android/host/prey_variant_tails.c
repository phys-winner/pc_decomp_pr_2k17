/* Jump-table tails for `jmp rcx` at 0x18189672F. The table at 0x181897914
 * has 32 entries. These 17 destinations were left unreachable after a
 * return inside L_00018189689C, so they are not dispatch entries. The
 * other destinations (0x181896731, 0x18189689C, 0x181896844, 0x18189790D)
 * stay on the real lifted functions. dispatch() sets rip to the target
 * before the call, and every case shares this body. */
#include "win64.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int variant_log;

void prey_variant_tail(CPU *c)
{
    static unsigned n;
    if (variant_log && n < 8) {
        ++n;
        fprintf(stderr, "PREY_VARIANT_TAIL rip=0x%" PRIx64 " rbx=0x%" PRIx64 " rdx=0x%" PRIx64 "\n",
                c->rip, c->rbx, c->rdx);
    }
    switch (c->rip) {
    case 0x1818969A9ull: goto L_0001818969A9;
    case 0x181896B36ull: goto L_000181896B36;
    case 0x181896CC3ull: goto L_000181896CC3;
    case 0x181896E45ull: goto L_000181896E45;
    case 0x1818970F5ull: goto L_0001818970F5;
    case 0x1818973B1ull: goto L_0001818973B1;
    case 0x181897423ull: goto L_000181897423;
    case 0x181897442ull: goto L_000181897442;
    case 0x181897558ull: goto L_000181897558;
    case 0x181897598ull: goto L_000181897598;
    case 0x1818975BFull: goto L_0001818975BF;
    case 0x1818975ECull: goto L_0001818975EC;
    case 0x181897641ull: goto L_000181897641;
    case 0x181897692ull: goto L_000181897692;
    case 0x1818976B9ull: goto L_0001818976B9;
    case 0x181897728ull: goto L_000181897728;
    case 0x181897785ull: goto L_000181897785;
    default:
        fprintf(stderr, "STOP variant tail rip=0x%" PRIx64 "\n", c->rip);
        fflush(stderr);
        _Exit(73);
    }
L_0001818969A9:
    SET64(c->rdx, c->r14);                                       /* 0001818969A9: mov rdx, r14 */
    SET64(c->rcx, c->rdi);                                       /* 0001818969AC: mov rcx, rdi */
    push64(c, 0x1818969B4ull); dispatch(c, 0x18186F580ull); c->rip = 0x1818969B4ull; /* 0001818969AF: call 0x18186f580 */
    SET32(c->rax, (rd8((c->rdi))));                              /* 0001818969B4: movzx eax, byte ptr [rdi] */
    c->xmm[7] = c->xmm[0];                                       /* 0001818969B7: movaps xmm7, xmm0 */
    flags_logicz(c, R8L(c->rax) & R8L(c->rax), 1);               /* 0001818969BA: test al, al */
    if (c->zf) { dispatch(c, 0x181896844ull); return; }          /* 0001818969BC: je 0x181896844 */
    flags_sub(c, R8L(c->rax), 0xAu, 1);                          /* 0001818969C2: cmp al, 0xa */
    if (c->zf) { dispatch(c, 0x181896844ull); return; }          /* 0001818969C4: je 0x181896844 */
    push64(c, 0x1818969CFull); dispatch(c, 0x181871ED0ull); c->rip = 0x1818969CFull; /* 0001818969CA: call 0x181871ed0 */
    flags_logicz(c, R8L(c->rax) & R8L(c->rax), 1);               /* 0001818969CF: test al, al */
    if (!c->zf) { dispatch(c, 0x181896844ull); return; }         /* 0001818969D1: jne 0x181896844 */
    SET64(c->rax, 0xFFF0000000000000ull);                        /* 0001818969D7: movabs rax, 0xfff0000000000000 */
    wrsd((c->rsp + 0x30ull), c->xmm[7].f64[0]);                  /* 0001818969E1: movsd qword ptr [rsp + 0x30], xmm7 */
    flags_sub(c, rd64((c->rsp + 0x30ull)), c->rax, 8);           /* 0001818969E7: cmp qword ptr [rsp + 0x30], rax */
    if (c->zf) { dispatch(c, 0x181896844ull); return; }          /* 0001818969EC: je 0x181896844 */
    SET64(c->rax, 0x7FF0000000000000ull);                        /* 0001818969F2: movabs rax, 0x7ff0000000000000 */
    wrsd((c->rsp + 0x30ull), c->xmm[7].f64[0]);                  /* 0001818969FC: movsd qword ptr [rsp + 0x30], xmm7 */
    flags_sub(c, rd64((c->rsp + 0x30ull)), c->rax, 8);           /* 000181896A02: cmp qword ptr [rsp + 0x30], rax */
    if (c->zf) { dispatch(c, 0x181896844ull); return; }          /* 000181896A07: je 0x181896844 */
    SET64(c->rax, rd64((c->rsi)));                               /* 000181896A0D: mov rax, qword ptr [rsi] */
    SET32(c->rdx, flags_logicz(c, R32(c->rdx) ^ R32(c->rdx), 4)); /* 000181896A10: xor edx, edx */
    SET64(c->rcx, c->rsi);                                       /* 000181896A12: mov rcx, rsi */
    { uint64_t _ct = rd64((c->rax + 0x40ull)); push64(c, 0x181896A18ull); dispatch(c, _ct); } c->rip = 0x181896A18ull; /* 000181896A15: call qword ptr [rax + 0x40] */
    SET64(c->rax, rd64((c->rsi + 0xD8ull)));                     /* 000181896A18: mov rax, qword ptr [rsi + 0xd8] */
    SET64(c->rcx, (c->rbp + (int64_t)(-24)));                    /* 000181896A1F: lea rcx, [rbp - 0x18] */
    sse_load_ss(&c->xmm[0], rdss((c->rax + 0x20ull)));           /* 000181896A23: movss xmm0, dword ptr [rax + 0x20] */
    wrss((c->rbp + (int64_t)(-24)), c->xmm[0].f32[0]);           /* 000181896A28: movss dword ptr [rbp - 0x18], xmm0 */
    sse_load_ss(&c->xmm[1], rdss((c->rax + 0x24ull)));           /* 000181896A2D: movss xmm1, dword ptr [rax + 0x24] */
    wrss((c->rbp + (int64_t)(-20)), c->xmm[1].f32[0]);           /* 000181896A32: movss dword ptr [rbp - 0x14], xmm1 */
    sse_load_ss(&c->xmm[0], rdss((c->rax + 0x28ull)));           /* 000181896A37: movss xmm0, dword ptr [rax + 0x28] */
    wrss((c->rbp + (int64_t)(-16)), c->xmm[0].f32[0]);           /* 000181896A3C: movss dword ptr [rbp - 0x10], xmm0 */
    sse_load_ss(&c->xmm[1], rdss((c->rax + 0x2Cull)));           /* 000181896A41: movss xmm1, dword ptr [rax + 0x2c] */
    wrss((c->rbp + (int64_t)(-12)), c->xmm[1].f32[0]);           /* 000181896A46: movss dword ptr [rbp - 0xc], xmm1 */
    sse_load_ss(&c->xmm[0], rdss((c->rax + 0x30ull)));           /* 000181896A4B: movss xmm0, dword ptr [rax + 0x30] */
    sse_load_ss(&c->xmm[1], rdss((c->rsi + 0x60ull)));           /* 000181896A50: movss xmm1, dword ptr [rsi + 0x60] */
    wrss((c->rbp + (int64_t)(-8)), c->xmm[0].f32[0]);            /* 000181896A55: movss dword ptr [rbp - 8], xmm0 */
    sse_load_ss(&c->xmm[0], rdss((c->rsi + 0x6Cull)));           /* 000181896A5A: movss xmm0, dword ptr [rsi + 0x6c] */
    wrss((c->rbp + (int64_t)(-4)), c->xmm[0].f32[0]);            /* 000181896A5F: movss dword ptr [rbp - 4], xmm0 */
    wrss((c->rbp + (int64_t)(-16)), c->xmm[1].f32[0]);           /* 000181896A64: movss dword ptr [rbp - 0x10], xmm1 */
    push64(c, 0x181896A6Eull); dispatch(c, 0x181834550ull); c->rip = 0x181896A6Eull; /* 000181896A69: call 0x181834550 */
    SET64(c->rax, rd64((c->rsi + 0xD8ull)));                     /* 000181896A6E: mov rax, qword ptr [rsi + 0xd8] */
    c->xmm[9] = c->xmm[0];                                       /* 000181896A75: movaps xmm9, xmm0 */
    sse_load_sd(&c->xmm[8], rdsd(GVA(0x181C80C98)));             /* 000181896A79: movsd xmm8, qword ptr [rip + 0x3ea216] */
    { XMM _s = c->xmm[0]; c->xmm[0].u64[0] ^= _s.u64[0]; c->xmm[0].u64[1] ^= _s.u64[1]; } /* 000181896A82: xorps xmm0, xmm0 */
    sse_compare(c, c->xmm[9].f64[0], c->xmm[0].f64[0]);          /* 000181896A85: ucomisd xmm9, xmm0 */
    wrsd((c->rax + 0x8ull), c->xmm[7].f64[0]);                   /* 000181896A8A: movsd qword ptr [rax + 8], xmm7 */
    if (c->zf) goto L_000181896A9B;                              /* 000181896A8F: je 0x181896a9b */
    sse_compare(c, c->xmm[7].f64[0], rdsd(GVA(0x181EAD928)));    /* 000181896A91: comisd xmm7, xmmword ptr [rip + 0x616e8f] */
    if ((c->cf || c->zf)) goto L_000181896AA2;                   /* 000181896A99: jbe 0x181896aa2 */
L_000181896A9B:
    c->rip = 0x181896A9Bull;
    { XMM _s = c->xmm[7]; c->xmm[7].u64[0] ^= _s.u64[0]; c->xmm[7].u64[1] ^= _s.u64[1]; } /* 000181896A9B: xorps xmm7, xmm7 */
    c->xmm[9] = c->xmm[8];                                       /* 000181896A9E: movaps xmm9, xmm8 */
L_000181896AA2:
    c->rip = 0x181896AA2ull;
    SET64(c->rax, rd64((c->rsi + 0xD8ull)));                     /* 000181896AA2: mov rax, qword ptr [rsi + 0xd8] */
    SET64(c->rcx, (c->rbp + (int64_t)(-24)));                    /* 000181896AA9: lea rcx, [rbp - 0x18] */
    SET64(c->rbx, c->rax);                                       /* 000181896AAD: mov rbx, rax */
    sse_load_sd(&c->xmm[6], rdsd((c->rax + 0x18ull)));           /* 000181896AB0: movsd xmm6, qword ptr [rax + 0x18] */
    c->xmm[6].f64[0] = c->xmm[6].f64[0] * rdsd(GVA(0x181C7EB30)); /* 000181896AB5: mulsd xmm6, qword ptr [rip + 0x3e8073] */
    push64(c, 0x181896AC2ull); dispatch(c, 0x181834580ull); c->rip = 0x181896AC2ull; /* 000181896ABD: call 0x181834580 */
    c->xmm[0].f64[0] = c->xmm[0].f64[0] * rdsd(GVA(0x181C8C640)); /* 000181896AC2: mulsd xmm0, qword ptr [rip + 0x3f5b76] */
    SET64(c->rcx, (c->rbp + (int64_t)(-24)));                    /* 000181896ACA: lea rcx, [rbp - 0x18] */
    c->xmm[8].f64[0] = c->xmm[8].f64[0] / c->xmm[0].f64[0];      /* 000181896ACE: divsd xmm8, xmm0 */
    push64(c, 0x181896AD8ull); dispatch(c, 0x1818345B0ull); c->rip = 0x181896AD8ull; /* 000181896AD3: call 0x1818345b0 */
    SET64(c->rcx, (c->rbp + (int64_t)(-24)));                    /* 000181896AD8: lea rcx, [rbp - 0x18] */
    c->xmm[8].f64[0] = c->xmm[8].f64[0] * rdsd((c->rbx + 0x10ull)); /* 000181896ADC: mulsd xmm8, qword ptr [rbx + 0x10] */
    c->xmm[6].f64[0] = c->xmm[6].f64[0] - c->xmm[0].f64[0];      /* 000181896AE2: subsd xmm6, xmm0 */
    sse_load_sd(&c->xmm[0], rdsd(GVA(0x181D2C190)));             /* 000181896AE6: movsd xmm0, qword ptr [rip + 0x4956a2] */
    c->xmm[0].f64[0] = c->xmm[0].f64[0] / c->xmm[9].f64[0];      /* 000181896AEE: divsd xmm0, xmm9 */
    { XMM _s = c->xmm[6]; c->xmm[3].f32[0] = (float)_s.f64[0]; c->xmm[3].f32[1] = (float)_s.f64[1]; c->xmm[3].i32[2] = 0; c->xmm[3].i32[3] = 0; } /* 000181896AF3: cvtpd2ps xmm3, xmm6 */
    c->xmm[0].f64[0] = c->xmm[0].f64[0] * c->xmm[7].f64[0];      /* 000181896AF7: mulsd xmm0, xmm7 */
    { XMM _s = c->xmm[8]; c->xmm[2].f32[0] = (float)_s.f64[0]; c->xmm[2].f32[1] = (float)_s.f64[1]; c->xmm[2].i32[2] = 0; c->xmm[2].i32[3] = 0; } /* 000181896AFB: cvtpd2ps xmm2, xmm8 */
    { XMM _s = c->xmm[0]; c->xmm[1].f32[0] = (float)_s.f64[0]; c->xmm[1].f32[1] = (float)_s.f64[1]; c->xmm[1].i32[2] = 0; c->xmm[1].i32[3] = 0; } /* 000181896B00: cvtpd2ps xmm1, xmm0 */
    push64(c, 0x181896B09ull); dispatch(c, 0x181893130ull); c->rip = 0x181896B09ull; /* 000181896B04: call 0x181893130 */
    SET64(c->rcx, (c->rbp + (int64_t)(-24)));                    /* 000181896B09: lea rcx, [rbp - 0x18] */
    push64(c, 0x181896B12ull); dispatch(c, 0x181834420ull); c->rip = 0x181896B12ull; /* 000181896B0D: call 0x181834420 */
    flags_logicz(c, R8L(c->rax) & R8L(c->rax), 1);               /* 000181896B12: test al, al */
    if (c->zf) { dispatch(c, 0x181896844ull); return; }          /* 000181896B14: je 0x181896844 */
    c->xmm[0] = rdxm((c->rbp + (int64_t)(-24)));                 /* 000181896B1A: movups xmm0, xmmword ptr [rbp - 0x18] */
    sse_load_ss(&c->xmm[1], rdss((c->rbp + (int64_t)(-4))));     /* 000181896B1E: movss xmm1, dword ptr [rbp - 4] */
    wrxm((c->rsi + 0x58ull), c->xmm[0]);                         /* 000181896B23: movups xmmword ptr [rsi + 0x58], xmm0 */
    sse_load_ss(&c->xmm[0], rdss((c->rbp + (int64_t)(-8))));     /* 000181896B27: movss xmm0, dword ptr [rbp - 8] */
    wrss((c->rsi + 0x68ull), c->xmm[0].f32[0]);                  /* 000181896B2C: movss dword ptr [rsi + 0x68], xmm0 */
    dispatch(c, 0x18189683Full); return;                         /* 000181896B31: jmp 0x18189683f */
L_000181896B36:
    SET64(c->rdx, c->r14);                                       /* 000181896B36: mov rdx, r14 */
    SET64(c->rcx, c->rdi);                                       /* 000181896B39: mov rcx, rdi */
    push64(c, 0x181896B41ull); dispatch(c, 0x18186F580ull); c->rip = 0x181896B41ull; /* 000181896B3C: call 0x18186f580 */
    SET32(c->rax, (rd8((c->rdi))));                              /* 000181896B41: movzx eax, byte ptr [rdi] */
    c->xmm[7] = c->xmm[0];                                       /* 000181896B44: movaps xmm7, xmm0 */
    flags_logicz(c, R8L(c->rax) & R8L(c->rax), 1);               /* 000181896B47: test al, al */
    if (c->zf) { dispatch(c, 0x181896844ull); return; }          /* 000181896B49: je 0x181896844 */
    flags_sub(c, R8L(c->rax), 0xAu, 1);                          /* 000181896B4F: cmp al, 0xa */
    if (c->zf) { dispatch(c, 0x181896844ull); return; }          /* 000181896B51: je 0x181896844 */
    push64(c, 0x181896B5Cull); dispatch(c, 0x181871ED0ull); c->rip = 0x181896B5Cull; /* 000181896B57: call 0x181871ed0 */
    flags_logicz(c, R8L(c->rax) & R8L(c->rax), 1);               /* 000181896B5C: test al, al */
    if (!c->zf) { dispatch(c, 0x181896844ull); return; }         /* 000181896B5E: jne 0x181896844 */
    SET64(c->rax, 0xFFF0000000000000ull);                        /* 000181896B64: movabs rax, 0xfff0000000000000 */
    wrsd((c->rsp + 0x30ull), c->xmm[7].f64[0]);                  /* 000181896B6E: movsd qword ptr [rsp + 0x30], xmm7 */
    flags_sub(c, rd64((c->rsp + 0x30ull)), c->rax, 8);           /* 000181896B74: cmp qword ptr [rsp + 0x30], rax */
    if (c->zf) { dispatch(c, 0x181896844ull); return; }          /* 000181896B79: je 0x181896844 */
    SET64(c->rax, 0x7FF0000000000000ull);                        /* 000181896B7F: movabs rax, 0x7ff0000000000000 */
    wrsd((c->rsp + 0x30ull), c->xmm[7].f64[0]);                  /* 000181896B89: movsd qword ptr [rsp + 0x30], xmm7 */
    flags_sub(c, rd64((c->rsp + 0x30ull)), c->rax, 8);           /* 000181896B8F: cmp qword ptr [rsp + 0x30], rax */
    if (c->zf) { dispatch(c, 0x181896844ull); return; }          /* 000181896B94: je 0x181896844 */
    SET64(c->rax, rd64((c->rsi)));                               /* 000181896B9A: mov rax, qword ptr [rsi] */
    SET32(c->rdx, flags_logicz(c, R32(c->rdx) ^ R32(c->rdx), 4)); /* 000181896B9D: xor edx, edx */
    SET64(c->rcx, c->rsi);                                       /* 000181896B9F: mov rcx, rsi */
    { uint64_t _ct = rd64((c->rax + 0x40ull)); push64(c, 0x181896BA5ull); dispatch(c, _ct); } c->rip = 0x181896BA5ull; /* 000181896BA2: call qword ptr [rax + 0x40] */
    SET64(c->rax, rd64((c->rsi + 0xD8ull)));                     /* 000181896BA5: mov rax, qword ptr [rsi + 0xd8] */
    SET64(c->rcx, (c->rbp));                                     /* 000181896BAC: lea rcx, [rbp] */
    sse_load_ss(&c->xmm[0], rdss((c->rax + 0x20ull)));           /* 000181896BB0: movss xmm0, dword ptr [rax + 0x20] */
    wrss((c->rbp), c->xmm[0].f32[0]);                            /* 000181896BB5: movss dword ptr [rbp], xmm0 */
    sse_load_ss(&c->xmm[1], rdss((c->rax + 0x24ull)));           /* 000181896BBA: movss xmm1, dword ptr [rax + 0x24] */
    wrss((c->rbp + 0x4ull), c->xmm[1].f32[0]);                   /* 000181896BBF: movss dword ptr [rbp + 4], xmm1 */
    sse_load_ss(&c->xmm[0], rdss((c->rax + 0x28ull)));           /* 000181896BC4: movss xmm0, dword ptr [rax + 0x28] */
    wrss((c->rbp + 0x8ull), c->xmm[0].f32[0]);                   /* 000181896BC9: movss dword ptr [rbp + 8], xmm0 */
    sse_load_ss(&c->xmm[1], rdss((c->rax + 0x2Cull)));           /* 000181896BCE: movss xmm1, dword ptr [rax + 0x2c] */
    wrss((c->rbp + 0xCull), c->xmm[1].f32[0]);                   /* 000181896BD3: movss dword ptr [rbp + 0xc], xmm1 */
    sse_load_ss(&c->xmm[0], rdss((c->rax + 0x30ull)));           /* 000181896BD8: movss xmm0, dword ptr [rax + 0x30] */
    sse_load_ss(&c->xmm[1], rdss((c->rsi + 0x60ull)));           /* 000181896BDD: movss xmm1, dword ptr [rsi + 0x60] */
    wrss((c->rbp + 0x10ull), c->xmm[0].f32[0]);                  /* 000181896BE2: movss dword ptr [rbp + 0x10], xmm0 */
    sse_load_ss(&c->xmm[0], rdss((c->rsi + 0x6Cull)));           /* 000181896BE7: movss xmm0, dword ptr [rsi + 0x6c] */
    wrss((c->rbp + 0x14ull), c->xmm[0].f32[0]);                  /* 000181896BEC: movss dword ptr [rbp + 0x14], xmm0 */
    wrss((c->rbp + 0x8ull), c->xmm[1].f32[0]);                   /* 000181896BF1: movss dword ptr [rbp + 8], xmm1 */
    push64(c, 0x181896BFBull); dispatch(c, 0x181834580ull); c->rip = 0x181896BFBull; /* 000181896BF6: call 0x181834580 */
    SET64(c->rax, rd64((c->rsi + 0xD8ull)));                     /* 000181896BFB: mov rax, qword ptr [rsi + 0xd8] */
    c->xmm[9] = c->xmm[0];                                       /* 000181896C02: movaps xmm9, xmm0 */
    sse_load_sd(&c->xmm[8], rdsd(GVA(0x181C80C98)));             /* 000181896C06: movsd xmm8, qword ptr [rip + 0x3ea089] */
    { XMM _s = c->xmm[0]; c->xmm[0].u64[0] ^= _s.u64[0]; c->xmm[0].u64[1] ^= _s.u64[1]; } /* 000181896C0F: xorps xmm0, xmm0 */
    sse_compare(c, c->xmm[9].f64[0], c->xmm[0].f64[0]);          /* 000181896C12: ucomisd xmm9, xmm0 */
    wrsd((c->rax + 0x10ull), c->xmm[7].f64[0]);                  /* 000181896C17: movsd qword ptr [rax + 0x10], xmm7 */
    if (c->zf) goto L_000181896C28;                              /* 000181896C1C: je 0x181896c28 */
    sse_compare(c, c->xmm[7].f64[0], rdsd(GVA(0x181EAD928)));    /* 000181896C1E: comisd xmm7, xmmword ptr [rip + 0x616d02] */
    if ((c->cf || c->zf)) goto L_000181896C2F;                   /* 000181896C26: jbe 0x181896c2f */
L_000181896C28:
    c->rip = 0x181896C28ull;
    { XMM _s = c->xmm[7]; c->xmm[7].u64[0] ^= _s.u64[0]; c->xmm[7].u64[1] ^= _s.u64[1]; } /* 000181896C28: xorps xmm7, xmm7 */
    c->xmm[9] = c->xmm[8];                                       /* 000181896C2B: movaps xmm9, xmm8 */
L_000181896C2F:
    c->rip = 0x181896C2Full;
    SET64(c->rax, rd64((c->rsi + 0xD8ull)));                     /* 000181896C2F: mov rax, qword ptr [rsi + 0xd8] */
    SET64(c->rcx, (c->rbp));                                     /* 000181896C36: lea rcx, [rbp] */
    SET64(c->rbx, c->rax);                                       /* 000181896C3A: mov rbx, rax */
    sse_load_sd(&c->xmm[6], rdsd((c->rax + 0x18ull)));           /* 000181896C3D: movsd xmm6, qword ptr [rax + 0x18] */
    c->xmm[6].f64[0] = c->xmm[6].f64[0] * rdsd(GVA(0x181C7EB30)); /* 000181896C42: mulsd xmm6, qword ptr [rip + 0x3e7ee6] */
    push64(c, 0x181896C4Full); dispatch(c, 0x181834550ull); c->rip = 0x181896C4Full; /* 000181896C4A: call 0x181834550 */
    c->xmm[0].f64[0] = c->xmm[0].f64[0] * rdsd(GVA(0x181C8C640)); /* 000181896C4F: mulsd xmm0, qword ptr [rip + 0x3f59e9] */
    SET64(c->rcx, (c->rbp));                                     /* 000181896C57: lea rcx, [rbp] */
    c->xmm[8].f64[0] = c->xmm[8].f64[0] / c->xmm[0].f64[0];      /* 000181896C5B: divsd xmm8, xmm0 */
    push64(c, 0x181896C65ull); dispatch(c, 0x1818345B0ull); c->rip = 0x181896C65ull; /* 000181896C60: call 0x1818345b0 */
    SET64(c->rcx, (c->rbp));                                     /* 000181896C65: lea rcx, [rbp] */
    sse_load_sd(&c->xmm[1], rdsd(GVA(0x181D2C190)));             /* 000181896C69: movsd xmm1, qword ptr [rip + 0x49551f] */
    c->xmm[6].f64[0] = c->xmm[6].f64[0] - c->xmm[0].f64[0];      /* 000181896C71: subsd xmm6, xmm0 */
    c->xmm[8].f64[0] = c->xmm[8].f64[0] * rdsd((c->rbx + 0x8ull)); /* 000181896C75: mulsd xmm8, qword ptr [rbx + 8] */
    c->xmm[1].f64[0] = c->xmm[1].f64[0] / c->xmm[9].f64[0];      /* 000181896C7B: divsd xmm1, xmm9 */
    { XMM _s = c->xmm[6]; c->xmm[3].f32[0] = (float)_s.f64[0]; c->xmm[3].f32[1] = (float)_s.f64[1]; c->xmm[3].i32[2] = 0; c->xmm[3].i32[3] = 0; } /* 000181896C80: cvtpd2ps xmm3, xmm6 */
    c->xmm[1].f64[0] = c->xmm[1].f64[0] * c->xmm[7].f64[0];      /* 000181896C84: mulsd xmm1, xmm7 */
    { XMM _s = c->xmm[1]; c->xmm[2].f32[0] = (float)_s.f64[0]; c->xmm[2].f32[1] = (float)_s.f64[1]; c->xmm[2].i32[2] = 0; c->xmm[2].i32[3] = 0; } /* 000181896C88: cvtpd2ps xmm2, xmm1 */
    { XMM _s = c->xmm[8]; c->xmm[1].f32[0] = (float)_s.f64[0]; c->xmm[1].f32[1] = (float)_s.f64[1]; c->xmm[1].i32[2] = 0; c->xmm[1].i32[3] = 0; } /* 000181896C8C: cvtpd2ps xmm1, xmm8 */
    push64(c, 0x181896C96ull); dispatch(c, 0x181893130ull); c->rip = 0x181896C96ull; /* 000181896C91: call 0x181893130 */
    SET64(c->rcx, (c->rbp));                                     /* 000181896C96: lea rcx, [rbp] */
    push64(c, 0x181896C9Full); dispatch(c, 0x181834420ull); c->rip = 0x181896C9Full; /* 000181896C9A: call 0x181834420 */
    flags_logicz(c, R8L(c->rax) & R8L(c->rax), 1);               /* 000181896C9F: test al, al */
    if (c->zf) { dispatch(c, 0x181896844ull); return; }          /* 000181896CA1: je 0x181896844 */
    c->xmm[0] = rdxm((c->rbp));                                  /* 000181896CA7: movups xmm0, xmmword ptr [rbp] */
    sse_load_ss(&c->xmm[1], rdss((c->rbp + 0x14ull)));           /* 000181896CAB: movss xmm1, dword ptr [rbp + 0x14] */
    wrxm((c->rsi + 0x58ull), c->xmm[0]);                         /* 000181896CB0: movups xmmword ptr [rsi + 0x58], xmm0 */
    sse_load_ss(&c->xmm[0], rdss((c->rbp + 0x10ull)));           /* 000181896CB4: movss xmm0, dword ptr [rbp + 0x10] */
    wrss((c->rsi + 0x68ull), c->xmm[0].f32[0]);                  /* 000181896CB9: movss dword ptr [rsi + 0x68], xmm0 */
    dispatch(c, 0x18189683Full); return;                         /* 000181896CBE: jmp 0x18189683f */
L_000181896CC3:
    SET64(c->rdx, c->r14);                                       /* 000181896CC3: mov rdx, r14 */
    SET64(c->rcx, c->rdi);                                       /* 000181896CC6: mov rcx, rdi */
    push64(c, 0x181896CCEull); dispatch(c, 0x18186F580ull); c->rip = 0x181896CCEull; /* 000181896CC9: call 0x18186f580 */
    SET32(c->rax, (rd8((c->rdi))));                              /* 000181896CCE: movzx eax, byte ptr [rdi] */
    c->xmm[6] = c->xmm[0];                                       /* 000181896CD1: movaps xmm6, xmm0 */
    flags_logicz(c, R8L(c->rax) & R8L(c->rax), 1);               /* 000181896CD4: test al, al */
    if (c->zf) { dispatch(c, 0x181896844ull); return; }          /* 000181896CD6: je 0x181896844 */
    flags_sub(c, R8L(c->rax), 0xAu, 1);                          /* 000181896CDC: cmp al, 0xa */
    if (c->zf) { dispatch(c, 0x181896844ull); return; }          /* 000181896CDE: je 0x181896844 */
    push64(c, 0x181896CE9ull); dispatch(c, 0x181871ED0ull); c->rip = 0x181896CE9ull; /* 000181896CE4: call 0x181871ed0 */
    flags_logicz(c, R8L(c->rax) & R8L(c->rax), 1);               /* 000181896CE9: test al, al */
    if (!c->zf) { dispatch(c, 0x181896844ull); return; }         /* 000181896CEB: jne 0x181896844 */
    SET64(c->rax, rd64((c->rsi)));                               /* 000181896CF1: mov rax, qword ptr [rsi] */
    SET32(c->rdx, flags_logicz(c, R32(c->rdx) ^ R32(c->rdx), 4)); /* 000181896CF4: xor edx, edx */
    SET64(c->rcx, c->rsi);                                       /* 000181896CF6: mov rcx, rsi */
    { uint64_t _ct = rd64((c->rax + 0x40ull)); push64(c, 0x181896CFCull); dispatch(c, _ct); } c->rip = 0x181896CFCull; /* 000181896CF9: call qword ptr [rax + 0x40] */
    sse_load_sd(&c->xmm[7], rdsd(GVA(0x181EAD920)));             /* 000181896CFC: movsd xmm7, qword ptr [rip + 0x616c1c] */
    c->xmm[0] = c->xmm[6];                                       /* 000181896D04: movaps xmm0, xmm6 */
    c->xmm[1] = c->xmm[7];                                       /* 000181896D07: movaps xmm1, xmm7 */
    push64(c, 0x181896D0Full); dispatch(c, 0x181B9AF8Eull); c->rip = 0x181896D0Full; /* 000181896D0A: call 0x181b9af8e */
    sse_compare(c, c->xmm[0].f64[0], rdsd(GVA(0x181EAD918)));    /* 000181896D0F: comisd xmm0, xmmword ptr [rip + 0x616c01] */
    c->xmm[10] = c->xmm[0];                                      /* 000181896D17: movaps xmm10, xmm0 */
    if ((c->cf || c->zf)) goto L_000181896D28;                   /* 000181896D1B: jbe 0x181896d28 */
    c->xmm[10].f64[0] = c->xmm[10].f64[0] + rdsd(GVA(0x181EAD938)); /* 000181896D1D: addsd xmm10, qword ptr [rip + 0x616c12] */
    goto L_000181896D38;                                         /* 000181896D26: jmp 0x181896d38 */
L_000181896D28:
    c->rip = 0x181896D28ull;
    sse_compare(c, c->xmm[10].f64[0], rdsd(GVA(0x181EAD930)));   /* 000181896D28: comisd xmm10, xmmword ptr [rip + 0x616bff] */
    if (!c->cf) goto L_000181896D38;                             /* 000181896D31: jae 0x181896d38 */
    c->xmm[10].f64[0] = c->xmm[10].f64[0] + c->xmm[7].f64[0];    /* 000181896D33: addsd xmm10, xmm7 */
L_000181896D38:
    c->rip = 0x181896D38ull;
    SET64(c->rax, rd64((c->rsi + 0xD8ull)));                     /* 000181896D38: mov rax, qword ptr [rsi + 0xd8] */
    SET64(c->rcx, (c->rbp + 0x18ull));                           /* 000181896D3F: lea rcx, [rbp + 0x18] */
    wrsd((c->rax + 0x18ull), c->xmm[10].f64[0]);                 /* 000181896D43: movsd qword ptr [rax + 0x18], xmm10 */
    SET64(c->rax, rd64((c->rsi + 0xD8ull)));                     /* 000181896D49: mov rax, qword ptr [rsi + 0xd8] */
    sse_load_ss(&c->xmm[0], rdss((c->rax + 0x20ull)));           /* 000181896D50: movss xmm0, dword ptr [rax + 0x20] */
    wrss((c->rbp + 0x18ull), c->xmm[0].f32[0]);                  /* 000181896D55: movss dword ptr [rbp + 0x18], xmm0 */
    sse_load_ss(&c->xmm[1], rdss((c->rax + 0x24ull)));           /* 000181896D5A: movss xmm1, dword ptr [rax + 0x24] */
    wrss((c->rbp + 0x1Cull), c->xmm[1].f32[0]);                  /* 000181896D5F: movss dword ptr [rbp + 0x1c], xmm1 */
    sse_load_ss(&c->xmm[0], rdss((c->rax + 0x28ull)));           /* 000181896D64: movss xmm0, dword ptr [rax + 0x28] */
    wrss((c->rbp + 0x20ull), c->xmm[0].f32[0]);                  /* 000181896D69: movss dword ptr [rbp + 0x20], xmm0 */
    sse_load_ss(&c->xmm[1], rdss((c->rax + 0x2Cull)));           /* 000181896D6E: movss xmm1, dword ptr [rax + 0x2c] */
    wrss((c->rbp + 0x24ull), c->xmm[1].f32[0]);                  /* 000181896D73: movss dword ptr [rbp + 0x24], xmm1 */
    sse_load_ss(&c->xmm[0], rdss((c->rax + 0x30ull)));           /* 000181896D78: movss xmm0, dword ptr [rax + 0x30] */
    sse_load_ss(&c->xmm[1], rdss((c->rsi + 0x60ull)));           /* 000181896D7D: movss xmm1, dword ptr [rsi + 0x60] */
    wrss((c->rbp + 0x28ull), c->xmm[0].f32[0]);                  /* 000181896D82: movss dword ptr [rbp + 0x28], xmm0 */
    sse_load_ss(&c->xmm[0], rdss((c->rsi + 0x6Cull)));           /* 000181896D87: movss xmm0, dword ptr [rsi + 0x6c] */
    wrss((c->rbp + 0x2Cull), c->xmm[0].f32[0]);                  /* 000181896D8C: movss dword ptr [rbp + 0x2c], xmm0 */
    wrss((c->rbp + 0x20ull), c->xmm[1].f32[0]);                  /* 000181896D91: movss dword ptr [rbp + 0x20], xmm1 */
    push64(c, 0x181896D9Bull); dispatch(c, 0x1818345B0ull); c->rip = 0x181896D9Bull; /* 000181896D96: call 0x1818345b0 */
    SET64(c->rdi, rd64((c->rsi + 0xD8ull)));                     /* 000181896D9B: mov rdi, qword ptr [rsi + 0xd8] */
    SET64(c->rcx, (c->rbp + 0x18ull));                           /* 000181896DA2: lea rcx, [rbp + 0x18] */
    c->xmm[9] = c->xmm[0];                                       /* 000181896DA6: movaps xmm9, xmm0 */
    push64(c, 0x181896DAFull); dispatch(c, 0x181834580ull); c->rip = 0x181896DAFull; /* 000181896DAA: call 0x181834580 */
    c->xmm[0].f64[0] = c->xmm[0].f64[0] * rdsd(GVA(0x181C8C640)); /* 000181896DAF: mulsd xmm0, qword ptr [rip + 0x3f5889] */
    SET64(c->rcx, (c->rbp + 0x18ull));                           /* 000181896DB7: lea rcx, [rbp + 0x18] */
    SET64(c->rbx, rd64((c->rsi + 0xD8ull)));                     /* 000181896DBB: mov rbx, qword ptr [rsi + 0xd8] */
    sse_load_sd(&c->xmm[8], rdsd(GVA(0x181C80C98)));             /* 000181896DC2: movsd xmm8, qword ptr [rip + 0x3e9ecd] */
    c->xmm[7] = c->xmm[8];                                       /* 000181896DCB: movaps xmm7, xmm8 */
    c->xmm[7].f64[0] = c->xmm[7].f64[0] / c->xmm[0].f64[0];      /* 000181896DCF: divsd xmm7, xmm0 */
    push64(c, 0x181896DD8ull); dispatch(c, 0x181834550ull); c->rip = 0x181896DD8ull; /* 000181896DD3: call 0x181834550 */
    SET64(c->rcx, (c->rbp + 0x18ull));                           /* 000181896DD8: lea rcx, [rbp + 0x18] */
    c->xmm[0].f64[0] = c->xmm[0].f64[0] * rdsd(GVA(0x181C8C640)); /* 000181896DDC: mulsd xmm0, qword ptr [rip + 0x3f585c] */
    { XMM _s = c->xmm[3]; c->xmm[3].u64[0] ^= _s.u64[0]; c->xmm[3].u64[1] ^= _s.u64[1]; } /* 000181896DE4: xorps xmm3, xmm3 */
    c->xmm[7].f64[0] = c->xmm[7].f64[0] * rdsd((c->rdi + 0x10ull)); /* 000181896DE7: mulsd xmm7, qword ptr [rdi + 0x10] */
    c->xmm[10].f64[0] = c->xmm[10].f64[0] * rdsd(GVA(0x181C7EB30)); /* 000181896DEC: mulsd xmm10, qword ptr [rip + 0x3e7d3b] */
    c->xmm[8].f64[0] = c->xmm[8].f64[0] / c->xmm[0].f64[0];      /* 000181896DF5: divsd xmm8, xmm0 */
    c->xmm[10].f64[0] = c->xmm[10].f64[0] - c->xmm[9].f64[0];    /* 000181896DFA: subsd xmm10, xmm9 */
    c->xmm[8].f64[0] = c->xmm[8].f64[0] * rdsd((c->rbx + 0x8ull)); /* 000181896DFF: mulsd xmm8, qword ptr [rbx + 8] */
    { XMM _s = c->xmm[7]; c->xmm[2].f32[0] = (float)_s.f64[0]; c->xmm[2].f32[1] = (float)_s.f64[1]; c->xmm[2].i32[2] = 0; c->xmm[2].i32[3] = 0; } /* 000181896E05: cvtpd2ps xmm2, xmm7 */
    { XMM _s = c->xmm[8]; c->xmm[1].f32[0] = (float)_s.f64[0]; c->xmm[1].f32[1] = (float)_s.f64[1]; c->xmm[1].i32[2] = 0; c->xmm[1].i32[3] = 0; } /* 000181896E09: cvtpd2ps xmm1, xmm8 */
    c->xmm[3].f32[0] = (float)(c->xmm[10].f64[0]);               /* 000181896E0E: cvtsd2ss xmm3, xmm10 */
    push64(c, 0x181896E18ull); dispatch(c, 0x181893130ull); c->rip = 0x181896E18ull; /* 000181896E13: call 0x181893130 */
    SET64(c->rcx, (c->rbp + 0x18ull));                           /* 000181896E18: lea rcx, [rbp + 0x18] */
    push64(c, 0x181896E21ull); dispatch(c, 0x181834420ull); c->rip = 0x181896E21ull; /* 000181896E1C: call 0x181834420 */
    flags_logicz(c, R8L(c->rax) & R8L(c->rax), 1);               /* 000181896E21: test al, al */
    if (c->zf) { dispatch(c, 0x181896844ull); return; }          /* 000181896E23: je 0x181896844 */
    c->xmm[0] = rdxm((c->rbp + 0x18ull));                        /* 000181896E29: movups xmm0, xmmword ptr [rbp + 0x18] */
    sse_load_ss(&c->xmm[1], rdss((c->rbp + 0x2Cull)));           /* 000181896E2D: movss xmm1, dword ptr [rbp + 0x2c] */
    wrxm((c->rsi + 0x58ull), c->xmm[0]);                         /* 000181896E32: movups xmmword ptr [rsi + 0x58], xmm0 */
    sse_load_ss(&c->xmm[0], rdss((c->rbp + 0x28ull)));           /* 000181896E36: movss xmm0, dword ptr [rbp + 0x28] */
    wrss((c->rsi + 0x68ull), c->xmm[0].f32[0]);                  /* 000181896E3B: movss dword ptr [rsi + 0x68], xmm0 */
    dispatch(c, 0x18189683Full); return;                         /* 000181896E40: jmp 0x18189683f */
L_000181896E45:
    SET64(c->rdx, c->r14);                                       /* 000181896E45: mov rdx, r14 */
    SET64(c->rcx, c->rdi);                                       /* 000181896E48: mov rcx, rdi */
    push64(c, 0x181896E50ull); dispatch(c, 0x18186F580ull); c->rip = 0x181896E50ull; /* 000181896E4B: call 0x18186f580 */
    SET32(c->rax, (rd8((c->rdi))));                              /* 000181896E50: movzx eax, byte ptr [rdi] */
    c->xmm[8] = c->xmm[0];                                       /* 000181896E53: movaps xmm8, xmm0 */
    flags_logicz(c, R8L(c->rax) & R8L(c->rax), 1);               /* 000181896E57: test al, al */
    if (c->zf) { dispatch(c, 0x181896844ull); return; }          /* 000181896E59: je 0x181896844 */
    flags_sub(c, R8L(c->rax), 0xAu, 1);                          /* 000181896E5F: cmp al, 0xa */
    if (c->zf) { dispatch(c, 0x181896844ull); return; }          /* 000181896E61: je 0x181896844 */
    push64(c, 0x181896E6Cull); dispatch(c, 0x181871ED0ull); c->rip = 0x181896E6Cull; /* 000181896E67: call 0x181871ed0 */
    flags_logicz(c, R8L(c->rax) & R8L(c->rax), 1);               /* 000181896E6C: test al, al */
    if (!c->zf) { dispatch(c, 0x181896844ull); return; }         /* 000181896E6E: jne 0x181896844 */
    SET64(c->rax, 0xFFF0000000000000ull);                        /* 000181896E74: movabs rax, 0xfff0000000000000 */
    wrsd((c->rsp + 0x30ull), c->xmm[8].f64[0]);                  /* 000181896E7E: movsd qword ptr [rsp + 0x30], xmm8 */
    flags_sub(c, rd64((c->rsp + 0x30ull)), c->rax, 8);           /* 000181896E85: cmp qword ptr [rsp + 0x30], rax */
    if (c->zf) { dispatch(c, 0x181896844ull); return; }          /* 000181896E8A: je 0x181896844 */
    SET64(c->rax, 0x7FF0000000000000ull);                        /* 000181896E90: movabs rax, 0x7ff0000000000000 */
    wrsd((c->rsp + 0x30ull), c->xmm[8].f64[0]);                  /* 000181896E9A: movsd qword ptr [rsp + 0x30], xmm8 */
    { XMM _s = c->xmm[9]; c->xmm[9].u64[0] ^= _s.u64[0]; c->xmm[9].u64[1] ^= _s.u64[1]; } /* 000181896EA1: xorps xmm9, xmm9 */
    flags_sub(c, rd64((c->rsp + 0x30ull)), c->rax, 8);           /* 000181896EA5: cmp qword ptr [rsp + 0x30], rax */
    if (!c->zf) goto L_000181896EB0;                             /* 000181896EAA: jne 0x181896eb0 */
    { XMM _s = c->xmm[8]; c->xmm[8].u64[0] ^= _s.u64[0]; c->xmm[8].u64[1] ^= _s.u64[1]; } /* 000181896EAC: xorps xmm8, xmm8 */
L_000181896EB0:
    c->rip = 0x181896EB0ull;
    SET64(c->rax, rd64((c->rsi)));                               /* 000181896EB0: mov rax, qword ptr [rsi] */
    SET32(c->rdx, flags_logicz(c, R32(c->rdx) ^ R32(c->rdx), 4)); /* 000181896EB3: xor edx, edx */
    SET64(c->rcx, c->rsi);                                       /* 000181896EB5: mov rcx, rsi */
    { uint64_t _ct = rd64((c->rax + 0x40ull)); push64(c, 0x181896EBBull); dispatch(c, _ct); } c->rip = 0x181896EBBull; /* 000181896EB8: call qword ptr [rax + 0x40] */
    SET64(c->rax, rd64((c->rsi + 0xD8ull)));                     /* 000181896EBB: mov rax, qword ptr [rsi + 0xd8] */
    SET64(c->rcx, (c->rbp + (int64_t)(-72)));                    /* 000181896EC2: lea rcx, [rbp - 0x48] */
    sse_load_ss(&c->xmm[1], rdss((c->rsi + 0x6Cull)));           /* 000181896EC6: movss xmm1, dword ptr [rsi + 0x6c] */
    sse_load_ss(&c->xmm[5], rdss((c->rax + 0x20ull)));           /* 000181896ECB: movss xmm5, dword ptr [rax + 0x20] */
    wrss((c->rbp + (int64_t)(-72)), c->xmm[5].f32[0]);           /* 000181896ED0: movss dword ptr [rbp - 0x48], xmm5 */
    sse_load_ss(&c->xmm[4], rdss((c->rax + 0x24ull)));           /* 000181896ED5: movss xmm4, dword ptr [rax + 0x24] */
    wrss((c->rbp + (int64_t)(-68)), c->xmm[4].f32[0]);           /* 000181896EDA: movss dword ptr [rbp - 0x44], xmm4 */
    sse_load_ss(&c->xmm[0], rdss((c->rax + 0x28ull)));           /* 000181896EDF: movss xmm0, dword ptr [rax + 0x28] */
    wrss((c->rbp + (int64_t)(-64)), c->xmm[0].f32[0]);           /* 000181896EE4: movss dword ptr [rbp - 0x40], xmm0 */
    sse_load_ss(&c->xmm[3], rdss((c->rax + 0x2Cull)));           /* 000181896EE9: movss xmm3, dword ptr [rax + 0x2c] */
    sse_load_ss(&c->xmm[0], rdss((c->rsi + 0x60ull)));           /* 000181896EEE: movss xmm0, dword ptr [rsi + 0x60] */
    wrss((c->rbp + (int64_t)(-60)), c->xmm[3].f32[0]);           /* 000181896EF3: movss dword ptr [rbp - 0x3c], xmm3 */
    sse_load_ss(&c->xmm[2], rdss((c->rax + 0x30ull)));           /* 000181896EF8: movss xmm2, dword ptr [rax + 0x30] */
    wrss((c->rbp + (int64_t)(-56)), c->xmm[2].f32[0]);           /* 000181896EFD: movss dword ptr [rbp - 0x38], xmm2 */
    wrss((c->rbp + 0x70ull), c->xmm[2].f32[0]);                  /* 000181896F02: movss dword ptr [rbp + 0x70], xmm2 */
    wrss((c->rbp + (int64_t)(-64)), c->xmm[0].f32[0]);           /* 000181896F07: movss dword ptr [rbp - 0x40], xmm0 */
    wrss((c->rbp + (int64_t)(-52)), c->xmm[1].f32[0]);           /* 000181896F0C: movss dword ptr [rbp - 0x34], xmm1 */
    wrss((c->rbp + 0x60ull), c->xmm[5].f32[0]);                  /* 000181896F11: movss dword ptr [rbp + 0x60], xmm5 */
    wrss((c->rbp + 0x64ull), c->xmm[4].f32[0]);                  /* 000181896F16: movss dword ptr [rbp + 0x64], xmm4 */
    wrss((c->rbp + 0x68ull), c->xmm[0].f32[0]);                  /* 000181896F1B: movss dword ptr [rbp + 0x68], xmm0 */
    wrss((c->rbp + 0x6Cull), c->xmm[3].f32[0]);                  /* 000181896F20: movss dword ptr [rbp + 0x6c], xmm3 */
    wrss((c->rbp + 0x74ull), c->xmm[1].f32[0]);                  /* 000181896F25: movss dword ptr [rbp + 0x74], xmm1 */
    sse_load_sd(&c->xmm[6], rdsd((c->rax + 0x18ull)));           /* 000181896F2A: movsd xmm6, qword ptr [rax + 0x18] */
    c->xmm[6].f64[0] = c->xmm[6].f64[0] * rdsd(GVA(0x181C7EB30)); /* 000181896F2F: mulsd xmm6, qword ptr [rip + 0x3e7bf9] */
    push64(c, 0x181896F3Cull); dispatch(c, 0x1818345B0ull); c->rip = 0x181896F3Cull; /* 000181896F37: call 0x1818345b0 */
    c->xmm[6].f64[0] = c->xmm[6].f64[0] - c->xmm[0].f64[0];      /* 000181896F3C: subsd xmm6, xmm0 */
    { XMM _s = c->xmm[6]; c->xmm[6].f32[0] = (float)_s.f64[0]; c->xmm[6].f32[1] = (float)_s.f64[1]; c->xmm[6].i32[2] = 0; c->xmm[6].i32[3] = 0; } /* 000181896F40: cvtpd2ps xmm6, xmm6 */
    c->xmm[0] = c->xmm[6];                                       /* 000181896F44: movaps xmm0, xmm6 */
    push64(c, 0x181896F4Cull); dispatch(c, 0x181B9AEE0ull); c->rip = 0x181896F4Cull; /* 000181896F47: call 0x181b9aee0 */
    c->xmm[7] = c->xmm[0];                                       /* 000181896F4C: movaps xmm7, xmm0 */
    c->xmm[0] = c->xmm[6];                                       /* 000181896F4F: movaps xmm0, xmm6 */
    push64(c, 0x181896F57ull); dispatch(c, 0x181B9AEE6ull); c->rip = 0x181896F57ull; /* 000181896F52: call 0x181b9aee6 */
    c->xmm[1] = c->xmm[0];                                       /* 000181896F57: movaps xmm1, xmm0 */
    wrss((c->rbp + 0x90ull), c->xmm[7].f32[0]);                  /* 000181896F5A: movss dword ptr [rbp + 0x90], xmm7 */
    { XMM _s = rdxm(GVA(0x181C7EB70)); c->xmm[1].u64[0] ^= _s.u64[0]; c->xmm[1].u64[1] ^= _s.u64[1]; } /* 000181896F62: xorps xmm1, xmmword ptr [rip + 0x3e7c07] */
    SET64(c->rdx, (c->rbp + 0x90ull));                           /* 000181896F69: lea rdx, [rbp + 0x90] */
    SET64(c->rcx, (c->rbp + 0x60ull));                           /* 000181896F70: lea rcx, [rbp + 0x60] */
    wrss((c->rbp + 0x94ull), c->xmm[1].f32[0]);                  /* 000181896F74: movss dword ptr [rbp + 0x94], xmm1 */
    wrss((c->rbp + 0x9Cull), c->xmm[0].f32[0]);                  /* 000181896F7C: movss dword ptr [rbp + 0x9c], xmm0 */
    { XMM _s = c->xmm[6]; c->xmm[6].u64[0] ^= _s.u64[0]; c->xmm[6].u64[1] ^= _s.u64[1]; } /* 000181896F84: xorps xmm6, xmm6 */
    wrss((c->rbp + 0xA0ull), c->xmm[7].f32[0]);                  /* 000181896F87: movss dword ptr [rbp + 0xa0], xmm7 */
    wr32((c->rbp + 0x98ull), (uint32_t)(0x0u));                  /* 000181896F8F: mov dword ptr [rbp + 0x98], 0 */
    wr32((c->rbp + 0xA4ull), (uint32_t)(0x0u));                  /* 000181896F99: mov dword ptr [rbp + 0xa4], 0 */
    push64(c, 0x181896FA8ull); dispatch(c, 0x181834020ull); c->rip = 0x181896FA8ull; /* 000181896FA3: call 0x181834020 */
    SET64(c->rax, rd64((c->rsi)));                               /* 000181896FA8: mov rax, qword ptr [rsi] */
    SET64(c->r8, (c->rbp + 0x60ull));                            /* 000181896FAB: lea r8, [rbp + 0x60] */
    SET64(c->rdx, (c->rsp + 0x78ull));                           /* 000181896FAF: lea rdx, [rsp + 0x78] */
    SET64(c->rcx, c->rsi);                                       /* 000181896FB4: mov rcx, rsi */
    { uint64_t _ct = rd64((c->rax + 0x68ull)); push64(c, 0x181896FBAull); dispatch(c, _ct); } c->rip = 0x181896FBAull; /* 000181896FB7: call qword ptr [rax + 0x68] */
    sse_load_ss(&c->xmm[1], rdss((c->rax + 0x8ull)));            /* 000181896FBA: movss xmm1, dword ptr [rax + 8] */
    c->xmm[1].f32[0] = c->xmm[1].f32[0] - rdss((c->rax));        /* 000181896FBF: subss xmm1, dword ptr [rax] */
    c->xmm[0] = c->xmm[1];                                       /* 000181896FC3: movaps xmm0, xmm1 */
    { XMM _s = rdxm(GVA(0x181C7EB60)); c->xmm[0].u64[0] &= _s.u64[0]; c->xmm[0].u64[1] &= _s.u64[1]; } /* 000181896FC6: andps xmm0, xmmword ptr [rip + 0x3e7b93] */
    sse_compare(c, c->xmm[0].f32[0], rdss(GVA(0x181C85B40)));    /* 000181896FCD: comiss xmm0, dword ptr [rip + 0x3eeb6c] */
    if ((c->cf || c->zf)) goto L_000181896FEB;                   /* 000181896FD4: jbe 0x181896feb */
    c->xmm[8].f64[0] = c->xmm[8].f64[0] * rdsd(GVA(0x181D83848)); /* 000181896FD6: mulsd xmm8, qword ptr [rip + 0x4ec869] */
    { XMM _s = c->xmm[6]; c->xmm[6].u64[0] ^= _s.u64[0]; c->xmm[6].u64[1] ^= _s.u64[1]; } /* 000181896FDF: xorps xmm6, xmm6 */
    c->xmm[6].f32[0] = (float)(c->xmm[8].f64[0]);                /* 000181896FE2: cvtsd2ss xmm6, xmm8 */
    c->xmm[6].f32[0] = c->xmm[6].f32[0] / c->xmm[1].f32[0];      /* 000181896FE7: divss xmm6, xmm1 */
L_000181896FEB:
    c->rip = 0x181896FEBull;
    SET64(c->rcx, (c->rbp + (int64_t)(-72)));                    /* 000181896FEB: lea rcx, [rbp - 0x48] */
    push64(c, 0x181896FF4ull); dispatch(c, 0x181834550ull); c->rip = 0x181896FF4ull; /* 000181896FEF: call 0x181834550 */
    sse_compare(c, c->xmm[0].f64[0], c->xmm[9].f64[0]);          /* 000181896FF4: ucomisd xmm0, xmm9 */
    SET64(c->rax, rd64((c->rsi + 0xD8ull)));                     /* 000181896FF9: mov rax, qword ptr [rsi + 0xd8] */
    sse_load_sd(&c->xmm[10], rdsd(GVA(0x181C80C98)));            /* 000181897000: movsd xmm10, qword ptr [rip + 0x3e9c8f] */
    c->xmm[8] = c->xmm[0];                                       /* 000181897009: movaps xmm8, xmm0 */
    { float _a = c->xmm[6].f32[0], _b = c->xmm[6].f32[1]; c->xmm[7].f64[0] = _a; c->xmm[7].f64[1] = _b; } /* 00018189700D: cvtps2pd xmm7, xmm6 */
    c->xmm[7].f64[0] = c->xmm[7].f64[0] * c->xmm[0].f64[0];      /* 000181897010: mulsd xmm7, xmm0 */
    c->xmm[7].f64[0] = c->xmm[7].f64[0] * rdsd(GVA(0x181C8C640)); /* 000181897014: mulsd xmm7, qword ptr [rip + 0x3f5624] */
    wrsd((c->rax + 0x8ull), c->xmm[7].f64[0]);                   /* 00018189701C: movsd qword ptr [rax + 8], xmm7 */
    if (!c->zf) goto L_00018189702A;                             /* 000181897021: jne 0x18189702a */
    { XMM _s = c->xmm[7]; c->xmm[7].u64[0] ^= _s.u64[0]; c->xmm[7].u64[1] ^= _s.u64[1]; } /* 000181897023: xorps xmm7, xmm7 */
    c->xmm[8] = c->xmm[10];                                      /* 000181897026: movaps xmm8, xmm10 */
L_00018189702A:
    c->rip = 0x18189702Aull;
    SET64(c->rax, rd64((c->rsi + 0xD8ull)));                     /* 00018189702A: mov rax, qword ptr [rsi + 0xd8] */
    SET64(c->rcx, (c->rbp + (int64_t)(-72)));                    /* 000181897031: lea rcx, [rbp - 0x48] */
    SET64(c->rbx, c->rax);                                       /* 000181897035: mov rbx, rax */
    sse_load_sd(&c->xmm[6], rdsd((c->rax + 0x18ull)));           /* 000181897038: movsd xmm6, qword ptr [rax + 0x18] */
    c->xmm[6].f64[0] = c->xmm[6].f64[0] * rdsd(GVA(0x181C7EB30)); /* 00018189703D: mulsd xmm6, qword ptr [rip + 0x3e7aeb] */
    push64(c, 0x18189704Aull); dispatch(c, 0x181834580ull); c->rip = 0x18189704Aull; /* 000181897045: call 0x181834580 */
    c->xmm[0].f64[0] = c->xmm[0].f64[0] * rdsd(GVA(0x181C8C640)); /* 00018189704A: mulsd xmm0, qword ptr [rip + 0x3f55ee] */
    SET64(c->rcx, (c->rbp + (int64_t)(-72)));                    /* 000181897052: lea rcx, [rbp - 0x48] */
    c->xmm[10].f64[0] = c->xmm[10].f64[0] / c->xmm[0].f64[0];    /* 000181897056: divsd xmm10, xmm0 */
    push64(c, 0x181897060ull); dispatch(c, 0x1818345B0ull); c->rip = 0x181897060ull; /* 00018189705B: call 0x1818345b0 */
    SET64(c->rcx, (c->rbp + (int64_t)(-72)));                    /* 000181897060: lea rcx, [rbp - 0x48] */
    c->xmm[10].f64[0] = c->xmm[10].f64[0] * rdsd((c->rbx + 0x10ull)); /* 000181897064: mulsd xmm10, qword ptr [rbx + 0x10] */
    c->xmm[6].f64[0] = c->xmm[6].f64[0] - c->xmm[0].f64[0];      /* 00018189706A: subsd xmm6, xmm0 */
    sse_load_sd(&c->xmm[0], rdsd(GVA(0x181D2C190)));             /* 00018189706E: movsd xmm0, qword ptr [rip + 0x49511a] */
    c->xmm[0].f64[0] = c->xmm[0].f64[0] / c->xmm[8].f64[0];      /* 000181897076: divsd xmm0, xmm8 */
    { XMM _s = c->xmm[6]; c->xmm[3].f32[0] = (float)_s.f64[0]; c->xmm[3].f32[1] = (float)_s.f64[1]; c->xmm[3].i32[2] = 0; c->xmm[3].i32[3] = 0; } /* 00018189707B: cvtpd2ps xmm3, xmm6 */
    sse_load_sd(&c->xmm[6], rdsd(GVA(0x181C8B730)));             /* 00018189707F: movsd xmm6, qword ptr [rip + 0x3f46a9] */
    c->xmm[0].f64[0] = c->xmm[0].f64[0] * c->xmm[7].f64[0];      /* 000181897087: mulsd xmm0, xmm7 */
    { XMM _s = c->xmm[6]; c->xmm[10].u64[0] &= _s.u64[0]; c->xmm[10].u64[1] &= _s.u64[1]; } /* 00018189708B: andps xmm10, xmm6 */
    { XMM _s = c->xmm[10]; c->xmm[2].f32[0] = (float)_s.f64[0]; c->xmm[2].f32[1] = (float)_s.f64[1]; c->xmm[2].i32[2] = 0; c->xmm[2].i32[3] = 0; } /* 00018189708F: cvtpd2ps xmm2, xmm10 */
    { XMM _s = c->xmm[6]; c->xmm[0].u64[0] &= _s.u64[0]; c->xmm[0].u64[1] &= _s.u64[1]; } /* 000181897094: andps xmm0, xmm6 */
    { XMM _s = c->xmm[0]; c->xmm[1].f32[0] = (float)_s.f64[0]; c->xmm[1].f32[1] = (float)_s.f64[1]; c->xmm[1].i32[2] = 0; c->xmm[1].i32[3] = 0; } /* 000181897097: cvtpd2ps xmm1, xmm0 */
    push64(c, 0x1818970A0ull); dispatch(c, 0x181893130ull); c->rip = 0x1818970A0ull; /* 00018189709B: call 0x181893130 */
    SET64(c->rax, rd64((c->rsi + 0xD8ull)));                     /* 0001818970A0: mov rax, qword ptr [rsi + 0xd8] */
    SET64(c->rcx, (c->rbp + (int64_t)(-72)));                    /* 0001818970A7: lea rcx, [rbp - 0x48] */
    sse_load_sd(&c->xmm[0], rdsd((c->rax + 0x8ull)));            /* 0001818970AB: movsd xmm0, qword ptr [rax + 8] */
    { XMM _s = c->xmm[6]; c->xmm[0].u64[0] &= _s.u64[0]; c->xmm[0].u64[1] &= _s.u64[1]; } /* 0001818970B0: andps xmm0, xmm6 */
    wrsd((c->rax + 0x8ull), c->xmm[0].f64[0]);                   /* 0001818970B3: movsd qword ptr [rax + 8], xmm0 */
    SET64(c->rax, rd64((c->rsi + 0xD8ull)));                     /* 0001818970B8: mov rax, qword ptr [rsi + 0xd8] */
    sse_load_sd(&c->xmm[0], rdsd((c->rax + 0x10ull)));           /* 0001818970BF: movsd xmm0, qword ptr [rax + 0x10] */
    { XMM _s = c->xmm[6]; c->xmm[0].u64[0] &= _s.u64[0]; c->xmm[0].u64[1] &= _s.u64[1]; } /* 0001818970C4: andps xmm0, xmm6 */
    wrsd((c->rax + 0x10ull), c->xmm[0].f64[0]);                  /* 0001818970C7: movsd qword ptr [rax + 0x10], xmm0 */
    push64(c, 0x1818970D1ull); dispatch(c, 0x181834420ull); c->rip = 0x1818970D1ull; /* 0001818970CC: call 0x181834420 */
    flags_logicz(c, R8L(c->rax) & R8L(c->rax), 1);               /* 0001818970D1: test al, al */
    if (c->zf) { dispatch(c, 0x181896844ull); return; }          /* 0001818970D3: je 0x181896844 */
    c->xmm[0] = rdxm((c->rbp + (int64_t)(-72)));                 /* 0001818970D9: movups xmm0, xmmword ptr [rbp - 0x48] */
    sse_load_ss(&c->xmm[1], rdss((c->rbp + (int64_t)(-52))));    /* 0001818970DD: movss xmm1, dword ptr [rbp - 0x34] */
    wrxm((c->rsi + 0x58ull), c->xmm[0]);                         /* 0001818970E2: movups xmmword ptr [rsi + 0x58], xmm0 */
    sse_load_ss(&c->xmm[0], rdss((c->rbp + (int64_t)(-56))));    /* 0001818970E6: movss xmm0, dword ptr [rbp - 0x38] */
    wrss((c->rsi + 0x68ull), c->xmm[0].f32[0]);                  /* 0001818970EB: movss dword ptr [rsi + 0x68], xmm0 */
    dispatch(c, 0x18189683Full); return;                         /* 0001818970F0: jmp 0x18189683f */
L_0001818970F5:
    SET64(c->rdx, c->r14);                                       /* 0001818970F5: mov rdx, r14 */
    SET64(c->rcx, c->rdi);                                       /* 0001818970F8: mov rcx, rdi */
    push64(c, 0x181897100ull); dispatch(c, 0x18186F580ull); c->rip = 0x181897100ull; /* 0001818970FB: call 0x18186f580 */
    SET32(c->rax, (rd8((c->rdi))));                              /* 000181897100: movzx eax, byte ptr [rdi] */
    c->xmm[8] = c->xmm[0];                                       /* 000181897103: movaps xmm8, xmm0 */
    flags_logicz(c, R8L(c->rax) & R8L(c->rax), 1);               /* 000181897107: test al, al */
    if (c->zf) { dispatch(c, 0x181896844ull); return; }          /* 000181897109: je 0x181896844 */
    flags_sub(c, R8L(c->rax), 0xAu, 1);                          /* 00018189710F: cmp al, 0xa */
    if (c->zf) { dispatch(c, 0x181896844ull); return; }          /* 000181897111: je 0x181896844 */
    push64(c, 0x18189711Cull); dispatch(c, 0x181871ED0ull); c->rip = 0x18189711Cull; /* 000181897117: call 0x181871ed0 */
    flags_logicz(c, R8L(c->rax) & R8L(c->rax), 1);               /* 00018189711C: test al, al */
    if (!c->zf) { dispatch(c, 0x181896844ull); return; }         /* 00018189711E: jne 0x181896844 */
    SET64(c->rax, 0xFFF0000000000000ull);                        /* 000181897124: movabs rax, 0xfff0000000000000 */
    wrsd((c->rsp + 0x30ull), c->xmm[8].f64[0]);                  /* 00018189712E: movsd qword ptr [rsp + 0x30], xmm8 */
    flags_sub(c, rd64((c->rsp + 0x30ull)), c->rax, 8);           /* 000181897135: cmp qword ptr [rsp + 0x30], rax */
    if (c->zf) { dispatch(c, 0x181896844ull); return; }          /* 00018189713A: je 0x181896844 */
    SET64(c->rax, 0x7FF0000000000000ull);                        /* 000181897140: movabs rax, 0x7ff0000000000000 */
    wrsd((c->rsp + 0x30ull), c->xmm[8].f64[0]);                  /* 00018189714A: movsd qword ptr [rsp + 0x30], xmm8 */
    { XMM _s = c->xmm[9]; c->xmm[9].u64[0] ^= _s.u64[0]; c->xmm[9].u64[1] ^= _s.u64[1]; } /* 000181897151: xorps xmm9, xmm9 */
    flags_sub(c, rd64((c->rsp + 0x30ull)), c->rax, 8);           /* 000181897155: cmp qword ptr [rsp + 0x30], rax */
    if (!c->zf) goto L_000181897160;                             /* 00018189715A: jne 0x181897160 */
    { XMM _s = c->xmm[8]; c->xmm[8].u64[0] ^= _s.u64[0]; c->xmm[8].u64[1] ^= _s.u64[1]; } /* 00018189715C: xorps xmm8, xmm8 */
L_000181897160:
    c->rip = 0x181897160ull;
    SET64(c->rax, rd64((c->rsi)));                               /* 000181897160: mov rax, qword ptr [rsi] */
    SET32(c->rdx, flags_logicz(c, R32(c->rdx) ^ R32(c->rdx), 4)); /* 000181897163: xor edx, edx */
    SET64(c->rcx, c->rsi);                                       /* 000181897165: mov rcx, rsi */
    { uint64_t _ct = rd64((c->rax + 0x40ull)); push64(c, 0x18189716Bull); dispatch(c, _ct); } c->rip = 0x18189716Bull; /* 000181897168: call qword ptr [rax + 0x40] */
    SET64(c->rax, rd64((c->rsi + 0xD8ull)));                     /* 00018189716B: mov rax, qword ptr [rsi + 0xd8] */
    SET64(c->rcx, (c->rbp + (int64_t)(-48)));                    /* 000181897172: lea rcx, [rbp - 0x30] */
    sse_load_ss(&c->xmm[1], rdss((c->rsi + 0x6Cull)));           /* 000181897176: movss xmm1, dword ptr [rsi + 0x6c] */
    sse_load_ss(&c->xmm[5], rdss((c->rax + 0x20ull)));           /* 00018189717B: movss xmm5, dword ptr [rax + 0x20] */
    wrss((c->rbp + (int64_t)(-48)), c->xmm[5].f32[0]);           /* 000181897180: movss dword ptr [rbp - 0x30], xmm5 */
    sse_load_ss(&c->xmm[4], rdss((c->rax + 0x24ull)));           /* 000181897185: movss xmm4, dword ptr [rax + 0x24] */
    wrss((c->rbp + (int64_t)(-44)), c->xmm[4].f32[0]);           /* 00018189718A: movss dword ptr [rbp - 0x2c], xmm4 */
    sse_load_ss(&c->xmm[0], rdss((c->rax + 0x28ull)));           /* 00018189718F: movss xmm0, dword ptr [rax + 0x28] */
    wrss((c->rbp + (int64_t)(-40)), c->xmm[0].f32[0]);           /* 000181897194: movss dword ptr [rbp - 0x28], xmm0 */
    sse_load_ss(&c->xmm[3], rdss((c->rax + 0x2Cull)));           /* 000181897199: movss xmm3, dword ptr [rax + 0x2c] */
    sse_load_ss(&c->xmm[0], rdss((c->rsi + 0x60ull)));           /* 00018189719E: movss xmm0, dword ptr [rsi + 0x60] */
    wrss((c->rbp + (int64_t)(-36)), c->xmm[3].f32[0]);           /* 0001818971A3: movss dword ptr [rbp - 0x24], xmm3 */
    sse_load_ss(&c->xmm[2], rdss((c->rax + 0x30ull)));           /* 0001818971A8: movss xmm2, dword ptr [rax + 0x30] */
    wrss((c->rbp + (int64_t)(-32)), c->xmm[2].f32[0]);           /* 0001818971AD: movss dword ptr [rbp - 0x20], xmm2 */
    wrss((c->rbp + 0x88ull), c->xmm[2].f32[0]);                  /* 0001818971B2: movss dword ptr [rbp + 0x88], xmm2 */
    wrss((c->rbp + (int64_t)(-40)), c->xmm[0].f32[0]);           /* 0001818971BA: movss dword ptr [rbp - 0x28], xmm0 */
    wrss((c->rbp + (int64_t)(-28)), c->xmm[1].f32[0]);           /* 0001818971BF: movss dword ptr [rbp - 0x1c], xmm1 */
    wrss((c->rbp + 0x78ull), c->xmm[5].f32[0]);                  /* 0001818971C4: movss dword ptr [rbp + 0x78], xmm5 */
    wrss((c->rbp + 0x7Cull), c->xmm[4].f32[0]);                  /* 0001818971C9: movss dword ptr [rbp + 0x7c], xmm4 */
    wrss((c->rbp + 0x80ull), c->xmm[0].f32[0]);                  /* 0001818971CE: movss dword ptr [rbp + 0x80], xmm0 */
    wrss((c->rbp + 0x84ull), c->xmm[3].f32[0]);                  /* 0001818971D6: movss dword ptr [rbp + 0x84], xmm3 */
    wrss((c->rbp + 0x8Cull), c->xmm[1].f32[0]);                  /* 0001818971DE: movss dword ptr [rbp + 0x8c], xmm1 */
    sse_load_sd(&c->xmm[6], rdsd((c->rax + 0x18ull)));           /* 0001818971E6: movsd xmm6, qword ptr [rax + 0x18] */
    c->xmm[6].f64[0] = c->xmm[6].f64[0] * rdsd(GVA(0x181C7EB30)); /* 0001818971EB: mulsd xmm6, qword ptr [rip + 0x3e793d] */
    push64(c, 0x1818971F8ull); dispatch(c, 0x1818345B0ull); c->rip = 0x1818971F8ull; /* 0001818971F3: call 0x1818345b0 */
    c->xmm[6].f64[0] = c->xmm[6].f64[0] - c->xmm[0].f64[0];      /* 0001818971F8: subsd xmm6, xmm0 */
    { XMM _s = c->xmm[6]; c->xmm[6].f32[0] = (float)_s.f64[0]; c->xmm[6].f32[1] = (float)_s.f64[1]; c->xmm[6].i32[2] = 0; c->xmm[6].i32[3] = 0; } /* 0001818971FC: cvtpd2ps xmm6, xmm6 */
    c->xmm[0] = c->xmm[6];                                       /* 000181897200: movaps xmm0, xmm6 */
    push64(c, 0x181897208ull); dispatch(c, 0x181B9AEE0ull); c->rip = 0x181897208ull; /* 000181897203: call 0x181b9aee0 */
    c->xmm[7] = c->xmm[0];                                       /* 000181897208: movaps xmm7, xmm0 */
    c->xmm[0] = c->xmm[6];                                       /* 00018189720B: movaps xmm0, xmm6 */
    push64(c, 0x181897213ull); dispatch(c, 0x181B9AEE6ull); c->rip = 0x181897213ull; /* 00018189720E: call 0x181b9aee6 */
    c->xmm[1] = c->xmm[0];                                       /* 000181897213: movaps xmm1, xmm0 */
    wrss((c->rbp + 0xA8ull), c->xmm[7].f32[0]);                  /* 000181897216: movss dword ptr [rbp + 0xa8], xmm7 */
    { XMM _s = rdxm(GVA(0x181C7EB70)); c->xmm[1].u64[0] ^= _s.u64[0]; c->xmm[1].u64[1] ^= _s.u64[1]; } /* 00018189721E: xorps xmm1, xmmword ptr [rip + 0x3e794b] */
    SET64(c->rdx, (c->rbp + 0xA8ull));                           /* 000181897225: lea rdx, [rbp + 0xa8] */
    SET64(c->rcx, (c->rbp + 0x78ull));                           /* 00018189722C: lea rcx, [rbp + 0x78] */
    wrss((c->rbp + 0xACull), c->xmm[1].f32[0]);                  /* 000181897230: movss dword ptr [rbp + 0xac], xmm1 */
    wrss((c->rbp + 0xB4ull), c->xmm[0].f32[0]);                  /* 000181897238: movss dword ptr [rbp + 0xb4], xmm0 */
    { XMM _s = c->xmm[6]; c->xmm[6].u64[0] ^= _s.u64[0]; c->xmm[6].u64[1] ^= _s.u64[1]; } /* 000181897240: xorps xmm6, xmm6 */
    wrss((c->rbp + 0xB8ull), c->xmm[7].f32[0]);                  /* 000181897243: movss dword ptr [rbp + 0xb8], xmm7 */
    wr32((c->rbp + 0xB0ull), (uint32_t)(0x0u));                  /* 00018189724B: mov dword ptr [rbp + 0xb0], 0 */
    wr32((c->rbp + 0xBCull), (uint32_t)(0x0u));                  /* 000181897255: mov dword ptr [rbp + 0xbc], 0 */
    push64(c, 0x181897264ull); dispatch(c, 0x181834020ull); c->rip = 0x181897264ull; /* 00018189725F: call 0x181834020 */
    SET64(c->rax, rd64((c->rsi)));                               /* 000181897264: mov rax, qword ptr [rsi] */
    SET64(c->r8, (c->rbp + 0x78ull));                            /* 000181897267: lea r8, [rbp + 0x78] */
    SET64(c->rdx, (c->rbp + (int64_t)(-120)));                   /* 00018189726B: lea rdx, [rbp - 0x78] */
    SET64(c->rcx, c->rsi);                                       /* 00018189726F: mov rcx, rsi */
    { uint64_t _ct = rd64((c->rax + 0x68ull)); push64(c, 0x181897275ull); dispatch(c, _ct); } c->rip = 0x181897275ull; /* 000181897272: call qword ptr [rax + 0x68] */
    sse_load_ss(&c->xmm[1], rdss((c->rax + 0xCull)));            /* 000181897275: movss xmm1, dword ptr [rax + 0xc] */
    c->xmm[1].f32[0] = c->xmm[1].f32[0] - rdss((c->rax + 0x4ull)); /* 00018189727A: subss xmm1, dword ptr [rax + 4] */
    c->xmm[0] = c->xmm[1];                                       /* 00018189727F: movaps xmm0, xmm1 */
    { XMM _s = rdxm(GVA(0x181C7EB60)); c->xmm[0].u64[0] &= _s.u64[0]; c->xmm[0].u64[1] &= _s.u64[1]; } /* 000181897282: andps xmm0, xmmword ptr [rip + 0x3e78d7] */
    sse_compare(c, c->xmm[0].f32[0], rdss(GVA(0x181C85B40)));    /* 000181897289: comiss xmm0, dword ptr [rip + 0x3ee8b0] */
    if ((c->cf || c->zf)) goto L_0001818972A7;                   /* 000181897290: jbe 0x1818972a7 */
    c->xmm[8].f64[0] = c->xmm[8].f64[0] * rdsd(GVA(0x181D83848)); /* 000181897292: mulsd xmm8, qword ptr [rip + 0x4ec5ad] */
    { XMM _s = c->xmm[6]; c->xmm[6].u64[0] ^= _s.u64[0]; c->xmm[6].u64[1] ^= _s.u64[1]; } /* 00018189729B: xorps xmm6, xmm6 */
    c->xmm[6].f32[0] = (float)(c->xmm[8].f64[0]);                /* 00018189729E: cvtsd2ss xmm6, xmm8 */
    c->xmm[6].f32[0] = c->xmm[6].f32[0] / c->xmm[1].f32[0];      /* 0001818972A3: divss xmm6, xmm1 */
L_0001818972A7:
    c->rip = 0x1818972A7ull;
    SET64(c->rcx, (c->rbp + (int64_t)(-48)));                    /* 0001818972A7: lea rcx, [rbp - 0x30] */
    push64(c, 0x1818972B0ull); dispatch(c, 0x181834580ull); c->rip = 0x1818972B0ull; /* 0001818972AB: call 0x181834580 */
    sse_compare(c, c->xmm[0].f64[0], c->xmm[9].f64[0]);          /* 0001818972B0: ucomisd xmm0, xmm9 */
    SET64(c->rax, rd64((c->rsi + 0xD8ull)));                     /* 0001818972B5: mov rax, qword ptr [rsi + 0xd8] */
    sse_load_sd(&c->xmm[10], rdsd(GVA(0x181C80C98)));            /* 0001818972BC: movsd xmm10, qword ptr [rip + 0x3e99d3] */
    c->xmm[8] = c->xmm[0];                                       /* 0001818972C5: movaps xmm8, xmm0 */
    { float _a = c->xmm[6].f32[0], _b = c->xmm[6].f32[1]; c->xmm[7].f64[0] = _a; c->xmm[7].f64[1] = _b; } /* 0001818972C9: cvtps2pd xmm7, xmm6 */
    c->xmm[7].f64[0] = c->xmm[7].f64[0] * c->xmm[0].f64[0];      /* 0001818972CC: mulsd xmm7, xmm0 */
    c->xmm[7].f64[0] = c->xmm[7].f64[0] * rdsd(GVA(0x181C8C640)); /* 0001818972D0: mulsd xmm7, qword ptr [rip + 0x3f5368] */
    wrsd((c->rax + 0x10ull), c->xmm[7].f64[0]);                  /* 0001818972D8: movsd qword ptr [rax + 0x10], xmm7 */
    if (!c->zf) goto L_0001818972E6;                             /* 0001818972DD: jne 0x1818972e6 */
    { XMM _s = c->xmm[7]; c->xmm[7].u64[0] ^= _s.u64[0]; c->xmm[7].u64[1] ^= _s.u64[1]; } /* 0001818972DF: xorps xmm7, xmm7 */
    c->xmm[8] = c->xmm[10];                                      /* 0001818972E2: movaps xmm8, xmm10 */
L_0001818972E6:
    c->rip = 0x1818972E6ull;
    SET64(c->rax, rd64((c->rsi + 0xD8ull)));                     /* 0001818972E6: mov rax, qword ptr [rsi + 0xd8] */
    SET64(c->rcx, (c->rbp + (int64_t)(-48)));                    /* 0001818972ED: lea rcx, [rbp - 0x30] */
    SET64(c->rbx, c->rax);                                       /* 0001818972F1: mov rbx, rax */
    sse_load_sd(&c->xmm[6], rdsd((c->rax + 0x18ull)));           /* 0001818972F4: movsd xmm6, qword ptr [rax + 0x18] */
    c->xmm[6].f64[0] = c->xmm[6].f64[0] * rdsd(GVA(0x181C7EB30)); /* 0001818972F9: mulsd xmm6, qword ptr [rip + 0x3e782f] */
    push64(c, 0x181897306ull); dispatch(c, 0x181834550ull); c->rip = 0x181897306ull; /* 000181897301: call 0x181834550 */
    c->xmm[0].f64[0] = c->xmm[0].f64[0] * rdsd(GVA(0x181C8C640)); /* 000181897306: mulsd xmm0, qword ptr [rip + 0x3f5332] */
    SET64(c->rcx, (c->rbp + (int64_t)(-48)));                    /* 00018189730E: lea rcx, [rbp - 0x30] */
    c->xmm[10].f64[0] = c->xmm[10].f64[0] / c->xmm[0].f64[0];    /* 000181897312: divsd xmm10, xmm0 */
    push64(c, 0x18189731Cull); dispatch(c, 0x1818345B0ull); c->rip = 0x18189731Cull; /* 000181897317: call 0x1818345b0 */
    SET64(c->rcx, (c->rbp + (int64_t)(-48)));                    /* 00018189731C: lea rcx, [rbp - 0x30] */
    sse_load_sd(&c->xmm[1], rdsd(GVA(0x181D2C190)));             /* 000181897320: movsd xmm1, qword ptr [rip + 0x494e68] */
    c->xmm[6].f64[0] = c->xmm[6].f64[0] - c->xmm[0].f64[0];      /* 000181897328: subsd xmm6, xmm0 */
    c->xmm[10].f64[0] = c->xmm[10].f64[0] * rdsd((c->rbx + 0x8ull)); /* 00018189732C: mulsd xmm10, qword ptr [rbx + 8] */
    c->xmm[1].f64[0] = c->xmm[1].f64[0] / c->xmm[8].f64[0];      /* 000181897332: divsd xmm1, xmm8 */
    { XMM _s = c->xmm[6]; c->xmm[3].f32[0] = (float)_s.f64[0]; c->xmm[3].f32[1] = (float)_s.f64[1]; c->xmm[3].i32[2] = 0; c->xmm[3].i32[3] = 0; } /* 000181897337: cvtpd2ps xmm3, xmm6 */
    sse_load_sd(&c->xmm[6], rdsd(GVA(0x181C8B730)));             /* 00018189733B: movsd xmm6, qword ptr [rip + 0x3f43ed] */
    c->xmm[1].f64[0] = c->xmm[1].f64[0] * c->xmm[7].f64[0];      /* 000181897343: mulsd xmm1, xmm7 */
    { XMM _s = c->xmm[6]; c->xmm[10].u64[0] &= _s.u64[0]; c->xmm[10].u64[1] &= _s.u64[1]; } /* 000181897347: andps xmm10, xmm6 */
    { XMM _s = c->xmm[6]; c->xmm[1].u64[0] &= _s.u64[0]; c->xmm[1].u64[1] &= _s.u64[1]; } /* 00018189734B: andps xmm1, xmm6 */
    { XMM _s = c->xmm[1]; c->xmm[2].f32[0] = (float)_s.f64[0]; c->xmm[2].f32[1] = (float)_s.f64[1]; c->xmm[2].i32[2] = 0; c->xmm[2].i32[3] = 0; } /* 00018189734E: cvtpd2ps xmm2, xmm1 */
    { XMM _s = c->xmm[10]; c->xmm[1].f32[0] = (float)_s.f64[0]; c->xmm[1].f32[1] = (float)_s.f64[1]; c->xmm[1].i32[2] = 0; c->xmm[1].i32[3] = 0; } /* 000181897352: cvtpd2ps xmm1, xmm10 */
    push64(c, 0x18189735Cull); dispatch(c, 0x181893130ull); c->rip = 0x18189735Cull; /* 000181897357: call 0x181893130 */
    SET64(c->rax, rd64((c->rsi + 0xD8ull)));                     /* 00018189735C: mov rax, qword ptr [rsi + 0xd8] */
    SET64(c->rcx, (c->rbp + (int64_t)(-48)));                    /* 000181897363: lea rcx, [rbp - 0x30] */
    sse_load_sd(&c->xmm[0], rdsd((c->rax + 0x8ull)));            /* 000181897367: movsd xmm0, qword ptr [rax + 8] */
    { XMM _s = c->xmm[6]; c->xmm[0].u64[0] &= _s.u64[0]; c->xmm[0].u64[1] &= _s.u64[1]; } /* 00018189736C: andps xmm0, xmm6 */
    wrsd((c->rax + 0x8ull), c->xmm[0].f64[0]);                   /* 00018189736F: movsd qword ptr [rax + 8], xmm0 */
    SET64(c->rax, rd64((c->rsi + 0xD8ull)));                     /* 000181897374: mov rax, qword ptr [rsi + 0xd8] */
    sse_load_sd(&c->xmm[0], rdsd((c->rax + 0x10ull)));           /* 00018189737B: movsd xmm0, qword ptr [rax + 0x10] */
    { XMM _s = c->xmm[6]; c->xmm[0].u64[0] &= _s.u64[0]; c->xmm[0].u64[1] &= _s.u64[1]; } /* 000181897380: andps xmm0, xmm6 */
    wrsd((c->rax + 0x10ull), c->xmm[0].f64[0]);                  /* 000181897383: movsd qword ptr [rax + 0x10], xmm0 */
    push64(c, 0x18189738Dull); dispatch(c, 0x181834420ull); c->rip = 0x18189738Dull; /* 000181897388: call 0x181834420 */
    flags_logicz(c, R8L(c->rax) & R8L(c->rax), 1);               /* 00018189738D: test al, al */
    if (c->zf) { dispatch(c, 0x181896844ull); return; }          /* 00018189738F: je 0x181896844 */
    c->xmm[0] = rdxm((c->rbp + (int64_t)(-48)));                 /* 000181897395: movups xmm0, xmmword ptr [rbp - 0x30] */
    sse_load_ss(&c->xmm[1], rdss((c->rbp + (int64_t)(-28))));    /* 000181897399: movss xmm1, dword ptr [rbp - 0x1c] */
    wrxm((c->rsi + 0x58ull), c->xmm[0]);                         /* 00018189739E: movups xmmword ptr [rsi + 0x58], xmm0 */
    sse_load_ss(&c->xmm[0], rdss((c->rbp + (int64_t)(-32))));    /* 0001818973A2: movss xmm0, dword ptr [rbp - 0x20] */
    wrss((c->rsi + 0x68ull), c->xmm[0].f32[0]);                  /* 0001818973A7: movss dword ptr [rsi + 0x68], xmm0 */
    dispatch(c, 0x18189683Full); return;                         /* 0001818973AC: jmp 0x18189683f */
L_0001818973B1:
    SET64(c->rdx, c->r14);                                       /* 0001818973B1: mov rdx, r14 */
    SET64(c->rcx, c->rdi);                                       /* 0001818973B4: mov rcx, rdi */
    push64(c, 0x1818973BCull); dispatch(c, 0x18186F580ull); c->rip = 0x1818973BCull; /* 0001818973B7: call 0x18186f580 */
    SET32(c->rax, (rd8((c->rdi))));                              /* 0001818973BC: movzx eax, byte ptr [rdi] */
    c->xmm[6] = c->xmm[0];                                       /* 0001818973BF: movaps xmm6, xmm0 */
    flags_logicz(c, R8L(c->rax) & R8L(c->rax), 1);               /* 0001818973C2: test al, al */
    if (c->zf) { dispatch(c, 0x181896844ull); return; }          /* 0001818973C4: je 0x181896844 */
    flags_sub(c, R8L(c->rax), 0xAu, 1);                          /* 0001818973CA: cmp al, 0xa */
    if (c->zf) { dispatch(c, 0x181896844ull); return; }          /* 0001818973CC: je 0x181896844 */
    push64(c, 0x1818973D7ull); dispatch(c, 0x181871ED0ull); c->rip = 0x1818973D7ull; /* 0001818973D2: call 0x181871ed0 */
    flags_logicz(c, R8L(c->rax) & R8L(c->rax), 1);               /* 0001818973D7: test al, al */
    if (!c->zf) { dispatch(c, 0x181896844ull); return; }         /* 0001818973D9: jne 0x181896844 */
    c->xmm[3] = rdxm((c->rsi + 0x48ull));                        /* 0001818973DF: movups xmm3, xmmword ptr [rsi + 0x48] */
    SET64(c->rax, rd64((c->rsi)));                               /* 0001818973E3: mov rax, qword ptr [rsi] */
    SET64(c->rcx, c->rsi);                                       /* 0001818973E6: mov rcx, rsi */
    c->xmm[0] = rdxm((c->rsi + 0x38ull));                        /* 0001818973E9: movups xmm0, xmmword ptr [rsi + 0x38] */
    c->xmm[6].f64[0] = c->xmm[6].f64[0] * rdsd(GVA(0x181D2C190)); /* 0001818973ED: mulsd xmm6, qword ptr [rip + 0x494d9b] */
    { XMM _s = c->xmm[2]; c->xmm[2].u64[0] ^= _s.u64[0]; c->xmm[2].u64[1] ^= _s.u64[1]; } /* 0001818973F5: xorps xmm2, xmm2 */
    { XMM _d = c->xmm[3], _s = c->xmm[3]; c->xmm[3].u32[0] = _d.u32[2]; c->xmm[3].u32[1] = _d.u32[0]; c->xmm[3].u32[2] = _s.u32[1]; c->xmm[3].u32[3] = _s.u32[3]; } /* 0001818973F8: shufps xmm3, xmm3, 0xd2 */
    wrxm((c->rsi + 0x38ull), c->xmm[0]);                         /* 0001818973FC: movups xmmword ptr [rsi + 0x38], xmm0 */
    c->xmm[2].f32[0] = (float)(c->xmm[6].f64[0]);                /* 000181897400: cvtsd2ss xmm2, xmm6 */
    c->xmm[3].f32[0] = c->xmm[2].f32[0];                         /* 000181897404: movss xmm3, xmm2 */
    { XMM _d = c->xmm[3], _s = c->xmm[3]; c->xmm[3].u32[0] = _d.u32[1]; c->xmm[3].u32[1] = _d.u32[2]; c->xmm[3].u32[2] = _s.u32[0]; c->xmm[3].u32[3] = _s.u32[3]; } /* 000181897408: shufps xmm3, xmm3, 0xc9 */
    wrxm((c->rsi + 0x48ull), c->xmm[3]);                         /* 00018189740C: movups xmmword ptr [rsi + 0x48], xmm3 */
    { uint64_t _ct = rd64((c->rax + 0x8ull)); push64(c, 0x181897413ull); dispatch(c, _ct); } c->rip = 0x181897413ull; /* 000181897410: call qword ptr [rax + 8] */
    SET64(c->rax, rd64((c->rsi)));                               /* 000181897413: mov rax, qword ptr [rsi] */
    SET32(c->rdx, flags_logicz(c, R32(c->rdx) ^ R32(c->rdx), 4)); /* 000181897416: xor edx, edx */
    SET64(c->rcx, c->rsi);                                       /* 000181897418: mov rcx, rsi */
    { uint64_t _ct = rd64((c->rax + 0x40ull)); push64(c, 0x18189741Eull); dispatch(c, _ct); } c->rip = 0x18189741Eull; /* 00018189741B: call qword ptr [rax + 0x40] */
    dispatch(c, 0x181896844ull); return;                         /* 00018189741E: jmp 0x181896844 */
L_000181897423:
    SET64(c->rbx, rd64((c->rsi)));                               /* 000181897423: mov rbx, qword ptr [rsi] */
    SET64(c->rdx, c->r14);                                       /* 000181897426: mov rdx, r14 */
    SET64(c->rcx, c->rdi);                                       /* 000181897429: mov rcx, rdi */
    push64(c, 0x181897431ull); dispatch(c, 0x18186FAC0ull); c->rip = 0x181897431ull; /* 00018189742C: call 0x18186fac0 */
    SET32(c->rdx, (R8L(c->rax)));                                /* 000181897431: movzx edx, al */
    SET64(c->rcx, c->rsi);                                       /* 000181897434: mov rcx, rsi */
    { uint64_t _ct = rd64((c->rbx + 0x198ull)); push64(c, 0x18189743Dull); dispatch(c, _ct); } c->rip = 0x18189743Dull; /* 000181897437: call qword ptr [rbx + 0x198] */
    dispatch(c, 0x181896844ull); return;                         /* 00018189743D: jmp 0x181896844 */
L_000181897442:
    flags_sub(c, rd8((c->rdi)), 0x5u, 1);                        /* 000181897442: cmp byte ptr [rdi], 5 */
    SET64(c->rcx, c->rdi);                                       /* 000181897445: mov rcx, rdi */
    if (!c->zf) goto L_00018189752A;                             /* 000181897448: jne 0x18189752a */
    SET32(c->rbx, flags_logicz(c, R32(c->rbx) | 0xFFFFFFFFu, 4)); /* 00018189744E: or ebx, 0xffffffff */
    wr8((c->rsp + 0x20ull), (uint8_t)(0x0u));                    /* 000181897451: mov byte ptr [rsp + 0x20], 0 */
    SET32(c->r9, R32(c->rbx));                                   /* 000181897456: mov r9d, ebx */
    SET64(c->rdx, (c->rsp + 0x38ull));                           /* 000181897459: lea rdx, [rsp + 0x38] */
    SET64(c->r8, c->r14);                                        /* 00018189745E: mov r8, r14 */
    push64(c, 0x181897466ull); dispatch(c, 0x18186F0D0ull); c->rip = 0x181897466ull; /* 000181897461: call 0x18186f0d0 */
    SET64(c->rdx, rd64((c->rsp + 0x38ull)));                     /* 000181897466: mov rdx, qword ptr [rsp + 0x38] */
    SET64(c->rcx, (c->rsp + 0x40ull));                           /* 00018189746B: lea rcx, [rsp + 0x40] */
    SET64(c->rdx, rd64((c->rdx)));                               /* 000181897470: mov rdx, qword ptr [rdx] */
    push64(c, 0x181897478ull); dispatch(c, 0x181843D50ull); c->rip = 0x181897478ull; /* 000181897473: call 0x181843d50 */
    SET64(c->rdx, rd64((c->rsp + 0x40ull)));                     /* 000181897478: mov rdx, qword ptr [rsp + 0x40] */
    SET32(c->r10, (c->rbx + 0x2ull));                            /* 00018189747D: lea r10d, [rbx + 2] */
    SET64(c->rdx, flags_logicz(c, c->rdx & 0xFFFFFFFFFFFFFFFCull, 8)); /* 000181897481: and rdx, 0xfffffffffffffffc */
    SET64(c->r11, GVA(0x182291798));                             /* 000181897485: lea r11, [rip + 0x9fa30c] */
    SET64(c->rdi, (c->rdx + 0xCull));                            /* 00018189748C: lea rdi, [rdx + 0xc] */
L_000181897490:
    c->rip = 0x181897490ull;
    SET64(c->r9, rd64((c->r11)));                                /* 000181897490: mov r9, qword ptr [r11] */
    SET64(c->rax, c->rdi);                                       /* 000181897493: mov rax, rdi */
    SET64(c->r9, flags_sub(c, c->r9, c->rdi, 8));                /* 000181897496: sub r9, rdi */
    /* nop */                                                    /* 000181897499: nop dword ptr [rax] */
L_0001818974A0:
    c->rip = 0x1818974A0ull;
    SET32(c->r8, (rd8((c->rax))));                               /* 0001818974A0: movzx r8d, byte ptr [rax] */
    SET32(c->rcx, (rd8((c->rax + c->r9*1))));                    /* 0001818974A4: movzx ecx, byte ptr [rax + r9] */
    SET32(c->r8, flags_sub(c, R32(c->r8), R32(c->rcx), 4));      /* 0001818974A9: sub r8d, ecx */
    if (!c->zf) goto L_0001818974B5;                             /* 0001818974AC: jne 0x1818974b5 */
    SET64(c->rax, flags_incs(c, c->rax, 8));                     /* 0001818974AE: inc rax */
    flags_logicz(c, R32(c->rcx) & R32(c->rcx), 4);               /* 0001818974B1: test ecx, ecx */
    if (!c->zf) goto L_0001818974A0;                             /* 0001818974B3: jne 0x1818974a0 */
L_0001818974B5:
    c->rip = 0x1818974B5ull;
    flags_logicz(c, R32(c->r8) & R32(c->r8), 4);                 /* 0001818974B5: test r8d, r8d */
    if (c->zf) goto L_0001818974F7;                              /* 0001818974B8: je 0x1818974f7 */
    SET32(c->r10, flags_incs(c, R32(c->r10), 4));                /* 0001818974BA: inc r10d */
    SET64(c->r11, flags_add(c, c->r11, 0x8ull, 8));              /* 0001818974BD: add r11, 8 */
    flags_sub(c, R32(c->r10), 0xFu, 4);                          /* 0001818974C1: cmp r10d, 0xf */
    if (c->cf) goto L_000181897490;                              /* 0001818974C5: jb 0x181897490 */
    { uint32_t _v = (uint32_t)(R32(c->rbx));                     /* 0001818974C7: lock xadd dword ptr [rdx + 8], ebx */
      uint32_t _old = atomic_xadd32((c->rdx + 0x8ull), _v);      /* 0001818974C7: lock xadd dword ptr [rdx + 8], ebx */
      SET32(c->rbx, _old);                                       /* 0001818974C7: lock xadd dword ptr [rdx + 8], ebx */
      flags_add(c, _old, _v, 4); }                               /* 0001818974C7: lock xadd dword ptr [rdx + 8], ebx */
    flags_sub(c, R32(c->rbx), 0x1u, 4);                          /* 0001818974CC: cmp ebx, 1 */
    if (!c->zf) goto L_0001818974DE;                             /* 0001818974CF: jne 0x1818974de */
    SET64(c->rcx, rd64(GVA(0x182C25828)));                       /* 0001818974D1: mov rcx, qword ptr [rip + 0x138e350] */
    SET64(c->rax, rd64((c->rcx)));                               /* 0001818974D8: mov rax, qword ptr [rcx] */
    { uint64_t _ct = rd64((c->rax + 0x60ull)); push64(c, 0x1818974DEull); dispatch(c, _ct); } c->rip = 0x1818974DEull; /* 0001818974DB: call qword ptr [rax + 0x60] */
L_0001818974DE:
    c->rip = 0x1818974DEull;
    SET64(c->rcx, rd64((c->rsp + 0x38ull)));                     /* 0001818974DE: mov rcx, qword ptr [rsp + 0x38] */
    wr32((c->rcx + 0x10ull), (uint32_t)(flags_add(c, rd32((c->rcx + 0x10ull)), 0xFFFFFFFFu, 4))); /* 0001818974E3: add dword ptr [rcx + 0x10], -1 */
    if (!c->zf) { dispatch(c, 0x181896844ull); return; }         /* 0001818974E7: jne 0x181896844 */
    push64(c, 0x1818974F2ull); dispatch(c, 0x18186C650ull); c->rip = 0x1818974F2ull; /* 0001818974ED: call 0x18186c650 */
    dispatch(c, 0x181896844ull); return;                         /* 0001818974F2: jmp 0x181896844 */
L_0001818974F7:
    c->rip = 0x1818974F7ull;
    SET64(c->rax, rd64((c->rsi)));                               /* 0001818974F7: mov rax, qword ptr [rsi] */
    SET32(c->rdx, R32(c->r10));                                  /* 0001818974FA: mov edx, r10d */
    SET64(c->rcx, c->rsi);                                       /* 0001818974FD: mov rcx, rsi */
    { uint64_t _ct = rd64((c->rax + 0x48ull)); push64(c, 0x181897503ull); dispatch(c, _ct); } c->rip = 0x181897503ull; /* 000181897500: call qword ptr [rax + 0x48] */
    SET64(c->rdx, rd64((c->rsp + 0x40ull)));                     /* 000181897503: mov rdx, qword ptr [rsp + 0x40] */
    SET64(c->rdx, flags_logicz(c, c->rdx & 0xFFFFFFFFFFFFFFFCull, 8)); /* 000181897508: and rdx, 0xfffffffffffffffc */
    { uint32_t _v = (uint32_t)(R32(c->rbx));                     /* 00018189750C: lock xadd dword ptr [rdx + 8], ebx */
      uint32_t _old = atomic_xadd32((c->rdx + 0x8ull), _v);      /* 00018189750C: lock xadd dword ptr [rdx + 8], ebx */
      SET32(c->rbx, _old);                                       /* 00018189750C: lock xadd dword ptr [rdx + 8], ebx */
      flags_add(c, _old, _v, 4); }                               /* 00018189750C: lock xadd dword ptr [rdx + 8], ebx */
    flags_sub(c, R32(c->rbx), 0x1u, 4);                          /* 000181897511: cmp ebx, 1 */
    if (!c->zf) goto L_000181897523;                             /* 000181897514: jne 0x181897523 */
    SET64(c->rcx, rd64(GVA(0x182C25828)));                       /* 000181897516: mov rcx, qword ptr [rip + 0x138e30b] */
    SET64(c->rax, rd64((c->rcx)));                               /* 00018189751D: mov rax, qword ptr [rcx] */
    { uint64_t _ct = rd64((c->rax + 0x60ull)); push64(c, 0x181897523ull); dispatch(c, _ct); } c->rip = 0x181897523ull; /* 000181897520: call qword ptr [rax + 0x60] */
L_000181897523:
    c->rip = 0x181897523ull;
    SET64(c->rcx, rd64((c->rsp + 0x38ull)));                     /* 000181897523: mov rcx, qword ptr [rsp + 0x38] */
    goto L_000181897584;                                         /* 000181897528: jmp 0x181897584 */
L_00018189752A:
    c->rip = 0x18189752Aull;
    SET64(c->rdx, c->r14);                                       /* 00018189752A: mov rdx, r14 */
    push64(c, 0x181897532ull); dispatch(c, 0x18186F580ull); c->rip = 0x181897532ull; /* 00018189752D: call 0x18186f580 */
    SET32(c->rax, sse_cvtt_i32(c->xmm[0].f64[0]));               /* 000181897532: cvttsd2si eax, xmm0 */
    SET32(c->rcx, 0xEu);                                         /* 000181897536: mov ecx, 0xe */
    SET32(c->rdx, 0x1u);                                         /* 00018189753B: mov edx, 1 */
    flags_sub(c, R32(c->rax), R32(c->rcx), 4);                   /* 000181897540: cmp eax, ecx */
    SET32(c->rcx, ((c->sf != c->of)) ? (uint32_t)(R32(c->rax)) : R32(c->rcx)); /* 000181897542: cmovl ecx, eax */
    SET64(c->rax, rd64((c->rsi)));                               /* 000181897545: mov rax, qword ptr [rsi] */
    flags_sub(c, R32(c->rcx), R32(c->rdx), 4);                   /* 000181897548: cmp ecx, edx */
    SET32(c->rdx, ((!c->zf && (c->sf == c->of))) ? (uint32_t)(R32(c->rcx)) : R32(c->rdx)); /* 00018189754A: cmovg edx, ecx */
    SET64(c->rcx, c->rsi);                                       /* 00018189754D: mov rcx, rsi */
    { uint64_t _ct = rd64((c->rax + 0x48ull)); push64(c, 0x181897553ull); dispatch(c, _ct); } c->rip = 0x181897553ull; /* 000181897550: call qword ptr [rax + 0x48] */
    dispatch(c, 0x181896844ull); return;                         /* 000181897553: jmp 0x181896844 */
L_000181897558:
    SET32(c->r9, flags_logicz(c, R32(c->r9) | 0xFFFFFFFFu, 4));  /* 000181897558: or r9d, 0xffffffff */
    wr8((c->rsp + 0x20ull), (uint8_t)(0x0u));                    /* 00018189755C: mov byte ptr [rsp + 0x20], 0 */
    SET64(c->r8, c->r14);                                        /* 000181897561: mov r8, r14 */
    SET64(c->rdx, (c->rsp + 0x30ull));                           /* 000181897564: lea rdx, [rsp + 0x30] */
    SET64(c->rcx, c->rdi);                                       /* 000181897569: mov rcx, rdi */
    push64(c, 0x181897571ull); dispatch(c, 0x18186F0D0ull); c->rip = 0x181897571ull; /* 00018189756C: call 0x18186f0d0 */
    SET64(c->rax, rd64((c->rsi)));                               /* 000181897571: mov rax, qword ptr [rsi] */
    SET64(c->rdx, (c->rsp + 0x30ull));                           /* 000181897574: lea rdx, [rsp + 0x30] */
    SET64(c->rcx, c->rsi);                                       /* 000181897579: mov rcx, rsi */
    { uint64_t _ct = rd64((c->rax + 0x50ull)); push64(c, 0x18189757Full); dispatch(c, _ct); } c->rip = 0x18189757Full; /* 00018189757C: call qword ptr [rax + 0x50] */
    SET64(c->rcx, rd64((c->rsp + 0x30ull)));                     /* 00018189757F: mov rcx, qword ptr [rsp + 0x30] */
L_000181897584:
    c->rip = 0x181897584ull;
    wr32((c->rcx + 0x10ull), (uint32_t)(flags_add(c, rd32((c->rcx + 0x10ull)), 0xFFFFFFFFu, 4))); /* 000181897584: add dword ptr [rcx + 0x10], -1 */
    if (!c->zf) { dispatch(c, 0x181896844ull); return; }         /* 000181897588: jne 0x181896844 */
    push64(c, 0x181897593ull); dispatch(c, 0x18186C650ull); c->rip = 0x181897593ull; /* 00018189758E: call 0x18186c650 */
    dispatch(c, 0x181896844ull); return;                         /* 000181897593: jmp 0x181896844 */
L_000181897598:
    SET64(c->rdx, c->r14);                                       /* 000181897598: mov rdx, r14 */
    SET64(c->rcx, c->rdi);                                       /* 00018189759B: mov rcx, rdi */
    push64(c, 0x1818975A3ull); dispatch(c, 0x18186FAC0ull); c->rip = 0x1818975A3ull; /* 00018189759E: call 0x18186fac0 */
    flags_logicz(c, R8L(c->rax) & R8L(c->rax), 1);               /* 0001818975A3: test al, al */
    if (c->zf) goto L_0001818975B3;                              /* 0001818975A5: je 0x1818975b3 */
    wr32((c->rsi + 0xE8ull), (uint32_t)(flags_logicz(c, rd32((c->rsi + 0xE8ull)) | 0x10u, 4))); /* 0001818975A7: or dword ptr [rsi + 0xe8], 0x10 */
    dispatch(c, 0x181896844ull); return;                         /* 0001818975AE: jmp 0x181896844 */
L_0001818975B3:
    c->rip = 0x1818975B3ull;
    wr32((c->rsi + 0xE8ull), (uint32_t)(flags_logicz(c, rd32((c->rsi + 0xE8ull)) & 0xFFFFFFEFu, 4))); /* 0001818975B3: and dword ptr [rsi + 0xe8], 0xffffffef */
    dispatch(c, 0x181896844ull); return;                         /* 0001818975BA: jmp 0x181896844 */
L_0001818975BF:
    SET64(c->rdx, c->r14);                                       /* 0001818975BF: mov rdx, r14 */
    SET64(c->rcx, c->rdi);                                       /* 0001818975C2: mov rcx, rdi */
    push64(c, 0x1818975CAull); dispatch(c, 0x18186FAC0ull); c->rip = 0x1818975CAull; /* 0001818975C5: call 0x18186fac0 */
    flags_logicz(c, R8L(c->rax) & R8L(c->rax), 1);               /* 0001818975CA: test al, al */
    if (c->zf) goto L_0001818975DD;                              /* 0001818975CC: je 0x1818975dd */
    wr32((c->rsi + 0xE8ull), (uint32_t)(flags_logicz(c, rd32((c->rsi + 0xE8ull)) | 0x2000u, 4))); /* 0001818975CE: or dword ptr [rsi + 0xe8], 0x2000 */
    dispatch(c, 0x181896844ull); return;                         /* 0001818975D8: jmp 0x181896844 */
L_0001818975DD:
    c->rip = 0x1818975DDull;
    wr32((c->rsi + 0xE8ull), (uint32_t)(flags_logicz(c, rd32((c->rsi + 0xE8ull)) & 0xFFFFDFFFu, 4))); /* 0001818975DD: and dword ptr [rsi + 0xe8], 0xffffdfff */
    dispatch(c, 0x181896844ull); return;                         /* 0001818975E7: jmp 0x181896844 */
L_0001818975EC:
    SET64(c->rax, rd64((c->rsi + 0xD0ull)));                     /* 0001818975EC: mov rax, qword ptr [rsi + 0xd0] */
    flags_logicz(c, c->rax & c->rax, 8);                         /* 0001818975F3: test rax, rax */
    if (!c->zf) goto L_000181897618;                             /* 0001818975F6: jne 0x181897618 */
    SET64(c->rcx, c->rsi);                                       /* 0001818975F8: mov rcx, rsi */
    push64(c, 0x181897600ull); dispatch(c, 0x181894A30ull); c->rip = 0x181897600ull; /* 0001818975FB: call 0x181894a30 */
    flags_logicz(c, c->rax & c->rax, 8);                         /* 000181897600: test rax, rax */
    if (!c->zf) goto L_000181897618;                             /* 000181897603: jne 0x181897618 */
    SET64(c->rax, rd64((c->rsi)));                               /* 000181897605: mov rax, qword ptr [rsi] */
    SET64(c->rcx, c->rsi);                                       /* 000181897608: mov rcx, rsi */
    { uint64_t _ct = rd64((c->rax + 0xD8ull)); push64(c, 0x181897611ull); dispatch(c, _ct); } c->rip = 0x181897611ull; /* 00018189760B: call qword ptr [rax + 0xd8] */
    SET64(c->rax, rd64((c->rax + 0xF0ull)));                     /* 000181897611: mov rax, qword ptr [rax + 0xf0] */
L_000181897618:
    c->rip = 0x181897618ull;
    SET64(c->r8, rd64((c->rax + 0x10ull)));                      /* 000181897618: mov r8, qword ptr [rax + 0x10] */
    SET64(c->rdx, GVA(0x181EB4868));                             /* 00018189761C: lea rdx, [rip + 0x61d245] */
    SET64(c->r9, c->rbx);                                        /* 000181897623: mov r9, rbx */
    SET64(c->rcx, c->r14);                                       /* 000181897626: mov rcx, r14 */
    SET64(c->r9, flags_add(c, c->r9, c->r9, 8));                 /* 000181897629: add r9, r9 */
    SET64(c->r8, rd64((c->r8)));                                 /* 00018189762C: mov r8, qword ptr [r8] */
    SET64(c->r9, rd64((c->r15 + c->r9*8 + 0x2291050ull)));       /* 00018189762F: mov r9, qword ptr [r15 + r9*8 + 0x2291050] */
    push64(c, 0x18189763Cull); dispatch(c, 0x181880F90ull); c->rip = 0x18189763Cull; /* 000181897637: call 0x181880f90 */
    dispatch(c, 0x181896844ull); return;                         /* 00018189763C: jmp 0x181896844 */
L_000181897641:
    SET32(c->rax, (rd8((c->rdi))));                              /* 000181897641: movzx eax, byte ptr [rdi] */
    flags_logicz(c, R8L(c->rax) & R8L(c->rax), 1);               /* 000181897644: test al, al */
    if (c->zf) goto L_000181897686;                              /* 000181897646: je 0x181897686 */
    flags_sub(c, R8L(c->rax), 0xAu, 1);                          /* 000181897648: cmp al, 0xa */
    if (c->zf) goto L_000181897686;                              /* 00018189764A: je 0x181897686 */
    SET64(c->rax, rd64((c->rsi)));                               /* 00018189764C: mov rax, qword ptr [rsi] */
    SET64(c->rcx, c->rsi);                                       /* 00018189764F: mov rcx, rsi */
    { uint64_t _ct = rd64((c->rax + 0xE0ull)); push64(c, 0x181897658ull); dispatch(c, _ct); } c->rip = 0x181897658ull; /* 000181897652: call qword ptr [rax + 0xe0] */
    SET64(c->rdx, c->rax);                                       /* 000181897658: mov rdx, rax */
    SET64(c->rcx, c->rdi);                                       /* 00018189765B: mov rcx, rdi */
    push64(c, 0x181897663ull); dispatch(c, 0x18186FAC0ull); c->rip = 0x181897663ull; /* 00018189765E: call 0x18186fac0 */
    flags_logicz(c, R8L(c->rax) & R8L(c->rax), 1);               /* 000181897663: test al, al */
    if (c->zf) goto L_000181897673;                              /* 000181897665: je 0x181897673 */
    wr32((c->rsi + 0xE8ull), (uint32_t)(flags_logicz(c, rd32((c->rsi + 0xE8ull)) | 0x60u, 4))); /* 000181897667: or dword ptr [rsi + 0xe8], 0x60 */
    dispatch(c, 0x181896844ull); return;                         /* 00018189766E: jmp 0x181896844 */
L_000181897673:
    c->rip = 0x181897673ull;
    wr32((c->rsi + 0xE8ull), (uint32_t)(flags_logicz(c, rd32((c->rsi + 0xE8ull)) & 0xFFFFFFDFu, 4))); /* 000181897673: and dword ptr [rsi + 0xe8], 0xffffffdf */
    wr32((c->rsi + 0xE8ull), (uint32_t)(flags_logicz(c, rd32((c->rsi + 0xE8ull)) | 0x40u, 4))); /* 00018189767A: or dword ptr [rsi + 0xe8], 0x40 */
    dispatch(c, 0x181896844ull); return;                         /* 000181897681: jmp 0x181896844 */
L_000181897686:
    c->rip = 0x181897686ull;
    wr32((c->rsi + 0xE8ull), (uint32_t)(flags_logicz(c, rd32((c->rsi + 0xE8ull)) & 0xFFFFFF9Fu, 4))); /* 000181897686: and dword ptr [rsi + 0xe8], 0xffffff9f */
    dispatch(c, 0x181896844ull); return;                         /* 00018189768D: jmp 0x181896844 */
L_000181897692:
    SET64(c->rax, rd64((c->rsi)));                               /* 000181897692: mov rax, qword ptr [rsi] */
    SET64(c->rcx, c->rsi);                                       /* 000181897695: mov rcx, rsi */
    { uint64_t _ct = rd64((c->rax + 0xE0ull)); push64(c, 0x18189769Eull); dispatch(c, _ct); } c->rip = 0x18189769Eull; /* 000181897698: call qword ptr [rax + 0xe0] */
    SET64(c->rdx, c->rax);                                       /* 00018189769E: mov rdx, rax */
    SET64(c->rcx, c->rdi);                                       /* 0001818976A1: mov rcx, rdi */
    push64(c, 0x1818976A9ull); dispatch(c, 0x18186F580ull); c->rip = 0x1818976A9ull; /* 0001818976A4: call 0x18186f580 */
    SET32(c->rax, sse_cvtt_i32(c->xmm[0].f64[0]));               /* 0001818976A9: cvttsd2si eax, xmm0 */
    wr16((c->rsi + 0xECull), (uint16_t)(R16(c->rax)));           /* 0001818976AD: mov word ptr [rsi + 0xec], ax */
    dispatch(c, 0x181896844ull); return;                         /* 0001818976B4: jmp 0x181896844 */
L_0001818976B9:
    SET32(c->rax, (rd8((c->rdi))));                              /* 0001818976B9: movzx eax, byte ptr [rdi] */
    flags_logicz(c, R8L(c->rax) & R8L(c->rax), 1);               /* 0001818976BC: test al, al */
    if (c->zf) goto L_000181897701;                              /* 0001818976BE: je 0x181897701 */
    flags_sub(c, R8L(c->rax), 0xAu, 1);                          /* 0001818976C0: cmp al, 0xa */
    if (c->zf) goto L_000181897701;                              /* 0001818976C2: je 0x181897701 */
    SET64(c->rax, rd64((c->rsi)));                               /* 0001818976C4: mov rax, qword ptr [rsi] */
    SET64(c->rcx, c->rsi);                                       /* 0001818976C7: mov rcx, rsi */
    { uint64_t _ct = rd64((c->rax + 0xE0ull)); push64(c, 0x1818976D0ull); dispatch(c, _ct); } c->rip = 0x1818976D0ull; /* 0001818976CA: call qword ptr [rax + 0xe0] */
    SET64(c->rdx, c->rax);                                       /* 0001818976D0: mov rdx, rax */
    SET64(c->rcx, c->rdi);                                       /* 0001818976D3: mov rcx, rdi */
    push64(c, 0x1818976DBull); dispatch(c, 0x18186FAC0ull); c->rip = 0x1818976DBull; /* 0001818976D6: call 0x18186fac0 */
    flags_logicz(c, R8L(c->rax) & R8L(c->rax), 1);               /* 0001818976DB: test al, al */
    if (c->zf) goto L_0001818976EB;                              /* 0001818976DD: je 0x1818976eb */
    wr32((c->rsi + 0xE8ull), (uint32_t)(flags_logicz(c, rd32((c->rsi + 0xE8ull)) | 0x180u, 4))); /* 0001818976DF: or dword ptr [rsi + 0xe8], 0x180 */
    goto L_00018189770B;                                         /* 0001818976E9: jmp 0x18189770b */
L_0001818976EB:
    c->rip = 0x1818976EBull;
    wr32((c->rsi + 0xE8ull), (uint32_t)(flags_logicz(c, rd32((c->rsi + 0xE8ull)) & 0xFFFFFF7Fu, 4))); /* 0001818976EB: and dword ptr [rsi + 0xe8], 0xffffff7f */
    wr32((c->rsi + 0xE8ull), (uint32_t)(flags_logicz(c, rd32((c->rsi + 0xE8ull)) | 0x100u, 4))); /* 0001818976F5: or dword ptr [rsi + 0xe8], 0x100 */
    goto L_00018189770B;                                         /* 0001818976FF: jmp 0x18189770b */
L_000181897701:
    c->rip = 0x181897701ull;
    wr32((c->rsi + 0xE8ull), (uint32_t)(flags_logicz(c, rd32((c->rsi + 0xE8ull)) & 0xFFFFFE7Fu, 4))); /* 000181897701: and dword ptr [rsi + 0xe8], 0xfffffe7f */
L_00018189770B:
    c->rip = 0x18189770Bull;
    SET64(c->rax, rd64((c->rsi)));                               /* 00018189770B: mov rax, qword ptr [rsi] */
    SET64(c->rcx, c->rsi);                                       /* 00018189770E: mov rcx, rsi */
    { uint64_t _ct = rd64((c->rax + 0xA8ull)); push64(c, 0x181897717ull); dispatch(c, _ct); } c->rip = 0x181897717ull; /* 000181897711: call qword ptr [rax + 0xa8] */
    SET64(c->rax, flags_add(c, c->rax, 0x25E8ull, 8));           /* 000181897717: add rax, 0x25e8 */
    wr32((c->rax), (uint32_t)(flags_logicz(c, rd32((c->rax)) | 0x400u, 4))); /* 00018189771D: or dword ptr [rax], 0x400 */
    dispatch(c, 0x181896844ull); return;                         /* 000181897723: jmp 0x181896844 */
L_000181897728:
    SET32(c->rax, (rd8((c->rdi))));                              /* 000181897728: movzx eax, byte ptr [rdi] */
    flags_logicz(c, R8L(c->rax) & R8L(c->rax), 1);               /* 00018189772B: test al, al */
    if (c->zf) goto L_000181897776;                              /* 00018189772D: je 0x181897776 */
    flags_sub(c, R8L(c->rax), 0xAu, 1);                          /* 00018189772F: cmp al, 0xa */
    if (c->zf) goto L_000181897776;                              /* 000181897731: je 0x181897776 */
    SET64(c->rax, rd64((c->rsi)));                               /* 000181897733: mov rax, qword ptr [rsi] */
    SET64(c->rcx, c->rsi);                                       /* 000181897736: mov rcx, rsi */
    { uint64_t _ct = rd64((c->rax + 0xE0ull)); push64(c, 0x18189773Full); dispatch(c, _ct); } c->rip = 0x18189773Full; /* 000181897739: call qword ptr [rax + 0xe0] */
    SET64(c->rdx, c->rax);                                       /* 00018189773F: mov rdx, rax */
    SET64(c->rcx, c->rdi);                                       /* 000181897742: mov rcx, rdi */
    push64(c, 0x18189774Aull); dispatch(c, 0x18186FAC0ull); c->rip = 0x18189774Aull; /* 000181897745: call 0x18186fac0 */
    flags_logicz(c, R8L(c->rax) & R8L(c->rax), 1);               /* 00018189774A: test al, al */
    if (c->zf) goto L_00018189775D;                              /* 00018189774C: je 0x18189775d */
    wr32((c->rsi + 0xE8ull), (uint32_t)(flags_logicz(c, rd32((c->rsi + 0xE8ull)) | 0x600u, 4))); /* 00018189774E: or dword ptr [rsi + 0xe8], 0x600 */
    dispatch(c, 0x181896844ull); return;                         /* 000181897758: jmp 0x181896844 */
L_00018189775D:
    c->rip = 0x18189775Dull;
    wr32((c->rsi + 0xE8ull), (uint32_t)(flags_logicz(c, rd32((c->rsi + 0xE8ull)) & 0xFFFFFDFFu, 4))); /* 00018189775D: and dword ptr [rsi + 0xe8], 0xfffffdff */
    wr32((c->rsi + 0xE8ull), (uint32_t)(flags_logicz(c, rd32((c->rsi + 0xE8ull)) | 0x400u, 4))); /* 000181897767: or dword ptr [rsi + 0xe8], 0x400 */
    dispatch(c, 0x181896844ull); return;                         /* 000181897771: jmp 0x181896844 */
L_000181897776:
    c->rip = 0x181897776ull;
    wr32((c->rsi + 0xE8ull), (uint32_t)(flags_logicz(c, rd32((c->rsi + 0xE8ull)) & 0xFFFFF9FFu, 4))); /* 000181897776: and dword ptr [rsi + 0xe8], 0xfffff9ff */
    dispatch(c, 0x181896844ull); return;                         /* 000181897780: jmp 0x181896844 */
L_000181897785:
    SET64(c->rdx, c->r14);                                       /* 000181897785: mov rdx, r14 */
    /* extent ends mid-function: fall through */
    dispatch(c, 0x181897788ull); return;
}

static int variant_mask(uint64_t rip, uint32_t expect)
{
    CPU cpu;
    uint64_t frame[160];
    uint64_t rbpbuf[48];
    uint8_t kind;
    uint8_t obj[0x100];
    uint64_t cookie, rsp0, rolled, object;
    memset(&cpu, 0, sizeof cpu);
    memset(frame, 0, sizeof frame);
    memset(rbpbuf, 0, sizeof rbpbuf);
    memset(obj, 0, sizeof obj);
    kind = 0;
    object = (uint64_t)(uintptr_t)obj;
    wr32(object + 0xe8ull, 0xffffffffu);
    cpu.rsp = (uint64_t)(uintptr_t)&frame[8];
    rsp0 = cpu.rsp;
    cpu.rbp = (uint64_t)(uintptr_t)rbpbuf;
    cookie = rd64(GVA(0x182413AC8));
    rolled = (cookie << 16) | (cookie >> 48);
    if (!cookie || (rolled & 0xffffu)) {
        fprintf(stderr, "VARIANT cookie=0x%" PRIx64 " rolled=0x%" PRIx64 "\n", cookie, rolled);
        return -1;
    }
    wr64(cpu.rbp + 0xc0ull, cookie ^ cpu.rsp);
    cpu.rdi = (uint64_t)(uintptr_t)&kind;
    cpu.rsi = object;
    cpu.rip = rip;
    prey_variant_tail(&cpu);
    /* The epilogue pops rsi from the guest frame, so keep the object pointer. */
    if (rd32(object + 0xe8ull) != expect || (cpu.rax & 0xffu) != 1 || cpu.rsp != rsp0 + 0x260ull) {
        fprintf(stderr, "VARIANT rip=0x%" PRIx64 " mem=0x%x rax=0x%" PRIx64 " rsp_delta=0x%" PRIx64 "\n",
                rip, rd32(object + 0xe8ull), cpu.rax, cpu.rsp - rsp0);
        return 0;
    }
    return 1;
}

void prey_variant_tail_self_test(void)
{
    int mask9f = variant_mask(0x181897641ull, 0xffffff9fu);
    int maskf9 = variant_mask(0x181897728ull, 0xfffff9ffu);
    if (mask9f != 1 || maskf9 != 1) {
        fprintf(stderr, "STOP variant tail mask9f=%d maskf9=%d\n", mask9f, maskf9);
        fflush(stderr);
        _Exit(73);
    }
    variant_log = 1;
    fprintf(stderr, "PREY_VARIANT_SELF_TEST mask9f=1 maskf9ff=1 passed\n");
}
