/* SPDX-License-Identifier: MIT */
/* See muselib.h. */
#include "muselib.h"

#include <ctype.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

/* What FFmpeg on the device was measured playing (BACKLOG, the Muse spike),
 * plus the containers those codecs arrive in. */
static const char *AUDIO[] = {
	"mp3", "m4a", "m4b", "aac", "flac", "ogg", "oga", "opus", "wav", NULL
};

bool ml_is_audio(const char *name)
{
	const char *dot = strrchr(name, '.');
	int i;

	if (!dot || name[0] == '.') return false;
	for (i = 0; AUDIO[i]; i++)
		if (!strcasecmp(dot + 1, AUDIO[i])) return true;
	return false;
}

void ml_track_name(const char *file, char *out, int n)
{
	const char *p = file, *dot = strrchr(file, '.');
	int len;

	/* "03 ", "03 - ", "03. ", "3-" - a number and its punctuation, but only
	 * when a name follows: a track CALLED "1979" keeps its name. */
	while (isdigit((unsigned char)*p)) p++;
	if (p > file && p - file <= 3) {
		const char *q = p;

		while (*q == ' ' || *q == '-' || *q == '.' || *q == '_') q++;
		if (q > p && *q && (!dot || q < dot)) p = q; else p = file;
	} else {
		p = file;
	}
	len = dot && dot > p ? (int)(dot - p) : (int)strlen(p);
	if (len >= n) len = n - 1;
	memcpy(out, p, (size_t)len);
	out[len] = '\0';
}

/* How much of a path is its folder: "A/B/c.mp3" is 3, "c.mp3" is 0. */
static size_t dir_len(const char *path)
{
	const char *s = strrchr(path, '/');

	return s ? (size_t)(s - path) : 0;
}

int ml_album_of(const ml_lib *l, const char *track)
{
	size_t n;
	int i;

	if (!track || !track[0]) return -1;
	n = dir_len(track);
	for (i = 0; i < l->nalbums; i++) {
		const char *p;

		if (l->albums[i].n <= 0) continue;
		p = l->tracks[l->albums[i].first].path;
		/* The same folder: the same n bytes, then the folder ends there -
		 * "Pixies/Doolittle" is a prefix of "Pixies/Doolittle (Deluxe)", and
		 * they are two albums. The compare first: it fails within a few
		 * bytes for nearly every album, where finding each one's last '/'
		 * read the whole path - 80% of the launcher's time beside a game,
		 * a 3527-album library at 10 Hz (plorpos-rgds.25). */
		if (n ? !strncmp(p, track, n) && p[n] == '/' && !strchr(p + n + 1, '/')
		      : !strchr(p, '/')) return i;
	}
	return -1;
}

void ml_cover_base(const char *root, const ml_lib *l, int al, char *out, size_t n)
{
	const char *p;
	size_t d, cut;

	out[0] = '\0';
	if (al < 0 || al >= l->nalbums || l->albums[al].n <= 0) return;
	p = l->tracks[l->albums[al].first].path;
	d = dir_len(p);                         /* "Radiohead/The Bends" */
	for (cut = d; cut > 0 && p[cut - 1] != '/'; cut--) { }
	/* p[0..cut) is the parent with its slash, p[cut..d) the album's name. */
	snprintf(out, n, "%s/%.*s.media/%.*s", root, (int)cut, p,
	         (int)(d - cut), p + cut);
}

void ml_prune_up(const char *dir, const char *stop)
{
	char d[1024], p[1100], *s;
	size_t sn = strlen(stop);

	if (snprintf(d, sizeof d, "%s", dir) >= (int)sizeof d) return;
	while (!strncmp(d, stop, sn) && d[sn] == '/' && (s = strrchr(d, '/'))) {
		*s = '\0';                                  /* d the parent, s + 1 the name */
		snprintf(p, sizeof p, "%s/.media/%s.jpg", d, s + 1); unlink(p);
		snprintf(p, sizeof p, "%s/.media/%s.png", d, s + 1); unlink(p);
		snprintf(p, sizeof p, "%s/.media", d); rmdir(p);
		if (!strcmp(d, stop) || rmdir(d) != 0) break;
	}
}

