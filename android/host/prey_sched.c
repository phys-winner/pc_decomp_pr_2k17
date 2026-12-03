/* Thread placement, ADPF performance hints and short waits for the Prey port (PERF-PLAN.md 1.3, 2.1, 2.2).
 *
 * Measured 2026-11-21 in the Lobby fight (build/perf/burstprof.py): the render thread spins in its
 * Sleep(0) handshake and looks like the busiest thread, so the scheduler kept it on the prime core
 * (cpu7, Cortex-X4) while the main thread -- the one the frame waits for -- ran on A720 cores and
 * even on an A520.  The vendor governor also lowers the clock caps within a minute.
 *
 * Placement (debug.prey.affinity, default 3; A/B 2026-11-21 s2a/s2b: same FPS, p99 35.8 -> 29.7 ms and
 * 40 % less main-thread waiting for the CheckOcclusion job with the workers on the mid tier):
 *   1  every guest thread starts on all CPUs but the prime tier; the main thread (identified by its
 *      SyncMainWithRender handshake) gets the mid + prime tiers, so it is the only game thread that
 *      may use the prime core and the scheduler moves it there; the render thread gets the mid tier.
 *   2  as 1, but the main thread is pinned to the prime tier only.
 *   3  as 1, and the JobSystem workers (named by the guest) go to the mid tier.
 *   0  off (the guest's own SetThreadAffinityMask requests are applied literally, as before).
 * While a policy is active the guest's SetThreadAffinityMask requests are not applied.
 *
 * ADPF (launcher option adpf, PORT_OPTION_ADPF, on by default since 26 November 2026;
 * debug.prey.adpf=0 can disable it for development, but cannot override the launcher's off): one APerformanceHint session with the main and render threads,
 * target debug.prey.adpf_ms (default 16.7 ms); each present reports the frame interval minus the
 * time the main thread spent waiting for the render thread in the handshake, i.e. the main thread's
 * work for that frame.  The power HAL uses it to raise clocks/placement for exactly these threads.
 *
 * Every 10 s one PREY_SCHED line reports roles, masks, ADPF state and the occlusion-wait counters. */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <inttypes.h>
#include <pthread.h>
#include <sched.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/syscall.h>
#include <sys/system_properties.h>
#include <time.h>
#include <unistd.h>
#include <linux/futex.h>
#include <sys/stat.h>

#define MAX_CPUS 32

void win64_kernel_sem_stats(uint64_t out[8]);   /* win64_kernel.c: lock-free semaphore counters */
uint64_t win64_kernel_sem_objects(void);

static pthread_once_t sched_once = PTHREAD_ONCE_INIT;
static int policy;                 /* debug.prey.affinity */
static int adpf_wanted;            /* debug.prey.adpf */
static int64_t adpf_target_ns;
static uint64_t mask_all, mask_prime, mask_mid, mask_little;
static uint64_t mask_default, mask_main, mask_render;

static int prop_int(const char *name, int fallback) {
    char v[PROP_VALUE_MAX] = {0};
    if (__system_property_get(name, v) <= 0 || !v[0]) return fallback;
    return atoi(v);
}
static double prop_double(const char *name, double fallback) {
    char v[PROP_VALUE_MAX] = {0};
    if (__system_property_get(name, v) <= 0 || !v[0]) return fallback;
    return strtod(v, NULL);
}
static int64_t now_ns(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (int64_t)t.tv_sec * 1000000000LL + t.tv_nsec;
}
static long read_long(const char *path) {
    FILE *f = fopen(path, "re");
    if (!f) return -1;
    long v = -1;
    if (fscanf(f, "%ld", &v) != 1) v = -1;
    fclose(f);
    return v;
}
static void mask_text(uint64_t mask, char *out, size_t cap) {
    size_t n = 0;
    out[0] = 0;
    for (int i = 0; i < MAX_CPUS && n + 4 < cap; ++i)
        if (mask & (UINT64_C(1) << i)) n += (size_t)snprintf(out + n, cap - n, n ? ",%d" : "%d", i);
}

