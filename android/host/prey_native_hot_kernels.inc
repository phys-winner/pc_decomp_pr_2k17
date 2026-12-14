/* Reproduced by tests/hot1_codegen.py --write. Audited opcode-for-opcode
 * in both editions; keep guest operation order, NaN handling and stack writes.
 * Local CPU state removes aliasing with job buffers. DSP additionally promotes
 * its private, call-free spill frame. No work is deferred or discarded. */
#define HOT_SPAN_ENTRY HOT_VA(0x180638F50ull, 0x1806542F0ull)
#define HOT_VOXEL_ENTRY HOT_VA(0x180661AB0ull, 0x18067CCE0ull)
#define HOT_DSP_ENTRY HOT_VA(0x181AC1E40ull, 0x181BF10B0ull)
#define HOT_DSP_WRAPPER_ENTRY HOT_VA(0x181AC1500ull, 0x181BF0770ull)
#define HOT_NAV_JOB_ENTRY HOT_VA(0x180661020ull, 0x18067C220ull)
#ifdef PREY_NATIVE_BASE
extern void L_000180638F50(CPU *);
extern void L_000180639850(CPU *);
extern void L_0001806398C0(CPU *);
extern void L_000180639920(CPU *);
extern void L_000180661020(CPU *);
extern void L_000180661AB0(CPU *);
extern void L_000181AC1500(CPU *);
extern void L_000181AC1E40(CPU *);
extern void __real_L_000180638F50(CPU *) __attribute__((weak));
extern void __real_L_000180661020(CPU *) __attribute__((weak));
extern void __real_L_000180661AB0(CPU *) __attribute__((weak));
extern void __real_L_000181AC1500(CPU *) __attribute__((weak));
extern void __real_L_000181AC1E40(CPU *) __attribute__((weak));
static PreyGuestFn hot_raw(uint64_t va) {
    switch (va) {
    case 0x180638F50ull: return __real_L_000180638F50 ? __real_L_000180638F50 : L_000180638F50;
    case 0x180639850ull: return L_000180639850;
    case 0x1806398C0ull: return L_0001806398C0;
    case 0x180639920ull: return L_000180639920;
    case 0x180661020ull: return __real_L_000180661020 ? __real_L_000180661020 : L_000180661020;
    case 0x180661AB0ull: return __real_L_000180661AB0 ? __real_L_000180661AB0 : L_000180661AB0;
    case 0x181AC1500ull: return __real_L_000181AC1500 ? __real_L_000181AC1500 : L_000181AC1500;
    case 0x181AC1E40ull: return __real_L_000181AC1E40 ? __real_L_000181AC1E40 : L_000181AC1E40;
    default: abort();
    }
}
#else
static PreyGuestFn hot_raw(uint64_t va) { return prey_edition()->lookup_original(va); }
#endif
static inline __attribute__((always_inline)) void hot_span(CPU *restrict p) {
    LF_DECL(p);
L_000180638F50:;
    p->rip = HOT_VA(0x180638F50ull, 0x1806542F0ull);
    wr64((p->rsp + 0x10ull), (uint64_t)(p->rbx));                /* 000180638F50: mov qword ptr [rsp + 0x10], rbx */
    wr64((p->rsp + 0x18ull), (uint64_t)(p->rsi));                /* 000180638F55: mov qword ptr [rsp + 0x18], rsi */
    push64(p, p->rbp);                                           /* 000180638F5A: push rbp */
    push64(p, p->rdi);                                           /* 000180638F5B: push rdi */
    push64(p, p->r12);                                           /* 000180638F5C: push r12 */
    push64(p, p->r14);                                           /* 000180638F5E: push r14 */
    push64(p, p->r15);                                           /* 000180638F60: push r15 */
    SET64(p->rbp, p->rsp);                                       /* 000180638F62: mov rbp, rsp */
    SET64(p->rsp, lf_flags_sub(&lf, p->rsp, 0x40ull, 8));             /* 000180638F65: sub rsp, 0x40 */
    SET64(p->rax, rd64((p->rcx)));                               /* 000180638F69: mov rax, qword ptr [rcx] */
    SET32(p->rdi, (p->r9 + 0x1ull));                             /* 000180638F6C: lea edi, [r9 + 1] */
    SET64(p->rbx, rd64((p->rcx + 0x18ull)));                     /* 000180638F70: mov rbx, qword ptr [rcx + 0x18] */
    SET32(p->r11, lf_flags_logicz(&lf, R32(p->r11) ^ R32(p->r11), 4)); /* 000180638F74: xor r11d, r11d */
    { uint64_t _hi, _lo = muls64_128((int64_t)(p->rax), (int64_t)(p->r8), &_hi); /* 000180638F77: imul rax, r8 */
      SET64(p->rax, _lo);                                        /* 000180638F77: imul rax, r8 */
      lf.cf=lf.of=(_hi != (((int64_t)_lo < 0) ? ~(uint64_t)0 : (uint64_t)0)); } /* 000180638F77: imul rax, r8 */
    SET64(p->rsi, p->r9);                                        /* 000180638F7B: mov rsi, r9 */
    SET64(p->r12, p->rcx);                                       /* 000180638F7E: mov r12, rcx */
    SET64(p->rax, lf_flags_add(&lf, p->rax, p->rdx, 8));              /* 000180638F81: add rax, rdx */
    SET32(p->r14, R32(p->r11));                                  /* 000180638F84: mov r14d, r11d */
    SET32(p->r9, 0x1FFu);                                        /* 000180638F87: mov r9d, 0x1ff */
    SET64(p->r15, (p->rax*8));                                   /* 000180638F8D: lea r15, [rax*8] */
    SET64(p->rbx, rd64((p->r15 + p->rbx*1)));                    /* 000180638F95: mov rbx, qword ptr [r15 + rbx] */
    lf_flags_logicz(&lf, p->rbx & p->rbx, 8);                         /* 000180638F99: test rbx, rbx */
    if (!lf.zf) { goto L_000180638FEA; }         /* 000180638F9C: jne 0x180638fea */
    wr64((p->rcx + 0x10ull), (uint64_t)(lf_flags_incs(&lf, rd64((p->rcx + 0x10ull)), 8))); /* 000180638F9E: inc qword ptr [rcx + 0x10] */
    SET32(p->rcx, (R16(p->rdi)));                                /* 000180638FA2: movzx ecx, di */
    SET32(p->rcx, lf_flags_logicz(&lf, R32(p->rcx) & R32(p->r9), 4)); /* 000180638FA5: and ecx, r9d */
    SET32(p->rax, (R16(p->rsi)));                                /* 000180638FA8: movzx eax, si */
    SET32(p->rcx, lf_op_shl(&lf, R32(p->rcx), 0x9u, 4));              /* 000180638FAB: shl ecx, 9 */
    SET32(p->rax, lf_flags_logicz(&lf, R32(p->rax) & R32(p->r9), 4)); /* 000180638FAE: and eax, r9d */
    SET32(p->rcx, lf_flags_logicz(&lf, R32(p->rcx) | R32(p->rax), 4)); /* 000180638FB1: or ecx, eax */
    wr64((p->rbp + (int64_t)(-8)), (uint64_t)(p->r11));          /* 000180638FB3: mov qword ptr [rbp - 8], r11 */
    SET32(p->rax, rd32((p->rbp + (int64_t)(-16))));              /* 000180638FB7: mov eax, dword ptr [rbp - 0x10] */
    SET32(p->rcx, lf_op_shl(&lf, R32(p->rcx), 0x4u, 4));              /* 000180638FBA: shl ecx, 4 */
    SET32(p->rax, lf_flags_logicz(&lf, R32(p->rax) & 0xEu, 4));       /* 000180638FBD: and eax, 0xe */
    SET32(p->rcx, lf_flags_logicz(&lf, R32(p->rcx) | R32(p->rax), 4)); /* 000180638FC0: or ecx, eax */
    SET32(p->rax, (rd8((p->rbp + 0x50ull))));                    /* 000180638FC2: movzx eax, byte ptr [rbp + 0x50] */
    SET32(p->rcx, lf_flags_logicz(&lf, R32(p->rcx) | R32(p->rax), 4)); /* 000180638FC6: or ecx, eax */
    wr32((p->rbp + (int64_t)(-16)), (uint32_t)(R32(p->rcx)));    /* 000180638FC8: mov dword ptr [rbp - 0x10], ecx */
    SET64(p->rcx, (p->r12 + 0x30ull));                           /* 000180638FCB: lea rcx, [r12 + 0x30] */
    push64(p, HOT_VA(0x180638FD5ull, 0x180654375ull)); hot_raw(HOT_VA(0x180639920ull, 0x180654CC0ull))(p); LF_RELOAD(p); /* 000180638FD0: call 0x180639920 */
    p->xmm[0] = rdxm((p->rbp + (int64_t)(-16)));                 /* 000180638FD5: movups xmm0, xmmword ptr [rbp - 0x10] */
    wrxm((p->rax), p->xmm[0]);                                   /* 000180638FD9: movups xmmword ptr [rax], xmm0 */
    SET64(p->rcx, rd64((p->r12 + 0x18ull)));                     /* 000180638FDC: mov rcx, qword ptr [r12 + 0x18] */
    wr64((p->r15 + p->rcx*1), (uint64_t)(p->rax));               /* 000180638FE1: mov qword ptr [r15 + rcx], rax */
    goto L_0001806393F6;                         /* 000180638FE5: jmp 0x1806393f6 */
L_000180638FEA:;
    p->rip = HOT_VA(0x180638FEAull, 0x18065438Aull);
    wr64((p->rsp + 0x70ull), (uint64_t)(p->r13));                /* 000180638FEA: mov qword ptr [rsp + 0x70], r13 */
    /* nop */                                                    /* 000180638FEF: nop  */
L_000180638FF0:
    SET32(p->r8, rd32((p->rbx)));                                /* 000180638FF0: mov r8d, dword ptr [rbx] */
    SET32(p->rcx, R32(p->r8));                                   /* 000180638FF3: mov ecx, r8d */
    SET32(p->rcx, lf_op_shr(&lf, R32(p->rcx), 0x4u, 4));              /* 000180638FF6: shr ecx, 4 */
    SET32(p->rdx, R32(p->r8));                                   /* 000180638FF9: mov edx, r8d */
    SET32(p->rdx, lf_op_shr(&lf, R32(p->rdx), 0xDu, 4));              /* 000180638FFC: shr edx, 0xd */
    SET16(p->rcx, lf_flags_logicz(&lf, R16(p->rcx) & R16(p->r9), 2)); /* 000180638FFF: and cx, r9w */
    SET16(p->rdx, lf_flags_logicz(&lf, R16(p->rdx) & R16(p->r9), 2)); /* 000180639003: and dx, r9w */
    lf_flags_sub(&lf, R16(p->rsi), R16(p->rcx), 2);                   /* 000180639007: cmp si, cx */
    if (lf.cf) goto L_000180639015;                              /* 00018063900A: jb 0x180639015 */
    lf_flags_sub(&lf, R16(p->rdi), R16(p->rdx), 2);                   /* 00018063900C: cmp di, dx */
    if ((lf.cf || lf.zf)) goto L_0001806390C8;                   /* 00018063900F: jbe 0x1806390c8 */
L_000180639015:
    lf_flags_sub(&lf, R16(p->rsi), R16(p->rdx), 2);                   /* 000180639015: cmp si, dx */
    if (!lf.zf) goto L_000180639061;                             /* 000180639018: jne 0x180639061 */
    SET64(p->rax, rd64((p->rbx + 0x8ull)));                      /* 00018063901A: mov rax, qword ptr [rbx + 8] */
    lf_flags_logicz(&lf, p->rax & p->rax, 8);                         /* 00018063901E: test rax, rax */
    if (lf.zf) goto L_000180639032;                              /* 000180639021: je 0x180639032 */
    SET32(p->rcx, rd32((p->rax)));                               /* 000180639023: mov ecx, dword ptr [rax] */
    SET32(p->rcx, lf_op_shr(&lf, R32(p->rcx), 0x4u, 4));              /* 000180639025: shr ecx, 4 */
    SET32(p->rcx, lf_flags_logicz(&lf, R32(p->rcx) & R32(p->r9), 4)); /* 000180639028: and ecx, r9d */
    SET32(p->rax, (R16(p->rsi)));                                /* 00018063902B: movzx eax, si */
    lf_flags_sub(&lf, R32(p->rcx), R32(p->rax), 4);                   /* 00018063902E: cmp ecx, eax */
    if ((lf.cf || lf.zf)) goto L_000180639070;                   /* 000180639030: jbe 0x180639070 */
L_000180639032:
    SET32(p->r14, (rd8((p->rbp + 0x50ull))));                    /* 000180639032: movzx r14d, byte ptr [rbp + 0x50] */
    SET32(p->rax, R32(p->r8));                                   /* 000180639037: mov eax, r8d */
    SET32(p->rax, lf_flags_logicz(&lf, R32(p->rax) & 0x1u, 4));       /* 00018063903A: and eax, 1 */
    SET32(p->rdx, R32(p->r14));                                  /* 00018063903D: mov edx, r14d */
    lf_flags_sub(&lf, R32(p->r14), R32(p->rax), 4);                   /* 000180639040: cmp r14d, eax */
    if (!lf.zf) goto L_00018063929E;                             /* 000180639043: jne 0x18063929e */
    SET32(p->rax, (R16(p->rdi)));                                /* 000180639049: movzx eax, di */
    SET32(p->rax, lf_op_shl(&lf, R32(p->rax), 0xDu, 4));              /* 00018063904C: shl eax, 0xd */
    SET32(p->rax, lf_flags_logicz(&lf, R32(p->rax) ^ R32(p->r8), 4)); /* 00018063904F: xor eax, r8d */
    SET32(p->rax, lf_flags_logicz(&lf, R32(p->rax) & 0x3FE000u, 4));  /* 000180639052: and eax, 0x3fe000 */
    SET32(p->rax, lf_flags_logicz(&lf, R32(p->rax) ^ R32(p->r8), 4)); /* 000180639057: xor eax, r8d */
    wr32((p->rbx), (uint32_t)(R32(p->rax)));                     /* 00018063905A: mov dword ptr [rbx], eax */
    goto L_0001806392E5;                                         /* 00018063905C: jmp 0x1806392e5 */
L_000180639061:
    lf_flags_sub(&lf, R16(p->rdi), R16(p->rcx), 2);                   /* 000180639061: cmp di, cx */
    if (lf.zf) goto L_00018063935F;                              /* 000180639064: je 0x18063935f */
    if (lf.cf) goto L_0001806392FD;                              /* 00018063906A: jb 0x1806392fd */
L_000180639070:
    SET64(p->r14, p->rbx);                                       /* 000180639070: mov r14, rbx */
    SET64(p->rbx, rd64((p->rbx + 0x8ull)));                      /* 000180639073: mov rbx, qword ptr [rbx + 8] */
    lf_flags_logicz(&lf, p->rbx & p->rbx, 8);                         /* 000180639077: test rbx, rbx */
    if (!lf.zf) goto L_000180638FF0;                             /* 00018063907A: jne 0x180638ff0 */
    wr64((p->r12 + 0x10ull), (uint64_t)(lf_flags_incs(&lf, rd64((p->r12 + 0x10ull)), 8))); /* 000180639080: inc qword ptr [r12 + 0x10] */
    SET32(p->rcx, (R16(p->rdi)));                                /* 000180639085: movzx ecx, di */
    SET32(p->rcx, lf_flags_logicz(&lf, R32(p->rcx) & R32(p->r9), 4)); /* 000180639088: and ecx, r9d */
    SET32(p->rax, (R16(p->rsi)));                                /* 00018063908B: movzx eax, si */
    SET32(p->rcx, lf_op_shl(&lf, R32(p->rcx), 0x9u, 4));              /* 00018063908E: shl ecx, 9 */
    SET32(p->rax, lf_flags_logicz(&lf, R32(p->rax) & R32(p->r9), 4)); /* 000180639091: and eax, r9d */
    SET32(p->rcx, lf_flags_logicz(&lf, R32(p->rcx) | R32(p->rax), 4)); /* 000180639094: or ecx, eax */
    wr64((p->rbp + (int64_t)(-8)), (uint64_t)(p->r11));          /* 000180639096: mov qword ptr [rbp - 8], r11 */
    SET32(p->rax, rd32((p->rbp + (int64_t)(-16))));              /* 00018063909A: mov eax, dword ptr [rbp - 0x10] */
    SET32(p->rcx, lf_op_shl(&lf, R32(p->rcx), 0x4u, 4));              /* 00018063909D: shl ecx, 4 */
    SET32(p->rax, lf_flags_logicz(&lf, R32(p->rax) & 0xEu, 4));       /* 0001806390A0: and eax, 0xe */
    SET32(p->rcx, lf_flags_logicz(&lf, R32(p->rcx) | R32(p->rax), 4)); /* 0001806390A3: or ecx, eax */
    SET32(p->rax, (rd8((p->rbp + 0x50ull))));                    /* 0001806390A5: movzx eax, byte ptr [rbp + 0x50] */
    SET32(p->rcx, lf_flags_logicz(&lf, R32(p->rcx) | R32(p->rax), 4)); /* 0001806390A9: or ecx, eax */
    wr32((p->rbp + (int64_t)(-16)), (uint32_t)(R32(p->rcx)));    /* 0001806390AB: mov dword ptr [rbp - 0x10], ecx */
    SET64(p->rcx, (p->r12 + 0x30ull));                           /* 0001806390AE: lea rcx, [r12 + 0x30] */
    push64(p, HOT_VA(0x1806390B8ull, 0x180654458ull)); hot_raw(HOT_VA(0x180639920ull, 0x180654CC0ull))(p); LF_RELOAD(p); /* 0001806390B3: call 0x180639920 */
    p->xmm[0] = rdxm((p->rbp + (int64_t)(-16)));                 /* 0001806390B8: movups xmm0, xmmword ptr [rbp - 0x10] */
    wrxm((p->rax), p->xmm[0]);                                   /* 0001806390BC: movups xmmword ptr [rax], xmm0 */
    wr64((p->r14 + 0x8ull), (uint64_t)(p->rax));                 /* 0001806390BF: mov qword ptr [r14 + 8], rax */
    goto L_0001806393F1;                                         /* 0001806390C3: jmp 0x1806393f1 */
L_0001806390C8:
    SET32(p->r10, (rd8((p->rbp + 0x50ull))));                    /* 0001806390C8: movzx r10d, byte ptr [rbp + 0x50] */
    SET32(p->rax, R32(p->r8));                                   /* 0001806390CD: mov eax, r8d */
    SET32(p->rax, lf_flags_logicz(&lf, R32(p->rax) & 0x1u, 4));       /* 0001806390D0: and eax, 1 */
    SET32(p->r13, R32(p->r10));                                  /* 0001806390D3: mov r13d, r10d */
    lf_flags_sub(&lf, R32(p->r10), R32(p->rax), 4);                   /* 0001806390D6: cmp r10d, eax */
    if (lf.zf) goto L_0001806393F1;                              /* 0001806390D9: je 0x1806393f1 */
    lf_flags_logicz(&lf, R8L(p->r10) & R8L(p->r10), 1);               /* 0001806390DF: test r10b, r10b */
    if (!lf.zf) goto L_0001806393F1;                             /* 0001806390E2: jne 0x1806393f1 */
    lf_flags_sub(&lf, R16(p->rsi), R16(p->rcx), 2);                   /* 0001806390E8: cmp si, cx */
    if (!lf.zf) goto L_000180639188;                             /* 0001806390EB: jne 0x180639188 */
    lf_flags_sub(&lf, R16(p->rdi), R16(p->rdx), 2);                   /* 0001806390F1: cmp di, dx */
    if (!lf.zf) goto L_000180639119;                             /* 0001806390F4: jne 0x180639119 */
    SET32(p->r8, lf_flags_logicz(&lf, R32(p->r8) & 0xFFFFFFFEu, 4));  /* 0001806390F6: and r8d, 0xfffffffe */
    SET32(p->r9, lf_flags_logicz(&lf, R32(p->r9) ^ R32(p->r9), 4));   /* 0001806390FA: xor r9d, r9d */
    wr32((p->rbx), (uint32_t)(R32(p->r8)));                      /* 0001806390FD: mov dword ptr [rbx], r8d */
    SET64(p->rdx, p->rbx);                                       /* 000180639100: mov rdx, rbx */
    SET32(p->r8, (R16(p->rdi)));                                 /* 000180639103: movzx r8d, di */
    SET64(p->rcx, p->r12);                                       /* 000180639107: mov rcx, r12 */
    push64(p, HOT_VA(0x18063910Full, 0x1806544AFull)); hot_raw(HOT_VA(0x180639850ull, 0x180654BF0ull))(p); LF_RELOAD(p); /* 00018063910A: call 0x180639850 */
    wr8((p->rsp + 0x20ull), (uint8_t)(0x0u));                    /* 00018063910F: mov byte ptr [rsp + 0x20], 0 */
    goto L_0001806393DF;                                         /* 000180639114: jmp 0x1806393df */
L_000180639119:
    SET32(p->rdx, (R16(p->rdi)));                                /* 000180639119: movzx edx, di */
    SET32(p->r8, lf_flags_logicz(&lf, R32(p->r8) & 0xFFFFE00Fu, 4));  /* 00018063911C: and r8d, 0xffffe00f */
    SET32(p->rdx, lf_flags_logicz(&lf, R32(p->rdx) & R32(p->r9), 4)); /* 000180639123: and edx, r9d */
    SET32(p->rcx, (R16(p->rsi)));                                /* 000180639126: movzx ecx, si */
    SET32(p->rcx, lf_flags_logicz(&lf, R32(p->rcx) & R32(p->r9), 4)); /* 000180639129: and ecx, r9d */
    wr64((p->rbp + (int64_t)(-8)), (uint64_t)(p->r11));          /* 00018063912C: mov qword ptr [rbp - 8], r11 */
    SET32(p->rax, R32(p->rdx));                                  /* 000180639130: mov eax, edx */
    SET32(p->rdx, lf_op_shl(&lf, R32(p->rdx), 0x9u, 4));              /* 000180639132: shl edx, 9 */
    SET32(p->rcx, lf_flags_logicz(&lf, R32(p->rcx) | R32(p->rdx), 4)); /* 000180639135: or ecx, edx */
    SET32(p->rax, lf_op_shl(&lf, R32(p->rax), 0x4u, 4));              /* 000180639137: shl eax, 4 */
    SET32(p->r8, lf_flags_logicz(&lf, R32(p->r8) | R32(p->rax), 4));  /* 00018063913A: or r8d, eax */
    SET32(p->rcx, lf_op_shl(&lf, R32(p->rcx), 0x4u, 4));              /* 00018063913D: shl ecx, 4 */
    SET32(p->rax, rd32((p->rbp + (int64_t)(-16))));              /* 000180639140: mov eax, dword ptr [rbp - 0x10] */
    SET32(p->rax, lf_flags_logicz(&lf, R32(p->rax) & 0xEu, 4));       /* 000180639143: and eax, 0xe */
    wr32((p->rbx), (uint32_t)(R32(p->r8)));                      /* 000180639146: mov dword ptr [rbx], r8d */
    wr64((p->r12 + 0x10ull), (uint64_t)(lf_flags_incs(&lf, rd64((p->r12 + 0x10ull)), 8))); /* 000180639149: inc qword ptr [r12 + 0x10] */
    SET32(p->rcx, lf_flags_logicz(&lf, R32(p->rcx) | R32(p->rax), 4)); /* 00018063914E: or ecx, eax */
    SET32(p->rcx, lf_flags_logicz(&lf, R32(p->rcx) | R32(p->r13), 4)); /* 000180639150: or ecx, r13d */
    wr32((p->rbp + (int64_t)(-16)), (uint32_t)(R32(p->rcx)));    /* 000180639153: mov dword ptr [rbp - 0x10], ecx */
    SET64(p->rcx, (p->r12 + 0x30ull));                           /* 000180639156: lea rcx, [r12 + 0x30] */
    push64(p, HOT_VA(0x180639160ull, 0x180654500ull)); hot_raw(HOT_VA(0x180639920ull, 0x180654CC0ull))(p); LF_RELOAD(p); /* 00018063915B: call 0x180639920 */
    SET64(p->rcx, p->rax);                                       /* 000180639160: mov rcx, rax */
    p->xmm[0] = rdxm((p->rbp + (int64_t)(-16)));                 /* 000180639163: movups xmm0, xmmword ptr [rbp - 0x10] */
    wrxm((p->rax), p->xmm[0]);                                   /* 000180639167: movups xmmword ptr [rax], xmm0 */
    wr64((p->rax + 0x8ull), (uint64_t)(p->rbx));                 /* 00018063916A: mov qword ptr [rax + 8], rbx */
    lf_flags_logicz(&lf, p->r14 & p->r14, 8);                         /* 00018063916E: test r14, r14 */
    if (lf.zf) goto L_000180639351;                              /* 000180639171: je 0x180639351 */
    wr64((p->r14 + 0x8ull), (uint64_t)(p->rax));                 /* 000180639177: mov qword ptr [r14 + 8], rax */
    SET64(p->rdx, p->rax);                                       /* 00018063917B: mov rdx, rax */
    wr8((p->rsp + 0x20ull), (uint8_t)(0x0u));                    /* 00018063917E: mov byte ptr [rsp + 0x20], 0 */
    goto L_0001806393E2;                                         /* 000180639183: jmp 0x1806393e2 */
L_000180639188:
    SET32(p->r8, lf_flags_logicz(&lf, R32(p->r8) & 0xFFC01FFFu, 4));  /* 000180639188: and r8d, 0xffc01fff */
    wr64((p->rbp + (int64_t)(-8)), (uint64_t)(p->r11));          /* 00018063918F: mov qword ptr [rbp - 8], r11 */
    lf_flags_sub(&lf, R16(p->rdi), R16(p->rdx), 2);                   /* 000180639193: cmp di, dx */
    if (!lf.zf) goto L_0001806391FE;                             /* 000180639196: jne 0x1806391fe */
    SET32(p->rdx, (R16(p->rsi)));                                /* 000180639198: movzx edx, si */
    SET32(p->rdx, lf_flags_logicz(&lf, R32(p->rdx) & R32(p->r9), 4)); /* 00018063919B: and edx, r9d */
    SET32(p->rcx, (R16(p->rdi)));                                /* 00018063919E: movzx ecx, di */
    SET32(p->rcx, lf_flags_logicz(&lf, R32(p->rcx) & R32(p->r9), 4)); /* 0001806391A1: and ecx, r9d */
    SET32(p->rax, R32(p->rdx));                                  /* 0001806391A4: mov eax, edx */
    SET32(p->rcx, lf_op_shl(&lf, R32(p->rcx), 0x9u, 4));              /* 0001806391A6: shl ecx, 9 */
    SET32(p->rcx, lf_flags_logicz(&lf, R32(p->rcx) | R32(p->rdx), 4)); /* 0001806391A9: or ecx, edx */
    SET32(p->rax, lf_op_shl(&lf, R32(p->rax), 0xDu, 4));              /* 0001806391AB: shl eax, 0xd */
    SET32(p->r8, lf_flags_logicz(&lf, R32(p->r8) | R32(p->rax), 4));  /* 0001806391AE: or r8d, eax */
    SET32(p->rcx, lf_op_shl(&lf, R32(p->rcx), 0x4u, 4));              /* 0001806391B1: shl ecx, 4 */
    SET32(p->rax, rd32((p->rbp + (int64_t)(-16))));              /* 0001806391B4: mov eax, dword ptr [rbp - 0x10] */
    SET32(p->rax, lf_flags_logicz(&lf, R32(p->rax) & 0xEu, 4));       /* 0001806391B7: and eax, 0xe */
    wr32((p->rbx), (uint32_t)(R32(p->r8)));                      /* 0001806391BA: mov dword ptr [rbx], r8d */
    wr64((p->r12 + 0x10ull), (uint64_t)(lf_flags_incs(&lf, rd64((p->r12 + 0x10ull)), 8))); /* 0001806391BD: inc qword ptr [r12 + 0x10] */
    SET32(p->rcx, lf_flags_logicz(&lf, R32(p->rcx) | R32(p->rax), 4)); /* 0001806391C2: or ecx, eax */
    SET32(p->rcx, lf_flags_logicz(&lf, R32(p->rcx) | R32(p->r13), 4)); /* 0001806391C4: or ecx, r13d */
    wr32((p->rbp + (int64_t)(-16)), (uint32_t)(R32(p->rcx)));    /* 0001806391C7: mov dword ptr [rbp - 0x10], ecx */
    SET64(p->rcx, (p->r12 + 0x30ull));                           /* 0001806391CA: lea rcx, [r12 + 0x30] */
    push64(p, HOT_VA(0x1806391D4ull, 0x180654574ull)); hot_raw(HOT_VA(0x180639920ull, 0x180654CC0ull))(p); LF_RELOAD(p); /* 0001806391CF: call 0x180639920 */
    p->xmm[0] = rdxm((p->rbp + (int64_t)(-16)));                 /* 0001806391D4: movups xmm0, xmmword ptr [rbp - 0x10] */
    SET32(p->r9, lf_flags_logicz(&lf, R32(p->r9) ^ R32(p->r9), 4));   /* 0001806391D8: xor r9d, r9d */
    SET32(p->r8, (R16(p->rdi)));                                 /* 0001806391DB: movzx r8d, di */
    SET64(p->rdx, p->rax);                                       /* 0001806391DF: mov rdx, rax */
    wrxm((p->rax), p->xmm[0]);                                   /* 0001806391E2: movups xmmword ptr [rax], xmm0 */
    SET64(p->rcx, rd64((p->rbx + 0x8ull)));                      /* 0001806391E5: mov rcx, qword ptr [rbx + 8] */
    wr64((p->rax + 0x8ull), (uint64_t)(p->rcx));                 /* 0001806391E9: mov qword ptr [rax + 8], rcx */
    SET64(p->rcx, p->r12);                                       /* 0001806391ED: mov rcx, r12 */
    wr64((p->rbx + 0x8ull), (uint64_t)(p->rax));                 /* 0001806391F0: mov qword ptr [rbx + 8], rax */
    push64(p, HOT_VA(0x1806391F9ull, 0x180654599ull)); hot_raw(HOT_VA(0x180639850ull, 0x180654BF0ull))(p); LF_RELOAD(p); /* 0001806391F4: call 0x180639850 */
    goto L_0001806393F1;                                         /* 0001806391F9: jmp 0x1806393f1 */
L_0001806391FE:
    SET32(p->rcx, (R16(p->rdx)));                                /* 0001806391FE: movzx ecx, dx */
    SET32(p->rcx, lf_op_shl(&lf, R32(p->rcx), 0x9u, 4));              /* 000180639201: shl ecx, 9 */
    SET32(p->r15, (R16(p->rsi)));                                /* 000180639204: movzx r15d, si */
    SET32(p->r15, lf_flags_logicz(&lf, R32(p->r15) & R32(p->r9), 4)); /* 000180639208: and r15d, r9d */
    SET32(p->r14, (R16(p->rdi)));                                /* 00018063920B: movzx r14d, di */
    SET32(p->rax, R32(p->r15));                                  /* 00018063920F: mov eax, r15d */
    SET32(p->r14, lf_flags_logicz(&lf, R32(p->r14) & R32(p->r9), 4)); /* 000180639212: and r14d, r9d */
    SET32(p->rax, lf_op_shl(&lf, R32(p->rax), 0xDu, 4));              /* 000180639215: shl eax, 0xd */
    SET32(p->rcx, lf_flags_logicz(&lf, R32(p->rcx) | R32(p->r14), 4)); /* 000180639218: or ecx, r14d */
    SET32(p->r8, lf_flags_logicz(&lf, R32(p->r8) | R32(p->rax), 4));  /* 00018063921B: or r8d, eax */
    SET32(p->rcx, lf_op_shl(&lf, R32(p->rcx), 0x4u, 4));              /* 00018063921E: shl ecx, 4 */
    wr32((p->rbx), (uint32_t)(R32(p->r8)));                      /* 000180639221: mov dword ptr [rbx], r8d */
    wr64((p->r12 + 0x10ull), (uint64_t)(lf_flags_incs(&lf, rd64((p->r12 + 0x10ull)), 8))); /* 000180639224: inc qword ptr [r12 + 0x10] */
    SET32(p->rax, (rd8((p->rbx))));                              /* 000180639229: movzx eax, byte ptr [rbx] */
    SET32(p->rax, lf_flags_logicz(&lf, R32(p->rax) & 0x1u, 4));       /* 00018063922C: and eax, 1 */
    SET32(p->rcx, lf_flags_logicz(&lf, R32(p->rcx) | R32(p->rax), 4)); /* 00018063922F: or ecx, eax */
    SET32(p->rax, rd32((p->rbp + (int64_t)(-16))));              /* 000180639231: mov eax, dword ptr [rbp - 0x10] */
    SET32(p->rax, lf_flags_logicz(&lf, R32(p->rax) & 0xEu, 4));       /* 000180639234: and eax, 0xe */
    SET32(p->rcx, lf_flags_logicz(&lf, R32(p->rcx) | R32(p->rax), 4)); /* 000180639237: or ecx, eax */
    wr32((p->rbp + (int64_t)(-16)), (uint32_t)(R32(p->rcx)));    /* 000180639239: mov dword ptr [rbp - 0x10], ecx */
    SET64(p->rcx, (p->r12 + 0x30ull));                           /* 00018063923C: lea rcx, [r12 + 0x30] */
    push64(p, HOT_VA(0x180639246ull, 0x1806545E6ull)); hot_raw(HOT_VA(0x180639920ull, 0x180654CC0ull))(p); LF_RELOAD(p); /* 000180639241: call 0x180639920 */
    p->xmm[0] = rdxm((p->rbp + (int64_t)(-16)));                 /* 000180639246: movups xmm0, xmmword ptr [rbp - 0x10] */
    SET32(p->r14, lf_op_shl(&lf, R32(p->r14), 0x9u, 4));              /* 00018063924A: shl r14d, 9 */
    SET64(p->rsi, p->rax);                                       /* 00018063924E: mov rsi, rax */
    SET32(p->r14, lf_flags_logicz(&lf, R32(p->r14) | R32(p->r15), 4)); /* 000180639251: or r14d, r15d */
    wr64((p->rbp + (int64_t)(-8)), (uint64_t)(0x0ull));          /* 000180639254: mov qword ptr [rbp - 8], 0 */
    wrxm((p->rax), p->xmm[0]);                                   /* 00018063925C: movups xmmword ptr [rax], xmm0 */
    SET64(p->rcx, rd64((p->rbx + 0x8ull)));                      /* 00018063925F: mov rcx, qword ptr [rbx + 8] */
    wr64((p->rax + 0x8ull), (uint64_t)(p->rcx));                 /* 000180639263: mov qword ptr [rax + 8], rcx */
    SET64(p->rcx, (p->r12 + 0x30ull));                           /* 000180639267: lea rcx, [r12 + 0x30] */
    SET32(p->rax, rd32((p->rbp + (int64_t)(-16))));              /* 00018063926C: mov eax, dword ptr [rbp - 0x10] */
    wr64((p->r12 + 0x10ull), (uint64_t)(lf_flags_incs(&lf, rd64((p->r12 + 0x10ull)), 8))); /* 00018063926F: inc qword ptr [r12 + 0x10] */
    SET32(p->rax, lf_flags_logicz(&lf, R32(p->rax) & 0xEu, 4));       /* 000180639274: and eax, 0xe */
    SET32(p->r14, lf_op_shl(&lf, R32(p->r14), 0x4u, 4));              /* 000180639277: shl r14d, 4 */
    SET32(p->r14, lf_flags_logicz(&lf, R32(p->r14) | R32(p->rax), 4)); /* 00018063927B: or r14d, eax */
    SET32(p->r14, lf_flags_logicz(&lf, R32(p->r14) | R32(p->r13), 4)); /* 00018063927E: or r14d, r13d */
    wr32((p->rbp + (int64_t)(-16)), (uint32_t)(R32(p->r14)));    /* 000180639281: mov dword ptr [rbp - 0x10], r14d */
    push64(p, HOT_VA(0x18063928Aull, 0x18065462Aull)); hot_raw(HOT_VA(0x180639920ull, 0x180654CC0ull))(p); LF_RELOAD(p); /* 000180639285: call 0x180639920 */
    p->xmm[0] = rdxm((p->rbp + (int64_t)(-16)));                 /* 00018063928A: movups xmm0, xmmword ptr [rbp - 0x10] */
    wrxm((p->rax), p->xmm[0]);                                   /* 00018063928E: movups xmmword ptr [rax], xmm0 */
    wr64((p->rax + 0x8ull), (uint64_t)(p->rsi));                 /* 000180639291: mov qword ptr [rax + 8], rsi */
    wr64((p->rbx + 0x8ull), (uint64_t)(p->rax));                 /* 000180639295: mov qword ptr [rbx + 8], rax */
    goto L_0001806393F1;                                         /* 000180639299: jmp 0x1806393f1 */
L_00018063929E:
    wr64((p->r12 + 0x10ull), (uint64_t)(lf_flags_incs(&lf, rd64((p->r12 + 0x10ull)), 8))); /* 00018063929E: inc qword ptr [r12 + 0x10] */
    SET32(p->rcx, (R16(p->rdi)));                                /* 0001806392A3: movzx ecx, di */
    SET32(p->rcx, lf_flags_logicz(&lf, R32(p->rcx) & R32(p->r9), 4)); /* 0001806392A6: and ecx, r9d */
    SET32(p->rax, (R16(p->rsi)));                                /* 0001806392A9: movzx eax, si */
    SET32(p->rcx, lf_op_shl(&lf, R32(p->rcx), 0x9u, 4));              /* 0001806392AC: shl ecx, 9 */
    SET32(p->rax, lf_flags_logicz(&lf, R32(p->rax) & R32(p->r9), 4)); /* 0001806392AF: and eax, r9d */
    SET32(p->rcx, lf_flags_logicz(&lf, R32(p->rcx) | R32(p->rax), 4)); /* 0001806392B2: or ecx, eax */
    wr64((p->rbp + (int64_t)(-8)), (uint64_t)(p->r11));          /* 0001806392B4: mov qword ptr [rbp - 8], r11 */
    SET32(p->rax, rd32((p->rbp + (int64_t)(-16))));              /* 0001806392B8: mov eax, dword ptr [rbp - 0x10] */
    SET32(p->rcx, lf_op_shl(&lf, R32(p->rcx), 0x4u, 4));              /* 0001806392BB: shl ecx, 4 */
    SET32(p->rax, lf_flags_logicz(&lf, R32(p->rax) & 0xEu, 4));       /* 0001806392BE: and eax, 0xe */
    SET32(p->rcx, lf_flags_logicz(&lf, R32(p->rcx) | R32(p->rax), 4)); /* 0001806392C1: or ecx, eax */
    SET32(p->rcx, lf_flags_logicz(&lf, R32(p->rcx) | R32(p->rdx), 4)); /* 0001806392C3: or ecx, edx */
    wr32((p->rbp + (int64_t)(-16)), (uint32_t)(R32(p->rcx)));    /* 0001806392C5: mov dword ptr [rbp - 0x10], ecx */
    SET64(p->rcx, (p->r12 + 0x30ull));                           /* 0001806392C8: lea rcx, [r12 + 0x30] */
    push64(p, HOT_VA(0x1806392D2ull, 0x180654672ull)); hot_raw(HOT_VA(0x180639920ull, 0x180654CC0ull))(p); LF_RELOAD(p); /* 0001806392CD: call 0x180639920 */
    p->xmm[0] = rdxm((p->rbp + (int64_t)(-16)));                 /* 0001806392D2: movups xmm0, xmmword ptr [rbp - 0x10] */
    wrxm((p->rax), p->xmm[0]);                                   /* 0001806392D6: movups xmmword ptr [rax], xmm0 */
    SET64(p->rcx, rd64((p->rbx + 0x8ull)));                      /* 0001806392D9: mov rcx, qword ptr [rbx + 8] */
    wr64((p->rax + 0x8ull), (uint64_t)(p->rcx));                 /* 0001806392DD: mov qword ptr [rax + 8], rcx */
    wr64((p->rbx + 0x8ull), (uint64_t)(p->rax));                 /* 0001806392E1: mov qword ptr [rbx + 8], rax */
L_0001806392E5:
    SET32(p->r9, (R8L(p->r14)));                                 /* 0001806392E5: movzx r9d, r14b */
    SET32(p->r8, (R16(p->rdi)));                                 /* 0001806392E9: movzx r8d, di */
    SET64(p->rdx, p->rbx);                                       /* 0001806392ED: mov rdx, rbx */
    SET64(p->rcx, p->r12);                                       /* 0001806392F0: mov rcx, r12 */
    push64(p, HOT_VA(0x1806392F8ull, 0x180654698ull)); hot_raw(HOT_VA(0x180639850ull, 0x180654BF0ull))(p); LF_RELOAD(p); /* 0001806392F3: call 0x180639850 */
    goto L_0001806393F1;                                         /* 0001806392F8: jmp 0x1806393f1 */
L_0001806392FD:
    wr64((p->r12 + 0x10ull), (uint64_t)(lf_flags_incs(&lf, rd64((p->r12 + 0x10ull)), 8))); /* 0001806392FD: inc qword ptr [r12 + 0x10] */
    SET32(p->rcx, (R16(p->rdi)));                                /* 000180639302: movzx ecx, di */
    SET32(p->rcx, lf_flags_logicz(&lf, R32(p->rcx) & R32(p->r9), 4)); /* 000180639305: and ecx, r9d */
    SET32(p->rax, (R16(p->rsi)));                                /* 000180639308: movzx eax, si */
    SET32(p->rcx, lf_op_shl(&lf, R32(p->rcx), 0x9u, 4));              /* 00018063930B: shl ecx, 9 */
    SET32(p->rax, lf_flags_logicz(&lf, R32(p->rax) & R32(p->r9), 4)); /* 00018063930E: and eax, r9d */
    SET32(p->rcx, lf_flags_logicz(&lf, R32(p->rcx) | R32(p->rax), 4)); /* 000180639311: or ecx, eax */
    wr64((p->rbp + (int64_t)(-8)), (uint64_t)(p->r11));          /* 000180639313: mov qword ptr [rbp - 8], r11 */
    SET32(p->rax, rd32((p->rbp + (int64_t)(-16))));              /* 000180639317: mov eax, dword ptr [rbp - 0x10] */
    SET32(p->rcx, lf_op_shl(&lf, R32(p->rcx), 0x4u, 4));              /* 00018063931A: shl ecx, 4 */
    SET32(p->rax, lf_flags_logicz(&lf, R32(p->rax) & 0xEu, 4));       /* 00018063931D: and eax, 0xe */
    SET32(p->rcx, lf_flags_logicz(&lf, R32(p->rcx) | R32(p->rax), 4)); /* 000180639320: or ecx, eax */
    SET32(p->rax, (rd8((p->rbp + 0x50ull))));                    /* 000180639322: movzx eax, byte ptr [rbp + 0x50] */
    SET32(p->rcx, lf_flags_logicz(&lf, R32(p->rcx) | R32(p->rax), 4)); /* 000180639326: or ecx, eax */
    wr32((p->rbp + (int64_t)(-16)), (uint32_t)(R32(p->rcx)));    /* 000180639328: mov dword ptr [rbp - 0x10], ecx */
    SET64(p->rcx, (p->r12 + 0x30ull));                           /* 00018063932B: lea rcx, [r12 + 0x30] */
    push64(p, HOT_VA(0x180639335ull, 0x1806546D5ull)); hot_raw(HOT_VA(0x180639920ull, 0x180654CC0ull))(p); LF_RELOAD(p); /* 000180639330: call 0x180639920 */
    SET64(p->rcx, p->rax);                                       /* 000180639335: mov rcx, rax */
    p->xmm[0] = rdxm((p->rbp + (int64_t)(-16)));                 /* 000180639338: movups xmm0, xmmword ptr [rbp - 0x10] */
    wrxm((p->rax), p->xmm[0]);                                   /* 00018063933C: movups xmmword ptr [rax], xmm0 */
    wr64((p->rax + 0x8ull), (uint64_t)(p->rbx));                 /* 00018063933F: mov qword ptr [rax + 8], rbx */
    lf_flags_logicz(&lf, p->r14 & p->r14, 8);                         /* 000180639343: test r14, r14 */
    if (lf.zf) goto L_000180639351;                              /* 000180639346: je 0x180639351 */
    wr64((p->r14 + 0x8ull), (uint64_t)(p->rax));                 /* 000180639348: mov qword ptr [r14 + 8], rax */
    goto L_0001806393F1;                                         /* 00018063934C: jmp 0x1806393f1 */
L_000180639351:
    SET64(p->rax, rd64((p->r12 + 0x18ull)));                     /* 000180639351: mov rax, qword ptr [r12 + 0x18] */
    wr64((p->r15 + p->rax*1), (uint64_t)(p->rcx));               /* 000180639356: mov qword ptr [r15 + rax], rcx */
    goto L_0001806393F1;                                         /* 00018063935A: jmp 0x1806393f1 */
L_00018063935F:
    SET32(p->r13, (rd8((p->rbp + 0x50ull))));                    /* 00018063935F: movzx r13d, byte ptr [rbp + 0x50] */
    SET32(p->rax, R32(p->r8));                                   /* 000180639364: mov eax, r8d */
    SET32(p->rax, lf_flags_logicz(&lf, R32(p->rax) & 0x1u, 4));       /* 000180639367: and eax, 1 */
    SET32(p->rdx, R32(p->r13));                                  /* 00018063936A: mov edx, r13d */
    lf_flags_sub(&lf, R32(p->r13), R32(p->rax), 4);                   /* 00018063936D: cmp r13d, eax */
    SET32(p->rax, (R16(p->rsi)));                                /* 000180639370: movzx eax, si */
    if (!lf.zf) goto L_000180639387;                             /* 000180639373: jne 0x180639387 */
    SET32(p->rax, lf_op_shl(&lf, R32(p->rax), 0x4u, 4));              /* 000180639375: shl eax, 4 */
    SET32(p->rax, lf_flags_logicz(&lf, R32(p->rax) ^ R32(p->r8), 4)); /* 000180639378: xor eax, r8d */
    SET32(p->rax, lf_flags_logicz(&lf, R32(p->rax) & 0x1FF0u, 4));    /* 00018063937B: and eax, 0x1ff0 */
    SET32(p->rax, lf_flags_logicz(&lf, R32(p->rax) ^ R32(p->r8), 4)); /* 000180639380: xor eax, r8d */
    wr32((p->rbx), (uint32_t)(R32(p->rax)));                     /* 000180639383: mov dword ptr [rbx], eax */
    goto L_0001806393DA;                                         /* 000180639385: jmp 0x1806393da */
L_000180639387:
    wr64((p->r12 + 0x10ull), (uint64_t)(lf_flags_incs(&lf, rd64((p->r12 + 0x10ull)), 8))); /* 000180639387: inc qword ptr [r12 + 0x10] */
    SET32(p->rax, lf_flags_logicz(&lf, R32(p->rax) & R32(p->r9), 4)); /* 00018063938C: and eax, r9d */
    SET32(p->rcx, (R16(p->rdi)));                                /* 00018063938F: movzx ecx, di */
    SET32(p->rcx, lf_flags_logicz(&lf, R32(p->rcx) & R32(p->r9), 4)); /* 000180639392: and ecx, r9d */
    wr64((p->rbp + (int64_t)(-8)), (uint64_t)(p->r11));          /* 000180639395: mov qword ptr [rbp - 8], r11 */
    SET32(p->rcx, lf_op_shl(&lf, R32(p->rcx), 0x9u, 4));              /* 000180639399: shl ecx, 9 */
    SET32(p->rcx, lf_flags_logicz(&lf, R32(p->rcx) | R32(p->rax), 4)); /* 00018063939C: or ecx, eax */
    SET32(p->rax, rd32((p->rbp + (int64_t)(-16))));              /* 00018063939E: mov eax, dword ptr [rbp - 0x10] */
    SET32(p->rcx, lf_op_shl(&lf, R32(p->rcx), 0x4u, 4));              /* 0001806393A1: shl ecx, 4 */
    SET32(p->rax, lf_flags_logicz(&lf, R32(p->rax) & 0xEu, 4));       /* 0001806393A4: and eax, 0xe */
    SET32(p->rcx, lf_flags_logicz(&lf, R32(p->rcx) | R32(p->rax), 4)); /* 0001806393A7: or ecx, eax */
    SET32(p->rcx, lf_flags_logicz(&lf, R32(p->rcx) | R32(p->rdx), 4)); /* 0001806393A9: or ecx, edx */
    wr32((p->rbp + (int64_t)(-16)), (uint32_t)(R32(p->rcx)));    /* 0001806393AB: mov dword ptr [rbp - 0x10], ecx */
    SET64(p->rcx, (p->r12 + 0x30ull));                           /* 0001806393AE: lea rcx, [r12 + 0x30] */
    push64(p, HOT_VA(0x1806393B8ull, 0x180654758ull)); hot_raw(HOT_VA(0x180639920ull, 0x180654CC0ull))(p); LF_RELOAD(p); /* 0001806393B3: call 0x180639920 */
    SET64(p->rcx, p->rax);                                       /* 0001806393B8: mov rcx, rax */
    p->xmm[0] = rdxm((p->rbp + (int64_t)(-16)));                 /* 0001806393BB: movups xmm0, xmmword ptr [rbp - 0x10] */
    wrxm((p->rax), p->xmm[0]);                                   /* 0001806393BF: movups xmmword ptr [rax], xmm0 */
    wr64((p->rax + 0x8ull), (uint64_t)(p->rbx));                 /* 0001806393C2: mov qword ptr [rax + 8], rbx */
    lf_flags_logicz(&lf, p->r14 & p->r14, 8);                         /* 0001806393C6: test r14, r14 */
    if (lf.zf) goto L_0001806393D1;                              /* 0001806393C9: je 0x1806393d1 */
    wr64((p->r14 + 0x8ull), (uint64_t)(p->rax));                 /* 0001806393CB: mov qword ptr [r14 + 8], rax */
    goto L_0001806393DA;                                         /* 0001806393CF: jmp 0x1806393da */
L_0001806393D1:
    SET64(p->rax, rd64((p->r12 + 0x18ull)));                     /* 0001806393D1: mov rax, qword ptr [r12 + 0x18] */
    wr64((p->r15 + p->rax*1), (uint64_t)(p->rcx));               /* 0001806393D6: mov qword ptr [r15 + rax], rcx */
L_0001806393DA:
    wr8((p->rsp + 0x20ull), (uint8_t)(R8L(p->r13)));             /* 0001806393DA: mov byte ptr [rsp + 0x20], r13b */
L_0001806393DF:
    SET64(p->rdx, p->rbx);                                       /* 0001806393DF: mov rdx, rbx */
L_0001806393E2:
    SET32(p->r9, (R16(p->rsi)));                                 /* 0001806393E2: movzx r9d, si */
    SET64(p->r8, p->r14);                                        /* 0001806393E6: mov r8, r14 */
    SET64(p->rcx, p->r12);                                       /* 0001806393E9: mov rcx, r12 */
    push64(p, HOT_VA(0x1806393F1ull, 0x180654791ull)); hot_raw(HOT_VA(0x1806398C0ull, 0x180654C60ull))(p); LF_RELOAD(p); /* 0001806393EC: call 0x1806398c0 */
L_0001806393F1:
    SET64(p->r13, rd64((p->rsp + 0x70ull)));                     /* 0001806393F1: mov r13, qword ptr [rsp + 0x70] */
    /* extent ends mid-function: fall through */
    goto L_0001806393F6;
L_0001806393F6:;
    p->rip = HOT_VA(0x1806393F6ull, 0x180654796ull);
    SET64(p->rbx, rd64((p->rsp + 0x78ull)));                     /* 0001806393F6: mov rbx, qword ptr [rsp + 0x78] */
    SET64(p->rsi, rd64((p->rsp + 0x80ull)));                     /* 0001806393FB: mov rsi, qword ptr [rsp + 0x80] */
    SET64(p->rsp, lf_flags_add(&lf, p->rsp, 0x40ull, 8));             /* 000180639403: add rsp, 0x40 */
    SET64(p->r15, pop64(p));                                     /* 000180639407: pop r15 */
    SET64(p->r14, pop64(p));                                     /* 000180639409: pop r14 */
    SET64(p->r12, pop64(p));                                     /* 00018063940B: pop r12 */
    SET64(p->rdi, pop64(p));                                     /* 00018063940D: pop rdi */
    SET64(p->rbp, pop64(p));                                     /* 00018063940E: pop rbp */
    p->rsp += 8; goto hot_done;                                         /* 00018063940F: ret  */
hot_done:
    return;
}

