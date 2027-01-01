/* SPDX-License-Identifier: MIT */
/* See bezel.h. */
#include "bezel.h"
#include "atomic.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#include <SDL.h>
#include <SDL_image.h>

void bezel_dir(char *out, size_t cap, const char *root, const char *tag)
{
	int n = snprintf(out, cap, "%s/bezels/", root);

	for (; n >= 0 && (size_t)n + 1 < cap && *tag; tag++) out[n++] = (char)tolower((unsigned char)*tag);
	if (n >= 0 && (size_t)n < cap) out[n] = '\0';
}

/* ---- the choices -------------------------------------------------------- */

static bool ends(const char *s, const char *ext)
{
	size_t n = strlen(s), e = strlen(ext);

	return n > e && !strcasecmp(s + n - e, ext);
}

/* A control character would break the line the folder is sent to Diatom in. */
static bool plain(const char *s)
{
	for (; *s; s++) if ((unsigned char)*s < 0x20) return false;
	return true;
}

static int by_name(const void *pa, const void *pb)
{
	const bezel_png *a = pa, *b = pb;
	int c = strcasecmp(a->label, b->label);

	return c ? c : strcmp(a->file, b->file);
}

void bezel_scan(bezel_list *l, const char *builtin_dir, const char *png_dir)
{
	struct dirent *e;
	int cap = 0;
	DIR *d;

	for (int i = 0; i < l->n; i++) { free(l->png[i].file); free(l->png[i].label); }
	free(l->png);
	memset(l, 0, sizeof *l);

	if ((d = opendir(builtin_dir))) {
		while (!l->builtin && (e = readdir(d))) l->builtin = ends(e->d_name, ".bez");
		closedir(d);
	}
	if (!(d = opendir(png_dir))) return;
	while ((e = readdir(d))) {
		bezel_png p;

		/* A Mac leaves a ._Wood.png beside each Wood.png. */
		if (e->d_name[0] == '.' || !ends(e->d_name, ".png") || !plain(e->d_name)) continue;
		if (l->n == cap) {
			bezel_png *more = realloc(l->png, (size_t)(cap ? cap * 2 : 32) * sizeof *more);

			if (!more) break;
			l->png = more;
			cap = cap ? cap * 2 : 32;
		}
		p.file = strdup(e->d_name);
		p.label = strndup(e->d_name, strlen(e->d_name) - 4);
		if (!p.file || !p.label) { free(p.file); free(p.label); break; }
		l->png[l->n++] = p;
	}
	closedir(d);
	if (l->n) qsort(l->png, (size_t)l->n, sizeof *l->png, by_name);
}

int bezel_count(const bezel_list *l) { return 1 + l->builtin + l->n; }

const char *bezel_value(const bezel_list *l, int i)
{
	if (i <= 0 || i >= bezel_count(l)) return BEZEL_OFF;
	if (i == 1 && l->builtin) return BEZEL_BUILTIN;
	return l->png[i - 1 - l->builtin].file;
}

const char *bezel_label(const bezel_list *l, int i)
{
	if (i <= 0 || i >= bezel_count(l)) return "Off";
	if (i == 1 && l->builtin) return "Built-in";
	return l->png[i - 1 - l->builtin].label;
}

int bezel_find(const bezel_list *l, const char *value)
{
	for (int i = bezel_count(l) - 1; i > 0; i--)
		if (!strcmp(bezel_value(l, i), value)) return i;
	return 0;
}

bool bezel_bars(const char *tag, int w, int h)
{
	int pw, ph;

	if (!strcmp(tag, "GB") || !strcmp(tag, "GBC")) { pw = 160; ph = 144; }
	else if (!strcmp(tag, "GBA"))                  { pw = 240; ph = 160; }
	else return true;
	return w % pw || h % ph || w / pw != h / ph;
}

/* ---- a PNG into art.bez -------------------------------------------------- */

