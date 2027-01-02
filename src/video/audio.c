/* SPDX-License-Identifier: MIT */
/* Where the sound goes while the player runs: plat_child_audio (platform.c)
 * says it, as it does to native PICO-8's pico8sdl.so, and plat_run waits for
 * the answer before it freezes the player under a screen of its own. */
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "player.h"

#ifdef VIDEO_HOST
#include <stdlib.h>
static const char *want_path(void) { const char *e = getenv("VIDEO_AUDIO"); return e ? e : ""; }
static const char *now_path(void) { static char p[256]; snprintf(p, sizeof p, "%s-now", want_path()); return p; }
static const char *level_path(void) { const char *e = getenv("VIDEO_LEVEL"); return e ? e : ""; }
#else
static const char *want_path(void) { return "/tmp/plorpos-pico8-audio"; }
static const char *now_path(void) { return "/tmp/plorpos-pico8-audio-now"; }
static const char *level_path(void) { return "/tmp/plorpos-video-level"; }
#endif

/* What a build calls the codec besides "" (platform.h AOUT_CODEC_PCM). */
static bool is_codec(const char *dev) { return !dev[0] || !strcmp(dev, "Playback"); }

bool vp_sink_parse(const char *line, vp_sink *out)
{
	const char *tab = strchr(line, '\t');

	if (!tab || (size_t)(tab - line) >= sizeof out->dev) return false;
	memset(out, 0, sizeof *out);
	memcpy(out->dev, line, (size_t)(tab - line));
	out->none = !strcmp(out->dev, "-");
	if (out->none) out->dev[0] = '\0';
	out->named = !out->none && !is_codec(out->dev);
	return true;
}

bool vp_sink_read(vp_sink *out, char *raw, size_t n)
{
	FILE *f = fopen(want_path(), "re");
	bool ok = false;

	if (!f) return false;
	if (fgets(raw, (int)n, f)) ok = vp_sink_parse(raw, out);
	fclose(f);
	return ok;
}

bool vp_level_read(vp_level *out)
{
	FILE *f = fopen(level_path(), "re");
	bool ok;

	if (!f) return false;
	ok = fscanf(f, "%u %d %d %d", &out->n, &out->kind, &out->val, &out->max) == 4 && out->max > 0;
	fclose(f);
	return ok;
}

void vp_sink_now(const char *raw)
{
	char tmp[280];
	FILE *f;

	if (!want_path()[0]) return;
	snprintf(tmp, sizeof tmp, "%s.tmp", now_path());
	if (!(f = fopen(tmp, "we"))) return;
	fputs(raw ? raw : "-\t\n", f);
	if (fclose(f) == 0) rename(tmp, now_path());
}

void vp_sink_forget(void)
{
	if (want_path()[0]) unlink(now_path());
}
