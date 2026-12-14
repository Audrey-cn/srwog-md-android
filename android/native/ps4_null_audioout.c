// Android audio-out backend + guest shims.
//
// libSceAudioOut's port layer normally drives CoreAudio. The Android port keeps the guest's
// audio clock pacing (so the mixer thread does not spin - and so the CRIWARE Sofdec2 video
// clock is NEVER disturbed, M2b hard constraint) and now writes the grains to the speaker
// through NDK AAudio (M2b, 2026-12-14):
//   * fmt 0..7 receive unchanged (S16/float x mono/stereo/8ch/8ch-STD, the desktop's
//     audio_format_info table) - every grain is converted to stereo float with the SAME
//     8ch downmix as the desktop audio_convert (L=FL+0.707(FC+SL+BL), R=FR+0.707(FC+SR+BR),
//     LFE dropped; see pkg/runtime/modules/libSceAudioOut/ps4_audioout.c:957).
//   * pace_grain()'s monotonic-clock throttle paces the guest audio clock (the ring buffer
//     sits beside it, never replaces it); at 2x fast-forward its period shrinks 1/speed so
//     the throttle never drags the sped-up guest back to 1x (ring_push drops instead).
//   * converted grains go to a ring buffer whose CONSUMER (the AAudio data callback) is
//     wait-free (atomic indices only - "0 爆音/0 死锁" side); producers take one short
//     critical section because CRIWARE's movie audio can submit from a second thread
//     (multi-producer safety > a producer-side lock; the callback never blocks).
//   * ps4_audioout_aaudio_pause/resume (window_android.cpp lifecycle): pause the stream on
//     background and drop stale ring data, restart on foreground.
//   * periodic "AAudio rms=..." logcat for the M2b gate (rms > 0 = real sound).
// The guest shims (shim_sceAudioOut*) exist here because M0_SKIP_DESKTOP excludes the real
// libSceAudioOut module; without them the runtime's "unimplemented host shim" fallback spams
// one WARN per call (one run produced a 356 MB log).

#include <aaudio/AAudio.h>
#include <android/log.h>
#include <math.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "ps4_audioout_internal.h"
#include "ps4_vblank_clock.h"
#include "ps4_wsola.h"
#include "recomp_context.h"

#define NULL_AUDIO_PORTS 25

// ---------------------------------------------------------------------------
// M2b AAudio output: lock-free (consumer side) stereo-float ring + AAudio stream.
// ---------------------------------------------------------------------------
#define RING_FRAMES 16384u /* per port, power of two; ~341 ms at 48 kHz */
#define RING_MASK (RING_FRAMES - 1u)

/* Per-port SPSC ring (desktop parity: the desktop keeps per-port queues and mixes at
 * playback - see ps4_audioout.c audio_port_push + the host output thread). Mixing at
 * the consumer is what keeps the sink at exactly 1x realtime no matter how many ports
 * submit. Producer = the game's audio thread for that port; consumer = AAudio callback. */
typedef struct AudioRing {
    float *buf;                 /* RING_FRAMES*2 stereo floats, lazy-allocated */
    _Atomic uint32_t write_pos; /* frames, producer-owned bump */
    _Atomic uint32_t read_pos;  /* frames, consumer-owned */
} AudioRing;

typedef struct NullAudioPort {
    int used;
    uint32_t len;
    uint32_t freq;
    uint32_t fmt; /* M2b: low byte of sceAudioOutOpen param (0..7), for grain conversion */
    uint64_t next_us;
    AudioRing ring;     /* M2b: per-port SPSC ring, mixed by the AAudio callback */
    Ps4WsolaState wsola; /* M6 Wave 1: per-port 2x WSOLA time-stretcher (producer side only) */
} NullAudioPort;

static NullAudioPort g_ports[NULL_AUDIO_PORTS];
static pthread_mutex_t g_ports_lock = PTHREAD_MUTEX_INITIALIZER;

