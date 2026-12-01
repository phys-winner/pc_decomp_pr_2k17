/* Native Wwise output sink on AAudio.
 *
 * Wwise (CryAudioImplWwise, linked into PreyDll) mixes everything itself and
 * hands the final interleaved float buffer to a CAkSink. On PC the factory
 * 0x181A51B30 picks WASAPI, then XAudio2 (creator 0x181A52010), then
 * DirectSound. This file replaces the XAudio2 creator: it returns an object
 * with the CAkSink layout whose device methods run here, so no XAudio2,
 * MMDevice or DirectSound COM object takes part in the output path.
 *
 * CAkSink (Wwise 2016, read and written by lifted code):
 *   +0x00 vtable            +0x08 bool m_bDataReady   +0x10 AkChannelConfig speakers
 *   +0x18 AkAudioBuffer m_MasterOut {pData, config +0x20, eState +0x24,
 *         uMaxFrames +0x28, uValidFrames +0x2A}       +0x30 AkSinkType
 * vtable (base 0x181ECAA80, 18 slots): 0 dtor, 1 Term, 2 Reset (start),
 *   3 GetPluginInfo, 4/5/6 media relocation, 7 IsDataNeeded(out buffers),
 *   8 Consume, 9 OnFrameEnd, 10 IsStarved, 11 ResetStarved, 12 NextWriteBuffer,
 *   13 PassData, 14 PassSilence, 15 wait time in ms for the audio thread,
 *   16 IXAudio2*, 17 IDirectSound8*. Slots 3-6, 8, 9, 12, 16 and 17 stay the
 *   guest's base implementation; the others are host sentinels.
 *
 * The audio thread (0x181A2F080) waits on the event at 0x182C36AE0 with the
 * slot-15 timeout, then asks IsDataNeeded for whole 1024-frame buffers. The
 * AAudio data callback drains a lock-free ring; when a buffer's worth of room
 * opens it wakes a host thread, which sets that event. The callback never
 * locks or calls guest code. Volume is never changed.
 *
 * This is the only output: XAudio2, MMDevice and DirectSound are not
 * emulated. If AAudio cannot open, the sink stays silent on its virtual
 * clock and the waker retries, so Wwise never sees a dead device. */
#define _GNU_SOURCE
#include "prey_platform.h"
#include "prey_aasink_buffer.h"
#include "win64.h"
#include "win64_kernel.h"

#include <aaudio/AAudio.h>
#include <errno.h>
#include <math.h>
#include <pthread.h>
#include <sched.h>
#include <semaphore.h>
#include <stdatomic.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/resource.h>
#include <unistd.h>
#include <sys/system_properties.h>

#define AAS_BASE  UINT64_C(0xE5EEA000)
#define AAS_SLOTS 32u
#define AK_SINK_BASE_VT   UINT64_C(0x181ECAA80)
#define AK_FRAMES         UINT64_C(0x182293AC4) /* uint16 uNumSamplesPerFrame */
#define AK_RATE           UINT64_C(0x182293AB8) /* uint32 output sample rate */
#define AK_REFILLS        UINT64_C(0x182C36A54) /* uint16 uNumRefillsInVoice */
#define AK_PROCESS_EVENT  UINT64_C(0x182C36AE0) /* HANDLE of the audio thread */
#define AK_LAST_API       UINT64_C(0x182293D24) /* factory's remembered AkAudioAPI */
#define AK_DATA_NEEDED    43u                   /* AKRESULT AK_DataNeeded */
#define AK_STEREO_CONFIG  0x3102u               /* 2 channels, standard, FL|FR */
#define AAS_CHANNELS      2u

enum {
    SLOT_DTOR = 0, SLOT_TERM = 1, SLOT_RESET = 2, SLOT_DATA_NEEDED = 7,
    SLOT_STARVED = 10, SLOT_RESET_STARVED = 11, SLOT_PASS_DATA = 13,
    SLOT_PASS_SILENCE = 14, SLOT_WAIT_MS = 15, SLOT_BASE_COUNT = 18
};

typedef struct aas_sink {
    /* Guest-visible CAkSink. */
    uint64_t vt;
    uint8_t data_ready;
    uint8_t pad09[7];
    uint32_t speakers;
    uint32_t pad14;
    uint64_t out_data;
    uint32_t out_config;
    uint32_t out_state;
    uint16_t out_max;
    uint16_t out_valid;
    uint32_t pad2c;
    uint32_t type;
    uint32_t pad34;
    /* Host state. Positions count frames and only grow. */
    _Atomic uint64_t wpos, rpos;
    float *ring;
    uint32_t cap, fpb, rate, refills;
    _Atomic uint32_t target;
    int lowlat, buffer_high, seen_xruns, burst, capacity;
    uint64_t event;
    AAudioStream *stream;
    int started;
    _Atomic int starved, primed, disconnected, wake_pending, quit, paused, dead;
    _Atomic uint64_t underrun_frames, played_frames, callbacks, overflow_frames;
    _Atomic uint32_t peak_bits;
    uint64_t passes, silences, wakes, reopens;
    sem_t wake;
    pthread_t waker;
    int waker_running;
    float *tee_data;
    uint64_t tee_capacity, tee_frames, tee_dropped;
    int tee_started;
} aas_sink;

