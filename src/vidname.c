/* SPDX-License-Identifier: MIT */
#include "vidname.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

static const char *const EXTS[] = {
	"mkv", "mp4", "avi", "m4v", "mov", "wmv", "flv", "webm", "ts", "m2ts", "vob", "ogv",
	"mpg", "mpeg", "rm", "rmvb", "3gp", "f4v", "divx", "mxf", "asf",
};

/* Words that end a title wherever they stand: no film is called them. */
static const char *const TAGS[] = {
	"480p", "576p", "720p", "1080p", "1080i", "1440p", "2160p", "4k", "uhd",
	"x264", "x265", "h264", "h265", "h.264", "h.265", "xvid", "divx", "hevc", "avc", "av1",
	"bluray", "blu-ray", "bdrip", "brrip", "bdremux", "dvdrip", "hdtv", "hdrip", "webrip", "web-dl", "webdl",
	"remux", "10bit", "8bit", "hdr10", "atmos", "truehd",
};
/* And words that do only after " - ", a year or an episode number, or in
 * brackets: on their own they can be a name. */
static const char *const SOFT[] = {
	"aac", "ac3", "eac3", "ddp5", "dd5", "dts", "dts-hd", "flac", "mp3", "opus", "hdr", "sdr", "hq", "ts", "cam",
	"web", "dvd", "proper", "repack", "internal", "extended", "unrated", "multi", "dual", "nf", "amzn", "dsnp",
};

static bool in_list(const char *w, size_t n, const char *const *l, size_t c)
{
	for (size_t i = 0; i < c; i++)
		if (strlen(l[i]) == n && !strncasecmp(l[i], w, n)) return true;
	return false;
}
#define IN(w, n, L) in_list(w, n, L, sizeof(L) / sizeof *(L))

static const char *ext_of(const char *name)
{
	const char *dot = strrchr(name, '.');

	return dot && dot != name && IN(dot + 1, strlen(dot + 1), EXTS) ? dot : NULL;
}

bool vn_is_video(const char *name)
{
	return name[0] != '.' && ext_of(name) != NULL;
}

bool vn_stem_used(const char *stem, bool videos)
{
	const char *b = strrchr(stem, '/');
	size_t n = b ? strlen(++b) : 0;
	char p[1200];
	struct dirent *e;
	bool used = false;
	DIR *d;

	if (!n || snprintf(p, sizeof p, "%.*s", (int)(b - stem), stem) >= (int)sizeof p) return true;
	if (!(d = opendir(p))) return errno != ENOENT;       /* not known: say it is */
	while (!used && (e = readdir(d))) {
		const char *r = e->d_name + n;

		if (strncasecmp(e->d_name, b, n)) continue;
		used = videos ? *r == '.' && ext_of(e->d_name) == r : *r == '.' || !*r;
	}
	closedir(d);
	/* The card's own idea of one name in two cases goes past ASCII. */
	for (size_t i = 0; !used && i < sizeof EXTS / sizeof *EXTS; i++)
		used = snprintf(p, sizeof p, "%s.%s", stem, EXTS[i]) >= (int)sizeof p || access(p, F_OK) == 0;
	return used;
}

static bool blank(char c) { return c == ' ' || c == '\t' || c == '-' || c == '_' || c == '.' || c == ','; }

static void trim(char *s)
{
	size_t n = strlen(s), a = 0;

	while (n && blank(s[n - 1])) {
		/* "Vol." and "Mr." keep a dot that ends a word with no gap before it */
		if (s[n - 1] == '.' && n > 1 && isalpha((unsigned char)s[n - 2])) break;
		n--;
	}
	while (a < n && blank(s[a])) a++;
	memmove(s, s + a, n - a);
	s[n - a] = '\0';
}

static int year_at(const char *s)
{
	if ((s[0] == '1' && s[1] == '9') || (s[0] == '2' && s[1] == '0'))
		if (isdigit((unsigned char)s[2]) && isdigit((unsigned char)s[3]) && !isdigit((unsigned char)s[4]))
			return atoi((char[5]){ s[0], s[1], s[2], s[3], 0 });
	return 0;
}

