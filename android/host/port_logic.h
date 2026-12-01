#ifndef PREY_PORT_LOGIC_H
#define PREY_PORT_LOGIC_H

#include <stddef.h>
#include <stdint.h>

/* Pure checks shared by the device port and the host tests.
 * They do not touch files, the speaker, or a display. */

/* Copy the level attribute out of a campaign save.meta document.
 * Returns 1 only for a base-game level id. Mooncrash / Whiplash ids return 0
 * and leave out empty. */
int prey_save_meta_level(const char *xml, size_t length, char *out, size_t out_cap);

typedef struct prey_audio_metrics {
    int stream_started;
    int samples_finite;
    float peak;
    int source_playing;
    int buffers_consumed;
} prey_audio_metrics;

/* 1 only when a stream has started and the samples are finite and not silent,
 * or a source is playing and has consumed buffers. Opening a device is not enough. */
int prey_audio_is_playing(const prey_audio_metrics *metrics);

/* Peak absolute sample in a PCM or IEEE-float buffer.
 * format_tag 1 is PCM (8 or 16 bit), 3 is 32-bit float.
 * Returns 0 when the buffer is empty or the layout is unsupported.
 * Returns a NaN when a float sample is not finite. */
float prey_pcm_peak(const void *data, size_t bytes, unsigned format_tag, unsigned bits, unsigned channels);

typedef struct prey_present_stats {
    double median_fps;
    double max_gap_ms;
    int frames;
} prey_present_stats;

/* timestamps_ns must be strictly increasing. frames is the timestamp count. */
int prey_present_reduce(const int64_t *timestamps_ns, int count, prey_present_stats *out);

/* Median at least 30 presented frames/s and no gap of 500 ms or longer. */
int prey_present_accepts(const prey_present_stats *stats);

typedef struct prey_shader_comparison {
    int world_present;
    int lighting_present;
    int hud_present;
    int severe_defect;
    const char *defect;
} prey_shader_comparison;

/* 1 only when the mobile variant still shows the location, its lighting, and
 * the HUD, and the comparison recorded no severe defect. */
int prey_shader_variant_accept(const prey_shader_comparison *comparison);

#endif
