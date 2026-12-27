/* Native pthread lifecycle for statically dispatched Win64 guest functions.
 * Suspended creation is a real start latch. Asynchronous suspension of running
 * threads is deliberately unsupported; no signal-based fake suspension.
 */
#define _GNU_SOURCE
#include "prey_playtest.h"
#include "prey_edition.h"
#include "win64_threads.h"
#include "win64_kernel.h"
#include "win64_sync.h"
#include <dirent.h>
#include <errno.h>
#include <pthread.h>
#include <sched.h>
#include <setjmp.h>
#include <stdatomic.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>
#ifdef __ANDROID__
#include <sys/system_properties.h>
#endif

#define TLS_SLOTS 1088u
#define STILL_ACTIVE 259u
#define CURRENT_THREAD (UINT64_MAX-1)
typedef struct thread_state thread_state;
struct thread_state {
    thread_state *next;CPU cpu;CPU *live;pthread_t native;pid_t tid;
    void *token;uint64_t initial_handle,start,parameter;
    void *stack_mapping;size_t mapping_bytes,stack_bytes;uint64_t stack_low;
    uint64_t *tls_first;uint64_t tls_expansion[TLS_SLOTS-64];
    unsigned suspend_count;int published,started,attached,boundary,hidden_handle,registered,finishing;
    char guest_name[256];
    uint32_t exit_code;jmp_buf exit_boundary;
    uint64_t priority_changes;
};
typedef struct critical_state {
    uint64_t address;pthread_mutex_t mutex;atomic_uint active;unsigned recursion;_Atomic pid_t owner;
    uint32_t spin;struct critical_state *next;
} critical_state;
/* Address index of live critical sections: open addressing, mutated under
 * threads_mutex, read without it. A deleted slot keeps a tombstone. */
#define CRITICAL_SLOTS 65536u
#define CRITICAL_TOMBSTONE ((critical_state *)(uintptr_t)1)
static _Atomic(critical_state *) critical_index[CRITICAL_SLOTS];
static unsigned critical_used;
static pthread_mutex_t threads_mutex=PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t threads_changed=PTHREAD_COND_INITIALIZER;
static pthread_once_t threads_once=PTHREAD_ONCE_INIT;
static pthread_key_t current_key;
static thread_state *states;
static critical_state *criticals;
static unsigned char tls_allocated[TLS_SLOTS];
static win64_thread_hooks host;
static size_t default_stack_bytes=2*1024*1024;
/* Guest frames nest through dispatch() on this pthread, so a Windows 1 MiB
 * thread overflows bionic's default. c1-51 Thread-11 died in pthread_once
 * with "stack pointer is not in a rw map" after 512 recorded frames. */
static size_t host_stack_bytes=16u*1024u*1024u;
static int configured,process_ready;
static _Thread_local thread_state *current;
#include "win64_priority.inc"

static _Noreturn void stop_thread(const char *what,int error) {
    fprintf(stderr,"STOP Win64 thread %s error=%d\n",what,error);fflush(stderr);_Exit(73);
}
static uint64_t failure(uint32_t error,uint64_t value){win64_set_error(error);return value;}
static void close_id(uint64_t id){CPU c={0};c.rcx=id;if(!win64_kernel_call(&c,"CloseHandle")||!c.rax)stop_thread("internal handle close",0);}
static void destroy_state(void *pointer){free(pointer);}
static void remove_state(thread_state *state) {
    pthread_mutex_lock(&threads_mutex);
    thread_state **p=&states;while(*p&&*p!=state)p=&(*p)->next;if(*p)*p=state->next;
    pthread_mutex_unlock(&threads_mutex);
}
static void finish_state(thread_state *state) {
    win64_sync_thread_exit();
    pthread_mutex_lock(&threads_mutex);
    if(state->finishing)stop_thread("recursive exit during thread detach",50);
    state->finishing=1;
    pthread_mutex_unlock(&threads_mutex);
    if(state->attached){host.detach(&state->cpu);state->attached=0;}
    remove_state(state);
    if(state->registered)win64_region_remove((uintptr_t)state->tls_expansion);
    if(state->stack_mapping){win64_region_remove(state->stack_low);munmap(state->stack_mapping,state->mapping_bytes);}
    uint32_t code=state->exit_code;void *token=state->token;uint64_t hidden=state->hidden_handle?state->initial_handle:0;
    current=NULL;pthread_setspecific(current_key,NULL);
    if(hidden)close_id(hidden);
    /* This may free state; it is the final access in the native thread. */
    win64_kernel_thread_complete(token,code);
}
static void key_cleanup(void *pointer){if(pointer)finish_state(pointer);}
static void initialize(void){if(pthread_key_create(&current_key,key_cleanup))stop_thread("pthread key",0);}
void win64_threads_configure(const win64_thread_hooks *hooks,size_t stack) {
    pthread_once(&threads_once,initialize);pthread_mutex_lock(&threads_mutex);
    if(configured){pthread_mutex_unlock(&threads_mutex);stop_thread("configured twice",0);}
    host=*hooks;if(!host.teb_current||!host.attach||!host.detach||!host.call){pthread_mutex_unlock(&threads_mutex);stop_thread("incomplete host hooks",0);}
    default_stack_bytes=stack?stack:default_stack_bytes;configured=1;pthread_mutex_unlock(&threads_mutex);
}
void win64_threads_process_ready(void){pthread_mutex_lock(&threads_mutex);process_ready=1;pthread_cond_broadcast(&threads_changed);pthread_mutex_unlock(&threads_mutex);}
/* The load stall keeps a few guest threads runnable for minutes. simpleperf
 * cannot open perf events on this device, so sample the live guest RIP from
 * the thread registry. Each tid+rip pair is logged at most three times. */
static int task_running(pid_t tid, char *state, char *comm, size_t comm_bytes) {
    char path[64], buf[320];
    snprintf(path, sizeof path, "/proc/self/task/%d/stat", (int)tid);
    FILE *file = fopen(path, "r");
    if (!file) return 0;
    size_t n = fread(buf, 1, sizeof buf - 1, file);
    fclose(file);
    if (!n) return 0;
    buf[n] = 0;
    char *paren = strrchr(buf, ')');
    if (!paren || paren[1] != ' ' || !paren[2]) return 0;
    *state = paren[2];
    snprintf(path, sizeof path, "/proc/self/task/%d/comm", (int)tid);
    file = fopen(path, "r");
    if (!file) { comm[0] = 0; return 1; }
    if (!fgets(comm, (int)comm_bytes, file)) comm[0] = 0;
    fclose(file);
    size_t len = strlen(comm);
    if (len && comm[len - 1] == '\n') comm[len - 1] = 0;
    return 1;
}
static void *spin_sampler(void *unused) {
    typedef struct { pid_t tid; uint64_t rip; int count; } pair;
    pair pairs[96];
    uint64_t previous[128];
    pid_t previous_tid[128];
    (void)unused;
    memset(pairs, 0, sizeof pairs);
    memset(previous, 0, sizeof previous);
    memset(previous_tid, 0, sizeof previous_tid);
    for (int tick = 0; tick < 150; ++tick) {
        sleep(2);
        typedef struct { pid_t tid; uint64_t rip; char name[64]; } snap_item;
        snap_item snap[96];
        int count = 0;
        pthread_mutex_lock(&threads_mutex);
        for (thread_state *state = states; state && count < 96; state = state->next) {
            if (!state->published || state->finishing || !state->live || !state->tid) continue;
            snap[count].tid = state->tid;
            memcpy(&snap[count].rip, &state->live->rip, sizeof snap[count].rip);
            snprintf(snap[count].name, sizeof snap[count].name, "%s", state->guest_name[0] ? state->guest_name : "?");
            ++count;
        }
        pthread_mutex_unlock(&threads_mutex);
        if (tick < 20) continue;
        for (int i = 0; i < count; ++i) {
            char state_ch = 0, comm[32];
            if (!task_running(snap[i].tid, &state_ch, comm, sizeof comm) || state_ch != 'R') {
                for (int s = 0; s < 128; ++s) if (previous_tid[s] == snap[i].tid) { previous_tid[s] = 0; previous[s] = 0; }
                continue;
            }
            int slot = -1, free_slot = -1;
            for (int s = 0; s < 128; ++s) {
                if (previous_tid[s] == snap[i].tid) { slot = s; break; }
                if (!previous_tid[s] && free_slot < 0) free_slot = s;
            }
            if (slot < 0) slot = free_slot < 0 ? 0 : free_slot;
            int sustained = previous_tid[slot] == snap[i].tid && previous[slot] == snap[i].rip && snap[i].rip;
            previous_tid[slot] = snap[i].tid;
            previous[slot] = snap[i].rip;
            if (!sustained) continue;
            int seen = 0, pair_slot = -1, pair_free = -1;
            for (int p = 0; p < 96; ++p) {
                if (pairs[p].tid == snap[i].tid && pairs[p].rip == snap[i].rip) { seen = pairs[p].count; pair_slot = p; break; }
                if (!pairs[p].tid && pair_free < 0) pair_free = p;
            }
            if (seen >= 3) continue;
            if (pair_slot < 0) {
                pair_slot = pair_free < 0 ? 0 : pair_free;
                pairs[pair_slot].tid = snap[i].tid;
                pairs[pair_slot].rip = snap[i].rip;
                pairs[pair_slot].count = 0;
            }
            ++pairs[pair_slot].count;
            fprintf(stderr, "PREY_SPIN tid=%d comm=%s name=%s rip=0x%" PRIx64 " state=R\n",
                    (int)snap[i].tid, comm, snap[i].name, snap[i].rip);
        }
    }
    return NULL;
}
/* PREY_STALL (2026-11-21): two 5-minute soaks froze (presents stopped, main spinning, no STOP) and
 * the process was gone before a capture from outside.  When no frame was presented for 4 s, and
 * again at 8 s and 16 s, dump every guest thread's stack (return addresses), the blocked kernel waits and
 * every native thread's state/wchan.  Locks are only tried: a stall inside one is itself the
 * answer. Known Android background pauses are excluded. Basic thread/return-PC,
 * waiter and task evidence stays enabled; the bounded register/grid investigation is
 * on by default and PREY_STALL_DETAIL=0 (or debug.prey.stall_detail=0) disables it. */
