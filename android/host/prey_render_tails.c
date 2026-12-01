/* The render walk at 0x181055390..0x1810554A6 was split into live entries
 * that tail-call each other once per element. Each hop allocates dispatch's
 * frame, so a long batch overflows RenderThread. One body turns those edges
 * into gotos. Calls to 0x1800A8C70, 0x181039020, and 0x181055550 stay real.
 * The epilogue 0x18105549D stays the lifted function. */
#include "win64.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int render_log;
static unsigned render_edges;

static void render_edge(void) {
    if (++render_edges <= 0x8000000u) return;
    fprintf(stderr, "STOP render tail edges=%u\n", render_edges);
    fflush(stderr);
    _Exit(73);
}

void prey_render_tail(CPU *c) {
    static unsigned n;
    if (render_log && n < 4) {
        ++n;
        fprintf(stderr, "PREY_RENDER_TAIL rip=0x%" PRIx64 " ebp=0x%" PRIx64 "\n", c->rip, c->rbp & 0xffffffffu);
    }
    switch (c->rip) {
    case 0x181055390ull: goto L_000181055390;
    case 0x1810553C0ull: goto L_0001810553C0;
    case 0x181055431ull: goto L_000181055431;
    case 0x181055439ull: goto L_000181055439;
    case 0x181055469ull: goto L_000181055469;
    case 0x1810554A6ull: goto L_0001810554A6;
    default:
        fprintf(stderr, "STOP render tail rip=0x%" PRIx64 "\n", c->rip);
        fflush(stderr);
        _Exit(73);
    }

L_000181055390:
    c->rip = 0x181055390ull;
    SET64(c->rax, rd64((c->rbx)));
    SET32(c->rbp, R32(c->r9));
    SET32(c->r10, rd32((c->rcx + c->rax * 1)));
    SET64(c->r10, op_shl(c, c->r10, 0x4u, 8));
    SET64(c->r10, flags_add(c, c->r10, rd64((c->r13 + 0x70ull)), 8));
    wr64((c->rsp + 0x38ull), (uint64_t)(c->r10));
    flags_logicz(c, R32(c->rdx) & R32(c->rdx), 4);
    if (c->zf) goto L_000181055469;
    SET64(c->r14, c->r9);
    SET64(c->r12, c->r9);
L_0001810553C0:
    c->rip = 0x1810553C0ull;
    SET64(c->rdx, rd64((c->rsi)));
    SET64(c->rdi, rd64((c->r13 + 0x70ull)));
    SET64(c->rdi, flags_add(c, c->rdi, c->r12, 8));
    flags_sub(c, rd8((c->rdx + c->r14 * 1)), 0x0u, 1);
    if (!c->zf) goto L_000181055439;
    SET32(c->rcx, rd32((c->rdi + 0xCull)));
    SET32(c->rax, (c->rcx + (int64_t)(-2)));
    flags_sub(c, R32(c->rax), 0x1u, 4);
    if ((c->cf || c->zf)) goto L_0001810554A6;
    flags_sub(c, R32(c->rcx), 0x4u, 4);
    if (!c->zf) goto L_000181055439;
    wr8((c->rdx + c->r14 * 1), (uint8_t)(0x1u));
    SET32(c->rsi, rd32((c->rbx + 0x8ull)));
    SET32(c->rdi, (c->rsi + 0x1ull));
    flags_sub(c, R32(c->rdi), rd32((c->rbx + 0xCull)), 4);
    if ((c->cf || c->zf)) goto L_000181055428;
    SET32(c->rax, R32(c->rdi));
    SET32(c->rcx, (c->rdi + 0xAull));
    SET32(c->rax, op_shr(c, R32(c->rax), 0x1u, 4));
    SET32(c->rcx, flags_add(c, R32(c->rcx), R32(c->rax), 4));
    wr32((c->rbx + 0xCull), (uint32_t)(R32(c->rcx)));
    if (!c->zf) goto L_000181055408;
    wr64((c->rbx), (uint64_t)(c->r9));
    goto L_000181055428;
L_000181055408:
    c->rip = 0x181055408ull;
    SET32(c->rdx, R32(c->rcx));
    SET64(c->rcx, rd64((c->rbx)));
    wr32((c->rsp + 0x20ull), (uint32_t)(R32(c->r9)));
    SET32(c->r9, 0x10u);
    SET64(c->rdx, op_shl(c, c->rdx, 0x2u, 8));
    SET32(c->r8, (c->r9 + (int64_t)(-12)));
    push64(c, 0x181055425ull); dispatch(c, 0x1800A8C70ull); c->rip = 0x181055425ull;
    wr64((c->rbx), (uint64_t)(c->rax));
L_000181055428:
    c->rip = 0x181055428ull;
    SET64(c->rax, rd64((c->rbx)));
    wr32((c->rbx + 0x8ull), (uint32_t)(R32(c->rdi)));
    wr32((c->rax + c->rsi * 4), (uint32_t)(R32(c->rbp)));
L_000181055431:
    c->rip = 0x181055431ull;
    SET64(c->rsi, rd64((c->rsp + 0xA0ull)));
L_000181055439:
    c->rip = 0x181055439ull;
    SET32(c->rdx, rd32((c->rsp + 0x98ull)));
    SET32(c->rbp, flags_incs(c, R32(c->rbp), 4));
    SET64(c->r10, rd64((c->rsp + 0x38ull)));
    SET64(c->r14, flags_incs(c, c->r14, 8));
    SET64(c->r12, flags_add(c, c->r12, 0x10ull, 8));
    SET32(c->r9, 0x0u);
    flags_sub(c, R32(c->rbp), R32(c->rdx), 4);
    if (c->cf) { render_edge(); goto L_0001810553C0; }
    SET64(c->rcx, rd64((c->rsp + 0xA8ull)));
    SET64(c->r8, rd64((c->rsp + 0x30ull)));
L_000181055469:
    c->rip = 0x181055469ull;
    SET64(c->rcx, flags_add(c, c->rcx, 0x4ull, 8));
    SET64(c->r8, flags_sub(c, c->r8, 0x1ull, 8));
    wr64((c->rsp + 0xA8ull), (uint64_t)(c->rcx));
    wr64((c->rsp + 0x30ull), (uint64_t)(c->r8));
    if (!c->zf) { render_edge(); goto L_000181055390; }
    SET64(c->r15, rd64((c->rsp + 0x48ull)));
    SET64(c->r14, rd64((c->rsp + 0x50ull)));
    SET64(c->r12, rd64((c->rsp + 0x58ull)));
    SET64(c->rdi, rd64((c->rsp + 0x60ull)));
    SET64(c->rbp, rd64((c->rsp + 0x68ull)));
    dispatch(c, 0x18105549Dull);
    return;

L_0001810554A6:
    c->rip = 0x1810554A6ull;
    SET32(c->r9, rd32((c->rdi + 0x8ull)));
    SET64(c->rcx, c->r13);
    SET32(c->r8, rd32((c->r10 + 0x4ull)));
    SET32(c->rdx, rd32((c->r10)));
    push64(c, 0x1810554B9ull); dispatch(c, 0x181039020ull); c->rip = 0x1810554B9ull;
    flags_logicz(c, R32(c->rax) & R32(c->rax), 4);
    if (c->sf) goto L_000181055439;
    SET64(c->rax, rd64((c->rsi)));
    wr8((c->r14 + c->rax * 1), (uint8_t)(0x1u));
    SET32(c->r15, rd32((c->rbx + 0x8ull)));
    SET32(c->rsi, (c->r15 + 0x1ull));
    flags_sub(c, R32(c->rsi), rd32((c->rbx + 0xCull)), 4);
    if ((c->cf || c->zf)) goto L_000181055510;
    SET32(c->rax, R32(c->rsi));
    SET32(c->rcx, (c->rsi + 0xAull));
    SET32(c->rax, op_shr(c, R32(c->rax), 0x1u, 4));
    SET32(c->rcx, flags_add(c, R32(c->rcx), R32(c->rax), 4));
    wr32((c->rbx + 0xCull), (uint32_t)(R32(c->rcx)));
    if (!c->zf) goto L_0001810554ED;
    wr64((c->rbx), (uint64_t)(0x0ull));
    goto L_000181055510;
L_0001810554ED:
    c->rip = 0x1810554EDull;
    SET32(c->rdx, R32(c->rcx));
    SET32(c->r9, 0x10u);
    SET64(c->rcx, rd64((c->rbx)));
    SET64(c->rdx, op_shl(c, c->rdx, 0x2u, 8));
    wr32((c->rsp + 0x20ull), (uint32_t)(0x0u));
    SET32(c->r8, (c->r9 + (int64_t)(-12)));
    push64(c, 0x18105550Dull); dispatch(c, 0x1800A8C70ull); c->rip = 0x18105550Dull;
    wr64((c->rbx), (uint64_t)(c->rax));
L_000181055510:
    c->rip = 0x181055510ull;
    SET64(c->rax, rd64((c->rbx)));
    wr32((c->rbx + 0x8ull), (uint32_t)(R32(c->rsi)));
    wr32((c->rax + c->r15 * 4), (uint32_t)(R32(c->rbp)));
    flags_sub(c, rd32((c->rdi + 0xCull)), 0x2u, 4);
    if (!c->zf) goto L_000181055431;
    SET64(c->rsi, rd64((c->rsp + 0xA0ull)));
    SET64(c->r8, c->rdi);
    SET64(c->rcx, rd64((c->rsp + 0x90ull)));
    SET64(c->r9, c->rsi);
    SET64(c->rdx, c->r13);
    wr64((c->rsp + 0x20ull), (uint64_t)(c->rbx));
    push64(c, 0x181055547ull); dispatch(c, 0x181055550ull); c->rip = 0x181055547ull;
    goto L_000181055439;
}

