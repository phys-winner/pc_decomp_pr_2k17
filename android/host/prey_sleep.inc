/* Shared Sleep implementation, instantiated with bound edition data below. */
static void log_flush_wait(CPU *c) {
    uint64_t ret=0;
    if(c->rsp<0x10000ull||(c->rsp>>47)!=0)return;
    memcpy(&ret,(const void *)(uintptr_t)c->rsp,8);
    int which=ret==prey_edition()->addresses.main_wait_return?0:ret==prey_edition()->addresses.render_wait_return?1:ret==prey_edition()->addresses.loading_wait_return?2:-1;
    if(which<0)return;
    prey_sched_role(which==0?0:1);
    if(which==0){
        /* The main thread's handshake spin (calls < 2 ms apart), subtracted from the frame time
         * that ADPF receives: what is left is the main thread's own work. */
        static _Thread_local int64_t main_last;
        struct timespec ts;clock_gettime(CLOCK_MONOTONIC,&ts);
        int64_t now=(int64_t)ts.tv_sec*1000000000LL+ts.tv_nsec;
        if(main_last&&now-main_last<2000000)prey_sched_main_wait(now-main_last);
        main_last=now;
    }
    if(waitstats_on())wait_note(which);
    static uint32_t last_flush[3];
    static int count[3];
    static time_t next_sec[3];
    /* Every Sleep(0) of these three spin loops comes here: the limits go first, and the clock
     * (bionic time() is a gettimeofday) only when a line may still be printed.  Reading it on
     * every call was 5.5% of the main thread in c1-152. */
    if(count[which]>=24)return;
    uint64_t obj=which==1?c->rdi:c->rbx;
    uint32_t flush=0;uint8_t quit=0;
    if(obj>0x10000ull&&(obj>>47)==0){
        flush=*(volatile uint32_t *)(uintptr_t)(obj+0x50ull);
        quit=*(volatile uint8_t *)(uintptr_t)(obj+0x40ull);
    }
    int changed_flush=count[which]&&flush!=last_flush[which];
    if(count[which]>=12&&!changed_flush)return;
    time_t now=time(NULL);
    if(count[which]&&!changed_flush&&now<next_sec[which])return;
    last_flush[which]=flush;++count[which];next_sec[which]=now+8;
    uint64_t dev=0,rt=0;
    if((GVA(0x182B3E8E0)>>47)==0)dev=rd64(GVA(0x182B3E8E0));
    if(dev>0x10000ull&&(dev>>47)==0)rt=rd64(dev+0xD90ull);
    fprintf(stderr,"PREY_FLUSH_WAIT site=0x%" PRIx64 " obj=0x%" PRIx64 " flush=%u quit=%u rt=0x%" PRIx64 " same=%d tid=%d\n",
            ret,obj,flush,quit,rt,obj==rt,(int)syscall(SYS_gettid));
}
/* Main pops a lock-free queue at 0x18009C690 and Sleep(1)s while the two
 * indices stay equal (return 0x18009C70A). The render thread only produces
 * that queue after m_nFlush is set, and Main is the thread that sets it,
 * after this wait. c1-118 sat here with flush already 0, so the shadow pool
 * never existed and the albedo swap never ran. One store of 1 is the same
 * store SyncMainWithRender makes at 0x180FEF883. The queue flag is not cleared. */