static void hot_voxel(CPU *guest) {
    CPU state = *guest;
    CPU *restrict p = &state;
    LF_DECL(p);
L_000180661AB0:;
    p->rip = HOT_VA(0x180661AB0ull, 0x18067CCE0ull);
    SET64(p->rax, p->rsp);                                       /* 000180661AB0: mov rax, rsp */
    push64(p, p->rbp);                                           /* 000180661AB3: push rbp */
    SET64(p->rbp, (p->rax + (int64_t)(-232)));                   /* 000180661AB4: lea rbp, [rax - 0xe8] */
    SET64(p->rsp, lf_flags_sub(&lf, p->rsp, 0x1E0ull, 8));            /* 000180661ABB: sub rsp, 0x1e0 */
    sse_load_ss(&p->xmm[2], rdss((p->r8)));                      /* 000180661AC2: movss xmm2, dword ptr [r8] */
    SET64(p->r10, p->rdx);                                       /* 000180661AC7: mov r10, rdx */
    sse_load_ss(&p->xmm[3], rdss((p->r8 + 0x4ull)));             /* 000180661ACA: movss xmm3, dword ptr [r8 + 4] */
    sse_load_ss(&p->xmm[4], rdss((p->r8 + 0x8ull)));             /* 000180661AD0: movss xmm4, dword ptr [r8 + 8] */
    sse_load_ss(&p->xmm[0], rdss((p->rdx + 0x8ull)));            /* 000180661AD6: movss xmm0, dword ptr [rdx + 8] */
    p->xmm[1] = p->xmm[4];                                       /* 000180661ADB: movaps xmm1, xmm4 */
    sse_load_ss(&p->xmm[5], rdss((p->r9)));                      /* 000180661ADE: movss xmm5, dword ptr [r9] */
    p->xmm[1].f32[0] = sse_maxf(p->xmm[1].f32[0], p->xmm[0].f32[0]); /* 000180661AE3: maxss xmm1, xmm0 */
    wrxm((p->rax + (int64_t)(-88)), p->xmm[6]);                  /* 000180661AE7: movaps xmmword ptr [rax - 0x58], xmm6 */
    sse_load_ss(&p->xmm[6], rdss((p->r9 + 0x4ull)));             /* 000180661AEB: movss xmm6, dword ptr [r9 + 4] */
    wrxm((p->rax + (int64_t)(-104)), p->xmm[7]);                 /* 000180661AF1: movaps xmmword ptr [rax - 0x68], xmm7 */
    sse_load_ss(&p->xmm[7], rdss((p->r9 + 0x8ull)));             /* 000180661AF5: movss xmm7, dword ptr [r9 + 8] */
    wrxm((p->rax + (int64_t)(-120)), p->xmm[8]);                 /* 000180661AFB: movaps xmmword ptr [rax - 0x78], xmm8 */
    p->xmm[1].f32[0] = sse_maxf(p->xmm[1].f32[0], p->xmm[7].f32[0]); /* 000180661B00: maxss xmm1, xmm7 */
    wrxm((p->rax + (int64_t)(-136)), p->xmm[9]);                 /* 000180661B04: movaps xmmword ptr [rax - 0x88], xmm9 */
    p->xmm[8] = p->xmm[4];                                       /* 000180661B0C: movaps xmm8, xmm4 */
    wrxm((p->rax + (int64_t)(-152)), p->xmm[10]);                /* 000180661B10: movaps xmmword ptr [rax - 0x98], xmm10 */
    p->xmm[8].f32[0] = sse_minf(p->xmm[8].f32[0], p->xmm[0].f32[0]); /* 000180661B18: minss xmm8, xmm0 */
    wrxm((p->rax + (int64_t)(-168)), p->xmm[11]);                /* 000180661B1D: movaps xmmword ptr [rax - 0xa8], xmm11 */
    p->xmm[10] = p->xmm[2];                                      /* 000180661B25: movaps xmm10, xmm2 */
    wrxm((p->rax + (int64_t)(-184)), p->xmm[12]);                /* 000180661B29: movaps xmmword ptr [rax - 0xb8], xmm12 */
    p->xmm[11] = p->xmm[3];                                      /* 000180661B31: movaps xmm11, xmm3 */
    sse_load_ss(&p->xmm[12], rdss((p->rdx)));                    /* 000180661B35: movss xmm12, dword ptr [rdx] */
    wrxm((p->rax + (int64_t)(-200)), p->xmm[13]);                /* 000180661B3A: movaps xmmword ptr [rax - 0xc8], xmm13 */
    wrxm((p->rax + (int64_t)(-232)), p->xmm[15]);                /* 000180661B42: movaps xmmword ptr [rax - 0xe8], xmm15 */
    p->xmm[10].f32[0] = sse_minf(p->xmm[10].f32[0], p->xmm[12].f32[0]); /* 000180661B4A: minss xmm10, xmm12 */
    sse_load_ss(&p->xmm[15], rdss((p->rdx + 0x4ull)));           /* 000180661B4F: movss xmm15, dword ptr [rdx + 4] */
    p->xmm[8].f32[0] = sse_minf(p->xmm[8].f32[0], p->xmm[7].f32[0]); /* 000180661B55: minss xmm8, xmm7 */
    p->xmm[9] = p->xmm[12];                                      /* 000180661B5A: movaps xmm9, xmm12 */
    wrss((p->rbp + (int64_t)(-124)), p->xmm[1].f32[0]);          /* 000180661B5E: movss dword ptr [rbp - 0x7c], xmm1 */
    p->xmm[13] = p->xmm[3];                                      /* 000180661B63: movaps xmm13, xmm3 */
    p->xmm[9].f32[0] = sse_maxf(p->xmm[9].f32[0], p->xmm[2].f32[0]); /* 000180661B67: maxss xmm9, xmm2 */
    p->xmm[13].f32[0] = sse_minf(p->xmm[13].f32[0], p->xmm[15].f32[0]); /* 000180661B6C: minss xmm13, xmm15 */
    p->xmm[10].f32[0] = sse_minf(p->xmm[10].f32[0], p->xmm[5].f32[0]); /* 000180661B71: minss xmm10, xmm5 */
    p->xmm[11].f32[0] = sse_maxf(p->xmm[11].f32[0], p->xmm[15].f32[0]); /* 000180661B76: maxss xmm11, xmm15 */
    wrss((p->rbp + 0x100ull), p->xmm[8].f32[0]);                 /* 000180661B7B: movss dword ptr [rbp + 0x100], xmm8 */
    p->xmm[9].f32[0] = sse_maxf(p->xmm[9].f32[0], p->xmm[5].f32[0]); /* 000180661B84: maxss xmm9, xmm5 */
    p->xmm[13].f32[0] = sse_minf(p->xmm[13].f32[0], p->xmm[6].f32[0]); /* 000180661B89: minss xmm13, xmm6 */
    lf_sse_compare(&lf, p->xmm[10].f32[0], rdss((p->rcx + 0xCull)));  /* 000180661B8E: comiss xmm10, dword ptr [rcx + 0xc] */
    p->xmm[11].f32[0] = sse_maxf(p->xmm[11].f32[0], p->xmm[6].f32[0]); /* 000180661B93: maxss xmm11, xmm6 */
    wrss((p->rsp + 0x5Cull), p->xmm[10].f32[0]);                 /* 000180661B98: movss dword ptr [rsp + 0x5c], xmm10 */
    wrss((p->rsp + 0x78ull), p->xmm[13].f32[0]);                 /* 000180661B9F: movss dword ptr [rsp + 0x78], xmm13 */
    wrss((p->rbp + (int64_t)(-128)), p->xmm[9].f32[0]);          /* 000180661BA6: movss dword ptr [rbp - 0x80], xmm9 */
    wrss((p->rbp + (int64_t)(-84)), p->xmm[11].f32[0]);          /* 000180661BAC: movss dword ptr [rbp - 0x54], xmm11 */
    if (!lf.cf) { goto L_00018066283D; }         /* 000180661BB2: jae 0x18066283d */
    lf_sse_compare(&lf, p->xmm[13].f32[0], rdss((p->rcx + 0x10ull))); /* 000180661BB8: comiss xmm13, dword ptr [rcx + 0x10] */
    if (!lf.cf) { goto L_00018066283D; }         /* 000180661BBD: jae 0x18066283d */
    lf_sse_compare(&lf, p->xmm[8].f32[0], rdss((p->rcx + 0x14ull)));  /* 000180661BC3: comiss xmm8, dword ptr [rcx + 0x14] */
    if (!lf.cf) { goto L_00018066283D; }         /* 000180661BC8: jae 0x18066283d */
    sse_load_ss(&p->xmm[8], rdss((p->rcx)));                     /* 000180661BCE: movss xmm8, dword ptr [rcx] */
    lf_sse_compare(&lf, p->xmm[9].f32[0], p->xmm[8].f32[0]);          /* 000180661BD3: comiss xmm9, xmm8 */
    wrss((p->rbp + (int64_t)(-68)), p->xmm[8].f32[0]);           /* 000180661BD7: movss dword ptr [rbp - 0x44], xmm8 */
    if ((lf.cf || lf.zf)) { goto L_00018066283D; } /* 000180661BDD: jbe 0x18066283d */
    sse_load_ss(&p->xmm[8], rdss((p->rcx + 0x4ull)));            /* 000180661BE3: movss xmm8, dword ptr [rcx + 4] */
    lf_sse_compare(&lf, p->xmm[11].f32[0], p->xmm[8].f32[0]);         /* 000180661BE9: comiss xmm11, xmm8 */
    wrss((p->rsp + 0x7Cull), p->xmm[8].f32[0]);                  /* 000180661BED: movss dword ptr [rsp + 0x7c], xmm8 */
    if ((lf.cf || lf.zf)) { goto L_00018066283D; } /* 000180661BF4: jbe 0x18066283d */
    sse_load_ss(&p->xmm[8], rdss((p->rcx + 0x8ull)));            /* 000180661BFA: movss xmm8, dword ptr [rcx + 8] */
    lf_sse_compare(&lf, p->xmm[1].f32[0], p->xmm[8].f32[0]);          /* 000180661C00: comiss xmm1, xmm8 */
    wrss((p->rsp + 0x6Cull), p->xmm[8].f32[0]);                  /* 000180661C04: movss dword ptr [rsp + 0x6c], xmm8 */
    if ((lf.cf || lf.zf)) { goto L_00018066283D; } /* 000180661C0B: jbe 0x18066283d */
    sse_load_ss(&p->xmm[8], rdss((p->rcx + 0x28ull)));           /* 000180661C11: movss xmm8, dword ptr [rcx + 0x28] */
    p->xmm[13] = p->xmm[3];                                      /* 000180661C17: movaps xmm13, xmm3 */
    sse_load_ss(&p->xmm[11], rdss((p->rcx + 0x20ull)));          /* 000180661C1B: movss xmm11, dword ptr [rcx + 0x20] */
    p->xmm[13].f32[0] = p->xmm[13].f32[0] - p->xmm[15].f32[0];   /* 000180661C21: subss xmm13, xmm15 */
    SET32(p->r11, rd32((p->rcx + 0x30ull)));                     /* 000180661C26: mov r11d, dword ptr [rcx + 0x30] */
    p->xmm[10] = p->xmm[2];                                      /* 000180661C2A: movaps xmm10, xmm2 */
    /* extent ends mid-function: fall through */
    goto L_000180661C2E;
L_000180661C2E:;
    p->rip = HOT_VA(0x180661C2Eull, 0x18067CE5Eull);
    wr64((p->rax + (int64_t)(-16)), (uint64_t)(p->rbx));         /* 000180661C2E: mov qword ptr [rax - 0x10], rbx */
    p->xmm[10].f32[0] = p->xmm[10].f32[0] - p->xmm[12].f32[0];   /* 000180661C32: subss xmm10, xmm12 */
    SET32(p->rbx, rd32((p->rcx + 0x34ull)));                     /* 000180661C37: mov ebx, dword ptr [rcx + 0x34] */
    p->xmm[1] = p->xmm[5];                                       /* 000180661C3A: movaps xmm1, xmm5 */
    p->xmm[1].f32[0] = p->xmm[1].f32[0] - p->xmm[2].f32[0];      /* 000180661C3D: subss xmm1, xmm2 */
    wr64((p->rax + (int64_t)(-24)), (uint64_t)(p->rsi));         /* 000180661C41: mov qword ptr [rax - 0x18], rsi */
    wr64((p->rax + (int64_t)(-32)), (uint64_t)(p->rdi));         /* 000180661C45: mov qword ptr [rax - 0x20], rdi */
    p->xmm[2] = p->xmm[6];                                       /* 000180661C49: movaps xmm2, xmm6 */
    SET32(p->rdi, rd32((p->rcx + 0x38ull)));                     /* 000180661C4C: mov edi, dword ptr [rcx + 0x38] */
    p->xmm[2].f32[0] = p->xmm[2].f32[0] - p->xmm[3].f32[0];      /* 000180661C4F: subss xmm2, xmm3 */
    p->xmm[3] = p->xmm[0];                                       /* 000180661C53: movaps xmm3, xmm0 */
    wr64((p->rax + (int64_t)(-40)), (uint64_t)(p->r12));         /* 000180661C56: mov qword ptr [rax - 0x28], r12 */
    p->xmm[3].f32[0] = p->xmm[3].f32[0] - p->xmm[7].f32[0];      /* 000180661C5A: subss xmm3, xmm7 */
    wr64((p->rax + (int64_t)(-48)), (uint64_t)(p->r13));         /* 000180661C5E: mov qword ptr [rax - 0x30], r13 */
    wrss((p->rsp + 0x38ull), p->xmm[1].f32[0]);                  /* 000180661C62: movss dword ptr [rsp + 0x38], xmm1 */
    { XMM _s = p->xmm[9]; p->xmm[9].u64[0] ^= _s.u64[0]; p->xmm[9].u64[1] ^= _s.u64[1]; } /* 000180661C68: xorps xmm9, xmm9 */
    p->xmm[1] = p->xmm[7];                                       /* 000180661C6C: movaps xmm1, xmm7 */
    wr64((p->rax + (int64_t)(-56)), (uint64_t)(p->r14));         /* 000180661C6F: mov qword ptr [rax - 0x38], r14 */
    sse_load_ss(&p->xmm[7], rdss((p->rcx + 0x24ull)));           /* 000180661C73: movss xmm7, dword ptr [rcx + 0x24] */
    p->xmm[1].f32[0] = p->xmm[1].f32[0] - p->xmm[4].f32[0];      /* 000180661C78: subss xmm1, xmm4 */
    wrss((p->rsp + 0x3Cull), p->xmm[2].f32[0]);                  /* 000180661C7C: movss dword ptr [rsp + 0x3c], xmm2 */
    p->xmm[2] = p->xmm[15];                                      /* 000180661C82: movaps xmm2, xmm15 */
    p->xmm[2].f32[0] = p->xmm[2].f32[0] - p->xmm[6].f32[0];      /* 000180661C86: subss xmm2, xmm6 */
    wrss((p->rsp + 0x30ull), p->xmm[3].f32[0]);                  /* 000180661C8A: movss dword ptr [rsp + 0x30], xmm3 */
    sse_load_ss(&p->xmm[6], rdss((p->rbp + (int64_t)(-124))));   /* 000180661C90: movss xmm6, dword ptr [rbp - 0x7c] */
    p->xmm[6].f32[0] = p->xmm[6].f32[0] - rdss((p->rsp + 0x6Cull)); /* 000180661C95: subss xmm6, dword ptr [rsp + 0x6c] */
    wrss((p->rsp + 0x54ull), p->xmm[1].f32[0]);                  /* 000180661C9B: movss dword ptr [rsp + 0x54], xmm1 */
    p->xmm[1] = p->xmm[12];                                      /* 000180661CA1: movaps xmm1, xmm12 */
    p->xmm[1].f32[0] = p->xmm[1].f32[0] - p->xmm[5].f32[0];      /* 000180661CA5: subss xmm1, xmm5 */
    wr64((p->rax + (int64_t)(-64)), (uint64_t)(p->r15));         /* 000180661CA9: mov qword ptr [rax - 0x40], r15 */
    wrxm((p->rax + (int64_t)(-216)), p->xmm[14]);                /* 000180661CAD: movaps xmmword ptr [rax - 0xd8], xmm14 */
    p->xmm[14] = p->xmm[4];                                      /* 000180661CB5: movaps xmm14, xmm4 */
    p->xmm[14].f32[0] = p->xmm[14].f32[0] - p->xmm[0].f32[0];    /* 000180661CB9: subss xmm14, xmm0 */
    wrss((p->rsp + 0x64ull), p->xmm[2].f32[0]);                  /* 000180661CBE: movss dword ptr [rsp + 0x64], xmm2 */
    p->xmm[6].f32[0] = hot_mulss(p->xmm[6].f32[0], rdss((p->rcx + 0x2Cull))); /* 000180661CC4: mulss xmm6, dword ptr [rcx + 0x2c] */
    p->xmm[0] = p->xmm[13];                                      /* 000180661CC9: movaps xmm0, xmm13 */
    p->xmm[0].f32[0] = hot_mulss(p->xmm[0].f32[0], p->xmm[3].f32[0]); /* 000180661CCD: mulss xmm0, xmm3 */
    p->xmm[3].f32[0] = hot_mulss(p->xmm[3].f32[0], p->xmm[10].f32[0]); /* 000180661CD1: mulss xmm3, xmm10 */
    p->xmm[4] = p->xmm[14];                                      /* 000180661CD6: movaps xmm4, xmm14 */
    p->xmm[4].f32[0] = hot_mulss(p->xmm[4].f32[0], p->xmm[2].f32[0]); /* 000180661CDA: mulss xmm4, xmm2 */
    wrss((p->rsp + 0x68ull), p->xmm[1].f32[0]);                  /* 000180661CDE: movss dword ptr [rsp + 0x68], xmm1 */
    p->xmm[4].f32[0] = p->xmm[4].f32[0] - p->xmm[0].f32[0];      /* 000180661CE4: subss xmm4, xmm0 */
    p->xmm[0] = p->xmm[14];                                      /* 000180661CE8: movaps xmm0, xmm14 */
    p->xmm[0].f32[0] = hot_mulss(p->xmm[0].f32[0], p->xmm[1].f32[0]); /* 000180661CEC: mulss xmm0, xmm1 */
    p->xmm[3].f32[0] = p->xmm[3].f32[0] - p->xmm[0].f32[0];      /* 000180661CF0: subss xmm3, xmm0 */
    wrss((p->rsp + 0x70ull), p->xmm[4].f32[0]);                  /* 000180661CF4: movss dword ptr [rsp + 0x70], xmm4 */
    sse_load_ss(&p->xmm[4], rdss((p->rsp + 0x5Cull)));           /* 000180661CFA: movss xmm4, dword ptr [rsp + 0x5c] */
    p->xmm[0] = p->xmm[2];                                       /* 000180661D00: movaps xmm0, xmm2 */
    p->xmm[4].f32[0] = p->xmm[4].f32[0] - rdss((p->rbp + (int64_t)(-68))); /* 000180661D03: subss xmm4, dword ptr [rbp - 0x44] */
    sse_load_ss(&p->xmm[2], rdss((p->rbp + 0x100ull)));          /* 000180661D08: movss xmm2, dword ptr [rbp + 0x100] */
    p->xmm[2].f32[0] = p->xmm[2].f32[0] - rdss((p->rsp + 0x6Cull)); /* 000180661D10: subss xmm2, dword ptr [rsp + 0x6c] */
    wrss((p->rbp + (int64_t)(-120)), p->xmm[3].f32[0]);          /* 000180661D16: movss dword ptr [rbp - 0x78], xmm3 */
    p->xmm[3] = p->xmm[13];                                      /* 000180661D1B: movaps xmm3, xmm13 */
    p->xmm[3].f32[0] = hot_mulss(p->xmm[3].f32[0], p->xmm[1].f32[0]); /* 000180661D1F: mulss xmm3, xmm1 */
    sse_load_ss(&p->xmm[1], rdss((p->rbp + (int64_t)(-84))));    /* 000180661D23: movss xmm1, dword ptr [rbp - 0x54] */
    p->xmm[1].f32[0] = p->xmm[1].f32[0] - rdss((p->rsp + 0x7Cull)); /* 000180661D28: subss xmm1, dword ptr [rsp + 0x7c] */
    p->xmm[2].f32[0] = hot_mulss(p->xmm[2].f32[0], rdss((p->rcx + 0x2Cull))); /* 000180661D2E: mulss xmm2, dword ptr [rcx + 0x2c] */
    p->xmm[0].f32[0] = hot_mulss(p->xmm[0].f32[0], p->xmm[10].f32[0]); /* 000180661D33: mulss xmm0, xmm10 */
    p->xmm[4].f32[0] = hot_mulss(p->xmm[4].f32[0], p->xmm[7].f32[0]); /* 000180661D38: mulss xmm4, xmm7 */
    p->xmm[3].f32[0] = p->xmm[3].f32[0] - p->xmm[0].f32[0];      /* 000180661D3C: subss xmm3, xmm0 */
    sse_load_ss(&p->xmm[0], rdss((p->rcx + 0x18ull)));           /* 000180661D40: movss xmm0, dword ptr [rcx + 0x18] */
    wrss((p->rbp + 0xF8ull), p->xmm[0].f32[0]);                  /* 000180661D45: movss dword ptr [rbp + 0xf8], xmm0 */
    sse_load_ss(&p->xmm[0], rdss((p->rcx + 0x1Cull)));           /* 000180661D4D: movss xmm0, dword ptr [rcx + 0x1c] */
    wrss((p->rbp + 0x108ull), p->xmm[0].f32[0]);                 /* 000180661D52: movss dword ptr [rbp + 0x108], xmm0 */
    sse_load_ss(&p->xmm[0], rdss((p->rbp + (int64_t)(-128))));   /* 000180661D5A: movss xmm0, dword ptr [rbp - 0x80] */
    p->xmm[0].f32[0] = p->xmm[0].f32[0] - rdss((p->rbp + (int64_t)(-68))); /* 000180661D5F: subss xmm0, dword ptr [rbp - 0x44] */
    lf_sse_compare(&lf, p->xmm[3].f32[0], p->xmm[9].f32[0]);          /* 000180661D64: comiss xmm3, xmm9 */
    wrss((p->rsp + 0x58ull), p->xmm[3].f32[0]);                  /* 000180661D68: movss dword ptr [rsp + 0x58], xmm3 */
    sse_load_ss(&p->xmm[3], rdss((p->rsp + 0x78ull)));           /* 000180661D6E: movss xmm3, dword ptr [rsp + 0x78] */
    p->xmm[3].f32[0] = p->xmm[3].f32[0] - rdss((p->rsp + 0x7Cull)); /* 000180661D74: subss xmm3, dword ptr [rsp + 0x7c] */
    wr8((p->rbp + 0xF0ull), (uint8_t)(((lf.cf) ? 1 : 0)));       /* 000180661D7A: setb byte ptr [rbp + 0xf0] */
    p->xmm[7].f32[0] = hot_mulss(p->xmm[7].f32[0], p->xmm[0].f32[0]); /* 000180661D81: mulss xmm7, xmm0 */
    SET32(p->rdx, sse_cvtt_i32(p->xmm[4].f32[0]));               /* 000180661D85: cvttss2si edx, xmm4 */
    p->xmm[3].f32[0] = hot_mulss(p->xmm[3].f32[0], p->xmm[8].f32[0]); /* 000180661D89: mulss xmm3, xmm8 */
    p->xmm[8].f32[0] = hot_mulss(p->xmm[8].f32[0], p->xmm[1].f32[0]); /* 000180661D8E: mulss xmm8, xmm1 */
    sse_load_ss(&p->xmm[0], rdss((p->rsp + 0x58ull)));           /* 000180661D93: movss xmm0, dword ptr [rsp + 0x58] */
    SET32(p->r14, lf_flags_logicz(&lf, R32(p->r14) ^ R32(p->r14), 4)); /* 000180661D99: xor r14d, r14d */
    SET32(p->rsi, R32(p->r14));                                  /* 000180661D9C: mov esi, r14d */
    SET32(p->rax, sse_cvtt_i32(p->xmm[2].f32[0]));               /* 000180661D9F: cvttss2si eax, xmm2 */
    SET32(p->rcx, sse_cvtt_i32(p->xmm[3].f32[0]));               /* 000180661DA3: cvttss2si ecx, xmm3 */
    lf_flags_logicz(&lf, R32(p->rax) & R32(p->rax), 4);               /* 000180661DA7: test eax, eax */
    SET32(p->rsi, (!lf.sf) ? (uint32_t)(R32(p->rax)) : R32(p->rsi)); /* 000180661DA9: cmovns esi, eax */
    wr32((p->rsp + 0x74ull), (uint32_t)(R32(p->rsi)));           /* 000180661DAC: mov dword ptr [rsp + 0x74], esi */
    SET32(p->rsi, R32(p->r14));                                  /* 000180661DB0: mov esi, r14d */
    SET32(p->rax, sse_cvtt_i32(p->xmm[6].f32[0]));               /* 000180661DB3: cvttss2si eax, xmm6 */
    lf_flags_logicz(&lf, R32(p->rcx) & R32(p->rcx), 4);               /* 000180661DB7: test ecx, ecx */
    SET32(p->rsi, (!lf.sf) ? (uint32_t)(R32(p->rcx)) : R32(p->rsi)); /* 000180661DB9: cmovns esi, ecx */
    lf_flags_logicz(&lf, R32(p->rdx) & R32(p->rdx), 4);               /* 000180661DBC: test edx, edx */
    wr32((p->rbp + (int64_t)(-72)), (uint32_t)(R32(p->rsi)));    /* 000180661DBE: mov dword ptr [rbp - 0x48], esi */
    SET32(p->r14, (!lf.sf) ? (uint32_t)(R32(p->rdx)) : R32(p->r14)); /* 000180661DC1: cmovns r14d, edx */
    SET32(p->rbx, lf_flags_decs(&lf, R32(p->rbx), 4));                /* 000180661DC5: dec ebx */
    wr32((p->rbp + (int64_t)(-40)), (uint32_t)(R32(p->r14)));    /* 000180661DC7: mov dword ptr [rbp - 0x28], r14d */
    SET32(p->r14, (p->r11 + (int64_t)(-1)));                     /* 000180661DCB: lea r14d, [r11 - 1] */
    SET32(p->rcx, sse_cvtt_i32(p->xmm[8].f32[0]));               /* 000180661DCF: cvttss2si ecx, xmm8 */
    SET32(p->r11, (p->rdi + (int64_t)(-1)));                     /* 000180661DD4: lea r11d, [rdi - 1] */
    lf_flags_sub(&lf, R32(p->r11), R32(p->rax), 4);                   /* 000180661DD8: cmp r11d, eax */
    SET32(p->r11, ((lf.sf == lf.of)) ? (uint32_t)(R32(p->rax)) : R32(p->r11)); /* 000180661DDB: cmovge r11d, eax */
    wr32((p->rbp + (int64_t)(-80)), (uint32_t)(R32(p->r11)));    /* 000180661DDF: mov dword ptr [rbp - 0x50], r11d */
    SET32(p->rdx, sse_cvtt_i32(p->xmm[7].f32[0]));               /* 000180661DE3: cvttss2si edx, xmm7 */
    lf_flags_sub(&lf, R32(p->rbx), R32(p->rcx), 4);                   /* 000180661DE7: cmp ebx, ecx */
    SET32(p->rbx, ((lf.sf == lf.of)) ? (uint32_t)(R32(p->rcx)) : R32(p->rbx)); /* 000180661DE9: cmovge ebx, ecx */
    wr32((p->rsp + 0x60ull), (uint32_t)(R32(p->rbx)));           /* 000180661DEC: mov dword ptr [rsp + 0x60], ebx */
    lf_flags_sub(&lf, R32(p->r14), R32(p->rdx), 4);                   /* 000180661DF0: cmp r14d, edx */
    SET32(p->r14, ((lf.sf == lf.of)) ? (uint32_t)(R32(p->rdx)) : R32(p->r14)); /* 000180661DF3: cmovge r14d, edx */
    lf_sse_compare(&lf, p->xmm[0].f32[0], p->xmm[9].f32[0]);          /* 000180661DF7: comiss xmm0, xmm9 */
    wr32((p->rbp + (int64_t)(-76)), (uint32_t)(R32(p->r14)));    /* 000180661DFB: mov dword ptr [rbp - 0x4c], r14d */
    if ((lf.cf || lf.zf)) goto L_000180661E07;                   /* 000180661DFF: jbe 0x180661e07 */
    p->xmm[7] = p->xmm[11];                                      /* 000180661E01: movaps xmm7, xmm11 */
    goto L_000180661E0A;                                         /* 000180661E05: jmp 0x180661e0a */
L_000180661E07:
    { XMM _s = p->xmm[7]; p->xmm[7].u64[0] ^= _s.u64[0]; p->xmm[7].u64[1] ^= _s.u64[1]; } /* 000180661E07: xorps xmm7, xmm7 */
L_000180661E0A:
    sse_load_ss(&p->xmm[8], rdss((p->rbp + (int64_t)(-120))));   /* 000180661E0A: movss xmm8, dword ptr [rbp - 0x78] */
    lf_sse_compare(&lf, p->xmm[8].f32[0], p->xmm[9].f32[0]);          /* 000180661E10: comiss xmm8, xmm9 */
    if ((lf.cf || lf.zf)) goto L_000180661E20;                   /* 000180661E14: jbe 0x180661e20 */
    sse_load_ss(&p->xmm[5], rdss((p->rbp + 0x108ull)));          /* 000180661E16: movss xmm5, dword ptr [rbp + 0x108] */
    goto L_000180661E23;                                         /* 000180661E1E: jmp 0x180661e23 */
L_000180661E20:
    { XMM _s = p->xmm[5]; p->xmm[5].u64[0] ^= _s.u64[0]; p->xmm[5].u64[1] ^= _s.u64[1]; } /* 000180661E20: xorps xmm5, xmm5 */
L_000180661E23:
    sse_load_ss(&p->xmm[3], rdss((p->rsp + 0x70ull)));           /* 000180661E23: movss xmm3, dword ptr [rsp + 0x70] */
    lf_sse_compare(&lf, p->xmm[3].f32[0], p->xmm[9].f32[0]);          /* 000180661E29: comiss xmm3, xmm9 */
    if ((lf.cf || lf.zf)) goto L_000180661E39;                   /* 000180661E2D: jbe 0x180661e39 */
    sse_load_ss(&p->xmm[4], rdss((p->rbp + 0xF8ull)));           /* 000180661E2F: movss xmm4, dword ptr [rbp + 0xf8] */
    goto L_000180661E3C;                                         /* 000180661E37: jmp 0x180661e3c */
L_000180661E39:
    { XMM _s = p->xmm[4]; p->xmm[4].u64[0] ^= _s.u64[0]; p->xmm[4].u64[1] ^= _s.u64[1]; } /* 000180661E39: xorps xmm4, xmm4 */
L_000180661E3C:
    sse_load_ss(&p->xmm[6], rdss((p->r10 + 0x8ull)));            /* 000180661E3C: movss xmm6, dword ptr [r10 + 8] */
    SET64(p->r15, (p->rbp + (int64_t)(-64)));                    /* 000180661E42: lea r15, [rbp - 0x40] */
    SET32(p->rbx, (rd8((p->rbp + 0xF0ull))));                    /* 000180661E46: movzx ebx, byte ptr [rbp + 0xf0] */
    p->xmm[0] = p->xmm[4];                                       /* 000180661E4D: movaps xmm0, xmm4 */
    p->xmm[0].f32[0] = p->xmm[0].f32[0] - p->xmm[12].f32[0];     /* 000180661E50: subss xmm0, xmm12 */
    wr64((p->rbp + (int64_t)(-16)), (uint64_t)(p->r15));         /* 000180661E55: mov qword ptr [rbp - 0x10], r15 */
    p->xmm[1] = p->xmm[5];                                       /* 000180661E59: movaps xmm1, xmm5 */
    p->xmm[2] = p->xmm[7];                                       /* 000180661E5C: movaps xmm2, xmm7 */
    p->xmm[1].f32[0] = p->xmm[1].f32[0] - p->xmm[15].f32[0];     /* 000180661E5F: subss xmm1, xmm15 */
    p->xmm[2].f32[0] = p->xmm[2].f32[0] - p->xmm[6].f32[0];      /* 000180661E64: subss xmm2, xmm6 */
    lf_sse_compare(&lf, p->xmm[8].f32[0], p->xmm[9].f32[0]);          /* 000180661E68: comiss xmm8, xmm9 */
    p->xmm[3].f32[0] = hot_mulss(p->xmm[3].f32[0], p->xmm[0].f32[0]); /* 000180661E6C: mulss xmm3, xmm0 */
    p->xmm[0] = p->xmm[8];                                       /* 000180661E70: movaps xmm0, xmm8 */
    p->xmm[0].f32[0] = hot_mulss(p->xmm[0].f32[0], p->xmm[1].f32[0]); /* 000180661E74: mulss xmm0, xmm1 */
    SET8L(p->rcx, (((!lf.cf && !lf.zf)) ? 1 : 0));               /* 000180661E78: seta cl */
    sse_load_ss(&p->xmm[1], rdss((p->rsp + 0x58ull)));           /* 000180661E7B: movss xmm1, dword ptr [rsp + 0x58] */
    p->xmm[1].f32[0] = hot_mulss(p->xmm[1].f32[0], p->xmm[2].f32[0]); /* 000180661E81: mulss xmm1, xmm2 */
    p->xmm[2] = p->xmm[11];                                      /* 000180661E85: movaps xmm2, xmm11 */
    p->xmm[3].f32[0] = hot_addss(p->xmm[3].f32[0], p->xmm[0].f32[0]); /* 000180661E89: addss xmm3, xmm0 */
    sse_load_ss(&p->xmm[0], rdss((p->rbp + 0x108ull)));          /* 000180661E8D: movss xmm0, dword ptr [rbp + 0x108] */
    p->xmm[0].f32[0] = p->xmm[0].f32[0] - p->xmm[5].f32[0];      /* 000180661E95: subss xmm0, xmm5 */
    sse_load_ss(&p->xmm[5], rdss((p->rsp + 0x70ull)));           /* 000180661E99: movss xmm5, dword ptr [rsp + 0x70] */
    lf_sse_compare(&lf, p->xmm[5].f32[0], p->xmm[9].f32[0]);          /* 000180661E9F: comiss xmm5, xmm9 */
    p->xmm[3].f32[0] = hot_addss(p->xmm[3].f32[0], p->xmm[1].f32[0]); /* 000180661EA3: addss xmm3, xmm1 */
    sse_load_ss(&p->xmm[1], rdss((p->rsp + 0x58ull)));           /* 000180661EA7: movss xmm1, dword ptr [rsp + 0x58] */
    p->xmm[0].f32[0] = p->xmm[0].f32[0] - p->xmm[15].f32[0];     /* 000180661EAD: subss xmm0, xmm15 */
    p->xmm[2].f32[0] = p->xmm[2].f32[0] - p->xmm[7].f32[0];      /* 000180661EB2: subss xmm2, xmm7 */
    SET8L(p->rdx, ((lf.cf) ? 1 : 0));                            /* 000180661EB6: setb dl */
    wrss((p->rbp + (int64_t)(-32)), p->xmm[3].f32[0]);           /* 000180661EB9: movss dword ptr [rbp - 0x20], xmm3 */
    sse_load_ss(&p->xmm[3], rdss((p->rbp + 0xF8ull)));           /* 000180661EBE: movss xmm3, dword ptr [rbp + 0xf8] */
    p->xmm[3].f32[0] = p->xmm[3].f32[0] - p->xmm[4].f32[0];      /* 000180661EC6: subss xmm3, xmm4 */
    p->xmm[4] = p->xmm[8];                                       /* 000180661ECA: movaps xmm4, xmm8 */
    p->xmm[4].f32[0] = hot_mulss(p->xmm[4].f32[0], p->xmm[0].f32[0]); /* 000180661ECE: mulss xmm4, xmm0 */
    p->xmm[0] = p->xmm[5];                                       /* 000180661ED2: movaps xmm0, xmm5 */
    p->xmm[2].f32[0] = p->xmm[2].f32[0] - p->xmm[6].f32[0];      /* 000180661ED5: subss xmm2, xmm6 */
    p->xmm[3].f32[0] = p->xmm[3].f32[0] - p->xmm[12].f32[0];     /* 000180661ED9: subss xmm3, xmm12 */
    p->xmm[1].f32[0] = hot_mulss(p->xmm[1].f32[0], p->xmm[2].f32[0]); /* 000180661EDE: mulss xmm1, xmm2 */
    p->xmm[0].f32[0] = hot_mulss(p->xmm[0].f32[0], p->xmm[3].f32[0]); /* 000180661EE2: mulss xmm0, xmm3 */
    p->xmm[4].f32[0] = hot_addss(p->xmm[4].f32[0], p->xmm[0].f32[0]); /* 000180661EE6: addss xmm4, xmm0 */
    p->xmm[4].f32[0] = hot_addss(p->xmm[4].f32[0], p->xmm[1].f32[0]); /* 000180661EEA: addss xmm4, xmm1 */
    sse_load_ss(&p->xmm[1], rdss(GVA(HOT_VA(0x181C7EB70ull, 0x181DBDAE0ull))));             /* 000180661EEE: movss xmm1, dword ptr [rip + 0x161cc7a] */
    wrss((p->rbp + (int64_t)(-36)), p->xmm[4].f32[0]);           /* 000180661EF6: movss dword ptr [rbp - 0x24], xmm4 */
    lf_flags_logicz(&lf, R8L(p->rbx) & R8L(p->rbx), 1);               /* 000180661EFB: test bl, bl */
    if (lf.zf) goto L_000180661F13;                              /* 000180661EFD: je 0x180661f13 */
    p->xmm[0] = p->xmm[10];                                      /* 000180661EFF: movaps xmm0, xmm10 */
    wrss((p->rbp + (int64_t)(-64)), p->xmm[13].f32[0]);          /* 000180661F03: movss dword ptr [rbp - 0x40], xmm13 */
    { XMM _s = p->xmm[1]; p->xmm[0].u64[0] ^= _s.u64[0]; p->xmm[0].u64[1] ^= _s.u64[1]; } /* 000180661F09: xorps xmm0, xmm1 */
    wrss((p->rbp + (int64_t)(-60)), p->xmm[0].f32[0]);           /* 000180661F0C: movss dword ptr [rbp - 0x3c], xmm0 */
    goto L_000180661F25;                                         /* 000180661F11: jmp 0x180661f25 */
L_000180661F13:
    p->xmm[0] = p->xmm[13];                                      /* 000180661F13: movaps xmm0, xmm13 */
    wrss((p->rbp + (int64_t)(-60)), p->xmm[10].f32[0]);          /* 000180661F17: movss dword ptr [rbp - 0x3c], xmm10 */
    { XMM _s = p->xmm[1]; p->xmm[0].u64[0] ^= _s.u64[0]; p->xmm[0].u64[1] ^= _s.u64[1]; } /* 000180661F1D: xorps xmm0, xmm1 */
    wrss((p->rbp + (int64_t)(-64)), p->xmm[0].f32[0]);           /* 000180661F20: movss dword ptr [rbp - 0x40], xmm0 */
L_000180661F25:
    sse_load_ss(&p->xmm[2], rdss((p->r15 + 0x4ull)));            /* 000180661F25: movss xmm2, dword ptr [r15 + 4] */
    lf_sse_compare(&lf, p->xmm[2].f32[0], p->xmm[9].f32[0]);          /* 000180661F2B: comiss xmm2, xmm9 */
    sse_load_ss(&p->xmm[0], rdss((p->r15)));                     /* 000180661F2F: movss xmm0, dword ptr [r15] */
    sse_load_ss(&p->xmm[8], rdss((p->rbp + 0x108ull)));          /* 000180661F34: movss xmm8, dword ptr [rbp + 0x108] */
    if (lf.cf) goto L_000180661F45;                              /* 000180661F3D: jb 0x180661f45 */
    p->xmm[2] = p->xmm[8];                                       /* 000180661F3F: movaps xmm2, xmm8 */
    goto L_000180661F48;                                         /* 000180661F43: jmp 0x180661f48 */
L_000180661F45:
    { XMM _s = p->xmm[2]; p->xmm[2].u64[0] ^= _s.u64[0]; p->xmm[2].u64[1] ^= _s.u64[1]; } /* 000180661F45: xorps xmm2, xmm2 */
L_000180661F48:
    lf_sse_compare(&lf, p->xmm[0].f32[0], p->xmm[9].f32[0]);          /* 000180661F48: comiss xmm0, xmm9 */
    sse_load_ss(&p->xmm[3], rdss((p->rbp + 0xF8ull)));           /* 000180661F4C: movss xmm3, dword ptr [rbp + 0xf8] */
    if (lf.cf) goto L_000180661F5B;                              /* 000180661F54: jb 0x180661f5b */
    p->xmm[0] = p->xmm[3];                                       /* 000180661F56: movaps xmm0, xmm3 */
    goto L_000180661F5E;                                         /* 000180661F59: jmp 0x180661f5e */
L_000180661F5B:
    { XMM _s = p->xmm[0]; p->xmm[0].u64[0] ^= _s.u64[0]; p->xmm[0].u64[1] ^= _s.u64[1]; } /* 000180661F5B: xorps xmm0, xmm0 */
L_000180661F5E:
    SET32(p->r10, rd32((p->rsp + 0x74ull)));                     /* 000180661F5E: mov r10d, dword ptr [rsp + 0x74] */
    p->xmm[0].f32[0] = p->xmm[0].f32[0] - p->xmm[12].f32[0];     /* 000180661F63: subss xmm0, xmm12 */
    p->xmm[2].f32[0] = p->xmm[2].f32[0] - p->xmm[15].f32[0];     /* 000180661F68: subss xmm2, xmm15 */
    wrss((p->rbp + (int64_t)(-28)), p->xmm[0].f32[0]);           /* 000180661F6D: movss dword ptr [rbp - 0x1c], xmm0 */
    wrss((p->rbp + (int64_t)(-24)), p->xmm[2].f32[0]);           /* 000180661F72: movss dword ptr [rbp - 0x18], xmm2 */
    lf_flags_sub(&lf, R32(p->r10), R32(p->r11), 4);                   /* 000180661F77: cmp r10d, r11d */
    if (lf.zf) goto L_000180662076;                              /* 000180661F7A: je 0x180662076 */
    SET64(p->rax, (p->rsp + 0x4Cull));                           /* 000180661F80: lea rax, [rsp + 0x4c] */
    lf_flags_logicz(&lf, R8L(p->rcx) & R8L(p->rcx), 1);               /* 000180661F85: test cl, cl */
    if (lf.zf) goto L_000180661F96;                              /* 000180661F87: je 0x180661f96 */
    wrss((p->rsp + 0x4Cull), p->xmm[14].f32[0]);                 /* 000180661F89: movss dword ptr [rsp + 0x4c], xmm14 */
    { XMM _s = p->xmm[1]; p->xmm[10].u64[0] ^= _s.u64[0]; p->xmm[10].u64[1] ^= _s.u64[1]; } /* 000180661F90: xorps xmm10, xmm1 */
    goto L_000180661FA3;                                         /* 000180661F94: jmp 0x180661fa3 */
L_000180661F96:
    p->xmm[0] = p->xmm[14];                                      /* 000180661F96: movaps xmm0, xmm14 */
    { XMM _s = p->xmm[1]; p->xmm[0].u64[0] ^= _s.u64[0]; p->xmm[0].u64[1] ^= _s.u64[1]; } /* 000180661F9A: xorps xmm0, xmm1 */
    wrss((p->rsp + 0x4Cull), p->xmm[0].f32[0]);                  /* 000180661F9D: movss dword ptr [rsp + 0x4c], xmm0 */
L_000180661FA3:
    wrss((p->rsp + 0x50ull), p->xmm[10].f32[0]);                 /* 000180661FA3: movss dword ptr [rsp + 0x50], xmm10 */
    sse_load_ss(&p->xmm[7], rdss((p->rax + 0x4ull)));            /* 000180661FAA: movss xmm7, dword ptr [rax + 4] */
    lf_sse_compare(&lf, p->xmm[7].f32[0], p->xmm[9].f32[0]);          /* 000180661FAF: comiss xmm7, xmm9 */
    sse_load_ss(&p->xmm[5], rdss((p->rax)));                     /* 000180661FB3: movss xmm5, dword ptr [rax] */
    wrss((p->rbp + (int64_t)(-116)), p->xmm[5].f32[0]);          /* 000180661FB7: movss dword ptr [rbp - 0x74], xmm5 */
    wrss((p->rbp + (int64_t)(-112)), p->xmm[7].f32[0]);          /* 000180661FBC: movss dword ptr [rbp - 0x70], xmm7 */
    if (lf.cf) goto L_000180661FC9;                              /* 000180661FC1: jb 0x180661fc9 */
    p->xmm[2] = p->xmm[11];                                      /* 000180661FC3: movaps xmm2, xmm11 */
    goto L_000180661FCC;                                         /* 000180661FC7: jmp 0x180661fcc */
L_000180661FC9:
    { XMM _s = p->xmm[2]; p->xmm[2].u64[0] ^= _s.u64[0]; p->xmm[2].u64[1] ^= _s.u64[1]; } /* 000180661FC9: xorps xmm2, xmm2 */
L_000180661FCC:
    lf_sse_compare(&lf, p->xmm[5].f32[0], p->xmm[9].f32[0]);          /* 000180661FCC: comiss xmm5, xmm9 */
    if (lf.cf) goto L_000180661FD7;                              /* 000180661FD0: jb 0x180661fd7 */
    p->xmm[0] = p->xmm[3];                                       /* 000180661FD2: movaps xmm0, xmm3 */
    goto L_000180661FDA;                                         /* 000180661FD5: jmp 0x180661fda */
L_000180661FD7:
    { XMM _s = p->xmm[0]; p->xmm[0].u64[0] ^= _s.u64[0]; p->xmm[0].u64[1] ^= _s.u64[1]; } /* 000180661FD7: xorps xmm0, xmm0 */
L_000180661FDA:
    p->xmm[0].f32[0] = p->xmm[0].f32[0] - p->xmm[12].f32[0];     /* 000180661FDA: subss xmm0, xmm12 */
    p->xmm[3] = p->xmm[7];                                       /* 000180661FDF: movaps xmm3, xmm7 */
    p->xmm[2].f32[0] = p->xmm[2].f32[0] - p->xmm[6].f32[0];      /* 000180661FE2: subss xmm2, xmm6 */
    SET64(p->rax, (p->rsp + 0x4Cull));                           /* 000180661FE6: lea rax, [rsp + 0x4c] */
    p->xmm[0].f32[0] = hot_mulss(p->xmm[0].f32[0], p->xmm[5].f32[0]); /* 000180661FEB: mulss xmm0, xmm5 */
    p->xmm[3].f32[0] = hot_mulss(p->xmm[3].f32[0], p->xmm[2].f32[0]); /* 000180661FEF: mulss xmm3, xmm2 */
    p->xmm[3].f32[0] = hot_addss(p->xmm[3].f32[0], p->xmm[0].f32[0]); /* 000180661FF3: addss xmm3, xmm0 */
    wrss((p->rbp + (int64_t)(-108)), p->xmm[3].f32[0]);          /* 000180661FF7: movss dword ptr [rbp - 0x6c], xmm3 */
    lf_flags_logicz(&lf, R8L(p->rdx) & R8L(p->rdx), 1);               /* 000180661FFC: test dl, dl */
    if (lf.zf) goto L_000180662006;                              /* 000180661FFE: je 0x180662006 */
    { XMM _s = p->xmm[1]; p->xmm[13].u64[0] ^= _s.u64[0]; p->xmm[13].u64[1] ^= _s.u64[1]; } /* 000180662000: xorps xmm13, xmm1 */
    goto L_00018066200A;                                         /* 000180662004: jmp 0x18066200a */
L_000180662006:
    { XMM _s = p->xmm[1]; p->xmm[14].u64[0] ^= _s.u64[0]; p->xmm[14].u64[1] ^= _s.u64[1]; } /* 000180662006: xorps xmm14, xmm1 */
L_00018066200A:
    wrss((p->rsp + 0x50ull), p->xmm[13].f32[0]);                 /* 00018066200A: movss dword ptr [rsp + 0x50], xmm13 */
    wrss((p->rsp + 0x4Cull), p->xmm[14].f32[0]);                 /* 000180662011: movss dword ptr [rsp + 0x4c], xmm14 */
    sse_load_ss(&p->xmm[4], rdss((p->rax + 0x4ull)));            /* 000180662018: movss xmm4, dword ptr [rax + 4] */
    lf_sse_compare(&lf, p->xmm[4].f32[0], p->xmm[9].f32[0]);          /* 00018066201D: comiss xmm4, xmm9 */
    sse_load_ss(&p->xmm[3], rdss((p->rax)));                     /* 000180662021: movss xmm3, dword ptr [rax] */
    wrss((p->rbp + (int64_t)(-96)), p->xmm[3].f32[0]);           /* 000180662025: movss dword ptr [rbp - 0x60], xmm3 */
    wrss((p->rbp + (int64_t)(-100)), p->xmm[4].f32[0]);          /* 00018066202A: movss dword ptr [rbp - 0x64], xmm4 */
    if (lf.cf) goto L_00018066203A;                              /* 00018066202F: jb 0x18066203a */
    wrss((p->rsp + 0x48ull), p->xmm[11].f32[0]);                 /* 000180662031: movss dword ptr [rsp + 0x48], xmm11 */
    goto L_000180662043;                                         /* 000180662038: jmp 0x180662043 */
L_00018066203A:
    { XMM _s = p->xmm[0]; p->xmm[0].u64[0] ^= _s.u64[0]; p->xmm[0].u64[1] ^= _s.u64[1]; } /* 00018066203A: xorps xmm0, xmm0 */
    wrss((p->rsp + 0x48ull), p->xmm[0].f32[0]);                  /* 00018066203D: movss dword ptr [rsp + 0x48], xmm0 */
L_000180662043:
    lf_sse_compare(&lf, p->xmm[3].f32[0], p->xmm[9].f32[0]);          /* 000180662043: comiss xmm3, xmm9 */
    if (lf.cf) goto L_00018066204F;                              /* 000180662047: jb 0x18066204f */
    p->xmm[2] = p->xmm[8];                                       /* 000180662049: movaps xmm2, xmm8 */
    goto L_000180662052;                                         /* 00018066204D: jmp 0x180662052 */
L_00018066204F:
    { XMM _s = p->xmm[2]; p->xmm[2].u64[0] ^= _s.u64[0]; p->xmm[2].u64[1] ^= _s.u64[1]; } /* 00018066204F: xorps xmm2, xmm2 */
L_000180662052:
    p->xmm[2].f32[0] = p->xmm[2].f32[0] - p->xmm[15].f32[0];     /* 000180662052: subss xmm2, xmm15 */
    p->xmm[0] = p->xmm[3];                                       /* 000180662057: movaps xmm0, xmm3 */
    sse_load_ss(&p->xmm[15], rdss((p->rsp + 0x48ull)));          /* 00018066205A: movss xmm15, dword ptr [rsp + 0x48] */
    p->xmm[15].f32[0] = p->xmm[15].f32[0] - p->xmm[6].f32[0];    /* 000180662061: subss xmm15, xmm6 */
    p->xmm[0].f32[0] = hot_mulss(p->xmm[0].f32[0], p->xmm[2].f32[0]); /* 000180662066: mulss xmm0, xmm2 */
    p->xmm[15].f32[0] = hot_mulss(p->xmm[15].f32[0], p->xmm[4].f32[0]); /* 00018066206A: mulss xmm15, xmm4 */
    p->xmm[15].f32[0] = hot_addss(p->xmm[15].f32[0], p->xmm[0].f32[0]); /* 00018066206F: addss xmm15, xmm0 */
    goto L_0001806620C0;                                         /* 000180662074: jmp 0x1806620c0 */
L_000180662076:
    sse_load_ss(&p->xmm[0], rdss((p->rbp + 0xF0ull)));           /* 000180662076: movss xmm0, dword ptr [rbp + 0xf0] */
    sse_load_ss(&p->xmm[15], rdss((p->rbp + 0xF0ull)));          /* 00018066207E: movss xmm15, dword ptr [rbp + 0xf0] */
    wrss((p->rbp + (int64_t)(-108)), p->xmm[0].f32[0]);          /* 000180662087: movss dword ptr [rbp - 0x6c], xmm0 */
    sse_load_ss(&p->xmm[0], rdss((p->rbp + 0xF0ull)));           /* 00018066208C: movss xmm0, dword ptr [rbp + 0xf0] */
    wrss((p->rbp + (int64_t)(-116)), p->xmm[0].f32[0]);          /* 000180662094: movss dword ptr [rbp - 0x74], xmm0 */
    sse_load_ss(&p->xmm[0], rdss((p->rbp + 0xF0ull)));           /* 000180662099: movss xmm0, dword ptr [rbp + 0xf0] */
    wrss((p->rbp + (int64_t)(-100)), p->xmm[0].f32[0]);          /* 0001806620A1: movss dword ptr [rbp - 0x64], xmm0 */
    sse_load_ss(&p->xmm[0], rdss((p->rbp + 0xF0ull)));           /* 0001806620A6: movss xmm0, dword ptr [rbp + 0xf0] */
    wrss((p->rbp + (int64_t)(-96)), p->xmm[0].f32[0]);           /* 0001806620AE: movss dword ptr [rbp - 0x60], xmm0 */
    sse_load_ss(&p->xmm[0], rdss((p->rbp + 0xF0ull)));           /* 0001806620B3: movss xmm0, dword ptr [rbp + 0xf0] */
    wrss((p->rbp + (int64_t)(-112)), p->xmm[0].f32[0]);          /* 0001806620BB: movss dword ptr [rbp - 0x70], xmm0 */
L_0001806620C0:
    sse_load_ss(&p->xmm[3], rdss((p->rsp + 0x3Cull)));           /* 0001806620C0: movss xmm3, dword ptr [rsp + 0x3c] */
    SET64(p->r12, (p->rbp + (int64_t)(-56)));                    /* 0001806620C6: lea r12, [rbp - 0x38] */
    sse_load_ss(&p->xmm[2], rdss((p->rsp + 0x38ull)));           /* 0001806620CA: movss xmm2, dword ptr [rsp + 0x38] */
    wr64((p->rbp + (int64_t)(-8)), (uint64_t)(p->r12));          /* 0001806620D0: mov qword ptr [rbp - 8], r12 */
    lf_flags_logicz(&lf, R8L(p->rbx) & R8L(p->rbx), 1);               /* 0001806620D4: test bl, bl */
    if (lf.zf) goto L_0001806620EA;                              /* 0001806620D6: je 0x1806620ea */
    p->xmm[0] = p->xmm[2];                                       /* 0001806620D8: movaps xmm0, xmm2 */
    wrss((p->rbp + (int64_t)(-56)), p->xmm[3].f32[0]);           /* 0001806620DB: movss dword ptr [rbp - 0x38], xmm3 */
    { XMM _s = p->xmm[1]; p->xmm[0].u64[0] ^= _s.u64[0]; p->xmm[0].u64[1] ^= _s.u64[1]; } /* 0001806620E0: xorps xmm0, xmm1 */
    wrss((p->rbp + (int64_t)(-52)), p->xmm[0].f32[0]);           /* 0001806620E3: movss dword ptr [rbp - 0x34], xmm0 */
    goto L_0001806620FA;                                         /* 0001806620E8: jmp 0x1806620fa */
L_0001806620EA:
    p->xmm[0] = p->xmm[3];                                       /* 0001806620EA: movaps xmm0, xmm3 */
    wrss((p->rbp + (int64_t)(-52)), p->xmm[2].f32[0]);           /* 0001806620ED: movss dword ptr [rbp - 0x34], xmm2 */
    { XMM _s = p->xmm[1]; p->xmm[0].u64[0] ^= _s.u64[0]; p->xmm[0].u64[1] ^= _s.u64[1]; } /* 0001806620F2: xorps xmm0, xmm1 */
    wrss((p->rbp + (int64_t)(-56)), p->xmm[0].f32[0]);           /* 0001806620F5: movss dword ptr [rbp - 0x38], xmm0 */
L_0001806620FA:
    sse_load_ss(&p->xmm[4], rdss((p->r12 + 0x4ull)));            /* 0001806620FA: movss xmm4, dword ptr [r12 + 4] */
    lf_sse_compare(&lf, p->xmm[4].f32[0], p->xmm[9].f32[0]);          /* 000180662101: comiss xmm4, xmm9 */
    sse_load_ss(&p->xmm[0], rdss((p->r12)));                     /* 000180662105: movss xmm0, dword ptr [r12] */
    if (lf.cf) goto L_000180662113;                              /* 00018066210B: jb 0x180662113 */
    p->xmm[4] = p->xmm[8];                                       /* 00018066210D: movaps xmm4, xmm8 */
    goto L_000180662116;                                         /* 000180662111: jmp 0x180662116 */
L_000180662113:
    { XMM _s = p->xmm[4]; p->xmm[4].u64[0] ^= _s.u64[0]; p->xmm[4].u64[1] ^= _s.u64[1]; } /* 000180662113: xorps xmm4, xmm4 */
L_000180662116:
    lf_sse_compare(&lf, p->xmm[0].f32[0], p->xmm[9].f32[0]);          /* 000180662116: comiss xmm0, xmm9 */
    sse_load_ss(&p->xmm[13], rdss((p->rbp + 0xF8ull)));          /* 00018066211A: movss xmm13, dword ptr [rbp + 0xf8] */
    if (lf.cf) goto L_00018066212B;                              /* 000180662123: jb 0x18066212b */
    p->xmm[0] = p->xmm[13];                                      /* 000180662125: movaps xmm0, xmm13 */
    goto L_00018066212E;                                         /* 000180662129: jmp 0x18066212e */
L_00018066212B:
    { XMM _s = p->xmm[0]; p->xmm[0].u64[0] ^= _s.u64[0]; p->xmm[0].u64[1] ^= _s.u64[1]; } /* 00018066212B: xorps xmm0, xmm0 */
L_00018066212E:
    sse_load_ss(&p->xmm[5], rdss((p->r8)));                      /* 00018066212E: movss xmm5, dword ptr [r8] */
    sse_load_ss(&p->xmm[6], rdss((p->r8 + 0x4ull)));             /* 000180662133: movss xmm6, dword ptr [r8 + 4] */
    p->xmm[0].f32[0] = p->xmm[0].f32[0] - p->xmm[5].f32[0];      /* 000180662139: subss xmm0, xmm5 */
    p->xmm[4].f32[0] = p->xmm[4].f32[0] - p->xmm[6].f32[0];      /* 00018066213D: subss xmm4, xmm6 */
    wrss((p->rsp + 0x4Cull), p->xmm[0].f32[0]);                  /* 000180662141: movss dword ptr [rsp + 0x4c], xmm0 */
    wrss((p->rbp + (int64_t)(-20)), p->xmm[4].f32[0]);           /* 000180662147: movss dword ptr [rbp - 0x14], xmm4 */
    lf_flags_sub(&lf, R32(p->r10), R32(p->r11), 4);                   /* 00018066214C: cmp r10d, r11d */
    if (lf.zf) goto L_000180662247;                              /* 00018066214F: je 0x180662247 */
    sse_load_ss(&p->xmm[4], rdss((p->rsp + 0x54ull)));           /* 000180662155: movss xmm4, dword ptr [rsp + 0x54] */
    SET64(p->rax, (p->rsp + 0x40ull));                           /* 00018066215B: lea rax, [rsp + 0x40] */
    lf_flags_logicz(&lf, R8L(p->rcx) & R8L(p->rcx), 1);               /* 000180662160: test cl, cl */
    if (lf.zf) goto L_00018066216F;                              /* 000180662162: je 0x18066216f */
    wrss((p->rsp + 0x40ull), p->xmm[4].f32[0]);                  /* 000180662164: movss dword ptr [rsp + 0x40], xmm4 */
    { XMM _s = p->xmm[1]; p->xmm[2].u64[0] ^= _s.u64[0]; p->xmm[2].u64[1] ^= _s.u64[1]; } /* 00018066216A: xorps xmm2, xmm1 */
    goto L_00018066217B;                                         /* 00018066216D: jmp 0x18066217b */
L_00018066216F:
    p->xmm[0] = p->xmm[4];                                       /* 00018066216F: movaps xmm0, xmm4 */
    { XMM _s = p->xmm[1]; p->xmm[0].u64[0] ^= _s.u64[0]; p->xmm[0].u64[1] ^= _s.u64[1]; } /* 000180662172: xorps xmm0, xmm1 */
    wrss((p->rsp + 0x40ull), p->xmm[0].f32[0]);                  /* 000180662175: movss dword ptr [rsp + 0x40], xmm0 */
L_00018066217B:
    wrss((p->rsp + 0x44ull), p->xmm[2].f32[0]);                  /* 00018066217B: movss dword ptr [rsp + 0x44], xmm2 */
    sse_load_ss(&p->xmm[10], rdss((p->rax + 0x4ull)));           /* 000180662181: movss xmm10, dword ptr [rax + 4] */
    lf_sse_compare(&lf, p->xmm[10].f32[0], p->xmm[9].f32[0]);         /* 000180662187: comiss xmm10, xmm9 */
    sse_load_ss(&p->xmm[8], rdss((p->rax)));                     /* 00018066218B: movss xmm8, dword ptr [rax] */
    wrss((p->rbp + (int64_t)(-104)), p->xmm[8].f32[0]);          /* 000180662190: movss dword ptr [rbp - 0x68], xmm8 */
    wrss((p->rsp + 0x54ull), p->xmm[10].f32[0]);                 /* 000180662196: movss dword ptr [rsp + 0x54], xmm10 */
    if (lf.cf) goto L_0001806621A5;                              /* 00018066219D: jb 0x1806621a5 */
    p->xmm[0] = p->xmm[11];                                      /* 00018066219F: movaps xmm0, xmm11 */
    goto L_0001806621A8;                                         /* 0001806621A3: jmp 0x1806621a8 */
L_0001806621A5:
    { XMM _s = p->xmm[0]; p->xmm[0].u64[0] ^= _s.u64[0]; p->xmm[0].u64[1] ^= _s.u64[1]; } /* 0001806621A5: xorps xmm0, xmm0 */
L_0001806621A8:
    lf_sse_compare(&lf, p->xmm[8].f32[0], p->xmm[9].f32[0]);          /* 0001806621A8: comiss xmm8, xmm9 */
    if (lf.cf) goto L_0001806621B4;                              /* 0001806621AC: jb 0x1806621b4 */
    p->xmm[12] = p->xmm[13];                                     /* 0001806621AE: movaps xmm12, xmm13 */
    goto L_0001806621B8;                                         /* 0001806621B2: jmp 0x1806621b8 */
L_0001806621B4:
    { XMM _s = p->xmm[12]; p->xmm[12].u64[0] ^= _s.u64[0]; p->xmm[12].u64[1] ^= _s.u64[1]; } /* 0001806621B4: xorps xmm12, xmm12 */
L_0001806621B8:
    p->xmm[12].f32[0] = p->xmm[12].f32[0] - p->xmm[5].f32[0];    /* 0001806621B8: subss xmm12, xmm5 */
    sse_load_ss(&p->xmm[5], rdss((p->r8 + 0x8ull)));             /* 0001806621BD: movss xmm5, dword ptr [r8 + 8] */
    p->xmm[0].f32[0] = p->xmm[0].f32[0] - p->xmm[5].f32[0];      /* 0001806621C3: subss xmm0, xmm5 */
    SET64(p->rax, (p->rsp + 0x40ull));                           /* 0001806621C7: lea rax, [rsp + 0x40] */
    p->xmm[12].f32[0] = hot_mulss(p->xmm[12].f32[0], p->xmm[8].f32[0]); /* 0001806621CC: mulss xmm12, xmm8 */
    p->xmm[0].f32[0] = hot_mulss(p->xmm[0].f32[0], p->xmm[10].f32[0]); /* 0001806621D1: mulss xmm0, xmm10 */
    p->xmm[12].f32[0] = hot_addss(p->xmm[12].f32[0], p->xmm[0].f32[0]); /* 0001806621D6: addss xmm12, xmm0 */
    lf_flags_logicz(&lf, R8L(p->rdx) & R8L(p->rdx), 1);               /* 0001806621DB: test dl, dl */
    if (lf.zf) goto L_0001806621E4;                              /* 0001806621DD: je 0x1806621e4 */
    { XMM _s = p->xmm[1]; p->xmm[3].u64[0] ^= _s.u64[0]; p->xmm[3].u64[1] ^= _s.u64[1]; } /* 0001806621DF: xorps xmm3, xmm1 */
    goto L_0001806621E7;                                         /* 0001806621E2: jmp 0x1806621e7 */
L_0001806621E4:
    { XMM _s = p->xmm[1]; p->xmm[4].u64[0] ^= _s.u64[0]; p->xmm[4].u64[1] ^= _s.u64[1]; } /* 0001806621E4: xorps xmm4, xmm1 */
L_0001806621E7:
    wrss((p->rsp + 0x44ull), p->xmm[3].f32[0]);                  /* 0001806621E7: movss dword ptr [rsp + 0x44], xmm3 */
    wrss((p->rsp + 0x40ull), p->xmm[4].f32[0]);                  /* 0001806621ED: movss dword ptr [rsp + 0x40], xmm4 */
    sse_load_ss(&p->xmm[7], rdss((p->rax + 0x4ull)));            /* 0001806621F3: movss xmm7, dword ptr [rax + 4] */
    lf_sse_compare(&lf, p->xmm[7].f32[0], p->xmm[9].f32[0]);          /* 0001806621F8: comiss xmm7, xmm9 */
    sse_load_ss(&p->xmm[4], rdss((p->rax)));                     /* 0001806621FC: movss xmm4, dword ptr [rax] */
    wrss((p->rbp + (int64_t)(-88)), p->xmm[4].f32[0]);           /* 000180662200: movss dword ptr [rbp - 0x58], xmm4 */
    wrss((p->rbp + (int64_t)(-92)), p->xmm[7].f32[0]);           /* 000180662205: movss dword ptr [rbp - 0x5c], xmm7 */
    if (lf.cf) goto L_000180662212;                              /* 00018066220A: jb 0x180662212 */
    p->xmm[0] = p->xmm[11];                                      /* 00018066220C: movaps xmm0, xmm11 */
    goto L_000180662215;                                         /* 000180662210: jmp 0x180662215 */
L_000180662212:
    { XMM _s = p->xmm[0]; p->xmm[0].u64[0] ^= _s.u64[0]; p->xmm[0].u64[1] ^= _s.u64[1]; } /* 000180662212: xorps xmm0, xmm0 */
L_000180662215:
    lf_sse_compare(&lf, p->xmm[4].f32[0], p->xmm[9].f32[0]);          /* 000180662215: comiss xmm4, xmm9 */
    if (lf.cf) goto L_000180662225;                              /* 000180662219: jb 0x180662225 */
    sse_load_ss(&p->xmm[2], rdss((p->rbp + 0x108ull)));          /* 00018066221B: movss xmm2, dword ptr [rbp + 0x108] */
    goto L_000180662228;                                         /* 000180662223: jmp 0x180662228 */
L_000180662225:
    { XMM _s = p->xmm[2]; p->xmm[2].u64[0] ^= _s.u64[0]; p->xmm[2].u64[1] ^= _s.u64[1]; } /* 000180662225: xorps xmm2, xmm2 */
L_000180662228:
    p->xmm[2].f32[0] = p->xmm[2].f32[0] - p->xmm[6].f32[0];      /* 000180662228: subss xmm2, xmm6 */
    p->xmm[3] = p->xmm[4];                                       /* 00018066222C: movaps xmm3, xmm4 */
    p->xmm[0].f32[0] = p->xmm[0].f32[0] - p->xmm[5].f32[0];      /* 00018066222F: subss xmm0, xmm5 */
    p->xmm[3].f32[0] = hot_mulss(p->xmm[3].f32[0], p->xmm[2].f32[0]); /* 000180662233: mulss xmm3, xmm2 */
    p->xmm[0].f32[0] = hot_mulss(p->xmm[0].f32[0], p->xmm[7].f32[0]); /* 000180662237: mulss xmm0, xmm7 */
    p->xmm[3].f32[0] = hot_addss(p->xmm[3].f32[0], p->xmm[0].f32[0]); /* 00018066223B: addss xmm3, xmm0 */
    wrss((p->rsp + 0x40ull), p->xmm[3].f32[0]);                  /* 00018066223F: movss dword ptr [rsp + 0x40], xmm3 */
    goto L_000180662293;                                         /* 000180662245: jmp 0x180662293 */
L_000180662247:
    sse_load_ss(&p->xmm[0], rdss((p->rbp + 0xF0ull)));           /* 000180662247: movss xmm0, dword ptr [rbp + 0xf0] */
    sse_load_ss(&p->xmm[12], rdss((p->rbp + 0xF0ull)));          /* 00018066224F: movss xmm12, dword ptr [rbp + 0xf0] */
    wrss((p->rbp + (int64_t)(-92)), p->xmm[0].f32[0]);           /* 000180662258: movss dword ptr [rbp - 0x5c], xmm0 */
    sse_load_ss(&p->xmm[0], rdss((p->rbp + 0xF0ull)));           /* 00018066225D: movss xmm0, dword ptr [rbp + 0xf0] */
    wrss((p->rsp + 0x40ull), p->xmm[0].f32[0]);                  /* 000180662265: movss dword ptr [rsp + 0x40], xmm0 */
    sse_load_ss(&p->xmm[0], rdss((p->rbp + 0xF0ull)));           /* 00018066226B: movss xmm0, dword ptr [rbp + 0xf0] */
    wrss((p->rsp + 0x54ull), p->xmm[0].f32[0]);                  /* 000180662273: movss dword ptr [rsp + 0x54], xmm0 */
    sse_load_ss(&p->xmm[0], rdss((p->rbp + 0xF0ull)));           /* 000180662279: movss xmm0, dword ptr [rbp + 0xf0] */
    wrss((p->rbp + (int64_t)(-104)), p->xmm[0].f32[0]);          /* 000180662281: movss dword ptr [rbp - 0x68], xmm0 */
    sse_load_ss(&p->xmm[0], rdss((p->rbp + 0xF0ull)));           /* 000180662286: movss xmm0, dword ptr [rbp + 0xf0] */
    wrss((p->rbp + (int64_t)(-88)), p->xmm[0].f32[0]);           /* 00018066228E: movss dword ptr [rbp - 0x58], xmm0 */
L_000180662293:
    sse_load_ss(&p->xmm[3], rdss((p->rsp + 0x64ull)));           /* 000180662293: movss xmm3, dword ptr [rsp + 0x64] */
    SET64(p->r13, (p->rbp + (int64_t)(-48)));                    /* 000180662299: lea r13, [rbp - 0x30] */
    sse_load_ss(&p->xmm[2], rdss((p->rsp + 0x68ull)));           /* 00018066229D: movss xmm2, dword ptr [rsp + 0x68] */
    lf_flags_logicz(&lf, R8L(p->rbx) & R8L(p->rbx), 1);               /* 0001806622A3: test bl, bl */
    if (lf.zf) goto L_0001806622B9;                              /* 0001806622A5: je 0x1806622b9 */
    p->xmm[0] = p->xmm[2];                                       /* 0001806622A7: movaps xmm0, xmm2 */
    wrss((p->rbp + (int64_t)(-48)), p->xmm[3].f32[0]);           /* 0001806622AA: movss dword ptr [rbp - 0x30], xmm3 */
    { XMM _s = p->xmm[1]; p->xmm[0].u64[0] ^= _s.u64[0]; p->xmm[0].u64[1] ^= _s.u64[1]; } /* 0001806622AF: xorps xmm0, xmm1 */
    wrss((p->rbp + (int64_t)(-44)), p->xmm[0].f32[0]);           /* 0001806622B2: movss dword ptr [rbp - 0x2c], xmm0 */
    goto L_0001806622C9;                                         /* 0001806622B7: jmp 0x1806622c9 */
L_0001806622B9:
    p->xmm[0] = p->xmm[3];                                       /* 0001806622B9: movaps xmm0, xmm3 */
    wrss((p->rbp + (int64_t)(-44)), p->xmm[2].f32[0]);           /* 0001806622BC: movss dword ptr [rbp - 0x2c], xmm2 */
    { XMM _s = p->xmm[1]; p->xmm[0].u64[0] ^= _s.u64[0]; p->xmm[0].u64[1] ^= _s.u64[1]; } /* 0001806622C1: xorps xmm0, xmm1 */
    wrss((p->rbp + (int64_t)(-48)), p->xmm[0].f32[0]);           /* 0001806622C4: movss dword ptr [rbp - 0x30], xmm0 */
L_0001806622C9:
    sse_load_ss(&p->xmm[4], rdss((p->r13 + 0x4ull)));            /* 0001806622C9: movss xmm4, dword ptr [r13 + 4] */
    lf_sse_compare(&lf, p->xmm[4].f32[0], p->xmm[9].f32[0]);          /* 0001806622CF: comiss xmm4, xmm9 */
    sse_load_ss(&p->xmm[0], rdss((p->r13)));                     /* 0001806622D3: movss xmm0, dword ptr [r13] */
    sse_load_ss(&p->xmm[8], rdss((p->rbp + 0x108ull)));          /* 0001806622D9: movss xmm8, dword ptr [rbp + 0x108] */
    if (lf.cf) goto L_0001806622EA;                              /* 0001806622E2: jb 0x1806622ea */
    p->xmm[4] = p->xmm[8];                                       /* 0001806622E4: movaps xmm4, xmm8 */
    goto L_0001806622ED;                                         /* 0001806622E8: jmp 0x1806622ed */
L_0001806622EA:
    { XMM _s = p->xmm[4]; p->xmm[4].u64[0] ^= _s.u64[0]; p->xmm[4].u64[1] ^= _s.u64[1]; } /* 0001806622EA: xorps xmm4, xmm4 */
L_0001806622ED:
    lf_sse_compare(&lf, p->xmm[0].f32[0], p->xmm[9].f32[0]);          /* 0001806622ED: comiss xmm0, xmm9 */
    if (lf.cf) goto L_0001806622F9;                              /* 0001806622F1: jb 0x1806622f9 */
    p->xmm[0] = p->xmm[13];                                      /* 0001806622F3: movaps xmm0, xmm13 */
    goto L_0001806622FC;                                         /* 0001806622F7: jmp 0x1806622fc */
L_0001806622F9:
    { XMM _s = p->xmm[0]; p->xmm[0].u64[0] ^= _s.u64[0]; p->xmm[0].u64[1] ^= _s.u64[1]; } /* 0001806622F9: xorps xmm0, xmm0 */
L_0001806622FC:
    sse_load_ss(&p->xmm[5], rdss((p->r9)));                      /* 0001806622FC: movss xmm5, dword ptr [r9] */
    sse_load_ss(&p->xmm[6], rdss((p->r9 + 0x4ull)));             /* 000180662301: movss xmm6, dword ptr [r9 + 4] */
    p->xmm[0].f32[0] = p->xmm[0].f32[0] - p->xmm[5].f32[0];      /* 000180662307: subss xmm0, xmm5 */
    p->xmm[4].f32[0] = p->xmm[4].f32[0] - p->xmm[6].f32[0];      /* 00018066230B: subss xmm4, xmm6 */
    wrss((p->rsp + 0x68ull), p->xmm[0].f32[0]);                  /* 00018066230F: movss dword ptr [rsp + 0x68], xmm0 */
    wrss((p->rsp + 0x64ull), p->xmm[4].f32[0]);                  /* 000180662315: movss dword ptr [rsp + 0x64], xmm4 */
    lf_flags_sub(&lf, R32(p->r10), R32(p->r11), 4);                   /* 00018066231B: cmp r10d, r11d */
    if (lf.zf) goto L_000180662410;                              /* 00018066231E: je 0x180662410 */
    sse_load_ss(&p->xmm[4], rdss((p->rsp + 0x30ull)));           /* 000180662324: movss xmm4, dword ptr [rsp + 0x30] */
    SET64(p->rax, (p->rsp + 0x30ull));                           /* 00018066232A: lea rax, [rsp + 0x30] */
    lf_flags_logicz(&lf, R8L(p->rcx) & R8L(p->rcx), 1);               /* 00018066232F: test cl, cl */
    if (lf.zf) goto L_00018066233E;                              /* 000180662331: je 0x18066233e */
    wrss((p->rsp + 0x30ull), p->xmm[4].f32[0]);                  /* 000180662333: movss dword ptr [rsp + 0x30], xmm4 */
    { XMM _s = p->xmm[1]; p->xmm[2].u64[0] ^= _s.u64[0]; p->xmm[2].u64[1] ^= _s.u64[1]; } /* 000180662339: xorps xmm2, xmm1 */
    goto L_00018066234A;                                         /* 00018066233C: jmp 0x18066234a */
L_00018066233E:
    p->xmm[0] = p->xmm[4];                                       /* 00018066233E: movaps xmm0, xmm4 */
    { XMM _s = p->xmm[1]; p->xmm[0].u64[0] ^= _s.u64[0]; p->xmm[0].u64[1] ^= _s.u64[1]; } /* 000180662341: xorps xmm0, xmm1 */
    wrss((p->rsp + 0x30ull), p->xmm[0].f32[0]);                  /* 000180662344: movss dword ptr [rsp + 0x30], xmm0 */
L_00018066234A:
    wrss((p->rsp + 0x34ull), p->xmm[2].f32[0]);                  /* 00018066234A: movss dword ptr [rsp + 0x34], xmm2 */
    sse_load_ss(&p->xmm[7], rdss((p->rax + 0x4ull)));            /* 000180662350: movss xmm7, dword ptr [rax + 4] */
    lf_sse_compare(&lf, p->xmm[7].f32[0], p->xmm[9].f32[0]);          /* 000180662355: comiss xmm7, xmm9 */
    sse_load_ss(&p->xmm[10], rdss((p->rax)));                    /* 000180662359: movss xmm10, dword ptr [rax] */
    wrss((p->rsp + 0x38ull), p->xmm[10].f32[0]);                 /* 00018066235E: movss dword ptr [rsp + 0x38], xmm10 */
    wrss((p->rsp + 0x3Cull), p->xmm[7].f32[0]);                  /* 000180662365: movss dword ptr [rsp + 0x3c], xmm7 */
    if (lf.cf) goto L_000180662373;                              /* 00018066236B: jb 0x180662373 */
    p->xmm[0] = p->xmm[11];                                      /* 00018066236D: movaps xmm0, xmm11 */
    goto L_000180662376;                                         /* 000180662371: jmp 0x180662376 */
L_000180662373:
    { XMM _s = p->xmm[0]; p->xmm[0].u64[0] ^= _s.u64[0]; p->xmm[0].u64[1] ^= _s.u64[1]; } /* 000180662373: xorps xmm0, xmm0 */
L_000180662376:
    lf_sse_compare(&lf, p->xmm[10].f32[0], p->xmm[9].f32[0]);         /* 000180662376: comiss xmm10, xmm9 */
    if (lf.cf) goto L_000180662382;                              /* 00018066237A: jb 0x180662382 */
    p->xmm[2] = p->xmm[13];                                      /* 00018066237C: movaps xmm2, xmm13 */
    goto L_000180662385;                                         /* 000180662380: jmp 0x180662385 */
L_000180662382:
    { XMM _s = p->xmm[2]; p->xmm[2].u64[0] ^= _s.u64[0]; p->xmm[2].u64[1] ^= _s.u64[1]; } /* 000180662382: xorps xmm2, xmm2 */
L_000180662385:
    p->xmm[2].f32[0] = p->xmm[2].f32[0] - p->xmm[5].f32[0];      /* 000180662385: subss xmm2, xmm5 */
    sse_load_ss(&p->xmm[5], rdss((p->r9 + 0x8ull)));             /* 000180662389: movss xmm5, dword ptr [r9 + 8] */
    p->xmm[0].f32[0] = p->xmm[0].f32[0] - p->xmm[5].f32[0];      /* 00018066238F: subss xmm0, xmm5 */
    SET64(p->rax, (p->rsp + 0x30ull));                           /* 000180662393: lea rax, [rsp + 0x30] */
    p->xmm[10].f32[0] = hot_mulss(p->xmm[10].f32[0], p->xmm[2].f32[0]); /* 000180662398: mulss xmm10, xmm2 */
    p->xmm[0].f32[0] = hot_mulss(p->xmm[0].f32[0], p->xmm[7].f32[0]); /* 00018066239D: mulss xmm0, xmm7 */
    p->xmm[10].f32[0] = hot_addss(p->xmm[10].f32[0], p->xmm[0].f32[0]); /* 0001806623A1: addss xmm10, xmm0 */
    lf_flags_logicz(&lf, R8L(p->rdx) & R8L(p->rdx), 1);               /* 0001806623A6: test dl, dl */
    if (lf.zf) goto L_0001806623AF;                              /* 0001806623A8: je 0x1806623af */
    { XMM _s = p->xmm[1]; p->xmm[3].u64[0] ^= _s.u64[0]; p->xmm[3].u64[1] ^= _s.u64[1]; } /* 0001806623AA: xorps xmm3, xmm1 */
    goto L_0001806623B2;                                         /* 0001806623AD: jmp 0x1806623b2 */
L_0001806623AF:
    { XMM _s = p->xmm[1]; p->xmm[4].u64[0] ^= _s.u64[0]; p->xmm[4].u64[1] ^= _s.u64[1]; } /* 0001806623AF: xorps xmm4, xmm1 */
L_0001806623B2:
    wrss((p->rsp + 0x34ull), p->xmm[3].f32[0]);                  /* 0001806623B2: movss dword ptr [rsp + 0x34], xmm3 */
    wrss((p->rsp + 0x30ull), p->xmm[4].f32[0]);                  /* 0001806623B8: movss dword ptr [rsp + 0x30], xmm4 */
    sse_load_ss(&p->xmm[14], rdss((p->rax + 0x4ull)));           /* 0001806623BE: movss xmm14, dword ptr [rax + 4] */
    lf_sse_compare(&lf, p->xmm[14].f32[0], p->xmm[9].f32[0]);         /* 0001806623C4: comiss xmm14, xmm9 */
    sse_load_ss(&p->xmm[13], rdss((p->rax)));                    /* 0001806623C8: movss xmm13, dword ptr [rax] */
    if (lf.cf) goto L_0001806623D5;                              /* 0001806623CD: jb 0x1806623d5 */
    p->xmm[1] = p->xmm[11];                                      /* 0001806623CF: movaps xmm1, xmm11 */
    goto L_0001806623D8;                                         /* 0001806623D3: jmp 0x1806623d8 */
L_0001806623D5:
    { XMM _s = p->xmm[1]; p->xmm[1].u64[0] ^= _s.u64[0]; p->xmm[1].u64[1] ^= _s.u64[1]; } /* 0001806623D5: xorps xmm1, xmm1 */
L_0001806623D8:
    lf_sse_compare(&lf, p->xmm[13].f32[0], p->xmm[9].f32[0]);         /* 0001806623D8: comiss xmm13, xmm9 */
    if (lf.cf) goto L_0001806623E4;                              /* 0001806623DC: jb 0x1806623e4 */
    p->xmm[0] = p->xmm[8];                                       /* 0001806623DE: movaps xmm0, xmm8 */
    goto L_0001806623E7;                                         /* 0001806623E2: jmp 0x1806623e7 */
L_0001806623E4:
    { XMM _s = p->xmm[0]; p->xmm[0].u64[0] ^= _s.u64[0]; p->xmm[0].u64[1] ^= _s.u64[1]; } /* 0001806623E4: xorps xmm0, xmm0 */
L_0001806623E7:
    sse_load_ss(&p->xmm[4], rdss((p->rsp + 0x38ull)));           /* 0001806623E7: movss xmm4, dword ptr [rsp + 0x38] */
    p->xmm[1].f32[0] = p->xmm[1].f32[0] - p->xmm[5].f32[0];      /* 0001806623ED: subss xmm1, xmm5 */
    sse_load_ss(&p->xmm[5], rdss((p->rsp + 0x3Cull)));           /* 0001806623F1: movss xmm5, dword ptr [rsp + 0x3c] */
    p->xmm[0].f32[0] = p->xmm[0].f32[0] - p->xmm[6].f32[0];      /* 0001806623F7: subss xmm0, xmm6 */
    p->xmm[8] = p->xmm[14];                                      /* 0001806623FB: movaps xmm8, xmm14 */
    p->xmm[8].f32[0] = hot_mulss(p->xmm[8].f32[0], p->xmm[1].f32[0]); /* 0001806623FF: mulss xmm8, xmm1 */
    p->xmm[0].f32[0] = hot_mulss(p->xmm[0].f32[0], p->xmm[13].f32[0]); /* 000180662404: mulss xmm0, xmm13 */
    p->xmm[8].f32[0] = hot_addss(p->xmm[8].f32[0], p->xmm[0].f32[0]); /* 000180662409: addss xmm8, xmm0 */
    goto L_000180662450;                                         /* 00018066240E: jmp 0x180662450 */
L_000180662410:
    sse_load_ss(&p->xmm[5], rdss((p->rbp + 0xF0ull)));           /* 000180662410: movss xmm5, dword ptr [rbp + 0xf0] */
    sse_load_ss(&p->xmm[4], rdss((p->rbp + 0xF0ull)));           /* 000180662418: movss xmm4, dword ptr [rbp + 0xf0] */
    sse_load_ss(&p->xmm[13], rdss((p->rbp + 0xF0ull)));          /* 000180662420: movss xmm13, dword ptr [rbp + 0xf0] */
    sse_load_ss(&p->xmm[10], rdss((p->rbp + 0xF0ull)));          /* 000180662429: movss xmm10, dword ptr [rbp + 0xf0] */
    sse_load_ss(&p->xmm[8], rdss((p->rbp + 0xF0ull)));           /* 000180662432: movss xmm8, dword ptr [rbp + 0xf0] */
    sse_load_ss(&p->xmm[14], rdss((p->rbp + 0xF0ull)));          /* 00018066243B: movss xmm14, dword ptr [rbp + 0xf0] */
    wrss((p->rsp + 0x3Cull), p->xmm[5].f32[0]);                  /* 000180662444: movss dword ptr [rsp + 0x3c], xmm5 */
    wrss((p->rsp + 0x38ull), p->xmm[4].f32[0]);                  /* 00018066244A: movss dword ptr [rsp + 0x38], xmm4 */
L_000180662450:
    lf_flags_sub(&lf, R32(p->rsi), rd32((p->rsp + 0x60ull)), 4);      /* 000180662450: cmp esi, dword ptr [rsp + 0x60] */
    if ((!lf.zf && (lf.sf == lf.of))) goto L_0001806627FC;       /* 000180662454: jg 0x1806627fc */
    SET64(p->rax, rd64((p->rbp + 0x110ull)));                    /* 00018066245A: mov rax, qword ptr [rbp + 0x110] */
    sse_load_ss(&p->xmm[1], rdss((p->rsp + 0x78ull)));           /* 000180662461: movss xmm1, dword ptr [rsp + 0x78] */
    sse_load_ss(&p->xmm[2], rdss((p->rsp + 0x7Cull)));           /* 000180662467: movss xmm2, dword ptr [rsp + 0x7c] */
    SET32(p->rcx, rd32((p->rsp + 0x60ull)));                     /* 00018066246D: mov ecx, dword ptr [rsp + 0x60] */
    SET64(p->rdi, (uint64_t)(int64_t)(int32_t)(R32(p->rsi)));    /* 000180662471: movsxd rdi, esi */
    wr64((p->rsp + 0x30ull), (uint64_t)(p->rdi));                /* 000180662474: mov qword ptr [rsp + 0x30], rdi */
    /* nop */                                                    /* 000180662479: nop dword ptr [rax] */
L_000180662480:
    sse_load_ss(&p->xmm[0], rdss((p->rbp + 0x108ull)));          /* 000180662480: movss xmm0, dword ptr [rbp + 0x108] */
    p->xmm[7].u64[0] = (uint32_t)(R32(p->rsi)); p->xmm[7].u64[1] = 0; /* 000180662488: movd xmm7, esi */
    { XMM _s = p->xmm[7]; p->xmm[7].f32[0] = (float)_s.i32[0]; p->xmm[7].f32[1] = (float)_s.i32[1]; p->xmm[7].f32[2] = (float)_s.i32[2]; p->xmm[7].f32[3] = (float)_s.i32[3]; } /* 00018066248C: cvtdq2ps xmm7, xmm7 */
    p->xmm[7].f32[0] = hot_mulss(p->xmm[7].f32[0], p->xmm[0].f32[0]); /* 00018066248F: mulss xmm7, xmm0 */
    p->xmm[7].f32[0] = hot_addss(p->xmm[7].f32[0], p->xmm[2].f32[0]); /* 000180662493: addss xmm7, xmm2 */
    p->xmm[0].f32[0] = hot_addss(p->xmm[0].f32[0], p->xmm[7].f32[0]); /* 000180662497: addss xmm0, xmm7 */
    lf_sse_compare(&lf, p->xmm[0].f32[0], p->xmm[1].f32[0]);          /* 00018066249B: comiss xmm0, xmm1 */
    if (lf.cf) goto L_0001806627DB;                              /* 00018066249E: jb 0x1806627db */
    lf_sse_compare(&lf, p->xmm[7].f32[0], rdss((p->rbp + (int64_t)(-84)))); /* 0001806624A4: comiss xmm7, dword ptr [rbp - 0x54] */
    if ((!lf.cf && !lf.zf)) goto L_0001806627DB;                 /* 0001806624A8: ja 0x1806627db */
    SET64(p->rdx, (uint64_t)(int64_t)(int32_t)(rd32((p->rbp + (int64_t)(-40))))); /* 0001806624AE: movsxd rdx, dword ptr [rbp - 0x28] */
    wr32((p->rsp + 0x48ull), (uint32_t)(R32(p->rdx)));           /* 0001806624B2: mov dword ptr [rsp + 0x48], edx */
    SET32(p->rcx, R32(p->rdx));                                  /* 0001806624B6: mov ecx, edx */
    lf_flags_sub(&lf, R32(p->rdx), R32(p->r14), 4);                   /* 0001806624B8: cmp edx, r14d */
    if ((!lf.zf && (lf.sf == lf.of))) goto L_0001806627D7;       /* 0001806624BB: jg 0x1806627d7 */
    sse_load_ss(&p->xmm[1], rdss((p->rbp + 0xF8ull)));           /* 0001806624C1: movss xmm1, dword ptr [rbp + 0xf8] */
    SET64(p->r14, p->rdx);                                       /* 0001806624C9: mov r14, rdx */
    sse_load_ss(&p->xmm[2], rdss((p->rsp + 0x5Cull)));           /* 0001806624CC: movss xmm2, dword ptr [rsp + 0x5c] */
    /* nop */                                                    /* 0001806624D2: nop dword ptr [rax] */
    /* nop */                                                    /* 0001806624D6: nop word ptr [rax + rax] */
L_0001806624E0:
    p->xmm[6].u64[0] = (uint32_t)(R32(p->rcx)); p->xmm[6].u64[1] = 0; /* 0001806624E0: movd xmm6, ecx */
    { XMM _s = p->xmm[6]; p->xmm[6].f32[0] = (float)_s.i32[0]; p->xmm[6].f32[1] = (float)_s.i32[1]; p->xmm[6].f32[2] = (float)_s.i32[2]; p->xmm[6].f32[3] = (float)_s.i32[3]; } /* 0001806624E4: cvtdq2ps xmm6, xmm6 */
    p->xmm[6].f32[0] = hot_mulss(p->xmm[6].f32[0], p->xmm[1].f32[0]); /* 0001806624E7: mulss xmm6, xmm1 */
    p->xmm[6].f32[0] = hot_addss(p->xmm[6].f32[0], rdss((p->rbp + (int64_t)(-68)))); /* 0001806624EB: addss xmm6, dword ptr [rbp - 0x44] */
    p->xmm[0] = p->xmm[6];                                       /* 0001806624F0: movaps xmm0, xmm6 */
    p->xmm[0].f32[0] = hot_addss(p->xmm[0].f32[0], p->xmm[1].f32[0]); /* 0001806624F3: addss xmm0, xmm1 */
    lf_sse_compare(&lf, p->xmm[0].f32[0], p->xmm[2].f32[0]);          /* 0001806624F7: comiss xmm0, xmm2 */
    if (lf.cf) goto L_00018066279F;                              /* 0001806624FA: jb 0x18066279f */
    lf_sse_compare(&lf, p->xmm[6].f32[0], rdss((p->rbp + (int64_t)(-128)))); /* 000180662500: comiss xmm6, dword ptr [rbp - 0x80] */
    if ((!lf.cf && !lf.zf)) goto L_00018066279F;                 /* 000180662504: ja 0x18066279f */
    sse_load_ss(&p->xmm[1], rdss((p->rbp + (int64_t)(-28))));    /* 00018066250A: movss xmm1, dword ptr [rbp - 0x1c] */
    p->xmm[0] = p->xmm[7];                                       /* 00018066250F: movaps xmm0, xmm7 */
    p->xmm[0].f32[0] = hot_addss(p->xmm[0].f32[0], rdss((p->rbp + (int64_t)(-24)))); /* 000180662512: addss xmm0, dword ptr [rbp - 0x18] */
    p->xmm[1].f32[0] = hot_addss(p->xmm[1].f32[0], p->xmm[6].f32[0]); /* 000180662517: addss xmm1, xmm6 */
    p->xmm[0].f32[0] = hot_mulss(p->xmm[0].f32[0], rdss((p->r15 + 0x4ull))); /* 00018066251B: mulss xmm0, dword ptr [r15 + 4] */
    p->xmm[1].f32[0] = hot_mulss(p->xmm[1].f32[0], rdss((p->r15))); /* 000180662521: mulss xmm1, dword ptr [r15] */
    p->xmm[1].f32[0] = hot_addss(p->xmm[1].f32[0], p->xmm[0].f32[0]); /* 000180662526: addss xmm1, xmm0 */
    lf_sse_compare(&lf, p->xmm[1].f32[0], p->xmm[9].f32[0]);          /* 00018066252A: comiss xmm1, xmm9 */
    if (lf.cf) goto L_000180662797;                              /* 00018066252E: jb 0x180662797 */
    sse_load_ss(&p->xmm[0], rdss((p->rsp + 0x4Cull)));           /* 000180662534: movss xmm0, dword ptr [rsp + 0x4c] */
    p->xmm[1] = p->xmm[7];                                       /* 00018066253A: movaps xmm1, xmm7 */
    p->xmm[1].f32[0] = hot_addss(p->xmm[1].f32[0], rdss((p->rbp + (int64_t)(-20)))); /* 00018066253D: addss xmm1, dword ptr [rbp - 0x14] */
    p->xmm[0].f32[0] = hot_addss(p->xmm[0].f32[0], p->xmm[6].f32[0]); /* 000180662542: addss xmm0, xmm6 */
    p->xmm[1].f32[0] = hot_mulss(p->xmm[1].f32[0], rdss((p->r12 + 0x4ull))); /* 000180662546: mulss xmm1, dword ptr [r12 + 4] */
    p->xmm[0].f32[0] = hot_mulss(p->xmm[0].f32[0], rdss((p->r12))); /* 00018066254D: mulss xmm0, dword ptr [r12] */
    p->xmm[1].f32[0] = hot_addss(p->xmm[1].f32[0], p->xmm[0].f32[0]); /* 000180662553: addss xmm1, xmm0 */
    lf_sse_compare(&lf, p->xmm[1].f32[0], p->xmm[9].f32[0]);          /* 000180662557: comiss xmm1, xmm9 */
    if (lf.cf) goto L_000180662797;                              /* 00018066255B: jb 0x180662797 */
    sse_load_ss(&p->xmm[1], rdss((p->rsp + 0x68ull)));           /* 000180662561: movss xmm1, dword ptr [rsp + 0x68] */
    p->xmm[0] = p->xmm[7];                                       /* 000180662567: movaps xmm0, xmm7 */
    p->xmm[0].f32[0] = hot_addss(p->xmm[0].f32[0], rdss((p->rsp + 0x64ull))); /* 00018066256A: addss xmm0, dword ptr [rsp + 0x64] */
    p->xmm[1].f32[0] = hot_addss(p->xmm[1].f32[0], p->xmm[6].f32[0]); /* 000180662570: addss xmm1, xmm6 */
    p->xmm[0].f32[0] = hot_mulss(p->xmm[0].f32[0], rdss((p->r13 + 0x4ull))); /* 000180662574: mulss xmm0, dword ptr [r13 + 4] */
    p->xmm[1].f32[0] = hot_mulss(p->xmm[1].f32[0], rdss((p->r13))); /* 00018066257A: mulss xmm1, dword ptr [r13] */
    p->xmm[1].f32[0] = hot_addss(p->xmm[1].f32[0], p->xmm[0].f32[0]); /* 000180662580: addss xmm1, xmm0 */
    lf_sse_compare(&lf, p->xmm[1].f32[0], p->xmm[9].f32[0]);          /* 000180662584: comiss xmm1, xmm9 */
    if (lf.cf) goto L_000180662797;                              /* 000180662588: jb 0x180662797 */
    lf_flags_sub(&lf, R32(p->r10), R32(p->r11), 4);                   /* 00018066258E: cmp r10d, r11d */
    if (!lf.zf) goto L_0001806625C0;                             /* 000180662591: jne 0x1806625c0 */
    SET64(p->r9, (uint64_t)(int64_t)(int32_t)(R32(p->r10)));     /* 000180662593: movsxd r9, r10d */
    SET64(p->r8, p->rdi);                                        /* 000180662596: mov r8, rdi */
    SET64(p->rdx, p->r14);                                       /* 000180662599: mov rdx, r14 */
    wr8((p->rsp + 0x20ull), (uint8_t)(R8L(p->rbx)));             /* 00018066259C: mov byte ptr [rsp + 0x20], bl */
    SET64(p->rcx, p->rax);                                       /* 0001806625A0: mov rcx, rax */
    push64(p, HOT_VA(0x1806625A8ull, 0x18067D7D8ull)); hot_span(p); LF_RELOAD(p); /* 0001806625A3: call 0x180638f50 */
    sse_load_ss(&p->xmm[2], rdss((p->rsp + 0x5Cull)));           /* 0001806625A8: movss xmm2, dword ptr [rsp + 0x5c] */
    SET32(p->r11, rd32((p->rbp + (int64_t)(-80))));              /* 0001806625AE: mov r11d, dword ptr [rbp - 0x50] */
    SET32(p->r10, rd32((p->rsp + 0x74ull)));                     /* 0001806625B2: mov r10d, dword ptr [rsp + 0x74] */
    SET32(p->rcx, rd32((p->rsp + 0x48ull)));                     /* 0001806625B7: mov ecx, dword ptr [rsp + 0x48] */
    goto L_000180662797;                                         /* 0001806625BB: jmp 0x180662797 */
L_0001806625C0:
    SET8L(p->rsi, 0x1u);                                         /* 0001806625C0: mov sil, 1 */
    SET32(p->rbx, R32(p->r10));                                  /* 0001806625C3: mov ebx, r10d */
    lf_flags_sub(&lf, R32(p->r10), R32(p->r11), 4);                   /* 0001806625C6: cmp r10d, r11d */
    if ((!lf.zf && (lf.sf == lf.of))) goto L_000180662790;       /* 0001806625C9: jg 0x180662790 */
    sse_load_ss(&p->xmm[1], rdss((p->rbp + 0x100ull)));          /* 0001806625CF: movss xmm1, dword ptr [rbp + 0x100] */
    SET64(p->r15, rd64((p->rsp + 0x30ull)));                     /* 0001806625D7: mov r15, qword ptr [rsp + 0x30] */
    SET32(p->r12, (rd8((p->rbp + 0xF0ull))));                    /* 0001806625DC: movzx r12d, byte ptr [rbp + 0xf0] */
    SET64(p->rdi, (uint64_t)(int64_t)(int32_t)(R32(p->r10)));    /* 0001806625E4: movsxd rdi, r10d */
    /* nop */                                                    /* 0001806625E7: nop word ptr [rax + rax] */
L_0001806625F0:
#ifdef __aarch64__
    if (hot_reject4(p)) goto L_0001806625F0;
#endif
    p->xmm[3].u64[0] = (uint32_t)(R32(p->rbx)); p->xmm[3].u64[1] = 0; /* 0001806625F0: movd xmm3, ebx */
    p->xmm[0] = p->xmm[11];                                      /* 0001806625F4: movaps xmm0, xmm11 */
    { XMM _s = p->xmm[3]; p->xmm[3].f32[0] = (float)_s.i32[0]; p->xmm[3].f32[1] = (float)_s.i32[1]; p->xmm[3].f32[2] = (float)_s.i32[2]; p->xmm[3].f32[3] = (float)_s.i32[3]; } /* 0001806625F8: cvtdq2ps xmm3, xmm3 */
    p->xmm[3].f32[0] = hot_mulss(p->xmm[3].f32[0], p->xmm[11].f32[0]); /* 0001806625FB: mulss xmm3, xmm11 */
    p->xmm[3].f32[0] = hot_addss(p->xmm[3].f32[0], rdss((p->rsp + 0x6Cull))); /* 000180662600: addss xmm3, dword ptr [rsp + 0x6c] */
    p->xmm[0].f32[0] = hot_addss(p->xmm[0].f32[0], p->xmm[3].f32[0]); /* 000180662606: addss xmm0, xmm3 */
    lf_sse_compare(&lf, p->xmm[0].f32[0], p->xmm[1].f32[0]);          /* 00018066260A: comiss xmm0, xmm1 */
    if (lf.cf) goto L_00018066275A;                              /* 00018066260D: jb 0x18066275a */
    lf_sse_compare(&lf, p->xmm[3].f32[0], rdss((p->rbp + (int64_t)(-124)))); /* 000180662613: comiss xmm3, dword ptr [rbp - 0x7c] */
    if ((!lf.cf && !lf.zf)) goto L_00018066275A;                 /* 000180662617: ja 0x18066275a */
    sse_load_ss(&p->xmm[2], rdss((p->rsp + 0x70ull)));           /* 00018066261D: movss xmm2, dword ptr [rsp + 0x70] */
    sse_load_ss(&p->xmm[0], rdss((p->rbp + (int64_t)(-120))));   /* 000180662623: movss xmm0, dword ptr [rbp - 0x78] */
    sse_load_ss(&p->xmm[1], rdss((p->rsp + 0x58ull)));           /* 000180662628: movss xmm1, dword ptr [rsp + 0x58] */
    p->xmm[2].f32[0] = hot_mulss(p->xmm[2].f32[0], p->xmm[6].f32[0]); /* 00018066262E: mulss xmm2, xmm6 */
    p->xmm[0].f32[0] = hot_mulss(p->xmm[0].f32[0], p->xmm[7].f32[0]); /* 000180662632: mulss xmm0, xmm7 */
    p->xmm[1].f32[0] = hot_mulss(p->xmm[1].f32[0], p->xmm[3].f32[0]); /* 000180662636: mulss xmm1, xmm3 */
    p->xmm[2].f32[0] = hot_addss(p->xmm[2].f32[0], p->xmm[0].f32[0]); /* 00018066263A: addss xmm2, xmm0 */
    p->xmm[2].f32[0] = hot_addss(p->xmm[2].f32[0], p->xmm[1].f32[0]); /* 00018066263E: addss xmm2, xmm1 */
    p->xmm[0] = p->xmm[2];                                       /* 000180662642: movaps xmm0, xmm2 */
    p->xmm[0].f32[0] = hot_addss(p->xmm[0].f32[0], rdss((p->rbp + (int64_t)(-36)))); /* 000180662645: addss xmm0, dword ptr [rbp - 0x24] */
    p->xmm[2].f32[0] = hot_addss(p->xmm[2].f32[0], rdss((p->rbp + (int64_t)(-32)))); /* 00018066264A: addss xmm2, dword ptr [rbp - 0x20] */
    p->xmm[0].f32[0] = hot_mulss(p->xmm[0].f32[0], p->xmm[2].f32[0]); /* 00018066264F: mulss xmm0, xmm2 */
    lf_sse_compare(&lf, p->xmm[0].f32[0], p->xmm[9].f32[0]);          /* 000180662653: comiss xmm0, xmm9 */
    if ((lf.cf || lf.zf)) goto L_000180662662;                   /* 000180662657: jbe 0x180662662 */
    lf_flags_logicz(&lf, R8L(p->rsi) & R8L(p->rsi), 1);               /* 000180662659: test sil, sil */
    if (lf.zf) goto L_000180662752;                              /* 00018066265C: je 0x180662752 */
L_000180662662:
    sse_load_ss(&p->xmm[0], rdss((p->rbp + (int64_t)(-112))));   /* 000180662662: movss xmm0, dword ptr [rbp - 0x70] */
    p->xmm[1] = p->xmm[6];                                       /* 000180662667: movaps xmm1, xmm6 */
    p->xmm[1].f32[0] = hot_mulss(p->xmm[1].f32[0], rdss((p->rbp + (int64_t)(-116)))); /* 00018066266A: mulss xmm1, dword ptr [rbp - 0x74] */
    SET8L(p->rsi, lf_flags_logicz(&lf, R8L(p->rsi) ^ R8L(p->rsi), 1)); /* 00018066266F: xor sil, sil */
    p->xmm[0].f32[0] = hot_mulss(p->xmm[0].f32[0], p->xmm[3].f32[0]); /* 000180662672: mulss xmm0, xmm3 */
    p->xmm[1].f32[0] = hot_addss(p->xmm[1].f32[0], p->xmm[0].f32[0]); /* 000180662676: addss xmm1, xmm0 */
    p->xmm[1].f32[0] = hot_addss(p->xmm[1].f32[0], rdss((p->rbp + (int64_t)(-108)))); /* 00018066267A: addss xmm1, dword ptr [rbp - 0x6c] */
    lf_sse_compare(&lf, p->xmm[1].f32[0], p->xmm[9].f32[0]);          /* 00018066267F: comiss xmm1, xmm9 */
    if (lf.cf) goto L_000180662752;                              /* 000180662683: jb 0x180662752 */
    sse_load_ss(&p->xmm[1], rdss((p->rsp + 0x54ull)));           /* 000180662689: movss xmm1, dword ptr [rsp + 0x54] */
    sse_load_ss(&p->xmm[0], rdss((p->rbp + (int64_t)(-104))));   /* 00018066268F: movss xmm0, dword ptr [rbp - 0x68] */
    p->xmm[1].f32[0] = hot_mulss(p->xmm[1].f32[0], p->xmm[3].f32[0]); /* 000180662694: mulss xmm1, xmm3 */
    p->xmm[0].f32[0] = hot_mulss(p->xmm[0].f32[0], p->xmm[6].f32[0]); /* 000180662698: mulss xmm0, xmm6 */
    p->xmm[1].f32[0] = hot_addss(p->xmm[1].f32[0], p->xmm[0].f32[0]); /* 00018066269C: addss xmm1, xmm0 */
    p->xmm[1].f32[0] = hot_addss(p->xmm[1].f32[0], p->xmm[12].f32[0]); /* 0001806626A0: addss xmm1, xmm12 */
    lf_sse_compare(&lf, p->xmm[1].f32[0], p->xmm[9].f32[0]);          /* 0001806626A5: comiss xmm1, xmm9 */
    if (lf.cf) goto L_000180662752;                              /* 0001806626A9: jb 0x180662752 */
    p->xmm[1] = p->xmm[4];                                       /* 0001806626AF: movaps xmm1, xmm4 */
    p->xmm[0] = p->xmm[5];                                       /* 0001806626B2: movaps xmm0, xmm5 */
    p->xmm[1].f32[0] = hot_mulss(p->xmm[1].f32[0], p->xmm[6].f32[0]); /* 0001806626B5: mulss xmm1, xmm6 */
    p->xmm[0].f32[0] = hot_mulss(p->xmm[0].f32[0], p->xmm[3].f32[0]); /* 0001806626B9: mulss xmm0, xmm3 */
    p->xmm[1].f32[0] = hot_addss(p->xmm[1].f32[0], p->xmm[0].f32[0]); /* 0001806626BD: addss xmm1, xmm0 */
    p->xmm[1].f32[0] = hot_addss(p->xmm[1].f32[0], p->xmm[10].f32[0]); /* 0001806626C1: addss xmm1, xmm10 */
    lf_sse_compare(&lf, p->xmm[1].f32[0], p->xmm[9].f32[0]);          /* 0001806626C6: comiss xmm1, xmm9 */
    if (lf.cf) goto L_000180662752;                              /* 0001806626CA: jb 0x180662752 */
    sse_load_ss(&p->xmm[1], rdss((p->rbp + (int64_t)(-100))));   /* 0001806626D0: movss xmm1, dword ptr [rbp - 0x64] */
    sse_load_ss(&p->xmm[0], rdss((p->rbp + (int64_t)(-96))));    /* 0001806626D5: movss xmm0, dword ptr [rbp - 0x60] */
    p->xmm[1].f32[0] = hot_mulss(p->xmm[1].f32[0], p->xmm[3].f32[0]); /* 0001806626DA: mulss xmm1, xmm3 */
    p->xmm[0].f32[0] = hot_mulss(p->xmm[0].f32[0], p->xmm[7].f32[0]); /* 0001806626DE: mulss xmm0, xmm7 */
    p->xmm[1].f32[0] = hot_addss(p->xmm[1].f32[0], p->xmm[0].f32[0]); /* 0001806626E2: addss xmm1, xmm0 */
    p->xmm[1].f32[0] = hot_addss(p->xmm[1].f32[0], p->xmm[15].f32[0]); /* 0001806626E6: addss xmm1, xmm15 */
    lf_sse_compare(&lf, p->xmm[1].f32[0], p->xmm[9].f32[0]);          /* 0001806626EB: comiss xmm1, xmm9 */
    if (lf.cf) goto L_000180662752;                              /* 0001806626EF: jb 0x180662752 */
    sse_load_ss(&p->xmm[0], rdss((p->rbp + (int64_t)(-88))));    /* 0001806626F1: movss xmm0, dword ptr [rbp - 0x58] */
    p->xmm[1] = p->xmm[3];                                       /* 0001806626F6: movaps xmm1, xmm3 */
    p->xmm[1].f32[0] = hot_mulss(p->xmm[1].f32[0], rdss((p->rbp + (int64_t)(-92)))); /* 0001806626F9: mulss xmm1, dword ptr [rbp - 0x5c] */
    p->xmm[0].f32[0] = hot_mulss(p->xmm[0].f32[0], p->xmm[7].f32[0]); /* 0001806626FE: mulss xmm0, xmm7 */
    p->xmm[1].f32[0] = hot_addss(p->xmm[1].f32[0], p->xmm[0].f32[0]); /* 000180662702: addss xmm1, xmm0 */
    p->xmm[1].f32[0] = hot_addss(p->xmm[1].f32[0], rdss((p->rsp + 0x40ull))); /* 000180662706: addss xmm1, dword ptr [rsp + 0x40] */
    lf_sse_compare(&lf, p->xmm[1].f32[0], p->xmm[9].f32[0]);          /* 00018066270C: comiss xmm1, xmm9 */
    if (lf.cf) goto L_000180662752;                              /* 000180662710: jb 0x180662752 */
    p->xmm[1] = p->xmm[7];                                       /* 000180662712: movaps xmm1, xmm7 */
    p->xmm[0] = p->xmm[14];                                      /* 000180662715: movaps xmm0, xmm14 */
    p->xmm[1].f32[0] = hot_mulss(p->xmm[1].f32[0], p->xmm[13].f32[0]); /* 000180662719: mulss xmm1, xmm13 */
    p->xmm[0].f32[0] = hot_mulss(p->xmm[0].f32[0], p->xmm[3].f32[0]); /* 00018066271E: mulss xmm0, xmm3 */
    p->xmm[1].f32[0] = hot_addss(p->xmm[1].f32[0], p->xmm[0].f32[0]); /* 000180662722: addss xmm1, xmm0 */
    p->xmm[1].f32[0] = hot_addss(p->xmm[1].f32[0], p->xmm[8].f32[0]); /* 000180662726: addss xmm1, xmm8 */
    lf_sse_compare(&lf, p->xmm[1].f32[0], p->xmm[9].f32[0]);          /* 00018066272B: comiss xmm1, xmm9 */
    if (lf.cf) goto L_000180662752;                              /* 00018066272F: jb 0x180662752 */
    SET64(p->r9, p->rdi);                                        /* 000180662731: mov r9, rdi */
    wr8((p->rsp + 0x20ull), (uint8_t)(R8L(p->r12)));             /* 000180662734: mov byte ptr [rsp + 0x20], r12b */
    SET64(p->r8, p->r15);                                        /* 000180662739: mov r8, r15 */
    SET64(p->rdx, p->r14);                                       /* 00018066273C: mov rdx, r14 */
    SET64(p->rcx, p->rax);                                       /* 00018066273F: mov rcx, rax */
    push64(p, HOT_VA(0x180662747ull, 0x18067D977ull)); hot_span(p); LF_RELOAD(p); /* 000180662742: call 0x180638f50 */
    SET32(p->r11, rd32((p->rbp + (int64_t)(-80))));              /* 000180662747: mov r11d, dword ptr [rbp - 0x50] */
    SET64(p->rax, rd64((p->rbp + 0x110ull)));                    /* 00018066274B: mov rax, qword ptr [rbp + 0x110] */
L_000180662752:
    sse_load_ss(&p->xmm[1], rdss((p->rbp + 0x100ull)));          /* 000180662752: movss xmm1, dword ptr [rbp + 0x100] */
L_00018066275A:
    sse_load_ss(&p->xmm[4], rdss((p->rsp + 0x38ull)));           /* 00018066275A: movss xmm4, dword ptr [rsp + 0x38] */
    SET32(p->rbx, lf_flags_incs(&lf, R32(p->rbx), 4));                /* 000180662760: inc ebx */
    sse_load_ss(&p->xmm[5], rdss((p->rsp + 0x3Cull)));           /* 000180662762: movss xmm5, dword ptr [rsp + 0x3c] */
    SET64(p->rdi, lf_flags_incs(&lf, p->rdi, 8));                     /* 000180662768: inc rdi */
    lf_flags_sub(&lf, R32(p->rbx), R32(p->r11), 4);                   /* 00018066276B: cmp ebx, r11d */
    if ((lf.zf || (lf.sf != lf.of))) goto L_0001806625F0;        /* 00018066276E: jle 0x1806625f0 */
    sse_load_ss(&p->xmm[2], rdss((p->rsp + 0x5Cull)));           /* 000180662774: movss xmm2, dword ptr [rsp + 0x5c] */
    SET64(p->r15, rd64((p->rbp + (int64_t)(-16))));              /* 00018066277A: mov r15, qword ptr [rbp - 0x10] */
    SET64(p->r12, rd64((p->rbp + (int64_t)(-8))));               /* 00018066277E: mov r12, qword ptr [rbp - 8] */
    SET64(p->rdi, rd64((p->rsp + 0x30ull)));                     /* 000180662782: mov rdi, qword ptr [rsp + 0x30] */
    SET32(p->r10, rd32((p->rsp + 0x74ull)));                     /* 000180662787: mov r10d, dword ptr [rsp + 0x74] */
    SET32(p->rcx, rd32((p->rsp + 0x48ull)));                     /* 00018066278C: mov ecx, dword ptr [rsp + 0x48] */
L_000180662790:
    SET32(p->rbx, (rd8((p->rbp + 0xF0ull))));                    /* 000180662790: movzx ebx, byte ptr [rbp + 0xf0] */
L_000180662797:
    sse_load_ss(&p->xmm[1], rdss((p->rbp + 0xF8ull)));           /* 000180662797: movss xmm1, dword ptr [rbp + 0xf8] */
L_00018066279F:
    sse_load_ss(&p->xmm[4], rdss((p->rsp + 0x38ull)));           /* 00018066279F: movss xmm4, dword ptr [rsp + 0x38] */
    SET32(p->rcx, lf_flags_incs(&lf, R32(p->rcx), 4));                /* 0001806627A5: inc ecx */
    sse_load_ss(&p->xmm[5], rdss((p->rsp + 0x3Cull)));           /* 0001806627A7: movss xmm5, dword ptr [rsp + 0x3c] */
    SET64(p->r14, lf_flags_incs(&lf, p->r14, 8));                     /* 0001806627AD: inc r14 */
    SET64(p->rax, rd64((p->rbp + 0x110ull)));                    /* 0001806627B0: mov rax, qword ptr [rbp + 0x110] */
    wr32((p->rsp + 0x48ull), (uint32_t)(R32(p->rcx)));           /* 0001806627B7: mov dword ptr [rsp + 0x48], ecx */
    lf_flags_sub(&lf, R32(p->rcx), rd32((p->rbp + (int64_t)(-76))), 4); /* 0001806627BB: cmp ecx, dword ptr [rbp - 0x4c] */
    if ((lf.zf || (lf.sf != lf.of))) goto L_0001806624E0;        /* 0001806627BE: jle 0x1806624e0 */
    sse_load_ss(&p->xmm[1], rdss((p->rsp + 0x78ull)));           /* 0001806627C4: movss xmm1, dword ptr [rsp + 0x78] */
    sse_load_ss(&p->xmm[2], rdss((p->rsp + 0x7Cull)));           /* 0001806627CA: movss xmm2, dword ptr [rsp + 0x7c] */
    SET32(p->r14, rd32((p->rbp + (int64_t)(-76))));              /* 0001806627D0: mov r14d, dword ptr [rbp - 0x4c] */
    SET32(p->rsi, rd32((p->rbp + (int64_t)(-72))));              /* 0001806627D4: mov esi, dword ptr [rbp - 0x48] */
L_0001806627D7:
    SET32(p->rcx, rd32((p->rsp + 0x60ull)));                     /* 0001806627D7: mov ecx, dword ptr [rsp + 0x60] */
L_0001806627DB:
    sse_load_ss(&p->xmm[4], rdss((p->rsp + 0x38ull)));           /* 0001806627DB: movss xmm4, dword ptr [rsp + 0x38] */
    SET32(p->rsi, lf_flags_incs(&lf, R32(p->rsi), 4));                /* 0001806627E1: inc esi */
    sse_load_ss(&p->xmm[5], rdss((p->rsp + 0x3Cull)));           /* 0001806627E3: movss xmm5, dword ptr [rsp + 0x3c] */
    SET64(p->rdi, lf_flags_incs(&lf, p->rdi, 8));                     /* 0001806627E9: inc rdi */
    wr32((p->rbp + (int64_t)(-72)), (uint32_t)(R32(p->rsi)));    /* 0001806627EC: mov dword ptr [rbp - 0x48], esi */
    wr64((p->rsp + 0x30ull), (uint64_t)(p->rdi));                /* 0001806627EF: mov qword ptr [rsp + 0x30], rdi */
    lf_flags_sub(&lf, R32(p->rsi), R32(p->rcx), 4);                   /* 0001806627F4: cmp esi, ecx */
    if ((lf.zf || (lf.sf != lf.of))) goto L_000180662480;        /* 0001806627F6: jle 0x180662480 */
L_0001806627FC:
    SET64(p->r15, rd64((p->rsp + 0x1A8ull)));                    /* 0001806627FC: mov r15, qword ptr [rsp + 0x1a8] */
    SET64(p->r14, rd64((p->rsp + 0x1B0ull)));                    /* 000180662804: mov r14, qword ptr [rsp + 0x1b0] */
    SET64(p->r13, rd64((p->rsp + 0x1B8ull)));                    /* 00018066280C: mov r13, qword ptr [rsp + 0x1b8] */
    SET64(p->r12, rd64((p->rsp + 0x1C0ull)));                    /* 000180662814: mov r12, qword ptr [rsp + 0x1c0] */
    SET64(p->rdi, rd64((p->rsp + 0x1C8ull)));                    /* 00018066281C: mov rdi, qword ptr [rsp + 0x1c8] */
    SET64(p->rsi, rd64((p->rsp + 0x1D0ull)));                    /* 000180662824: mov rsi, qword ptr [rsp + 0x1d0] */
    SET64(p->rbx, rd64((p->rsp + 0x1D8ull)));                    /* 00018066282C: mov rbx, qword ptr [rsp + 0x1d8] */
    p->xmm[14] = rdxm((p->rsp + 0x110ull));                      /* 000180662834: movaps xmm14, xmmword ptr [rsp + 0x110] */
    /* extent ends mid-function: fall through */
    goto L_00018066283D;
L_00018066283D:;
    p->rip = HOT_VA(0x18066283Dull, 0x18067DA6Dull);
    SET64(p->r11, (p->rsp + 0x1E0ull));                          /* 00018066283D: lea r11, [rsp + 0x1e0] */
    p->xmm[6] = rdxm((p->r11 + (int64_t)(-80)));                 /* 000180662845: movaps xmm6, xmmword ptr [r11 - 0x50] */
    p->xmm[7] = rdxm((p->r11 + (int64_t)(-96)));                 /* 00018066284A: movaps xmm7, xmmword ptr [r11 - 0x60] */
    p->xmm[8] = rdxm((p->r11 + (int64_t)(-112)));                /* 00018066284F: movaps xmm8, xmmword ptr [r11 - 0x70] */
    p->xmm[9] = rdxm((p->r11 + (int64_t)(-128)));                /* 000180662854: movaps xmm9, xmmword ptr [r11 - 0x80] */
    p->xmm[10] = rdxm((p->r11 + (int64_t)(-144)));               /* 000180662859: movaps xmm10, xmmword ptr [r11 - 0x90] */
    p->xmm[11] = rdxm((p->r11 + (int64_t)(-160)));               /* 000180662861: movaps xmm11, xmmword ptr [r11 - 0xa0] */
    p->xmm[12] = rdxm((p->r11 + (int64_t)(-176)));               /* 000180662869: movaps xmm12, xmmword ptr [r11 - 0xb0] */
    p->xmm[13] = rdxm((p->r11 + (int64_t)(-192)));               /* 000180662871: movaps xmm13, xmmword ptr [r11 - 0xc0] */
    p->xmm[15] = rdxm((p->r11 + (int64_t)(-224)));               /* 000180662879: movaps xmm15, xmmword ptr [r11 - 0xe0] */
    SET64(p->rsp, p->r11);                                       /* 000180662881: mov rsp, r11 */
    SET64(p->rbp, pop64(p));                                     /* 000180662884: pop rbp */
    p->rsp += 8; goto hot_done;                                         /* 000180662885: ret  */
hot_done:
    *guest = state;
}