/* The largest PNG decoded, in pixels: 4 bytes each, twice over for a moment. 4K, or on the Flip's 128 MB 1920x1200. */
#if defined(PLATFORM_MIYOO)
#define PNG_MAX_PIXELS (1920 * 1200)
#else
#define PNG_MAX_PIXELS (3840 * 2160)
#endif
#define PNG_MAX_SIDE 8192
#define BEZ_MAX_SIDE 2048    /* what Diatom takes */
#define SOLID        250     /* alpha from here up is art; packs draw a faint grid over the window */

typedef struct { int x, y, w, h; } window;

/* The size in the PNG's first bytes, so a huge one is refused before it is decoded. */
static bool png_size(const char *path, uint32_t *w, uint32_t *h)
{
	unsigned char b[24];
	FILE *f = fopen(path, "rb");
	bool ok = f && fread(b, 1, sizeof b, f) == sizeof b && !memcmp(b, "\x89PNG\r\n\x1a\n", 8) && !memcmp(b + 12, "IHDR", 4);

	if (f) fclose(f);
	if (!ok) return false;
	*w = (uint32_t)b[16] << 24 | (uint32_t)b[17] << 16 | (uint32_t)b[18] << 8 | b[19];
	*h = (uint32_t)b[20] << 24 | (uint32_t)b[21] << 16 | (uint32_t)b[22] << 8 | b[23];
	return *w && *h;
}

static uint32_t at(const SDL_Surface *s, int x, int y)
{
	return ((const uint32_t *)(const void *)((const unsigned char *)s->pixels + (size_t)y * (size_t)s->pitch))[x];
}

/* The see-through part, from the middle outwards; nothing when the middle is art. */
static window find_window(const SDL_Surface *s)
{
	int cx = s->w / 2, cy = s->h / 2, l = cx, r = cx, t = cy, b = cy;

#define CLEAR(x, y) (at(s, x, y) >> 24 < SOLID)
	if (!CLEAR(cx, cy)) return (window){ 0, 0, 0, 0 };
	while (l > 0 && CLEAR(l - 1, cy)) l--;
	while (r < s->w && CLEAR(r, cy)) r++;
	while (t > 0 && CLEAR(cx, t - 1)) t--;
	while (b < s->h && CLEAR(cx, b)) b++;
#undef CLEAR
	return (window){ l, t, r - l, b - t };
}

/* The mean of the k x k pixels at (x, y), on black. */
static uint32_t shrunk(const SDL_Surface *s, int x, int y, int k)
{
	uint32_t r = 0, g = 0, b = 0, n = 0;

	if (k == 1 && at(s, x, y) >> 24 == 255) return at(s, x, y) & 0xFFFFFF;

	for (int j = y; j < y + k && j < s->h; j++)
		for (int i = x; i < x + k && i < s->w; i++, n++) {
			uint32_t p = at(s, i, j), a = p >> 24;

			r += (p >> 16 & 255) * a / 255;
			g += (p >> 8 & 255) * a / 255;
			b += (p & 255) * a / 255;
		}
	return r / n << 16 | g / n << 8 | b / n;
}

/* "BEZ2", width, height, the window's x, y, w, h, then runs of (length - 1) << 24 | 0xRRGGBB, all little-endian, as
 * every device is. */
static bool write_bez(const SDL_Surface *s, const char *path)
{
	int k = 1, w, h;
	uint32_t head[6], buf[1024], run = 0, len = 0;
	size_t n = 0;
	window v = find_window(s);
	FILE *f = atomic_open(path, 0644);

	if (!f) return false;
	while ((s->w + k - 1) / k > BEZ_MAX_SIDE || (s->h + k - 1) / k > BEZ_MAX_SIDE) k++;
	w = (s->w + k - 1) / k;
	h = (s->h + k - 1) / k;
	if (v.w && v.h) {
		int x = (v.x + k / 2) / k, y = (v.y + k / 2) / k;

		v.w = (v.x + v.w + k / 2) / k - x;
		v.h = (v.y + v.h + k / 2) / k - y;
		v.x = x;
		v.y = y;
		if (x + v.w > w) v.w = w - x;
		if (y + v.h > h) v.h = h - y;
	}
	head[0] = (uint32_t)w;   head[1] = (uint32_t)h;
	head[2] = (uint32_t)v.x; head[3] = (uint32_t)v.y; head[4] = (uint32_t)v.w; head[5] = (uint32_t)v.h;
	fwrite("BEZ2", 1, 4, f);
	fwrite(head, 4, 6, f);
	for (int y = 0; y < h; y++)
		for (int x = 0; x < w; x++) {
			uint32_t c = shrunk(s, x * k, y * k, k);

			if (len && (c != run || len == 256)) {
				buf[n++] = run | (len - 1) << 24;
				if (n == sizeof buf / sizeof *buf) { fwrite(buf, 4, n, f); n = 0; }
				len = 0;
			}
			run = c;
			len++;
		}
	buf[n++] = run | (len - 1) << 24;
	fwrite(buf, 4, n, f);
	if (ferror(f)) { atomic_abort(f, path); return false; }
	return atomic_commit_lazy(f, path);
}

