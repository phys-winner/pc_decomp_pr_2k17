#include <assert.h>
#include <stdio.h>
#include <immintrin.h>
static int fault;
#define RECOMP_TODO(pc,text) ((void)(pc),(void)(text),fault=1)
#include "instructions/cpu64_sse_arith.h"
static uint64_t rng=0x9e3779b97f4a7c15ull;
static uint64_t random64(void){rng^=rng<<13;rng^=rng>>7;return rng^=rng<<17;}
int main(void){
    for(unsigned i=0;i<100000;i++)for(unsigned mode=0;mode<16;mode++) {
        XMM a,b,result;for(unsigned j=0;j<2;j++){a.u64[j]=random64();b.u64[j]=random64();}
        if(i<4){for(unsigned j=0;j<4;j++){a.u32[j]=i==0?1:i==1?0x7f800001:i==2?0x00800000:0x7f800000;b.u32[j]=1;}}
        unsigned csr=0x1f80|((mode&3)<<13)|((mode&4)?0x40:0)|((mode&8)?0x8000:0);
        _mm_setcsr(csr);__m128 x,y,z;memcpy(&x,&a,16);memcpy(&y,&b,16);
        __asm__ volatile("addsubps %2,%0":"=x"(z):"0"(x),"x"(y));
        memcpy(&result,&z,16);unsigned expected=_mm_getcsr();
        CPU c={0};c.mxcsr=csr;fault=0;XMM got=guest_addsubps(&c,a,b,0);
        if(memcmp(&got,&result,16)||c.mxcsr!=expected||fault){
            fprintf(stderr,"mismatch i=%u mode=%u mxcsr=%x expected=%x a=%x b=%x result=%x expected=%x\n",i,mode,c.mxcsr,expected,a.u32[0],b.u32[0],got.u32[0],result.u32[0]);return 1;
        }
    }
    _mm_setcsr(0x1f80);puts("ADDSUB_OK cases=1600000 rounding=all DAZ/FTZ=all NaNs/subnormals/MXCSR");
}