/* The name without its extension, with spaces for dots and underscores when it
 * has none of its own. True when it was written that way. */
static bool plain(const char *name, char *out, size_t n)
{
	const char *e = ext_of(name);
	bool dotted;

	snprintf(out, n, "%.*s", (int)(e ? (size_t)(e - name) : strlen(name)), name);
	dotted = !strchr(out, ' ') && (strchr(out, '.') || strchr(out, '_'));
	for (char *p = out; *p; p++) {
		if ((unsigned char)*p < ' ') *p = ' ';
		if (dotted && (*p == '.' || *p == '_')) *p = ' ';
	}
	return dotted;
}

/* Brackets gone, but a year in one kept in *year: "[Group] Name (1999) {id}". */
static void unbracket(char *s, int *year)
{
	char *w = s, *from = NULL;

	for (char *p = s; *p; p++) {
		char close = *p == '(' ? ')' : *p == '[' ? ']' : *p == '{' ? '}' : 0;
		char *q = close ? strchr(p, close) : NULL;
		int y;
		bool words = false;

		if (!q) { *w++ = *p; continue; }
		y = year_at(p + 1);
		if (y && q == p + 5) {
			*year = y;
			/* a title is what stands before its year: "300 (2006) Extended" */
			if (*p == '(' && w > s) from = from ? from : w;
			p = q;
			continue;
		}
		/* "(500) Days of Summer", "Birds of Prey (and the ...)": round
		 * brackets hold part of a name unless a tag is in them. */
		if (*p == '(') {
			char in[128], *t, *sv;

			snprintf(in, sizeof in, "%.*s", (int)(q - p - 1), p + 1);
			words = in[0] != '\0';
			for (t = strtok_r(in, " .,-_", &sv); t; t = strtok_r(NULL, " .,-_", &sv))
				if (IN(t, strlen(t), TAGS) || IN(t, strlen(t), SOFT)) words = false;
		}
		if (words) { *w++ = *p; continue; }
		p = q;
		*w++ = ' ';
	}
	*w = '\0';
	if (from) *from = '\0';
}

/* Cut at the first tag. `soft`: past the point where the lesser words count. */
static void untag(char *s, bool soft)
{
	bool dash = soft;

	for (char *p = s; *p;) {
		size_t n = strcspn(p, " ");

		if (n) {
			size_t k = n;
			const char *cut = memchr(p, '-', n);   /* "Bluray-1080p", "x264-GROUP" */

			if (cut && cut > p) k = (size_t)(cut - p);
			if (n == 1 && *p == '-') { dash = true; p += n; continue; }
			if ((p > s || soft) && (IN(p, n, TAGS) || IN(p, k, TAGS) ||
			                        (dash && (IN(p, n, SOFT) || IN(p, k, SOFT))))) {
				*p = '\0';
				return;
			}
			dash = soft;
		}
		p += n;
		while (*p == ' ') p++;
	}
}

static void squeeze(char *s)
{
	char *w = s;

	for (char *p = s; *p; p++) if (*p != ' ' || (w > s && w[-1] != ' ')) *w++ = *p;
	*w = '\0';
	trim(s);
}

void vn_movie(const char *name, vn_name *out)
{
	char s[256];
	bool dotted;
	int y = 0;

	memset(out, 0, sizeof *out);
	out->season = -1;
	dotted = plain(name, s, sizeof s);
	unbracket(s, &y);
	if (!y) {
		/* A bare year is one when a tag follows it, or when it ends a dotted
		 * name; "Wonder Woman 1984" is a title. Never the first word: "1917". */
		for (char *p = s; *p; p++) {
			char rest[256];
			int c = p > s && p[-1] == ' ' ? year_at(p) : 0;

			if (!c || (p[4] && p[4] != ' ')) continue;
			snprintf(rest, sizeof rest, "%s", p + 4 + (p[4] == ' '));
			untag(rest, true);
			if (!rest[0] && (p[4] || dotted)) { y = c; *p = '\0'; break; }
		}
	}
	untag(s, false);
	squeeze(s);
	out->year = y;
	if (!s[0]) { plain(name, s, sizeof s); squeeze(s); }
	snprintf(out->title, sizeof out->title, "%s", s);
}

