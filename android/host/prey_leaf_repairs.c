#include "prey_edition.h"
/* Allocator callback outside .pdata: preserve the sized-free header flag. */
void prey_sized_free(CPU *c) {
    c->rip=prey_edition()->addresses.sized_free_thunk;
    SET32(c->rdx,0x10u);
    dispatch(c,prey_edition()->addresses.sized_free_target);
}
