/* Lock, repair, counters and log for the renderer's lists of changed meshes (native/runtime64/spin/cpu64_meshlist.h). */
#include <stdint.h>
#include <stdio.h>
#include <time.h>
#include "../../native/runtime64/spin/cpu64_meshlist.h"

uint32_t win64_critical_try_for(uint64_t address, uint32_t microseconds);      /* how often we hold it now, 0 = not free in time */
void win64_critical_unlock(uint64_t address);

/* A take-out may be left for the next walk, a read without the lock is harmless, an append without it is the original race
 * and waits longest.  A thread that holds the lock normally has it for a few instructions, the pool's walk for a whole list. */
static const uint32_t LIMIT_US[MESHLIST_STEPS] = {50000, 2000, 50000, 250000};
enum { LEFT_IN, APPENDED_BARE, READ_BARE, ENDED, REPAIRED, KINDS };
static const char *const TEXT[KINDS] = {"take-out skipped, the lock was busy", "append without the lock", "read without the lock",
                                        "walk ended at an entry that points to itself", "list repaired"};
enum { LINES = 20, MINUTE = 60 };

typedef struct { uint64_t head, entry; uint32_t kind, before, after; } Event;       /* head = the lock where no list is known */
static uint64_t steps[MESHLIST_STEPS], busy[MESHLIST_STEPS], busy_told, told_at;
static uint32_t lines[KINDS], gave_up;
static Event waiting[4];                   /* what happened while the lock was held: written and read under the lock */
static uint32_t waiting_count;

static uint64_t count(uint64_t *n) { return __atomic_add_fetch(n, 1, __ATOMIC_RELAXED); }
static uint64_t seen(const uint64_t *n) { return __atomic_load_n(n, __ATOMIC_RELAXED); }

static __attribute__((noinline, cold)) void tell(const Event *e) {
    uint32_t n = __atomic_add_fetch(&lines[e->kind], 1, __ATOMIC_RELAXED);
    if (n > LINES) return;
    char what[96];
    if (e->kind == REPAIRED) snprintf(what, sizeof what, "head=%llx kept=%u+%u", (unsigned long long)e->head, e->before, e->after);
    else if (e->kind == ENDED) snprintf(what, sizeof what, "head=%llx entry=%llx", (unsigned long long)e->head, (unsigned long long)e->entry);
    else snprintf(what, sizeof what, "owner=%u", __atomic_load_n((const uint32_t *)(uintptr_t)(e->head + 16), __ATOMIC_RELAXED));
    fprintf(stderr, "PREY_MESHLIST %s: %s%s\n", TEXT[e->kind], what, n == LINES ? " (last line of this kind)" : "");
}

static __attribute__((noinline, cold)) void minute(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    uint64_t at = __atomic_load_n(&told_at, __ATOMIC_RELAXED), now = (uint64_t)t.tv_sec + 1;
    if ((at && now - at < MINUTE) || !__atomic_compare_exchange_n(&told_at, &at, now, 0, __ATOMIC_RELAXED, __ATOMIC_RELAXED)) return;
    uint64_t b[MESHLIST_STEPS], all = 0;
    for (int i = 0; i < MESHLIST_STEPS; ++i) all += b[i] = seen(&busy[i]);
    __atomic_store_n(&busy_told, all, __ATOMIC_RELAXED);
    fprintf(stderr, "PREY_MESHLIST walks=%llu taken_out=%llu own_appends=%llu busy: first=%llu take_out=%llu next=%llu append=%llu\n",
            (unsigned long long)seen(&steps[MESHLIST_FIRST]), (unsigned long long)seen(&steps[MESHLIST_TAKE_OUT]),
            (unsigned long long)seen(&steps[MESHLIST_APPEND]), (unsigned long long)b[MESHLIST_FIRST],
            (unsigned long long)b[MESHLIST_TAKE_OUT], (unsigned long long)b[MESHLIST_NEXT], (unsigned long long)b[MESHLIST_APPEND]);
}

/* A walk whose wait ran out only tries from then on, until the lock was free once: a holder that waits for the render thread
 * costs one wait, not one per entry. */
static __attribute__((noinline, cold)) uint32_t wait_for(uint64_t lock, uint32_t step) {
    int walks = step == MESHLIST_FIRST || step == MESHLIST_NEXT;
    count(&busy[step]);
    if (walks && __atomic_load_n(&gave_up, __ATOMIC_RELAXED)) return 0;
    uint32_t held = win64_critical_try_for(lock, LIMIT_US[step]);
    if (held) return held;
    if (walks) __atomic_store_n(&gave_up, 1, __ATOMIC_RELAXED);
    tell(&(Event){lock, 0, walks ? READ_BARE : step == MESHLIST_APPEND ? APPENDED_BARE : LEFT_IN, 0, 0});
    return 0;
}

uint32_t prey_meshlist_lock(uint64_t lock, uint32_t step) {
    uint32_t held = win64_critical_try_for(lock, 0);
    if (__builtin_expect(!held, 0)) held = wait_for(lock, step);
    if (held && __builtin_expect(__atomic_load_n(&gave_up, __ATOMIC_RELAXED), 0)) __atomic_store_n(&gave_up, 0, __ATOMIC_RELAXED);
    if (step == MESHLIST_FIRST || held) count(&steps[step]);
    return held;
}

/* Nothing is written to the log while this thread still holds the lock (the original holds it over a whole walk when it
 * walks for the mesh pool): such an event waits for the next step that gives the lock back. */
void prey_meshlist_unlock(uint64_t lock, uint32_t held) {
    Event e[4];
    uint32_t n = 0;
    if (!held) return;
    if (held == 1 && __builtin_expect(waiting_count, 0)) {
        for (; n < waiting_count; ++n) e[n] = waiting[n];
        waiting_count = 0;
    }
    win64_critical_unlock(lock);
    if (held != 1) return;
    for (uint32_t i = 0; i < n; ++i) tell(&e[i]);
    uint64_t all = seen(&busy[0]) + seen(&busy[1]) + seen(&busy[2]) + seen(&busy[3]);
    if (__builtin_expect(all != seen(&busy_told), 0)) minute();
}

/* `entry` was reached from the head and points to itself.  Taken out for good a moment ago, or the list is broken: then keep
 * the healthy run behind the head and the healthy run in front of it, and join them. */
__attribute__((cold)) void prey_meshlist_broken(uint64_t head, uint64_t entry, uint32_t held) {
    Event e = {head, entry, ENDED, 0, 0};
    if (!held) { tell(&e); return; }
    if (waiting_count < 4) waiting[waiting_count++] = e;
    enum { MOST = 1 << 20 };
    uint64_t first = head, last = head, n;
    while ((n = meshlist_get(first)) != head && meshlist_get(n + 8) == first && meshlist_get(n) != n && e.before < MOST) { first = n; ++e.before; }
    if (n == head && meshlist_get(head + 8) == first) return;
    if (n != head)
        while ((n = meshlist_get(last + 8)) != head && n != first && meshlist_get(n) == last && meshlist_get(n + 8) != n && e.after < MOST) { last = n; ++e.after; }
    meshlist_set(first, last);
    meshlist_set(last + 8, first);
    e.kind = REPAIRED;
    if (waiting_count < 4) waiting[waiting_count++] = e;
}