static _Atomic int aas_tee_claimed;

static unsigned prop_uint(const char *name, unsigned fallback, unsigned limit) {
    char value[PROP_VALUE_MAX] = {0};
    if (__system_property_get(name, value) <= 0 || !value[0]) return fallback;
    char *end = NULL;
    unsigned long n = strtoul(value, &end, 10);
    return end == value ? fallback : n > limit ? limit : (unsigned)n;
}

/* Keep the process cpuset restrictions and include both big and prime cores. */
static void configure_mixer_affinity(void) {
    if (!prop_uint("debug.prey.ak_prio", 0, 1)) return;
    cpu_set_t allowed, big;
    if (sched_getaffinity(0, sizeof allowed, &allowed)) return;
    int capacity[CPU_SETSIZE] = {0}, best = 0;
    for (int i = 0; i < CPU_SETSIZE; ++i) {
        if (!CPU_ISSET(i, &allowed)) continue;
        char path[96];
        snprintf(path, sizeof path, "/sys/devices/system/cpu/cpu%d/cpu_capacity", i);
        FILE *f = fopen(path, "r");
        if (!f) return;
        int ok = fscanf(f, "%d", &capacity[i]);
        fclose(f);
        if (ok != 1 || capacity[i] <= 0) return;
        if (capacity[i] > best) best = capacity[i];
    }
    CPU_ZERO(&big);
    for (int i = 0; i < CPU_SETSIZE; ++i)
        if (capacity[i] && capacity[i] * 4 >= best * 3) CPU_SET(i, &big);
    if (CPU_COUNT(&big)) {
        int rc = sched_setaffinity(0, sizeof big, &big);
        fprintf(stderr, "PREY_AK_AFFINITY tid=%d cores=%d result=%d\n", gettid(), CPU_COUNT(&big), rc);
    }
}


_Static_assert(offsetof(aas_sink, data_ready) == 0x08, "m_bDataReady");
_Static_assert(offsetof(aas_sink, speakers) == 0x10, "m_SpeakersConfig");
_Static_assert(offsetof(aas_sink, out_data) == 0x18, "m_MasterOut.pData");
_Static_assert(offsetof(aas_sink, out_config) == 0x20, "m_MasterOut.channelConfig");
_Static_assert(offsetof(aas_sink, out_state) == 0x24, "m_MasterOut.eState");
_Static_assert(offsetof(aas_sink, out_max) == 0x28, "m_MasterOut.uMaxFrames");
_Static_assert(offsetof(aas_sink, out_valid) == 0x2A, "m_MasterOut.uValidFrames");
_Static_assert(offsetof(aas_sink, type) == 0x30, "m_eType");
_Static_assert(offsetof(aas_sink, wpos) >= 0x38, "host state after CAkSink");

static uint64_t aas_vt[AAS_SLOTS];
static pthread_once_t aas_vt_once = PTHREAD_ONCE_INIT;
static pthread_mutex_t aas_mu = PTHREAD_MUTEX_INITIALIZER;
static aas_sink *aas_active;
static int aas_app_paused;
static uint8_t aas_seen[AAS_SLOTS];

static void build_vtable(void) {
    for (unsigned i = 0; i < AAS_SLOTS; ++i) aas_vt[i] = AAS_BASE + (uint64_t)i * 8;
    for (unsigned i = 0; i < SLOT_BASE_COUNT; ++i) {
        switch (i) {
        case SLOT_DTOR: case SLOT_TERM: case SLOT_RESET: case SLOT_DATA_NEEDED:
        case SLOT_STARVED: case SLOT_RESET_STARVED: case SLOT_PASS_DATA:
        case SLOT_PASS_SILENCE: case SLOT_WAIT_MS:
            break;
        default:
            aas_vt[i] = rd64(GVA(AK_SINK_BASE_VT) + (uint64_t)i * 8);
            break;
        }
    }
    win64_region_add((uintptr_t)aas_vt, sizeof aas_vt, 0);
}

/* ---- ring (writer: guest audio thread; reader: AAudio callback) ---- */

static uint32_t ring_free(const aas_sink *k) {
    uint64_t r = atomic_load_explicit(&k->rpos, memory_order_acquire);
    uint64_t w = atomic_load_explicit(&k->wpos, memory_order_relaxed);
    uint64_t used = w - r;
    return used >= k->cap ? 0 : k->cap - (uint32_t)used;
}

static uint32_t buffers_needed(const aas_sink *k) {
    uint32_t used = k->cap - ring_free(k);
    uint32_t target = atomic_load_explicit(&k->target, memory_order_relaxed);
    return used >= target ? 0 : (target - used) / k->fpb;
}

