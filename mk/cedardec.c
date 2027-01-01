/*
 * H.264 and HEVC decoding with Allwinner's CedarC, for the A133P's video engine
 *
 * This file is meant for FFmpeg's libavcodec (mk/build-video-libs.sh puts it there) and is licensed like it:
 *
 * FFmpeg is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * FFmpeg is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with FFmpeg; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA
 */

/*
 * The libraries are the device firmware's own, in /usr/lib, or those in the folder $CEDAR_DIR, loaded when a decoder
 * is opened. Nothing of theirs is in here: the structures below are our own description, of only the fields used, and
 * good for the versions that src/vidhw.c knows by their contents. CALLER: open this decoder on no other version.
 *
 * What the library cannot take is refused here, by the stream's own headers, and never reaches it: it was seen to
 * write past its memory with a 4K stream. A caller gets an error then, and decodes in software.
 */

#include <dlfcn.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include <time.h>

#include "libavutil/imgutils.h"
#include "libavutil/mem.h"
#include "libavutil/time.h"

#include "avcodec.h"
#include "codec_internal.h"
#include "decode.h"
#include "h264.h"
#include "h2645_parse.h"
#include "h264_parse.h"
#include "h264_ps.h"
#include "hevc/hevc.h"
#include "hevc/parse.h"
#include "hevc/ps.h"
#include "hevc/sei.h"
#include "internal.h"
#include "startcode.h"

enum { CEDAR_H264 = 0x115, CEDAR_HEVC = 0x116 };
enum { CEDAR_YV12 = 4 };
enum { DEC_NO_BUFFER = 4, DEC_NO_DATA = 5 };    /* 0 to 3: it got on. Below, or over: it did not, as with 6,
                                                 * another size, which it says again at every call */

typedef struct CedarStream {
    int codec, width, height, fps, duration, aspect, is_3d, extra_size;
    char *extra;
    int rest[6];
} CedarStream;

typedef struct CedarConfig {
    int unused0[12];
    int format;
    int unused1[2];
    int no_3d;
    int unused2[2];
    int vbv_size;
    int unused3[8];
    int hold_display;               ///< pictures the caller keeps at a time
    int hold_rotate;
    int hold_smooth;
    int unused4[4];
    void **mem_ops;                 ///< filled in by the library
    int unused5[2];
    void *ve_ops, *ve_self;
    int unused6[10];
} CedarConfig;

typedef struct CedarPacket {
    char *data;
    int size;
    int64_t pts, pcr;
    int first, last, id, stream, valid;
    unsigned flags;
    void *info;
} CedarPacket;

typedef struct CedarPicture {
    int id, stream, format, width, height, stride, top, left, bottom, right, fps, aspect;
    int progressive, top_field_first, repeat_first;
    int64_t pts, pcr;
    uint8_t *data[4];
    int rest[24];
} CedarPicture;

_Static_assert(sizeof(CedarStream) == 64 && offsetof(CedarStream, extra) == 32, "CedarStream");
_Static_assert(sizeof(CedarConfig) == 208 && offsetof(CedarConfig, format) == 48 &&
               offsetof(CedarConfig, vbv_size) == 72 && offsetof(CedarConfig, hold_display) == 108 &&
               offsetof(CedarConfig, mem_ops) == 136 && offsetof(CedarConfig, ve_ops) == 152, "CedarConfig");
_Static_assert(sizeof(CedarPacket) == 64 && offsetof(CedarPacket, pts) == 16 &&
               offsetof(CedarPacket, info) == 56, "CedarPacket");
_Static_assert(offsetof(CedarPicture, pts) == 64 && offsetof(CedarPicture, data) == 80, "CedarPicture");

#define LOG_NOTHING 7               /* else it writes to stdout, several lines a second */
#define MEM_OPS_FLUSH 7             /* void (*)(void *mem, int size): the CPU's cache, out and forgotten */

static struct {
    void *(*create)(void);
    void (*destroy)(void *);
    int (*init)(void *, CedarStream *, CedarConfig *);
    void (*reset)(void *);
    int (*decode)(void *, int eos, int key_only, int drop_b, int64_t now);
    int (*request_buffer)(void *, int size, char **, int *, char **, int *, int stream);
    int (*submit)(void *, CedarPacket *, int stream);
    CedarPicture *(*request_picture)(void *, int stream);
    int (*return_picture)(void *, CedarPicture *);
    void (*log_level)(int);
} api;
static int api_ok;

