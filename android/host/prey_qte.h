#pragma once
#include <stdint.h>

/* A heartbeat must stop leasing the overlay when its HUD is hidden/unloaded. */
typedef struct { uint64_t until; int action, progress; } PreyQte;
static inline void prey_qte_report(PreyQte *q, uint64_t now, int action, int progress) {
    q->action = action >= 1 && action <= 3 ? action : 0;
    q->progress = progress >= 0 && progress <= 1000 ? progress : -1;
    q->until = q->action ? now + 700 : 0;
}
static inline int prey_qte_active(const PreyQte *q, uint64_t now, int modal) {
    return !modal && q->action && now < q->until;
}