/* Copies src clamped to [-1, 1] (NaN/Inf become 0), or zeros when src is NULL.
 * The guest's master buffer is left as Wwise wrote it. Returns the peak. */
static float clamp_copy(float *dst, const float *src, size_t samples) {
    float peak = 0.f;
    if (!src) {
        memset(dst, 0, samples * sizeof(float));
        return 0.f;
    }
    for (size_t i = 0; i < samples; ++i) {
        float x = src[i];
        x = isfinite(x) ? fmaxf(-1.f, fminf(1.f, x)) : 0.f;
        dst[i] = x;
        peak = fmaxf(peak, fabsf(x));
    }
    return peak;
}

static float ring_write(aas_sink *k, const float *src, uint32_t frames) {
    uint64_t w = atomic_load_explicit(&k->wpos, memory_order_relaxed);
    uint32_t room = ring_free(k);
    uint32_t pushed = frames < room ? frames : room;
    if (frames > room) {
        atomic_fetch_add_explicit(&k->overflow_frames, frames - room, memory_order_relaxed);
        if (k->tee_data && !k->tee_started) k->tee_dropped += frames - room;
        frames = room;
    }
    if (k->tee_data && !k->tee_started) {
        uint64_t n = k->tee_capacity - k->tee_frames;
        if (n > pushed) n = pushed;
        for (uint64_t i = 0; i < n * AAS_CHANNELS; ++i) {
            float x = src ? src[i] : 0.f;
            k->tee_data[k->tee_frames * AAS_CHANNELS + i] = isfinite(x) ? fmaxf(-1.f, fminf(1.f, x)) : 0.f;
        }
        k->tee_frames += n;
    }
    uint32_t at = (uint32_t)(w % k->cap), first = k->cap - at;
    if (first > frames) first = frames;
    float peak = clamp_copy(k->ring + (size_t)at * AAS_CHANNELS, src, (size_t)first * AAS_CHANNELS);
    float tail = clamp_copy(k->ring, src ? src + (size_t)first * AAS_CHANNELS : NULL,
                            (size_t)(frames - first) * AAS_CHANNELS);
    atomic_store_explicit(&k->wpos, w + frames, memory_order_release);
    return fmaxf(peak, tail);
}

/* Returns frames copied; the rest of out (if any) is zero. out may be NULL to discard. */
static uint32_t ring_read(aas_sink *k, float *out, uint32_t frames) {
    uint64_t r = atomic_load_explicit(&k->rpos, memory_order_relaxed);
    uint64_t w = atomic_load_explicit(&k->wpos, memory_order_acquire);
    uint32_t n = (uint32_t)(w - r < frames ? w - r : frames);
    uint32_t at = (uint32_t)(r % k->cap), first = k->cap - at;
    if (first > n) first = n;
    size_t frame_bytes = AAS_CHANNELS * sizeof(float);
    if (out) {
        memcpy(out, k->ring + (size_t)at * AAS_CHANNELS, (size_t)first * frame_bytes);
        memcpy(out + (size_t)first * AAS_CHANNELS, k->ring, (size_t)(n - first) * frame_bytes);
        if (n < frames) memset(out + (size_t)n * AAS_CHANNELS, 0, (size_t)(frames - n) * frame_bytes);
    }
    atomic_store_explicit(&k->rpos, r + n, memory_order_release);
    return n;
}

static void request_wake(aas_sink *k) {
    if (!atomic_exchange_explicit(&k->wake_pending, 1, memory_order_acq_rel)) sem_post(&k->wake);
}

/* ---- AAudio ---- */

static aaudio_data_callback_result_t aas_data(AAudioStream *stream, void *user, void *audio, int32_t frames) {
    aas_sink *k = user;
    (void)stream;
    if (frames <= 0) return AAUDIO_CALLBACK_RESULT_CONTINUE;
    /* While paused the waker owns the read side (virtual clock); stay silent. */
    if (atomic_load_explicit(&k->paused, memory_order_acquire)) {
        memset(audio, 0, (size_t)frames * AAS_CHANNELS * sizeof(float));
        return AAUDIO_CALLBACK_RESULT_CONTINUE;
    }
    uint32_t got = ring_read(k, audio, (uint32_t)frames);
    if (got < (uint32_t)frames && atomic_load_explicit(&k->primed, memory_order_relaxed)) {
        atomic_store_explicit(&k->starved, 1, memory_order_relaxed);
        atomic_fetch_add_explicit(&k->underrun_frames, (uint32_t)frames - got, memory_order_relaxed);
    }
    atomic_fetch_add_explicit(&k->played_frames, (uint32_t)frames, memory_order_relaxed);
    atomic_fetch_add_explicit(&k->callbacks, 1, memory_order_relaxed);
    if (buffers_needed(k)) request_wake(k);
    return AAUDIO_CALLBACK_RESULT_CONTINUE;
}

