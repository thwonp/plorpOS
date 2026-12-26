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

static void drop(char list[VID_HW_LIST], const char *n)
{
	char *at = strstr(list, n);

	if (!at) return;
	if (at[8]) memmove(at, at + 9, strlen(at + 9) + 1);
	else at[at > list ? -1 : 0] = '\0';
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

bool vid_hw_cut(char off[VID_HW_LIST], char once[VID_HW_LIST], const char *name)
{
	if (strlen(name) != 8 || strspn(name, "0123456789abcdef") != 8) return false;
	if (strstr(once, name)) { drop(once, name); add(off, name); }
	else add(once, name);
	return true;
}

bool vid_hw_whole(char once[VID_HW_LIST], const char *id)
{
	char n[9];

	name_of(id, n);
	if (!strstr(once, n)) return false;
	drop(once, n);
	return true;
}

#if defined(PLATFORM_BRICK)
#include <pthread.h>
#include <stdlib.h>
#include <unistd.h>

#include "atomic.h"
#include "db.h"
#include "platform.h"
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
static char g_off[VID_HW_LIST];                  /* vid.hwoff */
static pthread_mutex_t g_mu = PTHREAD_MUTEX_INITIALIZER;

static void keep_off(const char *off)
{
	pthread_mutex_lock(&g_mu);
	snprintf(g_off, sizeof g_off, "%s", off);
	pthread_mutex_unlock(&g_mu);
	db_set_str(db_dev(), "vid.hwoff", off);
}

/* The mark is there for as long as a play uses the engine: found at the start,
 * the device went down with it, or was cut off its power meanwhile. A file
 * of its own and not in the settings: those reach the card up to half a minute
 * later, and this is on it before the engine has its first pictures. */
static void mark(char *out, size_t n) { snprintf(out, n, "%s/vid.hwrun", P_USERDATA); }

static void cut_off(void)
{
	char off[VID_HW_LIST], once[VID_HW_LIST], was[9] = "", path[1024];
	FILE *f;

	db_get_str(db_dev(), "vid.hwoff", off, sizeof off, "");
	snprintf(g_off, sizeof g_off, "%s", off);
	mark(path, sizeof path);
	if (!(f = fopen(path, "re"))) return;
	if (!fgets(was, sizeof was, f)) was[0] = '\0';
	fclose(f);
	unlink(path);
	db_get_str(db_dev(), "vid.hwonce", once, sizeof once, "");
	if (!vid_hw_cut(off, once, was)) return;
	keep_off(off);
	db_set_str(db_dev(), "vid.hwonce", once);
}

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
	if (have) cut_off();
	else fprintf(stderr, "video: a decoder that is not known (%s): software\n", sum);
}

bool vid_hw(void)
{
	static pthread_once_t once = PTHREAD_ONCE_INIT;

	pthread_once(&once, look);
	return have;
}

bool vid_hw_off(const char *id)
{
	bool is;

	if (!vid_hw()) return false;
	pthread_mutex_lock(&g_mu);
	is = vid_hw_listed(g_off, id);
	pthread_mutex_unlock(&g_mu);
	return is;
}

bool vid_hw_start(const char *id)
{
	char run[9], path[1024];
	FILE *f;

	if (!vid_hw() || vid_hw_off(id)) return false;
	mark(path, sizeof path);
	name_of(id, run);
	if ((f = atomic_open(path, 0644))) {
		fputs(run, f);
		atomic_commit_lazy(f, path);
	}
	return true;
}

void vid_hw_done(const char *id, bool crashed)
{
	char off[VID_HW_LIST], once[VID_HW_LIST], path[1024];

	mark(path, sizeof path);
	unlink(path);
	db_get_str(db_dev(), "vid.hwonce", once, sizeof once, "");
	if (vid_hw_whole(once, id)) db_set_str(db_dev(), "vid.hwonce", once);
	if (!crashed) return;
	snprintf(off, sizeof off, "%s", g_off);
	vid_hw_add(off, id);
	keep_off(off);
	fprintf(stderr, "video: the player went down: this one in software from now on\n");
}
#endif