static bool make_dirs(const char *dir)
{
	char p[1024];

	if ((size_t)snprintf(p, sizeof p, "%s", dir) >= sizeof p) return false;
	for (char *c = p + 1; *c; c++)
		if (*c == '/') { *c = '\0'; mkdir(p, 0755); *c = '/'; }
	return mkdir(p, 0755) == 0 || errno == EEXIST;
}

bool bezel_convert(const char *png, const char *dir)
{
	char art[1024], from[1024], want[96], have[96] = "";
	uint32_t w = 0, h = 0, t0 = SDL_GetTicks();
	struct stat st, sa;
	SDL_Surface *raw, *s;
	bool ok;
	FILE *f;

	if (stat(png, &st) != 0) { fprintf(stderr, "bezel: %s is gone\n", png); return false; }
	if ((size_t)snprintf(art, sizeof art, "%s/art.bez", dir) >= sizeof art ||
	    (size_t)snprintf(from, sizeof from, "%s/from", dir) >= sizeof from) return false;

	/* `from` is the PNG's size and time and the art's size: the last so that one cut short by a power loss is made again. */
	if (stat(art, &sa) == 0 && (f = fopen(from, "r"))) {
		if (!fgets(have, sizeof have, f)) have[0] = '\0';
		fclose(f);
		snprintf(want, sizeof want, "%lld %lld %lld", (long long)st.st_size, (long long)st.st_mtime, (long long)sa.st_size);
		if (!strcmp(have, want) && (f = fopen(art, "rb"))) {
			char magic[4] = "";
			bool whole = fread(magic, 1, 4, f) == 4 && !memcmp(magic, "BEZ2", 4);

			fclose(f);
			if (whole) return true;
		}
	}

	if (!png_size(png, &w, &h)) { fprintf(stderr, "bezel: %s is not a PNG\n", png); return false; }
	if (w > PNG_MAX_SIDE || h > PNG_MAX_SIDE || (uint64_t)w * h > PNG_MAX_PIXELS) {
		fprintf(stderr, "bezel: %s is too large, %ux%u\n", png, (unsigned)w, (unsigned)h);
		return false;
	}
	raw = IMG_Load(png);
	s = raw ? SDL_ConvertSurfaceFormat(raw, SDL_PIXELFORMAT_ARGB8888, 0) : NULL;
	SDL_FreeSurface(raw);
	if (!s) { fprintf(stderr, "bezel: %s does not open: %s\n", png, SDL_GetError()); return false; }
	ok = make_dirs(dir) && write_bez(s, art) && stat(art, &sa) == 0;
	SDL_FreeSurface(s);
	if (!ok) { fprintf(stderr, "bezel: %s not written\n", art); return false; }
	if ((f = atomic_open(from, 0644))) {
		fprintf(f, "%lld %lld %lld", (long long)st.st_size, (long long)st.st_mtime, (long long)sa.st_size);
		atomic_commit_lazy(f, from);
	}
	fprintf(stderr, "bezel: %s converted, %ux%u, %u ms\n", png, (unsigned)w, (unsigned)h, (unsigned)(SDL_GetTicks() - t0));
	return true;
}

void bezel_switch(const char *dir, void (*send)(const char *dir))
{
	send("");
	if (*dir) send(dir);
}
