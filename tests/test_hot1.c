/* Standalone host/ARM oracle and benchmark. Proprietary bodies are supplied by
 * test_hot1.py into a scratch directory, never committed into this fixture. */
#include "prey_edition.h"
#include <inttypes.h>
#include <stdio.h>
#include <time.h>

int prey_is_whiplash;
const PreyEditionDesc *prey_active_edition;
extern PreyGuestFn oracle_lookup(uint64_t);
extern void oracle_init(const char *);
static uint32_t test_rng = 1;
static uint32_t test_next(void) {
    test_rng ^= test_rng << 13; test_rng ^= test_rng >> 17; test_rng ^= test_rng << 5;
    return test_rng;
}
static _Thread_local int voxel_test_mode;
#include "prey_native_hot.inc"
#include "prey_native_hot_tests.inc"

static double seconds(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + t.tv_nsec * 1e-9;
}
static void bench(unsigned kind) {
    _Alignas(16) uint8_t stack[8192] = {0};
    float dsp[96] = {0}, samples[1024] = {0};
    struct {
        float bounds[12]; int32_t dims[3];
        float vertices[3][3]; uint64_t dest[12], columns[64], spans[64][2];
    } f = {0};
    for (unsigned a = 0; a < 3; ++a) {
        f.bounds[a+3] = 8; f.bounds[a+6] = f.bounds[a+9] = 1; f.dims[a] = 8;
        for (unsigned k = 0; k < 3; ++k) f.vertices[k][a] = k == a ? 7.5f : 0.125f;
    }
    f.dest[0] = 8; f.dest[3] = (uintptr_t)f.columns;
    for (unsigned j = 0; j < 64; ++j) {
        f.columns[j] = (uintptr_t)f.spans[j];
        f.spans[j][0] = 511u << 13;
    }
    unsigned iterations = kind == 2 ? 20000 : kind == 1 ? 30000 : 1000000;
#ifdef __aarch64__
    iterations /= 8;
#endif
    double elapsed[2];
    for (unsigned run = 0; run < 2; ++run) {
        for (unsigned j = 0; j < 96; ++j) dsp[j] = (float)((int)(j%5)-2)/64.0f;
        for (unsigned j = 0; j < 1024; ++j) samples[j] = (float)(j%13)/16.0f;
        PreyGuestFn ref = hot_raw(kind == 2 ? HOT_DSP_ENTRY : kind == 1 ? HOT_VOXEL_ENTRY : HOT_SPAN_ENTRY);
        PreyGuestFn native = kind == 2 ? hot_dsp : kind == 1 ? hot_voxel : hot_span;
        double start = seconds();
        for (unsigned i = 0; i < iterations; ++i) {
            CPU c = {0}; c.rsp = (uintptr_t)stack+8000;
            if (kind == 2) {
                c.rcx = (uintptr_t)dsp; c.rdx = (uintptr_t)samples;
                c.r8 = (uintptr_t)(samples+512); c.r9 = 512;
            } else if (kind == 1) {
                c.rcx = (uintptr_t)f.bounds; c.rdx = (uintptr_t)f.vertices[0];
                c.r8 = (uintptr_t)f.vertices[1]; c.r9 = (uintptr_t)f.vertices[2];
                wr64(c.rsp+0x28, (uintptr_t)f.dest);
            } else {
                c.rcx = (uintptr_t)f.dest; c.rdx = 0; c.r8 = 0; c.r9 = 16;
                wr8(c.rsp+0x28, 0);
            }
            (run ? native : ref)(&c);
        }
        elapsed[run] = seconds()-start;
    }
    printf("HOT1_BENCH edition=%s kind=%u iterations=%u oracle_ms=%.3f native_ms=%.3f speedup=%.3f\n",
           prey_is_whiplash ? "whiplash" : "base", kind, iterations,
           elapsed[0]*1000, elapsed[1]*1000, elapsed[0]/elapsed[1]);
}
int main(int argc, char **argv) {
    if (argc != 3) return 2;
    prey_is_whiplash = atoi(argv[1]);
    static PreyEditionDesc desc;
    desc.lookup_original = oracle_lookup; prey_active_edition = &desc;
    oracle_init(argv[2]);
    if (hot_self_test() != 7) return 1;
    for (unsigned kind = 0; kind < 4; ++kind)
        for (unsigned i = 96; i < 384; ++i)
            if (!hot_test_case(kind, i)) return 1;
    puts("HOT1_ORACLE_OK all memory, stack, GP registers, XMM4-15 voxel / XMM0-15 span+DSP; flags excluded per localflags ABI");
    for (unsigned kind = 0; kind < 3; ++kind) bench(kind);
    return 0;
}
