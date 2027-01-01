/* SPDX-License-Identifier: MIT */
/* make check-bezel: src/bezel.c on PNGs made here, and every .bez that ships (argv[1], res/bezels) whole. Links with
 * --wrap=IMG_Load, so that what decodes a PNG is counted. */
#include "bezel.h"

#include <dirent.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <SDL.h>
#include <SDL_image.h>

static int fails, decoded;
static char top[256];          /* a fresh folder */

SDL_Surface *__real_IMG_Load(const char *path);
SDL_Surface *__wrap_IMG_Load(const char *path);
SDL_Surface *__wrap_IMG_Load(const char *path) { decoded++; return __real_IMG_Load(path); }

static void ck(bool ok, const char *what)
{
	printf("  %s %s\n", ok ? "ok  " : "FAIL", what);
	if (!ok) fails++;
}

static const char *in(const char *name)
{
	static char p[4][600];
	static int i;

	i = (i + 1) % 4;
	snprintf(p[i], sizeof p[i], "%s/%s", top, name);
	return p[i];
}

typedef struct { uint32_t w, h, x, y, ww, wh; uint32_t *px; } bez;

/* False unless the runs fill the picture exactly and the window is inside it. */
static bool read_bez(const char *path, bez *b)
{
	FILE *f = fopen(path, "rb");
	char magic[4];
	uint32_t run;
	size_t n = 0, all;
	bool ok = f && fread(magic, 4, 1, f) == 1 && !memcmp(magic, "BEZ2", 4) && fread(b, 4, 6, f) == 6 &&
	          b->w && b->h && b->w <= 2048 && b->h <= 2048 && b->x + b->ww <= b->w && b->y + b->wh <= b->h;

	b->px = NULL;
	if (ok && (b->px = malloc(all = (size_t)b->w * b->h * 4))) {
		all /= 4;
		while (ok && fread(&run, 4, 1, f) == 1)
			for (uint32_t k = (run >> 24) + 1; k && (ok = n < all); k--) b->px[n++] = run & 0xFFFFFF;
		ok = ok && n == all;
	}
	if (f) fclose(f);
	if (!ok) { free(b->px); b->px = NULL; }
	return ok;
}

/* A w x h PNG: `art` all over, and `hole` in the rect. */
static void png(const char *path, int w, int h, uint32_t art, SDL_Rect r, uint32_t hole)
{
	SDL_Surface *s = SDL_CreateRGBSurfaceWithFormat(0, w, h, 32, SDL_PIXELFORMAT_ARGB8888);

	SDL_FillRect(s, NULL, art);
	if (r.w) SDL_FillRect(s, &r, hole);
	if (IMG_SavePNG(s, path) != 0) { printf("  FAIL cannot write %s\n", path); fails++; }
	SDL_FreeSurface(s);
}

static void text(const char *path, const char *t, size_t n)
{
	FILE *f = fopen(path, "wb");

	fwrite(t, 1, n, f);
	fclose(f);
}

static bool window_is(const bez *b, uint32_t x, uint32_t y, uint32_t w, uint32_t h)
{
	return b->x == x && b->y == y && b->ww == w && b->wh == h;
}

static char sent[200];

static void send(const char *dir) { strcat(sent, "["); strcat(sent, dir); strcat(sent, "]"); }

