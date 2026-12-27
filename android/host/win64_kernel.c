/* POSIX-backed Win64 kernel subset. Named objects belong to this guest process;
 * absent external IPC objects stay absent. Original inputs are read-only and
 * profile operations use anchored openat traversal with no symlink following.
 * There are no executable mappings, guest thread callbacks or fake API success.
 */
#define _GNU_SOURCE
#include "prey_playtest.h"
#include "win64_kernel.h"
void prey_diag_level_pak(const char *path);
void prey_note_opened_file(int fd, const char *relative);
void prey_note_file_bytes(const char *relative, const void *data, size_t bytes);
#include "zip_files.h"
#include <dirent.h>
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <limits.h>
#include <linux/futex.h>
#include <pthread.h>
#include <sched.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <sys/mman.h>
#include <sys/sendfile.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/syscall.h>
#include <sys/system_properties.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

enum { ERROR_FILE_NOT_FOUND=2, ERROR_PATH_NOT_FOUND=3, ERROR_ACCESS_DENIED=5,
 ERROR_INVALID_HANDLE=6, ERROR_NOT_ENOUGH_MEMORY=8, ERROR_INVALID_DATA=13,
 ERROR_SHARING_VIOLATION=32, ERROR_NOT_SUPPORTED=50, ERROR_FILE_EXISTS=80,
 ERROR_GEN_FAILURE=31, ERROR_INVALID_PARAMETER=87, ERROR_DISK_FULL=112, ERROR_INVALID_NAME=123,
 ERROR_IO_INCOMPLETE=996,
 ERROR_DIR_NOT_EMPTY=145, ERROR_ALREADY_EXISTS=183, ERROR_FILENAME_EXCED_RANGE=206,
 ERROR_NOT_OWNER=288, ERROR_TOO_MANY_POSTS=298, ERROR_NO_UNICODE_TRANSLATION=1113,
 ERROR_MAPPED_ALIGNMENT=1132 };
enum { OBJ_EVENT=1, OBJ_SEMAPHORE=2, OBJ_FILE=3, OBJ_MAPPING=4, OBJ_THREAD=5, OBJ_FIND=6, OBJ_MUTEX=7, OBJ_IOCP=8 };
#define INVALID_HANDLE UINT64_MAX
#define WAIT_FAILED UINT32_MAX
#define WAIT_TIMEOUT 258u
#define SYNCHRONIZE 0x100000u
#define GENERIC_READ 0x80000000u
#define GENERIC_WRITE 0x40000000u
#define GENERIC_ALL 0x10000000u

typedef struct iocp_packet { uint32_t bytes; uint64_t key, overlapped; struct iocp_packet *next; } iocp_packet;
typedef struct object object;
struct object {
    int type; unsigned refs; char *name; object *next;
    union {
        struct { int manual, signaled; } event;
        /* count is also the futex word of the lock-free path (fast_semaphore_*); sleepers = threads
         * in futex_wait on it, multi = registered waiters of the locked path that include it. */
        struct { _Atomic int32_t count; int32_t maximum; _Atomic int32_t sleepers, multi, spinners; } semaphore;
        struct { pthread_t owner; int32_t recursion; } mutex;
        struct { int fd, readable, writable, delete_access, zipped, cached, overlapped, pak; uint32_t share; dev_t dev; ino_t ino; fp_data_file data; uint64_t position, pak_size, previous_end, advised_end; } file;
        struct { int fd; uint64_t bytes; uint32_t protection; object *file; } mapping;
        struct {void *payload;void (*destroy)(void *);int completed;uint32_t exit_code;} thread;
        struct {DIR *directory;char *pattern,*archive_folder;int all,directories,sensitive,parent,physical_done;size_t zip_cursor;
                struct pc_dir *cached;struct pc_entry *cursor;pthread_mutex_t cursor_lock;} find;
        struct { iocp_packet *head, *tail; pthread_cond_t wake; int closed, waiters; } iocp;
    } u;
};
typedef struct handle { uint64_t id; object *obj; uint32_t access, flags; struct handle *next; } handle;
typedef struct view { void *base; size_t bytes; object *obj; struct view *next; void *native_base;size_t native_bytes; } view;
/* Every waiter sleeps on its own condition variable: a signal wakes exactly the waits it
 * satisfied. One shared variable woke every sleeping guest thread on every SetEvent and
 * ReleaseSemaphore (about ten idle threads, several dozen times per frame). */
typedef struct waiter {object **selected;unsigned count;int all,done;uint32_t result;struct waiter *next;pthread_cond_t *wake;pthread_t thread;pid_t tid;} waiter;
static object *objects;
static handle *handles;
static view *views;
static waiter *waiters;
static uint64_t next_handle=UINT64_C(0xe5e60000);
static pthread_mutex_t kernel_mutex=PTHREAD_MUTEX_INITIALIZER;
static pthread_once_t kernel_once=PTHREAD_ONCE_INIT;
static pthread_condattr_t wait_clock;
static const char *game_root="/sdcard/Frostpunk/game";
static const char *diagnostics_root;
static const char *profile_root="/sdcard/Frostpunk/profile";
extern int frostpunk_switch_ui(void) __attribute__((weak));
static int kernel_started,roots_configured;
static const char guest_game[]="C:/Prey";
static const char guest_profile[]="C:/Users/Android";
static const char guest_profile_root[]="C:/PreyProfile";
static const char guest_documents[]="C:/Users/Android/Documents";

static int bo_misscache, bo_prefetch, bo_quiet;
static int bio_option(const char *name) {
    char key[64], value[PROP_VALUE_MAX] = {0};
    snprintf(key, sizeof key, "debug.prey.bo_%s", name);
    __system_property_get(key, value);
    int on = strcmp(value, "0") != 0;
    fprintf(stderr, "PREY_BIOOPT %s=%s\n", name, on ? "on" : "off");
    return on;
}

static pthread_once_t bio_once = PTHREAD_ONCE_INIT;
static void init_bio_options(void) {
    bo_misscache = bio_option("misscache");
    bo_prefetch = bio_option("prefetch");
    bo_quiet = bio_option("quiet");
}
int win64_quiet_file_traces(void) {
    pthread_once(&bio_once, init_bio_options);
    return bo_quiet;
}
static void pc_init(void);
static void pc_release(struct pc_dir *d);
static void initialize(void) {
    pthread_once(&bio_once, init_bio_options);
    pthread_mutex_lock(&kernel_mutex);kernel_started=1;pthread_mutex_unlock(&kernel_mutex);
    pc_init();
    pthread_condattr_init(&wait_clock);
    pthread_condattr_setclock(&wait_clock,CLOCK_MONOTONIC);
}
static uint64_t error_value(uint32_t error,uint64_t result) { win64_set_error(error); return result; }

/* ------------------------------------------------------------------ lock-free semaphores
 * PERF-PLAN 1.1/1.2.  The Lobby fight (2026-11-21) showed the main thread spending ~19 % of its CPU
 * in ReleaseSemaphore (CryFastSemaphore::Release 0x18009CBD0, one per AddJob) and ~9 % of its wall
 * time blocked on kernel_mutex there, while job workers entered and left WaitForSingleObject under
 * the same lock.  Semaphores now work without kernel_mutex: count is an atomic futex word, a waiter
 * first takes a unit with CAS, then waits on the count's cache line with LDAXR+WFE for up to
 * debug.prey.semspin_us (default 60 us; the producer's store wakes it), then futex_waits.
 * ReleaseSemaphore adds with CAS (maximum kept), futex_wakes only when someone sleeps and takes
 * kernel_mutex only when a waiter of the locked path (WaitForMultipleObjects etc., counted in
 * `multi`) includes the semaphore.  Handles reach their object through a never-shrinking two-level
 * table without the lock; semaphore objects are never freed (handle ids are never reused), so a
 * racing CloseHandle cannot free memory under a fast caller.  debug.prey.fastsem=0 keeps the locked
 * implementation for every semaphore operation. */
#define HANDLE_FIRST_FAST UINT64_C(0xe5e60008)   /* = HANDLE_FIRST below */
static int fastsem_mode=-1;
static int64_t semspin_ns;
static int fastsem_on(void) {
    if(fastsem_mode<0){
        char v[PROP_VALUE_MAX]={0};
        int on=!(__system_property_get("debug.prey.fastsem",v)>0&&v[0]=='0');
        int spin=60;char s[PROP_VALUE_MAX]={0};
        if(__system_property_get("debug.prey.semspin_us",s)>0&&s[0])spin=atoi(s);
        if(spin<0)spin=0;if(spin>2000)spin=2000;
        semspin_ns=(int64_t)spin*1000;
        __atomic_store_n(&fastsem_mode,on,__ATOMIC_RELEASE);
    }
    return fastsem_mode;
}
static _Atomic uint64_t sem_stat_release,sem_stat_wake,sem_stat_multi,sem_stat_wait,sem_stat_immediate,sem_stat_spin_hit,sem_stat_sleep,sem_stat_objects;
static _Atomic int32_t sem_sleeping;
static int64_t mono_now_ns(void) {struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return (int64_t)t.tv_sec*1000000000LL+t.tv_nsec;}
static void futex_wake_count(_Atomic int32_t *word,int32_t n) {
    syscall(SYS_futex,(int32_t *)word,FUTEX_WAKE_PRIVATE,n,NULL,NULL,0);
}
static int semaphore_try(object *o) {
    int32_t c=atomic_load_explicit(&o->u.semaphore.count,memory_order_relaxed);
    while(c>0)if(atomic_compare_exchange_weak_explicit(&o->u.semaphore.count,&c,c-1,memory_order_acquire,memory_order_relaxed))return 1;
    return 0;
}
#define FAST_CHUNK 4096u
#define FAST_CHUNKS 4096u
typedef _Atomic(object *) fast_slot;
static _Atomic(fast_slot *) fast_chunks[FAST_CHUNKS];
/* Caller holds kernel_mutex. */
static void fast_handle_set(uint64_t id,object *o) {
    if(id<HANDLE_FIRST_FAST||(id-HANDLE_FIRST_FAST)%8)return;
    uint64_t index=(id-HANDLE_FIRST_FAST)/8;size_t chunk=(size_t)(index/FAST_CHUNK);
    if(chunk>=FAST_CHUNKS)return;
    fast_slot *slots=atomic_load_explicit(&fast_chunks[chunk],memory_order_relaxed);
    if(!slots){
        if(!o)return;
        slots=calloc(FAST_CHUNK,sizeof(*slots));if(!slots)return;
        atomic_store_explicit(&fast_chunks[chunk],slots,memory_order_release);
    }
    atomic_store_explicit(&slots[index%FAST_CHUNK],o,memory_order_release);
}
static object *fast_handle_get(uint64_t id) {
    if(id<HANDLE_FIRST_FAST||(id-HANDLE_FIRST_FAST)%8)return NULL;
    uint64_t index=(id-HANDLE_FIRST_FAST)/8;size_t chunk=(size_t)(index/FAST_CHUNK);
    if(chunk>=FAST_CHUNKS)return NULL;
    fast_slot *slots=atomic_load_explicit(&fast_chunks[chunk],memory_order_acquire);
    return slots?atomic_load_explicit(&slots[index%FAST_CHUNK],memory_order_acquire):NULL;
}
static void notify_waiters(void);
/* Not under kernel_mutex. Returns 0 or a Win32 error. */
static uint32_t semaphore_release(object *o,int32_t amount,int32_t *previous) {
    int32_t c=atomic_load_explicit(&o->u.semaphore.count,memory_order_relaxed);
    do{if(amount>o->u.semaphore.maximum-c)return ERROR_TOO_MANY_POSTS;}
    while(!atomic_compare_exchange_weak_explicit(&o->u.semaphore.count,&c,c+amount,memory_order_seq_cst,memory_order_relaxed));
    if(previous)*previous=c;
    atomic_fetch_add_explicit(&sem_stat_release,1,memory_order_relaxed);
    /* Units that spinning waiters can take need no wakeup: a spinner either takes one or, before it
     * sleeps, registers as a sleeper and checks the count again.  Wake only the excess. */
    if(atomic_load_explicit(&o->u.semaphore.sleepers,memory_order_seq_cst)>0){
        int32_t spinning=atomic_load_explicit(&o->u.semaphore.spinners,memory_order_seq_cst);
        int32_t wake=c+amount-spinning;
        if(wake>amount)wake=amount;
        if(wake>0){
            futex_wake_count(&o->u.semaphore.count,wake);
            atomic_fetch_add_explicit(&sem_stat_wake,1,memory_order_relaxed);
        }
    }
    if(atomic_load_explicit(&o->u.semaphore.multi,memory_order_seq_cst)>0){
        pthread_mutex_lock(&kernel_mutex);notify_waiters();pthread_mutex_unlock(&kernel_mutex);
        atomic_fetch_add_explicit(&sem_stat_multi,1,memory_order_relaxed);
    }
    return 0;
}
/* Not under kernel_mutex. WAIT_OBJECT_0 or WAIT_TIMEOUT. */
static int wfe_usable=1;
static uint32_t semaphore_wait(object *o,uint32_t ms) {
    atomic_fetch_add_explicit(&sem_stat_wait,1,memory_order_relaxed);
    if(semaphore_try(o)){atomic_fetch_add_explicit(&sem_stat_immediate,1,memory_order_relaxed);return 0;}
    if(!ms)return WAIT_TIMEOUT;
    if(semspin_ns>0){
        atomic_fetch_add_explicit(&o->u.semaphore.spinners,1,memory_order_seq_cst);
        int64_t start=mono_now_ns(),now=start;
        for(;;){
            int32_t c;
            __asm__ volatile("ldaxr %w0, [%1]":"=r"(c):"r"(&o->u.semaphore.count):"memory");
            if(c>0){
                __asm__ volatile("clrex":::"memory");
                if(semaphore_try(o)){
                    atomic_fetch_sub_explicit(&o->u.semaphore.spinners,1,memory_order_seq_cst);
                    atomic_fetch_add_explicit(&sem_stat_spin_hit,1,memory_order_relaxed);return 0;
                }
                continue;
            }
            if(__atomic_load_n(&wfe_usable,__ATOMIC_RELAXED)){
                int64_t before=now;
                __asm__ volatile("wfe":::"memory");
                now=mono_now_ns();
                if(now-before>300000)__atomic_store_n(&wfe_usable,0,__ATOMIC_RELAXED);
            }else{
                __asm__ volatile("clrex":::"memory");
                sched_yield();now=mono_now_ns();
            }
            if(now-start>=semspin_ns){__asm__ volatile("clrex":::"memory");break;}
        }
    }
    int32_t was_spinning=semspin_ns>0;
    int64_t deadline=ms==UINT32_MAX?0:mono_now_ns()+(int64_t)ms*1000000LL;
    atomic_fetch_add_explicit(&sem_stat_sleep,1,memory_order_relaxed);
    /* Become a sleeper before stopping to spin: a releaser that skipped its wake because of this
     * spinner then still finds us when we check the count below. */
    atomic_fetch_add_explicit(&o->u.semaphore.sleepers,1,memory_order_seq_cst);
    if(was_spinning)atomic_fetch_sub_explicit(&o->u.semaphore.spinners,1,memory_order_seq_cst);
    atomic_fetch_add_explicit(&sem_sleeping,1,memory_order_relaxed);
    uint32_t result=0;
    for(;;){
        if(semaphore_try(o)){result=0;break;}
        struct timespec rel,*timeout=NULL;
        if(ms!=UINT32_MAX){
            int64_t left=deadline-mono_now_ns();
            if(left<=0){result=WAIT_TIMEOUT;break;}
            rel.tv_sec=left/1000000000LL;rel.tv_nsec=left%1000000000LL;timeout=&rel;
        }
        syscall(SYS_futex,(int32_t *)&o->u.semaphore.count,FUTEX_WAIT_PRIVATE,0,timeout,NULL,0);
    }
    atomic_fetch_sub_explicit(&o->u.semaphore.sleepers,1,memory_order_seq_cst);
    atomic_fetch_sub_explicit(&sem_sleeping,1,memory_order_relaxed);
    return result;
}
/* For prey_sched.c's PREY_SCHED line. */
void win64_kernel_sem_stats(uint64_t out[8]) {
    out[0]=atomic_exchange(&sem_stat_release,0);out[1]=atomic_exchange(&sem_stat_wake,0);
    out[2]=atomic_exchange(&sem_stat_multi,0);out[3]=atomic_exchange(&sem_stat_wait,0);
    out[4]=atomic_exchange(&sem_stat_immediate,0);out[5]=atomic_exchange(&sem_stat_spin_hit,0);
    out[6]=atomic_exchange(&sem_stat_sleep,0);out[7]=(uint64_t)atomic_load(&sem_sleeping);
}
static uint32_t posix_error(int error) {
    switch(error) {
    case ENOENT:return ERROR_FILE_NOT_FOUND; case ENOTDIR:return ERROR_PATH_NOT_FOUND;
    case EACCES:case EPERM:case ELOOP:case EROFS:case EISDIR:return ERROR_ACCESS_DENIED;
    case ENOMEM:case EMFILE:case ENFILE:return ERROR_NOT_ENOUGH_MEMORY;
    case EEXIST:return ERROR_FILE_EXISTS; case ENOTEMPTY:return ERROR_DIR_NOT_EMPTY;
    case ENOSPC:case EDQUOT:return ERROR_DISK_FULL; case ENAMETOOLONG:return ERROR_FILENAME_EXCED_RANGE;
    case EBADF:return ERROR_INVALID_HANDLE; case EINVAL:return ERROR_INVALID_PARAMETER;
    default:return ERROR_INVALID_DATA;
    }
}
static handle **handle_table;
static size_t handle_table_size;
#define HANDLE_FIRST UINT64_C(0xe5e60008)
static handle *find_handle(uint64_t id) {
    if(id<HANDLE_FIRST||(id-HANDLE_FIRST)%8)return NULL;
    uint64_t index=(id-HANDLE_FIRST)/8;
    return index<handle_table_size?handle_table[index]:NULL;
}
static int handle_table_set(uint64_t id,handle *h) {
    uint64_t index=(id-HANDLE_FIRST)/8;
    if(index>=handle_table_size) {
        size_t size=handle_table_size?handle_table_size:4096;
        while(size<=index)size*=2;
        handle **grown=realloc(handle_table,size*sizeof(*grown));if(!grown)return 0;
        memset(grown+handle_table_size,0,(size-handle_table_size)*sizeof(*grown));
        handle_table=grown;handle_table_size=size;
    }
    handle_table[index]=h;return 1;
}
static object *find_name(const char *name) {
    if(name)for(object *o=objects;o;o=o->next)if(o->name && !strcmp(o->name,name))return o;
    return NULL;
}
/* Released semaphore objects are never returned to the allocator (a lock-free caller may still hold
 * the pointer of a handle being closed); they wait in this FIFO and are reused for new semaphores
 * only after SEM_QUARANTINE later releases and only with no thread sleeping or spinning on them.
 * The job system creates ~13 semaphores per second, so without reuse this would grow forever. */
#define SEM_QUARANTINE 4096u
static object *sem_quarantine[SEM_QUARANTINE];
static unsigned sem_q_head,sem_q_count;
static object *new_object(int type,const char *name) {
    object *o=NULL;
    if(type==OBJ_SEMAPHORE&&sem_q_count==SEM_QUARANTINE){
        object *old=sem_quarantine[sem_q_head];
        if(!atomic_load(&old->u.semaphore.sleepers)&&!atomic_load(&old->u.semaphore.spinners)){
            sem_quarantine[sem_q_head]=NULL;sem_q_head=(sem_q_head+1)%SEM_QUARANTINE;--sem_q_count;
            memset(old,0,sizeof(*old));o=old;
        }
    }
    if(!o)o=calloc(1,sizeof(*o)); if(!o)return NULL;
    if(type==OBJ_FILE && name){
        const char *ext=strrchr(name,'.');
        o->u.file.pak=ext && !strcasecmp(ext,".pak");
        if (o->u.file.pak) prey_diag_level_pak(name);
    }
    if(name && !(o->name=strdup(name))) {free(o);return NULL;}
    o->type=type; o->next=objects; objects=o; return o;
}
static void release_object(object *o) {
    if(--o->refs)return;
    object **p=&objects; while(*p!=o)p=&(*p)->next; *p=o->next;
    if(o->type==OBJ_FILE){if(o->u.file.zipped)fp_data_close(&o->u.file.data);else close(o->u.file.fd);}
    if(o->type==OBJ_MAPPING) {close(o->u.mapping.fd);if(o->u.mapping.file)release_object(o->u.mapping.file);}
    if(o->type==OBJ_THREAD && o->u.thread.destroy)o->u.thread.destroy(o->u.thread.payload);
    if(o->type==OBJ_FIND){
        if(o->u.find.cached){pthread_mutex_destroy(&o->u.find.cursor_lock);pc_release(o->u.find.cached);}
        if(o->u.find.directory)closedir(o->u.find.directory);free(o->u.find.pattern);free(o->u.find.archive_folder);}
    if(o->type==OBJ_SEMAPHORE){   /* see fast_handle_get and sem_quarantine */
        free(o->name);o->name=NULL;
        if(sem_q_count<SEM_QUARANTINE){sem_quarantine[(sem_q_head+sem_q_count)%SEM_QUARANTINE]=o;++sem_q_count;}
        return;
    }
    if(o->type==OBJ_IOCP){
        iocp_packet *packet=o->u.iocp.head;
        while(packet){iocp_packet *next=packet->next;free(packet);packet=next;}
        pthread_cond_destroy(&o->u.iocp.wake);
    }
    free(o->name); free(o);
}
static uint64_t new_handle(object *o,uint32_t access,int inherit) {
    handle *h=calloc(1,sizeof(*h));
    if(!h)return error_value(ERROR_NOT_ENOUGH_MEMORY,0);
    if(!handle_table_set(next_handle+8,h)){free(h);return error_value(ERROR_NOT_ENOUGH_MEMORY,0);}
    next_handle+=8; *h=(handle){next_handle,o,access,inherit?1u:0u,handles}; handles=h; ++o->refs;
    if(o->type==OBJ_SEMAPHORE&&(access&2)&&(access&SYNCHRONIZE))fast_handle_set(h->id,o);
    return h->id;
}
static void iocp_forget_port_locked(uint64_t port);
static void iocp_forget_file_locked(uint64_t file);
static int close_handle(uint64_t id) {
    handle *found=find_handle(id);
    if(!found)return (int)error_value(ERROR_INVALID_HANDLE,0);
    if(found->flags&2)return (int)error_value(ERROR_ACCESS_DENIED,0);
    handle **p=&handles; while(*p!=found)p=&(*p)->next;
    *p=found->next; handle_table[(id-HANDLE_FIRST)/8]=NULL;
    if(found->obj->type==OBJ_SEMAPHORE)fast_handle_set(id,NULL);
    if(found->obj->type==OBJ_FILE)iocp_forget_file_locked(id);
    if(found->obj->type==OBJ_IOCP){
        found->obj->u.iocp.closed=1;pthread_cond_broadcast(&found->obj->u.iocp.wake);
        iocp_forget_port_locked(id);
    }
    release_object(found->obj); free(found); return 1;
}
static void store32(uint64_t address,uint32_t value) {memcpy(win64_pointer(address,4,1),&value,4);}
static void store64(uint64_t address,uint64_t value) {memcpy(win64_pointer(address,8,1),&value,8);}

static int utf8_units(const char *text) {
    const unsigned char *p=(const unsigned char *)text;int units=0;
    while(*p) {
        uint32_t cp;unsigned continuation;
        if(*p<0x80){cp=*p++;continuation=0;}
        else if(*p>=0xc2&&*p<=0xdf){cp=*p++&31;continuation=1;}
        else if(*p>=0xe0&&*p<=0xef){cp=*p++&15;continuation=2;}
        else if(*p>=0xf0&&*p<=0xf4){cp=*p++&7;continuation=3;}
        else return -1;
        unsigned count=continuation;
        while(continuation--){if((*p&0xc0)!=0x80)return -1;cp=(cp<<6)|(*p++&63);}
        if((count==1&&cp<0x80)||(count==2&&cp<0x800)||(count==3&&cp<0x10000)||cp>0x10ffff||(cp>=0xd800&&cp<=0xdfff))return -1;
        units+=cp>=0x10000?2:1;
    }
    return units;
}

/* Win64 WCHAR is UTF-16, not host wchar_t. Validate complete surrogate pairs. */
static char *guest_text(uint64_t address,int wide) {
    if(!address)return NULL;
    if(!wide){const char *source=win64_string_a(address);if(utf8_units(source)<0){win64_set_error(ERROR_NO_UNICODE_TRANSLATION);return NULL;}
        char *text=strdup(source);if(!text)win64_set_error(ERROR_NOT_ENOUGH_MEMORY);return text;}
    char *out=malloc(131069); if(!out){win64_set_error(ERROR_NOT_ENOUGH_MEMORY);return NULL;}
    size_t at=0;
    for(size_t i=0;i<32768;++i) {
        uint16_t first;memcpy(&first,win64_pointer(address+i*2,2,0),2);
        if(!first){out[at]=0;return out;}
        uint32_t cp=first;
        if(first>=0xd800 && first<=0xdbff) {
            uint16_t second;
            if(++i>=32768){free(out);win64_set_error(ERROR_NO_UNICODE_TRANSLATION);return NULL;}
            memcpy(&second,win64_pointer(address+i*2,2,0),2);
            if(second<0xdc00 || second>0xdfff){free(out);win64_set_error(ERROR_NO_UNICODE_TRANSLATION);return NULL;}
            cp=0x10000+(((uint32_t)first-0xd800)<<10)+(second-0xdc00);
        } else if(first>=0xdc00 && first<=0xdfff) {free(out);win64_set_error(ERROR_NO_UNICODE_TRANSLATION);return NULL;}
        if(cp<0x80)out[at++]=(char)cp;
        else if(cp<0x800){out[at++]=(char)(0xc0|(cp>>6));out[at++]=(char)(0x80|(cp&63));}
        else if(cp<0x10000){out[at++]=(char)(0xe0|(cp>>12));out[at++]=(char)(0x80|((cp>>6)&63));out[at++]=(char)(0x80|(cp&63));}
        else {out[at++]=(char)(0xf0|(cp>>18));out[at++]=(char)(0x80|((cp>>12)&63));out[at++]=(char)(0x80|((cp>>6)&63));out[at++]=(char)(0x80|(cp&63));}
    }
    free(out);win64_set_error(ERROR_FILENAME_EXCED_RANGE);return NULL;
}
static int security(uint64_t address,int *inherit) {
    *inherit=0;if(!address)return 1;
    const unsigned char *p=win64_pointer(address,24,0);uint32_t length,flag;uint64_t descriptor;
    memcpy(&length,p,4);memcpy(&descriptor,p+8,8);memcpy(&flag,p+16,4);
    if(length!=24){win64_set_error(ERROR_INVALID_PARAMETER);return 0;}
    if(descriptor){win64_set_error(ERROR_NOT_SUPPORTED);return 0;}
    *inherit=flag!=0;return 1;
}
static int valid_object_name(const char *name) {
    if(!name)return 1;
    if(utf8_units(name)>260){win64_set_error(ERROR_FILENAME_EXCED_RANGE);return 0;}
    const char *tail=name;
    if(!strncmp(tail,"Global\\",7))tail+=7;else if(!strncmp(tail,"Local\\",6))tail+=6;
    if(strchr(tail,'\\')){win64_set_error(ERROR_INVALID_NAME);return 0;}return 1;
}
static uint64_t create_sync(int type,uint64_t sec,int32_t a,int32_t b,uint64_t name_ptr,int wide,uint32_t access) {
    int inherit;if(!security(sec,&inherit))return 0;
    char *name=guest_text(name_ptr,wide);if(name_ptr&&!name)return 0;
    if(name&&!*name){free(name);name=NULL;}
    if(!valid_object_name(name)){free(name);return 0;}
    object *o=find_name(name);int exists=o!=NULL;
    if(o && o->type!=type){free(name);return error_value(ERROR_INVALID_HANDLE,0);}
    if(!o) {
        if(type==OBJ_SEMAPHORE && (a<0 || b<=0 || a>b)){free(name);return error_value(ERROR_INVALID_PARAMETER,0);}
        o=new_object(type,name);if(!o){free(name);return error_value(ERROR_NOT_ENOUGH_MEMORY,0);}
        if(type==OBJ_EVENT){o->u.event.manual=a!=0;o->u.event.signaled=b!=0;}
        else if(type==OBJ_SEMAPHORE){o->u.semaphore.count=a;o->u.semaphore.maximum=b;atomic_fetch_add_explicit(&sem_stat_objects,1,memory_order_relaxed);}
        else if(type==OBJ_MUTEX && a){o->u.mutex.owner=pthread_self();o->u.mutex.recursion=1;}
    }
    free(name);uint64_t result=new_handle(o,access,inherit);
    if(!result && !o->refs){o->refs=1;release_object(o);}
    if(result)win64_set_error(exists?ERROR_ALREADY_EXISTS:0);return result;
}
static uint64_t open_named(int type,uint32_t access,int inherit,uint64_t pointer,int wide) {
    if(!pointer)return error_value(ERROR_INVALID_PARAMETER,0);
    char *name=guest_text(pointer,wide);if(!name)return 0;
    if(!*name){free(name);return error_value(ERROR_INVALID_NAME,0);}
    if(!valid_object_name(name)){free(name);return 0;}
    object *o=find_name(name);free(name);
    if(!o)return error_value(ERROR_FILE_NOT_FOUND,0);
    if(o->type!=type)return error_value(ERROR_INVALID_HANDLE,0);
    if(type==OBJ_MAPPING && ((access&0x20) || ((access&2) && o->u.mapping.protection!=4)))
        return error_value(ERROR_ACCESS_DENIED,0);
    return new_handle(o,access,inherit);
}
/* notify_waiters runs on the releasing thread. Mutex ownership belongs to the
 * waiter that was satisfied, which is w->thread, not pthread_self() here. */