static AAudioStream *g_stream = NULL;
static pthread_mutex_t g_push_lock = PTHREAD_MUTEX_INITIALIZER; /* producers only */
static _Atomic int g_stream_started = 0;
static _Atomic uint64_t g_frames_pushed = 0;
static _Atomic uint64_t g_frames_played = 0;
static _Atomic uint64_t g_dropped_frames = 0;
/* RMS accumulators: only touched under g_push_lock (avoid libatomic double ops). */
static double g_rms_accum = 0.0;
static uint32_t g_rms_frames = 0;

static void ring_push(NullAudioPort *p, const float *stereo, uint32_t frames) {
    if (!p || !p->ring.buf) return;
    pthread_mutex_lock(&g_push_lock);
    uint32_t w = atomic_load_explicit(&p->ring.write_pos, memory_order_relaxed);
    uint32_t r = atomic_load_explicit(&p->ring.read_pos, memory_order_acquire);
    uint32_t used = w - r;
    if (used + frames > RING_FRAMES) {
        /* Consumer is behind (or the stream is paused): drop the oldest so latency
         * stays bounded. Never block - pacing stays the guest clock's job. */
        uint32_t need = used + frames - RING_FRAMES;
        atomic_store_explicit(&p->ring.read_pos, r + need, memory_order_release);
        atomic_fetch_add_explicit(&g_dropped_frames, need, memory_order_relaxed);
    }
    double sq = 0.0;
    for (uint32_t i = 0; i < frames; i++) {
        p->ring.buf[((w + i) & RING_MASK) * 2 + 0] = stereo[i * 2 + 0];
        p->ring.buf[((w + i) & RING_MASK) * 2 + 1] = stereo[i * 2 + 1];
        sq += (double)stereo[i * 2 + 0] * stereo[i * 2 + 0] +
              (double)stereo[i * 2 + 1] * stereo[i * 2 + 1];
    }
    atomic_store_explicit(&p->ring.write_pos, w + frames, memory_order_release);
    atomic_fetch_add_explicit(&g_frames_pushed, frames, memory_order_relaxed);
    g_rms_accum += sq;
    g_rms_frames += frames;
    /* One-shot diagnostics (M2b bring-up): first grain's head samples + first non-zero. */
    {
        static int s_logged_head = 0;
        static int s_logged_nonzero = 0;
        if (!s_logged_head) {
            s_logged_head = 1;
            __android_log_print(ANDROID_LOG_INFO, "PS4AUDIO",
                                "diag first-grain frames=%u s0=%.5f s1=%.5f s2=%.5f s3=%.5f",
                                frames, frames > 0 ? stereo[0] : 0.0f, frames > 0 ? stereo[1] : 0.0f,
                                frames > 1 ? stereo[2] : 0.0f, frames > 1 ? stereo[3] : 0.0f);
        }
        if (!s_logged_nonzero && sq > 0.0) {
            s_logged_nonzero = 1;
            __android_log_print(ANDROID_LOG_INFO, "PS4AUDIO",
                                "diag first NON-ZERO audio at frames_pushed=%llu",
                                (unsigned long long)atomic_load(&g_frames_pushed));
        }
    }
    /* M2b gate evidence: periodic rms (here so the batch path reports too). */
    if (g_rms_frames >= 48000u) { /* ~1 s of audio */
        double acc = g_rms_accum;
        uint32_t nf = g_rms_frames;
        g_rms_accum = 0.0;
        g_rms_frames = 0;
        double rms = nf ? sqrt(acc / ((double)nf * 2.0)) : 0.0;
        __android_log_print(ANDROID_LOG_INFO, "PS4AUDIO",
                            "AAudio rms=%.4f frames_pushed=%llu played=%llu dropped=%llu",
                            rms, (unsigned long long)atomic_load(&g_frames_pushed),
                            (unsigned long long)atomic_load(&g_frames_played),
                            (unsigned long long)atomic_load(&g_dropped_frames));
    }
    pthread_mutex_unlock(&g_push_lock);
}

/* AAudio data callback: wait-free consumer (atomic indices only). Mixes every port's
 * ring (desktop parity) so the sink runs at exactly 1x realtime regardless of how many
 * ports submit; ports with no data contribute silence. */