/* AAudio forbids closing or reopening from this callback: the waker does it. */
static void aas_error(AAudioStream *stream, void *user, aaudio_result_t error) {
    aas_sink *k = user;
    (void)stream;
    fprintf(stderr, "PREY_AASINK_ERROR %s\n", AAudio_convertResultToText(error));
    atomic_store(&k->disconnected, 1);
    request_wake(k);
}

/* Open and service run under aas_mu, outside the realtime callback. */
static int tune_buffer(aas_sink *k, int opening, int xruns) {
    int before = AAudioStream_getBufferSizeInFrames(k->stream);
    int want = aas_buffer_request(opening ? k->buffer_high : before, k->burst, k->capacity, opening);
    if (!want) return 0;
    int result = AAudioStream_setBufferSizeInFrames(k->stream, want);
    int actual = result >= 0 ? result : before;
    if (actual > k->buffer_high) k->buffer_high = actual;
    fprintf(stderr, "PREY_AASINK_LAT event=%s buffer=%d previous=%d requested=%d result=%d capacity=%d burst=%d xruns=%d\n",
            opening ? "open" : "grow", actual, before, want, result, k->capacity, k->burst, xruns);
    return actual > before;
}

static aaudio_result_t open_stream(aas_sink *k) {
    AAudioStreamBuilder *builder = NULL;
    AAudioStream *stream = NULL;
    aaudio_result_t rc = AAudio_createStreamBuilder(&builder);
    if (rc != AAUDIO_OK) return rc;
    AAudioStreamBuilder_setDirection(builder, AAUDIO_DIRECTION_OUTPUT);
    AAudioStreamBuilder_setSharingMode(builder, AAUDIO_SHARING_MODE_SHARED);
    AAudioStreamBuilder_setPerformanceMode(builder, AAUDIO_PERFORMANCE_MODE_LOW_LATENCY);
    AAudioStreamBuilder_setFormat(builder, AAUDIO_FORMAT_PCM_FLOAT);
    AAudioStreamBuilder_setChannelCount(builder, AAS_CHANNELS);
    AAudioStreamBuilder_setSampleRate(builder, (int32_t)k->rate);
    AAudioStreamBuilder_setUsage(builder, AAUDIO_USAGE_GAME);
    AAudioStreamBuilder_setContentType(builder, AAUDIO_CONTENT_TYPE_MUSIC);
    AAudioStreamBuilder_setDataCallback(builder, aas_data, k);
    AAudioStreamBuilder_setErrorCallback(builder, aas_error, k);
    rc = AAudioStreamBuilder_openStream(builder, &stream);
    AAudioStreamBuilder_delete(builder);
    if (rc != AAUDIO_OK) return rc;
    if (AAudioStream_getFormat(stream) != AAUDIO_FORMAT_PCM_FLOAT ||
        AAudioStream_getChannelCount(stream) != (int32_t)AAS_CHANNELS ||
        AAudioStream_getSampleRate(stream) != (int32_t)k->rate) {
        fprintf(stderr, "PREY_AASINK_FORMAT format=%d channels=%d rate=%d\n", (int)AAudioStream_getFormat(stream),
                (int)AAudioStream_getChannelCount(stream), (int)AAudioStream_getSampleRate(stream));
        AAudioStream_close(stream);
        return AAUDIO_ERROR_INVALID_FORMAT;
    }
    k->stream = stream;
    if (k->lowlat) {
        k->burst = AAudioStream_getFramesPerBurst(stream);
        k->capacity = AAudioStream_getBufferCapacityInFrames(stream);
        k->seen_xruns = AAudioStream_getXRunCount(stream);
        tune_buffer(k, 1, k->seen_xruns);
    }
    atomic_store(&k->disconnected, 0);
    fprintf(stderr, "PREY_AASINK_STREAM rate=%d channels=%d burst=%d buffer=%d capacity=%d perf=%d sharing=%d\n",
            (int)AAudioStream_getSampleRate(stream), (int)AAudioStream_getChannelCount(stream),
            (int)AAudioStream_getFramesPerBurst(stream), (int)AAudioStream_getBufferSizeInFrames(stream),
            (int)AAudioStream_getBufferCapacityInFrames(stream), (int)AAudioStream_getPerformanceMode(stream),
            (int)AAudioStream_getSharingMode(stream));
    return AAUDIO_OK;
}

/* Caller holds aas_mu. */
static void close_stream(aas_sink *k) {
    if (!k->stream) return;
    AAudioStream_requestStop(k->stream);
    AAudioStream_close(k->stream);   /* waits for a running callback */
    k->stream = NULL;
}

/* Caller holds aas_mu. Playing while the app is paused would be audible in the background. */
static void apply_run_state(aas_sink *k) {
    if (!k->stream) return;
    int run = k->started && !aas_app_paused;
    if (!run) atomic_store(&k->paused, 1);
    aaudio_result_t rc = run ? AAudioStream_requestStart(k->stream) : AAudioStream_requestPause(k->stream);
    if (run && rc == AAUDIO_OK) atomic_store(&k->paused, 0);
    if (rc != AAUDIO_OK)
        fprintf(stderr, "PREY_AASINK_%s %s\n", run ? "START" : "PAUSE", AAudio_convertResultToText(rc));
}