static int signaled_for(object *o, pthread_t who) {
    if(o->type==OBJ_EVENT)return o->u.event.signaled;
    if(o->type==OBJ_SEMAPHORE)return atomic_load_explicit(&o->u.semaphore.count,memory_order_seq_cst)>0;
    if(o->type==OBJ_MUTEX)return o->u.mutex.recursion==0 || pthread_equal(o->u.mutex.owner, who);
    return o->u.thread.completed;
}
/* A semaphore unit can be taken by a lock-free waiter between the check and the take: the take
 * reports it (0) and the wait stays pending.  Events, mutexes and threads only change under
 * kernel_mutex, so they cannot fail here. */
static int consume_for(object *o, pthread_t who) {
    if(o->type==OBJ_EVENT){if(!o->u.event.manual)o->u.event.signaled=0;}
    else if(o->type==OBJ_SEMAPHORE)return semaphore_try(o);
    else if(o->type==OBJ_MUTEX){
        if(o->u.mutex.recursion==0 || !pthread_equal(o->u.mutex.owner, who)){o->u.mutex.owner=who;o->u.mutex.recursion=1;}
        else ++o->u.mutex.recursion;
    }
    return 1;
}
static void unconsume_semaphore(object *o) {
    atomic_fetch_add_explicit(&o->u.semaphore.count,1,memory_order_seq_cst);
    if(atomic_load_explicit(&o->u.semaphore.sleepers,memory_order_seq_cst)>0)futex_wake_count(&o->u.semaphore.count,1);
}
static int satisfy_waiter(waiter *w) {
    if(w->done)return 0;
    if(w->all){
        for(unsigned i=0;i<w->count;++i)if(!signaled_for(w->selected[i],w->thread))return 0;
        /* Semaphores first: they are the only takes that can fail; give back what was taken. */
        object *taken[64];unsigned n=0;
        for(unsigned i=0;i<w->count;++i)if(w->selected[i]->type==OBJ_SEMAPHORE){
            if(!semaphore_try(w->selected[i])){for(unsigned j=0;j<n;++j)unconsume_semaphore(taken[j]);return 0;}
            taken[n++]=w->selected[i];
        }
        for(unsigned i=0;i<w->count;++i)if(w->selected[i]->type!=OBJ_SEMAPHORE)consume_for(w->selected[i],w->thread);
        w->result=0;w->done=1;return 1;
    }
    for(unsigned i=0;i<w->count;++i)
        if(signaled_for(w->selected[i],w->thread)&&consume_for(w->selected[i],w->thread)){w->result=i;w->done=1;return 1;}
    return 0;
}
static void notify_waiters(void) {
    /* Complete waits while holding the object lock. A following ResetEvent
     * cannot revoke a wait already satisfied by SetEvent before rescheduling. */
    for(waiter *w=waiters;w;w=w->next)if(satisfy_waiter(w))pthread_cond_signal(w->wake);
}
static uint32_t wait_objects_extra(const uint64_t *ids,unsigned count,int all,uint32_t milliseconds,object *extra) {
    if((!count&&!extra) || count>(extra?63u:64u))return (uint32_t)error_value(ERROR_INVALID_PARAMETER,WAIT_FAILED);
    object *selected[64];unsigned retained=0;uint32_t result=WAIT_FAILED;int multi_counted=0;
    for(unsigned i=0;i<count;++i) {
        handle *h=find_handle(ids[i]);
        if(!h || (h->obj->type!=OBJ_EVENT && h->obj->type!=OBJ_SEMAPHORE && h->obj->type!=OBJ_MUTEX && h->obj->type!=OBJ_THREAD)){win64_set_error(ERROR_INVALID_HANDLE);goto done;}
        if(!(h->access&SYNCHRONIZE)){win64_set_error(ERROR_ACCESS_DENIED);goto done;}
        for(unsigned j=0;j<i;++j)if(ids[j]==ids[i] || selected[j]==h->obj){win64_set_error(ERROR_INVALID_PARAMETER);goto done;}
        selected[i]=h->obj;++selected[i]->refs;++retained;
    }
    if(extra){selected[count++]=extra;++extra->refs;++retained;}
    /* Lock-free ReleaseSemaphore takes kernel_mutex and notifies only while multi > 0. */
    for(unsigned i=0;i<retained;++i)if(selected[i]->type==OBJ_SEMAPHORE)atomic_fetch_add_explicit(&selected[i]->u.semaphore.multi,1,memory_order_seq_cst);
    multi_counted=1;
    /* One monotonic condition variable per waiting thread, created on its first blocking wait. */
    static _Thread_local pthread_cond_t thread_wake;static _Thread_local int thread_wake_ready;
    waiter registration={selected,count,all,0,WAIT_FAILED,NULL,&thread_wake,pthread_self(),(pid_t)syscall(SYS_gettid)};
    if(satisfy_waiter(&registration)){result=registration.result;goto done;}
    if(!milliseconds){result=WAIT_TIMEOUT;goto done;}
    if(!thread_wake_ready){
        if(pthread_cond_init(&thread_wake,&wait_clock)){win64_set_error(ERROR_NOT_ENOUGH_MEMORY);goto done;}
        thread_wake_ready=1;
    }
    registration.next=waiters;waiters=&registration;
    struct timespec deadline;clock_gettime(CLOCK_MONOTONIC,&deadline);
    deadline.tv_sec+=milliseconds/1000;deadline.tv_nsec+=(milliseconds%1000)*1000000L;
    if(deadline.tv_nsec>=1000000000L){++deadline.tv_sec;deadline.tv_nsec-=1000000000L;}
    for(;;) {
        int status=milliseconds==UINT32_MAX?pthread_cond_wait(&thread_wake,&kernel_mutex):pthread_cond_timedwait(&thread_wake,&kernel_mutex,&deadline);
        if(registration.done){result=registration.result;break;}
        if(status==ETIMEDOUT){result=WAIT_TIMEOUT;break;}
        if(status){win64_set_error(ERROR_INVALID_DATA);break;}
    }
    waiter **link=&waiters;while(*link!=&registration)link=&(*link)->next;*link=registration.next;
done:
    for(unsigned i=0;i<retained;++i){
        if(multi_counted&&selected[i]->type==OBJ_SEMAPHORE)atomic_fetch_sub_explicit(&selected[i]->u.semaphore.multi,1,memory_order_seq_cst);
        release_object(selected[i]);
    }
    return result;
}
/* Stall diagnostics (win64_threads.c PREY_STALL): every blocked wait with its objects' state.  Only
 * with the lock free at the moment: a stall inside the kernel lock is itself the answer. */
void win64_kernel_dump_waiters(const char *tag) {
    if(pthread_mutex_trylock(&kernel_mutex)){fprintf(stderr,"PREY_WAITERS %s kernel_mutex=busy\n",tag);return;}
    unsigned n=0;
    for(waiter *w=waiters;w&&n<64;w=w->next,++n) {
        char line[1024];int len=snprintf(line,sizeof line,"PREY_WAITERS %s tid=%d all=%d done=%d objects=",tag,(int)w->tid,w->all,w->done);
        for(unsigned i=0;i<w->count&&len<(int)sizeof line-80;++i) {
            object *o=w->selected[i];
            if(o->type==OBJ_EVENT)len+=snprintf(line+len,sizeof line-(size_t)len,"event:%p:%s%d,",(void *)o,o->u.event.manual?"m":"a",o->u.event.signaled);
            else if(o->type==OBJ_SEMAPHORE)len+=snprintf(line+len,sizeof line-(size_t)len,"sem:%p:%d/%d,",(void *)o,o->u.semaphore.count,o->u.semaphore.maximum);
            else if(o->type==OBJ_MUTEX)len+=snprintf(line+len,sizeof line-(size_t)len,"mutex:%p:%d,",(void *)o,o->u.mutex.recursion);
            else if(o->type==OBJ_THREAD)len+=snprintf(line+len,sizeof line-(size_t)len,"thread:%p:%d,",(void *)o,o->u.thread.completed);
            else len+=snprintf(line+len,sizeof line-(size_t)len,"type%d:%p,",o->type,(void *)o);
            if(o->name)len+=snprintf(line+len,sizeof line-(size_t)len,"(%.40s),",o->name);
        }
        fprintf(stderr,"%s\n",line);
    }
    fprintf(stderr,"PREY_WAITERS %s count=%u fast_sem_sleepers=%d\n",tag,n,(int)atomic_load(&sem_sleeping));
    pthread_mutex_unlock(&kernel_mutex);
}
static uint32_t wait_objects(const uint64_t *ids,unsigned count,int all,uint32_t milliseconds) {
    return wait_objects_extra(ids,count,all,milliseconds,NULL);
}
void *win64_kernel_queue_event_create(void) {
    pthread_once(&kernel_once,initialize);pthread_mutex_lock(&kernel_mutex);
    object *o=new_object(OBJ_EVENT,NULL);
    if(o){o->refs=1;o->u.event.manual=1;}else win64_set_error(ERROR_NOT_ENOUGH_MEMORY);
    pthread_mutex_unlock(&kernel_mutex);return o;
}
void win64_kernel_queue_event_set(void *token,int level) {
    pthread_mutex_lock(&kernel_mutex);object *o=token;o->u.event.signaled=!!level;
    if(level)notify_waiters();pthread_mutex_unlock(&kernel_mutex);
}
void win64_kernel_queue_event_destroy(void *token) {
    pthread_mutex_lock(&kernel_mutex);release_object(token);pthread_mutex_unlock(&kernel_mutex);
}
uint32_t win64_kernel_queue_wait(const uint64_t *ids,unsigned count,void *token,uint32_t milliseconds) {
    pthread_mutex_lock(&kernel_mutex);uint32_t result=wait_objects_extra(ids,count,0,milliseconds,token);
    pthread_mutex_unlock(&kernel_mutex);return result;
}

uint64_t win64_kernel_thread_create(void *payload,void (*destroy)(void *),int inherit,void **token) {
    pthread_once(&kernel_once,initialize);pthread_mutex_lock(&kernel_mutex);
    object *o=new_object(OBJ_THREAD,NULL);uint64_t id=0;
    if(o) {
        o->refs=1;o->u.thread.payload=payload;o->u.thread.destroy=destroy;
        id=new_handle(o,0x1fffff,inherit);
        if(id)*token=o;else{o->u.thread.destroy=NULL;release_object(o);}
    }else win64_set_error(ERROR_NOT_ENOUGH_MEMORY);
    pthread_mutex_unlock(&kernel_mutex);return id;
}
void *win64_kernel_thread_acquire(uint64_t id,uint32_t any_access,void **token) {
    pthread_mutex_lock(&kernel_mutex);handle *h=find_handle(id);void *payload=NULL;
    if(!h || h->obj->type!=OBJ_THREAD)win64_set_error(ERROR_INVALID_HANDLE);
    else if(any_access && !(h->access&any_access))win64_set_error(ERROR_ACCESS_DENIED);
    else{++h->obj->refs;*token=h->obj;payload=h->obj->u.thread.payload;}
    pthread_mutex_unlock(&kernel_mutex);return payload;
}
void win64_kernel_thread_release(void *token) {pthread_mutex_lock(&kernel_mutex);release_object(token);pthread_mutex_unlock(&kernel_mutex);}
void win64_kernel_thread_complete(void *token,uint32_t exit_code) {
    pthread_mutex_lock(&kernel_mutex);object *o=token;o->u.thread.completed=1;o->u.thread.exit_code=exit_code;
    notify_waiters();release_object(o);pthread_mutex_unlock(&kernel_mutex);
}
uint32_t win64_kernel_thread_exit_code(void *token) {
    pthread_mutex_lock(&kernel_mutex);object *o=token;uint32_t value=o->u.thread.completed?o->u.thread.exit_code:259;
    pthread_mutex_unlock(&kernel_mutex);return value;
}
uint64_t win64_kernel_thread_duplicate(void *token,uint32_t access,int inherit) {
    pthread_mutex_lock(&kernel_mutex);uint64_t id=new_handle(token,access,inherit);pthread_mutex_unlock(&kernel_mutex);return id;
}

/* All host paths are relative to one of these opened directories. The final
 * component and every parent are opened without following symlinks. */
typedef struct {int profile,diagnostic;char relative[PATH_MAX];} path_info;
static int prefix(const char *text,const char *start,int insensitive) {
    size_t n=strlen(start);return (insensitive?!strncasecmp(text,start,n):!strncmp(text,start,n)) && (!text[n]||text[n]=='/');
}
int win64_kernel_configure_roots(const char *game,const char *profile) {
    if(!game||!profile||game[0]!='/'||profile[0]!='/')return 0;
    char *game_path=realpath(game,NULL),*profile_path=realpath(profile,NULL);
    /* Public userdata/profile intentionally sits beneath a shared-root installation.
     * Only the profile explicitly selected by Java may use this nested layout. */
    const char *selected_profile=getenv("PREY_PROFILE_DIR");
    int selected=selected_profile&&!strcmp(profile,selected_profile);
    struct stat gs,ps;
    if(!game_path||!profile_path||strlen(game_path)<=1||strlen(profile_path)<=1||
       prefix(game_path,profile_path,0)||(prefix(profile_path,game_path,0)&&!selected)||
       stat(game_path,&gs)||stat(profile_path,&ps)||!S_ISDIR(gs.st_mode)||!S_ISDIR(ps.st_mode)) {
        free(game_path);free(profile_path);return 0;
    }
    pthread_mutex_lock(&kernel_mutex);
    int accepted=!kernel_started&&!roots_configured;
    if(accepted){game_root=game_path;profile_root=profile_path;diagnostics_root=getenv("PREY_PORT_DIR");roots_configured=1;}
    pthread_mutex_unlock(&kernel_mutex);
    if(!accepted){free(game_path);free(profile_path);}return accepted;
}
static uint64_t io_clock(void);
#include "prey_path_cache.inc"

static int translate_path(const char *input,path_info *out,int writing) {
    if(!input || !*input){win64_set_error(ERROR_PATH_NOT_FOUND);return 0;}
    size_t length=strlen(input);if(length>=PATH_MAX){win64_set_error(ERROR_FILENAME_EXCED_RANGE);return 0;}
    char normalized[PATH_MAX];for(size_t i=0;i<=length;++i)normalized[i]=input[i]=='\\'?'/':input[i];
    const char *p=normalized;if(!strncmp(p,"//?/",4))p+=4;
    out->profile=0;
    out->diagnostic=0;
    /* Exact C: names this guest's fixed C-drive current directory. Other
     * drive-relative names and the drive root remain outside this namespace. */
    if(length==2&&(p[0]=='C'||p[0]=='c')&&p[1]==':')p+=2;
    /* CryEngine fopen's %USER% before its pak alias table exists. The folder
     * is the writable profile. A game-tree write of that name stays denied. */
    else if((p[0]=='%')&&(p[1]=='u'||p[1]=='U')&&(p[2]=='s'||p[2]=='S')&&(p[3]=='e'||p[3]=='E')&&(p[4]=='r'||p[4]=='R')&&p[5]=='%'){
        p+=6;if(*p=='/')++p;out->profile=1;
    }
    else if(prefix(p,guest_game,1))p+=strlen(guest_game);
    else if(prefix(p,guest_profile,1)){p+=strlen(guest_profile);out->profile=1;}
    else if(prefix(p,guest_profile_root,1)){p+=strlen(guest_profile_root);out->profile=1;}
    else if(prefix(p,guest_documents,1)){p+=strlen(guest_documents);out->profile=1;}
    else if(prefix(p,profile_root,0)){p+=strlen(profile_root);out->profile=1;}
    else if(prefix(p,game_root,0))p+=strlen(game_root);
    else if(*p=='/' || strchr(p,':')){win64_set_error(ERROR_PATH_NOT_FOUND);return 0;}
    while(*p=='/')++p;
    size_t used=0,depth=0,starts[PATH_MAX/2];
    while(*p) {
        const char *end=strchr(p,'/');size_t n=end?(size_t)(end-p):strlen(p);
        if(n && !(n==1&&p[0]=='.')) {
            if(n==2&&p[0]=='.'&&p[1]=='.') {
                if(!depth){win64_set_error(ERROR_ACCESS_DENIED);return 0;}used=starts[--depth];
            } else {
                if(memchr(p,':',n)){win64_set_error(ERROR_NOT_SUPPORTED);return 0;}
                if(used+n+1>=sizeof(out->relative)){win64_set_error(ERROR_FILENAME_EXCED_RANGE);return 0;}
                starts[depth++]=used;if(used)out->relative[used++]='/';memcpy(out->relative+used,p,n);used+=n;
            }
        }
        if(!end)break;p=end+1;
    }
    out->relative[used]=0;
    if(!out->profile && (prefix(out->relative,"user",1)||!strcasecmp(out->relative,"Game.log"))
       && game_mounted())out->profile=1;
    if (diagnostics_root) {
        const char *rel = out->relative;
        if (!strcasecmp(rel, "Saved Games/Arkane Studios/Prey/Game.log")) {
            strcpy(out->relative, "profile-Game.log");
            out->diagnostic = 1;
        } else if (!strcasecmp(rel, "Game.log") || prefix(rel, "LogBackups", 1) ||
                   !strcasecmp(rel, "prey-append.log")) out->diagnostic = 1;
        if (out->diagnostic) out->profile = 1;
    }
    if(writing && !out->profile){win64_set_error(ERROR_ACCESS_DENIED);return 0;}
    if(!out->profile&&frostpunk_switch_ui&&frostpunk_switch_ui()&&!strcasecmp(out->relative,"templates.idx"))
        strcpy(out->relative,"templates-switch.idx");
    return 1;
}
/* A repeated case-insensitive miss otherwise enumerates every sibling again.
 * Exact physical hits still win, and the archive lookup runs independently.
 * Caller holds kernel_mutex. Parent ctime also detects out-of-band edits. */
static struct component_miss {
    dev_t dev;
    ino_t ino;
    struct timespec changed;
    uint64_t generation;
    char name[NAME_MAX + 1];
} misses[256];
static uint64_t directory_generation = 1;

static struct component_miss *miss_slot(const struct stat *parent, const char *name) {
    uint32_t hash = (uint32_t)parent->st_ino;
    for (const unsigned char *p = (const unsigned char *)name; *p; ++p)
        hash = (hash ^ *p) * 16777619u;
    return &misses[hash % 256];
}

/* QA diagnostic only: bounded fingerprint set, no paths and no positive cache. */
static pthread_once_t io_diag_once = PTHREAD_ONCE_INIT;
static _Atomic int io_diag_on;
static _Atomic uint64_t io_scans, io_repeats, io_unique, io_ns, io_overflow;
static _Atomic uint64_t io_keys[16384];
void prey_io_scan_report(void) {
    if (!io_diag_on) return;
    fprintf(stderr, "PREY_IO_SCAN successful=%" PRIu64 " unique_keys=%" PRIu64 " repeated=%" PRIu64 " total_ms=%.3f overflow=%" PRIu64 " cumulative=1 fingerprint_bits=64\n",
        atomic_load(&io_scans), atomic_load(&io_unique), atomic_load(&io_repeats), atomic_load(&io_ns) / 1e6, atomic_load(&io_overflow));
}
static void io_diag_init(void) {
    char value[PROP_VALUE_MAX] = {0};
    io_diag_on = __system_property_get("debug.prey.iocache_diag", value) > 0 && !strcmp(value, "1");
    if (io_diag_on) atexit(prey_io_scan_report);
}
static uint64_t io_clock(void) {
    struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000000 + t.tv_nsec;
}
static void io_scan_success(int directory, const char *wanted, uint64_t start) {
    atomic_fetch_add_explicit(&io_scans, 1, memory_order_relaxed);
    atomic_fetch_add_explicit(&io_ns, io_clock() - start, memory_order_relaxed);
    struct stat parent;
    if (fstat(directory, &parent)) { atomic_fetch_add(&io_overflow, 1); return; }
    uint64_t key = UINT64_C(1469598103934665603) ^ (uint64_t)parent.st_dev;
    key = (key ^ (uint64_t)parent.st_ino) * UINT64_C(1099511628211);
    for (const unsigned char *p = (const unsigned char *)wanted; *p; ++p)
        key = (key ^ (unsigned char)tolower(*p)) * UINT64_C(1099511628211);
    if (!key) key = 1;
    for (unsigned i = 0; i < 16; ++i) {
        _Atomic uint64_t *slot = &io_keys[(key + i) % 16384];
        uint64_t seen = 0;
        if (atomic_compare_exchange_strong_explicit(slot, &seen, key, memory_order_relaxed, memory_order_relaxed)) {
            atomic_fetch_add_explicit(&io_unique, 1, memory_order_relaxed); return;
        }
        if (seen == key) { atomic_fetch_add_explicit(&io_repeats, 1, memory_order_relaxed); return; }
    }
    atomic_fetch_add_explicit(&io_overflow, 1, memory_order_relaxed);
}
static int resolve_component(int directory,const char *wanted,char actual[NAME_MAX+1]) {
    size_t n=strlen(wanted);if(!n || n>NAME_MAX){errno=ENAMETOOLONG;return 0;}
    struct stat st;
    if(!fstatat(directory,wanted,&st,AT_SYMLINK_NOFOLLOW)){memcpy(actual,wanted,n+1);return 1;}
    struct component_miss *slot = NULL;
    if (bo_misscache && errno == ENOENT && !fstat(directory, &st)) {
        slot = miss_slot(&st, wanted);
        if (slot->generation == directory_generation && slot->dev == st.st_dev &&
            slot->ino == st.st_ino && slot->changed.tv_sec == st.st_ctim.tv_sec &&
            slot->changed.tv_nsec == st.st_ctim.tv_nsec && !strcmp(slot->name, wanted)) {
            errno = ENOENT;
            return 0;
        }
    }
    pthread_once(&io_diag_once, io_diag_init);
    uint64_t scan_start = io_diag_on ? io_clock() : 0;
    int copy = dup(directory);
    if (copy < 0) return 0;
    DIR *entries = fdopendir(copy);
    if (!entries) { int err = errno; close(copy); errno = err; return 0; }
    rewinddir(entries);
    errno = 0;
    struct dirent *entry;int found=0;
    while((entry=readdir(entries)))if(!strcasecmp(entry->d_name,wanted)){strcpy(actual,entry->d_name);found=1;break;}
    int scan_error = errno;
    closedir(entries);
    if (found && io_diag_on) io_scan_success(directory, wanted, scan_start);
    if (!found) {
        if (slot && !scan_error) {
            slot->dev = st.st_dev;
            slot->ino = st.st_ino;
            slot->changed = st.st_ctim;
            slot->generation = directory_generation;
            memcpy(slot->name, wanted, n + 1);
        }
        errno = scan_error ? scan_error : ENOENT;
    }
    return found;
}
static int path_parent(const path_info *path,char basename[NAME_MAX+1]) {
    int fd=open(path->diagnostic ? diagnostics_root : path->profile ? profile_root : game_root,O_RDONLY|O_DIRECTORY|O_CLOEXEC|O_NOFOLLOW);
    if(fd<0){win64_set_error(errno==ENOENT?ERROR_PATH_NOT_FOUND:posix_error(errno));return -1;}
    char relative[PATH_MAX];strcpy(relative,path->relative);char *part=relative;
    if(!*part){strcpy(basename,".");return fd;}
    for(;;) {
        char *slash=strchr(part,'/');if(slash)*slash=0;
        char actual[NAME_MAX+1];
        if(!resolve_component(fd,part,actual)) {
            if(!slash && errno==ENOENT && strlen(part)<=NAME_MAX){strcpy(basename,part);return fd;}
            uint32_t err=slash&&errno==ENOENT?ERROR_PATH_NOT_FOUND:posix_error(errno);close(fd);win64_set_error(err);return -1;
        }
        if(!slash){strcpy(basename,actual);return fd;}
        int next=openat(fd,actual,O_RDONLY|O_DIRECTORY|O_CLOEXEC|O_NOFOLLOW);int saved=errno;close(fd);
        if(next<0){win64_set_error(saved==ENOENT?ERROR_PATH_NOT_FOUND:posix_error(saved));return -1;}
        fd=next;part=slash+1;
    }
}
static int guest_path(uint64_t address,int wide,int writing,path_info *path) {
    char *text=guest_text(address,wide);if(!text){if(!address)win64_set_error(ERROR_INVALID_PARAMETER);return 0;}
    if(!strcmp(text,"C:") || !strcmp(text,"C:/") || !strcmp(text,"C:\\")) {
        int saved_errno=errno;
        fprintf(stderr,"KERNEL_PATH_OBSERVED drive_C=1 separator=%d wide=%d writing=%d\n",text[2]!=0,wide,writing);
        errno=saved_errno;
    }
    int ok=translate_path(text,path,writing);free(text);return ok;
}
/* The caller holds kernel_mutex. The translated path lives on this thread's
 * stack. Shared mutation/overlay state is only consulted on the old path. */
static int content_lookup(const path_info *path,pc_match *m,struct stat *st,int *fd,int mode) {
    *m=(pc_match){0};
    if(!pc_enabled||path->profile)return 0;
    pthread_mutex_unlock(&kernel_mutex);
    int ok=pc_lookup(path,st==NULL,m);
    if(ok&&st&&m->dir){
        /* Unexpected types, stat/open failures and permission races use the
         * old error and share-check ordering. Never open a special file here. */
        ok=!pc_stat(m->dir,m->entry,st)&&(S_ISREG(st->st_mode)||S_ISDIR(st->st_mode));
        if(ok&&fd){
            if((mode&O_NONBLOCK)&&!S_ISREG(st->st_mode))ok=0;
            else {
                /* The name may now refer to a replacement. Check sharing against the opened inode. */
                *fd=openat(m->dir->fd,m->entry->name,mode|O_NONBLOCK|O_CLOEXEC|O_NOFOLLOW);
                ok=*fd>=0&&!fstat(*fd,st)&&(S_ISREG(st->st_mode)||S_ISDIR(st->st_mode));
                if(ok){
                    pc_save_stat(m->entry,st,1);
                    if((mode&O_NONBLOCK)&&!S_ISREG(st->st_mode))ok=0;
                }
                if(!ok&&*fd>=0){close(*fd);*fd=-1;}
            }
        }
        pc_release(m->dir);
        m->dir=NULL;
        m->entry=NULL;
        if(!ok)++pc_fallback;
    }
    pthread_mutex_lock(&kernel_mutex);
    if(m->missing==ERROR_PATH_NOT_FOUND)win64_set_error(m->missing);
    return ok;
}
static int stat_path(const path_info *path,struct stat *st) {
    pc_match m;
    if(content_lookup(path,&m,st,NULL,0)){
        if(!m.missing)return 1;
        if(game_mounted()&&fp_data_stat(path->relative,st))return 1;
        return error_value(m.missing,0);
    }
    char name[NAME_MAX+1];int dir=path_parent(path,name);
    int status=dir<0?-1:fstatat(dir,name,st,AT_SYMLINK_NOFOLLOW);
    int saved=errno;
    if(dir>=0)close(dir);
    if(status){
        int missing=dir<0?win64_get_error()==ERROR_PATH_NOT_FOUND:saved==ENOENT;
        if(missing&&!path->profile&&game_mounted()&&fp_data_stat(path->relative,st))return 1;
        if(dir>=0)win64_set_error(posix_error(saved));
        return 0;
    }
    if(S_ISLNK(st->st_mode)){win64_set_error(ERROR_ACCESS_DENIED);return 0;}return 1;
}
/* Launcher switch "Skip intro videos" (distribution "intro", PORT_SKIP_INTRO -> win64_skip_intro, on
 * unless "0"; debug.prey.skipintro=0/1 overrides it for tests).  The startup playlist 0x180FDBC30
 * (Bethesda and Arkane logos, the Ryzen bumper, the legal screens) opens each movie with BinkOpen,
 * whose CreateFileA comes here.  A file that is not there only logs "<Bink> Failed to open Bink
 * file" + "Couldn't find intro bink movie" and the title comes up without it -- exactly what an
 * install without these files does (the test phone has no ryzen_bumper.bk2).  Only these four
 * names under Videos/ are refused; the menu background, the gender selection and every in-game
 * video stay. */
