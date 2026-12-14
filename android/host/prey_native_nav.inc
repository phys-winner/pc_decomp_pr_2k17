/* Optional contention experiment for the *whole* VoxelizerProcessGeometryJob,
 * never per triangle. Restore the worker's exact affinity before its next job.
 * The second lever keeps the job on the fast cores at a lower priority: Android gives apps
 * RLIMIT_NICE 40, so the old value can be restored. It is used only when that limit allows it. */
#include <errno.h>
#include <sched.h>
#include <sys/resource.h>
extern uint64_t prey_sched_warm_little(int);
static uint64_t hot_nav_little_mask;
static int hot_nav_nice; /* 0 = leave the priority alone */
static _Thread_local unsigned hot_nav_depth;
static _Thread_local cpu_set_t hot_nav_saved;
static _Thread_local int hot_nav_restore_pending;
static void hot_nav_restore(void) {
    int rc;
    do { rc = sched_setaffinity(0, sizeof hot_nav_saved, &hot_nav_saved); } while (rc && errno == EINTR);
    hot_nav_restore_pending = rc != 0;
    if (rc) fprintf(stderr, "PREY_NATIVE_NAV restore_failed errno=%d\n", errno);
}
static _Thread_local int hot_nav_nice_pending, hot_nav_nice_saved;
static _Thread_local uint64_t hot_nav_nice_version;
extern int win64_priority_temporary(int, int *, uint64_t *);
extern int win64_priority_restore(int, uint64_t);
static int hot_nav_nice_allowed(int nice_value) {
    struct rlimit limit;
    return nice_value > 0 && nice_value <= 19 && !getrlimit(RLIMIT_NICE, &limit)
        && (limit.rlim_cur == RLIM_INFINITY || limit.rlim_cur >= 40);
}
static void hot_nav_nice_restore(void) {
    hot_nav_nice_pending = win64_priority_restore(hot_nav_nice_saved, hot_nav_nice_version);
    if (hot_nav_nice_pending) fprintf(stderr, "PREY_NATIVE_NAV nice_restore_failed errno=%d\n", errno);
}
static void hot_nav_job(CPU *c) {
    cpu_set_t saved, little;
    int saved_errno = errno, changed = 0, lowered = 0;
    int outer = !hot_nav_depth++;
    if (outer && hot_nav_restore_pending) hot_nav_restore();
    if (outer && !hot_nav_restore_pending && hot_nav_little_mask && !sched_getaffinity(0, sizeof saved, &saved)) {
        CPU_ZERO(&little);
        for (unsigned i = 0; i < 64 && i < CPU_SETSIZE; ++i)
            if (hot_nav_little_mask & (UINT64_C(1) << i)) CPU_SET(i, &little);
        changed = !sched_setaffinity(0, sizeof little, &little);
    }
    if (outer && hot_nav_nice_pending) hot_nav_nice_restore();
    if (outer && !hot_nav_nice_pending && hot_nav_nice) {
        lowered = win64_priority_temporary(hot_nav_nice, &hot_nav_nice_saved, &hot_nav_nice_version);
    }
    errno = saved_errno;
    hot_raw(HOT_NAV_JOB_ENTRY)(c);
    saved_errno = errno;
    if (lowered) hot_nav_nice_restore();
    if (changed) {
        hot_nav_saved = saved;
        hot_nav_restore();
    }
    --hot_nav_depth;
    errno = saved_errno;
}