static void prey_kick_idle_render(CPU *c) {
    uint64_t ret=0;
    if(c->rsp<0x10000ull||(c->rsp>>47)!=0)return;
    memcpy(&ret,(const void *)(uintptr_t)c->rsp,8);
    if(ret!=prey_edition()->addresses.occlusion_wait_return)return;
    if(c->rdi<0x10000ull||(c->rdi>>47)!=0)return;
    if(c->rsi<0x10000ull||(c->rsi>>47)!=0)return;
    if(c->r14<0x10000ull||(c->r14>>47)!=0)return;
    uint32_t idx_a=*(volatile uint32_t *)(uintptr_t)c->rdi;
    uint32_t idx_b=*(volatile uint32_t *)(uintptr_t)c->rsi;
    uint32_t flag=*(volatile uint32_t *)(uintptr_t)c->r14;
    static time_t stuck_since;
    static int kicks;
    static time_t next_note;
    static uint64_t stuck_ms, last_wait_queue;
    static uint32_t last_wait_iter;
    static pid_t last_wait_tid;
    if(!flag||idx_a!=idx_b){stuck_since=0;stuck_ms=0;return;}
    /* Only ONE continuous wait counts.  The loop leaves without another Sleep as soon as the queue
     * has data, so this hook never saw the end of a wait and the timer kept the first wait's
     * start: 2026-11-21 every run "recovered" every ~1.6 s in the world (n=64/128/192 at
     * 86/194/298 s of a soak) with count_was 13..61, taking a producer off a queue that was merely
     * busy.  (A 50 ms gap rule was not enough: the next frame's wait comes ~17 ms later.)  The
     * loop's own counter tells waits apart: ebx starts at 0 in every wait (0x18009C6BE), grows by
     * one per poll and reaches this Sleep(1) from 12 on (cmp edx, 10; setnle cl).  A counter that
     * did not grow, another queue (rbp) or another thread is a new wait: start over. */
    {
        const uint32_t iter=(uint32_t)c->rbx;
        const pid_t tid=(pid_t)syscall(SYS_gettid);
        if(iter<=last_wait_iter||c->rbp!=last_wait_queue||tid!=last_wait_tid){stuck_ms=0;stuck_since=0;}
        last_wait_iter=iter;last_wait_queue=c->rbp;last_wait_tid=tid;
    }
    /* c1-126/127 (Turnip): RenderBufferedRenderMeshes waited here on the CheckOcclusion output
     * queue (owner+0x480) with the CCullThread at state 4 (check job launched), the input queue
     * drained (write +0x410 == read +0x440), producer count +0x4b0 still 1 and running +0x4ac
     * still 1, and every job worker idle: the job's epilogue (0x18027E5C0: lock xadd count,-1;
     * running=0 when it was the last) never ran. After 1.5 s of that state do exactly that
     * epilogue here, so the frame ends without the missing producer. debug.prey.cullrecover=0
     * keeps waiting (diagnostics). */
    {
        struct timespec ts;clock_gettime(CLOCK_MONOTONIC,&ts);
        uint64_t now_ms=(uint64_t)ts.tv_sec*1000u+(uint64_t)ts.tv_nsec/1000000u;
        if(!stuck_ms)stuck_ms=now_ms;
        static int recover_on=-1;
        if(recover_on<0){char v[PROP_VALUE_MAX]={0};recover_on=!(__system_property_get("debug.prey.cullrecover",v)>0&&v[0]=='0');}
        uint64_t owner=0;
        if((GVA(prey_edition()->addresses.cull_owner)>>47)==0)owner=rd64(GVA(prey_edition()->addresses.cull_owner));
        if(recover_on&&owner>0x10000ull&&(owner>>47)==0&&c->rbp==owner+0x480ull&&now_ms-stuck_ms>=1500u){
            volatile uint32_t *in_write=(volatile uint32_t *)(uintptr_t)(owner+0x410ull);
            volatile uint32_t *in_read=(volatile uint32_t *)(uintptr_t)(owner+0x440ull);
            volatile uint32_t *state=(volatile uint32_t *)(uintptr_t)(owner+0x204ull);
            if(*in_write==*in_read){
                static int recovers;
                uint32_t old=__atomic_fetch_sub((volatile uint32_t *)(uintptr_t)(owner+0x4b0ull),1u,__ATOMIC_SEQ_CST);
                if(old==1u)__atomic_store_n((volatile uint32_t *)(uintptr_t)(owner+0x4acull),0u,__ATOMIC_SEQ_CST);
                ++recovers;
                if(recovers<=16||recovers%64==0)
                    fprintf(stderr,"PREY_CULL_RECOVER n=%d waited_ms=%llu state=%u in=%u count_was=%u a=%u b=%u tid=%d\n",
                            recovers,(unsigned long long)(now_ms-stuck_ms),*state,*in_read,old,idx_a,idx_b,(int)syscall(SYS_gettid));
                stuck_ms=0;stuck_since=0;
                return;
            }
        }
    }
    time_t now=time(NULL);
    if(!stuck_since)stuck_since=now;
    if(now-stuck_since<8)return;
    stuck_since=now;
    /* c1-124/125 (Turnip, device kept): this kick fired and the next frame crashed, once on a
     * freed Scaleform object (FLASH_RENDERING delete, 0x180F347BC) and once on a garbage render
     * command (0x180FEA78D). 0x18009C690 is the "Wait For Data" pop of the CheckOcclusion
     * queues: rbp is the queue (owner+0x480 output read by RenderBufferedRenderMeshes,
     * owner+0x400 input read by the CheckOcclusion job). Name the queue and every guest stack;
     * the kick itself only runs with debug.prey.qkick=1. */
    {
        static int census;
        if(census<3){
            ++census;
            uint64_t owner=0;
            if((GVA(prey_edition()->addresses.cull_owner)>>47)==0)owner=rd64(GVA(prey_edition()->addresses.cull_owner));
            const char *which=owner&&c->rbp==owner+0x480ull?"output":owner&&c->rbp==owner+0x400ull?"input":"other";
            char line[1200];
            int len=snprintf(line,sizeof line,"PREY_QWAIT_STACK n=%d queue=%s rbp=0x%" PRIx64 " owner=0x%" PRIx64 " a=%u b=%u flag=%u tid=%d ret=",
                             census,which,c->rbp,owner,idx_a,idx_b,flag,(int)syscall(SYS_gettid));
            int found=0;
            for(uint64_t p=c->rsp;p<c->rsp+4096&&found<20&&len<(int)sizeof line-24;p+=8){
                uint64_t v=*(volatile uint64_t *)(uintptr_t)p;
                if(v>=UINT64_C(0x180001000)&&v<prey_edition()->addresses.guest_code_end){
                    len+=snprintf(line+len,sizeof line-(size_t)len,"%" PRIx64 ",",v);++found;
                }
            }
            fprintf(stderr,"%s\n",line);
            /* CCullThread at owner+0x200: byte +0, state +4 (1 prepare queued, 2 prepared,
             * 3 check requested before prepare finished, 4 check job launched), request +0x78,
             * prepare job state +0xb8. Then the raw input (+0x400) and output (+0x480) queues. */
            if(owner>0x10000ull&&(owner>>47)==0){
                uint64_t cull=owner+0x200ull;
                len=snprintf(line,sizeof line,"PREY_QWAIT_CULL n=%d active=%u state=%u req=%u jobstate=0x%08x in=",census,
                             (unsigned)*(volatile uint8_t *)(uintptr_t)cull,*(volatile uint32_t *)(uintptr_t)(cull+4),
                             *(volatile uint32_t *)(uintptr_t)(cull+0x78),*(volatile uint32_t *)(uintptr_t)(cull+0xb8));
                for(unsigned i=0;i<0x50u;i+=4)len+=snprintf(line+len,sizeof line-(size_t)len,"%x,",*(volatile uint32_t *)(uintptr_t)(owner+0x400ull+i));
                len+=snprintf(line+len,sizeof line-(size_t)len," out=");
                for(unsigned i=0;i<0x40u;i+=4)len+=snprintf(line+len,sizeof line-(size_t)len,"%x,",*(volatile uint32_t *)(uintptr_t)(owner+0x480ull+i));
                fprintf(stderr,"%s\n",line);
            }
            win64_threads_dump_guest("qwait");
        }
        char kick[PROP_VALUE_MAX]={0};
        if(!(__system_property_get("debug.prey.qkick",kick)>0&&kick[0]=='1'))return;
    }
    uint64_t dev=0,rt=0;
    if((GVA(prey_edition()->addresses.render_device)>>47)==0)dev=rd64(GVA(prey_edition()->addresses.render_device));
    if(dev>0x10000ull&&(dev>>47)==0)rt=rd64(dev+0xD90ull);
    if(rt<0x10000ull||(rt>>47)!=0)return;
    uint32_t flush=*(volatile uint32_t *)(uintptr_t)(rt+0x50ull);
    if(flush!=0){
        if(now>=next_note){
            fprintf(stderr,"PREY_QWAIT_BUSY a=%u b=%u flag=%u flush=%u tid=%d\n",
                    idx_a,idx_b,flag,flush,(int)syscall(SYS_gettid));
            next_note=now+2;
        }
        return;
    }
    if(kicks>=8){
        if(now>=next_note){
            fprintf(stderr,"PREY_QWAIT_STILL a=%u b=%u flag=%u flush=0 tid=%d\n",
                    idx_a,idx_b,flag,(int)syscall(SYS_gettid));
            next_note=now+2;
        }
        return;
    }
    *(volatile uint32_t *)(uintptr_t)(rt+0x50ull)=1u;
    ++kicks;
    fprintf(stderr,"PREY_QWAIT_KICK n=%d a=%u b=%u flag=%u tid=%d\n",
            kicks,idx_a,idx_b,flag,(int)syscall(SYS_gettid));
}
/* A thread that calls Sleep(0) in a tight loop is waiting for another one: CryEngine's render
 * thread waiting for the main thread spent 14.8% of its cycles in sched_yield and 14.4% in the
 * clock reads of that loop (c1-150 simpleperf), on a core the main thread needed.  After 32 yields
 * in a row (calls less than 2 ms apart) each further Sleep(0) sleeps 50 us; debug.prey.yieldsleep=0
 * keeps plain yields. */