static int skip_intro_video(const char *relative) {
    static int on=-1;
    if(on<0){
        char value[PROP_VALUE_MAX]={0};
        on=__system_property_get("debug.prey.skipintro",value)>0&&(value[0]=='0'||value[0]=='1')?value[0]=='1':win64_skip_intro!=0;
        fprintf(stderr,"PREY_SKIP_INTRO enabled=%d\n",on);
    }
    if(!on||!relative)return 0;
    const char *base=relative,*dir=NULL;
    for(const char *p=relative;*p;++p)if(*p=='/'||*p=='\\'){dir=base;base=p+1;}
    if(!dir||base-dir!=7||strncasecmp(dir,"videos",6))return 0;
    static const char *const intro[]={"bethesda_logo_anim_white.bk2","arkanelogoanim_redux_1080p2997_st-16lufs.bk2",
                                      "ryzen_bumper.bk2","legalscreens.bk2"};
    for(size_t i=0;i<sizeof intro/sizeof intro[0];++i)if(!strcasecmp(base,intro[i])){
        fprintf(stderr,"PREY_SKIP_INTRO refused=%s\n",relative);
        return 1;
    }
    return 0;
}
/* Protected by kernel_mutex, like the file and find handle tables. Paths are
 * resolved through anchored descriptors, so guest aliases share one entry. */
typedef struct readonly_entry {char path[PATH_MAX];struct readonly_entry *next;} readonly_entry;
static readonly_entry *readonly_overlay;
static int readonly_logged;
static int host_path_at(int fd,const char *name,char out[PATH_MAX]) {
    char link[64];snprintf(link,sizeof(link),"/proc/self/fd/%d",fd);
    ssize_t n=readlink(link,out,PATH_MAX-1);if(n<0)return 0;out[n]=0;
    if(name && strcmp(name,".")) {
        size_t len=strlen(name);if((size_t)n+1+len>=PATH_MAX)return 0;
        out[n++]='/';memcpy(out+n,name,len+1);
    }
    return 1;
}
static int readonly_at(int fd,const char *name) {
    if(!readonly_overlay)return 0;
    char path[PATH_MAX];if(!host_path_at(fd,name,path))return 0;
    for(readonly_entry *e=readonly_overlay;e;e=e->next)if(!strcmp(e->path,path))return 1;
    return 0;
}
static int readonly_set(int fd,const char *name,int enabled) {
    char path[PATH_MAX];if(!host_path_at(fd,name,path))return 0;
    readonly_entry **slot=&readonly_overlay;
    while(*slot&&strcmp((*slot)->path,path))slot=&(*slot)->next;
    if(!enabled){if(*slot){readonly_entry *e=*slot;*slot=e->next;free(e);}return 1;}
    if(*slot)return 1;
    readonly_entry *e=malloc(sizeof(*e));if(!e)return 0;
    strcpy(e->path,path);e->next=readonly_overlay;readonly_overlay=e;
    if(!readonly_logged){char *slash=strrchr(path,'/');if(slash)*slash=0;
        fprintf(stderr,"PREY_ATTR_OVERLAY enabled path=%s\n",path);readonly_logged=1;}
    return 1;
}
static int readonly_path(const path_info *path) {
    if(!readonly_overlay||pc_content(path))return 0;
    char name[NAME_MAX+1];int fd=path_parent(path,name);if(fd<0)return 0;
    int found=readonly_at(fd,name);close(fd);return found;
}
static void readonly_move(const char *from,const char *to) {
    size_t n=strlen(from);
    for(readonly_entry *e=readonly_overlay;e;e=e->next)
        if(!strncmp(e->path,from,n)&&(e->path[n]==0||e->path[n]=='/')) {
            char path[PATH_MAX];int size=snprintf(path,sizeof(path),"%s%s",to,e->path+n);
            if(size>=0&&size<PATH_MAX)strcpy(e->path,path);
        }
}
static uint64_t create_file(CPU *c,int wide,int regular_only) {
    uint32_t desired=(uint32_t)c->rdx,share=(uint32_t)c->r8,disposition=(uint32_t)win64_argument(c,4),flags=(uint32_t)win64_argument(c,5);
    int inherit;if(!security(c->r9,&inherit))return INVALID_HANDLE;
    if(disposition<1||disposition>5 || share&~7u)return error_value(ERROR_INVALID_PARAMETER,INVALID_HANDLE);
    /* FILE_FLAG_NO_BUFFERING (0x20000000) stays on the host page cache.
     * O_DIRECT would reject the game's sector-aligned CryPak reads.
     * FILE_FLAG_OVERLAPPED (0x40000000) is recorded. A later ReadFile may
     * still pass OVERLAPPED on a handle opened without that flag, and a
     * NULL OVERLAPPED pointer stays a synchronous transfer either way. */
    if(flags&~(0x80000000u|0x40000000u|0x20000000u|0x10000000u|0x08000000u|0x02000000u|0x00200000u|0x80u))
        return error_value(ERROR_NOT_SUPPORTED,INVALID_HANDLE);
    int readable=(desired&(GENERIC_READ|GENERIC_ALL|1))!=0,writable=(desired&(GENERIC_WRITE|GENERIC_ALL|2|4))!=0;
    int delete_access=(desired&(GENERIC_ALL|0x10000))!=0;
    if((disposition!=3 && disposition!=4) && !writable)return error_value(ERROR_ACCESS_DENIED,INVALID_HANDLE);
    if(win64_argument(c,6))return error_value(ERROR_NOT_SUPPORTED,INVALID_HANDLE);
    int changing=writable || delete_access || disposition==1 || disposition==2 || disposition==5;
    path_info path;if(!guest_path(c->rcx,wide,changing,&path))return INVALID_HANDLE;
    if(!path.profile&&!changing&&skip_intro_video(path.relative))return error_value(ERROR_FILE_NOT_FOUND,INVALID_HANDLE);
    int retail_asset = !bo_quiet && !path.profile && (!strncasecmp(path.relative,"Localization/",13) ||
        !strcasecmp(path.relative,"GameSDK/Precache/patch.pak"));
    /* Only OPEN_EXISTING and read-only OPEN_ALWAYS reach the content cache.
     * Do the blocking work before committing a handle. Check sharing under
     * kernel_mutex after reacquiring it, including concurrent guest opens. */
    pc_match match;
    char name[NAME_MAX+1];int ready=-1;
    struct stat old={0};
    int read_mode=O_RDONLY|(regular_only?O_NONBLOCK:0)|((flags&0x80000000u)?O_SYNC:0);
    int cached=content_lookup(&path,&match,&old,&ready,read_mode);
    int dir=cached?-1:path_parent(&path,name);
    int existed=cached?ready>=0:dir>=0&&!fstatat(dir,name,&old,AT_SYMLINK_NOFOLLOW);
    int missing=cached?match.missing!=0:dir<0?win64_get_error()==ERROR_PATH_NOT_FOUND:!existed&&errno==ENOENT;
    fp_data_file archived;
    int zipped=0;
    if(missing&&!path.profile&&!changing&&game_mounted()){
        pthread_mutex_unlock(&kernel_mutex);
        zipped=fp_data_open(path.relative,&archived);
        pthread_mutex_lock(&kernel_mutex);
    }
    if(zipped) {
        if(dir>=0)close(dir);
        struct stat *st=&archived.stat;
        for(object *other=objects;other;other=other->next)if(other->type==OBJ_FILE&&other->u.file.dev==st->st_dev&&other->u.file.ino==st->st_ino) {
            if((readable&&!(other->u.file.share&1))||(other->u.file.readable&&!(share&1))) {
                fp_data_close(&archived);return error_value(ERROR_SHARING_VIOLATION,INVALID_HANDLE);
            }
        }
        object *o=new_object(OBJ_FILE,path.relative);if(!o){fp_data_close(&archived);return error_value(ERROR_NOT_ENOUGH_MEMORY,INVALID_HANDLE);}
        o->u.file.fd=archived.fd;o->u.file.readable=readable;o->u.file.share=share;o->u.file.overlapped=(flags&0x40000000u)!=0;
        o->u.file.dev=st->st_dev;o->u.file.ino=st->st_ino;o->u.file.zipped=1;o->u.file.data=archived;o->u.file.pak_size=archived.size;
        uint64_t id=new_handle(o,desired,inherit);if(!id){o->refs=1;release_object(o);return INVALID_HANDLE;}
        if(retail_asset)fprintf(stderr,"PREY_ASSET_OPEN %s zip-size=%lld\n",path.relative,(long long)st->st_size);
        if(disposition==4)win64_set_error(ERROR_ALREADY_EXISTS);return id;
    }
    if(cached&&missing)return error_value(disposition==4&&match.missing==ERROR_FILE_NOT_FOUND?
        ERROR_ACCESS_DENIED:match.missing,INVALID_HANDLE);
    if(!cached&&dir<0)return INVALID_HANDLE;
    if(disposition==4 && !path.profile && !existed){close(dir);return error_value(ERROR_ACCESS_DENIED,INVALID_HANDLE);}
    if(existed && S_ISLNK(old.st_mode)){close(dir);return error_value(ERROR_ACCESS_DENIED,INVALID_HANDLE);}
    if(regular_only&&existed&&!S_ISREG(old.st_mode)){close(dir);return error_value(ERROR_ACCESS_DENIED,INVALID_HANDLE);}
    if(existed && writable && readonly_at(dir,name)){close(dir);return error_value(ERROR_ACCESS_DENIED,INVALID_HANDLE);}
    if(existed)for(object *o=objects;o;o=o->next)if(o->type==OBJ_FILE && o->u.file.dev==old.st_dev && o->u.file.ino==old.st_ino) {
        if((readable&&!(o->u.file.share&1))||(writable&&!(o->u.file.share&2))||(delete_access&&!(o->u.file.share&4))||
           (o->u.file.readable&&!(share&1))||(o->u.file.writable&&!(share&2))||(o->u.file.delete_access&&!(share&4))) {
            close(cached?ready:dir);return error_value(ERROR_SHARING_VIOLATION,INVALID_HANDLE);
        }
    }
    if(existed && S_ISDIR(old.st_mode) && !(flags&0x02000000u)){
        close(cached?ready:dir);return error_value(ERROR_ACCESS_DENIED,INVALID_HANDLE);
    }
    int fd=ready;
    struct stat st=old;
    if(!cached){
        int mode=writable?(readable?O_RDWR:O_WRONLY):O_RDONLY;
        if(regular_only)mode|=O_NONBLOCK; /* A raced-in FIFO must not hold kernel_mutex waiting for a peer. */
        if((desired&4)&&!(desired&(GENERIC_WRITE|GENERIC_ALL|2)))mode|=O_APPEND;
        if(disposition==1)mode|=O_CREAT|O_EXCL;else if(disposition==2)mode|=O_CREAT|O_TRUNC;
        else if(disposition==4 && path.profile)mode|=O_CREAT;else if(disposition==5)mode|=O_TRUNC;
        if(flags&0x80000000u)mode|=O_SYNC;
        /* Android 16 external app storage keeps mode bits: game logs must be g+r for adb's ext_data_rw
         * group (same as native.log in app.c); the app umask drops group bits, hence the fchmod. */
        size_t name_len=strlen(name);
        int game_log=name_len>4 && !strcasecmp(name+name_len-4,".log");
        fd=openat(dir,name,mode|O_CLOEXEC|O_NOFOLLOW,game_log?0660:0600);int saved=errno;close(dir);
        if(fd>=0 && game_log && writable)fchmod(fd,0660); /* also fixes a 0600 Game.log left by older builds */
        if(fd<0){if(retail_asset)fprintf(stderr,"PREY_ASSET_OPEN %s errno=%d\n",path.relative,saved);
            return error_value(regular_only&&saved==ENXIO?ERROR_ACCESS_DENIED:posix_error(saved),INVALID_HANDLE);}
        if (!existed && (mode & O_CREAT)){++directory_generation;pc_changed(&path);}
        if(fstat(fd,&st)){saved=errno;close(fd);return error_value(posix_error(saved),INVALID_HANDLE);}
        if(regular_only&&!S_ISREG(st.st_mode)){close(fd);return error_value(ERROR_ACCESS_DENIED,INVALID_HANDLE);}
    }
    if(retail_asset)fprintf(stderr,"PREY_ASSET_OPEN %s size=%lld\n",path.relative,(long long)st.st_size);
    object *o=new_object(OBJ_FILE,path.relative);if(!o){close(fd);return error_value(ERROR_NOT_ENOUGH_MEMORY,INVALID_HANDLE);}
    if(path.relative[0] && (strstr(path.relative,"save.meta") || strstr(path.relative,".level"))) prey_note_opened_file(fd, path.relative);
    o->u.file.fd=fd;o->u.file.readable=readable;o->u.file.writable=writable;o->u.file.delete_access=delete_access;
    if(cached){o->u.file.cached=1;o->u.file.data.stat=st;}
    if (S_ISREG(st.st_mode)) o->u.file.pak_size = st.st_size;
    o->u.file.share=share;o->u.file.dev=st.st_dev;o->u.file.ino=st.st_ino;o->u.file.overlapped=(flags&0x40000000u)!=0;
    uint64_t id=new_handle(o,desired,inherit);if(!id){o->refs=1;release_object(o);return INVALID_HANDLE;}
    prey_file_trace_fd(fd,writable);
    if(disposition==2||disposition==4)win64_set_error(existed?ERROR_ALREADY_EXISTS:0);return id;
}
static object *file_object(uint64_t id) {
    handle *h=find_handle(id);if(!h||h->obj->type!=OBJ_FILE){win64_set_error(ERROR_INVALID_HANDLE);return NULL;}return h->obj;
}
static int file_stat(object *o,struct stat *st) {
    if(o->u.file.zipped||o->u.file.cached){*st=o->u.file.data.stat;return 0;}return fstat(o->u.file.fd,st);
}
int win64_kernel_crt_stat(uint64_t path,int wide,uint64_t buffer,int size32,int *crt_error) {
    struct stat st;path_info info;memset(&info,0,sizeof(info));memset(&st,0,sizeof(st));
    pthread_once(&kernel_once,initialize);pthread_mutex_lock(&kernel_mutex);
    int ok=guest_path(path,wide,0,&info)&&stat_path(&info,&st);
    uint32_t winerr=ok?0:win64_get_error();
    static unsigned logged;
    if(!bo_quiet&&logged<48){fprintf(stderr,"CRT_STAT wide=%d size32=%d ok=%d error=%u rel=%s mode=0%o size=%lld\n",wide,size32,ok,winerr,info.relative,(unsigned)st.st_mode,(long long)st.st_size);++logged;}
    pthread_mutex_unlock(&kernel_mutex);
    if(!ok){
        int err=winerr==ERROR_ACCESS_DENIED?13:winerr==ERROR_INVALID_PARAMETER||winerr==ERROR_INVALID_NAME?22:winerr==ERROR_NOT_ENOUGH_MEMORY?12:2;
        if(crt_error)*crt_error=err;return -1;
    }
    if(size32 && st.st_size>INT32_MAX){if(crt_error)*crt_error=132;return -1;}
    unsigned short mode=S_ISDIR(st.st_mode)?0x41ff:S_ISREG(st.st_mode)?0x81b6:0x21b6;
    unsigned char raw[56];memset(raw,0,sizeof(raw));
    uint32_t dev=(uint32_t)st.st_dev;uint16_t ino=(uint16_t)st.st_ino;
    uint16_t nlink=st.st_nlink>32767?32767:(uint16_t)st.st_nlink;
    int64_t atime=(int64_t)st.st_atime,mtime=(int64_t)st.st_mtime,ctime=(int64_t)st.st_ctime;
    memcpy(raw+0,&dev,4);memcpy(raw+4,&ino,2);memcpy(raw+6,&mode,2);memcpy(raw+8,&nlink,2);memcpy(raw+16,&dev,4);
    if(size32){
        int32_t sz=(int32_t)st.st_size;memcpy(raw+20,&sz,4);memcpy(raw+24,&atime,8);memcpy(raw+32,&mtime,8);memcpy(raw+40,&ctime,8);
        memcpy(win64_pointer(buffer,48,1),raw,48);
    }else{
        int64_t sz=(int64_t)st.st_size;memcpy(raw+24,&sz,8);memcpy(raw+32,&atime,8);memcpy(raw+40,&mtime,8);memcpy(raw+48,&ctime,8);
        memcpy(win64_pointer(buffer,56,1),raw,56);
    }
    if(crt_error)*crt_error=0;return 0;
}
int win64_kernel_stream_zip_fd(void *token) {
    object *o=token;
    return o&&o->u.file.zipped?o->u.file.fd:-1;
}
int win64_kernel_fd_stat(int fd,struct stat *st) {
    pthread_mutex_lock(&kernel_mutex);
    for(object *o=objects;o;o=o->next)if(o->type==OBJ_FILE&&(o->u.file.zipped||o->u.file.cached)&&o->u.file.fd==fd){
        *st=o->u.file.data.stat;pthread_mutex_unlock(&kernel_mutex);return 0;
    }
    pthread_mutex_unlock(&kernel_mutex);
    return fstat(fd,st);
}
FILE *win64_kernel_stream_file(int fd,void *token,const char *mode) {
    object *o=token;
    if(o&&o->u.file.zipped){FILE *stream=fp_data_stream(&o->u.file.data);if(stream)close(fd);return stream;}
    return fdopen(fd,mode);
}
int win64_kernel_stream_open(uint64_t path,int wide,int writing,int append,int share,int *fd,void **token) {
    /* Append is FILE_APPEND_DATA plus OPEN_ALWAYS: create the profile file,
     * do not truncate, and keep O_APPEND. append==2 also requests GENERIC_READ
     * ("a+"). UCRT fopen shares read and write; share < 0 keeps the older
     * exclusive-write / shared-read default for non-fopen callers. */
    uint64_t stack[8]={0};CPU c={0};uint32_t previous=win64_get_error();int result=0;
    if(share<0)share=(writing||append)?0:1;
    *fd=-1;*token=NULL;c.rcx=path;
    /* writing>1 is r+: read and write an existing file, never create or truncate. */
    c.rdx=append>1?(GENERIC_READ|4u):append?4u:writing>1?(GENERIC_READ|GENERIC_WRITE):writing?GENERIC_WRITE:GENERIC_READ;
    c.r8=(uint32_t)share;
    c.rsp=(uintptr_t)stack;stack[5]=append?4:writing==1?2:3;stack[6]=0x80;
    win64_region_add((uintptr_t)stack,sizeof(stack),0);
    pthread_once(&kernel_once,initialize);pthread_mutex_lock(&kernel_mutex);
    uint64_t id=create_file(&c,wide,1);
    if(id!=INVALID_HANDLE){
        object *o=file_object(id);int duplicate=fcntl(o->u.file.fd,F_DUPFD_CLOEXEC,0);
        if(duplicate>=0){++o->refs;*token=o;*fd=duplicate;}else result=errno==EMFILE||errno==ENFILE?24:12;
        close_handle(id);
    }else{
        switch(win64_get_error()){
        case ERROR_FILE_NOT_FOUND:case ERROR_PATH_NOT_FOUND:result=2;break;
        case ERROR_ACCESS_DENIED:case ERROR_SHARING_VIOLATION:result=13;break;
        case ERROR_NOT_ENOUGH_MEMORY:result=12;break;
        case ERROR_FILENAME_EXCED_RANGE:result=38;break;
        case ERROR_NO_UNICODE_TRANSLATION:result=42;break;
        case ERROR_FILE_EXISTS:case ERROR_ALREADY_EXISTS:result=17;break;
        case ERROR_DISK_FULL:result=28;break;
        default:result=22;break;
        }
    }
    pthread_mutex_unlock(&kernel_mutex);win64_region_remove((uintptr_t)stack);win64_set_error(previous);return result;
}
void win64_kernel_stream_close(void *token) {
    if(!token)return;pthread_mutex_lock(&kernel_mutex);release_object(token);pthread_mutex_unlock(&kernel_mutex);
}
static uint32_t file_attributes(const struct stat *st,int overlay) {
    uint32_t a=S_ISDIR(st->st_mode)?0x10u:0;if(overlay||!(st->st_mode&S_IWUSR))a|=1;return a?a:0x80u;
}
static uint64_t file_time(struct timespec t) {return UINT64_C(116444736000000000)+(uint64_t)t.tv_sec*10000000u+(uint64_t)t.tv_nsec/100;}
static void put32(unsigned char *p,size_t off,uint32_t value){memcpy(p+off,&value,4);}
static void put64(unsigned char *p,size_t off,uint64_t value){memcpy(p+off,&value,8);}
static void stat_times(unsigned char *p,size_t off,const struct stat *st) {
    /* Filesystems need not supply a creation time. Zero represents unavailable
     * birth time; POSIX metadata-change time is not mislabeled as creation. */
    put64(p,off,0);put64(p,off+8,file_time(st->st_atim));put64(p,off+16,file_time(st->st_mtim));
}
/* Windows SDK 10.0.26100.0 minwinbase.h: DWORD-aligned, no host wchar_t.
 * The obsolete Mac-only fields shown in some web renderings are absent. */