extern int64_t prey_last_present_ns;
extern int64_t prey_android_resumed_at_ns;
static int stall_detail;
/* Use the foreground epoch as a lower bound, even if HOME/resume happened
 * entirely between watchdog ticks. This never requires another present. */
static int64_t stall_idle_ns(int64_t now, int64_t last, int64_t resumed) {
    if (!last || !resumed) return -1;
    if (last < resumed) last = resumed;
    return now >= last ? now - last : 0;
}
void win64_kernel_dump_waiters(const char *tag);
static void stall_dump_tasks(const char *tag) {
    DIR *dir = opendir("/proc/self/task");
    if (!dir) return;
    struct dirent *entry;
    char line[2048];
    int len = snprintf(line, sizeof line, "PREY_STALL %s tasks=", tag);
    while ((entry = readdir(dir)) && len < (int)sizeof line - 96) {
        if (entry->d_name[0] < '0' || entry->d_name[0] > '9') continue;
        char path[96], comm[32] = "?", wchan[48] = "?", state = '?';
        snprintf(path, sizeof path, "/proc/self/task/%s/comm", entry->d_name);
        FILE *f = fopen(path, "r");
        if (f) { if (fgets(comm, sizeof comm, f)) comm[strcspn(comm, "\n")] = 0; fclose(f); }
        snprintf(path, sizeof path, "/proc/self/task/%s/wchan", entry->d_name);
        if ((f = fopen(path, "r"))) { if (!fgets(wchan, sizeof wchan, f)) wchan[0] = 0; fclose(f); }
        char ignored[32];
        int tid = atoi(entry->d_name);
        if (task_running((pid_t)tid, &state, ignored, sizeof ignored)) {}
        len += snprintf(line + len, sizeof line - (size_t)len, "%d:%s:%c:%s,", tid, comm, state, wchan);
    }
    closedir(dir);
    fprintf(stderr, "%s\n", line);
}
static void *stall_watch(void *unused) {
    (void)unused;
    int64_t series = 0, foreground = 0, started = 0;
    int dumps = 0;
    for (;;) {
        sleep(1);
        const int64_t last = __atomic_load_n(&prey_last_present_ns, __ATOMIC_RELAXED);
        const int64_t resumed = __atomic_load_n(&prey_android_resumed_at_ns, __ATOMIC_ACQUIRE);
        struct timespec ts;
        clock_gettime(CLOCK_MONOTONIC, &ts);
        const int64_t now = (int64_t)ts.tv_sec * 1000000000LL + ts.tv_nsec;
        if (!started) started = now;
        /* No frame yet: from this thread's start (first frames came within 9 s of it), at 30, 60 and 120 s. */
        const int64_t idle = stall_idle_ns(now, last ? last : started, resumed);
        const int64_t limit = last ? 4000000000LL : 30000000000LL;
        if (last != series || resumed != foreground || idle < 0) {
            series = last; foreground = resumed; dumps = 0;
        }
        if (idle < 0) continue;
        if (dumps >= 3 || idle < (limit << dumps)) continue;
        ++dumps;
        char tag[16];
        snprintf(tag, sizeof tag, "stall%d", dumps);
        fprintf(stderr, "PREY_STALL %s idle_ms=%lld%s\n", tag, (long long)(idle / 1000000), last ? "" : " no_frame_yet=1");
        win64_threads_dump_guest(tag);
        win64_kernel_dump_waiters(tag);
        stall_dump_tasks(tag);
        fflush(stderr);
        prey_pt_flush_stall(); /* asynchronous; never waits on the writer */
    }
    return NULL;
}
void win64_threads_watch_spins(void) {
    static int started;
    if (started) return;
    started = 1;
    /* Detail is on by default (freezes in the field need the register/grid evidence);
     * PREY_STALL_DETAIL=0 or debug.prey.stall_detail=0 turns it off. */
    const char *detail = getenv("PREY_STALL_DETAIL");
    stall_detail = !(detail && !strcmp(detail, "0"));
#ifdef __ANDROID__
    char value[PROP_VALUE_MAX];
    if (__system_property_get("debug.prey.stall_detail", value) > 0) stall_detail = strcmp(value, "0") != 0;
#endif
    pthread_t thread;
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    pthread_attr_setstacksize(&attr, 256u * 1024u);
    int created = pthread_create(&thread, &attr, spin_sampler, NULL);
    if (created) fprintf(stderr, "PREY_SPIN start_failed=%d\n", created);
    prey_pt_start();
    created = pthread_create(&thread, &attr, stall_watch, NULL);
    if (created) fprintf(stderr, "PREY_STALL start_failed=%d\n", created);
    pthread_attr_destroy(&attr);
}
/* Snapshot CPU and bounds while the registry pins their owner. All safe
 * stack reads, grid walks and output happen after releasing threads_mutex.
 * A detached/unmapped stack simply makes process_vm_readv fail. */
