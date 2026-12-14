#ifndef PREY_AASINK_ENTRY_H
#define PREY_AASINK_ENTRY_H
#include <stdint.h>
#include <string.h>

void prey_aasink_load_event(const char *kind, const char *detail);

typedef struct {
    uint64_t start_ms, wait_ms, world_ms, clean_ms, last_deficit_ms, deficits, baseline, decay_ms;
    int active, world;
} aas_entry_state;

static inline void aas_entry_begin(aas_entry_state *s, uint64_t now, uint64_t deficits) {
    if (!s->active) {
        memset(s, 0, sizeof *s);
        s->active = 1; s->start_ms = now; s->baseline = deficits;
    }
    s->wait_ms = now;
    s->world = 0; s->world_ms = 0; s->clean_ms = now;
    s->decay_ms = 0; s->deficits = deficits;
}

/* A menu selection may never start loading; a finished load may stop at a prompt.
 * Actual loading has no deadline. Repeated load_end signals cannot extend it. */
static inline int aas_entry_expired(const aas_entry_state *s, uint64_t now,
                                    int loading_started, uint64_t ended_ms) {
    return s->active && !s->world &&
        ((ended_ms && now - ended_ms >= 30000) ||
         (!loading_started && now - s->wait_ms >= 30000));
}

/* A repeated end notification must not restart the twenty-second hold. */
static inline void aas_entry_world(aas_entry_state *s, uint64_t now) {
    if (s->active && !s->world) { s->world = 1; s->world_ms = now; }
}

/* Lower only the producer watermark: queued frames drain at the unchanged rate. */
static inline uint32_t aas_entry_tick(aas_entry_state *s, uint64_t now, uint64_t deficits,
                                    uint32_t target, uint32_t floor, uint32_t block) {
    if (deficits != s->deficits) {
        s->deficits = deficits; s->clean_ms = now; s->last_deficit_ms = now;
    }
    if (!s->active || !s->world || now - s->world_ms < 20000 || now - s->clean_ms < 5000)
        return target;
    if (!s->decay_ms) s->decay_ms = now;
    s->clean_ms = now;
    return target > floor && target - floor > block ? target - block : floor;
}

/* Mask out the little tier and sampled main/render cores when alternatives exist. */
static inline uint64_t aas_entry_cpus(const int *capacity, unsigned n, uint64_t allowed,
                                      uint64_t busy) {
    int lo = 0, hi = 0;
    uint64_t fast = 0;
    for (unsigned i = 0; i < n && i < 64; ++i) if (allowed & (UINT64_C(1) << i)) {
        if (capacity[i] <= 0) return 0;
        if (!lo || capacity[i] < lo) lo = capacity[i];
        if (capacity[i] > hi) hi = capacity[i];
    }
    if (hi == lo) return 0;
    for (unsigned i = 0; i < n && i < 64; ++i)
        if ((allowed & (UINT64_C(1) << i)) && capacity[i] > lo) fast |= UINT64_C(1) << i;
    return fast & ~busy ? fast & ~busy : fast;
}

typedef struct {
    float last[2], tail[2];
    uint32_t down, up;
} aas_gap_fade;

/* 2.5 ms, callback-owned. No lookahead, allocation, frame removal or resampling.
 * A wholly empty callback ramps the prior sample; a partial one fades its tail. */
static inline void aas_gap_apply(aas_gap_fade *s, float *out, uint32_t got,
                                 uint32_t frames, uint32_t rate) {
    if (got == frames && !s->up && !s->down) {
        if (frames) memcpy(s->last, out + 2*(frames-1), sizeof s->last);
        return;
    }
    uint32_t span = rate / 400;
    if (!span) span = 1;
    for (uint32_t i = 0; i < got; ++i) {
        float gain = s->up ? (float)(span - s->up + 1) / span : 1.f;
        if (s->up) --s->up;
        float tail_gain = s->down ? (float)(s->down - 1) / span : 0.f;
        if (s->down) --s->down;
        for (unsigned ch = 0; ch < 2; ++ch)
            out[2*i+ch] = out[2*i+ch] * gain + s->tail[ch] * tail_gain;
    }
    if (got < frames) {
        if (got >= span) {
            for (uint32_t i = 0; i < span; ++i)
                for (unsigned ch = 0; ch < 2; ++ch)
                    out[2*(got-span+i)+ch] *= (float)(span-1-i) / span;
            s->down = 0;
            s->tail[0] = s->tail[1] = 0;
        } else if (got) {
            /* Too little lookbehind for a full fade: extend the final sample
             * into the missing region rather than cut a tiny PCM tail. */
            s->down = span;
            memcpy(s->tail, out + 2*(got-1), sizeof s->tail);
        } else if (!s->up) {
            s->down = span;
            memcpy(s->tail, s->last, sizeof s->tail);
        }
        for (uint32_t i = got; i < frames; ++i) {
            float gain = s->down ? (float)(s->down - 1) / span : 0.f;
            if (s->down) --s->down;
            for (unsigned ch = 0; ch < 2; ++ch) out[2*i+ch] = s->tail[ch] * gain;
        }
        s->up = span;
    }
    if (frames) memcpy(s->last, out + 2*(frames-1), sizeof s->last);
}
#endif
