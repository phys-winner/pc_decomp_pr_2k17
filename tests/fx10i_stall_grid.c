#define _GNU_SOURCE
#include "../native/runtime64/cpu64.h"
#include <assert.h>
#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <sys/mman.h>
#include <unistd.h>

static int base_edition;
static int prey_edition_is_base(void) { return base_edition; }
static uint64_t global_alias;
#undef GVA
#define GVA(a) ((void)(a),(uint64_t)(uintptr_t)&global_alias)
#include "../android/host/prey_stall_grid.inc"

static void put32(void *p,uint32_t v) { memcpy(p,&v,4); }
static void put64(void *p,uint64_t v) { memcpy(p,&v,8); }
int main(void) {
    unsigned char *world=calloc(1,0x6000),*pool=calloc(100,24),entity[0x110]={0},stack[1024]={0};
    uint32_t block[64]={0}; uint64_t grid[1]={(uintptr_t)block};
    assert(world && pool);
    assert(!stall_grid_read(1,stack,4));
    assert(!stall_grid_read(UINT64_MAX,stack,4));
    uint64_t marker=0x9ba7012333247810; put64(world,marker);
    uint64_t readback=0;assert(stall_grid_read((uintptr_t)world,&readback,8) && readback==marker);
    /* A deleted mapping must be reported, not dereferenced by the watchdog. */
    void *gone=mmap(NULL,4096,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
    assert(gone!=MAP_FAILED); assert(!munmap(gone,4096));
    assert(!stall_grid_read((uintptr_t)gone,&readback,8));
    for (base_edition=0;base_edition<2;++base_edition) {
        memset(world,0,0x6000); memset(pool,0,2400);
        unsigned b=base_edition?8:0;
        global_alias=(uintptr_t)world+0x578c-b;
        put32(world+0x384-b,1); put32(world+0x388-b,1);
        put32(world+0x38c-b,1); put32(world+0x390-b,1);
        put64(world+0x3c0-b,(uintptr_t)grid);put64(world+0x3c8-b,(uintptr_t)pool);
        put32(world+0x3d0-b,100);put32(world+0x578c-b,0x10000);
        put32(world+0x5778-b,1);put32(entity+0x48,0x10001);
        CPU c={0}; c.rip=base_edition?0x180B9D583:0x180BBB713;
        c.rsp=(uintptr_t)stack;c.rbp=c.rsp+0x100;c.r14=(uintptr_t)world;
        c.rbx=(uintptr_t)entity;c.r10=(uintptr_t)entity;c.rsi=1;c.r12=0;
        /* 1->2->1: diagnostic observes the cycle and the entity write owner bit. */
        put64(pool+24,2);put64(pool+48,1);put64(pool+24+12,(uintptr_t)entity);block[0]=1;
        stall_grid_dump(base_edition?"stall_base":"stall_mc",100+base_edition,&c);
        global_alias=0;
        stall_grid_dump("missing_alias",100+base_edition,&c);
        /* Simple-grid mode must not apply wrapped-grid masking (nx need not be 2^k). */
        global_alias=(uintptr_t)world+0x578c-b;
        put32(world+0x384-b,3);put32(world+0x390-b,3);
        put32(world+0x3b0-b,3);put32(world+0x3b4-b,7);
        put32(stack+0x68,1);block[0]=0;block[1]=1;
        stall_grid_dump("flat_formula",100+base_edition,&c);
        put32(stack+0x68,0);block[0]=1;block[1]=0;
        /* The same fixture with a terminating chain must not report a cycle. */
        put64(pool+48,0);stall_grid_chain("acyclic",1,"test",(uintptr_t)pool,100,1);
        /* Corruption and a long list must be bounded. */
        stall_grid_chain("invalid",1,"test",(uintptr_t)pool,100,100);
        for(unsigned i=1;i<99;++i)put64(pool+24*i,i+1);
        stall_grid_chain("bounded",1,"test",(uintptr_t)pool,100,1);
        stall_grid_entity("bad_pointer",1,"test",UINT64_MAX-8);
    }
    free(pool);free(world);puts("STALL_DIAGNOSTIC_OK");return 0;
}
