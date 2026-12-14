#define _GNU_SOURCE
#include <assert.h>
#include <stdio.h>
#include <signal.h>
#include <setjmp.h>
#include <immintrin.h>
static int fault;
#define RECOMP_TODO(pc,text) ((void)(pc),(void)(text),fault=1)
#include "instructions/cpu64_instructions.h"
#include "instructions/cpu64_control.h"
static uint64_t rng=0x9e3779b97f4a7c15ull;
static uint64_t random64(void) { rng^=rng<<13; rng^=rng>>7; return rng^=rng<<17; }
static sigjmp_buf escape;
static void on_fpe(int sig) { (void)sig; siglongjmp(escape,1); }
#define REF(op) __asm__ volatile(op " %2" : "+a"(lo), "+d"(hi) : "m"(d) : "cc")
static int reference(uint64_t *a,uint64_t *h,uint64_t d,unsigned bytes,int sign) {
    uint64_t lo=*a,hi=*h;
    if (sigsetjmp(escape,1)) return 1;
    if(sign) {
        switch(bytes) { case 1:REF("idivb");break; case 2:REF("idivw");break;
                        case 4:REF("idivl");break; default:REF("idivq");break; }
    } else {
        switch(bytes) { case 1:REF("divb");break; case 2:REF("divw");break;
                        case 4:REF("divl");break; default:REF("divq");break; }
    }
    *a=lo;*h=hi;return 0;
}
static void division(void) {
    signal(SIGFPE,on_fpe);
    uint64_t corners[]={0,1,2,127,128,255,256,32767,32768,65535,65536,
                        0x7fffffff,0x80000000,0xffffffff,0x100000000,
                        INT64_MAX,0x8000000000000000ull,UINT64_MAX};
    for(unsigned bytes=1;bytes<=8;bytes*=2)for(unsigned sign=0;sign<2;sign++)
    for(unsigned i=0;i<24000;i++) {
        CPU c={0};uint64_t d;
        if(i<sizeof(corners)/sizeof(*corners)*sizeof(corners)/sizeof(*corners)) {
            c.rax=corners[i%(sizeof(corners)/sizeof(*corners))];
            c.rdx=corners[i/(sizeof(corners)/sizeof(*corners))];d=corners[(i*7)%18];
        } else {
            c.rax=random64();c.rdx=random64();d=random64();
            if(i%3==0)c.rdx=sign&&((int64_t)c.rax<0)?UINT64_MAX:0;
        }
        CPU before=c;uint64_t a=c.rax,h=c.rdx;
        int expected=reference(&a,&h,d,bytes,sign);fault=0;
        guest_divide(&c,d,bytes,sign,0x123);
        assert(fault==expected);
        if(fault)assert(c.rax==before.rax&&c.rdx==before.rdx);
        else assert(c.rax==a&&c.rdx==h);
    }
    puts("DIVISION_OK cases=192000 widths=8/16/32/64 signed/unsigned zero/overflow preserve-on-fault");
}
static void eq(XMM a,__m128i b) { XMM r;memcpy(&r,&b,16);assert(!memcmp(&a,&r,16)); }
static void packed(void) {
    for(unsigned i=0;i<100000;i++) {
        XMM a,b;for(unsigned j=0;j<2;j++){a.u64[j]=random64();b.u64[j]=random64();}
        if(i<4)memset(&a,i==0?0:255,sizeof(a));
        __m128i x,y;memcpy(&x,&a,16);memcpy(&y,&b,16);
        eq(guest_pmuludq(a,b),_mm_mul_epu32(x,y));
        eq(guest_pmulld(a,b),_mm_mullo_epi32(x,y));
        eq(guest_pmovzxwd(a),_mm_cvtepu16_epi32(x));
        eq(guest_pmovsxdq(a),_mm_cvtepi32_epi64(x));
        eq(guest_pmovzxdq(a),_mm_cvtepu32_epi64(x));
    }
    puts("PACKED_OK cases=500000 aliases/full-range unsigned/widening");
}
static void conversions(void) {
    uint64_t corners[]={0,0x8000000000000000ull,0x3fe0000000000000ull,
        0xbfe0000000000000ull,0x7ff0000000000000ull,0xfff0000000000000ull,
        0x7ff0000000000001ull,0xfff8000012345678ull,1,0x8000000000000001ull,
        0x41e0000000000000ull,0xc1e0000000100000ull};
    for(unsigned i=0;i<10000;i++)for(unsigned daz=0;daz<2;daz++) {
        XMM a,old={{0}};a.u64[0]=i<12?corners[i]:random64();a.u64[1]=random64();
        __m128d input;memcpy(&input,&a,16);
        unsigned csr=0x1f80|(daz?0x40:0);_mm_setcsr(csr);
        __m128i ref;__asm__ volatile("cvttpd2dq %1,%0" : "=x"(ref):"x"(input));
        unsigned expected=_mm_getcsr();CPU c={0};c.mxcsr=csr;fault=0;
        eq(guest_cvttpd2dq(&c,a,old,0),ref);assert(c.mxcsr==expected&&!fault);
        for(unsigned mode=0;mode<4;mode++)for(unsigned suppress=0;suppress<2;suppress++) {
            unsigned imm=mode|(suppress?8:0);_mm_setcsr(csr);
            __m128d rr;
            switch(imm) {
#define ROUND_CASE(n) case n: __asm__ volatile("roundpd $" #n ",%1,%0":"=x"(rr):"x"(input));break
                ROUND_CASE(0);ROUND_CASE(1);ROUND_CASE(2);ROUND_CASE(3);
                ROUND_CASE(8);ROUND_CASE(9);ROUND_CASE(10);ROUND_CASE(11);
            }
            expected=_mm_getcsr();c.mxcsr=csr;
            eq(guest_roundpd(&c,a,old,imm,0),_mm_castpd_si128(rr));assert(c.mxcsr==expected);
        }
    }
    CPU unmasked={0};XMM invalid={{0}},old;
    memset(&old,0xa5,sizeof(old));invalid.u64[0]=0x7ff0000000000001ull;
    unmasked.mxcsr=0x1f00;fault=0;
    XMM unchanged=guest_cvttpd2dq(&unmasked,invalid,old,0);
    assert(fault&&unmasked.mxcsr==0x1f01&&!memcmp(&unchanged,&old,16));
    _mm_setcsr(0x1f80);puts("CONVERSION_OK cases=180000 NaN/subnormal/DAZ/rounding/MXCSR");
}
static void control_contract(void) {
    CPU c,before;memset(&c,0xa5,sizeof(c));before=c;fault=0;
    guest_xgetbv(&c,0x123);assert(fault&&!memcmp(&c,&before,sizeof(c)));
    fault=0;guest_int29(&c,0x456);assert(fault&&!memcmp(&c,&before,sizeof(c)));
    puts("CONTROL_OK disabled-XSAVE=#UD fast-fail=noncontinuable registers-preserved");
}
int main(void) { division();packed();conversions();control_contract();return 0; }
