/* The renderer's two lists of changed meshes (entry = {next, prev}, circular, the head is an entry too).  Every thread that
 * links or unlinks an entry holds one critical section, except the render thread: it walks the list and takes entries out
 * without it.  Two neighbours unlinked at the same moment leave a next pointer to an entry that points to itself, and the
 * next walk never comes back to the head.
 *
 * tools/fix_mesh_list_lock.py puts these steps into the lifted walks.  The lock is held only inside a step and nothing of
 * the game is called there.  No step waits without a limit: the render thread holds the lock of the mesh when it takes an
 * entry out, and another thread holds the list while it waits for that mesh.  Lock, counters, repair and log:
 * android/host/prey_meshlist.c. */
#ifndef RECOMP_CPU64_MESHLIST_H
#define RECOMP_CPU64_MESHLIST_H
#include <stdint.h>

typedef struct { uint64_t entry, next; } MeshStep;
enum { MESHLIST_FIRST, MESHLIST_TAKE_OUT, MESHLIST_NEXT, MESHLIST_APPEND, MESHLIST_STEPS };

uint32_t prey_meshlist_lock(uint64_t lock, uint32_t step);     /* 0: not free in time */
void prey_meshlist_unlock(uint64_t lock, uint32_t held);
void prey_meshlist_broken(uint64_t head, uint64_t entry, uint32_t held);

static inline uint64_t meshlist_get(uint64_t a) { return __atomic_load_n((const uint64_t *)(uintptr_t)a, __ATOMIC_RELAXED); }
static inline void meshlist_set(uint64_t a, uint64_t v) { __atomic_store_n((uint64_t *)(uintptr_t)a, v, __ATOMIC_RELAXED); }

/* Diagnostic objects only: hold one of four unlinks up for 30-100 us between its reads and its writes. */
#ifdef PREY_MESHLIST_DIAG
#include <stdio.h>
#include <time.h>
static __attribute__((noinline)) void prey_meshlist_diag_delay(void) {
    static uint32_t calls;
    uint32_t n = __atomic_add_fetch(&calls, 1, __ATOMIC_RELAXED), r = n * 2654435761u;
    struct timespec a, b;
    if (n == 1) fprintf(stderr, "PREY_MESHLIST_DIAG delay is compiled in\n");
    if (r >> 30) return;
    long ns = 30000 + (long)((r >> 8) % 70000);
    clock_gettime(CLOCK_MONOTONIC, &a);
    do clock_gettime(CLOCK_MONOTONIC, &b); while ((b.tv_sec - a.tv_sec) * 1000000000L + b.tv_nsec - a.tv_nsec < ns);
}
#endif
#ifdef PREY_MESHLIST_RACE           /* tests/test_mesh_list_lock.py */
#elif defined PREY_MESHLIST_DIAG
#define PREY_MESHLIST_RACE() prey_meshlist_diag_delay()
#else
#define PREY_MESHLIST_RACE() ((void)0)
#endif

/* The first entry (the head itself: the list is empty) and the one after it. */
static inline MeshStep prey_meshlist_first(uint64_t lock, uint64_t head) {
    uint32_t held = prey_meshlist_lock(lock, MESHLIST_FIRST);
    MeshStep s = {meshlist_get(head), 0};
    s.next = meshlist_get(s.entry);
    if (s.next == s.entry && s.entry != head) {
        prey_meshlist_broken(head, s.entry, held);
        s.entry = held ? meshlist_get(head) : head;
        s.next = meshlist_get(s.entry);
    }
    prey_meshlist_unlock(lock, held);
    return s;
}

/* Go on to `entry`.  One that points to itself is in no list any more: end the walk, the rest comes at the next one. */
static inline MeshStep prey_meshlist_next(uint64_t lock, uint64_t head, uint64_t entry) {
    uint32_t held = prey_meshlist_lock(lock, MESHLIST_NEXT);
    MeshStep s = {entry, meshlist_get(entry)};
    if (s.next == entry && entry != head) {
        prey_meshlist_broken(head, entry, held);
        s.entry = head;
    }
    prey_meshlist_unlock(lock, held);
    return s;
}

/* Take the entry out; returns the one to go on with.  Without the lock the entry stays, the next walk finds it again. */
static inline uint64_t prey_meshlist_take_out(uint64_t lock, uint64_t entry, uint64_t next) {
    uint32_t held = prey_meshlist_lock(lock, MESHLIST_TAKE_OUT);
    if (!held) return next;
    uint64_t n = meshlist_get(entry), p = meshlist_get(entry + 8);
    PREY_MESHLIST_RACE();
    if (n != entry) next = n;
    meshlist_set(n + 8, p);
    PREY_MESHLIST_RACE();
    meshlist_set(p, n);
    meshlist_set(entry + 8, entry);
    meshlist_set(entry, entry);
    prey_meshlist_unlock(lock, held);
    return next;
}

/* The render thread's own append: 1 = the lifted code gives the lock back as it does for every other thread. */
static inline uint32_t prey_meshlist_append(uint64_t lock) { return prey_meshlist_lock(lock, MESHLIST_APPEND) != 0; }
#endif