static void hot_dsp(CPU *guest) {
    CPU state = *guest;
    CPU *restrict p = &state;
    LF_DECL(p);
    const uint64_t top = guest->rsp;
    const uint64_t low = top - 0x1f8u;
    const uint64_t bytes = (uint64_t)(uint32_t)guest->r9 * 4u;
    if (hot_overlap(low, 0x220u, guest->rcx, 0x158u) ||
        hot_overlap(low, 0x220u, guest->rdx, bytes) ||
        hot_overlap(low, 0x220u, guest->r8, bytes)) {
        hot_raw(HOT_DSP_ENTRY)(guest); return;
    }
    _Alignas(16) unsigned char frame[0x220];
    memcpy(frame, (void *)(uintptr_t)low, sizeof frame);
    p->rsp = (uintptr_t)frame + 0x1f8u;
L_000181AC1E40:;
    p->rip = HOT_VA(0x181AC1E40ull, 0x181BF10B0ull);
    SET64(p->r11, p->rsp);                                       /* 000181AC1E40: mov r11, rsp */
    push64(p, p->rbp);                                           /* 000181AC1E43: push rbp */
    SET64(p->rbp, (p->r11 + (int64_t)(-248)));                   /* 000181AC1E44: lea rbp, [r11 - 0xf8] */
    SET64(p->rsp, lf_flags_sub(&lf, p->rsp, 0x1F0ull, 8));            /* 000181AC1E4B: sub rsp, 0x1f0 */
    SET32(p->rax, rd32((p->rcx + 0x18ull)));                     /* 000181AC1E52: mov eax, dword ptr [rcx + 0x18] */
    wr32((p->rbp + (int64_t)(-72)), (uint32_t)(R32(p->rax)));    /* 000181AC1E55: mov dword ptr [rbp - 0x48], eax */
    SET32(p->rax, rd32((p->rcx + 0x2Cull)));                     /* 000181AC1E58: mov eax, dword ptr [rcx + 0x2c] */
    wr32((p->rbp + (int64_t)(-48)), (uint32_t)(R32(p->rax)));    /* 000181AC1E5B: mov dword ptr [rbp - 0x30], eax */
    SET32(p->rax, rd32((p->rcx + 0x40ull)));                     /* 000181AC1E5E: mov eax, dword ptr [rcx + 0x40] */
    wrxm((p->r11 + (int64_t)(-24)), p->xmm[6]);                  /* 000181AC1E61: movaps xmmword ptr [r11 - 0x18], xmm6 */
    wr32((p->rbp + (int64_t)(-24)), (uint32_t)(R32(p->rax)));    /* 000181AC1E66: mov dword ptr [rbp - 0x18], eax */
    SET32(p->rax, rd32((p->rcx + 0x54ull)));                     /* 000181AC1E69: mov eax, dword ptr [rcx + 0x54] */
    wr32((p->rbp), (uint32_t)(R32(p->rax)));                     /* 000181AC1E6C: mov dword ptr [rbp], eax */
    SET32(p->rax, rd32((p->rcx + 0x68ull)));                     /* 000181AC1E6F: mov eax, dword ptr [rcx + 0x68] */
    wrxm((p->r11 + (int64_t)(-40)), p->xmm[7]);                  /* 000181AC1E72: movaps xmmword ptr [r11 - 0x28], xmm7 */
    wr32((p->rbp + 0x18ull), (uint32_t)(R32(p->rax)));           /* 000181AC1E77: mov dword ptr [rbp + 0x18], eax */
    SET32(p->rax, rd32((p->rcx + 0x7Cull)));                     /* 000181AC1E7A: mov eax, dword ptr [rcx + 0x7c] */
    wrxm((p->r11 + (int64_t)(-56)), p->xmm[8]);                  /* 000181AC1E7D: movaps xmmword ptr [r11 - 0x38], xmm8 */
    sse_load_ss(&p->xmm[8], rdss((p->rcx + 0x98ull)));           /* 000181AC1E82: movss xmm8, dword ptr [rcx + 0x98] */
    wr32((p->rbp + 0x30ull), (uint32_t)(R32(p->rax)));           /* 000181AC1E8B: mov dword ptr [rbp + 0x30], eax */
    SET32(p->rax, rd32((p->rcx + 0x90ull)));                     /* 000181AC1E8E: mov eax, dword ptr [rcx + 0x90] */
    wrxm((p->r11 + (int64_t)(-72)), p->xmm[9]);                  /* 000181AC1E94: movaps xmmword ptr [r11 - 0x48], xmm9 */
    sse_load_ss(&p->xmm[9], rdss((p->rcx + 0x9Cull)));           /* 000181AC1E99: movss xmm9, dword ptr [rcx + 0x9c] */
    wr32((p->rbp + 0x48ull), (uint32_t)(R32(p->rax)));           /* 000181AC1EA2: mov dword ptr [rbp + 0x48], eax */
    p->xmm[0] = rdxm((p->rcx + 0x8ull));                         /* 000181AC1EA5: movups xmm0, xmmword ptr [rcx + 8] */
    wrxm((p->rbp + (int64_t)(-88)), p->xmm[0]);                  /* 000181AC1EA9: movups xmmword ptr [rbp - 0x58], xmm0 */
    p->xmm[0] = rdxm((p->rcx + 0xB4ull));                        /* 000181AC1EAD: movups xmm0, xmmword ptr [rcx + 0xb4] */
    p->xmm[1] = p->xmm[0];                                       /* 000181AC1EB4: movups xmm1, xmm0 */
    wrxm((p->rsp + 0x30ull), p->xmm[0]);                         /* 000181AC1EB7: movups xmmword ptr [rsp + 0x30], xmm0 */
    p->xmm[0] = rdxm((p->rcx + 0x1Cull));                        /* 000181AC1EBC: movups xmm0, xmmword ptr [rcx + 0x1c] */
    wrxm((p->rbp + (int64_t)(-64)), p->xmm[0]);                  /* 000181AC1EC0: movups xmmword ptr [rbp - 0x40], xmm0 */
    p->xmm[0] = rdxm((p->rcx + 0xCCull));                        /* 000181AC1EC4: movups xmm0, xmmword ptr [rcx + 0xcc] */
    p->xmm[2] = p->xmm[0];                                       /* 000181AC1ECB: movups xmm2, xmm0 */
    wrxm((p->rsp + 0x40ull), p->xmm[0]);                         /* 000181AC1ECE: movups xmmword ptr [rsp + 0x40], xmm0 */
    p->xmm[0] = rdxm((p->rcx + 0x30ull));                        /* 000181AC1ED3: movups xmm0, xmmword ptr [rcx + 0x30] */
    wrxm((p->rbp + (int64_t)(-40)), p->xmm[0]);                  /* 000181AC1ED7: movups xmmword ptr [rbp - 0x28], xmm0 */
    p->xmm[0] = rdxm((p->rcx + 0xE4ull));                        /* 000181AC1EDB: movups xmm0, xmmword ptr [rcx + 0xe4] */
    p->xmm[3] = p->xmm[0];                                       /* 000181AC1EE2: movups xmm3, xmm0 */
    wrxm((p->rsp + 0x50ull), p->xmm[0]);                         /* 000181AC1EE5: movups xmmword ptr [rsp + 0x50], xmm0 */
    p->xmm[0] = rdxm((p->rcx + 0x44ull));                        /* 000181AC1EEA: movups xmm0, xmmword ptr [rcx + 0x44] */
    wrxm((p->rbp + (int64_t)(-16)), p->xmm[0]);                  /* 000181AC1EEE: movups xmmword ptr [rbp - 0x10], xmm0 */
    p->xmm[0] = rdxm((p->rcx + 0xFCull));                        /* 000181AC1EF2: movups xmm0, xmmword ptr [rcx + 0xfc] */
    p->xmm[4] = p->xmm[0];                                       /* 000181AC1EF9: movups xmm4, xmm0 */
    wrxm((p->rsp + 0x60ull), p->xmm[0]);                         /* 000181AC1EFC: movups xmmword ptr [rsp + 0x60], xmm0 */
    p->xmm[0] = rdxm((p->rcx + 0x58ull));                        /* 000181AC1F01: movups xmm0, xmmword ptr [rcx + 0x58] */
    wrxm((p->rbp + 0x8ull), p->xmm[0]);                          /* 000181AC1F05: movups xmmword ptr [rbp + 8], xmm0 */
    p->xmm[0] = rdxm((p->rcx + 0x114ull));                       /* 000181AC1F09: movups xmm0, xmmword ptr [rcx + 0x114] */
    p->xmm[5] = p->xmm[0];                                       /* 000181AC1F10: movups xmm5, xmm0 */
    wrxm((p->rsp + 0x70ull), p->xmm[0]);                         /* 000181AC1F13: movups xmmword ptr [rsp + 0x70], xmm0 */
    p->xmm[0] = rdxm((p->rcx + 0x6Cull));                        /* 000181AC1F18: movups xmm0, xmmword ptr [rcx + 0x6c] */
    wrxm((p->rbp + 0x20ull), p->xmm[0]);                         /* 000181AC1F1C: movups xmmword ptr [rbp + 0x20], xmm0 */
    p->xmm[0] = rdxm((p->rcx + 0x12Cull));                       /* 000181AC1F20: movups xmm0, xmmword ptr [rcx + 0x12c] */
    p->xmm[6] = p->xmm[0];                                       /* 000181AC1F27: movups xmm6, xmm0 */
    wrxm((p->rbp + (int64_t)(-128)), p->xmm[0]);                 /* 000181AC1F2A: movups xmmword ptr [rbp - 0x80], xmm0 */
    p->xmm[0] = rdxm((p->rcx + 0x80ull));                        /* 000181AC1F2E: movups xmm0, xmmword ptr [rcx + 0x80] */
    wrxm((p->rbp + 0x38ull), p->xmm[0]);                         /* 000181AC1F35: movups xmmword ptr [rbp + 0x38], xmm0 */
    p->xmm[0] = rdxm((p->rcx + 0x144ull));                       /* 000181AC1F39: movups xmm0, xmmword ptr [rcx + 0x144] */
    p->xmm[7] = p->xmm[0];                                       /* 000181AC1F40: movups xmm7, xmm0 */
    wrxm((p->rbp + (int64_t)(-112)), p->xmm[0]);                 /* 000181AC1F43: movups xmmword ptr [rbp - 0x70], xmm0 */
    lf_flags_logicz(&lf, R32(p->r9) & R32(p->r9), 4);                 /* 000181AC1F47: test r9d, r9d */
    if (lf.zf) { goto L_000181AC23FF; }          /* 000181AC1F4A: je 0x181ac23ff */
    sse_load_ss(&p->xmm[1], rdss((p->rsp + 0x34ull)));           /* 000181AC1F50: movss xmm1, dword ptr [rsp + 0x34] */
    SET64(p->rdx, lf_flags_sub(&lf, p->rdx, p->r8, 8));               /* 000181AC1F56: sub rdx, r8 */
    sse_load_ss(&p->xmm[0], rdss((p->rsp + 0x4Cull)));           /* 000181AC1F59: movss xmm0, dword ptr [rsp + 0x4c] */
    sse_load_ss(&p->xmm[4], rdss((p->rbp + (int64_t)(-72))));    /* 000181AC1F5F: movss xmm4, dword ptr [rbp - 0x48] */
    sse_load_ss(&p->xmm[5], rdss((p->rbp + (int64_t)(-76))));    /* 000181AC1F64: movss xmm5, dword ptr [rbp - 0x4c] */
    sse_load_ss(&p->xmm[6], rdss((p->rbp + (int64_t)(-80))));    /* 000181AC1F69: movss xmm6, dword ptr [rbp - 0x50] */
    sse_load_ss(&p->xmm[7], rdss((p->rbp + (int64_t)(-84))));    /* 000181AC1F6E: movss xmm7, dword ptr [rbp - 0x54] */
    sse_load_ss(&p->xmm[2], rdss((p->rsp + 0x3Cull)));           /* 000181AC1F73: movss xmm2, dword ptr [rsp + 0x3c] */
    wrss((p->rbp + 0x118ull), p->xmm[1].f32[0]);                 /* 000181AC1F79: movss dword ptr [rbp + 0x118], xmm1 */
    sse_load_ss(&p->xmm[1], rdss((p->rsp + 0x44ull)));           /* 000181AC1F81: movss xmm1, dword ptr [rsp + 0x44] */
    /* extent ends mid-function: fall through */
    goto L_000181AC1F87;
L_000181AC1F87:;
    p->rip = HOT_VA(0x181AC1F87ull, 0x181BF11F7ull);
    wrxm((p->r11 + (int64_t)(-88)), p->xmm[10]);                 /* 000181AC1F87: movaps xmmword ptr [r11 - 0x58], xmm10 */
    sse_load_ss(&p->xmm[10], rdss((p->rbp + (int64_t)(-88))));   /* 000181AC1F8C: movss xmm10, dword ptr [rbp - 0x58] */
    wrss((p->rbp + 0x100ull), p->xmm[1].f32[0]);                 /* 000181AC1F92: movss dword ptr [rbp + 0x100], xmm1 */
    sse_load_ss(&p->xmm[1], rdss((p->rsp + 0x54ull)));           /* 000181AC1F9A: movss xmm1, dword ptr [rsp + 0x54] */
    wrss((p->rsp), p->xmm[0].f32[0]);                            /* 000181AC1FA0: movss dword ptr [rsp], xmm0 */
    sse_load_ss(&p->xmm[0], rdss((p->rsp + 0x5Cull)));           /* 000181AC1FA5: movss xmm0, dword ptr [rsp + 0x5c] */
    wrxm((p->r11 + (int64_t)(-104)), p->xmm[11]);                /* 000181AC1FAB: movaps xmmword ptr [r11 - 0x68], xmm11 */
    sse_load_ss(&p->xmm[11], rdss((p->rbp + (int64_t)(-48))));   /* 000181AC1FB0: movss xmm11, dword ptr [rbp - 0x30] */
    wrss((p->rsp + 0x4ull), p->xmm[1].f32[0]);                   /* 000181AC1FB6: movss dword ptr [rsp + 4], xmm1 */
    sse_load_ss(&p->xmm[1], rdss((p->rsp + 0x64ull)));           /* 000181AC1FBC: movss xmm1, dword ptr [rsp + 0x64] */
    wrss((p->rsp + 0x8ull), p->xmm[0].f32[0]);                   /* 000181AC1FC2: movss dword ptr [rsp + 8], xmm0 */
    sse_load_ss(&p->xmm[0], rdss((p->rsp + 0x6Cull)));           /* 000181AC1FC8: movss xmm0, dword ptr [rsp + 0x6c] */
    wrxm((p->r11 + (int64_t)(-120)), p->xmm[12]);                /* 000181AC1FCE: movaps xmmword ptr [r11 - 0x78], xmm12 */
    sse_load_ss(&p->xmm[12], rdss((p->rbp + (int64_t)(-52))));   /* 000181AC1FD3: movss xmm12, dword ptr [rbp - 0x34] */
    wrss((p->rsp + 0xCull), p->xmm[1].f32[0]);                   /* 000181AC1FD9: movss dword ptr [rsp + 0xc], xmm1 */
    sse_load_ss(&p->xmm[1], rdss((p->rsp + 0x74ull)));           /* 000181AC1FDF: movss xmm1, dword ptr [rsp + 0x74] */
    wrss((p->rsp + 0x10ull), p->xmm[0].f32[0]);                  /* 000181AC1FE5: movss dword ptr [rsp + 0x10], xmm0 */
    sse_load_ss(&p->xmm[0], rdss((p->rsp + 0x7Cull)));           /* 000181AC1FEB: movss xmm0, dword ptr [rsp + 0x7c] */
    wrxm((p->r11 + (int64_t)(-136)), p->xmm[13]);                /* 000181AC1FF1: movaps xmmword ptr [r11 - 0x88], xmm13 */
    sse_load_ss(&p->xmm[13], rdss((p->rbp + (int64_t)(-56))));   /* 000181AC1FF9: movss xmm13, dword ptr [rbp - 0x38] */
    wrss((p->rsp + 0x14ull), p->xmm[1].f32[0]);                  /* 000181AC1FFF: movss dword ptr [rsp + 0x14], xmm1 */
    sse_load_ss(&p->xmm[1], rdss((p->rbp + (int64_t)(-124))));   /* 000181AC2005: movss xmm1, dword ptr [rbp - 0x7c] */
    wrss((p->rsp + 0x18ull), p->xmm[0].f32[0]);                  /* 000181AC200A: movss dword ptr [rsp + 0x18], xmm0 */
    sse_load_ss(&p->xmm[0], rdss((p->rbp + (int64_t)(-116))));   /* 000181AC2010: movss xmm0, dword ptr [rbp - 0x74] */
    wrxm((p->r11 + (int64_t)(-152)), p->xmm[14]);                /* 000181AC2015: movaps xmmword ptr [r11 - 0x98], xmm14 */
    sse_load_ss(&p->xmm[14], rdss((p->rbp + (int64_t)(-60))));   /* 000181AC201D: movss xmm14, dword ptr [rbp - 0x3c] */
    wrss((p->rsp + 0x1Cull), p->xmm[1].f32[0]);                  /* 000181AC2023: movss dword ptr [rsp + 0x1c], xmm1 */
    sse_load_ss(&p->xmm[1], rdss((p->rbp + (int64_t)(-108))));   /* 000181AC2029: movss xmm1, dword ptr [rbp - 0x6c] */
    wrss((p->rsp + 0x20ull), p->xmm[0].f32[0]);                  /* 000181AC202E: movss dword ptr [rsp + 0x20], xmm0 */
    sse_load_ss(&p->xmm[0], rdss((p->rbp + (int64_t)(-100))));   /* 000181AC2034: movss xmm0, dword ptr [rbp - 0x64] */
    wrxm((p->r11 + (int64_t)(-168)), p->xmm[15]);                /* 000181AC2039: movaps xmmword ptr [r11 - 0xa8], xmm15 */
    sse_load_ss(&p->xmm[15], rdss((p->rbp + (int64_t)(-64))));   /* 000181AC2041: movss xmm15, dword ptr [rbp - 0x40] */
    wrss((p->rsp + 0x24ull), p->xmm[1].f32[0]);                  /* 000181AC2047: movss dword ptr [rsp + 0x24], xmm1 */
    wrss((p->rsp + 0x28ull), p->xmm[0].f32[0]);                  /* 000181AC204D: movss dword ptr [rsp + 0x28], xmm0 */
    /* nop */                                                    /* 000181AC2053: nop dword ptr [rax] */
    /* nop */                                                    /* 000181AC2057: nop word ptr [rax + rax] */
L_000181AC2060:
    sse_load_ss(&p->xmm[1], rdss((p->rsp + 0x30ull)));           /* 000181AC2060: movss xmm1, dword ptr [rsp + 0x30] */
    p->xmm[0] = p->xmm[10];                                      /* 000181AC2066: movaps xmm0, xmm10 */
    sse_load_ss(&p->xmm[3], rdss((p->rdx + p->r8*1)));           /* 000181AC206A: movss xmm3, dword ptr [rdx + r8] */
    p->xmm[0].f32[0] = hot_mulss(p->xmm[0].f32[0], p->xmm[3].f32[0]); /* 000181AC2070: mulss xmm0, xmm3 */
    p->xmm[2].f32[0] = hot_mulss(p->xmm[2].f32[0], p->xmm[4].f32[0]); /* 000181AC2074: mulss xmm2, xmm4 */
    p->xmm[1].f32[0] = hot_mulss(p->xmm[1].f32[0], p->xmm[7].f32[0]); /* 000181AC2078: mulss xmm1, xmm7 */
    p->xmm[1].f32[0] = hot_addss(p->xmm[1].f32[0], p->xmm[0].f32[0]); /* 000181AC207C: addss xmm1, xmm0 */
    sse_load_ss(&p->xmm[0], rdss((p->rbp + 0x118ull)));          /* 000181AC2080: movss xmm0, dword ptr [rbp + 0x118] */
    p->xmm[0].f32[0] = hot_mulss(p->xmm[0].f32[0], p->xmm[6].f32[0]); /* 000181AC2088: mulss xmm0, xmm6 */
    p->xmm[1].f32[0] = hot_addss(p->xmm[1].f32[0], p->xmm[0].f32[0]); /* 000181AC208C: addss xmm1, xmm0 */
    sse_load_ss(&p->xmm[0], rdss((p->rsp + 0x38ull)));           /* 000181AC2090: movss xmm0, dword ptr [rsp + 0x38] */
    p->xmm[0].f32[0] = hot_mulss(p->xmm[0].f32[0], p->xmm[5].f32[0]); /* 000181AC2096: mulss xmm0, xmm5 */
    p->xmm[1].f32[0] = p->xmm[1].f32[0] - p->xmm[0].f32[0];      /* 000181AC209A: subss xmm1, xmm0 */
    sse_load_ss(&p->xmm[0], rdss((p->rsp + 0x30ull)));           /* 000181AC209E: movss xmm0, dword ptr [rsp + 0x30] */
    wrss((p->rbp + 0x118ull), p->xmm[0].f32[0]);                 /* 000181AC20A4: movss dword ptr [rbp + 0x118], xmm0 */
    wrss((p->rsp + 0x34ull), p->xmm[0].f32[0]);                  /* 000181AC20AC: movss dword ptr [rsp + 0x34], xmm0 */
    sse_load_ss(&p->xmm[0], rdss((p->rsp + 0x38ull)));           /* 000181AC20B2: movss xmm0, dword ptr [rsp + 0x38] */
    wrss((p->rbp + (int64_t)(-96)), p->xmm[0].f32[0]);           /* 000181AC20B8: movss dword ptr [rbp - 0x60], xmm0 */
    wrss((p->rsp + 0x3Cull), p->xmm[0].f32[0]);                  /* 000181AC20BD: movss dword ptr [rsp + 0x3c], xmm0 */
    p->xmm[1].f32[0] = p->xmm[1].f32[0] - p->xmm[2].f32[0];      /* 000181AC20C3: subss xmm1, xmm2 */
    sse_load_ss(&p->xmm[2], rdss((p->rsp + 0x40ull)));           /* 000181AC20C7: movss xmm2, dword ptr [rsp + 0x40] */
    p->xmm[0] = p->xmm[15];                                      /* 000181AC20CD: movaps xmm0, xmm15 */
    p->xmm[2].f32[0] = hot_mulss(p->xmm[2].f32[0], p->xmm[14].f32[0]); /* 000181AC20D1: mulss xmm2, xmm14 */
    wrss((p->rsp + 0x30ull), p->xmm[3].f32[0]);                  /* 000181AC20D6: movss dword ptr [rsp + 0x30], xmm3 */
    p->xmm[0].f32[0] = hot_mulss(p->xmm[0].f32[0], p->xmm[1].f32[0]); /* 000181AC20DC: mulss xmm0, xmm1 */
    wrss((p->rsp + 0x38ull), p->xmm[1].f32[0]);                  /* 000181AC20E0: movss dword ptr [rsp + 0x38], xmm1 */
    p->xmm[2].f32[0] = hot_addss(p->xmm[2].f32[0], p->xmm[0].f32[0]); /* 000181AC20E6: addss xmm2, xmm0 */
    sse_load_ss(&p->xmm[0], rdss((p->rbp + 0x100ull)));          /* 000181AC20EA: movss xmm0, dword ptr [rbp + 0x100] */
    p->xmm[0].f32[0] = hot_mulss(p->xmm[0].f32[0], p->xmm[13].f32[0]); /* 000181AC20F2: mulss xmm0, xmm13 */
    p->xmm[2].f32[0] = hot_addss(p->xmm[2].f32[0], p->xmm[0].f32[0]); /* 000181AC20F7: addss xmm2, xmm0 */
    sse_load_ss(&p->xmm[0], rdss((p->rsp + 0x48ull)));           /* 000181AC20FB: movss xmm0, dword ptr [rsp + 0x48] */
    p->xmm[0].f32[0] = hot_mulss(p->xmm[0].f32[0], p->xmm[12].f32[0]); /* 000181AC2101: mulss xmm0, xmm12 */
    p->xmm[2].f32[0] = p->xmm[2].f32[0] - p->xmm[0].f32[0];      /* 000181AC2106: subss xmm2, xmm0 */
    sse_load_ss(&p->xmm[0], rdss((p->rsp)));                     /* 000181AC210A: movss xmm0, dword ptr [rsp] */
    p->xmm[0].f32[0] = hot_mulss(p->xmm[0].f32[0], p->xmm[11].f32[0]); /* 000181AC210F: mulss xmm0, xmm11 */
    p->xmm[2].f32[0] = p->xmm[2].f32[0] - p->xmm[0].f32[0];      /* 000181AC2114: subss xmm2, xmm0 */
    sse_load_ss(&p->xmm[0], rdss((p->rsp + 0x40ull)));           /* 000181AC2118: movss xmm0, dword ptr [rsp + 0x40] */
    wrss((p->rbp + 0x100ull), p->xmm[0].f32[0]);                 /* 000181AC211E: movss dword ptr [rbp + 0x100], xmm0 */
    wrss((p->rsp + 0x44ull), p->xmm[0].f32[0]);                  /* 000181AC2126: movss dword ptr [rsp + 0x44], xmm0 */
    sse_load_ss(&p->xmm[0], rdss((p->rsp + 0x48ull)));           /* 000181AC212C: movss xmm0, dword ptr [rsp + 0x48] */
    wrss((p->rsp), p->xmm[0].f32[0]);                            /* 000181AC2132: movss dword ptr [rsp], xmm0 */
    wrss((p->rsp + 0x4Cull), p->xmm[0].f32[0]);                  /* 000181AC2137: movss dword ptr [rsp + 0x4c], xmm0 */
    sse_load_ss(&p->xmm[0], rdss((p->rbp + (int64_t)(-40))));    /* 000181AC213D: movss xmm0, dword ptr [rbp - 0x28] */
    p->xmm[0].f32[0] = hot_mulss(p->xmm[0].f32[0], p->xmm[2].f32[0]); /* 000181AC2142: mulss xmm0, xmm2 */
    wrss((p->rsp + 0x40ull), p->xmm[1].f32[0]);                  /* 000181AC2146: movss dword ptr [rsp + 0x40], xmm1 */
    sse_load_ss(&p->xmm[1], rdss((p->rsp + 0x50ull)));           /* 000181AC214C: movss xmm1, dword ptr [rsp + 0x50] */
    p->xmm[1].f32[0] = hot_mulss(p->xmm[1].f32[0], rdss((p->rbp + (int64_t)(-36)))); /* 000181AC2152: mulss xmm1, dword ptr [rbp - 0x24] */
    wrss((p->rsp + 0x48ull), p->xmm[2].f32[0]);                  /* 000181AC2157: movss dword ptr [rsp + 0x48], xmm2 */
    p->xmm[1].f32[0] = hot_addss(p->xmm[1].f32[0], p->xmm[0].f32[0]); /* 000181AC215D: addss xmm1, xmm0 */
    sse_load_ss(&p->xmm[0], rdss((p->rsp + 0x4ull)));            /* 000181AC2161: movss xmm0, dword ptr [rsp + 4] */
    p->xmm[0].f32[0] = hot_mulss(p->xmm[0].f32[0], rdss((p->rbp + (int64_t)(-32)))); /* 000181AC2167: mulss xmm0, dword ptr [rbp - 0x20] */
    p->xmm[1].f32[0] = hot_addss(p->xmm[1].f32[0], p->xmm[0].f32[0]); /* 000181AC216C: addss xmm1, xmm0 */
    sse_load_ss(&p->xmm[0], rdss((p->rsp + 0x58ull)));           /* 000181AC2170: movss xmm0, dword ptr [rsp + 0x58] */
    p->xmm[0].f32[0] = hot_mulss(p->xmm[0].f32[0], rdss((p->rbp + (int64_t)(-28)))); /* 000181AC2176: mulss xmm0, dword ptr [rbp - 0x1c] */
    p->xmm[1].f32[0] = p->xmm[1].f32[0] - p->xmm[0].f32[0];      /* 000181AC217B: subss xmm1, xmm0 */
    sse_load_ss(&p->xmm[0], rdss((p->rsp + 0x8ull)));            /* 000181AC217F: movss xmm0, dword ptr [rsp + 8] */
    p->xmm[0].f32[0] = hot_mulss(p->xmm[0].f32[0], rdss((p->rbp + (int64_t)(-24)))); /* 000181AC2185: mulss xmm0, dword ptr [rbp - 0x18] */
    p->xmm[1].f32[0] = p->xmm[1].f32[0] - p->xmm[0].f32[0];      /* 000181AC218A: subss xmm1, xmm0 */
    sse_load_ss(&p->xmm[0], rdss((p->rsp + 0x50ull)));           /* 000181AC218E: movss xmm0, dword ptr [rsp + 0x50] */
    wrss((p->rsp + 0x4ull), p->xmm[0].f32[0]);                   /* 000181AC2194: movss dword ptr [rsp + 4], xmm0 */
    wrss((p->rsp + 0x54ull), p->xmm[0].f32[0]);                  /* 000181AC219A: movss dword ptr [rsp + 0x54], xmm0 */
    sse_load_ss(&p->xmm[0], rdss((p->rsp + 0x58ull)));           /* 000181AC21A0: movss xmm0, dword ptr [rsp + 0x58] */
    wrss((p->rsp + 0x8ull), p->xmm[0].f32[0]);                   /* 000181AC21A6: movss dword ptr [rsp + 8], xmm0 */
    wrss((p->rsp + 0x5Cull), p->xmm[0].f32[0]);                  /* 000181AC21AC: movss dword ptr [rsp + 0x5c], xmm0 */
    sse_load_ss(&p->xmm[0], rdss((p->rbp + (int64_t)(-16))));    /* 000181AC21B2: movss xmm0, dword ptr [rbp - 0x10] */
    p->xmm[0].f32[0] = hot_mulss(p->xmm[0].f32[0], p->xmm[1].f32[0]); /* 000181AC21B7: mulss xmm0, xmm1 */
    wrss((p->rsp + 0x50ull), p->xmm[2].f32[0]);                  /* 000181AC21BB: movss dword ptr [rsp + 0x50], xmm2 */
    sse_load_ss(&p->xmm[2], rdss((p->rsp + 0x60ull)));           /* 000181AC21C1: movss xmm2, dword ptr [rsp + 0x60] */
    p->xmm[2].f32[0] = hot_mulss(p->xmm[2].f32[0], rdss((p->rbp + (int64_t)(-12)))); /* 000181AC21C7: mulss xmm2, dword ptr [rbp - 0xc] */
    wrss((p->rsp + 0x58ull), p->xmm[1].f32[0]);                  /* 000181AC21CC: movss dword ptr [rsp + 0x58], xmm1 */
    p->xmm[2].f32[0] = hot_addss(p->xmm[2].f32[0], p->xmm[0].f32[0]); /* 000181AC21D2: addss xmm2, xmm0 */
    sse_load_ss(&p->xmm[0], rdss((p->rsp + 0xCull)));            /* 000181AC21D6: movss xmm0, dword ptr [rsp + 0xc] */
    p->xmm[0].f32[0] = hot_mulss(p->xmm[0].f32[0], rdss((p->rbp + (int64_t)(-8)))); /* 000181AC21DC: mulss xmm0, dword ptr [rbp - 8] */
    p->xmm[2].f32[0] = hot_addss(p->xmm[2].f32[0], p->xmm[0].f32[0]); /* 000181AC21E1: addss xmm2, xmm0 */
    sse_load_ss(&p->xmm[0], rdss((p->rsp + 0x68ull)));           /* 000181AC21E5: movss xmm0, dword ptr [rsp + 0x68] */
    p->xmm[0].f32[0] = hot_mulss(p->xmm[0].f32[0], rdss((p->rbp + (int64_t)(-4)))); /* 000181AC21EB: mulss xmm0, dword ptr [rbp - 4] */
    p->xmm[2].f32[0] = p->xmm[2].f32[0] - p->xmm[0].f32[0];      /* 000181AC21F0: subss xmm2, xmm0 */
    sse_load_ss(&p->xmm[0], rdss((p->rsp + 0x10ull)));           /* 000181AC21F4: movss xmm0, dword ptr [rsp + 0x10] */
    p->xmm[0].f32[0] = hot_mulss(p->xmm[0].f32[0], rdss((p->rbp))); /* 000181AC21FA: mulss xmm0, dword ptr [rbp] */
    p->xmm[2].f32[0] = p->xmm[2].f32[0] - p->xmm[0].f32[0];      /* 000181AC21FF: subss xmm2, xmm0 */
    sse_load_ss(&p->xmm[0], rdss((p->rsp + 0x60ull)));           /* 000181AC2203: movss xmm0, dword ptr [rsp + 0x60] */
    wrss((p->rsp + 0xCull), p->xmm[0].f32[0]);                   /* 000181AC2209: movss dword ptr [rsp + 0xc], xmm0 */
    wrss((p->rsp + 0x64ull), p->xmm[0].f32[0]);                  /* 000181AC220F: movss dword ptr [rsp + 0x64], xmm0 */
    sse_load_ss(&p->xmm[0], rdss((p->rsp + 0x68ull)));           /* 000181AC2215: movss xmm0, dword ptr [rsp + 0x68] */
    wrss((p->rsp + 0x10ull), p->xmm[0].f32[0]);                  /* 000181AC221B: movss dword ptr [rsp + 0x10], xmm0 */
    wrss((p->rsp + 0x6Cull), p->xmm[0].f32[0]);                  /* 000181AC2221: movss dword ptr [rsp + 0x6c], xmm0 */
    sse_load_ss(&p->xmm[0], rdss((p->rbp + 0x8ull)));            /* 000181AC2227: movss xmm0, dword ptr [rbp + 8] */
    p->xmm[0].f32[0] = hot_mulss(p->xmm[0].f32[0], p->xmm[2].f32[0]); /* 000181AC222C: mulss xmm0, xmm2 */
    wrss((p->rsp + 0x60ull), p->xmm[1].f32[0]);                  /* 000181AC2230: movss dword ptr [rsp + 0x60], xmm1 */
    sse_load_ss(&p->xmm[1], rdss((p->rsp + 0x70ull)));           /* 000181AC2236: movss xmm1, dword ptr [rsp + 0x70] */
    p->xmm[1].f32[0] = hot_mulss(p->xmm[1].f32[0], rdss((p->rbp + 0xCull))); /* 000181AC223C: mulss xmm1, dword ptr [rbp + 0xc] */
    wrss((p->rsp + 0x68ull), p->xmm[2].f32[0]);                  /* 000181AC2241: movss dword ptr [rsp + 0x68], xmm2 */
    p->xmm[3].f32[0] = hot_mulss(p->xmm[3].f32[0], p->xmm[9].f32[0]); /* 000181AC2247: mulss xmm3, xmm9 */
    p->xmm[1].f32[0] = hot_addss(p->xmm[1].f32[0], p->xmm[0].f32[0]); /* 000181AC224C: addss xmm1, xmm0 */
    sse_load_ss(&p->xmm[0], rdss((p->rsp + 0x14ull)));           /* 000181AC2250: movss xmm0, dword ptr [rsp + 0x14] */
    p->xmm[0].f32[0] = hot_mulss(p->xmm[0].f32[0], rdss((p->rbp + 0x10ull))); /* 000181AC2256: mulss xmm0, dword ptr [rbp + 0x10] */
    p->xmm[1].f32[0] = hot_addss(p->xmm[1].f32[0], p->xmm[0].f32[0]); /* 000181AC225B: addss xmm1, xmm0 */
    sse_load_ss(&p->xmm[0], rdss((p->rsp + 0x78ull)));           /* 000181AC225F: movss xmm0, dword ptr [rsp + 0x78] */
    p->xmm[0].f32[0] = hot_mulss(p->xmm[0].f32[0], rdss((p->rbp + 0x14ull))); /* 000181AC2265: mulss xmm0, dword ptr [rbp + 0x14] */
    p->xmm[1].f32[0] = p->xmm[1].f32[0] - p->xmm[0].f32[0];      /* 000181AC226A: subss xmm1, xmm0 */
    sse_load_ss(&p->xmm[0], rdss((p->rsp + 0x18ull)));           /* 000181AC226E: movss xmm0, dword ptr [rsp + 0x18] */
    p->xmm[0].f32[0] = hot_mulss(p->xmm[0].f32[0], rdss((p->rbp + 0x18ull))); /* 000181AC2274: mulss xmm0, dword ptr [rbp + 0x18] */
    p->xmm[1].f32[0] = p->xmm[1].f32[0] - p->xmm[0].f32[0];      /* 000181AC2279: subss xmm1, xmm0 */
    sse_load_ss(&p->xmm[0], rdss((p->rsp + 0x70ull)));           /* 000181AC227D: movss xmm0, dword ptr [rsp + 0x70] */
    wrss((p->rsp + 0x14ull), p->xmm[0].f32[0]);                  /* 000181AC2283: movss dword ptr [rsp + 0x14], xmm0 */
    wrss((p->rsp + 0x74ull), p->xmm[0].f32[0]);                  /* 000181AC2289: movss dword ptr [rsp + 0x74], xmm0 */
    sse_load_ss(&p->xmm[0], rdss((p->rsp + 0x78ull)));           /* 000181AC228F: movss xmm0, dword ptr [rsp + 0x78] */
    wrss((p->rsp + 0x18ull), p->xmm[0].f32[0]);                  /* 000181AC2295: movss dword ptr [rsp + 0x18], xmm0 */
    wrss((p->rsp + 0x7Cull), p->xmm[0].f32[0]);                  /* 000181AC229B: movss dword ptr [rsp + 0x7c], xmm0 */
    sse_load_ss(&p->xmm[0], rdss((p->rbp + 0x20ull)));           /* 000181AC22A1: movss xmm0, dword ptr [rbp + 0x20] */
    p->xmm[0].f32[0] = hot_mulss(p->xmm[0].f32[0], p->xmm[1].f32[0]); /* 000181AC22A6: mulss xmm0, xmm1 */
    wrss((p->rsp + 0x70ull), p->xmm[2].f32[0]);                  /* 000181AC22AA: movss dword ptr [rsp + 0x70], xmm2 */
    sse_load_ss(&p->xmm[2], rdss((p->rbp + (int64_t)(-128))));   /* 000181AC22B0: movss xmm2, dword ptr [rbp - 0x80] */
    p->xmm[2].f32[0] = hot_mulss(p->xmm[2].f32[0], rdss((p->rbp + 0x24ull))); /* 000181AC22B5: mulss xmm2, dword ptr [rbp + 0x24] */
    wrss((p->rsp + 0x78ull), p->xmm[1].f32[0]);                  /* 000181AC22BA: movss dword ptr [rsp + 0x78], xmm1 */
    p->xmm[2].f32[0] = hot_addss(p->xmm[2].f32[0], p->xmm[0].f32[0]); /* 000181AC22C0: addss xmm2, xmm0 */
    sse_load_ss(&p->xmm[0], rdss((p->rsp + 0x1Cull)));           /* 000181AC22C4: movss xmm0, dword ptr [rsp + 0x1c] */
    p->xmm[0].f32[0] = hot_mulss(p->xmm[0].f32[0], rdss((p->rbp + 0x28ull))); /* 000181AC22CA: mulss xmm0, dword ptr [rbp + 0x28] */
    p->xmm[2].f32[0] = hot_addss(p->xmm[2].f32[0], p->xmm[0].f32[0]); /* 000181AC22CF: addss xmm2, xmm0 */
    sse_load_ss(&p->xmm[0], rdss((p->rbp + (int64_t)(-120))));   /* 000181AC22D3: movss xmm0, dword ptr [rbp - 0x78] */
    p->xmm[0].f32[0] = hot_mulss(p->xmm[0].f32[0], rdss((p->rbp + 0x2Cull))); /* 000181AC22D8: mulss xmm0, dword ptr [rbp + 0x2c] */
    p->xmm[2].f32[0] = p->xmm[2].f32[0] - p->xmm[0].f32[0];      /* 000181AC22DD: subss xmm2, xmm0 */
    sse_load_ss(&p->xmm[0], rdss((p->rsp + 0x20ull)));           /* 000181AC22E1: movss xmm0, dword ptr [rsp + 0x20] */
    p->xmm[0].f32[0] = hot_mulss(p->xmm[0].f32[0], rdss((p->rbp + 0x30ull))); /* 000181AC22E7: mulss xmm0, dword ptr [rbp + 0x30] */
    p->xmm[2].f32[0] = p->xmm[2].f32[0] - p->xmm[0].f32[0];      /* 000181AC22EC: subss xmm2, xmm0 */
    sse_load_ss(&p->xmm[0], rdss((p->rbp + (int64_t)(-128))));   /* 000181AC22F0: movss xmm0, dword ptr [rbp - 0x80] */
    wrss((p->rsp + 0x1Cull), p->xmm[0].f32[0]);                  /* 000181AC22F5: movss dword ptr [rsp + 0x1c], xmm0 */
    wrss((p->rbp + (int64_t)(-124)), p->xmm[0].f32[0]);          /* 000181AC22FB: movss dword ptr [rbp - 0x7c], xmm0 */
    sse_load_ss(&p->xmm[0], rdss((p->rbp + (int64_t)(-120))));   /* 000181AC2300: movss xmm0, dword ptr [rbp - 0x78] */
    wrss((p->rsp + 0x20ull), p->xmm[0].f32[0]);                  /* 000181AC2305: movss dword ptr [rsp + 0x20], xmm0 */
    wrss((p->rbp + (int64_t)(-116)), p->xmm[0].f32[0]);          /* 000181AC230B: movss dword ptr [rbp - 0x74], xmm0 */
    sse_load_ss(&p->xmm[0], rdss((p->rbp + 0x38ull)));           /* 000181AC2310: movss xmm0, dword ptr [rbp + 0x38] */
    p->xmm[0].f32[0] = hot_mulss(p->xmm[0].f32[0], p->xmm[2].f32[0]); /* 000181AC2315: mulss xmm0, xmm2 */
    wrss((p->rbp + (int64_t)(-128)), p->xmm[1].f32[0]);          /* 000181AC2319: movss dword ptr [rbp - 0x80], xmm1 */
    sse_load_ss(&p->xmm[1], rdss((p->rbp + (int64_t)(-112))));   /* 000181AC231E: movss xmm1, dword ptr [rbp - 0x70] */
    p->xmm[1].f32[0] = hot_mulss(p->xmm[1].f32[0], rdss((p->rbp + 0x3Cull))); /* 000181AC2323: mulss xmm1, dword ptr [rbp + 0x3c] */
    wrss((p->rbp + (int64_t)(-120)), p->xmm[2].f32[0]);          /* 000181AC2328: movss dword ptr [rbp - 0x78], xmm2 */
    p->xmm[1].f32[0] = hot_addss(p->xmm[1].f32[0], p->xmm[0].f32[0]); /* 000181AC232D: addss xmm1, xmm0 */
    sse_load_ss(&p->xmm[0], rdss((p->rsp + 0x24ull)));           /* 000181AC2331: movss xmm0, dword ptr [rsp + 0x24] */
    p->xmm[0].f32[0] = hot_mulss(p->xmm[0].f32[0], rdss((p->rbp + 0x40ull))); /* 000181AC2337: mulss xmm0, dword ptr [rbp + 0x40] */
    p->xmm[1].f32[0] = hot_addss(p->xmm[1].f32[0], p->xmm[0].f32[0]); /* 000181AC233C: addss xmm1, xmm0 */
    sse_load_ss(&p->xmm[0], rdss((p->rbp + (int64_t)(-104))));   /* 000181AC2340: movss xmm0, dword ptr [rbp - 0x68] */
    p->xmm[0].f32[0] = hot_mulss(p->xmm[0].f32[0], rdss((p->rbp + 0x44ull))); /* 000181AC2345: mulss xmm0, dword ptr [rbp + 0x44] */
    p->xmm[1].f32[0] = p->xmm[1].f32[0] - p->xmm[0].f32[0];      /* 000181AC234A: subss xmm1, xmm0 */
    sse_load_ss(&p->xmm[0], rdss((p->rsp + 0x28ull)));           /* 000181AC234E: movss xmm0, dword ptr [rsp + 0x28] */
    p->xmm[0].f32[0] = hot_mulss(p->xmm[0].f32[0], rdss((p->rbp + 0x48ull))); /* 000181AC2354: mulss xmm0, dword ptr [rbp + 0x48] */
    p->xmm[1].f32[0] = p->xmm[1].f32[0] - p->xmm[0].f32[0];      /* 000181AC2359: subss xmm1, xmm0 */
    sse_load_ss(&p->xmm[0], rdss((p->rbp + (int64_t)(-112))));   /* 000181AC235D: movss xmm0, dword ptr [rbp - 0x70] */
    wrss((p->rsp + 0x24ull), p->xmm[0].f32[0]);                  /* 000181AC2362: movss dword ptr [rsp + 0x24], xmm0 */
    wrss((p->rbp + (int64_t)(-108)), p->xmm[0].f32[0]);          /* 000181AC2368: movss dword ptr [rbp - 0x6c], xmm0 */
    sse_load_ss(&p->xmm[0], rdss((p->rbp + (int64_t)(-104))));   /* 000181AC236D: movss xmm0, dword ptr [rbp - 0x68] */
    wrss((p->rbp + (int64_t)(-112)), p->xmm[2].f32[0]);          /* 000181AC2372: movss dword ptr [rbp - 0x70], xmm2 */
    sse_load_ss(&p->xmm[2], rdss((p->rbp + (int64_t)(-96))));    /* 000181AC2377: movss xmm2, dword ptr [rbp - 0x60] */
    wrss((p->rbp + (int64_t)(-104)), p->xmm[1].f32[0]);          /* 000181AC237C: movss dword ptr [rbp - 0x68], xmm1 */
    p->xmm[1].f32[0] = hot_mulss(p->xmm[1].f32[0], p->xmm[8].f32[0]); /* 000181AC2381: mulss xmm1, xmm8 */
    wrss((p->rsp + 0x28ull), p->xmm[0].f32[0]);                  /* 000181AC2386: movss dword ptr [rsp + 0x28], xmm0 */
    wrss((p->rbp + (int64_t)(-100)), p->xmm[0].f32[0]);          /* 000181AC238C: movss dword ptr [rbp - 0x64], xmm0 */
    p->xmm[1].f32[0] = hot_addss(p->xmm[1].f32[0], p->xmm[3].f32[0]); /* 000181AC2391: addss xmm1, xmm3 */
    wrss((p->r8), p->xmm[1].f32[0]);                             /* 000181AC2395: movss dword ptr [r8], xmm1 */
    SET64(p->r8, lf_flags_add(&lf, p->r8, 0x4ull, 8));                /* 000181AC239A: add r8, 4 */
    SET32(p->r9, lf_flags_add(&lf, R32(p->r9), 0xFFFFFFFFu, 4));      /* 000181AC239E: add r9d, -1 */
    if (!lf.zf) goto L_000181AC2060;                             /* 000181AC23A2: jne 0x181ac2060 */
    p->xmm[1] = rdxm((p->rsp + 0x30ull));                        /* 000181AC23A8: movups xmm1, xmmword ptr [rsp + 0x30] */
    p->xmm[2] = rdxm((p->rsp + 0x40ull));                        /* 000181AC23AD: movups xmm2, xmmword ptr [rsp + 0x40] */
    p->xmm[3] = rdxm((p->rsp + 0x50ull));                        /* 000181AC23B2: movups xmm3, xmmword ptr [rsp + 0x50] */
    p->xmm[4] = rdxm((p->rsp + 0x60ull));                        /* 000181AC23B7: movups xmm4, xmmword ptr [rsp + 0x60] */
    p->xmm[5] = rdxm((p->rsp + 0x70ull));                        /* 000181AC23BC: movups xmm5, xmmword ptr [rsp + 0x70] */
    p->xmm[6] = rdxm((p->rbp + (int64_t)(-128)));                /* 000181AC23C1: movups xmm6, xmmword ptr [rbp - 0x80] */
    p->xmm[7] = rdxm((p->rbp + (int64_t)(-112)));                /* 000181AC23C5: movups xmm7, xmmword ptr [rbp - 0x70] */
    p->xmm[15] = rdxm((p->rsp + 0x150ull));                      /* 000181AC23C9: movaps xmm15, xmmword ptr [rsp + 0x150] */
    p->xmm[14] = rdxm((p->rsp + 0x160ull));                      /* 000181AC23D2: movaps xmm14, xmmword ptr [rsp + 0x160] */
    p->xmm[13] = rdxm((p->rsp + 0x170ull));                      /* 000181AC23DB: movaps xmm13, xmmword ptr [rsp + 0x170] */
    p->xmm[12] = rdxm((p->rsp + 0x180ull));                      /* 000181AC23E4: movaps xmm12, xmmword ptr [rsp + 0x180] */
    p->xmm[11] = rdxm((p->rsp + 0x190ull));                      /* 000181AC23ED: movaps xmm11, xmmword ptr [rsp + 0x190] */
    p->xmm[10] = rdxm((p->rsp + 0x1A0ull));                      /* 000181AC23F6: movaps xmm10, xmmword ptr [rsp + 0x1a0] */
    /* extent ends mid-function: fall through */
    goto L_000181AC23FF;
L_000181AC23FF:;
    p->rip = HOT_VA(0x181AC23FFull, 0x181BF166Full);
    SET64(p->r11, (p->rsp + 0x1F0ull));                          /* 000181AC23FF: lea r11, [rsp + 0x1f0] */
    p->xmm[8] = rdxm((p->r11 + (int64_t)(-48)));                 /* 000181AC2407: movaps xmm8, xmmword ptr [r11 - 0x30] */
    p->xmm[9] = rdxm((p->r11 + (int64_t)(-64)));                 /* 000181AC240C: movaps xmm9, xmmword ptr [r11 - 0x40] */
    wrxm((p->rcx + 0x12Cull), p->xmm[6]);                        /* 000181AC2411: movups xmmword ptr [rcx + 0x12c], xmm6 */
    p->xmm[6] = rdxm((p->r11 + (int64_t)(-16)));                 /* 000181AC2418: movaps xmm6, xmmword ptr [r11 - 0x10] */
    wrxm((p->rcx + 0x144ull), p->xmm[7]);                        /* 000181AC241D: movups xmmword ptr [rcx + 0x144], xmm7 */
    p->xmm[7] = rdxm((p->r11 + (int64_t)(-32)));                 /* 000181AC2424: movaps xmm7, xmmword ptr [r11 - 0x20] */
    wrxm((p->rcx + 0xB4ull), p->xmm[1]);                         /* 000181AC2429: movups xmmword ptr [rcx + 0xb4], xmm1 */
    wrxm((p->rcx + 0xCCull), p->xmm[2]);                         /* 000181AC2430: movups xmmword ptr [rcx + 0xcc], xmm2 */
    wrxm((p->rcx + 0xE4ull), p->xmm[3]);                         /* 000181AC2437: movups xmmword ptr [rcx + 0xe4], xmm3 */
    wrxm((p->rcx + 0xFCull), p->xmm[4]);                         /* 000181AC243E: movups xmmword ptr [rcx + 0xfc], xmm4 */
    wrxm((p->rcx + 0x114ull), p->xmm[5]);                        /* 000181AC2445: movups xmmword ptr [rcx + 0x114], xmm5 */
    SET64(p->rsp, p->r11);                                       /* 000181AC244C: mov rsp, r11 */
    SET64(p->rbp, pop64(p));                                     /* 000181AC244F: pop rbp */
    p->rsp += 8; goto hot_done;                                         /* 000181AC2450: ret  */
hot_done:
    memcpy((void *)(uintptr_t)low, frame, sizeof frame);
    state.rsp = top + 8u;
    state.r11 = top - 8u;
    *guest = state;
}

static void hot_dsp_wrapper(CPU *guest) {
    CPU state = *guest;
    CPU *restrict p = &state;
    LF_DECL(p);
L_000181AC1500:;
    p->rip = HOT_VA(0x181AC1500ull, 0x181BF0770ull);
    SET64(p->rsp, lf_flags_sub(&lf, p->rsp, 0x28ull, 8));             /* 000181AC1500: sub rsp, 0x28 */
    push64(p, HOT_VA(0x181AC1509ull, 0x181BF0779ull)); hot_dsp(p); LF_RELOAD(p); /* 000181AC1504: call 0x181ac1e40 */
    SET64(p->rax, (p->rcx + 0x168ull));                          /* 000181AC1509: lea rax, [rcx + 0x168] */
    SET64(p->rsp, lf_flags_add(&lf, p->rsp, 0x28ull, 8));             /* 000181AC1510: add rsp, 0x28 */
    p->rsp += 8; goto hot_done;                                         /* 000181AC1514: ret  */
hot_done:
    *guest = state;
}