#include "prey_stall_grid.inc"
void win64_threads_dump_guest(const char *tag) {
    typedef struct { CPU cpu; pid_t tid; uint64_t low, bytes; char name[256]; } snapshot;
    enum { SNAPSHOTS = 256 };
    snapshot *snap = malloc(SNAPSHOTS * sizeof *snap);
    if (!snap) { fprintf(stderr,"PREY_THREAD %s snapshot=oom\n",tag); return; }
    int stall = !strncmp(tag,"stall",5), count = 0, truncated = 0;
    if (stall) {
        if (pthread_mutex_trylock(&threads_mutex)) {
            free(snap); fprintf(stderr,"PREY_STALL %s threads_mutex=busy\n",tag); return;
        }
    } else pthread_mutex_lock(&threads_mutex);
    for (thread_state *state = states; state; state = state->next) {
        if (!state->published || state->finishing || !state->live || !state->tid) continue;
        if (count == SNAPSHOTS) { truncated = 1; break; }
        snapshot *item = &snap[count++];
        memcpy(&item->cpu, state->live, sizeof item->cpu);
        item->tid = state->tid; item->low = state->stack_low; item->bytes = state->stack_bytes;
        memcpy(item->name, state->guest_name, sizeof item->name);
    }
    pthread_mutex_unlock(&threads_mutex);
    if (truncated) fprintf(stderr,"PREY_THREAD %s snapshot_limit=%d\n",tag,SNAPSHOTS);
    for (int i = 0; i < count; ++i) {
        snapshot *item = &snap[i];
        uint64_t rip = item->cpu.rip, rsp = item->cpu.rsp;
        char line[1400];
        int len = snprintf(line, sizeof line, "PREY_THREAD %s tid=%d name=%s rip=0x%" PRIx64 " rsp=0x%" PRIx64 " ret=",
                           tag, (int)item->tid, item->name[0] ? item->name : "?", rip, rsp);
        unsigned char stack[4096];
        if (item->low && item->bytes && rsp >= item->low && rsp - item->low < item->bytes) {
            uint64_t remaining = item->bytes - (rsp - item->low);
            size_t bytes = remaining < sizeof stack ? (size_t)remaining : sizeof stack;
            if (stall_grid_read(rsp, stack, bytes)) {
                int found = 0;
                for (size_t off = 0; off + 8 <= bytes && found < 16 && len < (int)sizeof line - 24; off += 8) {
                    uint64_t v; memcpy(&v, stack + off, sizeof v);
                    if (v >= UINT64_C(0x180001000) && v < UINT64_C(0x181C72150)) {
                        len += snprintf(line + len, sizeof line - (size_t)len, "%" PRIx64 ",", v);
                        ++found;
                    }
                }
            } else len += snprintf(line + len, sizeof line - (size_t)len, "stack-unreadable");
        } else len += snprintf(line + len, sizeof line - (size_t)len, "stack-unknown");
        fprintf(stderr, "%s\n", line);
        if (stall && stall_detail) stall_grid_dump(tag,(int)item->tid,&item->cpu);
    }
    free(snap);
}
static void prepare_tls(thread_state *state) {
    state->tls_first=(uint64_t *)((unsigned char *)host.teb_current()+0x1480);
    for(unsigned i=0;i<64;++i)frostpunk_teb_write(0x1480+i*8,0,8);
    frostpunk_teb_write(0x1780,(uintptr_t)state->tls_expansion,8);
    win64_region_add((uintptr_t)state->tls_expansion,sizeof(state->tls_expansion),1);state->registered=1;
    pthread_mutex_lock(&threads_mutex);state->next=states;states=state;pthread_mutex_unlock(&threads_mutex);
}
static thread_state *get_current(void) {
    pthread_once(&threads_once,initialize);if(current)return current;
    if(!configured){win64_set_error(50);return NULL;}
    thread_state *state=calloc(1,sizeof(*state));if(!state){win64_set_error(8);return NULL;}
    state->tid=(pid_t)syscall(SYS_gettid);state->native=pthread_self();state->started=state->published=1;state->hidden_handle=1;
    state->initial_handle=win64_kernel_thread_create(state,destroy_state,0,&state->token);
    if(!state->initial_handle){free(state);return NULL;}
    current=state;pthread_setspecific(current_key,state);state->live=&state->cpu;prepare_tls(state);return state;
}
static size_t thread_label(const char *name,char native[16]) {
    size_t bytes=strlen(name),at=0,prefix=0;
    /* shortcut: retain at most255 UTF8 bytes; extend if a real longer name arrives. */
    if(bytes>255)stop_thread("thread name exceeds registry capacity",50);
    while(at<bytes){size_t begin=at;uint32_t cp;unsigned more;unsigned char first=(unsigned char)name[at++];
        if(first<0x80){cp=first;more=0;}
        else if(first>=0xc2&&first<=0xdf){cp=first&31u;more=1;}
        else if(first>=0xe0&&first<=0xef){cp=first&15u;more=2;}
        else if(first>=0xf0&&first<=0xf4){cp=first&7u;more=3;}
        else stop_thread("invalid UTF8 thread name",1113);
        if(more>bytes-at)stop_thread("truncated UTF8 thread name",1113);
        for(unsigned i=0;i<more;++i){unsigned char c=(unsigned char)name[at++];if((c&0xc0)!=0x80)stop_thread("invalid UTF8 thread name continuation",1113);cp=(cp<<6)|(c&63u);}
        if((more==1&&cp<0x80)||(more==2&&cp<0x800)||(more==3&&cp<0x10000)||cp>0x10ffff||(cp>=0xd800&&cp<=0xdfff))stop_thread("non-scalar UTF8 thread name",1113);
        if(begin==prefix&&at<=15)prefix=at;
    }
    memcpy(native,name,prefix);native[prefix]=0;return bytes;
}
int win64_threads_raise_exception(CPU *cpu) {
    if((uint32_t)cpu->rcx!=UINT32_C(0x406d1388))return 0;
    uint64_t caller;memcpy(&caller,win64_pointer(cpu->rsp,8,0),8);uint32_t count=(uint32_t)cpu->r8;
    /* MSVC SetThreadName uses this code with 3, 4, or 6 pointer arguments.
     * The lifted caller continues after the call, so the exception returns. */
    if((uint32_t)cpu->rdx||(count!=3&&count!=4&&count!=6)){
        fprintf(stderr,"THREAD_NAME_REJECT caller=0x%llx flags=0x%x count=%u\n",(unsigned long long)caller,(unsigned)cpu->rdx,count);
        stop_thread("unsupported MSVC thread-name exception flags/count",50);
    }
    const unsigned char *record=win64_pointer(cpu->r9,(size_t)count*8,0);uint32_t type,tid,flags;uint64_t name;
    memcpy(&type,record,4);memcpy(&name,record+8,8);memcpy(&tid,record+16,4);memcpy(&flags,record+20,4);
    if(type!=0x1000||flags||!name)stop_thread("invalid MSVC thread-name record",87);
    const char *text=win64_string_a(name);char native[16];size_t bytes=thread_label(text,native);uint32_t saved_error=win64_get_error();int saved_errno=errno;
    static int logged;if(logged<16){fprintf(stderr,"THREAD_NAME caller=0x%llx tid=%u name=%.64s\n",(unsigned long long)caller,tid,text);++logged;}
    thread_state *self=tid==UINT32_MAX?get_current():NULL;if(tid==UINT32_MAX&&!self)stop_thread("thread-name current context unavailable",50);
    pthread_mutex_lock(&threads_mutex);thread_state *target=self;
    if(!target)for(thread_state *state=states;state;state=state->next)if((uint32_t)state->tid==tid){target=state;break;}
    /* No debugger is attached. Windows swallows 0x406D1388 and the guest
     * continues, including when the tid already exited or was never ours. */
    if(!target||!target->published||target->finishing){
        pthread_mutex_unlock(&threads_mutex);
        fprintf(stderr,"THREAD_NAME_MISS caller=0x%llx tid=%u name=%.64s\n",(unsigned long long)caller,tid,text);
        win64_set_error(saved_error);
        return 1;
    }
    int status=pthread_setname_np(target->native,native);
    if(!status){
        memcpy(target->guest_name,text,bytes+1);
        if(!strcmp(text,"Main"))prey_pt_role(0,target->native);
        else if(!strcmp(text,"RenderThread"))prey_pt_role(1,target->native);
    }
    pid_t named_tid=target->tid;
    pthread_mutex_unlock(&threads_mutex);errno=saved_errno;
    if(!status){void prey_sched_named(pid_t tid,const char *name);prey_sched_named(named_tid,text);}
    if(status)stop_thread("native pthread thread-name operation failed",status);
    win64_set_error(saved_error);return 1;
}
void win64_threads_adopt_current(CPU *cpu) {
    thread_state *state=get_current();if(!state)stop_thread("adopt main thread context",0);
    state->cpu=*cpu;state->live=cpu;state->attached=1;
}
void prey_sched_thread_start(void);          /* prey_sched.c: guest threads stay off the prime core */
int prey_sched_guest_affinity(pid_t tid,uint64_t mask);
static void *native_start(void *argument) {
    thread_state *state=argument;current=state;state->live=&state->cpu;pthread_setspecific(current_key,state);
    state->tid=(pid_t)syscall(SYS_gettid);prepare_tls(state);
    prey_sched_thread_start();
    pthread_mutex_lock(&threads_mutex);state->published=1;pthread_cond_broadcast(&threads_changed);
    while(!process_ready||state->suspend_count)pthread_cond_wait(&threads_changed,&threads_mutex);
    state->started=1;pthread_mutex_unlock(&threads_mutex);
    /* The exit boundary also covers DLL/TLS callbacks. A guest ExitThread has
     * one cleanup path rather than falling through generated C call frames. */
    state->boundary=1;
    if(!setjmp(state->exit_boundary)) {
        state->attached=1;
        if(!host.attach(&state->cpu,state->stack_low,state->stack_bytes))stop_thread("host attach",0);
        state->exit_code=(uint32_t)host.call(&state->cpu,state->start,state->parameter);
    }
    state->boundary=0;finish_state(state);return NULL;
}
static uint64_t create_thread(CPU *c,int crt) {
    if(!configured)return failure(50,0);
    uint64_t security=c->rcx;int inherit=0;
    if(security){const unsigned char *p=win64_pointer(security,24,0);uint32_t n,flag;uint64_t descriptor;
        memcpy(&n,p,4);memcpy(&descriptor,p+8,8);memcpy(&flag,p+16,4);
        if(n!=24)return failure(87,0);if(descriptor)return failure(50,0);inherit=flag!=0;}
    uint32_t flags=(uint32_t)win64_argument(c,4);if(flags&~0x10004u)return failure(87,0);
    uint64_t wanted=crt?(uint32_t)c->rdx:c->rdx;
    if(wanted>64*1024*1024)return failure(8,0);
    size_t reserve=(flags&0x10000)?(wanted?wanted:default_stack_bytes):default_stack_bytes;
    if(reserve<wanted)reserve=(size_t)wanted;
    if(reserve<65536)reserve=65536;
    reserve=(reserve+65535)&~(size_t)65535;
    thread_state *state=calloc(1,sizeof(*state));if(!state)return failure(8,0);
    size_t page=(size_t)sysconf(_SC_PAGESIZE);state->mapping_bytes=reserve+page*2;state->stack_bytes=reserve;
    state->stack_mapping=mmap(NULL,state->mapping_bytes,PROT_NONE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
    if(state->stack_mapping==MAP_FAILED){free(state);return failure(8,0);}
    state->stack_low=(uintptr_t)state->stack_mapping+page;
    if(mprotect((void *)(uintptr_t)state->stack_low,reserve,PROT_READ|PROT_WRITE)){munmap(state->stack_mapping,state->mapping_bytes);free(state);return failure(8,0);}
    win64_region_add(state->stack_low,reserve,1);
    state->start=c->r8;state->parameter=c->r9;state->suspend_count=(flags&4)?1:0;
    win64_threads_note_bank_thread(state->start,state->parameter);
    state->initial_handle=win64_kernel_thread_create(state,destroy_state,inherit,&state->token);
    if(!state->initial_handle){win64_region_remove(state->stack_low);munmap(state->stack_mapping,state->mapping_bytes);free(state);return 0;}
    pthread_attr_t attr;pthread_attr_init(&attr);pthread_attr_setdetachstate(&attr,PTHREAD_CREATE_DETACHED);
    int sized=pthread_attr_setstacksize(&attr,host_stack_bytes);
    int result=sized?sized:pthread_create(&state->native,&attr,native_start,state);pthread_attr_destroy(&attr);
    if(result){close_id(state->initial_handle);win64_region_remove(state->stack_low);munmap(state->stack_mapping,state->mapping_bytes);win64_kernel_thread_complete(state->token,(uint32_t)result);return failure(8,0);}
    pthread_mutex_lock(&threads_mutex);while(!state->published)pthread_cond_wait(&threads_changed,&threads_mutex);
    uint32_t tid=(uint32_t)state->tid;uint64_t id=state->initial_handle;pthread_mutex_unlock(&threads_mutex);
    uint64_t output=win64_argument(c,5);if(output)memcpy(win64_pointer(output,4,1),&tid,4);
#ifdef FP_WINDOW_TRACE
    fprintf(stderr,"THREAD_CREATE start=0x%llx parameter=0x%llx tid=%u suspended=%u\n",(unsigned long long)state->start,(unsigned long long)state->parameter,tid,(flags&4)!=0);
#endif
    return id;
}
static thread_state *acquire_thread(uint64_t id,uint32_t access,void **token) {
    if(id==CURRENT_THREAD){thread_state *state=get_current();if(!state)return NULL;*token=state->token;
        uint64_t temporary=win64_kernel_thread_duplicate(state->token,0x1fffff,0);
        if(!temporary)return NULL;thread_state *result=win64_kernel_thread_acquire(temporary,access,token);close_id(temporary);return result;}
    return win64_kernel_thread_acquire(id,access,token);
}
static _Noreturn void exit_current(uint32_t code) {
    win64_sync_thread_exit();
    thread_state *state=get_current();if(!state)stop_thread("ExitThread without context",0);
    state->exit_code=code;if(state->boundary)longjmp(state->exit_boundary,1);
    finish_state(state);pthread_exit(NULL);
}
static size_t critical_hash(uint64_t address) {
    return (size_t)(((address>>3)*UINT64_C(0x9E3779B97F4A7C15))>>48)&(CRITICAL_SLOTS-1);
}
static critical_state *critical_lookup(uint64_t address) {
    for(size_t i=critical_hash(address),probe=0;probe<CRITICAL_SLOTS;++probe,i=(i+1)&(CRITICAL_SLOTS-1)) {
        critical_state *cs=atomic_load_explicit(&critical_index[i],memory_order_acquire);
        if(!cs)return NULL;
        if(cs!=CRITICAL_TOMBSTONE&&cs->address==address)return cs;
    }
    return NULL;
}
/* Caller holds threads_mutex. */
static void critical_index_insert(critical_state *cs) {
    if(++critical_used>CRITICAL_SLOTS*3/4)stop_thread("critical section index full",8);
    for(size_t i=critical_hash(cs->address);;i=(i+1)&(CRITICAL_SLOTS-1)) {
        critical_state *seen=atomic_load_explicit(&critical_index[i],memory_order_relaxed);
        if(!seen||seen==CRITICAL_TOMBSTONE){atomic_store_explicit(&critical_index[i],cs,memory_order_release);return;}
    }
}
static void critical_index_remove(critical_state *cs) {
    for(size_t i=critical_hash(cs->address),probe=0;probe<CRITICAL_SLOTS;++probe,i=(i+1)&(CRITICAL_SLOTS-1))
        if(atomic_load_explicit(&critical_index[i],memory_order_relaxed)==cs){atomic_store_explicit(&critical_index[i],CRITICAL_TOMBSTONE,memory_order_release);return;}
}
/* LockCount/RecursionCount/OwningThread mirror the host lock for guest
 * readers; each field is one aligned store. */
static void critical_fields(critical_state *cs) {
    unsigned char *p=(unsigned char *)(uintptr_t)cs->address;
    int32_t lock=(int32_t)atomic_load_explicit(&cs->active,memory_order_relaxed)-1;
    uint64_t owner=(uint32_t)atomic_load_explicit(&cs->owner,memory_order_relaxed);
    __atomic_store_n((int32_t *)(p+8),lock,__ATOMIC_RELAXED);
    __atomic_store_n((uint32_t *)(p+12),cs->recursion,__ATOMIC_RELAXED);
    __atomic_store_n((uint64_t *)(p+16),owner,__ATOMIC_RELAXED);
}
static int critical_initialize(uint64_t address,uint32_t spin) {
    void *guest=win64_pointer(address,40,1);pthread_mutex_lock(&threads_mutex);
    if(critical_lookup(address)){pthread_mutex_unlock(&threads_mutex);win64_set_error(87);return 0;}
    critical_state *cs=calloc(1,sizeof(*cs));if(!cs){pthread_mutex_unlock(&threads_mutex);win64_set_error(8);return 0;}
    pthread_mutexattr_t attr;pthread_mutexattr_init(&attr);pthread_mutexattr_settype(&attr,PTHREAD_MUTEX_RECURSIVE);
    int status=pthread_mutex_init(&cs->mutex,&attr);pthread_mutexattr_destroy(&attr);
    if(status){free(cs);pthread_mutex_unlock(&threads_mutex);win64_set_error(8);return 0;}
    cs->address=address;cs->spin=spin;cs->next=criticals;criticals=cs;critical_index_insert(cs);
    memset(guest,0,40);uint64_t count=spin;memcpy((unsigned char *)guest+32,&count,8);critical_fields(cs);
    pthread_mutex_unlock(&threads_mutex);return 1;
}
static int critical_enter(uint64_t address,int try_only) {
    critical_state *cs=critical_lookup(address);
    if(!cs)stop_thread("uninitialized critical section",0);
    atomic_fetch_add_explicit(&cs->active,1,memory_order_relaxed);
    int result=try_only?pthread_mutex_trylock(&cs->mutex):pthread_mutex_lock(&cs->mutex);
    if(result){atomic_fetch_sub_explicit(&cs->active,1,memory_order_relaxed);if(try_only&&result==EBUSY)return 0;stop_thread("critical mutex lock",result);}
    atomic_store_explicit(&cs->owner,gettid(),memory_order_relaxed);++cs->recursion;critical_fields(cs);return 1;
}
static void critical_leave(uint64_t address) {
    critical_state *cs=critical_lookup(address);
    if(!cs||!cs->recursion||atomic_load_explicit(&cs->owner,memory_order_relaxed)!=gettid())stop_thread("critical section not owned",0);
    --cs->recursion;atomic_fetch_sub_explicit(&cs->active,1,memory_order_relaxed);
    if(!cs->recursion)atomic_store_explicit(&cs->owner,0,memory_order_relaxed);
    critical_fields(cs);
    int status=pthread_mutex_unlock(&cs->mutex);if(status)stop_thread("critical mutex unlock",status);
}
/* EnterCriticalSection that gives up (prey_meshlist.c): how often this thread holds it now, 0 = not free in time. */
uint32_t win64_critical_try_for(uint64_t address,uint32_t microseconds) {
    critical_state *cs=critical_lookup(address);
    if(!cs)stop_thread("uninitialized critical section",0);
    atomic_fetch_add_explicit(&cs->active,1,memory_order_relaxed);
    int result=pthread_mutex_trylock(&cs->mutex);
    if(result==EBUSY&&microseconds) {
        struct timespec until;clock_gettime(CLOCK_MONOTONIC,&until);
        uint64_t ns=(uint64_t)until.tv_nsec+(uint64_t)microseconds*1000;
        until.tv_sec+=(time_t)(ns/1000000000);until.tv_nsec=(long)(ns%1000000000);
        result=pthread_mutex_clocklock(&cs->mutex,CLOCK_MONOTONIC,&until);
    }
    if(result){atomic_fetch_sub_explicit(&cs->active,1,memory_order_relaxed);if(result==EBUSY||result==ETIMEDOUT)return 0;stop_thread("critical mutex lock",result);}
    atomic_store_explicit(&cs->owner,gettid(),memory_order_relaxed);++cs->recursion;critical_fields(cs);return cs->recursion;
}
void win64_critical_unlock(uint64_t address) {critical_leave(address);}
int win64_critical_release_depth(uint64_t address) {
    int depth=0;
    for(;;) {
        critical_state *cs=critical_lookup(address);
        if(!cs||!cs->recursion)return depth;
        if(atomic_load_explicit(&cs->owner,memory_order_relaxed)!=gettid())return depth;
        critical_leave(address);
        if(++depth>64)stop_thread("critical release depth",depth);
    }
}
void win64_critical_restore_depth(uint64_t address, int depth) {
    if(depth<0||depth>64)stop_thread("critical restore depth",depth);
    for(int i=0;i<depth;++i)critical_enter(address,0);
}
static atomic_ullong bank_thread_parameter;
void win64_threads_note_bank_thread(uint64_t start, uint64_t parameter) {
    if(start==prey_edition()->addresses.bank_thread)
        atomic_store_explicit(&bank_thread_parameter,parameter,memory_order_release);
}
uint64_t win64_threads_bank_parameter(void) {
    return atomic_load_explicit(&bank_thread_parameter,memory_order_acquire);
}
static int fast_enter_critical(CPU *c){c->rax=(uint64_t)critical_enter(c->rcx,0);return 1;}
static int fast_try_enter_critical(CPU *c){c->rax=(uint64_t)critical_enter(c->rcx,1);return 1;}
static int fast_leave_critical(CPU *c){critical_leave(c->rcx);return 1;}
/* TlsGetValue/TlsSetValue without the process-wide threads_mutex: the slot belongs to the calling
 * thread (Windows takes no lock either).  TlsAlloc/TlsFree still clear every thread's slot under
 * the mutex; a relaxed 64-bit access sees the old or the new value.  The job system's AddJob reads a
 * TLS value per job (0x180DD5690); the chain step behind the import cache took the mutex and its
 * name compares each time (in-world profile 2026-11-21: strcmp/strcasecmp/mutex ~4% of main).
 * Anything unusual (no thread state yet, an index past 63 that is not allocated, out of range)
 * runs the chain step itself. */
static int fast_tls_get(CPU *c) {
    thread_state *state=current;uint32_t index=(uint32_t)c->rcx;
    if(!state||index>=TLS_SLOTS||(index>=64&&!__atomic_load_n(&tls_allocated[index],__ATOMIC_RELAXED)))
        return win64_threads_call(c,"TlsGetValue");
    uint64_t *slot=index<64?state->tls_first+index:state->tls_expansion+index-64;
    c->rax=__atomic_load_n(slot,__ATOMIC_RELAXED);win64_set_error(0);return 1;
}
static int fast_tls_set(CPU *c) {
    thread_state *state=current;uint32_t index=(uint32_t)c->rcx;
    if(!state||index>=TLS_SLOTS||(index>=64&&!__atomic_load_n(&tls_allocated[index],__ATOMIC_RELAXED)))
        return win64_threads_call(c,"TlsSetValue");
    uint64_t *slot=index<64?state->tls_first+index:state->tls_expansion+index-64;
    __atomic_store_n(slot,c->rdx,__ATOMIC_RELAXED);c->rax=1;return 1;
}
void *win64_threads_fast_import(const char *name) {
    if(!strcmp(name,"TlsGetValue"))return (void *)fast_tls_get;
    if(!strcmp(name,"TlsSetValue"))return (void *)fast_tls_set;
    if(!strcmp(name,"EnterCriticalSection"))return (void *)fast_enter_critical;
    if(!strcmp(name,"TryEnterCriticalSection"))return (void *)fast_try_enter_critical;
    if(!strcmp(name,"LeaveCriticalSection"))return (void *)fast_leave_critical;
    return NULL;
}
/* Android profile shortcut: this exact legacy startup request pins the
 * current thread immediately before QueryPerformanceCounter -> srand. Our
 * CLOCK_MONOTONIC counter is migration-safe; keep the inherited OS mask so
 * subsequently created guest and native workers can use the allowed CPUs.
 * All other handles, masks and callsites retain the generic affinity API. */
static int preserve_qpc_seed_affinity(CPU *c,const thread_state *state,pid_t tid) {
    if(c->rcx!=CURRENT_THREAD||c->rdx!=1||state!=current||state->tid!=tid||tid!=(pid_t)syscall(SYS_gettid))return 0;
    uint64_t caller;memcpy(&caller,win64_pointer(c->rsp,8,0),8);
    if(caller!=UINT64_C(0x140e1bd60))return 0;
    static const unsigned char original[20]={0xff,0x15,0x16,0xb7,0xea,0x00,0x48,0x8b,0xc8,0xba,0x01,0x00,0x00,0x00,0xff,0x15,0xa8,0xb6,0xea,0x00};
    if(memcmp(win64_pointer(GVA(0x140e1bd4c),sizeof(original),0),original,sizeof(original)))stop_thread("QPC seed affinity source bytes differ",50);
    return 1;
}
static int apply_thread_affinity(CPU *c,const thread_state *state,pid_t tid,uint64_t *old) {
    cpu_set_t before,after;CPU_ZERO(&before);CPU_ZERO(&after);
    uint64_t mask=c->rdx;*old=0;int status=mask?sched_getaffinity(tid,sizeof(before),&before):-1;
    if(!status){
        for(unsigned i=0;i<64;++i){if(CPU_ISSET(i,&before))*old|=UINT64_C(1)<<i;if(mask&(UINT64_C(1)<<i))CPU_SET(i,&after);}
        /* The port's placement (prey_sched.c) owns the masks while it is active: CryEngine's
         * desktop masks would put job workers on A520 cores or main off the prime core. */
        if(!preserve_qpc_seed_affinity(c,state,tid)&&!prey_sched_guest_affinity(tid,mask))
            status=sched_setaffinity(tid,sizeof(after),&after);
    }
    return status;
}

int win64_threads_call(CPU *c,const char *name) {
    if(!strcmp(name,"CreateThread")||!strcmp(name,"_beginthreadex")){c->rax=create_thread(c,!strcmp(name,"_beginthreadex"));return 1;}
    if(!strcmp(name,"ExitThread")||!strcmp(name,"_endthreadex"))exit_current((uint32_t)c->rcx);
    if(!strcmp(name,"ResumeThread")||!strcmp(name,"SuspendThread")) {
        void *token;thread_state *state=acquire_thread(c->rcx,2,&token);if(!state){c->rax=UINT32_MAX;return 1;}
        pthread_mutex_lock(&threads_mutex);unsigned previous=state->suspend_count;int error=0;
        if(state->finishing)error=6;
        else if(!strcmp(name,"SuspendThread")){if(state->started||previous>=127)error=50;else ++state->suspend_count;}
        else if(state->suspend_count)--state->suspend_count;
        pthread_cond_broadcast(&threads_changed);pthread_mutex_unlock(&threads_mutex);win64_kernel_thread_release(token);
        c->rax=error?failure((uint32_t)error,UINT32_MAX):previous;return 1;
    }
    if(!strcmp(name,"GetExitCodeThread")) {
        void *token;thread_state *state=acquire_thread(c->rcx,0x840,&token);if(!state){c->rax=0;return 1;}
        uint32_t code=win64_kernel_thread_exit_code(token);memcpy(win64_pointer(c->rdx,4,1),&code,4);
        win64_kernel_thread_release(token);c->rax=1;return 1;
    }
    /* DWORD GetThreadId(HANDLE). The caller at 0x181B480B0 stores eax and
     * treats 0 as fatal. CreateThread publishes tid before it returns. */
    if(!strcmp(name,"GetThreadId")) {
        if(!c->rcx){c->rax=failure(6,0);return 1;}
        void *token;thread_state *state=acquire_thread(c->rcx,0x40,&token);
        if(!state){c->rax=0;return 1;}
        pthread_mutex_lock(&threads_mutex);
        uint32_t tid=(uint32_t)state->tid;
        pthread_mutex_unlock(&threads_mutex);
        win64_kernel_thread_release(token);
        static int logged;
        if(logged<8){fprintf(stderr,"PREY_THREAD_ID tid=%u\n",tid);++logged;}
        win64_set_error(0);
        c->rax=tid;
        return 1;
    }
    if(!strcmp(name,"SetThreadAffinityMask")||!strcmp(name,"SetThreadPriority")) {
        void *token;thread_state *state=acquire_thread(c->rcx,0x420,&token);if(!state){c->rax=0;return 1;}
        /* finish_state takes the same lock before any cleanup or pthread exit.
         * Holding it across the OS call guarantees tid still names this native
         * thread, even if its Win64 handle survives long after completion. */
        pthread_mutex_lock(&threads_mutex);
        if(state->finishing){pthread_mutex_unlock(&threads_mutex);win64_kernel_thread_release(token);c->rax=failure(6,0);return 1;}
        pid_t tid=state->tid;
        if(!strcmp(name,"SetThreadPriority")) {
            int priority=(int32_t)c->rdx,nice_value;
            if(priority>=-2&&priority<=2)nice_value=-priority*2;else if(priority==-15)nice_value=19;else if(priority==15)nice_value=-20;
            else{pthread_mutex_unlock(&threads_mutex);win64_kernel_thread_release(token);c->rax=failure(87,0);return 1;}
            int result=priority_set_locked(state,nice_value),saved_errno=errno;
            pthread_mutex_unlock(&threads_mutex);win64_kernel_thread_release(token);c->rax=result?failure(saved_errno==EACCES||saved_errno==EPERM?5:87,0):1;return 1;
        }
        uint64_t old=0;int status=apply_thread_affinity(c,state,tid,&old);
        pthread_mutex_unlock(&threads_mutex);win64_kernel_thread_release(token);c->rax=status?failure(87,0):old;return 1;
    }
    if(!strcmp(name,"SwitchToThread")) {
        struct rusage before,after;int first=getrusage(RUSAGE_THREAD,&before),status=sched_yield(),last=getrusage(RUSAGE_THREAD,&after);
        c->rax=!first&&!status&&!last&&(after.ru_nvcsw!=before.ru_nvcsw||after.ru_nivcsw!=before.ru_nivcsw);return 1;
    }
    if(!strcmp(name,"TlsAlloc")||!strcmp(name,"TlsFree")||!strcmp(name,"TlsSetValue")||!strcmp(name,"TlsGetValue")) {
        thread_state *state=get_current();if(!state){c->rax=!strcmp(name,"TlsAlloc")?UINT32_MAX:0;return 1;}
        pthread_mutex_lock(&threads_mutex);uint32_t index=(uint32_t)c->rcx;
        if(!strcmp(name,"TlsAlloc")) {
            for(index=0;index<TLS_SLOTS&&tls_allocated[index];++index){}
            if(index==TLS_SLOTS){pthread_mutex_unlock(&threads_mutex);c->rax=failure(8,UINT32_MAX);return 1;}
            tls_allocated[index]=1;
            for(thread_state *s=states;s;s=s->next){if(index<64)s->tls_first[index]=0;else s->tls_expansion[index-64]=0;}
            pthread_mutex_unlock(&threads_mutex);c->rax=index;return 1;
        }
        if(index>=TLS_SLOTS || (index>=64&&!tls_allocated[index]) || (!strcmp(name,"TlsFree")&&!tls_allocated[index])) {
            pthread_mutex_unlock(&threads_mutex);c->rax=failure(87,0);return 1;
        }
        uint64_t *slot=index<64?state->tls_first+index:state->tls_expansion+index-64;
        if(!strcmp(name,"TlsFree")){tls_allocated[index]=0;c->rax=1;}
        else if(!strcmp(name,"TlsSetValue")){*slot=c->rdx;c->rax=1;}
        else c->rax=*slot;
        pthread_mutex_unlock(&threads_mutex);if(!strcmp(name,"TlsGetValue"))win64_set_error(0);return 1;
    }
    if(!strcmp(name,"InitializeCriticalSection")||!strcmp(name,"InitializeCriticalSectionAndSpinCount")||!strcmp(name,"InitializeCriticalSectionEx")) {
        if(!strcmp(name,"InitializeCriticalSectionEx")&&(c->r8&~0x01000000u)){c->rax=failure(87,0);return 1;}
        int ok=critical_initialize(c->rcx,!strcmp(name,"InitializeCriticalSection")?0:(uint32_t)c->rdx);
        if(!strcmp(name,"InitializeCriticalSection")&&!ok)stop_thread("InitializeCriticalSection allocation",8);c->rax=(uint64_t)ok;return 1;
    }
    if(!strcmp(name,"EnterCriticalSection")||!strcmp(name,"TryEnterCriticalSection")){c->rax=(uint64_t)critical_enter(c->rcx,!strcmp(name,"TryEnterCriticalSection"));return 1;}
    if(!strcmp(name,"LeaveCriticalSection")){critical_leave(c->rcx);return 1;}
    if(!strcmp(name,"SetCriticalSectionSpinCount")) {
        pthread_mutex_lock(&threads_mutex);critical_state *cs=critical_lookup(c->rcx);if(!cs){pthread_mutex_unlock(&threads_mutex);stop_thread("critical spin on unknown lock",0);}
        c->rax=cs->spin;cs->spin=(uint32_t)c->rdx;uint64_t value=cs->spin;memcpy((unsigned char *)win64_pointer(cs->address,40,1)+32,&value,8);pthread_mutex_unlock(&threads_mutex);return 1;
    }
    if(!strcmp(name,"DeleteCriticalSection")) {
        pthread_mutex_lock(&threads_mutex);critical_state **p=&criticals;while(*p&&(*p)->address!=c->rcx)p=&(*p)->next;
        if(!*p||(*p)->active){pthread_mutex_unlock(&threads_mutex);stop_thread("delete missing/busy critical section",0);}
        critical_state *cs=*p;int status=pthread_mutex_destroy(&cs->mutex);if(status){pthread_mutex_unlock(&threads_mutex);stop_thread("critical mutex destroy",status);}
        *p=cs->next;critical_index_remove(cs);--critical_used;memset(win64_pointer(cs->address,40,1),0,40);free(cs);pthread_mutex_unlock(&threads_mutex);return 1;
    }
    return 0;
}

/* This fixture exercises the OS lifecycle through the public Win64 entrypoints.
 * Its callback is native test code, not a claim that an original game thread
 * entry or a DLL's attachment callbacks have executed. Production hooks are
 * restored before returning; the standalone self-test has no guest workers. */
static uint64_t test_api(const char *name,uint64_t a,uint64_t b,uint64_t d,uint64_t e,uint64_t fifth,uint64_t sixth) {
    uint64_t stack[8]={0};stack[5]=fifth;stack[6]=sixth;
    CPU c={0};c.rcx=a;c.rdx=b;c.r8=d;c.r9=e;c.rsp=(uintptr_t)stack;
    win64_region_add((uintptr_t)stack,sizeof(stack),1);
    int implemented=win64_threads_call(&c,name);
    if(!implemented)implemented=win64_kernel_call(&c,name);
    win64_region_remove((uintptr_t)stack);
    if(!implemented)stop_thread("self-test missing API",0);
    return c.rax;
}
#define TEST_API(name,a,b,d,e,f,g) test_api(name,(uint64_t)(a),(uint64_t)(b),(uint64_t)(d),(uint64_t)(e),(uint64_t)(f),(uint64_t)(g))
static void test_require(int ok,const char *detail){if(!ok)stop_thread(detail,win64_get_error());}
typedef struct {
    unsigned first,expansion;uint64_t critical;unsigned counter;
    atomic_uint attached,detached;
} thread_fixture;
static thread_fixture fixture;
static int test_attach(CPU *c,uint64_t low,size_t bytes) {
    test_require(bytes>=65536 && !((low+bytes)&15),"self-test stack geometry");
    c->rsp=(low+bytes-64)&~UINT64_C(15);c->mxcsr=0x1f80;
    atomic_fetch_add(&fixture.attached,1);return 1;
}
static void test_detach(CPU *c){(void)c;atomic_fetch_add(&fixture.detached,1);}
static uint64_t test_entry(CPU *c,uint64_t target,uint64_t parameter) {
    (void)c;test_require(target==UINT64_C(0xe5fe0100)&&parameter<4,"self-test callback parameters");
    test_require(TEST_API("SuspendThread",CURRENT_THREAD,0,0,0,0,0)==UINT32_MAX && win64_get_error()==50,"self-test running suspension fails honestly");
    uint64_t value=UINT64_C(0xcafe000000000000)|parameter;
    test_require(TEST_API("TlsSetValue",fixture.first,value,0,0,0,0)==1,"self-test TLS first set");
    test_require(TEST_API("TlsSetValue",fixture.expansion,value^0x55,0,0,0,0)==1,"self-test TLS expansion set");
    for(unsigned iteration=0;iteration<256;++iteration) {
        win64_set_error(4711);
        test_require(TEST_API("TlsGetValue",fixture.first,0,0,0,0,0)==value && !win64_get_error(),"self-test isolated TLS and LastError");
        test_require(frostpunk_teb_read(0x1480+fixture.first*8,8)==value,"self-test GS TLS slot");
        uint64_t expansion=frostpunk_teb_read(0x1780,8),actual;
        memcpy(&actual,win64_pointer(expansion+(fixture.expansion-64)*8,8,0),8);
        test_require(actual==(value^0x55),"self-test GS TLS expansion");
        uint64_t allocation=win64_alloc(64,1);test_require(allocation!=0,"self-test parallel allocation");
        uint64_t expected=value^iteration;
        memcpy(win64_pointer(allocation+16,8,1),&expected,8);
        memcpy(&actual,win64_pointer(allocation+16,8,0),8);
        test_require(actual==expected,"self-test parallel registered heap read/write");win64_free(allocation);
        uint64_t local[4]={value,iteration,0,0};win64_region_add((uintptr_t)local,sizeof(local),1);
        memcpy(win64_pointer((uintptr_t)&local[2],8,1),&expected,8);
        test_require(local[2]==expected,"self-test parallel region registration");win64_region_remove((uintptr_t)local);
        TEST_API("EnterCriticalSection",fixture.critical,0,0,0,0,0);
        test_require(TEST_API("TryEnterCriticalSection",fixture.critical,0,0,0,0,0)==1,"self-test recursive critical section");
        ++fixture.counter;
        TEST_API("LeaveCriticalSection",fixture.critical,0,0,0,0,0);
        TEST_API("LeaveCriticalSection",fixture.critical,0,0,0,0,0);
    }
    uint32_t result=0x5100u+(uint32_t)parameter;
    if(parameter==3){CPU exit_cpu={0};exit_cpu.rcx=result;win64_threads_call(&exit_cpu,"ExitThread");}
    return result;
}
void win64_threads_name_self_test(void) {
    char text[]="PreyPort";unsigned char record[48];uint64_t stack[8];
    memset(record,0,sizeof(record));memset(stack,0,sizeof(stack));
    uint32_t type=0x1000,tid=UINT32_MAX,flags=0;uint64_t name=(uintptr_t)text;
    memcpy(record,&type,4);memcpy(record+8,&name,8);memcpy(record+16,&tid,4);memcpy(record+20,&flags,4);
    win64_region_add((uintptr_t)text,sizeof(text),0);win64_region_add((uintptr_t)record,sizeof(record),0);win64_region_add((uintptr_t)stack,sizeof(stack),1);
    CPU c={0};c.rsp=(uintptr_t)&stack[2];c.rcx=UINT32_C(0x406d1388);c.rdx=0;c.r8=6;c.r9=(uintptr_t)record;
    if(!win64_dispatch_import(&c,"KERNEL32.dll","RaiseException")||c.rsp!=(uintptr_t)&stack[3])stop_thread("thread-name self-test dispatch",0);
    thread_state *self=get_current();
    if(!self||strcmp(self->guest_name,"PreyPort"))stop_thread("thread-name self-test stored name",0);
    char other[]="PreyPort3";uint64_t other_name=(uintptr_t)other;
    memcpy(record+8,&other_name,8);win64_region_add((uintptr_t)other,sizeof(other),0);
    c=(CPU){0};c.rsp=(uintptr_t)&stack[2];c.rcx=UINT32_C(0x406d1388);c.rdx=0;c.r8=3;c.r9=(uintptr_t)record;
    if(!win64_dispatch_import(&c,"KERNEL32.dll","RaiseException")||strcmp(self->guest_name,"PreyPort3"))stop_thread("thread-name self-test count3",0);
    char ignored[]="ShouldNotApply";uint64_t ignored_name=(uintptr_t)ignored;uint32_t missing=0x00abcdefu;
    memcpy(record+8,&ignored_name,8);memcpy(record+16,&missing,4);win64_region_add((uintptr_t)ignored,sizeof(ignored),0);
    c=(CPU){0};c.rsp=(uintptr_t)&stack[2];c.rcx=UINT32_C(0x406d1388);c.rdx=0;c.r8=6;c.r9=(uintptr_t)record;
    if(!win64_dispatch_import(&c,"KERNEL32.dll","RaiseException")||c.rsp!=(uintptr_t)&stack[3]||strcmp(self->guest_name,"PreyPort3"))
        stop_thread("thread-name self-test missing tid",0);
    win64_region_remove((uintptr_t)text);win64_region_remove((uintptr_t)other);win64_region_remove((uintptr_t)ignored);win64_region_remove((uintptr_t)record);win64_region_remove((uintptr_t)stack);
    fprintf(stderr,"PREY_THREAD_NAME_SELF_TEST count6=1 count3=1 missing=1 name=%s passed\n",self->guest_name);
}
void win64_thread_id_self_test(void) {
    uint64_t stack[8];memset(stack,0,sizeof(stack));
    win64_region_add((uintptr_t)stack,sizeof(stack),1);
    CPU c={0};c.rsp=(uintptr_t)&stack[4];c.rcx=0;
    if(!win64_dispatch_import(&c,"KERNEL32.dll","GetThreadId")||c.rsp!=(uintptr_t)&stack[5]||c.rax||win64_get_error()!=6)
        stop_thread("GetThreadId null",0);
    thread_state *self=get_current();
    if(!self||!self->initial_handle||!self->tid)stop_thread("GetThreadId current context",0);
    c=(CPU){0};c.rsp=(uintptr_t)&stack[4];c.rcx=self->initial_handle;
    if(!win64_dispatch_import(&c,"KERNEL32.dll","GetThreadId")||c.rsp!=(uintptr_t)&stack[5]||c.rax!=(uint32_t)self->tid||win64_get_error())
        stop_thread("GetThreadId handle",0);
    c=(CPU){0};c.rsp=(uintptr_t)&stack[4];
    if(!win64_dispatch_import(&c,"KERNEL32.dll","GetCurrentThread")||c.rax!=(UINT64_MAX-1)||c.rsp!=(uintptr_t)&stack[5])
        stop_thread("GetCurrentThread",0);
    c=(CPU){0};c.rsp=(uintptr_t)&stack[4];c.rcx=UINT64_MAX-1;
    if(!win64_dispatch_import(&c,"KERNEL32.dll","GetThreadId")||c.rsp!=(uintptr_t)&stack[5]||(uint32_t)c.rax!=(uint32_t)syscall(SYS_gettid))
        stop_thread("GetThreadId pseudo",0);
    win64_region_remove((uintptr_t)stack);
    fprintf(stderr,"PREY_THREAD_ID_SELF_TEST null=1 current=1 passed\n");
}
void win64_threads_self_test(void) {
    uint32_t saved_error=win64_get_error();
    test_require(configured&&!process_ready,"self-test must precede guest process readiness");
    unsigned allocated[65];
    for(unsigned i=0;i<65;++i){allocated[i]=(unsigned)TEST_API("TlsAlloc",0,0,0,0,0,0);test_require(allocated[i]!=UINT32_MAX,"self-test TLS allocation");}
    unsigned char critical[40]={0};win64_region_add((uintptr_t)critical,sizeof(critical),1);
    memset(&fixture,0,sizeof(fixture));fixture.first=allocated[0];fixture.expansion=allocated[64];fixture.critical=(uintptr_t)critical;
    test_require(fixture.first<64&&fixture.expansion>=64,"self-test TLS expansion index");
    test_require(TEST_API("InitializeCriticalSectionAndSpinCount",fixture.critical,4000,0,0,0,0)==1,"self-test critical initialization");
    TEST_API("EnterCriticalSection",fixture.critical,0,0,0,0,0);
    TEST_API("EnterCriticalSection",fixture.critical,0,0,0,0,0);
    int released=win64_critical_release_depth(fixture.critical);
    test_require(released==2,"self-test critical release depth");
    test_require(win64_critical_release_depth(fixture.critical)==0,"self-test critical stays released");
    win64_critical_restore_depth(fixture.critical,released);
    TEST_API("LeaveCriticalSection",fixture.critical,0,0,0,0,0);
    TEST_API("LeaveCriticalSection",fixture.critical,0,0,0,0,0);
    win64_threads_note_bank_thread(UINT64_C(0x181A20D60),UINT64_C(0x1234));
    test_require(win64_threads_bank_parameter()==UINT64_C(0x1234),"self-test bank parameter recorded");
    win64_threads_note_bank_thread(1,UINT64_C(0x99));
    test_require(win64_threads_bank_parameter()==UINT64_C(0x1234),"self-test other thread start ignored");
    win64_threads_note_bank_thread(UINT64_C(0x181A20D60),0);
    test_require(win64_threads_bank_parameter()==0,"self-test bank parameter cleared");
    win64_thread_hooks saved_host=host;host.attach=test_attach;host.detach=test_detach;host.call=test_entry;
    uint64_t ids[4]={0};win64_region_add((uintptr_t)ids,sizeof(ids),1);
    for(unsigned i=0;i<4;++i){ids[i]=TEST_API("CreateThread",0,0,UINT64_C(0xe5fe0100),i,4,0);test_require(ids[i]!=0,"self-test CreateThread suspended");}
    size_t host_stack=0;
    pthread_mutex_lock(&threads_mutex);
    for(thread_state *state=states;state;state=state->next)if(state->initial_handle==ids[0]){
        pthread_attr_t attr;
        if(!pthread_getattr_np(state->native,&attr)){pthread_attr_getstacksize(&attr,&host_stack);pthread_attr_destroy(&attr);}
        break;
    }
    pthread_mutex_unlock(&threads_mutex);
    test_require(host_stack>=8u*1024u*1024u,"self-test host stack");
    test_require(TEST_API("SuspendThread",ids[0],0,0,0,0,0)==1,"self-test nested suspended count");
    test_require(TEST_API("ResumeThread",ids[0],0,0,0,0,0)==2,"self-test nested resume count");
    for(unsigned i=0;i<4;++i){test_require(TEST_API("ResumeThread",ids[i],0,0,0,0,0)==1,"self-test resume previous count");test_require(TEST_API("WaitForSingleObject",ids[i],0,0,0,0,0)==258,"self-test process initialization gate");}
    test_require(!atomic_load(&fixture.attached),"self-test callback ran before process readiness");
    win64_threads_process_ready();
    test_require(TEST_API("WaitForMultipleObjects",4,(uintptr_t)ids,1,10000,0,0)==0,"self-test thread wait-all");
    test_require(fixture.counter==1024&&atomic_load(&fixture.attached)==4&&atomic_load(&fixture.detached)==4,"self-test parallel counters and cleanup");
    for(unsigned i=0;i<4;++i){
        uint32_t code=0;win64_region_add((uintptr_t)&code,4,1);
        test_require(TEST_API("GetExitCodeThread",ids[i],(uintptr_t)&code,0,0,0,0)==1&&code==0x5100u+i,"self-test thread exit status");
        win64_region_remove((uintptr_t)&code);
        test_require(TEST_API("WaitForSingleObject",ids[i],0,0,0,0,0)==0,"self-test terminated thread stays signaled");
        test_require(!TEST_API("SetThreadPriority",ids[i],0,0,0,0,0)&&win64_get_error()==6,"self-test completed priority cannot reuse TID");
        test_require(!TEST_API("SetThreadAffinityMask",ids[i],1,0,0,0,0)&&win64_get_error()==6,"self-test completed affinity cannot reuse TID");
        test_require(TEST_API("ResumeThread",ids[i],0,0,0,0,0)==UINT32_MAX&&win64_get_error()==6,"self-test completed thread cannot resume");
        test_require(TEST_API("CloseHandle",ids[i],0,0,0,0,0)==1,"self-test thread close");
    }
    pthread_mutex_lock(&threads_mutex);host=saved_host;process_ready=0;pthread_mutex_unlock(&threads_mutex);
    win64_region_remove((uintptr_t)ids);
    TEST_API("DeleteCriticalSection",fixture.critical,0,0,0,0,0);win64_region_remove((uintptr_t)critical);
    for(unsigned i=0;i<65;++i)test_require(TEST_API("TlsFree",allocated[i],0,0,0,0,0)==1,"self-test TLS free");
    win64_set_error(saved_error);
    fprintf(stderr,"WIN64_THREADS_SELF_TEST passed workers=4 lifecycle_hook_fixture=1 process_gate=1 suspended_latch=1 explicit_exit=1 persistent_wait=1 TLS_first_and_expansion=1 heap_region_stress=1024 critical_recursive=1024 critical_release=2 bank_parameter=1 running_suspend_error=50 completed_thread_TID_liveness_gate=12 host_stack=%zu\n",host_stack);
}