/* For the player, which is linked with this (src/video/player.c): when a call into the library began, in
 * CLOCK_BOOTTIME's ms, and 0 outside of one. One that stays has hung, with every thread that waits for this one. */
extern atomic_llong cedar_since;
atomic_llong cedar_since;
/* And the packets the library has been given since the start. */
extern atomic_int cedar_given;
atomic_int cedar_given;

static void enter(void)
{
    struct timespec t;

    clock_gettime(CLOCK_BOOTTIME, &t);
    atomic_store(&cedar_since, t.tv_sec * 1000LL + t.tv_nsec / 1000000);
}

static void leave(void)
{
    atomic_store(&cedar_since, 0);
}

typedef struct CedarContext {
    void *dec;
    void (*flush_cache)(void *, int);
    AVPacket *pkt;
    int have;                       ///< pkt is yet to be given to the library
    int eof;
    int ends;                       ///< times it had nothing more after the last packet
    int waited;                     ///< before asking for another packet
    int idle;                       ///< nothing left to decode in what it was given
    int blind;                      ///< packets given since the last picture
    int stuck;                      ///< calls in a row that led nowhere
    int refused;                    ///< the error, from the first packet it is not to have: from there on nothing is
                                    ///< for it, or it would go on with what follows a header it never saw
    int width, height;              ///< of the stream it was opened for
    int timed;                      ///< a packet had a time
    int refs;                       ///< the most pictures it is to keep for later ones
    int coded_width, coded_height;  ///< and before its edges are cut off
    uint32_t start_code;            ///< the last bytes seen, for check_packet
    H264ParamSets h264;             ///< the headers so far
    HEVCParamSets hevc;
} CedarContext;

#define TIME_BASE_US ((AVRational){ 1, 1000000 })
#define PTS_BASE 3600000000LL       /* the library takes a negative time for none */
#define SOON_BLIND 8                /* from here on packets wait, 10 ms each */
#define MAX_BLIND 64
#define MAX_STUCK 500
#define MAX_ENDS 5                  /* at the end of the stream, 10 ms each */

#define PATH_SIZE 512
static const char *path(const char *name, char buf[PATH_SIZE])
{
    const char *dir = getenv("CEDAR_DIR");

    snprintf(buf, PATH_SIZE, "%s/lib%s.so", dir ? dir : "/usr/lib", name);
    return buf;
}

static av_cold void load_api(void)
{
    /* In the order they need each other: by path, so that none is looked for elsewhere. */
    static const char *const names[] = {
        "cdc_base", "VE", "MemAdapter", "videoengine", "fbm",
        "sbm", "scaledown", "aftertreatment", "vdecoder",
    };
    void *h = NULL;
    void (*add_plugin)(const char *);
    char buf[PATH_SIZE];

    for (int i = 0; i < FF_ARRAY_ELEMS(names); i++)
        if (!(h = dlopen(path(names[i], buf), RTLD_NOW | RTLD_GLOBAL)))
            return;
#define SYM(p, name) if (!(*(void **)&(p) = dlsym(h, name))) return
    SYM(api.create,          "CreateVideoDecoder");
    SYM(api.destroy,         "DestroyVideoDecoder");
    SYM(api.init,            "InitializeVideoDecoder");
    SYM(api.reset,           "ResetVideoDecoder");
    SYM(api.decode,          "DecodeVideoStream");
    SYM(api.request_buffer,  "RequestVideoStreamBuffer");
    SYM(api.submit,          "SubmitVideoStreamData");
    SYM(api.request_picture, "RequestPicture");
    SYM(api.return_picture,  "ReturnPicture");
    SYM(api.log_level,       "log_set_level");
    SYM(add_plugin,          "AddVDPluginSingle");
#undef SYM
    api.log_level(LOG_NOTHING);
    add_plugin(path("awh264", buf));
    add_plugin(path("awh265", buf));
    api_ok = 1;
}

