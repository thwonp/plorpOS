/* SPDX-License-Identifier: MIT */
/* The player's display, as ASS events for mpv's osd-overlay: libass is linked
 * for subtitles already, so this needs no second renderer. Colours and shapes
 * follow the launcher's (src/ui.h, ui_panel), in units of 480 to the window's
 * shorter side - the launcher's 768 for the same panel, times 0.625. */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "player.h"

/* ASS writes a colour blue first. */
#define TEXT   "F2EDED"
#define SOFT   "D6C9C6"
#define DIM    "AC9994"
#define BACK   "0C0807"
#define PANEL  "201816"
#define ROW    "423A38"
#define TRACK  "4A4240"
#define ACCENT "D65C8A"

#define MARGIN 28

typedef struct { char *p; size_t n, at; } buf;

static void put(buf *b, const char *fmt, ...)
{
	va_list a;
	int k;

	if (b->at >= b->n) return;
	va_start(a, fmt);
	k = vsnprintf(b->p + b->at, b->n - b->at, fmt, a);
	va_end(a);
	if (k < 0 || (size_t)k >= b->n - b->at) { b->p[b->at] = '\0'; b->n = b->at; return; }
	b->at += (size_t)k;
}

/* A rounded rectangle; `alpha` is ASS's: 00 solid, FF clear. */
static void rrect(buf *b, int x, int y, int w, int h, int r, const char *col, int alpha)
{
	int k = r * 45 / 100;        /* the curve's handle, from the corner */

	if (w <= 0 || h <= 0) return;
	if (r * 2 > h) r = h / 2;
	if (r * 2 > w) r = w / 2;
	if (k > r) k = r;
	put(b, "{\\an7\\pos(%d,%d)\\bord0\\shad0\\1c&H%s&\\1a&H%02X&\\p1}"
	       "m %d 0 l %d 0 b %d 0 %d %d %d %d l %d %d b %d %d %d %d %d %d l %d %d "
	       "b %d %d 0 %d 0 %d l 0 %d b 0 %d %d 0 %d 0{\\p0}\n",
	    x, y, col, alpha,
	    r, w - r, w - k, w, k, w, r, w, h - r, w, h - k, w - k, h, w - r, h, r, h,
	    k, h, h - k, h - r, r, k, k, r);
}

/* One UTF-8 character, 0 at the end. */
static unsigned next_char(const char **s)
{
	const unsigned char *p = (const unsigned char *)*s;
	unsigned c = *p;
	int more = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;

	if (!c) return 0;
	if (more) c &= 0x3F >> more;
	p++;
	while (more-- && (*p & 0xC0) == 0x80) c = c << 6 | (*p++ & 0x3F);
	*s = (const char *)p;
	return c;
}

/* About how wide a character is, in hundredths of the size, in menu.ttf and
 * head.ttf - enough for where to cut a title and how big to draw a pill. Greek,
 * Cyrillic and what is past them are drawn in Kosugi Maru, all of it full width
 * and at the line's size (text). */
static int char_w(unsigned c)
{
	if (c >= 0x370) return c >= 0x2000 && c < 0x2E80 ? 60 : 150;
	if (c >= 128) return 62;
	if (strchr("iIjl.,:;'!| ", (int)c)) return 25;
	if (strchr("ftr-()1", (int)c)) return 40;
	if (strchr("mwMWOQ@%", (int)c)) return 84;
	if (c >= 'A' && c <= 'Z') return 66;
	return 57;
}

static int text_w(const char *s, int size)
{
	int w = 0;
	unsigned c;

	while ((c = next_char(&s))) w += char_w(c);
	return w * size / 100;
}

