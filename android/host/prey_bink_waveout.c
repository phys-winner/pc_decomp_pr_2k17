/* WinMM waveOut over AAudio, for Bink's own waveOut sound driver (BinkOpenWaveOut).
 *
 * The game asks Bink for XAudio2 output (BinkSetSoundSystem2(BinkOpenXAudio2, IXAudio2 *, ...)),
 * and the port has no XAudio2; bootstrap.c binds that import to BinkOpenWaveOut instead, which
 * plays through these calls. Each waveOutOpen is one AAudio stream (PCM16 at the movie's rate and
 * channel count, Android resamples); waveOutWrite queues the guest WAVEHDR, and the data callback
 * drains the queue in order, marking each header WHDR_DONE when its bytes are played (Bink polls
 * the flag). Volume is the waveOutSetVolume value (low word left, high word right). */
#include "win64.h"
#include "prey_bink_resample.h"
#include <aaudio/AAudio.h>
#include <inttypes.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <sys/system_properties.h>

#define WOUTS 8
#define QUEUE 64
#define WHDR_DONE 1u
#define WHDR_PREPARED 2u
#define WHDR_INQUEUE 0x10u
#define HANDLE_BASE UINT64_C(0xB1A40000)

typedef struct {
    int used, paused, async_open, output_failed;
    pthread_t opener;
    unsigned channels, bits;
    AAudioStream *stream;
    pthread_mutex_t mu;
    uint64_t queue[QUEUE];      /* guest WAVEHDR addresses in play order */
    unsigned head, count;
    uint32_t offset;            /* bytes of queue[head] already played */
    float gain[2];
    unsigned rate, output_rate;
    bink_resampler resampler;
    int trace, trace_ready;
    uint64_t callback_frames, media_frames;
    struct { uint64_t start, media; unsigned count, filled; } history[32];
    unsigned history_count;
    int starving;               /* the queue ran dry: wait for PREBUFFER_MS of data again */
    uint64_t underruns, played_frames, silent_frames;
    uint64_t total_played, last_drain, empty_frames, prebuffer_frames, paused_frames;
    int drained;
    unsigned char *dump;
    size_t captured;
    pthread_t dump_thread;
    pthread_cond_t dump_ready;
    int dump_closing;
} wout;
/* Prime at startup and after clustered short feeds. For an isolated queue
 * drain, resume on the first header so a seek does not incur a second preroll. */
#define PREBUFFER_MS 120u
static pthread_once_t resampler_once = PTHREAD_ONCE_INIT;
static wout outs[WOUTS];
static pthread_mutex_t outs_mu = PTHREAD_MUTEX_INITIALIZER;

/* The diagnostic captures dequeued PCM before gain or zero-fill. Disk I/O
 * under the queue mutex can delay both the callback and the next waveOutWrite. */
#define DUMP_LIMIT (5u << 20)
#define DUMP_CHUNK (64u << 10)
static pthread_mutex_t dump_file_mu = PTHREAD_MUTEX_INITIALIZER;

static void *wave_dump_writer(void *user) {
    wout *w = user;
    const char *files = getenv("PREY_FILES_DIR");
    char path[512];
    snprintf(path, sizeof path, "%s/waveout-%u.raw", files ? files : ".", w->rate);
    size_t saved = 0;
    while (saved < DUMP_LIMIT) {
        pthread_mutex_lock(&w->mu);
        while (!w->dump_closing && w->captured - saved < DUMP_CHUNK)
            pthread_cond_wait(&w->dump_ready, &w->mu);
        size_t end = w->captured;
        int closing = w->dump_closing;
        pthread_mutex_unlock(&w->mu);
        if (end > saved) {
            pthread_mutex_lock(&dump_file_mu);
            FILE *f = fopen(path, "ab");
            size_t bytes = 0;
            if (f) {
                long pos = fseek(f, 0, SEEK_END) == 0 ? ftell(f) : -1;
                if (pos >= 0 && pos < DUMP_LIMIT) {
                    bytes = end - saved;
                    if (bytes > DUMP_LIMIT - pos) bytes = DUMP_LIMIT - pos;
                    bytes = fwrite(w->dump + saved, 1, bytes, f);
                }
                fclose(f);
            }
            pthread_mutex_unlock(&dump_file_mu);
            if (bytes != end - saved) break;
            saved = end;
        }
        if (closing) break;
    }
    return NULL;
}

