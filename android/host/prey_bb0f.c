/* Byte-map slot rax=5 of jmp rcx at 0x18097B229.
 * save-c1-81 stopped at target 0x18097BB0F. The lift left the case after
 * ret 0x18097BB0E. It clears the sign bit at [rbp+0x78] and runs the
 * epilogue. The jmp site and the real epilogue 0x18097BA8B stay unhosted. */
#include "win64.h"

#include <inttypes.h>
#include <stdio.h>

static unsigned bb0f_logs;

void block_18097BB0F(CPU *c) {
    c->rip = 0x18097BB0Full;
    if (bb0f_logs < 4) {
        ++bb0f_logs;
        fprintf(stderr, "PREY_CASE rip=0x18097bb0f\n");
    }
    wr32((c->rbp + 0x78ull), (uint32_t)(flags_logicz(c, rd32((c->rbp + 0x78ull)) & 0x7FFFFFFFu, 4)));
    SET64(c->rsp, flags_add(c, c->rsp, 0x110ull, 8));
    SET64(c->r14, pop64(c));
    SET64(c->rdi, pop64(c));
    SET64(c->rsi, pop64(c));
    SET64(c->rbp, pop64(c));
    SET64(c->rbx, pop64(c));
    c->rsp += 8;
    return;
}