static int num(const char **p, int max)
{
	int v = 0, n = 0;

	while (n < max && isdigit((unsigned char)**p)) { v = v * 10 + (*(*p)++ - '0'); n++; }
	return n ? v : -1;
}

static const char *skip_sep(const char *p)
{
	while (blank(*p)) p++;
	return p;
}

/* A word ("season", "ep") at p, ending before a digit or a gap. */
static const char *word(const char *p, const char *w)
{
	size_t n = strlen(w);

	if (strncasecmp(p, w, n)) return NULL;
	return isalpha((unsigned char)p[n]) ? NULL : p + n;
}

/* The episode marker: true with its season (-1 none), its number, and the
 * text on either side. */
static bool marker(const char *s, int *sea, int *ep, const char **from, const char **to)
{
	const char *p, *q, *r;
	int a, b;

	for (p = s; *p; p++) {
		if (p > s && isalnum((unsigned char)p[-1])) continue;
		if (*p == 's' || *p == 'S') {
			q = p + 1;
			if (!strncasecmp(p, "season", 6)) q = skip_sep(p + 6);
			if ((a = num(&q, 4)) >= 0) {
				q = skip_sep(q);
				r = !strncasecmp(q, "episode", 7) ? q + 7 : *q == 'e' || *q == 'E' ? q + 1 : NULL;
				if (r == q + 1 && (*r == 'p' || *r == 'P')) r++;
				if (r) {
					r = skip_sep(r);
					if ((b = num(&r, 4)) >= 0) {
						/* S01E01E02, S01E01-E02: known by its first */
						while (*r == 'e' || *r == 'E' || (*r == '-' && (r[1] == 'e' || r[1] == 'E'))) {
							const char *t = r + (*r == '-') + 1;

							if (num(&t, 4) < 0) break;
							r = t;
						}
						*sea = a; *ep = b; *from = p; *to = r;
						return true;
					}
				}
			}
		}
		if (isdigit((unsigned char)*p)) {
			q = p;
			a = num(&q, 2);
			if ((*q == 'x' || *q == 'X') && isdigit((unsigned char)q[1])) {
				q++;
				b = num(&q, 3);
				if (!isalnum((unsigned char)*q)) { *sea = a; *ep = b; *from = p; *to = q; return true; }
			}
		}
	}
	for (p = s; *p; p++) {
		if (p > s && isalnum((unsigned char)p[-1])) continue;
		if ((q = word(p, "episode")) || (q = word(p, "ep")) || (q = word(p, "e"))) {
			q = skip_sep(q);
			if ((b = num(&q, 4)) >= 0 && !isalnum((unsigned char)*q)) {
				*sea = -1; *ep = b; *from = p; *to = q;
				return true;
			}
		}
	}
	/* "02 - Name", "02. Name", "02"; "Show - 02" as anime is named. */
	q = s;
	if ((b = num(&q, 3)) >= 0 && (!*q || *q == '.' || *q == '-' || *q == '_' ||
	                             (*q == ' ' && (q[1] == '-' || q - s >= 2)))) {
		*sea = -1; *ep = b; *from = s; *to = q;
		return true;
	}
	for (p = s; (p = strstr(p, " - ")); p += 3) {
		q = p + 3;
		if ((b = num(&q, 4)) >= 0 && (!*q || *q == ' ' || *q == 'v')) {
			if (*q == 'v') { q++; (void)num(&q, 1); }
			*sea = -1; *ep = b; *from = p; *to = q;
			return true;
		}
	}
	return false;
}