static void start_wave_dump(wout *w) {
    char prop[PROP_VALUE_MAX] = {0};
    __system_property_get("debug.prey.wavedump", prop);
    if (prop[0] != '1') return;
    w->dump = malloc(DUMP_LIMIT);
    if (!w->dump) return;
    if (!pthread_cond_init(&w->dump_ready, NULL)) {
        if (!pthread_create(&w->dump_thread, NULL, wave_dump_writer, w)) return;
        pthread_cond_destroy(&w->dump_ready);
    }
    free(w->dump);
    w->dump = NULL;
}

static uint32_t hdr32(uint64_t hdr, unsigned off) { uint32_t v; memcpy(&v, (const void *)(uintptr_t)(hdr + off), 4); return v; }
static void hdr_flags(uint64_t hdr, uint32_t set, uint32_t clear) {
    _Atomic uint32_t *flags = (_Atomic uint32_t *)(uintptr_t)(hdr + 24);
    uint32_t old = atomic_load(flags);
    while (!atomic_compare_exchange_weak(flags, &old, (old & ~clear) | set)) {}
}

static aaudio_data_callback_result_t pull(AAudioStream *stream, void *user, void *audio, int32_t frames) {
    (void)stream;
    wout *w = user;
    int16_t *out = audio;
    size_t bytes = (size_t)frames * w->channels * 2;
    size_t done = 0;
    pthread_mutex_lock(&w->mu);
    if (w->starving) {
        uint64_t queued = 0;
        for (unsigned i = 0; i < w->count; ++i) queued += hdr32(w->queue[(w->head + i) % QUEUE], 8);
        queued -= w->offset;
        uint64_t want = (uint64_t)w->rate * w->channels * (w->bits / 8) * PREBUFFER_MS / 1000;
        if (queued >= want) w->starving = 0;
    }
    while (!w->starving && done < bytes && w->count && !w->paused) {
        uint64_t hdr = w->queue[w->head];
        uint64_t data;
        memcpy(&data, (const void *)(uintptr_t)hdr, 8);
        uint32_t length = hdr32(hdr, 8);
        if (w->rate != w->output_rate) {
            unsigned used;
            unsigned frames_out = bink_resample(&w->resampler, (void *)(uintptr_t)(data + w->offset),
                    (length - w->offset) / 4, out + done / 2, (bytes - done) / 4, &used);
            done += frames_out * 4;
            w->offset += used * 4;
            /* WinMM drops a trailing partial sample in a malformed header. */
            if (length - w->offset < 4) w->offset = length;
            goto advanced;
        }
        uint32_t take = length - w->offset;
        if (take > bytes - done) take = (uint32_t)(bytes - done);
        if (w->bits == 16) memcpy((char *)out + done, (const void *)(uintptr_t)(data + w->offset), take);
        else {
            /* 8-bit unsigned: widen (one output sample per input byte). */
            const uint8_t *src = (const uint8_t *)(uintptr_t)(data + w->offset);
            take /= 2;
            if (take > length - w->offset) take = length - w->offset;
            for (uint32_t i = 0; i < take; ++i) ((int16_t *)((char *)out + done))[i] = (int16_t)((src[i] - 128) << 8);
            done += (size_t)take * 2;
            w->offset += take;
            goto advanced;
        }
        done += take;
        w->offset += take;
    advanced:
        if (w->offset >= length) {
            hdr_flags(hdr, WHDR_DONE, WHDR_INQUEUE);
            w->head = (w->head + 1) % QUEUE;
            --w->count;
            w->offset = 0;
        }
    }
    if (done) w->drained = 0;
    if (done < bytes && !w->paused && !w->starving && !w->drained) {
        /* Ran dry mid-buffer: an underrun (silence at the end of this callback). */
        uint64_t position = w->total_played + done / (w->channels * 2);
        w->starving = w->underruns && position - w->last_drain < (uint64_t)w->output_rate * PREBUFFER_MS / 1000;
        w->last_drain = position;
        w->drained = 1;
        ++w->underruns;
    }
    if (w->dump && done && w->captured < DUMP_LIMIT) {
        size_t left = DUMP_LIMIT - w->captured;
        size_t n = done < left ? done : left;
        size_t prev = w->captured;
        memcpy(w->dump + prev, out, n);
        w->captured += n;
        if (prev / DUMP_CHUNK != w->captured / DUMP_CHUNK) pthread_cond_signal(&w->dump_ready);
    }
    w->played_frames += done / (w->channels * 2);
    if (w->trace) {
        unsigned i = w->history_count++ % 32;
        w->history[i].start = w->callback_frames;
        w->history[i].media = w->media_frames;
        w->history[i].count = frames;
        w->history[i].filled = done / (w->channels * 2);
        w->callback_frames += frames;
        w->media_frames += w->history[i].filled;
    }
    w->total_played += done / (w->channels * 2);
    unsigned missing = (unsigned)((bytes - done) / (w->channels * 2));
    w->silent_frames += missing;
    if (w->paused) w->paused_frames += missing;
    else if (!w->count) w->empty_frames += missing;
    else w->prebuffer_frames += missing;
    if (w->played_frames + w->silent_frames >= (uint64_t)w->output_rate * 10) {
        fprintf(stderr, "PREY_WAVEOUT_STATS rate=%u played=%llu silent=%llu underruns=%llu queued=%u empty=%llu prebuffer=%llu paused=%llu\n", w->rate,
                (unsigned long long)w->played_frames, (unsigned long long)w->silent_frames,
                (unsigned long long)w->underruns, w->count, (unsigned long long)w->empty_frames,
                (unsigned long long)w->prebuffer_frames, (unsigned long long)w->paused_frames);
        w->empty_frames = w->prebuffer_frames = w->paused_frames = 0;
        w->played_frames = w->silent_frames = 0;
    }
    float gl = w->gain[0], gr = w->gain[1];
    pthread_mutex_unlock(&w->mu);
    memset((char *)out + done, 0, bytes - done);
    if (gl != 1.0f || gr != 1.0f) {
        size_t samples = done / 2;
        for (size_t i = 0; i < samples; ++i) {
            float g = w->channels == 2 ? (i & 1 ? gr : gl) : gl;
            out[i] = (int16_t)(out[i] * g);
        }
    }
    return AAUDIO_CALLBACK_RESULT_CONTINUE;
}

