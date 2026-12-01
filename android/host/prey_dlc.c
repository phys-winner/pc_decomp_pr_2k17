#include "prey_dlc.h"
#include <stdlib.h>
/* PORT_OPTION_PREORDER is published by GameActivity from the prey_graphics
 * preference preorderBonus (default on) before the game thread starts.
 * Missing or empty means owned, which matches the retail Steam library. */
static int forced = -1;

int prey_dlc_preorder_forced(void) { return forced >= 0; }

void prey_dlc_force_preorder(int owned) { forced = owned < 0 ? -1 : owned ? 1 : 0; }

int prey_dlc_preorder_owned(void) {
    const char *value;
    if (forced >= 0) return forced;
    value = getenv("PORT_OPTION_PREORDER");
    if (!value || !value[0]) return 1;
    if (value[0] == '0' || value[0] == 'n' || value[0] == 'N' || value[0] == 'f' || value[0] == 'F') return 0;
    return 1;
}
