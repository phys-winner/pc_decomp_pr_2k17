/* POSIX host replay of the recovery path with each edition's guest PCs. */
#include "../android/host/win64_jump.c"
#include <assert.h>

const PreyEditionDesc *prey_active_edition;
static unsigned restored;
void win64_region_add(uint64_t address, size_t bytes, int writable) {
    (void)address; (void)bytes; (void)writable;
}
void win64_region_remove(uint64_t address) { (void)address; }
void *win64_pointer(uint64_t address, size_t bytes, int writable) {
    (void)bytes; (void)writable; return (void *)(uintptr_t)address;
}
es3_ehframe_t *es3_eh_checkpoint(void) { return (es3_ehframe_t *)(uintptr_t)0x1234; }
void es3_eh_restore_checkpoint(es3_ehframe_t *frame) {
    assert(frame == (es3_ehframe_t *)(uintptr_t)0x1234); ++restored;
}

static void raw_protected(CPU *c) {
    const PreyEditionDesc *d=prey_edition();
    uint64_t entry=c->rsp, sp=entry-d->offsets.lua_saved_rsp;
    windows_jump_buffer saved={0};
    saved.frame=saved.rsp=sp; saved.rip=d->addresses.lua_saved_rip;
    saved.rbx=0x4567; saved.mxcsr=0x1f80;
    memcpy((void *)(uintptr_t)(entry-d->offsets.lua_jump_buffer),&saved,sizeof saved);
    c->rcx=entry-d->offsets.lua_jump_buffer; c->rdx=1;
    c->rsp=sp-8;
    wr64(c->rsp,d->addresses.lua_jump_return+1);
    assert(!win64_jump_call(c,"longjmp"));
    wr64(c->rsp,d->addresses.lua_jump_return);
    assert(win64_jump_call(c,"longjmp"));
    abort();
}

int main(void) {
    for (unsigned edition=0;edition<2;++edition) {
        PreyEditionDesc d={0};
        d.id=edition ? "whiplash" : "base";
        d.addresses.lua_jump_return=edition ? 0x180D55780ull : 0x180D36FF0ull;
        d.addresses.lua_saved_rip=edition ? 0x180D55453ull : 0x180D36CC3ull;
        d.addresses.lua_recovery_rip=edition ? 0x180D554B0ull : 0x180D36D20ull;
        d.offsets=(PreyEditionOffsets){.lua_state=0x150,.lua_previous=0x20,
            .lua_status=0x130,.lua_frame=0x140,.lua_jump_buffer=0x118,
            .lua_saved_rsp=0x148,.lua_state_jump=0xa8};
        d.originals.lua_protected_call=raw_protected;
        prey_active_edition=&d;
        uint64_t stack[256]={0}, state[32]={0};
        /* Win64 function entry is eight bytes below a 16-byte boundary. */
        uint64_t entry=(((uintptr_t)(stack+128)) & ~UINT64_C(15))+8;
        uint64_t sp=entry-d.offsets.lua_saved_rsp;
        wr64(sp+d.offsets.lua_state,(uintptr_t)state);
        wr64(sp+d.offsets.lua_previous,0x9876);
        wr32(sp+d.offsets.lua_status,7);
        wr64(entry-8,0xdeadbeef);
        CPU c={0}; c.rsp=entry;
        prey_lua_protected(&c);
        assert(c.rax==7 && c.rcx==(uintptr_t)state && c.rsp==entry+8);
        assert(c.rbx==0xdeadbeef && c.rip==d.addresses.lua_recovery_rip);
        assert(rd64((uintptr_t)state+d.offsets.lua_state_jump)==0x9876);
        assert(lua_scope==NULL);
    }
    assert(restored==2);
    puts("LUA_EDITION_RECOVERY_OK editions=2");
}
