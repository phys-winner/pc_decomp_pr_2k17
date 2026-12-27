/* Order of "clear 256 bytes, lock, unlock, publish the pointer" as in the guest's 0x180207160 (0x1801C7F30 inside it).
 * A reader without the lock must never see the pointer together with the old bytes. x86 keeps the order; ARM keeps it only
 * with the store-release that tools/fix_spin_acquire.py puts at 0x180207253.
 * The 256 bytes are cold for the writer (last written by the reader's core, then cleaned out of the caches), the pointer's
 * line and the lock are hot. Arm "nolock" leaves the lock out: it shows whether the test can see a reordering at all.
 * usage: litmus [seconds per arm] [writer cpu] [reader cpu]; exit 1 if the release arm ever sees old bytes. */
#define _GNU_SOURCE
#include <pthread.h>
#include <sched.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "spin/cpu64_spin.h"

int guest_lock_unaligned;
enum { NODES = 65536, BYTES = 256 };
static unsigned char *pool;
static uint64_t node[NODES * 8];       /* one pointer per cache line */
static pthread_mutex_t mutex;
static pthread_barrier_t barrier;
enum { NOLOCK, PLAIN, RELEASE, ARMS };
static int arm, stop, cpus[2] = {-1, -1};
static uint64_t seen, stale_first, stale_last;

static void pin(int cpu) {
    if (cpu < 0) return;
    cpu_set_t set; CPU_ZERO(&set); CPU_SET(cpu, &set);
    if (sched_setaffinity(0, sizeof set, &set)) fprintf(stderr, "cpu %d not available\n", cpu);
}
static __attribute__((noinline)) void publish_plain(uint64_t a, uint64_t v) { wr64(a, v); }
static __attribute__((noinline)) void publish_release(uint64_t a, uint64_t v) { wr64_rel(a, v); }
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec * 1e-9; }

static void *writer(void *arg) {
    double end = now() + *(double *)arg;
    pin(cpus[0]);
    for (;;) {
        stop = now() > end;
        pthread_barrier_wait(&barrier);   /* the reader fills the pool */
        pthread_barrier_wait(&barrier);
        if (stop) return NULL;
        for (unsigned i = 0; i < NODES; ++i) {
            unsigned char *p = pool + (size_t)((i * 40503u) % NODES) * BYTES;
            *(volatile uint64_t *)&node[i * 8 + 1] = i;   /* pointer line hot */
            memset(p, 0, BYTES);
            if (arm != NOLOCK) { pthread_mutex_lock(&mutex); pthread_mutex_unlock(&mutex); }
            (arm == RELEASE ? publish_release : publish_plain)((uint64_t)(uintptr_t)&node[i * 8], (uint64_t)(uintptr_t)p);
        }
        pthread_barrier_wait(&barrier);
    }
}
static void *reader(void *arg) {
    (void)arg; pin(cpus[1]);
    for (;;) {
        pthread_barrier_wait(&barrier);
        if (!stop) {
            memset(node, 0, sizeof node);
            memset(pool, 0xEB, (size_t)NODES * BYTES);
#ifdef __aarch64__
            for (size_t o = 0; o < (size_t)NODES * BYTES; o += 64) __asm__ volatile("dc civac, %0" :: "r"(pool + o));
            __asm__ volatile("dsb ish");
#endif
        }
        pthread_barrier_wait(&barrier);
        if (stop) return NULL;
        for (unsigned i = 0; i < NODES; ++i) {
            uint64_t p;
            while (!(p = *(volatile uint64_t *)&node[i * 8])) {}
            uint64_t first = *(volatile uint64_t *)(uintptr_t)(p + 8);
            uint32_t last = *(volatile uint32_t *)(uintptr_t)(p + 228);
            stale_first += first != 0; stale_last += last != 0; ++seen;
        }
        pthread_barrier_wait(&barrier);
    }
}
int main(int argc, char **argv) {
    double seconds = argc > 1 ? atof(argv[1]) : 2;
    if (argc > 3) { cpus[0] = atoi(argv[2]); cpus[1] = atoi(argv[3]); }
    pthread_mutexattr_t attr; pthread_mutexattr_init(&attr); pthread_mutexattr_settype(&attr, PTHREAD_MUTEX_RECURSIVE);
    pthread_mutex_init(&mutex, &attr); pthread_barrier_init(&barrier, NULL, 2);
    if (posix_memalign((void **)&pool, 64, (size_t)NODES * BYTES)) return 2;
    int bad = 0;
    static const char *const names[ARMS] = {"nolock", "plain", "release"};
    for (arm = NOLOCK; arm < ARMS; ++arm) {
        pthread_t w, r; seen = stale_first = stale_last = 0; stop = 0;
        pthread_create(&r, NULL, reader, NULL); pthread_create(&w, NULL, writer, &seconds);
        pthread_join(w, NULL); pthread_join(r, NULL);
        printf("%s: published=%llu old_object_field=%llu old_flags=%llu\n", names[arm],
               (unsigned long long)seen, (unsigned long long)stale_first, (unsigned long long)stale_last);
        if (arm == RELEASE) bad = stale_first || stale_last;
    }
    return bad;
}