/* ---- waker thread ---- */

static void log_latency(aas_sink *k, int previous_xruns) {
    if (!k->stream) return;
    int32_t buffer = AAudioStream_getBufferSizeInFrames(k->stream);
    int32_t capacity = AAudioStream_getBufferCapacityInFrames(k->stream);
    int32_t burst = AAudioStream_getFramesPerBurst(k->stream);
    int32_t xruns = AAudioStream_getXRunCount(k->stream);
    int64_t frame_pos = 0, ts_ns = 0;
    int64_t now_ns = 0;
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    now_ns = (int64_t)now.tv_sec * 1000000000LL + now.tv_nsec;
    aaudio_result_t rc = AAudioStream_getTimestamp(k->stream, CLOCK_MONOTONIC, &frame_pos, &ts_ns);
    uint64_t fill_frames = k->cap - ring_free(k);
    double fill_ms = (double)fill_frames * 1000.0 / k->rate;
    if (rc == AAUDIO_OK) {
        int64_t written = AAudioStream_getFramesWritten(k->stream);
        double lat_ms = (((double)(written - frame_pos) * 1e9 / k->rate) - (double)(now_ns - ts_ns)) / 1e6;
        fprintf(stderr, "PREY_AASINK_LAT fill_ms=%.3f buffer=%d capacity=%d burst=%d xruns=%d xrun_delta=%d lat_ms=%.3f total_ms=%.3f\n",
                fill_ms, buffer, capacity, burst, xruns, previous_xruns < 0 ? -1 : xruns - previous_xruns, lat_ms, fill_ms + lat_ms);
    } else {
        fprintf(stderr, "PREY_AASINK_LAT fill_ms=%.3f buffer=%d capacity=%d burst=%d xruns=%d xrun_delta=%d timestamp=%s\n",
                fill_ms, buffer, capacity, burst, xruns, previous_xruns < 0 ? -1 : xruns - previous_xruns,
                AAudio_convertResultToText(rc));
    }
}

static void log_stats(aas_sink *k, const char *why) {
    uint32_t bits = atomic_exchange_explicit(&k->peak_bits, 0, memory_order_relaxed);
    float peak;
    memcpy(&peak, &bits, 4);
    fprintf(stderr, "PREY_AASINK_STATS %s played=%llu callbacks=%llu passes=%llu silences=%llu wakes=%llu "
            "underrun=%llu overflow=%llu xruns=%d fill=%u peak=%g reopens=%llu paused=%d\n", why,
            (unsigned long long)atomic_load(&k->played_frames), (unsigned long long)atomic_load(&k->callbacks),
            (unsigned long long)k->passes, (unsigned long long)k->silences, (unsigned long long)k->wakes,
            (unsigned long long)atomic_load(&k->underrun_frames), (unsigned long long)atomic_load(&k->overflow_frames),
            k->stream ? (int)AAudioStream_getXRunCount(k->stream) : -1, k->cap - ring_free(k), (double)peak,
            (unsigned long long)k->reopens, atomic_load(&k->paused));
}