static aaudio_data_callback_result_t aaudio_cb(AAudioStream *stream, void *userData,
                                               void *audioData, int32_t numFrames) {
    (void)stream;
    (void)userData;
    float *out = (float *)audioData;
    for (int32_t i = 0; i < numFrames; i++) {
        out[i * 2 + 0] = 0.0f;
        out[i * 2 + 1] = 0.0f;
    }
    for (int pi = 0; pi < NULL_AUDIO_PORTS; pi++) {
        NullAudioPort *p = &g_ports[pi];
        if (!p->used || !p->ring.buf) continue;
        uint32_t r = atomic_load_explicit(&p->ring.read_pos, memory_order_relaxed);
        uint32_t w = atomic_load_explicit(&p->ring.write_pos, memory_order_acquire);
        uint32_t available = w - r;
        uint32_t n = (uint32_t)numFrames < available ? (uint32_t)numFrames : available;
        for (uint32_t i = 0; i < n; i++) {
            out[i * 2 + 0] += p->ring.buf[((r + i) & RING_MASK) * 2 + 0];
            out[i * 2 + 1] += p->ring.buf[((r + i) & RING_MASK) * 2 + 1];
        }
        atomic_store_explicit(&p->ring.read_pos, r + n, memory_order_release);
    }
    atomic_fetch_add_explicit(&g_frames_played, (uint64_t)numFrames, memory_order_relaxed);
    return AAUDIO_CALLBACK_RESULT_CONTINUE;
}

static void aaudio_error_cb(AAudioStream *stream, void *userData, aaudio_result_t error) {
    (void)stream;
    (void)userData;
    __android_log_print(ANDROID_LOG_WARN, "PS4AUDIO", "AAudio error callback: %s",
                        AAudio_convertResultToText(error));
    atomic_store(&g_stream_started, 0);
}

/* Lazily start the AAudio stream at the first real grain. `freq` = the port rate. */
static void aaudio_ensure(uint32_t freq) {
    if (atomic_load(&g_stream_started) || g_stream) return;
    pthread_mutex_lock(&g_push_lock);
    if (!g_stream) {
        AAudioStreamBuilder *builder = NULL;
        if (AAudio_createStreamBuilder(&builder) != AAUDIO_OK) {
            __android_log_print(ANDROID_LOG_ERROR, "PS4AUDIO", "AAudio builder FAILED");
            pthread_mutex_unlock(&g_push_lock);
            return;
        }
        AAudioStreamBuilder_setDirection(builder, AAUDIO_DIRECTION_OUTPUT);
        AAudioStreamBuilder_setSharingMode(builder, AAUDIO_SHARING_MODE_SHARED);
        AAudioStreamBuilder_setFormat(builder, AAUDIO_FORMAT_PCM_FLOAT);
        AAudioStreamBuilder_setChannelCount(builder, 2);
        AAudioStreamBuilder_setSampleRate(builder, (int32_t)freq);
        AAudioStreamBuilder_setPerformanceMode(builder, AAUDIO_PERFORMANCE_MODE_LOW_LATENCY);
        AAudioStreamBuilder_setDataCallback(builder, aaudio_cb, NULL);
        AAudioStreamBuilder_setErrorCallback(builder, aaudio_error_cb, NULL);
        aaudio_result_t rr = AAudioStreamBuilder_openStream(builder, &g_stream);
        AAudioStreamBuilder_delete(builder);
        if (rr != AAUDIO_OK || !g_stream) {
            __android_log_print(ANDROID_LOG_ERROR, "PS4AUDIO", "AAudio openStream FAILED: %s",
                                AAudio_convertResultToText(rr));
            g_stream = NULL;
            pthread_mutex_unlock(&g_push_lock);
            return;
        }
        rr = AAudioStream_requestStart(g_stream);
        if (rr == AAUDIO_OK) {
            atomic_store(&g_stream_started, 1);
            __android_log_print(ANDROID_LOG_INFO, "PS4AUDIO",
                                "AAudio STARTED fmt=PCM_FLOAT ch=2 rate=%u burst=%d",
                                freq, AAudioStream_getFramesPerBurst(g_stream));
        } else {
            __android_log_print(ANDROID_LOG_ERROR, "PS4AUDIO", "AAudio start FAILED: %s",
                                AAudio_convertResultToText(rr));
        }
    }
    pthread_mutex_unlock(&g_push_lock);
}

