#pragma once
/*
 * Lightweight per-port WSOLA (Waveform Similarity Overlap-Add) 2x time-scaler for Android.
 *
 * Design contract (AGENTS.md §1.5 / M6 Wave 1):
 *   * Sits purely on the producer side (port_push) BEFORE ring_push(); NEVER touches
 *     pace_grain()'s monotonic clock (so CRIWARE Sofdec2 video sync stays 100% intact),
 *     and NEVER touches the wait-free AAudio consumer callback (aaudio_cb).
 *   * At speed == 1: bit-exact passthrough (with a 512-frame Hann crossfade when leaving 2x).
 *   * At speed == 2: exact 2:1 analysis/synthesis hop (1024 -> 512 frames) with +/-256-frame
 *     normalized cross-correlation phase alignment -> preserves original pitch & eliminates
 *     ring_push() frame drops.
 */

#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define PS4_WSOLA_WIN 1024u
#define PS4_WSOLA_HALF 512u
#define PS4_WSOLA_SEARCH 256u
#define PS4_WSOLA_CORR 128u
#define PS4_WSOLA_CAP 8192u

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

typedef struct Ps4WsolaState {
    float *in_buf;   /* PS4_WSOLA_CAP * 2 stereo floats */
    float *ola_tail; /* PS4_WSOLA_HALF * 2 stereo floats (pre-windowed with hann[HALF..WIN-1]) */
    float *nat_next; /* PS4_WSOLA_HALF * 2 stereo floats (unwindowed natural continuation) */
    uint32_t in_len;
    uint32_t nominal;
    int active;
} Ps4WsolaState;

static inline const float *ps4_wsola_hann_table(void) {
    static float hann[PS4_WSOLA_WIN];
    static int init = 0;
    if (!init) {
        for (uint32_t i = 0; i < PS4_WSOLA_WIN; i++) {
            hann[i] = 0.5f * (1.0f - cosf((float)(2.0 * M_PI * (double)i / (double)PS4_WSOLA_WIN)));
        }
        init = 1;
    }
    return hann;
}

static inline int ps4_wsola_ensure(Ps4WsolaState *w) {
    if (!w) return 0;
    if (!w->in_buf) {
        w->in_buf = (float *)calloc(PS4_WSOLA_CAP * 2u, sizeof(float));
    }
    if (!w->ola_tail) {
        w->ola_tail = (float *)calloc(PS4_WSOLA_HALF * 2u, sizeof(float));
    }
    if (!w->nat_next) {
        w->nat_next = (float *)calloc(PS4_WSOLA_HALF * 2u, sizeof(float));
    }
    return w->in_buf && w->ola_tail && w->nat_next;
}

static inline void ps4_wsola_reset(Ps4WsolaState *w) {
    if (!w) return;
    w->in_len = 0;
    w->nominal = 0;
    w->active = 0;
    if (w->ola_tail) memset(w->ola_tail, 0, PS4_WSOLA_HALF * 2u * sizeof(float));
    if (w->nat_next) memset(w->nat_next, 0, PS4_WSOLA_HALF * 2u * sizeof(float));
}

/* Smooth transition from 2x WSOLA back to 1x passthrough using the pending half-Hann tail. */
static inline void ps4_wsola_exit_to_1x(Ps4WsolaState *w, float *io_stereo, uint32_t frames) {
    if (!w || !w->active) return;
    if (io_stereo && w->ola_tail && frames > 0) {
        const float *hann = ps4_wsola_hann_table();
        const uint32_t n = frames < PS4_WSOLA_HALF ? frames : PS4_WSOLA_HALF;
        for (uint32_t i = 0; i < n; i++) {
            io_stereo[i * 2u + 0u] = w->ola_tail[i * 2u + 0u] + io_stereo[i * 2u + 0u] * hann[i];
            io_stereo[i * 2u + 1u] = w->ola_tail[i * 2u + 1u] + io_stereo[i * 2u + 1u] * hann[i];
        }
    }
    ps4_wsola_reset(w);
}

/* Pure C11 phase-similarity scoring (ps4_null_audioout.c is compiled as C11). */
static inline double ps4_wsola_score_c(const float *in_buf, uint32_t pos, const float *nat_next,
                                       double tmpl_e) {
    double dot = 0.0;
    double cand_e = 0.0;
    for (uint32_t k = 0; k < PS4_WSOLA_CORR; k += 2u) {
        const float *sp = &in_buf[(pos + k) * 2u];
        const double c = (double)sp[0] + (double)sp[1];
        const double t = (double)nat_next[k * 2u] + (double)nat_next[k * 2u + 1u];
        dot += c * t;
        cand_e += c * c;
    }
    if (cand_e < 1e-9) return -1e9;
    return dot / sqrt(cand_e * tmpl_e);
}

