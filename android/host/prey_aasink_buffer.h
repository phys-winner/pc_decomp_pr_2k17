#ifndef PREY_AASINK_BUFFER_H
#define PREY_AASINK_BUFFER_H

/* AAudio may grant fewer frames than requested. Base growth on its actual size. */
static inline int aas_buffer_request(int actual, int burst, int capacity, int opening) {
    int limit = capacity < 1536 ? capacity : 1536;
    if (burst <= 0 || limit <= 0 || actual < 0) return 0;
    if (opening) {
        int initial = burst > limit / 2 ? limit : 2 * burst;
        return actual > initial ? (actual < limit ? actual : limit) : initial;
    }
    if (actual >= limit) return 0;
    return burst > limit - actual ? limit : actual + burst;
}
#endif
