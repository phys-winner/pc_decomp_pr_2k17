#include "zip_files.h"
#include "prey_port_settings.h"
/* Android bootstrap for the PreyDll lift. Original PE bytes stay RW/NX.
 * DllMain at the PE entry runs before export EntryMain. */
#define _GNU_SOURCE
#include "prey_boot.h"
#include "prey_platform.h"
#include "prey_ws2.h"
#include "prey_edition.h"
#define HLE_BASE 0xE5E30000ull
#define HLE_STRIDE 8
uint32_t prey_import_count;
#define HLE_COUNT prey_import_count
#define HLE_SENTINEL(i) (HLE_BASE + (uint64_t)(i) * HLE_STRIDE)
#define recomp_dispatch_count (prey_edition()->dispatch_count)
#define recomp_dispatch_table (prey_edition()->dispatch_table)
#define recomp_imports (prey_edition()->imports)
#define recomp_hosted (prey_edition()->hosted)
#define RECOMP_HOSTED_COUNT (prey_edition()->hosted_count)
#include "win64.h"
#include "win64_environment.h"
#include "win64_kernel.h"
#include "win64_math.h"
#include "win64_openal.h"
#include "win64_path.h"
#include "win64_rtti.h"
#include "win64_shader.h"
#include "win64_shell.h"
#include "win64_stdio.h"
#include "win64_wide_stdio.h"
#include "win64_string.h"
#include "win64_system.h"
#include "win64_threads.h"
#include "win64_time.h"
#include "win64_utility.h"
#include "win64_com.h"
#include "win64_display.h"
#include "win64_window.h"
#include "dependencies.h"
#include "../vulkan/rdvk_runtime.h"
#include "../vulkan/rdvk_memory.h"
#include "../steam/bridge.h"

#include <android/native_window.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <sys/syscall.h>
#include <math.h>
#include <stdarg.h>
#include <inttypes.h>
#include <signal.h>
#include <stdio.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/system_properties.h>
#include <time.h>
#include <ucontext.h>
#include <unistd.h>
#include <vulkan/vulkan.h>
/* launcher/native and launcher/native/replacements (tools/build_android.py adds both): the loader
 * and the PanVK identity checks of the launcher's driver probe. */
#include "vulkan_driver.h"
#include "panvk_identity.h"
#if defined(__ANDROID__)
#include <pthread.h>
#endif

#define ORIGINAL_BASE UINT64_C(0x180000000)
#define DLL_ENTRY_RVA (prey_edition()->dll_entry_rva)
#define ENTRY_MAIN (prey_edition()->entry_main)
uint32_t prey_image_bytes;
#define IMAGE_BYTES prey_image_bytes
#define MAX_IMAGE (64u * 1024u * 1024u)
#define STACK_BYTES (8u * 1024u * 1024u)
#define TEB_BYTES 0x2000u

int64_t g_image_delta;
extern uint64_t es3_eh_image_base;
extern void es3_eh_thread_reset(void);

static _Thread_local struct { unsigned char teb[TEB_BYTES], known[TEB_BYTES]; } teb_state __attribute__((aligned(16)));
#define guest_teb (teb_state.teb)
#define teb_known (teb_state.known)
static _Thread_local uint64_t stack_lo, stack_hi;
static _Thread_local uint64_t static_tls_vector[64];
static unsigned char guest_peb[0x1000], process_parameters[0x400];
static uint64_t dispatch_budget;
static int trace_calls;
/* The MISSING_RECENT ring: every thread wrote one shared cache line on every guest call (c1-150
 * profile: dispatch was 18.7% of the render thread).  PREY_RECENT=1 / debug.prey.recent=1 keep it. */
static int recent_on;
/* Per import slot: its direct handler once known (win64_import_fast), and call counts for
 * debug.prey.importstats=1 (PREY_IMPORT_STATS every 4M import calls). */
int (*win64_import_fast(const char *dll, const char *name))(CPU *);
static int (*hle_fast[4096])(CPU *);
static uint64_t hle_calls[4096];
static int import_stats_on;

/* prey_platform.c; 0 until the first presented frame. */
extern int64_t prey_last_present_ns;
/* app.c: the reason for the launcher, which opens in the game's place.  Ends the process. */
void prey_android_start_failed(const char *reason) __attribute__((weak));
int prey_android_closing(void) __attribute__((weak));
extern void frostpunk_android_exiting(uint32_t code) __attribute__((weak));

/* The process is about to end by itself.  Before the first frame the player has seen only a black screen that
 * closes, so the launcher opens and says why.  One thread reports; another that stops meanwhile gives it time
 * instead of ending the process under it.  Not for signal handlers.  Also called by rdvk's stop(), through dlsym. */
__attribute__((visibility("default"))) void prey_start_stopped(const char *reason) {
    static int reported;
    if (!prey_android_start_failed || __atomic_load_n(&prey_last_present_ns, __ATOMIC_RELAXED)) return;
    if (__atomic_exchange_n(&reported, 1, __ATOMIC_ACQ_REL)) { sleep(3); return; }
    if (prey_android_closing && prey_android_closing()) {
        /* The player closed the game while it started: whatever stopped then is a normal end. */
        fprintf(stderr, "PREY_START_CLOSED %s\n", reason);
        fflush(stderr);
        if (frostpunk_android_exiting) frostpunk_android_exiting(0);
        _Exit(0);
    }
    char text[256];
    snprintf(text, sizeof text, "%s", reason);
    for (char *at = text; *at; ++at) if (*at < ' ' || *at > '~') *at = '?';
    prey_android_start_failed(text);
}

static _Noreturn void fail(int code, const char *format, ...) {
    va_list ap;
    fputs("STOP ", stderr);
    va_start(ap, format);
    vfprintf(stderr, format, ap);
    va_end(ap);
    fputc('\n', stderr);
    fflush(stderr);
    char reason[256];
    va_start(ap, format);
    vsnprintf(reason, sizeof reason, format, ap);
    va_end(ap);
    prey_start_stopped(reason);
    _Exit(code);
}
#define stop(...) fail(73, __VA_ARGS__)

_Thread_local CPU *prey_cpu;
static uintptr_t prey_native_base;

/* Fixed little-endian uint64_t record in prey-fault.raw (216 bytes).
 * PREYFLT1, signal, si_code, address, native PC/LR/SP, native library base,
 * Linux TID, CPU-present, guest RIP, then RAX/RCX/RDX/RBX/RSP/RBP/RSI/RDI,
 * R8..R15. Open once before installing handlers; offline tools symbolize PCs.
 * No stdio locks, guest stack probing, formatting or loader calls on a fault. */
static int prey_fault_fd = -1;
static void prey_fault_handler(int sig, siginfo_t *info, void *unused) {
    CPU *c = prey_cpu;
    uint64_t record[27] = {UINT64_C(0x31544c4659455250), (uint64_t)sig};
    record[2] = info ? (uint64_t)(int64_t)info->si_code : 0;
    record[3] = info ? (uintptr_t)info->si_addr : 0;
#ifdef __aarch64__
    if (unused) {
        const ucontext_t *ctx = unused;
        record[4] = ctx->uc_mcontext.pc;
        record[5] = ctx->uc_mcontext.regs[30];
        record[6] = ctx->uc_mcontext.sp;
    }
#else
    (void)unused;
#endif
    record[7] = prey_native_base;
    record[8] = (uint64_t)syscall(SYS_gettid);
    record[9] = c != NULL;
    if (c) {
        record[10] = c->rip;
        record[11] = c->rax; record[12] = c->rcx; record[13] = c->rdx; record[14] = c->rbx;
        record[15] = c->rsp; record[16] = c->rbp; record[17] = c->rsi; record[18] = c->rdi;
        record[19] = c->r8; record[20] = c->r9; record[21] = c->r10; record[22] = c->r11;
        record[23] = c->r12; record[24] = c->r13; record[25] = c->r14; record[26] = c->r15;
    }
    if (prey_fault_fd >= 0) (void)write(prey_fault_fd, record, sizeof record);
    _Exit(71);
}

void prey_audio_restore_missing(void) {
    static _Atomic unsigned misses;
    if (atomic_fetch_add_explicit(&misses,1,memory_order_relaxed)<8)
        fputs("PREY_AUDIO_RESTORE missing object; skipped attach\n",stderr);
}

static void prey_fault_install(void) {
    char path[1024];
    const char *dir = getenv("PREY_PORT_DIR");
    if (!dir || !*dir) dir = "/data/data/com.prey.staticrecomp/files";
    snprintf(path, sizeof path, "%s/prey-fault.raw", dir);
    prey_fault_fd = open(path, O_WRONLY | O_APPEND | O_CREAT | O_CLOEXEC | O_NONBLOCK, 0660);
    if (prey_fault_fd < 0) fprintf(stderr,"PREY_FAULT raw_open_failed=%d\n",errno);
    Dl_info native={0};
    if (dladdr((void *)prey_fault_handler,&native)) prey_native_base=(uintptr_t)native.dli_fbase;
    struct sigaction action;
    memset(&action, 0, sizeof(action));
    action.sa_sigaction = prey_fault_handler;
    action.sa_flags = SA_SIGINFO | SA_RESETHAND;
    sigaction(SIGSEGV, &action, NULL);
    sigaction(SIGBUS, &action, NULL);
}

/* Spinlock of the lifted `lock` helpers for a misaligned guest address (cpu64.h). */
int guest_lock_unaligned;

void guest_unsupported(uint64_t va, const char *text) {
    /* SFENCE completes the movntps streaming copies. A seq_cst fence is stronger
     * than the store fence and keeps those stores visible to the caller. */
    int dst, src;
    if (text && !strcmp(text, "sfence")) {
        atomic_thread_fence(memory_order_seq_cst);
        static int logged;
        if (logged < 4) {
            ++logged;
            fprintf(stderr, "PREY_FENCE op=sfence va=0x%" PRIx64 "\n", va);
        }
        return;
    }
    /* SSE2 sqrtpd. The lifter left every register form as RECOMP_TODO. Both
     * double lanes are replaced; MXCSR is left alone, matching lifted sqrtss. */
    if (text && sscanf(text, "sse sqrtpd xmm%d, xmm%d", &dst, &src) == 2 &&
        (unsigned)dst < 16u && (unsigned)src < 16u) {
        static int logged;
        if (!prey_cpu) fail(72, "sqrtpd without cpu va=0x%" PRIx64, va);
        prey_cpu->xmm[dst].f64[0] = sqrt(prey_cpu->xmm[src].f64[0]);
        prey_cpu->xmm[dst].f64[1] = sqrt(prey_cpu->xmm[src].f64[1]);
        if (logged < 4) {
            ++logged;
            fprintf(stderr, "PREY_SQRTPD dst=%d src=%d va=0x%" PRIx64 "\n", dst, src, va);
        }
        return;
    }
    /* SSE3 haddps. The lifter left the register form as RECOMP_TODO.
     * Lanes are added before either register is written, so xmmN, xmmN is safe.
     * MXCSR is left alone, matching the lifted mulps beside these sites. */
    if (text && sscanf(text, "haddps xmm%d, xmm%d", &dst, &src) == 2 &&
        (unsigned)dst < 16u && (unsigned)src < 16u) {
        static int logged;
        float d0, d1, d2, d3, s0, s1, s2, s3;
        if (!prey_cpu) fail(72, "haddps without cpu va=0x%" PRIx64, va);
        d0 = prey_cpu->xmm[dst].f32[0];
        d1 = prey_cpu->xmm[dst].f32[1];
        d2 = prey_cpu->xmm[dst].f32[2];
        d3 = prey_cpu->xmm[dst].f32[3];
        s0 = prey_cpu->xmm[src].f32[0];
        s1 = prey_cpu->xmm[src].f32[1];
        s2 = prey_cpu->xmm[src].f32[2];
        s3 = prey_cpu->xmm[src].f32[3];
        prey_cpu->xmm[dst].f32[0] = d0 + d1;
        prey_cpu->xmm[dst].f32[1] = d2 + d3;
        prey_cpu->xmm[dst].f32[2] = s0 + s1;
        prey_cpu->xmm[dst].f32[3] = s2 + s3;
        if (logged < 4) {
            ++logged;
            fprintf(stderr, "PREY_HADDPS dst=%d src=%d va=0x%" PRIx64 "\n", dst, src, va);
        }
        return;
    }
    fail(72, "unsupported instruction va=0x%" PRIx64 " detail=%s", va, text ? text : "");
}

/* RECOMP_TODO of tools/localflags.py --restrict units: the caller's CPU is an argument, so the
 * compiler of a `CPU *restrict c` body knows the registers may change here. */
void guest_unsupported_cpu(CPU *c, uint64_t va, const char *text) {
    CPU *saved = prey_cpu;
    prey_cpu = c;
    guest_unsupported(va, text);
    prey_cpu = saved;
}

static void prey_fence_self_test(void) {
    guest_unsupported(UINT64_C(0x1810827b2), "sfence");
    fprintf(stderr, "PREY_FENCE_SELF_TEST sfence=1 passed\n");
}

static void prey_sqrtpd_self_test(void) {
    CPU c;
    CPU *saved = prey_cpu;
    memset(&c, 0, sizeof c);
    c.xmm[2].f64[0] = 16.0;
    c.xmm[2].f64[1] = 25.0;
    c.xmm[1].f64[0] = 4.0;
    c.xmm[1].f64[1] = 9.0;
    prey_cpu = &c;
    guest_unsupported(UINT64_C(0x18183456B), "sse sqrtpd xmm0, xmm2");
    if (c.xmm[0].f64[0] != 4.0 || c.xmm[0].f64[1] != 5.0 || c.xmm[2].f64[0] != 16.0 || c.xmm[2].f64[1] != 25.0) {
        prey_cpu = saved;
        fail(73, "sqrtpd lanes low=%g high=%g", c.xmm[0].f64[0], c.xmm[0].f64[1]);
    }
    guest_unsupported(UINT64_C(0x18183456B), "sse sqrtpd xmm0, xmm1");
    if (c.xmm[0].f64[0] != 2.0 || c.xmm[0].f64[1] != 3.0 || c.xmm[1].f64[0] != 4.0) {
        prey_cpu = saved;
        fail(73, "sqrtpd second low=%g high=%g", c.xmm[0].f64[0], c.xmm[0].f64[1]);
    }
    c.xmm[1].f64[0] = -1.0;
    c.xmm[1].f64[1] = 0.0;
    guest_unsupported(UINT64_C(0x18183456B), "sse sqrtpd xmm0, xmm1");
    if (!isnan(c.xmm[0].f64[0]) || c.xmm[0].f64[1] != 0.0) {
        prey_cpu = saved;
        fail(73, "sqrtpd negative low=%g high=%g", c.xmm[0].f64[0], c.xmm[0].f64[1]);
    }
    prey_cpu = saved;
    fputs("PREY_SQRTPD_SELF_TEST lanes=1 nan=1 passed\n", stderr);
}

static void prey_haddps_self_test(void) {
    CPU c;
    CPU *saved = prey_cpu;
    memset(&c, 0, sizeof c);
    c.xmm[1].f32[0] = 1.0f;
    c.xmm[1].f32[1] = 2.0f;
    c.xmm[1].f32[2] = 3.0f;
    c.xmm[1].f32[3] = 4.0f;
    prey_cpu = &c;
    guest_unsupported(UINT64_C(0x180818BBD), "haddps xmm1, xmm1");
    if (c.xmm[1].f32[0] != 3.0f || c.xmm[1].f32[1] != 7.0f ||
        c.xmm[1].f32[2] != 3.0f || c.xmm[1].f32[3] != 7.0f) {
        prey_cpu = saved;
        fail(73, "haddps same %g %g %g %g",
             c.xmm[1].f32[0], c.xmm[1].f32[1], c.xmm[1].f32[2], c.xmm[1].f32[3]);
    }
    c.xmm[0].f32[0] = 1.0f;
    c.xmm[0].f32[1] = 2.0f;
    c.xmm[0].f32[2] = 3.0f;
    c.xmm[0].f32[3] = 4.0f;
    c.xmm[2].f32[0] = 10.0f;
    c.xmm[2].f32[1] = 20.0f;
    c.xmm[2].f32[2] = 30.0f;
    c.xmm[2].f32[3] = 40.0f;
    guest_unsupported(UINT64_C(0x180818BBD), "haddps xmm0, xmm2");
    if (c.xmm[0].f32[0] != 3.0f || c.xmm[0].f32[1] != 7.0f ||
        c.xmm[0].f32[2] != 30.0f || c.xmm[0].f32[3] != 70.0f ||
        c.xmm[2].f32[0] != 10.0f || c.xmm[2].f32[3] != 40.0f) {
        prey_cpu = saved;
        fail(73, "haddps cross %g %g %g %g",
             c.xmm[0].f32[0], c.xmm[0].f32[1], c.xmm[0].f32[2], c.xmm[0].f32[3]);
    }
    prey_cpu = saved;
    fputs("PREY_HADDPS_SELF_TEST same=1 cross=1 passed\n", stderr);
}

static void prey_atan2_self_test(void) {
    CPU c;
    memset(&c, 0, sizeof c);
    c.mxcsr = 0x1f80;
    c.xmm[0].f64[0] = 0.0;
    c.xmm[1].f64[0] = 1.0;
    c.xmm[0].u64[1] = 0x1234;
    if (!win64_math_call(&c, "atan2") || c.xmm[0].f64[0] != 0.0 || c.xmm[0].u64[1] != 0x1234)
        fail(73, "atan2 zero low=%g high=0x%" PRIx64, c.xmm[0].f64[0], c.xmm[0].u64[1]);
    memset(&c, 0, sizeof c);
    c.mxcsr = 0x1f80;
    c.xmm[0].f64[0] = 3.0;
    c.xmm[1].f64[0] = 4.0;
    if (!win64_math_call(&c, "hypot") || c.xmm[0].f64[0] != 5.0)
        fail(73, "hypot 3-4-5 low=%g", c.xmm[0].f64[0]);
    memset(&c, 0, sizeof c);
    c.mxcsr = 0x1f80;
    c.xmm[0].f64[0] = 5.5;
    c.xmm[1].f64[0] = 2.0;
    if (!win64_math_call(&c, "fmod") || c.xmm[0].f64[0] != 1.5)
        fail(73, "fmod low=%g", c.xmm[0].f64[0]);
    memset(&c, 0, sizeof c);
    c.mxcsr = 0x1f80;
    if (!win64_math_call(&c, "exp") || c.xmm[0].f64[0] != 1.0)
        fail(73, "exp0 low=%g", c.xmm[0].f64[0]);
    fputs("PREY_ATAN2_SELF_TEST zero=1 hypot=1 fmod=1 exp0=1 passed\n", stderr);
}

