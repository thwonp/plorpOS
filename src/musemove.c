/* SPDX-License-Identifier: MIT */
/* See musemove.h. */
#include "musemove.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#include "db.h"
#include "muselib.h"
#include "playlist.h"
#include "xfer.h"

#define MM_PATH (LIB_PATH * 2)
#define MM_LINE (MM_PATH + 128)
#define MM_LISTS 256                    /* as many playlists as Muse shows */

bool mm_path(const mm_move *mv, int n, const char *path, char *out, size_t on)
{
	char rest[MM_PATH];
	bool any = false;
	int i;

	if (snprintf(out, on, "%s", path) >= (int)on) return false;
	for (i = 0; i < n; i++) {
		size_t l = strlen(mv[i].from);

		/* "Album" and "Album/CD1", not "Album 2". */
		if (strncasecmp(out, mv[i].from, l) || (out[l] && out[l] != '/')) continue;
		if (snprintf(rest, sizeof rest, "%s", out + l) >= (int)sizeof rest ||
		    snprintf(out, on, "%s%s", mv[i].to, rest) >= (int)on)
			return false;
		any = true;
	}
	return any;
}

typedef struct {
	const char *card;
	const mm_move *mv, *back;           /* the renames, and the way back from them */
	int n;
	/* Each rename as the play counts have it: a song's key, or what begins the
	 * key of every song in a folder. Both NULL for one that has none. */
	struct { char *was, *now; bool folder; } *song;
	/* The folder order_of worked out last, and its files' new numbers. */
	char dir[MM_PATH];
	int *order, norder;
} mm;

static const char *base_of(const char *p)
{
	const char *s = strrchr(p, '/');

	return s ? s + 1 : p;
}

typedef struct { char was[256]; int now; } old_name;

static int by_was(const void *a, const void *b)
{
	return strcasecmp(((const old_name *)a)->was, ((const old_name *)b)->was);
}

/* The number in name order, now, of the file that was number `i` of folder
 * `was`, which is `now` now. The scan's order both times (ml_list_files): the
 * old one is the files there now, sorted by the names they had. */
static int order_of(mm *m, const char *was, const char *now, int i)
{
	char dir[MM_PATH * 2], p[MM_PATH], old[MM_PATH];
	size_t wl = strlen(was);
	old_name *o;
	char **v;
	int n, k;

	for (k = 0; k < m->n; k++)
		if (!strncasecmp(m->mv[k].from, was, wl) && m->mv[k].from[wl] == '/') break;
	if (k == m->n) return i;                        /* no file in it was renamed */
	if (!m->order || strcmp(m->dir, now)) {
		free(m->order);
		snprintf(m->dir, sizeof m->dir, "%s", now);
		snprintf(dir, sizeof dir, "%s/%s", m->card, now);
		n = ml_list_files(dir, &v);
		o = calloc((size_t)n + 1, sizeof *o);
		m->order = malloc(sizeof *m->order * ((size_t)n + 1));
		m->norder = o && m->order ? n : 0;
		for (k = 0; k < m->norder; k++) {
			bool ok = snprintf(p, sizeof p, "%s/%s", now, v[k]) < (int)sizeof p &&
			          mm_path(m->back, m->n, p, old, sizeof old);

			snprintf(o[k].was, sizeof o[k].was, "%.255s", ok ? base_of(old) : v[k]);
			o[k].now = k;
		}
		if (m->norder) qsort(o, (size_t)m->norder, sizeof *o, by_was);
		for (k = 0; k < m->norder; k++) m->order[k] = o[k].now;
		free(o);
		ml_list_free(v, n);
	}
	return i >= 0 && i < m->norder ? m->order[i] : i;
}

/* ---- the files: a line in, what it is now out; false to leave it --------------- */

/* The Timeline and the bookmarks: "<folder>\t<when>\t<file number>\t...". */
static bool line_book(mm *m, const char *in, char *out, size_t n)
{
	const char *t1 = strchr(in, '\t'), *t2 = t1 ? strchr(t1 + 1, '\t') : NULL;
	char was[MM_PATH], now[MM_PATH], *rest;
	long i;
	int k;

	if (!t2 || snprintf(was, sizeof was, "%.*s", (int)(t1 - in), in) >= (int)sizeof was)
		return false;
	if (!mm_path(m->mv, m->n, was, now, sizeof now)) snprintf(now, sizeof now, "%s", was);
	i = strtol(t2 + 1, &rest, 10);
	if (rest == t2 + 1) return false;
	k = order_of(m, was, now, (int)i);
	if (k == i && !strcmp(was, now)) return false;
	return snprintf(out, n, "%s%.*s%d%s", now, (int)(t2 + 1 - t1), t1, k, rest) < (int)n;
}

/* The music queue: a path a line, after a head whose lines have tabs. */
static bool line_queue(mm *m, const char *in, char *out, size_t n)
{
	return !strchr(in, '\t') && mm_path(m->mv, m->n, in, out, n);
}

