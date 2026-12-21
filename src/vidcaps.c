/* SPDX-License-Identifier: MIT */
#include "vid.h"

#include "platform.h"

/* What each device's CPU decodes without dropping frames, and its panel
 * (plorpos-b94k). One table, one row a build: every device of a build has the
 * same chip.
 *
 * CAUTIOUS PLACEHOLDERS, not measurements: guesses from each chip's cores and
 * clock, on the low side, until plorpos-b94k.1's numbers replace them. Too low
 * costs a needless conversion or a warning; too high, a film in jerks. */
#if defined(PLATFORM_ROTATE)            /* T618, 2 A75 + 6 A55. Before H700: it defines both. */
#define H264 1080
#define HEVC 720
#elif defined(PLATFORM_MIYOO)           /* 2 A7: no Video there */
#define H264 480
#define HEVC 0
#elif defined(PLATFORM_H700)            /* 4 A53 at 1.5 GHz */
#define H264 720
#define HEVC 480
#elif defined(PLATFORM_RGDS)            /* RK3566, 4 A55 at 1.8 GHz. Before GKD, which it defines too. */
#define H264 720
#define HEVC 480
#elif defined(PLATFORM_GKD)             /* RK3576S1, 4 A72 + 4 A53 */
#define H264 1080
#define HEVC 720
#else                                   /* A133P, 4 A53 at 1.8 GHz: Brick, Brick Pro, Zero 40, Zero 28 */
#define H264 720
#define HEVC 480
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
