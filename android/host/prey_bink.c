#include "prey_edition.h"
/* Bink 2 (the game's own bink2w64.dll, lifted by tools/lift_bink.py) instead of the old stubs.
 *
 * The APK carries only the lifted code. At boot prey_bink_init() reads the player's
 * <game>/Binaries/Danielle/x64/Release/bink2w64.dll, checks its SHA-256 against the lifted file,
 * applies its DIR64 relocations for BINK_BASE (the rebase tools/lift_bink.py lifted), maps the
 * sections there, points every IAT slot at a host sentinel (BINK_HLE_BASE + 8 * index, served by
 * prey_bink_import through win64_dispatch_import) and runs the lifted DllMain. PreyDll's
 * bink2w64.dll imports are bound to the export addresses (bootstrap.c via prey_bink_export), and
 * dispatch() finds their lifted bodies through prey_bink_lookup. Without the file (or with another
 * version) nothing is mapped and the stubs in prey_platform.c answer as before. */
#define _GNU_SOURCE
#include "zip_files.h"
#include "win64.h"
#include "../../generated/dependencies/bink2w64/bink_image.h"
#include "../../generated/dependencies/bink2w64/recomp/bink_dispatch.h"
#include "../../generated/dependencies/bink2w64/recomp/bink_funcs.h"

#include <inttypes.h>
#include <fcntl.h>
#include <math.h>
#include <pthread.h>
#include <sched.h>
#include <sys/resource.h>
#include <zlib.h>
#include <sys/system_properties.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <unistd.h>
#include "prey_playtest.h"
#include <sys/mman.h>

void prey_sha256(const unsigned char *data, size_t len, unsigned char out[32]);   /* bootstrap.c */
int prey_waveout_import(CPU *c, const char *name);   /* prey_bink_waveout.c */

static atomic_int state;          /* 0 not tried, 1 file valid (not mapped yet), 2 mapped, 3 DllMain TRUE, -1 unavailable */
extern const uint64_t prey_bink_filter_va[];
extern unsigned prey_bink_test_filters(void);
unsigned prey_bink_neon_mask;
static void configure_video_filters(void) {
    char off[PROP_VALUE_MAX] = {0}, native[PROP_VALUE_MAX] = {0};
    unsigned passed = prey_bink_test_filters();
    __system_property_get("debug.prey.native_off", off);
    __system_property_get("debug.prey.native", native);
    prey_bink_neon_mask = native[0] == '0' || strcasestr(off, "bink") ? 0 : passed;
    for (unsigned i = 0; prey_bink_filter_va[i]; ++i) {
        char va[24];
        snprintf(va, sizeof va, "%" PRIX64, prey_bink_filter_va[i]);
        if (strcasestr(off, va)) prey_bink_neon_mask &= ~(1u << i);
    }
    fprintf(stderr, "PREY_NATIVE_SELF_TEST bink_filters passed=%x enabled=%x\n",
            passed, prey_bink_neon_mask);
}

void prey_waveout_trace_video(void);
static int avtrace, verify_planes;
static unsigned char *file_bytes;
static size_t file_size;

