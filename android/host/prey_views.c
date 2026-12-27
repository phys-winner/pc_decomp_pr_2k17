/* The renderer's views and the pool of render objects (called from lifted code, tools/fix_view_lists.py).
 *
 * A view keeps three lists with plain addresses of render objects.  At a level change the engine destroys the pool those
 * objects live in, but not the lists: an entry left in one of them is then a dead address, and the reader spins for ever on
 * the lock of whatever lies there now.  So when the pool ends, the lists of EVERY view are emptied and their arrays zeroed,
 * the unused part included, and the two readers leave out an entry that is still 0 (place claimed, never written).
 * The views are registered by their constructor: the shadow views belong to lights and cannot be reached from the renderer.
 *
 * A safeguard: it does not cover an address that was never a render object of this pool. */
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

typedef struct { uint32_t field, entry, words; const char *name; } ViewList;
/* list: size +0, limit +4, count +8, array +0x10, storage {array, places} +0x18.  words: leading pointers that must be set */
static const ViewList LISTS[] = {{0x1110, 24, 1, "permanent"}, {0xFD8, 8, 1, "compile"}, {0x1068, 16, 2, "temporary"}};
enum { FILL_JOBS = 5816, POST_JOB = 5784, SHADOW_JOBS = 5752 };     /* running counts of the view's three job states */

static pthread_mutex_t views_lock = PTHREAD_MUTEX_INITIALIZER;
static uint64_t *views;
static size_t view_count, view_room;

static uint32_t get32(uint64_t a) { return __atomic_load_n((const uint32_t *)(uintptr_t)a, __ATOMIC_ACQUIRE); }
static uint64_t get64(uint64_t a) { return __atomic_load_n((const uint64_t *)(uintptr_t)a, __ATOMIC_ACQUIRE); }

void prey_view_born(uint64_t view) {
    pthread_mutex_lock(&views_lock);
    if (view_count == view_room) {
        size_t room = view_room ? view_room * 2 : 64;
        uint64_t *grown = realloc(views, room * sizeof *views);
        if (!grown) { fprintf(stderr, "PREY_VIEWS out of memory\n"); abort(); }
        views = grown; view_room = room;
    }
    views[view_count++] = view;
    pthread_mutex_unlock(&views_lock);
}

void prey_view_dead(uint64_t view) {
    pthread_mutex_lock(&views_lock);
    for (size_t i = view_count; i-- > 0;)
        if (views[i] == view) { views[i] = views[--view_count]; break; }
    pthread_mutex_unlock(&views_lock);
}

/* Render thread, main thread waiting in FreeResources: nobody starts a new job for a view here.  A list job that is still
 * under way is waited for.  The fill count is not: a view opened for the next frame keeps it above 0 until the main thread
 * goes on, which waits for us. */
void prey_views_pool_end(void) {
    unsigned left[3] = {0}, filling = 0, late = 0;
    int budget = 2000;                                              /* of 1 ms, for all views together */
    pthread_mutex_lock(&views_lock);
    for (size_t i = 0; i < view_count; ++i) {
        uint64_t v = views[i];
        while ((get32(v + POST_JOB) || get32(v + SHADOW_JOBS)) && budget > 0) { nanosleep(&(struct timespec){0, 1000000}, NULL); --budget; }
        int busy = get32(v + POST_JOB) || get32(v + SHADOW_JOBS);
        late += busy;
        filling += get32(v + FILL_JOBS) != 0;
        for (int k = 0; k < 3; ++k) {
            uint64_t list = v + LISTS[k].field, storage = get64(list + 0x18);
            left[k] += get32(list + 8);
            __atomic_store_n((uint32_t *)(uintptr_t)(list + 8), 0, __ATOMIC_RELEASE);
            if (busy) continue;                                    /* its reader has no check inside the loop: 0 would crash it */
            if (storage && get64(storage)) memset((void *)(uintptr_t)get64(storage), 0, get64(storage + 8) * LISTS[k].entry);
        }
    }
    fprintf(stderr, "PREY_VIEWS pool end: views=%zu left permanent=%u compile=%u temporary=%u filling=%u waited_ms=%d late=%u\n",
            view_count, left[0], left[1], left[2], filling, 2000 - budget, late);
    pthread_mutex_unlock(&views_lock);
}

static __attribute__((noinline, cold)) void close_up(uint64_t view, const ViewList *l, uint64_t array, uint32_t first, uint32_t count) {
    static unsigned told;
    uint32_t kept = first;
    for (uint32_t i = first; i < count; ++i) {
        const uint64_t *e = (const uint64_t *)(uintptr_t)(array + (uint64_t)i * l->entry);
        if (!e[0] || (l->words == 2 && !e[1])) continue;
        memcpy((void *)(uintptr_t)(array + (uint64_t)kept++ * l->entry), e, l->entry);
    }
    __atomic_store_n((uint32_t *)(uintptr_t)(view + l->field + 8), kept, __ATOMIC_RELEASE);
    if (__atomic_add_fetch(&told, 1, __ATOMIC_RELAXED) <= 50)
        fprintf(stderr, "PREY_VIEWS empty entry: list=%s view=%llx type=%u first=%u count=%u kept=%u\n", l->name,
                (unsigned long long)view, get32(view + 20), first, count, kept);
}

/* Before a reader's loop: one load and one compare per entry; the list is touched only when an entry is missing. */
static void drop_empty(uint64_t view, const ViewList *l) {
    uint64_t array = get64(view + l->field + 0x10);
    uint32_t count = get32(view + l->field + 8), size = get32(view + l->field);
    if ((int32_t)count <= 0) return;
    if (count > size) count = size;
    for (uint32_t i = 0; i < count; ++i) {
        const uint64_t *e = (const uint64_t *)(uintptr_t)(array + (uint64_t)i * l->entry);
        if (__builtin_expect(!e[0] || (l->words == 2 && !e[1]), 0)) { close_up(view, l, array, i, count); return; }
    }
}

void prey_view_permanent_ready(uint64_t view) { drop_empty(view, &LISTS[0]); }
void prey_view_compile_ready(uint64_t view) { drop_empty(view, &LISTS[1]); drop_empty(view, &LISTS[2]); }