static void *aas_waker(void *argument) {
    aas_sink *k = argument;
    struct timespec last_stats, last_open;
    int last_xruns = -1;
    uint64_t last_underrun = 0;
    time_t last_tune = -1;
    unsigned stats_period = prop_uint("debug.prey.aasink_lat", 0, 60) ? 5 : 10;
    clock_gettime(CLOCK_MONOTONIC, &last_stats);
    last_open = last_stats;
    for (;;) {
        /* Paused (no AAudio callbacks): consume one Wwise buffer per buffer
         * period so the sound engine keeps its clock and never sees a dead device. */
        int paused = atomic_load(&k->paused);
        struct timespec until;
        clock_gettime(CLOCK_REALTIME, &until);
        long wait_ns = paused ? (long)((uint64_t)k->fpb * 1000000000ull / k->rate) : 250000000L;
        until.tv_nsec += wait_ns;
        while (until.tv_nsec >= 1000000000L) { until.tv_nsec -= 1000000000L; ++until.tv_sec; }
        int woke = sem_timedwait(&k->wake, &until) == 0;
        if (atomic_load(&k->quit)) break;
        if (woke) atomic_store_explicit(&k->wake_pending, 0, memory_order_release);
        struct timespec now;
        clock_gettime(CLOCK_MONOTONIC, &now);
        /* A lost stream reopens at once; one that failed to open retries every 2 s. */
        pthread_mutex_lock(&aas_mu);
        int retry = !k->stream && now.tv_sec - last_open.tv_sec >= 2;
        if ((atomic_load(&k->disconnected) || retry) && !atomic_load(&k->quit)) {
            close_stream(k);
            aaudio_result_t rc = open_stream(k);
            last_open = now;
            last_xruns = -1;
            if (++k->reopens <= 16 || rc == AAUDIO_OK)
                fprintf(stderr, "PREY_AASINK_REOPEN %s\n", AAudio_convertResultToText(rc));
            if (rc == AAUDIO_OK) apply_run_state(k);
            else atomic_store(&k->paused, 1);   /* keep the virtual clock running */
        }
        pthread_mutex_unlock(&aas_mu);
        if (!woke && atomic_load(&k->paused) && ring_free(k) < k->cap) ring_read(k, NULL, k->fpb);
        if (woke || atomic_load(&k->paused)) {
            ++k->wakes;
            win64_kernel_set_event(k->event);
        }
        if (k->lowlat && now.tv_sec != last_tune) {
            last_tune = now.tv_sec;
            pthread_mutex_lock(&aas_mu);
            if (k->stream) {
                int xruns = AAudioStream_getXRunCount(k->stream);
                if (k->seen_xruns >= 0) {
                    for (int i = k->seen_xruns; i < xruns; ++i)
                        if (!tune_buffer(k, 0, xruns)) break;
                }
                k->seen_xruns = xruns;
            }
            pthread_mutex_unlock(&aas_mu);
            /* A late Wwise mix is separate from a HAL xrun. Restore producer
             * headroom progressively when the callback actually missed PCM. */
            uint64_t underrun = atomic_load(&k->underrun_frames);
            uint32_t target = atomic_load(&k->target);
            if (underrun != last_underrun && target < k->cap) {
                target += (k->fpb + 1) / 2;
                if (target > k->cap) target = k->cap;
                atomic_store(&k->target, target);
                fprintf(stderr, "PREY_AASINK_LAT event=ring_grow target=%u underrun=%llu\n",
                        target, (unsigned long long)underrun);
            }
            last_underrun = underrun;
        }
        if (now.tv_sec - last_stats.tv_sec >= stats_period) {
            last_stats = now;
            pthread_mutex_lock(&aas_mu);
            log_stats(k, "periodic");
            if (stats_period == 5) log_latency(k, last_xruns);
            if (k->stream) last_xruns = AAudioStream_getXRunCount(k->stream);
            pthread_mutex_unlock(&aas_mu);
        }
    }
    return NULL;
}

/* ---- lifetime ---- */

static void destroy(aas_sink *k, int free_object) {
    pthread_mutex_lock(&aas_mu);
    if (aas_active == k) aas_active = NULL;
    if (!atomic_exchange(&k->dead, 1)) {
        atomic_store(&k->quit, 1);
        close_stream(k);
    }
    pthread_mutex_unlock(&aas_mu);
    if (k->waker_running) {
        sem_post(&k->wake);
        pthread_join(k->waker, NULL);
        k->waker_running = 0;
        log_stats(k, "term");
        sem_destroy(&k->wake);
    }
    free(k->ring);
    k->ring = NULL;
    free(k->tee_data);
    k->tee_data = NULL;
    if (k->out_data) win64_free(k->out_data);
    k->out_data = 0;
    if (free_object) win64_free((uintptr_t)k);
}

/* Replaces L_000181A52010 (CAkSinkXAudio2 creator). rcx = AkOutputSettings,
 * edx = factory flags. Returns 1 when rax holds the result; 0 (only when
 * memory or the Wwise globals are missing) runs the original, which then
 * fails cleanly because no XAudio2 class is registered. */