static void conversion(void)
{
	bez b;
	bool ok;
	struct stat st;
	int n;
	char buf[400];
	FILE *f;

	printf("a PNG into art.bez:\n");
	png(in("a.png"), 1024, 768, 0xFF102030, (SDL_Rect){ 112, 24, 800, 720 }, 0x00FFFFFF);
	ok = bezel_convert(in("a.png"), in("cache/GB/a.png")) && read_bez(in("cache/GB/a.png/art.bez"), &b);
	ck(ok && b.w == 1024 && b.h == 768 && window_is(&b, 112, 24, 800, 720), "its size, and the window to the pixel");
	ck(ok && b.px[0] == 0x102030 && b.px[24 * 1024 + 111] == 0x102030 && b.px[24 * 1024 + 112] == 0,
	   "the art's color, and black where it is see-through");
	if (ok) free(b.px);

	png(in("grid.png"), 400, 300, 0xFF808080, (SDL_Rect){ 50, 40, 300, 200 }, 0x40FFFFFF);
	ok = bezel_convert(in("grid.png"), in("cache/GB/grid.png")) && read_bez(in("cache/GB/grid.png/art.bez"), &b);
	ck(ok && window_is(&b, 50, 40, 300, 200), "a faint overlay in the window is still the window");
	ck(ok && b.px[150 * 400 + 200] == 0x404040, "and is flattened on black");
	if (ok) free(b.px);

	png(in("full.png"), 300, 200, 0xFF00FF00, (SDL_Rect){ 0, 0, 20, 20 }, 0);
	ok = bezel_convert(in("full.png"), in("cache/GB/full.png")) && read_bez(in("cache/GB/full.png/art.bez"), &b);
	ck(ok && b.ww == 0 && b.wh == 0, "no see-through middle: no window, so it fills the screen");
	if (ok) free(b.px);

	png(in("4k.png"), 3840, 2160, 0xFF0000FF, (SDL_Rect){ 480, 0, 2880, 2160 }, 0);
	ok = bezel_convert(in("4k.png"), in("cache/GB/4k.png")) && read_bez(in("cache/GB/4k.png/art.bez"), &b);
	ck(ok && b.w == 1920 && b.h == 1080 && window_is(&b, 240, 0, 1440, 1080), "4K is halved, its window too");
	if (ok) free(b.px);

	printf("the cache:\n");
	n = decoded;
	ck(bezel_convert(in("a.png"), in("cache/GB/a.png")) && decoded == n, "not decoded again");
	png(in("a.png"), 640, 480, 0xFF102030, (SDL_Rect){ 80, 0, 480, 480 }, 0);
	ok = bezel_convert(in("a.png"), in("cache/GB/a.png")) && read_bez(in("cache/GB/a.png/art.bez"), &b);
	ck(ok && b.w == 640 && window_is(&b, 80, 0, 480, 480), "a PNG that changed is read again");
	if (ok) free(b.px);
	utimensat(AT_FDCWD, in("a.png"), (struct timespec[]){ { 1000000000, 0 }, { 1000000000, 0 } }, 0);
	n = decoded;
	ck(bezel_convert(in("a.png"), in("cache/GB/a.png")) && decoded == n + 1, "and one with only another time");
	ck(truncate(in("cache/GB/a.png/art.bez"), 100) == 0 && bezel_convert(in("a.png"), in("cache/GB/a.png")) &&
	   read_bez(in("cache/GB/a.png/art.bez"), &b), "one cut short by a power loss is made again");
	free(b.px);

	printf("to a paused game:\n");
	bezel_switch("/c/GB/a.png", send);
	ck(!strcmp(sent, "[][/c/GB/a.png]"), "none, then the folder, so that Diatom reads a changed one again");
	sent[0] = '\0';
	bezel_switch("", send);
	ck(!strcmp(sent, "[]"), "Off is none, once");

	printf("PNGs that are no use:\n");
	n = decoded;
	text(in("text.png"), "not a picture", 13);
	ck(!bezel_convert(in("text.png"), in("cache/GB/text.png")), "not a PNG");
	memset(buf, 0, sizeof buf);
	memcpy(buf, "\x89PNG\r\n\x1a\n\0\0\0\rIHDR\0\1\0\0\0\1\0\0\x08\x06", 26);
	text(in("huge.png"), buf, sizeof buf);
	ck(!bezel_convert(in("huge.png"), in("cache/GB/huge.png")) && decoded == n, "65536x65536, refused undecoded");
	f = fopen(in("full.png"), "rb");
	n = (int)fread(buf, 1, 60, f);
	fclose(f);
	text(in("cut.png"), buf, (size_t)n);
	ck(!bezel_convert(in("cut.png"), in("cache/GB/cut.png")) && stat(in("cache/GB/cut.png/art.bez"), &st) != 0,
	   "half a PNG, and no file left");
	ck(!bezel_convert(in("gone.png"), in("cache/GB/gone.png")), "one that is gone");
}