/* M2b lifecycle (window_android.cpp note_lifecycle_event): pause on background,
 * resume on foreground. Dropping the ring on pause prevents stale audio at resume. */
void ps4_audioout_aaudio_pause(void) {
    if (g_stream && atomic_load(&g_stream_started)) {
        AAudioStream_requestPause(g_stream);
        atomic_store(&g_stream_started, 0);
        __android_log_print(ANDROID_LOG_INFO, "PS4AUDIO", "AAudio PAUSED (background)");
    }
    /* Drop whatever is queued: it is stale the moment we come back. */
    pthread_mutex_lock(&g_push_lock);
    for (int i = 0; i < NULL_AUDIO_PORTS; i++) {
        if (g_ports[i].ring.buf) {
            uint32_t w = atomic_load_explicit(&g_ports[i].ring.write_pos, memory_order_relaxed);
            atomic_store_explicit(&g_ports[i].ring.read_pos, w, memory_order_release);
        }
    }
    pthread_mutex_unlock(&g_push_lock);
}

void ps4_audioout_aaudio_resume(void) {
    if (g_stream) {
        aaudio_result_t rr = AAudioStream_requestStart(g_stream);
        if (rr == AAUDIO_OK) {
            atomic_store(&g_stream_started, 1);
            __android_log_print(ANDROID_LOG_INFO, "PS4AUDIO", "AAudio RESUMED (foreground)");
        }
    }
}


/* fmt 0..7 -> (is_float, sample_size, channels); table copied verbatim from
 * pkg/runtime/modules/libSceAudioOut/ps4_audioout.c:932 audio_format_info (the desktop
 * module is excluded on Android, M0_SKIP_DESKTOP). */
static int audio_format_info(uint32_t fmt, int *is_float, uint32_t *ssize, uint32_t *ch) {
    switch (fmt) {
    case 0: *is_float = 0; *ssize = 2; *ch = 1; return 0; /* S16 mono */
    case 1: *is_float = 0; *ssize = 2; *ch = 2; return 0; /* S16 stereo */
    case 2: *is_float = 0; *ssize = 2; *ch = 8; return 0; /* S16 8ch */
    case 3: *is_float = 1; *ssize = 4; *ch = 1; return 0; /* float mono */
    case 4: *is_float = 1; *ssize = 4; *ch = 2; return 0; /* float stereo */
    case 5: *is_float = 1; *ssize = 4; *ch = 8; return 0; /* float 8ch */
    case 6: *is_float = 0; *ssize = 2; *ch = 8; return 0; /* S16 8ch STD */
    case 7: *is_float = 1; *ssize = 4; *ch = 8; return 0; /* float 8ch STD */
    default: return -1;
    }
}

/* One grain -> stereo float, same 8ch downmix as the desktop audio_convert
 * (ps4_audioout.c:974: L=FL+0.707(FC+SL+BL) R=FR+0.707(FC+SR+BR), LFE dropped). */
static void grain_to_stereo(const uint8_t *src, uint32_t fmt, uint32_t frames, float *dst) {
    int is_float = 0;
    uint32_t ssize = 2, ch = 2;
    if (audio_format_info(fmt, &is_float, &ssize, &ch) != 0) {
        memset(dst, 0, (size_t)frames * 2 * sizeof(float));
        return;
    }
    const float k = 0.7071f;
    for (uint32_t f = 0; f < frames; f++) {
        float c[8] = {0};
        for (uint32_t i = 0; i < ch; i++) {
            if (is_float) {
                float v;
                memcpy(&v, src + ((size_t)f * ch + i) * 4, 4);
                c[i] = (v == v) ? v : 0.0f; /* NaN guard, desktop parity */
            } else {
                int16_t s;
                memcpy(&s, src + ((size_t)f * ch + i) * 2, 2);
                c[i] = (float)s * (1.0f / 32768.0f);
            }
        }
        float l, r;
        if (ch == 1) {
            l = r = c[0];
        } else if (ch == 2) {
            l = c[0];
            r = c[1];
        } else {
            l = c[0] + k * c[2] + k * c[4] + k * c[6];
            r = c[1] + k * c[2] + k * c[5] + k * c[7];
        }
        dst[f * 2 + 0] = l;
        dst[f * 2 + 1] = r;
    }
}