/* ---- a small growable list of names, sorted ------------------------------- */

typedef struct { char **v; int n, cap; } names;

static void names_add(names *l, const char *s)
{
	if (l->n == l->cap) {
		int cap = l->cap ? l->cap * 2 : 32;
		char **v = realloc(l->v, sizeof *v * (size_t)cap);

		if (!v) return;
		l->v = v;
		l->cap = cap;
	}
	l->v[l->n] = strdup(s);
	if (l->v[l->n]) l->n++;
}

static int cmp_name(const void *a, const void *b)
{
	return strcasecmp(*(char *const *)a, *(char *const *)b);
}

static void names_free(names *l)
{
	int i;

	for (i = 0; i < l->n; i++) free(l->v[i]);
	free(l->v);
	memset(l, 0, sizeof *l);
}

/* The subfolders and the audio files in `dir`, each sorted. Dot entries are
 * skipped: macOS leaves AppleDouble files beside every copied track, and they
 * carry the track's own extension. */
static void list_dir(const char *dir, names *dirs, names *files)
{
	DIR *d = opendir(dir);
	struct dirent *e;

	if (!d) return;
	while ((e = readdir(d))) {
		char full[LIB_PATH * 2];
		struct stat st;

		if (e->d_name[0] == '.') continue;
		if (snprintf(full, sizeof full, "%s/%s", dir, e->d_name) >= (int)sizeof full)
			continue;
		bool isdir;
		if (e->d_type == DT_DIR) isdir = true;
		else if (e->d_type != DT_UNKNOWN && e->d_type != DT_LNK) isdir = false;
		else { if (stat(full, &st) != 0) continue; isdir = S_ISDIR(st.st_mode); }
		if (isdir) { if (dirs) names_add(dirs, e->d_name); }
		else if (files && ml_is_audio(e->d_name)) names_add(files, e->d_name);
	}
	closedir(d);
	if (dirs)  qsort(dirs->v, (size_t)dirs->n, sizeof *dirs->v, cmp_name);
	if (files) qsort(files->v, (size_t)files->n, sizeof *files->v, cmp_name);
}

/* ---- the library ---------------------------------------------------------- */

static bool grow(void **v, int n, int *cap, size_t sz)
{
	void *p;
	int c;

	if (n < *cap) return true;
	c = *cap ? *cap * 2 : 64;
	p = realloc(*v, sz * (size_t)c);
	if (!p) return false;
	*v = p;
	*cap = c;
	return true;
}

/* One album: `rel` is its folder relative to the root. */
static void add_album(ml_lib *l, int *acap, int *tcap, bool book,
                      const char *rel, const char *name, const names *files)
{
	ml_album *al;
	int i;

	if (files->n == 0) return;
	if (!grow((void **)&l->albums, l->nalbums, acap, sizeof *l->albums)) return;
	al = &l->albums[l->nalbums++];
	snprintf(al->name, sizeof al->name, "%s", name);
	al->book = book;
	al->singles = false;
	al->first = l->ntracks;
	al->n = 0;
	for (i = 0; i < files->n; i++) {
		ml_track *t;

		if (!grow((void **)&l->tracks, l->ntracks, tcap, sizeof *l->tracks)) break;
		t = &l->tracks[l->ntracks];
		if (snprintf(t->path, sizeof t->path, "%s/%s", rel, files->v[i])
		    >= (int)sizeof t->path)
			continue;
		ml_track_name(files->v[i], t->name, sizeof t->name);
		l->ntracks++;
		al->n++;
	}
}

/* How far each array has grown, across the folders one library is read from. */
typedef struct { int a, t, r; } caps;

/* `root` into `out`, after whatever is there already. Paths are `prefix/` and
 * then relative to `root`, or relative to it when `prefix` is empty. */