static void choices(void)
{
	bezel_list l = { 0 };
	char name[64];
	int n = decoded, i;

	printf("the list:\n");
	bezel_scan(&l, in("none"), in("none"));
	ck(bezel_count(&l) == 1 && !strcmp(bezel_label(&l, 0), "Off"), "no folders: Off alone, so no row");
	mkdir(in("builtin"), 0755);
	mkdir(in("user"), 0755);
	for (i = 0; i < 300; i++) {
		snprintf(name, sizeof name, "user/Bezel %03d.png", 299 - i);
		png(in(name), 8, 8, 0xFFFFFFFF, (SDL_Rect){ 0, 0, 0, 0 }, 0);
	}
	text(in("user/alpha.PNG"), "", 0);
	text(in("user/._alpha.PNG"), "", 0);
	text(in("user/readme.txt"), "", 0);
	bezel_scan(&l, in("builtin"), in("user"));
	ck(bezel_count(&l) == 302 && !strcmp(bezel_label(&l, 1), "alpha"), "no art that ships: Off, then the PNGs");
	text(in("builtin/side.bez"), "", 0);
	bezel_scan(&l, in("builtin"), in("user"));
	ck(bezel_count(&l) == 303 && !strcmp(bezel_label(&l, 1), "Built-in") && !strcmp(bezel_label(&l, 2), "alpha") &&
	   !strcmp(bezel_label(&l, 3), "Bezel 000") && !strcmp(bezel_label(&l, 302), "Bezel 299"),
	   "Off, Built-in, then 301 PNGs by name without .png");
	ck(decoded == n, "listing them decodes none");
	for (i = 0; i < bezel_count(&l) && bezel_find(&l, bezel_value(&l, i)) == i; i++) ;
	ck(i == bezel_count(&l), "each is found again by what the settings store");
	ck(bezel_find(&l, "Gone.png") == 0 && bezel_find(&l, "") == 0, "one that is gone is Off");
	bezel_scan(&l, "", "");

	printf("bars:\n");
	ck(!bezel_bars("GB", 1600, 1440) && !bezel_bars("GBC", 1600, 1440) && bezel_bars("GBA", 1600, 1440), "GKD: none on GB, GBC");
	ck(!bezel_bars("GBA", 720, 480) && bezel_bars("GB", 720, 480), "RG SP, RG34XX SP: none on GBA");
	ck(bezel_bars("GBA", 1280, 720) && bezel_bars("NES", 640, 480), "and everywhere else");
}

static void shipped(const char *root)
{
	static const char *const known[] = { "side.bez", "side-narrow.bez", "under.bez", "under-narrow.bez", "art.bez" };
	struct dirent *e, *k;
	DIR *d = opendir(root), *t;
	char p[1024];
	int n = 0, bad = 0;

	printf("the art that ships:\n");
	while (d && (e = readdir(d))) {
		if (e->d_name[0] == '.' || !strcmp(e->d_name, "src")) continue;
		snprintf(p, sizeof p, "%s/%s", root, e->d_name);
		if (!(t = opendir(p))) continue;
		while ((k = readdir(t))) {
			bez b;
			bool name = false;

			if (k->d_name[0] == '.') continue;
			for (size_t i = 0; i < sizeof known / sizeof *known; i++) name |= !strcmp(k->d_name, known[i]);
			snprintf(p, sizeof p, "%s/%s/%s", root, e->d_name, k->d_name);
			n++;
			if (!name || !read_bez(p, &b) || !b.ww || !b.wh) { printf("  bad  %s\n", p); bad++; }
			else free(b.px);
		}
		closedir(t);
	}
	if (d) closedir(d);
	ck(n && !bad, "every file by a name Diatom knows, whole, with a window");
}

int main(int argc, char **argv)
{
	char cmd[300];

	if (argc != 2) return 2;
	snprintf(top, sizeof top, "%s/bezel-check.XXXXXX", getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp");
	if (!mkdtemp(top)) { perror(top); return 1; }
	conversion();
	choices();
	shipped(argv[1]);
	snprintf(cmd, sizeof cmd, "rm -rf '%s'", top);
	if (system(cmd) != 0) fails++;
	if (fails) { printf("bezel-check: %d FAILED\n", fails); return 1; }
	return 0;
}