static int yield_sleep_on(void) {
    static int on=-1;
    /* Opt-in (debug.prey.yieldsleep=1): c1-151 crashed with it on and the cause is not known yet. */
    if (on<0) { char value[PROP_VALUE_MAX]={0}; on=__system_property_get("debug.prey.yieldsleep",value)>0&&value[0]=='1'; }
    return on;
}
static _Thread_local uint32_t yield_streak;
static _Thread_local int64_t yield_last_ns;
/* debug.prey.waitsleep=1: SyncMainWithRender polls m_nFlush with Sleep(0) at 0x180FEF6F3 while the
 * render thread finishes the previous frame.  c1-156/157: the main thread spent 22-42% of every
 * second there, ~280 000 polls per second on a big core, heat that the GPU (the bottleneck) shares.
 * After 16 polls in a row (less than 1 ms apart) each further poll sleeps 50 us: the flag is seen
 * at most 50 us later and the core idles.  Only the two handshake sites (main_wait_sleep) and
 * their one thread each; c1-151 slept every thread's Sleep(0) (debug.prey.yieldsleep) and then
 * crashed. */
static int waitsleep_on(void) {
    static int on=-1;
    if(on<0){char v[PROP_VALUE_MAX]={0};on=__system_property_get("debug.prey.waitsleep",v)>0&&v[0]=='1';}
    return on;
}
/* The render thread's own poll of the same handshake (0x180FE975E, waiting for main to hand it
 * the next frame) gets the same treatment: c1-161 at 50% render scale had the render thread spend
 * ~70% of its time there, sched_yield and the clock, on a big core next to the main thread. */