void guest_cpuid(CPU *c) {
    uint32_t leaf = (uint32_t)c->rax;
    c->rax = c->rbx = c->rcx = c->rdx = 0;
    if (leaf == 0) { c->rax = 1; c->rbx = 0x756e6547; c->rdx = 0x49656e69; c->rcx = 0x6c65746e; }
    else if (leaf == 1) { c->rax = 0x206a7; c->rdx = (1u << 15) | (1u << 25) | (1u << 26); }
    else if (leaf == 0x80000000u) c->rax = 0x80000001u;
    else if (leaf == 0x80000001u) c->rdx = (1u << 20) | (1u << 29);
}

static int fits(uint64_t offset, uint64_t bytes, uint64_t limit) {
    return offset <= limit && bytes <= limit - offset;
}
static int teb_accessible(uint64_t off, unsigned bytes) {
    return (bytes == 4 || bytes == 8) && fits(off, bytes, TEB_BYTES);
}

uint64_t guest_teb_read(uint64_t off, unsigned bytes) {
    uint64_t value = 0;
    if (__builtin_expect(bytes == 8 && off <= TEB_BYTES - 8, 1)) {
        const unsigned char *t = (const unsigned char *)&teb_state;
        uint64_t known;
        memcpy(&known, t + TEB_BYTES + off, 8);
        if (__builtin_expect(known == UINT64_C(0x0101010101010101), 1)) { memcpy(&value, t + off, 8); return value; }
    } else if (bytes == 4 && off <= TEB_BYTES - 4) {
        const unsigned char *t = (const unsigned char *)&teb_state;
        uint32_t known;
        memcpy(&known, t + TEB_BYTES + off, 4);
        if (known == UINT32_C(0x01010101)) { memcpy(&value, t + off, 4); return value; }
    }
    if (!teb_accessible(off, bytes)) stop("TEB read bounds offset=0x%" PRIx64 " size=%u", off, bytes);
    for (unsigned i = 0; i < bytes; ++i)
        if (!teb_known[off + i]) stop("TEB read unimplemented offset=0x%" PRIx64 " size=%u", off, bytes);
    memcpy(&value, guest_teb + off, bytes);
    return value;
}

void guest_teb_write(uint64_t off, uint64_t value, unsigned bytes) {
    if (!teb_accessible(off, bytes)) stop("TEB write bounds offset=0x%" PRIx64 " size=%u", off, bytes);
    memcpy(guest_teb + off, &value, bytes);
    memset(teb_known + off, 1, bytes);
}

int es3_cs_depth_get(void) { return 0; }
void es3_cs_depth_set(int depth) { if (depth < 0) stop("invalid EH dispatch depth=%d", depth); }

static uint64_t return_pc(const CPU *c) {
    return c->rsp >= stack_lo && fits(c->rsp, 8, stack_hi) ? rd64(c->rsp) : 0;
}
void prey_restore_registry_miss(void) {
    static _Atomic unsigned misses;
    if (atomic_fetch_add_explicit(&misses, 1, memory_order_relaxed) < 8)
        fputs("PREY_RESTORE_REGISTRY missing in both maps; no record to erase\n", stderr);
}

void prey_log_heap_fault(const void *caller, uint64_t address) {
    Dl_info image = {0};
    uintptr_t offset = dladdr(caller, &image) ? (uintptr_t)caller - (uintptr_t)image.dli_fbase : 0;
    const CPU *c = prey_cpu;
    fprintf(stderr, "PREY_HEAP_FAULT address=0x%" PRIx64 " caller_offset=0x%" PRIxPTR
                    " symbol=%s rip=0x%" PRIx64 " return=0x%" PRIx64 " tid=%d\n",
            address, offset, image.dli_sname ? image.dli_sname : "-",
            c ? c->rip : 0, c ? return_pc(c) : 0, gettid());
}

static uint64_t recent_targets[8];
static unsigned recent_count;
static void note_target(uint64_t target) {
    if (__builtin_expect(recent_on, 0)) recent_targets[recent_count++ & 7] = target;
}
static void log_missing(const CPU *c, uint64_t target) {
    unsigned n = recent_count < 8 ? recent_count : 8;
    fprintf(stderr, "MISSING rip=0x%" PRIx64 " rax=0x%" PRIx64 " rcx=0x%" PRIx64 " rdx=0x%" PRIx64 " r8=0x%" PRIx64 " rsp=0x%" PRIx64 "\n",
            c->rip, c->rax, c->rcx, c->rdx, c->r8, c->rsp);
    for (unsigned i = 0; i < n; ++i) {
        unsigned slot = (recent_count - n + i) & 7;
        fprintf(stderr, "MISSING_RECENT[%u]=0x%" PRIx64 "\n", i, recent_targets[slot]);
    }
    if (c->rsp >= stack_lo && fits(c->rsp, 32, stack_hi)) {
        fprintf(stderr, "MISSING_STACK");
        for (unsigned i = 0; i < 4; ++i) fprintf(stderr, " 0x%" PRIx64, rd64(c->rsp + (uint64_t)i * 8));
        fputc('\n', stderr);
    }
    if (!target && c->rax > 0x10000ull) {
        fprintf(stderr, "MISSING_VT");
        for (unsigned i = 0; i < 8; ++i) fprintf(stderr, " +%x=0x%" PRIx64, i * 8, rd64(c->rax + (uint64_t)i * 8));
        fprintf(stderr, " slot_b8=0x%" PRIx64 "\n", rd64(c->rax + 0xb8));
    }
}

#define MAIN_BUCKET_SHIFT 12u
#define MAIN_BUCKET_COUNT ((MAX_IMAGE + ((1u << MAIN_BUCKET_SHIFT) - 1u)) >> MAIN_BUCKET_SHIFT)
static uint32_t main_bucket_index[MAIN_BUCKET_COUNT + 1];
static int main_bucket_ready;
#define LOOKUP_CACHE_SLOTS 32768u
static _Atomic uint64_t lookup_cache[LOOKUP_CACHE_SLOTS];
intptr_t prey_lookup_anchor; /* Edition-local code anchor; cache words remain 8 bytes. */
static intptr_t lookup_anchor(void) { return prey_lookup_anchor; }
#define prey_switch_block (prey_edition()->switch_block)
#define prey_switch_tail_self_test (prey_edition()->switch_self_test)
PreyGuestFn (*prey_native_lookup)(uint64_t); /* Bound once to the edition kernel lookup. */
void prey_lua_protected(CPU *c);
void prey_flat_open(CPU *c);
void prey_flat_read(CPU *c);
void prey_flat_destroy(CPU *c);
void prey_movie_get_ascii(CPU *c);
void prey_options_dropdown(CPU *c);
void prey_fscommand(CPU *c);   /* prey_input_bridge.c */
int prey_bink_available(const char *game_path);   /* prey_bink.c */
uint64_t prey_bink_export(const char *name);
void prey_bink_init(CPU *c);
int prey_bink_import(CPU *c, uint64_t target);
void (*prey_bink_lookup(uint64_t target))(CPU *);
void prey_force_feedback_event(CPU *c);   /* prey_input_bridge.c */
#define prey_extra_block (prey_edition()->extra_block)
/* generated/host/prey_extra_lifted.c (tools/lift_extras.py) */

static void (*image_lookup(uint64_t target))(CPU *) {
    uint32_t lo = 0, hi;
    unsigned cache_slot = 0;
    uint64_t cache_tag = 0;
    void (*function)(CPU *) = NULL;
    if (main_bucket_ready && target >= ORIGINAL_BASE && target - ORIGINAL_BASE < IMAGE_BYTES) {
        cache_tag = (target - ORIGINAL_BASE + 1) << 32;
        cache_slot = (unsigned)((target >> 2) ^ (target >> 14)) & (LOOKUP_CACHE_SLOTS - 1u);
        {
            uint64_t entry = atomic_load_explicit(&lookup_cache[cache_slot], memory_order_relaxed);
            if ((entry & ~UINT64_C(0xffffffff)) == cache_tag)
                return (void (*)(CPU *))(uintptr_t)(lookup_anchor() + (intptr_t)(int32_t)(uint32_t)entry);
        }
        {
            size_t bucket = (size_t)((target - ORIGINAL_BASE) >> MAIN_BUCKET_SHIFT);
            lo = main_bucket_index[bucket];
            hi = main_bucket_index[bucket + 1];
        }
    } else hi = recomp_dispatch_count;

    if (target == prey_edition()->ui.display) { extern void prey_ui_display(CPU *); function = prey_ui_display; }
    else if (target == prey_edition()->ui.command_playback) { extern void prey_ui_command_playback(CPU *); function = prey_ui_command_playback; }
    else if (target == prey_edition()->ui.playback) { extern void prey_ui_playback(CPU *); function = prey_ui_playback; }
    else if (target == prey_edition()->glyph.address[0]) { extern void prey_ui_glyph_select(CPU *); function = prey_ui_glyph_select; }
    else if (target == prey_edition()->glyph.address[1]) { extern void prey_ui_glyph_batch(CPU *); function = prey_ui_glyph_batch; }
    else if (target == prey_edition()->glyph.address[2]) { extern void prey_ui_glyph_validate(CPU *); function = prey_ui_glyph_validate; }
    else if (target == prey_edition()->addresses.lua_protected_call) function = prey_lua_protected;
    else if (target == prey_edition()->addresses.fscommand) function = prey_fscommand;
    else if (target == prey_edition()->addresses.force_feedback) function = prey_force_feedback_event;
    else if (target == prey_edition()->addresses.movie_open && prey_edition()->addresses.movie_file_vtable) function = prey_flat_open;
    else if (target == prey_edition()->addresses.movie_get_ascii && prey_edition()->originals.movie_argument) function = prey_movie_get_ascii;
    else if (target == prey_edition()->addresses.options_dropdown && prey_edition()->originals.options_dropdown) function = prey_options_dropdown;
    else if (!prey_edition_is_base() && target == prey_edition()->addresses.sized_free_thunk) {
        extern void prey_sized_free(CPU *); function = prey_sized_free;
    }
    else if (!prey_edition_is_base() && target == prey_edition()->addresses.occlusion_first) {
        extern void prey_occlusion_first(CPU *); function = prey_occlusion_first;
    }
    else if (!prey_edition_is_base() && target == prey_edition()->addresses.occlusion_second) {
        extern void prey_occlusion_second(CPU *); function = prey_occlusion_second;
    }
    else if (!prey_edition_is_base()) function = NULL;
    else if (target == prey_edition()->addresses.movie_read) function = prey_flat_read;
    else if (target == prey_edition()->addresses.movie_destroy) function = prey_flat_destroy;
    else function = prey_switch_block(target);
    if (!function) function = prey_native_lookup(target);
    if (!function) {
        while (lo < hi) {
            uint32_t mid = lo + (hi - lo) / 2;
            if (recomp_dispatch_table[mid].va < target) lo = mid + 1;
            else hi = mid;
        }
        if (lo < recomp_dispatch_count && recomp_dispatch_table[lo].va == target) function = recomp_dispatch_table[lo].fn;
    }
    if (!function) function = prey_extra_block(target);
    if (function && cache_tag) {
        intptr_t delta = (intptr_t)(uintptr_t)function - lookup_anchor();
        if (delta >= INT32_MIN && delta <= INT32_MAX)
            atomic_store_explicit(&lookup_cache[cache_slot], cache_tag | (uint32_t)(int32_t)delta, memory_order_relaxed);
    }
    return function;
}

/* Indirect guest calls (tools/direct_calls.py: `{ static uint64_t _site; dispatch_site(c, _ct, &_site); }`).
 * One word per call site: (image offset of the target + 1) << 32 | (lifted function - site).
 * The static site lives inside the edition library, so ASLR distance from common is irrelevant. A
 * hit calls the lifted body as dispatch() would for a plain target; a miss runs dispatch() and then
 * remembers the target if the host does not handle it (recomp_hosted.h is the list the direct-call
 * rewrite uses too) and no hosted block replaces it.  The word is written whole, so a reader on
 * another thread sees an old or a new pair, never half of each. */
/* Open-addressing set of recomp_hosted (filled before any guest code runs): the binary search it
 * replaces was ~25 % of dispatch_site's own time in the Lobby fight (every miss of a polymorphic
 * site and every call of a hosted target ran it). */
/* A freshly scanned base host now includes the hot-kernel lifted fragments.
 * Leave room for those addresses; older production descriptors remain valid. */
#define HOSTED_SLOTS 16384u
static uint64_t hosted_set[HOSTED_SLOTS];
static unsigned hosted_slot(uint64_t va) { return (unsigned)((va * UINT64_C(0x9E3779B97F4A7C15)) >> 50) & (HOSTED_SLOTS - 1u); }
static void hosted_set_init(void) {
    if (RECOMP_HOSTED_COUNT * 2 >= HOSTED_SLOTS) stop("hosted_set too small");
    for (size_t i = 0; i < RECOMP_HOSTED_COUNT; ++i) {
        unsigned s = hosted_slot(recomp_hosted[i]);
        while (hosted_set[s] && hosted_set[s] != recomp_hosted[i]) s = (s + 1) & (HOSTED_SLOTS - 1u);
        hosted_set[s] = recomp_hosted[i];
    }
}
static int hosted_target(uint64_t va) {
    if (!va) return 0;
    for (unsigned s = hosted_slot(va);; s = (s + 1) & (HOSTED_SLOTS - 1u)) {
        uint64_t v = hosted_set[s];
        if (v == va) return 1;
        if (!v) return 0;
    }
}
/* Only the retail shell's two call sites are virtualized. Steam ownership and
 * DLC installation remain unchanged; the menu action cannot restart into Whiplash. */
static inline int prey_mooncrash_menu_call(CPU *c) {
    if (c->rdx == UINT64_C(0x5423956B5A25B645) && return_pc(c) == UINT64_C(0x18138C31E)) {
        c->rax = 1;             /* Use the Play Mooncrash entry rather than Buy. */
    } else if (c->rdx == GVA(0x181E2C440) && return_pc(c) == UINT64_C(0x18138AF7C)) {
        extern void prey_android_mooncrash_unavailable(void);
        prey_android_mooncrash_unavailable();
        fprintf(stderr, "PREY_MOONCRASH select Mooncrash in launcher Edition card\n");
        c->rax = 0;
    } else return 0;
    c->rsp += 8;
    return 1;
}

int prey_shell_first_frame_pending(void);

/* The shell resolves its level preload ID and submits an audio manager
 * request by value. PushRequest clones the payload before enqueueing it.
 * Keep high priority (2), clear only execute-blocking (4). The request
 * carries no callback or output pointer and the caller ignores its result. */
static void queue_shell_preload(CPU *c) {
    uint64_t req = c->rdx, data = rd64(req + 32);
    if (rd32(req) != 6 || rd64(req + 8) || rd64(req + 16) || rd64(req + 24) ||
        !data || rd32(data + 8) != 1 || rd32(data + 16) != 0x2000 ||
        !prey_shell_first_frame_pending()) return;
    char value[PROP_VALUE_MAX];
    __system_property_get("debug.prey.shellpreload", value);
    int queued = strcmp(value, "0") != 0;
    if (queued) wr32(req, 2);
    fprintf(stderr, "PREY_SHELL_PRELOAD id=%08x queued=%d\n", rd32(data + 24), queued);
}

void dispatch_site(CPU *c, uint64_t target, uint64_t *site) {

    if (__builtin_expect(c->rdx == c->rsp + 0x50, 0) && return_pc(c) == UINT64_C(0x1811A07E1))
        queue_shell_preload(c);
    if (prey_mooncrash_menu_call(c)) return;
    uint64_t offset = target - ORIGINAL_BASE;
    uint64_t entry = __atomic_load_n(site, __ATOMIC_RELAXED);
    if (entry && offset < MAX_IMAGE && (uint32_t)(entry >> 32) == (uint32_t)(offset + 1)) {
        void (*function)(CPU *) = (void (*)(CPU *))(uintptr_t)((intptr_t)(uintptr_t)site + (intptr_t)(int32_t)(uint32_t)entry);
        c->rip = target;
        function(c);
        return;
    }
    /* A miss of a site that already called another target (a virtual call with several targets):
     * the new target is cacheable when dispatch() would only have looked it up (not hosted, not a
     * switch block), so call it the way a hit does instead of through dispatch()'s prelude and
     * tail (in-world profile 2026-11-21: image_lookup/dispatch ~5% of the main thread). */
    if (entry && offset < IMAGE_BYTES && !hosted_target(target) && !prey_switch_block(target)) {
        void (*function)(CPU *) = image_lookup(target);
        if (function) {
            intptr_t delta = (intptr_t)(uintptr_t)function - (intptr_t)(uintptr_t)site;
            if (delta >= INT32_MIN && delta <= INT32_MAX)
                __atomic_store_n(site, ((offset + 1) << 32) | (uint32_t)(int32_t)delta, __ATOMIC_RELAXED);
            c->rip = target;
            function(c);
            return;
        }
    }
    dispatch(c, target);
    if (offset >= IMAGE_BYTES || hosted_target(target) || prey_switch_block(target)) return;
    void (*function)(CPU *) = image_lookup(target);
    if (!function) return;
    intptr_t delta = (intptr_t)(uintptr_t)function - (intptr_t)(uintptr_t)site;
    if (delta < INT32_MIN || delta > INT32_MAX) return;
    __atomic_store_n(site, ((offset + 1) << 32) | (uint32_t)(int32_t)delta, __ATOMIC_RELAXED);
}

void (*frostpunk_static_target(uint64_t target))(CPU *) {
    if (dispatch_budget || trace_calls) return NULL;
    if (target < ORIGINAL_BASE || target >= ORIGINAL_BASE + IMAGE_BYTES) return NULL;
    return image_lookup(target);
}

/* MSVC leaves 5-byte `jmp rel32` thunks with no pdata entry. The allocator
 * and several vtables point at them. Follow the original jump. */
static uint64_t direct_jmp_target(uint64_t target) {
    const unsigned char *code;
    int32_t relative;
    uint64_t destination;
    if (target < ORIGINAL_BASE || target - ORIGINAL_BASE > IMAGE_BYTES - 5) return 0;
    code = (const unsigned char *)(uintptr_t)target;
    if (code[0] != 0xE9) return 0;
    memcpy(&relative, code + 1, 4);
    destination = target + 5 + (int64_t)relative;
    if (destination == target || destination < ORIGINAL_BASE || destination >= ORIGINAL_BASE + IMAGE_BYTES) return 0;
    return destination;
}