static void take_vui(AVCodecContext *avctx, const H2645VUI *vui)
{
    if (vui->sar.num > 0 && vui->sar.den > 0)
        avctx->sample_aspect_ratio = vui->sar;
    if (!vui->video_signal_type_present_flag)
        return;
    avctx->color_range = vui->video_full_range_flag ? AVCOL_RANGE_JPEG : AVCOL_RANGE_MPEG;
    if (vui->colour_description_present_flag) {
        avctx->color_primaries = vui->colour_primaries;
        avctx->color_trc       = vui->transfer_characteristics;
        avctx->colorspace      = vui->matrix_coeffs;
    }
}

/* The size, from each header there is: the first is the one it is opened for. The library decodes the picture whole,
 * so its limit is on that, whatever is shown of it. */
static int take_size(AVCodecContext *avctx, int coded_w, int coded_h, int w, int h)
{
    CedarContext *s = avctx->priv_data;

    if (w <= 0 || h <= 0 || coded_w > 1920 || coded_h > 1088)
        return AVERROR_PATCHWELCOME;
    if (s->width)
        return w == s->width && h == s->height && coded_w == s->coded_width && coded_h == s->coded_height ?
               0 : AVERROR_PATCHWELCOME;
    s->coded_width  = coded_w;
    s->coded_height = coded_h;
    s->width  = w;
    s->height = h;
    return ff_set_dimensions(avctx, w, h);
}

/* It has room for as many pictures as the first header says, and goes down with the player at more. */
static int take_refs(AVCodecContext *avctx, int refs)
{
    CedarContext *s = avctx->priv_data;

    if (s->dec && refs > s->refs)
        return AVERROR_PATCHWELCOME;
    s->refs = FFMAX(s->refs, refs);
    return 0;
}

static int refuse(AVCodecContext *avctx)
{
    av_log(avctx, AV_LOG_VERBOSE, "not a stream for the video engine\n");
    return AVERROR_PATCHWELCOME;
}

/* Whether the library can take what the headers so far announce: 8 bits, 4:2:0, no larger than 1080p, and no other size
 * or more pictures to keep than it was opened for. */
static int check_headers(AVCodecContext *avctx)
{
    CedarContext *s = avctx->priv_data;

    for (int i = 0; i < MAX_SPS_COUNT; i++) {
        const SPS *sps = s->h264.sps_list[i];
        if (!sps)
            continue;
        if (sps->bit_depth_luma != 8 || sps->bit_depth_chroma != 8 || sps->chroma_format_idc != 1 ||
            (sps->profile_idc != 66 && sps->profile_idc != 77 && sps->profile_idc != 100) ||
            take_size(avctx, 16 * sps->mb_width, 16 * sps->mb_height,
                      16 * sps->mb_width  - sps->crop_left - sps->crop_right,
                      16 * sps->mb_height - sps->crop_top  - sps->crop_bottom) ||
            take_refs(avctx, sps->ref_frame_count))
            return refuse(avctx);
        take_vui(avctx, &sps->vui);
    }
    for (int i = 0; i < HEVC_MAX_SPS_COUNT; i++) {
        const HEVCSPS *sps = s->hevc.sps_list[i];
        if (!sps)
            continue;
        if (sps->bit_depth != 8 || sps->bit_depth_chroma != 8 || sps->chroma_format_idc != 1 ||
            take_size(avctx, sps->width, sps->height,
                      sps->width  - sps->output_window.left_offset - sps->output_window.right_offset,
                      sps->height - sps->output_window.top_offset  - sps->output_window.bottom_offset) ||
            take_refs(avctx, sps->temporal_layer[FFMAX(sps->max_sub_layers - 1, 0)].max_dec_pic_buffering))
            return refuse(avctx);
        take_vui(avctx, &sps->vui.common);
    }
    return 0;
}

/* What it cannot read of these says nothing: the filter before this repeats them in the stream. */
static int read_extradata(AVCodecContext *avctx)
{
    CedarContext *s = avctx->priv_data;
    int a, b;

    if (avctx->codec_id == AV_CODEC_ID_H264) {
        ff_h264_decode_extradata(avctx->extradata, avctx->extradata_size, &s->h264, &a, &b, 0, avctx);
    } else {
        HEVCSEI *sei = av_mallocz(sizeof(*sei));

        if (!sei)
            return AVERROR(ENOMEM);
        ff_hevc_decode_extradata(avctx->extradata, avctx->extradata_size, &s->hevc, sei, &a, &b, 0, 0, avctx);
        ff_hevc_reset_sei(sei);
        av_free(sei);
    }
    return check_headers(avctx);
}