static int main_wait_sleep(CPU *c) {
    static uint32_t streak[2];
    static uint64_t last_ns[2];
    uint64_t ret=0;
    if(c->rsp<0x10000ull||(c->rsp>>47)!=0)return 0;
    memcpy(&ret,(const void *)(uintptr_t)c->rsp,8);
    int site=ret==prey_edition()->addresses.main_wait_return?0:ret==prey_edition()->addresses.render_wait_return?1:-1;
    if(site<0)return 0;
    struct timespec now;clock_gettime(CLOCK_MONOTONIC,&now);
    uint64_t ns=(uint64_t)now.tv_sec*1000000000ull+(uint64_t)now.tv_nsec;
    if(ns-last_ns[site]>1000000ull)streak[site]=0;
    last_ns[site]=ns;
    if(++streak[site]<=16)return 0;
    struct timespec t={0,50000};nanosleep(&t,NULL);
    return 1;
}
/* debug.prey.yieldprof=1: count Sleep(0)/Sleep(n) calls per guest return address and thread;
 * every 4 s the busiest sites are logged as PREY_YIELD_SITES (where loads and frames wait). */
static int yieldprof_on(void) {
    static int on=-1;
    if(on<0){char v[PROP_VALUE_MAX]={0};on=__system_property_get("debug.prey.yieldprof",v)>0&&v[0]=='1';}
    return on;
}
#define YIELD_SITES 256
static struct { uint64_t ret; uint32_t tid, ms; uint64_t count; } yield_sites[YIELD_SITES];
static pthread_mutex_t yield_sites_mutex=PTHREAD_MUTEX_INITIALIZER;
static uint64_t yield_sites_logged_ns;
static void yield_sample(CPU *c,uint32_t ms){
    uint64_t ret=0;
    if(c->rsp<0x10000ull||(c->rsp>>47)!=0)return;
    memcpy(&ret,(const void *)(uintptr_t)c->rsp,8);
    uint32_t tid=(uint32_t)gettid();
    struct timespec now;clock_gettime(CLOCK_MONOTONIC,&now);
    uint64_t ns=(uint64_t)now.tv_sec*1000000000ull+(uint64_t)now.tv_nsec;
    pthread_mutex_lock(&yield_sites_mutex);
    unsigned slot=(unsigned)((ret>>2)^(ret>>12)^tid^ms)%YIELD_SITES;
    for(unsigned probe=0;probe<YIELD_SITES;++probe,slot=(slot+1)%YIELD_SITES){
        if(!yield_sites[slot].count){yield_sites[slot].ret=ret;yield_sites[slot].tid=tid;yield_sites[slot].ms=ms;}
        if(yield_sites[slot].ret==ret&&yield_sites[slot].tid==tid&&yield_sites[slot].ms==ms){++yield_sites[slot].count;break;}
    }
    if(ns-yield_sites_logged_ns>4000000000ull){
        yield_sites_logged_ns=ns;
        for(unsigned k=0;k<6;++k){
            unsigned best=YIELD_SITES;
            for(unsigned i=0;i<YIELD_SITES;++i)if(yield_sites[i].count&&(best==YIELD_SITES||yield_sites[i].count>yield_sites[best].count))best=i;
            if(best==YIELD_SITES)break;
            fprintf(stderr,"PREY_YIELD_SITES rank=%u ret=0x%" PRIx64 " tid=%u ms=%u count=%" PRIu64 "\n",k,yield_sites[best].ret,yield_sites[best].tid,yield_sites[best].ms,yield_sites[best].count);
            yield_sites[best].count=0;
        }
        memset(yield_sites,0,sizeof yield_sites);
    }
    pthread_mutex_unlock(&yield_sites_mutex);
}
/* The render thread's wait for the main thread while a level loads (0x180FEF2B8, sub_180FEF210
 * polls [obj+0x50] with Sleep(0)): ~650 000 polls per second on a big core for the whole load
 * (2026-11-21, PREY_YIELD_SITES), next to the main thread that does the loading. After 64 polls
 * in a row (less than 1 ms apart) each further poll sleeps 100 us; the flag is seen at most
 * 100 us later. On by default; debug.prey.loadsleep=0 keeps plain yields. */
