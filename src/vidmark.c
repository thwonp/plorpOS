/* SPDX-License-Identifier: MIT */
/* See vidmark.h. */
#if !defined(PLATFORM_MIYOO)
#include "vidmark.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "db.h"
#include "vidparse.h"

#define KEY "vmark."

typedef struct { char *key, *row; long at[VMK_MARKS]; } mark;      /* at: since when, 0 not */

static mark *g_m;
static int g_n, g_cap;
static bool g_loaded;

static mark *add(const char *key, const char *row)
{
	mark m = { .key = strdup(key), .row = strdup(row) };

	if (g_n == g_cap) {
		int cap = g_cap ? g_cap * 2 : 32;
		mark *x = realloc(g_m, sizeof *x * (size_t)cap);

		if (x) { g_m = x; g_cap = cap; }
	}
	if (!m.key || !m.row || g_n == g_cap) { free(m.key); free(m.row); return NULL; }
	g_m[g_n] = m;
	return &g_m[g_n++];
}

static void drop(mark *m)
{
	free(m->key);
	free(m->row);
	*m = g_m[--g_n];
}

static bool loaded(const char *key, const char *value, void *ctx)
{
	long fav, watch;
	const char *row = strchr(value, '\t');
	mark *m;

	(void)ctx;
	if (row && sscanf(value, "%ld %ld", &fav, &watch) == 2 && (m = add(key, row + 1))) {
		m->at[VMK_FAV] = fav;
		m->at[VMK_WATCH] = watch;
	}
	return true;
}

static void load(void)
{
	if (g_loaded) return;
	g_loaded = true;
	db_each_prefix(db_lib(), KEY, loaded, NULL);
}

static mark *find(const char *src, const vid_item *it, char *key, size_t n)
{
	load();
	snprintf(key, n, KEY "%s.%016llx.%s", src, it->srv, it->id);
	for (int i = 0; i < g_n; i++) if (!strcmp(g_m[i].key, key)) return &g_m[i];
	return NULL;
}

/* The item's line, malloc'd. */
static char *line(const vid_item *it)
{
	char *s = NULL;
	size_t n;
	FILE *f = open_memstream(&s, &n);

	if (!f) return NULL;
	vp_row_write(f, it);
	if (fclose(f) != 0) { free(s); return NULL; }
	s[strcspn(s, "\n")] = '\0';
	return s;
}

static bool save(const mark *m)
{
	char v[2400];

	return snprintf(v, sizeof v, "%ld %ld\t%s", m->at[VMK_FAV], m->at[VMK_WATCH], m->row) < (int)sizeof v &&
	       db_set_str(db_lib(), m->key, v);
}

bool vmk_is(const char *src, const vid_item *it, vid_mark m)
{
	char key[640];
	const mark *k = find(src, it, key, sizeof key);

	return k && k->at[m];
}

bool vmk_set(const char *src, const vid_item *it, vid_mark m, bool on)
{
	char key[640], *row;
	mark *k = find(src, it, key, sizeof key);
	long was = k ? k->at[m] : 0, now = (long)time(NULL);

	if (!on == !was) return true;
	if (!on && !k->at[!m]) {
		if (!db_del(db_lib(), key)) return false;
		drop(k);
		return true;
	}
	if (!k) {
		if (!(row = line(it))) return false;
		k = add(key, row);
		free(row);
		if (!k) return false;
	}
	/* After every other, whatever this handheld's clock says. */
	for (int i = 0; i < g_n; i++) if (g_m[i].at[m] >= now) now = g_m[i].at[m] + 1;
	k->at[m] = on ? now : 0;
	if (save(k)) return true;
	k->at[m] = was;
	if (!k->at[VMK_FAV] && !k->at[VMK_WATCH]) drop(k);
	return false;
}

static vid_mark g_by;
static int newest(const void *a, const void *b)
{
	long x = (*(const mark *const *)a)->at[g_by], y = (*(const mark *const *)b)->at[g_by];

	return x > y ? -1 : x < y;
}

int vmk_rows(const char *src, unsigned long long srv, vid_list_kind k, vid_item **rows)
{
	char pre[64], s[2400];
	size_t np = (size_t)snprintf(pre, sizeof pre, KEY "%s.%016llx.", src, srv);
	const mark **m;
	int n = 0, out = 0;

	*rows = NULL;
	load();
	if (!g_n || !(m = malloc(sizeof *m * (size_t)g_n))) return 0;
	g_by = k == VL_WATCHLIST ? VMK_WATCH : VMK_FAV;
	for (int i = 0; i < g_n; i++) if (g_m[i].at[g_by] && !strncmp(g_m[i].key, pre, np)) m[n++] = &g_m[i];
	if (n) {
		qsort(m, (size_t)n, sizeof *m, newest);
		*rows = malloc(sizeof **rows * (size_t)n);
	}
	for (int i = 0; *rows && i < n; i++) {
		vid_item *it = &(*rows)[out];

		snprintf(s, sizeof s, "%s", m[i]->row);
		if (!vp_row_read(s, it) || (k == VL_FAV_MOVIES && it->kind != VK_MOVIE) || (k == VL_FAV_SHOWS && it->kind == VK_MOVIE)) continue;
		it->srv = srv;
		out++;
	}
	free(m);
	return out;
}

void vmk_seen(const char *src, const vid_item *rows, int n)
{
	char key[640];

	for (int i = 0; i < n; i++) {
		mark *k = find(src, &rows[i], key, sizeof key);
		char *row = k ? line(&rows[i]) : NULL;

		if (!row || !strcmp(row, k->row)) { free(row); continue; }
		free(k->row);
		k->row = row;
		save(k);
	}
}
#endif