/* The text with nothing in it that ASS would act on, cut to `max` units. */
static void put_text(buf *b, const char *s, int size, int max)
{
	bool cut = text_w(s, size) > max;
	int w = 0, room = max * 100 - (cut ? 60 * size : 0);

	while (*s) {
		const char *at = s;
		unsigned c = next_char(&s);

		w += char_w(c) * size;
		if (cut && w > room) { put(b, "\xE2\x80\xA6"); break; }
		if (c < 0x20) put(b, " ");
		else if (c == '{') put(b, "\\{");
		else if (c == '\\') put(b, "\\\xE2\x81\xA0");   /* a word joiner: no tag begins */
		else put(b, "%.*s", (int)(s - at), at);
	}
	put(b, "\n");
}

/* As libass knows menu.ttf and head.ttf: both are variable, and drawn at their
 * default weight here as SDL_ttf draws them in the launcher. */
#define UI   "Quicksand Light"
#define HEAD "Fredoka Light"

/* `an` is ASS's numpad: which point of the text stands at x, y. `size` is the
 * em's, as SDL_ttf's is; ASS's is the line's, by each font's own metrics. */
static void text(buf *b, int x, int y, int an, int size, const char *col, const char *font,
                 int max, const char *s)
{
	put(b, "{\\an%d\\pos(%d,%d)\\q2\\fn%s\\fs%d\\b0\\bord0\\shad0\\1c&H%s&\\1a&H00&}",
	    an, x, y, font, font[0] == 'Q' ? size * 3 / 2 : size * 5 / 4, col);
	put_text(b, s, size, max);
}

/* Dark behind, centred on x, y. */
static void pill(buf *b, int x, int y, int size, int max, const char *s)
{
	int w = text_w(s, size), h = size + 18;

	if (w > max) w = max;
	w += 36;
	rrect(b, x - w / 2, y - h / 2, w, h, h / 2, BACK, 0x30);
	text(b, x, y, 5, size, TEXT, UI, max, s);
}

void vp_osd_size(int w, int h, int *ux, int *uy)
{
	int s = w < h ? w : h;

	if (s < 1) s = 1;
	*ux = (w * 480 + s / 2) / s;
	*uy = (h * 480 + s / 2) / s;
}

static void draw_bar(buf *b, const vp_osd *o, int ux, int uy)
{
	int w = ux - MARGIN * 2, y = uy - 52, fill = 0;
	bool sub = o->subtitle && o->subtitle[0];
	char t[32];

	/* A scrim over the picture's foot, a step lighter at its top edge. */
	rrect(b, 0, y - (sub ? 84 : 58), ux, uy, 0, BACK, 0x38);
	if (sub) text(b, MARGIN, y - 26, 4, 20, SOFT, UI, w, o->subtitle);
	text(b, MARGIN, y - (sub ? 58 : 30), 4, 28, TEXT, HEAD, w, o->title ? o->title : "");
	rrect(b, MARGIN, y, w, 6, 3, TRACK, 0);
	if (o->len_ms > 0) {
		fill = (int)((long long)w * o->at_ms / o->len_ms);
		if (fill > w) fill = w;
		if (fill < 6) fill = 6;
		rrect(b, MARGIN, y, fill, 6, 3, ACCENT, 0);
		rrect(b, MARGIN + fill - 7, y - 4, 14, 14, 7, TEXT, 0);
	}
	vp_time(t, sizeof t, o->at_ms);
	text(b, MARGIN, y + 27, 4, 20, SOFT, UI, w, t);
	if (o->len_ms > 0) {
		t[0] = '-';
		vp_time(t + 1, sizeof t - 1, o->len_ms - o->at_ms);
		text(b, ux - MARGIN, y + 27, 6, 20, SOFT, UI, w, t);
	}
	if (o->paused) {
		rrect(b, ux / 2 - 8, y + 18, 6, 20, 2, TEXT, 0);
		rrect(b, ux / 2 + 3, y + 18, 6, 20, 2, TEXT, 0);
	} else {
		put(b, "{\\an7\\pos(%d,%d)\\bord0\\shad0\\1c&H" TEXT "&\\1a&H00&\\p1}m 0 0 l 17 10 0 20{\\p0}\n",
		    ux / 2 - 7, y + 18);
	}
}

