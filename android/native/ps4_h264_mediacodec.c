// SPDX-License-Identifier: GPL-2.0-or-later
//
// Android NDK AMediaCodec H.264 / HEVC decode core implementing ps4_h264_vt.h.
// Replaces ps4_null_videodec.c in libmain.so (M1c+); ps4_m0_cli keeps ps4_null_videodec.c.
//
// Portable Annex-B SPS/SEI/census parsing mirrors pkg/runtime/modules/libSceVideodec/ps4_h264_vt.c.
// Android MediaCodec consumes Annex-B directly and outputs frames in display order; each dequeued
// output buffer is copied immediately into linear NV12 (pitch=align64, height=align16) so codec
// output buffers are returned without starving the hardware pool.

#include "ps4_h264_vt.h"
#include "ps4_vt_bitstream.h"

#include <android/log.h>
#include <media/NdkMediaCodec.h>
#include <media/NdkMediaFormat.h>

#include <limits.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

// M5 scene detection: lock-free timestamp of last decoded H.264/HEVC frame so the
// Android overlay can auto-hide during opening movies, title background loops, and CGs.
static int64_t g_vdec_last_frame_ms = 0;

static int64_t vdec_now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000LL + (int64_t)(ts.tv_nsec / 1000000LL);
}

int ps4_h264_is_video_active(void) {
    int64_t last = __atomic_load_n(&g_vdec_last_frame_ms, __ATOMIC_RELAXED);
    if (last <= 0) return 0;
    return (vdec_now_ms() - last) < 1200LL ? 1 : 0;
}

// M1d lifecycle gate (window_android.cpp): 1 while the app is backgrounded.
extern int ps4_android_lifecycle_is_background(void);

#define VDEC_TAG "PS4VDEC"