static bool scan_into(ml_lib *out, caps *c, const char *root, const char *prefix,
                      bool book)
{
	names top = { 0 };
	int i;
	struct stat st;

	if (stat(root, &st) != 0 || !S_ISDIR(st.st_mode)) return false;

	list_dir(root, &top, NULL);
	for (i = 0; i < top.n; i++) {
		char dir[LIB_PATH * 2];
		names sub = { 0 }, files = { 0 };
		ml_artist *ar;
		int j, before = out->nalbums;

		char top_rel[LIB_PATH];

		snprintf(dir, sizeof dir, "%s/%s", root, top.v[i]);
		if (prefix[0]) snprintf(top_rel, sizeof top_rel, "%s/%s", prefix, top.v[i]);
		else           snprintf(top_rel, sizeof top_rel, "%s", top.v[i]);
		/* Music/Plex|Jellyfin/<artist>/<album>/: what Muse downloaded from
		 * a server (plorpos-1lw, plorpos-vgr.13), a level deeper so it never
		 * mixes into a folder of the card's own. Its artists are artists like
		 * any other's. */
		if (!book && (!strcmp(top.v[i], ML_PLEX) || !strcmp(top.v[i], ML_JELLYFIN)) &&
		    strcmp(prefix, "") &&
		    !strchr(prefix, '/')) {
			scan_into(out, c, dir, top_rel, book);
			continue;
		}
		list_dir(dir, &sub, &files);

		/* Music/<name>/<tracks>: its own artist, one album of the same name. */
		add_album(out, &c->a, &c->t, book, top_rel, top.v[i], &files);
		if (!book && out->nalbums > before && !strcmp(top.v[i], ML_SINGLES))
			out->albums[before].singles = true;
		for (j = 0; j < sub.n; j++) {
			char adir[LIB_PATH * 2], rel[LIB_PATH];
			names tracks = { 0 };

			snprintf(adir, sizeof adir, "%s/%s", dir, sub.v[j]);
			snprintf(rel, sizeof rel, "%s/%s", top_rel, sub.v[j]);
			list_dir(adir, NULL, &tracks);
			add_album(out, &c->a, &c->t, book, rel, sub.v[j], &tracks);
			names_free(&tracks);
		}
		names_free(&sub);
		names_free(&files);

		if (out->nalbums == before) continue;          /* nothing to play */
		if (!grow((void **)&out->artists, out->nartists, &c->r, sizeof *out->artists))
			break;
		ar = &out->artists[out->nartists++];
		snprintf(ar->name, sizeof ar->name, "%s", top.v[i]);
		ar->first = before;
		ar->n = out->nalbums - before;
		ar->book = book;
	}
	names_free(&top);
	return true;
}

bool ml_scan(const char *root, ml_lib *out)
{
	caps c = { 0 };

	memset(out, 0, sizeof *out);
	return scan_into(out, &c, root, "", false);
}

/* Artists by name - music, then books - with one artist for a name found in
 * more than one place: Music/<artist>, Music/Plex/<artist> and
 * Music/Jellyfin/<artist>, whose scan put the servers' ones at "P" and "J"
 * (plorpos-1lw.14). Albums move with their artist; a merged artist's albums
 * go by name. A card without a server's folder comes out as it went in: its
 * folders were already in this order. */
static const ml_lib *g_sort_lib;

static int cmp_artist(const void *a, const void *b)
{
	const ml_artist *x = &g_sort_lib->artists[*(const int *)a];
	const ml_artist *y = &g_sort_lib->artists[*(const int *)b];
	int c = (int)x->book - (int)y->book;

	if (!c) c = strcasecmp(x->name, y->name);
	return c ? c : *(const int *)a - *(const int *)b;
}

static int cmp_album(const void *a, const void *b)
{
	int c = strcasecmp(g_sort_lib->albums[*(const int *)a].name,
	                   g_sort_lib->albums[*(const int *)b].name);

	return c ? c : *(const int *)a - *(const int *)b;
}

