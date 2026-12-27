/* The Vulkan submit queue delivers successful presents in order. Its single producer
 * publishes fixed snapshots. Only the writer
 * opens files, inspects /proc, resolves event labels and formats rows. */
#include "prey_playtest.h"
#include "prey_aasink_entry.h"
#include "prey_bottleneck.h"
#include "../vulkan/rdvk_memory.h"
#include "port_logic.h"
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <limits.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/system_properties.h>
#include <time.h>
#include <unistd.h>

#define SECOND UINT64_C(1000000000)
#define UNKNOWN UINT64_MAX
#define FRAME_CAP 2048
#define EVENT_CAP 1024
#define GPU_CAP 8192
#define ROTATE_BYTES (8u * 1024 * 1024)
#define LOAD(x) atomic_load_explicit(&(x), memory_order_relaxed)
#define ADD(x,v) atomic_fetch_add_explicit(&(x), (v), memory_order_relaxed)

static void token(char *text);
#include "prey_pak_readers.inc"
typedef struct { uint64_t count[4], ns[4], bytes, cpu[2]; clockid_t clocks[2]; PakReader readers[PAK_READERS]; } Counters;
typedef struct { uint64_t ns, serial, event; int scene; int hitch_extra; uint32_t hitch_files;
    char hitch_f1[96], hitch_f2[96], hitch_bnk[96], hitch_world[96]; Counters totals; } Frame;
typedef struct { uint64_t id, ns; int loading; char label[96]; } Event;
static Frame frames[FRAME_CAP];
static _Atomic uint64_t head, tail, drops;
static _Atomic uint64_t bottleneck_sample;
unsigned prey_pt_bottleneck(void) {
    uint64_t sample = atomic_load_explicit(&bottleneck_sample, memory_order_relaxed);
    uint64_t seconds = prey_pt_now() / UINT64_C(1000000000);
    return sample && seconds >= (sample >> 8) && seconds - (sample >> 8) <= 2 ? (unsigned)(sample & 255) : 0;
}
static _Atomic uint64_t counts[4], durations[4], pak_bytes;
static _Atomic clockid_t role_clock[2];
static _Atomic uint64_t gpu_samples[GPU_CAP];
static Event events[EVENT_CAP];
static _Atomic uint64_t last_event;
static atomic_int load_pending;
static pthread_mutex_t event_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t drain_lock = PTHREAD_MUTEX_INITIALIZER;
static atomic_int stall_flush_requested;

static uint64_t clock_ns(clockid_t clock) {
    struct timespec t;
    return clock_gettime(clock,&t) == 0 ? (uint64_t)t.tv_sec * SECOND + t.tv_nsec : UNKNOWN;
}
uint64_t prey_pt_now(void) { return clock_ns(CLOCK_MONOTONIC); }
void (*prey_pak_reporter)(const char *); /* set by prey_pak_fast.inc of the running edition */
void prey_pt_role(unsigned role, pthread_t thread) {
    clockid_t id;
    if (role < 2 && !pthread_getcpuclockid(thread, &id))
        atomic_store_explicit(&role_clock[role], id, memory_order_relaxed);
}
void prey_pt_work(uint32_t kind, uint64_t ns) {
    if (kind >= 3) return;
    ADD(durations[kind], ns);
    ADD(counts[kind], 1);
}
void prey_pt_pak(uint64_t bytes, uint64_t ns) {
    ADD(pak_bytes, bytes);
    ADD(durations[3], ns);
    ADD(counts[3], 1);
    pak_reader_add(0, bytes, ns);
}

/* debug.prey.hitchfiles=0 disables the extra PREY_HITCH fields. Default on.
 * The first call caches the prop; later calls are one relaxed load. */
static int hitch_files_on(void) {
    static atomic_int state = -1;
    int s = atomic_load_explicit(&state, memory_order_relaxed);
    if (s >= 0) return s;
    char value[PROP_VALUE_MAX] = {0};
    int on = !(__system_property_get("debug.prey.hitchfiles", value) > 0 && value[0] == '0' && value[1] == 0);
    atomic_store_explicit(&state, on, memory_order_relaxed);
    return on;
}

