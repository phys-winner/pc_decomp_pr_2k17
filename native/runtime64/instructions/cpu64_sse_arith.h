#ifndef PREY_CPU64_SSE_ARITH_H
#define PREY_CPU64_SSE_ARITH_H
#include "instructions/cpu64_instructions.h"
/* ADDSUBPS: execute with guest rounding, track all sticky exceptions, and keep
 * x86 NaN selection. Save/restore the host FP environment on every path. */
static inline uint32_t guest_addsub_lane(uint32_t a,uint32_t b,unsigned sub,
                                       unsigned csr,unsigned *status) {
    uint32_t aa=a&0x7fffffffu,bb=b&0x7fffffffu,rr;
    if (csr&0x40) {
        if(aa&&aa<0x00800000u)a&=0x80000000u;
        if(bb&&bb<0x00800000u)b&=0x80000000u;
    } else if(aa<=0x7f800000u&&bb<=0x7f800000u&&
              ((aa&&aa<0x00800000u)||(bb&&bb<0x00800000u)))*status|=2;
    float x,y,z;memcpy(&x,&a,4);memcpy(&y,&b,4);
#if defined(__aarch64__)
    uint64_t fpcr,fpsr,after,mode=(csr>>13)&3;
    uint64_t control=((mode&1)<<23)|((mode&2)<<21);
    __asm__ volatile("mrs %0,fpcr\n\tmrs %1,fpsr" : "=r"(fpcr),"=r"(fpsr));
    __asm__ volatile("msr fpcr,%0\n\tmsr fpsr,xzr"::"r"(control):"memory");
    if(sub)__asm__ volatile("fsub %s0,%s1,%s2":"=w"(z):"w"(x),"w"(y));
    else __asm__ volatile("fadd %s0,%s1,%s2":"=w"(z):"w"(x),"w"(y));
    __asm__ volatile("mrs %0,fpsr\n\tmsr fpcr,%1\n\tmsr fpsr,%2":"=&r"(after):"r"(fpcr),"r"(fpsr):"memory");
    *status|=(after&1)|((after&0x1e)<<1);
#elif defined(__x86_64__)
    unsigned saved,active=(csr&~0x3f)|0x1f80,after;
    __asm__ volatile("stmxcsr %0":"=m"(saved));
    __asm__ volatile("ldmxcsr %0"::"m"(active):"memory");
    z=x;
    if(sub)__asm__ volatile("subss %1,%0":"+x"(z):"x"(y));
    else __asm__ volatile("addss %1,%0":"+x"(z):"x"(y));
    __asm__ volatile("stmxcsr %0":"=m"(after));
    __asm__ volatile("ldmxcsr %0"::"m"(saved):"memory");
    *status|=after&0x3f;
#else
#error ADDSUBPS requires an ARM64 or x86-64 host
#endif
    memcpy(&rr,&z,4);
    if(aa>0x7f800000u)rr=a|0x00400000u;
    else if(bb>0x7f800000u)rr=b|0x00400000u;
    else if((rr&0x7fffffffu)>0x7f800000u)rr=0xffc00000u;
    /* Unmasked underflow traps even for an exact, nonzero tiny result.
     * The masked host calculation above does not report this case. */
    if(!(csr&0x800)&&(rr&0x7fffffffu)&&(rr&0x7fffffffu)<0x00800000u)
        *status|=0x10;
    if((csr&0x8000)&&(rr&0x7fffffffu)&&(rr&0x7fffffffu)<0x00800000u) {
        rr&=0x80000000u;*status|=0x30;
    }
    return rr;
}
static inline XMM guest_addsubps(CPU *c,XMM a,XMM b,uint64_t pc) {
    XMM r;unsigned status=0;
    for(unsigned i=0;i<4;i++)r.u32[i]=guest_addsub_lane(a.u32[i],b.u32[i],!(i&1),c->mxcsr,&status);
    return guest_sse_status(c,status,pc)?r:a;
}
#endif
