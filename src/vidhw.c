/* SPDX-License-Identifier: MIT */
#include "vidhw.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

/* Eight hex digits: enough to tell films apart, and no title or path. */
static void name_of(const char *id, char out[9])
{
	uint32_t h = 2166136261u;

	for (; *id; id++) h = (h ^ (unsigned char)*id) * 16777619u;
	snprintf(out, 9, "%08x", h);
}

bool vid_hw_listed(const char *list, const char *id)
{
	char n[9];

	name_of(id, n);
	return strstr(list, n) != NULL;
}

static void add(char list[VID_HW_LIST], const char *n)
{
	size_t len = strlen(list);

	if (strstr(list, n)) return;
	if (len + 9 >= VID_HW_LIST) {
		memmove(list, list + 9, len - 9 + 1);
		len -= 9;
	}
	snprintf(list + len, VID_HW_LIST - len, "%s%s", len ? " " : "", n);
}

void vid_hw_add(char list[VID_HW_LIST], const char *id)
{
	char n[9];

	name_of(id, n);
	add(list, n);
}

#if defined(PLATFORM_BRICK)
#include <pthread.h>
#include <stdlib.h>
#include <unistd.h>

#include "db.h"
#include "rahash.h"

/* What mk/cedardec.c loads, in this order, and the MD5 of them one after the
 * other. The code is the same in all three, but for the paths it was built in. */
static const char *const FILES[] = { "cdc_base", "VE", "MemAdapter", "videoengine", "fbm", "sbm", "scaledown",
                                     "aftertreatment", "vdecoder", "awh264", "awh265" };
static const char *const TRIED[] = {
	"046583740c3ab5673a07a82f4a02d14c",      /* Brick Pro 1.1.1 */
	"e86930e0a7e92a29d02e5cbaa284d771",      /* Brick 1.1.1 */
	"569a9cb0fa364e0911609417dd2ccbca",      /* Brick 1.0.5, 1.0.6 and 1.1.0 */
};
#define ALL_MAX (4u << 20)                       /* 1.3 MB */

static bool have;

static void look(void)
{
	unsigned char *b;
	size_t n = 0;
	char path[64], sum[33];

	if (access("/dev/cedar_dev", R_OK | W_OK) != 0 || !(b = malloc(ALL_MAX))) return;
	for (size_t i = 0; i < sizeof FILES / sizeof *FILES; i++) {
		FILE *f;

		snprintf(path, sizeof path, "/usr/lib/lib%s.so", FILES[i]);
		if (!(f = fopen(path, "re"))) { free(b); return; }
		n += fread(b + n, 1, ALL_MAX - n, f);
		fclose(f);
	}
	ra_md5_hex(b, n, sum);
	free(b);
	for (size_t i = 0; i < sizeof TRIED / sizeof *TRIED; i++) have |= !strcmp(sum, TRIED[i]);
	if (!have) fprintf(stderr, "video: a decoder that is not known (%s): software\n", sum);
}

bool vid_hw(void)
{
	static pthread_once_t once = PTHREAD_ONCE_INIT;

	pthread_once(&once, look);
	return have;
}

/* vid.hwrun is set for as long as a play uses the engine: found at the next
 * one, the device went down with it, or was cut off its power meanwhile. */
bool vid_hw_start(const char *id)
{
	char list[VID_HW_LIST], run[9], was[9];

	if (!vid_hw()) return false;
	db_get_str(db_dev(), "vid.hwoff", list, sizeof list, "");
	db_get_str(db_dev(), "vid.hwrun", was, sizeof was, "");
	if (was[0]) {
		add(list, was);
		db_set_str(db_dev(), "vid.hwoff", list);
		db_set_str(db_dev(), "vid.hwrun", "");
	}
	if (vid_hw_listed(list, id)) return false;
	name_of(id, run);
	db_set_str(db_dev(), "vid.hwrun", run);
	return true;
}

void vid_hw_done(const char *id, bool crashed)
{
	char list[VID_HW_LIST];

	db_set_str(db_dev(), "vid.hwrun", "");
	if (!crashed) return;
	db_get_str(db_dev(), "vid.hwoff", list, sizeof list, "");
	vid_hw_add(list, id);
	db_set_str(db_dev(), "vid.hwoff", list);
	fprintf(stderr, "video: the player went down: this one in software from now on\n");
}
#endif
