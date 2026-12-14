#include "port_logic.h"

#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

static int hex_or_letter(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '/' || c == '_' || c == '-';
}

static int contains_ci(const char *hay, const char *needle) {
    size_t n = strlen(needle);
    if (n == 0) return 0;
    for (const char *p = hay; *p; ++p) {
        size_t i = 0;
        while (i < n) {
            char a = p[i];
            char b = needle[i];
            if (a >= 'A' && a <= 'Z') a = (char)(a - 'A' + 'a');
            if (b >= 'A' && b <= 'Z') b = (char)(b - 'A' + 'a');
            if (a != b) break;
            ++i;
        }
        if (i == n) return 1;
    }
    return 0;
}

static int forbidden_level(const char *level) {
    const char *edition = getenv("PORT_OPTION_EDITION");
    if (edition && !strcmp(edition, "whiplash")) return 0;
    return contains_ci(level, "whiplash") || contains_ci(level, "mooncrash");
}

int prey_save_meta_level(const char *xml, size_t length, char *out, size_t out_cap) {
    static const char key[] = "level=\"";
    const size_t key_len = sizeof(key) - 1;
    size_t i;
    if (!xml || !out || out_cap < 2) return 0;
    out[0] = 0;
    if (length < key_len + 2) return 0;
    for (i = 0; i + key_len < length; ++i) {
        size_t k = 0;
        while (k < key_len && xml[i + k] == key[k]) ++k;
        if (k != key_len) continue;
        i += key_len;
        {
            size_t n = 0;
            while (i + n < length && xml[i + n] != '"') {
                if (!hex_or_letter(xml[i + n]) || n + 1 >= out_cap) {
                    out[0] = 0;
                    return 0;
                }
                ++n;
            }
            if (n == 0 || i + n >= length || xml[i + n] != '"') {
                out[0] = 0;
                return 0;
            }
            memcpy(out, xml + i, n);
            out[n] = 0;
            if (forbidden_level(out) || (strncmp(out, "campaign/", 9) != 0 &&
                !(getenv("PORT_OPTION_EDITION") && !strcmp(getenv("PORT_OPTION_EDITION"), "whiplash")))) {
                out[0] = 0;
                return 0;
            }
            return 1;
        }
    }
    return 0;
}

float prey_pcm_peak(const void *data, size_t bytes, unsigned format_tag, unsigned bits, unsigned channels) {
    size_t stride;
    size_t frames;
    size_t i;
    size_t n;
    float peak;
    const unsigned char *raw;
    if (!data || !bytes || !channels || channels > 8) return 0.f;
    if (bits != 8 && bits != 16 && bits != 32) return 0.f;
    stride = (size_t)channels * (bits / 8u);
    if (!stride || bytes < stride) return 0.f;
    frames = bytes / stride;
    if (frames > 65536u) frames = 65536u;
    n = frames * channels;
    raw = (const unsigned char *)data;
    peak = 0.f;
    if (format_tag == 3 && bits == 32) {
        for (i = 0; i < n; ++i) {
            float sample;
            memcpy(&sample, raw + i * 4, 4);
            if (!isfinite(sample)) return nanf("");
            if (fabsf(sample) > peak) peak = fabsf(sample);
        }
        return peak;
    }
    if (format_tag == 1 && bits == 16) {
        for (i = 0; i < n; ++i) {
            int16_t sample;
            float amp;
            memcpy(&sample, raw + i * 2, 2);
            amp = fabsf((float)sample / 32768.f);
            if (amp > peak) peak = amp;
        }
        return peak;
    }
    if (format_tag == 1 && bits == 8) {
        for (i = 0; i < n; ++i) {
            float amp = fabsf(((int)raw[i] - 128) / 128.f);
            if (amp > peak) peak = amp;
        }
        return peak;
    }
    return 0.f;
}

int prey_audio_is_playing(const prey_audio_metrics *metrics) {
    float peak;
    if (!metrics || !metrics->stream_started || !metrics->samples_finite) return 0;
    peak = metrics->peak;
    if (!isfinite(peak)) return 0;
    if (fabsf(peak) > 0.f) return 1;
    return metrics->source_playing && metrics->buffers_consumed > 0;
}

static int cmp_i64(const void *a, const void *b) {
    int64_t x = *(const int64_t *)a;
    int64_t y = *(const int64_t *)b;
    return (x > y) - (x < y);
}

int prey_present_reduce(const int64_t *timestamps_ns, int count, prey_present_stats *out) {
    int64_t *deltas;
    int gaps;
    int i;
    int64_t max_gap;
    double median;
    if (!timestamps_ns || !out || count < 2 || count > 8192) return 0;
    gaps = count - 1;
    deltas = (int64_t *)malloc((size_t)gaps * sizeof(int64_t));
    if (!deltas) return 0;
    max_gap = 0;
    for (i = 0; i < gaps; ++i) {
        int64_t d = timestamps_ns[i + 1] - timestamps_ns[i];
        if (d <= 0) {
            free(deltas);
            return 0;
        }
        deltas[i] = d;
        if (d > max_gap) max_gap = d;
    }
    qsort(deltas, (size_t)gaps, sizeof(int64_t), cmp_i64);
    if (gaps & 1) median = (double)deltas[gaps / 2];
    else median = 0.5 * ((double)deltas[gaps / 2 - 1] + (double)deltas[gaps / 2]);
    free(deltas);
    if (!(median > 0.0)) return 0;
    out->median_fps = 1e9 / median;
    out->max_gap_ms = (double)max_gap / 1e6;
    out->frames = count;
    return 1;
}

int prey_present_accepts(const prey_present_stats *stats) {
    if (!stats || stats->frames < 2) return 0;
    if (!(stats->median_fps >= 30.0)) return 0;
    if (!(stats->max_gap_ms < 500.0)) return 0;
    return 1;
}

int prey_shader_variant_accept(const prey_shader_comparison *comparison) {
    if (!comparison) return 0;
    if (!comparison->world_present || !comparison->lighting_present || !comparison->hud_present) return 0;
    if (comparison->severe_defect) return 0;
    if (comparison->defect && comparison->defect[0]) return 0;
    return 1;
}