/* CPU tiers from cpuinfo_max_freq: the highest frequency is "prime" when it is a strict minority
 * (SM8635: one X4 at 3.01 GHz), the lowest is "little", everything between is "mid". */
static void init_once(void) {
    policy = prop_int("debug.prey.affinity", 3);
    /* Only an explicit "1"/"true" turns the session on; unset or anything else leaves ADPF off. */
    const char *option = getenv("PORT_OPTION_ADPF");
    adpf_wanted = option && (!strcmp(option, "1") || !strcasecmp(option, "true")) && prop_int("debug.prey.adpf", 1);
    fprintf(stderr, "PREY_ADPF_OPTION value=%s wanted=%d\n", option ? option : "(unset)", adpf_wanted);
    double ms = prop_double("debug.prey.adpf_ms", 16.7);
    if (ms < 4 || ms > 100) ms = 16.7;
    adpf_target_ns = (int64_t)(ms * 1e6);
    long freq[MAX_CPUS];
    int n = 0;
    long hi = -1, lo = -1;
    for (int i = 0; i < MAX_CPUS; ++i) {
        char path[96];
        snprintf(path, sizeof path, "/sys/devices/system/cpu/cpu%d/cpufreq/cpuinfo_max_freq", i);
        long f = read_long(path);
        if (f <= 0) {
            snprintf(path, sizeof path, "/sys/devices/system/cpu/cpu%d", i);
            if (access(path, F_OK)) break;
        }
        freq[i] = f;
        n = i + 1;
        if (f > 0) {
            if (hi < 0 || f > hi) hi = f;
            if (lo < 0 || f < lo) lo = f;
        }
    }
    int prime_count = 0;
    for (int i = 0; i < n; ++i) {
        if (freq[i] <= 0) continue;
        mask_all |= UINT64_C(1) << i;
        if (freq[i] == hi) { mask_prime |= UINT64_C(1) << i; ++prime_count; }
        else if (freq[i] == lo) mask_little |= UINT64_C(1) << i;
        else mask_mid |= UINT64_C(1) << i;
    }
    /* Two tiers only (or a prime tier that is not a minority): no dedicated core for main. */
    if (!mask_prime || !mask_all || prime_count * 2 >= n || mask_prime == mask_all) policy = 0;
    if (!mask_mid) mask_mid = mask_all & ~mask_prime & ~mask_little;
    mask_default = mask_all & ~mask_prime;
    mask_main = policy == 2 ? mask_prime : (mask_mid | mask_prime);   /* 1 and 3: mid + prime */
    mask_render = mask_mid ? mask_mid : mask_default;
    if (!mask_default || !mask_main || !mask_render) policy = 0;
    char a[64], b[64], c[64], d[64];
    mask_text(mask_little, a, sizeof a);
    mask_text(mask_mid, b, sizeof b);
    mask_text(mask_prime, c, sizeof c);
    mask_text(mask_default, d, sizeof d);
    fprintf(stderr, "PREY_SCHED_TOPOLOGY policy=%d adpf=%d target_ms=%.2f little=%s mid=%s prime=%s default=%s\n",
            policy, adpf_wanted, ms, a, b, c, d);
}
static void init(void) { pthread_once(&sched_once, init_once); }

static int apply_mask(pid_t tid, uint64_t mask) {
    cpu_set_t set;
    CPU_ZERO(&set);
    for (int i = 0; i < MAX_CPUS; ++i) if (mask & (UINT64_C(1) << i)) CPU_SET(i, &set);
    int saved = errno;
    int status = sched_setaffinity(tid, sizeof set, &set);
    errno = saved;
    return status;
}

int prey_sched_policy_active(void) { init(); return policy != 0; }