static uint64_t audio_now_us(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000ull + (uint64_t)ts.tv_nsec / 1000ull;
}

static NullAudioPort *port_of(int32_t handle) {
    if (handle <= 0 || handle > NULL_AUDIO_PORTS) return NULL;
    NullAudioPort *p = &g_ports[handle - 1];
    return p->used ? p : NULL;
}

// Formats (low byte of sceAudioOutOpen's param) the console accepts; matches
// desktop ps4_audioout.c audio_format_info() (0..7: S16/Float mono/stereo/8ch/8ch-STD).
static int format_known(uint32_t fmt) {
    return fmt <= 7u;
}

int32_t ps4_audioout_port_open(int32_t user, int32_t type, int32_t index, uint32_t len,
                               uint32_t freq, uint32_t param) {
    (void)user; (void)index;
    if (!format_known(param & 0xFFu)) {
        __android_log_print(ANDROID_LOG_WARN, "PS4AUDIO",
                            "port_open REJECTED invalid fmt=0x%x (param=0x%x type=%d len=%u freq=%u)",
                            param & 0xFFu, param, type, len, freq);
        return PS4_AUDIO_OUT_ERROR_INVALID_FORMAT;
    }
    if (len == 0 || len > 2048) {
        __android_log_print(ANDROID_LOG_WARN, "PS4AUDIO",
                            "port_open REJECTED invalid len=%u (param=0x%x type=%d freq=%u)",
                            len, param, type, freq);
        return PS4_AUDIO_OUT_ERROR_INVALID_SIZE;
    }
    if (freq == 0) freq = 48000;
    pthread_mutex_lock(&g_ports_lock);
    for (int32_t i = 0; i < NULL_AUDIO_PORTS; i++) {
        if (!g_ports[i].used) {
            g_ports[i].used = 1;
            g_ports[i].len = len;
            g_ports[i].freq = freq;
            g_ports[i].fmt = param & 0xFFu;
            g_ports[i].next_us = 0;
            if (!g_ports[i].ring.buf) {
                g_ports[i].ring.buf = (float *)calloc(RING_FRAMES * 2, sizeof(float));
                atomic_store(&g_ports[i].ring.write_pos, 0);
                atomic_store(&g_ports[i].ring.read_pos, 0);
            }
            pthread_mutex_unlock(&g_ports_lock);
            __android_log_print(ANDROID_LOG_INFO, "PS4AUDIO",
                                "port_open handle=%d type=%d len=%u freq=%u param=0x%x",
                                i + 1, type, len, freq, param);
            return i + 1;
        }
    }
    pthread_mutex_unlock(&g_ports_lock);
    return PS4_AUDIO_OUT_ERROR_PORT_FULL;
}

// Pace one grain (len frames at freq Hz) using a monotonic deadline so audio clocks stay accurate.
static void pace_grain(NullAudioPort *p) {
    // 2x fast-forward (20261214): the grain period in wall time is 1/speed of the guest's,
    // so the guest audio thread is never throttled back to 1x. The ring then fills faster
    // than AAudio consumes it and ring_push() drops the oldest frames (it never blocks) -
    // safe frame drop, bounded latency, no deadlock. Back at 1x the throttle is exactly
    // this function unchanged, so sound recovers instantly.
    uint32_t speed = ps4_vblank_speed();
    if (speed < 1) speed = 1;
    const uint64_t grain_us = (((uint64_t)p->len * 1000000ull) / p->freq) / speed;
    const uint64_t now = audio_now_us();
    if (p->next_us == 0 || now > p->next_us + grain_us * 4) {
        p->next_us = now + grain_us;
    } else {
        p->next_us += grain_us;
    }
    if (p->next_us > now) {
        const uint64_t rem = p->next_us - now;
        struct timespec ts;
        ts.tv_sec = (time_t)(rem / 1000000ull);
        ts.tv_nsec = (long)((rem % 1000000ull) * 1000ull);
        while (nanosleep(&ts, &ts) == -1) {
        }
    }
}