/* MSVC this-adjustment thunks: mov rcx, [rcx+disp]; jmp method. The method is
 * lifted; only the unlisted thunk is missing. disp 0 is `48 8B 09`, disp8 is
 * sign-extended, disp32 is the long form. */
static int this_adjust_resolve(uint64_t target, int32_t *disps, unsigned *count, uint64_t *dest) {
    unsigned n = 0;
    for (; n < 4; ++n) {
        const unsigned char *code;
        int32_t disp, relative;
        unsigned length;
        uint64_t next;
        if (target < ORIGINAL_BASE || target - ORIGINAL_BASE > IMAGE_BYTES - 12) return 0;
        code = (const unsigned char *)(uintptr_t)target;
        if (code[0] == 0x48 && code[1] == 0x8B && code[2] == 0x09 && code[3] == 0xE9) {
            disp = 0;
            length = 8;
        } else if (code[0] == 0x48 && code[1] == 0x8B && code[2] == 0x49 && code[4] == 0xE9) {
            disp = (int8_t)code[3];
            length = 9;
        } else if (code[0] == 0x48 && code[1] == 0x8B && code[2] == 0x89 && code[7] == 0xE9) {
            memcpy(&disp, code + 3, 4);
            length = 12;
        } else break;
        memcpy(&relative, code + (length - 4), 4);
        next = target + length + (int64_t)relative;
        if (next == target || next < ORIGINAL_BASE || next >= ORIGINAL_BASE + IMAGE_BYTES) return 0;
        disps[n] = disp;
        target = next;
        if (image_lookup(target)) { *count = n + 1; *dest = target; return 1; }
    }
    return 0;
}

/* MSVC this-adjustment thunks with no pdata entry: `add rcx, imm; jmp method`.
 * The method is lifted. The jmp must not push a return; the caller's return
 * is already on the guest stack. imm8 is sign-extended. */
static int add_rcx_thunk(uint64_t target, int32_t *addend, uint64_t *dest) {
    const unsigned char *code;
    int32_t relative;
    unsigned length;
    uint64_t next;
    if (target < ORIGINAL_BASE || target - ORIGINAL_BASE > IMAGE_BYTES - 12) return 0;
    code = (const unsigned char *)(uintptr_t)target;
    if (code[0] == 0x48 && code[1] == 0x83 && code[2] == 0xC1 && code[4] == 0xE9) {
        *addend = (int8_t)code[3];
        length = 9;
    } else if (code[0] == 0x48 && code[1] == 0x81 && code[2] == 0xC1 && code[7] == 0xE9) {
        memcpy(addend, code + 3, 4);
        length = 12;
    } else return 0;
    memcpy(&relative, code + (length - 4), 4);
    next = target + length + (int64_t)relative;
    if (next == target || next < ORIGINAL_BASE || next >= ORIGINAL_BASE + IMAGE_BYTES) return 0;
    if (!image_lookup(next)) return 0;
    *dest = next;
    return 1;
}

/* pdata gap: `dec dword ptr [rcx+disp32]; ret`. The caller already pushed
 * the return address, so the ret is rsp += 8 and a return to that caller. */
static int dec_rcx_ret_thunk(uint64_t target, int32_t *disp) {
    const unsigned char *code;
    if (target < ORIGINAL_BASE || target - ORIGINAL_BASE > IMAGE_BYTES - 7) return 0;
    code = (const unsigned char *)(uintptr_t)target;
    if (code[0] != 0xFF || code[1] != 0x89 || code[6] != 0xC3) return 0;
    memcpy(disp, code + 2, 4);
    return 1;
}

static int apply_dec_rcx_ret(CPU *c, uint64_t target, int log) {
    int32_t disp = 0;
    uint64_t slot;
    static int logged;
    if (!dec_rcx_ret_thunk(target, &disp)) return 0;
    if (!c || !c->rcx) {
        fprintf(stderr, "STOP dec ret null from=0x%" PRIx64 "\n", target);
        fflush(stderr);
        _Exit(73);
    }
    slot = c->rcx + (int64_t)disp;
    wr32(slot, (uint32_t)flags_decs(c, rd32(slot), 4));
    if (log && logged < 4) {
        fprintf(stderr, "PREY_DEC_RET from=0x%" PRIx64 " disp=0x%x\n", target, (unsigned)disp);
        ++logged;
    }
    c->rsp += 8;
    return 1;
}

static void prey_jmp_thunk_self_test(void) {
    uint64_t dest = direct_jmp_target(UINT64_C(0x1816FA910));
    void (*shadow)(CPU *) = image_lookup(UINT64_C(0x1816FA910));
    void (*body)(CPU *) = image_lookup(UINT64_C(0x1816F1D60));
    if (dest != UINT64_C(0x1816F1D60) || shadow || !body || direct_jmp_target(UINT64_C(0x1816F1D60))) {
        fprintf(stderr, "STOP jmp thunk dest=0x%" PRIx64 " shadow=%d body=%d\n",
                dest, shadow != NULL, body != NULL);
        fflush(stderr);
        _Exit(73);
    }
    fputs("PREY_JMP_THUNK_SELF_TEST from=0x1816fa910 to=0x1816f1d60 shadow=0 passed\n", stderr);
}

static void prey_this_thunk_self_test(void) {
    int32_t disps[4] = {0};
    unsigned count = 0;
    uint64_t dest = 0;
    void (*shadow)(CPU *) = image_lookup(UINT64_C(0x18055E510));
    void (*mid)(CPU *) = image_lookup(UINT64_C(0x1805C5120));
    void (*body)(CPU *) = image_lookup(UINT64_C(0x180561960));
    int ok = this_adjust_resolve(UINT64_C(0x18055E510), disps, &count, &dest);
    if (!ok || count != 2 || disps[0] != 0x68 || disps[1] != 0x530 || dest != UINT64_C(0x180561960) ||
        shadow || mid || !body || this_adjust_resolve(UINT64_C(0x180561960), disps, &count, &dest)) {
        fprintf(stderr, "STOP this thunk ok=%d count=%u disp0=%d disp1=%d dest=0x%" PRIx64 "\n",
                ok, count, disps[0], disps[1], dest);
        fflush(stderr);
        _Exit(73);
    }
    fputs("PREY_THIS_THUNK_SELF_TEST from=0x18055e510 to=0x180561960 disp=0x68,0x530 shadow=0 passed\n", stderr);
}

/* `mov rcx, [rcx]; jmp rel32` is the disp-0 encoding the disp8/disp32 matcher skipped. */
static void prey_this_zero_self_test(void) {
    int32_t disps[4] = {0};
    unsigned count = 0;
    uint64_t dest = 0;
    void (*shadow)(CPU *) = image_lookup(UINT64_C(0x180EF3E00));
    void (*body)(CPU *) = image_lookup(UINT64_C(0x180EF4990));
    int ok = this_adjust_resolve(UINT64_C(0x180EF3E00), disps, &count, &dest);
    if (!ok || count != 1 || disps[0] != 0 || dest != UINT64_C(0x180EF4990) || shadow || !body) {
        fprintf(stderr, "STOP this zero ok=%d count=%u disp=%d dest=0x%" PRIx64 " shadow=%d body=%d\n",
                ok, count, disps[0], dest, shadow != NULL, body != NULL);
        fflush(stderr);
        _Exit(73);
    }
    fputs("PREY_THIS_ZERO_SELF_TEST from=0x180ef3e00 to=0x180ef4990 disp=0 shadow=0 passed\n", stderr);
}

static void prey_add_rcx_self_test(void) {
    int32_t addend = 0;
    uint64_t dest = 0;
    void (*shadow)(CPU *) = image_lookup(UINT64_C(0x18054F810));
    void (*body)(CPU *) = image_lookup(UINT64_C(0x18054F930));
    int ok = add_rcx_thunk(UINT64_C(0x18054F810), &addend, &dest);
    if (!ok || addend != 0x48 || dest != UINT64_C(0x18054F930) || shadow || !body
        || add_rcx_thunk(UINT64_C(0x18054F930), &addend, &dest)) {
        fprintf(stderr, "STOP add rcx ok=%d add=%d dest=0x%" PRIx64 " shadow=%d body=%d\n",
                ok, addend, dest, shadow != NULL, body != NULL);
        fflush(stderr);
        _Exit(73);
    }
    fputs("PREY_ADD_THUNK_SELF_TEST from=0x18054f810 to=0x18054f930 add=0x48 shadow=0 passed\n", stderr);
}

static void prey_dec_ret_self_test(void) {
    int32_t disp = 0;
    CPU c;
    uint64_t stack[4];
    static uint64_t object[(0xD7F0 / 8) + 1];
    void (*shadow)(CPU *) = image_lookup(UINT64_C(0x180B047B0));
    int ok = dec_rcx_ret_thunk(UINT64_C(0x180B047B0), &disp);
    if (!ok || disp != 0xD7F0 || shadow || dec_rcx_ret_thunk(UINT64_C(0x180B047E0), &disp)) {
        fprintf(stderr, "STOP dec ret ok=%d disp=%d shadow=%d\n", ok, disp, shadow != NULL);
        fflush(stderr);
        _Exit(73);
    }
    memset(&c, 0, sizeof c);
    memset(object, 0, sizeof object);
    object[0xD7F0 / 8] = 5;
    c.rcx = (uint64_t)(uintptr_t)object;
    c.rsp = (uint64_t)(uintptr_t)&stack[0];
    c.cf = 1;
    wr64(c.rsp, UINT64_C(0x180A930CC));
    if (!apply_dec_rcx_ret(&c, UINT64_C(0x180B047B0), 0) || object[0xD7F0 / 8] != 4 || c.cf != 1 || c.zf ||
        c.rsp != (uint64_t)(uintptr_t)&stack[1]) {
        fprintf(stderr, "STOP dec ret apply value=0x%" PRIx64 " cf=%" PRIu64 " zf=%" PRIu64 "\n",
                object[0xD7F0 / 8], c.cf, c.zf);
        fflush(stderr);
        _Exit(73);
    }
    object[0xD7F0 / 8] = UINT64_C(0x700000001); /* the four bytes behind the counter stay */
    c.rcx = (uint64_t)(uintptr_t)object;
    c.rsp = (uint64_t)(uintptr_t)&stack[1];
    c.cf = 0;
    wr64(c.rsp, UINT64_C(0x180A930CC));
    if (!apply_dec_rcx_ret(&c, UINT64_C(0x180B047B0), 0) || object[0xD7F0 / 8] != UINT64_C(0x700000000) || c.cf != 0 || !c.zf ||
        c.rsp != (uint64_t)(uintptr_t)&stack[2]) {
        fprintf(stderr, "STOP dec ret zero value=0x%" PRIx64 " cf=%" PRIu64 " zf=%" PRIu64 "\n",
                object[0xD7F0 / 8], c.cf, c.zf);
        fflush(stderr);
        _Exit(73);
    }
    fputs("PREY_DEC_RET_SELF_TEST from=0x180b047b0 disp=0xd7f0 shadow=0 passed\n", stderr);
}

/* HttpResponse status parse leaves +8 NULL when the body is missing.
 * L_000181B44200 then strlen's that field. An empty C string is the
 * zero-length path the same function already takes (skip the token loop). */
static char prey_empty_body[1];

void prey_http_body_guard(CPU *c) {
    uint64_t body;
    if (!c || !c->rdx) return;
    body = rd64(c->rdx + 8);
    if (body) return;
    wr64(c->rdx + 8, (uint64_t)(uintptr_t)prey_empty_body);
    static unsigned logged;
    if (logged < 4) {
        fprintf(stderr, "PREY_HTTP_BODY null=1\n");
        ++logged;
    }
}

static void prey_http_body_self_test(void) {
    uint64_t object[4];
    const char keep[] = "keep";
    CPU c;
    memset(object, 0x5a, sizeof object);
    object[1] = 0;
    memset(&c, 0, sizeof c);
    c.rdx = (uint64_t)(uintptr_t)object;
    prey_http_body_guard(&c);
    if (rd64(c.rdx + 8) != (uint64_t)(uintptr_t)prey_empty_body || prey_empty_body[0]) {
        fprintf(stderr, "STOP http body null fill=0x%" PRIx64 "\n", rd64(c.rdx + 8));
        fflush(stderr);
        _Exit(73);
    }
    wr64(c.rdx + 8, (uint64_t)(uintptr_t)keep);
    prey_http_body_guard(&c);
    if (rd64(c.rdx + 8) != (uint64_t)(uintptr_t)keep) {
        fputs("STOP http body kept pointer replaced\n", stderr);
        fflush(stderr);
        _Exit(73);
    }
    c.rdx = 0;
    prey_http_body_guard(&c);
    fputs("PREY_HTTP_BODY_SELF_TEST null=1 kept=1 passed\n", stderr);
}

/* Unlifted 0x181B52400 (ends before L_000181B52430):
 *   movss xmm0, [rcx+0x160]
 *   mov eax, -1
 *   addss xmm0, dword [0x181C7EB24]   ; 0.5f
 *   movss [rcx+0x160], xmm0
 *   lock xadd dword [rcx+0x164], eax
 *   ret
 * The caller pops nothing itself; RET drops the return address. */
static void prey_half_tick(CPU *c) {
    float sum;
    uint32_t old;
    static unsigned logged;
    if (!c->rcx) {
        fputs("STOP half tick null this\n", stderr);
        fflush(stderr);
        _Exit(73);
    }
    sum = rdss(c->rcx + 0x160ull) + rdss(GVA(prey_edition()->addresses.float_half));
    sse_load_ss(&c->xmm[0], sum);
    wrss(c->rcx + 0x160ull, c->xmm[0].f32[0]);
    SET32(c->rax, 0xffffffffu);
    old = atomic_xadd32(c->rcx + 0x164ull, (uint32_t)c->rax);
    SET32(c->rax, old);
    flags_add(c, old, 0xffffffffu, 4);
    c->rip = 0x181B52429ull;
    if (logged < 4) {
        fprintf(stderr, "PREY_HALF_TICK old=%u\n", old);
        ++logged;
    }
}

static void prey_half_tick_self_test(void) {
    unsigned char object[0x168];
    uint64_t stack[8];
    uint32_t bits;
    float first = 1.0f, constant;
    CPU c;
    void (*shadow)(CPU *) = image_lookup(UINT64_C(0x181B52400));
    void (*neighbor)(CPU *) = image_lookup(UINT64_C(0x181B52430));
    memset(object, 0xa5, sizeof object);
    memcpy(object + 0x160, &first, 4);
    bits = 7;
    memcpy(object + 0x164, &bits, 4);
    constant = rdss(GVA(prey_edition()->addresses.float_half));
    memset(&c, 0, sizeof c);
    memset(stack, 0, sizeof stack);
    c.rsp = (uint64_t)(uintptr_t)&stack[4];
    wr64(c.rsp, 0x181B52071ull);
    c.rcx = (uint64_t)(uintptr_t)object;
    dispatch(&c, UINT64_C(0x181B52400));
    memcpy(&bits, object + 0x160, 4);
    if (shadow || !neighbor || constant != 0.5f || c.rsp != (uint64_t)(uintptr_t)&stack[5] ||
        c.rax != 7 || bits != 0x3fc00000u || rd32(c.rcx + 0x164ull) != 6 ||
        c.xmm[0].f32[0] != 1.5f || c.xmm[0].u64[1] != 0) {
        fprintf(stderr, "STOP half tick rax=0x%" PRIx64 " bits=0x%x count=%u const=%g\n",
                c.rax, bits, rd32((uint64_t)(uintptr_t)object + 0x164), (double)constant);
        fflush(stderr);
        _Exit(73);
    }
    c.rsp = (uint64_t)(uintptr_t)&stack[4];
    wr64(c.rsp, 0x181B52071ull);
    dispatch(&c, UINT64_C(0x181B52400));
    memcpy(&bits, object + 0x160, 4);
    if (c.rax != 6 || bits != 0x40000000u || rd32(c.rcx + 0x164ull) != 5) {
        fprintf(stderr, "STOP half tick second rax=0x%" PRIx64 " bits=0x%x\n", c.rax, bits);
        fflush(stderr);
        _Exit(73);
    }
    fputs("PREY_HALF_TICK_SELF_TEST add=0.5 xadd=1 rsp=1 shadow=0 passed\n", stderr);
}

/* mov rax, [rcx]; jmp qword [rax+disp]. Unlisted MSVC virtual tail thunk. */
static int vtable_jmp_disp(uint64_t target, int32_t *disp) {
    const unsigned char *code;
    if (target < ORIGINAL_BASE || target - ORIGINAL_BASE > IMAGE_BYTES - 10) return 0;
    code = (const unsigned char *)(uintptr_t)target;
    if (code[0] != 0x48 || code[1] != 0x8B || code[2] != 0x01 || code[3] != 0xFF) return 0;
    if (code[4] == 0x60) { *disp = (int8_t)code[5]; return 1; }
    if (code[4] == 0xA0) { memcpy(disp, code + 5, 4); return 1; }
    return 0;
}

static void prey_vt_jmp_self_test(void) {
    unsigned char object[0x168];
    uint64_t vtable[10];
    uint64_t stack[8];
    uint64_t vtaddr;
    int32_t disp = 0;
    uint32_t bits;
    float first = 1.0f;
    CPU c;
    void (*shadow)(CPU *) = image_lookup(UINT64_C(0x1802D45E0));
    if (!vtable_jmp_disp(UINT64_C(0x1802D45E0), &disp) || disp != 0x48 || shadow) {
        fprintf(stderr, "STOP vt jmp decode disp=%d shadow=%d\n", disp, shadow != NULL);
        fflush(stderr);
        _Exit(73);
    }
    memset(object, 0, sizeof object);
    memset(vtable, 0, sizeof vtable);
    memset(stack, 0, sizeof stack);
    vtable[0x48 / 8] = UINT64_C(0x181B52400);
    vtaddr = (uint64_t)(uintptr_t)vtable;
    memcpy(object, &vtaddr, 8);
    memcpy(object + 0x160, &first, 4);
    bits = 3;
    memcpy(object + 0x164, &bits, 4);
    memset(&c, 0, sizeof c);
    c.rsp = (uint64_t)(uintptr_t)&stack[4];
    wr64(c.rsp, 0x1802D6A51ull);
    c.rcx = (uint64_t)(uintptr_t)object;
    dispatch(&c, UINT64_C(0x1802D45E0));
    memcpy(&bits, object + 0x160, 4);
    if (c.rsp != (uint64_t)(uintptr_t)&stack[5] || c.rax != 3 || bits != 0x3fc00000u ||
        rd32(c.rcx + 0x164ull) != 2) {
        fprintf(stderr, "STOP vt jmp rax=0x%" PRIx64 " bits=0x%x count=%u rsp_ok=%d\n",
                c.rax, bits, rd32(c.rcx + 0x164ull), c.rsp == (uint64_t)(uintptr_t)&stack[5]);
        fflush(stderr);
        _Exit(73);
    }
    fputs("PREY_VT_JMP_SELF_TEST from=0x1802d45e0 disp=0x48 to=half rsp=1 passed\n", stderr);
}

