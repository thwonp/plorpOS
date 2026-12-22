/* SPDX-License-Identifier: MIT */
/* The GPU clock floor: see gpufloor.h. */
#include "plat_tmp.h"
#include "gpufloor.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static char g_devfreq[96] = "/sys/class/devfreq";
static char g_thermal[96] = "/sys/class/thermal";
static char g_keep[96]    = PLAT_TMP "/plorpos.gpumin";

static bool     g_held;     /* the floor is up */
static bool     g_off;      /* tripped or failed: no more this game */
static unsigned g_checked;

void gpuf_set_roots(const char *devfreq, const char *thermal, const char *keep)
{
	snprintf(g_devfreq, sizeof g_devfreq, "%s", devfreq);
	snprintf(g_thermal, sizeof g_thermal, "%s", thermal);
	snprintf(g_keep, sizeof g_keep, "%s", keep);
	g_held = g_off = false;
}

bool gpuf_applies(const char *tag)
{
	return GPUFLOOR_ON && tag && !strcmp(tag, "N64");
}

static bool read_line(const char *path, char *out, size_t n)
{
	FILE *f = fopen(path, "r");

	if (!f) return false;
	if (!fgets(out, (int)n, f)) out[0] = '\0';
	fclose(f);
	out[strcspn(out, "\r\n")] = '\0';
	return out[0] != '\0';
}

static bool write_str(const char *path, const char *v)
{
	FILE *f = fopen(path, "w");
	bool ok;

	if (!f) return false;
	ok = fputs(v, f) >= 0;
	return fclose(f) == 0 && ok;
}

/* The directory in `root` whose name ends in "gpu" (27800000.gpu, gpu). */
static bool find_node(char *out, size_t n)
{
	DIR *d = opendir(g_devfreq);
	struct dirent *e;
	bool ok = false;

	if (!d) return false;
	while (!ok && (e = readdir(d))) {
		size_t l = strlen(e->d_name);

		if (l >= 3 && !strcmp(e->d_name + l - 3, "gpu")) {
			snprintf(out, n, "%s/%s", g_devfreq, e->d_name);
			ok = true;
		}
	}
	closedir(d);
	return ok;
}

/* The GPU zone's temperature in millidegrees, or -1. */
static long gpu_temp(void)
{
	DIR *d = opendir(g_thermal);
	struct dirent *e;
	long t = -1;

	if (!d) return -1;
	while (t < 0 && (e = readdir(d))) {
		char p[400], ty[48], v[24];

		if (strncmp(e->d_name, "thermal_zone", 12)) continue;
		snprintf(p, sizeof p, "%s/%s/type", g_thermal, e->d_name);
		if (!read_line(p, ty, sizeof ty) || !strstr(ty, "gpu")) continue;
		snprintf(p, sizeof p, "%s/%s/temp", g_thermal, e->d_name);
		if (read_line(p, v, sizeof v)) t = atol(v);
	}
	closedir(d);
	return t;
}

/* The kept value goes back to whatever node is there; the file goes only when
 * the write took, so a failed one is tried again at the next start. */
void gpuf_recover(void)
{
	char node[128], p[200], v[32];

	g_held = false;
	if (!read_line(g_keep, v, sizeof v)) { unlink(g_keep); return; }
	if (!find_node(node, sizeof node)) return;
	snprintf(p, sizeof p, "%s/min_freq", node);
	if (write_str(p, v)) {
		unlink(g_keep);
		fprintf(stderr, "gpufloor: min_freq back to %s\n", v);
	}
}

static void engage(void)
{
	char node[128], p[200], freqs[256], cur[32], top[32];
	unsigned long hi = 0, v;
	char *s = freqs;
	FILE *f;
	long t;

	g_off = true;   /* until it works; a failure is not retried this game */
	if (!find_node(node, sizeof node)) return;
	t = gpu_temp();
	if (t < 0 || t >= GPUF_HOT_MC) return;   /* no sensor, no floor */
	snprintf(p, sizeof p, "%s/available_frequencies", node);
	if (!(f = fopen(p, "r"))) return;
	freqs[fread(freqs, 1, sizeof freqs - 1, f)] = '\0';
	fclose(f);
	while ((v = strtoul(s, &s, 10)) > 0) if (v > hi) hi = v;
	snprintf(p, sizeof p, "%s/min_freq", node);
	if (!hi || !read_line(p, cur, sizeof cur)) return;
	snprintf(top, sizeof top, "%lu", hi);
	if (strtoul(cur, NULL, 10) >= hi) return;   /* already there: not ours to undo */
	if (!write_str(g_keep, cur)) return;
	if (!write_str(p, top)) { unlink(g_keep); return; }
	g_held = true;
	g_off = false;
	fprintf(stderr, "gpufloor: min_freq %s -> %s\n", cur, top);
}

static void release(const char *why)
{
	if (!g_held) return;
	gpuf_recover();
	fprintf(stderr, "gpufloor: released (%s)\n", why);
}

void gpuf_follow(bool want, unsigned now_ms)
{
	if (!want) {
		release("game ended");
		g_off = false;
		return;
	}
	if (g_off) return;
	if (!g_held) {
		engage();
		g_checked = now_ms;
		return;
	}
	if (now_ms - g_checked < GPUF_CHECK_MS) return;
	g_checked = now_ms;
	{
		long t = gpu_temp();

		if (t < 0 || t >= GPUF_HOT_MC) {
			release(t < 0 ? "no temperature" : "hot");
			g_off = true;
		}
	}
}