static char *song_of(const char *path, bool folder)
{
	char p[MM_PATH], key[MM_PATH];

	if (snprintf(p, sizeof p, "%s%s", path, folder ? "/x" : "") >= (int)sizeof p ||
	    !ml_song_key(p, key, sizeof key))
		return NULL;
	if (folder) key[strlen(key) - 1] = '\0';
	return strdup(key);
}

/* Worked out once: there can be a thousand renames and as many plays. */
static void songs_of(mm *m)
{
	char p[MM_PATH * 2], now[MM_PATH];
	struct stat st;
	int i;

	if (!(m->song = calloc((size_t)m->n + 1, sizeof *m->song))) return;
	for (i = 0; i < m->n; i++) {
		/* Asked of the card, where the later renames left it: an album's
		 * folder can end in ".MP3" too. */
		mm_path(m->mv + i + 1, m->n - i - 1, m->mv[i].to, now, sizeof now);
		snprintf(p, sizeof p, "%s/%s", m->card, now);
		m->song[i].folder = stat(p, &st) == 0 && S_ISDIR(st.st_mode);
		if (!m->song[i].folder && !ml_is_audio(base_of(m->mv[i].from))) continue;
		m->song[i].was = song_of(m->mv[i].from, m->song[i].folder);
		m->song[i].now = song_of(m->mv[i].to, m->song[i].folder);
	}
}

/* The play counts: "k:<song>\t<when>", or an early build's "<path>\t<when>". */
static bool line_plays(mm *m, const char *in, char *out, size_t n)
{
	char key[MM_PATH], p[MM_PATH];
	const char *tab = in + strcspn(in, "\t");
	bool any = false;
	int i;

	if (strncmp(in, "k:", 2)) {
		snprintf(p, sizeof p, "%.*s", (int)(tab - in), in);
		return mm_path(m->mv, m->n, p, key, sizeof key) &&
		       snprintf(out, n, "%s%s", key, tab) < (int)n;
	}
	snprintf(key, sizeof key, "%.*s", (int)(tab - in - 2), in + 2);
	for (i = 0; m->song && i < m->n; i++) {
		const char *was = m->song[i].was, *to = m->song[i].now;
		size_t l = was ? strlen(was) : 0;

		if (!was || !to || strncmp(key, was, l) || (!m->song[i].folder && key[l])) continue;
		if (snprintf(p, sizeof p, "%s%s", to, key + l) >= (int)sizeof p) return false;
		snprintf(key, sizeof key, "%s", p);
		any = true;
	}
	return any && snprintf(out, n, "k:%s%s", key, tab) < (int)n;
}

/* `name` in `userdata`, line by line, through a temporary file and only when a
 * line changes. */
static void follow_file(mm *m, const char *userdata, const char *name,
                        bool (*line)(mm *, const char *, char *, size_t))
{
	char path[MM_PATH], tmp[MM_PATH + 8], now[MM_LINE], *in = NULL;
	FILE *f, *o;
	size_t cap = 0;
	ssize_t len;
	int moved = 0;
	bool ok = true;

	snprintf(path, sizeof path, "%s/%s", userdata, name);
	snprintf(tmp, sizeof tmp, "%s.tmp", path);
	if (!(f = fopen(path, "r"))) return;
	if (!(o = fopen(tmp, "w"))) {
		fprintf(stderr, "muse: %s could not be rewritten after a rename\n", name);
		fclose(f);
		return;
	}
	while ((len = getline(&in, &cap, f)) >= 0) {
		bool nl = len > 0 && in[len - 1] == '\n', hit;

		if (nl) in[len - 1] = '\0';
		hit = line(m, in, now, sizeof now);
		moved += hit;
		if (fputs(hit ? now : in, o) < 0 || (nl && fputc('\n', o) < 0)) ok = false;
	}
	free(in);
	ok = !ferror(f) && ok;
	fclose(f);
	if (moved) ok = fflush(o) == 0 && fsync(fileno(o)) == 0 && ok;
	ok = fclose(o) == 0 && ok;
	if (moved && ok && rename(tmp, path) == 0) {
		fprintf(stderr, "muse: %s, %d lines follow a rename\n", name, moved);
		return;
	}
	unlink(tmp);
	if (moved) fprintf(stderr, "muse: %s could not be rewritten after a rename\n", name);
}

/* ---- the settings ------------------------------------------------------------ */

/* Gathered first and changed after, so the rows are not rewritten under the
 * read. */
typedef struct row { struct row *next; char *key, *nkey, *nval; } row;
typedef struct { const mm *m; const char *kind; row *list; } rows;

