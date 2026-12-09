/* Pure GPU matcher, shared with host-side tests. */
#pragma once
#include <stdint.h>
#include <ctype.h>
#include <string.h>

/* "Adreno (TM) 830", "Adreno 830", "FD830", "Adreno830". No vendor gate. */
static inline int rdvk_name_is_adreno8xx(const char *name) {
    if (!name) return 0;
    char lower[256];
    size_t i;
    for (i = 0; name[i] && i + 1 < sizeof lower; ++i)
        lower[i] = (char)tolower((unsigned char)name[i]);
    lower[i] = 0;
    const char *model = strstr(lower, "adreno");
    if (model) model += 6;
    else { model = strstr(lower, "fd"); if (model) model += 2; }
    if (!model) return 0;
    while (*model && !isdigit((unsigned char)*model)) ++model;
    return model[0] == '8' && isdigit((unsigned char)model[1]) &&
        isdigit((unsigned char)model[2]) && !isdigit((unsigned char)model[3]);
}

static inline int rdvk_match_adreno8xx(uint32_t vendor, uint32_t device, const char *name) {
    if (vendor == 0x5143 && (device >> 24) == 0x44) return 1;
    if (!name) return 0;
    char lower[256];
    size_t i;
    for (i = 0; name[i] && i + 1 < sizeof lower; ++i)
        lower[i] = (char)tolower((unsigned char)name[i]);
    lower[i] = 0;
    if (vendor != 0x5143 && !strstr(lower, "turnip")) return 0;
    return rdvk_name_is_adreno8xx(name);
}
