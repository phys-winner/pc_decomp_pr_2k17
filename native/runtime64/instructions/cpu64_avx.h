#ifndef PREY_CPU64_AVX_H
#define PREY_CPU64_AVX_H
#include "cpu64.h"
typedef struct { XMM lo,hi; } PreyYMM;
/* Sidecar state keeps the established CPU layout and unrelated object stamps. */
XMM *guest_ymm_upper(CPU *c);
static inline PreyYMM guest_ymm_read(CPU *c,unsigned n) {
    PreyYMM r={c->xmm[n],guest_ymm_upper(c)[n]};return r;
}
static inline void guest_ymm_write(CPU *c,unsigned n,PreyYMM a) {
    c->xmm[n]=a.lo;guest_ymm_upper(c)[n]=a.hi;
}
static inline PreyYMM guest_ymm_load(uint64_t a) {
    PreyYMM r;memcpy(&r,(const void*)(uintptr_t)a,32);return r;
}
static inline void guest_ymm_store(uint64_t a,PreyYMM r) {memcpy((void*)(uintptr_t)a,&r,32);}
static inline PreyYMM guest_vpbroadcastw(uint16_t a) {
    PreyYMM r;for(unsigned i=0;i<8;i++)r.lo.u16[i]=r.hi.u16[i]=a;return r;
}
static inline PreyYMM guest_vpcmpeqw(PreyYMM a,PreyYMM b) {
    PreyYMM r;for(unsigned i=0;i<8;i++) {
        r.lo.u16[i]=a.lo.u16[i]==b.lo.u16[i]?UINT16_MAX:0;
        r.hi.u16[i]=a.hi.u16[i]==b.hi.u16[i]?UINT16_MAX:0;
    }return r;
}
static inline uint32_t guest_vpmovmskb(PreyYMM a) {
    uint32_t r=0;for(unsigned i=0;i<16;i++)r|=(uint32_t)(a.lo.u8[i]>>7)<<i | (uint32_t)(a.hi.u8[i]>>7)<<(i+16);
    return r;
}
static inline void guest_vzeroupper(CPU *c) {memset(guest_ymm_upper(c),0,16*sizeof(XMM));}
#endif
