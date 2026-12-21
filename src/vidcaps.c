/* SPDX-License-Identifier: MIT */
#include "vid.h"

#include "platform.h"

/* What each device's CPU decodes without dropping frames, and its panel
 * (plorpos-b94k). One table, one row a build: every device of a build has the
 * same chip.
 *
 * The A133P's and the GKD's are measured (see their rows). The others are
 * CAUTIOUS PLACEHOLDERS, NOT MEASURED: guesses from each chip's cores and clock,
 * on the low side, until plorpos-b94k.1's numbers replace them. Too low costs a
 * needless conversion or a warning; too high, a film in jerks. A card file over
 * them is only warned about, never refused (vn_heavy, which also has 10 bits and
 * 50/60 fps). */
#if defined(PLATFORM_ROTATE)            /* T618, 2 A75 + 6 A55. Before H700: it defines both. */
#define H264 1080
#define HEVC 720
#elif defined(PLATFORM_MIYOO)           /* 2 A7: no Video there */
#define H264 480
#define HEVC 0
#elif defined(PLATFORM_H700)            /* 4 A53 at 1.5 GHz */
#define H264 720
#define HEVC 480
#elif defined(PLATFORM_RGDS)            /* RK3566, 4 A55 at 1.8 GHz, not measured. Before GKD, which it defines too. */
#define H264 720
#define HEVC 480
#elif defined(PLATFORM_GKD)             /* RK3576S1, 4 A72 + 4 A53 */
/* Measured, 24 fps, 2026-12-21: 1080 clean in H.264 (12 % of the CPU) and in
 * HEVC (15 %), 10-bit HEVC 720 too (13 %). Its limit was not found: nothing
 * over 1080 was tried. */
#define H264 1080
#define HEVC 1080
#else                                   /* A133P, 4 A53 at 1.8 GHz: Brick, Brick Pro, Zero 40, Zero 28 */
/* Measured on the Brick Pro, 24 fps, 2026-12-21: H.264 1080 clean at 55 % of
 * the CPU; HEVC 720 clean at 30 %, 1080 drops 0.8 to 1.5 %; 10-bit HEVC 720
 * borderline, and only once converted to 8. Inferred, not measured, for the
 * Zero 40 and Zero 28: the same chip. */
#define H264 1080
#define HEVC 720
#endif

static int g_quality;

const vid_caps_t *vid_caps_device(void)
{
	static vid_caps_t c;
	int w = plat_panel_w, h = plat_panel_h;

	/* A film lies on its side: the Zero 40's upright panel plays it across
	 * its width, so that is the box a conversion is made for. */
	if (h > w) h = w * 9 / 16;
	c.w = w & ~1;
	c.h = h & ~1;
	c.kbps = c.w * c.h <= 640 * 480 ? 2000 : c.w * c.h <= 1024 * 768 ? 3500 : 5000;
	c.h264_h = H264;
	c.hevc_h = HEVC;
	return &c;
}

const vid_caps_t *vid_caps(void)
{
	static vid_caps_t c;

	c = *vid_caps_device();
	if (g_quality > 0) {
		c.kbps >>= g_quality;
		c.h264_h = c.hevc_h = 0;        /* nothing as it is: the point is less traffic */
	}
	return &c;
}

void vid_caps_quality(int q) { g_quality = q < 0 || q >= VID_QUALITIES ? 0 : q; }