static wout *handle_out(uint64_t h) {
    if (h < HANDLE_BASE || h >= HANDLE_BASE + WOUTS) return NULL;
    wout *w = &outs[h - HANDLE_BASE];
    return w->used ? w : NULL;
}

static void finish(CPU *c, uint64_t value) { c->rax = value; c->rsp += 8; }

extern int prey_bink_opening_neuromod(void);

static void *start_output(void *user) {
    wout *w = user;
    AAudioStreamBuilder *b = NULL;
    if (AAudio_createStreamBuilder(&b) == AAUDIO_OK) {
        AAudioStreamBuilder_setFormat(b, AAUDIO_FORMAT_PCM_I16);
        AAudioStreamBuilder_setChannelCount(b, w->channels);
        AAudioStreamBuilder_setSampleRate(b, (int32_t)w->output_rate);
        AAudioStreamBuilder_setUsage(b, AAUDIO_USAGE_GAME);
        AAudioStreamBuilder_setContentType(b, AAUDIO_CONTENT_TYPE_MOVIE);
        AAudioStreamBuilder_setPerformanceMode(b, AAUDIO_PERFORMANCE_MODE_LOW_LATENCY);
        AAudioStreamBuilder_setDataCallback(b, pull, w);
        if (AAudioStreamBuilder_openStream(b, &w->stream) != AAUDIO_OK) {
            w->stream = NULL;
            if (w->output_rate != w->rate) {
                pthread_mutex_lock(&w->mu);
                w->output_rate = w->rate;
                pthread_mutex_unlock(&w->mu);
                AAudioStreamBuilder_setSampleRate(b, (int32_t)w->rate);
                if (AAudioStreamBuilder_openStream(b, &w->stream) != AAUDIO_OK) w->stream = NULL;
            }
        }
        AAudioStreamBuilder_delete(b);
    }
    if (w->stream && AAudioStream_getPerformanceMode(w->stream)==AAUDIO_PERFORMANCE_MODE_LOW_LATENCY) {
        int32_t burst=AAudioStream_getFramesPerBurst(w->stream);
        if (burst>0) AAudioStream_setBufferSizeInFrames(w->stream,2*burst);
    }
    if (w->stream && AAudioStream_requestStart(w->stream) != AAUDIO_OK) {
        AAudioStream_close(w->stream);
        w->stream = NULL;
    }
    pthread_mutex_lock(&w->mu);
    w->trace_ready = w->stream != NULL;
    if (!w->stream) {
        w->output_failed = 1;
        while (w->count) {
            hdr_flags(w->queue[w->head], WHDR_DONE, WHDR_INQUEUE);
            w->head = (w->head + 1) % QUEUE;
            --w->count;
        }
    }
    pthread_mutex_unlock(&w->mu);
    return NULL;
}