static void artists_sort(ml_lib *l)
{
	int *ord = malloc(sizeof *ord * (size_t)(l->nartists + 1));
	int *alo = malloc(sizeof *alo * (size_t)(l->nalbums + 1));
	ml_artist *ar = malloc(sizeof *ar * (size_t)(l->nartists + 1));
	ml_album *al = malloc(sizeof *al * (size_t)(l->nalbums + 1));
	int i, j, k, nar = 0, nal = 0;

	if (!ord || !alo || !ar || !al) goto done;
	for (i = 0; i < l->nartists; i++) ord[i] = i;
	g_sort_lib = l;
	qsort(ord, (size_t)l->nartists, sizeof *ord, cmp_artist);
	for (i = 0; i < l->nartists; i = j) {
		const ml_artist *a = &l->artists[ord[i]];
		int first = nal;

		for (j = i; j < l->nartists && l->artists[ord[j]].book == a->book &&
		            !strcasecmp(l->artists[ord[j]].name, a->name); j++)
			for (k = 0; k < l->artists[ord[j]].n; k++)
				alo[nal++] = l->artists[ord[j]].first + k;
		if (j - i > 1) qsort(alo + first, (size_t)(nal - first), sizeof *alo, cmp_album);
		ar[nar] = *a;               /* the spelling scanned first */
		ar[nar].first = first;
		ar[nar++].n = nal - first;
	}
	for (i = 0; i < nal; i++) al[i] = l->albums[alo[i]];
	memcpy(l->albums, al, sizeof *al * (size_t)nal);
	memcpy(l->artists, ar, sizeof *ar * (size_t)nar);
	l->nartists = nar;
done:
	free(ord); free(alo); free(ar); free(al);
}

bool ml_scan_card(const char *card, ml_lib *out)
{
	char dir[LIB_PATH * 2];
	caps c = { 0 };
	bool music, books;

	memset(out, 0, sizeof *out);
	snprintf(dir, sizeof dir, "%s/Music", card);
	music = scan_into(out, &c, dir, "Music", false);
	snprintf(dir, sizeof dir, "%s/Audiobooks", card);
	books = scan_into(out, &c, dir, "Audiobooks", true);
	artists_sort(out);
	return music || books;
}

int ml_count(const ml_lib *l, bool books)
{
	int i, n = 0;

	for (i = 0; i < l->nalbums; i++)
		if (l->albums[i].book == books) n++;
	return n;
}

bool ml_folder_image(const char *root, const ml_lib *l, int al, char *out, size_t n)
{
	static const char *const NAMED[] = { "cover", "folder", NULL };
	char dir[LIB_PATH * 2], only[256] = "";
	const char *p;
	DIR *d;
	struct dirent *e;
	int pictures = 0, k;
	bool found = false;

	if (al < 0 || al >= l->nalbums || l->albums[al].n <= 0) return false;
	p = l->tracks[l->albums[al].first].path;
	snprintf(dir, sizeof dir, "%s/%.*s", root, (int)dir_len(p), p);
	if (!(d = opendir(dir))) return false;
	while ((e = readdir(d)) && !found) {
		const char *dot = strrchr(e->d_name, '.');

		if (e->d_name[0] == '.' || !dot) continue;
		if (strcasecmp(dot, ".jpg") && strcasecmp(dot, ".jpeg") &&
		    strcasecmp(dot, ".png"))
			continue;
		for (k = 0; NAMED[k]; k++)
			if ((size_t)(dot - e->d_name) == strlen(NAMED[k]) &&
			    !strncasecmp(e->d_name, NAMED[k], strlen(NAMED[k])))
				found = true;
		if (found || pictures++ == 0)
			snprintf(only, sizeof only, "%s", e->d_name);
	}
	closedir(d);
	if (!found && pictures != 1) return false;
	return snprintf(out, n, "%s/%s", dir, only) < (int)n;
}

void ml_free(ml_lib *lib)
{
	free(lib->artists);
	free(lib->albums);
	free(lib->tracks);
	memset(lib, 0, sizeof *lib);
}

/* ---- the shelf's orders ----------------------------------------------------- */

static const struct { const char *name, *label, *book; } ORDERS[ML_ORDERS] = {
	[ML_BY_ARTIST] = { "artist", "Artist", "Author" },
	[ML_BY_ALBUM]  = { "album",  "Album",  "Title"  },
	[ML_BY_YEAR]   = { "year",   "Year",   "Year"   },
};