void vn_episode(const char *name, vn_name *out)
{
	char s[256], t[256];
	const char *from, *to;
	int y = 0;

	memset(out, 0, sizeof *out);
	out->season = -1;
	plain(name, s, sizeof s);
	{
		/* Only the brackets a group or tags sit in: the year is the show's. */
		int cut = 0;

		for (char *p = s; *p == '[';) {
			char *q = strchr(p, ']');

			if (!q) break;
			p = q + 1;
			while (*p == ' ') p++;
			cut = (int)(p - s);
		}
		memmove(s, s + cut, strlen(s + cut) + 1);
	}
	if (!marker(s, &out->season, &out->episode, &from, &to)) {
		vn_name m;

		vn_movie(name, &m);
		snprintf(out->title, sizeof out->title, "%s", m.title);
		return;
	}
	snprintf(t, sizeof t, "%.*s", (int)(from - s), s);
	unbracket(t, &out->year);
	squeeze(t);
	snprintf(out->show, sizeof out->show, "%.*s", (int)sizeof out->show - 1, t);
	snprintf(t, sizeof t, "%s", skip_sep(to));
	unbracket(t, &y);
	untag(t, true);
	squeeze(t);
	if (t[0]) snprintf(out->title, sizeof out->title, "%s", t);
	else if (out->episode) snprintf(out->title, sizeof out->title, "Episode %d", out->episode);
	else snprintf(out->title, sizeof out->title, "Special");
}

int vn_season(const char *folder)
{
	static const char *const W[] = { "season", "series", "staffel", "saison", "temporada", "s" };
	const char *p, *q;

	if (!strncasecmp(folder, "special", 7)) return 0;
	for (p = folder; *p; p++) {
		if (p > folder && isalnum((unsigned char)p[-1])) continue;
		for (size_t i = 0; i < sizeof W / sizeof *W; i++) {
			int v;

			if (strncasecmp(p, W[i], strlen(W[i]))) continue;
			q = skip_sep(p + strlen(W[i]));
			if ((v = num(&q, 4)) >= 0 && !isalnum((unsigned char)*q)) return v;
		}
	}
	p = folder;
	{
		int v = num(&p, 2);          /* a folder called "1" */

		return v >= 0 && !*p ? v : -1;
	}
}

static const char *article(const char *s)
{
	static const char *const A[] = { "the ", "a ", "an " };

	for (int i = 0; i < 3; i++)
		if (!strncasecmp(s, A[i], strlen(A[i])) && s[strlen(A[i])]) return s + strlen(A[i]);
	return s;
}

int vn_cmp(const char *a, const char *b)
{
	const char *x = article(a), *y = article(b);

	while (*x && *y) {
		if (isdigit((unsigned char)*x) && isdigit((unsigned char)*y)) {
			size_t m, n;
			int c;

			while (*x == '0') x++;
			while (*y == '0') y++;
			m = strspn(x, "0123456789");
			n = strspn(y, "0123456789");
			if (m != n) return m < n ? -1 : 1;
			if ((c = strncmp(x, y, m))) return c;
			x += m; y += n;
			continue;
		}
		if (tolower((unsigned char)*x) != tolower((unsigned char)*y))
			return tolower((unsigned char)*x) - tolower((unsigned char)*y);
		x++; y++;
	}
	if (*x || *y) return *x ? 1 : -1;
	return strcmp(a, b);
}

static int by_name(const void *pa, const void *pb)
{
	const vid_item *a = pa, *b = pb;
	int c;

	if ((a->kind == VK_EPISODE) != (b->kind == VK_EPISODE)) return a->kind == VK_EPISODE ? 1 : -1;
	if (a->kind == VK_EPISODE) {
		if ((c = vn_cmp(a->show, b->show))) return c;
		if (a->season != b->season) return a->season < b->season ? -1 : 1;
		if (a->episode != b->episode) return a->episode < b->episode ? -1 : 1;
	}
	if ((c = vn_cmp(a->title, b->title))) return c;
	return a->year != b->year ? (a->year < b->year ? -1 : 1) : strcmp(a->id, b->id);
}

static int by_year(const void *pa, const void *pb)
{
	const vid_item *a = pa, *b = pb;

	if (a->kind == VK_EPISODE || b->kind == VK_EPISODE || a->year == b->year) return by_name(pa, pb);
	return a->year > b->year ? -1 : 1;
}

static int by_added(const void *pa, const void *pb)
{
	const vid_item *a = pa, *b = pb;

	if (a->kind == VK_EPISODE || b->kind == VK_EPISODE || a->added == b->added) return by_name(pa, pb);
	return a->added > b->added ? -1 : 1;
}