static void vlog(const char *fmt, ...) {
    char buf[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    __android_log_print(ANDROID_LOG_INFO, VDEC_TAG, "%s", buf);
    fprintf(stderr, "[PS4VDEC] %s\n", buf);
}

// ---------------------------------------------------------------------------------------------
// Portable H.264 bitstream parsing (identical semantics to ps4_h264_vt.c)
// ---------------------------------------------------------------------------------------------

static void skip_scaling_list(BitReader *b, int size) {
    int last = 8, next = 8;
    for (int j = 0; j < size && !b->overrun; j++) {
        if (next != 0) next = (last + br_se(b) + 256) % 256;
        last = next == 0 ? last : next;
    }
}

static void skip_hrd_parameters(BitReader *b) {
    uint32_t cpb_cnt_minus1 = br_ue(b);
    if (cpb_cnt_minus1 > 31) {
        b->overrun = true;
        return;
    }
    br_u(b, 4);
    br_u(b, 4);
    for (uint32_t i = 0; i <= cpb_cnt_minus1 && !b->overrun; i++) {
        br_ue(b);
        br_ue(b);
        br_u(b, 1);
    }
    br_u(b, 5);
    br_u(b, 5);
    br_u(b, 5);
    br_u(b, 5);
}

bool h264_parse_sps(const uint8_t *nal, size_t size, H264SpsInfo *out) {
    if (!out) return false;
    memset(out, 0, sizeof(*out));
    if (!nal || size < 4 || (nal[0] & 0x1f) != 7) return false;
    uint8_t *rbsp = (uint8_t *)malloc(size);
    if (!rbsp) return false;
    BitReader br = {rbsp, nal_to_rbsp(nal + 1, size - 1, rbsp) * 8, 0, false};
    BitReader *b = &br;
    H264SpsInfo s;
    memset(&s, 0, sizeof(s));
    s.profile_idc = (uint8_t)br_u(b, 8);
    uint32_t cflags = br_u(b, 8);
    for (int n = 0; n < 6; n++)
        if (cflags & (0x80u >> n)) s.constraint_set_flags |= (uint8_t)(1u << n);
    s.level_idc = (uint8_t)br_u(b, 8);
    br_ue(b); // seq_parameter_set_id
    s.chroma_format_idc = 1;
    switch (s.profile_idc) {
    case 100: case 110: case 122: case 244: case 44: case 83: case 86: case 118: case 128: case 138:
    case 139: case 134: case 135: {
        s.chroma_format_idc = (uint8_t)br_ue(b);
        if (s.chroma_format_idc == 3) br_u(b, 1); // separate_colour_plane_flag
        br_ue(b);
        br_ue(b);
        br_u(b, 1);
        if (br_u(b, 1)) {
            int lists = s.chroma_format_idc != 3 ? 8 : 12;
            for (int i = 0; i < lists && !b->overrun; i++)
                if (br_u(b, 1)) skip_scaling_list(b, i < 6 ? 16 : 64);
        }
        break;
    }
    default:
        break;
    }
    uint32_t log2_max_frame_num = br_ue(b) + 4;
    uint32_t poc_type = br_ue(b);
    uint32_t log2_max_poc_lsb = 0;
    if (poc_type == 0) {
        log2_max_poc_lsb = br_ue(b) + 4;
    } else if (poc_type == 1) {
        br_u(b, 1);
        br_se(b);
        br_se(b);
        uint32_t nref = br_ue(b);
        if (nref > 255) b->overrun = true;
        for (uint32_t i = 0; i < nref && !b->overrun; i++) br_se(b);
    }
    if (log2_max_frame_num > 16 || log2_max_poc_lsb > 16 || poc_type > 2) b->overrun = true;
    br_ue(b);
    br_u(b, 1);
    s.pic_width_in_mbs_minus1 = br_ue(b);
    s.pic_height_in_map_units_minus1 = br_ue(b);
    s.frame_mbs_only_flag = (uint8_t)br_u(b, 1);
    if (!s.frame_mbs_only_flag) br_u(b, 1);
    br_u(b, 1);
    s.frame_cropping_flag = (uint8_t)br_u(b, 1);
    if (s.frame_cropping_flag) {
        s.frame_crop_left_offset = br_ue(b);
        s.frame_crop_right_offset = br_ue(b);
        s.frame_crop_top_offset = br_ue(b);
        s.frame_crop_bottom_offset = br_ue(b);
    }
    s.vui_parameters_present_flag = (uint8_t)br_u(b, 1);
    if (s.vui_parameters_present_flag) {
        s.aspect_ratio_info_present_flag = (uint8_t)br_u(b, 1);
        if (s.aspect_ratio_info_present_flag) {
            s.aspect_ratio_idc = (uint8_t)br_u(b, 8);
            if (s.aspect_ratio_idc == 255) {
                s.sar_width = (uint16_t)br_u(b, 16);
                s.sar_height = (uint16_t)br_u(b, 16);
            }
        }
        if (br_u(b, 1)) br_u(b, 1);
        s.video_signal_type_present_flag = (uint8_t)br_u(b, 1);
        if (s.video_signal_type_present_flag) {
            s.video_format = (uint8_t)br_u(b, 3);
            s.video_full_range_flag = (uint8_t)br_u(b, 1);
            s.colour_description_present_flag = (uint8_t)br_u(b, 1);
            if (s.colour_description_present_flag) {
                s.colour_primaries = (uint8_t)br_u(b, 8);
                s.transfer_characteristics = (uint8_t)br_u(b, 8);
                s.matrix_coefficients = (uint8_t)br_u(b, 8);
            }
        }
        if (br_u(b, 1)) {
            br_ue(b);
            br_ue(b);
        }
        s.timing_info_present_flag = (uint8_t)br_u(b, 1);
        if (s.timing_info_present_flag) {
            s.num_units_in_tick = br_u(b, 32);
            s.time_scale = br_u(b, 32);
            s.fixed_frame_rate_flag = (uint8_t)br_u(b, 1);
        }
        uint32_t nal_hrd = br_u(b, 1);
        if (nal_hrd) skip_hrd_parameters(b);
        uint32_t vcl_hrd = br_u(b, 1);
        if (vcl_hrd) skip_hrd_parameters(b);
        if (nal_hrd || vcl_hrd) br_u(b, 1);
        s.pic_struct_present_flag = (uint8_t)br_u(b, 1);
        s.bitstream_restriction_flag = (uint8_t)br_u(b, 1);
        if (s.bitstream_restriction_flag) {
            br_u(b, 1);
            br_ue(b);
            br_ue(b);
            br_ue(b);
            br_ue(b);
            s.max_num_reorder_frames = (uint8_t)br_ue(b);
            s.max_dec_frame_buffering = (uint8_t)br_ue(b);
        }
    }
    free(rbsp);
    if (b->overrun) return false;
    s.pic_order_cnt_type = (uint8_t)poc_type;
    s.log2_max_pic_order_cnt_lsb = (uint8_t)log2_max_poc_lsb;
    s.valid = true;
    *out = s;
    return true;
}

static void sps_dims(const H264SpsInfo *s, uint32_t *w, uint32_t *h) {
    *w = *h = 0;
    if (!s->valid) return;
    const uint32_t cux = (s->chroma_format_idc == 1 || s->chroma_format_idc == 2) ? 2 : 1;
    const uint32_t cuy = (s->chroma_format_idc == 1 ? 2 : 1) * (2 - s->frame_mbs_only_flag);
    const uint32_t fw = (s->pic_width_in_mbs_minus1 + 1) * 16;
    const uint32_t fh = (s->pic_height_in_map_units_minus1 + 1) * 16 * (2 - s->frame_mbs_only_flag);
    const uint32_t cw = cux * (s->frame_crop_left_offset + s->frame_crop_right_offset);
    const uint32_t ch = cuy * (s->frame_crop_top_offset + s->frame_crop_bottom_offset);
    if (cw < fw && ch < fh) {
        *w = fw - cw;
        *h = fh - ch;
    }
}

static void scan_sei(const uint8_t *nal, size_t n, size_t hdr, H264AuFlags *f) {
    if (n <= hdr) return;
    uint8_t *rbsp = (uint8_t *)malloc(n);
    if (!rbsp) return;
    size_t len = nal_to_rbsp(nal + hdr, n - hdr, rbsp);
    size_t i = 0;
    while (i < len && rbsp[i] != 0x80) {
        uint32_t type = 0, size = 0;
        while (i < len && rbsp[i] == 0xFF) type += rbsp[i++];
        if (i >= len) break;
        type += rbsp[i++];
        while (i < len && rbsp[i] == 0xFF) size += rbsp[i++];
        if (i >= len) break;
        size += rbsp[i++];
        if (type == 0) f->sei_buffering_period = 1;
        if (type == 1) f->sei_pic_timing = 1;
        if (hdr == 2 && type == HEVC_SEI_FRAME_PACKING) f->sei_frame_packing = 1;
        if (hdr == 2 && type == HEVC_SEI_ALTERNATIVE_TRANSFER && size >= 1 && i < len) {
            f->sei_alternative_transfer = 1;
            f->preferred_transfer_characteristics = rbsp[i];
        }
        i += size;
    }
    free(rbsp);
}

static size_t next_start(const uint8_t *p, size_t i, size_t size) {
    while (i + 3 <= size) {
        if (p[i] == 0 && p[i + 1] == 0 && p[i + 2] == 1) return i;
        i++;
    }
    return size;
}

static int32_t slice_first_mb(const uint8_t *nal, size_t n) {
    uint8_t rbsp[12];
    const size_t len = nal_to_rbsp(nal + 1, n - 1 < sizeof(rbsp) ? n - 1 : sizeof(rbsp), rbsp);
    BitReader b = {rbsp, len * 8, 0, false};
    const uint32_t v = br_ue(&b);
    return b.overrun || v > INT32_MAX ? -1 : (int32_t)v;
}

void h264_au_census(const uint8_t *au, size_t size, H264AuCensus *out) {
    if (!out) return;
    memset(out, 0, sizeof(*out));
    out->first_mb_first_slice = -1;
    if (!au) return;
    size_t sc = next_start(au, 0, size);
    while (sc < size) {
        const size_t s = sc + 3;
        const size_t nsc = next_start(au, s, size);
        size_t e = nsc;
        while (e > s && au[e - 1] == 0) e--;
        sc = nsc;
        if (e == s) continue;
        const uint8_t type = au[s] & 0x1f;
        if (out->nal_count < sizeof(out->nal_types)) out->nal_types[out->nal_count] = type;
        out->nal_count++;
        if (type == 5) out->has_idr = true;
        if (type == 7) out->has_sps = true;
        if (type >= 1 && type <= 5) {
            if (out->slices++ == 0) out->first_mb_first_slice = e - s > 1 ? slice_first_mb(au + s, e - s) : -1;
        }
    }
}

// ---------------------------------------------------------------------------------------------
// Android AMediaCodec backend
// ---------------------------------------------------------------------------------------------

#define MC_MAX_PENDING 64

typedef struct McAuMeta {
    bool in_use;
    int64_t key;
    int64_t pts;
    int64_t dts;
    uint64_t attached;
    H264VtCodec codec;
    H264SpsInfo sps;
    HevcSpsInfo hevc;
    H264AuFlags au;
} McAuMeta;

struct H264VtDecoder {
    char tag[32];
    H264VtCodec codec;
    pthread_mutex_t dec_lock;

    AMediaCodec *mc;
    bool started;
    bool eos_sent;
    bool using_sw;

    // Output format parameters from AMediaCodec_getOutputFormat
    int32_t fmt_width;
    int32_t fmt_height;
    int32_t fmt_stride;
    int32_t fmt_slice_height;
    int32_t fmt_color_format;
    int32_t crop_left;
    int32_t crop_top;
    int32_t crop_right;
    int32_t crop_bottom;
    bool has_crop;

    // Parameter sets (stored without start codes)
    uint8_t vps[512];
    size_t vps_len;
    uint8_t sps[1024];
    size_t sps_len;
    uint8_t pps[512];
    size_t pps_len;
    bool params_dirty;
    H264SpsInfo sps_info;
    HevcSpsInfo hevc_sps;

    // In-flight AU metadata table keyed by synthetic presentationTimeUs
    int64_t next_key;
    McAuMeta pending[MC_MAX_PENDING];
    uint64_t decoded_frames;
    uint64_t error_logs;

    // Decoded output queue (display order, ready for guest pop)
    pthread_mutex_t q_lock;
    H264VtFrame *head;
    H264VtFrame *tail;
    int queued;
    uint64_t emitted;
};

static bool keep_param_set(uint8_t *dst, size_t cap, size_t *len, const uint8_t *src, size_t n) {
    if (n == 0 || n > cap) return false;
    if (*len == n && memcmp(dst, src, n) == 0) return false;
    memcpy(dst, src, n);
    *len = n;
    return true;
}

static void enqueue_frame(H264VtDecoder *d, H264VtFrame *f) {
    pthread_mutex_lock(&d->q_lock);
    f->next = NULL;
    if (d->tail) d->tail->next = f;
    else d->head = f;
    d->tail = f;
    d->queued++;
    d->emitted++;
    pthread_mutex_unlock(&d->q_lock);
}

static uint64_t emitted_count(H264VtDecoder *d) {
    pthread_mutex_lock(&d->q_lock);
    uint64_t n = d->emitted;
    pthread_mutex_unlock(&d->q_lock);
    return n;
}

static void clear_pending(H264VtDecoder *d) {
    memset(d->pending, 0, sizeof(d->pending));
}

static void store_pending(H264VtDecoder *d, const McAuMeta *m) {
    int slot = -1;
    int oldest = 0;
    int64_t oldest_key = INT64_MAX;
    for (int i = 0; i < MC_MAX_PENDING; i++) {
        if (!d->pending[i].in_use) {
            slot = i;
            break;
        }
        if (d->pending[i].key < oldest_key) {
            oldest_key = d->pending[i].key;
            oldest = i;
        }
    }
    if (slot < 0) slot = oldest;
    d->pending[slot] = *m;
    d->pending[slot].in_use = true;
}

static bool take_pending(H264VtDecoder *d, int64_t key, McAuMeta *out) {
    int match = -1;
    int oldest = -1;
    int64_t oldest_key = INT64_MAX;
    for (int i = 0; i < MC_MAX_PENDING; i++) {
        if (!d->pending[i].in_use) continue;
        if (d->pending[i].key == key) {
            match = i;
            break;
        }
        if (d->pending[i].key < oldest_key) {
            oldest_key = d->pending[i].key;
            oldest = i;
        }
    }
    int idx = match >= 0 ? match : oldest;
    if (idx < 0) return false;
    *out = d->pending[idx];
    d->pending[idx].in_use = false;
    return true;
}

static void update_output_format(H264VtDecoder *d) {
    if (!d->mc) return;
    AMediaFormat *fmt = AMediaCodec_getOutputFormat(d->mc);
    if (!fmt) return;
    int32_t v = 0;
    if (AMediaFormat_getInt32(fmt, AMEDIAFORMAT_KEY_WIDTH, &v) && v > 0) d->fmt_width = v;
    if (AMediaFormat_getInt32(fmt, AMEDIAFORMAT_KEY_HEIGHT, &v) && v > 0) d->fmt_height = v;
    if (AMediaFormat_getInt32(fmt, AMEDIAFORMAT_KEY_STRIDE, &v) && v > 0) d->fmt_stride = v;
    if (AMediaFormat_getInt32(fmt, "slice-height", &v) && v > 0) d->fmt_slice_height = v;
    if (AMediaFormat_getInt32(fmt, AMEDIAFORMAT_KEY_COLOR_FORMAT, &v)) d->fmt_color_format = v;

    int32_t cl = 0, ct = 0, cr = 0, cb = 0;
    if (AMediaFormat_getInt32(fmt, "crop-left", &cl) &&
        AMediaFormat_getInt32(fmt, "crop-top", &ct) &&
        AMediaFormat_getInt32(fmt, "crop-right", &cr) &&
        AMediaFormat_getInt32(fmt, "crop-bottom", &cb) &&
        cr >= cl && cb >= ct) {
        d->crop_left = cl;
        d->crop_top = ct;
        d->crop_right = cr;
        d->crop_bottom = cb;
        d->has_crop = true;
    } else {
        d->has_crop = false;
    }

    const char *s = AMediaFormat_toString(fmt);
    vlog("[%s] output format: w=%d h=%d stride=%d slice=%d color=0x%x (%d) crop=%d(%d,%d,%d,%d) raw=%s",
         d->tag, d->fmt_width, d->fmt_height, d->fmt_stride, d->fmt_slice_height,
         (unsigned)d->fmt_color_format, d->fmt_color_format, d->has_crop ? 1 : 0,
         d->crop_left, d->crop_top, d->crop_right, d->crop_bottom, s ? s : "(null)");
    AMediaFormat_delete(fmt);
}

// Convert MediaCodec YUV bytebuffer to linear NV12 (pitch = align64, height = align16).
static uint8_t *convert_to_linear_nv12(const H264VtDecoder *d, const uint8_t *src, size_t src_len,
                                       uint32_t *out_w, uint32_t *out_h) {
    uint32_t w = 0, h = 0;
    int32_t cl = 0, ct = 0;
    if (d->has_crop) {
        cl = d->crop_left;
        ct = d->crop_top;
        w = (uint32_t)(d->crop_right - d->crop_left + 1);
        h = (uint32_t)(d->crop_bottom - d->crop_top + 1);
    } else if (d->fmt_width > 0 && d->fmt_height > 0) {
        w = (uint32_t)d->fmt_width;
        h = (uint32_t)d->fmt_height;
    } else {
        sps_dims(&d->sps_info, &w, &h);
    }
    if (w == 0 || h == 0) return NULL;
    // If SPS crop is narrower than fmt_width/height and codec did not report crop, honour SPS.
    if (!d->has_crop) {
        uint32_t sw = 0, sh = 0;
        sps_dims(&d->sps_info, &sw, &sh);
        if (sw > 0 && sw < w) w = sw;
        if (sh > 0 && sh < h) h = sh;
    }

    const uint32_t stride = d->fmt_stride > 0 ? (uint32_t)d->fmt_stride : (uint32_t)(d->fmt_width > 0 ? d->fmt_width : (int32_t)w);
    const uint32_t slice_h = d->fmt_slice_height > 0 ? (uint32_t)d->fmt_slice_height : (uint32_t)(d->fmt_height > 0 ? d->fmt_height : (int32_t)h);

    const uint32_t pitch = h264vt_pitch(w);
    const uint32_t ah = h264vt_aligned_height(h);
    const uint64_t nv12_sz = h264vt_nv12_size(w, h);
    uint8_t *dst = (uint8_t *)calloc(1, (size_t)nv12_sz);
    if (!dst) return NULL;

    uint8_t *dst_y = dst;
    uint8_t *dst_uv = dst + (uint64_t)pitch * ah;

    // Copy Y plane
    for (uint32_t r = 0; r < ah; r++) {
        const uint32_t sr = (uint32_t)ct + (r < h ? r : h - 1);
        const size_t off = (size_t)sr * stride + (size_t)cl;
        if (off + w <= src_len) {
            memcpy(dst_y + (uint64_t)r * pitch, src + off, w);
        }
    }

    // Copy UV plane based on MediaCodec color format:
    //   19 = COLOR_FormatYUV420Planar (I420: Y, U, V)
    //   20 = COLOR_FormatYUV420PackedPlanar (I420)
    //   21 = COLOR_FormatYUV420SemiPlanar (NV12: Y, interleaved UV)
    //   17 = NV21 (Y, interleaved VU)
    //   0x7FA30C04 / 0x7FA30C06 = Qualcomm linear semi-planar NV12 (32m stride/slice already in format)
    //   0x7F420888 = COLOR_FormatYUV420Flexible (NV12 on QTI, I420 on SW if planar)
    const int32_t cf = d->fmt_color_format;
    const bool is_planar_i420 = (cf == 19 || cf == 20 || (cf == 0x7F420888 && d->using_sw));
    const bool is_nv21 = (cf == 17);

    const uint32_t cw = w / 2;
    const uint32_t ch = h / 2;
    const uint32_t c_stride = stride / 2;
    const size_t y_plane_bytes = (size_t)stride * slice_h;

    if (is_planar_i420) {
        const size_t u_base = y_plane_bytes;
        const size_t v_base = u_base + (size_t)c_stride * (slice_h / 2);
        for (uint32_t r = 0; r < ah / 2; r++) {
            const uint32_t sr = (uint32_t)(ct / 2) + (r < ch ? r : (ch ? ch - 1 : 0));
            const size_t u_off = u_base + (size_t)sr * c_stride + (size_t)(cl / 2);
            const size_t v_off = v_base + (size_t)sr * c_stride + (size_t)(cl / 2);
            uint8_t *row = dst_uv + (uint64_t)r * pitch;
            if (u_off + cw <= src_len && v_off + cw <= src_len) {
                const uint8_t *up = src + u_off;
                const uint8_t *vp = src + v_off;
                for (uint32_t x = 0; x < cw; x++) {
                    row[2 * x] = up[x];
                    row[2 * x + 1] = vp[x];
                }
            }
        }
    } else {
        // Semi-planar NV12 (or NV21)
        const size_t uv_base = y_plane_bytes;
        for (uint32_t r = 0; r < ah / 2; r++) {
            const uint32_t sr = (uint32_t)(ct / 2) + (r < ch ? r : (ch ? ch - 1 : 0));
            const size_t uv_off = uv_base + (size_t)sr * stride + (size_t)(cl & ~1);
            uint8_t *row = dst_uv + (uint64_t)r * pitch;
            if (uv_off + w <= src_len) {
                if (!is_nv21) {
                    memcpy(row, src + uv_off, w);
                } else {
                    const uint8_t *sp = src + uv_off;
                    for (uint32_t x = 0; x + 1 < w; x += 2) {
                        row[x] = sp[x + 1];
                        row[x + 1] = sp[x];
                    }
                }
            }
        }
    }

    *out_w = w;
    *out_h = h;
    return dst;
}

static bool drain_outputs(H264VtDecoder *d, int64_t first_timeout_us, bool until_eos) {
    if (!d->mc || !d->started) return false;
    bool saw_eos = false;
    int64_t timeout = first_timeout_us;
    int empty_waits = 0;

    for (int iter = 0; iter < 128; iter++) {
        AMediaCodecBufferInfo info;
        memset(&info, 0, sizeof(info));
        ssize_t idx = AMediaCodec_dequeueOutputBuffer(d->mc, &info, timeout);
        if (idx == AMEDIACODEC_INFO_TRY_AGAIN_LATER) {
            if (!until_eos) break;
            if (++empty_waits >= 20) break;
            timeout = 10000;
            continue;
        }
        if (idx == AMEDIACODEC_INFO_OUTPUT_FORMAT_CHANGED) {
            update_output_format(d);
            timeout = 0;
            continue;
        }
        if (idx == AMEDIACODEC_INFO_OUTPUT_BUFFERS_CHANGED) {
            timeout = 0;
            continue;
        }
        if (idx < 0) {
            if (d->error_logs++ < 10)
                vlog("[%s] dequeueOutputBuffer err=%zd", d->tag, idx);
            break;
        }

        if (info.size > 0) {
            size_t buf_size = 0;
            uint8_t *buf = AMediaCodec_getOutputBuffer(d->mc, (size_t)idx, &buf_size);
            if (buf && (size_t)info.offset < buf_size) {
                const uint8_t *data = buf + info.offset;
                const size_t avail = buf_size - (size_t)info.offset;
                const size_t usable = (size_t)info.size <= avail ? (size_t)info.size : avail;
                if (d->fmt_width <= 0 || d->fmt_height <= 0) update_output_format(d);
                uint32_t w = 0, h = 0;
                uint8_t *nv12 = convert_to_linear_nv12(d, data, usable, &w, &h);
                if (nv12) {
                    McAuMeta meta;
                    memset(&meta, 0, sizeof(meta));
                    if (!take_pending(d, info.presentationTimeUs, &meta)) {
                        meta.pts = H264VT_NO_TIME;
                        meta.dts = H264VT_NO_TIME;
                        meta.codec = d->codec;
                        meta.sps = d->sps_info;
                        meta.hevc = d->hevc_sps;
                    }
                    H264VtFrame *f = (H264VtFrame *)calloc(1, sizeof(*f));
                    if (f) {
                        f->pixbuf = nv12;
                        f->width = w;
                        f->height = h;
                        f->pts = meta.pts;
                        f->dts = meta.dts;
                        f->attached = meta.attached;
                        f->codec = meta.codec;
                        f->sps = meta.sps;
                        f->hevc = meta.hevc;
                        f->au = meta.au;
                        enqueue_frame(d, f);
                        d->decoded_frames++;
                        __atomic_store_n(&g_vdec_last_frame_ms, vdec_now_ms(), __ATOMIC_RELAXED);
                        if (d->decoded_frames == 1 || (d->decoded_frames % 120) == 0) {
                            vlog("[%s] decoded frame #%llu (%ux%u pts=%lld color=0x%x sw=%d)",
                                 d->tag, (unsigned long long)d->decoded_frames, w, h,
                                 (long long)f->pts, (unsigned)d->fmt_color_format, d->using_sw ? 1 : 0);
                        }
                    } else {
                        free(nv12);
                    }
                }
            }
        }
        AMediaCodec_releaseOutputBuffer(d->mc, (size_t)idx, false);
        if (info.flags & AMEDIACODEC_BUFFER_FLAG_END_OF_STREAM) {
            saw_eos = true;
            break;
        }
        timeout = until_eos ? 5000 : 0;
    }
    return saw_eos;
}

static void destroy_codec(H264VtDecoder *d) {
    if (d->mc) {
        if (d->started) AMediaCodec_stop(d->mc);
        AMediaCodec_delete(d->mc);
        d->mc = NULL;
    }
    d->started = false;
    d->eos_sent = false;
    d->fmt_width = d->fmt_height = d->fmt_stride = d->fmt_slice_height = 0;
    d->fmt_color_format = 0;
    d->has_crop = false;
    clear_pending(d);
}

static bool try_configure_codec(H264VtDecoder *d, AMediaCodec *mc, uint32_t w, uint32_t h,
                                bool set_color_fmt) {
    const char *mime = (d->codec == H264VT_CODEC_HEVC) ? "video/hevc" : "video/avc";
    AMediaFormat *fmt = AMediaFormat_new();
    AMediaFormat_setString(fmt, AMEDIAFORMAT_KEY_MIME, mime);
    AMediaFormat_setInt32(fmt, AMEDIAFORMAT_KEY_WIDTH, (int32_t)(w ? w : 1920));
    AMediaFormat_setInt32(fmt, AMEDIAFORMAT_KEY_HEIGHT, (int32_t)(h ? h : 1080));
    if (set_color_fmt) {
        // 21 = COLOR_FormatYUV420SemiPlanar (NV12)
        AMediaFormat_setInt32(fmt, AMEDIAFORMAT_KEY_COLOR_FORMAT, 21);
    }

    // Attach Annex-B csd-0 / csd-1 using literal keys (API 21 compatible).
    if (d->codec == H264VT_CODEC_AVC) {
        if (d->sps_len > 0) {
            uint8_t csd0[sizeof(d->sps) + 4];
            csd0[0] = 0; csd0[1] = 0; csd0[2] = 0; csd0[3] = 1;
            memcpy(csd0 + 4, d->sps, d->sps_len);
            AMediaFormat_setBuffer(fmt, "csd-0", csd0, d->sps_len + 4);
        }
        if (d->pps_len > 0) {
            uint8_t csd1[sizeof(d->pps) + 4];
            csd1[0] = 0; csd1[1] = 0; csd1[2] = 0; csd1[3] = 1;
            memcpy(csd1 + 4, d->pps, d->pps_len);
            AMediaFormat_setBuffer(fmt, "csd-1", csd1, d->pps_len + 4);
        }
    } else if (d->vps_len + d->sps_len + d->pps_len > 0) {
        uint8_t csd0[sizeof(d->vps) + sizeof(d->sps) + sizeof(d->pps) + 12];
        size_t o = 0;
        if (d->vps_len) { csd0[o++]=0; csd0[o++]=0; csd0[o++]=0; csd0[o++]=1; memcpy(csd0+o, d->vps, d->vps_len); o+=d->vps_len; }
        if (d->sps_len) { csd0[o++]=0; csd0[o++]=0; csd0[o++]=0; csd0[o++]=1; memcpy(csd0+o, d->sps, d->sps_len); o+=d->sps_len; }
        if (d->pps_len) { csd0[o++]=0; csd0[o++]=0; csd0[o++]=0; csd0[o++]=1; memcpy(csd0+o, d->pps, d->pps_len); o+=d->pps_len; }
        AMediaFormat_setBuffer(fmt, "csd-0", csd0, o);
    }

    media_status_t st = AMediaCodec_configure(mc, fmt, NULL, NULL, 0);
    AMediaFormat_delete(fmt);
    if (st != AMEDIA_OK) return false;
    st = AMediaCodec_start(mc);
    return st == AMEDIA_OK;
}

static bool create_codec_session(H264VtDecoder *d) {
    destroy_codec(d);
    uint32_t w = 0, h = 0;
    if (d->codec == H264VT_CODEC_HEVC) hevc_sps_dims(&d->hevc_sps, &w, &h);
    else sps_dims(&d->sps_info, &w, &h);
    if (w == 0 || h == 0) {
        w = 1920;
        h = 1080;
    }

    const char *mime = (d->codec == H264VT_CODEC_HEVC) ? "video/hevc" : "video/avc";
    const char *sw_name = (d->codec == H264VT_CODEC_HEVC) ? "c2.android.hevc.decoder" : "c2.android.avc.decoder";
    const char *force_sw = getenv("PS4_VDEC_SW");
    const bool prefer_sw = (force_sw && force_sw[0] == '1');

    AMediaCodec *mc = NULL;
    bool using_sw = false;

    if (!prefer_sw) {
        mc = AMediaCodec_createDecoderByType(mime);
        if (mc) {
            if (!try_configure_codec(d, mc, w, h, true)) {
                AMediaCodec_delete(mc);
                mc = AMediaCodec_createDecoderByType(mime);
                if (mc && !try_configure_codec(d, mc, w, h, false)) {
                    AMediaCodec_delete(mc);
                    mc = NULL;
                }
            }
        }
    }
    if (!mc) {
        mc = AMediaCodec_createCodecByName(sw_name);
        if (mc) {
            using_sw = true;
            if (!try_configure_codec(d, mc, w, h, true)) {
                AMediaCodec_delete(mc);
                mc = AMediaCodec_createCodecByName(sw_name);
                if (mc && !try_configure_codec(d, mc, w, h, false)) {
                    AMediaCodec_delete(mc);
                    mc = NULL;
                }
            }
        }
    }
    if (!mc) {
        vlog("[%s] FAILED to create AMediaCodec for %s (%ux%u)", d->tag, mime, w, h);
        return false;
    }

    d->mc = mc;
    d->started = true;
    d->using_sw = using_sw;
    d->eos_sent = false;
    update_output_format(d);
    vlog("[%s] AMediaCodec %s session %ux%u (sw=%d)", d->tag, mime, w, h, using_sw ? 1 : 0);
    return true;
}

static void scan_au_nals(H264VtDecoder *d, const uint8_t *au, size_t size, H264AuFlags *flags) {
    memset(flags, 0, sizeof(*flags));
    size_t sc = next_start(au, 0, size);
    while (sc < size) {
        const size_t s = sc + 3;
        const size_t nsc = next_start(au, s, size);
        size_t e = nsc;
        while (e > s && au[e - 1] == 0) e--;
        const size_t n = e - s;
        if (n > 0) {
            if (d->codec == H264VT_CODEC_HEVC) {
                const uint8_t type = (uint8_t)((au[s] >> 1) & 0x3f);
                if (type == HEVC_NAL_VPS) {
                    flags->vps = 1;
                    if (keep_param_set(d->vps, sizeof(d->vps), &d->vps_len, au + s, n)) d->params_dirty = true;
                } else if (type == HEVC_NAL_SPS) {
                    flags->sps = 1;
                    if (keep_param_set(d->sps, sizeof(d->sps), &d->sps_len, au + s, n)) {
                        d->params_dirty = true;
                        hevc_parse_sps(au + s, n, &d->hevc_sps);
                    }
                } else if (type == HEVC_NAL_PPS) {
                    flags->pps = 1;
                    if (keep_param_set(d->pps, sizeof(d->pps), &d->pps_len, au + s, n)) d->params_dirty = true;
                } else if (type == HEVC_NAL_AUD) {
                    flags->aud = 1;
                } else if (type == HEVC_NAL_EOS) {
                    flags->end_of_sequence = 1;
                } else if (type == HEVC_NAL_EOB) {
                    flags->end_of_stream = 1;
                } else if (type == HEVC_NAL_FD) {
                    flags->filler = 1;
                } else if (type <= 21) {
                    flags->slice = 1;
                    if (type >= 16 && type <= 21) flags->irap = 1;
                    if (type == HEVC_NAL_IDR_W_RADL || type == HEVC_NAL_IDR_N_LP) flags->idr = 1;
                } else if (type == HEVC_NAL_PREFIX_SEI || type == HEVC_NAL_SUFFIX_SEI) {
                    scan_sei(au + s, n, 2, flags);
                }
            } else {
                const uint8_t type = au[s] & 0x1f;
                switch (type) {
                case 7:
                    flags->sps = 1;
                    if (keep_param_set(d->sps, sizeof(d->sps), &d->sps_len, au + s, n)) {
                        d->params_dirty = true;
                        h264_parse_sps(au + s, n, &d->sps_info);
                    }
                    break;
                case 8:
                    flags->pps = 1;
                    if (keep_param_set(d->pps, sizeof(d->pps), &d->pps_len, au + s, n)) {
                        d->params_dirty = true;
                    }
                    break;
                case 9: flags->aud = 1; break;
                case 10: flags->end_of_sequence = 1; break;
                case 11: flags->end_of_stream = 1; break;
                case 12: flags->filler = 1; break;
                case 6: scan_sei(au + s, n, 1, flags); break;
                default:
                    if (type == 5) flags->idr = 1;
                    if (type >= 1 && type <= 5) flags->slice = 1;
                    break;
                }
            }
        }
        sc = nsc;
    }
}

// ---------------------------------------------------------------------------------------------
// Public API (ps4_h264_vt.h)
// ---------------------------------------------------------------------------------------------

H264VtDecoder *h264vt_create_codec(const char *log_tag, H264VtCodec codec) {
    if (codec != H264VT_CODEC_AVC && codec != H264VT_CODEC_HEVC) return NULL;
    H264VtDecoder *d = (H264VtDecoder *)calloc(1, sizeof(*d));
    if (!d) return NULL;
    snprintf(d->tag, sizeof(d->tag), "%s", log_tag ? log_tag : "h264mc");
    d->codec = codec;
    pthread_mutex_init(&d->dec_lock, NULL);
    pthread_mutex_init(&d->q_lock, NULL);
    vlog("[%s] decoder created (codec=%s)", d->tag, codec == H264VT_CODEC_HEVC ? "HEVC" : "H.264");
    return d;
}

H264VtDecoder *h264vt_create(const char *log_tag) {
    return h264vt_create_codec(log_tag, H264VT_CODEC_AVC);
}

static void drop_queue(H264VtDecoder *d) {
    H264VtFrame *f;
    while ((f = h264vt_pop(d)) != NULL) h264vt_frame_free(f);
}

void h264vt_destroy(H264VtDecoder *d) {
    if (!d) return;
    pthread_mutex_lock(&d->dec_lock);
    vlog("[%s] decoder destroyed (decoded=%llu)", d->tag, (unsigned long long)d->decoded_frames);
    destroy_codec(d);
    pthread_mutex_unlock(&d->dec_lock);
    drop_queue(d);
    pthread_mutex_destroy(&d->q_lock);
    pthread_mutex_destroy(&d->dec_lock);
    free(d);
}

int h264vt_decode(H264VtDecoder *d, const uint8_t *au, size_t size, int64_t pts, int64_t dts,
                  uint64_t attached, int *ready) {
    if (ready) *ready = 0;
    if (!d || !au || size == 0) return H264VT_ERR_DECODE;
    pthread_mutex_lock(&d->dec_lock);
    const uint64_t before = emitted_count(d);
    int rc = 0;

    H264AuFlags flags;
    scan_au_nals(d, au, size, &flags);

    // M1d lifecycle (AGENTS.md §7.4.2; evidence: Codec2Buffer output stops at onStop and
    // NEVER resumes after foreground - the backgrounded hardware codec is reclaimed by the
    // platform (MIUI SmartPower) and stays dead, so the game's decode-retry loop spins at
    // 100% CPU on a black screen). Drop the codec session while backgrounded and let the
    // params_ready path below re-create it on the first decode after resume; sps/pps/vps
    // survive destroy_codec() and any loss of AU's is invisible in a looping video.
    if (ps4_android_lifecycle_is_background()) {
        if (d->mc || d->started) {
            vlog("[%s] background: dropping codec session (M1d suspend)", d->tag);
            destroy_codec(d);
        }
        goto out;
    }

    static uint64_t s_dec_calls = 0;
    const uint64_t call_no = ++s_dec_calls;
    if (call_no <= 10) {
        vlog("[%s] decode #%llu size=%zu pts=%lld slice=%u idr=%u sps=%u(%zu) pps=%u(%zu) hdr=%02x%02x%02x%02x%02x%02x%02x%02x",
             d->tag, (unsigned long long)call_no, size, (long long)pts,
             flags.slice, flags.idr, flags.sps, d->sps_len, flags.pps, d->pps_len,
             size > 0 ? au[0] : 0, size > 1 ? au[1] : 0, size > 2 ? au[2] : 0, size > 3 ? au[3] : 0,
             size > 4 ? au[4] : 0, size > 5 ? au[5] : 0, size > 6 ? au[6] : 0, size > 7 ? au[7] : 0);
    }

    const bool params_ready = d->sps_len > 0 && d->pps_len > 0 &&
                              (d->codec != H264VT_CODEC_HEVC || d->vps_len > 0);
    if (params_ready && (!d->mc || d->params_dirty)) {
        d->params_dirty = false;
        if (!create_codec_session(d)) {
            rc = H264VT_ERR_SESSION;
            goto out;
        }
    }

    if (!flags.slice) goto out;
    if (!d->mc || !d->started) {
        rc = H264VT_ERR_SESSION;
        goto out;
    }

    if (d->eos_sent) {
        AMediaCodec_flush(d->mc);
        clear_pending(d);
        d->eos_sent = false;
    }

    // Drain any ready output before requesting an input buffer to prevent codec pool deadlock.
    drain_outputs(d, 0, false);

    ssize_t in_idx = -1;
    for (int attempt = 0; attempt < 40; attempt++) {
        in_idx = AMediaCodec_dequeueInputBuffer(d->mc, 5000);
        if (in_idx >= 0) break;
        drain_outputs(d, 0, false);
    }
    if (in_idx < 0) {
        if (d->error_logs++ < 10)
            vlog("[%s] dequeueInputBuffer timeout (idx=%zd)", d->tag, in_idx);
        // M1d self-heal: 40 consecutive failures = the codec was reclaimed mid-run and
        // never returns buffers again. Drop the session; the next call re-creates it.
        vlog("[%s] input starvation -> dropping codec session for rebuild", d->tag);
        destroy_codec(d);
        rc = H264VT_ERR_DECODE;
        goto out;
    }

    size_t in_cap = 0;
    uint8_t *in_buf = AMediaCodec_getInputBuffer(d->mc, (size_t)in_idx, &in_cap);
    if (!in_buf || in_cap < size) {
        if (d->error_logs++ < 10)
            vlog("[%s] input buffer too small (%zu < %zu)", d->tag, in_cap, size);
        AMediaCodec_queueInputBuffer(d->mc, (size_t)in_idx, 0, 0, 0, 0);
        rc = H264VT_ERR_NOMEM;
        goto out;
    }

    memcpy(in_buf, au, size);
    const int64_t key = ++d->next_key;
    McAuMeta meta;
    memset(&meta, 0, sizeof(meta));
    meta.key = key;
    meta.pts = pts;
    meta.dts = dts;
    meta.attached = attached;
    meta.codec = d->codec;
    meta.sps = d->sps_info;
    meta.hevc = d->hevc_sps;
    meta.au = flags;
    store_pending(d, &meta);

    media_status_t st = AMediaCodec_queueInputBuffer(d->mc, (size_t)in_idx, 0, size,
                                                     (uint64_t)key, 0);
    if (st != AMEDIA_OK) {
        if (d->error_logs++ < 10)
            vlog("[%s] queueInputBuffer failed st=%d", d->tag, (int)st);
        rc = H264VT_ERR_DECODE;
        goto out;
    }

    drain_outputs(d, d->decoded_frames == 0 ? 15000 : 2000, false);

out:
    if (ready) *ready = (int)(emitted_count(d) - before);
    pthread_mutex_unlock(&d->dec_lock);
    return rc;
}

int h264vt_finish(H264VtDecoder *d) {
    if (!d) return 0;
    pthread_mutex_lock(&d->dec_lock);
    const uint64_t before = emitted_count(d);
    if (d->mc && d->started) {
        if (!d->eos_sent) {
            drain_outputs(d, 0, false);
            ssize_t in_idx = -1;
            for (int attempt = 0; attempt < 20; attempt++) {
                in_idx = AMediaCodec_dequeueInputBuffer(d->mc, 5000);
                if (in_idx >= 0) break;
                drain_outputs(d, 0, false);
            }
            if (in_idx >= 0) {
                AMediaCodec_queueInputBuffer(d->mc, (size_t)in_idx, 0, 0, 0,
                                             AMEDIACODEC_BUFFER_FLAG_END_OF_STREAM);
                d->eos_sent = true;
            }
        }
        drain_outputs(d, 10000, true);
        AMediaCodec_flush(d->mc);
        clear_pending(d);
        d->eos_sent = false;
    }
    const int n = (int)(emitted_count(d) - before);
    pthread_mutex_unlock(&d->dec_lock);
    return n;
}

void h264vt_reset(H264VtDecoder *d) {
    if (!d) return;
    pthread_mutex_lock(&d->dec_lock);
    if (d->mc && d->started) {
        AMediaCodec_flush(d->mc);
        d->eos_sent = false;
    }
    clear_pending(d);
    pthread_mutex_unlock(&d->dec_lock);
    drop_queue(d);
}

H264VtFrame *h264vt_pop(H264VtDecoder *d) {
    if (!d) return NULL;
    pthread_mutex_lock(&d->q_lock);
    H264VtFrame *f = d->head;
    if (f) {
        d->head = f->next;
        if (!d->head) d->tail = NULL;
        d->queued--;
        f->next = NULL;
    }
    pthread_mutex_unlock(&d->q_lock);
    return f;
}

int h264vt_pop_fitting(H264VtDecoder *d, uint64_t capacity, uint64_t extra, H264VtFrame **out,
                       uint64_t *need) {
    if (out) *out = NULL;
    if (!d) return H264VT_POP_EMPTY;
    pthread_mutex_lock(&d->q_lock);
    H264VtFrame *f = d->head;
    if (!f) {
        pthread_mutex_unlock(&d->q_lock);
        return H264VT_POP_EMPTY;
    }
    const uint64_t n = h264vt_nv12_size(f->width, f->height) + extra;
    if (need) *need = n;
    if (capacity < n) {
        pthread_mutex_unlock(&d->q_lock);
        return H264VT_POP_TOO_SMALL;
    }
    d->head = f->next;
    if (!d->head) d->tail = NULL;
    d->queued--;
    f->next = NULL;
    pthread_mutex_unlock(&d->q_lock);
    if (out) *out = f;
    return H264VT_POP_OK;
}

int h264vt_queued(H264VtDecoder *d) {
    if (!d) return 0;
    pthread_mutex_lock(&d->q_lock);
    int n = d->queued;
    pthread_mutex_unlock(&d->q_lock);
    return n;
}

int h264vt_drop_errors(H264VtDecoder *d) {
    if (!d) return 0;
    pthread_mutex_lock(&d->q_lock);
    H264VtFrame **link = &d->head;
    d->tail = NULL;
    while (*link) {
        H264VtFrame *f = *link;
        if (f->error) {
            *link = f->next;
            d->queued--;
            h264vt_frame_free(f);
        } else {
            d->tail = f;
            link = &f->next;
        }
    }
    const int n = d->queued;
    pthread_mutex_unlock(&d->q_lock);
    return n;
}

void h264vt_frame_free(H264VtFrame *f) {
    if (!f) return;
    free(f->pixbuf);
    free(f);
}

void h264vt_copy_nv12(const H264VtFrame *f, uint8_t *dst) {
    if (!f || !f->pixbuf || !dst) return;
    memcpy(dst, f->pixbuf, (size_t)h264vt_nv12_size(f->width, f->height));
}