int prey_aasink_create(CPU *c) {
    pthread_once(&aas_vt_once, build_vtable);
    uint32_t requested = c->rcx ? rd32(c->rcx + 4) >> 12 : 0;
    aas_sink *k = (aas_sink *)(uintptr_t)win64_alloc(sizeof *k, 1);
    if (!k) return 0;
    k->vt = (uintptr_t)aas_vt;
    k->speakers = AK_STEREO_CONFIG;
    k->type = 1;   /* AkAPI_XAudio2: the factory slot this sink takes */
    k->fpb = rd16(GVA(AK_FRAMES));
    k->rate = rd32(GVA(AK_RATE));
    k->refills = rd16(GVA(AK_REFILLS));
    unsigned refills_override = prop_uint("debug.prey.aasink_refills", 0, 60);
    if (refills_override >= 2 && refills_override <= 8) k->refills = refills_override;
    if (!k->refills) k->refills = 4;
    if (k->refills < 2) k->refills = 2;
    if (k->refills > 8) k->refills = 8;
    k->event = rd64(GVA(AK_PROCESS_EVENT));
    if (!k->fpb || k->fpb > 8192 || !k->rate || !k->event) {
        fprintf(stderr, "PREY_AASINK_FAIL settings frames=%u rate=%u event=0x%llx\n", k->fpb, k->rate,
                (unsigned long long)k->event);
        win64_free((uintptr_t)k);
        return 0;
    }
    k->cap = k->fpb * k->refills;
    k->lowlat = prop_uint("debug.prey.aasink_lowlat", 1, 1);
    atomic_store(&k->target, k->lowlat && !(refills_override >= 2 && refills_override <= 8)
                 ? k->fpb + 3 * k->fpb / 4 : k->cap);
    if (prop_uint("debug.prey.ak_ring", 0, 1)) {
        k->cap += k->fpb;
        atomic_fetch_add(&k->target, k->fpb);
    }
    unsigned tee_seconds = prop_uint("debug.prey.aasink_tee", 0, 240);
    if (tee_seconds && !atomic_exchange(&aas_tee_claimed, 1)) {
        k->tee_capacity = (uint64_t)k->rate * tee_seconds;
        k->tee_data = calloc((size_t)k->tee_capacity * AAS_CHANNELS, sizeof(float));
        if (!k->tee_data) k->tee_capacity = 0;
    }
    k->ring = calloc((size_t)k->cap * AAS_CHANNELS, sizeof(float));
    k->out_data = win64_alloc((size_t)k->fpb * AAS_CHANNELS * sizeof(float), 1);
    if (!k->ring || !k->out_data || sem_init(&k->wake, 0, 0)) {
        destroy(k, 1);
        return 0;
    }
    k->out_config = AK_STEREO_CONFIG;
    k->out_state = AK_DATA_NEEDED;
    k->out_max = (uint16_t)k->fpb;
    k->out_valid = 0;
    pthread_mutex_lock(&aas_mu);
    aaudio_result_t rc = open_stream(k);
    pthread_mutex_unlock(&aas_mu);
    if (rc != AAUDIO_OK)
        fprintf(stderr, "PREY_AASINK_FAIL open %s; silent until AAudio opens\n", AAudio_convertResultToText(rc));
    atomic_store(&k->paused, 1);
    if (pthread_create(&k->waker, NULL, aas_waker, k)) {
        sem_destroy(&k->wake);
        destroy(k, 1);
        return 0;
    }
    k->waker_running = 1;
    pthread_setname_np(k->waker, "PreyAudioWake");
    pthread_mutex_lock(&aas_mu);
    aas_active = k;
    pthread_mutex_unlock(&aas_mu);
    wr32(GVA(AK_LAST_API), 1);
    fprintf(stderr, "PREY_AASINK create sink=0x%llx rate=%u frames=%u refills=%u requested_mask=0x%x flags=0x%x lowlat=%d target=%u\n",
            (unsigned long long)(uintptr_t)k, k->rate, k->fpb, k->refills, requested, (unsigned)c->rdx, k->lowlat, atomic_load(&k->target));
    c->rax = (uintptr_t)k;
    return 1;
}

void prey_aasink_pause(int paused) {
    pthread_mutex_lock(&aas_mu);
    aas_app_paused = paused != 0;
    int active = aas_active && !atomic_load(&aas_active->dead);
    if (active) apply_run_state(aas_active);
    pthread_mutex_unlock(&aas_mu);
    fprintf(stderr, "PREY_AASINK_APP_PAUSE paused=%d active=%d\n", paused != 0, active);
}

/* ---- guest-visible methods ---- */

typedef struct {
    float *data;
    uint64_t frames, dropped;
    uint32_t rate, channels;
} tee_job;

static void put16(FILE *f, uint16_t v) { fputc(v & 255, f); fputc(v >> 8, f); }
static void put32(FILE *f, uint32_t v) { put16(f, (uint16_t)v); put16(f, (uint16_t)(v >> 16)); }

static void *write_tee(void *arg) {
    tee_job *job = arg;
    char path[512];
    const char *files = getenv("PREY_FILES_DIR");
    snprintf(path, sizeof path, "%s/aasink-tee.wav", files ? files : ".");
    FILE *f = fopen(path, "wb");
    if (f) {
        uint32_t data_bytes = (uint32_t)(job->frames * job->channels * sizeof(float));
        fwrite("RIFF", 1, 4, f); put32(f, 36 + data_bytes); fwrite("WAVEfmt ", 1, 8, f);
        put32(f, 16); put16(f, 3); put16(f, (uint16_t)job->channels); put32(f, job->rate);
        put32(f, job->rate * job->channels * sizeof(float)); put16(f, job->channels * sizeof(float)); put16(f, 32);
        fwrite("data", 1, 4, f); put32(f, data_bytes);
        fwrite(job->data, sizeof(float), (size_t)job->frames * job->channels, f);
        fclose(f);
        fprintf(stderr, "PREY_AASINK_TEE wrote %s frames=%llu dropped=%llu\n", path,
                (unsigned long long)job->frames, (unsigned long long)job->dropped);
    } else fprintf(stderr, "PREY_AASINK_TEE open_failed %s\n", path);
    free(job->data); free(job);
    return NULL;
}

