/*
 * M0 null video decoder backend for Android.
 *
 * The desktop decode core (pkg/runtime/modules/libSceVideodec/ps4_h264_vt.c) is built on
 * Apple's VideoToolbox and is excluded from the Android build (CMake M0_SKIP_DESKTOP, pattern
 * "/modules/libSceVideodec/ps4_h264_vt\\.c$"). libSceVideodec, libSceVdecsw, libSceVdecCore and
 * libSceVideodec2 still reference its symbols, so this file provides every external function of
 * ps4_h264_vt.h as a "decoder unavailable" stub to make the M0 link complete.
 *
 * Semantics:
 *   - h264vt_create() / h264vt_create_codec() fail (NULL). The four libSceVideodec-family shims
 *     already treat a NULL core as "decoder creation failed" and return their API error, so no
 *     caller ever receives a decoder handle it could decode with.
 *   - h264vt_decode() reports H264VT_ERR_SESSION (no VideoToolbox session) and never queues a
 *     picture. Nothing can produce a frame, so no caller can be handed a NULL H264VtFrame to
 *     dereference.
 *   - h264vt_pop()/h264vt_pop_fitting() report H264VT_POP_EMPTY with *out = NULL; queued() and
 *     drop_errors() report 0; finish()/reset()/destroy()/frame_free()/copy_nv12() are no-ops.
 *   - h264_au_census() returns an empty census (first_mb_first_slice = -1), which is exactly the
 *     result for a buffer that contains no NAL units; h264_parse_sps() returns false.
 *
 * No allocation, no global state, no dereference of the opaque H264VtDecoder / H264VtFrame
 * pointers. M1 replaces this file together with the VideoToolbox core (MediaCodec/FFmpeg).
 */
#include "ps4_h264_vt.h"

#include <stdio.h>
#include <string.h>

// ---------------------------------------------------------------------------------------------
// Decoder lifecycle
// ---------------------------------------------------------------------------------------------

H264VtDecoder *h264vt_create_codec(const char *log_tag, H264VtCodec codec) {
    (void)log_tag;
    // Keep the real function's argument check: an unknown codec is rejected for the same reason.
    if (codec != H264VT_CODEC_AVC && codec != H264VT_CODEC_HEVC) return NULL;

    // One line so an M0 log shows why decoding is absent instead of only the shim's API error.
    static bool warned;
    if (!warned) {
        warned = true;
        fprintf(stderr,
                "[ps4_null_videodec] video decode unavailable on Android M0 (null VideoToolbox); "
                "decoder creation fails\n");
    }
    return NULL;
}

H264VtDecoder *h264vt_create(const char *log_tag) { return h264vt_create_codec(log_tag, H264VT_CODEC_AVC); }

void h264vt_destroy(H264VtDecoder *d) { (void)d; }

// ---------------------------------------------------------------------------------------------
// Decode / flush. No session exists, so every access unit is reported as a session error and no
// picture is queued.
// ---------------------------------------------------------------------------------------------

int h264vt_decode(H264VtDecoder *d, const uint8_t *au, size_t size, int64_t pts, int64_t dts,
                  uint64_t attached, int *ready) {
    (void)d;
    (void)au;
    (void)size;
    (void)pts;
    (void)dts;
    (void)attached;
    if (ready) *ready = 0;
    return H264VT_ERR_SESSION;
}

int h264vt_finish(H264VtDecoder *d) {
    (void)d;
    return 0;
}

void h264vt_reset(H264VtDecoder *d) { (void)d; }

// ---------------------------------------------------------------------------------------------
// Picture queue. It is always empty.
// ---------------------------------------------------------------------------------------------

H264VtFrame *h264vt_pop(H264VtDecoder *d) {
    (void)d;
    return NULL;
}

int h264vt_pop_fitting(H264VtDecoder *d, uint64_t capacity, uint64_t extra, H264VtFrame **out,
                       uint64_t *need) {
    (void)d;
    (void)capacity;
    (void)extra;
    if (out) *out = NULL;
    if (need) *need = 0;
    return H264VT_POP_EMPTY;
}

int h264vt_queued(H264VtDecoder *d) {
    (void)d;
    return 0;
}

int h264vt_drop_errors(H264VtDecoder *d) {
    (void)d;
    return 0;
}

void h264vt_frame_free(H264VtFrame *f) { (void)f; }

void h264vt_copy_nv12(const H264VtFrame *f, uint8_t *dst) {
    (void)f;
    (void)dst;
}

// ---------------------------------------------------------------------------------------------
// Portable Annex-B helpers (no VideoToolbox dependency). M0 reports no NAL units and an
// unparseable SPS.
// ---------------------------------------------------------------------------------------------

bool h264_parse_sps(const uint8_t *nal, size_t size, H264SpsInfo *out) {
    (void)nal;
    (void)size;
    if (out) memset(out, 0, sizeof(*out));
    return false;
}

void h264_au_census(const uint8_t *au, size_t size, H264AuCensus *out) {
    (void)au;
    (void)size;
    if (!out) return;
    memset(out, 0, sizeof(*out));
    out->first_mb_first_slice = -1; // same as the real census over an empty buffer
}