const char *ml_order_name(ml_order o)
{
	return ORDERS[(unsigned)o < ML_ORDERS ? o : ML_BY_ARTIST].name;
}

const char *ml_order_label(ml_order o, bool books)
{
	o = (unsigned)o < ML_ORDERS ? o : ML_BY_ARTIST;
	return books ? ORDERS[o].book : ORDERS[o].label;
}

ml_order ml_order_index(const char *name)
{
	int i;

	for (i = 0; name && i < ML_ORDERS; i++)
		if (!strcmp(ORDERS[i].name, name)) return (ml_order)i;
	return ML_BY_ARTIST;
}

/* An album as the album order compares it: its title, pointed at rather than
 * copied, and its number in the scan. The number is the tie-break, and it is
 * the artist one - the scan reads artists in order, so of two albums with the
 * same title the one whose artist comes first has the lower number. It is also
 * what keeps the order a function of the folder rather than of qsort. */
typedef struct { const char *album, *artist; int al, year; } shelf_key;

bool ml_ignore_articles;

const char *ml_sort_name(const char *s)
{
	static const char *const ART[] = { "the ", "a ", "an " };
	size_t i;

	if (!ml_ignore_articles) return s;
	for (i = 0; i < sizeof ART / sizeof ART[0]; i++) {
		size_t n = strlen(ART[i]);

		/* Something must follow: a band called "The" stays where it is. */
		if (!strncasecmp(s, ART[i], n) && s[n] && s[n] != ' ') return s + n;
	}
	return s;
}

int ml_namecmp(const char *a, const char *b)
{
	return strcasecmp(ml_sort_name(a), ml_sort_name(b));
}

/* Artist order with articles ignored: by the artist's sort name, then the
 * scan's order, which keeps an artist's albums as they were. */
static int by_artist(const void *a, const void *b)
{
	const shelf_key *x = a, *y = b;
	int c = ml_namecmp(x->artist, y->artist);

	return c ? c : x->al - y->al;
}

static int by_album(const void *a, const void *b)
{
	const shelf_key *x = a, *y = b;
	int c = ml_namecmp(x->album, y->album);

	return c ? c : x->al - y->al;
}

/* Newest first; none after every year; the scan's order within a year. */
static int by_year(const void *a, const void *b)
{
	const shelf_key *x = a, *y = b;
	int xy = x->year > 0 ? x->year : 0, yy = y->year > 0 ? y->year : 0;

	return xy != yy ? yy - xy : x->al - y->al;
}

int ml_shelf_order(const ml_lib *l, ml_order by, bool books, const int *years, int *out)
{
	shelf_key *k;
	int i, n = 0;

	const char **artist_of = NULL;

	for (i = 0; i < l->nalbums; i++)                  /* the scan's, by artist */
		if (l->albums[i].book == books) out[n++] = i;
	if ((by == ML_BY_ARTIST && !ml_ignore_articles) || n < 2) return n;
	k = malloc(sizeof *k * (size_t)n);
	if (!k) return n;
	if (by == ML_BY_ARTIST && (artist_of = calloc((size_t)l->nalbums + 1, sizeof *artist_of)))
		for (i = 0; i < l->nartists; i++)
			for (int j = l->artists[i].first; j >= 0 && j < l->artists[i].first + l->artists[i].n &&
			                                  j < l->nalbums; j++)
				artist_of[j] = l->artists[i].name;
	for (i = 0; i < n; i++) {
		k[i].album  = l->albums[out[i]].name;
		k[i].artist = artist_of && artist_of[out[i]] ? artist_of[out[i]] : "";
		k[i].al     = out[i];
		k[i].year   = years ? years[out[i]] : 0;
	}
	free(artist_of);
	qsort(k, (size_t)n, sizeof *k, by == ML_BY_YEAR ? by_year : by == ML_BY_ARTIST ? by_artist : by_album);
	for (i = 0; i < n; i++) out[i] = k[i].al;
	free(k);
	return n;
}