typedef struct {uint32_t fields[11];uint16_t filename[260],alternate[14];} find_data_w;
typedef struct {uint32_t fields[11];char filename[260],alternate[14];} find_data_a;
_Static_assert(sizeof(find_data_w)==592,"Win64 WIN32_FIND_DATAW ABI");
_Static_assert(sizeof(find_data_a)==320,"Win64 WIN32_FIND_DATAA ABI");
static int encode_find_name(unsigned char *out,const char *name,int wide) {
    int units=utf8_units(name);if(units<0){win64_set_error(ERROR_NO_UNICODE_TRANSLATION);return 0;}
    if(!wide){size_t n=strlen(name);if(n>=260){win64_set_error(ERROR_FILENAME_EXCED_RANGE);return 0;}memcpy(out,name,n+1);return 1;}
    if(units>=260){win64_set_error(ERROR_FILENAME_EXCED_RANGE);return 0;}
    const unsigned char *p=(const unsigned char *)name;size_t used=0;
    while(*p) {
        uint32_t cp;unsigned count;
        if(*p<0x80){cp=*p++;count=0;}else if(*p<0xe0){cp=*p++&31;count=1;}
        else if(*p<0xf0){cp=*p++&15;count=2;}else{cp=*p++&7;count=3;}
        while(count--)cp=(cp<<6)|(*p++&63);
        if(cp>=0x10000){uint16_t high=(uint16_t)(0xd800+((cp-0x10000)>>10));memcpy(out+used,&high,2);used+=2;cp=0xdc00+((cp-0x10000)&1023);}
        uint16_t ch=(uint16_t)cp;memcpy(out+used,&ch,2);used+=2;
    }
    uint16_t zero=0;memcpy(out+used,&zero,2);return 1;
}
static int write_crt_find(uint64_t output,const char *name,const struct stat *st,int wide,int overlay) {
    /* __finddata64_t is 300 bytes; __wfinddata64_t is 560 (wchar_t name[260]). */
    unsigned char data[560];memset(data,0,sizeof(data));
    uint32_t attrib=file_attributes(st,overlay);
    int64_t accessed=(int64_t)st->st_atime,written=(int64_t)st->st_mtime;
    int64_t bytes=S_ISDIR(st->st_mode)?0:(int64_t)st->st_size;
    memcpy(data+0,&attrib,4);memcpy(data+8,&written,8);memcpy(data+16,&accessed,8);memcpy(data+24,&written,8);memcpy(data+32,&bytes,8);
    size_t out_bytes=300;
    if(wide){
        if(!encode_find_name(data+40,name,1))return 0;
        out_bytes=560;
    }else{
        size_t n=strlen(name);if(n>=260){win64_set_error(ERROR_FILENAME_EXCED_RANGE);return 0;}
        memcpy(data+40,name,n+1);
    }
    memcpy(win64_pointer(output,out_bytes,1),data,out_bytes);return 1;
}
static int fold_equal(unsigned char a,unsigned char b) {
    if(a>='A'&&a<='Z')a=(unsigned char)(a-'A'+'a');
    if(b>='A'&&b<='Z')b=(unsigned char)(b-'A'+'a');
    return a==b;
}
/* One-star backtrack. Patterns are a single path component, so this stays linear. */
static int glob_match(const char *pat,const char *text,int sensitive) {
    const char *star=NULL,*mark=NULL;
    while(*text) {
        unsigned char p=(unsigned char)*pat,t=(unsigned char)*text;
        if(p=='*'){star=pat++;mark=text;continue;}
        if(p=='?'||(sensitive?p==t:fold_equal(p,t))){++pat;++text;continue;}
        if(!star)return 0;
        pat=star+1;text=++mark;
    }
    while(*pat=='*')++pat;
    return !*pat;
}
static int find_name_ok(object *o,const char *name) {
    const char *pat=o->u.find.pattern;
    if(!strpbrk(pat,"*?"))return o->u.find.sensitive?strcmp(name,pat)==0:strcasecmp(name,pat)==0;
    return glob_match(pat,name,o->u.find.sensitive);
}
static int find_step(object *o,uint64_t output,int wide,int first,int crt) {
    struct dirent *entry;char archive_name[NAME_MAX+1];
    for(;;) {
        struct stat st;const char *name;int archived=0;
        pc_entry *item=o->u.find.cursor;
        errno=0;entry=o->u.find.physical_done||item?NULL:readdir(o->u.find.directory);
        if(item){
            name=item->name;
            o->u.find.cursor=item->next;
            o->u.find.physical_done=!item->next;
        }else if(!entry){if(errno){win64_set_error(posix_error(errno));return 0;}o->u.find.physical_done=1;
            if(!o->u.find.archive_folder||!fp_data_next(o->u.find.archive_folder,&o->u.find.zip_cursor,archive_name,sizeof(archive_name),&st)){win64_set_error(first?ERROR_FILE_NOT_FOUND:18);return 0;}
            char actual[NAME_MAX+1];
            if(o->u.find.cached&&pc_find(o->u.find.cached,archive_name))continue;
            if(o->u.find.directory&&resolve_component(dirfd(o->u.find.directory),archive_name,actual))continue;
            name=archive_name;archived=1;
        }else name=entry->d_name;
        if(!strcmp(name,"..")&&!o->u.find.parent)continue;
        if(!o->u.find.all && !find_name_ok(o,name))continue;
        if(!archived&&(item?pc_stat(o->u.find.cached,item,&st):fstatat(dirfd(o->u.find.directory),name,&st,AT_SYMLINK_NOFOLLOW))) {
            if(errno==ENOENT)continue;win64_set_error(posix_error(errno));return 0;
        }
        if(S_ISLNK(st.st_mode)){win64_set_error(ERROR_NOT_SUPPORTED);return 0;}
        if(o->u.find.directories&&!S_ISDIR(st.st_mode))continue;
        int overlay=!archived&&!item&&readonly_at(dirfd(o->u.find.directory),name);
        if(crt){if(!write_crt_find(output,name,&st,wide,overlay))return 0;return 1;}
        unsigned char data[592]={0};put32(data,0,file_attributes(&st,overlay));stat_times(data,4,&st);
        uint64_t bytes=S_ISDIR(st.st_mode)?0:(uint64_t)st.st_size;
        put32(data,28,(uint32_t)(bytes>>32));put32(data,32,(uint32_t)bytes);
        if(!encode_find_name(data+44,name,wide))return 0;
        memcpy(win64_pointer(output,wide?sizeof(find_data_w):sizeof(find_data_a),1),data,wide?sizeof(find_data_w):sizeof(find_data_a));return 1;
    }
}
static int find_next(object *o,uint64_t output,int wide,int first,int crt) {
    if(!o->u.find.cached)return find_step(o,output,wide,first,crt);
    /* FindClose may race the unlocked stat. The first call precedes publication. */
    if(!first)++o->refs;
    pthread_mutex_unlock(&kernel_mutex);
    pthread_mutex_lock(&o->u.find.cursor_lock);
    int ok=find_step(o,output,wide,first,crt);
    pthread_mutex_unlock(&o->u.find.cursor_lock);
    pthread_mutex_lock(&kernel_mutex);
    if(!first)release_object(o);
    return ok;
}
static uint64_t find_first(CPU *c,int wide,int extended,int crt) {
    uint64_t output=extended?c->r8:c->rdx;uint32_t info=extended?(uint32_t)c->rdx:0;
    uint32_t search=extended?(uint32_t)c->r9:0,flags=extended?(uint32_t)win64_argument(c,5):0;
    if(info>1||search>1||(extended&&win64_argument(c,4))||(flags&~3u))return error_value(ERROR_NOT_SUPPORTED,INVALID_HANDLE);
    char *text=guest_text(c->rcx,wide);if(!text)return INVALID_HANDLE;
    size_t length=strlen(text);
    if(!length||text[length-1]=='/'||text[length-1]=='\\'){free(text);return error_value(ERROR_INVALID_NAME,INVALID_HANDLE);}
    for(char *p=text;*p;++p)if(*p=='\\')*p='/';
    char *slash=strrchr(text,'/'),*pattern=slash?slash+1:text;int all=!strcmp(pattern,"*")||!strcmp(pattern,"*.*");
    if(!*pattern||!strcmp(pattern,".")||!strcmp(pattern,"..")){free(text);return error_value(ERROR_ACCESS_DENIED,INVALID_HANDLE);}
    if(!all&&(strpbrk(pattern,"<>\"")!=NULL)){free(text);return error_value(ERROR_NOT_SUPPORTED,INVALID_HANDLE);}
    char *saved_pattern=strdup(pattern);if(!saved_pattern){free(text);return error_value(ERROR_NOT_ENOUGH_MEMORY,INVALID_HANDLE);}
    if(slash)*slash=0;
    path_info path;int translated=translate_path(slash?text:".",&path,0);free(text);
    if(!translated){free(saved_pattern);return INVALID_HANDLE;}
    if(strpbrk(path.relative,"*?<>\"")){free(saved_pattern);return error_value(ERROR_NOT_SUPPORTED,INVALID_HANDLE);}
    pc_match match;
    int cached=content_lookup(&path,&match,NULL,NULL,0);
    char basename[NAME_MAX+1];int parent=cached?-1:path_parent(&path,basename);
    int fd=-1;
    if(parent>=0){
        fd=openat(parent,basename,O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);
        int saved=errno;close(parent);
        if(fd<0)win64_set_error(saved==ENOENT?ERROR_PATH_NOT_FOUND:posix_error(saved));
    }
    struct stat virtual_dir;
    int archived=!path.profile&&game_mounted()&&fp_data_stat(path.relative,&virtual_dir)&&S_ISDIR(virtual_dir.st_mode);
    if(!match.dir&&fd<0&&(!archived||win64_get_error()!=ERROR_PATH_NOT_FOUND)){free(saved_pattern);return INVALID_HANDLE;}
    DIR *directory=fd>=0?fdopendir(fd):NULL;
    if(fd>=0&&!directory){int saved=errno;close(fd);free(saved_pattern);return error_value(posix_error(saved),INVALID_HANDLE);}
    object *o=new_object(OBJ_FIND,NULL);
    if(!o){pc_release(match.dir);if(directory)closedir(directory);free(saved_pattern);return error_value(ERROR_NOT_ENOUGH_MEMORY,INVALID_HANDLE);}
    if(match.dir){
        pthread_mutex_init(&o->u.find.cursor_lock,NULL);
        o->u.find.cached=match.dir;
        o->u.find.cursor=match.dir->first;
    }
    o->u.find.physical_done=!directory&&!o->u.find.cursor;
    o->u.find.directory=directory;o->u.find.pattern=saved_pattern;o->u.find.all=all;o->u.find.directories=search==1;
    o->u.find.sensitive=(flags&1)!=0;o->u.find.parent=*path.relative!=0;
    if(archived && !(o->u.find.archive_folder=strdup(path.relative))){
        o->refs=1;release_object(o);return error_value(ERROR_NOT_ENOUGH_MEMORY,INVALID_HANDLE);
    }
    if(!find_next(o,output,wide,1,crt)){o->refs=1;release_object(o);return INVALID_HANDLE;}
    uint64_t id=new_handle(o,0,0);if(!id){o->refs=1;release_object(o);return INVALID_HANDLE;}return id;
}
void win64_stdio_set_errno(int value);
static int crt_find_errno(uint32_t err) {
    if(err==ERROR_FILE_NOT_FOUND||err==ERROR_PATH_NOT_FOUND||err==18)return 2;
    if(err==ERROR_ACCESS_DENIED||err==ERROR_SHARING_VIOLATION)return 13;
    if(err==ERROR_NOT_ENOUGH_MEMORY)return 12;
    return 22;
}
int win64_kernel_crt_find(CPU *c,const char *name) {
    pthread_once(&kernel_once,initialize);pthread_mutex_lock(&kernel_mutex);
    if(!strcmp(name,"_findclose")) {
        int ok=c->rcx!=INVALID_HANDLE&&find_handle(c->rcx)&&close_handle(c->rcx);
        win64_stdio_set_errno(ok?0:9);c->rax=ok?0:INVALID_HANDLE;pthread_mutex_unlock(&kernel_mutex);return 1;
    }
    if(!strcmp(name,"_findnext64")||!strcmp(name,"_wfindnext64")) {
        int wide=name[1]=='w';
        handle *h=find_handle(c->rcx);
        if(!h||h->obj->type!=OBJ_FIND){win64_stdio_set_errno(9);c->rax=INVALID_HANDLE;pthread_mutex_unlock(&kernel_mutex);return 1;}
        int more=find_next(h->obj,c->rdx,wide,0,1);
        win64_stdio_set_errno(more?0:crt_find_errno(win64_get_error()));c->rax=more?0:INVALID_HANDLE;pthread_mutex_unlock(&kernel_mutex);return 1;
    }
    if(!strcmp(name,"_findfirst64")||!strcmp(name,"_wfindfirst64")) {
        int wide=name[1]=='w';
        char *spec=guest_text(c->rcx,wide);uint64_t id=find_first(c,wide,0,1);static unsigned logged;
        if(!bo_quiet&&logged<16){fprintf(stderr,"CRT_FIND spec=%s result=0x%" PRIx64 " error=%u\n",spec?spec:"?",id,id==INVALID_HANDLE?win64_get_error():0);++logged;}
        free(spec);
        if(id==INVALID_HANDLE){win64_stdio_set_errno(crt_find_errno(win64_get_error()));c->rax=INVALID_HANDLE;}
        else{win64_stdio_set_errno(0);c->rax=id;}
        pthread_mutex_unlock(&kernel_mutex);return 1;
    }
    pthread_mutex_unlock(&kernel_mutex);return 0;
}
static uint64_t move_file(uint64_t source,uint64_t destination,int wide) {
    path_info from,to;if(!guest_path(source,wide,1,&from)||!guest_path(destination,wide,1,&to))return 0;
    if(!*from.relative||!*to.relative)return error_value(ERROR_ACCESS_DENIED,0);
    char old_name[NAME_MAX+1],new_name[NAME_MAX+1];int old_parent=path_parent(&from,old_name);if(old_parent<0)return 0;
    int new_parent=path_parent(&to,new_name);if(new_parent<0){close(old_parent);return 0;}
    struct stat old,target;int status=fstatat(old_parent,old_name,&old,AT_SYMLINK_NOFOLLOW),saved=errno;
    if(status){close(old_parent);close(new_parent);return error_value(posix_error(saved),0);}
    if(S_ISLNK(old.st_mode)){close(old_parent);close(new_parent);return error_value(ERROR_ACCESS_DENIED,0);}
    for(object *o=objects;o;o=o->next)if(o->type==OBJ_FILE&&o->u.file.dev==old.st_dev&&o->u.file.ino==old.st_ino&&!(o->u.file.share&4)) {
        close(old_parent);close(new_parent);return error_value(ERROR_SHARING_VIOLATION,0);
    }
    int exists=!fstatat(new_parent,new_name,&target,AT_SYMLINK_NOFOLLOW);
    if(exists) {
        struct stat a,b;const char *literal=strrchr(to.relative,'/');literal=literal?literal+1:to.relative;
        int case_rename=old.st_dev==target.st_dev&&old.st_ino==target.st_ino&&strcmp(old_name,literal)&&!strcasecmp(old_name,literal)&&
            !fstat(old_parent,&a)&&!fstat(new_parent,&b)&&a.st_dev==b.st_dev&&a.st_ino==b.st_ino;
        if(!case_rename){close(old_parent);close(new_parent);return error_value(S_ISLNK(target.st_mode)?ERROR_ACCESS_DENIED:ERROR_ALREADY_EXISTS,0);}
        strcpy(new_name,literal);
    }
    char old_host[PATH_MAX],new_host[PATH_MAX];
    int overlay_paths=host_path_at(old_parent,old_name,old_host)&&host_path_at(new_parent,new_name,new_host);
    status=(int)syscall(SYS_renameat2,old_parent,old_name,new_parent,new_name,1u);saved=errno;
    if (!status){++directory_generation;pc_changed(&from);pc_changed(&to);if(overlay_paths)readonly_move(old_host,new_host);}
    close(old_parent);close(new_parent);
    if(status)return error_value(saved==EEXIST?ERROR_ALREADY_EXISTS:saved==EXDEV||saved==ENOSYS?ERROR_NOT_SUPPORTED:posix_error(saved),0);return 1;
}
static int copy_sharing_denied(dev_t dev,ino_t ino,int readable,int writable,uint32_t share) {
    for(object *o=objects;o;o=o->next)if(o->type==OBJ_FILE&&o->u.file.dev==dev&&o->u.file.ino==ino) {
        if((readable&&!(o->u.file.share&1))||(writable&&!(o->u.file.share&2))||
           (o->u.file.readable&&!(share&1))||(o->u.file.writable&&!(share&2))||(o->u.file.delete_access&&!(share&4)))
            return 1;
    }
    return 0;
}
static int copy_bytes(int in_fd,int out_fd,off_t start,off_t size) {
    off_t off=start,end=start+size;
    while(off<end) {
        ssize_t n=sendfile(out_fd,in_fd,&off,(size_t)(end-off));
        if(n<0){if(errno==EINTR)continue;if(errno==EINVAL||errno==ENOSYS||errno==EXDEV)break;return -1;}
        if(!n)break;
    }
    char buf[8192];
    while(off<end) {
        size_t count=(size_t)(end-off);if(count>sizeof(buf))count=sizeof(buf);
        ssize_t n;do{n=pread(in_fd,buf,count,off);}while(n<0&&errno==EINTR);
        if(n<=0){if(!n)errno=EIO;return -1;}
        ssize_t done=0;while(done<n){ssize_t w;do{w=write(out_fd,buf+done,(size_t)(n-done));}while(w<0&&errno==EINTR);if(w<=0)return -1;done+=w;}
        off+=n;
    }
    return 0;
}
static uint64_t copy_file(uint64_t existing,uint64_t new_name,int fail_if_exists,int wide) {
    path_info from,to;memset(&from,0,sizeof(from));memset(&to,0,sizeof(to));
    int ok=0,in_fd=-1,dst_parent=-1,saved;
    off_t offset=0;
    if(!guest_path(existing,wide,0,&from)||!guest_path(new_name,wide,1,&to))goto logged;
    if(!*from.relative||!*to.relative){win64_set_error(ERROR_ACCESS_DENIED);goto logged;}
    char src_name[NAME_MAX+1],dst_name[NAME_MAX+1];
    struct stat src,dst;
    pc_match match;
    int cached=content_lookup(&from,&match,&src,&in_fd,O_RDONLY|O_NONBLOCK);
    if(cached&&match.missing){
        if(!game_mounted()||!fp_data_stat(from.relative,&src)){win64_set_error(match.missing);goto logged;}
    }else if(!cached&&!stat_path(&from,&src))goto logged;
    if(!S_ISREG(src.st_mode)){win64_set_error(ERROR_ACCESS_DENIED);goto logged;}
    int src_parent=cached?-1:path_parent(&from,src_name);
    if(src_parent>=0){
        in_fd=openat(src_parent,src_name,O_RDONLY|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK);
        saved=errno;close(src_parent);
        if(in_fd<0&&saved!=ENOENT){win64_set_error(posix_error(saved));goto logged;}
    } else if(!cached&&win64_get_error()!=ERROR_PATH_NOT_FOUND)goto logged;
    if(in_fd<0){
        fp_data_file entry;
        if(from.profile||!game_mounted()||!fp_data_open(from.relative,&entry)){
            win64_set_error(ERROR_FILE_NOT_FOUND);goto logged;
        }
        in_fd=entry.fd;offset=(off_t)entry.offset;src=entry.stat;
    } else if(!cached&&(fstat(in_fd,&src)||!S_ISREG(src.st_mode))){win64_set_error(ERROR_ACCESS_DENIED);goto logged;}
    if(copy_sharing_denied(src.st_dev,src.st_ino,1,0,1)){win64_set_error(ERROR_SHARING_VIOLATION);goto logged;}
    dst_parent=path_parent(&to,dst_name);if(dst_parent<0)goto logged;
    int dst_exists=!fstatat(dst_parent,dst_name,&dst,AT_SYMLINK_NOFOLLOW);
    if(dst_exists) {
        if(S_ISLNK(dst.st_mode)||!S_ISREG(dst.st_mode)){win64_set_error(ERROR_ACCESS_DENIED);goto logged;}
        if(fail_if_exists){win64_set_error(ERROR_FILE_EXISTS);goto logged;}
        if(src.st_dev==dst.st_dev&&src.st_ino==dst.st_ino){win64_set_error(ERROR_SHARING_VIOLATION);goto logged;}
        if(copy_sharing_denied(dst.st_dev,dst.st_ino,0,1,0)){win64_set_error(ERROR_SHARING_VIOLATION);goto logged;}
    }
    int out_flags=O_WRONLY|O_CREAT|O_CLOEXEC|O_NOFOLLOW|(fail_if_exists?O_EXCL:O_TRUNC);
    int out_fd=openat(dst_parent,dst_name,out_flags,0600);saved=errno;
    if(out_fd<0){win64_set_error(posix_error(saved));goto logged;}
    if (!dst_exists) ++directory_generation;
    pc_changed(&to);
    pthread_mutex_unlock(&kernel_mutex);
    int copied=copy_bytes(in_fd,out_fd,offset,src.st_size);saved=errno;
    pthread_mutex_lock(&kernel_mutex);
    close(out_fd);
    if(copied){win64_set_error(posix_error(saved));goto logged;}
    win64_set_error(0);ok=1;
logged:
    if(in_fd>=0)close(in_fd);
    if(dst_parent>=0)close(dst_parent);
    static unsigned logged;
    if(logged<16){fprintf(stderr,"COPY_FILE ok=%d error=%u fail=%d from=%s%s to=%s%s\n",ok,win64_get_error(),fail_if_exists,from.profile?"P:":"G:",from.relative,to.profile?"P:":"G:",to.relative);++logged;}
    return ok;
}
static uint64_t create_mapping(CPU *c,int wide) {
    uint32_t protection=(uint32_t)c->r8;int inherit;
    if(!security(c->rdx,&inherit))return 0;
    char *name=guest_text(win64_argument(c,5),wide);if(win64_argument(c,5)&&!name)return 0;
    if(name&&!*name){free(name);name=NULL;}
    if(!valid_object_name(name)){free(name);return 0;}
    object *o=find_name(name);
    if(o){free(name);if(o->type!=OBJ_MAPPING)return error_value(ERROR_INVALID_HANDLE,0);uint64_t h=new_handle(o,0xf001f,inherit);if(h)win64_set_error(ERROR_ALREADY_EXISTS);return h;}
    uint32_t base=protection&255;
    if((protection&~0x080000ffu)||(base!=2&&base!=4&&base!=8)){free(name);return error_value(ERROR_NOT_SUPPORTED,0);}
    uint64_t bytes=((uint64_t)(uint32_t)c->r9<<32)|(uint32_t)win64_argument(c,4);
    if(bytes>INT64_MAX){free(name);return error_value(ERROR_INVALID_PARAMETER,0);}
    object *file=NULL;int fd=-1;
    if(c->rcx==INVALID_HANDLE) {
        if(!bytes){free(name);return error_value(ERROR_INVALID_PARAMETER,0);}
        fd=memfd_create("frostpunk-guest-mapping",MFD_CLOEXEC);
        if(fd>=0 && ftruncate(fd,(off_t)bytes)){int saved=errno;close(fd);fd=-1;errno=saved;}
    } else {
        file=file_object(c->rcx);if(!file){free(name);return 0;}
        if(!file->u.file.readable || (base==4&&!file->u.file.writable)){free(name);return error_value(ERROR_ACCESS_DENIED,0);}
        struct stat st;
        if(file->u.file.zipped)st=file->u.file.data.stat;
        else if(fstat(file->u.file.fd,&st)){free(name);return error_value(posix_error(errno),0);}
        if(!bytes)bytes=(uint64_t)st.st_size;
        if(!bytes){free(name);return error_value(1006,0);}
        if(bytes>(uint64_t)st.st_size && (!file->u.file.writable || ftruncate(file->u.file.fd,(off_t)bytes))) {
            free(name);return error_value(file->u.file.writable?posix_error(errno):ERROR_ACCESS_DENIED,0);
        }
        fd=dup(file->u.file.fd);
    }
    if(fd<0){free(name);return error_value(posix_error(errno),0);}
    o=new_object(OBJ_MAPPING,name);free(name);if(!o){close(fd);return error_value(ERROR_NOT_ENOUGH_MEMORY,0);}
    o->u.mapping.fd=fd;o->u.mapping.bytes=bytes;o->u.mapping.protection=base;o->u.mapping.file=file;if(file)++file->refs;
    uint64_t id=new_handle(o,0xf001f,inherit);if(!id){o->refs=1;release_object(o);}else win64_set_error(0);return id;
}
static uint64_t map_view(CPU *c,int extended) {
    handle *h=find_handle(c->rcx);if(!h||h->obj->type!=OBJ_MAPPING)return error_value(ERROR_INVALID_HANDLE,0);
    uint32_t access=(uint32_t)c->rdx;object *o=h->obj;
    if(access&~0xf001fu)return error_value(ERROR_NOT_SUPPORTED,0);
    int copying=(access&1)!=0 && !(access&2),writing=(access&2)!=0;
    if(!(access&7))return error_value(ERROR_INVALID_PARAMETER,0);
    if(writing && (o->u.mapping.protection!=4 || !(h->access&2)))return error_value(ERROR_ACCESS_DENIED,0);
    if(!writing && !(h->access&4) && !(copying&&(h->access&1)))return error_value(ERROR_ACCESS_DENIED,0);
    uint64_t offset=((uint64_t)(uint32_t)c->r8<<32)|(uint32_t)c->r9;
    uint64_t bytes=win64_argument(c,4),requested=extended?win64_argument(c,5):0;
    if(offset&0xffff || requested&0xffff)return error_value(ERROR_MAPPED_ALIGNMENT,0);
    if(offset>=o->u.mapping.bytes)return error_value(ERROR_INVALID_PARAMETER,0);
    if(!bytes)bytes=o->u.mapping.bytes-offset;
    if(bytes>o->u.mapping.bytes-offset || bytes>SIZE_MAX)return error_value(ERROR_INVALID_PARAMETER,0);
    int prot=PROT_READ|((writing||copying)?PROT_WRITE:0);
    void *native_base=NULL;size_t native_bytes=(size_t)bytes;
    void *base=o->u.mapping.file&&o->u.mapping.file->u.file.zipped
        ?fp_data_map(&o->u.mapping.file->u.file.data,offset,(size_t)bytes,prot,(void *)(uintptr_t)requested,&native_base,&native_bytes)
        :mmap((void *)(uintptr_t)requested,(size_t)bytes,prot,copying?MAP_PRIVATE:MAP_SHARED,o->u.mapping.fd,(off_t)offset);
    if(base==MAP_FAILED)return error_value(posix_error(errno),0);
    if(!native_base)native_base=base;
    if(requested && (uint64_t)(uintptr_t)base!=requested){munmap(native_base,native_bytes);return error_value(ERROR_INVALID_PARAMETER,0);}
    view *v=malloc(sizeof(*v));if(!v){munmap(native_base,native_bytes);return error_value(ERROR_NOT_ENOUGH_MEMORY,0);}
    *v=(view){base,(size_t)bytes,o,views,native_base,native_bytes};views=v;++o->refs;
    win64_region_add((uint64_t)(uintptr_t)base,(size_t)bytes,writing||copying);return (uint64_t)(uintptr_t)base;
}

#define IOCP_ASSOC_CAP iocp_assoc_cap
typedef struct { uint64_t file, port, key; int used; } IocpAssociation;
static IocpAssociation *iocp_assoc;
static int iocp_assoc_cap;
static int iocp_remember_locked(uint64_t file, uint64_t port, uint64_t key) {
    int free_slot=-1;
    for(int i=0;i<IOCP_ASSOC_CAP;++i){
        if(iocp_assoc[i].used && iocp_assoc[i].file==file){iocp_assoc[i].port=port;iocp_assoc[i].key=key;return 1;}
        if(!iocp_assoc[i].used && free_slot<0)free_slot=i;
    }
    if(free_slot<0){
        if(iocp_assoc_cap>INT_MAX/2)return 0;
        int capacity=iocp_assoc_cap?iocp_assoc_cap*2:256;
        IocpAssociation *grown=realloc(iocp_assoc,(size_t)capacity*sizeof(*grown));
        if(!grown)return 0;
        memset(grown+iocp_assoc_cap,0,(size_t)(capacity-iocp_assoc_cap)*sizeof(*grown));
        free_slot=iocp_assoc_cap;iocp_assoc= grown;iocp_assoc_cap=capacity;
    }
    iocp_assoc[free_slot]=(IocpAssociation){file,port,key,1};return 1;
}
static void iocp_forget_port_locked(uint64_t port) {
    for(int i=0;i<IOCP_ASSOC_CAP;++i)if(iocp_assoc[i].used && iocp_assoc[i].port==port)iocp_assoc[i].used=0;
}
static void iocp_forget_file_locked(uint64_t file) {
    for(int i=0;i<IOCP_ASSOC_CAP;++i)if(iocp_assoc[i].used && iocp_assoc[i].file==file)iocp_assoc[i].used=0;
}
static int iocp_lookup_locked(uint64_t file, uint64_t *port, uint64_t *key) {
    for(int i=0;i<IOCP_ASSOC_CAP;++i)if(iocp_assoc[i].used && iocp_assoc[i].file==file){
        if(port)*port=iocp_assoc[i].port;if(key)*key=iocp_assoc[i].key;return 1;
    }
    return 0;
}
static void iocp_post_locked(uint64_t port, uint32_t bytes, uint64_t key, uint64_t overlapped) {
    handle *h=find_handle(port);
    if(!h || h->obj->type!=OBJ_IOCP || h->obj->u.iocp.closed)return;
    iocp_packet *packet=calloc(1,sizeof(*packet));if(!packet)return;
    packet->bytes=bytes;packet->key=key;packet->overlapped=overlapped;
    if(h->obj->u.iocp.tail)h->obj->u.iocp.tail->next=packet;else h->obj->u.iocp.head=packet;
    h->obj->u.iocp.tail=packet;pthread_cond_signal(&h->obj->u.iocp.wake);
}
static void signal_event_locked(uint64_t id) {
    handle *h=find_handle(id);
    if(h && h->obj->type==OBJ_EVENT){h->obj->u.event.signaled=1;notify_waiters();}
}
static void reset_event_locked(uint64_t id) {
    handle *h=find_handle(id);
    if(h && h->obj->type==OBJ_EVENT)h->obj->u.event.signaled=0;
}
void win64_iocp_remember(uint64_t file, uint64_t port, uint64_t key) {
    pthread_once(&kernel_once,initialize);pthread_mutex_lock(&kernel_mutex);
    if(!iocp_remember_locked(file,port,key))win64_set_error(ERROR_NOT_ENOUGH_MEMORY);
    pthread_mutex_unlock(&kernel_mutex);
}
void win64_iocp_forget(uint64_t file) {
    pthread_once(&kernel_once,initialize);pthread_mutex_lock(&kernel_mutex);iocp_forget_file_locked(file);pthread_mutex_unlock(&kernel_mutex);
}
int win64_iocp_lookup(uint64_t file, uint64_t *port, uint64_t *key) {
    int found=0;
    pthread_once(&kernel_once,initialize);pthread_mutex_lock(&kernel_mutex);
    for(int i=0;i<IOCP_ASSOC_CAP;++i)if(iocp_assoc[i].used && iocp_assoc[i].file==file){
        if(port)*port=iocp_assoc[i].port;if(key)*key=iocp_assoc[i].key;found=1;break;
    }
    pthread_mutex_unlock(&kernel_mutex);return found;
}
int win64_iocp_post(uint64_t port, uint32_t bytes, uint64_t key, uint64_t overlapped) {
    pthread_once(&kernel_once,initialize);pthread_mutex_lock(&kernel_mutex);
    handle *h=find_handle(port);int ok=0;
    if(h && h->obj->type==OBJ_IOCP && !h->obj->u.iocp.closed){
        iocp_packet *packet=calloc(1,sizeof(*packet));
        if(packet){
            packet->bytes=bytes;packet->key=key;packet->overlapped=overlapped;
            if(h->obj->u.iocp.tail)h->obj->u.iocp.tail->next=packet;else h->obj->u.iocp.head=packet;
            h->obj->u.iocp.tail=packet;pthread_cond_signal(&h->obj->u.iocp.wake);ok=1;
        }
    }
    pthread_mutex_unlock(&kernel_mutex);return ok;
}
int win64_kernel_set_event(uint64_t id) {
    pthread_once(&kernel_once,initialize);pthread_mutex_lock(&kernel_mutex);
    handle *h=find_handle(id);int ok=0;
    if(h && h->obj->type==OBJ_EVENT){h->obj->u.event.signaled=1;notify_waiters();ok=1;}
    pthread_mutex_unlock(&kernel_mutex);return ok;
}
#define ARG(i) win64_argument(c,(i))
#define RETURN(value) do{c->rax=(uint64_t)(value);pthread_mutex_unlock(&kernel_mutex);return 1;}while(0)
/* CryPak exposes the current range here. Two adjacent reads predict the next
 * window. The adviser owns its duplicate and never changes the file position. */
enum { PAK_WINDOW = 512 * 1024, PAK_QUEUE = 8 };
typedef struct { int fd; off_t offset, length; } pak_hint;
static pak_hint pak_queue[PAK_QUEUE];
static unsigned pak_head, pak_count;
static pthread_mutex_t pak_mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t pak_wake = PTHREAD_COND_INITIALIZER;
static pthread_t pak_thread;
static int pak_started, pak_stop;