static int loading_wait_sleep(CPU *c) {
    static int on=-1;
    static _Thread_local uint32_t streak;
    static _Thread_local uint64_t last_ns;
    if(on<0){char v[PROP_VALUE_MAX]={0};on=!(__system_property_get("debug.prey.loadsleep",v)>0&&v[0]=='0');}
    if(!on||c->rsp<0x10000ull||(c->rsp>>47)!=0)return 0;
    uint64_t ret=0;memcpy(&ret,(const void *)(uintptr_t)c->rsp,8);
    if(ret!=prey_edition()->addresses.loading_wait_return)return 0;
    struct timespec now;clock_gettime(CLOCK_MONOTONIC,&now);
    uint64_t ns=(uint64_t)now.tv_sec*1000000000ull+(uint64_t)now.tv_nsec;
    if(ns-last_ns>1000000ull)streak=0;
    last_ns=ns;
    if(++streak<=64)return 0;
    struct timespec t={0,100000};nanosleep(&t,NULL);
    return 1;
}
/* PERF-PLAN 1.3.  RenderBufferedRenderMeshes (main thread) waits for the CheckOcclusion results in
 * the "Wait For Data" pop 0x18009C690 and calls Sleep(1) while the queue stays empty (ret
 * 0x18009C70A; rdi/rsi = the queue's two indices, r14 = the producer flag, as in
 * prey_kick_idle_render).  On Android Sleep(1) is a 1 ms nanosleep plus timer slack and wakeup:
 * 1.29 ms on average, ~66 times a second in the Lobby fight = 8 % of the main thread's wall time,
 * while the data mostly arrives within microseconds.  Here the thread waits on the index's cache
 * line with LDAXR+WFE (woken by the producer's store, at the latest by the kernel's 100 us event
 * stream) and returns as soon as the queue has data or the producer stopped, never later than the
 * 1 ms of Sleep(1).  A WFE that sleeps > 300 us means there is no event stream: then sched_yield.
 * debug.prey.occlwait=0 keeps the plain Sleep(1). */
static int occlwait_on(void) {
    static int on=-1;
    if(on<0){char v[PROP_VALUE_MAX]={0};on=!(__system_property_get("debug.prey.occlwait",v)>0&&v[0]=='0');}
    return on;
}
/* debug.prey.occlwait=2: the same wait already for the first ten rounds, where the loop calls
 * Sleep(0) (a sched_yield spin that was ~12 % of the main thread in the uncapped Lobby fight). */