void vn_sort(vid_item *rows, int n, vid_sort by)
{
	if (n > 1) qsort(rows, (size_t)n, sizeof *rows, by == VSO_YEAR ? by_year : by == VSO_ADDED ? by_added : by_name);
}

/* ---- the header ------------------------------------------------------------ */

typedef struct {
	int fd; int64_t size; int reads;
	uint32_t scale; bool pic;       /* mp4: the track being walked: its clock, and that it is the picture */
} file;

/* Ten bits a sample, from the decoder's own record: an hvcC's depth, an avcC's
 * High 10 profile. */
static bool rec_ten(vn_codec c, const unsigned char *r, size_t n)
{
	return c == VC_HEVC ? n > 17 && (r[17] & 7) > 0 : c == VC_H264 && n > 1 && r[1] == 110;
}

static int fps_of(double f) { return f > 0 && f < 1000 ? (int)(f + 0.5) : 0; }

/* Every read is counted: a damaged file ends the walk, not the scan. */
static bool rd(file *f, int64_t at, void *buf, size_t n)
{
	return at >= 0 && at + (int64_t)n <= f->size && ++f->reads < 400 &&
	       pread(f->fd, buf, n, (off_t)at) == (ssize_t)n;
}

static uint64_t be(const unsigned char *p, int n)
{
	uint64_t v = 0;

	while (n--) v = v << 8 | *p++;
	return v;
}

static vn_codec fourcc(const unsigned char *p)
{
	static const struct { char c[5]; vn_codec k; } T[] = {
		{ "avc1", VC_H264 }, { "avc3", VC_H264 }, { "hvc1", VC_HEVC }, { "hev1", VC_HEVC },
		{ "dvh1", VC_HEVC }, { "dvhe", VC_HEVC }, { "vp09", VC_VP9 }, { "av01", VC_AV1 },
	};

	for (size_t i = 0; i < sizeof T / sizeof *T; i++) if (!memcmp(p, T[i].c, 4)) return T[i].k;
	return VC_OTHER;
}

/* MP4 boxes from `at` to `end`; the ones that matter are walked into. */
static void mp4(file *f, int64_t at, int64_t end, int depth, vn_probe_t *o)
{
	unsigned char h[16], b[40];

	while (at + 8 <= end && depth < 7 && rd(f, at, h, 8)) {
		int64_t size = (int64_t)be(h, 4), head = 8, in;

		if (size == 1) {
			if (!rd(f, at + 8, h + 8, 8)) return;
			size = (int64_t)be(h + 8, 8);
			head = 16;
		} else if (size == 0) size = end - at;
		if (size < head || size > end - at) return;
		in = at + head;
		if (!memcmp(h + 4, "moov", 4) || !memcmp(h + 4, "trak", 4) || !memcmp(h + 4, "mdia", 4) ||
		    !memcmp(h + 4, "minf", 4) || !memcmp(h + 4, "stbl", 4)) {
			if (!memcmp(h + 4, "trak", 4)) { f->scale = 0; f->pic = false; }
			mp4(f, in, at + size, depth + 1, o);
			if (!memcmp(h + 4, "moov", 4)) return;
		} else if (!memcmp(h + 4, "mvhd", 4) && rd(f, in, b, 32)) {
			uint64_t scale = b[0] == 1 ? be(b + 20, 4) : be(b + 12, 4);
			uint64_t dur = b[0] == 1 ? be(b + 24, 8) : be(b + 16, 4);

			if (scale && dur / scale < 360000) o->dur_ms = (long)(dur * 1000 / scale);
		} else if (!memcmp(h + 4, "stsd", 4) && !o->w && rd(f, in, b, 40)) {
			/* version, count, then the first entry: size, name, 6 zero, ref, 16
			 * reserved, width, height. A sound track's has no size there, so
			 * only a known picture codec, or one with a likely size, counts. */
			vn_codec c = fourcc(b + 12);
			int w, hh;
			unsigned char wh[4];

			if (rd(f, in + 8 + 32, wh, 4)) {
				w = (int)be(wh, 2);
				hh = (int)be(wh + 2, 2);
				if (c != VC_OTHER || !memcmp(b + 12, "mp4v", 4)) {
					unsigned char x[256];
					int64_t from = in + 8 + 86;
					size_t n = at + size - from > (int64_t)sizeof x ? sizeof x : at + size > from ? (size_t)(at + size - from) : 0;

					o->codec = c; o->w = w; o->h = hh;
					f->pic = true;
					/* its record is among the first boxes in the entry */
					if (n > 8 && rd(f, from, x, n))
						for (size_t i = 0; i + 4 < n; i++)
							if (!memcmp(x + i, "hvcC", 4) || !memcmp(x + i, "avcC", 4)) {
								o->ten = rec_ten(c, x + i + 4, n - i - 4);
								break;
							}
				}
			}
		} else if (!memcmp(h + 4, "mdhd", 4) && rd(f, in, b, 24)) {
			f->scale = (uint32_t)(b[0] == 1 ? be(b + 20, 4) : be(b + 12, 4));
		} else if (!memcmp(h + 4, "stts", 4) && f->pic && !o->fps && rd(f, in, b, 16)) {
			if (be(b + 12, 4)) o->fps = fps_of((double)f->scale / (double)be(b + 12, 4));
		}
		at += size;
	}
}