/* Query the little tier at startup, or place the calling RDVK warm worker there. */
uint64_t prey_sched_warm_little(int pin) {
    init();
    if (pin && mask_little && apply_mask(0, mask_little) != 0)
        fprintf(stderr, "PREY_SCHED warm affinity failed mask=0x%" PRIx64 "\n", mask_little);
    return mask_little;
}

/* native_start of every guest thread (win64_threads.c). */
void prey_sched_thread_start(void) {
    init();
    if (policy) apply_mask(0, mask_default);
}

/* ---------------------------------------------------------------- roles and ADPF */
static _Atomic pid_t main_tid, render_tid;

typedef struct APerformanceHintManager APerformanceHintManager;
typedef struct APerformanceHintSession APerformanceHintSession;
static APerformanceHintManager *(*hint_manager)(void);
static APerformanceHintSession *(*hint_create)(APerformanceHintManager *, const int32_t *, size_t, int64_t);
static int (*hint_report)(APerformanceHintSession *, int64_t);
static int (*hint_power_efficiency)(APerformanceHintSession *, bool);
static APerformanceHintSession *_Atomic hint_session;
static pthread_mutex_t hint_mutex = PTHREAD_MUTEX_INITIALIZER;
static int hint_failed;
static _Atomic uint64_t hint_reports, hint_report_errors;
static _Atomic int64_t hint_last_actual;

static void adpf_try_create(void) {
    if (!adpf_wanted || atomic_load(&hint_session)) return;
    pid_t m = atomic_load(&main_tid), r = atomic_load(&render_tid);
    if (!m || !r) return;
    pthread_mutex_lock(&hint_mutex);
    if (!hint_failed && !atomic_load(&hint_session)) {
        void *lib = dlopen("libandroid.so", RTLD_NOW);
        if (lib) {
            hint_manager = (APerformanceHintManager *(*)(void))dlsym(lib, "APerformanceHint_getManager");
            hint_create = (APerformanceHintSession *(*)(APerformanceHintManager *, const int32_t *, size_t, int64_t))
                dlsym(lib, "APerformanceHint_createSession");
            hint_report = (int (*)(APerformanceHintSession *, int64_t))dlsym(lib, "APerformanceHint_reportActualWorkDuration");
            hint_power_efficiency = (int (*)(APerformanceHintSession *, bool))dlsym(lib, "APerformanceHint_setPreferPowerEfficiency");
        }
        APerformanceHintManager *manager = hint_manager ? hint_manager() : NULL;
        int32_t tids[2] = {m, r};
        APerformanceHintSession *session = manager && hint_create && hint_report ? hint_create(manager, tids, 2, adpf_target_ns) : NULL;
        if (session) {
            if (hint_power_efficiency) hint_power_efficiency(session, false);
            atomic_store(&hint_session, session);
        } else {
            hint_failed = 1;
        }
        fprintf(stderr, "PREY_ADPF session=%d main=%d render=%d target_ms=%.2f manager=%d create=%d power_eff=%d\n",
                session != NULL, (int)m, (int)r, adpf_target_ns / 1e6, manager != NULL, hint_create != NULL,
                hint_power_efficiency != NULL);
    }
    pthread_mutex_unlock(&hint_mutex);
}

/* role 0 = main (SyncMainWithRender handshake, ret 0x180FEF6F3), 1 = render (0x180FE975E/0x180FEF2BE).
 * Called from the Sleep(0) path; cheap after the first call of a thread. */
void prey_sched_role(int role) {
    static _Thread_local int done;
    if (done & (1 << role)) return;
    done |= 1 << role;
    init();
    pid_t tid = (pid_t)syscall(SYS_gettid);
    if (role == 0) atomic_store(&main_tid, tid);
    else atomic_store(&render_tid, tid);
    if (policy) apply_mask(0, role == 0 ? mask_main : mask_render);
    char m[64];
    mask_text(policy ? (role == 0 ? mask_main : mask_render) : 0, m, sizeof m);
    fprintf(stderr, "PREY_SCHED_ROLE role=%s tid=%d mask=%s\n", role == 0 ? "main" : "render", (int)tid, policy ? m : "unchanged");
    adpf_try_create();
}

