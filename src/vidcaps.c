/* SPDX-License-Identifier: MIT */
#include "vid.h"

#include "platform.h"
#include "vidhw.h"

/* What each device's CPU decodes without dropping frames, and its panel
 * (plorpos-b94k). One table, one row a build: every device of a build has the
 * same chip.
 *
 * Lines: every row's are measured, at 24 fps on 2026-12-21 and 22, on the device
 * its comment names; its siblings' are inferred. Too low costs a needless
 * conversion or a warning; too high, a film in jerks. A card file over them is
 * only warned about, never refused (vn_heavy, which also has 10 bits and
 * 50/60 fps).
 *
 * Bit rates, in kbit/s, averages. Measured: 10 Mbit/s for H.264 at 1080 and 4
 * at 720, 5 for HEVC at 1080 and 2.2 at 720. Values marked "guess" are above
 * that: they let the usual encodes through and keep out a disc's own 25 to
 * 40 Mbit/s, which is more decoding than was tried and more than a handheld's
 * Wi-Fi can be trusted with. */
#if defined(PLATFORM_ROTATE)            /* T618, 2 A75 + 6 A55. Before H700: it defines both. */
/* Measured, 0 to 1 frame lost a minute, bits with the sound's: H.264 1080 at
 * 24 fps, 24.7 Mbit/s (16 % of the CPU), and at 60 fps, 20.1 (25 %); HEVC 1080
 * at 24 fps, 5 (15 %), and at 60 fps, 8.4 (31 %, none lost in ten minutes, 72 C).
 * 10-bit HEVC 720 clean (18 %); 1080 keeps both A75s full, passes 85 C within a
 * minute, and the clocks then come down: 0.9 % lost over ten minutes, so it
 * stays over the limit. Wi-Fi carries 60 Mbit/s and more. */
#define H264 1080
#define HEVC 1080
#define H264_60 1080
#define HEVC_60 1080
#define H264_KBPS 20500
#define HEVC_KBPS 8500
#elif defined(PLATFORM_ANDROID)
/* Any device: what its own decoders say they take. For a codec they have not,
 * the CPU's work then, the A133P's lines below: few devices are slower. At 60
 * frames none of that. A bit rate is what the decoder takes; more than 60 Mbit/s
 * is no file's average. Said by Android, not measured, but on the MagicX One 35
 * and the Anbernic Vita (see the report of pdroid-40n.4). */
#include "pd_bridge.h"
#define CAP(codec, field, none) (pd_video_caps_get()->codec.h ? pd_video_caps_get()->codec.field : (none))
#define MOST(kbps) ((kbps) > 60000 ? 60000 : (kbps))
#define H264 CAP(h264, h, 1080)
#define HEVC CAP(hevc, h, 720)
#define H264_60 CAP(h264, h60, 0)
#define HEVC_60 CAP(hevc, h60, 0)
#define HEVC_TEN CAP(hevc10, h, 0)
#define H264_KBPS MOST(CAP(h264, kbps, 12000))
#define HEVC_KBPS MOST(CAP(hevc, kbps, 5000))
#elif defined(PLATFORM_MIYOO)           /* 2 A7: no Video there */
#define H264 480
#define HEVC 0
#define H264_KBPS 2000                  /* guess */
#define HEVC_KBPS 0
#elif defined(PLATFORM_H700)            /* 4 A53 at 1.5 GHz */
/* Measured on the RG34XXSP: H.264 1080 clean at 53 % of the CPU; HEVC 720
 * clean at 32 %, 1080 marginal (1.1 to 1.4 % dropped or late, 72 %); 10-bit
 * HEVC 720 clean only once converted to 8, at 73 %. H.264 1080 at 60 fps, by
 * lighten() in video/player.c: with B-frames 32 to 36 pictures a second (10 to
 * 16 Mbit/s, 45 to 59 %); without, 59 of 60 at 12 Mbit/s (65 %) and 30 at 16
 * and 20 (64 %). With the clock held at 1.2 GHz, for a slower sibling, 12
 * Mbit/s still played, 16 with B-frames and 20 without stuttered: hence 13000.
 * Inferred for the other H700 models: the same chip, some with other panels. */
#define H264_60 1080
#define H264_60_KBPS 13000
#define H264 1080
#define HEVC 720
#define H264_KBPS 12000                 /* guess: 10000 measured */
#define HEVC_KBPS 5000                  /* guess at 720: 2200 measured */
#elif defined(PLATFORM_RGDS)            /* RK3566, 4 A55, at up to 2 GHz. Before GKD, which it defines too. */
/* Measured: H.264 1080 clean at 61 % of the CPU; HEVC 720 clean at 42 %, 1080
 * loses 0.8 % and is uneven (82 %); 10-bit HEVC 720 clean at 24 fps (67 %). 1080 at
 * 60 fps plays by what the player leaves out, as on the A133P: with B-frames
 * 36 pictures a second (10 Mbit/s, 64 %); without, all 60 at 12 Mbit/s (82 %)
 * and 30 at 20 (74 %). */
#define H264_60 1080
#define H264_60_KBPS 20500
#define H264 1080
#define HEVC 720
#define H264_KBPS 12000                 /* guess: 10000 measured */
#define HEVC_KBPS 5000                  /* guess at 720: 2400 measured */
#define HEVC_TEN 720
#elif defined(PLATFORM_GKD)             /* RK3576S1, 4 A72 + 4 A53 */
/* Measured: 1080 clean in H.264 (12 % of the CPU) and in HEVC (15 %), 10-bit
 * HEVC 720 too (13 %). At 60 fps, nothing left out: H.264 1080 all 60 at 10 to
 * 20 Mbit/s (21 to 25 %), HEVC 1080 too, at 6 (25 %). Its limit was not found:
 * nothing over 1080 was tried. */