/* 1 when handled (result in rax, return address popped). */
/* Called while the stream owner's mutex is held. Reset/close also sample the
 * tail after Bink has finished queuing its last PCM buffer. */
static void trace_audio_position(wout *w) {
    if (!w->trace || !w->trace_ready) return;
    int64_t pos, ns;
    if (AAudioStream_getTimestamp(w->stream, CLOCK_MONOTONIC, &pos, &ns) != AAUDIO_OK || pos < 0)
        return;
    for (unsigned j = 0; j < 32 && j < w->history_count; ++j) {
        unsigned i = (w->history_count - 1 - j) % 32;
        uint64_t offset = (uint64_t)pos - w->history[i].start;
        if (offset >= w->history[i].count) continue;
        uint64_t filled = w->history[i].filled;
        uint64_t media = w->history[i].media + (offset < filled ? offset : filled);
        fprintf(stderr, "PREY_AV_AUDIO ns=%" PRId64 " device=%" PRId64 " media=%" PRIu64 " rate=%u\n",
                ns, pos, media, w->output_rate);
        break;
    }
}

void prey_waveout_trace_video(void) {
    if (pthread_mutex_trylock(&outs_mu)) return;
    for (unsigned i = 0; i < WOUTS; ++i) {
        wout *w = &outs[i];
        if (!w->used || pthread_mutex_trylock(&w->mu)) continue;
        trace_audio_position(w);
        pthread_mutex_unlock(&w->mu);
    }
    pthread_mutex_unlock(&outs_mu);
}