/* Aggregated opens and pak reads since the previous published present.
 * Eight path slots keep the slowest distinct files; last[] is the fallback
 * when every duration is zero. No heap traffic. */
#define HITCH_SLOTS 8
typedef struct { uint64_t dur; char path[96]; } HitchSlot;
static HitchSlot hitch_slots[HITCH_SLOTS];
static char hitch_last[2][96], hitch_bnk[96], hitch_world[96];
static uint32_t hitch_count, hitch_used;
static uint64_t hitch_world_ns, hitch_window;
static atomic_flag hitch_lock = ATOMIC_FLAG_INIT;
static void hitch_acquire(void) {
    while (atomic_flag_test_and_set_explicit(&hitch_lock, memory_order_acquire)) {}
}
static void hitch_release(void) { atomic_flag_clear_explicit(&hitch_lock, memory_order_release); }
static void hitch_copy_path(char *dst, size_t cap, const char *path) {
    size_t n = 0;
    if (!path) path = "";
    while (path[n]) ++n;
    if (n >= cap) path += n - (cap - 1);
    snprintf(dst, cap, "%s", path);
    token(dst);
}
static int hitch_is_bnk(const char *path) {
    size_t n = 0;
    while (path[n]) ++n;
    if (n < 4 || path[n - 4] != '.') return 0;
    char a = path[n - 3], b = path[n - 2], c = path[n - 1];
    if (a >= 'A' && a <= 'Z') a = (char)(a - 'A' + 'a');
    if (b >= 'A' && b <= 'Z') b = (char)(b - 'A' + 'a');
    if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
    return a == 'b' && b == 'n' && c == 'k';
}
static void hitch_bnk_name(char *dst, size_t cap, const char *path) {
    const char *base = path;
    for (const char *p = path; *p; ++p) if (*p == '/' || *p == '\\') base = p + 1;
    hitch_copy_path(dst, cap, base);
}
void prey_pt_note_file(const char *path, uint64_t dur_ns) {
    if (!path || !path[0] || !hitch_files_on()) return;
    char stored[96];
    hitch_copy_path(stored, sizeof stored, path);
    if (!stored[0]) return;
    hitch_acquire();
    ++hitch_count;
    memmove(hitch_last[0], hitch_last[1], sizeof hitch_last[0]);
    memcpy(hitch_last[1], stored, sizeof stored);
    unsigned slot = HITCH_SLOTS;
    uint64_t smallest = UINT64_MAX;
    unsigned small_i = 0;
    for (unsigned i = 0; i < hitch_used; ++i) {
        if (!strcmp(hitch_slots[i].path, stored)) { slot = i; break; }
        if (hitch_slots[i].dur < smallest) { smallest = hitch_slots[i].dur; small_i = i; }
    }
    if (slot == HITCH_SLOTS) {
        if (hitch_used < HITCH_SLOTS) slot = hitch_used++;
        else if (dur_ns >= smallest) slot = small_i;
    }
    if (slot < HITCH_SLOTS) {
        if (strcmp(hitch_slots[slot].path, stored)) {
            memcpy(hitch_slots[slot].path, stored, sizeof stored);
            hitch_slots[slot].dur = dur_ns;
        } else hitch_slots[slot].dur += dur_ns;
    }
    if (hitch_is_bnk(stored)) hitch_bnk_name(hitch_bnk, sizeof hitch_bnk, stored);
    hitch_release();
}
/* fread on a pack: the game's own threads, mostly Main. Not in pak=, which
 * stays the ReadFile total. */