/* mov rcx, r8; jmp qword [r8+disp]. The method pointer sits on the object. */
static int r8_slot_disp(uint64_t target, int32_t *disp) {
    const unsigned char *code;
    if (target < ORIGINAL_BASE || target - ORIGINAL_BASE > IMAGE_BYTES - 10) return 0;
    code = (const unsigned char *)(uintptr_t)target;
    if (code[0] != 0x49 || code[1] != 0x8B || code[2] != 0xC8 || code[3] != 0x49 || code[4] != 0xFF) return 0;
    if (code[5] == 0x60) { *disp = (int8_t)code[6]; return 1; }
    if (code[5] == 0xA0) { memcpy(disp, code + 6, 4); return 1; }
    return 0;
}

static void prey_r8_slot_self_test(void) {
    unsigned char object[0x168];
    uint64_t stack[8];
    uint64_t method = UINT64_C(0x181B52400);
    int32_t disp = 0;
    uint32_t bits;
    float first = 1.0f;
    CPU c;
    void (*shadow)(CPU *) = image_lookup(UINT64_C(0x1802F3A10));
    if (!r8_slot_disp(UINT64_C(0x1802F3A10), &disp) || disp != 0x18 || shadow) {
        fprintf(stderr, "STOP r8 slot decode disp=%d shadow=%d\n", disp, shadow != NULL);
        fflush(stderr);
        _Exit(73);
    }
    memset(object, 0, sizeof object);
    memset(stack, 0, sizeof stack);
    memcpy(object + 0x18, &method, 8);
    memcpy(object + 0x160, &first, 4);
    bits = 9;
    memcpy(object + 0x164, &bits, 4);
    memset(&c, 0, sizeof c);
    c.rsp = (uint64_t)(uintptr_t)&stack[4];
    wr64(c.rsp, 0x18030E6A7ull);
    c.rcx = 0x1111ull;
    c.r8 = (uint64_t)(uintptr_t)object;
    dispatch(&c, UINT64_C(0x1802F3A10));
    memcpy(&bits, object + 0x160, 4);
    if (c.rcx != c.r8 || c.rsp != (uint64_t)(uintptr_t)&stack[5] || c.rax != 9 ||
        bits != 0x3fc00000u || rd32(c.r8 + 0x164ull) != 8) {
        fprintf(stderr, "STOP r8 slot rcx=0x%" PRIx64 " rax=0x%" PRIx64 " bits=0x%x\n", c.rcx, c.rax, bits);
        fflush(stderr);
        _Exit(73);
    }
    fputs("PREY_R8_SLOT_SELF_TEST from=0x1802f3a10 disp=0x18 to=half rsp=1 passed\n", stderr);
}

static int dispatch_image(CPU *c, uint64_t target) {
    void (*function)(CPU *) = image_lookup(target);
    const unsigned char *code;
    unsigned length = 0;
    int32_t relative;
    uint64_t slot, destination;
    if (function) {
        c->rip = target;
        function(c);
        return 1;
    }
    /* A jump-table arm during load lands in the middle of the split range. */
    if (prey_edition_is_base() && target == UINT64_C(0x181455A88)) {
        static const unsigned char code[] = {0xf6,0x42,0x08,0x04,0x74,0x09,0x48,0x8d,0x4d,0x58,
            0xe8,0xc9,0xae,0xff,0xff,0x48,0x8b,0xce,0xe8,0xb1,0x07,0x00,0x00,0xe9,0x66,0xff,0xff,0xff};
        if (memcmp(win64_pointer(target, sizeof code, 0), code, sizeof code)) return 0;
        flags_logicz(c, rd8(c->rdx + 8) & 4, 1);
        if (!c->zf) {
            c->rcx = c->rbp + 0x58;
            push64(c, UINT64_C(0x181455A97));
            dispatch(c, UINT64_C(0x181450960));
        }
        c->rcx = c->rsi;
        push64(c, UINT64_C(0x181455A9F));
        dispatch(c, UINT64_C(0x181456250));
        dispatch(c, UINT64_C(0x181455A0A));
        return 1;
    }
    /* Load Game's confirmation callbacks are leaf thunks omitted by .pdata. */
    if (prey_edition_is_base() && (target == UINT64_C(0x1813A7C70) || target == UINT64_C(0x1813A7C80))) {
        static const unsigned char confirm[] = {0xb2,0x01,0xe9,0x79,0xdd,0xff,0xff};
        static const unsigned char cancel[] = {0x33,0xd2,0xe9,0x69,0xdd,0xff,0xff};
        int accept = target == UINT64_C(0x1813A7C70);
        if (memcmp(win64_pointer(target, sizeof confirm, 0), accept ? confirm : cancel, sizeof confirm)) return 0;
        if (accept) SET8L(c->rdx, 1);
        else SET32(c->rdx, flags_logicz(c, 0, 4));
        dispatch(c, UINT64_C(0x1813A59F0));
        return 1;
    }
    destination = direct_jmp_target(target);
    if (destination) {
        static int logged;
        if (logged < 4) {
            fprintf(stderr, "PREY_JMP_THUNK from=0x%" PRIx64 " to=0x%" PRIx64 "\n", target, destination);
            ++logged;
        }
        dispatch(c, destination);
        return 1;
    }
    {
        int32_t disps[4];
        unsigned adjust_count = 0;
        uint64_t adjusted = 0;
        if (this_adjust_resolve(target, disps, &adjust_count, &adjusted)) {
            unsigned step;
            static int logged;
            for (step = 0; step < adjust_count; ++step) {
                if (!c->rcx) return 0;
                c->rcx = rd64(c->rcx + (int64_t)disps[step]);
            }
            if (logged < 4) {
                fprintf(stderr, "PREY_THIS_THUNK from=0x%" PRIx64 " to=0x%" PRIx64 " steps=%u\n", target, adjusted, adjust_count);
                ++logged;
            }
            dispatch(c, adjusted);
            return 1;
        }
    }
    {
        int32_t addend = 0;
        uint64_t dest = 0;
        if (add_rcx_thunk(target, &addend, &dest)) {
            static int logged;
            c->rcx = (uint64_t)((int64_t)c->rcx + addend);
            if (logged < 4) {
                fprintf(stderr, "PREY_ADD_THUNK from=0x%" PRIx64 " to=0x%" PRIx64 " add=%d\n", target, dest, addend);
                ++logged;
            }
            dispatch(c, dest);
            return 1;
        }
    }
    if (apply_dec_rcx_ret(c, target, 1)) return 1;
    {
        int32_t disp = 0;
        if (vtable_jmp_disp(target, &disp)) {
            uint64_t vt, dest;
            static int logged;
            if (!c->rcx) {
                fprintf(stderr, "STOP vt jmp null this from=0x%" PRIx64 "\n", target);
                fflush(stderr);
                _Exit(73);
            }
            vt = rd64(c->rcx);
            dest = vt ? rd64(vt + (int64_t)disp) : 0;
            c->rax = vt;
            if (!dest || dest == target) {
                fprintf(stderr, "STOP vt jmp empty from=0x%" PRIx64 " vt=0x%" PRIx64 " dest=0x%" PRIx64 "\n",
                        target, vt, dest);
                fflush(stderr);
                _Exit(73);
            }
            if (logged < 4) {
                fprintf(stderr, "PREY_VT_JMP from=0x%" PRIx64 " disp=0x%x to=0x%" PRIx64 "\n",
                        target, (unsigned)disp, dest);
                ++logged;
            }
            dispatch(c, dest);
            return 1;
        }
    }
    {
        int32_t disp = 0;
        if (r8_slot_disp(target, &disp)) {
            uint64_t dest;
            static int logged;
            if (!c->r8) {
                fprintf(stderr, "STOP r8 slot null from=0x%" PRIx64 "\n", target);
                fflush(stderr);
                _Exit(73);
            }
            c->rcx = c->r8;
            dest = rd64(c->r8 + (int64_t)disp);
            if (!dest || dest == target) {
                fprintf(stderr, "STOP r8 slot empty from=0x%" PRIx64 " dest=0x%" PRIx64 "\n", target, dest);
                fflush(stderr);
                _Exit(73);
            }
            if (logged < 4) {
                fprintf(stderr, "PREY_R8_SLOT from=0x%" PRIx64 " disp=0x%x to=0x%" PRIx64 "\n",
                        target, (unsigned)disp, dest);
                ++logged;
            }
            dispatch(c, dest);
            return 1;
        }
    }
    if (target < ORIGINAL_BASE || target - ORIGINAL_BASE > IMAGE_BYTES - 6) return 0;
    code = (const unsigned char *)(uintptr_t)target;
    if (code[0] == 0x48 && code[1] == 0xFF && code[2] == 0x25) length = 7;
    else if (code[0] == 0xFF && code[1] == 0x25) length = 6;
    if (!length || target - ORIGINAL_BASE > IMAGE_BYTES - length) return 0;
    memcpy(&relative, code + (length - 4), 4);
    slot = target + length + (int64_t)relative;
    if (slot < ORIGINAL_BASE || slot - ORIGINAL_BASE > IMAGE_BYTES - 8) return 0;
    memcpy(&destination, (const void *)(uintptr_t)slot, 8);
    if (!destination || destination == target) return 0;
    dispatch(c, destination);
    return 1;
}

/* Per-thread scratch for one InitializeEngineModule (0x180E04480) call.
 * Cleared on entry so a sibling module cannot leak into a later failure. */
static _Thread_local uint64_t mod_method, mod_method_rax, mod_cb, mod_cb_rax, mod_obj, mod_ctrl;

/* Temporary: CSystem::Init (return site 0x180DCEB08, vtable +0x608) returns
 * false and startup tears the session down. The ring is that call's tail. */
#define INIT_TRACE_SLOTS 48u
typedef struct { uint64_t ret, target, rax; } init_sample;
static init_sample init_samples[INIT_TRACE_SLOTS];
static unsigned init_count;
static int init_depth;

/* LoadGame plants eLGR_FailedAndDestroyedState (2) before entity restore.
 * 0x1804BF670 returns 0 either because the entity node is null or because a
 * class name does not match. This log only records that; it does not change
 * the result. */
static int prey_page_readable(uint64_t address) {
    unsigned char vec = 0;
    uintptr_t page;
    if (address < 0x10000ull) return 0;
    if (address >= ORIGINAL_BASE && address < ORIGINAL_BASE + IMAGE_BYTES) return 1;
    page = (uintptr_t)address & ~(uintptr_t)0xFFFull;
    return mincore((void *)page, 4096, &vec) == 0;
}

static void prey_snip(uint64_t address, char *out, size_t cap) {
    size_t i;
    if (!cap) return;
    out[0] = 0;
    if (!prey_page_readable(address)) return;
    for (i = 0; i + 1 < cap && i < 72; ++i) {
        unsigned char byte;
        if (((address + i) & 0xFFFull) == 0 && !prey_page_readable(address + i)) break;
        byte = *(const unsigned char *)(uintptr_t)(address + i);
        if (byte == 0 || byte < 32 || byte > 126) {
            out[i] = 0;
            return;
        }
        out[i] = (char)byte;
    }
    out[i] = 0;
}

/* File-scope buffers so the hot dispatch frame stays the size it was before
 * this probe. dispatch() recurses once per guest call; stack arrays here
 * overflowed the host stack during startup (save-c1-8). */
static char load_fmt[72], load_left[48], load_right[48], load_third[48];
/* CGameContext::Start's this. The channel call stores its result after
 * dispatch returns, so a probe at the return site still sees the old slot. */
static uint64_t chan_ctx;

static __attribute__((noinline)) void log_load_probe(const CPU *c, uint64_t target) {
    static int warnings, logs, enters, ctx_enters, ctors;
    uint64_t ret;
    if (target == UINT64_C(0x1805A74F0)) {
        uint64_t gnet = 0;
        if (ctors >= 4) return;
        ++ctors;
        if (prey_page_readable(GVA(prey_edition()->addresses.network)))
            gnet = rd64(GVA(prey_edition()->addresses.network));
        fprintf(stderr, "PREY_CTOR rcx=0x%" PRIx64 " gnet=0x%" PRIx64 "\n", c->rcx, gnet);
        fflush(stderr);
        return;
    }
    if (target == UINT64_C(0x1804BF670)) {
        uint64_t node = 0, incoming = 0;
        /* Only the serialize-site call. Startup also enters this function
         * from L_000180D35E59 and must not consume the cap or log. */
        ret = return_pc(c);
        if (ret != UINT64_C(0x1804C117B) || enters >= 4) return;
        ++enters;
        if (c->rdx >= stack_lo && fits(c->rdx, 0x48, stack_hi)) node = rd64(c->rdx + 0x10);
        if (c->r8 >= stack_lo && fits(c->r8, 8, stack_hi)) incoming = rd64(c->r8);
        fprintf(stderr, "PREY_ENTLOAD_ENTER ret=0x%" PRIx64 " node=0x%" PRIx64
                " incoming=0x%" PRIx64 " r9b=0x%x rdx=0x%" PRIx64 " r8=0x%" PRIx64 "\n",
                ret, node, incoming, (unsigned)(c->r9 & 0xffu), c->rdx, c->r8);
        fflush(stderr);
        return;
    }
    if (target == UINT64_C(0x1805AB5E0)) {
        uint64_t host = 0, pair = 0, level = 0, rules = 0;
        uint32_t flags = 0;
        /* CGameContext::Start, only from StartGameContext. */
        ret = return_pc(c);
        if (ret != UINT64_C(0x1805C95FC) || ctx_enters >= 2) return;
        ++ctx_enters;
        chan_ctx = c->rcx;
        if (prey_page_readable(c->rdx) && prey_page_readable(c->rdx + 0x18)) {
            host = rd64(c->rdx);
            pair = rd64(c->rdx + 0x10);
            flags = rd32(c->rdx + 0x18);
        }
        if (prey_page_readable(pair) && prey_page_readable(pair + 8)) {
            level = rd64(pair);
            rules = rd64(pair + 8);
        }
        prey_snip(host, load_fmt, sizeof load_fmt);
        prey_snip(level, load_left, sizeof load_left);
        prey_snip(rules, load_right, sizeof load_right);
        {
            uint64_t net = 0, sess = 0, gnet = 0;
            unsigned sflags = 0;
            int ok = 0;
            if (c->rcx > 0x10000ull && prey_page_readable(c->rcx + 0x58ull)) {
                ok = 1;
                net = rd64(c->rcx + 0x30ull);
                sess = rd64(c->rcx + 0x58ull);
                if (sess > 0x10000ull && prey_page_readable(sess + 0xD8ull))
                    sflags = rd32(sess + 0xD8ull);
            }
            if (prey_page_readable(GVA(prey_edition()->addresses.network)))
                gnet = rd64(GVA(prey_edition()->addresses.network));
            fprintf(stderr, "PREY_CTX_ENTER flags=0x%x host=%.48s level=%.48s rules=%.48s"
                    " pair=0x%" PRIx64 " ctx=0x%" PRIx64 " ok=%d net=0x%" PRIx64
                    " sess=0x%" PRIx64 " sflags=0x%x gnet=0x%" PRIx64 "\n",
                    flags, load_fmt, load_left, load_right, pair, c->rcx, ok, net,
                    sess, sflags, gnet);
        }
        fflush(stderr);
        return;
    }
    /* Channel-create failures log through these, not through 0x1802B17F0.
     * Keep them inside the Start / CNetwork range so the menu does not flood. */
    if (target == UINT64_C(0x180116120) || target == UINT64_C(0x180A8CE50)) {
        if (warnings >= 32) return;
        ret = return_pc(c);
        if (ret < UINT64_C(0x1805A0000) || ret >= UINT64_C(0x180B20000)) return;
        ++warnings;
        prey_snip(c->rcx, load_fmt, sizeof load_fmt);
        prey_snip(c->rdx, load_third, sizeof load_third);
        fprintf(stderr, "PREY_NETLOG ret=0x%" PRIx64 " fmt=%.72s rdx=%.48s\n",
                ret, load_fmt, load_third);
        fflush(stderr);
        return;
    }
    if (target != UINT64_C(0x1802B17F0) && target != UINT64_C(0x1800C3410)) return;
    ret = return_pc(c);
    if (ret == 0x181700735ull || ret == 0x18173B03Aull || ret == 0x18173B17Cull || ret == 0x18173B52Eull ||
        ret == 0x180E812EAull) {
        prey_snip(c->rcx, load_fmt, sizeof load_fmt);
        prey_snip(c->rdx, load_third, sizeof load_third);
        fprintf(stderr, "PREY_LOCALE_DATA ret=0x%" PRIx64 " fmt=%.72s value=%.48s\n", ret, load_fmt, load_third);
    }
    if (target == UINT64_C(0x1800C3410)) {
        if (ret < UINT64_C(0x1804B0000) || ret >= UINT64_C(0x1804C8000)) return;
        if (logs >= 16) return;
        ++logs;
    } else {
        int in_load = ret >= UINT64_C(0x1804B0000) && ret < UINT64_C(0x1804C8000);
        int in_ctx = (ret >= UINT64_C(0x1805A0000) && ret < UINT64_C(0x1805CA000)) ||
                     (ret >= UINT64_C(0x180552000) && ret < UINT64_C(0x180553000));
        if (!in_load && !in_ctx) return;
        if (warnings >= 32) return;
        ++warnings;
    }
    prey_snip(c->rcx, load_fmt, sizeof load_fmt);
    prey_snip(c->r8, load_left, sizeof load_left);
    prey_snip(c->r9, load_right, sizeof load_right);
    prey_snip(c->rdx, load_third, sizeof load_third);
    fprintf(stderr, "PREY_LOADLOG %s ret=0x%" PRIx64 " fmt=%.72s rdx=0x%" PRIx64
            " r8=%.48s r9=%.48s srdx=%.48s\n",
            target == UINT64_C(0x1802B17F0) ? "warn" : "log",
            ret, load_fmt, c->rdx, load_left, load_right, load_third);
    fflush(stderr);
}

static __attribute__((noinline)) void log_probe_ret(const char *tag, unsigned al, uint64_t rax) {
    static int n;
    if (n >= 8) return;
    ++n;
    fprintf(stderr, "%s al=%u rax=0x%" PRIx64 "\n", tag, al, rax);
    fflush(stderr);
}

