#define PREY_ZBUF_GUARD 1
#include "../android/host/prey_occlusion.c"
#include "../android/host/prey_audio_recovery.c"
#include "../android/host/prey_leaf_repairs.c"
#include <assert.h>
#include <stdlib.h>
const PreyEditionDesc *prey_active_edition;
_Thread_local CPU *prey_cpu;
static unsigned called;
void dispatch(CPU *c,uint64_t pc) { assert(pc==99 && c->rdx==16);c->rsp+=8; }
static void original(CPU *c) {
    assert(prey_occl_depth==1);
    assert(rd32(c->rcx)==0x43800000);
    ++called;
}
static PreyGuestFn lookup(uint64_t pc) { assert(pc==1 || pc==2); return original; }
int main(void) {
    unsigned char obj[128]={0};
    uint32_t grid[16]={0}; CPU cpu={0}; prey_cpu=&cpu; occl_quiet=1;
    for(unsigned e=0;e<2;++e) {
        PreyEditionDesc d={.id=e?"whiplash":"base",.lookup_original=lookup};
        d.addresses.occlusion_grid=e?0x1825D4680ull:0x18245AF00ull;
        d.addresses.occlusion_paint_first=e?0x180255430ull:0x18023BF20ull;
        d.addresses.occlusion_paint_second=e?0x180255F00ull:0x18023C9F0ull;
        d.addresses.occlusion_paint_box=e?0x1802562A0ull:0x18023CD90ull;
        d.addresses.occlusion_first=1;d.addresses.occlusion_second=2;
        prey_active_edition=&d;prey_occlusion_configure();
        assert(prey_zbuf_bounds[0]==d.addresses.occlusion_grid+0x20000);
        prey_occl_depth=1;
        for(unsigned k=0;k<3;++k) {
            cpu.rip=prey_zbuf_bounds[2+k];
            cpu.r9=cpu.rbx=cpu.r10=cpu.r11=UINT64_MAX;
            assert(!prey_zbuf_oob(prey_zbuf_bounds[0]-1));
            assert(!prey_zbuf_oob(prey_zbuf_bounds[1]));
            assert(prey_zbuf_oob(prey_zbuf_bounds[0]));
            if(k==2) assert(cpu.r10==0xffffffff00000000ull && cpu.r11==cpu.r10);
            else assert(cpu.r9==0xffffffffffff0000ull && cpu.rbx==cpu.r9);
        }
        cpu.rip=3;assert(!prey_zbuf_oob(prey_zbuf_bounds[0]));
        prey_occl_depth=0;cpu.rip=prey_zbuf_bounds[2];assert(!prey_zbuf_oob(prey_zbuf_bounds[0]));
        wr64((uintptr_t)obj+0x68,(uintptr_t)grid);cpu.rcx=(uintptr_t)obj;
        prey_occlusion_first(&cpu);prey_occlusion_second(&cpu);
        assert(prey_occl_depth==0 && rd64((uintptr_t)obj+0x68)==(uintptr_t)grid);
        d.addresses.audio_reset_stub=3;d.addresses.audio_reset_return=4;
        d.addresses.audio_replace=5;d.addresses.audio_replace_return=6;
        cpu.rax=99;uint64_t sp=cpu.rsp;
        assert(!prey_audio_reset_return(&cpu,5,6) && cpu.rax==99);
        assert(!prey_audio_reset_return(&cpu,3,7) && cpu.rax==99);
        assert(prey_audio_reset_return(&cpu,3,4)==1 && cpu.rax==2);
        assert(!prey_audio_reset_return(&cpu,5,7) && cpu.rax==2);
        assert(prey_audio_reset_return(&cpu,5,6)==2 && cpu.rax==1);
        assert(!prey_audio_reset_return(&cpu,5,6) && cpu.rsp==sp);
        d.addresses.sized_free_thunk=e?0x180DA0CC0ull:0x180D826B0ull;d.addresses.sized_free_target=99;
        prey_sized_free(&cpu);assert(cpu.rip==d.addresses.sized_free_thunk && cpu.rsp==sp+8);
    }
    assert(called==4);puts("OCCLUSION_EDITION_OK editions=2 loops=6 bounds=1 registers=1 wrappers=4");
}
