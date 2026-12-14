#include "prey_edition.h"
/* Preserve the current device while the retail sink-reset/replace pair runs.
 * Pending is deliberately process-wide, matching the original base repair. */
static int pending;
int prey_audio_reset_return(CPU *c, uint64_t target, uint64_t ret) {
    const PreyEditionAddresses *a=&prey_edition()->addresses;
    if (target==a->audio_reset_stub && ret==a->audio_reset_return) {
        c->rax=2;pending=1;return 1;
    }
    if (target==a->audio_replace && ret==a->audio_replace_return && pending) {
        c->rax=1;pending=0;return 2;
    }
    return 0;
}
