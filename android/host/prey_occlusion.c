/* Common host probes can inspect either edition; lifted units bind constants. */
#define PREY_ZBUF_DYNAMIC 1
#include "prey_edition.h"
#include <inttypes.h>
#include <stdio.h>
#include <string.h>
uint64_t prey_zbuf_bounds[5];
const uint32_t occl_dim[4] = {
    0x43800000u, 0x43000000u, 0x43800000u, 0x43000000u
};
#define occl_grid_va (prey_edition()->addresses.occlusion_grid)
#define occl_obj_va (prey_edition()->addresses.occlusion_object)
static unsigned occl_logs;
static int occl_grid_filled;
int occl_quiet;
volatile int prey_occl_depth;
static unsigned occl_oob_logs;

/* A span whose end is the setup's "invalid vertex" marker (the cvttps2dq result OR-ed with an
 * all-ones w <= 0 mask: 0xFFFF in 16 bits) never ends: X steps by 4 up to 0xFFFC and wraps, so the
 * row walks off the grid until it reaches unmapped memory (c1-162 at 0x1864B0000, c1-164 at the
 * widened guard end 0x19245AF00).  At the first access past the grid the guard ends the span: the
 * bounds this loop compares with are set to 0, so the inner loop (X < end) and the row loop
 * (Y < end) both stop after the current iteration, whose read was far-Z and whose write was
 * skipped.  BF20/C9F0 compare ax with r9w and r8w with bx (reloaded per triangle from its record);
 * CD90 compares eax with r11d and r10d (loaded once per box, dead after the loops).  The coverage
 * buffer only misses that invalid primitive. */
static unsigned occl_stops;
void prey_occl_note(uint64_t addr) {
    unsigned n;
    CPU *c = prey_cpu;
    if (c) {
        if (c->rip == prey_zbuf_bounds[4]) {
            c->r11 &= ~UINT64_C(0xFFFFFFFF);
            c->r10 &= ~UINT64_C(0xFFFFFFFF);
        } else {
            c->r9 &= ~UINT64_C(0xFFFF);
            c->rbx &= ~UINT64_C(0xFFFF);
        }
        n = __atomic_add_fetch(&occl_stops, 1u, __ATOMIC_RELAXED);
        if (!occl_quiet && (n <= 4 || (n & (n - 1)) == 0))
            fprintf(stderr, "PREY_OCCL_STOP n=%u addr=0x%" PRIx64 " rip=0x%" PRIx64 "\n", n, addr, c->rip);
    }
    if (occl_quiet) return;
    n = occl_oob_logs;
    if (n >= 4) return;
    occl_oob_logs = n + 1;
    fprintf(stderr, "PREY_OCCL_OOB addr=0x%" PRIx64 " rip=0x%" PRIx64 "\n",
            addr, prey_cpu ? prey_cpu->rip : 0);
}

void occl_prepare(CPU *c) {
    uint64_t obj = c->rcx;
    uint32_t hdr[4];
    uint64_t grid;
    int differ;
    int filled = 0;
    if (!obj) return;
    memcpy(hdr, (const void *)(uintptr_t)obj, sizeof hdr);
    differ = memcmp(hdr, occl_dim, sizeof hdr) != 0;
    grid = rd64(obj + 0x68ull);
    if (!grid) {
        grid = occl_grid_va;
        wr64(obj + 0x68ull, grid);
    }
    if (!occl_grid_filled && grid == occl_grid_va) {
        if (rd32(grid) == 0) {
            uint32_t i;
            for (i = 0; i < 0x8000u; ++i)
                wr32(grid + (uint64_t)i * 4u, 0x501502F9u);
            filled = 1;
        }
        occl_grid_filled = 1;
    }
    if (differ)
        memcpy((void *)(uintptr_t)obj, occl_dim, sizeof occl_dim);
    if (!occl_quiet && obj == occl_obj_va && occl_logs < 4) {
        ++occl_logs;
        fprintf(stderr,
                "PREY_OCCL obj=0x%" PRIx64
                " hdr=%08" PRIx32 " %08" PRIx32 " %08" PRIx32 " %08" PRIx32
                " grid=0x%" PRIx64 " differ=%d fill=%d\n",
                obj, hdr[0], hdr[1], hdr[2], hdr[3], grid, differ, filled);
    }
}


void prey_occlusion_configure(void) {
    const PreyEditionAddresses *a=&prey_edition()->addresses;
    prey_zbuf_bounds[0]=a->occlusion_grid+0x20000;
    prey_zbuf_bounds[1]=a->occlusion_grid+0x10000000;
    prey_zbuf_bounds[2]=a->occlusion_paint_first;
    prey_zbuf_bounds[3]=a->occlusion_paint_second;
    prey_zbuf_bounds[4]=a->occlusion_paint_box;
}
static void occlusion_call(CPU *c, uint64_t pc) {
    occl_prepare(c);
    __atomic_add_fetch(&prey_occl_depth,1,__ATOMIC_RELAXED);
    prey_edition_original(pc)(c);
    __atomic_sub_fetch(&prey_occl_depth,1,__ATOMIC_RELAXED);
}
void prey_occlusion_first(CPU *c) { occlusion_call(c,prey_edition()->addresses.occlusion_first); }
void prey_occlusion_second(CPU *c) { occlusion_call(c,prey_edition()->addresses.occlusion_second); }