/* One header, from its start code on. */
static int read_header(AVCodecContext *avctx, const uint8_t *data, int size)
{
    CedarContext *s = avctx->priv_data;
    H2645Packet nals = { 0 };
    int ret = ff_h2645_packet_split(&nals, data, size, avctx, 0, avctx->codec_id, H2645_FLAG_SMALL_PADDING);

    if (ret >= 0) {
        H2645NAL *n = nals.nals;

        if (nals.nb_nals != 1)
            ret = AVERROR_INVALIDDATA;
        else if (avctx->codec_id == AV_CODEC_ID_H264)
            /* Not one for a second view, whose size nothing here reads. */
            ret = n->type == H264_NAL_SPS ? ff_h264_decode_seq_parameter_set(&n->gb, avctx, &s->h264, 0) :
                                            AVERROR_PATCHWELCOME;
        else if (n->nuh_layer_id)
            ret = AVERROR_PATCHWELCOME;
        else
            ret = n->type == HEVC_NAL_VPS ? ff_hevc_decode_nal_vps(&n->gb, avctx, &s->hevc) :
                                            ff_hevc_decode_nal_sps(&n->gb, avctx, &s->hevc, 0, 0);
    }
    ff_h2645_packet_uninit(&nals);
    return ret;
}

/* The headers in a packet, wherever they are: only the container says which packets are key frames. One there that
 * cannot be read is refused, for the library would read it. */
static int check_packet(AVCodecContext *avctx, const uint8_t *data, int size)
{
    CedarContext *s = avctx->priv_data;
    const uint8_t *p = data, *end = data + size, *from = NULL;
    int found = 0;

    while (p < end) {
        int type, h264 = avctx->codec_id == AV_CODEC_ID_H264;

        p = avpriv_find_start_code(p, end, &s->start_code);
        if ((s->start_code & 0xffffff00) != 0x100)
            break;
        if (from && read_header(avctx, from, p - 4 - from) < 0)
            return refuse(avctx);
        from = NULL;
        type = h264 ? s->start_code & 31 : s->start_code >> 1 & 63;
        if (h264 ? type != H264_NAL_SPS && type != H264_NAL_SUB_SPS : type != HEVC_NAL_VPS && type != HEVC_NAL_SPS)
            continue;
        if (p - data < 4)               /* its start code began in the packet before */
            return refuse(avctx);
        from = p - 4;
        found = 1;
    }
    if (from && read_header(avctx, from, end - from) < 0)
        return refuse(avctx);
    return found ? check_headers(avctx) : 0;
}

static av_cold int cedar_close(AVCodecContext *avctx)
{
    CedarContext *s = avctx->priv_data;

    enter();
    if (s->dec)
        api.destroy(s->dec);
    leave();
    s->dec = NULL;
    av_packet_free(&s->pkt);
    ff_h264_ps_uninit(&s->h264);
    ff_hevc_ps_uninit(&s->hevc);
    return 0;
}

/* Once the size is known: from the extradata, or else from the first packet. */
static int open_decoder(AVCodecContext *avctx)
{
    CedarContext *s = avctx->priv_data;
    /* Not the extradata: the bitstream filter repeats it in the stream, and with HEVC's the library writes where it
     * should not. */
    CedarStream st = { .codec = avctx->codec_id == AV_CODEC_ID_H264 ? CEDAR_H264 : CEDAR_HEVC,
                       .width = s->width, .height = s->height };
    CedarConfig cfg = { .format = CEDAR_YV12, .no_3d = 1, .hold_display = 1, .hold_smooth = 1 };

    if (!(s->dec = api.create()))
        return AVERROR_EXTERNAL;
    if (api.init(s->dec, &st, &cfg) || !cfg.mem_ops || !cfg.mem_ops[MEM_OPS_FLUSH]) {
        api.destroy(s->dec);
        s->dec = NULL;
        return AVERROR_EXTERNAL;
    }
    api.log_level(LOG_NOTHING);     /* init sets it to what /vendor/etc/cedarc.conf says */
    *(void **)&s->flush_cache = cfg.mem_ops[MEM_OPS_FLUSH];
    return 0;
}