static void finish_tee(aas_sink *k) {
    if (!k->tee_data || k->tee_started || k->tee_frames < k->tee_capacity) return;
    tee_job *job = calloc(1, sizeof *job);
    if (!job) { k->tee_started = 1; free(k->tee_data); k->tee_data = NULL; return; }
    job->data = k->tee_data; job->frames = k->tee_frames; job->dropped = k->tee_dropped;
    job->rate = k->rate; job->channels = AAS_CHANNELS;
    k->tee_data = NULL; k->tee_started = 1;
    pthread_t thread;
    if (!pthread_create(&thread, NULL, write_tee, job)) pthread_detach(thread);
    else { free(job->data); free(job); }
}

static void pass_data(aas_sink *k) {
    uint32_t frames = k->out_valid;
    if (frames > k->fpb) frames = k->fpb;
    if (!frames || !k->out_data) return;
    float peak = ring_write(k, (const float *)(uintptr_t)k->out_data, frames);
    finish_tee(k);
    uint32_t bits;
    memcpy(&bits, &peak, 4);   /* non-negative floats order like their bits */
    if (bits > atomic_load_explicit(&k->peak_bits, memory_order_relaxed))
        atomic_store_explicit(&k->peak_bits, bits, memory_order_relaxed);
    atomic_store_explicit(&k->primed, 1, memory_order_relaxed);
    if (++k->passes == 1 || (peak > 0.f && k->passes < 4096 && !(k->passes & (k->passes - 1))))
        fprintf(stderr, "PREY_AASINK_PCM pass=%llu frames=%u peak=%g\n", (unsigned long long)k->passes, frames,
                (double)peak);
}

int prey_aasink_dispatch(CPU *c, uint64_t target) {
    if (target < AAS_BASE || target >= AAS_BASE + AAS_SLOTS * 8 || (target & 7)) return 0;
    unsigned slot = (unsigned)((target - AAS_BASE) / 8);
    aas_sink *k = (aas_sink *)(uintptr_t)c->rcx;
    if (!aas_seen[slot]) {
        aas_seen[slot] = 1;
        fprintf(stderr, "PREY_AASINK slot=%u\n", slot);
    }
    if (!k || k->vt != (uintptr_t)aas_vt) {
        fprintf(stderr, "PREY_AASINK_BAD_THIS slot=%u this=0x%llx\n", slot, (unsigned long long)c->rcx);
        c->rax = 0;
        return 1;
    }
    {
        /* The thread that renders Wwise's mix (AK::EventManager) calls the sink every buffer. In
         * combat it starved behind the render/main/worker threads (2026-11-21: 44 480 frames of
         * underrun). Give it Android's audio priority once (nice -16, what
         * Process.THREAD_PRIORITY_AUDIO allows an app). */
        static _Thread_local int boosted;
        if (!boosted) {
            boosted = 1;
            int before = getpriority(PRIO_PROCESS, 0);
            int ok = setpriority(PRIO_PROCESS, 0, -16) == 0;
            fprintf(stderr, "PREY_AASINK_PRIORITY tid=%d nice=%d->%d ok=%d\n", (int)gettid(), before, getpriority(PRIO_PROCESS, 0), ok);
        }
    }
    switch (slot) {
    case SLOT_DTOR:
        destroy(k, (c->rdx & 1) != 0);
        c->rax = (uintptr_t)k;
        break;
    case SLOT_TERM:
        destroy(k, 1);
        c->rax = 1;
        break;
    case SLOT_RESET:
        pthread_mutex_lock(&aas_mu);
        k->started = 1;
        apply_run_state(k);
        pthread_mutex_unlock(&aas_mu);
        fprintf(stderr, "PREY_AASINK_RESET started app_paused=%d\n", aas_app_paused);
        c->rax = 1;
        break;
    case SLOT_DATA_NEEDED: {
        uint32_t buffers = buffers_needed(k);
        if (c->rdx) wr32(c->rdx, buffers);
        c->rax = c->rdx ? 1 : 2;
        break;
    }
    case SLOT_STARVED:
        c->rax = (uint64_t)atomic_load_explicit(&k->starved, memory_order_relaxed);
        break;
    case SLOT_RESET_STARVED:
        atomic_store_explicit(&k->starved, 0, memory_order_relaxed);
        break;
    case SLOT_PASS_DATA:
        {
            static _Thread_local int configured;
            if (!configured) {
                configured = 1;
                configure_mixer_affinity();
            }
        }
        pass_data(k);
        break;
    case SLOT_PASS_SILENCE:
        ring_write(k, NULL, k->fpb);
        finish_tee(k);
        ++k->silences;
        break;
    case SLOT_WAIT_MS:
        /* Two buffer periods, as the WASAPI sink: the event normally comes first. */
        c->rax = (uint64_t)k->fpb * 1000u / k->rate * 2u;
        break;
    default:
        fprintf(stderr, "PREY_AASINK_UNKNOWN slot=%u\n", slot);
        c->rax = 0;
        break;
    }
    return 1;
}