int prey_pt_fread_on(void) { return hitch_files_on(); }
void prey_pt_fread(const char *pack, uint64_t bytes, uint64_t ns) {
    pak_reader_add(1, bytes, ns);
    prey_pt_note_file(pack, ns);
}
void prey_pt_world_label(const char *label) {
    /* This signal must also run when hitch-file diagnostics are disabled. */
    if (label && (!strcmp(label, "UISoundPlay/Play_Shell_Attract_Open") ||
                  !strcmp(label, "UISoundPlay/Play_Shell_MainMenu_Open")))
        prey_aasink_load_event("shell_return", label);
    if (!label || !label[0] || !hitch_files_on()) return;
    char stored[96];
    hitch_copy_path(stored, sizeof stored, label);
    if (!stored[0]) return;
    hitch_acquire();
    memcpy(hitch_world, stored, sizeof stored);
    hitch_world_ns = prey_pt_now();
    hitch_release();
}
static void hitch_take(Frame *f, uint64_t now) {
    f->hitch_extra = 0;
    f->hitch_files = 0;
    f->hitch_f1[0] = f->hitch_f2[0] = f->hitch_bnk[0] = f->hitch_world[0] = 0;
    if (!hitch_files_on()) return;
    hitch_acquire();
    f->hitch_extra = 1;
    f->hitch_files = hitch_count;
    unsigned order[HITCH_SLOTS];
    for (unsigned i = 0; i < hitch_used; ++i) order[i] = i;
    for (unsigned i = 1; i < hitch_used; ++i) {
        unsigned key = order[i];
        unsigned j = i;
        while (j && hitch_slots[order[j - 1]].dur < hitch_slots[key].dur) { order[j] = order[j - 1]; --j; }
        order[j] = key;
    }
    int slow = hitch_used && hitch_slots[order[0]].dur > 0;
    if (slow) {
        snprintf(f->hitch_f1, sizeof f->hitch_f1, "%s", hitch_slots[order[0]].path);
        if (hitch_used > 1 && hitch_slots[order[1]].path[0])
            snprintf(f->hitch_f2, sizeof f->hitch_f2, "%s", hitch_slots[order[1]].path);
    } else {
        if (hitch_last[0][0]) snprintf(f->hitch_f1, sizeof f->hitch_f1, "%s", hitch_last[0]);
        if (hitch_last[1][0]) snprintf(f->hitch_f2, sizeof f->hitch_f2, "%s", hitch_last[1]);
        if (!f->hitch_f1[0] && f->hitch_f2[0]) {
            memcpy(f->hitch_f1, f->hitch_f2, sizeof f->hitch_f1);
            f->hitch_f2[0] = 0;
        }
    }
    if (hitch_bnk[0]) snprintf(f->hitch_bnk, sizeof f->hitch_bnk, "%s", hitch_bnk);
    if (hitch_world[0] && hitch_world_ns >= hitch_window && hitch_world_ns <= now)
        snprintf(f->hitch_world, sizeof f->hitch_world, "%s", hitch_world);
    hitch_count = hitch_used = 0;
    hitch_bnk[0] = 0;
    memset(hitch_slots, 0, sizeof hitch_slots);
    hitch_last[0][0] = hitch_last[1][0] = 0;
    hitch_window = now;
    hitch_release();
}
void prey_pt_gpu_time(uint64_t serial, uint64_t ns) {
    /* Pack a generation and microseconds into one atomic publication. The slot
     * holds the low serial bits. Zero in the time field means unavailable. */
    size_t slot = serial % GPU_CAP;
    uint64_t us = ns / 1000;
    if (us < UINT32_MAX)
        atomic_store_explicit(&gpu_samples[slot], (uint64_t)(uint32_t)serial << 32 | (us + 1), memory_order_release);
}
static uint64_t gpu_ns(uint64_t serial) {
    uint64_t sample = atomic_load_explicit(&gpu_samples[serial % GPU_CAP], memory_order_acquire);
    if (!serial || !(uint32_t)sample || (uint32_t)(sample >> 32) != (uint32_t)serial) return UNKNOWN;
    return ((uint32_t)sample - 1ULL) * 1000;
}
static void token(char *text) {
    for (; *text; ++text) if (isspace((unsigned char)*text) || (unsigned char)*text < 32) *text = '_';
}
static void native_log_trim_archives(const char *dir) {
    /* Existing writer only: never copy logs on NativeActivity's startup path. */
    const char *names[] = {"native.log.previous", "native.log.previous2", "native-qa.log.previous", "native-qa.log.previous2"};
    char path[1024], recent[65536];
    for (unsigned i = 0; i < sizeof names / sizeof names[0]; ++i) {
        snprintf(path, sizeof path, "%s/%s", dir, names[i]);
        int fd = open(path, O_RDWR | O_CLOEXEC | O_NOFOLLOW);
        if (fd < 0) continue;
        struct stat st;
        if (!fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_size > 16 * 1024 * 1024) {
            ssize_t n = pread(fd, recent, sizeof recent, st.st_size - sizeof recent);
            if (n > 0 && pwrite(fd, recent, (size_t)n, 0) == n) ftruncate(fd, n);
        }
        close(fd);
    }
}
static void native_log_cap(void) {
    /* Bound just the native log, never game saves, at the existing sampling cadence. */
    struct stat log_stat;
    if (!fstat(STDERR_FILENO, &log_stat) && S_ISREG(log_stat.st_mode) && log_stat.st_size > 16 * 1024 * 1024) {
        /* Constant-time reset: no copying a large public-storage log on the frame path. */
        if (!ftruncate(STDERR_FILENO, 0)) {
            lseek(STDERR_FILENO, 0, SEEK_SET);
            fprintf(stderr, "PREY_LOG capped_bytes=16777216 reset=1\n");
        }
    }
}
static void memory_sample(const char *event) {
    if (!prey_budget.period_sec) return;
    static pthread_mutex_t memory_lock = PTHREAD_MUTEX_INITIALIZER;
    pthread_mutex_lock(&memory_lock);
    long rss = -1, swap = -1, anon = -1, file = -1;
    FILE *status = fopen("/proc/self/status", "r");
    if (status) {
        char line[256];
        while (fgets(line, sizeof line, status)) {
            if (sscanf(line, "VmRSS: %ld", &rss) == 1) continue;
            if (sscanf(line, "VmSwap: %ld", &swap) == 1) continue;
            if (sscanf(line, "RssAnon: %ld", &anon) == 1) continue;
            sscanf(line, "RssFile: %ld", &file);
        }
        fclose(status);
    }
    struct rusage usage;
    static _Atomic long last_major;
    long major = -1, delta = -1;
    if (!getrusage(RUSAGE_SELF, &usage)) {
        major = usage.ru_majflt;
        long previous = atomic_exchange_explicit(&last_major, major, memory_order_relaxed);
        delta = major >= previous ? major - previous : 0;
    }
    rdvk_memory_stats *s = &prey_gpu_memory;
    unsigned count = __atomic_load_n(&s->type_count, __ATOMIC_ACQUIRE);
    uint64_t heaps[RDVK_MEMORY_HEAPS] = {0};
    char types[RDVK_MEMORY_TYPES * 24 + 1] = "", sizes[RDVK_MEMORY_HEAPS * 24 + 1] = "";
    size_t used = 0;
    for (unsigned i = 0; i < count; ++i) {
        uint64_t n = __atomic_load_n(&s->type_bytes[i], __ATOMIC_RELAXED);
        heaps[s->heap_of[i]] += n;
        used += snprintf(types + used, sizeof types - used, "%s%" PRIu64, i ? "," : "", n);
    }
    used = 0;
    for (unsigned i = 0; count && i < s->heap_count; ++i)
        used += snprintf(sizes + used, sizeof sizes - used, "%s%" PRIu64, i ? "," : "", heaps[i]);
    fprintf(stderr, "PREY_MEM event=%s VmRSS_kB=%ld VmSwap_kB=%ld RssAnon_kB=%ld RssFile_kB=%ld "
            "majflt=%ld majflt_delta=%ld heap_bytes=[%s] type_bytes=[%s] images=%" PRIu64 " buffers=%" PRIu64 "\n",
            event, rss, swap, anon, file, major, delta, sizes, types,
            __atomic_load_n(&s->images, __ATOMIC_RELAXED), __atomic_load_n(&s->buffers, __ATOMIC_RELAXED));
    pthread_mutex_unlock(&memory_lock);
}