enum { MENU_ROW = 36, MENU_BW = 7 };
static void menu_box(const vp_osd *o, int ux, int uy, int *x, int *y, int *w, int *h)
{
	*w = ux - 40 < 440 ? ux - 40 : 440;
	*h = 62 + o->menu_n * MENU_ROW + 12 + MENU_BW * 2;
	*x = (ux - *w) / 2;
	*y = (uy - *h) / 2;
}

int vp_osd_row(const vp_osd *o, float px, float py)
{
	int ux, uy, x, y, w, h, at;

	if (o->w < 1 || o->h < 1) return -1;
	vp_osd_size(o->w, o->h, &ux, &uy);
	menu_box(o, ux, uy, &x, &y, &w, &h);
	px = px * ux / o->w - x;
	py = py * uy / o->h - y;
	if (px < 0 || px >= w || py < 0 || py >= h) return -2;
	at = (int)py - (MENU_BW + 58);
	return at < 0 || at / MENU_ROW >= o->menu_n ? -1 : at / MENU_ROW;
}

static void draw_menu(buf *b, const vp_osd *o, int ux, int uy)
{
	const int row = MENU_ROW, bw = MENU_BW, pad = 14;
	int x, y, w, h, in, top;

	menu_box(o, ux, uy, &x, &y, &w, &h);
	in = w - (bw + pad) * 2 - 16;
	top = y + bw + 58;

	rrect(b, 0, 0, ux, uy, 0, BACK, 0x60);
	rrect(b, x, y, w, h, 14, ACCENT, 0);
	rrect(b, x + bw, y + bw, w - bw * 2, h - bw * 2, 14 - bw, PANEL, 0x04);
	text(b, ux / 2, y + bw + 26, 5, 25, SOFT, HEAD, in, o->title && o->title[0] ? o->title : "Video");
	rrect(b, x + bw + pad + 8, y + bw + 48, in, 1, 0, ACCENT, 0x40);
	for (int i = 0; i < o->menu_n; i++) {
		bool sel = i == o->menu_sel;
		int cy = top + i * row + row / 2, lw = text_w(o->menu[i].label, 22);

		if (sel) rrect(b, x + bw + pad - 4, cy - row / 2, w - (bw + pad) * 2 + 8, row, 8, ROW, 0);
		text(b, x + bw + pad + 8, cy, 4, 22, sel ? TEXT : SOFT, UI, in, o->menu[i].label);
		if (o->menu[i].value[0])
			text(b, x + w - bw - pad - 8, cy, 6, 22, sel ? TEXT : DIM, UI,
			     in - lw - 16, o->menu[i].value);
	}
}

/* As in a game (Diatom's draw_gain_bar), in its colours: a scrim across the
 * very top with a 6 px track in it, cyan for volume, warm for brightness. */
void vp_osd_level(int w, int h, const vp_level *l, char *out, size_t n)
{
	buf b = { out, n, 0 };
	int val = l->val < 0 ? 0 : l->val > l->max ? l->max : l->val;

	(void)h;
	out[0] = '\0';
	rrect(&b, 0, 0, w, 12, 0, "000000", 0x7F);
	rrect(&b, 0, 3, w, 6, 0, "483E3C", 0);
	rrect(&b, 0, 3, l->max > 0 ? (int)((long long)w * val / l->max) : 0, 6, 0,
	      l->kind == 1 ? "80CEFF" : "FFD63D", 0);
}

void vp_osd_draw(const vp_osd *o, char *out, size_t n)
{
	buf b = { out, n, 0 };
	int ux, uy;

	out[0] = '\0';
	vp_osd_size(o->w, o->h, &ux, &uy);
	if (o->menu_n) {
		draw_menu(&b, o, ux, uy);
	} else {
		if (o->bar) draw_bar(&b, o, ux, uy);
		if (o->busy) pill(&b, ux / 2, uy / 2, 24, ux - 100, o->busy);
	}
	if (o->toast) pill(&b, ux / 2, 40, 20, ux - 100, o->toast);
}