int prey_waveout_import(CPU *c, const char *name) {
    if (strncmp(name, "waveOut", 7)) return 0;
    const char *op = name + 7;
    if (!strcmp(op, "Open")) {
        /* (HWAVEOUT *out, UINT device, const WAVEFORMATEX *format, DWORD_PTR callback, DWORD_PTR instance, DWORD flags) */
        uint64_t format = c->r8, flags = win64_argument(c, 5);
        uint16_t tag, channels, bits;
        uint32_t rate;
        memcpy(&tag, win64_pointer(format, 2, 0), 2);
        memcpy(&channels, win64_pointer(format + 2, 2, 0), 2);
        memcpy(&rate, win64_pointer(format + 4, 4, 0), 4);
        memcpy(&bits, win64_pointer(format + 14, 2, 0), 2);
        static unsigned logged;
        if (logged < 8) { ++logged; fprintf(stderr, "PREY_WAVEOUT open tag=%u channels=%u rate=%u bits=%u flags=0x%" PRIx64 "\n", tag, channels, rate, bits, flags); }
        if (tag != 1 || !channels || channels > 2 || (bits != 8 && bits != 16) || !rate) { finish(c, 32); return 1; } /* WAVERR_BADFORMAT */
        if (flags & 1) { finish(c, 0); return 1; }                                                                   /* WAVE_FORMAT_QUERY */
        pthread_mutex_lock(&outs_mu);
        unsigned slot = 0;
        while (slot < WOUTS && outs[slot].used) ++slot;
        if (slot == WOUTS) { pthread_mutex_unlock(&outs_mu); finish(c, 4); return 1; }                               /* MMSYSERR_ALLOCATED */
        wout *w = &outs[slot];
        memset(w, 0, sizeof *w);
        char trace_prop[PROP_VALUE_MAX];
        w->trace = __system_property_get("debug.prey.avtrace",trace_prop) && !strcmp(trace_prop,"1");
        pthread_mutex_init(&w->mu, NULL);
        w->channels = channels; w->bits = bits; w->gain[0] = w->gain[1] = 1.0f; w->rate = w->output_rate = rate; w->starving = 1;
        if (prey_bink_opening_neuromod() && rate == 44100 && bits == 16 && channels == 2) {
            pthread_once(&resampler_once, bink_init_coefficients);
            bink_reset_resampler(&w->resampler);
            w->output_rate = 48000;
        }
        start_wave_dump(w);
        /* The injection movie opens several seconds before its first decode.
         * Accept wave headers immediately while Android starts the audio route. */
        if (prey_bink_opening_neuromod() && !pthread_create(&w->opener, NULL, start_output, w))
            w->async_open = 1;
        else
            start_output(w);
        w->used = 1;
        pthread_mutex_unlock(&outs_mu);
        uint64_t handle = HANDLE_BASE + slot;
        if (c->rcx) memcpy(win64_pointer(c->rcx, 8, 1), &handle, 8);
        if (w->async_open) fprintf(stderr, "PREY_WAVEOUT stream slot=%u opening=async\n", slot);
        else fprintf(stderr, "PREY_WAVEOUT stream slot=%u aaudio=%d\n", slot, w->stream != NULL);
        finish(c, 0);
        return 1;
    }
    wout *w = handle_out(c->rcx);
    if (!w) { finish(c, 5); return 1; }                                                                              /* MMSYSERR_INVALHANDLE */
    if (!strcmp(op, "PrepareHeader")) { hdr_flags(c->rdx, WHDR_PREPARED, 0); finish(c, 0); return 1; }
    if (!strcmp(op, "UnprepareHeader")) {
        if (hdr32(c->rdx, 24) & WHDR_INQUEUE) { finish(c, 33); return 1; }                                          /* WAVERR_STILLPLAYING */
        hdr_flags(c->rdx, 0, WHDR_PREPARED);
        finish(c, 0);
        return 1;
    }
    if (!strcmp(op, "Write")) {
        pthread_mutex_lock(&w->mu);
        trace_audio_position(w);
        if (w->output_failed) {
            hdr_flags(c->rdx, WHDR_DONE, WHDR_INQUEUE);
            pthread_mutex_unlock(&w->mu);
            finish(c, 0);
            return 1;
        }
        if (w->count == QUEUE) { pthread_mutex_unlock(&w->mu); finish(c, 11); return 1; }
        hdr_flags(c->rdx, WHDR_INQUEUE, WHDR_DONE);
        w->queue[(w->head + w->count) % QUEUE] = c->rdx;
        ++w->count;
        pthread_mutex_unlock(&w->mu);
        finish(c, 0);
        return 1;
    }
    if (!strcmp(op, "Reset") || !strcmp(op, "Close")) {
        pthread_mutex_lock(&w->mu);
        trace_audio_position(w);
        while (w->count) {
            hdr_flags(w->queue[w->head], WHDR_DONE, WHDR_INQUEUE);
            w->head = (w->head + 1) % QUEUE;
            --w->count;
        }
        w->offset = 0;
        if (w->output_rate != w->rate) bink_reset_resampler(&w->resampler);
        w->paused = 0;
        w->starving = 1;
        w->drained = 0;
        pthread_mutex_unlock(&w->mu);
        if (!strcmp(op, "Close")) {
            if (w->async_open) pthread_join(w->opener, NULL);
            pthread_mutex_lock(&w->mu);
            w->trace_ready = 0;
            pthread_mutex_unlock(&w->mu);
            if (w->stream) { AAudioStream_requestStop(w->stream); AAudioStream_close(w->stream); }
            pthread_mutex_lock(&outs_mu);
            if (w->dump) {
                pthread_mutex_lock(&w->mu);
                w->dump_closing = 1;
                pthread_cond_signal(&w->dump_ready);
                pthread_mutex_unlock(&w->mu);
                pthread_join(w->dump_thread, NULL);
                pthread_cond_destroy(&w->dump_ready);
                free(w->dump);
            }
            pthread_mutex_destroy(&w->mu);
            w->stream = NULL;
            w->used = 0;
            pthread_mutex_unlock(&outs_mu);
        }
        finish(c, 0);
        return 1;
    }
    if (!strcmp(op, "Pause")) { pthread_mutex_lock(&w->mu); w->paused = 1; pthread_mutex_unlock(&w->mu); finish(c, 0); return 1; }
    if (!strcmp(op, "Restart")) { pthread_mutex_lock(&w->mu); w->paused = 0; pthread_mutex_unlock(&w->mu); finish(c, 0); return 1; }
    if (!strcmp(op, "SetVolume")) {
        uint32_t v = (uint32_t)c->rdx;
        pthread_mutex_lock(&w->mu);
        w->gain[0] = (v & 0xffff) / 65535.0f;
        w->gain[1] = (v >> 16) / 65535.0f;
        pthread_mutex_unlock(&w->mu);
        finish(c, 0);
        return 1;
    }
    return 0;
}