void prey_pt_event(const char *kind, const char *detail) {
    prey_aasink_load_event(kind, detail);
    static unsigned neuromod_purchases;
    pthread_mutex_lock(&event_lock);
    uint64_t prev = LOAD(last_event), id = prev + 1;
    int loading = events[prev % EVENT_CAP].loading;
    if (!strcmp(kind,"load_end") && !loading) {
        pthread_mutex_unlock(&event_lock);
        return;
    }
    Event *e = &events[id % EVENT_CAP];
    e->ns = prey_pt_now();
    if (!strcmp(kind,"neuromod_purchase")) {
        ++neuromod_purchases;
        if (neuromod_purchases == 1) kind = "first_neuromod_purchase";
        fprintf(stderr,"PREY_NEUROMOD t_ms=%" PRIu64 " purchase=%u\n",
                e->ns / UINT64_C(1000000), neuromod_purchases);
    }
    e->id = id;
    e->loading = !strcmp(kind,"load_start") || (loading && strcmp(kind,"load_end"));
    atomic_store(&load_pending, e->loading != 0);
    snprintf(e->label, sizeof e->label, "%s%s%.70s",kind,*detail?"/":"",detail);
    token(e->label);
    atomic_store_explicit(&last_event,id,memory_order_release);
    pthread_mutex_unlock(&event_lock);
    if (!strcmp(kind,"load_start") || !strcmp(kind,"load_end")) memory_sample(kind);
    if (!strcmp(kind,"load_end")) {
        extern void prey_pathcache_report(const char *) __attribute__((weak));
        if (prey_pathcache_report) prey_pathcache_report("load_end");
        void (*pak)(const char *) = __atomic_load_n(&prey_pak_reporter, __ATOMIC_ACQUIRE);
        if (pak) pak("load_end");
        extern void prey_io_scan_report(void) __attribute__((weak));
        if (prey_io_scan_report) prey_io_scan_report();
    }
}