/* Cold: only the three return PCs around the null-channel fail.
 * 0x1805A7A55 ctor vtable+0x150, 0x1805AB6AC Start vtable+0x58,
 * 0x1805AC17C Start vtable+0x48 (the channel). slot40 is pre-store. */
static __attribute__((noinline)) void log_chan(const char *tag, const CPU *c, uint64_t target) {
    static int n;
    uint64_t net = 0, slot40 = 0, sess = 0;
    int ok = 0;
    if (n >= 16) return;
    ++n;
    if (chan_ctx > 0x10000ull && prey_page_readable(chan_ctx + 0x58ull)) {
        ok = 1;
        net = rd64(chan_ctx + 0x30ull);
        slot40 = rd64(chan_ctx + 0x40ull);
        sess = rd64(chan_ctx + 0x58ull);
    }
    fprintf(stderr,
            "PREY_CHAN %s target=0x%" PRIx64 " rax=0x%" PRIx64
            " ctx=0x%" PRIx64 " ok=%d net=0x%" PRIx64 " slot40=0x%" PRIx64
            " sess=0x%" PRIx64 "\n",
            tag, target, c->rax, chan_ctx, ok, net, slot40, sess);
    fflush(stderr);
}

static inline __attribute__((always_inline)) int chan_site(uint64_t saved_ret) {
    return saved_ret == UINT64_C(0x1805AC17C) ||
           saved_ret == UINT64_C(0x1805AB6AC) ||
           saved_ret == UINT64_C(0x1805A7A55);
}

/* Post-channel gates inside CGameContext::Start. Logged only on these
 * return PCs. 0x1805A93F2 is the second CreateChannel; 0x1805A9429 is the
 * channel method that decides the output byte; 0x1805AC1FB reloads that
 * byte; 0x1805AC280 / 0x1805AC2C1 are the next two calls that can clear
 * r15; 0x1805AC363 is the first call after the bit-9 test. */
static char gate_snip[64];

static inline __attribute__((always_inline)) int gate_site(uint64_t saved_ret) {
    return saved_ret == UINT64_C(0x1805A93F2) ||
           saved_ret == UINT64_C(0x1805A9429) ||
           saved_ret == UINT64_C(0x1805AC1FB) ||
           saved_ret == UINT64_C(0x1805AC280) ||
           saved_ret == UINT64_C(0x1805AC2C1) ||
           saved_ret == UINT64_C(0x1805AC363);
}

static __attribute__((noinline)) void log_gate(const char *tag, const CPU *c, uint64_t saved_ret, uint64_t target) {
    static int n;
    uint32_t sflags = 0;
    unsigned byte198 = 0xffu;
    if (n >= 24) return;
    ++n;
    gate_snip[0] = 0;
    if (chan_ctx > 0x10000ull && prey_page_readable(chan_ctx + 0x58ull)) {
        uint64_t sess = rd64(chan_ctx + 0x58ull);
        if (sess > 0x10000ull && prey_page_readable(sess + 0xD8ull))
            sflags = rd32(sess + 0xD8ull);
    }
    if (saved_ret == UINT64_C(0x1805AC1FB) && prey_page_readable(c->rsp + 0x198ull))
        byte198 = *(const unsigned char *)(uintptr_t)(c->rsp + 0x198ull);
    if (tag[0] == 'c' && saved_ret == UINT64_C(0x1805A93F2))
        prey_snip(c->rdx, gate_snip, sizeof gate_snip);
    fprintf(stderr,
            "PREY_GATE %s ret=0x%" PRIx64 " target=0x%" PRIx64
            " al=%u rax=0x%" PRIx64 " byte198=%u sflags=0x%x rdx=%.48s\n",
            tag, saved_ret, target, (unsigned)(c->rax & 0xffu), c->rax,
            byte198, sflags, gate_snip);
    fflush(stderr);
}

/* The sink creator the native AAudio sink replaces (0x181A52010) and the two
 * device pumps that create or recreate a sink. saved_ret is the caller. The
 * original CAkSinkXAudio2 methods no longer run. */
static inline __attribute__((always_inline)) int xa_site(uint64_t target) {
    return target == UINT64_C(0x181A52010) || target == UINT64_C(0x181A22250) ||
           target == UINT64_C(0x181A227A0);
}

static __attribute__((noinline)) void log_xa_site(const CPU *c, uint64_t saved_ret, uint64_t target) {
    static int n;
    if (n >= 48) return;
    ++n;
    fprintf(stderr, "PREY_XA_SITE target=0x%" PRIx64 " caller=0x%" PRIx64 " rax=0x%" PRIx64 "\n",
            target, saved_ret, c->rax);
    fflush(stderr);
}

/* L_000181A5A880 is `mov eax, 1; ret`. The edx=8 object from L_000181A51C40
 * installs it at vtable+0x10, and L_000181A22E50 treats eax==1 as "replace
 * the sink", which destroys the live XAudio voice. Init calls the same
 * function directly (return PC 0x181A1D630) and requires eax==1, so only
 * the 22E50 caller is changed. 22E50 then returns that eax to L_000181A1A980.
 * eax==1 makes 1A980 store 7E=1 and call L_0001819DF260; eax!=1 stores 7E=0
 * and the IO thread returns. c1-35 reached the CryEngine window on the
 * eax==1 path. c1-40 left 7E at 0. c1-41 forced 7E and 7C together and still
 * never created the window. The stub still returns 2 so the node is kept,
 * and 22E50's result is reported to 1A980 as 1 so the success tail runs. */

static __attribute__((noinline)) void log_xa_keep(const char *what, uint64_t caller, uint64_t rax) {
    static int n;
    if (n >= 8) return;
    ++n;
    fprintf(stderr, "PREY_XA_KEEP %s caller=0x%" PRIx64 " rax=0x%" PRIx64 "\n",
            what, caller, rax);
    fflush(stderr);
}

/* L_0001819DF900 already called real L_000181A20FD0. eax==1 means that queue
 * returned success, so this wait must not queue the completion again. The
 * live BankManager stores vtable 0x181EC7930 (base 0x181EC78E8 + 0x48).
 * Command handlers take 0x182C36828. Drop it across the real 21410 wait and
 * acquire it again when that wait returns. Wake [bank+0x1318] only when a
 * thread is already blocked on it. Never signal the completion event. */
static __thread int bank_preparing;
static __thread int bank_cs_depth;
static __thread int bank_wait_frame;

static int bank_vtable(uint64_t object, uint64_t *vt_out) {
    uint64_t vt;
    if (object <= 0x10000ull) return 0;
    vt = rd64(object);
    if (vt != prey_edition()->addresses.bank_live_vtable &&
        vt != prey_edition()->addresses.bank_base_vtable) return 0;
    *vt_out = vt;
    return 1;
}

static __attribute__((noinline)) void log_bank_kick(uint64_t caller, uint64_t bank, uint64_t vt,
                                                    uint64_t comp, uint64_t event, uint32_t cmd,
                                                    uint32_t count, int post, int depth,
                                                    uint64_t wake, uint64_t global_bank, uint64_t rcx,
                                                    uint64_t param, int waiting, const char *thread) {
    static int n;
    if (n >= 8) return;
    ++n;
    fprintf(stderr,
            "PREY_BANK_KICK caller=0x%" PRIx64 " bank=0x%" PRIx64 " vt=0x%" PRIx64
            " comp=0x%" PRIx64 " event=0x%" PRIx64 " cmd=0x%x count=%u post=%d depth=%d"
            " wake=0x%" PRIx64 " global=0x%" PRIx64 " rcx=0x%" PRIx64 " param=0x%" PRIx64
            " waiting=%d same08=%d thread=%s\n",
            caller, bank, vt, comp, event, cmd, count, post, depth,
            wake, global_bank, rcx, param, waiting, wake == UINT64_C(0xe5e60a08),
            thread && thread[0] ? thread : "-");
    fflush(stderr);
}

static void prey_bank_prepare(CPU *c) {
    uint64_t bank, vt, comp, event, wake, param, global_bank, rcx;
    uint32_t count, cmd;
    int post, waiting;
    char thread[32];
    if (bank_preparing || (uint32_t)c->r8 != 1) return;
    bank_preparing = 1;
    comp = c->rdx;
    rcx = c->rcx;
    param = win64_threads_bank_parameter();
    global_bank = rd64(GVA(prey_edition()->addresses.audio_bank));
    bank = vt = event = wake = 0;
    count = cmd = 0;
    post = -1;
    waiting = 0;
    if (comp > 0x10000ull) {
        uint64_t rcx_vt = 0, param_vt = 0, rcx_wake = 0, param_wake = 0;
        int rcx_ok = bank_vtable(rcx, &rcx_vt);
        int param_ok = bank_vtable(param, &param_vt);
        int rcx_state = 0, param_state = 0;
        event = rd64(comp + prey_edition()->offsets.bank_completion_event);
        cmd = rd32(comp);
        if (rcx_ok) rcx_wake = rd64(rcx + prey_edition()->offsets.bank_wake);
        if (param_ok) param_wake = rd64(param + prey_edition()->offsets.bank_wake);
        /* A wake equal to the completion handle must not be signaled. */
        if (rcx_wake && rcx_wake != event) rcx_state = win64_kernel_event_state(rcx_wake);
        if (param != rcx && param_wake && param_wake != event)
            param_state = win64_kernel_event_state(param_wake);
        if (rcx_ok && rcx_state == 1) {
            bank = rcx; vt = rcx_vt; wake = rcx_wake; waiting = 1;
        } else if (param_ok && param != rcx && param_state == 1) {
            bank = param; vt = param_vt; wake = param_wake; waiting = 1;
        } else if (rcx_ok) {
            bank = rcx; vt = rcx_vt; wake = rcx_wake; waiting = rcx_state;
        } else if (param_ok) {
            bank = param; vt = param_vt; wake = param_wake; waiting = param_state;
        }
        if (bank) {
            count = rd32(bank + prey_edition()->offsets.bank_count);
            if (waiting == 1 && wake && wake != event)
                post = win64_kernel_set_event(wake) ? 3 : 4;
            else if (wake == event)
                post = 7;
            else if (!wake)
                post = 6;
            else
                post = 5;
        }
    }
    bank_cs_depth = bank ? win64_critical_release_depth(GVA(prey_edition()->addresses.audio_bank_critical_section)) : 0;
    thread[0] = 0;
#if defined(__ANDROID__)
    if (pthread_getname_np(pthread_self(), thread, sizeof thread) != 0) thread[0] = 0;
#endif
    log_bank_kick(return_pc(c), bank, vt, comp, event, cmd, count, post, bank_cs_depth,
                  wake, global_bank, rcx, param, waiting, thread);
    bank_preparing = 0;
}

static void log_signout_entry(const CPU *c, uint64_t target) {
    static int dialogs, chooser, platform;
    int *slot = NULL;
    if (target == UINT64_C(0x18138A960)) slot = &dialogs;
    else if (target == UINT64_C(0x18138B5E0)) slot = &chooser;
    else if (target == UINT64_C(0x181701980)) slot = &platform;
    else return;
    if (*slot >= 4) return;
    ++*slot;
    fprintf(stderr, "PREY_SIGNOUT target=0x%" PRIx64 " ret=0x%" PRIx64
            " rcx=0x%" PRIx64 " rdx=0x%" PRIx64 " r8=0x%" PRIx64,
            target, return_pc(c), c->rcx, c->rdx, c->r8);
    if (target == UINT64_C(0x18138A960) && c->rcx > 0x10000ull)
        fprintf(stderr, " f20=0x%" PRIx64 " d28=0x%x", rd64(c->rcx + 0x20), rd32(c->rcx + 0x28));
    else if (target == UINT64_C(0x18138B5E0) && c->rcx > 0x10000ull)
        fprintf(stderr, " d80=0x%x d90=0x%x", rd32(c->rcx + 0x80), rd32(c->rcx + 0x90));
    else if (target == UINT64_C(0x181701980) && c->rdx > 0x10000ull)
        fprintf(stderr, " ev=%u", rd32(c->rdx + 4));
    fputc('\n', stderr);
    if (c->rsp >= stack_lo && fits(c->rsp, 64, stack_hi)) {
        fprintf(stderr, "PREY_SIGNOUT_STACK");
        for (unsigned i = 0; i < 8; ++i) {
            uint64_t v = rd64(c->rsp + (uint64_t)i * 8);
            if (v >= ORIGINAL_BASE && v < ORIGINAL_BASE + IMAGE_BYTES)
                fprintf(stderr, " 0x%" PRIx64, v);
        }
        fputc('\n', stderr);
    }
    fflush(stderr);
}

/* debug.prey.importstats=1: every 4M import calls, the 12 busiest imports and whether they have a
 * direct handler (fast=0 ones go through the name-keyed chain). */
static __attribute__((noinline)) void import_stats_tick(size_t slot) {
    static uint64_t total;
    __atomic_fetch_add(&hle_calls[slot], 1, __ATOMIC_RELAXED);
    if (__atomic_add_fetch(&total, 1, __ATOMIC_RELAXED) % 4000000) return;
    size_t top[12] = {0};
    uint64_t best[12] = {0};
    for (size_t i = 0; i < HLE_COUNT; ++i) {
        uint64_t n = __atomic_load_n(&hle_calls[i], __ATOMIC_RELAXED);
        for (int k = 0; k < 12; ++k) {
            if (n <= best[k]) continue;
            for (int m = 11; m > k; --m) { best[m] = best[m - 1]; top[m] = top[m - 1]; }
            best[k] = n; top[k] = i;
            break;
        }
    }
    for (int k = 0; k < 12 && best[k]; ++k)
        fprintf(stderr, "PREY_IMPORT_STATS rank=%d calls=%llu fast=%d %s!%s\n", k, (unsigned long long)best[k],
                hle_fast[top[k]] != NULL, recomp_imports[top[k]].dll, recomp_imports[top[k]].name);
}

/* Common Wwise IOThread keep-alive, used by dispatch and edition wrappers. */
int prey_audio_keep_begin(CPU *c, uint64_t ret, uint64_t *head) {
    const PreyEditionAddresses *a = &prey_edition()->addresses;
    *head = 0;
    if (!a->audio_io_thread || !a->audio_device_list) return 0;
    if (rd64(GVA(a->audio_io_thread))) {
        c->rax = 0; c->rsp += 8;
        log_xa_keep("alive", ret, c->rax);
        return 1;
    }
    *head = rd64(GVA(a->audio_device_list));
    if (*head > 0x10000ull) {
        wr64(GVA(a->audio_device_list), 0);
        log_xa_keep("spawn", ret, *head);
    }
    return 0;
}
void prey_audio_keep_end(uint64_t head) {
    if (head > 0x10000ull) wr64(GVA(prey_edition()->addresses.audio_device_list), head);
}
void prey_audio_keep_alive(CPU *c, PreyGuestFn original) {
    uint64_t head;
    if (prey_audio_keep_begin(c, return_pc(c), &head)) return;
    original(c);
    prey_audio_keep_end(head);
}