/* M2b: convert + queue one grain for the AAudio sink (no pacing here - the caller owns
 * the clock step so batch submissions can pace exactly once). */
static void port_push(int32_t handle, const void *pcm) {
    NullAudioPort *p = port_of(handle);
    if (!p || !pcm) return;
    aaudio_ensure(p->freq);
    float stackbuf[2048 * 2];
    float *dst = stackbuf;
    float *heap = NULL;
    if (p->len > 2048) {
        heap = (float *)malloc((size_t)p->len * 2 * sizeof(float));
        dst = heap;
    }
    if (!dst) return;
    grain_to_stereo((const uint8_t *)pcm, p->fmt, p->len, dst);
    const uint32_t speed = ps4_vblank_speed();
    if (speed >= 2u) {
        float wsola_out[PS4_WSOLA_CAP * 2];
        const uint32_t out_n = ps4_wsola_process_2x(&p->wsola, dst, p->len, wsola_out, PS4_WSOLA_CAP);
        if (out_n > 0) {
            ring_push(p, wsola_out, out_n);
        }
    } else {
        ps4_wsola_exit_to_1x(&p->wsola, dst, p->len);
        ring_push(p, dst, p->len); /* per-port ring; the callback mixes (desktop parity) */
    }
    free(heap);
}

int32_t ps4_audioout_port_output(int32_t handle, const void *pcm) {
    NullAudioPort *p = port_of(handle);
    if (!p) return PS4_AUDIO_OUT_ERROR_INVALID_PORT;
    /* The pacing IS the guest's audio clock (and the CRIWARE Sofdec2 video clock hangs
     * off it, M2b hard constraint): keep it FIRST and unchanged. */
    pace_grain(p);
    port_push(handle, pcm);
    return (int32_t)p->len;
}

int32_t ps4_audioout_port_writable(int32_t handle) {
    return port_of(handle) ? 1 : 0;
}

int32_t ps4_audioout_port_close(int32_t handle) {
    NullAudioPort *p = port_of(handle);
    if (!p) return PS4_AUDIO_OUT_ERROR_INVALID_PORT;
    /* Keep the ring allocation for reuse; just retire the port and reset the indices. */
    pthread_mutex_lock(&g_push_lock);
    p->used = 0;
    p->len = 0;
    p->freq = 0;
    p->fmt = 0;
    p->next_us = 0;
    if (p->ring.buf) {
        atomic_store(&p->ring.write_pos, 0);
        atomic_store(&p->ring.read_pos, 0);
    }
    ps4_wsola_reset(&p->wsola);
    pthread_mutex_unlock(&g_push_lock);
    return 0;
}

int32_t ps4_audioout_port_set_mix_level_padspk(int32_t handle, int32_t level) {
    (void)level;
    return port_of(handle) ? 0 : PS4_AUDIO_OUT_ERROR_INVALID_PORT;
}

int32_t ps4_audioout_port_stats(int32_t handle, Ps4AudioPortStats *out) {
    if (!out) return PS4_AUDIO_OUT_ERROR_INVALID_POINTER;
    if (!port_of(handle)) return PS4_AUDIO_OUT_ERROR_INVALID_PORT;
    memset(out, 0, sizeof(*out));
    return 0;
}

// ---------------------------------------------------------------------------
// Guest shims (thin wrappers; semantics copied from libSceAudioOut/ps4_audioout.c).
// ---------------------------------------------------------------------------

#define RET_ERR(ctx, code) ((ctx)->rax = (uint64_t)(int64_t)(int32_t)(uint32_t)(code))

void shim_sceAudioOutInit(GuestContext *ctx) {
    ctx->rax = 0;
    SHIM_RETURN();
}

