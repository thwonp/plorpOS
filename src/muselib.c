/* SPDX-License-Identifier: MIT */
/* See muselib.h. */
#define _FILE_OFFSET_BITS 64    /* a long M4B is past 2 GB, with its tags at the end */
#include "muselib.h"

#include <ctype.h>
#include <dirent.h>
#include <stdint.h>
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

/* ---- names to rename to ------------------------------------------------------
 *
 * Tidy names, on the transfer page: Eric Reinsmidt's, from TortOS (4c4da740,
 * 38933d76, and b0e946b7 for the rules they clean by). */

/* Whether `s` joins its words with dots or underscores instead of spaces:
 * no space at all, two words or more, and one of them three letters or more,
 * so "Used.To.Be" is words and "R.E.M." is initials. */
static bool scene_style(const char *s)
{
	int words = 0, long_words = 0, run = 0;

	if (strchr(s, ' ')) return false;
	for (; ; s++) {
		if (*s && *s != '.' && *s != '_') { run++; continue; }
		if (run) words++;
		if (run >= 3) long_words++;
		run = 0;
		if (!*s) break;
	}
	return words >= 2 && long_words >= 1;
}

/* Spaces for dots and underscores, then one space at a time and none at the
 * ends. True when it changed anything. */
static bool unscene(char *s)
{
	char *r, *w;

	if (!scene_style(s)) return false;
	for (r = s; *r; r++)
		if (*r == '.' || *r == '_') *r = ' ';
	for (r = w = s; *r; r++)
		if (*r != ' ' || (w > s && w[-1] != ' ')) *w++ = *r;
	while (w > s && w[-1] == ' ') w--;
	*w = '\0';
	return true;
}

/* A word that only says what format or bitrate a download was. */
static bool format_word(const char *w, size_t n)
{
	static const char *const WORDS[] = {
		"mp3", "flac", "aac", "m4a", "ogg", "opus", "wav", "web", "webrip",
		"cd", "cdrip", "vinyl", "kbps", "320kbps", "256kbps", "192kbps",
		"128kbps", "v0", "v2", "16bit", "24bit", "44khz", "48khz", NULL
	};
	int i;

	for (i = 0; WORDS[i]; i++)
		if (strlen(WORDS[i]) == n && !strncasecmp(w, WORDS[i], n)) return true;
	return false;
}

static void clean_album(char s[128], const char *artist)
{
	char out[128], clean_artist[128];
	const char *p, *word;
	size_t o = 0, al;
	bool first = true;

	if (!unscene(s)) return;
	/* Its artist in front, when that leaves a name behind. */
	snprintf(clean_artist, sizeof clean_artist, "%s", artist ? artist : "");
	unscene(clean_artist);
	al = strlen(clean_artist);
	p = s;
	if (al && !strncasecmp(p, clean_artist, al) && !strncmp(p + al, " - ", 3) && p[al + 3])
		p += al + 3;
	/* Word by word, up to a release year, without the format words. */
	while (*p) {
		size_t n;

		while (*p == ' ') p++;
		if (!*p) break;
		word = p;
		while (*p && *p != ' ') p++;
		n = (size_t)(p - word);
		if (!first && n == 4 && (!strncmp(word, "19", 2) || !strncmp(word, "20", 2)) &&
		    isdigit((unsigned char)word[2]) && isdigit((unsigned char)word[3]))
			break;
		first = false;
		if (format_word(word, n)) continue;
		if (o) out[o++] = ' ';          /* never longer than `s` was */
		memcpy(out + o, word, n);
		o += n;
	}
	/* A trailing lone dash, left where "Artist - " was the whole of it. */
	while (o > 0 && (out[o - 1] == '-' || out[o - 1] == ' ')) o--;
	out[o] = '\0';
	if (o) memcpy(s, out, o + 1);
}

/* A name rather than a number: "1.5.mp3" is not track 1 of something. */
static bool has_letter(const char *s)
{
	for (; *s; s++)
		if (isalpha((unsigned char)*s) || (unsigned char)*s >= 0x80) return true;
	return false;
}

