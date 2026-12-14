/* Replay shared settings object access against both descriptor layouts. */
#include "../android/host/prey_port_settings.c"
#include <assert.h>

const PreyEditionDesc *prey_active_edition;
static uint64_t framework, actors, players[5];
static unsigned character;
static uint64_t method_count;
static uint64_t expected_focus,expected_action;
static unsigned focus_calls;
void dispatch(CPU *c,uint64_t target) {
    ++method_count;
    if(target==0x9001) c->rax=framework;
    else if(target==0x9002) c->rax=actors;
    else if(target==0x9003) { assert(c->rdx==0x7777); c->rax=players[character]; }
    else if(target==0x9004) {
        assert(c->rcx==expected_focus && rd64(c->rdx)==expected_action);
        assert(c->r8==1 && c->xmm[3].f32[0]==1.0f); ++focus_calls;
    } else abort();
    c->rsp+=8;
}

int main(void) {
    static const PreyEditionOffsets layouts[2]={
        {
#include "../android/editions/base_offsets.inc"
        },{
#include "../android/editions/whiplash_offsets.inc"
        }
    };
    uint64_t game_vt[32]={0},framework_vt[128]={0},actors_vt[8]={0};
    uint64_t game_object=(uintptr_t)game_vt;
    uint64_t framework_object=(uintptr_t)framework_vt,actors_object=(uintptr_t)actors_vt;
    framework=(uintptr_t)&framework_object; actors=(uintptr_t)&actors_object;
    uint64_t game=(uintptr_t)&game_object,env=1,system=0x4567;
    unsigned char ark[0x500]={0},service[0x180]={0},console[0x210]={0};
    uint64_t ark_ptr=(uintptr_t)ark;
    uint64_t stack[512]={0}; CPU cpu={0}; cpu.rsp=(uintptr_t)(stack+400);
    for(unsigned i=0;i<5;++i) players[i]=0x10000+0x100*i;
    for(unsigned e=0;e<2;++e) {
        PreyEditionDesc d={.id=e?"whiplash":"base",.offsets=layouts[e]};
        d.addresses.game=(uintptr_t)&game;
        d.addresses.ark_game=(uintptr_t)&ark_ptr;
        d.addresses.environment=(uintptr_t)&env;
        d.addresses.settings_system=(uintptr_t)&system;
        prey_active_edition=&d;
        memset(game_vt,0,sizeof game_vt);
        game_vt[d.offsets.game_framework/8]=0x9001;
        framework_vt[0xc0/8]=0x9002; actors_vt[0x18/8]=0x9003;
        for(character=0;character<5;++character) assert(local_player(&cpu)==players[character]);
        wr64((uintptr_t)console+0x200,e ? 0xbad : system);
        assert(settings_system((uintptr_t)console)==system);
        memset(ark,0,sizeof ark); memset(service,0,sizeof service);
        wr64((uintptr_t)ark+d.offsets.ark_inventory_service,(uintptr_t)service);
        assert(!inventory_ready());
        wr64((uintptr_t)service+d.offsets.inventory_service_ready,1);
        assert(inventory_ready()); env=0; assert(!inventory_ready()); env=1;
        /* Missing feature mappings must return before touching an invalid object. */
        update_scope(1); finish_focus(&cpu,1,1,1,1);
        unsigned char player[0x2000]={0},focus[0x100]={0},actions[0x1000]={0},action[64]={0};
        uint64_t actions_ptr=(uintptr_t)actions;
        expected_focus=(uintptr_t)focus;expected_action=(uintptr_t)(action+16);
        d.features=PREY_FEATURE_FOCUS;d.addresses.actions=(uintptr_t)&actions_ptr;d.addresses.select_ability=0x9004;
        wr64((uintptr_t)player+d.offsets.player_components+d.offsets.focus_controller,expected_focus);
        wr8(expected_focus+0x88,1);
        wr64((uintptr_t)actions+d.offsets.focus_cancel_action,expected_action);
        finish_focus(&cpu,(uintptr_t)player,CANCEL_SPIRAL,0,-1);
        assert(rd32(expected_action-12)==1);
    }
    assert(method_count==32 && focus_calls==2);
    puts("LIVE_EDITION_LAYOUT_OK editions=2 actors=5 inventory_gates=1 feature_gates=1");
}
