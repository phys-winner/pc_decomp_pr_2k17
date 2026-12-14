/* Mock only OS placement; the callback's CPU/result/errno must pass through. */
#define _GNU_SOURCE
#include "prey_edition.h"
#include <assert.h>
#include <errno.h>
#include <sched.h>
#include <stdio.h>
#include <sys/resource.h>
#include <pthread.h>

static cpu_set_t current;
static int priority=-10, priority_sets, priority_seen, priority_fail, priority_limit=40;
static int mock_getpriority(void) { errno=0; return priority; }
static int mock_setpriority(int value) {
    ++priority_sets;
    if (priority_fail) { errno=EACCES; return -1; }
    priority=value; errno=EBUSY; return 0;
}
static int mock_getrlimit(struct rlimit *out) { out->rlim_cur=out->rlim_max=(rlim_t)priority_limit; return 0; }
static int get_fail, set_fail, gets, sets, calls, nested, fail_restore;
static unsigned long seen;
static int mock_get(pid_t pid, size_t n, cpu_set_t *out) {
    (void)pid; assert(n == sizeof current); ++gets;
    if (get_fail) { errno=EPERM; return -1; }
    *out=current; errno=EBUSY; return 0;
}
static int mock_set(pid_t pid, size_t n, const cpu_set_t *in) {
    (void)pid; assert(n == sizeof current); ++sets;
    if (set_fail || (fail_restore && CPU_ISSET(4,in))) { errno=EINVAL; return -1; }
    current=*in; errno=EBUSY; return 0;
}
static void callback(CPU *c);
static PreyGuestFn hot_raw(uint64_t va) { assert(va==1); return callback; }
#define HOT_NAV_JOB_ENTRY 1
#define sched_getaffinity mock_get
#define sched_setaffinity mock_set
#define getpriority(which, who) mock_getpriority()
#define setpriority(which, who, value) mock_setpriority(value)
#define getrlimit(which, out) mock_getrlimit(out)
typedef struct { int tid, finishing; uint64_t priority_changes; } thread_state;
static thread_state worker, *current_thread = &worker;
static pthread_mutex_t threads_mutex = PTHREAD_MUTEX_INITIALIZER;
#define current current_thread
#include "win64_priority.inc"
#undef current
#include "prey_native_nav.inc"
#undef sched_getaffinity
#undef sched_setaffinity
static int host_priority_change;
static void callback(CPU *c) {
    assert(errno==EDOM); ++calls;
    seen=CPU_ISSET(0,&current) ? 1 : 0;
    priority_seen=priority;
    if (host_priority_change) {
        pthread_mutex_lock(&threads_mutex);
        assert(!priority_set_locked(&worker, -4));
        pthread_mutex_unlock(&threads_mutex);
    }
    if (nested && calls==1) hot_nav_job(c);
    c->rax += 17; c->rsp += 8;
    errno=ERANGE;
}
int main(void) {
    for (unsigned mode=0; mode<5; ++mode) {
        CPU c={0}; c.rsp=0x100;
        CPU_ZERO(&current); CPU_SET(4,&current); CPU_SET(7,&current);
        cpu_set_t before=current;
        gets=sets=calls=0; seen=0;
        get_fail=mode==1; set_fail=mode==2; nested=mode==3;
        hot_nav_little_mask=mode==4 ? 0 : 3;
        errno=EDOM; hot_nav_job(&c);
        assert(!memcmp(&current,&before,sizeof current));
        assert(!hot_nav_depth && c.rax==17*(nested?2:1) && c.rsp==0x100+8*(nested?2:1));
        assert(errno==ERANGE && seen==(mode==0 || mode==3));
        assert(gets==(mode==4?0:1));
        assert(sets==(mode==0 || mode==3 ? 2 : mode==2 ? 1 : 0));
    }
    CPU c={0};
    CPU_ZERO(&current); CPU_SET(4,&current); CPU_SET(7,&current);
    cpu_set_t original=current;
    get_fail=set_fail=nested=0; hot_nav_little_mask=3; fail_restore=1;
    errno=EDOM; hot_nav_job(&c);
    assert(hot_nav_restore_pending && CPU_ISSET(0,&current) && errno==ERANGE);
    /* A still-restricted resume must not replace the original saved mask. */
    int old_gets=gets;
    errno=EDOM; hot_nav_job(&c);
    assert(hot_nav_restore_pending && gets==old_gets && errno==ERANGE);
    fail_restore=0; hot_nav_little_mask=0; /* foreground, experiment disabled */
    errno=EDOM; hot_nav_job(&c);
    assert(!hot_nav_restore_pending && !memcmp(&current,&original,sizeof current));
    assert(errno==ERANGE && !hot_nav_depth);
    assert(priority==-10 && !priority_sets); /* priority untouched while the lever is off */
    /* Lowered for the callback only, restored once, nested callbacks included. */
    for (nested=0; nested<2; ++nested) {
        calls=priority_sets=0; hot_nav_nice=5;
        errno=EDOM; hot_nav_job(&c);
        assert(priority_seen==5 && priority==-10 && priority_sets==2 && errno==ERANGE && !hot_nav_depth);
    }
    nested=0; priority=10; priority_sets=0; /* never raises a thread that is already lower */
    errno=EDOM; hot_nav_job(&c); assert(priority==10 && !priority_sets);
    priority=-10; priority_fail=1; /* refused: run as before, nothing to restore */
    errno=EDOM; hot_nav_job(&c); assert(priority==-10 && priority_sets==1 && !hot_nav_nice_pending && errno==ERANGE);
    priority_fail=0; hot_nav_nice_saved=-10; hot_nav_nice_pending=1; priority=5; hot_nav_nice=0;
    errno=EDOM; hot_nav_job(&c); assert(priority==-10 && !hot_nav_nice_pending); /* late restore */
    assert(hot_nav_nice_allowed(5) && !hot_nav_nice_allowed(0) && !hot_nav_nice_allowed(20));
    priority_limit=20; assert(!hot_nav_nice_allowed(5)); /* could not be undone */
    priority=0; hot_nav_nice=5; host_priority_change=1;
    errno=EDOM; hot_nav_job(&c);
    assert(priority_seen==5 && priority==-4 && worker.priority_changes==1);
    assert(!hot_nav_nice_pending && errno==ERANGE);
    /* A setter after a failed restore must cancel that stale retry too. */
    hot_nav_nice_saved=0; hot_nav_nice_version=0; hot_nav_nice_pending=1;
    host_priority_change=0; hot_nav_nice=0;
    errno=EDOM; hot_nav_job(&c); assert(priority==-4 && !hot_nav_nice_pending);
    puts("HOT1_NAV_OK restore, failure paths, disabled placement, nested callbacks, CPU and errno");
    return 0;
}