/* A guest thread got its name (win64_threads.c, MSVC SetThreadName).  Policy 3 puts the
 * JobSystem workers on the mid tier: the CheckOcclusion job the main thread waits for runs there. */
void prey_sched_named(pid_t tid, const char *name) {
    init();
    if (policy != 3 || !name || strncmp(name, "JobSystem_Worker", 16)) return;
    apply_mask(tid, mask_mid);
    static _Atomic int logged;
    if (atomic_fetch_add(&logged, 1) < 12) fprintf(stderr, "PREY_SCHED_WORKER tid=%d name=%s mask=mid\n", (int)tid, name);
}

/* SetThreadAffinityMask of the guest (win64_threads.c): 1 = handled here (not applied). */
int prey_sched_guest_affinity(pid_t tid, uint64_t mask) {
    init();
    if (!policy) return 0;
    static _Atomic int logged;
    if (atomic_fetch_add(&logged, 1) < 8)
        fprintf(stderr, "PREY_SCHED_GUEST_AFFINITY tid=%d mask=0x%" PRIx64 " ignored=1\n", (int)tid, mask);
    return 1;
}

/* ---------------------------------------------------------------- main-thread handshake spin */
static _Atomic int64_t main_wait_ns_pending;
/* The main thread's handshake spin between two of its Sleep(0) calls (< 2 ms apart). */
void prey_sched_main_wait(int64_t spin_ns) {
    if (spin_ns > 0) atomic_fetch_add_explicit(&main_wait_ns_pending, spin_ns, memory_order_relaxed);
}

/* ---------------------------------------------------------------- render thread flush wait
 * The render thread waits for the main thread's m_nFlush (SRenderThread +0x50) with Sleep(0) polls at
 * ret 0x180FE975E (loop 0x180FE9750: while m_nFlush == 0 and !m_bQuit (+0x40)).  It spun ~60 % of a
 * core and, looking busy, kept the prime core from the main thread.  Now it sleeps on the word with
 * futex_wait (2 ms timeout as a safety net) and the main thread's store at 0x180FEF883 calls
 * prey_flush_wake (hand patch in unit 0292), which issues FUTEX_WAKE only while the render thread
 * sleeps (Dekker: sleepers++ + fence before the check here, store + fence before the read there).
 * debug.prey.flushwait=0 keeps the Sleep(0) spin. */
static _Atomic int flush_sleepers;
static _Atomic uint64_t flush_waits, flush_wakes;
void prey_flush_wake(uint64_t address) {
    atomic_thread_fence(memory_order_seq_cst);
    if (atomic_load_explicit(&flush_sleepers, memory_order_relaxed) > 0) {
        syscall(SYS_futex, (int32_t *)(uintptr_t)address, FUTEX_WAKE_PRIVATE, INT32_MAX, NULL, NULL, 0);
        atomic_fetch_add_explicit(&flush_wakes, 1, memory_order_relaxed);
    }
}
int prey_render_flush_wait(uint64_t object) {
    static int on = -1;
    if (on < 0) on = prop_int("debug.prey.flushwait", 1) != 0;
    if (!on || object < 0x10000ull || (object >> 47)) return 0;
    volatile int32_t *flag = (volatile int32_t *)(uintptr_t)(object + 0x50);
    volatile uint8_t *quit = (volatile uint8_t *)(uintptr_t)(object + 0x40);
    if (*flag || *quit) return 1;
    atomic_fetch_add_explicit(&flush_sleepers, 1, memory_order_seq_cst);
    atomic_thread_fence(memory_order_seq_cst);
    if (!*flag && !*quit) {
        struct timespec ts = {0, 2000000};
        syscall(SYS_futex, (int32_t *)flag, FUTEX_WAIT_PRIVATE, 0, &ts, NULL, 0);
        atomic_fetch_add_explicit(&flush_waits, 1, memory_order_relaxed);
    }
    atomic_fetch_sub_explicit(&flush_sleepers, 1, memory_order_seq_cst);
    return 1;
}