static int occlwait_yield_on(void) {
    static int on=-1;
    if(on<0){char v[PROP_VALUE_MAX]={0};on=__system_property_get("debug.prey.occlwait",v)>0&&v[0]=='2';}
    return on;
}
static int64_t mono_ns(void) {
    struct timespec ts;clock_gettime(CLOCK_MONOTONIC,&ts);
    return (int64_t)ts.tv_sec*1000000000LL+ts.tv_nsec;
}
static int occlusion_wait(CPU *c) {
    if(!occlwait_on()||c->rsp<0x10000ull||(c->rsp>>47)!=0)return 0;
    uint64_t ret=0;memcpy(&ret,(const void *)(uintptr_t)c->rsp,8);
    if(ret!=prey_edition()->addresses.occlusion_wait_return)return 0;
    if(c->rdi<0x10000ull||(c->rdi>>47)!=0||c->rsi<0x10000ull||(c->rsi>>47)!=0||c->r14<0x10000ull||(c->r14>>47)!=0)return 0;
    const volatile uint32_t *a=(const volatile uint32_t *)(uintptr_t)c->rdi;
    const volatile uint32_t *b=(const volatile uint32_t *)(uintptr_t)c->rsi;
    const volatile uint32_t *flag=(const volatile uint32_t *)(uintptr_t)c->r14;
    static int wfe_ok=1;
    int64_t start=mono_ns(),now=start;int timed_out=0,slow=0;
    for(;;){
        uint32_t va;
        __asm__ volatile("ldaxr %w0, [%1]":"=r"(va):"r"(a):"memory");
        if(va!=*b||!*flag){__asm__ volatile("clrex":::"memory");break;}
        if(__atomic_load_n(&wfe_ok,__ATOMIC_RELAXED)){
            int64_t before=now;
            __asm__ volatile("wfe":::"memory");
            now=mono_ns();
            if(now-before>300000){__atomic_store_n(&wfe_ok,0,__ATOMIC_RELAXED);slow=1;}
        }else{
            __asm__ volatile("clrex":::"memory");
            sched_yield();
            now=mono_ns();
        }
        if(now-start>=1000000){timed_out=1;break;}
    }
    prey_sched_occlusion_wait(now-start,timed_out,slow);
    return 1;
}
static int fast_sleep(CPU *c) {
    uint32_t ms=(uint32_t)c->rcx;
    if (yieldprof_on()) yield_sample(c,ms);
    /* Sleep(0) gives up the rest of the time slice and returns at once when no
     * other thread is ready; nanosleep(0) would wait for timer slack instead. */
    if (!ms) {
        log_flush_wait(c);
        if (c->rsp>=0x10000ull && (c->rsp>>47)==0) {
            uint64_t ret; memcpy(&ret,(const void *)(uintptr_t)c->rsp,8);
            if (ret==prey_edition()->addresses.render_wait_return) {
                int prey_render_flush_wait(uint64_t object);   /* prey_sched.c (PERF-PLAN 1.4) */
                if (prey_render_flush_wait(c->rdi)) return 1;
            }
            if (ret==prey_edition()->addresses.main_wait_return) {
                int prey_main_flush_wait(uint64_t object);     /* SyncMainWithRender: rbx = SRenderThread */
                if (prey_main_flush_wait(c->rbx)) return 1;
            }
        }
        if (waitsleep_on() && main_wait_sleep(c)) return 1;
        if (occlwait_yield_on() && occlusion_wait(c)) return 1;
        if (loading_wait_sleep(c)) return 1;
        if (yield_sleep_on()) {
            struct timespec now; clock_gettime(CLOCK_MONOTONIC,&now);
            int64_t ns=(int64_t)now.tv_sec*1000000000LL+now.tv_nsec;
            if (ns-yield_last_ns>2000000) yield_streak=0;
            yield_last_ns=ns;
            if (++yield_streak>32) { struct timespec t={0,50000}; nanosleep(&t,NULL); return 1; }
        }
        sched_yield();
        return 1;
    }
    if (ms==1) { prey_kick_idle_render(c); if (occlusion_wait(c)) return 1; }
    struct timespec t={ms/1000,(ms%1000)*1000000}; while (nanosleep(&t,&t) && errno==EINTR) {}
    return 1;
}