int prey_rdvk_dispatch(CPU *c, uint64_t target);
void dispatch(CPU *c, uint64_t target) {
    /* Hot paths first: the native renderer's COM methods (D3D11/DXGI vtables of libprey_rdvk.so)
     * and imports that already have a direct handler.  Everything below the fast paths is
     * diagnostics and repairs keyed on image targets or on startup call sites (window init, module
     * load), plus the prey_cpu bookkeeping; on the render thread the prelude and its TLS access
     * cost ~7% (in-world profile 2026-11-21).  prey_cpu is already this thread's CPU: every guest
     * thread enters through dispatch, and nested CPUs set it themselves. */
    if (__builtin_expect(!init_depth, 1)) {
        if (target - UINT64_C(0xE6100000) < UINT64_C(0x100000)) {   /* RDVK_SENTINEL range */
            if (prey_rdvk_dispatch(c, target)) { c->rsp += 8; return; }
        } else if (target - HLE_BASE < sizeof(hle_fast) / sizeof(hle_fast[0]) * HLE_STRIDE && !((target - HLE_BASE) % HLE_STRIDE) &&
                   !import_stats_on) {
            int (*fast)(CPU *) = __atomic_load_n(&hle_fast[(target - HLE_BASE) / HLE_STRIDE], __ATOMIC_ACQUIRE);
            if (fast) { fast(c); c->rsp += 8; return; }
        }
    }
    if (prey_mooncrash_menu_call(c)) return;
    void (*function)(CPU *) = NULL;
    int entered = 0;
    int hide_nodes = 0;
    uint64_t saved_head = 0;
    CPU *saved_cpu = prey_cpu;   /* _Thread_local: written only when it changes */
    uint64_t saved_ret = return_pc(c);
    if (saved_cpu != c) prey_cpu = c;
    note_target(target);
    if (__builtin_expect(target == prey_edition()->addresses.bank_wait, 0) && (uint32_t)c->r8 == 1) {
        prey_bank_prepare(c);
        if (!bank_preparing) bank_wait_frame = 1;
    }
    if (target == UINT64_C(0x181B44200) && prey_edition_is_base()) prey_http_body_guard(c);
    if (prey_edition_is_base()) {
    log_signout_entry(c, target);
    if (__builtin_expect(target == UINT64_C(0x1804BF670) ||
                         target == UINT64_C(0x1802B17F0) ||
                         target == UINT64_C(0x1800C3410) ||
                         target == UINT64_C(0x180116120) ||
                         target == UINT64_C(0x180A8CE50) ||
                         target == UINT64_C(0x1805AB5E0) ||
                         target == UINT64_C(0x1805A74F0), 0))
        log_load_probe(c, target);
    if (__builtin_expect(chan_site(saved_ret), 0))
        log_chan("call", c, target);
    if (__builtin_expect(gate_site(saved_ret), 0))
        log_gate("call", c, saved_ret, target);

    /* L_000181A22F50 is only called from L_000181A1A680. An empty device
     * list takes 0x181A22FE8: cl=1, call 1A980 (that creates AK::IOThread),
     * return al=0, and 1A680 then does not clear 7E. A state-1 node skips
     * 1A980 and returns al=1, so 1A680 closes the thread. c1-42 had an empty
     * list and reached the CryEngine window. c1-46 skipped 1A680 itself, so
     * the thread was never created and AudioThread waited forever at
     * 0x181A21457. Hide the list for the first call so the real empty path
     * runs, then put the node back. Later calls already have a thread
     * handle: return al=0 and leave both the thread and the list alone. */
    if (__builtin_expect(target == UINT64_C(0x181A22F50), 0)) {
        if (prey_audio_keep_begin(c, saved_ret, &saved_head)) goto dispatch_tail;
        hide_nodes = saved_head > 0x10000ull;
    }
    /* The sink factory's XAudio2 creator: build the native AAudio sink instead. */
    if (__builtin_expect(target == UINT64_C(0x181A52010), 0) && prey_aasink_create(c)) {
        c->rsp += 8;
        goto dispatch_tail;
    }
    if (__builtin_expect(trace_calls, 0)) fprintf(stderr, "STATIC_CALL target=0x%" PRIx64 "\n", target);
    if (saved_ret == 0x180DCEB08ull && init_depth == 0) {
        entered = 1;
        init_depth = 1;
        init_count = 0;
        fprintf(stderr, "WINDOW_INIT_ENTER target=0x%" PRIx64 " rcx=0x%" PRIx64 "\n", target, c->rcx);
    }
    if (target == UINT64_C(0x180E04480))
        mod_method = mod_method_rax = mod_cb = mod_cb_rax = mod_obj = mod_ctrl = 0;
    }
    if (target >= HLE_BASE && target - HLE_BASE < (uint64_t)HLE_COUNT * HLE_STRIDE) {
        size_t i;
        /* The import's own handler, once it has one: no name-keyed lookup (c1-152 main thread:
         * strcmp/strcasecmp/win64_dispatch_import ~7%).  The slot index is the import. */
        if (!((target - HLE_BASE) % HLE_STRIDE)) {
            size_t slot = (size_t)((target - HLE_BASE) / HLE_STRIDE);
            int (*fast)(CPU *) = __atomic_load_n(&hle_fast[slot], __ATOMIC_ACQUIRE);
            if (__builtin_expect(import_stats_on, 0)) import_stats_tick(slot);
            if (fast) { fast(c); c->rsp += 8; goto dispatch_tail; }
        }
        if ((target - HLE_BASE) % HLE_STRIDE) stop("unaligned import sentinel=0x%" PRIx64, target);
        i = (size_t)((target - HLE_BASE) / HLE_STRIDE);
        if (!win64_dispatch_import(c, recomp_imports[i].dll, recomp_imports[i].name))
            fail(70, "unimplemented import %s!%s slot=0x%" PRIx64 " return=0x%" PRIx64,
                 recomp_imports[i].dll, recomp_imports[i].name, recomp_imports[i].slot, return_pc(c));
        if (!__atomic_load_n(&hle_fast[i], __ATOMIC_RELAXED)) {
            int (*fast)(CPU *) = win64_import_fast(recomp_imports[i].dll, recomp_imports[i].name);
            if (fast) __atomic_store_n(&hle_fast[i], fast, __ATOMIC_RELEASE);
        }
    } else if (prey_edition_is_base() && target == UINT64_C(0x181B52400)) {
        prey_half_tick(c);
        c->rsp += 8;
    } else if (target >= ORIGINAL_BASE && target < ORIGINAL_BASE + IMAGE_BYTES) {
        if (!dispatch_image(c, target)) {
            log_missing(c, target);
            fail(71, "missing static target=0x%" PRIx64 " return=0x%" PRIx64, target, return_pc(c));
        }
    } else if (__builtin_expect(target == PREY_CONNECTEX_SENTINEL, 0)) {
        prey_ws2_connectex(c);
        c->rsp += 8;
    } else if (prey_aasink_dispatch(c, target)) {
        c->rsp += 8;
    } else if (prey_gfx_dispatch(c, target)) {
        c->rsp += 8;
    } else if (prey_rdvk_dispatch(c, target)) {
        c->rsp += 8;
    } else if (frostpunk_dependencies_import(c, target)) {
    } else if (prey_bink_import(c, target)) {
    } else if (win64_dispatch_dynamic(c, target)) {
    } else {
        function = frostpunk_dependencies_lookup(target);
        if (!function) function = prey_bink_lookup(target);
        if (!function) function = image_lookup(target);
        if (!function) {
            log_missing(c, target);
            fail(71, "missing static target=0x%" PRIx64 " return=0x%" PRIx64, target, return_pc(c));
        }
        c->rip = target;
        function(c);
    }
dispatch_tail:
    if (target == prey_edition()->addresses.bank_wait && bank_wait_frame) {
        int depth = bank_cs_depth;
        bank_wait_frame = 0;
        bank_cs_depth = 0;
        if (depth) win64_critical_restore_depth(GVA(prey_edition()->addresses.audio_bank_critical_section), depth);
    }
    if (prey_edition_is_base()) {
    if (hide_nodes)
        prey_audio_keep_end(saved_head);
    if (target == UINT64_C(0x1804BF670) && saved_ret == UINT64_C(0x1804C117B))
        log_probe_ret("PREY_ENTLOAD_RET", (unsigned)(c->rax & 0xffu), c->rax);
    if (target == UINT64_C(0x1805AB5E0) && saved_ret == UINT64_C(0x1805C95FC))
        log_probe_ret("PREY_CTXSTART_RET", (unsigned)(c->rax & 0xffu), c->rax);
    if (target == UINT64_C(0x1805C95A0) && saved_ret == UINT64_C(0x1804C271C))
        log_probe_ret("PREY_CTX_RET", (unsigned)(c->rax & 0xffu), c->rax);
    if (__builtin_expect(chan_site(saved_ret), 0))
        log_chan("ret", c, target);
    if (__builtin_expect(gate_site(saved_ret), 0))
        log_gate("ret", c, saved_ret, target);
    if (saved_ret == UINT64_C(0x180E047F5)) {
        mod_method = target;
        mod_method_rax = c->rax;
    }
    if (saved_ret == UINT64_C(0x180E04772)) {
        mod_cb = target;
        mod_cb_rax = c->rax;
        if (c->rax > 0x10000ull) {
            mod_obj = rd64(c->rax);
            mod_ctrl = rd64(c->rax + 8);
        }
    }
    if (saved_ret == UINT64_C(0x180E00FD1) ||
        (target == UINT64_C(0x180E04480) && (c->rax & 0xff) == 0)) {
        static int mod_logged;
        uint64_t vt = 0;
        if (mod_obj > 0x10000ull) vt = rd64(mod_obj);
        if (mod_logged < 32) {
            ++mod_logged;
            fprintf(stderr,
                    "PREY_MODFAIL ret=0x%" PRIx64 " target=0x%" PRIx64 " rax=0x%" PRIx64
                    " method=0x%" PRIx64 " method_rax=0x%" PRIx64
                    " cb=0x%" PRIx64 " cb_rax=0x%" PRIx64
                    " obj=0x%" PRIx64 " ctrl=0x%" PRIx64 " vt=0x%" PRIx64 "\n",
                    saved_ret, target, c->rax, mod_method, mod_method_rax, mod_cb, mod_cb_rax,
                    mod_obj, mod_ctrl, vt);
        }
    }
    if (init_depth && !entered) {
        init_samples[init_count % INIT_TRACE_SLOTS] = (init_sample){saved_ret, target, c->rax};
        ++init_count;
    }
    if (entered) {
        unsigned n = init_count < INIT_TRACE_SLOTS ? init_count : INIT_TRACE_SLOTS;
        unsigned start = init_count - n;
        init_depth = 0;
        fprintf(stderr, "WINDOW_INIT_DONE rax=0x%" PRIx64 " samples=%u\n", c->rax, init_count);
        for (unsigned i = 0; i < n; ++i) {
            init_sample s = init_samples[(start + i) % INIT_TRACE_SLOTS];
            fprintf(stderr, "WINDOW_INIT_TAIL[%u] ret=0x%" PRIx64 " target=0x%" PRIx64 " rax=0x%" PRIx64 "\n",
                    i, s.ret, s.target, s.rax);
        }
    }
    }
    extern int prey_audio_reset_return(CPU *,uint64_t,uint64_t);
    int reset_stage=prey_audio_reset_return(c,target,saved_ret);
    if (reset_stage) log_xa_keep(reset_stage==1 ? "stub" : "pass",saved_ret,c->rax);
    if (prey_edition_is_base() && __builtin_expect(xa_site(target), 0))
        log_xa_site(c, saved_ret, target);
    if (saved_cpu != c) prey_cpu = saved_cpu;
}
void dispatch_jmp(CPU *c, uint64_t target) { dispatch(c, target); }

typedef struct {
    const unsigned char *bytes;
    size_t size;
    uint32_t image_size, headers, entry, section_table;
    uint16_t sections;
    uint64_t base;
    uint32_t directories, directory_table;
} pe_t;

