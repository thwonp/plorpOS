/* SPDX-License-Identifier: MIT */
/* Does the N64 GPU floor go up, come back, and trip hot?
 *
 *     make check-gpufloor
 *
 * Against a fake sysfs tree in a temp dir: no device, no root. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "../src/gpufloor.h"

static int failures;
static char root[64], dev[128], zone[128], keep[128], minf[200], tempf[200];

#define CHECK(cond, ...)                                                      \
	do {                                                                      \
		if (!(cond)) {                                                        \
			printf("  FAIL: ");                                               \
			printf(__VA_ARGS__);                                              \
			printf("\n        at %s:%d: %s\n", __FILE__, __LINE__, #cond);    \
			failures++;                                                       \
		}                                                                     \
	} while (0)

static void put(const char *p, const char *v)
{
	FILE *f = fopen(p, "w");

	if (!f) { perror(p); exit(1); }
	fputs(v, f);
	fclose(f);
}

static void get(const char *p, char *out, size_t n)
{
	FILE *f = fopen(p, "r");

	out[0] = '\0';
	if (f) { if (!fgets(out, (int)n, f)) out[0] = '\0'; fclose(f); }
	out[strcspn(out, "\n")] = '\0';
}

static void sh(const char *fmt, const char *a)
{
	char c[400];

	snprintf(c, sizeof c, fmt, a);
	if (system(c)) exit(1);
}

static const char *min(void) { static char v[32]; get(minf, v, sizeof v); return v; }

int main(void)
{
	char t[240];

	snprintf(root, sizeof root, "/tmp/gpuf-check-XXXXXX");
	if (!mkdtemp(root)) return 1;
	snprintf(dev, sizeof dev, "%s/devfreq", root);
	snprintf(zone, sizeof zone, "%s/thermal", root);
	snprintf(keep, sizeof keep, "%s/keep", root);
	snprintf(minf, sizeof minf, "%s/27800000.gpu/min_freq", dev);
	snprintf(tempf, sizeof tempf, "%s/thermal_zone3/temp", zone);
	snprintf(t, sizeof t, "%s/27800000.gpu", dev); sh("mkdir -p %s", t);
	snprintf(t, sizeof t, "%s/thermal_zone3", zone); sh("mkdir -p %s", t);
	snprintf(t, sizeof t, "%s/thermal_zone0", zone); sh("mkdir -p %s", t);
	snprintf(t, sizeof t, "%s/thermal_zone0/type", zone); put(t, "soc-thermal\n");
	snprintf(t, sizeof t, "%s/thermal_zone0/temp", zone); put(t, "99000\n");   /* not the GPU's */
	snprintf(t, sizeof t, "%s/thermal_zone3/type", zone); put(t, "gpu-thermal\n");
	snprintf(t, sizeof t, "%s/27800000.gpu/available_frequencies", dev);
	put(t, "300000000 400000000 900000000 500000000 \n");
	gpuf_set_roots(dev, zone, keep);

	CHECK(gpuf_applies("N64") == (GPUFLOOR_ON != 0), "N64 follows the platform switch");
	CHECK(!gpuf_applies("PSP") && !gpuf_applies("DC") && !gpuf_applies(NULL), "only N64");

	/* up, to the largest step whatever the order */
	put(minf, "300000000\n"); put(tempf, "50000\n");
	gpuf_follow(true, 1000);
	CHECK(!strcmp(min(), "900000000"), "floor up, got %s", min());
	gpuf_follow(true, 1500);
	/* released at once, original back, keep gone */
	gpuf_follow(false, 1600);
	CHECK(!strcmp(min(), "300000000"), "restored, got %s", min());
	CHECK(access(keep, F_OK) != 0, "keep file removed");

	/* hot: dropped for the rest of the game, not re-raised, re-armed by the end */
	gpuf_follow(true, 2000);
	CHECK(!strcmp(min(), "900000000"), "up again");
	put(tempf, "86000\n");
	gpuf_follow(true, 2500);   /* inside the check interval: unchanged */
	CHECK(!strcmp(min(), "900000000"), "no read inside the interval");
	gpuf_follow(true, 4500);
	CHECK(!strcmp(min(), "300000000"), "hot drops the floor, got %s", min());
	put(tempf, "50000\n");
	gpuf_follow(true, 9000);
	CHECK(!strcmp(min(), "300000000"), "stays down for the run");
	gpuf_follow(false, 9100);
	gpuf_follow(true, 9200);
	CHECK(!strcmp(min(), "900000000"), "next game re-arms");

	/* launcher died with the floor up: a fresh start puts it back */
	gpuf_set_roots(dev, zone, keep);   /* forgets the in-memory state, as a restart does */
	CHECK(access(keep, F_OK) == 0, "keep survives");
	gpuf_recover();
	CHECK(!strcmp(min(), "300000000"), "recovered, got %s", min());
	CHECK(access(keep, F_OK) != 0, "keep removed by recover");
	gpuf_recover();   /* nothing kept: a no-op */
	CHECK(!strcmp(min(), "300000000"), "recover without keep changes nothing");

	/* no sensor: no floor. A hot start: no floor. */
	snprintf(t, sizeof t, "%s/thermal_zone3/type", zone); put(t, "other\n");
	gpuf_follow(true, 100); gpuf_follow(false, 200);
	CHECK(!strcmp(min(), "300000000"), "no GPU zone, no floor");
	put(t, "gpu-thermal\n"); put(tempf, "90000\n");
	gpuf_follow(true, 100); gpuf_follow(false, 200);
	CHECK(!strcmp(min(), "300000000"), "hot start, no floor");

	/* already at the top (someone else's pin): left alone and not "restored" */
	put(tempf, "40000\n"); put(minf, "900000000\n");
	gpuf_follow(true, 100); gpuf_follow(false, 200);
	CHECK(!strcmp(min(), "900000000"), "someone else's pin untouched");

	sh("rm -rf %s", root);
	printf(failures ? "gpufloor-check: %d FAILED\n" : "gpufloor-check: ok\n", failures);
	return failures != 0;
}