bool ml_tidy_file(const char *name, char *out, size_t n)
{
	const char *dot = strrchr(name, '.'), *p = name, *q;
	char stem[256], num[8] = "";
	size_t len;
	bool dotted = false;    /* the number joined on by dots or underscores alone */

	if (!dot || dot == name) return false;
	/* The track number, up to three digits, and whatever joined it on. */
	while (isdigit((unsigned char)*p)) p++;
	q = p;
	while (*q == ' ' || *q == '-' || *q == '.' || *q == '_') q++;
	if (p > name && p - name <= 3 && q > p && q < dot) {
		snprintf(num, sizeof num, "%.*s ", (int)(p - name), name);
		dotted = strspn(p, "._") == (size_t)(q - p);
		p = q;
	} else {
		p = name;
	}
	len = (size_t)(dot - p);
	if (len >= sizeof stem) return false;
	memcpy(stem, p, len);
	stem[len] = '\0';
	/* A title of one word has nothing to unscene, but "03..Toes" is the same
	 * download as "01..American.Music" and loses its dots the same way. */
	if (!unscene(stem) && !(dotted && has_letter(stem))) return false;
	if (!stem[0]) return false;
	if ((size_t)snprintf(out, n, "%s%s%s", num, stem, dot) >= n) return false;
	return strcmp(out, name) != 0;
}

bool ml_tidy_folder(const char *name, bool album, const char *artist, char *out, size_t n)
{
	char s[128];

	if (strlen(name) >= sizeof s) return false;
	snprintf(s, sizeof s, "%s", name);
	/* A year ends an album's name; it can be part of an artist's. */
	if (album) clean_album(s, artist);
	else       unscene(s);
	if (!s[0] || !strcmp(s, name)) return false;
	return (size_t)snprintf(out, n, "%s", s) < n;
}