static uint16_t r16(const unsigned char *p) { uint16_t v; memcpy(&v, p, 2); return v; }
static uint32_t r32(const unsigned char *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static uint64_t r64(const unsigned char *p) { uint64_t v; memcpy(&v, p, 8); return v; }

/* 1 when the player's bink2w64.dll is the lifted one (read once; kept for prey_bink_init). */
int prey_bink_available(const char *game_path) {
    int s = atomic_load(&state);
    if (s) return s > 0;
    char path[1024];
    snprintf(path, sizeof path, "%s/Binaries/Danielle/x64/Release/bink2w64.dll", game_path ? game_path : ".");
    FILE *f = fp_data_fopen(path, "rb");
    if (!f) {
        fprintf(stderr, "PREY_BINK unavailable reason=missing path=%s\n", path);
        atomic_store(&state, -1);
        return 0;
    }
    unsigned char *bytes = malloc(BINK_FILE_BYTES + 1);
    size_t got = bytes ? fread(bytes, 1, BINK_FILE_BYTES + 1, f) : 0;
    fclose(f);
    unsigned char digest[32];
    char hex[65];
    if (got == BINK_FILE_BYTES) {
        prey_sha256(bytes, got, digest);
        for (int i = 0; i < 32; ++i) snprintf(hex + 2 * i, 3, "%02x", digest[i]);
    } else hex[0] = 0;
    if (got != BINK_FILE_BYTES || strcmp(hex, BINK_FILE_SHA256)) {
        fprintf(stderr, "PREY_BINK unavailable reason=version bytes=%zu sha256=%s\n", got, hex);
        free(bytes);
        atomic_store(&state, -1);
        return 0;
    }
    file_bytes = bytes;
    file_size = got;
    atomic_store(&state, 1);
    return 1;
}

uint64_t prey_bink_export(const char *name) {
    if (atomic_load(&state) <= 0 || !name) return 0;
    size_t low = 0, high = sizeof bink_exports / sizeof *bink_exports;
    while (low < high) {
        size_t mid = low + (high - low) / 2;
        if (strcmp(bink_exports[mid].name, name) < 0) low = mid + 1; else high = mid;
    }
    return low < sizeof bink_exports / sizeof *bink_exports && !strcmp(bink_exports[low].name, name) ? bink_exports[low].va : 0;
}

/* Prey's one BinkOpen caller passes an ANSI file path and flags 0x104408.
 * Other Bink callers can pass a file handle or memory in the same register. */
static const char *movie_path(CPU *c) {
    if (!c->rcx) return "<null>";
    return ((uint32_t)c->rdx & ~0x104408u) == 0 ? win64_string_a(c->rcx) : "<non-retail input>";
}

void prey_bink_stub_open(CPU *c) {
    const char *path = movie_path(c);
    fprintf(stderr, "PREY_BINK open handle=0 reason=decoder_unavailable path=%s\n", path);
    prey_pt_world_label(path);
}

typedef struct MovieTrace {
    struct MovieTrace *next;
    uint64_t handle;
    uint64_t open_ns, main_ns, call_ns, submit_ns;
    unsigned polls;
    int failed, shell_background;
    char path[];
} MovieTrace;
static MovieTrace *pending_movies;
static pthread_mutex_t movie_lock = PTHREAD_MUTEX_INITIALIZER;
static atomic_uint pending_count;
static int shell_async;
static pthread_t main_thread;
static _Thread_local int opening_neuromod;
static _Atomic uint64_t neuromod_movie;
/* Mooncrash's full-screen "RESETTING SIMULATION" card. It is opened long before it plays,
 * so the frames count, not the handle. */
static _Atomic uint64_t reset_movie, reset_frame_ns;
/* "LAUNCHING SIMULATION", the same kind of card. A level load always follows it, so nothing can
 * be steered after it either: measured load_start 0.5 s after its end, black picture for 2.5 s,
 * play 18 s later (Adreno 650). */
static _Atomic uint64_t launch_movie, launch_frame_ns;

int prey_bink_opening_neuromod(void) { return opening_neuromod; }

int prey_shell_first_frame_pending(void) {
    int pending = 0;
    pthread_mutex_lock(&movie_lock);
    for (MovieTrace *m = pending_movies; m; m = m->next) {
        if (m->shell_background && !m->failed) { pending = 1; break; }
    }
    pthread_mutex_unlock(&movie_lock);
    return pending;
}

static uint64_t monotonic_ns(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000000 + t.tv_nsec;
}

/* 1 while a card's frames keep coming (30 a second); ends by itself half a second after the last
 * one, or 4 s after the launch card's, when the loading screen has taken over. */
int prey_reset_card(void) {
    uint64_t reset = atomic_load(&reset_frame_ns), launch = atomic_load(&launch_frame_ns);
    if (!reset && !launch) return 0;
    uint64_t now = monotonic_ns();
    return (reset && now - reset < 500000000u) || (launch && now - launch < 4000000000u);
}

/* bootstrap.c has already changed cwd to the game root. This host-only
 * hint does not consume guest open options or start a waveOut stream. */
static void *prefetch_shell(void *unused) {
    int fd = open("GameSDK/Videos/shell_bg.bk2", O_RDONLY | O_CLOEXEC);
    if (fd < 0) fd = open("gamesdk/videos/shell_bg.bk2", O_RDONLY | O_CLOEXEC);
    if (fd >= 0) {
        posix_fadvise(fd, 0, 1024 * 1024, POSIX_FADV_WILLNEED);
        close(fd);
    }
    else {
        fp_data_file movie;
        if (fp_data_open("GameSDK/Videos/shell_bg.bk2", &movie)) {
            posix_fadvise(movie.fd, movie.offset, movie.size < 1048576 ? movie.size : 1048576, POSIX_FADV_WILLNEED);
            fp_data_close(&movie);
        }
    }
    return NULL;
}

static const char *bink_error(void) {
    /* The pinned DLL's BinkGetError (0x1B0004B10) returns this static 256-byte buffer. */
    const char *error = win64_pointer(BINK_BASE + 0x57C10, 256, 0);
    return *error ? error : "decoder_returned_zero";
}

static void trace_open(CPU *c) {
    const char *path = movie_path(c);
    prey_pt_world_label(path);
    const char *base = path;
    for (const char *p = path; *p; ++p) if (*p == '/' || *p == '\\') base = p + 1;
    int shell_background = !strcasecmp(base, "shell_bg.bk2");
    /* The backdrop of the loading screen: opened at the title, the first load and a load
     * from a menu or the death screen, never in play. A door opens no movie. */
    extern void prey_ui_load_started(void) __attribute__((weak)); /* android/app/app.c */
    if (prey_ui_load_started && !strcasecmp(base, "startup_loop.bk2")) prey_ui_load_started();
    int neuromod = !strcasecmp(base, "neuromod_install.bk2");
    int previous = opening_neuromod;
    opening_neuromod = neuromod;
    uint64_t start = (shell_background || opening_neuromod) ? monotonic_ns() : 0;
    L_0001B0007660(c);
    opening_neuromod = previous;
    uint64_t open_ns = start && pthread_equal(pthread_self(), main_thread) ? monotonic_ns() - start : 0;
    if (!c->rax) {
        fprintf(stderr, "PREY_BINK open handle=0 reason=%.255s path=%s\n", bink_error(), path);
        return;
    }
    fprintf(stderr, "PREY_BINK open handle=0x%" PRIx64 " path=%s\n", c->rax, path);
    if (neuromod && shell_async) atomic_store(&neuromod_movie, c->rax);
    if (!strcasecmp(base, "simulation_reset.bk2")) atomic_store(&reset_movie, c->rax);
    if (!strcasecmp(base, "simulation_launch.bk2")) atomic_store(&launch_movie, c->rax);
    size_t bytes = strlen(path) + 1;
    MovieTrace *movie = calloc(1, sizeof *movie + bytes);
    if (!movie) {
        fprintf(stderr, "PREY_BINK trace_failure reason=out_of_memory path=%s\n", path);
        return;
    }
    movie->handle = c->rax;
    movie->shell_background = shell_background;
    movie->open_ns = start;
    movie->main_ns = open_ns;
    memcpy(movie->path, path, bytes);
    pthread_mutex_lock(&movie_lock);
    movie->next = pending_movies;
    pending_movies = movie;
    atomic_fetch_add(&pending_count, 1);
    pthread_mutex_unlock(&movie_lock);
}

enum MovieEvent { DECODE_FAILED, READ_FAILED, FRAME_COMPLETE, CLOSED };
static void trace_movie(uint64_t handle, enum MovieEvent event) {
    if (!atomic_load(&pending_count)) return;
    pthread_mutex_lock(&movie_lock);
    MovieTrace **link = &pending_movies;
    while (*link && (*link)->handle != handle) link = &(*link)->next;
    MovieTrace *movie = *link;
    if (movie) {
        if (event == DECODE_FAILED || event == READ_FAILED) {
            if (!movie->failed)
                fprintf(stderr, "PREY_BINK decode_failure handle=0x%" PRIx64 " reason=%.255s path=%s\n",
                        handle, event == READ_FAILED ? "read_error" : bink_error(), movie->path);
            movie->failed = 1;
        } else {
            if (event == FRAME_COMPLETE)
                fprintf(stderr, "PREY_BINK first_frame handle=0x%" PRIx64 " frame=%u path=%s\n", handle, rd32(handle + 12), movie->path);
            else if (!movie->failed)
                fprintf(stderr, "PREY_BINK no_frame handle=0x%" PRIx64 " reason=closed_before_decode path=%s\n", handle, movie->path);
            if (event == FRAME_COMPLETE && movie->open_ns) {
                uint64_t now = monotonic_ns();
                uint64_t main = movie->main_ns + (movie->call_ns ? now - movie->call_ns : 0);
                fprintf(stderr, "PREY_BINK_ASYNC file=%s ready_ms=%.3f main_block_ms=%.3f enabled=%d polls=%u submit_age_ms=%.3f\n",
                        movie->path, (now - movie->open_ns) / 1e6, main / 1e6, shell_async, movie->polls,
                        movie->submit_ns ? (movie->submit_ns - movie->open_ns) / 1e6 : -1.0);
            }
            *link = movie->next;
            free(movie);
            atomic_fetch_sub(&pending_count, 1);
        }
    }
    pthread_mutex_unlock(&movie_lock);
}

/* Track time actually spent inside the main thread's open, submit and wait,
 * separately from elapsed time between guest calls. Never lock across a guest call. */
enum FirstFrameCall { SUBMIT, WAIT, UPDATE_WAIT, RETURNED };
static int first_frame_call(uint64_t handle, enum FirstFrameCall call) {
    if (!atomic_load(&pending_count)) return 0;
    int main = pthread_equal(pthread_self(), main_thread);
    int poll = 0;
    pthread_mutex_lock(&movie_lock);
    for (MovieTrace *m = pending_movies; m; m = m->next) {
        if (m->handle != handle || !m->open_ns) continue;
        uint64_t now = monotonic_ns();
        if (call == RETURNED) {
            if (main && m->call_ns) {
                m->main_ns += now - m->call_ns;
                m->call_ns = 0;
            }
        } else {
            if (main) m->call_ns = now;
            if (call == SUBMIT && !m->submit_ns) m->submit_ns = now;
            poll = call == UPDATE_WAIT && shell_async;
            if (poll) ++m->polls;
        }
        break;
    }
    pthread_mutex_unlock(&movie_lock);
    return poll;
}

static void trace_decode_start(CPU *c) {
    uint64_t handle = c->rcx;
    if (avtrace && handle)
        fprintf(stderr, "PREY_AV_SUBMIT ns=%" PRIu64 " handle=%" PRIx64 " frame=%u workers=%u\n",
                monotonic_ns(), handle, rd32(handle + 12), (unsigned)c->r8);
    first_frame_call(handle, SUBMIT);
    L_0001B000E780(c);
    first_frame_call(handle, RETURNED);
    if (!(uint32_t)c->rax) trace_movie(handle, DECODE_FAILED);
}

static void trace_async_wait(CPU *c) {
    uint64_t handle = c->rcx;
    /* Only the update at 0x180EFB38B tests the timeout result before touching
     * the planes. Seek, catch-up and destruction must drain the real job. */
    if (handle && handle == atomic_load(&neuromod_movie) &&
        rd64(c->rsp) == (prey_is_whiplash ? UINT64_C(0x180F1E9A1) : UINT64_C(0x180EFB391))) c->rdx = 4000;
    if (atomic_load(&pending_count)) {
        enum FirstFrameCall call = rd64(c->rsp) == (prey_is_whiplash ? UINT64_C(0x180F1E9A1) : UINT64_C(0x180EFB391)) ? UPDATE_WAIT : WAIT;
        if (first_frame_call(handle, call)) c->rdx = 0;
        L_0001B000EBA0(c);
        first_frame_call(handle, RETURNED);
    } else L_0001B000EBA0(c);
}

/* Compare the visible Y/Cr/Cb bytes with the player's desktop decoder.
 * The pinned DLL advances FrameNum in the completion routine above the copy. */
static void trace_planes(uint64_t handle) {
    unsigned frame = rd32(handle + 12);
    if (!verify_planes && frame != 1 && frame != 22 && frame != 90) return;
    uint64_t buffers = rd64(handle + 0xb0);
    if (!buffers || rd32(handle) != 1920 || rd32(handle + 4) != 1080) return;
    unsigned slot = rd32(buffers + 20);
    if (slot >= rd32(buffers) || slot >= 3) return;
    uLong crc[3] = {0};
    for (unsigned plane = 0; plane < 3; ++plane) {
        uint64_t desc = buffers + 24 + slot * 80 + plane * 16;
        const Bytef *pixels = (const Bytef *)(uintptr_t)rd64(desc);
        unsigned pitch = rd32(desc + 12);
        unsigned width = plane ? 960 : 1920, height = plane ? 540 : 1080;
        if (!pixels || pitch < width) return;
        for (unsigned y = 0; y < height; ++y)
            crc[plane] = crc32(crc[plane], pixels + (size_t)pitch * y, width);
    }
    fprintf(stderr, "PREY_AV_PLANES frame=%u y=%08lx cr=%08lx cb=%08lx\n",
            frame, crc[0], crc[1], crc[2]);
}

/* Both sync decode and the successful async wait finalize the frame here.
 * An empty wait and an async poll timeout skip this call entirely. */
static void trace_frame_complete(CPU *c) {
    uint64_t handle = c->rcx;
    L_0001B0007D20(c);
    if (handle && handle == atomic_load(&reset_movie)) atomic_store(&reset_frame_ns, monotonic_ns());
    if (handle && handle == atomic_load(&launch_movie)) atomic_store(&launch_frame_ns, monotonic_ns());
    if (avtrace) fprintf(stderr, "PREY_AV_VIDEO ns=%" PRIu64 " handle=%" PRIx64 " frame=%u rate=%u div=%u\n",
                         monotonic_ns(), handle, rd32(handle+12), rd32(handle+20), rd32(handle+24));
    if (avtrace) prey_waveout_trace_video();
    if ((avtrace || verify_planes) && handle == atomic_load(&neuromod_movie)) trace_planes(handle);
    if (atomic_load(&pending_count))
        trace_movie(handle, rd32(handle + 28) ? READ_FAILED : FRAME_COMPLETE);
}

static void trace_close(CPU *c) {
    uint64_t expected = c->rcx;
    atomic_compare_exchange_strong(&neuromod_movie, &expected, 0);
    expected = c->rcx;
    atomic_compare_exchange_strong(&reset_movie, &expected, 0);
    expected = c->rcx;
    atomic_compare_exchange_strong(&launch_movie, &expected, 0);
    trace_movie(c->rcx, CLOSED);
    L_0001B0008D30(c);
}

static void movie_should_skip(CPU *c) {
    /* Let Bink recover one late frame per update. A second skip would loop
     * back into an unlimited drain on the game thread (the original hitch). */
    if (c->rcx && c->rcx == atomic_load(&neuromod_movie) &&
        rd64(c->rsp) == (prey_is_whiplash ? UINT64_C(0x180F1EA23) : UINT64_C(0x180EFB413))) {
        c->rax = 0;
        c->rsp += 8;
        return;
    }
    L_0001B0008680(c);
    if (avtrace && (uint32_t)c->rax) fprintf(stderr,"PREY_AV_SKIP ns=%" PRIu64 "\n",monotonic_ns());
}

static cpu_set_t fast_cores;

static void find_fast_cores(void) {
    long count = sysconf(_SC_NPROCESSORS_CONF);
    if (count < 2 || count > CPU_SETSIZE) return;
    int capacity[CPU_SETSIZE] = {0}, best = 0;
    for (int i = 0; i < count; ++i) {
        char path[96];
        snprintf(path, sizeof path, "/sys/devices/system/cpu/cpu%d/cpu_capacity", i);
        FILE *f = fopen(path, "r");
        if (!f) return;
        int ok = fscanf(f, "%d", &capacity[i]);
        fclose(f);
        if (ok != 1 || capacity[i] <= 0) return;
        if (capacity[i] > best) best = capacity[i];
    }
    for (int i = 0; i < count; ++i)
        if (capacity[i] * 4 >= best * 3) CPU_SET(i, &fast_cores);
}

/* Scope affinity to the two injection slices. The pool also serves other
 * movies and inherits the game process's current cpuset. */
static void decode_slice(CPU *c) {
    uint64_t handle = c->rcx;
    cpu_set_t saved, fast;
    int changed = 0, priority_changed = 0, old_priority = 0;
    if (handle == atomic_load(&neuromod_movie) && rd64(c->rsp) == UINT64_C(0x1B000E592)
            && !sched_getaffinity(0, sizeof saved, &saved)) {
        old_priority = getpriority(PRIO_PROCESS, 0);
        if (old_priority > -4) priority_changed = setpriority(PRIO_PROCESS, 0, -4) == 0;
        CPU_AND(&fast, &saved, &fast_cores);
        if (CPU_COUNT(&fast) >= 2 && !CPU_EQUAL(&fast, &saved))
            changed = !sched_setaffinity(0, sizeof fast, &fast);
    }
    uint64_t start = avtrace ? monotonic_ns() : 0;
    int cpu = avtrace ? sched_getcpu() : 0;
    L_0001B00081F0(c);
    if (avtrace)
        fprintf(stderr, "PREY_AV_SLICE ns=%" PRIu64 " start=%" PRIu64 " handle=%" PRIx64
                        " tid=%d cpu=%d end_cpu=%d\n",
                monotonic_ns(), start, handle, gettid(), cpu, sched_getcpu());
    if (changed) sched_setaffinity(0, sizeof saved, &saved);
    if (priority_changed) setpriority(PRIO_PROCESS, 0, old_priority);
}

void (*prey_bink_lookup(uint64_t target))(CPU *) {
    if (target < BINK_BASE || target - BINK_BASE >= BINK_SIZE) return NULL;
    if (atomic_load_explicit(&state, memory_order_acquire) < 2) {
        fprintf(stderr, "STOP bink call before its image was mapped target=0x%" PRIx64 "\n", target);
        exit(73);
    }
    switch (target) {
    case UINT64_C(0x1B00081F0): return decode_slice;
    case UINT64_C(0x1B0007660): return trace_open;
    case UINT64_C(0x1B000E780): return trace_decode_start;
    case UINT64_C(0x1B000EBA0): return trace_async_wait;
    case UINT64_C(0x1B0007D20): return trace_frame_complete;
    case UINT64_C(0x1B0008D30): return trace_close;
    case UINT64_C(0x1B0008680): return movie_should_skip;
    }
    /* Decode workers revisit a small set of lifted blocks for every tile. */
    static _Thread_local const bink2w64_recomp_entry_t *cache[256];
    unsigned slot = (unsigned)((target >> 2) ^ (target >> 10)) & 255;
    const bink2w64_recomp_entry_t *entry = cache[slot];
    if (entry && entry->va == target) return entry->fn;
    uint32_t low = 0, high = bink2w64_recomp_dispatch_count;
    while (low < high) {
        uint32_t mid = low + (high - low) / 2;
        if (bink2w64_recomp_dispatch_table[mid].va < target) low = mid + 1; else high = mid;
    }
    if (low == bink2w64_recomp_dispatch_count || bink2w64_recomp_dispatch_table[low].va != target) {
        fprintf(stderr, "STOP bink missing static target=0x%" PRIx64 "\n", target);
        exit(71);
    }
    entry = &bink2w64_recomp_dispatch_table[low];
    cache[slot] = entry;
    return entry->fn;
}

/* Indirect calls emitted inside this DLL already run on the active guest CPU.
 * Keep calls to the external IAT and callbacks on the process dispatcher. */
void prey_bink_indirect(CPU *c, uint64_t target) {
    if (target >= BINK_BASE + 0xf000 && target < BINK_BASE + 0x36000) {
        prey_bink_lookup(target)(c);
        return;
    }
    dispatch(c, target);
}

/* Bink's statically linked (VS2008-era) CRT asks for a Win32 the game itself never needed. Its
 * heap is its own (HeapCreate): blocks carry their size in a 16-byte header, so HeapSize and
 * HeapReAlloc work. The rest are the process-start queries of that CRT, answered for an ASCII
 * "C" locale. Handled here means: result in rax and the return address popped, the contract of
 * win64_dispatch_import. */
#define BINK_HEAP UINT64_C(0xB1A4E000)
static uint64_t heap_alloc(uint64_t size, int zero) {
    uint64_t block = win64_alloc((size_t)size + 16, zero);
    if (!block) return 0;
    memcpy(win64_pointer(block, 8, 1), &size, 8);
    return block + 16;
}
static uint64_t heap_size(uint64_t p) { uint64_t size; memcpy(&size, win64_pointer(p - 16, 8, 0), 8); return size; }
static void ret_value(CPU *c, uint64_t value) {
    c->rax = value;
    c->rsp += 8;
}
static uint16_t c1_type(unsigned ch) {
    uint16_t t = 0;
    if (ch >= 'A' && ch <= 'Z') t |= 0x1 | 0x100;
    if (ch >= 'a' && ch <= 'z') t |= 0x2 | 0x100;
    if (ch >= '0' && ch <= '9') t |= 0x4;
    if (ch == 32 || (ch >= 9 && ch <= 13)) t |= 0x8;
    if (ch == 32 || ch == 9) t |= 0x40;
    if (ch < 32 || ch == 127) t |= 0x20;
    if (ch > 32 && ch < 127 && !(t & 0x104)) t |= 0x10;
    if ((ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f') || (ch >= 'A' && ch <= 'F')) t |= 0x80;
    return t;
}
static unsigned guest_char(uint64_t base, int64_t i, int wide) {
    if (wide) { uint16_t w; memcpy(&w, win64_pointer(base + 2ull * (uint64_t)i, 2, 0), 2); return w; }
    uint8_t b; memcpy(&b, win64_pointer(base + (uint64_t)i, 1, 0), 1); return b;
}
static void put_char(uint64_t base, int64_t i, int wide, unsigned ch) {
    if (wide) { uint16_t w = (uint16_t)ch; memcpy(win64_pointer(base + 2ull * (uint64_t)i, 2, 1), &w, 2); }
    else { uint8_t b = (uint8_t)ch; memcpy(win64_pointer(base + (uint64_t)i, 1, 1), &b, 1); }
}
static int via(CPU *c, const char *name) {
    CPU t = *c;
    if (!win64_dispatch_import(&t, "KERNEL32.dll", name)) return 0;
    *c = t;
    return 1;
}
static int bink_crt_import(CPU *c, const char *name) {
    if (!strcmp(name, "HeapCreate")) { ret_value(c, BINK_HEAP); return 1; }
    if (!strcmp(name, "HeapDestroy") || !strcmp(name, "HeapSetInformation")) { ret_value(c, 1); return 1; }
    if (!strcmp(name, "HeapAlloc")) { ret_value(c, heap_alloc(c->r8, (c->rdx & 8) != 0)); return 1; }
    if (!strcmp(name, "HeapFree")) { if (c->r8) win64_free(c->r8 - 16); ret_value(c, 1); return 1; }
    if (!strcmp(name, "HeapSize")) { ret_value(c, c->r8 ? heap_size(c->r8) : UINT64_MAX); return 1; }
    if (!strcmp(name, "HeapReAlloc")) {
        uint64_t old = c->r8, size = c->r9, fresh = heap_alloc(size, (c->rdx & 8) != 0);
        if (fresh && old) {
            uint64_t keep = heap_size(old);
            if (keep > size) keep = size;
            if (keep) memcpy(win64_pointer(fresh, (size_t)keep, 1), win64_pointer(old, (size_t)keep, 0), (size_t)keep);
            win64_free(old - 16);
        }
        ret_value(c, fresh);
        return 1;
    }
    if (!strcmp(name, "GetStartupInfoA") || !strcmp(name, "GetStartupInfoW")) {
        unsigned char *info = win64_pointer(c->rcx, 104, 1);
        memset(info, 0, 104);
        uint32_t cb = 104;
        memcpy(info, &cb, 4);
        ret_value(c, 0);
        return 1;
    }
    if (!strcmp(name, "GetStdHandle")) { ret_value(c, UINT64_MAX); return 1; }
    if (!strcmp(name, "GetFileType")) { ret_value(c, 0); return 1; }
    if (!strcmp(name, "SetHandleCount")) { ret_value(c, (uint32_t)c->rcx); return 1; }
    if (!strncmp(name, "GetEnvironmentStrings", 21)) {
        static uint64_t empty;
        if (!empty) empty = win64_alloc(16, 1);
        ret_value(c, empty);
        return 1;
    }
    if (!strncmp(name, "FreeEnvironmentStrings", 22)) { ret_value(c, 1); return 1; }
    if (!strcmp(name, "GetACP")) { ret_value(c, 1252); return 1; }
    if (!strcmp(name, "GetOEMCP")) { ret_value(c, 437); return 1; }
    if (!strcmp(name, "IsValidCodePage")) { ret_value(c, 1); return 1; }
    if (!strcmp(name, "GetCPInfo")) {
        unsigned char *info = win64_pointer(c->rdx, 20, 1);
        memset(info, 0, 20);
        uint32_t one = 1;
        memcpy(info, &one, 4);
        info[4] = 63;
        ret_value(c, 1);
        return 1;
    }
    if (!strcmp(name, "GetStringTypeW") || !strcmp(name, "GetStringTypeA")) {
        /* W: (dwInfoType, src, cch, out); A: (locale, dwInfoType, src, cch, out). CT_CTYPE1 only. */
        int wide = name[13] == 'W';
        uint32_t type = (uint32_t)(wide ? c->rcx : c->rdx);
        uint64_t src = wide ? c->rdx : c->r8;
        int32_t count = (int32_t)(wide ? c->r8 : c->r9);
        uint64_t out = wide ? c->r9 : win64_argument(c, 4);
        if (type != 1) { ret_value(c, 0); return 1; }
        if (count < 0) { count = 0; while (guest_char(src, count, wide)) ++count; ++count; }
        for (int32_t i = 0; i < count; ++i) {
            unsigned ch = guest_char(src, i, wide);
            uint16_t t = ch < 128 ? c1_type(ch) : 0x100;
            memcpy(win64_pointer(out + 2ull * (uint64_t)i, 2, 1), &t, 2);
        }
        ret_value(c, 1);
        return 1;
    }
    if (!strcmp(name, "LCMapStringW") || !strcmp(name, "LCMapStringA")) {
        /* (locale, flags, src, cch, dst, cchDest): ASCII case mapping, otherwise a copy. */
        int wide = name[11] == 'W';
        uint32_t flags = (uint32_t)c->rdx;
        uint64_t src = c->r8, dst = win64_argument(c, 4);
        int32_t count = (int32_t)c->r9, room = (int32_t)win64_argument(c, 5);
        if (count < 0) { count = 0; while (guest_char(src, count, wide)) ++count; ++count; }
        if (!room) { ret_value(c, (uint32_t)count); return 1; }
        if (room < count) { win64_set_error(122); ret_value(c, 0); return 1; }
        for (int32_t i = 0; i < count; ++i) {
            unsigned ch = guest_char(src, i, wide);
            if ((flags & 0x100) && ch >= 'A' && ch <= 'Z') ch += 32;
            if ((flags & 0x200) && ch >= 'a' && ch <= 'z') ch -= 32;
            put_char(dst, i, wide, ch);
        }
        ret_value(c, (uint32_t)count);
        return 1;
    }
    if (!strcmp(name, "GetLocaleInfoA")) { ret_value(c, 0); return 1; }
    if (!strcmp(name, "EncodePointer") || !strcmp(name, "DecodePointer")) { ret_value(c, c->rcx); return 1; }
    if (!strcmp(name, "IsDebuggerPresent") || !strcmp(name, "SetUnhandledExceptionFilter") ||
        !strcmp(name, "SetErrorMode")) { ret_value(c, 0); return 1; }
    if (!strcmp(name, "AddVectoredExceptionHandler")) { ret_value(c, UINT64_C(0xB1A4E100)); return 1; }
    if (!strcmp(name, "RemoveVectoredExceptionHandler")) { ret_value(c, 1); return 1; }
    if (!strcmp(name, "OutputDebugStringA")) {
        fprintf(stderr, "PREY_BINK_DEBUG %s\n", c->rcx ? win64_string_a(c->rcx) : "");
        ret_value(c, 0);
        return 1;
    }
    if (!strcmp(name, "MessageBoxA")) {
        fprintf(stderr, "PREY_BINK_MESSAGE %s\n", c->rdx ? win64_string_a(c->rdx) : "");
        ret_value(c, 1);
        return 1;
    }
    if (!strcmp(name, "GetModuleFileNameA")) {
        const char *path = c->rcx == BINK_BASE ? "C:\\Prey\\Binaries\\Danielle\\x64\\Release\\bink2w64.dll"
                                               : "C:\\Prey\\Binaries\\Danielle\\x64\\Release\\Prey.exe";
        uint32_t room = (uint32_t)c->r8, n = (uint32_t)strlen(path);
        if (!room) { ret_value(c, 0); return 1; }
        if (n >= room) n = room - 1;
        memcpy(win64_pointer(c->rdx, n + 1, 1), path, n);
        put_char(c->rdx, n, 0, 0);
        ret_value(c, n);
        return 1;
    }
    if (!strcmp(name, "GetWindowsDirectoryA") || !strcmp(name, "GetSystemDirectoryA")) {
        const char *path = name[3] == 'W' ? "C:\\Windows" : "C:\\Windows\\System32";
        uint32_t room = (uint32_t)c->rdx, n = (uint32_t)strlen(path);
        if (room <= n) { ret_value(c, n + 1); return 1; }
        memcpy(win64_pointer(c->rcx, n + 1, 1), path, n + 1);
        ret_value(c, n);
        return 1;
    }
    if (!strcmp(name, "GetEnvironmentVariableA")) { win64_set_error(203); ret_value(c, 0); return 1; }
    if (!strcmp(name, "FlsAlloc")) return via(c, "TlsAlloc");
    if (!strcmp(name, "FlsFree")) return via(c, "TlsFree");
    if (!strcmp(name, "FlsGetValue")) return via(c, "TlsGetValue");
    if (!strcmp(name, "FlsSetValue")) return via(c, "TlsSetValue");
    return 0;
}

int prey_bink_import(CPU *c, uint64_t target) {
    if (target < BINK_HLE_BASE || target - BINK_HLE_BASE >= BINK_IMPORTS * 8ull) return 0;
    const bink2w64_hle_import_t *import = &bink2w64_recomp_imports[(target - BINK_HLE_BASE) / 8];
    static unsigned logged;
    if (logged < 200) { ++logged; fprintf(stderr, "PREY_BINK_IMPORT %s!%s\n", import->dll, import->name); }
    /* The heap is always Bink's own (sizes in a header), never the game's. */
    if (!strncmp(import->name, "Heap", 4) && bink_crt_import(c, import->name)) return 1;
    if (win64_dispatch_import(c, import->dll, import->name)) return 1;
    if (!strcasecmp(import->dll, "WINMM.dll") && prey_waveout_import(c, import->name)) return 1;
    if (bink_crt_import(c, import->name)) return 1;
    fprintf(stderr, "STOP unimplemented bink import %s!%s\n", import->dll, import->name);
    exit(70);
}

static void bink_stop(const char *why, uint64_t value) {
    fprintf(stderr, "STOP bink loader %s value=0x%" PRIx64 "\n", why, value);
    exit(73);
}

static void relocate(unsigned char *image, uint32_t pe) {
    uint32_t rva = r32(image + pe + 24 + 112 + 5 * 8), size = r32(image + pe + 24 + 112 + 5 * 8 + 4);
    int64_t delta = (int64_t)(BINK_BASE - BINK_ORIGINAL_BASE);
    unsigned count = 0;
    for (uint32_t at = 0; at + 8 <= size;) {
        uint32_t page = r32(image + rva + at), block = r32(image + rva + at + 4);
        if (block < 8 || at + block > size) bink_stop("relocation block", at);
        for (uint32_t i = 8; i + 2 <= block; i += 2) {
            uint16_t entry = r16(image + rva + at + i);
            unsigned type = entry >> 12, offset = entry & 0xfff;
            if (type == 0) continue;
            if (type != 10) bink_stop("relocation type", type);
            uint64_t where = (uint64_t)page + offset;
            if (where + 8 > BINK_SIZE) bink_stop("relocation bounds", where);
            uint64_t value = r64(image + where) + (uint64_t)delta;
            memcpy(image + where, &value, 8);
            ++count;
        }
        at += block;
    }
    fprintf(stderr, "PREY_BINK relocations=%u\n", count);
}

static void patch_imports(unsigned char *image, uint32_t pe) {
    uint32_t directory = r32(image + pe + 24 + 112 + 8);
    unsigned patched = 0;
    for (uint32_t at = directory;; at += 20) {
        uint32_t original = r32(image + at), name = r32(image + at + 12), first = r32(image + at + 16);
        if (!original && !name && !first) break;
        const char *dll = (const char *)image + name;
        uint32_t lookup = original ? original : first;
        for (uint32_t n = 0;; ++n) {
            uint64_t value = r64(image + lookup + 8ull * n);
            if (!value) break;
            char ordinal[24];
            const char *import_name;
            if (value >> 63) { snprintf(ordinal, sizeof ordinal, "#%u", (unsigned)(value & 0xffff)); import_name = ordinal; }
            else import_name = (const char *)image + (uint32_t)value + 2;
            uint64_t slot = BINK_BASE + first + 8ull * n;
            unsigned i;
            for (i = 0; i < BINK_IMPORTS; ++i) if (bink2w64_recomp_imports[i].slot == slot) break;
            if (i == BINK_IMPORTS || strcasecmp(bink2w64_recomp_imports[i].dll, dll) || strcmp(bink2w64_recomp_imports[i].name, import_name))
                bink_stop("IAT differs from the lifted metadata", slot);
            uint64_t sentinel = BINK_HLE_BASE + 8ull * i;
            memcpy(image + first + 8ull * n, &sentinel, 8);
            ++patched;
        }
    }
    if (patched != BINK_IMPORTS) bink_stop("incomplete IAT", patched);
}

static int dllmain(CPU *c, unsigned reason) {
    CPU saved = *c;
    uint64_t top = (c->rsp - 0x40) & ~UINT64_C(15);
    win64_pointer(top - 8, 0x30, 1);
    c->rsp = top;
    push64(c, 0);
    c->rcx = BINK_BASE; c->rdx = reason; c->r8 = 0;
    dispatch(c, BINK_ENTRY);
    int ok = (uint32_t)c->rax != 0;
    if (c->rsp != top) bink_stop("DllMain returned with a wrong stack", c->rsp);
    *c = saved;
    return ok;
}

/* debug.prey.binktest=1: run Bink's audio inverse transform (0x1B00364E0) on a fixed input with both
 * of its CPU tables (SSE3, SSE2) and save the output; tools/bink_fft_native.py runs the same on the
 * original DLL natively for comparison. */
static float bink_test_out[2048] __attribute__((aligned(64)));
static float bink_test_in[2048] __attribute__((aligned(64)));
static void bink_fft_test(CPU *c) {
    char v[PROP_VALUE_MAX] = {0};
    __system_property_get("debug.prey.binktest", v);
    if (v[0] != '1') return;
    static const uint32_t tables[2] = {0x42770, 0x42720};
    static const unsigned sizes[3] = {64, 256, 1024};
    uint64_t old_table;
    memcpy(&old_table, (void *)(uintptr_t)(BINK_BASE + 0x57F48), 8);
    for (unsigned t = 0; t < 2; ++t) for (unsigned z = 0; z < 3; ++z) {
        unsigned n = sizes[z];
        uint64_t table = BINK_BASE + tables[t];
        memcpy((void *)(uintptr_t)(BINK_BASE + 0x57F48), &table, 8);
        for (unsigned i = 0; i < n; ++i) { bink_test_in[i] = sinf(i * 0.37f) + (float)(i % 7) * 0.1f; bink_test_out[i] = 0; }
        CPU saved = *c;
        c->rsp = (c->rsp - 0x100) & ~UINT64_C(15);
        push64(c, 0);
        c->rcx = (uint64_t)(uintptr_t)bink_test_out; c->rdx = (uint64_t)(uintptr_t)bink_test_in; c->r8 = n;
        dispatch(c, BINK_BASE + 0x364E0);
        *c = saved;
        fprintf(stderr, "PREY_BINK_FFT table=%x n=%u out=%.6g %.6g %.6g %.6g %.6g %.6g %.6g %.6g\n", tables[t], n,
                bink_test_out[0], bink_test_out[1], bink_test_out[2], bink_test_out[3], bink_test_out[4], bink_test_out[5],
                bink_test_out[6], bink_test_out[7]);
        char path[512];
        const char *files = getenv("PREY_PORT_DIR");
        snprintf(path, sizeof path, "%s/binkfft-%x-%u.bin", files ? files : ".", tables[t], n);
        FILE *f = fopen(path, "wb");
        if (f) { fwrite(bink_test_out, 4, n, f); fclose(f); }
    }
    memcpy((void *)(uintptr_t)(BINK_BASE + 0x57F48), &old_table, 8);
}

void prey_bink_init(CPU *c) {
    if (atomic_load(&state) != 1) return;
    const unsigned char *file = file_bytes;
    uint32_t pe = r32(file + 0x3c);
    if (memcmp(file, "MZ", 2) || memcmp(file + pe, "PE\0\0", 4) || r16(file + pe + 4) != 0x8664 ||
        r64(file + pe + 24 + 24) != BINK_ORIGINAL_BASE || r32(file + pe + 24 + 56) != BINK_SIZE)
        bink_stop("PE identity", pe);
    unsigned char *image = mmap((void *)(uintptr_t)BINK_BASE, BINK_SIZE, PROT_READ | PROT_WRITE,
                                MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (image == MAP_FAILED || (uintptr_t)image != BINK_BASE) bink_stop("mapping", BINK_BASE);
    memcpy(image, file, BINK_HEADERS);
    unsigned sections = r16(file + pe + 6);
    uint32_t table = pe + 24 + r16(file + pe + 20);
    for (unsigned i = 0; i < sections; ++i) {
        const unsigned char *s = file + table + 40 * i;
        uint32_t vsize = r32(s + 8), va = r32(s + 12), rsize = r32(s + 16), raw = r32(s + 20);
        if ((uint64_t)va + (vsize > rsize ? vsize : rsize) > BINK_SIZE || (uint64_t)raw + rsize > file_size) bink_stop("section", va);
        memcpy(image + va, file + raw, rsize < vsize || !vsize ? rsize : vsize);
    }
    uint64_t base = BINK_BASE;
    memcpy(image + pe + 24 + 24, &base, 8);
    relocate(image, pe);
    patch_imports(image, pe);
    win64_region_add(BINK_BASE, BINK_SIZE, 1);
    win64_image_add(BINK_BASE, BINK_SIZE);
    free(file_bytes);
    file_bytes = NULL;
    atomic_store_explicit(&state, 2, memory_order_release);
    fprintf(stderr, "PREY_BINK mapped base=0x%" PRIx64 " bytes=0x%x imports=%u functions=%u\n",
            BINK_BASE, BINK_SIZE, BINK_IMPORTS, bink2w64_recomp_dispatch_count);
    if (!dllmain(c, 1)) bink_stop("DllMain(PROCESS_ATTACH) returned FALSE", 0);
    atomic_store_explicit(&state, 3, memory_order_release);
    fprintf(stderr, "PREY_BINK DllMain_PROCESS_ATTACH_TRUE\n");
    bink_fft_test(c);
    {
        /* Bink's audio transform picks its kernel table once (sub_1B002BD40: cpuid leaf 1, ECX bit 0):
         * SSE3 0x42770, else SSE2 0x42720. guest_cpuid reports no SSE3, and the SSE2 table does not
         * match the decoder's coefficient layout (natively the two give different output for the
         * same input; no x64 PC ever runs it), so video sound came out as four interleaved
         * signals - the "noise". The lifted SSE3 table matches the native DLL bit for bit
         * (debug.prey.binktest), so select it before the first BinkOpen. */
        uint64_t table = BINK_BASE + 0x42770;
        uint32_t chosen = 1;
        memcpy((void *)(uintptr_t)(BINK_BASE + 0x57F48), &table, 8);
        memcpy((void *)(uintptr_t)(BINK_BASE + 0x58258), &chosen, 4);
        fprintf(stderr, "PREY_BINK audio_fft=sse3\n");
    }
    char prop[PROP_VALUE_MAX] = {0};
    verify_planes = __system_property_get("debug.prey.binkverify", prop) && !strcmp(prop,"1");
    avtrace = __system_property_get("debug.prey.avtrace", prop) && !strcmp(prop,"1");
    __system_property_get("debug.prey.binkasync", prop);
    shell_async = strcmp(prop, "0") != 0;
    configure_video_filters();
    find_fast_cores();
    main_thread = pthread_self();
    pthread_t thread;
    if (shell_async && !pthread_create(&thread, NULL, prefetch_shell, NULL)) pthread_detach(thread);
}
