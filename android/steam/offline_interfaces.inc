/* Offline Steam ABI. Sentinels are outside controller/apps and reflection ranges.
 * Offsets are CSteamAPIContext, not the preceding 16-byte context-init record. */
#define OFFLINE_BASE UINT64_C(0xE5E91000)
enum { OFF_USER, OFF_FRIENDS, OFF_UTILS, OFF_STATS, OFF_REMOTE, OFF_SHOTS, OFF_COUNT };
static const unsigned offline_offsets[OFF_COUNT] = {0x08,0x10,0x18,0x28,0x48,0x50};
/* User019, Friends015, Utils009, UserStats011, RemoteStorage014, Screenshots003. */
static const unsigned offline_slots[OFF_COUNT] = {29,73,32,43,55,9};
static uint64_t offline_vt[OFF_COUNT][128], offline_obj[OFF_COUNT];
static char offline_name[] = "Android", offline_empty[] = "";
static pthread_mutex_t steam_event_mu = PTHREAD_MUTEX_INITIALIZER;
static struct { uint64_t object; unsigned id; } steam_callbacks[64];
static struct { unsigned id, handle; int result; } steam_events[32];
static unsigned steam_event_head, steam_event_count;
static int screenshots_hooked;
void prey_steam_screenshot_event(unsigned id, unsigned handle, int result) {
    pthread_mutex_lock(&steam_event_mu);
    if (steam_event_count < 32) {
        unsigned i=(steam_event_head+steam_event_count++)%32;
        steam_events[i].id=id; steam_events[i].handle=handle; steam_events[i].result=result;
    }
    pthread_mutex_unlock(&steam_event_mu);
}
static void offline_init(void) {
    for (unsigned k=0;k<OFF_COUNT;++k) {
        for (unsigned s=0;s<offline_slots[k];++s) offline_vt[k][s]=OFFLINE_BASE+k*0x400+s*8;
        offline_obj[k]=(uintptr_t)offline_vt[k];
        win64_region_add((uintptr_t)offline_vt[k],sizeof offline_vt[k],0);
        win64_region_add((uintptr_t)&offline_obj[k],8,0);
    }
    win64_region_add((uintptr_t)offline_name,sizeof offline_name,0);
    win64_region_add((uintptr_t)offline_empty,sizeof offline_empty,0);
}
static void offline_context(uint64_t context) {
    /* stub_init is guarded by the bridge's pthread_once. */
    for (unsigned k=0;k<OFF_COUNT;++k) {
        uint64_t *slot=win64_pointer(context+offline_offsets[k],8,1);
        if (!*slot) *slot=(uintptr_t)&offline_obj[k];
    }
}
static int offline_import(CPU *c,const char *name) {
    if (!strcmp(name,"SteamAPI_RegisterCallback")) {
        if(c->rcx){wr8(c->rcx+8,rd8(c->rcx+8)|1);wr32(c->rcx+12,(uint32_t)c->rdx);}
        pthread_mutex_lock(&steam_event_mu);
        for(unsigned i=0;i<64;++i) if(!steam_callbacks[i].object||steam_callbacks[i].object==c->rcx){
            steam_callbacks[i].object=c->rcx;steam_callbacks[i].id=(unsigned)c->rdx;break;
        }
        pthread_mutex_unlock(&steam_event_mu);c->rax=0;return 1;
    }
    if (!strcmp(name,"SteamAPI_UnregisterCallback")) {
        if(c->rcx)wr8(c->rcx+8,rd8(c->rcx+8)&~1u);
        pthread_mutex_lock(&steam_event_mu);
        for(unsigned i=0;i<64;++i)if(steam_callbacks[i].object==c->rcx)steam_callbacks[i].object=0;
        pthread_mutex_unlock(&steam_event_mu);c->rax=0;return 1;
    }
    if (strcmp(name,"SteamAPI_RunCallbacks")) return 0;
    /* Snapshot listeners before dispatch: callbacks may unregister themselves. Run only on
     * the game's callback-pump thread, never the encoder/render/UI thread. */
    for(unsigned budget=0;budget<32;++budget) {
        unsigned id,handle;int result;uint64_t objects[64];unsigned count=0;
        pthread_mutex_lock(&steam_event_mu);
        if(!steam_event_count){pthread_mutex_unlock(&steam_event_mu);break;}
        id=steam_events[steam_event_head].id;handle=steam_events[steam_event_head].handle;result=steam_events[steam_event_head].result;
        steam_event_head=(steam_event_head+1)%32;--steam_event_count;
        for(unsigned i=0;i<64;++i)if(steam_callbacks[i].object&&steam_callbacks[i].id==id)objects[count++]=steam_callbacks[i].object;
        pthread_mutex_unlock(&steam_event_mu);
        /* Payload resides on the guest stack, with the Win64 home space below it. */
        for(unsigned i=0;i<count;++i) {
            CPU call=*c;call.rsp=(c->rsp-512)&~UINT64_C(15);
            uint64_t payload=call.rsp+64;
            wr32(payload,handle);wr32(payload+4,(uint32_t)result);
            call.rcx=objects[i];call.rdx=payload;
            uint64_t vt=rd64(objects[i]),target=rd64(vt);
            push64(&call,UINT64_C(0xE5EE0010));dispatch(&call,target);
        }
    }
    c->rax=0;return 1;
}
static int offline_dispatch(CPU *c,uint64_t target) {
    if(target<OFFLINE_BASE || target>=OFFLINE_BASE+OFF_COUNT*0x400)return 0;
    unsigned k=(unsigned)(target-OFFLINE_BASE)/0x400,s=(unsigned)(target-OFFLINE_BASE)%0x400/8;
    if((target&7)||s>=offline_slots[k])return 0;
    c->rax=0;
    if(k==OFF_SHOTS) {
        switch(s) {
        case 0: c->rax=prey_screenshot_write((void*)(uintptr_t)c->rdx,(uint32_t)c->r8,(unsigned)c->r9,(unsigned)rd64(c->rsp+40));break;
        case 1: c->rax=prey_screenshot_import((const char*)(uintptr_t)c->rdx);break;
        case 2:
            if(prey_screenshot_trigger(screenshots_hooked) && screenshots_hooked)prey_steam_screenshot_event(2302,0,0);
            break;
        case 3: screenshots_hooked=(uint8_t)c->rdx!=0;break;
        case 7: c->rax=screenshots_hooked;break;
        case 8: /* A VR stereo filename can be imported as an ordinary image. */
            c->rax=prey_screenshot_import((const char*)(uintptr_t)c->r8);break;
        default: break; /* SetLocation/TagUser/TagPublishedFile: unsupported handle => false. */
        }
    } else if(k==OFF_USER && s==2) {if(c->rdx)wr64(c->rdx,0);c->rax=c->rdx;}
    else if(k==OFF_REMOTE && s==9) c->rax=UINT64_MAX;
    else if(k==OFF_FRIENDS && (s==0||s==7)) c->rax=(uintptr_t)offline_name;
    else if(k==OFF_FRIENDS && (s==9||s==11||s==14||s==20||s==21||s==45||s==47)) c->rax=(uintptr_t)offline_empty;
    else if(k==OFF_STATS && (s==12||s==15||s==24)) c->rax=(uintptr_t)offline_empty;
    else if(k==OFF_REMOTE && s==19) {c->rax=(uintptr_t)offline_empty;if(c->r8)wr32(c->r8,0);}
    else if(k==OFF_UTILS) {
        if(s==5){if(c->r8)wr32(c->r8,0);if(c->r9)wr32(c->r9,0);} /* GetImageSize */
        if(s==4)c->rax=(uintptr_t)offline_empty; /* GetIPCountry */
        if(s==8)c->rax=255; /* Unknown battery power */
        if(s==9)c->rax=prey_edition_is_base()?480490:865670; /* GetAppID */
        if(s==11 && c->r8)wr8(c->r8,1); /* IsAPICallCompleted: failed=true */
        if(s==12)c->rax=UINT32_MAX; /* InvalidHandle */
        if(s==13) { uint64_t failed=rd64(c->rsp+48);if(failed)wr8(failed,1); }
        if(s==23)c->rax=(uintptr_t)offline_empty; /* GetSteamUILanguage */
        if(s==22 && c->rdx && (unsigned)c->r8)wr8(c->rdx,0);
    }
    /* All online gates stay false. No fake async handle that can leave a menu waiting. */
    if(k==OFF_USER && s==6 && c->rdx && (int)c->r8>0)wr8(c->rdx,0);
    if(k==OFF_STATS){
        if((s==1||s==2)&&c->r8)wr32(c->r8,0);
        if(s==6&&c->r8)wr8(c->r8,0);
        if(s==9){if(c->r8)wr8(c->r8,0);if(c->r9)wr32(c->r9,0);}
        if((s==17||s==18)&&c->r9)wr32(c->r9,0);
        if((s==19||s==20)&&c->r9)wr8(c->r9,0);
    }
    if(k==OFF_REMOTE&&s==20){if(c->rdx)wr64(c->rdx,0);if(c->r8)wr64(c->r8,0);}
    return 1;
}
