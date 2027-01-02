/* SPDX-License-Identifier: MIT */
#include "notsaved.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "atomic.h"
#include "plat_tmp.h"

#ifndef NOTSAVED_FILE
#if defined(PLATFORM_ANDROID)
#define NOTSAVED_FILE PLAT_TMP "/notsaved"   /* beside Diatom's "saving" there */
#else
#define NOTSAVED_FILE "/tmp/diatom.notsaved"
#endif
#endif

static char  g_shot[1024], g_state[1024];
static bool  g_failed;
/* In memory: a card with no room for the state has none for a second picture. */
static char *g_was;
static long  g_len;
static time_t g_time;      /* of the new picture */

const char *notsaved_take(bool *state)
{
	char l[1100], *path;
	FILE *f;
	bool full = false;

	/* Away first: a line added while this reads is for the next call. */
	if (rename(NOTSAVED_FILE, NOTSAVED_FILE ".read") != 0 || !(f = fopen(NOTSAVED_FILE ".read", "re"))) return NULL;
	*state = true;
	while (fgets(l, sizeof l, f)) {
		l[strcspn(l, "\n")] = '\0';
		if (!strncmp(l + strcspn(l, " "), " full", 5)) full = true;
		path = strchr(l, '/');
		if (strncmp(l, "state ", 6)) *state = false;
		else if (g_shot[0] && path && !strcmp(path, g_state)) g_failed = true;
	}
	fclose(f);
	unlink(NOTSAVED_FILE ".read");
	return full ? "The card is full" : "Card write error";
}

static void shot_drop(void)
{
	free(g_was);
	g_was = NULL;
	g_shot[0] = '\0';
	g_failed = false;
}

void notsaved_shot_keep(const char *shot, const char *state)
{
	FILE *f;

	shot_drop();
	if (snprintf(g_state, sizeof g_state, "%s", state) >= (int)sizeof g_state) return;
	if (snprintf(g_shot, sizeof g_shot, "%s", shot) >= (int)sizeof g_shot) { g_shot[0] = '\0'; return; }
	if (!(f = fopen(shot, "rbe"))) return;
	if (fseek(f, 0, SEEK_END) == 0 && (g_len = ftell(f)) > 0 && g_len < 8 << 20 && (g_was = malloc((size_t)g_len))) {
		rewind(f);
		if (fread(g_was, 1, (size_t)g_len, f) != (size_t)g_len) { free(g_was); g_was = NULL; }
	}
	fclose(f);
}

void notsaved_shot_new(bool ok)
{
	struct stat st;

	if (!ok || stat(g_shot, &st) != 0) shot_drop();
	else g_time = st.st_mtime;
}

void notsaved_shot_done(void)
{
	struct stat st;
	FILE *f;

	/* Another time: Diatom put the old one back itself, with its state (its kept_undo). FAT counts in twos. */
	if (g_failed && stat(g_shot, &st) == 0 && st.st_mtime <= g_time + 2 && st.st_mtime >= g_time - 2) {
		unlink(g_shot);                  /* first, for the room; and with none before, none now */
		if (g_was && (f = atomic_open(g_shot, 0644))) {
			if (fwrite(g_was, 1, (size_t)g_len, f) == (size_t)g_len) atomic_commit(f, g_shot);
			else atomic_abort(f, g_shot);
		}
	}
	shot_drop();
}