static void *pak_adviser(void *unused) {
    extern void prey_sched_native_worker(const char *, int);
    prey_sched_native_worker("pak-adviser", 0);
    pthread_setname_np(pthread_self(), "PreyPakAdvice");
    pthread_mutex_lock(&pak_mutex);
    while (!pak_stop || pak_count) {
        if (!pak_count) { pthread_cond_wait(&pak_wake, &pak_mutex); continue; }
        pak_hint hint = pak_queue[pak_head];
        pak_head = (pak_head + 1) % PAK_QUEUE;
        --pak_count;
        pthread_mutex_unlock(&pak_mutex);
        posix_fadvise(hint.fd, hint.offset, hint.length, POSIX_FADV_WILLNEED);
        close(hint.fd);
        pthread_mutex_lock(&pak_mutex);
    }
    pthread_mutex_unlock(&pak_mutex);
    return NULL;
}
static void stop_pak_adviser(void) {
    pthread_mutex_lock(&pak_mutex);
    pak_stop = 1;
    pthread_cond_signal(&pak_wake);
    pthread_mutex_unlock(&pak_mutex);
    pthread_join(pak_thread, NULL);
}
/* Called with kernel_mutex held. A busy or full queue drops the hint. */
static void advise_pak(object *o, uint64_t offset, uint32_t count) {
    uint64_t size = o->u.file.pak_size;
    if (!count || offset >= size || count >= size - offset) return;
    uint64_t end = offset + count;
    int adjacent = offset && offset == o->u.file.previous_end;
    o->u.file.previous_end = end;
    if (!adjacent) { o->u.file.advised_end = 0; return; }
    if (end < o->u.file.advised_end || pthread_mutex_trylock(&pak_mutex)) return;
    if (!pak_started) {
        pak_started = pthread_create(&pak_thread, NULL, pak_adviser, NULL) ? -1 : 1;
        if (pak_started == 1) atexit(stop_pak_adviser);
    }
    if (pak_started == 1 && !pak_stop && pak_count < PAK_QUEUE) {
        uint64_t base = o->u.file.zipped ? o->u.file.data.offset : 0;
        off_t length = size - end < PAK_WINDOW ? (off_t)(size - end) : PAK_WINDOW;
        int fd = fcntl(o->u.file.fd, F_DUPFD_CLOEXEC, 0);
        if (fd >= 0) {
            pak_queue[(pak_head + pak_count++) % PAK_QUEUE] = (pak_hint){fd, (off_t)(base + end), length};
            o->u.file.advised_end = end + length;
            pthread_cond_signal(&pak_wake);
        }
    }
    pthread_mutex_unlock(&pak_mutex);
}

/* Caller holds kernel_mutex. Completes before returning, so ReadFile's BOOL is
 * the transfer itself and not ERROR_IO_PENDING. The fd position is not moved.
 * c1-31 left Main and AK::BankManager in wait_objects because a non-NULL
 * OVERLAPPED used to fail without SetEvent or an IOCP packet. */
static uint64_t overlapped_transfer(CPU *c, object *o, int writing, uint32_t count, void *buffer, uint64_t ov_addr) {
    unsigned char *ov=win64_pointer(ov_addr,32,1);
    uint64_t offset,hevent;memcpy(&offset,ov+16,8);memcpy(&hevent,ov+24,8);
    uint64_t port=0,key=0;int have_iocp=iocp_lookup_locked(c->rcx,&port,&key);
    uint64_t event_id=hevent&~UINT64_C(1);int skip_port=(hevent&1)!=0;
    if(event_id)reset_event_locked(event_id);
    store64(ov_addr,0x103);store64(ov_addr+8,0);
    int fd=o->u.file.fd,zipped=o->u.file.zipped,flagged=o->u.file.overlapped;
    char label[96];label[0]=0;if(o->name)snprintf(label,sizeof(label),"%s",o->name);
    if (bo_prefetch && !writing && o->u.file.pak) advise_pak(o, offset, count);
    if(zipped){uint64_t left=offset<o->u.file.data.size?o->u.file.data.size-offset:0;if(count>left)count=(uint32_t)left;}
    ++o->refs;pthread_mutex_unlock(&kernel_mutex);
    uint64_t pak_start=!writing && o->u.file.pak ? prey_pt_now() : 0;
    ssize_t bytes;int saved=0;
    do{bytes=zipped?(ssize_t)fp_data_read(&o->u.file.data,buffer,count,offset):writing?pwrite(fd,buffer,count,(off_t)offset):pread(fd,buffer,count,(off_t)offset);}while(bytes<0&&errno==EINTR);
    if(bytes<0)saved=errno;
    if(pak_start){
        uint64_t pak_ns=prey_pt_now()-pak_start;
        prey_pt_pak(bytes>0?(uint64_t)bytes:0,pak_ns);
        if(label[0])prey_pt_note_file(label,pak_ns);
    }
    pthread_mutex_lock(&kernel_mutex);release_object(o);
    static unsigned logged;
    if(logged<12){fprintf(stderr,"PREY_OVERLAPPED %s bytes=%lld off=%" PRIu64 " count=%u event=0x%" PRIx64 " iocp=%d flag=%d errno=%d name=%s\n",writing?"write":"read",(long long)bytes,offset,count,hevent,have_iocp,flagged,bytes<0?saved:0,label[0]?label:"-");++logged;}
    if(bytes<0){
        store64(ov_addr,UINT64_C(0xC0000001));store64(ov_addr+8,0);
        if(event_id)signal_event_locked(event_id);
        win64_set_error(posix_error(saved));return 0;
    }
    store64(ov_addr,0);store64(ov_addr+8,(uint64_t)bytes);
    if(c->r9)store32(c->r9,(uint32_t)bytes);
    if(!writing && label[0] && buffer && bytes>0)prey_note_file_bytes(label,buffer,(size_t)bytes);
    if(have_iocp && !skip_port)iocp_post_locked(port,(uint32_t)bytes,key,ov_addr);
    if(event_id)signal_event_locked(event_id);
    win64_set_error(0);return 1;
}
/* Howard Hinnant's civil date, then the Win32 1601 FILETIME epoch. wDayOfWeek is ignored. */
static int civil_to_filetime(uint16_t year,uint16_t month,uint16_t day,uint16_t hour,uint16_t minute,uint16_t second,uint16_t ms,uint64_t *ticks) {
    if(year<1601||year>30827||month<1||month>12||day<1||hour>23||minute>59||second>59||ms>999)return 0;
    static const uint8_t mdays[12]={31,28,31,30,31,30,31,31,30,31,30,31};
    int leap=year%4==0&&(year%100!=0||year%400==0);
    unsigned dim=mdays[month-1]+(month==2&&leap?1:0);
    if(day>dim)return 0;
    int64_t y=year;y-=month<=2;
    int64_t era=(y>=0?y:y-399)/400;
    uint32_t yoe=(uint32_t)(y-era*400);
    uint32_t doy=(153u*(month+(month>2?-3:9))+2)/5+day-1;
    uint32_t doe=yoe*365u+yoe/4u-yoe/100u+doy;
    int64_t unix_sec=(era*146097+(int64_t)doe-719468)*86400+hour*3600LL+minute*60LL+second;
    *ticks=(uint64_t)(unix_sec+INT64_C(11644473600))*10000000u+(uint64_t)ms*10000u;
    return 1;
}
static uint64_t guest_return_pc(const CPU *c) {
    uint64_t ret=0;
    if(!c||c->rsp<0x10000ull||(c->rsp>>48)!=0)return 0;
    memcpy(&ret,(const void *)(uintptr_t)c->rsp,8);
    return ret;
}
/* mincore faults neither on a guard page nor on an unmapped guest pointer. */
static int guest_page_mapped(uint64_t addr) {
    unsigned char vec=0;
    if(addr<0x10000ull||(addr>>47)!=0)return 0;
    uintptr_t page=(uintptr_t)addr&~(uintptr_t)0xfff;
    return mincore((void *)page,0x1000,&vec)==0;
}
static int guest_load(uint64_t addr,void *out,size_t n) {
    if(!n||addr+n<addr)return 0;
    if(!guest_page_mapped(addr))return 0;
    if(((addr+n-1)^addr)&~UINT64_C(0xfff)&&!guest_page_mapped(addr+n-1))return 0;
    memcpy(out,(const void *)(uintptr_t)addr,n);
    return 1;
}
static int claim_thread_slot(const char *name) {
    static char seen[8][32];
    static int n;
    for(int i=0;i<n;++i)if(strncmp(seen[i],name,31)==0)return 0;
    if(n>=8)return 0;
    snprintf(seen[n],sizeof seen[n],"%s",name);
    ++n;
    return 1;
}
static void current_thread_name(char *out,size_t n) {
    if(!n)return;out[0]=0;
#if defined(__ANDROID__)
    if(pthread_getname_np(pthread_self(),out,n)!=0)out[0]=0;
#else
    (void)out;
#endif
}
static void note_blocking_wait(CPU *c,const uint64_t *ids,unsigned count,int all,uint32_t ms) {
    static int events,others;
    unsigned pending=0,slot=0;handle *first=NULL;
    if(!ms||(ms!=UINT32_MAX&&ms<1000u))return;
    for(unsigned i=0;i<count;++i){
        handle *h=find_handle(ids[i]);if(!h)return;
        if(!signaled_for(h->obj,pthread_self())){if(!first){first=h;slot=i;}++pending;}
    }
    if(!first)return;
    if(all?!pending:(pending!=count))return;
    char name[32];current_thread_name(name,sizeof name);
    int first_of_thread=claim_thread_slot(name[0]?name:"-");
    uint64_t ret=guest_return_pc(c);
    /* These returns are the bank completion, the stream wait, and the IO
     * thread loop. The ordinary cap filled before any of them on c1-48, so
     * a missing line did not mean the wait returned. */
    int forced=0;
    if(ret==0x181A21457ull||ret==0x181A692DCull||ret==0x181A6EABEull||ret==0x181A6EAE0ull){
        static int force_n;
        if(force_n<8){++force_n;forced=1;}
    }
    if(!forced){
        if(first->obj->type==OBJ_EVENT){if(events>=12&&!first_of_thread)return;}
        else if(others>=8&&!first_of_thread)return;
    }
    fprintf(stderr,"PREY_WAIT block ms=%u handle=0x%" PRIx64 " type=%d count=%u ret=0x%" PRIx64 " thread=%s\n",
        ms,ids[slot],first->obj->type,count,ret,name[0]?name:"-");
    /* 0x180D72D90 pushed three registers and sub rsp,0x90, then called the wait
     * thunk. [rsp] is 0x180d72eab. The caller's return is at [rsp+0xB0]. */
    if(ret==0x180d72eabull){
        uint64_t caller_b0=0,caller_a8=0,rdi=c->rdi,rsi=c->rsi;
        uint32_t flags=0,state=0,done=0,obj520=0;
        int have_b0=guest_load(c->rsp+0xb0,&caller_b0,8);
        int have_a8=guest_load(c->rsp+0xa8,&caller_a8,8);
        int have_flags=guest_load(rdi,&flags,4);
        int have_state=guest_load(rdi+0x20,&state,4);
        int have_done=guest_load(rdi+0x24,&done,4);
        int have_520=guest_load(rsi+0x520,&obj520,4);
        fprintf(stderr,"PREY_AUDIO_REQ caller_b0=%s0x%" PRIx64 " caller_a8=%s0x%" PRIx64
            " rdi=0x%" PRIx64 " flags=%s0x%x state=%s%u done=%s0x%x rsi=0x%" PRIx64
            " obj520=%s0x%x r15=0x%" PRIx64 "\n",
            have_b0?"":"?",caller_b0,have_a8?"":"?",caller_a8,rdi,
            have_flags?"":"?",flags,have_state?"":"?",state,have_done?"":"?",done,
            rsi,have_520?"":"?",obj520,c->r15);
        /* 0x180D71B70 subtracted 0x88 and its call pushed 8, so its caller's
         * return is 0x90 bytes above the wait entry: rsp+0x140 here. */
        static int stack_logged;
        if(!stack_logged){
            stack_logged=1;
            fputs("PREY_AUDIO_STACK",stderr);
            for(uint64_t off=0xb0;off<=0x180;off+=8){
                uint64_t q=0;
                if(!guest_load(c->rsp+off,&q,8))continue;
                if(q>=0x180000000ull&&q<0x184000000ull)
                    fprintf(stderr," +%" PRIx64 "=0x%" PRIx64,off,q);
            }
            fputc('\n',stderr);
        }
    }
    if(first->obj->type==OBJ_EVENT)++events;else ++others;
}
static int object_has_waiter(object *o) {
    for(waiter *w=waiters;w;w=w->next)for(unsigned i=0;i<w->count;++i)if(w->selected[i]==o)return 1;
    return 0;
}
int win64_kernel_event_state(uint64_t id) {
    pthread_once(&kernel_once,initialize);pthread_mutex_lock(&kernel_mutex);
    handle *h=find_handle(id);
    int state=0;
    if(h&&h->obj->type==OBJ_EVENT){
        if(object_has_waiter(h->obj))state=1;
        else if(h->obj->u.event.signaled)state=2;
    }
    pthread_mutex_unlock(&kernel_mutex);
    return state;
}
static void note_event_op(CPU *c,const char *op,object *o,uint64_t id) {
    static int logged,wakes,bank_sets;
    int waiting=object_has_waiter(o);
    uint64_t ret=guest_return_pc(c);
    /* 0x181A21065 is SetEvent inside L_000181A20FD0. The shared cap was
     * already full when that call ran, so the bank wake was invisible. */
    if(ret==0x181A21065ull&&bank_sets<8){
        ++bank_sets;
        char bname[32];current_thread_name(bname,sizeof bname);
        fprintf(stderr,"PREY_EVENT bankset %s handle=0x%" PRIx64 " waiters=%d ret=0x%" PRIx64 " thread=%s\n",
            op,id,waiting,ret,bname[0]?bname:"-");
        fflush(stderr);
    }
    if(logged>=24&&!(waiting&&wakes<16))return;
    char name[32];current_thread_name(name,sizeof name);
    fprintf(stderr,"PREY_EVENT %s handle=0x%" PRIx64 " waiters=%d ret=0x%" PRIx64 " thread=%s\n",
        op,id,waiting,guest_return_pc(c),name[0]?name:"-");
    if(logged<24)++logged;else ++wakes;
}
static void copy_guest_chars(uint64_t address,int wide,char *buf,size_t cap) {
    size_t n=0;if(!cap)return;buf[0]=0;
    if(!address||address<0x10000ull)return;
    if(!wide){
        const char *s=(const char *)(uintptr_t)address;
        while(n+1<cap&&s[n]){buf[n]=s[n];++n;}
    }else{
        while(n+1<cap){
            uint16_t ch;memcpy(&ch,(const void *)(uintptr_t)(address+n*2),2);
            if(!ch)break;buf[n]=(ch>=32&&ch<127)?(char)ch:'?';++n;
        }
    }
    buf[n]=0;
}
static int path_is_bank(const char *text) {
    char fold[192];size_t n=0;if(!text)return 0;
    for(;*text&&n+1<sizeof fold;++text,++n){char ch=*text;if(ch>='A'&&ch<='Z')ch=(char)(ch-'A'+'a');fold[n]=ch;}
    fold[n]=0;return strstr(fold,".bnk")||strstr(fold,"wwise");
}
static void note_create_file(CPU *c,int wide,uint64_t id) {
    static int fails,banks;char path[192];int bad=id==INVALID_HANDLE;
    if(bad && (bo_quiet || (fails>=16 && banks>=12)))return;
    copy_guest_chars(c->rcx,wide,path,sizeof path);
    if(!bad && path[0]) prey_pt_note_file(path,0);
    if(bo_quiet)return;
    int bank=path_is_bank(path);
    if(!bad&&!bank)return;
    if(bad&&!bank&&fails>=16)return;
    if(bank&&banks>=12)return;
    fprintf(stderr,"PREY_CREATEFILE ok=%d err=%u flags=0x%x wide=%d path=%s\n",!bad,bad?win64_get_error():0,(unsigned)win64_argument(c,5),wide,path);
    if(bad)++fails;if(bank)++banks;
}
static void note_bank_io(object *o,int writing,uint32_t count,int overlapped) {
    static int n;if(bo_quiet||n>=8||!o||!o->name||!path_is_bank(o->name))return;
    fprintf(stderr,"PREY_FILEIO %s name=%s count=%u overlapped=%d\n",writing?"write":"read",o->name,count,overlapped);
    ++n;
}
int win64_kernel_call(CPU *c,const char *name) {
    pthread_once(&kernel_once,initialize);pthread_mutex_lock(&kernel_mutex);
    if(!strcmp(name,"CreateProcessA"))RETURN(error_value(ERROR_ACCESS_DENIED,0));
    if(!strcmp(name,"MulDiv")){
        int64_t product=(int64_t)(int32_t)c->rcx*(int32_t)c->rdx, divisor=(int32_t)c->r8;
        if(!divisor)RETURN(UINT32_MAX);
        if(divisor<0){product=-product;divisor=-divisor;}
        int64_t rounded=(product+(product<0?-divisor/2:divisor/2))/divisor;
        RETURN(rounded<INT32_MIN || rounded>INT32_MAX ? UINT32_MAX : (uint32_t)rounded);
    }
    if(!strcmp(name,"QueryPerformanceCounter")){pthread_mutex_unlock(&kernel_mutex);return 0;}
    if(!strcmp(name,"CreateIoCompletionPort")){
        uint64_t file=c->rcx,existing=c->rdx;
        if(file==INVALID_HANDLE){
            if(existing)RETURN(error_value(ERROR_INVALID_PARAMETER,0));
            object *o=new_object(OBJ_IOCP,NULL);if(!o)RETURN(error_value(ERROR_NOT_ENOUGH_MEMORY,0));
            if(pthread_cond_init(&o->u.iocp.wake,&wait_clock)){o->refs=1;o->type=0;release_object(o);RETURN(error_value(ERROR_NOT_ENOUGH_MEMORY,0));}
            uint64_t id=new_handle(o,0x1f0003,0);
            if(!id){o->refs=1;release_object(o);RETURN(0);}
            static int logged;if(logged<4){fprintf(stderr,"PREY_IOCP create handle=0x%" PRIx64 "\n",id);++logged;}
            win64_set_error(0);RETURN(id);
        }
        if(!existing)RETURN(error_value(ERROR_INVALID_PARAMETER,0));
        handle *h=find_handle(existing);if(!h||h->obj->type!=OBJ_IOCP||h->obj->u.iocp.closed)RETURN(error_value(ERROR_INVALID_HANDLE,0));
        if(!iocp_remember_locked(file,existing,c->r8))RETURN(error_value(ERROR_NOT_ENOUGH_MEMORY,0));
        static int associated;if(associated<4){fprintf(stderr,"PREY_IOCP associate file=0x%" PRIx64 " key=0x%" PRIx64 "\n",file,c->r8);++associated;}
        win64_set_error(0);RETURN(existing);
    }
    if(!strcmp(name,"GetQueuedCompletionStatus")){
        handle *h=find_handle(c->rcx);if(!h||h->obj->type!=OBJ_IOCP)RETURN(error_value(ERROR_INVALID_HANDLE,0));
        object *o=h->obj;uint32_t timeout=(uint32_t)ARG(4);
        while(!o->u.iocp.head){
            if(o->u.iocp.closed)RETURN(error_value(ERROR_INVALID_HANDLE,0));
            if(!timeout){
                if(c->rdx)store32(c->rdx,0);if(c->r8)store64(c->r8,0);if(c->r9)store64(c->r9,0);
                RETURN(error_value(WAIT_TIMEOUT,0));
            }
            ++o->refs;++o->u.iocp.waiters;int wr;
            if(timeout==UINT32_MAX)wr=pthread_cond_wait(&o->u.iocp.wake,&kernel_mutex);
            else {
                struct timespec ts;clock_gettime(CLOCK_MONOTONIC,&ts);
                ts.tv_sec+=timeout/1000u;ts.tv_nsec+=(long)(timeout%1000u)*1000000L;
                if(ts.tv_nsec>=1000000000L){ts.tv_sec+=1;ts.tv_nsec-=1000000000L;}
                wr=pthread_cond_timedwait(&o->u.iocp.wake,&kernel_mutex,&ts);
            }
            --o->u.iocp.waiters;int last=o->refs==1,pending=o->u.iocp.head!=NULL,closed=o->u.iocp.closed;
            release_object(o);
            if(last||(!pending&&closed))RETURN(error_value(ERROR_INVALID_HANDLE,0));
            if(!pending&&wr==ETIMEDOUT){
                if(c->rdx)store32(c->rdx,0);if(c->r8)store64(c->r8,0);if(c->r9)store64(c->r9,0);
                RETURN(error_value(WAIT_TIMEOUT,0));
            }
        }
        iocp_packet *packet=o->u.iocp.head;o->u.iocp.head=packet->next;if(!o->u.iocp.head)o->u.iocp.tail=NULL;
        if(c->rdx)store32(c->rdx,packet->bytes);if(c->r8)store64(c->r8,packet->key);if(c->r9)store64(c->r9,packet->overlapped);
        free(packet);win64_set_error(0);RETURN(1);
    }
    if(!strcmp(name,"PostQueuedCompletionStatus")){
        handle *h=find_handle(c->rcx);if(!h||h->obj->type!=OBJ_IOCP||h->obj->u.iocp.closed)RETURN(error_value(ERROR_INVALID_HANDLE,0));
        iocp_packet *packet=calloc(1,sizeof(*packet));if(!packet)RETURN(error_value(ERROR_NOT_ENOUGH_MEMORY,0));
        packet->bytes=(uint32_t)c->rdx;packet->key=c->r8;packet->overlapped=c->r9;
        if(h->obj->u.iocp.tail)h->obj->u.iocp.tail->next=packet;else h->obj->u.iocp.head=packet;
        h->obj->u.iocp.tail=packet;pthread_cond_signal(&h->obj->u.iocp.wake);win64_set_error(0);RETURN(1);
    }
    int wide=name[strlen(name)-1]=='W';
    if(!strcmp(name,"CreateEventA")||!strcmp(name,"CreateEventW"))RETURN(create_sync(OBJ_EVENT,c->rcx,(int32_t)c->rdx,(int32_t)c->r8,c->r9,wide,0x1f0003));
    if(!strcmp(name,"CreateEventExA")||!strcmp(name,"CreateEventExW")) {
        if(c->r8&~3u)RETURN(error_value(ERROR_INVALID_PARAMETER,0));
        RETURN(create_sync(OBJ_EVENT,c->rcx,(c->r8&1)!=0,(c->r8&2)!=0,c->rdx,wide,(uint32_t)c->r9));
    }
    if(!strcmp(name,"OpenEventA")||!strcmp(name,"OpenEventW"))RETURN(open_named(OBJ_EVENT,(uint32_t)c->rcx,c->rdx!=0,c->r8,wide));
    if(!strcmp(name,"SetEvent")||!strcmp(name,"ResetEvent")) {
        handle *h=find_handle(c->rcx);if(!h||h->obj->type!=OBJ_EVENT)RETURN(error_value(ERROR_INVALID_HANDLE,0));
        if(!(h->access&2))RETURN(error_value(ERROR_ACCESS_DENIED,0));
        note_event_op(c,name,h->obj,c->rcx);
        h->obj->u.event.signaled=!strcmp(name,"SetEvent");notify_waiters();RETURN(1);
    }
    if(!strcmp(name,"CreateSemaphoreA")||!strcmp(name,"CreateSemaphoreW"))RETURN(create_sync(OBJ_SEMAPHORE,c->rcx,(int32_t)c->rdx,(int32_t)c->r8,c->r9,wide,0x1f0003));
    if(!strcmp(name,"CreateSemaphoreExA")||!strcmp(name,"CreateSemaphoreExW")) {
        if(ARG(4))RETURN(error_value(ERROR_INVALID_PARAMETER,0));
        RETURN(create_sync(OBJ_SEMAPHORE,c->rcx,(int32_t)c->rdx,(int32_t)c->r8,c->r9,wide,(uint32_t)ARG(5)));
    }
    if(!strcmp(name,"OpenSemaphoreA")||!strcmp(name,"OpenSemaphoreW"))RETURN(open_named(OBJ_SEMAPHORE,(uint32_t)c->rcx,c->rdx!=0,c->r8,wide));
    if(!strcmp(name,"ReleaseSemaphore")) {
        handle *h=find_handle(c->rcx);if(!h||h->obj->type!=OBJ_SEMAPHORE)RETURN(error_value(ERROR_INVALID_HANDLE,0));
        if(!(h->access&2))RETURN(error_value(ERROR_ACCESS_DENIED,0));
        int32_t amount=(int32_t)c->rdx;if(amount<=0)RETURN(error_value(ERROR_INVALID_PARAMETER,0));
        /* semaphore_release works without the lock (it takes it itself for locked-path waiters). */
        object *o=h->obj;uint64_t previous_out=c->r8;
        pthread_mutex_unlock(&kernel_mutex);
        int32_t previous=0;uint32_t error=semaphore_release(o,amount,&previous);
        if(error){win64_set_error(error);c->rax=0;return 1;}
        if(previous_out)store32(previous_out,(uint32_t)previous);
        c->rax=1;return 1;
    }
    if(!strcmp(name,"CreateMutexA")||!strcmp(name,"CreateMutexW")){
        uint64_t result=create_sync(OBJ_MUTEX,c->rcx,(int32_t)c->rdx!=0,0,c->r8,wide,0x1f0001);
        uint32_t error=win64_get_error();
        if(c->r8){char *label=guest_text(c->r8,wide);fprintf(stderr,"HLE %s name=%s initial=%d result=0x%" PRIx64 " error=%u\n",name,label?label:"?",(int)(c->rdx!=0),result,error);free(label);win64_set_error(error);}
        RETURN(result);
    }
    if(!strcmp(name,"CreateMutexExA")||!strcmp(name,"CreateMutexExW")){
        if(c->r8&~1u)RETURN(error_value(ERROR_INVALID_PARAMETER,0));
        RETURN(create_sync(OBJ_MUTEX,c->rcx,(c->r8&1)!=0,0,c->rdx,wide,(uint32_t)c->r9));
    }
    if(!strcmp(name,"OpenMutexA")||!strcmp(name,"OpenMutexW"))RETURN(open_named(OBJ_MUTEX,(uint32_t)c->rcx,c->rdx!=0,c->r8,wide));
    if(!strcmp(name,"ReleaseMutex")){
        handle *h=find_handle(c->rcx);if(!h||h->obj->type!=OBJ_MUTEX)RETURN(error_value(ERROR_INVALID_HANDLE,0));
        if(!(h->access&1))RETURN(error_value(ERROR_ACCESS_DENIED,0));
        object *o=h->obj;
        if(!o->u.mutex.recursion || !pthread_equal(o->u.mutex.owner,pthread_self()))RETURN(error_value(ERROR_NOT_OWNER,0));
        if(!--o->u.mutex.recursion)notify_waiters();
        RETURN(1);
    }
    if(!strcmp(name,"WaitForSingleObject")||!strcmp(name,"WaitForSingleObjectEx")) {
        /* No APC queue. An alertable wait is an ordinary wait. */
        if(!strcmp(name,"WaitForSingleObjectEx")&&c->r8){
            static int n;
            if(n<4){++n;fprintf(stderr,"PREY_WAIT alertable1 ret=0x%" PRIx64 "\n",guest_return_pc(c));fflush(stderr);}
        }
        uint64_t id=c->rcx;
        if(guest_return_pc(c)==0x181A21457ull){
            static int n;
            if(n<8){
                ++n;
                handle *bh=find_handle(id);
                int sig=bh&&bh->obj->type==OBJ_EVENT&&bh->obj->u.event.signaled;
                int waiting=bh&&object_has_waiter(bh->obj);
                char tname[32];current_thread_name(tname,sizeof tname);
                fprintf(stderr,"PREY_WAIT bank21457 ms=%u handle=0x%" PRIx64 " signaled=%d waiting=%d thread=%s\n",
                    (unsigned)c->rdx,id,sig,waiting,tname[0]?tname:"-");
                fflush(stderr);
            }
        }
        if(fastsem_on()){
            handle *sh=find_handle(id);
            if(sh&&sh->obj->type==OBJ_SEMAPHORE&&(sh->access&SYNCHRONIZE)){
                object *o=sh->obj;uint32_t ms=(uint32_t)c->rdx;
                pthread_mutex_unlock(&kernel_mutex);
                c->rax=semaphore_wait(o,ms);return 1;
            }
        }
        note_blocking_wait(c,&id,1,0,(uint32_t)c->rdx);RETURN(wait_objects(&id,1,0,(uint32_t)c->rdx));
    }
    if(!strcmp(name,"WaitForMultipleObjects")||!strcmp(name,"WaitForMultipleObjectsEx")) {
        /* AK::IOThread waits with bAlertable=1. Rejecting that returned
         * WAIT_FAILED and the thread procedure exited on the first loop. */
        if(!strcmp(name,"WaitForMultipleObjectsEx")&&ARG(4)){
            static int n;
            if(n<4){++n;fprintf(stderr,"PREY_WAIT alertable ret=0x%" PRIx64 " count=%u\n",guest_return_pc(c),(unsigned)c->rcx);fflush(stderr);}
        }
        unsigned count=(uint32_t)c->rcx;if(!count||count>64)RETURN(error_value(ERROR_INVALID_PARAMETER,WAIT_FAILED));
        uint64_t ids[64];memcpy(ids,win64_pointer(c->rdx,count*8,0),count*8);
        note_blocking_wait(c,ids,count,c->r8!=0,(uint32_t)c->r9);RETURN(wait_objects(ids,count,c->r8!=0,(uint32_t)c->r9));
    }
    if(!strcmp(name,"CloseHandle")){handle *h=find_handle(c->rcx);if(h&&h->obj->type==OBJ_FIND)RETURN(error_value(ERROR_INVALID_HANDLE,0));RETURN(close_handle(c->rcx));}
    if(!strcmp(name,"GetHandleInformation")) {handle *h=find_handle(c->rcx);if(!h)RETURN(error_value(ERROR_INVALID_HANDLE,0));store32(c->rdx,h->flags);RETURN(1);}
    if(!strcmp(name,"SetHandleInformation")) {
        handle *h=find_handle(c->rcx);if(!h)RETURN(error_value(ERROR_INVALID_HANDLE,0));
        if(c->rdx&~3u)RETURN(error_value(ERROR_INVALID_PARAMETER,0));h->flags=(h->flags&~(uint32_t)c->rdx)|((uint32_t)c->r8&(uint32_t)c->rdx);RETURN(1);
    }
    if(!strcmp(name,"DuplicateHandle")) {
        if(c->rcx!=UINT64_MAX||c->r8!=UINT64_MAX)RETURN(error_value(ERROR_NOT_SUPPORTED,0));
        handle *h=find_handle(c->rdx);if(!h)RETURN(error_value(ERROR_INVALID_HANDLE,0));
        if(h->obj->type==OBJ_FIND)RETURN(error_value(ERROR_INVALID_HANDLE,0));
        uint32_t options=(uint32_t)ARG(6);if(options&~3u)RETURN(error_value(ERROR_INVALID_PARAMETER,0));
        uint32_t access=options&2?h->access:(uint32_t)ARG(4);if((access&h->access)!=access)RETURN(error_value(ERROR_ACCESS_DENIED,0));
        uint64_t id=new_handle(h->obj,access,ARG(5)!=0);if(!id)RETURN(0);store64(c->r9,id);
        if(options&1)close_handle(c->rdx);RETURN(1);
    }
    if(!strcmp(name,"CreateFileMappingA")||!strcmp(name,"CreateFileMappingW"))RETURN(create_mapping(c,wide));
    if(!strcmp(name,"OpenFileMappingA")||!strcmp(name,"OpenFileMappingW"))RETURN(open_named(OBJ_MAPPING,(uint32_t)c->rcx,c->rdx!=0,c->r8,wide));
    if(!strcmp(name,"MapViewOfFile")||!strcmp(name,"MapViewOfFileEx"))RETURN(map_view(c,!strcmp(name,"MapViewOfFileEx")));
    if(!strcmp(name,"UnmapViewOfFile")) {
        view **p=&views;while(*p && (uint64_t)(uintptr_t)(*p)->base!=c->rcx)p=&(*p)->next;
        if(!*p)RETURN(error_value(ERROR_INVALID_PARAMETER,0));view *v=*p;
        win64_region_mutation_begin();
        if(munmap(v->native_base,v->native_bytes)){int saved=errno;win64_region_mutation_end();RETURN(error_value(posix_error(saved),0));}
        *p=v->next;win64_region_remove(c->rcx);win64_region_mutation_end();release_object(v->obj);free(v);RETURN(1);
    }
    if(!strcmp(name,"FlushViewOfFile")) {
        view *v;for(v=views;v;v=v->next)if(c->rcx>=(uint64_t)(uintptr_t)v->base&&c->rcx-(uint64_t)(uintptr_t)v->base<v->bytes)break;
        if(!v)RETURN(error_value(ERROR_INVALID_PARAMETER,0));size_t remain=v->bytes-(size_t)(c->rcx-(uint64_t)(uintptr_t)v->base),bytes=c->rdx?(size_t)c->rdx:remain;
        if(bytes>remain)RETURN(error_value(ERROR_INVALID_PARAMETER,0));size_t page=(size_t)sysconf(_SC_PAGESIZE);
        uintptr_t start=(uintptr_t)c->rcx&~(page-1);size_t count=bytes+((uintptr_t)c->rcx-start);
        RETURN(msync((void *)start,count,MS_SYNC)?error_value(posix_error(errno),0):1);
    }
    if(!strcmp(name,"CreateFileA")||!strcmp(name,"CreateFileW")){uint64_t id=create_file(c,wide,0);note_create_file(c,wide,id);RETURN(id);}
    if(!strcmp(name,"FindFirstFileA")||!strcmp(name,"FindFirstFileW")||!strcmp(name,"FindFirstFileExA")||!strcmp(name,"FindFirstFileExW"))RETURN(find_first(c,wide,strstr(name,"Ex")!=NULL,0));
    if(!strcmp(name,"FindNextFileA")||!strcmp(name,"FindNextFileW")||!strcmp(name,"FindClose")) {
        handle *h=find_handle(c->rcx);if(!h||h->obj->type!=OBJ_FIND)RETURN(error_value(ERROR_INVALID_HANDLE,0));
        if(!strcmp(name,"FindClose"))RETURN(close_handle(c->rcx));RETURN(find_next(h->obj,c->rdx,wide,0,0));
    }
    if(!strcmp(name,"MoveFileA")||!strcmp(name,"MoveFileW"))RETURN(move_file(c->rcx,c->rdx,wide));
    if(!strcmp(name,"CopyFileA")||!strcmp(name,"CopyFileW"))RETURN(copy_file(c->rcx,c->rdx,c->r8!=0,wide));
    if(!strcmp(name,"GetOverlappedResult")||!strcmp(name,"GetOverlappedResultEx")) {
        int ex=!strcmp(name,"GetOverlappedResultEx");
        if(!file_object(c->rcx)||!c->rdx)RETURN(error_value(c->rdx?ERROR_INVALID_HANDLE:ERROR_INVALID_PARAMETER,0));
        uint64_t internal,high,hevent;
        memcpy(&internal,win64_pointer(c->rdx,8,0),8);memcpy(&high,win64_pointer(c->rdx+8,8,0),8);memcpy(&hevent,win64_pointer(c->rdx+24,8,0),8);
        if(internal==0x103){
            int alertable=ex&&ARG(5);uint32_t timeout=ex?(uint32_t)ARG(4):(c->r9?UINT32_MAX:0);
            if(!ex&&!c->r9)RETURN(error_value(ERROR_IO_INCOMPLETE,0));
            if(alertable)RETURN(error_value(ERROR_NOT_SUPPORTED,0));
            if(ex&&!timeout)RETURN(error_value(WAIT_TIMEOUT,0));
            uint64_t event_id=hevent&~UINT64_C(1);if(!event_id)RETURN(error_value(ERROR_IO_INCOMPLETE,0));
            uint32_t wr=wait_objects(&event_id,1,0,timeout);
            memcpy(&internal,win64_pointer(c->rdx,8,0),8);memcpy(&high,win64_pointer(c->rdx+8,8,0),8);
            if(wr==WAIT_TIMEOUT)RETURN(error_value(WAIT_TIMEOUT,0));
            if(wr==WAIT_FAILED)RETURN(0);
            if(internal==0x103)RETURN(error_value(ERROR_IO_INCOMPLETE,0));
        }
        if(internal){if(c->r8)store32(c->r8,0);RETURN(error_value(ERROR_GEN_FAILURE,0));}
        if(c->r8)store32(c->r8,(uint32_t)high);win64_set_error(0);RETURN(1);
    }
    if(!strcmp(name,"ReadFile")||!strcmp(name,"WriteFile")) {
        int writing=!strcmp(name,"WriteFile");object *o=file_object(c->rcx);if(!o)RETURN(0);
        if(c->r9)store32(c->r9,0);
        if(writing?!o->u.file.writable:!o->u.file.readable)RETURN(error_value(ERROR_ACCESS_DENIED,0));
        note_bank_io(o,writing,(uint32_t)c->r8,ARG(4)!=0);
        if(ARG(4)){uint32_t count=(uint32_t)c->r8;void *buffer=count?win64_pointer(c->rdx,count,!writing):NULL;RETURN(overlapped_transfer(c,o,writing,count,buffer,ARG(4)));}
        uint32_t count=(uint32_t)c->r8;void *buffer=count?win64_pointer(c->rdx,count,!writing):NULL;
        /* The object reference keeps the descriptor open while other threads
         * use the kernel (events, waits, timers) during the transfer. */
        int fd=o->u.file.fd,zipped=o->u.file.zipped;uint64_t position=o->u.file.position;
        if (bo_prefetch && !writing && o->u.file.pak) {
            off_t at = zipped ? (off_t)position : lseek(fd, 0, SEEK_CUR);
            if (at >= 0) advise_pak(o, (uint64_t)at, count);
        }
        if(zipped){uint64_t left=position<o->u.file.data.size?o->u.file.data.size-position:0;if(count>left)count=(uint32_t)left;o->u.file.position+=count;}
        ++o->refs;pthread_mutex_unlock(&kernel_mutex);
        uint64_t pak_start=!writing && o->u.file.pak ? prey_pt_now() : 0;
        ssize_t bytes;do{bytes=zipped?(ssize_t)fp_data_read(&o->u.file.data,buffer,count,position):writing?write(fd,buffer,count):read(fd,buffer,count);}while(bytes<0&&errno==EINTR);
        int saved=errno;
        if(pak_start){
            uint64_t pak_ns=prey_pt_now()-pak_start;
            prey_pt_pak(bytes>0?(uint64_t)bytes:0,pak_ns);
            if(o->name)prey_pt_note_file(o->name,pak_ns);
        }
        pthread_mutex_lock(&kernel_mutex);
        if(!writing && o->name && buffer && bytes>0)prey_note_file_bytes(o->name,buffer,(size_t)bytes);
        release_object(o);
        if(bytes<0)RETURN(error_value(posix_error(saved),0));if(c->r9)store32(c->r9,(uint32_t)bytes);RETURN(1);
    }
    if(!strcmp(name,"GetFileSize")||!strcmp(name,"GetFileSizeEx")) {
        object *o=file_object(c->rcx);if(!o)RETURN(!strcmp(name,"GetFileSize")?UINT32_MAX:0);
        struct stat st;if(file_stat(o,&st))RETURN(error_value(posix_error(errno),!strcmp(name,"GetFileSize")?UINT32_MAX:0));
        if(!strcmp(name,"GetFileSizeEx")){store64(c->rdx,(uint64_t)st.st_size);RETURN(1);}
        if(c->rdx)store32(c->rdx,(uint32_t)((uint64_t)st.st_size>>32));win64_set_error(0);RETURN((uint32_t)st.st_size);
    }
    if(!strcmp(name,"SetFilePointer")||!strcmp(name,"SetFilePointerEx")) {
        object *o=file_object(c->rcx);int extended=!strcmp(name,"SetFilePointerEx");if(!o)RETURN(extended?0:UINT32_MAX);
        uint32_t method=(uint32_t)c->r9;if(method>2)RETURN(error_value(ERROR_INVALID_PARAMETER,extended?0:UINT32_MAX));
        int64_t distance=(int64_t)c->rdx;
        if(!extended) {distance=(int32_t)c->rdx;if(c->r8){int32_t high;memcpy(&high,win64_pointer(c->r8,4,0),4);distance=(int64_t)(((uint64_t)(uint32_t)high<<32)|(uint32_t)c->rdx);}}
        off_t result;
        if(o->u.file.zipped){uint64_t base=method==0?0:method==1?o->u.file.position:o->u.file.data.size;
            if((distance<0&&(uint64_t)(-(distance+1))+1>base)||(distance>=0&&(uint64_t)distance>INT64_MAX-base))RETURN(error_value(ERROR_INVALID_PARAMETER,extended?0:UINT32_MAX));
            result=(off_t)(base+(uint64_t)distance);o->u.file.position=(uint64_t)result;
        }else result=lseek(o->u.file.fd,(off_t)distance,(int)method);
        if(result<0)RETURN(error_value(posix_error(errno),extended?0:UINT32_MAX));
        if(extended){if(c->r8)store64(c->r8,(uint64_t)result);RETURN(1);}
        if(c->r8)store32(c->r8,(uint32_t)((uint64_t)result>>32));win64_set_error(0);RETURN((uint32_t)result);
    }
    if(!strcmp(name,"SetEndOfFile")||!strcmp(name,"FlushFileBuffers")) {
        object *o=file_object(c->rcx);if(!o)RETURN(0);if(!o->u.file.writable)RETURN(error_value(ERROR_ACCESS_DENIED,0));
        int status;if(!strcmp(name,"FlushFileBuffers"))status=fsync(o->u.file.fd);
        else{off_t position=lseek(o->u.file.fd,0,SEEK_CUR);status=position<0?-1:ftruncate(o->u.file.fd,position);}
        RETURN(status?error_value(posix_error(errno),0):1);
    }
    if(!strcmp(name,"GetFileType")){object *o=file_object(c->rcx);if(!o)RETURN(0);struct stat st;if(file_stat(o,&st))RETURN(error_value(posix_error(errno),0));RETURN(S_ISREG(st.st_mode)||S_ISDIR(st.st_mode)?1:0);}
    if(!strcmp(name,"GetFileInformationByHandle")) {
        object *o=file_object(c->rcx);if(!o)RETURN(0);struct stat st;if(file_stat(o,&st))RETURN(error_value(posix_error(errno),0));
        unsigned char *out=win64_pointer(c->rdx,52,1);memset(out,0,52);put32(out,0,file_attributes(&st,!o->u.file.zipped&&!o->u.file.cached&&readonly_at(o->u.file.fd,NULL)));stat_times(out,4,&st);
        put32(out,28,(uint32_t)st.st_dev);put32(out,32,(uint32_t)((uint64_t)st.st_size>>32));put32(out,36,(uint32_t)st.st_size);
        put32(out,40,(uint32_t)st.st_nlink);put32(out,44,(uint32_t)((uint64_t)st.st_ino>>32));put32(out,48,(uint32_t)st.st_ino);RETURN(1);
    }
    if(!strcmp(name,"GetFileTime")) {
        object *o=file_object(c->rcx);if(!o)RETURN(0);struct stat st;if(file_stat(o,&st))RETURN(error_value(posix_error(errno),0));
        if(c->rdx)store64(c->rdx,0);if(c->r8)store64(c->r8,file_time(st.st_atim));if(c->r9)store64(c->r9,file_time(st.st_mtim));RETURN(1);
    }
    if(!strcmp(name,"SystemTimeToFileTime")) {
        /* CryPak reads the FILETIME after a failed DOS date, so invalid input stores zero. */
        if(!c->rcx||!c->rdx)RETURN(error_value(ERROR_INVALID_PARAMETER,0));
        uint16_t fields[8];memcpy(fields,win64_pointer(c->rcx,16,0),16);
        uint64_t ticks=0;int ok=civil_to_filetime(fields[0],fields[1],fields[3],fields[4],fields[5],fields[6],fields[7],&ticks);
        store64(c->rdx,ticks);
        if(!ok)RETURN(error_value(ERROR_INVALID_PARAMETER,0));
        win64_set_error(0);RETURN(1);
    }
    if(!strcmp(name,"GetFileAttributesA")||!strcmp(name,"GetFileAttributesW")||!strcmp(name,"GetFileAttributesExA")||!strcmp(name,"GetFileAttributesExW")) {
        int extended=strstr(name,"Ex")!=NULL;path_info path;if(!guest_path(c->rcx,wide,0,&path))RETURN(extended?0:UINT32_MAX);
        struct stat st;if(!stat_path(&path,&st))RETURN(extended?0:UINT32_MAX);
        if(!extended)RETURN(file_attributes(&st,readonly_path(&path)));if(c->rdx)RETURN(error_value(ERROR_INVALID_PARAMETER,0));
        unsigned char *out=win64_pointer(c->r8,36,1);memset(out,0,36);put32(out,0,file_attributes(&st,readonly_path(&path)));stat_times(out,4,&st);
        put32(out,28,(uint32_t)((uint64_t)st.st_size>>32));put32(out,32,(uint32_t)st.st_size);RETURN(1);
    }
    if(!strcmp(name,"SetFileAttributesA")||!strcmp(name,"SetFileAttributesW")) {
        /* CryPak clears readonly (0x80) or sets archive (0x20) and ignores the
         * BOOL. Only the profile is mutable. Readonly drops the owner write bit;
         * any other mask restores it so a later save is not blocked. */
        uint32_t attr=(uint32_t)c->rdx;
        path_info path;if(!guest_path(c->rcx,wide,1,&path))RETURN(0);
        char basename[NAME_MAX+1];int parent=path_parent(&path,basename);if(parent<0)RETURN(0);
        struct stat st;
        if(fstatat(parent,basename,&st,AT_SYMLINK_NOFOLLOW)) {
            int saved=errno;close(parent);
            RETURN(error_value(saved==ENOENT?ERROR_FILE_NOT_FOUND:posix_error(saved),0));
        }
        if(S_ISLNK(st.st_mode)||(!S_ISREG(st.st_mode)&&!S_ISDIR(st.st_mode))) {
            close(parent);RETURN(error_value(ERROR_ACCESS_DENIED,0));
        }
        mode_t mode=(mode_t)(st.st_mode&0777);
        if(attr&1u)mode&=(mode_t)~(S_IWUSR|S_IWGRP|S_IWOTH);else mode|=(mode_t)S_IWUSR;
        if(S_ISDIR(st.st_mode))mode|=(mode_t)S_IXUSR;
        int status=fchmodat(parent,basename,mode,0),saved=errno;
        if(!status){status=fstatat(parent,basename,&st,AT_SYMLINK_NOFOLLOW);saved=errno;}
        if(!status && !readonly_set(parent,basename,(attr&1u)&&!!(st.st_mode&S_IWUSR))) {
            close(parent);RETURN(error_value(ERROR_NOT_ENOUGH_MEMORY,0));
        }
        close(parent);
        if(status)RETURN(error_value(posix_error(saved),0));
        static unsigned logged;if(logged<4){fprintf(stderr,"PREY_SET_ATTR wide=%d attr=0x%x\n",wide,attr);++logged;}
        win64_set_error(0);RETURN(1);
    }
    if(!strcmp(name,"GetDiskFreeSpaceA")||!strcmp(name,"GetDiskFreeSpaceW")) {
        struct statvfs fs;if(statvfs(game_root,&fs)||!fs.f_bsize)RETURN(error_value(ERROR_NOT_SUPPORTED,0));
        uint32_t sector=(uint32_t)fs.f_bsize;if(sector<512||sector>65536||(sector&(sector-1)))sector=4096;
        uint32_t per_cluster=8;uint64_t cluster=(uint64_t)sector*per_cluster;
        uint64_t total_bytes=(uint64_t)fs.f_blocks*(uint64_t)fs.f_frsize,free_bytes=(uint64_t)fs.f_bavail*(uint64_t)fs.f_frsize;
        uint32_t total=cluster?(uint32_t)(total_bytes/cluster>0xffffffffu?0xffffffffu:total_bytes/cluster):0;
        uint32_t free_clusters=cluster?(uint32_t)(free_bytes/cluster>0xffffffffu?0xffffffffu:free_bytes/cluster):0;
        if(c->rdx)store32(c->rdx,per_cluster);if(c->r8)store32(c->r8,sector);if(c->r9)store32(c->r9,free_clusters);
        if(ARG(4))store32(ARG(4),total);
        static unsigned logged;if(logged<4){fprintf(stderr,"DISK_SPACE sector=%u\n",sector);++logged;}
        win64_set_error(0);RETURN(1);
    }
    if(!strcmp(name,"CreateDirectoryA")||!strcmp(name,"CreateDirectoryW")||!strcmp(name,"DeleteFileA")||!strcmp(name,"DeleteFileW")||!strcmp(name,"RemoveDirectoryA")||!strcmp(name,"RemoveDirectoryW")) {
        path_info path;if(!guest_path(c->rcx,wide,1,&path))RETURN(0);
        int creating=!strncmp(name,"CreateDirectory",15);int inherit;if(creating&&!security(c->rdx,&inherit))RETURN(0);
        if(!*path.relative){if(!creating)RETURN(error_value(ERROR_ACCESS_DENIED,0));RETURN(mkdir(profile_root,0700)?error_value(errno==EEXIST?ERROR_ALREADY_EXISTS:posix_error(errno),0):1);}
        char basename[NAME_MAX+1];int parent=path_parent(&path,basename);if(parent<0)RETURN(0);
        struct stat st;int exists=!fstatat(parent,basename,&st,AT_SYMLINK_NOFOLLOW);
        if(exists&&S_ISLNK(st.st_mode)){close(parent);RETURN(error_value(ERROR_ACCESS_DENIED,0));}
        if(exists&&!creating&&!strncmp(name,"DeleteFile",10)&&
           (!(st.st_mode&S_IWUSR)||readonly_at(parent,basename))){close(parent);RETURN(error_value(ERROR_ACCESS_DENIED,0));}
        if(exists&&!creating)for(object *o=objects;o;o=o->next)
            if(o->type==OBJ_FILE&&o->u.file.dev==st.st_dev&&o->u.file.ino==st.st_ino&&!(o->u.file.share&4)) {
                close(parent);RETURN(error_value(ERROR_SHARING_VIOLATION,0));
            }
        int status=creating?mkdirat(parent,basename,0700):unlinkat(parent,basename,!strncmp(name,"RemoveDirectory",15)?AT_REMOVEDIR:0),saved=errno;
        if (!status){++directory_generation;pc_changed(&path);if(!creating)readonly_set(parent,basename,0);}
        close(parent);RETURN(status?error_value(creating&&saved==EEXIST?ERROR_ALREADY_EXISTS:posix_error(saved),0):1);
    }
    pthread_mutex_unlock(&kernel_mutex);return 0;
}
#undef RETURN
#undef ARG