/* An EBML number: its length in bytes, 0 on a bad one. `keep` keeps the length
 * marker (an id) - else all ones is "unknown", -1. */
static int vint(file *f, int64_t at, bool keep, int64_t *v)
{
	unsigned char b[8];
	int n = 1;
	uint64_t x;

	if (!rd(f, at, b, 1) || !b[0]) return 0;
	while (!(b[0] & (0x80 >> (n - 1)))) n++;
	if (n > 1 && !rd(f, at, b, (size_t)n)) return 0;
	x = be(b, n);
	if (!keep) {
		uint64_t mask = ((uint64_t)1 << (7 * n)) - 1;

		x &= mask;
		if (x == mask) { *v = -1; return n; }
	}
	*v = (int64_t)x;
	return n;
}

typedef struct { double dur; uint64_t scale, frame; int type, w, h; vn_codec c; unsigned char rec[18]; size_t nrec; } mkv_t;

static void mkv(file *f, int64_t at, int64_t end, int depth, mkv_t *m, vn_probe_t *o)
{
	while (at < end && depth < 5) {
		int64_t id, size;
		int a = vint(f, at, true, &id), b = a ? vint(f, at + a, false, &size) : 0;
		unsigned char v[32] = { 0 };

		if (!b) return;
		at += a + b;
		if (size < 0 || size > end - at) size = end - at;
		if (id == 0x1F43B675) return;                       /* the first cluster: the film */
		if (id == 0x18538067 || id == 0x1549A966 || id == 0x1654AE6B || id == 0xE0) {
			mkv(f, at, at + size, depth + 1, m, o);         /* Segment, Info, Tracks, Video */
			if (id == 0x18538067) return;
		} else if (id == 0xAE) {                            /* one track */
			m->type = m->w = m->h = 0;
			m->frame = 0;
			m->nrec = 0;
			m->c = VC_UNKNOWN;
			mkv(f, at, at + size, depth + 1, m, o);
			if (m->type == 1 && !o->w) {
				o->w = m->w; o->h = m->h; o->codec = m->c;
				o->fps = m->frame ? fps_of(1e9 / (double)m->frame) : 0;
				o->ten = rec_ten(m->c, m->rec, m->nrec);
			}
		} else if (id == 0x63A2 && size > 1) {              /* the decoder's record */
			m->nrec = size < (int64_t)sizeof m->rec ? (size_t)size : sizeof m->rec;
			if (!rd(f, at, m->rec, m->nrec)) m->nrec = 0;
		} else if ((id == 0x83 || id == 0xB0 || id == 0xBA || id == 0x2AD7B1 || id == 0x23E383) && size > 0 && size <= 8 &&
		           rd(f, at, v, (size_t)size)) {
			uint64_t x = be(v, (int)size);

			if (id == 0x83) m->type = (int)x;
			else if (id == 0xB0) m->w = (int)x;
			else if (id == 0xBA) m->h = (int)x;
			else if (id == 0x23E383) m->frame = x;
			else m->scale = x;
		} else if (id == 0x4489 && (size == 4 || size == 8) && rd(f, at, v, (size_t)size)) {
			uint64_t x = be(v, (int)size);

			if (size == 4) { uint32_t y = (uint32_t)x; float t; memcpy(&t, &y, 4); m->dur = t; }
			else memcpy(&m->dur, &x, 8);
		} else if (id == 0x86 && size > 0 && size < (int64_t)sizeof v && rd(f, at, v, (size_t)size)) {
			const char *c = (const char *)v;

			m->c = !strncmp(c, "V_MPEG4/ISO/AVC", 15) ? VC_H264 : !strncmp(c, "V_MPEGH", 7) ? VC_HEVC
			     : !strcmp(c, "V_VP9") ? VC_VP9 : !strcmp(c, "V_AV1") ? VC_AV1 : VC_OTHER;
		}
		at += size;
	}
}