void prey_render_tail_self_test(void) {
    enum { N = 4096 };
    CPU cpu;
    uint64_t stack[48];
    uint64_t rsp0;
    uint64_t bytes_cell;
    uint64_t object[16];
    uint64_t header[2];
    uint8_t *bytes = calloc(N, 1);
    uint8_t *slots = calloc((size_t)N * 16u, 1);
    uint32_t *elems = calloc(N + 8u, sizeof *elems);
    unsigned i;
    int values = 1;
    int hot;
    if (!bytes || !slots || !elems) {
        fprintf(stderr, "STOP render tail alloc\n");
        fflush(stderr);
        _Exit(73);
    }
    memset(&cpu, 0, sizeof cpu);
    memset(stack, 0, sizeof stack);
    memset(object, 0, sizeof object);
    for (i = 0; i < N; ++i) wr32((uint64_t)(uintptr_t)slots + (uint64_t)i * 16u + 0xCull, 4u);
    wr64((uint64_t)(uintptr_t)header, (uint64_t)(uintptr_t)elems);
    wr32((uint64_t)(uintptr_t)header + 8u, 0u);
    wr32((uint64_t)(uintptr_t)header + 0xCu, N + 8u);
    wr64((uint64_t)(uintptr_t)object + 0x70u, (uint64_t)(uintptr_t)slots);
    bytes_cell = (uint64_t)(uintptr_t)bytes;
    cpu.rsp = (uint64_t)(uintptr_t)&stack[4];
    rsp0 = cpu.rsp;
    wr64(cpu.rsp + 0x30ull, 1u);
    wr64(cpu.rsp + 0x38ull, 0u);
    wr64(cpu.rsp + 0x48ull, 0x15u);
    wr64(cpu.rsp + 0x50ull, 0x14u);
    wr64(cpu.rsp + 0x58ull, 0x12u);
    wr64(cpu.rsp + 0x60ull, 0xD1u);
    wr64(cpu.rsp + 0x68ull, 0xBBu);
    wr64(cpu.rsp + 0x70ull, 0x13u);
    wr64(cpu.rsp + 0x78ull, 0x51u);
    wr64(cpu.rsp + 0x80ull, 0xB0u);
    wr64(cpu.rsp + 0x88ull, 0x1810554A5ull);
    wr32(cpu.rsp + 0x98ull, N);
    wr64(cpu.rsp + 0xA0ull, (uint64_t)(uintptr_t)&bytes_cell);
    wr64(cpu.rsp + 0xA8ull, 0x20u);
    cpu.rsi = (uint64_t)(uintptr_t)&bytes_cell;
    cpu.r13 = (uint64_t)(uintptr_t)object;
    cpu.rbx = (uint64_t)(uintptr_t)header;
    cpu.r14 = 0;
    cpu.r12 = 0;
    cpu.rbp = 0;
    render_edges = 0;
    dispatch(&cpu, 0x1810553C0ull);
    for (i = 0; i < N; ++i) if (bytes[i] != 1 || elems[i] != i) values = 0;
    if (!values || rd32((uint64_t)(uintptr_t)header + 8u) != N || render_edges != N - 1u
        || cpu.rsp != rsp0 + 0x90ull || cpu.r13 != 0x13u || cpu.rsi != 0x51u || cpu.rbx != 0xB0u
        || cpu.rbp != 0xBBu || cpu.r14 != 0x14u || cpu.r12 != 0x12u || cpu.rdi != 0xD1u || cpu.r15 != 0x15u) {
        fprintf(stderr, "RENDER edges=%u count=%u byte0=%u elem0=%u rsp=0x%" PRIx64 "\n",
                render_edges, rd32((uint64_t)(uintptr_t)header + 8u), bytes[0], elems[0], cpu.rsp - rsp0);
        fprintf(stderr, "STOP render tail zero\n");
        fflush(stderr);
        _Exit(73);
    }
    memset(bytes, 1, N);
    memset(&cpu, 0, sizeof cpu);
    cpu.rsp = rsp0;
    wr64(cpu.rsp + 0x30ull, 1u);
    wr64(cpu.rsp + 0x48ull, 0x15u);
    wr64(cpu.rsp + 0x50ull, 0x14u);
    wr64(cpu.rsp + 0x58ull, 0x12u);
    wr64(cpu.rsp + 0x60ull, 0xD1u);
    wr64(cpu.rsp + 0x68ull, 0xBBu);
    wr64(cpu.rsp + 0x70ull, 0x13u);
    wr64(cpu.rsp + 0x78ull, 0x51u);
    wr64(cpu.rsp + 0x80ull, 0xB0u);
    wr32(cpu.rsp + 0x98ull, N);
    wr64(cpu.rsp + 0xA8ull, 0x20u);
    cpu.rsi = (uint64_t)(uintptr_t)&bytes_cell;
    cpu.r13 = (uint64_t)(uintptr_t)object;
    cpu.rbx = (uint64_t)(uintptr_t)header;
    render_edges = 0;
    dispatch(&cpu, 0x181055439ull);
    hot = render_edges == N - 1u && cpu.rsp == rsp0 + 0x90ull && cpu.rbx == 0xB0u && bytes[0] == 1 && bytes[N - 1] == 1;
    free(bytes);
    free(slots);
    free(elems);
    if (!hot) {
        fprintf(stderr, "STOP render tail hot edges=%u rsp=0x%" PRIx64 "\n", render_edges, cpu.rsp - rsp0);
        fflush(stderr);
        _Exit(73);
    }
    render_log = 1;
    fprintf(stderr, "PREY_RENDER_SELF_TEST zero=%u hot=%u epilogue=1 passed\n", N, N);
}