void win64_kernel_filetime_self_test(void) {
    uint32_t saved=win64_get_error();
    uint16_t fields[8];uint64_t out=~UINT64_C(0),stack[8];
    win64_region_add((uintptr_t)fields,sizeof(fields),1);
    win64_region_add((uintptr_t)&out,sizeof(out),1);
    win64_region_add((uintptr_t)stack,sizeof(stack),1);
    struct {uint16_t year,month,day,hour,minute,second,ms;uint64_t expect;int ok;} cases[]={
        {1601,1,1,0,0,0,0,0,1},
        {1970,1,1,0,0,0,0,UINT64_C(116444736000000000),1},
        {1970,1,1,0,0,0,1,UINT64_C(116444736000010000),1},
        {1980,1,1,0,0,0,0,UINT64_C(119600064000000000),1},
        {2016,2,29,0,0,0,0,UINT64_C(131011776000000000),1},
        {2015,2,29,0,0,0,0,0,0},
    };
    for(unsigned i=0;i<sizeof(cases)/sizeof(cases[0]);++i){
        memset(fields,0,sizeof(fields));
        fields[0]=cases[i].year;fields[1]=cases[i].month;fields[2]=99;fields[3]=cases[i].day;
        fields[4]=cases[i].hour;fields[5]=cases[i].minute;fields[6]=cases[i].second;fields[7]=cases[i].ms;
        out=~UINT64_C(0);
        CPU c={0};c.rsp=(uintptr_t)&stack[4];c.rcx=(uintptr_t)fields;c.rdx=(uintptr_t)&out;
        if(!win64_dispatch_import(&c,"KERNEL32.dll","SystemTimeToFileTime")||c.rsp!=(uintptr_t)&stack[5]||(int)c.rax!=cases[i].ok||out!=cases[i].expect){
            fprintf(stderr,"STOP Win64 filetime case=%u rax=%" PRIu64 " out=0x%" PRIx64 "\n",i,c.rax,out);fflush(stderr);_Exit(73);
        }
    }
    out=~UINT64_C(0);CPU c={0};c.rsp=(uintptr_t)&stack[4];c.rcx=0;c.rdx=(uintptr_t)&out;
    if(!win64_dispatch_import(&c,"KERNEL32.dll","SystemTimeToFileTime")||c.rax||out!=~UINT64_C(0)){fprintf(stderr,"STOP Win64 filetime null\n");fflush(stderr);_Exit(73);}
    win64_region_remove((uintptr_t)fields);win64_region_remove((uintptr_t)&out);win64_region_remove((uintptr_t)stack);
    win64_set_error(saved);
    fprintf(stderr,"PREY_FILETIME_SELF_TEST epoch1601=1 unix=1 dos=1 leap=1 invalid=1 passed\n");
}

void win64_kernel_iocp_self_test(void) {
    uint64_t stack[16],key=1,overlapped=1,port;
    uint32_t bytes=9,saved=win64_get_error();
    CPU c;
    win64_region_add((uintptr_t)stack,sizeof(stack),1);
    win64_region_add((uintptr_t)&bytes,sizeof(bytes),1);
    win64_region_add((uintptr_t)&key,sizeof(key),1);
    win64_region_add((uintptr_t)&overlapped,sizeof(overlapped),1);
    memset(stack,0,sizeof(stack));
    c=(CPU){0};c.rsp=(uintptr_t)&stack[4];c.rcx=UINT64_MAX;
    if(!win64_dispatch_import(&c,"KERNEL32.dll","CreateIoCompletionPort")||c.rsp!=(uintptr_t)&stack[5]||!c.rax||win64_get_error()){
        fprintf(stderr,"STOP IOCP create rax=0x%" PRIx64 " error=%u\n",c.rax,win64_get_error());fflush(stderr);_Exit(73);
    }
    port=c.rax;
    c=(CPU){0};c.rsp=(uintptr_t)&stack[4];
    if(!win64_dispatch_import(&c,"KERNEL32.dll","CreateIoCompletionPort")||c.rax||win64_get_error()!=ERROR_INVALID_PARAMETER||c.rsp!=(uintptr_t)&stack[5]){
        fprintf(stderr,"STOP IOCP reject rax=0x%" PRIx64 " error=%u\n",c.rax,win64_get_error());fflush(stderr);_Exit(73);
    }
    bytes=9;key=1;overlapped=1;stack[9]=0;
    c=(CPU){0};c.rsp=(uintptr_t)&stack[4];c.rcx=port;c.rdx=(uintptr_t)&bytes;c.r8=(uintptr_t)&key;c.r9=(uintptr_t)&overlapped;
    if(!win64_dispatch_import(&c,"KERNEL32.dll","GetQueuedCompletionStatus")||c.rax||win64_get_error()!=WAIT_TIMEOUT||bytes||key||overlapped||c.rsp!=(uintptr_t)&stack[5]){
        fprintf(stderr,"STOP IOCP timeout rax=%" PRIu64 " error=%u bytes=%u\n",c.rax,win64_get_error(),bytes);fflush(stderr);_Exit(73);
    }
    c=(CPU){0};c.rsp=(uintptr_t)&stack[4];c.rcx=port;c.rdx=7;c.r8=0x11;c.r9=0x22;
    if(!win64_dispatch_import(&c,"KERNEL32.dll","PostQueuedCompletionStatus")||c.rax!=1||win64_get_error()||c.rsp!=(uintptr_t)&stack[5]){
        fprintf(stderr,"STOP IOCP post rax=%" PRIu64 " error=%u\n",c.rax,win64_get_error());fflush(stderr);_Exit(73);
    }
    bytes=0;key=0;overlapped=0;stack[9]=0;
    c=(CPU){0};c.rsp=(uintptr_t)&stack[4];c.rcx=port;c.rdx=(uintptr_t)&bytes;c.r8=(uintptr_t)&key;c.r9=(uintptr_t)&overlapped;
    if(!win64_dispatch_import(&c,"KERNEL32.dll","GetQueuedCompletionStatus")||c.rax!=1||bytes!=7||key!=0x11||overlapped!=0x22||win64_get_error()){
        fprintf(stderr,"STOP IOCP dequeue bytes=%u key=0x%" PRIx64 " ov=0x%" PRIx64 " error=%u\n",bytes,key,overlapped,win64_get_error());fflush(stderr);_Exit(73);
    }
    c=(CPU){0};c.rsp=(uintptr_t)&stack[4];c.rcx=UINT64_C(0x42);c.rdx=port;c.r8=0x99;c.r9=0;
    if(!win64_dispatch_import(&c,"KERNEL32.dll","CreateIoCompletionPort")||c.rax!=port||c.rsp!=(uintptr_t)&stack[5]){
        fprintf(stderr,"STOP IOCP associate rax=0x%" PRIx64 "\n",c.rax);fflush(stderr);_Exit(73);
    }
    if(!win64_iocp_post(port,3,0x99,0x55)){fprintf(stderr,"STOP IOCP helper post\n");fflush(stderr);_Exit(73);}
    bytes=0;key=0;overlapped=0;stack[9]=0;
    c=(CPU){0};c.rsp=(uintptr_t)&stack[4];c.rcx=port;c.rdx=(uintptr_t)&bytes;c.r8=(uintptr_t)&key;c.r9=(uintptr_t)&overlapped;
    if(!win64_dispatch_import(&c,"KERNEL32.dll","GetQueuedCompletionStatus")||c.rax!=1||bytes!=3||key!=0x99||overlapped!=0x55){
        fprintf(stderr,"STOP IOCP helper dequeue bytes=%u key=0x%" PRIx64 " ov=0x%" PRIx64 "\n",bytes,key,overlapped);fflush(stderr);_Exit(73);
    }
    c=(CPU){0};c.rsp=(uintptr_t)&stack[4];c.rcx=port;
    if(!win64_dispatch_import(&c,"KERNEL32.dll","CloseHandle")||c.rax!=1||c.rsp!=(uintptr_t)&stack[5]){
        fprintf(stderr,"STOP IOCP close rax=%" PRIu64 "\n",c.rax);fflush(stderr);_Exit(73);
    }
    c=(CPU){0};c.rsp=(uintptr_t)&stack[4];c.rcx=port;c.rdx=(uintptr_t)&bytes;c.r8=(uintptr_t)&key;c.r9=(uintptr_t)&overlapped;stack[9]=0;
    if(!win64_dispatch_import(&c,"KERNEL32.dll","GetQueuedCompletionStatus")||c.rax||win64_get_error()!=ERROR_INVALID_HANDLE){
        fprintf(stderr,"STOP IOCP closed rax=%" PRIu64 " error=%u\n",c.rax,win64_get_error());fflush(stderr);_Exit(73);
    }
    win64_region_remove((uintptr_t)stack);win64_region_remove((uintptr_t)&bytes);win64_region_remove((uintptr_t)&key);win64_region_remove((uintptr_t)&overlapped);
    win64_set_error(saved);
    fputs("PREY_IOCP_SELF_TEST create=1 timeout=1 post=1 dequeue=1 closed=1 passed\n",stderr);
}

