#ifndef PREY_CPU64_INSTRUCTIONS_H
#define PREY_CPU64_INSTRUCTIONS_H
#include "cpu64.h"
#ifdef CPU_NOESCAPE
void guest_unsupported_cpu(CPU *c CPU_NOESCAPE, uint64_t va, const char *text);
#endif

/* Separate header: only translation units using these instructions depend on it. */
static inline XMM guest_xmm_low64(uint64_t a) {
    XMM r; r.u64[0]=a; r.u64[1]=0; return r;
}
static inline XMM guest_pmuludq(XMM a, XMM b) {
    XMM r;
    r.u64[0] = (uint64_t)a.u32[0] * b.u32[0];
    r.u64[1] = (uint64_t)a.u32[2] * b.u32[2];
    return r;
}
static inline XMM guest_pmulld(XMM a, XMM b) {
    XMM r;
    for (unsigned i=0;i<4;i++) r.u32[i]=(uint32_t)((uint64_t)a.u32[i]*b.u32[i]);
    return r;
}
static inline XMM guest_pmovzxwd(XMM a) {
    XMM r;
    for (unsigned i=0;i<4;i++) r.u32[i]=a.u16[i];
    return r;
}
static inline XMM guest_pmovsxdq(XMM a) {
    XMM r; r.i64[0]=a.i32[0]; r.i64[1]=a.i32[1]; return r;
}
static inline XMM guest_pmovzxdq(XMM a) {
    XMM r; r.u64[0]=a.u32[0]; r.u64[1]=a.u32[1]; return r;
}
static inline int guest_sse_status(CPU *c, unsigned status, uint64_t pc) {
    c->mxcsr |= status;
    if (status & ~(c->mxcsr >> 7) & 0x3f) {
        RECOMP_TODO(pc,"SSE: #XM unmasked exception"); return 0;
    }
    return 1;
}
static inline XMM guest_cvttpd2dq(CPU *c, XMM a, XMM old, uint64_t pc) {
    XMM r={{0}}; unsigned status=0;
    for (unsigned i=0;i<2;i++) {
        uint64_t bits=a.u64[i], frac=bits & UINT64_C(0xfffffffffffff);
        unsigned exp=(bits>>52)&2047, neg=bits>>63;
        int e=(int)exp-1023;
        uint64_t value=0;
        if (exp==2047 || e>31) { status|=1; r.u32[i]=0x80000000u; continue; }
        if (exp==0 && (c->mxcsr&0x40)) frac=0;
        if (e<0) { if (exp || frac) status|=0x20; }
        else {
            uint64_t mantissa=frac | UINT64_C(0x10000000000000);
            value=mantissa>>(52-e);
            if (value>(neg?UINT64_C(0x80000000):UINT64_C(0x7fffffff))) {
                status|=1; r.u32[i]=0x80000000u; continue;
            }
            if (mantissa & ((UINT64_C(1)<<(52-e))-1)) status|=0x20;
        }
        r.u32[i]=neg ? (uint32_t)(-value) : (uint32_t)value;
    }
    return guest_sse_status(c,status,pc) ? r : old;
}
static inline XMM guest_roundpd(CPU *c, XMM a, XMM old, unsigned imm, uint64_t pc) {
    XMM r=a; unsigned status=0,mode=(imm&4)?((c->mxcsr>>13)&3):(imm&3);
    for (unsigned i=0;i<2;i++) {
        uint64_t bits=a.u64[i],mag=bits&UINT64_C(0x7fffffffffffffff);
        unsigned exp=(mag>>52)&2047,neg=bits>>63;
        int e=(int)exp-1023;
        if (exp==2047) {
            if ((mag&UINT64_C(0xfffffffffffff)) && !(mag&UINT64_C(0x8000000000000))) {
                status|=1; r.u64[i]|=UINT64_C(0x8000000000000);
            }
            continue;
        }
        if (!exp && (c->mxcsr&0x40)) { r.u64[i]=bits&UINT64_C(0x8000000000000000); continue; }
        if (e>=52 || mag==0) continue;
        uint64_t base,discard,half,step; unsigned odd;
        if (e<0) {
            base=0; discard=mag; half=UINT64_C(0x3fe0000000000000);
            step=UINT64_C(0x3ff0000000000000); odd=0;
        } else {
            step=UINT64_C(1)<<(52-e); half=step>>1;
            discard=mag&(step-1); base=mag&~(step-1); odd=(base>>(52-e))&1;
        }
        if (!discard) continue;
        if (!(imm&8)) status|=0x20;
        unsigned up= mode==0 ? (discard>half || (discard==half && odd)) :
                     mode==1 ? neg : mode==2 ? !neg : 0;
        r.u64[i]=(bits&UINT64_C(0x8000000000000000)) | (base+(up?step:0));
    }
    return guest_sse_status(c,status,pc) ? r : old;
}

/* Unsigned magnitudes avoid signed MIN/-1 and signed-shift undefined behavior.
 * #DE uses the port's existing nonreturning unsupported/guest-fault path.
 * No destination is changed before zero-divisor and quotient-range checks. */
static inline void guest_divide(CPU *c, uint64_t divisor, unsigned bytes,
                                unsigned sign, uint64_t pc) {
    unsigned bits=bytes*8;
    uint64_t mask=UINT64_MAX >> (64-bits), d=divisor & mask;
    uint64_t lo=c->rax & mask, hi=c->rdx & mask;
    unsigned __int128 n;
    if (bytes==1) n=(uint16_t)c->rax;
    else n=((unsigned __int128)hi<<bits)|lo;
    unsigned negative_n=sign && ((n>>(2*bits-1))&1);
    unsigned negative_d=sign && (d>>(bits-1));
    unsigned __int128 nmask=~(unsigned __int128)0;
    if (bits<64) nmask=(((unsigned __int128)1<<(2*bits))-1);
    if (negative_n) n=(-n)&nmask;
    if (negative_d) d=(-d)&mask;
    if (!d) { RECOMP_TODO(pc,"divide: #DE zero divisor"); return; }
    unsigned __int128 q=n/d, rem=n%d;
    uint64_t limit=sign ? ((UINT64_C(1)<<(bits-1))-(negative_n==negative_d)) : mask;
    if (q>limit) { RECOMP_TODO(pc,"divide: #DE quotient overflow"); return; }
    uint64_t quotient=(uint64_t)q, remainder=(uint64_t)rem;
    if (negative_n!=negative_d) quotient=-quotient;
    if (negative_n) remainder=-remainder;
    switch(bytes) {
    case 1: SET16(c->rax,((remainder&255)<<8)|(quotient&255)); break;
    case 2: SET16(c->rax,quotient); SET16(c->rdx,remainder); break;
    case 4: SET32(c->rax,quotient); SET32(c->rdx,remainder); break;
    default: c->rax=quotient; c->rdx=remainder; break;
    }
}
#endif