/* The other direction: SyncMainWithRender (main, ret 0x180FEF6F3) loops while m_nFlush != 0, i.e. until the
 * render thread has taken the frame (stores of 0 at 0x180FE9891 / 0x180FE9A66, hand patch in unit 0291
 * calls prey_flush_done_wake).  At the 60 FPS cap the main thread spent ~45 % of the prime core in this
 * Sleep(0) spin.  Each poll now sleeps on the word (1 ms timeout: the loop body also pumps window
 * messages).  debug.prey.flushwait=0 keeps the spin for both directions. */
static _Atomic int done_sleepers;
static _Atomic uint64_t done_waits, done_wakes;
void prey_flush_done_wake(uint64_t address) {
    atomic_thread_fence(memory_order_seq_cst);
    if (atomic_load_explicit(&done_sleepers, memory_order_relaxed) > 0) {
        syscall(SYS_futex, (int32_t *)(uintptr_t)address, FUTEX_WAKE_PRIVATE, INT32_MAX, NULL, NULL, 0);
        atomic_fetch_add_explicit(&done_wakes, 1, memory_order_relaxed);
    }
}
static _Atomic uint64_t done_wfe_waits, done_wfe_timeouts;
int prey_main_flush_wait(uint64_t object) {
    /* debug.prey.mainwait: 0 = the guest's Sleep(0) spin (sched_yield), 1 = futex sleep, 2 = WFE on the word.
     * Futex is off: A/B 2026-11-21 (s4/k3 spin vs s5/k4 futex) -- total CPU 382 % -> 337 %, but the
     * fight's p99 25 -> 37 ms and the soak's p99 18.6 -> 20.5 ms: the prime core idles and drops its
     * clock while main sleeps.  WFE keeps the thread running (no clock drop, wake within the cache line
     * write or the 100 us event stream) but clock-gates the core instead of looping through the
     * scheduler. */
    static int mode = -1;
    if (mode < 0) mode = prop_int("debug.prey.flushwait", 1) != 0 ? prop_int("debug.prey.mainwait", 0) : 0;
    if (mode <= 0 || object < 0x10000ull || (object >> 47)) return 0;
    volatile int32_t *flag = (volatile int32_t *)(uintptr_t)(object + 0x50);
    int32_t seen = *flag;
    if (!seen) return 1;
    if (mode == 2) {
        static int wfe_ok = 1;
        int64_t start = now_ns(), now = start;
        for (;;) {
            int32_t v;
            __asm__ volatile("ldaxr %w0, [%1]" : "=r"(v) : "r"(flag) : "memory");
            if (v != seen) { __asm__ volatile("clrex" ::: "memory"); break; }
            if (__atomic_load_n(&wfe_ok, __ATOMIC_RELAXED)) {
                int64_t before = now;
                __asm__ volatile("wfe" ::: "memory");
                now = now_ns();
                if (now - before > 300000) __atomic_store_n(&wfe_ok, 0, __ATOMIC_RELAXED);   /* no event stream */
            } else {
                __asm__ volatile("clrex" ::: "memory");
                sched_yield();
                now = now_ns();
            }
            if (now - start >= 1000000) { atomic_fetch_add_explicit(&done_wfe_timeouts, 1, memory_order_relaxed); break; }
        }
        atomic_fetch_add_explicit(&done_wfe_waits, 1, memory_order_relaxed);
        return 1;
    }
    atomic_fetch_add_explicit(&done_sleepers, 1, memory_order_seq_cst);
    atomic_thread_fence(memory_order_seq_cst);
    if (*flag == seen) {
        struct timespec ts = {0, 1000000};
        syscall(SYS_futex, (int32_t *)flag, FUTEX_WAIT_PRIVATE, seen, &ts, NULL, 0);
        atomic_fetch_add_explicit(&done_waits, 1, memory_order_relaxed);
    }
    atomic_fetch_sub_explicit(&done_sleepers, 1, memory_order_seq_cst);
    return 1;
}

