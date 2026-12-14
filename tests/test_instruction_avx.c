#include <assert.h>
#include <stdio.h>
#include <immintrin.h>
#include "instructions/cpu64_avx.h"
static uint64_t rng=0x9e3779b97f4a7c15ull;
static uint64_t random64(void){rng^=rng<<13;rng^=rng>>7;return rng^=rng<<17;}
static void eq(PreyYMM a,__m256i b){PreyYMM r;memcpy(&r,&b,32);assert(!memcmp(&a,&r,32));}
int main(void){
    CPU a={0},b={0};unsigned char bytes[64];
    for(unsigned i=0;i<100000;i++){
        PreyYMM x,y;for(unsigned j=0;j<2;j++) {
            x.lo.u64[j]=random64();x.hi.u64[j]=random64();
            y.lo.u64[j]=random64();y.hi.u64[j]=random64();
        }
        __m256i xx,yy;memcpy(&xx,&x,32);memcpy(&yy,&y,32);
        eq(guest_vpcmpeqw(x,y),_mm256_cmpeq_epi16(xx,yy));
        uint16_t word=random64();
        eq(guest_vpbroadcastw(word),_mm256_set1_epi16(word));
        assert(guest_vpmovmskb(x)==(uint32_t)_mm256_movemask_epi8(xx));
        guest_ymm_write(&a,3,x);guest_ymm_write(&b,3,y);
        eq(guest_ymm_read(&a,3),xx);eq(guest_ymm_read(&b,3),yy);
        for(unsigned offset=0;offset<8;offset++){
            guest_ymm_store((uintptr_t)bytes+offset,x);
            eq(guest_ymm_load((uintptr_t)bytes+offset),xx);
        }
        guest_vzeroupper(&a);PreyYMM z=guest_ymm_read(&a,3);
        assert(!memcmp(&z.lo,&x.lo,16));assert(z.hi.u64[0]==0&&z.hi.u64[1]==0);
        eq(guest_ymm_read(&b,3),yy);
    }
    puts("AVX_OK cases=100000 broadcast/compare/movemask/unaliased-state/zero-upper unaligned-load-store-offsets=8");
}