static int attr_call(CPU *c,uint64_t *stack,const char *name) {
    c->rsp=(uintptr_t)&stack[4];
    return win64_dispatch_import(c,"KERNEL32.dll",name)&&c->rsp==(uintptr_t)&stack[5];
}
static void attr_fail(const char *what,uint64_t rax,uint32_t error) {
    fprintf(stderr,"STOP Win64 attr %s rax=0x%" PRIx64 " error=%u\n",what,rax,error);fflush(stderr);_Exit(73);
}

void win64_kernel_attr_self_test(void) {
    char dir[]="C:\\PreyProfile\\prey-attr-self";
    char file[]="C:\\PreyProfile\\prey-attr-self\\note.txt";
    char missing[]="C:\\PreyProfile\\prey-attr-self\\absent.txt";
    char game[]="C:\\Prey\\system.cfg";
    uint16_t wide[64];uint64_t stack[16],handle;uint32_t saved=win64_get_error(),before,after;
    CPU c;int i;
    win64_region_add((uintptr_t)dir,sizeof dir,1);win64_region_add((uintptr_t)file,sizeof file,1);
    win64_region_add((uintptr_t)missing,sizeof missing,1);win64_region_add((uintptr_t)game,sizeof game,1);
    win64_region_add((uintptr_t)wide,sizeof wide,1);win64_region_add((uintptr_t)stack,sizeof stack,1);
    for(i=0;file[i];++i)wide[i]=(uint16_t)(unsigned char)file[i];wide[i]=0;
    memset(&c,0,sizeof c);memset(stack,0,sizeof stack);c.rcx=(uintptr_t)file;attr_call(&c,stack,"DeleteFileA");
    memset(&c,0,sizeof c);memset(stack,0,sizeof stack);c.rcx=(uintptr_t)dir;attr_call(&c,stack,"RemoveDirectoryA");
    memset(&c,0,sizeof c);memset(stack,0,sizeof stack);c.rcx=(uintptr_t)dir;
    if(!attr_call(&c,stack,"CreateDirectoryA")||c.rax!=1)attr_fail("mkdir",c.rax,win64_get_error());
    memset(&c,0,sizeof c);memset(stack,0,sizeof stack);c.rcx=(uintptr_t)dir;
    if(!attr_call(&c,stack,"GetFileAttributesA")||c.rax!=0x10)attr_fail("dir attr",c.rax,win64_get_error());
    memset(&c,0,sizeof c);memset(stack,0,sizeof stack);c.rcx=(uintptr_t)file;c.rdx=GENERIC_WRITE;stack[9]=2;stack[10]=0x80;
    if(!attr_call(&c,stack,"CreateFileA")||c.rax==INVALID_HANDLE)attr_fail("create",c.rax,win64_get_error());
    handle=c.rax;memset(&c,0,sizeof c);memset(stack,0,sizeof stack);c.rcx=handle;
    if(!attr_call(&c,stack,"CloseHandle")||c.rax!=1)attr_fail("close create",c.rax,win64_get_error());
    memset(&c,0,sizeof c);memset(stack,0,sizeof stack);c.rcx=(uintptr_t)file;
    if(!attr_call(&c,stack,"GetFileAttributesA")||c.rax!=0x80)attr_fail("fresh attr",c.rax,win64_get_error());
    memset(&c,0,sizeof c);memset(stack,0,sizeof stack);c.rcx=(uintptr_t)file;c.rdx=1;
    if(!attr_call(&c,stack,"SetFileAttributesA")||c.rax!=1||win64_get_error())attr_fail("readonly",c.rax,win64_get_error());
    memset(&c,0,sizeof c);memset(stack,0,sizeof stack);c.rcx=(uintptr_t)file;
    if(!attr_call(&c,stack,"GetFileAttributesA")||c.rax!=1)attr_fail("readonly get",c.rax,win64_get_error());
    memset(&c,0,sizeof c);memset(stack,0,sizeof stack);c.rcx=(uintptr_t)file;c.rdx=GENERIC_WRITE;stack[9]=3;stack[10]=0x80;
    if(!attr_call(&c,stack,"CreateFileA")||c.rax!=INVALID_HANDLE||win64_get_error()!=ERROR_ACCESS_DENIED)attr_fail("readonly write",c.rax,win64_get_error());
    memset(&c,0,sizeof c);memset(stack,0,sizeof stack);c.rcx=(uintptr_t)file;c.rdx=0x80;
    if(!attr_call(&c,stack,"SetFileAttributesA")||c.rax!=1||win64_get_error())attr_fail("normal",c.rax,win64_get_error());
    memset(&c,0,sizeof c);memset(stack,0,sizeof stack);c.rcx=(uintptr_t)file;
    if(!attr_call(&c,stack,"GetFileAttributesA")||c.rax!=0x80)attr_fail("restored get",c.rax,win64_get_error());
    memset(&c,0,sizeof c);memset(stack,0,sizeof stack);c.rcx=(uintptr_t)file;c.rdx=GENERIC_WRITE;stack[9]=3;stack[10]=0x80;
    if(!attr_call(&c,stack,"CreateFileA")||c.rax==INVALID_HANDLE)attr_fail("restored write",c.rax,win64_get_error());
    handle=c.rax;memset(&c,0,sizeof c);memset(stack,0,sizeof stack);c.rcx=handle;
    if(!attr_call(&c,stack,"CloseHandle")||c.rax!=1)attr_fail("close restored",c.rax,win64_get_error());
    memset(&c,0,sizeof c);memset(stack,0,sizeof stack);c.rcx=(uintptr_t)wide;c.rdx=0x20;
    if(!attr_call(&c,stack,"SetFileAttributesW")||c.rax!=1||win64_get_error())attr_fail("wide",c.rax,win64_get_error());
    memset(&c,0,sizeof c);memset(stack,0,sizeof stack);c.rcx=(uintptr_t)file;
    if(!attr_call(&c,stack,"GetFileAttributesA")||c.rax!=0x80)attr_fail("wide get",c.rax,win64_get_error());
    memset(&c,0,sizeof c);memset(stack,0,sizeof stack);c.rcx=0;c.rdx=0x80;
    if(!attr_call(&c,stack,"SetFileAttributesA")||c.rax||win64_get_error()!=ERROR_INVALID_PARAMETER)attr_fail("null",c.rax,win64_get_error());
    memset(&c,0,sizeof c);memset(stack,0,sizeof stack);c.rcx=(uintptr_t)missing;c.rdx=0x80;
    if(!attr_call(&c,stack,"SetFileAttributesA")||c.rax||win64_get_error()!=ERROR_FILE_NOT_FOUND)attr_fail("missing",c.rax,win64_get_error());
    memset(&c,0,sizeof c);memset(stack,0,sizeof stack);c.rcx=(uintptr_t)game;
    if(!attr_call(&c,stack,"GetFileAttributesA"))attr_fail("game get",c.rax,win64_get_error());
    before=(uint32_t)c.rax;
    memset(&c,0,sizeof c);memset(stack,0,sizeof stack);c.rcx=(uintptr_t)game;c.rdx=1;
    if(!attr_call(&c,stack,"SetFileAttributesA")||c.rax||win64_get_error()!=ERROR_ACCESS_DENIED)attr_fail("game deny",c.rax,win64_get_error());
    memset(&c,0,sizeof c);memset(stack,0,sizeof stack);c.rcx=(uintptr_t)game;
    if(!attr_call(&c,stack,"GetFileAttributesA"))attr_fail("game reget",c.rax,win64_get_error());
    after=(uint32_t)c.rax;if(before!=after)attr_fail("game mutated",after,before);
    memset(&c,0,sizeof c);memset(stack,0,sizeof stack);c.rcx=(uintptr_t)file;
    if(!attr_call(&c,stack,"DeleteFileA")||c.rax!=1)attr_fail("unlink",c.rax,win64_get_error());
    memset(&c,0,sizeof c);memset(stack,0,sizeof stack);c.rcx=(uintptr_t)dir;
    if(!attr_call(&c,stack,"RemoveDirectoryA")||c.rax!=1)attr_fail("rmdir",c.rax,win64_get_error());
    win64_region_remove((uintptr_t)dir);win64_region_remove((uintptr_t)file);win64_region_remove((uintptr_t)missing);
    win64_region_remove((uintptr_t)game);win64_region_remove((uintptr_t)wide);win64_region_remove((uintptr_t)stack);
    win64_set_error(saved);
    fputs("PREY_SET_ATTR_SELF_TEST normal=1 readonly=1 restored=1 wide=1 denied=1 missing=1 passed\n",stderr);
}

/* Tests call the public Win64 ABI dispatcher with registered guest buffers.
 * No Steam objects or original game/profile files are created by this test. */
static void test_require(int ok,const char *what) {if(!ok){fprintf(stderr,"STOP kernel self-test %s error=%u\n",what,win64_get_error());exit(73);}}
static uint64_t test_call(const char *name,const uint64_t args[8]) {
    CPU c={0};uint64_t stack[16]={0};c.rsp=(uint64_t)(uintptr_t)stack;
    c.rcx=args[0];c.rdx=args[1];c.r8=args[2];c.r9=args[3];for(unsigned i=4;i<8;++i)stack[5+i-4]=args[i];
    win64_region_add(c.rsp,sizeof(stack),1);test_require(win64_kernel_call(&c,name),"unhandled test API");
    test_require(c.rsp==(uint64_t)(uintptr_t)stack,"kernel must preserve guest RSP");win64_region_remove(c.rsp);return c.rax;
}
static void *test_signal_event(void *argument) {
    struct timespec delay={0,1000000};while(nanosleep(&delay,&delay)&&errno==EINTR){}
    CPU c={0};c.rcx=*(const uint64_t *)argument;
    return (void *)(uintptr_t)(!win64_kernel_call(&c,"SetEvent")||c.rax!=1);
}
static void *test_signal_reset_before_resume(void *argument) {
    uint64_t id=*(const uint64_t *)argument;
    for(unsigned attempt=0;attempt<1000;++attempt) {
        pthread_mutex_lock(&kernel_mutex);handle *h=find_handle(id);int pending=0;
        if(h)for(waiter *w=waiters;w;w=w->next)for(unsigned i=0;i<w->count;++i)
            if(!w->done&&w->selected[i]==h->obj)pending=1;
        if(pending) {
            /* Force the valid schedule in which SetEvent and ResetEvent both
             * finish before the waiting native thread can resume. */
            h->obj->u.event.signaled=1;notify_waiters();h->obj->u.event.signaled=0;
            pthread_mutex_unlock(&kernel_mutex);return NULL;
        }
        pthread_mutex_unlock(&kernel_mutex);struct timespec delay={0,1000000};nanosleep(&delay,NULL);
    }
    return (void *)1;
}
static int mapping_nx(uint64_t address) {
    FILE *f=fopen("/proc/self/maps","r");if(!f)return 0;char line[512],permissions[5];uint64_t first,last;int result=0;
    while(fgets(line,sizeof(line),f))if(sscanf(line,"%"SCNx64"-%"SCNx64" %4s",&first,&last,permissions)==3 && address>=first&&address<last){result=permissions[2]!='x';break;}
    fclose(f);return result;
}
#define CALL(name,...) test_call((name),(uint64_t[8]){__VA_ARGS__})
#define ADDRESS(p) ((uint64_t)(uintptr_t)(p))
/* Lock-free semaphore stress (PERF-PLAN 1.1): producers release through the direct import handler,
 * consumers wait with short timeouts; every unit must arrive exactly once. */
