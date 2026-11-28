/* SPDX-License-Identifier: MIT */
/* ReplayGain from tags (plorpos-rhfw). See rg.h. */
#include "rg.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define RG_MAX (4 * RG_UNITY)               /* +12 dB: no tag needs more */

/* A gain in dB from `key`, false when the tag is missing or not a number. */
static int tag_num(rg_tag_fn tag, void *ctx, const char *key, double *out)
{
	const char *v = tag(ctx, key);
	char *end;

	if (!v || !v[0]) return 0;
	*out = strtod(v, &end);
	return end != v && isfinite(*out);
}

/* One set (track or album): ReplayGain's tags, else Opus's R128. */
static int gain_of(rg_tag_fn tag, void *ctx, int album, double *db, double *peak)
{
	double r;

	*peak = 0;
	if (tag_num(tag, ctx, album ? "REPLAYGAIN_ALBUM_GAIN" : "REPLAYGAIN_TRACK_GAIN", db)) {
		if (!tag_num(tag, ctx, album ? "REPLAYGAIN_ALBUM_PEAK" : "REPLAYGAIN_TRACK_PEAK", peak))
			*peak = 0;
		return 1;
	}
	if (tag_num(tag, ctx, album ? "R128_ALBUM_GAIN" : "R128_TRACK_GAIN", &r)) {
		*db = r / 256.0 + 5.0;
		return 1;
	}
	return 0;
}

int rg_gain(rg_tag_fn tag, void *ctx, int mode, double *db)
{
	double g, peak, lin;
	long q;

	*db = NAN;
	if (mode != RG_TRACK && mode != RG_ALBUM) return RG_UNITY;
	if (!gain_of(tag, ctx, mode == RG_ALBUM, &g, &peak) &&
	    !gain_of(tag, ctx, mode != RG_ALBUM, &g, &peak))
		return RG_UNITY;
	lin = pow(10.0, g / 20.0);
	if (peak > 0 && lin * peak > 1.0) lin = 1.0 / peak;
	q = lround(lin * RG_UNITY);
	if (q > RG_MAX) q = RG_MAX;
	if (q < 1) q = 1;
	*db = 20.0 * log10((double)q / RG_UNITY);
	return (int)q;
}

void rg_apply(int16_t *s, int n, int q)
{
	int i;

	for (i = 0; i < n; i++) {
		int64_t v = ((int64_t)s[i] * q) >> 16;

		s[i] = v > 32767 ? 32767 : v < -32768 ? -32768 : (int16_t)v;
	}
}

int rg_mode(const char *name)
{
	return !strcmp(name, "track") ? RG_TRACK : !strcmp(name, "album") ? RG_ALBUM : RG_OFF;
}