static av_cold int cedar_init(AVCodecContext *avctx)
{
    static pthread_once_t once = PTHREAD_ONCE_INIT;
    CedarContext *s = avctx->priv_data;
    int ret;

    pthread_once(&once, load_api);
    if (!api_ok) {
        av_log(avctx, AV_LOG_VERBOSE, "no CedarC\n");
        return AVERROR(ENOSYS);
    }
    avctx->pix_fmt = AV_PIX_FMT_YUV420P;
    s->start_code = -1;
    if (!(s->pkt = av_packet_alloc()))
        return AVERROR(ENOMEM);
    if (avctx->extradata_size > 0 && (ret = read_extradata(avctx)) < 0)
        return ret;
    if (!s->width)
        return 0;
    enter();
    ret = open_decoder(avctx);
    leave();
    return ret;
}

static int gave_up(AVCodecContext *avctx, const char *at, int n)
{
    av_log(avctx, AV_LOG_WARNING, "CedarC gave up: %s, %d\n", at, n);
    return AVERROR_EXTERNAL;
}

/* pkt to the library. 1: its buffer is full. */
static int submit(AVCodecContext *avctx)
{
    CedarContext *s = avctx->priv_data;
    char *a, *b;
    int na, nb, ret;
    CedarPacket p = { .size = s->pkt->size, .pts = -1, .first = 1, .last = 1, .valid = 1 };

    s->timed |= s->pkt->pts != AV_NOPTS_VALUE;
    /* H.264 in AVI has only the times to decode at, which the library does not hand on with the pictures. The first
     * packet from Matroska comes from mpv without either. */
    ret = s->refused = s->timed || s->pkt->dts == AV_NOPTS_VALUE ? check_packet(avctx, s->pkt->data, s->pkt->size) :
                                                                  refuse(avctx);
    if (!ret && !s->dec)
        ret = s->width ? (s->refused = open_decoder(avctx)) : AVERROR_INVALIDDATA;  /* no header yet */
    if (ret < 0) {
        av_packet_unref(s->pkt);
        s->have = 0;
        return ret;
    }
    if (api.request_buffer(s->dec, p.size, &a, &na, &b, &nb, 0) || na + nb < p.size)
        return 1;
    na = FFMIN(na, p.size);
    memcpy(a, s->pkt->data, na);
    if (na < p.size)
        memcpy(b, s->pkt->data + na, p.size - na);
    p.data = a;
    if (s->pkt->pts != AV_NOPTS_VALUE)
        p.pts = av_rescale_q(s->pkt->pts, avctx->pkt_timebase, TIME_BASE_US) + PTS_BASE;
    ret = api.submit(s->dec, &p, 0);
    atomic_fetch_add(&cedar_given, 1);
    av_packet_unref(s->pkt);
    s->have = 0;
    s->blind++;
    s->waited = 0;
    s->idle = 0;
    return ret ? gave_up(avctx, "a packet", ret) : 0;
}

/* Copied, so that the library never waits for a picture that is on its way to the screen. */
static int output(AVCodecContext *avctx, AVFrame *frame, CedarPicture *p)
{
    CedarContext *s = avctx->priv_data;
    int cs = p->stride / 2, ret = AVERROR_EXTERNAL;
    const uint8_t *src[4];
    const int strides[4] = { p->stride, cs, cs };

    if (p->format == CEDAR_YV12 && p->data[0] && p->left >= 0 && p->top >= 0 &&
        p->left + s->width <= p->stride && p->top + s->height <= p->height &&
        (ret = ff_get_buffer(avctx, frame, 0)) >= 0) {
        s->flush_cache(p->data[0], p->stride * p->height * 3 / 2);
        src[0] = p->data[0] + p->top * p->stride + p->left;
        src[2] = p->data[0] + p->height * p->stride + p->top / 2 * cs + p->left / 2;
        src[1] = src[2] + p->height / 2 * cs;
        src[3] = NULL;
        av_image_copy(frame->data, frame->linesize, src, strides, avctx->pix_fmt, s->width, s->height);
        frame->pts = p->pts < 0 ? AV_NOPTS_VALUE :
                     av_rescale_q(p->pts - PTS_BASE, TIME_BASE_US, avctx->pkt_timebase);
        frame->pkt_dts = AV_NOPTS_VALUE;
        if (!p->progressive)
            frame->flags |= AV_FRAME_FLAG_INTERLACED | (p->top_field_first ? AV_FRAME_FLAG_TOP_FIELD_FIRST : 0);
    }
    api.return_picture(s->dec, p);
    s->blind = s->stuck = s->ends = 0;
    return ret;
}