typedef struct {uint64_t sem;int releases;_Atomic int *consumed;int total;_Atomic int *failed;} sem_stress;
static void *sem_stress_producer(void *argument) {
    sem_stress *t=argument;
    for(int i=0;i<t->releases;++i){
        CPU c={0};c.rcx=t->sem;c.rdx=1;c.r8=0;
        if(!win64_kernel_fast_release_semaphore(&c)||c.rax!=1){atomic_store(t->failed,1);break;}
        if(!(i&255))sched_yield();
    }
    return NULL;
}
static void *sem_stress_consumer(void *argument) {
    sem_stress *t=argument;int idle=0;
    while(atomic_load(t->consumed)<t->total&&!atomic_load(t->failed)){
        CPU c={0};c.rcx=t->sem;c.rdx=20;
        if(!win64_kernel_fast_wait_single(&c)){atomic_store(t->failed,1);break;}
        if(c.rax==0){atomic_fetch_add(t->consumed,1);idle=0;}
        else if(c.rax!=WAIT_TIMEOUT||++idle>200){atomic_store(t->failed,1);break;}
    }
    return NULL;
}
typedef struct {uint64_t ids[2];uint64_t result;} sem_multi;
static void *sem_multi_waiter(void *argument) {
    sem_multi *m=argument;CPU c={0};uint64_t stack[16]={0};c.rsp=(uint64_t)(uintptr_t)stack;
    win64_region_add(c.rsp,sizeof(stack),1);
    c.rcx=2;c.rdx=(uint64_t)(uintptr_t)m->ids;c.r8=0;c.r9=2000;
    m->result=win64_kernel_call(&c,"WaitForMultipleObjects")?c.rax:UINT64_MAX;
    win64_region_remove(c.rsp);return NULL;
}
static void test_semaphore_stress(void) {
    uint64_t sem=test_call("CreateSemaphoreA",(uint64_t[8]){0,0,1<<20,0});
    test_require(sem!=0,"stress semaphore");
    _Atomic int consumed=0,failed=0;
    sem_stress t={sem,5000,&consumed,4*5000,&failed};
    pthread_t threads[8];
    for(int i=0;i<4;++i)test_require(!pthread_create(&threads[i],NULL,sem_stress_consumer,&t),"stress consumer");
    for(int i=4;i<8;++i)test_require(!pthread_create(&threads[i],NULL,sem_stress_producer,&t),"stress producer");
    for(int i=0;i<8;++i)pthread_join(threads[i],NULL);
    CPU probe={0};probe.rcx=sem;probe.rdx=0;win64_kernel_fast_wait_single(&probe);
    test_require(!atomic_load(&failed)&&atomic_load(&consumed)==t.total&&probe.rax==WAIT_TIMEOUT,"lock-free semaphore stress: units lost or duplicated");
    /* A WaitForMultipleObjects waiter (locked path) must be woken by a lock-free release. */
    sem_multi m={{test_call("CreateEventA",(uint64_t[8]){0,0,0,0}),sem},0};
    win64_region_add((uint64_t)(uintptr_t)m.ids,sizeof(m.ids),0);
    pthread_t waiter;test_require(!pthread_create(&waiter,NULL,sem_multi_waiter,&m),"multi waiter");
    struct timespec delay={0,5000000};nanosleep(&delay,NULL);
    CPU c={0};c.rcx=sem;c.rdx=1;win64_kernel_fast_release_semaphore(&c);
    pthread_join(waiter,NULL);
    test_require(m.result==1,"lock-free release wakes a WaitForMultipleObjects waiter");
    test_require(test_call("CloseHandle",(uint64_t[8]){m.ids[0]})&&test_call("CloseHandle",(uint64_t[8]){sem}),"close stress handles");
    win64_region_remove((uint64_t)(uintptr_t)m.ids);
    fprintf(stderr,"PREY_FASTSEM_SELF_TEST units=%d multi=1 fast=%d passed\n",t.total,fastsem_on());
}
static int mutex_waiter_pending(uint64_t id) {
    pthread_mutex_lock(&kernel_mutex);handle *h=find_handle(id);int pending=0;
    if(h)for(waiter *w=waiters;w;w=w->next)for(unsigned i=0;i<w->count;++i)
        if(!w->done && w->selected[i]==h->obj)pending=1;
    pthread_mutex_unlock(&kernel_mutex);return pending;
}
static void *mutex_owner_probe(void *argument) {
    uint64_t *slot=argument;uint64_t handle=slot[0];
    slot[1]=test_call("WaitForSingleObject",(uint64_t[8]){handle,0});
    slot[2]=test_call("ReleaseMutex",(uint64_t[8]){handle});
    slot[3]=win64_get_error();
    slot[4]=test_call("WaitForSingleObject",(uint64_t[8]){handle,5000});
    slot[5]=test_call("ReleaseMutex",(uint64_t[8]){handle});
    return NULL;
}
void win64_kernel_mutex_self_test(void) {
    char name[]="Local\\PreyPortMutexSelfTest",ex_name[]="Local\\PreyPortMutexExSelfTest";
    win64_region_add(ADDRESS(name),sizeof(name),0);win64_region_add(ADDRESS(ex_name),sizeof(ex_name),0);
    test_require(!CALL("OpenMutexA",0x1f0001,0,ADDRESS(name))&&win64_get_error()==ERROR_FILE_NOT_FOUND,"absent mutex");
    uint64_t owned=CALL("CreateMutexA",0,1,ADDRESS(name));
    test_require(owned&&win64_get_error()==0,"create owned mutex");
    test_require(CALL("WaitForSingleObject",owned,0)==0,"owner recursive wait");
    test_require(CALL("ReleaseMutex",owned)==1&&CALL("ReleaseMutex",owned)==1,"owner drops both levels");
    test_require(!CALL("ReleaseMutex",owned)&&win64_get_error()==ERROR_NOT_OWNER,"release of free mutex");
    test_require(CALL("WaitForSingleObject",owned,0)==0,"creator owns it for the foreign probe");
    uint64_t slots[6]={owned};pthread_t probe=0;
    test_require(!pthread_create(&probe,NULL,mutex_owner_probe,slots),"mutex probe thread");
    int pending=0;for(int i=0;i<3000&&!(pending=mutex_waiter_pending(owned));++i){struct timespec delay={0,1000000};nanosleep(&delay,NULL);}
    test_require(pending,"foreign waiter blocked");
    test_require(slots[1]==WAIT_TIMEOUT&&slots[2]==0&&slots[3]==ERROR_NOT_OWNER,"foreign wait and release denied");
    test_require(CALL("ReleaseMutex",owned)==1,"owner hands mutex to waiter");
    test_require(!pthread_join(probe,NULL),"mutex probe join");
    test_require(slots[4]==0&&slots[5]==1,"waiter acquired then released");
    test_require(CALL("WaitForSingleObject",owned,0)==0&&CALL("ReleaseMutex",owned)==1,"creator reacquires after waiter");
    uint64_t alias=CALL("CreateMutexA",0,1,ADDRESS(name));
    test_require(alias&&win64_get_error()==ERROR_ALREADY_EXISTS,"named mutex alias");
    test_require(!CALL("ReleaseMutex",alias)&&win64_get_error()==ERROR_NOT_OWNER,"alias does not start owned");
    test_require(CALL("WaitForSingleObject",alias,0)==0&&CALL("ReleaseMutex",alias)==1,"alias acquires after create");
    test_require(CALL("CloseHandle",owned)&&CALL("CloseHandle",alias),"mutex close");
    test_require(!CALL("OpenMutexA",0x1f0001,0,ADDRESS(name))&&win64_get_error()==ERROR_FILE_NOT_FOUND,"mutex name lifetime");
    uint64_t free_mutex=CALL("CreateMutexA",0,0,0);
    test_require(free_mutex&&win64_get_error()==0&&CALL("WaitForSingleObject",free_mutex,0)==0,"unowned mutex is signaled");
    test_require(CALL("ReleaseMutex",free_mutex)==1&&CALL("CloseHandle",free_mutex),"unowned mutex cleanup");
    test_require(!CALL("CreateMutexExA",0,ADDRESS(ex_name),4,0x1f0001)&&win64_get_error()==ERROR_INVALID_PARAMETER,"mutex ex rejects unknown flags");
    uint64_t ex=CALL("CreateMutexExA",0,ADDRESS(ex_name),1,0x1f0001);
    test_require(ex&&win64_get_error()==0&&CALL("ReleaseMutex",ex)==1&&CALL("CloseHandle",ex),"mutex ex initial owner");
    test_require(!CALL("OpenMutexW",0x1f0001,0,0)&&win64_get_error()==ERROR_INVALID_PARAMETER,"open mutex null name");
    win64_region_remove(ADDRESS(name));win64_region_remove(ADDRESS(ex_name));
    fprintf(stderr,"PREY_MUTEX_SELF_TEST owned_recursive=1 foreign_denied=1 waiter_handoff=1 named_alias=1 unowned_signaled=1 ex_flags=1 passed\n");
}
void win64_kernel_crt_stat_self_test(void) {
    char root[]="C:/Prey",file[]="C:/Prey/system.cfg",missing[]="C:/Prey/no-such-prey-stat";
    unsigned char buf[56];uint16_t mode=0;int32_t size=0;int err=-1;
    win64_region_add(ADDRESS(root),sizeof(root),0);win64_region_add(ADDRESS(file),sizeof(file),0);
    win64_region_add(ADDRESS(missing),sizeof(missing),0);win64_region_add(ADDRESS(buf),sizeof(buf),1);
    memset(buf,0xab,sizeof(buf));
    test_require(!win64_kernel_crt_stat(ADDRESS(root),0,ADDRESS(buf),1,&err)&&!err,"stat game root");
    memcpy(&mode,buf+6,2);test_require((mode&0xf000)==0x4000,"game root mode is directory");
    memset(buf,0xab,sizeof(buf));err=-1;
    test_require(!win64_kernel_crt_stat(ADDRESS(file),0,ADDRESS(buf),1,&err)&&!err,"stat system.cfg");
    memcpy(&mode,buf+6,2);memcpy(&size,buf+20,4);test_require((mode&0xf000)==0x8000&&size>0,"system.cfg is a nonempty file");
    err=0;test_require(win64_kernel_crt_stat(ADDRESS(missing),0,ADDRESS(buf),1,&err)==-1&&err==2,"missing stat is ENOENT");
    win64_region_remove(ADDRESS(root));win64_region_remove(ADDRESS(file));win64_region_remove(ADDRESS(missing));win64_region_remove(ADDRESS(buf));
    fprintf(stderr,"PREY_CRT_STAT_SELF_TEST directory_mode=0x4000 file_mode=0x8000 missing_errno=2 passed\n");
}
void win64_kernel_copy_self_test(void) {
    char src[]="C:/Users/Android/copy-src.bin",dst[]="C:/Users/Android/copy-dst.bin";
    char missing[]="C:/Users/Android/copy-missing.bin",game_dst[]="C:/Prey/copy-denied.bin";
    char payload[]="prey-copy";unsigned char out[16];uint32_t got=0;
    win64_region_add(ADDRESS(src),sizeof(src),0);win64_region_add(ADDRESS(dst),sizeof(dst),0);
    win64_region_add(ADDRESS(missing),sizeof(missing),0);win64_region_add(ADDRESS(game_dst),sizeof(game_dst),0);
    win64_region_add(ADDRESS(payload),sizeof(payload),0);win64_region_add(ADDRESS(out),sizeof(out),1);
    win64_region_add(ADDRESS(&got),sizeof(got),1);
    uint64_t file=CALL("CreateFileA",ADDRESS(src),GENERIC_WRITE,0,0,2,0x80,0);
    test_require(file!=INVALID_HANDLE,"create copy source");
    test_require(CALL("WriteFile",file,ADDRESS(payload),sizeof(payload)-1,ADDRESS(&got),0)==1&&got==sizeof(payload)-1,"write copy source");
    test_require(CALL("CloseHandle",file)==1,"close copy source");
    test_require(CALL("CopyFileA",ADDRESS(src),ADDRESS(dst),0)==1&&win64_get_error()==0,"copy overwrite");
    test_require(!CALL("CopyFileA",ADDRESS(src),ADDRESS(dst),1)&&win64_get_error()==ERROR_FILE_EXISTS,"fail if exists");
    memset(out,0,sizeof(out));got=0;
    file=CALL("CreateFileA",ADDRESS(dst),GENERIC_READ,1,0,3,0x80,0);
    test_require(file!=INVALID_HANDLE&&CALL("ReadFile",file,ADDRESS(out),sizeof(payload)-1,ADDRESS(&got),0)==1,"read copy");
    test_require(got==sizeof(payload)-1&&!memcmp(out,payload,got),"copied bytes");
    test_require(CALL("CloseHandle",file)==1,"close copy dest");
    test_require(!CALL("CopyFileA",ADDRESS(missing),ADDRESS(dst),0)&&win64_get_error()==ERROR_FILE_NOT_FOUND,"missing source");
    test_require(!CALL("CopyFileA",ADDRESS(src),ADDRESS(game_dst),0)&&win64_get_error()==ERROR_ACCESS_DENIED,"game tree copy denied");
    test_require(CALL("DeleteFileA",ADDRESS(src))&&CALL("DeleteFileA",ADDRESS(dst)),"copy cleanup");
    win64_set_error(0);
    win64_region_remove(ADDRESS(src));win64_region_remove(ADDRESS(dst));win64_region_remove(ADDRESS(missing));
    win64_region_remove(ADDRESS(game_dst));win64_region_remove(ADDRESS(payload));win64_region_remove(ADDRESS(out));win64_region_remove(ADDRESS(&got));
    fprintf(stderr,"PREY_COPY_SELF_TEST bytes=%u fail_exists=80 game_denied=5 passed\n",got);
}
void win64_kernel_roots_self_test(void) {
    char base[]="/data/local/tmp/frostpunk/roots-XXXXXX",game[PATH_MAX],profile[PATH_MAX];
    test_require(mkdtemp(base)!=NULL,"root fixture directory");
    test_require(snprintf(game,sizeof(game),"%s/game",base)>0 && snprintf(profile,sizeof(profile),"%s/profile",base)>0,"root fixture paths");
    test_require(!mkdir(game,0700)&&!mkdir(profile,0700),"root fixture children");
    pid_t child=fork();test_require(child>=0,"root fixture fork");
    if(!child) {
        path_info path;int ok=!win64_kernel_configure_roots(base,profile) &&
            !win64_kernel_configure_roots("relative",profile) &&
            win64_kernel_configure_roots(game,profile) && !win64_kernel_configure_roots(game,profile) &&
            translate_path(guest_profile,&path,1) && path.profile && !*path.relative &&
            translate_path("c:/PREYPROFILE/AppData",&path,1) && path.profile && !strcmp(path.relative,"AppData") &&
            !translate_path("C:/PreyProfileEvil",&path,1) &&
            !translate_path("C:/PreyProfile/../escape",&path,1) && win64_get_error()==ERROR_ACCESS_DENIED &&
            translate_path(game,&path,0) && !path.profile && !*path.relative &&
            translate_path(profile,&path,1) && path.profile && !*path.relative &&
            translate_path("C:",&path,0) && !path.profile && !*path.relative &&
            translate_path("c:",&path,0) && !path.profile && !*path.relative &&
            !translate_path("C:relative",&path,0) && win64_get_error()==ERROR_PATH_NOT_FOUND &&
            !translate_path("C:/",&path,0) && win64_get_error()==ERROR_PATH_NOT_FOUND &&
            !translate_path("C:",&path,1) && win64_get_error()==ERROR_ACCESS_DENIED &&
            !translate_path(game,&path,1) && win64_get_error()==ERROR_ACCESS_DENIED;
        pthread_once(&kernel_once,initialize);
        ok=ok&&!win64_kernel_configure_roots(game,profile);_exit(ok?0:1);
    }
    int status;test_require(waitpid(child,&status,0)==child&&WIFEXITED(status)&&!WEXITSTATUS(status),"host root configuration/alias/isolation");
    test_require(!rmdir(game)&&!rmdir(profile)&&!rmdir(base),"root fixture cleanup");
    fprintf(stderr,"KERNEL_ROOTS_SELF_TEST existing_disjoint_directories=1 overlap_rejected=1 immutable_after_first_API=1 physical_and_Windows_aliases=1 game_writes_denied=1 passed\n");
}
void win64_kernel_overlapped_self_test(void) {
    char path[]="C:/Users/Android/ov-self.bin";
    unsigned char payload[8]={0x10,0x21,0x32,0x43,0x54,0x65,0x76,0x87},out[8];
    uint32_t got=0;uint64_t pos=0,key=0,packet_ov=0;uint32_t packet_bytes=0;
    struct { uint64_t internal, internal_high, offset, hevent; } ov;
    win64_region_add(ADDRESS(path),sizeof(path),0);win64_region_add(ADDRESS(payload),sizeof(payload),0);
    win64_region_add(ADDRESS(out),sizeof(out),1);win64_region_add(ADDRESS(&got),sizeof(got),1);
    win64_region_add(ADDRESS(&ov),sizeof(ov),1);win64_region_add(ADDRESS(&pos),sizeof(pos),1);
    win64_region_add(ADDRESS(&packet_bytes),sizeof(packet_bytes),1);win64_region_add(ADDRESS(&key),sizeof(key),1);
    win64_region_add(ADDRESS(&packet_ov),sizeof(packet_ov),1);
    uint64_t file=CALL("CreateFileA",ADDRESS(path),GENERIC_READ|GENERIC_WRITE,0,0,2,0x80,0);
    test_require(file!=INVALID_HANDLE,"ov create");
    test_require(CALL("WriteFile",file,ADDRESS(payload),8,ADDRESS(&got),0)==1&&got==8,"ov seed");
    uint64_t event=CALL("CreateEventA",0,0,0,0);test_require(event,"ov event");
    memset(&ov,0,sizeof(ov));ov.offset=2;ov.hevent=event;memset(out,0,sizeof(out));got=0;
    test_require(CALL("ReadFile",file,ADDRESS(out),3,ADDRESS(&got),ADDRESS(&ov))==1,"ov read");
    test_require(got==3&&out[0]==0x32&&out[1]==0x43&&out[2]==0x54,"ov bytes");
    test_require(ov.internal==0&&ov.internal_high==3,"ov internal");
    test_require(CALL("WaitForSingleObject",event,0)==0,"ov event signaled");
    test_require(CALL("SetFilePointerEx",file,0,ADDRESS(&pos),1)==1&&pos==8,"ov leaves file pointer");
    got=0;test_require(CALL("GetOverlappedResult",file,ADDRESS(&ov),ADDRESS(&got),1)==1&&got==3,"completed result does not wait");
    ov.internal=0x103;got=0;
    test_require(!CALL("GetOverlappedResult",file,ADDRESS(&ov),ADDRESS(&got),0)&&win64_get_error()==ERROR_IO_INCOMPLETE,"pending without wait");
    test_require(CALL("CloseHandle",file)==1,"ov close seed");
    file=CALL("CreateFileA",ADDRESS(path),GENERIC_READ,1,0,3,0x40000000u|0x80u,0);
    test_require(file!=INVALID_HANDLE,"ov flag create");
    memset(out,0,sizeof(out));got=0;
    test_require(CALL("ReadFile",file,ADDRESS(out),2,ADDRESS(&got),0)==1&&got==2&&out[0]==0x10&&out[1]==0x21,"sync read on overlapped handle");
    uint64_t port=CALL("CreateIoCompletionPort",INVALID_HANDLE,0,0,0);test_require(port,"ov port");
    test_require(CALL("CreateIoCompletionPort",file,port,0x77,0)==port,"ov associate");
    uint64_t manual=CALL("CreateEventA",0,1,0,0);test_require(manual,"ov manual event");
    memset(&ov,0,sizeof(ov));ov.offset=5;ov.hevent=manual;memset(out,0,sizeof(out));got=99;
    test_require(CALL("ReadFile",file,ADDRESS(out),3,ADDRESS(&got),ADDRESS(&ov))==1,"ov iocp read");
    test_require(got==3&&out[0]==0x65&&out[1]==0x76&&out[2]==0x87&&ov.internal==0&&ov.internal_high==3,"ov iocp bytes");
    test_require(CALL("WaitForSingleObject",manual,0)==0,"ov manual event signaled");
    pos=0;test_require(CALL("SetFilePointerEx",file,0,ADDRESS(&pos),1)==1&&pos==2,"overlapped read leaves sync pointer");
    packet_bytes=0;key=0;packet_ov=0;
    test_require(CALL("GetQueuedCompletionStatus",port,ADDRESS(&packet_bytes),ADDRESS(&key),ADDRESS(&packet_ov),0)==1,"ov dequeue");
    test_require(packet_bytes==3&&key==0x77&&packet_ov==ADDRESS(&ov),"ov packet");
    test_require(CALL("CloseHandle",file)&&CALL("CloseHandle",event)&&CALL("CloseHandle",manual)&&CALL("CloseHandle",port),"ov close");
    test_require(CALL("DeleteFileA",ADDRESS(path)),"ov cleanup");
    win64_region_remove(ADDRESS(path));win64_region_remove(ADDRESS(payload));win64_region_remove(ADDRESS(out));
    win64_region_remove(ADDRESS(&got));win64_region_remove(ADDRESS(&ov));win64_region_remove(ADDRESS(&pos));
    win64_region_remove(ADDRESS(&packet_bytes));win64_region_remove(ADDRESS(&key));win64_region_remove(ADDRESS(&packet_ov));
    fprintf(stderr,"PREY_OV_SELF_TEST offset_read=1 pointer_stable=1 event=1 iocp_packet=1 sync_on_overlapped_handle=1 passed\n");
}
void win64_kernel_self_test(void) {
    uint32_t saved_error=win64_get_error();
    char event_name[]="Local\\FrostpunkKernelSelfTestEvent",mapping_name[]="Local\\FrostpunkKernelSelfTestMapping";
    win64_region_add(ADDRESS(event_name),sizeof(event_name),0);win64_region_add(ADDRESS(mapping_name),sizeof(mapping_name),0);
    test_require(!CALL("OpenEventA",SYNCHRONIZE,0,ADDRESS(event_name))&&win64_get_error()==2,"absent event must remain absent");
    uint64_t event=CALL("CreateEventA",0,0,0,ADDRESS(event_name));test_require(event!=0,"create event");
    test_require(CALL("WaitForSingleObject",event,0)==WAIT_TIMEOUT,"unsignaled event timeout");
    test_require(CALL("SetEvent",event)==1&&CALL("WaitForSingleObject",event,0)==0,"signal auto event");
    test_require(CALL("WaitForSingleObject",event,0)==WAIT_TIMEOUT,"auto event consumption");
    uint64_t alias=CALL("CreateEventA",0,1,1,ADDRESS(event_name));test_require(alias&&win64_get_error()==183,"named create alias");
    test_require(CALL("WaitForSingleObject",alias,0)==WAIT_TIMEOUT,"existing event ignores initial state");
    test_require(CALL("CloseHandle",event)&&CALL("CloseHandle",alias),"event close");
    test_require(!CALL("OpenEventA",SYNCHRONIZE,0,ADDRESS(event_name))&&win64_get_error()==2,"named lifetime");
    uint64_t asynchronous=CALL("CreateEventA",0,0,0,0);pthread_t signaler=0;
    test_require(asynchronous&&!pthread_create(&signaler,NULL,test_signal_event,&asynchronous),"native wake helper");
    test_require(CALL("WaitForSingleObject",asynchronous,1000)==0,"blocking event wake");
    void *thread_result;test_require(!pthread_join(signaler,&thread_result)&&!thread_result&&CALL("CloseHandle",asynchronous),"wake helper join");
    uint64_t immediate_reset=CALL("CreateEventA",0,1,0,0);signaler=0;
    test_require(immediate_reset&&!pthread_create(&signaler,NULL,test_signal_reset_before_resume,&immediate_reset),"manual reset schedule helper");
    test_require(CALL("WaitForSingleObject",immediate_reset,1000)==0,"completed manual wake survives immediate reset");
    test_require(!pthread_join(signaler,&thread_result)&&!thread_result&&CALL("WaitForSingleObject",immediate_reset,0)==WAIT_TIMEOUT,"manual event is reset after completed wake");
    test_require(CALL("CloseHandle",immediate_reset),"close reset schedule event");
    uint64_t pair[2]={CALL("CreateEventA",0,0,1,0),CALL("CreateEventA",0,0,0,0)};
    win64_region_add(ADDRESS(pair),sizeof(pair),0);
    test_require(CALL("WaitForMultipleObjects",2,ADDRESS(pair),1,0)==WAIT_TIMEOUT&&CALL("WaitForSingleObject",pair[0],0)==0,"wait-all cannot consume early signal");
    test_require(CALL("SetEvent",pair[0])&&CALL("SetEvent",pair[1])&&CALL("WaitForMultipleObjects",2,ADDRESS(pair),1,0)==0,"atomic wait-all satisfaction");
    test_require(CALL("WaitForSingleObject",pair[0],0)==WAIT_TIMEOUT&&CALL("WaitForSingleObject",pair[1],0)==WAIT_TIMEOUT,"wait-all auto event consumption");
    test_require(CALL("CloseHandle",pair[0])&&CALL("CloseHandle",pair[1]),"close wait-all handles");win64_region_remove(ADDRESS(pair));
    uint64_t manual=CALL("CreateEventA",0,1,1,0);
    test_require(CALL("WaitForSingleObject",manual,0)==0&&CALL("WaitForSingleObject",manual,0)==0,"manual state persists");
    test_require(CALL("ResetEvent",manual)&&CALL("WaitForSingleObject",manual,0)==WAIT_TIMEOUT,"manual reset");
    uint64_t semaphore=CALL("CreateSemaphoreA",0,1,2,0);
    test_require(semaphore&&CALL("WaitForSingleObject",semaphore,0)==0,"semaphore initial count");
    test_require(CALL("ReleaseSemaphore",semaphore,2,0)==1,"semaphore release");
    test_require(!CALL("ReleaseSemaphore",semaphore,1,0)&&win64_get_error()==ERROR_TOO_MANY_POSTS,"semaphore maximum");
    test_require(CALL("WaitForSingleObject",semaphore,0)==0&&CALL("WaitForSingleObject",semaphore,0)==0&&CALL("WaitForSingleObject",semaphore,0)==WAIT_TIMEOUT,"semaphore consumption");
    test_require(CALL("CloseHandle",manual)&&CALL("CloseHandle",semaphore),"close synchronization handles");
    test_semaphore_stress();
    test_require(!CALL("OpenFileMappingA",4,0,ADDRESS(mapping_name))&&win64_get_error()==2,"absent mapping must remain absent");
    uint64_t mapping=CALL("CreateFileMappingA",INVALID_HANDLE,0,4,0,65536,ADDRESS(mapping_name));test_require(mapping,"anonymous named mapping");
    uint64_t reopened=CALL("OpenFileMappingA",6,0,ADDRESS(mapping_name));test_require(reopened,"open own mapping");
    uint64_t first=CALL("MapViewOfFile",mapping,6,0,0,0),second=CALL("MapViewOfFile",reopened,4,0,0,0);
    test_require(first&&second,"map views");
    test_require(mapping_nx(first)&&mapping_nx(second),"mapped views must be NX");
    const unsigned char *zero=win64_pointer(first,65536,0);for(unsigned i=0;i<65536;++i)test_require(!zero[i],"mapping zero initialization");
    *(uint32_t *)win64_pointer(first+12,4,1)=0x12345678;uint32_t value;memcpy(&value,win64_pointer(second+12,4,0),4);
    test_require(value==0x12345678,"coherent shared views");
    test_require(!CALL("MapViewOfFile",mapping,4,0,1,4096)&&win64_get_error()==ERROR_MAPPED_ALIGNMENT,"mapping alignment");
    test_require(CALL("CloseHandle",mapping)&&CALL("CloseHandle",reopened),"mapping handles close with live views");
    test_require(CALL("UnmapViewOfFile",first)&&CALL("UnmapViewOfFile",second),"view release");
    test_require(!CALL("OpenFileMappingA",4,0,ADDRESS(mapping_name))&&win64_get_error()==2,"mapping lifetime");
    test_require(!CALL("CloseHandle",0x1234567)&&win64_get_error()==6,"invalid handle");
    path_info path;test_require(!translate_path("../outside",&path,0)&&win64_get_error()==5,"anchor traversal");
    test_require(!translate_path("Frostpunk.exe",&path,1)&&win64_get_error()==5,"read-only input writes");
    uint16_t unicode[]={0x416,0xd83d,0xde00,0};win64_region_add(ADDRESS(unicode),sizeof(unicode),0);char *converted=guest_text(ADDRESS(unicode),1);
    test_require(converted&&!strcmp(converted,"\xd0\x96\xf0\x9f\x98\x80"),"UTF16 surrogate conversion");free(converted);win64_region_remove(ADDRESS(unicode));
    char temporary[]="/data/local/tmp/frostpunk/kernel-selftest-XXXXXX";
    test_require(mkdtemp(temporary)!=NULL,"temporary kernel test directory");
    char inputs[PATH_MAX],profile[PATH_MAX],fixture[PATH_MAX],escape[PATH_MAX],escaped[PATH_MAX];
    snprintf(inputs,sizeof(inputs),"%s/game",temporary);snprintf(profile,sizeof(profile),"%s/profile",temporary);
    test_require(!mkdir(inputs,0700)&&!mkdir(profile,0700),"private filesystem anchors");
    snprintf(fixture,sizeof(fixture),"%s/game/input.bin",temporary);
    int fd=open(fixture,O_CREAT|O_EXCL|O_WRONLY|O_CLOEXEC,0600);unsigned char payload[]={1,2,0x1a,0,0xff},readback[5]={0};
    test_require(fd>=0&&write(fd,payload,sizeof(payload))==(ssize_t)sizeof(payload),"create read-only fixture");close(fd);
    const char *saved_game=game_root,*saved_profile=profile_root;game_root=inputs;profile_root=profile;
    char input_name[]="input.bin";uint32_t transferred=0;uint64_t size=0;unsigned char info[52];
    win64_region_add(ADDRESS(input_name),sizeof(input_name),0);win64_region_add(ADDRESS(payload),sizeof(payload),0);
    win64_region_add(ADDRESS(readback),sizeof(readback),1);win64_region_add(ADDRESS(&transferred),sizeof(transferred),1);
    win64_region_add(ADDRESS(&size),sizeof(size),1);win64_region_add(ADDRESS(info),sizeof(info),1);
    uint64_t input=CALL("CreateFileA",ADDRESS(input_name),GENERIC_READ,7,0,3,0x80,0);
    test_require(input!=INVALID_HANDLE&&CALL("ReadFile",input,ADDRESS(readback),5,ADDRESS(&transferred),0)&&transferred==5&&!memcmp(payload,readback,5),"read original bytes through Win64 ABI");
    test_require(CALL("CloseHandle",input),"close input fixture");
    test_require(CALL("CreateFileA",ADDRESS(input_name),GENERIC_WRITE,7,0,3,0x80,0)==INVALID_HANDLE&&win64_get_error()==5,"input write refusal");
    uint16_t profile_name[256];size_t index=0;for(const char *p=guest_profile;*p;++p)profile_name[index++]=(unsigned char)*p;
    profile_name[index++]='/';profile_name[index++]=0x416;profile_name[index++]=0xd83d;profile_name[index++]=0xde00;
    profile_name[index++]='.';profile_name[index++]='b';profile_name[index++]='i';profile_name[index++]='n';profile_name[index]=0;
    win64_region_add(ADDRESS(profile_name),sizeof(profile_name),0);
    uint64_t file=CALL("CreateFileW",ADDRESS(profile_name),GENERIC_READ|GENERIC_WRITE,7,0,1,0x80,0);
    test_require(file!=INVALID_HANDLE,"create Unicode profile file");
    test_require(CALL("WriteFile",file,ADDRESS(payload),5,ADDRESS(&transferred),0)&&transferred==5,"binary write with CtrlZ and NUL");
    test_require(CALL("GetFileSizeEx",file,ADDRESS(&size))&&size==5,"64-bit file size");
    uint64_t file_mapping=CALL("CreateFileMappingW",file,0,4,0,0,0),file_view=CALL("MapViewOfFile",file_mapping,6,0,0,0);
    test_require(file_mapping&&file_view,"file-backed mapping");
    *(unsigned char *)win64_pointer(file_view+3,1,1)=0x42;
    test_require(CALL("FlushViewOfFile",file_view,0)&&CALL("UnmapViewOfFile",file_view)&&CALL("CloseHandle",file_mapping),"mapped profile writeback");
    test_require(CALL("SetFilePointerEx",file,0,0,0)&&CALL("ReadFile",file,ADDRESS(readback),5,ADDRESS(&transferred),0)&&readback[3]==0x42,"read mapped writeback");
    test_require(CALL("GetFileInformationByHandle",file,ADDRESS(info)),"packed Win64 file information");
    uint32_t info_size;memcpy(&info_size,info+36,4);test_require(info_size==5,"Win64 information field offsets");
    uint64_t times[3]={0};unsigned char attributes[36]={0};find_data_w found;find_data_a found_a;
    win64_region_add(ADDRESS(times),sizeof(times),1);win64_region_add(ADDRESS(attributes),sizeof(attributes),1);
    win64_region_add(ADDRESS(&found),sizeof(found),1);win64_region_add(ADDRESS(&found_a),sizeof(found_a),1);
    test_require(CALL("GetFileType",file)==1&&CALL("FlushFileBuffers",file),"file type and durable profile flush");
    test_require(CALL("GetFileTime",file,ADDRESS(times),ADDRESS(times+1),ADDRESS(times+2))&&times[1]&&times[2],"real Win64 FILETIME outputs");
    test_require(CALL("GetFileAttributesW",ADDRESS(profile_name))==0x80&&CALL("GetFileAttributesExW",ADDRESS(profile_name),0,ADDRESS(attributes)),"profile attributes ordinary and extended");
    uint64_t attribute_mtime;uint32_t attribute_bytes;memcpy(&attribute_mtime,attributes+20,8);memcpy(&attribute_bytes,attributes+32,4);
    test_require(attribute_mtime==times[2]&&attribute_bytes==5,"attribute time and size ABI offsets");
    uint64_t find=CALL("FindFirstFileW",ADDRESS(profile_name),ADDRESS(&found));
    const uint16_t expected_name[]={0x416,0xd83d,0xde00,'.','b','i','n',0};
    test_require(find!=INVALID_HANDLE&&found.fields[8]==5&&!memcmp(found.filename,expected_name,sizeof(expected_name)),"exact Unicode find data 592-byte ABI");
    test_require(!CALL("CloseHandle",find)&&win64_get_error()==6,"search handle requires FindClose");
    test_require(!CALL("FindNextFileW",find,ADDRESS(&found))&&win64_get_error()==18&&CALL("FindClose",find),"exact search end and search close");
    find=CALL("FindFirstFileA",ADDRESS(input_name),ADDRESS(&found_a));
    test_require(find!=INVALID_HANDLE&&!strcmp(found_a.filename,input_name)&&found_a.fields[8]==5&&CALL("FindClose",find),"ANSI find data 320-byte ABI");
    uint16_t pattern[256];size_t prefix_units=strlen(guest_profile)+1;memcpy(pattern,profile_name,prefix_units*2);
    pattern[prefix_units]='*';pattern[prefix_units+1]='.';pattern[prefix_units+2]='*';pattern[prefix_units+3]=0;
    win64_region_add(ADDRESS(pattern),sizeof(pattern),1);
    find=CALL("FindFirstFileExW",ADDRESS(pattern),1,ADDRESS(&found),0,0,2);
    test_require(find!=INVALID_HANDLE,"Windows star-dot-star directory search");unsigned enumerated=0;
    do {
        if(found.filename[0]=='.'&&(!found.filename[1]||(found.filename[1]=='.'&&!found.filename[2])))continue;
        test_require(!memcmp(found.filename,expected_name,sizeof(expected_name))&&found.fields[8]==5&&!found.alternate[0],"Unicode enumeration and empty short alias");++enumerated;
    }while(CALL("FindNextFileW",find,ADDRESS(&found)));
    test_require(enumerated==1&&win64_get_error()==18&&CALL("FindClose",find),"complete Unicode profile enumeration");
    pattern[prefix_units]='?';pattern[prefix_units+1]=0;
    test_require(CALL("FindFirstFileW",ADDRESS(pattern),ADDRESS(&found))==INVALID_HANDLE&&win64_get_error()==50,"unsupported wildcard rejects without POSIX interpretation");
    char save_directory[PATH_MAX],moved_name[PATH_MAX],case_name[PATH_MAX];uint16_t moved_w[256];
    snprintf(save_directory,sizeof(save_directory),"%s/saves",guest_profile);snprintf(moved_name,sizeof(moved_name),"%s/saves/moved.bin",guest_profile);
    snprintf(case_name,sizeof(case_name),"%s/saves/MOVED.bin",guest_profile);
    size_t moved_units=0;for(const char *p=moved_name;*p;++p)moved_w[moved_units++]=(unsigned char)*p;moved_w[moved_units]=0;
    win64_region_add(ADDRESS(save_directory),sizeof(save_directory),0);win64_region_add(ADDRESS(moved_name),sizeof(moved_name),0);
    win64_region_add(ADDRESS(case_name),sizeof(case_name),0);win64_region_add(ADDRESS(moved_w),sizeof(moved_w),0);
    test_require(CALL("CreateDirectoryA",ADDRESS(save_directory),0)&&CALL("GetFileAttributesA",ADDRESS(save_directory))==0x10,"create own profile directory");
    uint64_t destination=CALL("CreateFileA",ADDRESS(moved_name),GENERIC_READ|GENERIC_WRITE,7,0,1,0x80,0);
    test_require(destination!=INVALID_HANDLE&&CALL("CloseHandle",destination),"existing move destination fixture");
    test_require(!CALL("MoveFileW",ADDRESS(profile_name),ADDRESS(moved_w))&&win64_get_error()==183,"move cannot replace existing destination");
    test_require(CALL("DeleteFileA",ADDRESS(moved_name))&&CALL("CloseHandle",file)&&CALL("MoveFileW",ADDRESS(profile_name),ADDRESS(moved_w)),"atomic Unicode profile move");
    test_require(CALL("GetFileAttributesW",ADDRESS(profile_name))==UINT32_MAX&&win64_get_error()==2,"move removes source name");
    destination=CALL("CreateFileA",ADDRESS(moved_name),GENERIC_READ,1,0,3,0x80,0);
    test_require(destination!=INVALID_HANDLE&&!CALL("MoveFileA",ADDRESS(moved_name),ADDRESS(case_name))&&win64_get_error()==32,"move honors existing share-delete denial");
    test_require(CALL("CloseHandle",destination)&&CALL("MoveFileA",ADDRESS(moved_name),ADDRESS(case_name)),"case-only no-replace rename");
    test_require(!CALL("MoveFileA",ADDRESS(input_name),ADDRESS(moved_name))&&win64_get_error()==5,"game anchor cannot be moved into writable profile");
    test_require(!CALL("RemoveDirectoryA",ADDRESS(save_directory))&&win64_get_error()==145,"nonempty directory removal fails");
    test_require(CALL("DeleteFileA",ADDRESS(moved_name))&&CALL("RemoveDirectoryA",ADDRESS(save_directory)),"profile-only file and directory cleanup");
    win64_region_remove(ADDRESS(save_directory));win64_region_remove(ADDRESS(moved_name));win64_region_remove(ADDRESS(case_name));win64_region_remove(ADDRESS(moved_w));
    win64_region_remove(ADDRESS(pattern));win64_region_remove(ADDRESS(times));win64_region_remove(ADDRESS(attributes));win64_region_remove(ADDRESS(&found));win64_region_remove(ADDRESS(&found_a));
    snprintf(escape,sizeof(escape),"%s/profile/escape",temporary);snprintf(escaped,sizeof(escaped),"%s/game/escaped.bin",temporary);
    test_require(!symlink(inputs,escape),"create own symlink boundary fixture");
    char symlink_path[PATH_MAX];snprintf(symlink_path,sizeof(symlink_path),"%s/escape/escaped.bin",guest_profile);
    win64_region_add(ADDRESS(symlink_path),sizeof(symlink_path),0);
    test_require(CALL("CreateFileA",ADDRESS(symlink_path),GENERIC_WRITE,7,0,1,0x80,0)==INVALID_HANDLE&&access(escaped,F_OK),"symlink write boundary");
    win64_region_remove(ADDRESS(symlink_path));win64_region_remove(ADDRESS(profile_name));win64_region_remove(ADDRESS(input_name));
    win64_region_remove(ADDRESS(payload));win64_region_remove(ADDRESS(readback));win64_region_remove(ADDRESS(&transferred));win64_region_remove(ADDRESS(&size));win64_region_remove(ADDRESS(info));
    game_root=saved_game;profile_root=saved_profile;
    test_require(!unlink(escape)&&!unlink(fixture)&&!rmdir(inputs)&&!rmdir(profile)&&!rmdir(temporary),"remove own filesystem fixtures");
    win64_region_remove(ADDRESS(event_name));win64_region_remove(ADDRESS(mapping_name));
    win64_kernel_overlapped_self_test();
    win64_kernel_mutex_self_test();
    win64_set_error(saved_error);
    fprintf(stderr,"KERNEL_SELF_TEST passed event_lifetime=1 auto_manual=1 immediate_reset_wake=1 semaphore=1 mutex=1 mapping_shared_zero_NX=1 utf16=1 anchored_paths=1 binary_file_IO=1 file_mapping=1 file_attributes_time=1 file_type_flush=1 unicode_find_W592_A320=1 strict_wildcards=1 atomic_move_noreplace=1 share_delete_and_case_rename=1 temporary_directory_cleanup=1 symlink_write_denied=1\n");
}

/* Direct import handlers (win64.c fast_import_for, step 36): no kernel_mutex, no name chain. A handle
 * that is not a registered semaphore goes the usual way. */
int win64_kernel_fast_sem_enabled(void) { return fastsem_on(); }
int win64_kernel_fast_release_semaphore(CPU *c) {
    object *o=fast_handle_get(c->rcx);int32_t amount=(int32_t)c->rdx;
    if(!o||amount<=0)return win64_kernel_call(c,"ReleaseSemaphore");
    int32_t previous=0;uint32_t error=semaphore_release(o,amount,&previous);
    if(error){win64_set_error(error);c->rax=0;return 1;}
    if(c->r8)store32(c->r8,(uint32_t)previous);
    c->rax=1;return 1;
}
static int fast_wait_single(CPU *c,const char *name) {
    object *o=fastsem_on()?fast_handle_get(c->rcx):NULL;
    if(!o)return win64_kernel_call(c,name);
    c->rax=semaphore_wait(o,(uint32_t)c->rdx);return 1;
}
int win64_kernel_fast_wait_single(CPU *c) { return fast_wait_single(c,"WaitForSingleObject"); }
int win64_kernel_fast_wait_single_ex(CPU *c) { return fast_wait_single(c,"WaitForSingleObjectEx"); }
uint64_t win64_kernel_sem_objects(void) { return atomic_load(&sem_stat_objects); }
/* debug.prey.semtest=1 runs the lock-free semaphore stress test at start (win64_init). */
void win64_kernel_semaphore_self_test(void) { test_semaphore_stress(); }
