#include "prey_screenshot.h"
#include "prey_edition.h"
#include "win64_kernel.h"
#include <stdatomic.h>
#include <dlfcn.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>
#include <pthread.h>
#include <time.h>

static atomic_uint sequence, owner, pending;
static atomic_uint hook_wait;
static atomic_uint_fast64_t hook_deadline;
static atomic_int active, draining;
static atomic_uint lifecycle, owner_lifecycle;
static pthread_mutex_t capture_lock=PTHREAD_MUTEX_INITIALIZER;
static uint64_t now_ms(void) { struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return (uint64_t)t.tv_sec*1000+t.tv_nsec/1000000; }
static uint32_t begin(void) {
    if (!atomic_load(&active) || atomic_load(&draining)) return 0;
    unsigned id = atomic_fetch_add(&sequence, 1) + 1, empty = 0;
    if (!id) id = atomic_fetch_add(&sequence, 1) + 1;
    if(!atomic_compare_exchange_strong(&owner,&empty,id))return 0;
    atomic_store(&owner_lifecycle,atomic_load(&lifecycle));
    return id;
}
int prey_screenshot_valid(uint32_t id) {
    return id && atomic_load(&owner)==id && atomic_load(&active) && !atomic_load(&draining)
        && atomic_load(&owner_lifecycle)==atomic_load(&lifecycle);
}
int prey_screenshot_busy(void) { return atomic_load(&owner) != 0; }
void prey_screenshot_drain(unsigned timeout_ms) {
    pthread_mutex_lock(&capture_lock);
    atomic_store(&draining, 1);
    unsigned queued=atomic_exchange(&pending,0);atomic_store(&hook_wait,0);
    pthread_mutex_unlock(&capture_lock);
    prey_screenshot_complete(queued,0);
    extern void prey_rdvk_screenshot_retire(void) __attribute__((weak));
    uint64_t deadline = now_ms() + timeout_ms;
    while (prey_screenshot_busy() && now_ms() < deadline) {
        if(prey_rdvk_screenshot_retire)prey_rdvk_screenshot_retire();
        struct timespec delay = {0, 10000000}; nanosleep(&delay, NULL);
    }
}
int prey_screenshot_request(void) {
    return prey_screenshot_trigger(0);
}
int prey_screenshot_trigger(int hooked) {
    pthread_mutex_lock(&capture_lock);
    unsigned id=begin();
    if(id){if(hooked){atomic_store(&hook_deadline,now_ms()+1000);atomic_store(&hook_wait,id);}atomic_store(&pending,id);}
    pthread_mutex_unlock(&capture_lock);
    return id!=0;
}
uint32_t prey_screenshot_take(void) {
    if(atomic_load(&hook_wait)) {
        if(now_ms()<atomic_load(&hook_deadline))return 0;
        atomic_store(&hook_wait,0); /* A nonresponding hook falls back to the port capture. */
    }
    return atomic_exchange(&pending, 0);
}
static uint32_t begin_data(void) {
    unsigned id=atomic_exchange(&hook_wait,0);
    if(id) {
        unsigned expected=id;
        /* Claim queued ownership before starting import/JNI work. Pause or the
         * renderer may already have taken it; a lost claim must not export it. */
        return atomic_load(&owner)==id && atomic_compare_exchange_strong(&pending,&expected,0) ? id : 0;
    }
    pthread_mutex_lock(&capture_lock);unsigned fresh=begin();pthread_mutex_unlock(&capture_lock);return fresh;
}
void prey_screenshot_complete(uint32_t id, int success) {
    if (!id) return;
    unsigned expected = id;
    if (atomic_compare_exchange_strong(&owner, &expected, 0))
        prey_steam_screenshot_event(2301, id, success ? 1 : 2);
}
void prey_screenshot_active(int value) {
    pthread_mutex_lock(&capture_lock);
    atomic_store(&active, value);
    if (!value) {
        atomic_fetch_add(&lifecycle,1);
        atomic_store(&hook_wait, 0);
        /* Only queued, untaken work can be cancelled synchronously. GPU/import/Java
         * work retains ownership until its completion acknowledges cancellation. */
        unsigned id = atomic_exchange(&pending, 0);
        prey_screenshot_complete(id, 0);
    }
    pthread_mutex_unlock(&capture_lock);
}
void prey_screenshot_pixels(uint32_t id, const unsigned char *data, size_t bytes, unsigned w, unsigned h, unsigned channels, const char *metadata) {
    if (atomic_load(&owner) != id) return;
    typedef int (*Deliver)(uint32_t, const unsigned char*, size_t, unsigned, unsigned, unsigned, const char*, const char*);
    Deliver send = (Deliver)dlsym(RTLD_DEFAULT, "prey_android_screenshot");
    if (!atomic_load(&active) || atomic_load(&owner_lifecycle)!=atomic_load(&lifecycle) || !send || !send(id, data, bytes, w, h, channels, prey_edition()->id, metadata ? metadata : ""))
        prey_screenshot_complete(id, 0);
}
uint32_t prey_screenshot_write(const void *rgb, size_t bytes, unsigned w, unsigned h) {
    if (!rgb || !w || !h || w > 16384 || h > 16384 || (uint64_t)w*h*3 != bytes || bytes > 128*1024*1024) return 0;
    unsigned id = begin_data();
    if (id) prey_screenshot_pixels(id, rgb, bytes, w, h, 3, "Steam WriteScreenshot");
    return id;
}
typedef struct { uint32_t id; int fd; void *token; size_t bytes; } ScreenshotImport;
static void *import_read(void *opaque) {
    ScreenshotImport *job=opaque;unsigned char *data=malloc(job->bytes);size_t done=0;ssize_t got;
    if(data){
        while(done<job->bytes&&(got=read(job->fd,data+done,job->bytes-done))>0)done+=(size_t)got;
        if(done==job->bytes)prey_screenshot_pixels(job->id,data,done,0,0,0,"Steam AddScreenshotToLibrary");
        else prey_screenshot_complete(job->id,0);
        free(data);
    }else prey_screenshot_complete(job->id,0);
    close(job->fd);win64_kernel_stream_close(job->token);free(job);return NULL;
}
/* Steam filenames are UTF8 guest paths; use the existing profile/game-root resolver. */
uint32_t prey_screenshot_import(const char *path) {
    if (!path) return 0;
    size_t n = strnlen(path, 4096);
    if (!n || n == 4096) return 0;
    int fd=-1; void *token=NULL;
    if (win64_kernel_stream_open((uintptr_t)path, 0, 0, 0, -1, &fd, &token)) return 0;
    struct stat st; uint32_t id=0;
    if (!fstat(fd,&st) && S_ISREG(st.st_mode) && st.st_size>0 && st.st_size<=128*1024*1024) {
        ScreenshotImport *job=malloc(sizeof *job);
        if(job&&(id=begin_data())) {
            *job=(ScreenshotImport){id,fd,token,(size_t)st.st_size};pthread_t thread;
            if(!pthread_create(&thread,NULL,import_read,job)){pthread_detach(thread);return id;}
            prey_screenshot_complete(id,0);id=0;
        }
        free(job);
    }
    close(fd); win64_kernel_stream_close(token); return id;
}