static bool row_moved(const char *key, const char *value, void *ctx)
{
	rows *r = ctx;
	const char *dir = key + strlen(r->kind), *tab;
	char now[MM_PATH], file[MM_PATH], p[MM_PATH], nkey[MM_LINE], nval[MM_LINE];
	bool moved = mm_path(r->m->mv, r->m->n, dir, now, sizeof now);
	row *w;

	snprintf(nkey, sizeof nkey, "%s%s", r->kind, moved ? now : dir);
	snprintf(nval, sizeof nval, "%s", value);
	/* A book's place names its file: "<seconds>\t<file>". */
	if (!strcmp(r->kind, "book.") && (tab = strchr(value, '\t')) &&
	    snprintf(p, sizeof p, "%s/%s", dir, tab + 1) < (int)sizeof p &&
	    mm_path(r->m->mv, r->m->n, p, file, sizeof file)) {
		snprintf(nval, sizeof nval, "%.*s%s", (int)(tab + 1 - value), value, base_of(file));
		moved = true;
	}
	if (!moved) return true;
	if (!(w = calloc(1, sizeof *w))) return false;
	w->key = strdup(key);
	w->nkey = strdup(nkey);
	w->nval = strdup(nval);
	w->next = r->list;
	r->list = w;
	return true;
}

static void follow_rows(const mm *m, db *d, const char *kind)
{
	rows r = { m, kind, NULL };
	row *w;

	if (!d) return;
	db_each_prefix(d, kind, row_moved, &r);
	while ((w = r.list)) {
		r.list = w->next;
		if (w->key && w->nkey && w->nval && db_set_str(d, w->nkey, w->nval) &&
		    strcmp(w->key, w->nkey))
			db_del(d, w->key);
		free(w->key);
		free(w->nkey);
		free(w->nval);
		free(w);
	}
}

/* ---- beside the file ----------------------------------------------------------- */

/* A folder's cover, in the .media beside it, and a track's own lyrics. One
 * already there under the new name stays, and so does this one. */
static void follow_beside(const char *card, const mm_move *mv)
{
	static const char *const EXT[] = { "jpg", "png" };
	char p[MM_PATH * 2], q[MM_PATH * 2];
	const char *fb = base_of(mv->from), *tb = base_of(mv->to), *fd, *td;
	struct stat st;
	int k;

	snprintf(p, sizeof p, "%s/%s", card, mv->to);
	if (stat(p, &st) != 0) return;       /* its folder was renamed after it */
	if (S_ISDIR(st.st_mode)) {
		for (k = 0; k < 2; k++) {
			snprintf(p, sizeof p, "%s/%.*s.media/%s.%s", card, (int)(fb - mv->from), mv->from, fb, EXT[k]);
			snprintf(q, sizeof q, "%s/%.*s.media/%s.%s", card, (int)(tb - mv->to), mv->to, tb, EXT[k]);
			if (access(p, F_OK) == 0 && xfer_rename(p, q) != 0)
				fprintf(stderr, "muse: the cover of %s stays under its old name\n", mv->to);
		}
	} else if (ml_is_audio(fb) && (fd = strrchr(fb, '.')) && (td = strrchr(tb, '.'))) {
		snprintf(p, sizeof p, "%s/%.*s.lrc", card, (int)(fd - mv->from), mv->from);
		snprintf(q, sizeof q, "%s/%.*s.lrc", card, (int)(td - mv->to), mv->to);
		if (access(p, F_OK) == 0) xfer_rename(p, q);
	}
}

static bool to_now(void *ctx, const char *path, char *out, size_t n)
{
	const mm *m = ctx;

	return mm_path(m->mv, m->n, path, out, n);
}

void mm_follow(const char *card, const char *userdata, const mm_move *mv, int n)
{
	static const char *const DEV[] = { "book.", "bookspeed.", "bookdone.", "booklast." };
	static const char *const LIB[] = { "mfav.", "museart.", "muse.year." };
	mm m = { .card = card, .mv = mv, .n = n };
	mm_move *back = malloc(sizeof *back * ((size_t)n + 1));
	pl_info *pl = malloc(sizeof *pl * MM_LISTS);
	char dir[MM_PATH];
	int i, k;

	if (!back || !pl) goto done;
	for (i = 0; i < n; i++) back[n - 1 - i] = (mm_move){ mv[i].to, mv[i].from };
	m.back = back;
	songs_of(&m);
	for (i = 0; i < (int)(sizeof DEV / sizeof DEV[0]); i++) follow_rows(&m, db_dev(), DEV[i]);
	for (i = 0; i < (int)(sizeof LIB / sizeof LIB[0]); i++) follow_rows(&m, db_lib(), LIB[i]);
	follow_file(&m, userdata, "muse-timeline.tsv", line_book);
	follow_file(&m, userdata, "muse-bookmarks.tsv", line_book);
	follow_file(&m, userdata, "muse-plays.tsv", line_plays);
	follow_file(&m, userdata, "muse-queue.txt", line_queue);
	snprintf(dir, sizeof dir, "%s/" PL_DIR_REL, card);
	k = pl_list(dir, pl, MM_LISTS);
	for (i = 0; i < k; i++)
		if (!pl_follow(dir, pl[i].name, card, to_now, &m))
			fprintf(stderr, "muse: playlist %s could not be rewritten after a rename\n", pl[i].name);
	for (i = 0; i < n; i++) follow_beside(card, &mv[i]);
done:
	for (i = 0; m.song && i < n; i++) { free(m.song[i].was); free(m.song[i].now); }
	free(m.song);
	free(m.order);
	free(back);
	free(pl);
}
