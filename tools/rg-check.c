/* SPDX-License-Identifier: MIT */
/* ReplayGain's arithmetic (src/muse/rg.c, plorpos-rhfw): which tag wins, the
 * peak cap, Opus's R128 offset, and saturation. */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "../src/muse/rg.h"

static const char *const *g_tags;   /* key, value, ..., NULL */

static const char *tag(void *ctx, const char *key)
{
	const char *const *t;

	(void)ctx;
	for (t = g_tags; *t; t += 2)
		if (!strcasecmp(t[0], key)) return t[1];
	return "";
}

static int fails;

static void expect_db(const char *what, const char *const *tags, int mode, double want)
{
	double db;
	int q;

	g_tags = tags;
	q = rg_gain(tag, NULL, mode, &db);
	if (isnan(want) ? !(isnan(db) && q == RG_UNITY) : fabs(db - want) > 0.01) {
		printf("FAIL %s: got %.3f dB (q %d), want %.3f\n", what, db, q, want);
		fails++;
	} else printf("ok   %s: %.2f dB\n", what, db);
}

int main(void)
{
	static const char *const none[] = { "title", "x", NULL };
	static const char *const both[] = { "REPLAYGAIN_TRACK_GAIN", "-6.20 dB", "REPLAYGAIN_TRACK_PEAK", "0.98",
	                                    "REPLAYGAIN_ALBUM_GAIN", "-8.50 dB", "REPLAYGAIN_ALBUM_PEAK", "1.0", NULL };
	static const char *const track_only[] = { "replaygain_track_gain", "-3.00 dB", NULL };
	static const char *const album_only[] = { "REPLAYGAIN_ALBUM_GAIN", "-4.00 dB", NULL };
	static const char *const loud_peak[] = { "REPLAYGAIN_TRACK_GAIN", "+6.00 dB", "REPLAYGAIN_TRACK_PEAK", "0.9", NULL };
	static const char *const quiet_ok[] = { "REPLAYGAIN_TRACK_GAIN", "+3.00 dB", "REPLAYGAIN_TRACK_PEAK", "0.5", NULL };
	static const char *const opus[] = { "R128_TRACK_GAIN", "-512", "R128_ALBUM_GAIN", "-1280", NULL };
	static const char *const junk[] = { "REPLAYGAIN_TRACK_GAIN", "loud", NULL };
	static const char *const huge[] = { "REPLAYGAIN_TRACK_GAIN", "+30 dB", NULL };
	int16_t s[4] = { 1000, -1000, 30000, -30000 };

	expect_db("off ignores tags", both, RG_OFF, NAN);
	expect_db("no tags = unity", none, RG_TRACK, NAN);
	expect_db("track", both, RG_TRACK, -6.20);
	expect_db("album", both, RG_ALBUM, -8.50);
	expect_db("album falls back to track", track_only, RG_ALBUM, -3.00);
	expect_db("track falls back to album", album_only, RG_TRACK, -4.00);
	expect_db("peak caps a boost", loud_peak, RG_TRACK, 20 * log10(1 / 0.9));
	expect_db("boost the peak allows", quiet_ok, RG_TRACK, 3.00);
	expect_db("opus R128 track +5 dB", opus, RG_TRACK, -2.00 + 5.0);
	expect_db("opus R128 album +5 dB", opus, RG_ALBUM, -5.00 + 5.0);
	expect_db("not a number = unity", junk, RG_TRACK, NAN);
	expect_db("capped at +12 dB", huge, RG_TRACK, 20 * log10(4.0));

	rg_apply(s, 4, 2 * RG_UNITY);
	if (s[0] != 2000 || s[1] != -2000 || s[2] != 32767 || s[3] != -32768) {
		printf("FAIL saturation: %d %d %d %d\n", s[0], s[1], s[2], s[3]);
		fails++;
	} else printf("ok   saturation\n");
	if (rg_mode("track") != RG_TRACK || rg_mode("album") != RG_ALBUM || rg_mode("") != RG_OFF) {
		printf("FAIL rg_mode\n");
		fails++;
	} else printf("ok   rg_mode\n");
	printf(fails ? "\n%d FAILED\n" : "\nall passed\n", fails);
	return fails != 0;
}
