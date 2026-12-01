/* Byte-map slot 0 of jmp r8 at 0x1817C8372.
 * save-c1-88 stopped at target 0x1817C88CB with rax=0. The lift left this
 * epilogue outside L_0001817C8330. add rsp, 0xD0 undoes the prologue,
 * then five pops and ret. The jmp site, the table at 0x1817C88DC, and the
 * other table slots stay unhosted. Bytes after the ret are the table. */
#include "win64.h"

#include <stdio.h>

static unsigned c88cb_logs;

void block_1817C88CB(CPU *c) {
    c->rip = 0x1817C88CBull;
    if (c88cb_logs < 4) {
        ++c88cb_logs;
        fprintf(stderr, "PREY_CASE rip=0x1817c88cb\n");
    }
    SET64(c->rsp, flags_add(c, c->rsp, 0xD0ull, 8));
    SET64(c->r12, pop64(c));
    SET64(c->rdi, pop64(c));
    SET64(c->rsi, pop64(c));
    SET64(c->rbx, pop64(c));
    SET64(c->rbp, pop64(c));
    c->rsp += 8;
    return;
}