static inline int32_t ps4_wsola_find_best_delta_c(const float *in_buf, uint32_t nominal,
                                                  const float *nat_next) {
    double tmpl_e = 0.0;
    for (uint32_t k = 0; k < PS4_WSOLA_CORR; k += 2u) {
        const double t = (double)nat_next[k * 2u] + (double)nat_next[k * 2u + 1u];
        tmpl_e += t * t;
    }
    if (tmpl_e < 1e-7) return 0;

    int32_t best_coarse = 0;
    double best_score = -1e10;
    for (int32_t d = -(int32_t)PS4_WSOLA_SEARCH; d <= (int32_t)PS4_WSOLA_SEARCH; d += 4) {
        const double s = ps4_wsola_score_c(in_buf, (uint32_t)((int32_t)nominal + d), nat_next, tmpl_e);
        if (s > best_score) {
            best_score = s;
            best_coarse = d;
        }
    }
    int32_t best_delta = best_coarse;
    for (int32_t d = best_coarse - 3; d <= best_coarse + 3; d++) {
        if (d < -(int32_t)PS4_WSOLA_SEARCH || d > (int32_t)PS4_WSOLA_SEARCH) continue;
        const double s = ps4_wsola_score_c(in_buf, (uint32_t)((int32_t)nominal + d), nat_next, tmpl_e);
        if (s > best_score) {
            best_score = s;
            best_delta = d;
        }
    }
    return best_delta;
}

/* Push `in_frames` stereo frames into `w` and emit 2x-compressed frames into `out_stereo`.
 * Returns the number of output frames written (on average in_frames / 2). */
static inline uint32_t ps4_wsola_process_2x(Ps4WsolaState *w, const float *in_stereo,
                                            uint32_t in_frames, float *out_stereo,
                                            uint32_t out_cap) {
    if (!ps4_wsola_ensure(w) || !in_stereo || in_frames == 0 || !out_stereo) return 0;
    const float *hann = ps4_wsola_hann_table();

    if (in_frames >= PS4_WSOLA_CAP) {
        in_stereo += (in_frames - PS4_WSOLA_CAP) * 2u;
        in_frames = PS4_WSOLA_CAP;
        ps4_wsola_reset(w);
    } else if (w->in_len + in_frames > PS4_WSOLA_CAP) {
        const uint32_t drop = (w->in_len + in_frames) - PS4_WSOLA_CAP;
        memmove(w->in_buf, w->in_buf + drop * 2u, (w->in_len - drop) * 2u * sizeof(float));
        w->in_len -= drop;
        if (w->nominal >= drop) w->nominal -= drop;
        else ps4_wsola_reset(w);
    }
    memcpy(w->in_buf + w->in_len * 2u, in_stereo, (size_t)in_frames * 2u * sizeof(float));
    w->in_len += in_frames;

    uint32_t out_written = 0;

    if (!w->active && w->in_len >= PS4_WSOLA_WIN && out_written + PS4_WSOLA_HALF <= out_cap) {
        memcpy(out_stereo, w->in_buf, PS4_WSOLA_HALF * 2u * sizeof(float));
        out_written += PS4_WSOLA_HALF;
        for (uint32_t i = 0; i < PS4_WSOLA_HALF; i++) {
            const float l = w->in_buf[(PS4_WSOLA_HALF + i) * 2u + 0u];
            const float r = w->in_buf[(PS4_WSOLA_HALF + i) * 2u + 1u];
            w->nat_next[i * 2u + 0u] = l;
            w->nat_next[i * 2u + 1u] = r;
            w->ola_tail[i * 2u + 0u] = l * hann[PS4_WSOLA_HALF + i];
            w->ola_tail[i * 2u + 1u] = r * hann[PS4_WSOLA_HALF + i];
        }
        w->nominal = PS4_WSOLA_WIN;
        w->active = 1;
    }

    while (w->active &&
           (w->nominal + PS4_WSOLA_SEARCH + PS4_WSOLA_WIN <= w->in_len) &&
           (out_written + PS4_WSOLA_HALF <= out_cap)) {
        const int32_t delta = ps4_wsola_find_best_delta_c(w->in_buf, w->nominal, w->nat_next);
        const uint32_t best = (uint32_t)((int32_t)w->nominal + delta);
        float *dst = out_stereo + out_written * 2u;

        for (uint32_t i = 0; i < PS4_WSOLA_HALF; i++) {
            const float wh = hann[i];
            dst[i * 2u + 0u] = w->ola_tail[i * 2u + 0u] + w->in_buf[(best + i) * 2u + 0u] * wh;
            dst[i * 2u + 1u] = w->ola_tail[i * 2u + 1u] + w->in_buf[(best + i) * 2u + 1u] * wh;
        }
        for (uint32_t i = 0; i < PS4_WSOLA_HALF; i++) {
            const float wh = hann[PS4_WSOLA_HALF + i];
            const float l = w->in_buf[(best + PS4_WSOLA_HALF + i) * 2u + 0u];
            const float r = w->in_buf[(best + PS4_WSOLA_HALF + i) * 2u + 1u];
            w->nat_next[i * 2u + 0u] = l;
            w->nat_next[i * 2u + 1u] = r;
            w->ola_tail[i * 2u + 0u] = l * wh;
            w->ola_tail[i * 2u + 1u] = r * wh;
        }
        out_written += PS4_WSOLA_HALF;
        w->nominal += PS4_WSOLA_WIN;

        if (w->nominal > PS4_WSOLA_SEARCH) {
            const uint32_t consume = w->nominal - PS4_WSOLA_SEARCH;
            memmove(w->in_buf, w->in_buf + consume * 2u,
                    (size_t)(w->in_len - consume) * 2u * sizeof(float));
            w->in_len -= consume;
            w->nominal -= consume;
        }
    }

    return out_written;
}