static uint16_t u16(const unsigned char *p) { uint16_t v; memcpy(&v, p, 2); return v; }
static uint32_t u32(const unsigned char *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static uint64_t u64(const unsigned char *p) { uint64_t v; memcpy(&v, p, 8); return v; }
static uint32_t max32(uint32_t a, uint32_t b) { return a > b ? a : b; }

static const char *parse_pe(const unsigned char *b, size_t size, pe_t *out) {
    uint32_t pe, dirs, image, headers, entry;
    uint16_t sections, opt_size;
    uint64_t opt, base, table;
    long page;
    unsigned i;
    if (size < 64 || b[0] != 'M' || b[1] != 'Z') return "missing DOS header";
    pe = u32(b + 0x3c);
    if (!fits(pe, 24, size) || memcmp(b + pe, "PE\0\0", 4)) return "missing PE header";
    if (u16(b + pe + 4) != 0x8664) return "not AMD64";
    sections = u16(b + pe + 6);
    opt_size = u16(b + pe + 20);
    opt = (uint64_t)pe + 24;
    if (!sections || sections > 96 || opt_size < 112 || !fits(opt, opt_size, size)) return "optional header bounds";
    if (u16(b + opt) != 0x20b) return "not PE32+";
    dirs = u32(b + opt + 108);
    if (dirs > 16 || !fits(112, (uint64_t)dirs * 8, opt_size)) return "directory table bounds";
    image = u32(b + opt + 56);
    headers = u32(b + opt + 60);
    entry = u32(b + opt + 16);
    base = u64(b + opt + 24);
    table = opt + opt_size;
    page = sysconf(_SC_PAGESIZE);
    if (page <= 0 || !image || image > MAX_IMAGE || image % 0x1000u ||
        base < 0x10000 || base % (uint64_t)page || base > UINT64_MAX - image) return "image geometry";
    if (!headers || headers > image || headers > size || !fits(table, (uint64_t)sections * 40, headers)) return "section table bounds";
    if (entry >= image) return "entry outside image";
    for (i = 0; i < sections; ++i) {
        const unsigned char *s = b + table + i * 40;
        uint32_t vs = u32(s + 8), va = u32(s + 12), raw_size = u32(s + 16), raw = u32(s + 20);
        uint32_t span = max32(vs, raw_size);
        unsigned j;
        if (span && (va < headers || !fits(va, span, image))) return "section virtual bounds";
        if (raw_size && (raw < headers || !fits(raw, raw_size, size))) return "section file bounds";
        for (j = 0; j < i; ++j) {
            const unsigned char *p = b + table + j * 40;
            uint32_t pva = u32(p + 12), plen = max32(u32(p + 8), u32(p + 16));
            if (span && plen && (uint64_t)va < (uint64_t)pva + plen && (uint64_t)pva < (uint64_t)va + span)
                return "overlapping virtual sections";
        }
    }
    *out = (pe_t){b, size, image, headers, entry, (uint32_t)table, sections, base, dirs, (uint32_t)opt + 112};
    return NULL;
}

static void sha256(const unsigned char *data, size_t len, unsigned char out[32]);
void prey_sha256(const unsigned char *data, size_t len, unsigned char out[32]) { sha256(data, len, out); }
static void sha256(const unsigned char *data, size_t len, unsigned char out[32]) {
    static const uint32_t k[64] = {
        0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
        0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
        0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
        0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
        0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
        0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
        0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
        0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2};
    uint32_t h0 = 0x6a09e667, h1 = 0xbb67ae85, h2 = 0x3c6ef372, h3 = 0xa54ff53a;
    uint32_t h4 = 0x510e527f, h5 = 0x9b05688c, h6 = 0x1f83d9ab, h7 = 0x5be0cd19;
    size_t padded = ((len + 9 + 63) / 64) * 64;
    unsigned char *block = calloc(1, padded ? padded : 64);
    size_t off;
    if (!block) stop("sha256 allocation");
    if (len) memcpy(block, data, len);
    block[len] = 0x80;
    {
        uint64_t bits = (uint64_t)len * 8;
        for (int i = 0; i < 8; ++i) block[padded - 1 - i] = (unsigned char)(bits >> (8 * i));
    }
    for (off = 0; off < padded; off += 64) {
        uint32_t w[64], a, b, c, d, e, f, g, h;
        int i;
        for (i = 0; i < 16; ++i) w[i] = ((uint32_t)block[off + i * 4] << 24) | ((uint32_t)block[off + i * 4 + 1] << 16) |
            ((uint32_t)block[off + i * 4 + 2] << 8) | block[off + i * 4 + 3];
        for (i = 16; i < 64; ++i) {
            uint32_t s0 = (w[i - 15] >> 7 | w[i - 15] << 25) ^ (w[i - 15] >> 18 | w[i - 15] << 14) ^ (w[i - 15] >> 3);
            uint32_t s1 = (w[i - 2] >> 17 | w[i - 2] << 15) ^ (w[i - 2] >> 19 | w[i - 2] << 13) ^ (w[i - 2] >> 10);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }
        a = h0; b = h1; c = h2; d = h3; e = h4; f = h5; g = h6; h = h7;
        for (i = 0; i < 64; ++i) {
            uint32_t S1 = (e >> 6 | e << 26) ^ (e >> 11 | e << 21) ^ (e >> 25 | e << 7);
            uint32_t ch = (e & f) ^ (~e & g);
            uint32_t t1 = h + S1 + ch + k[i] + w[i];
            uint32_t S0 = (a >> 2 | a << 30) ^ (a >> 13 | a << 19) ^ (a >> 22 | a << 10);
            uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
            uint32_t t2 = S0 + maj;
            h = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
        }
        h0 += a; h1 += b; h2 += c; h3 += d; h4 += e; h5 += f; h6 += g; h7 += h;
    }
    free(block);
    uint32_t hs[8] = {h0, h1, h2, h3, h4, h5, h6, h7};
    for (int i = 0; i < 8; ++i) {
        out[i * 4] = (unsigned char)(hs[i] >> 24);
        out[i * 4 + 1] = (unsigned char)(hs[i] >> 16);
        out[i * 4 + 2] = (unsigned char)(hs[i] >> 8);
        out[i * 4 + 3] = (unsigned char)hs[i];
    }
}

static int mapped_nx(const void *mapping, size_t length) {
    FILE *f = fopen("/proc/self/maps", "r");
    char line[1024], perms[5];
    uintptr_t cursor, end;
    if (!f) return 0;
    cursor = (uintptr_t)mapping;
    end = cursor + length;
    while (fgets(line, sizeof line, f)) {
        uintptr_t a, b;
        if (sscanf(line, "%" SCNxPTR "-%" SCNxPTR " %4s", &a, &b, perms) != 3) continue;
        if (a <= cursor && cursor < b) {
            if (perms[2] == 'x') { fclose(f); return 0; }
            cursor = b < end ? b : end;
            if (cursor == end) { fclose(f); return 1; }
        }
    }
    fclose(f);
    return 0;
}

static const char *image_string(unsigned char *image, uint32_t image_size, uint32_t rva) {
    if (rva >= image_size) stop("import string bounds");
    if (!memchr(image + rva, 0, image_size - rva)) stop("unterminated import string");
    return (const char *)image + rva;
}

static void patch_imports(const pe_t *pe, unsigned char *image) {
    unsigned char *seen;
    uint32_t rva, size;
    size_t imports = 0;
    int terminated = 0;
    uint64_t off;
    if (pe->directories < 2) stop("missing import directory");
    rva = u32(pe->bytes + pe->directory_table + 8);
    size = u32(pe->bytes + pe->directory_table + 12);
    if (!rva || !size || !fits(rva, size, pe->image_size) || size < 20) stop("import directory bounds");
    seen = calloc(HLE_COUNT, 1);
    if (!seen) stop("import bitmap");
    for (off = rva; fits(off, 20, (uint64_t)rva + size); off += 20) {
        const unsigned char *d = image + off;
        uint32_t names = u32(d), name = u32(d + 12), slots = u32(d + 16);
        const char *dll;
        if (!u32(d) && !u32(d + 4) && !u32(d + 8) && !name && !slots) { terminated = 1; break; }
        if (!name || !slots) stop("invalid import descriptor");
        dll = image_string(image, pe->image_size, name);
        if (!names) names = slots;
        for (uint64_t n = 0;; ++n) {
            uint64_t nt = (uint64_t)names + n * 8;
            uint64_t slot = (uint64_t)slots + n * 8;
            uint64_t thunk, sentinel;
            char ordinal[24];
            const char *symbol;
            size_t i;
            if (!fits(nt, 8, pe->image_size) || !fits(slot, 8, pe->image_size)) stop("import thunk bounds");
            thunk = u64(image + nt);
            if (!thunk) break;
            if (thunk >> 63) {
                if (thunk & UINT64_C(0x7fffffffffff0000)) stop("malformed ordinal import");
                snprintf(ordinal, sizeof ordinal, "#%u", (unsigned)(uint16_t)thunk);
                symbol = ordinal;
            } else {
                if (thunk > UINT32_MAX || !fits(thunk, 3, pe->image_size)) stop("import hint bounds");
                symbol = image_string(image, pe->image_size, (uint32_t)thunk + 2);
            }
            for (i = 0; i < HLE_COUNT; ++i) if (recomp_imports[i].slot == pe->base + slot) break;
            if (i == HLE_COUNT || seen[i] || strcmp(dll, recomp_imports[i].dll) || strcmp(symbol, recomp_imports[i].name))
                stop("generated import mismatch %s!%s slot=0x%" PRIx64, dll, symbol, pe->base + slot);
            sentinel = HLE_SENTINEL(i);
            if (!strcasecmp(dll, "msvcp140.dll")) {
                sentinel = frostpunk_dependencies_export(symbol);
                if (!sentinel) stop("unbound MSVCP export %s", symbol);
            }
            if (!strcasecmp(dll, "bink2w64.dll") && prey_bink_available(NULL)) {
                /* No XAudio2 in the port: Bink's own waveOut driver plays the movie sound
                 * (prey_bink_waveout.c, AAudio). */
                sentinel = prey_bink_export(!strcmp(symbol, "BinkOpenXAudio2") ? "BinkOpenWaveOut" : symbol);
                if (!sentinel) stop("unbound Bink export %s", symbol);
            }
            memcpy(image + slot, &sentinel, 8);
            seen[i] = 1;
            ++imports;
        }
    }
    free(seen);
    if (!terminated || imports != HLE_COUNT) stop("incomplete import table parsed=%zu expected=%u", imports, HLE_COUNT);
    fprintf(stderr, "IMPORTS verified=%zu fail_closed=1\n", imports);
}

static void check_dispatch_table(void) {
    uint32_t cursor = 0;
    size_t bucket;
    for (uint32_t i = 0; i < recomp_dispatch_count; ++i)
        if (!recomp_dispatch_table[i].fn || (i && recomp_dispatch_table[i - 1].va >= recomp_dispatch_table[i].va))
            stop("invalid generated dispatch order");
    while (cursor < recomp_dispatch_count && recomp_dispatch_table[cursor].va < ORIGINAL_BASE) ++cursor;
    for (bucket = 0; bucket <= MAIN_BUCKET_COUNT; ++bucket) {
        uint64_t limit = ORIGINAL_BASE + ((uint64_t)bucket << MAIN_BUCKET_SHIFT);
        while (cursor < recomp_dispatch_count && recomp_dispatch_table[cursor].va < limit &&
               recomp_dispatch_table[cursor].va < ORIGINAL_BASE + IMAGE_BYTES) ++cursor;
        main_bucket_index[bucket] = cursor;
    }
    main_bucket_ready = 1;
}

static void put64(unsigned char *b, size_t off, uint64_t v) { memcpy(b + off, &v, 8); }
static void put32(unsigned char *b, size_t off, uint32_t v) { memcpy(b + off, &v, 4); }

static void process_environment(uint64_t image) {
    memset(guest_peb, 0, sizeof guest_peb);
    memset(process_parameters, 0, sizeof process_parameters);
    put64(guest_peb, 0x10, image);
    put64(guest_peb, 0x20, (uintptr_t)process_parameters);
    put32(guest_peb, 0xb8, (uint32_t)sysconf(_SC_NPROCESSORS_ONLN));
    guest_teb_write(0x40, (uint32_t)getpid(), 8);
    guest_teb_write(0x48, (uint32_t)gettid(), 8);
    guest_teb_write(0x60, (uintptr_t)guest_peb, 8);
    win64_region_add((uintptr_t)guest_teb, sizeof guest_teb, 1);
    win64_region_add((uintptr_t)guest_peb, sizeof guest_peb, 1);
    win64_region_add((uintptr_t)process_parameters, sizeof process_parameters, 1);
}

static void initialize_static_tls(const pe_t *pe, unsigned char *image) {
    uint32_t rva, bytes, zero, alignment_code;
    const unsigned char *tls;
    uint64_t first, last, index, storage;
    size_t total;
    if (pe->directories < 10) return;
    rva = u32(pe->bytes + pe->directory_table + 9 * 8);
    bytes = u32(pe->bytes + pe->directory_table + 9 * 8 + 4);
    if (!rva && !bytes) return;
    if (bytes < 40 || !fits(rva, 40, pe->image_size)) stop("static TLS directory bounds");
    tls = image + rva;
    first = u64(tls);
    last = u64(tls + 8);
    index = u64(tls + 16);
    zero = u32(tls + 32);
    alignment_code = (u32(tls + 36) >> 20) & 15;
    if (first < pe->base || last < first || last - pe->base > pe->image_size ||
        index < pe->base || !fits(index - pe->base, 4, pe->image_size) ||
        last - first > 16 * 1024 * 1024 || zero > 16 * 1024 * 1024 || alignment_code > 5) stop("static TLS geometry");
    total = (size_t)(last - first) + zero;
    storage = win64_alloc(total ? total : 1, 1);
    if (!storage) stop("static TLS allocation");
    memcpy((void *)(uintptr_t)storage, (void *)(uintptr_t)first, (size_t)(last - first));
    memset(static_tls_vector, 0, sizeof static_tls_vector);
    static_tls_vector[0] = storage;
    wr32(index, 0);
    guest_teb_write(0x58, (uintptr_t)static_tls_vector, 8);
    win64_region_add((uintptr_t)static_tls_vector, sizeof static_tls_vector, 1);
    fprintf(stderr, "STATIC_TLS index=0 template=%" PRIu64 " zero=%u\n", last - first, zero);
}

#include "bootstrap_threads.inc"

static void *map_fixed(uint64_t base, size_t bytes) {
#ifndef MAP_FIXED_NOREPLACE
#define MAP_FIXED_NOREPLACE 0x100000
#endif
    void *image = mmap((void *)(uintptr_t)base, bytes, PROT_READ | PROT_WRITE,
                       MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
    if (image == MAP_FAILED)
        image = mmap((void *)(uintptr_t)base, bytes, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (image == MAP_FAILED || (uintptr_t)image != base) {
        if (image != MAP_FAILED) munmap(image, bytes);
        stop("preferred image base occupied errno=%d base=0x%" PRIx64, errno, base);
    }
    return image;
}

static void call_guest(CPU *c, uint64_t target, uint64_t rcx, uint64_t rdx, uint64_t r8, uint64_t r9) {
    uint64_t before = c->rsp;
    push64(c, UINT64_C(0xe5ef0010));
    c->rcx = rcx;
    c->rdx = rdx;
    c->r8 = r8;
    c->r9 = r9;
    dispatch(c, target);
    if (c->rsp != before) stop("guest call stack imbalance target=0x%" PRIx64, target);
}

static int display_target_w, display_target_h;

void prey_note_display_target(int width, int height) {
    if (width <= 0 || height <= 0) return;
    display_target_w = width > height ? width : height;
    display_target_h = width > height ? height : width;
    fprintf(stderr, "PREY_DISPLAY_TARGET %dx%d\n", display_target_w, display_target_h);
}

prey_memory_budget prey_budget;
rdvk_memory_stats prey_gpu_memory;

static int memory_prop(const char *name, int fallback, int minimum) {
    char text[PROP_VALUE_MAX], *end;
    if (!__system_property_get(name, text)) return fallback;
    long n = strtol(text, &end, 10);
    return end != text && !*end && n >= minimum && n <= INT32_MAX ? (int)n : fallback;
}

/* Same first physical device as RDVK. Only probe when RAM alone cannot decide. */
static int integrated_gpu(PFN_vkGetInstanceProcAddr get) {
    VkInstanceCreateInfo ci = {VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    VkInstance instance;
    PFN_vkCreateInstance create = (PFN_vkCreateInstance)get(NULL, "vkCreateInstance");
    if (!create || create(&ci, NULL, &instance) != VK_SUCCESS) return 0;
    PFN_vkEnumeratePhysicalDevices enumerate = (PFN_vkEnumeratePhysicalDevices)get(instance, "vkEnumeratePhysicalDevices");
    PFN_vkGetPhysicalDeviceProperties props = (PFN_vkGetPhysicalDeviceProperties)get(instance, "vkGetPhysicalDeviceProperties");
    PFN_vkDestroyInstance destroy = (PFN_vkDestroyInstance)get(instance, "vkDestroyInstance");
    VkPhysicalDevice device;
    uint32_t count = 1;
    VkPhysicalDeviceProperties p = {0};
    if (enumerate && props && enumerate(instance, &count, &device) >= 0 && count) props(device, &p);
    destroy(instance, NULL);
    return p.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU;
}

static void configure_memory_budget(PFN_vkGetInstanceProcAddr get, int adreno) {
    prey_memory_budget *b = &prey_budget;
    FILE *f = fopen("/proc/meminfo", "r");
    if (f) {
        char line[256];
        while (fgets(line, sizeof line, f) && sscanf(line, "MemTotal: %ld kB", &b->memtotal_kib) != 1) {}
        fclose(f);
    }
    int small = (b->memtotal_kib > 0 && b->memtotal_kib <= PREY_SMALL_RAM_KIB) ||
                (!adreno && integrated_gpu(get));
    b->constrained = memory_prop("debug.prey.low_mem", small, 0) != 0;
    char vram[PROP_VALUE_MAX];
    int heap = __system_property_get("debug.fp.rdvk_vram_mb", vram) && !strcmp(vram, "heap");
    b->dedicated_mb = heap ? 0 : memory_prop("debug.fp.rdvk_vram_mb",
        b->constrained ? PREY_SMALL_DEDICATED_MB : PREY_DEFAULT_DEDICATED_MB, 1);
    b->shared_mb = memory_prop("debug.fp.rdvk_shared_mb", heap ? 0 :
        (b->constrained ? PREY_SMALL_SHARED_MB : PREY_DEFAULT_SHARED_MB), 1);
    b->texture_mb = memory_prop("debug.prey.tex_pool_mb", b->constrained ? PREY_TEXTURE_POOL_MB : 0, 1);
    b->shadow_pool = memory_prop("debug.prey.shadow_pool", b->constrained ? PREY_SHADOW_POOL_PX : 0, 1);
    b->shadow_max = memory_prop("debug.prey.shadow_max", b->constrained ? PREY_SHADOW_MAX_PX : 0, 1);
    b->period_sec = memory_prop("debug.prey.mem_log_sec", PREY_MEM_PERIOD_SEC, 0);
}

/* The launcher's common renderer ids (owner's decision of 24 Nov 2026): vulkan (system driver),
 * vulkan-turnip, vulkan-panvk. Saved choices of older APKs, QA properties and the in-game panel may
 * still hold native_vulkan, dxvk, native_turnip, turnip or panvk; they keep their meaning. */
static const char *prey_renderer(int adreno) {
    const char *mode = getenv("PORT_RENDERER");
    char value[PROP_VALUE_MAX] = {0};
    if (!adreno && access("/dev/mali0", F_OK) == 0 &&
        __system_property_get("debug.prey.mali_driver", value) > 0) {
        if (!strcmp(value, "panvk")) return "vulkan-panvk";
        if (!strcmp(value, "system")) return "vulkan";
    }
    if ((!mode || !*mode) && __system_property_get("debug.prey.renderer", value) > 0) mode = value;
    if (mode && (!strcmp(mode, "vulkan") || !strcmp(mode, "native_vulkan") || !strcmp(mode, "dxvk"))) return "vulkan";
    if (mode && (!strcmp(mode, "vulkan-turnip") || !strcmp(mode, "native_turnip") || !strcmp(mode, "turnip"))) return "vulkan-turnip";
    if (mode && (!strcmp(mode, "vulkan-panvk") || !strcmp(mode, "native_panvk") || !strcmp(mode, "panvk"))) return "vulkan-panvk";
    if (__system_property_get("debug.prey.turnip", value) > 0) {
        if (!strcmp(value, "1")) return "vulkan-turnip";
        if (!strcmp(value, "0")) return "vulkan";
    }
    return adreno ? "vulkan-turnip" : "vulkan";
}

/* The Qualcomm Adreno Vulkan driver (0762.41 on the RMX3851's Adreno 735) hangs the GPU on the first
 * world frames of every level: KGSL kills each world draw after ~270 ms and loses the device after four
 * (debug.prey.rdvk_hunt, 2026-11-20).  The same draws run on Turnip, and DXVK hit the same hang before
 * the native renderer existed. System Vulkan is disabled on Adreno; Turnip is a separate choice.
 * debug.prey.qcom_vulkan=1 keeps the Qualcomm driver for tests. */
int prey_qualcomm_vulkan(void) {
    char value[PROP_VALUE_MAX] = {0};
    if (__system_property_get("ro.hardware.vulkan", value) > 0) return !strcasecmp(value, "adreno");
    return access("/vendor/lib64/hw/vulkan.adreno.so", R_OK) == 0;
}

/* The port's native library folder (extractNativeLibs), without the trailing slash. */
static int prey_library_dir(char *dir, size_t size) {
    Dl_info info = {0};
    if (!dladdr((const void *)&prey_library_dir, &info) || !info.dli_fname) return 0;
    if (snprintf(dir, size, "%s", info.dli_fname) >= (int)size) return 0;
    char *slash = strrchr(dir, '/');
    if (!slash) return 0;
    *slash = 0;
    return 1;
}

#include "prey_kgsl.inc"

/* Adreno number of the loaded Turnip driver ("Turnip Adreno (TM) 650"), 0 = not known. */
static int prey_turnip_model;

/* Which device the loaded custom driver drives: the same loader's instance and physical device
 * (launcher/native/replacements/vulkan_driver.h, as the launcher's probe checks it). */
static int prey_custom_driver_identity(PFN_vkGetInstanceProcAddr get, int panvk, const char *path) {
    const char *tag = panvk ? "PANVK" : "TURNIP";
    PFN_vkCreateInstance create = (PFN_vkCreateInstance)get(NULL, "vkCreateInstance");
    VkApplicationInfo app = {VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.pApplicationName = "Prey driver check";
    app.apiVersion = VK_API_VERSION_1_3;
    VkInstanceCreateInfo ci = {VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    ci.pApplicationInfo = &app;
    VkInstance instance = VK_NULL_HANDLE;
    VkResult result = create ? create(&ci, NULL, &instance) : VK_ERROR_INITIALIZATION_FAILED;
    if (result != VK_SUCCESS) {
        fprintf(stderr, "PREY_%s_FAIL stage=instance result=%d\n", tag, (int)result);
        return 0;
    }
    PFN_vkEnumeratePhysicalDevices enumerate = (PFN_vkEnumeratePhysicalDevices)get(instance, "vkEnumeratePhysicalDevices");
    PFN_vkGetPhysicalDeviceProperties2 properties = (PFN_vkGetPhysicalDeviceProperties2)get(instance, "vkGetPhysicalDeviceProperties2");
    PFN_vkDestroyInstance destroy = (PFN_vkDestroyInstance)get(instance, "vkDestroyInstance");
    uint32_t count = 4;
    VkPhysicalDevice devices[4];
    int ok = 0;
    if (enumerate && properties && enumerate(instance, &count, devices) >= 0) {
        for (uint32_t i = 0; i < count && i < 4; ++i) {
            VkPhysicalDeviceDriverProperties driver = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES};
            VkPhysicalDeviceProperties2 props = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, &driver};
            properties(devices[i], &props);
            const VkPhysicalDeviceProperties p = props.properties;
            fprintf(stderr, "PREY_%s_DEVICE name=%s api=0x%x driver=0x%x vendor=0x%x driver_id=%u\n",
                    tag, p.deviceName, p.apiVersion, p.driverVersion, p.vendorID, (unsigned)driver.driverID);
            const char *model = strstr(p.deviceName, "(TM) ");
            if (!panvk && model) prey_turnip_model = atoi(model + 5);
            if (panvk ? p.vendorID == 0x13b5 && driver.driverID == VK_DRIVER_ID_MESA_PANVK
                      : port_vulkan_is_turnip(&p, driver.driverID)) ok = 1;
        }
    }
    if (destroy) destroy(instance, NULL);
    /* PanVK: the library must be the one mapped, not a system ICD answering under its name. */
    if (ok && panvk && !port_panvk_mapped(path)) {
        fprintf(stderr, "PREY_PANVK_FAIL stage=mapped path=%s\n", path);
        return 0;
    }
    if (!ok) fprintf(stderr, "PREY_%s_FAIL stage=device\n", tag);
    return ok;
}

/* Load the Turnip (Mesa) Vulkan driver through adrenotools instead of the system driver, with the
 * launcher probe's loader (port_open_vulkan_driver): the port's own build (libpurple_turnip.so, the
 * hash-pinned Mr.Purple build used by Frostpunk) or the player's driver that the launcher passes as a
 * full path in PORT_TURNIP_DRIVER. The adrenotools hooks always come from the port's library folder.
 * A failure stops this start without changing drivers. */
static PFN_vkGetInstanceProcAddr prey_open_turnip(void) {
    char dir[1024], bundled[1100], error[512] = {0};
    if (!prey_library_dir(dir, sizeof dir)) {
        fprintf(stderr, "PREY_TURNIP_FAIL stage=dir\n");
        return NULL;
    }
    const char *custom = getenv("PORT_TURNIP_DRIVER");
    int own = custom && custom[0] == '/' && strrchr(custom, '/')[1];
    snprintf(bundled, sizeof bundled, "%s/libpurple_turnip.so", dir);
    fprintf(stderr, "PREY_TURNIP driver=%s\n", own ? custom : bundled);
    PFN_vkGetInstanceProcAddr get = port_open_vulkan_driver(dir, own ? custom : "libpurple_turnip.so", error, sizeof error);
    if (!get) {
        fprintf(stderr, "PREY_TURNIP_FAIL stage=open err=%s\n", error);
        return NULL;
    }
    if (!prey_custom_driver_identity(get, 0, own ? custom : bundled)) return NULL;
    prey_kgsl_install(own ? custom : bundled, prey_turnip_model);
    fprintf(stderr, "PREY_TURNIP active dir=%s\n", dir);
    return get;
}

/* Mesa PanVK for Mali (launcher mode vulkan-panvk): the shared reference build bundled as
 * libvulkan_panfrost.so (launcher/drivers/panvk, SHA-256 pinned by tools/build_android.py) or the
 * player's driver in PORT_PANVK_DRIVER, through the same loader as the probe. A failure stops this start. */
static PFN_vkGetInstanceProcAddr prey_open_panvk(void) {
    char dir[1024], bundled[1100], error[512] = {0};
    if (!prey_library_dir(dir, sizeof dir)) {
        fprintf(stderr, "PREY_PANVK_FAIL stage=dir\n");
        return NULL;
    }
    const char *custom = getenv("PORT_PANVK_DRIVER");
    int own = custom && custom[0] == '/' && strrchr(custom, '/')[1];
    const char *page = port_panvk_page_size_error(!own);
    if (page) {
        fprintf(stderr, "PREY_PANVK_FAIL stage=page %s\n", page);
        return NULL;
    }
    snprintf(bundled, sizeof bundled, "%s/" PORT_PANVK_DRIVER, dir);
    const char *path = own ? custom : bundled;
    if (access(path, R_OK)) {
        fprintf(stderr, "PREY_PANVK_FAIL stage=access path=%s errno=%d\n", path, errno);
        return NULL;
    }
    /* Known PanVK defect from the Frostpunk and The Sims 2 ports: corrupted frames with tiled
     * gralloc buffers on these two devices; the same condition as theirs. */
    char product[PROP_VALUE_MAX] = {0};
    __system_property_get("ro.product.device", product);
    if (!strcmp(product, "TB373FU") || !strcmp(product, "begonia")) {
        setenv("MESA_GRALLOC_LINEAR", "1", 0);
        fprintf(stderr, "PREY_PANVK_GRALLOC_LINEAR device=%s value=%s\n", product, getenv("MESA_GRALLOC_LINEAR"));
    }
    fprintf(stderr, "PREY_PANVK driver=%s\n", path);
    PFN_vkGetInstanceProcAddr get = port_open_vulkan_driver(dir, own ? custom : PORT_PANVK_DRIVER, error, sizeof error);
    if (!get) {
        fprintf(stderr, "PREY_PANVK_FAIL stage=open err=%s\n", error);
        return NULL;
    }
    if (!prey_custom_driver_identity(get, 1, path)) return NULL;
    fprintf(stderr, "PREY_PANVK active dir=%s\n", dir);
    return get;
}

/* CryEngine restores r_Width/r_Height from the profile before creating its first
 * swapchain. A clean profile uses the emulated display, but an existing one can
 * otherwise override the launcher scale. Do not resize the swapchain behind the guest. */
static void prey_profile_resolution(const char *profile, int width, int height) {
    char path[1024], temp[sizeof path + sizeof ".XXXXXX"];
    if (snprintf(path, sizeof path, "%s/Saved Games/Arkane Studios/Prey/game.cfg", profile) >= (int)sizeof path)
        return;
    FILE *input = fopen(path, "r");
    if (!input) {
        if (errno != ENOENT) fprintf(stderr, "PREY_PROFILE_RESOLUTION open failed: %s\n", strerror(errno));
        return;
    }
    snprintf(temp, sizeof temp, "%s.XXXXXX", path);
    int fd = mkstemp(temp);
    FILE *output = fd >= 0 ? fdopen(fd, "w") : NULL;
    if (!output) {
        fprintf(stderr, "PREY_PROFILE_RESOLUTION temp failed: %s\n", strerror(errno));
        if (fd >= 0) { close(fd); unlink(temp); }
        fclose(input);
        return;
    }
    char *line = NULL;
    size_t capacity = 0;
    ssize_t length;
    int changed = 0, ok = 1;
    while ((length = getline(&line, &capacity, input)) >= 0) {
        const char *key = line + strspn(line, " \t");
        int width_key = !strncasecmp(key, "r_Width", 7);
        int height_key = !strncasecmp(key, "r_Height", 8);
        if (width_key || height_key) {
            const char *equals = key + (width_key ? 7 : 8);
            equals += strspn(equals, " \t");
            const int target = width_key ? width : height;
            if (*equals != '=') goto unchanged;
            const char *start = equals + 1 + strspn(equals + 1, " \t");
            char *end;
            long old = strtol(start, &end, 10);
            if (old != target && end > start && (*end == '\0' || strchr(" \t\r\n;", *end))) {
                if (fprintf(output, "%.*s%d%s", (int)(start - line), line, target, end) < 0) ok = 0;
                changed = 1;
                continue;
            }
        }
unchanged:
        if (fwrite(line, 1, (size_t)length, output) != (size_t)length) ok = 0;
    }
    free(line);
    if (!feof(input) || ferror(input)) ok = 0;
    fclose(input);
    if (fclose(output) != 0) ok = 0;
    if (ok && changed && rename(temp, path) == 0) {
        fprintf(stderr, "PREY_PROFILE_RESOLUTION updated %dx%d\n", width, height);
        return;
    }
    if (!ok || changed) fprintf(stderr, "PREY_PROFILE_RESOLUTION could not update profile\n");
    unlink(temp);
}

int prey_android_main(const FrostpunkAndroidHost *host) {
    char dll_path[1024];
    FILE *f;
    long length;
    unsigned char *bytes;
    unsigned char digest[32], hex[65];
    pe_t pe;
    const char *error;
    unsigned char *image;
    size_t page, reserve;
    unsigned char *stack;
    CPU c;
    uint64_t cmdline;
    ANativeWindow *window = NULL;
    uint64_t generation = 0;
    int width = 0, height = 0;
    void *vulkan;
    PFN_vkGetInstanceProcAddr get;
    const unsigned char *entry_main_bytes;
    const win64_environment_entry environment[] = {
        {"USERPROFILE", "C:\\Users\\Android"},
        {"APPDATA", "C:\\PreyProfile\\AppData"},
        {"TEMP", "C:\\PreyProfile\\Temp"},
        {"TMP", "C:\\PreyProfile\\Temp"},
        {"USERNAME", "Android"}
    };
    if (!host || !host->game_path || !host->profile_path) stop("android host paths");
    FrostpunkAndroidHost edition_host = *host;
    edition_host.game_path = prey_edition_prepare_root(host->game_path);
    host = &edition_host;
    /* Renderer source validation must use the same edition root as guest I/O.
     * PORT_PART_GAME remains the launcher's shared ZIP mount root. */
    if (!strcmp(prey_edition_select(), "whiplash"))
        setenv("PREY_ACTIVE_GAME_ROOT", host->game_path, 1);
    prey_edition_load();
    hosted_set_init();
    entry_main_bytes = prey_edition()->entry_prologue;
    if (!host || !host->game_path || !host->profile_path) stop("android host paths");
    fprintf(stderr, "PREY_BOOT game=%s profile=%s\n", host->game_path, host->profile_path);
    if (chdir(host->game_path)) stop("chdir game errno=%d", errno);
    prey_bink_available(host->game_path);
    if (!win64_kernel_configure_roots(host->game_path, host->profile_path)) stop("game/profile roots");
    if (!win64_environment_configure(environment, sizeof environment / sizeof environment[0])) stop("guest environment");
    win64_window_configure(host);
    int last_w = -1, last_h = -1, stable = 0;
    for (int i = 0; i < 50; ++i) {
        if (window) host->release_window(window);
        window = host->acquire_window(host->context, &generation);
        width = 0;
        height = 0;
        if (window) {
            width = prey_render_scaled(ANativeWindow_getWidth(window));
            height = prey_render_scaled(ANativeWindow_getHeight(window));
        }
        int landscape = width > 0 && height > 0 && width >= height;
        int matches = display_target_w <= 0 || (width >= display_target_w - 8 && width <= display_target_w + 8
            && height >= display_target_h - 8 && height <= display_target_h + 8);
        if (landscape && width == last_w && height == last_h) ++stable;
        else stable = 0;
        last_w = width;
        last_h = height;
        if (landscape && matches && stable >= 2) break;
        if (landscape && display_target_w <= 0 && stable >= 2) break;
        usleep(100000);
    }
    /* The player left the app while it started (no surface): wait for the surface instead of
     * stopping the game. */
    for (unsigned waited = 0; (!window || width <= 0 || height <= 0) && !host->is_stopping(host->context); ++waited) {
        if (waited % 100 == 0) fprintf(stderr, "PREY_WINDOW_WAIT boot surface=%dx%d waited_ms=%u\n", width, height, waited * 100u);
        usleep(100000);
        if (window) host->release_window(window);
        window = host->acquire_window(host->context, &generation);
        width = window ? prey_render_scaled(ANativeWindow_getWidth(window)) : 0;
        height = window ? prey_render_scaled(ANativeWindow_getHeight(window)) : 0;
    }
    if (!window || width <= 0 || height <= 0) stop("android window size %dx%d", width, height);
    int adreno = prey_qualcomm_vulkan();
    const char *renderer = prey_renderer(adreno);
    fprintf(stderr, "PREY_RENDERER requested=%s launcher=%d\n", renderer, getenv("PORT_RENDERER") ? 1 : 0);
    /* The launcher's renderer failure policy: a selected driver that does not load stops the start and is
     * reported (the launcher offers the next renderer); the Qualcomm refusal below is the port's policy,
     * shown on the disabled row before any start, not a failure. */
    prey_renderer_failure_init();
    int wants_turnip = !strcmp(renderer, "vulkan-turnip");
    int wants_panvk = !strcmp(renderer, "vulkan-panvk");
    fprintf(stderr, "PREY_RENDERER_CHOICE renderer=%s adreno=%d turnip_compatible=%d\n",
            renderer, adreno, !wants_turnip || adreno);
    if (wants_turnip && !adreno) prey_renderer_failed("Turnip requires an Adreno GPU", 0);
    if (!wants_turnip && !wants_panvk && adreno) {
        char force[PROP_VALUE_MAX] = {0};
        if (__system_property_get("debug.prey.qcom_vulkan", force) > 0 && force[0] == '1') {
            fprintf(stderr, "PREY_QCOM_VULKAN forced by debug.prey.qcom_vulkan=1\n");
        } else {
            stop("Qualcomm system Vulkan is disabled because of GPU hangs; select Vulkan (Turnip) in the launcher");
        }
    }
    /* debug.prey.renderer_fail=1: QA switch, the selected driver counts as not loaded (renderer failure check). */
    char forced_failure[PROP_VALUE_MAX] = {0};
    const int fail_driver = __system_property_get("debug.prey.renderer_fail", forced_failure) > 0 && forced_failure[0] == '1';
    if (fail_driver) fprintf(stderr, "PREY_RENDERER_FAIL_FORCED by debug.prey.renderer_fail=1\n");
    unsetenv("PREY_PANVK_CAN_RETRY");
    int opened_panvk = 0;
    if (wants_turnip) {
        get = fail_driver ? NULL : prey_open_turnip();
        if (!get) prey_renderer_failed(fail_driver ? "Turnip driver refused (debug.prey.renderer_fail=1)"
                                                   : "The selected Turnip driver could not load or is not Turnip (see PREY_TURNIP_FAIL)", 0);
    } else if (wants_panvk) {
        get = fail_driver ? NULL : prey_open_panvk();
        opened_panvk = get != NULL;
        if (!fail_driver && !adreno && access("/dev/mali0", F_OK) == 0) {
            if (get) {
                setenv("PREY_PANVK_CAN_RETRY", "1", 1);
            } else {
                fprintf(stderr, "PREY_PANVK_FALLBACK stage=open_or_probe next=system\n");
                get = port_open_system_vulkan();
                if (!get) prey_renderer_failed("System Vulkan fallback loader unavailable", 0);
            }
        }
        if (!get) prey_renderer_failed(fail_driver ? "PanVK driver refused (debug.prey.renderer_fail=1)"
                                                   : "The selected PanVK driver could not load or is not PanVK (see PREY_PANVK_FAIL)", 0);
    } else {
        vulkan = fail_driver ? NULL : dlopen("libvulkan.so", RTLD_NOW);
        get = vulkan ? (PFN_vkGetInstanceProcAddr)dlsym(vulkan, "vkGetInstanceProcAddr") : NULL;
        if (!get) prey_renderer_failed(fail_driver ? "System Vulkan driver refused (debug.prey.renderer_fail=1)"
                                                   : "The system Vulkan loader (libvulkan.so vkGetInstanceProcAddr) is missing", 0);
    }
    setenv("PREY_ACTIVE_VULKAN_PROVIDER", wants_turnip ? "turnip" : opened_panvk ? "panvk" : "system", 1);
    configure_memory_budget(get, adreno);
    win64_display_configure((uint32_t)width, (uint32_t)height, 60);
    fprintf(stderr, "PREY_DISPLAY %dx%d\n", width, height);

    if (!win64_openal_configure(NULL, host->profile_path)) stop("audio stub configure");
    check_dispatch_table();
    if (snprintf(dll_path, sizeof dll_path, "%s/Binaries/Danielle/x64/Release/PreyDll.dll", host->game_path) >= (int)sizeof dll_path)
        stop("dll path");
    f = fp_data_fopen(dll_path, "rb");
    if (!f) stop("open PreyDll errno=%d", errno);
    if (fseek(f, 0, SEEK_END)) stop("seek PreyDll");
    length = ftell(f);
    if (length <= 0 || (size_t)length > MAX_IMAGE) stop("PreyDll file size");
    rewind(f);
    bytes = malloc((size_t)length);
    if (!bytes || fread(bytes, 1, (size_t)length, f) != (size_t)length) stop("read PreyDll");
    fclose(f);
    sha256(bytes, (size_t)length, digest);
    for (int i = 0; i < 32; ++i) snprintf((char *)hex + i * 2, 3, "%02x", digest[i]);
    fprintf(stderr, "PREY_MODULE_SHA256 %s\n", hex);
    if (strcmp((char *)hex, prey_edition()->dll_sha256)) stop("PreyDll hash does not match selected edition");
    error = parse_pe(bytes, (size_t)length, &pe);
    if (error) stop("PE validation: %s", error);
    if (pe.base != ORIGINAL_BASE || pe.entry != DLL_ENTRY_RVA || pe.image_size != IMAGE_BYTES)
        stop("unexpected PreyDll geometry base=0x%" PRIx64 " entry=0x%x size=0x%x", pe.base, pe.entry, pe.image_size);
    image = map_fixed(pe.base, pe.image_size);
    memcpy(image, bytes, pe.headers);
    for (unsigned i = 0; i < pe.sections; ++i) {
        const unsigned char *s = bytes + pe.section_table + i * 40;
        uint32_t raw_size = u32(s + 16);
        if (raw_size) memcpy(image + u32(s + 12), bytes + u32(s + 20), raw_size);
    }
    if (memcmp(image + (ENTRY_MAIN - ORIGINAL_BASE), entry_main_bytes, prey_edition()->entry_prologue_bytes)) stop("EntryMain prologue mismatch");
    extern void prey_ui_init(void);
    prey_ui_init();
    extern void prey_ui_glyph_init(void);
    prey_ui_glyph_init();
    extern void prey_android_enable_force_feedback(const char *);
    prey_profile_resolution(host->profile_path, width, height);
    prey_android_enable_force_feedback(host->profile_path);
    patch_imports(&pe, image);
    if (!mapped_nx(image, pe.image_size)) stop("image NX verification failed");
    if (!win64_math_init(image, pe.image_size)) fprintf(stderr, "PREY_MATH_INIT frostpunk_opcode_absent=1\n");
    if (!win64_rtti_init(image, pe.image_size)) stop("RTTI init");
    page = (size_t)sysconf(_SC_PAGESIZE);
    reserve = STACK_BYTES + 2 * page;
    stack = mmap(NULL, reserve, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (stack == MAP_FAILED || mprotect(stack + page, STACK_BYTES, PROT_READ | PROT_WRITE)) stop("guest stack mapping");
    stack_lo = (uint64_t)(uintptr_t)(stack + page);
    stack_hi = stack_lo + STACK_BYTES;
    memset(guest_teb, 0, sizeof guest_teb);
    memset(teb_known, 0, sizeof teb_known);
    guest_teb_write(0x08, stack_hi, 8);
    guest_teb_write(0x10, stack_lo, 8);
    guest_teb_write(0x30, (uint64_t)(uintptr_t)guest_teb, 8);
    memset(&c, 0, sizeof c);
    c.rsp = (stack_hi - 0x40) & ~UINT64_C(15);
    c.mxcsr = 0x1f80;
    g_image_delta = 0;
    es3_eh_image_base = pe.base;
    es3_eh_thread_reset();
    win64_init(pe.base, pe.image_size, stack_lo, STACK_BYTES);
    process_environment(pe.base);
    bootstrap_threads_install(&pe, image);
    initialize_static_tls(&pe, image);
    if (!win64_shell_provision()) stop("shell folders error=%u", win64_get_error());
    free(bytes);
    pe.bytes = NULL;
    frostpunk_dependencies_init(&c);
    prey_bink_init(&c);
    fprintf(stderr, "PREY_DLLMAIN\n");
    call_guest(&c, pe.base + pe.entry, pe.base, 1, 0, 0);
    fprintf(stderr, "PREY_DLLMAIN_RETURNED rax=0x%" PRIx64 "\n", c.rax);
    if (!c.rax) stop("DllMain returned FALSE");
    bootstrap_threads_process_attached(&c);
    cmdline = win64_alloc(256, 1);
    if (!cmdline) stop("command line");
    win64_region_add(cmdline, 256, 1);
    if (!prey_edition_is_base()) strcpy((char *)(uintptr_t)cmdline, "-loadFrom=Whiplash -dlc=865670 -skipArkIntro");
    dispatch_budget = 0;
    trace_calls = getenv("PREY_TRACE") && !strcmp(getenv("PREY_TRACE"), "1");
    {
        char value[PROP_VALUE_MAX] = {0};
        recent_on = (getenv("PREY_RECENT") && !strcmp(getenv("PREY_RECENT"), "1")) ||
                    (__system_property_get("debug.prey.recent", value) > 0 && value[0] == '1');
        value[0] = 0;
        import_stats_on = __system_property_get("debug.prey.importstats", value) > 0 && value[0] == '1';
    }
    win64_kernel_mutex_self_test();
    win64_kernel_crt_stat_self_test();
    win64_kernel_copy_self_test();
    win64_kernel_overlapped_self_test();
    win64_stdio_fopen_self_test();
    win64_stdio_wide_self_test();
    win64_wide_stdio_self_test();
    win64_window_ansi_self_test();
    win64_threads_name_self_test();
    win64_thread_id_self_test();
    win64_system_affinity_self_test();
    win64_identity_security_self_test();
    win64_identity_crypt_self_test();
    win64_time_self_test();
    win64_shell_saved_games_self_test();
    win64_path_chain_self_test();
    win64_kernel_filetime_self_test();
    win64_kernel_iocp_self_test();
    win64_kernel_attr_self_test();
    win64_utility_integer_self_test();
    win64_utility_fp_self_test();
    prey_switch_tail_self_test();
    if (prey_edition_is_base()) {
    prey_jmp_thunk_self_test();
    prey_this_thunk_self_test();
    prey_this_zero_self_test();
    prey_add_rcx_self_test();
    prey_dec_ret_self_test();
    prey_http_body_self_test();
    prey_half_tick_self_test();
    prey_vt_jmp_self_test();
    prey_r8_slot_self_test();
    }
    win64_shader_self_test();
    prey_fence_self_test();
    prey_sqrtpd_self_test();
    prey_haddps_self_test();
    prey_atan2_self_test();
    win64_string_span_self_test();
    win64_convert_self_test();
    prey_version_self_test();
    prey_wsa_self_test();
    prey_volume_self_test();
    prey_wow64_self_test();
    win64_identity_user_self_test();
    prey_locale_self_test();
    win64_display_self_test();
    win64_com_self_test();
    win64_module_ex_self_test();
    win64_steam_self_test();
    prey_profile_self_test();
    prey_wide_self_test();
    win64_math_isnan_self_test();
    prey_fault_install();
    /* RDVK chains to the guest fault handler, so register it afterwards. */
    if (!prey_rdvk_configure(get, (uint32_t)width, (uint32_t)height)) prey_renderer_failed("The native Vulkan renderer libprey_rdvk.so is missing or declined", 0);
    win64_threads_watch_spins();
    fprintf(stderr, "PREY_ENTRY_ENTER target=0x%" PRIx64 "\n", ENTRY_MAIN);
    prey_port_enter_game_thread();
    call_guest(&c, ENTRY_MAIN, pe.base, 0, cmdline, 1);
    fprintf(stderr, "PREY_ENTRY_RETURNED rax=0x%" PRIx64 "\n", c.rax);
    return (int)c.rax;
}