int prey_pt_in_gameplay(void) {
    return !atomic_load(&load_pending) && prey_ui_mode() == 1;
}

void prey_pt_world_frame(void) {
    if (atomic_load(&load_pending)) prey_pt_event("load_end","world_draws");
}

static Counters snapshot(void) {
    Counters c;
    for (unsigned i=0; i<4; ++i) { c.count[i]=LOAD(counts[i]); c.ns[i]=LOAD(durations[i]); }
    c.bytes=LOAD(pak_bytes);
    for (unsigned i=0; i<2; ++i) {
        clockid_t id=LOAD(role_clock[i]);
        c.clocks[i]=id;
        c.cpu[i]=id ? clock_ns(id) : UNKNOWN;
    }
    pak_readers_snapshot(c.readers);
    return c;
}
static Frame sample(uint64_t ns,uint64_t serial) {
    Frame f = {.ns=ns,.serial=serial,.event=atomic_load_explicit(&last_event,memory_order_acquire),
               .scene=prey_ui_mode(),.totals=snapshot()};
    return f;
}
void prey_pt_present(uint64_t ns,uint64_t serial) {
    uint64_t write=LOAD(head);
    if (write-atomic_load_explicit(&tail,memory_order_acquire)>=FRAME_CAP) { ADD(drops,1); return; }
    Frame shot=sample(ns,serial);
    hitch_take(&shot, ns);
    frames[write % FRAME_CAP]=shot;
    atomic_store_explicit(&head,write+1,memory_order_release);
}

/* proc stat fields 14+15 are CPU ticks. Keep a rolling set of live tasks only,
 * and validate starttime before attributing a reused TID's delta. */