bool ml_song_key(const char *rel, char *out, size_t n)
{
	const char *p = rel, *base, *dot, *dirend;
	size_t o = 0, m;

	if (!rel || strncmp(rel, "Music/", 6)) return false;
	p += 6;
	if (!strncmp(p, ML_PLEX "/", sizeof ML_PLEX)) p += sizeof ML_PLEX;
	else if (!strncmp(p, ML_JELLYFIN "/", sizeof ML_JELLYFIN)) p += sizeof ML_JELLYFIN;
	base = strrchr(p, '/');
	base = base ? base + 1 : p;
	dirend = base;
	dot = strrchr(base, '.');
	m = dot && dot > base ? (size_t)(dot - base) : strlen(base);
	/* "01 ", "101 " (disc 1), "05 - ": the number a copy is named by */
	{
		size_t k = 0;

		while (k < m && base[k] >= '0' && base[k] <= '9') k++;
		if (k > 0 && k < m && strchr(" ._-", base[k])) {
			while (k < m && strchr(" ._-", base[k])) k++;
			if (k < m) { base += k; m -= k; }
		}
	}
	for (const char *c = p; c < dirend && o + 1 < n; c++)
		out[o++] = (char)((*c >= 'A' && *c <= 'Z') ? *c + 32 : *c);
	for (size_t i = 0; i < m && o + 1 < n; i++)
		out[o++] = (char)((base[i] >= 'A' && base[i] <= 'Z') ? base[i] + 32 : base[i]);
	out[o] = '\0';
	return o > 0;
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

int ml_list_files(const char *dir, char ***out)
{
	names files = { 0 };

	list_dir(dir, NULL, &files);
	*out = files.v;
	return files.n;
}

void ml_list_free(char **v, int n)
{
	while (n > 0) free(v[--n]);
	free(v);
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

/* ---- track numbers --------------------------------------------------------
 *
 * Disc and track out of a file's tags, by hand: the launcher does not link
 * FFmpeg, and FFmpeg would load the cover picture along with them. Only
 * headers and the few bytes wanted are read; everything else is seeked past.
 * Every length comes from the file, so each one is held to what contains it
 * and every walk moves forward or stops. */

#define TN_STEPS 4096           /* frames, blocks, atoms, pages: no more */
#define TN_UNSYNC_MAX 65536     /* an unsynchronised tag is read, not seeked */

typedef struct { int disc, track; } trackno;

/* A run of bytes: the file as it is, an unsynchronised ID3 tag, or one Ogg
 * packet, which pages cut into pieces. */
typedef struct {
	FILE *f;
	enum { TN_PLAIN, TN_UNSYNC, TN_OGG } mode;
	bool ff;                        /* unsync: the last byte was 0xFF */
	long budget;                    /* unsync: bytes still to be read */
	uint32_t serial;                /* ogg: the stream */
	unsigned char lace[255];
	int nlace, at, pages;           /* ogg: the page's segments, the next one */
	uint32_t left;                  /* ogg: left of the segment */
	bool end;                       /* ogg: no more of this packet */
} tn_src;

static bool tn_read(FILE *f, void *buf, size_t n)
{
	return fread(buf, 1, n, f) == n;
}

static uint32_t tn_be32(const unsigned char *p)
{
	return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

static uint32_t tn_le32(const unsigned char *p)
{
	return (uint32_t)p[3] << 24 | (uint32_t)p[2] << 16 | (uint32_t)p[1] << 8 | p[0];
}

/* An ID3 "syncsafe" number: seven bits a byte. */
static uint32_t tn_safe32(const unsigned char *p)
{
	return (uint32_t)(p[0] & 127) << 21 | (uint32_t)(p[1] & 127) << 14 |
	       (uint32_t)(p[2] & 127) << 7 | (p[3] & 127);
}

static bool ogg_page(tn_src *s)
{
	unsigned char h[27];
	long skip;
	int i;

	while (s->pages++ < TN_STEPS) {
		if (!tn_read(s->f, h, sizeof h) || memcmp(h, "OggS", 4) ||
		    !tn_read(s->f, s->lace, h[26]))
			return false;
		s->nlace = h[26];
		s->at = 0;
		if (tn_le32(h + 14) == s->serial) return true;
		for (i = 0, skip = 0; i < s->nlace; i++) skip += s->lace[i];
		if (fseeko(s->f, skip, SEEK_CUR)) return false;
	}
	return false;
}

/* The next `n` bytes into `buf`, or past them when it is NULL. */
static bool tn_get(tn_src *s, unsigned char *buf, uint32_t n)
{
	if (s->mode == TN_PLAIN)
		return buf ? tn_read(s->f, buf, n) : !fseeko(s->f, (off_t)n, SEEK_CUR);
	if (s->mode == TN_UNSYNC) {
		while (n) {
			int c = s->budget-- > 0 ? getc(s->f) : EOF;
			bool stuffed = s->ff && c == 0;

			if (c == EOF) return false;
			s->ff = c == 0xFF;
			if (stuffed) continue;
			if (buf) *buf++ = (unsigned char)c;
			n--;
		}
		return true;
	}
	while (n) {
		uint32_t k;

		if (!s->left) {
			if (s->end || (s->at == s->nlace && !ogg_page(s))) return false;
			if (s->at == s->nlace) continue;          /* a page of no segments */
			s->left = s->lace[s->at++];
			s->end = s->left < 255;
			continue;
		}
		k = n < s->left ? n : s->left;
		if (buf) {
			if (!tn_read(s->f, buf, k)) return false;
			buf += k;
		} else if (fseeko(s->f, (off_t)k, SEEK_CUR)) {
			return false;
		}
		s->left -= k;
		n -= k;
	}
	return true;
}

/* The number at the start of `p`: "3", "3/12", " 03", in ASCII, UTF-8 or
 * UTF-16 (whose zeros and byte order mark are passed over). 0 for none. */
static int tn_number(const unsigned char *p, size_t n)
{
	int v = 0;
	size_t i;

	/* What may come first: space, NUL, a byte order mark's bytes. */
	for (i = 0; i < n && (!p[i] || strchr(" \xEF\xBB\xBF\xFF\xFE", p[i])); i++) {}
	for (; i < n; i++) {
		if (!p[i]) continue;
		if (p[i] < '0' || p[i] > '9') break;
		if (v < 100000) v = v * 10 + (p[i] - '0');
	}
	return v;
}

/* The ID3v2 tag whose "ID3" header is `h`, the file just past it. */
static void tn_id3(FILE *f, const unsigned char h[10], trackno *t)
{
	int ver = h[3], step;
	uint32_t left = tn_safe32(h + 6);
	tn_src s = { .f = f, .mode = TN_PLAIN, .budget = TN_UNSYNC_MAX };
	unsigned char x[10];

	if (ver < 2 || ver > 4 || (ver == 2 && (h[5] & 0x40))) return;   /* 2.2 compressed */
	/* 2.4 unsynchronises frame by frame, which the digits do not notice. */
	if (ver < 4 && (h[5] & 0x80)) s.mode = TN_UNSYNC;
	if (ver > 2 && (h[5] & 0x40)) {                              /* extended header */
		uint32_t n;

		if (left < 4 || !tn_get(&s, x, 4)) return;
		n = ver == 3 ? tn_be32(x) : tn_safe32(x) - 4;    /* 2.4 counts itself */
		if (n > left - 4 || !tn_get(&s, NULL, n)) return;
		left -= 4 + n;
	}
	for (step = 0; step < TN_STEPS; step++) {
		uint32_t hl = ver == 2 ? 6 : 10, size, k, pre = 0;
		int *dst = NULL;
		unsigned char v[40];

		if (left < hl || !tn_get(&s, x, hl) || !x[0]) return;    /* padding */
		left -= hl;
		size = ver == 2 ? tn_be32(x + 2) & 0xFFFFFF
		     : ver == 3 ? tn_be32(x + 4) : tn_safe32(x + 4);
		if (size > left) return;
		if (!memcmp(x, ver == 2 ? "TRK" : "TRCK", ver == 2 ? 3 : 4)) dst = &t->track;
		if (!memcmp(x, ver == 2 ? "TPA" : "TPOS", ver == 2 ? 3 : 4)) dst = &t->disc;
		if (ver == 3 && (x[9] & 0xC0)) dst = NULL;               /* packed, sealed */
		if (ver == 4 && (x[9] & 0x0C)) dst = NULL;
		if (ver == 3 && (x[9] & 0x20)) pre = 1;                  /* group id */
		if (ver == 4) pre = ((x[9] & 0x40) ? 1 : 0) + ((x[9] & 0x01) ? 4 : 0);
		left -= size;
		if (!dst || size <= pre + 1) {
			if (!tn_get(&s, NULL, size)) return;
			continue;
		}
		k = size - pre < sizeof v ? size - pre : sizeof v;
		if (!tn_get(&s, NULL, pre) || !tn_get(&s, v, k) || !tn_get(&s, NULL, size - pre - k))
			return;
		*dst = tn_number(v + 1, k - 1);                          /* past the encoding */
	}
}

/* A Vorbis comment block: the vendor, a count, then "KEY=value" each after
 * its length. `left` is the most it can be. A cover in one is seeked past. */
static void tn_vorbis(tn_src *s, uint32_t left, trackno *t)
{
	unsigned char b[48];
	uint32_t n, count, i, k;

	if (left < 4 || !tn_get(s, b, 4)) return;
	left -= 4;
	n = tn_le32(b);
	if (n > left || !tn_get(s, NULL, n)) return;
	left -= n;
	if (left < 4 || !tn_get(s, b, 4)) return;
	left -= 4;
	count = tn_le32(b);
	for (i = 0; i < count && i < TN_STEPS && left >= 4; i++) {
		if (!tn_get(s, b, 4)) return;
		left -= 4;
		n = tn_le32(b);
		if (n > left) return;
		left -= n;
		k = n < sizeof b ? n : sizeof b;
		if (!tn_get(s, b, k) || !tn_get(s, NULL, n - k)) return;
		if (k > 12 && !strncasecmp((char *)b, "TRACKNUMBER=", 12))
			t->track = tn_number(b + 12, k - 12);
		if (k > 11 && !strncasecmp((char *)b, "DISCNUMBER=", 11))
			t->disc = tn_number(b + 11, k - 11);
	}
}

/* FLAC, the file just past "fLaC": metadata blocks, the comments being one. */
static void tn_flac(FILE *f, trackno *t)
{
	unsigned char h[4];
	int step;

	for (step = 0; step < TN_STEPS && tn_read(f, h, 4); step++) {
		uint32_t n = tn_be32(h) & 0xFFFFFF;

		if ((h[0] & 127) == 4) {
			tn_src s = { .f = f, .mode = TN_PLAIN };

			tn_vorbis(&s, n, t);
			return;
		}
		if ((h[0] & 128) || fseeko(f, (off_t)n, SEEK_CUR)) return;
	}
}

/* Ogg, the file at its first page: the stream's second packet is the
 * comments, for Vorbis, Opus and FLAC in Ogg alike. */
static void tn_ogg(FILE *f, trackno *t)
{
	unsigned char h[27], b[8];
	off_t start = ftello(f);
	tn_src s = { .f = f, .mode = TN_OGG };
	int step;

	if (!tn_read(f, h, sizeof h) || fseeko(f, start, SEEK_SET)) return;
	s.serial = tn_le32(h + 14);
	if (!tn_get(&s, b, 8)) return;
	/* The rest of the first packet. */
	for (step = 0; step < TN_STEPS && tn_get(&s, NULL, 1); step++) {}
	if (step == TN_STEPS) return;
	s.end = false;
	if (!memcmp(b, "\1vorbis", 7)) {
		if (tn_get(&s, b, 7)) tn_vorbis(&s, UINT32_MAX, t);
	} else if (!memcmp(b, "OpusHead", 8)) {
		if (tn_get(&s, b, 8) && !memcmp(b, "OpusTags", 8)) tn_vorbis(&s, UINT32_MAX, t);
	} else if (!memcmp(b, "\177FLAC", 5)) {
		if (tn_get(&s, b, 4) && (b[0] & 127) == 4) tn_vorbis(&s, tn_be32(b) & 0xFFFFFF, t);
	}
}

/* MP4: the atoms from here to `end`, down moov/udta/meta/ilst to trkn and
 * disk. The media itself (mdat) and a cover (covr) are only seeked past. */
static void tn_mp4(FILE *f, off_t end, int depth, int *steps, trackno *t)
{
	off_t at = ftello(f);

	while (depth < 8 && end - at >= 8 && (*steps)-- > 0) {
		unsigned char h[8], x[16];
		uint64_t size, hl = 8;

		if (fseeko(f, at, SEEK_SET) || !tn_read(f, h, 8)) return;
		size = tn_be32(h);
		if (size == 1) {
			if (!tn_read(f, x, 8)) return;
			size = (uint64_t)tn_be32(x) << 32 | tn_be32(x + 4);
			hl = 16;
		} else if (size == 0) {
			size = (uint64_t)(end - at);
		}
		if (size < hl || size > (uint64_t)(end - at)) return;
		if (!memcmp(h + 4, "moov", 4) || !memcmp(h + 4, "udta", 4) ||
		    !memcmp(h + 4, "ilst", 4)) {
			tn_mp4(f, at + (off_t)size, depth + 1, steps, t);
		} else if (!memcmp(h + 4, "meta", 4)) {
			/* Four bytes of version first, except in QuickTime's own. */
			if (tn_read(f, x, 8) && !fseeko(f, memcmp(x + 4, "hdlr", 4) ? -4 : -8, SEEK_CUR))
				tn_mp4(f, at + (off_t)size, depth + 1, steps, t);
		} else if (!memcmp(h + 4, "trkn", 4) || !memcmp(h + 4, "disk", 4)) {
			/* A data atom: size, "data", type, locale, 2 spare, the number. */
			if (size >= hl + 20 && tn_read(f, x, 16) && !memcmp(x + 4, "data", 4)) {
				unsigned char v[4];

				if (tn_read(f, v, 4))
					*(h[4] == 't' ? &t->track : &t->disc) = v[2] << 8 | v[3];
			}
		}
		at += (off_t)size;
	}
}

/* WAV, the file just past "RIFF....WAVE": an ID3 chunk, or INFO's ITRK. */
static void tn_wav(FILE *f, trackno *t)
{
	unsigned char h[10], v[16];
	int step;

	for (step = 0; step < TN_STEPS && tn_read(f, h, 8); step++) {
		uint32_t n = tn_le32(h + 4), k;

		if (!memcmp(h, "LIST", 4) && n >= 4) {
			if (!tn_read(f, v, 4)) return;
			if (!memcmp(v, "INFO", 4)) continue;          /* into it */
			n -= 4;
		} else if (!memcmp(h, "id3 ", 4) || !memcmp(h, "ID3 ", 4)) {
			off_t at = ftello(f);

			if (tn_read(f, h, 10) && !memcmp(h, "ID3", 3)) tn_id3(f, h, t);
			if (fseeko(f, at, SEEK_SET)) return;
		} else if (!memcmp(h, "ITRK", 4) || !memcmp(h, "IPRT", 4)) {
			k = n < sizeof v ? n : sizeof v;
			if (!tn_read(f, v, k)) return;
			t->track = tn_number(v, k);
			n -= k;
			if (fseeko(f, (off_t)n + ((n + k) & 1), SEEK_CUR)) return;
			continue;
		}
		if (fseeko(f, (off_t)n + (n & 1), SEEK_CUR)) return;
	}
}

bool ml_track_number(const char *path, int *disc, int *track)
{
	trackno t = { 0, 0 };
	unsigned char h[12];
	FILE *f = fopen(path, "rb");

	if (!f) return false;
	if (tn_read(f, h, 10) && !memcmp(h, "ID3", 3)) {
		off_t past = 10 + (off_t)tn_safe32(h + 6) + ((h[5] & 0x10) ? 10 : 0);

		tn_id3(f, h, &t);
		/* A FLAC with an ID3 tag in front has its comments after it. */
		if (!t.track && !fseeko(f, past, SEEK_SET) && tn_read(f, h, 4) &&
		    !memcmp(h, "fLaC", 4))
			tn_flac(f, &t);
	} else if (!fseeko(f, 0, SEEK_SET) && tn_read(f, h, 12)) {
		if (!memcmp(h, "fLaC", 4)) {
			if (!fseeko(f, 4, SEEK_SET)) tn_flac(f, &t);
		} else if (!memcmp(h, "OggS", 4)) {
			if (!fseeko(f, 0, SEEK_SET)) tn_ogg(f, &t);
		} else if (!memcmp(h, "RIFF", 4) && !memcmp(h + 8, "WAVE", 4)) {
			tn_wav(f, &t);
		} else if (!memcmp(h + 4, "ftyp", 4)) {
			int steps = TN_STEPS;
			off_t end;

			if (!fseeko(f, 0, SEEK_END) && (end = ftello(f)) > 0 && !fseeko(f, 0, SEEK_SET))
				tn_mp4(f, end, 0, &steps, &t);
		}
	}
	fclose(f);
	*disc = t.disc > 0 ? t.disc : 1;
	*track = t.track;
	return t.track > 0;
}

typedef struct { int disc, track, i; } order_key;

static int cmp_order(const void *a, const void *b)
{
	const order_key *x = a, *y = b;

	if (x->disc != y->disc) return x->disc - y->disc;
	if (x->track != y->track) return x->track - y->track;
	return x->i - y->i;                                  /* the scan's: by name */
}

void ml_play_order(const char *root, const ml_lib *l, int al, int *out)
{
	const ml_album *a = &l->albums[al];
	order_key *k;
	int i;

	for (i = 0; i < a->n; i++) out[i] = i;
	if (a->singles || a->n < 2 || !(k = malloc(sizeof *k * (size_t)a->n))) return;
	for (i = 0; i < a->n; i++) {
		char p[LIB_PATH * 3];

		/* One without a number and the folder's names are the order: no
		 * need to read the rest. */
		if (snprintf(p, sizeof p, "%s/%s", root, l->tracks[a->first + i].path) >= (int)sizeof p ||
		    !ml_track_number(p, &k[i].disc, &k[i].track))
			break;
		k[i].i = i;
	}
	if (i == a->n) {
		qsort(k, (size_t)a->n, sizeof *k, cmp_order);
		/* Two files with one number: discs that do not say which they are,
		 * and sorting would mix them. The names know. */
		for (i = 1; i < a->n; i++)
			if (k[i].disc == k[i - 1].disc && k[i].track == k[i - 1].track) break;
		for (int j = 0; i == a->n && j < a->n; j++) out[j] = k[j].i;
	}
	free(k);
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
