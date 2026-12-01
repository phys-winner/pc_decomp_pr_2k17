/* Stereo PCM16, 44.1 kHz to 48 kHz. A 160-phase windowed-sinc filter
 * retains its sample history and rational phase across WinMM headers. */
#pragma once
#include <math.h>
#include <stdint.h>
#include <string.h>

enum { BINK_TAPS = 16, BINK_PHASES = 160 };
typedef struct {
    int16_t samples[2 * BINK_TAPS][2];
    unsigned slot, phase;
} bink_resampler;

static float bink_coefficients[BINK_PHASES][BINK_TAPS];

static void bink_init_coefficients(void) {
    const double pi = 3.14159265358979323846;
    for (unsigned p = 0; p < BINK_PHASES; ++p) {
        double sum = 0;
        for (unsigned k = 0; k < BINK_TAPS; ++k) {
            double x = (double)k + (double)p / BINK_PHASES - 8.0;
            double sinc = x == 0 ? 1 : sin(pi * x) / (pi * x);
            double tap = sinc * (0.5 + 0.5 * cos(pi * x / 8.0));
            bink_coefficients[p][k] = (float)tap;
            sum += tap;
        }
        for (unsigned k = 0; k < BINK_TAPS; ++k)
            bink_coefficients[p][k] /= (float)sum;
    }
}

static void bink_reset_resampler(bink_resampler *r) {
    memset(r, 0, sizeof *r);
    r->phase = BINK_PHASES;
}

static int16_t bink_pcm16(float sample) {
    return sample <= -32768 ? -32768 : sample >= 32767 ? 32767 : (int16_t)lrintf(sample);
}

static unsigned bink_resample(bink_resampler *r, const void *input, unsigned available,
                              int16_t *out, unsigned capacity, unsigned *consumed) {
    unsigned used = 0, result = 0;
    while (result < capacity) {
        if (r->phase >= BINK_PHASES) {
            if (used == available) break;
            r->slot = (r->slot + BINK_TAPS - 1) % BINK_TAPS;
            memcpy(r->samples[r->slot], (const char *)input + 4u * used++, 4);
            memcpy(r->samples[r->slot + BINK_TAPS], r->samples[r->slot], 4);
            r->phase -= BINK_PHASES;
        }
        const float *coeff = bink_coefficients[r->phase];
        float left = 0, right = 0;
        for (unsigned k = 0; k < BINK_TAPS; ++k) {
            left += coeff[k] * r->samples[r->slot + k][0];
            right += coeff[k] * r->samples[r->slot + k][1];
        }
        out[2 * result] = bink_pcm16(left);
        out[2 * result + 1] = bink_pcm16(right);
        ++result;
        r->phase += 147;
    }
    *consumed = used;
    return result;
}