typedef struct { int tid; uint64_t start,ticks; } Task;
static Task previous_tasks[512];
static size_t previous_count;
static char top3[192]="unknown";
static void sample_tasks(void) {
    DIR *dir=opendir("/proc/self/task");
    if (!dir) { strcpy(top3,"unknown"); return; }
    static long hz;
    if (!hz) hz=sysconf(_SC_CLK_TCK);
    Task current[512];
    size_t n=0;
    struct { uint64_t ticks; char name[24]; int tid; } top[3]={0};
    struct dirent *entry;
    while ((entry=readdir(dir)) && n<512) {
        int tid=atoi(entry->d_name);
        if (!tid) continue;
        char path[80],buf[1024];
        snprintf(path,sizeof path,"/proc/self/task/%d/stat",tid);
        FILE *f=fopen(path,"r");
        if (!f) continue;
        int ok=fgets(buf,sizeof buf,f)!=NULL;
        fclose(f);
        if (!ok) continue;
        char *open=strchr(buf,'('),*end=strrchr(buf,')');
        if (!open || !end || end<=open) continue;
        *end=0;
        char *p=end+1,*save=NULL;
        uint64_t ticks=0,start=0;
        for (int field=3; field<=22; ++field) {
            char *v=strtok_r(field==3?p:NULL," ",&save);
            if (!v) break;
            if (field==14 || field==15) ticks+=strtoull(v,NULL,10);
            if (field==22) start=strtoull(v,NULL,10);
        }
        if (!start) continue;
        current[n++]=(Task){tid,start,ticks};
        uint64_t delta=0;
        for (size_t i=0;i<previous_count;++i) if (previous_tasks[i].tid==tid && previous_tasks[i].start==start) {
            delta=ticks-previous_tasks[i].ticks;
            break;
        }
        for (unsigned i=0;i<3;++i) if (delta>top[i].ticks) {
            for (unsigned j=2;j>i;--j) top[j]=top[j-1];
            top[i].ticks=delta;top[i].tid=tid;
            snprintf(top[i].name,sizeof top[i].name,"%.23s",open+1);
            token(top[i].name);
            break;
        }
    }
    closedir(dir);
    size_t used=0;
    for (unsigned i=0;i<3 && top[i].ticks && hz>0;++i)
        used+=(size_t)snprintf(top3+used,sizeof top3-used,"%s%s@%d/%.1f",i?",":"",top[i].name,top[i].tid,1000.*top[i].ticks/hz);
    if (!used) strcpy(top3,previous_count?"none":"unknown");
    memcpy(previous_tasks,current,n*sizeof *current);previous_count=n;
}

