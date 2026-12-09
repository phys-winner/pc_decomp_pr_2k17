#ifndef PREY_TOUCH_CONTEXT_H
#define PREY_TOUCH_CONTEXT_H

#include <stdint.h>

static inline uint64_t prey_touch_context_pack(uint64_t millis, int flags) {
    return (millis << 6) | ((unsigned)flags & 63u);
}
static inline uint64_t prey_touch_context_millis(uint64_t sample) { return sample >> 6; }
static inline int prey_touch_context_flags(uint64_t sample) { return (int)(sample & 63u); }

#endif