#define H264_60 1080
#define HEVC_60 1080
#define H264_60_KBPS 20500
#define H264 1080
#define HEVC 1080
#define H264_KBPS 20000                 /* guess: 10000 measured */
#define HEVC_KBPS 15500                 /* 1080p60: clean at 15.1 Mbit/s, not at 18.3 */
#else                                   /* A133P, 4 A53 at 1.8 GHz: Brick, Brick Pro, Zero 40, Zero 28 */
/* Measured on the Brick Pro: H.264 1080 clean at 55 % of the CPU; HEVC 720
 * clean at 30 %, 1080 drops 0.8 to 1.5 %; 10-bit HEVC 720 borderline, and only
 * once converted to 8. H.264 1080 at 60 fps plays by what the player leaves
 * out, lighten() in video/player.c: with B-frames 32 to 37 pictures a second
 * (10 to 16 Mbit/s, 55 to 66 %); without, all 60 at 12 Mbit/s (86 %) and 30 at
 * 20 (72 %). Measured on the Zero 40 too, one clip of each: as here. Inferred
 * for the Zero 28: the same chip. */
#define H264_60 1080
#define H264_60_KBPS 20500
#define H264 1080
#define HEVC 720
#define H264_KBPS 12000                 /* guess: 10000 measured */
#define HEVC_KBPS 5000                  /* guess at 720: 2200 measured */
#endif
/* The A133P's video engine, where it can be used (vidhw.h), 8-bit H.264 and
 * HEVC. Measured on the Brick Pro and the Zero 28 on 2026-12-25: 1080 at 24 fps
 * and 35 Mbit/s with 17 % of the CPU, and HEVC at 26; at 60 fps all 60, with
 * B-frames or without, H.264 at 20 and HEVC at 26 Mbit/s (28 to 36 %), and at
 * 30 Mbit/s H.264 lost ten pictures in twenty seconds. */
#define HW_KBPS 36000
#define HW60_KBPS 26000

#ifndef H264_60                         /* no */
#define H264_60 0
#endif
#ifndef H264_60_KBPS                    /* H264_KBPS */
#define H264_60_KBPS 0
#endif
#ifndef HEVC_60                         /* not measured, or no */
#define HEVC_60 0
#endif
#ifndef HEVC_TEN                        /* not measured */
#define HEVC_TEN 0
#endif

/* Converted Quality: a 16:9 box, whatever the panel, and its bit rate - never
 * over what was measured (10 Mbit/s at 1080, 4 at 720). Match Screen has none. */
static const struct { int w, h, kbps; } SIZES[VCQ_COUNT] = {
	[VCQ_1080] = { 1920, 1080, 10000 }, [VCQ_720] = { 1280, 720, 4000 },
	[VCQ_480]  = { 854, 480, 2000 },    [VCQ_LOW] = { 640, 360, 800 },
};
static volatile int g_convert, g_quality;
static volatile bool g_turned;

bool vid_quality_ok(int q) { return q >= 0 && q < VCQ_COUNT && SIZES[q].h <= H264; }

void vid_caps_choose(vid_convert cv, vid_quality q)
{
	g_convert = cv;
	g_quality = vid_quality_ok(q) ? q : VCQ_SCREEN;
}

void vid_caps_turned(bool on) { g_turned = on; }

static void box(vid_caps_t *c, int q)
{
	int w = plat_panel_w, h = plat_panel_h;

	/* A film lies on its side: the Zero 40's upright panel plays it across
	 * its width, so that is the box a conversion is made for - or its length,
	 * turned. */
	if (h > w && g_turned) { int t = w; w = h; h = t; }
	if (h > w) h = w * 9 / 16;
	c->w = w & ~1;
	c->h = h & ~1;
	c->kbps = c->w * c->h <= 640 * 480 ? 2000 : c->w * c->h <= 1024 * 768 ? 3500 : c->w * c->h <= 1280 * 720 ? 4000 : 5000;
	if (q != VCQ_SCREEN) { c->w = SIZES[q].w; c->h = SIZES[q].h; c->kbps = SIZES[q].kbps; }
}

/* A copy a thread: the servers' workers ask too. */
const vid_caps_t *vid_caps_device(void)
{
	static _Thread_local vid_caps_t c;

	box(&c, g_quality);
	c.h264_h = H264;
	c.hevc_h = HEVC;
	c.h264_kbps = H264_KBPS;
	c.hevc_kbps = HEVC_KBPS;
	c.h264_60_h = H264_60;
	c.h264_60_kbps = H264_60_KBPS;
	c.hevc_60_h = HEVC_60;
	c.hevc_ten_h = HEVC_TEN;
	c.hw_kbps = vid_hw() ? HW_KBPS : 0;
	c.hw60_kbps = c.hw_kbps ? HW60_KBPS : 0;
	return &c;
}

const vid_caps_t *vid_caps(void)
{
	static _Thread_local vid_caps_t c;
	int cv = g_convert;

	c = *vid_caps_device();
	if (cv != VCV_NEEDED) {
		c.h264_h = c.hevc_h = cv == VCV_ALWAYS ? 0 : VN_NO_LIMIT;
		c.hevc_ten_h = c.hw_kbps = c.hw60_kbps = 0;
	}
	return &c;
}

const vid_caps_t *vid_caps_beside(void)
{
	static _Thread_local vid_caps_t c;
	vid_caps_t s;

	c = *vid_caps();
	box(&s, VCQ_SCREEN);
	if (c.h > s.h) { c.w = s.w; c.h = s.h; c.kbps = s.kbps; }
	return &c;
}