void shim_sceAudioOutOpen(GuestContext *ctx) {
    // rdi = userId, rsi = type, rdx = index, rcx = len, r8 = freq, r9 = param
    int32_t r = ps4_audioout_port_open((int32_t)ctx->rdi, (int32_t)ctx->rsi, (int32_t)ctx->rdx,
                                       (uint32_t)ctx->rcx, (uint32_t)ctx->r8, (uint32_t)ctx->r9);
    ctx->rax = (uint64_t)(int64_t)r;
    SHIM_RETURN();
}

void shim_sceAudioOutOutput(GuestContext *ctx) {
    // rdi = handle, rsi = pcm (guest address or 0)
    uint64_t pcm_addr = ctx->rsi;
    int32_t r = ps4_audioout_port_output(
        (int32_t)ctx->rdi, pcm_addr ? (const void *)(ctx->mem_base + pcm_addr) : NULL);
    ctx->rax = r < 0 ? (uint64_t)(int64_t)r : (uint64_t)(uint32_t)r;
    SHIM_RETURN();
}

// sceAudioOutOutputs(SceAudioOutOutputParam *param, uint32_t num): each param is
// { int32_t handle; const void *ptr; } (16 bytes). One grain of pacing for the batch
// (the desktop waits the room once for all ports), then every port's PCM is delivered
// to the AAudio sink (M2b: the old batch path passed pcm=NULL and silently dropped
// CRIWARE's movie/BGM audio - logcat showed port_open but never a grain).
void shim_sceAudioOutOutputs(GuestContext *ctx) {
    uint64_t param_addr = ctx->rdi;
    uint32_t num = (uint32_t)ctx->rsi;
    if (param_addr == 0) {
        RET_ERR(ctx, PS4_AUDIO_OUT_ERROR_INVALID_POINTER);
        SHIM_RETURN();
    }
    if (num == 0 || num > NULL_AUDIO_PORTS) {
        RET_ERR(ctx, PS4_AUDIO_OUT_ERROR_PORT_FULL);
        SHIM_RETURN();
    }
    for (uint32_t i = 0; i < num; i++) {
        if (!port_of(*(int32_t *)(ctx->mem_base + param_addr + (uint64_t)i * 16))) {
            RET_ERR(ctx, PS4_AUDIO_OUT_ERROR_INVALID_PORT);
            SHIM_RETURN();
        }
    }
    // Pace once per batch (like the desktop's wait-room for all ports)...
    int32_t first = *(int32_t *)(ctx->mem_base + param_addr);
    NullAudioPort *fp = port_of(first);
    if (fp) pace_grain(fp);
    // ...then deliver every port's grain into ITS ring; the AAudio callback mixes the
    // rings at playback (desktop parity - the old concat made the sink run Nx fast).
    if (fp) aaudio_ensure(fp->freq);
    for (uint32_t i = 0; i < num; i++) {
        uint64_t slot = param_addr + (uint64_t)i * 16;
        int32_t h = *(int32_t *)(ctx->mem_base + slot);
        uint64_t ptr = *(uint64_t *)(ctx->mem_base + slot + 8);
        if (ptr) port_push(h, (const void *)(ctx->mem_base + ptr));
    }
    ctx->rax = fp ? (uint64_t)(uint32_t)fp->len : 0;
    SHIM_RETURN();
}

// sceAudioOutSetVolume(handle, flag, const int32_t *vol): vol[i] is 0..32768 per channel bit.
void shim_sceAudioOutSetVolume(GuestContext *ctx) {
    (void)ctx->rsi;
    uint64_t vol_addr = ctx->rdx;
    if (vol_addr == 0) {
        RET_ERR(ctx, PS4_AUDIO_OUT_ERROR_INVALID_POINTER);
        SHIM_RETURN();
    }
    if (!port_of((int32_t)ctx->rdi)) {
        RET_ERR(ctx, PS4_AUDIO_OUT_ERROR_INVALID_PORT);
        SHIM_RETURN();
    }
    ctx->rax = 0;
    SHIM_RETURN();
}