bool vn_probe(const char *path, vn_probe_t *out)
{
	unsigned char h[12];
	struct stat st;
	file f = { .fd = open(path, O_RDONLY | O_CLOEXEC) };

	memset(out, 0, sizeof *out);
	if (f.fd < 0) return false;
	if (fstat(f.fd, &st) == 0 && S_ISREG(st.st_mode)) f.size = st.st_size;
	if (rd(&f, 0, h, 12)) {
		if (!memcmp(h, "\x1A\x45\xDF\xA3", 4)) {
			mkv_t m = { .scale = 1000000 };

			mkv(&f, 0, f.size, 0, &m, out);
			m.dur = m.dur * (double)m.scale / 1e6;
			if (m.dur > 0 && m.dur < 3.6e8) out->dur_ms = (long)m.dur;
		} else if (!memcmp(h + 4, "ftyp", 4) || !memcmp(h + 4, "moov", 4) || !memcmp(h + 4, "mdat", 4) ||
		           !memcmp(h + 4, "wide", 4) || !memcmp(h + 4, "free", 4))
			mp4(&f, 0, f.size, 0, out);
	}
	close(f.fd);
	if (out->w < 0 || out->w > 16384 || out->h < 0 || out->h > 16384) out->w = out->h = 0;
	return out->w > 0 && out->h > 0;
}

static int lines_of(int w, int h) { return h > w * 9 / 16 ? h : w * 9 / 16; }

bool vn_tall(int w, int h) { return w > 0 && lines_of(w, h) > 720 + 16; }

bool vn_tall_file(const char *path)
{
	vn_probe_t p;

	return vn_probe(path, &p) && vn_tall(p.w, p.h);
}

bool vn_heavy(const vn_probe_t *p, long kbps, const vid_caps_t *c)
{
	int lines = lines_of(p->w, p->h), max, most;
	bool light = p->codec == VC_H264 || p->codec == VC_OTHER;

	if (p->w <= 0 || p->codec == VC_UNKNOWN) return false;
	max = light ? c->h264_h : c->hevc_h;
	if (max >= VN_NO_LIMIT) return false;
	if (c->hw_kbps && !p->ten && (p->codec == VC_H264 || p->codec == VC_HEVC) && p->w <= 1920 && p->h <= 1088 && p->fps <= 61)
		return kbps > (p->fps > 31 ? c->hw60_kbps : c->hw_kbps);
	most = light ? c->h264_kbps : c->hevc_kbps;
	if (p->ten) max = p->codec == VC_HEVC && p->fps <= 31 && c->hevc_ten_h ? c->hevc_ten_h : max * 2 / 3;
	if (p->fps > 31 && max > 720) {
		int sixty = p->codec == VC_H264 ? c->h264_60_h : p->codec == VC_HEVC ? c->hevc_60_h : 0;
		bool held = !p->ten && p->fps <= 61 && sixty > 720;

		if (!held) max = 720;
		else if (max > sixty) max = sixty;
		if (held && light && lines > 736 && c->h264_60_kbps) most = c->h264_60_kbps;
	}
	if (kbps > most) return true;
	return lines > max + 16;                /* an encoder rounds 1080 up to 1088 */
}