/* ---------------------------------------------------------------- occlusion-wait counters */
static _Atomic uint64_t occl_waits, occl_wait_ns, occl_timeouts, occl_wfe_slow;
void prey_sched_occlusion_wait(int64_t ns, int timed_out, int wfe_slow) {
    atomic_fetch_add_explicit(&occl_waits, 1, memory_order_relaxed);
    atomic_fetch_add_explicit(&occl_wait_ns, (uint64_t)ns, memory_order_relaxed);
    if (timed_out) atomic_fetch_add_explicit(&occl_timeouts, 1, memory_order_relaxed);
    if (wfe_slow) atomic_fetch_add_explicit(&occl_wfe_slow, 1, memory_order_relaxed);
}

/* ---------------------------------------------------------------- PGO profile dump
 * An instrumented build (PERF-PLAN 5.1, -fprofile-instr-generate) has the profile runtime; QA stops
 * the app with force-stop, so atexit never runs: the counters are written every 30 s of play to
 * files/pgo/prey-<pid>.profraw (cumulative, the file is rewritten). */
extern int __llvm_profile_write_file(void) __attribute__((weak));
extern void __llvm_profile_set_filename(const char *) __attribute__((weak));
static void pgo_dump(int64_t ns) {
    static int64_t next_ns;
    static int ready;
    if (!__llvm_profile_write_file || !__llvm_profile_set_filename) return;
    if (!ready) {
        ready = 1;
        const char *base = getenv("PREY_PORT_DIR");
        if (!base) return;
        char dir[640], path[700];
        snprintf(dir, sizeof dir, "%s/pgo", base);
        mkdir(dir, 0770);
        snprintf(path, sizeof path, "%s/prey-%d.profraw", dir, (int)getpid());
        __llvm_profile_set_filename(path);
        next_ns = ns + 30000000000LL;
        fprintf(stderr, "PREY_PGO profile=%s\n", path);
        return;
    }
    if (ns < next_ns) return;
    next_ns = ns + 30000000000LL;
    int64_t t0 = now_ns();
    int status = __llvm_profile_write_file();
    fprintf(stderr, "PREY_PGO write status=%d ms=%.1f\n", status, (now_ns() - t0) / 1e6);
}