static FILE *log_file;
static char log_path[PATH_MAX], old_path[PATH_MAX];
static size_t written;
static void write_row(const char *line) {
    fprintf(stderr,"%s\n",line);
    size_t bytes=strlen(line)+1;
    if (!log_file) {
        log_file=fopen(log_path,"ab");
        struct stat st;
        if (log_file && !fstat(fileno(log_file),&st)) written=(size_t)st.st_size;
    }
    if (!log_file) return;
    if (written+bytes>ROTATE_BYTES) {
        fclose(log_file);
        int rotated=rename(log_path,old_path)==0;
        log_file=fopen(log_path,"ab");
        if (!log_file) return;
        if (rotated) written=0;
    }
    if (fprintf(log_file,"%s\n",line)>0) written+=bytes;
}
static void milliseconds(char *out,uint64_t ns) {
    if (ns==UNKNOWN) strcpy(out,"unknown");
    else snprintf(out,32,"%.2f",(double)ns/1e6);
}
static void row(const char *tag,const Frame *f,const Counters *base,double fps,
                uint64_t worst,uint64_t gap,uint64_t gpu,uint64_t gpu_worst) {
    char cpu[2][32],gpu_ms[32],gpu_max[32],age[32],line[2048];
    const Counters *c=&f->totals;
    for (unsigned i=0;i<2;++i)
        milliseconds(cpu[i],c->clocks[i]!=base->clocks[i] || c->cpu[i]==UNKNOWN || base->cpu[i]==UNKNOWN || c->cpu[i]<base->cpu[i] ?
                     UNKNOWN : c->cpu[i]-base->cpu[i]);
    milliseconds(gpu_ms,gpu);
    milliseconds(gpu_max,gpu_worst);
    pthread_mutex_lock(&event_lock);
    Event e=events[f->event % EVENT_CAP];
    pthread_mutex_unlock(&event_lock);
    int have_event=f->event && e.id==f->event;
    milliseconds(age,have_event && f->ns>=e.ns ? f->ns-e.ns : UNKNOWN);
    const char *scene=have_event && e.loading?"loading":f->scene<0?"unknown":f->scene?"world":"menu";
    snprintf(line,sizeof line,
        "%s t_ms=%" PRIu64 " scene=%s fps=%.2f worst_ms=%.2f gap_ms=%.2f gpu_ms=%s gpu_worst=%s"
        " cpu_main=%s cpu_render=%s cpu_top3=%s draw_compile=%" PRIu64 "/%.2f warm_compile=%" PRIu64
        "/%.2f tex_miss=%" PRIu64 "/%.2f pak=%" PRIu64 "/%.3f/%.2f ev=%s ev_age_ms=%s dropped=%" PRIu64,
        tag,f->ns/UINT64_C(1000000),scene,fps,worst/1e6,gap/1e6,gpu_ms,gpu_max,cpu[0],cpu[1],top3,
        c->count[0]-base->count[0],(c->ns[0]-base->ns[0])/1e6,c->count[1]-base->count[1],(c->ns[1]-base->ns[1])/1e6,
        c->count[2]-base->count[2],(c->ns[2]-base->ns[2])/1e6,c->count[3]-base->count[3],
        (c->bytes-base->bytes)/1048576.,(c->ns[3]-base->ns[3])/1e6,have_event?e.label:"none",age,LOAD(drops));
    if (f->hitch_extra && !strcmp(tag,"PREY_HITCH")) {
        size_t used=strlen(line);
        if (used < sizeof line)
            snprintf(line+used, sizeof line-used,
                " files=%" PRIu32 " file1=%s file2=%s bnk=%s ev_world=%s",
                f->hitch_files, f->hitch_f1[0]?f->hitch_f1:"-", f->hitch_f2[0]?f->hitch_f2:"-",
                f->hitch_bnk[0]?f->hitch_bnk:"-", f->hitch_world[0]?f->hitch_world:"none");
        used=strlen(line);
        pak_readers_text(line+used, sizeof line-used, c->readers, base->readers);
    }
    write_row(line);
}

/* Serialized consumer state. The watchdog only requests a writer flush; it
 * must never wait for the writer's file I/O or event-label lock. */