static int receive_frame(AVCodecContext *avctx, AVFrame *frame)
{
    CedarContext *s = avctx->priv_data;

    if (s->refused)
        return s->refused;
    for (;;) {
        CedarPicture *p = s->dec ? api.request_picture(s->dec, 0) : NULL;
        int ret;

        if (p)
            return output(avctx, frame, p);
        /* Only once it is out of data: it may have no picture free for a while, and is not to be fed meanwhile. It
         * also says so of data its own thread has not looked at yet, which takes long when the CPU is busy. */
        if (!s->have && !s->eof && (s->idle || !s->dec)) {
            if (s->blind > SOON_BLIND && !s->waited) {
                s->waited = 1;
                s->idle = 0;
                av_usleep(10000);
                continue;
            }
            ret = ff_decode_get_packet(avctx, s->pkt);
            if (ret == AVERROR_EOF)
                s->eof = 1;
            else if (ret >= 0)
                s->have = 1;
            else
                return ret;
        }
        if (s->have && (ret = submit(avctx)) < 0)
            return ret;
        if (!s->dec)
            return s->eof ? AVERROR_EOF : AVERROR(EAGAIN);
        /* A stream it makes nothing of, though it says so of no packet. */
        if (s->blind > MAX_BLIND)
            return gave_up(avctx, "no picture", s->blind);
        ret = api.decode(s->dec, s->eof && !s->have, 0, 0, 0);
        if (ret < 0 || ret > DEC_NO_DATA)
            return gave_up(avctx, "decoding", ret);
        s->idle = ret == DEC_NO_DATA;
        if (s->idle && s->eof && !s->have) {
            if ((p = api.request_picture(s->dec, 0)))
                return output(avctx, frame, p);
            if (++s->ends > MAX_ENDS)
                return AVERROR_EOF;
            av_usleep(10000);
            continue;
        }
        if (ret != DEC_NO_BUFFER && !(s->idle && s->have))
            s->stuck = 0;
        else if (++s->stuck > MAX_STUCK)
            return gave_up(avctx, "stuck", ret);
        else
            av_usleep(1000);
    }
}

static int cedar_receive_frame(AVCodecContext *avctx, AVFrame *frame)
{
    int ret;

    enter();
    ret = receive_frame(avctx, frame);
    leave();
    return ret;
}

static av_cold void cedar_flush(AVCodecContext *avctx)
{
    CedarContext *s = avctx->priv_data;

    enter();
    if (s->dec)
        api.reset(s->dec);
    leave();
    av_packet_unref(s->pkt);
    s->have = s->eof = s->blind = s->stuck = s->ends = 0;
    s->idle = 1;
    s->start_code = -1;
}

#define CEDAR_DECODER(x, X, bsf) \
const FFCodec ff_##x##_cedar_decoder = { \
    .p.name         = #x "_cedar", \
    CODEC_LONG_NAME(#X " (Allwinner CedarC)"), \
    .p.type         = AVMEDIA_TYPE_VIDEO, \
    .p.id           = AV_CODEC_ID_##X, \
    .priv_data_size = sizeof(CedarContext), \
    .init           = cedar_init, \
    .close          = cedar_close, \
    FF_CODEC_RECEIVE_FRAME_CB(cedar_receive_frame), \
    .flush          = cedar_flush, \
    .bsfs           = bsf, \
    .p.capabilities = AV_CODEC_CAP_DELAY | AV_CODEC_CAP_HARDWARE | AV_CODEC_CAP_AVOID_PROBING, \
    .caps_internal  = FF_CODEC_CAP_NOT_INIT_THREADSAFE | FF_CODEC_CAP_INIT_CLEANUP, \
    .p.wrapper_name = "cedar", \
};

CEDAR_DECODER(h264, H264, "h264_mp4toannexb")
CEDAR_DECODER(hevc, HEVC, "hevc_mp4toannexb")