/* ---------------------------------------------------------------- per present (render thread) */
void prey_sched_present(int64_t ns) {
    static int64_t last_ns, last_log_ns;
    init();
    pgo_dump(ns);
    int64_t interval = last_ns ? ns - last_ns : 0;
    last_ns = ns;
    int64_t waited = atomic_exchange_explicit(&main_wait_ns_pending, 0, memory_order_relaxed);
    APerformanceHintSession *session = atomic_load_explicit(&hint_session, memory_order_acquire);
    if (session && interval > 1000000 && interval < 250000000) {
        int64_t actual = interval - waited;
        if (actual < 1000000) actual = 1000000;
        int status = hint_report(session, actual);
        atomic_fetch_add_explicit(&hint_reports, 1, memory_order_relaxed);
        if (status) atomic_fetch_add_explicit(&hint_report_errors, 1, memory_order_relaxed);
        atomic_store_explicit(&hint_last_actual, actual, memory_order_relaxed);
    }
    if (!last_log_ns) last_log_ns = ns;
    if (ns - last_log_ns >= 10000000000LL) {
        double secs = (ns - last_log_ns) / 1e9;
        last_log_ns = ns;
        uint64_t n = atomic_exchange(&occl_waits, 0), t = atomic_exchange(&occl_wait_ns, 0);
        uint64_t to = atomic_exchange(&occl_timeouts, 0), slow = atomic_exchange(&occl_wfe_slow, 0);
        uint64_t sem[8];
        win64_kernel_sem_stats(sem);
        fprintf(stderr, "PREY_SCHED secs=%.1f policy=%d main=%d render=%d adpf=%d reports=%" PRIu64 " errors=%" PRIu64
                " last_actual_ms=%.2f occl_waits=%" PRIu64 " occl_avg_us=%.1f occl_ms_per_s=%.2f occl_timeouts=%" PRIu64
                " wfe_slow=%" PRIu64 " sem_rel_s=%.0f sem_wake_s=%.0f sem_multi_s=%.0f sem_wait_s=%.0f sem_now_s=%.0f"
                " sem_spin_s=%.0f sem_sleep_s=%.0f sem_sleeping=%" PRIu64 " sem_objects=%" PRIu64 " flush_waits_s=%.0f flush_wakes_s=%.0f done_waits_s=%.0f done_wakes_s=%.0f"
                " done_wfe_s=%.0f done_wfe_timeouts_s=%.1f\n",
                secs, policy, (int)atomic_load(&main_tid), (int)atomic_load(&render_tid), session != NULL,
                atomic_load(&hint_reports), atomic_load(&hint_report_errors), atomic_load(&hint_last_actual) / 1e6,
                n, n ? t / 1e3 / (double)n : 0.0, t / 1e6 / secs, to, slow,
                sem[0] / secs, sem[1] / secs, sem[2] / secs, sem[3] / secs, sem[4] / secs, sem[5] / secs, sem[6] / secs,
                sem[7], win64_kernel_sem_objects(), atomic_exchange(&flush_waits, 0) / secs, atomic_exchange(&flush_wakes, 0) / secs,
                atomic_exchange(&done_waits, 0) / secs, atomic_exchange(&done_wakes, 0) / secs,
                atomic_exchange(&done_wfe_waits, 0) / secs, atomic_exchange(&done_wfe_timeouts, 0) / secs);
    }
}

/* ---------------------------------------------------------------- upscaler (PERF-PLAN 4.3)
 * rdvk's present (present.cpp upscaler_mode) looks this up with dlsym(RTLD_DEFAULT): 0 = the compositor
 * scales the render-scale buffer bilinearly, 1 = the swap chain has the window size and an AMD FSR 1
 * EASU pass draws the frame into it (sharper edges at 50-75 %).  Measured 2026-11-21 (Lobby, 50 %,
 * debug.prey.gputime): FP32 EASU 1.3-1.5 ms GPU per frame at 2780x1264, the FP16 shader (default where
 * the device has shaderFloat16, debug.prey.fsr_half=0 for FP32) 0.8-1.0 ms; a 5 min soak with FP32 EASU
 * fell from 58.8 to 54.2 FPS as the SoC heated (96 C) while the bilinear soaks stayed at 58.8.  So
 * bilinear is the default.
 * Launcher option "upscaler" (PORT_OPTION_UPSCALER bilinear | fsr1, default bilinear); debug.prey.upscaler=0/1
 * overrides.  libprey_app.so is linked with -z global, so the symbol is in the global scope. */
__attribute__((visibility("default"))) int frostpunk_dxvk_upscaler(void) {
    static int mode = -1;
    if (mode < 0) {
        int forced = prop_int("debug.prey.upscaler", -1);
        const char *option = getenv("PORT_OPTION_UPSCALER");
        mode = forced >= 0 ? (forced != 0) : (option && !strcmp(option, "fsr1"));
        fprintf(stderr, "PREY_UPSCALER mode=%s\n", mode ? "fsr1" : "bilinear");
    }
    return mode;
}