static Frame last, period;
static uint64_t nframes,worst,gpu_count,gpu_sum,gpu_peak;
static void drain(uint64_t now) {
    static int64_t recent[512];
    static uint64_t total;
    uint64_t read=LOAD(tail),end=atomic_load_explicit(&head,memory_order_acquire);
    for (;read<end;++read) {
        Frame f=frames[read % FRAME_CAP];
        if (f.ns>now) break;
        uint64_t gap=last.ns && f.ns>last.ns ? f.ns-last.ns : 0;
        uint64_t gpu=gpu_ns(f.serial);
        if (gpu!=UNKNOWN) {
            ++gpu_count;gpu_sum+=gpu;
            if (gpu>gpu_peak) gpu_peak=gpu;
        }
        if (gap>worst) worst=gap;
        if (gap>SECOND/10) row("PREY_HITCH",&f,&last.totals,(double)SECOND/gap,gap,gap,gpu,gpu);
        fprintf(stderr,"PREY_PRESENT ns=%" PRIu64 "\n",f.ns);
        recent[total++ % 512]=(int64_t)f.ns;
        if (total%300==0) {
            int64_t ordered[512];
            size_t len=total<512?(size_t)total:512;
            for (size_t i=0;i<len;++i) ordered[i]=recent[(total-len+i)%512];
            prey_present_stats stats;
            if (prey_present_reduce(ordered,(int)len,&stats))
                fprintf(stderr,"PREY_FPS median=%.2f max_gap_ms=%.2f frames=%d accept=%d\n",
                        stats.median_fps,stats.max_gap_ms,stats.frames,prey_present_accepts(&stats));
        }
        ++nframes;
        last=f;
    }
    atomic_store_explicit(&tail,read,memory_order_release);
}
void prey_pt_flush_stall(void) {
    atomic_store_explicit(&stall_flush_requested, 1, memory_order_relaxed);
}
static void *writer(void *unused) {
    (void)unused;
    pthread_setname_np(pthread_self(),"PreyPlaytest");
    extern void prey_sched_native_worker(const char *, int);
    prey_sched_native_worker("playtest", 0);
    setpriority(PRIO_PROCESS,0,10);
    pthread_mutex_lock(&drain_lock);
    const char *dir=getenv("PREY_PORT_DIR");
    if (!dir || !*dir) dir="/data/data/com.prey.staticrecomp/files";
    native_log_trim_archives(dir);
    snprintf(log_path,sizeof log_path,"%s/playtest.log",dir);
    snprintf(old_path,sizeof old_path,"%s/playtest.log.1",dir);
    period=sample(prey_pt_now(),0);
    sample_tasks();
    uint64_t next=period.ns+SECOND;
    uint64_t mem_interval = (uint64_t)prey_budget.period_sec * SECOND;
    uint64_t next_mem = period.ns + mem_interval;
    pthread_mutex_unlock(&drain_lock);
    for (;;) {
        struct timespec deadline={(time_t)(next/SECOND),(long)(next%SECOND)};
        while (clock_nanosleep(CLOCK_MONOTONIC,TIMER_ABSTIME,&deadline,NULL)==EINTR) {}
        pthread_mutex_lock(&drain_lock);
        native_log_cap();
        Frame current=sample(prey_pt_now(),0);
        sample_tasks();
        drain(current.ns);
        uint64_t idle=last.ns && current.ns>last.ns ? current.ns-last.ns : 0;
        row("PREY_PT",&current,&period.totals,(double)nframes*SECOND/(current.ns-period.ns),
            worst,idle>worst?idle:worst,gpu_count?gpu_sum/gpu_count:UNKNOWN,gpu_count?gpu_peak:UNKNOWN);
        uint64_t cpu[2] = {UNKNOWN, UNKNOWN};
        for (unsigned i = 0; i < 2; ++i)
            if (nframes && current.totals.clocks[i] == period.totals.clocks[i]
                    && current.totals.cpu[i] != UNKNOWN && period.totals.cpu[i] != UNKNOWN
                    && current.totals.cpu[i] >= period.totals.cpu[i])
                cpu[i] = (current.totals.cpu[i] - period.totals.cpu[i]) / nframes;
        unsigned bound = prey_bottleneck(cpu[0], cpu[1], gpu_count && gpu_count >= (nframes * 3 + 3) / 4 ? gpu_sum / gpu_count : UNKNOWN,
                                         nframes ? (current.ns - period.ns) / nframes : 0);
        atomic_store_explicit(&bottleneck_sample, ((current.ns / SECOND) << 8) | bound, memory_order_relaxed);
        period=current;
        worst=nframes=gpu_sum=gpu_count=gpu_peak=0;
        if (log_file) fflush(log_file);
        if (atomic_exchange_explicit(&stall_flush_requested, 0, memory_order_relaxed)) fflush(stderr);
        pthread_mutex_unlock(&drain_lock);
        if (mem_interval && current.ns >= next_mem) {
            memory_sample("periodic");
            next_mem += mem_interval;
            if (next_mem <= current.ns) next_mem = current.ns + mem_interval;
        }
        next+=SECOND;
        if (next<=current.ns) next=current.ns+SECOND;
    }
    return NULL;
}
void prey_pt_start(void) {
    pthread_t thread;
    int error=pthread_create(&thread,NULL,writer,NULL);
    if (!error) pthread_detach(thread);
    else fprintf(stderr,"PREY_PT_START_FAILED error=%d\n",error);
}
