/* Jump-table slot 5 at 0x181898DE4. The lift left this body after a return
 * inside L_000181898DBC, so the compiler deleted it. The table at
 * 0x181898FB0 reaches it with `jmp rcx`. The shared tail 0x181898D8F stays
 * the lifted function. */
#include "win64.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>

void prey_char_case(CPU *c) {
    static unsigned n;
    if (n < 4) {
        ++n;
        fprintf(stderr, "PREY_CHAR_CASE rip=0x%" PRIx64 " edi=0x%" PRIx64 "\n", c->rip, c->rdi & 0xffffffffu);
    }
    if (c->rip != 0x181898DE4ull) {
        fprintf(stderr, "STOP char case rip=0x%" PRIx64 "\n", c->rip);
        fflush(stderr);
        _Exit(73);
    }
    c->rip = 0x181898DE4ull;
    SET64(c->rax, rd64(c->rbx));
    SET64(c->rcx, c->rbx);
    { uint64_t _ct = rd64(c->rax + 0xE0ull); push64(c, 0x181898DF0ull); dispatch(c, _ct); }
    c->rip = 0x181898DF0ull;
    SET64(c->rcx, rd64(c->rax + 0xF0ull));
    flags_sub(c, rd8(c->rcx + 0x558ull), 0x1u, 1);
    if (!c->zf) { dispatch(c, 0x181898D8Full); return; }
    SET64(c->rax, rd64(c->rbx));
    SET64(c->rcx, c->rbx);
    { uint64_t _ct = rd64(c->rax + 0xE0ull); push64(c, 0x181898E0Cull); dispatch(c, _ct); }
    c->rip = 0x181898E0Cull;
    SET64(c->rdx, c->rax);
    SET64(c->rcx, c->rsi);
    push64(c, 0x181898E17ull); dispatch(c, 0x18186F580ull); c->rip = 0x181898E17ull;
    SET32(c->rax, rd8(c->rsi));
    c->xmm[7] = c->xmm[0];
    flags_logicz(c, R8L(c->rax) & R8L(c->rax), 1);
    if (c->zf) { dispatch(c, 0x181898D8Full); return; }
    flags_sub(c, R8L(c->rax), 0xAu, 1);
    if (c->zf) { dispatch(c, 0x181898D8Full); return; }
    push64(c, 0x181898E32ull); dispatch(c, 0x181871ED0ull); c->rip = 0x181898E32ull;
    flags_logicz(c, R8L(c->rax) & R8L(c->rax), 1);
    if (!c->zf) { dispatch(c, 0x181898D8Full); return; }
    SET64(c->rcx, c->rbx);
    push64(c, 0x181898E42ull); dispatch(c, 0x181895420ull); c->rip = 0x181898E42ull;
    sse_load_sd(&c->xmm[6], rdsd(0x181EAD920ull));
    c->xmm[0] = c->xmm[7];
    c->xmm[1] = c->xmm[6];
    push64(c, 0x181898E55ull); dispatch(c, 0x181B9AF8Eull); c->rip = 0x181898E55ull;
    sse_compare(c, c->xmm[0].f64[0], rdsd(0x181EAD918ull));
    if ((c->cf || c->zf)) goto L_000181898E69;
    c->xmm[0].f64[0] = c->xmm[0].f64[0] + rdsd(0x181EAD938ull);
    goto L_000181898E77;
L_000181898E69:
    c->rip = 0x181898E69ull;
    sse_compare(c, c->xmm[0].f64[0], rdsd(0x181EAD930ull));
    if (!c->cf) goto L_000181898E77;
    c->xmm[0].f64[0] = c->xmm[0].f64[0] + c->xmm[6].f64[0];
L_000181898E77:
    c->rip = 0x181898E77ull;
    SET64(c->rax, rd64(c->r14 + 0x40ull));
    flags_sub(c, R32(c->rdi), 0x6Eu, 4);
    if (!c->zf) goto L_000181898E92;
    SET64(c->rcx, c->rbx);
    wrsd(c->rax + 0x48ull, c->xmm[0].f64[0]);
    push64(c, 0x181898E8Dull); dispatch(c, 0x18183FF70ull); c->rip = 0x181898E8Dull;
    dispatch(c, 0x181898D8Full);
    return;
L_000181898E92:
    c->rip = 0x181898E92ull;
    SET64(c->rcx, c->rbx);
    wrsd(c->rax + 0x50ull, c->xmm[0].f64[0]);
    push64(c, 0x181898E9Full); dispatch(c, 0x18183FF70ull); c->rip = 0x181898E9Full;
    dispatch(c, 0x181898D8Full);
    return;
}
