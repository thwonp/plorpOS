/* SPDX-License-Identifier: MIT */
#include "ui.h"
#include "abswap.h"
#include "platform.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define GLOW_SIZE 192      /* the glow is drawn stretched; small is enough */
/* 48, not 12: a list frame draws more strings than 12 - a game list ~16, and
 * Muse's Artists ~30 (twelve names, twelve counts, the header, the tab
 * footer) - and an LRU smaller than one frame misses every time: 30-48 ms
 * list frames on the Brick (plorpos-gwf, plorpos-era). */
#ifdef UI_VSCROLL
#define TEXT_CACHE 192   /* a list, whole, and the rows coming in */
#else
#define TEXT_CACHE 48
#endif
#ifndef UI_LIST_PT
#define UI_LIST_PT 40
#endif

/* The type scale: one base size and a multiplier per role. The panel is
 * 1024x768 across about three inches, so the base is set for reading at arm's
 * length on a handheld rather than for a screen at desk distance, and the
 * ratios between the roles are what keeps a count from competing with a title.
 * UI_F_CARD is in card pixels, not screen pixels -- the card face is drawn at
 * 512 wide and shown at roughly two thirds of that. */
/* THE ONE SIZE THE LAUNCHER DRAWS AT, and 1.15 is here rather than 36.8 so it
 * stays legible as what it is: the largest of the three steps the Text Size row
 * used to offer, which was also the most readable of them.
 *
 * The row is gone. It ran 85% to 115%, and that band is too narrow to solve
 * anyone's problem - a player who cannot read the default is not rescued by
 * fifteen percent, and one who wants more games on screen is not served by
 * fifteen percent either. It changed how the launcher looked without changing
 * what anyone could do, while making every panel's fit a function of a
 * variable. The range once reached 1.50 and was cut to 1.15 because the
 * keyboard panel did not survive it: the panels size themselves from constants,
 * so a scale big enough to matter breaks their layout rather than stretching
 * it. That is what a large-text mode would have to fix first.
 *
 * Written as the same product it used to be evaluated as, so every font comes
 * out at exactly the point size 115% gave and nothing moves by a rounding
 * accident. */
#define FONT_BASE (32.0f * 1.15f)
/* Two faces (plorpos-8m1.2): the heading face - head.ttf beside menu.ttf,
 * Fredoka - for the titles, the menu headings and the cards, and menu.ttf
 * for everything else. No head.ttf, one face for all. Each is scaled so a
 * line of it runs as wide as Josefin Sans' did, which every fixed panel was
 * measured against; both files carry Josefin's line metrics (ascent 0.75,
 * descent 0.25 of the em), so rows keep their height. */
#define HEAD_SCALE 1.00f
#define BODY_SCALE 0.98f
static bool is_head(int role)
{
	return role == UI_F_TITLE || role == UI_F_LABEL || role == UI_F_CARD ||
	       role == UI_F_COLTITLE;
}
/* UI Settings > Header Font and Body Font (plorpos-8m1.3, plorpos-3yv.60):
 * set by ui_set_face, used by ui_init. Empty = the shipped face. */
static char  head_path[512], body_path[512];
static float head_scale = HEAD_SCALE, body_scale = BODY_SCALE;
static const float font_mul[UI_F_COUNT] = {
	[UI_F_TITLE] = 1.62f,   /* 52 */
	[UI_F_MENU]  = 1.34f,   /* 43 */
	[UI_F_LABEL] = 1.50f,   /* 48 */
	[UI_F_META]  = 1.00f,   /* 32 */
	[UI_F_CARD]  = 1.94f,   /* 62, in card pixels - the title IS the card */
	[UI_F_BADGE] = 0.63f,   /* 20 */
	/* The list rows: the menu's size read too large there (owner, plorpos-gwf),
	 * so UI_LIST_PT of the menu's 48 on the Brick, scaled like the rest. */
	[UI_F_LIST]  = 1.34f * UI_LIST_PT / 48.0f,
	[UI_F_COLTITLE] = 1.34f, /* 43: the title read too large over the column (owner) */
};

static TTF_Font *fonts[UI_F_COUNT];
static TTF_Font *f_mark;

/* Panel pixels to the layout unit, from plat_scale() at ui_init. Text, marks
 * and cards are rasterized in pixels, so they are sharp on the panel, and
 * placed in units like everything else. At 1 the two are the same number and
 * every path below is the integer one it always was - the Brick draws exactly
 * what it drew before there was a scale. */
static float ts = 1.0f;
/* UI Settings > Fonts > Header Size and Body Size (plorpos-bn9.6): 1.0 is
 * the size the layout was drawn at. The per-device trims that stood here
 * (RG35XX H, Brick Pro, RG DS) are now those devices' default sizes, main.c. */
static float head_size = 1.0f, body_size = 1.0f;

/* A role's point size. The battery's number never grows past 100%: it sizes
 * a disc in the corner that the shelf title and list headers stop short of. */
static int role_pt(int i)
{
	float sz = is_head(i) ? head_size : body_size;

	if (i == UI_F_BADGE && sz > 1.0f) sz = 1.0f;
	return (int)(FONT_BASE * font_mul[i] * (is_head(i) ? head_scale : body_scale) *
	             sz * ts + 0.5f);
}

static int px(int v) { return ts == 1.0f ? v : (int)(v * ts + 0.5f); }
static int units(int v) { return ts == 1.0f ? v : (int)lroundf(v / ts); }
/* Widths round up, so whatever fits in units fits in pixels too. */
static int units_up(int v) { return ts == 1.0f ? v : (int)ceilf(v / ts); }
/* To the nearest panel pixel, so a texture drawn at 1/ts lands 1:1. */
static float snap(float v) { return roundf(v * ts) / ts; }
static char font_path_kept[512];

/* One title is redrawn on every frame while the rest of the screen changes
 * around it. Rendering TTF text is milliseconds; blitting a texture is not.
 * A tiny most-recently-used cache turns the first into the second. */
struct text_entry {
	TTF_Font *font;
	char str[256];
	unsigned rgb;
	SDL_Texture *tex;
	int w, h;
	unsigned used;
};
/* The caches hold textures, and a texture belongs to the renderer that made
 * it: one set per renderer. The RG DS draws Muse's Now Playing on its second
 * panel's renderer too (plorpos-rgds.18.3.1); everywhere else only slot 0 is
 * ever used. rc_use picks the set for the renderer about to be drawn on. */
#define DIGIT_FONTS 3
#define GLYPH_CACHE 8
struct digit_set { TTF_Font *f; SDL_Texture *tex[10]; int w[10], h; };
struct glyph_entry { ui_glyph g; int size; SDL_Texture *tex; };
struct rcache {
	SDL_Renderer      *r;
	SDL_Texture       *glow;
	struct text_entry  text[TEXT_CACHE];
	unsigned           clock;
	struct digit_set   digits[DIGIT_FONTS];
	struct glyph_entry glyphs[GLYPH_CACHE];
};
#define RCACHES 2
static struct rcache rcs[RCACHES], *rc = &rcs[0];
static SDL_Texture *make_glow(SDL_Renderer *r);

static void rc_use(SDL_Renderer *r)
{
	int i;

	if (rc->r == r) return;
	for (i = 0; i < RCACHES; i++)
		if (rcs[i].r == r) { rc = &rcs[i]; return; }
	for (i = 0; i < RCACHES; i++)
		if (!rcs[i].r) break;
	if (i == RCACHES) return;          /* no third renderer exists */
	rc = &rcs[i];
	rc->r = r;
#if !defined(PLATFORM_MIYOO)
	if (i > 0) rc->glow = make_glow(r); /* slot 0's is made by ui_init */
#endif
}

static SDL_Texture *make_glow(SDL_Renderer *r)
{
	SDL_Surface *s = SDL_CreateRGBSurfaceWithFormat(0, GLOW_SIZE, GLOW_SIZE, 32,
	                                                SDL_PIXELFORMAT_ARGB8888);
	SDL_Texture *t;
	int x, y;
	if (!s) return NULL;
	for (y = 0; y < GLOW_SIZE; y++) {
		Uint32 *row = (Uint32 *)((Uint8 *)s->pixels + (size_t)y * s->pitch);
		for (x = 0; x < GLOW_SIZE; x++) {
			float dx = (x - GLOW_SIZE / 2.0f) / (GLOW_SIZE / 2.0f);
			float dy = (y - GLOW_SIZE / 2.0f) / (GLOW_SIZE / 2.0f);
			float d = sqrtf(dx * dx + dy * dy);
			float a = 1.0f - d;
			if (a < 0) a = 0;
			a = a * a * a;   /* a soft shoulder, no visible edge */
			row[x] = SDL_MapRGBA(s->format, 255, 255, 255, (Uint8)(a * 255.0f));
		}
	}
	t = SDL_CreateTextureFromSurface(r, s);
	SDL_FreeSurface(s);
	if (t) SDL_SetTextureBlendMode(t, SDL_BLENDMODE_ADD);
	return t;
}


bool ui_init(SDL_Renderer *r, const char *font_path)
{
	int i;

	if (TTF_Init() != 0) {
		fprintf(stderr, "ttf: %s\n", TTF_GetError());
		return false;
	}
	snprintf(font_path_kept, sizeof font_path_kept, "%s", font_path);
	ts = plat_scale();
	{
		char head[512];
		const char *slash = strrchr(font_path, '/');

		snprintf(head, sizeof head, "%.*shead.ttf",
		         slash ? (int)(slash - font_path + 1) : 0, font_path);
		if (access(head, R_OK) != 0) snprintf(head, sizeof head, "%s", font_path);
		if (head_path[0]) snprintf(head, sizeof head, "%s", head_path);
		for (i = 0; i < UI_F_COUNT; i++) {
			const char *path = is_head(i) ? head : body_path[0] ? body_path : font_path;
			int pt = role_pt(i);

			/* Nothing in landscape draws it: not opened there. */
			if (i == UI_F_COLTITLE && !UI_PORTRAIT) { fonts[i] = NULL; continue; }
			fonts[i] = TTF_OpenFont(path, pt);
			if (!fonts[i])
				fprintf(stderr, "font %s @%d: %s\n", path, pt, TTF_GetError());
		}
	}
	rc_use(r);
#if defined(PLATFORM_MIYOO)
	/* No glow on the Flip: ui_glow draws nothing when rc->glow is NULL. The
	 * big alpha-modulated copies were about 80% of a scroll frame there
	 * (122 -> 27 ms without them) and rendered as blotchy halos on the panel
	 * (plorpos-f1p.14.3). */
	rc->glow = NULL;
	(void)make_glow;
#else
	rc->glow = make_glow(r);
#endif
	return fonts[UI_F_TITLE] != NULL;
}

static void glyphs_free(void);
static void digits_free(void);

static void text_free(void)
{
	for (int i = 0; i < TEXT_CACHE; i++)
		if (rc->text[i].tex) SDL_DestroyTexture(rc->text[i].tex);
	memset(rc->text, 0, sizeof rc->text);
}

void ui_quit(void)
{
	for (int k = 0; k < RCACHES; k++) {
		rc = &rcs[k];
		glyphs_free();
		digits_free();
		text_free();
		if (rc->glow) SDL_DestroyTexture(rc->glow);
		memset(rc, 0, sizeof *rc);
	}
	rc = &rcs[0];
	for (int i = 0; i < UI_F_COUNT; i++)
		if (fonts[i]) { TTF_CloseFont(fonts[i]); fonts[i] = NULL; }
	if (f_mark) { TTF_CloseFont(f_mark); f_mark = NULL; }
	TTF_Quit();
}

void ui_set_face(bool head, const char *path, float scale, float size)
{
	char *kept = head ? head_path : body_path;
	float *k = head ? &head_scale : &body_scale;
	int i;

	snprintf(kept, sizeof body_path, "%s", path ? path : "");
	*k = scale > 0 ? scale : head ? HEAD_SCALE : BODY_SCALE;
	*(head ? &head_size : &body_size) = size > 0 ? size : 1.0f;
	if (!fonts[UI_F_MENU]) return;            /* not open yet: ui_init will */
	if (!kept[0]) return;
	for (i = 0; i < UI_F_COUNT; i++) {
		int pt;
		TTF_Font *f;

		if (is_head(i) != head) continue;
		if (!fonts[i]) continue;              /* UI_F_COLTITLE in landscape */
		pt = role_pt(i);
		if (!(f = TTF_OpenFont(kept, pt))) {
			fprintf(stderr, "font %s @%d: %s\n", kept, pt, TTF_GetError());
			continue;                         /* keep the face it had */
		}
		TTF_CloseFont(fonts[i]);
		fonts[i] = f;
	}
	/* Everything drawn from the old face: the text cache and the digits. */
	{
		struct rcache *was = rc;

		for (i = 0; i < RCACHES; i++) { rc = &rcs[i]; digits_free(); text_free(); }
		rc = was;
	}
}

TTF_Font *ui_font(ui_font_role role)
{
	if (role < 0 || role >= UI_F_COUNT) return NULL;
	if (!fonts[role] && role == UI_F_COLTITLE) return fonts[UI_F_TITLE];
	return fonts[role];
}

int ui_font_line(ui_font_role role)
{
	TTF_Font *f = ui_font(role);
	return f ? units(TTF_FontLineSkip(f)) : 0;
}

int ui_font_height(ui_font_role role)
{
	return ui_font_box(ui_font(role));
}

int ui_font_box(TTF_Font *f) { return f ? units(TTF_FontHeight(f)) : 0; }
int ui_font_ascent(TTF_Font *f) { return f ? units(TTF_FontAscent(f)) : 0; }
int ui_font_descent(TTF_Font *f) { return f ? units(TTF_FontDescent(f)) : 0; }

int ui_font_cap(TTF_Font *f)
{
	int mnx, mxx, mny, mxy, adv;

	if (!f) return 0;
	if (TTF_GlyphMetrics(f, 'H', &mnx, &mxx, &mny, &mxy, &adv) == 0)
		return units(mxy);
	return ui_font_ascent(f);
}

/* What the font can draw of s (plorpos-5eq.17): a character it has no glyph
 * for - an emoji in a Plex playlist's name - is left out, not drawn as a box.
 * s itself when nothing is missing, which is nearly always: plain ASCII is
 * never looked up. Otherwise one of four buffers, good until four more calls. */
static const char *text_clean(TTF_Font *f, const char *s)
{
	static char buf[4][512];
	static int turn;
	const unsigned char *p = (const unsigned char *)s;
	char *out = NULL;
	size_t o = 0;

	if (!f || !s) return s;
	while (*p) {
		unsigned cp = *p;
		int n = 1, k;
		bool ok = true;

		if (cp >= 0x80) {
			n = cp >= 0xF0 ? 4 : cp >= 0xE0 ? 3 : cp >= 0xC0 ? 2 : 1;
			cp &= n == 4 ? 0x07 : n == 3 ? 0x0F : n == 2 ? 0x1F : 0x7F;
			for (k = 1; k < n; k++) {
				if ((p[k] & 0xC0) != 0x80) { n = k; cp = 0xFFFD; break; }
				cp = (cp << 6) | (p[k] & 0x3F);
			}
			ok = cp < 0x10000 && TTF_GlyphIsProvided(f, (Uint16)cp);
		}
		if (!ok && !out) {
			out = buf[turn++ & 3];
			o = (size_t)(p - (const unsigned char *)s);
			if (o > sizeof buf[0] - 1) o = sizeof buf[0] - 1;
			memcpy(out, s, o);
		} else if (ok && out && o + (size_t)n < sizeof buf[0]) {
			memcpy(out + o, p, (size_t)n);
			o += (size_t)n;
		}
		p += n;
	}
	if (!out) return s;
	out[o] = '\0';
	return out;
}

static struct text_entry *text_get(SDL_Renderer *r, TTF_Font *f, const char *s,
                                  SDL_Color col)
{
	unsigned rgb = ((unsigned)col.r << 16) | ((unsigned)col.g << 8) | col.b;
	int i, oldest = 0;

	if (!f || !s || !*s) return NULL;
	rc_use(r);
	for (i = 0; i < TEXT_CACHE; i++) {
		if (rc->text[i].tex && rc->text[i].font == f && rc->text[i].rgb == rgb &&
		    strcmp(rc->text[i].str, s) == 0) {
			rc->text[i].used = ++rc->clock;
			return &rc->text[i];
		}
		if (!rc->text[i].tex) { oldest = i; goto fill; }
		if (rc->text[i].used < rc->text[oldest].used) oldest = i;
	}
fill:
	if (rc->text[oldest].tex) SDL_DestroyTexture(rc->text[oldest].tex);
	memset(&rc->text[oldest], 0, sizeof rc->text[oldest]);
	{
		SDL_Surface *surf = TTF_RenderUTF8_Blended(f, text_clean(f, s), col);
		if (!surf) return NULL;
		rc->text[oldest].tex = SDL_CreateTextureFromSurface(r, surf);
		if (rc->text[oldest].tex && ts != 1.0f)
			SDL_SetTextureScaleMode(rc->text[oldest].tex, SDL_ScaleModeNearest);
		rc->text[oldest].w = surf->w;
		rc->text[oldest].h = surf->h;
		SDL_FreeSurface(surf);
	}
	if (!rc->text[oldest].tex) return NULL;
	rc->text[oldest].font = f;
	rc->text[oldest].rgb = rgb;
	snprintf(rc->text[oldest].str, sizeof rc->text[oldest].str, "%s", s);
	rc->text[oldest].used = ++rc->clock;
	return &rc->text[oldest];
}

/* A cached line with its top-left at (x,y) in units, at its pixel size. */
static void text_copy(SDL_Renderer *r, const struct text_entry *e, float x, int y)
{
	if (ts == 1.0f) {
		SDL_RenderCopy(r, e->tex, NULL, &(SDL_Rect){ (int)x, y, e->w, e->h });
		return;
	}
	SDL_RenderCopyF(r, e->tex, NULL, &(SDL_FRect){
		snap(x), snap((float)y), e->w / ts, e->h / ts });
}

int ui_text(SDL_Renderer *r, TTF_Font *f, const char *s, int x, int y,
            int anchor, SDL_Color col)
{
	struct text_entry *e = text_get(r, f, s, col);
	float w;
	if (!e) return 0;
	SDL_SetTextureAlphaMod(e->tex, col.a);
	if (ts == 1.0f) {
		text_copy(r, e, anchor == 0 ? x - e->w / 2 : (anchor > 0 ? x - e->w : x), y);
		return e->w;
	}
	w = e->w / ts;
	text_copy(r, e, anchor == 0 ? x - w / 2 : (anchor > 0 ? x - w : x), y);
	return units_up(e->w);
}

int ui_text_width(TTF_Font *f, const char *s)
{
	int w = 0;
	if (f && s) TTF_SizeUTF8(f, text_clean(f, s), &w, NULL);
	return units_up(w);
}

/* ---- tabular digits ---------------------------------------------------------
 *
 * The ten digits of a font, rendered once in white and tinted as they are
 * drawn, apart from the string cache: a clock would otherwise put a string a
 * second into a cache of twelve and push out the title it sits under. One slot
 * per font, and Now Playing uses one font. */

static void digits_free(void)
{
	int i, d;

	for (i = 0; i < DIGIT_FONTS; i++) {
		for (d = 0; d < 10; d++)
			if (rc->digits[i].tex[d]) SDL_DestroyTexture(rc->digits[i].tex[d]);
		memset(&rc->digits[i], 0, sizeof rc->digits[i]);
	}
}

/* The width every digit is given: the widest one's advance. */
static int digit_cell(TTF_Font *f)
{
	int d, cell = 0, minx, maxx, miny, maxy, adv;

	for (d = 0; d < 10; d++)
		if (TTF_GlyphMetrics(f, (Uint16)('0' + d), &minx, &maxx, &miny, &maxy, &adv) == 0 &&
		    adv > cell)
			cell = adv;
	return cell;
}

static int digits_for(SDL_Renderer *r, TTF_Font *f)
{
	static const SDL_Color white = { 255, 255, 255, 255 };
	int i, d, slot = -1;

	rc_use(r);
	for (i = 0; i < DIGIT_FONTS; i++) {
		if (rc->digits[i].f == f) return i;
		if (!rc->digits[i].f && slot < 0) slot = i;
	}
	if (slot < 0) {                      /* all taken: the first makes room */
		for (d = 0; d < 10; d++)
			if (rc->digits[0].tex[d]) SDL_DestroyTexture(rc->digits[0].tex[d]);
		memset(&rc->digits[0], 0, sizeof rc->digits[0]);
		slot = 0;
	}
	for (d = 0; d < 10; d++) {
		SDL_Surface *s = TTF_RenderGlyph_Blended(f, (Uint16)('0' + d), white);

		if (!s) continue;
		rc->digits[slot].tex[d] = SDL_CreateTextureFromSurface(r, s);
		rc->digits[slot].w[d] = s->w;
		rc->digits[slot].h = s->h;
		SDL_FreeSurface(s);
	}
	rc->digits[slot].f = f;
	return slot;
}

/* The next run of `s`: digits one at a time, anything else up to the next
 * digit. Returns its length, and the run in `out`. */
static size_t tab_run(const char *s, char *out, size_t n)
{
	size_t len = 1;

	if (!(*s >= '0' && *s <= '9'))
		while (s[len] && !(s[len] >= '0' && s[len] <= '9')) len++;
	if (len >= n) len = n - 1;
	memcpy(out, s, len);
	out[len] = '\0';
	return len;
}

/* A run's width in panel pixels. The cells and the digits are in pixels too,
 * so the sum is taken there and converted once, rather than rounding every
 * run to units. */
static int run_px(TTF_Font *f, const char *run)
{
	int w = 0;
	TTF_SizeUTF8(f, text_clean(f, run), &w, NULL);
	return w;
}

int ui_text_tabular_width(TTF_Font *f, const char *s)
{
	char run[128];
	int w = 0, cell;

	if (!f || !s) return 0;
	cell = digit_cell(f);
	while (*s) {
		s += tab_run(s, run, sizeof run);
		w += run[0] >= '0' && run[0] <= '9' ? cell : run_px(f, run);
	}
	return units_up(w);
}

int ui_text_tabular(SDL_Renderer *r, TTF_Font *f, const char *s, int x, int y,
                    int anchor, SDL_Color col)
{
	char run[128];
	int w, cell, k;
	float at;

	if (!f || !s || !*s) return 0;
	w = ui_text_tabular_width(f, s);
	cell = digit_cell(f);
	k = digits_for(r, f);
	at = anchor == 0 ? x - w / 2 : (anchor > 0 ? x - w : x);
	while (*s) {
		s += tab_run(s, run, sizeof run);
		if (run[0] >= '0' && run[0] <= '9') {
			int d = run[0] - '0';
			SDL_Texture *t = rc->digits[k].tex[d];

			if (t) {
				/* Centered. At the cell's right edge, tried 2026-09-29, a
				 * thin digit closed up on the digit after it and opened a
				 * gap on the other side instead: "- 1:00: 10". */
				float dx = at + (float)((cell - rc->digits[k].w[d]) / 2) / ts;

				SDL_SetTextureColorMod(t, col.r, col.g, col.b);
				SDL_SetTextureAlphaMod(t, col.a);
				/* The digits are panel pixels, like text_copy's textures. */
				if (ts == 1.0f)
					SDL_RenderCopy(r, t, NULL, &(SDL_Rect){ (int)dx, y,
					               rc->digits[k].w[d], rc->digits[k].h });
				else
					SDL_RenderCopyF(r, t, NULL, &(SDL_FRect){ snap(dx),
					                snap((float)y), rc->digits[k].w[d] / ts,
					                rc->digits[k].h / ts });
			}
			at += cell / ts;
		} else {
			int adv = ui_text(r, f, run, (int)lroundf(at), y, -1, col);

			at += ts == 1.0f ? adv : run_px(f, run) / ts;
		}
	}
	return w;
}

/* Tuned by eye, and the first is the one that matters - see ui.h.
 *
 * 70 px/s is slow enough to read at arm's length on a three-inch panel and
 * fast enough that a 300px overrun is done in four seconds. The pause at the
 * far end stops the reversal reading as jitter: without it the text arrives
 * and instantly leaves, which looks like a glitch rather than an end. */
#define MQ_FADE_PX     36          /* how far the edges dissolve */
#define MQ_FADE_STEP    3
#define MQ_HOLD_MS   1400          /* stillness before it starts */
#define MQ_END_MS     900          /* stillness at the far end */
#define MQ_SPEED_PXPS  70

/* How far into a ping-pong a given phase has got: still at 0 for a beat, out
 * to `over` at a walking pace, still again at the far end, then back.
 *
 * Shared rather than written twice. A long title scrolling sideways on the
 * shelf and a long description scrolling down a card are the same gesture, and
 * two copies of this arithmetic would drift the moment either was retuned. */
/* See ui.h. */
static unsigned redraw_at_ms = 0;

void ui_redraw_at(unsigned ms) { if (ms < redraw_at_ms) redraw_at_ms = ms; }
void ui_redraw_now(void)       { redraw_at_ms = 0; }
void ui_redraw_reset(void)     { redraw_at_ms = UI_REDRAW_NEVER; }
bool ui_redraw_due(unsigned now) { return now >= redraw_at_ms; }

/* A gap this long between two passes means something else had the screen -
 * a menu, a game, the art scraper - and whatever it drew is not this one.
 * Catching it here covers every one of them without a list to keep. */
#if defined(PLATFORM_MIYOO)
/* Longer than this device's own slowest draw: a software-rendered shelf
 * frame took 118-190 ms on the Miyoo Flip, every gap after one looked like
 * "away", and the shelf redrew forever while idle (plorpos-f1p.14.2). */
#define AWAY_MS 500
#else
#define AWAY_MS 100
#endif
/* Drawn at least this often regardless. A backstop, not a mechanism: if some
 * animation is ever added without telling ui_redraw_at, it shows as a screen
 * updating once a second, which is visibly wrong, rather than one that has
 * silently frozen. */
#define HEARTBEAT_MS 1000

bool ui_draw_due(ui_pace *p, bool touched, unsigned shown)
{
	unsigned now = plat_now_ms();
	bool away = now - p->last_pass > AWAY_MS;

	p->last_pass = now;
	if (!(touched || away || shown != p->shown || ui_redraw_due(now) ||
	      now - p->last_draw >= HEARTBEAT_MS))
		return false;
	p->last_draw = now;
	p->shown = shown;
	ui_redraw_reset();
	return true;
}

int ui_pingpong(int over, unsigned phase)
{
	int travel = over * 1000 / MQ_SPEED_PXPS;
	unsigned cycle, p;

	if (over <= 0) return 0;
	/* Whoever asks where it is draws it there, so it asks for the moment
	 * it next moves - and sleeps through the holds, 1.4s at the start and
	 * 0.9s at the far end. */
	ui_redraw_at(plat_now_ms() + ui_pingpong_wait(over, phase));
	if (travel < 1) travel = 1;
	cycle = (unsigned)(MQ_HOLD_MS + travel + MQ_END_MS + travel);
	p     = phase % cycle;

	if (p < MQ_HOLD_MS) return 0;
	if (p < (unsigned)(MQ_HOLD_MS + travel))
		return (int)((p - MQ_HOLD_MS) * (unsigned)over / (unsigned)travel);
	if (p < (unsigned)(MQ_HOLD_MS + travel + MQ_END_MS)) return over;
	return over - (int)((p - MQ_HOLD_MS - travel - MQ_END_MS)
	                    * (unsigned)over / (unsigned)travel);
}

int ui_scrollthrough(int cycle, unsigned phase)
{
	int travel = cycle * 1000 / MQ_SPEED_PXPS;
	unsigned lap, p;

	if (cycle <= 0) return 0;
	if (travel < 1) travel = 1;
	lap = (unsigned)(MQ_HOLD_MS + travel);
	p   = phase % lap;
	/* Only the hold at the top stands still; after it, it moves until it
	 * wraps and holds again. */
	ui_redraw_at(plat_now_ms() + (p < MQ_HOLD_MS ? MQ_HOLD_MS - p : 0));
	if (p < MQ_HOLD_MS) return 0;
	return (int)((p - MQ_HOLD_MS) * (unsigned)cycle / (unsigned)travel);
}

/* The same cycle as ui_pingpong, phase for phase - it has to be, or a caller
 * would wake early, costing a frame, or late, holding back a scroll that should
 * already have started. */
unsigned ui_pingpong_wait(int over, unsigned phase)
{
	int travel = over * 1000 / MQ_SPEED_PXPS;
	unsigned cycle, p;

	if (over <= 0) return (unsigned)-1;         /* fits, so it never moves */
	if (travel < 1) travel = 1;
	cycle = (unsigned)(MQ_HOLD_MS + travel + MQ_END_MS + travel);
	p     = phase % cycle;

	if (p < MQ_HOLD_MS) return MQ_HOLD_MS - p;
	if (p < (unsigned)(MQ_HOLD_MS + travel)) return 0;
	if (p < (unsigned)(MQ_HOLD_MS + travel + MQ_END_MS))
		return (unsigned)(MQ_HOLD_MS + travel + MQ_END_MS) - p;
	return 0;
}

void ui_text_marquee(SDL_Renderer *r, TTF_Font *f, const char *s,
                     int x, int y, int w, unsigned phase, SDL_Color col)
{
	int tw = ui_text_width(f, s);
	int over, off, i;
	SDL_Rect clip, was;
	SDL_bool had;

	if (!f || !s || w <= 0) return;
	if (tw <= w) { ui_text(r, f, s, x, y, -1, col); return; }

	over = tw - w;
	off  = ui_pingpong(over, phase);

	/* Nested clips: the caller may already have one, and dropping it would
	 * let this draw outside whatever panel it sits in. */
	had = SDL_RenderIsClipEnabled(r);
	if (had) SDL_RenderGetClipRect(r, &was);
	clip.x = x; clip.y = y;
	clip.w = w; clip.h = ui_font_box(f);
#ifdef UI_VSCROLL
	if (had) SDL_IntersectRect(&clip, &was, &clip);   /* a row half out of its list */
#endif
	SDL_RenderSetClipRect(r, &clip);

	/* Faded at both edges, and faded in the TEXT rather than by laying a
	 * gradient of the background over it. The background here is a coverflow
	 * with a vignette, not a flat color, so anything painted on top would
	 * show as a band. Fading the glyphs works over whatever is behind them.
	 *
	 * Without it the text is chopped mid-stroke - and on the shelf the left
	 * chop lands right beside the heart, where it reads as damage rather than
	 * as more text.
	 *
	 * EACH SLICE IS DRAWN EXACTLY ONCE, at its own alpha, with the clip
	 * deciding which part of the text lands. The first attempt drew the whole
	 * string at full alpha and then re-drew the edges dimmer on top, which
	 * cannot subtract - blending only adds - and used BLENDMODE_NONE to try to
	 * force it, which replaces the destination wholesale and painted two solid
	 * white blocks where the fades should have been. */
	{
		struct text_entry *e = text_get(r, f, s, col);

		if (!e) { SDL_RenderSetClipRect(r, had ? &was : NULL); return; }

		/* A FADE MEANS "MORE TEXT THIS WAY", so each side only fades when
		 * there is something hidden on it. Both faded unconditionally at
		 * first, which put a soft left edge on a title resting at its
		 * beginning - nothing was hidden there, and it read as the name
		 * starting halfway through a word.
		 *
		 * The width is the amount hidden, capped. So it grows from nothing as
		 * the text pulls away and shrinks back to nothing as it returns,
		 * which also means neither end pops. */
		int lf = off < MQ_FADE_PX ? off : MQ_FADE_PX;
		int rf = (over - off) < MQ_FADE_PX ? (over - off) : MQ_FADE_PX;

		if (ts != 1.0f) {
			/* Slices cut from the text texture by SOURCE rect, in whole
			 * texture pixels, and placed at tx + c / ts. The text sits on a
			 * panel-pixel boundary (snap), so every slice lands 1:1 and
			 * neighbours share an edge exactly. The clip-rect slices below
			 * round x and w separately under a render scale, and left a
			 * dark column at some seams; SDL_RenderGeometry here drew only
			 * some bands on this driver. */
			float tx = snap((float)(x - off)), ty = snap((float)y);
			int c0 = (int)lroundf((x - tx) * ts), c1 = c0 + (int)lroundf(w * ts);
			int lp = (int)lroundf(lf * ts), rp = (int)lroundf(rf * ts), c;

			if (c0 < 0) c0 = 0;
			if (c1 > e->w) c1 = e->w;
			if (lp + rp > c1 - c0) lp = rp = 0;
			for (c = 0; c < 3; c++) {
				/* 0 = left fade, 1 = the body, 2 = right fade */
				int ca = c == 0 ? c0 : c == 1 ? c0 + lp : c1 - rp;
				int cb = c == 0 ? c0 + lp : c == 1 ? c1 - rp : c1;
				int cut = c == 1 ? cb - ca : 2, n;

				if (cb <= ca) continue;
				for (n = ca; n < cb; n += cut) {
					int e1 = n + cut < cb ? n + cut : cb;
					int d = c == 0 ? n - c0 : c1 - e1;   /* depth into the fade */
					int span = c == 0 ? lp : rp;

					SDL_SetTextureAlphaMod(e->tex,
					        c == 1 ? col.a : (Uint8)(col.a * d / span));
					SDL_RenderCopyF(r, e->tex, &(SDL_Rect){ n, 0, e1 - n, e->h },
					                &(SDL_FRect){ tx + n / ts, ty, (e1 - n) / ts, e->h / ts });
				}
			}
			SDL_SetTextureAlphaMod(e->tex, 255);
			SDL_RenderSetClipRect(r, had ? &was : NULL);
			return;
		}
		clip.x = x + lf;
		clip.w = w - lf - rf;
		if (clip.w > 0) {
			SDL_RenderSetClipRect(r, &clip);
			SDL_SetTextureAlphaMod(e->tex, col.a);
			text_copy(r, e, (float)(x - off), y);
		}

		for (i = 0; i < lf; i += MQ_FADE_STEP) {
			SDL_SetTextureAlphaMod(e->tex, (Uint8)(col.a * i / lf));
			clip.x = x + i;
			clip.w = lf - i < MQ_FADE_STEP ? lf - i : MQ_FADE_STEP;
			SDL_RenderSetClipRect(r, &clip);
			text_copy(r, e, (float)(x - off), y);
		}
		for (i = 0; i < rf; i += MQ_FADE_STEP) {
			int sw = rf - i < MQ_FADE_STEP ? rf - i : MQ_FADE_STEP;

			SDL_SetTextureAlphaMod(e->tex, (Uint8)(col.a * i / rf));
			clip.x = x + w - sw - i;
			clip.w = sw;
			SDL_RenderSetClipRect(r, &clip);
			text_copy(r, e, (float)(x - off), y);
		}
		SDL_SetTextureAlphaMod(e->tex, 255);
	}
	SDL_RenderSetClipRect(r, had ? &was : NULL);
}

void ui_fit_text(TTF_Font *f, const char *src, char *dst, size_t dstn,
                 int maxw)
{
	size_t n;

	snprintf(dst, dstn, "%s", src ? src : "");
	if (!f || ui_text_width(f, dst) <= maxw) return;

	n = strlen(dst);
	while (n > 0) {
		n--;
		while (n > 0 && ((unsigned char)dst[n] & 0xC0) == 0x80) n--;
		if (n + 3 >= dstn) continue;
		/* The dots take the place of a space or of dots the text ends on
		 * there: "Tides... ..." read as a mistake (plorpos-5eq.24). */
		while (n > 0 && (dst[n - 1] == ' ' || dst[n - 1] == '.')) n--;
		memcpy(dst + n, "...", 4);
		if (ui_text_width(f, dst) <= maxw) return;
		dst[n] = '\0';
	}
}

void ui_glow(SDL_Renderer *r, const SDL_Rect *rect, unsigned rgb, int alpha,
             float spread)
{
	SDL_Rect dst;
	int gw, gh;
	rc_use(r);
	if (!rc->glow) return;
	gw = (int)(rect->w * spread);
	gh = (int)(rect->h * spread);
	dst.x = rect->x + rect->w / 2 - gw / 2;
	dst.y = rect->y + rect->h / 2 - gh / 2;
	dst.w = gw;
	dst.h = gh;
	SDL_SetTextureColorMod(rc->glow, (Uint8)(rgb >> 16), (Uint8)(rgb >> 8), (Uint8)rgb);
	SDL_SetTextureAlphaMod(rc->glow, (Uint8)alpha);
	SDL_RenderCopy(r, rc->glow, NULL, &dst);
}

/* How much of a band the boundary between two colors eats at its widest, in
 * band widths, half of it on each side.
 *
 * WIDEST IS HALFWAY THROUGH A MOVE, AND ZERO AT REST - see rail_blend. At 0
 * throughout, the bands are hard and a crisp edge wipes across the marker as it
 * moves; at 1 the strip is one long gradient. 0.40 gives the moving edge about
 * 30px of a 76px marker, which reads as a blend rather than as a seam. */
#define RAIL_BLEND 0.40f

/* The blend width for a marker `index` items along, which is RAIL_BLEND only
 * in the middle of a move and nothing at all at rest.
 *
 * A MARKER AT REST IS EXACTLY ONE BAND WIDE, SO ITS EDGES SIT ON THE
 * BOUNDARIES. A blend straddling those tints a resting marker with the system
 * before it and the system after it - about a pixel of each on the device,
 * which Eric spotted on 2026-09-17, and no width setting can fix it because the
 * contamination is where the marker ENDS, not how wide the ramp is.
 *
 * Nothing needs softening at rest either: the softening exists for the edge
 * that sweeps across during a move, and at rest there is no edge, only one
 * band filling the window. So the width follows the distance between bands -
 * triangular, zero at both ends, so the ramp hardens back to nothing as the
 * move lands, exactly as it grew out of nothing when it left. */
static float rail_blend(float index)
{
	float f = index - floorf(index);

	return RAIL_BLEND * (1.0f - fabsf(2.0f * f - 1.0f));
}

static unsigned rgb_mix(unsigned a, unsigned b, float t)
{
	unsigned out = 0;
	int i;

	for (i = 16; i >= 0; i -= 8) {
		float x = (float)((a >> i) & 0xff);
		float y = (float)((b >> i) & 0xff);

		out |= (unsigned)(int)(x + (y - x) * t + 0.5f) << i;
	}
	return out;
}

/* The color the strip carries `x` items along it.
 *
 * THE STRIP IS FIXED TO THE TRACK AND THE MARKER IS A WINDOW ONTO IT. Eric's
 * idea, 2026-09-17: a line made of every system's color in order, invisible
 * except where the marker is. So the color is a function of WHERE ON THE TRACK
 * a pixel is, never of where the marker is - which is what makes the wrap come
 * out right for free. Mid-wrap the marker's remains at the far end still sit
 * over the last system's band while its copy at the near end sits over the
 * first system's, so the two stubs are correctly different colors without
 * anything being told that a wrap is happening.
 *
 * Bands are one item wide and the marker is one band wide, so at rest it
 * covers exactly its own system's band, pure to both edges. A rail whose marker
 * is WIDER than a band, which is any long list, covers several: that is only
 * ever the games rail, where every item carries its system's color and the
 * whole strip is one color anyway.
 *
 * `blend` is a width, not a switch: at zero the bands meet at a hard edge and
 * neither division below is reached. */
static unsigned rail_hue_at(float x, int count, float blend,
                            ui_rail_hue hue, void *ctx)
{
	int i = (int)floorf(x);
	float f = x - (float)i;

	i = ((i % count) + count) % count;
	/* Half the blend sits above the boundary and half below it, so the mix is
	 * exactly even where two bands meet. */
	if (f < blend * 0.5f)
		return rgb_mix(hue(ctx, i), hue(ctx, (i - 1 + count) % count),
		               0.5f - f / blend);
	if (f > 1.0f - blend * 0.5f)
		return rgb_mix(hue(ctx, i), hue(ctx, (i + 1) % count),
		               0.5f - (1.0f - f) / blend);
	return hue(ctx, i);
}

/* One marker, cut down to its track and colored by what it is over.
 *
 * Clipped rather than kept inside, because the rail describes a RING: the shelf
 * wraps, so the marker has to be able to leave by one end while the copy a lap
 * behind it arrives at the other. Both are handed over as whole rectangles and
 * the track decides how much of each is seen.
 *
 * `t0` and `dir` say where the strip's origin is relative to the rectangle:
 * the horizontal rail counts from the track's left edge, the vertical one from
 * its top, because that is where its first item sits.
 *
 * Runs of one color are filled as one rectangle, so a rail nobody is moving -
 * and every rail whose items share a color, which is every games rail - still
 * costs the single fill it always did. */
static void rail_seg(SDL_Renderer *r, const SDL_Rect *track, SDL_Rect seg,
                     bool vertical, float step, float blend, int count,
                     unsigned flat, ui_rail_hue hue, void *ctx)
{
	SDL_Rect q;
	int len, k, run = 0;
	unsigned held = flat;

	if (!SDL_IntersectRect(track, &seg, &q)) return;
	len = vertical ? q.h : q.w;
	for (k = 0; k <= len; k++) {
		unsigned rgb = held;

		if (k < len && hue) {
			int t = vertical ? q.y + k - track->y
			                 : q.x + k - track->x;

			/* THE PIXEL'S CENTER, NOT ITS NEAR EDGE, and the half is
			 * load-bearing rather than tidy. The marker's rectangle is
			 * rounded to whole pixels and the bands are not, so wherever
			 * round(i * step) lands BELOW i * step - four of the eleven
			 * systems, and the second position once Favorites makes it
			 * twelve - the marker's first pixel starts just inside the
			 * previous band and comes out that system's color. One pixel,
			 * spotted on the device 2026-09-17. A pixel covers [t, t+1),
			 * so asking what is under its middle answers for the pixel
			 * rather than for the boundary it happens to start on. */
			rgb = rail_hue_at(((float)t + 0.5f) / step, count, blend,
			                  hue, ctx);
		}
		if (k == 0) { held = rgb; continue; }
		if (k < len && rgb == held) continue;
		SDL_SetRenderDrawColor(r, (Uint8)(held >> 16), (Uint8)(held >> 8),
		                       (Uint8)held, 235);
		SDL_RenderFillRect(r, vertical
			? &(SDL_Rect){ q.x, q.y + run, q.w, k - run }
			: &(SDL_Rect){ q.x + run, q.y, k - run, q.h });
		run = k;
		held = rgb;
	}
}

/* How far along a track of `track_len` the marker sits, in pixels from the
 * track's start, with one lap of the ring returned in the same units.
 *
 * `index` IS CONTINUOUS AND COMES FROM cf.pos, not from a cursor. The cursor
 * changes the instant a button goes down and the cards take the whole of
 * ANIM_MS to follow, so a rail drawn from it does not merely jump - it jumps
 * EARLY, arriving while the shelf is still setting off. The same fault the
 * system name had before cf_label, and cf.pos is the same answer.
 *
 * At whole numbers this is the integer version's own answer to within the
 * rounding - the first item against the near end, the last flush against the
 * far one - so nothing moved at rest when it changed.
 *
 * Taken modulo the lap because `pos` runs PAST the ends and is put back by
 * step_anim only once the move lands: a wrap carries the marker off the end it
 * left by, and the caller's copy one lap behind brings it back on at the other.
 * A lap is count steps, not the track: the last item is flush with the end, so
 * there is one more step to travel before the first item comes round again. */
static float rail_at(float index, int count, int track_len, int seg_len,
                     float *lap)
{
	float step = (float)(track_len - seg_len) / (float)(count - 1);
	float p = step * (float)count;
	float o = fmodf(index * step, p);

	if (o < 0.0f) o += p;
	*lap = p;
	return o;
}

void ui_rail(SDL_Renderer *r, int screen_w, int screen_h, float index, int count,
             unsigned rgb, ui_rail_hue hue, void *ctx)
{
	/* Grown upward from where the old 3px bar's bottom edge sat, so matching
	 * the settings line's weight did not also move the rail. */
	int h = UI_BAR_H, y = screen_h - 23 - h;
	int track_x = 90, track_w = screen_w - track_x * 2;
	SDL_Rect track;
	int seg_w, off, lap;
	float o, fl, step, blend;

	if (count <= 1) return;
	seg_w = track_w / count;
	if (seg_w < 18) seg_w = 18;
	o = rail_at(index, count, track_w, seg_w, &fl);
	step = fl / (float)count;
	blend = rail_blend(index);
	/* Rounded to whole pixels HERE rather than compared as floats below: at
	 * rest on the last item the offset is the track's far end to within a
	 * rounding error either way, and a float comparison would draw the wrapped
	 * copy on one side of that error and not the other - a second marker
	 * appearing at the near end of a long list for no reason. */
	off = (int)(o + 0.5f);
	lap = (int)(fl + 0.5f);
	track = (SDL_Rect){ track_x, y, track_w, h };

	SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
	/* The track carries twice the weight it used to, so it takes less alpha to
	 * say the same thing; brighter than this and an empty rail reads as a
	 * drawn element rather than as the absence of one. */
	SDL_SetRenderDrawColor(r, 255, 255, 255, 16);
	SDL_RenderFillRect(r, &track);
	rail_seg(r, &track, (SDL_Rect){ track_x + off, y, seg_w, h },
	         false, step, blend, count, rgb, hue, ctx);
	/* Only while the marker overhangs the far end, which is the only time the
	 * copy has anything to show. On a shelf whose segments tile the track -
	 * eleven systems, where a segment is one step wide - the two are exactly
	 * complementary and the marker crosses the seam without a break. On a long
	 * shelf a segment is many steps wide, so a stub shows at each end for the
	 * length of that one move; that seam is a genuine discontinuity in the
	 * list, and showing where it goes beats teleporting across it. */
	if (off > track_w - seg_w)
		rail_seg(r, &track, (SDL_Rect){ track_x + off - lap, y, seg_w, h },
		         false, step, blend, count, rgb, hue, ctx);
}

void ui_rail_v(SDL_Renderer *r, int x, int top, int bottom, float index, int count,
               unsigned rgb, ui_rail_hue hue, void *ctx)
{
	int w = UI_BAR_H, track_h = bottom - top;
	SDL_Rect track;
	int seg_h, off, lap;
	float o, fl, step, blend;

	if (count <= 1 || track_h <= 0) return;
	seg_h = track_h / count;
	if (seg_h < 18) seg_h = 18;
	o = rail_at(index, count, track_h, seg_h, &fl);
	off = (int)(o + 0.5f);
	lap = (int)(fl + 0.5f);
	step = fl / (float)count;
	blend = rail_blend(index);
	track = (SDL_Rect){ x, top, w, track_h };

	SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
	SDL_SetRenderDrawColor(r, 255, 255, 255, 16);
	SDL_RenderFillRect(r, &track);
	rail_seg(r, &track, (SDL_Rect){ x, top + off, w, seg_h },
	         true, step, blend, count, rgb, hue, ctx);
	if (off > track_h - seg_h)
		rail_seg(r, &track, (SDL_Rect){ x, top + off - lap, w, seg_h },
		         true, step, blend, count, rgb, hue, ctx);
}

void ui_round_rect(SDL_Renderer *r, const SDL_Rect *q, int radius, SDL_Color col)
{
	SDL_RendererInfo info;
	float sx = 1.0f, sy = 1.0f;
	int y;

	if (q->w <= 0 || q->h <= 0) return;
	/* SDL's software renderer - menus over a frozen child - rounds every
	 * scaled rect to whole pixels, so at the H700's 0.625 the one-unit rows
	 * below landed twice on some pixel rows and on none of others: light and
	 * dark lines across a translucent plate (plorpos-7ny.42). There it is
	 * drawn once in panel pixels instead. GL rasterises the rows as they are. */
	SDL_RenderGetScale(r, &sx, &sy);
	if ((sx != 1.0f || sy != 1.0f) && SDL_GetRendererInfo(r, &info) == 0 &&
	    (info.flags & SDL_RENDERER_SOFTWARE)) {
		int x0 = (int)lroundf(q->x * sx), y0 = (int)lroundf(q->y * sy);
		SDL_Rect p = { x0, y0, (int)lroundf((q->x + q->w) * sx) - x0,
		               (int)lroundf((q->y + q->h) * sy) - y0 };

		SDL_RenderSetScale(r, 1.0f, 1.0f);
		ui_round_rect(r, &p, (int)lroundf(radius * sy), col);
		SDL_RenderSetScale(r, sx, sy);
		return;
	}
	if (radius * 2 > q->w) radius = q->w / 2;
	if (radius * 2 > q->h) radius = q->h / 2;
	if (radius < 0) radius = 0;

	SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
	SDL_SetRenderDrawColor(r, col.r, col.g, col.b, col.a);
	SDL_RenderFillRect(r, &(SDL_Rect){ q->x, q->y + radius, q->w, q->h - radius * 2 });
	for (y = 0; y < radius; y++) {
		int dy = radius - y;
		int dx = radius - (int)(sqrt((double)(radius * radius - dy * dy)) + 0.5);
		SDL_RenderFillRect(r, &(SDL_Rect){ q->x + dx, q->y + y, q->w - dx * 2, 1 });
		SDL_RenderFillRect(r, &(SDL_Rect){ q->x + dx, q->y + q->h - 1 - y,
		                                   q->w - dx * 2, 1 });
	}
}

/* The border is the system's color at full strength, not a wash of it. At
 * alpha 110 over a near-black background it read as a darker version of the
 * accent rather than the accent, so a system's identity barely reached the one
 * piece of chrome that frames everything it does. Twelve pixels rather than two
 * for the same reason: at two it was a hairline that the eye resolved as gray.
 *
 * Twelve specifically, matching the save/load frame's `bw`, so the two pieces
 * of accent chrome a player sees are the same weight rather than nearly so. */

void ui_panel(SDL_Renderer *r, const SDL_Rect *q, int radius, unsigned border)
{
	const int bw = UI_PANEL_BORDER;
	SDL_Rect in = { q->x + bw, q->y + bw, q->w - bw * 2, q->h - bw * 2 };

	ui_round_rect(r, q, radius, (SDL_Color){
		(Uint8)(border >> 16), (Uint8)(border >> 8), (Uint8)border, 255 });
	/* Opaque enough that a card title behind it does not ghost through the
	 * list, which at 95% it did. Lifted off the background's own near-black:
	 * at 10,11,16 the panel was a hole in the screen rather than a surface on
	 * it, and every row drawn on it inherited that as looking unlit. */
	ui_round_rect(r, &in, radius - bw, (SDL_Color){ 22, 24, 32, 252 });
}

unsigned ui_mix(unsigned a, unsigned b, float t)
{
	int ar = (a >> 16) & 255, ag = (a >> 8) & 255, ab = a & 255;
	int br = (b >> 16) & 255, bg = (b >> 8) & 255, bb = b & 255;
	int rr = (int)(ar + (br - ar) * t);
	int rg = (int)(ag + (bg - ag) * t);
	int rb = (int)(ab + (bb - ab) * t);
	return ((unsigned)rr << 16) | ((unsigned)rg << 8) | (unsigned)rb;
}

/* ---- the generated card ------------------------------------------------- */

#define CARD_W 512
#define CARD_H 656
#define CARD_RADIUS 22

static void round_corners(SDL_Surface *s, int radius)
{
	int x, y;
	for (y = 0; y < radius; y++) {
		Uint32 *top = (Uint32 *)((Uint8 *)s->pixels + (size_t)y * s->pitch);
		Uint32 *bot = (Uint32 *)((Uint8 *)s->pixels + (size_t)(s->h - 1 - y) * s->pitch);
		for (x = 0; x < radius; x++) {
			int dx = radius - x, dy = radius - y;
			if (dx * dx + dy * dy > radius * radius) {
				top[x] = 0; top[s->w - 1 - x] = 0;
				bot[x] = 0; bot[s->w - 1 - x] = 0;
			}
		}
	}
}

static void blit_line(SDL_Surface *dst, TTF_Font *f, const char *line, int *y,
                      int x)
{
	SDL_Surface *t = TTF_RenderUTF8_Blended(f, line, UI_TEXT);
	if (!t) return;
	SDL_BlitSurface(t, NULL, dst,
	                &(SDL_Rect){ x < 0 ? (dst->w - t->w) / 2 : x, *y, 0, 0 });
	*y += t->h + px(4);
	SDL_FreeSurface(t);
}

/* Break a title across lines that fit the card. `x` is where each line starts,
 * or -1 to center them. The line is built by appending in place and undoing the
 * append when it no longer fits, so there is no second buffer that could
 * truncate the first. Returns the y below the last line, which is where a rule
 * under the title goes. */
static int draw_wrapped(SDL_Surface *dst, TTF_Font *f, const char *title,
                        int box_w, int top_y, int x)
{
	char line[256];
	char word[96];
	const char *p = title;
	size_t len = 0;
	int y = top_y;
	int lines = 0;
	/* Four lines, or as many as the card has room for at a large Header
	 * Size (plorpos-bn9.6): a line cut off at the foot reads as a bug. */
	int most = (dst->h - top_y) / (TTF_FontHeight(f) + px(4));

	if (most > 4) most = 4;
	line[0] = '\0';
	while (*p && lines < most) {
		size_t n = 0, keep;
		int w = 0;

		while (*p == ' ') p++;
		while (*p && *p != ' ' && n + 1 < sizeof word) word[n++] = *p++;
		while (*p && *p != ' ') p++;          /* drop the tail of a huge word */
		word[n] = '\0';
		if (!n) break;

		keep = len;
		if (len + (len ? 1 : 0) + n + 1 > sizeof line) {
			/* the line cannot hold another word at all */
			if (len) { blit_line(dst, f, line, &y, x); lines++; }
			snprintf(line, sizeof line, "%s", word);
			len = n;
			continue;
		}
		if (len) line[len++] = ' ';
		memcpy(line + len, word, n);
		len += n;
		line[len] = '\0';

		TTF_SizeUTF8(f, line, &w, NULL);
		if (w > box_w && keep) {
			line[keep] = '\0';                /* undo the append */
			blit_line(dst, f, line, &y, x);
			lines++;
			snprintf(line, sizeof line, "%s", word);
			len = n;
		}
	}
	if (line[0] && lines < most) blit_line(dst, f, line, &y, x);
	return y;
}

/* The first letter of the title, enormous and barely there, running off the
 * bottom-right corner.
 *
 * It used to sit centered and upright at a third of the way down, which made it
 * the largest thing on the card - and on an alphabetized shelf it is the least
 * distinguishing: Castlevania, Contra and Crystalis sit next to each other and
 * were three identical Cs with the titles that tell them apart set small
 * underneath. Bled off the corner it is what it always was, a texture in the
 * system's color, and the title can have the space. */
static void draw_watermark(SDL_Surface *dst, const char *title, unsigned rgb)
{
	char ch[2] = { 0, 0 };
	const char *p = title;
	SDL_Surface *t;

	while (*p && (unsigned char)*p <= ' ') p++;
	if (!*p) return;
	ch[0] = (*p >= 'a' && *p <= 'z') ? (char)(*p - 32) : *p;
	if ((unsigned char)ch[0] > 127) return;   /* one glyph, and an ASCII one */

	if (!f_mark && font_path_kept[0])
		f_mark = TTF_OpenFont(font_path_kept, px(560));
	if (!f_mark) return;

	t = TTF_RenderUTF8_Blended(f_mark, ch, (SDL_Color){
		(Uint8)(rgb >> 16), (Uint8)(rgb >> 8), (Uint8)rgb, 55 });
	if (!t) return;
	SDL_SetSurfaceBlendMode(t, SDL_BLENDMODE_BLEND);
	/* Deliberately past both edges: what is wanted is the shoulder of the
	 * letter, not the letter. */
	SDL_BlitSurface(t, NULL, dst, &(SDL_Rect){
		dst->w - (int)(t->w * 0.62f), dst->h - (int)(t->h * 0.80f), 0, 0 });
	SDL_FreeSurface(t);
}

/* The card at any size: ui_make_card is a game's, ui_make_cover an album's.
 * One recipe, so an album with no art reads as the same kind of thing as a
 * game with none - except the corners, which an album's does not round: it
 * stands among square sleeves, where a game's stands among cards. */
static SDL_Texture *make_card(SDL_Renderer *r, const char *title, unsigned rgb,
                              int cw, int ch, bool round, int *w, int *h)
{
	/* Baked at the panel's pixels, and every size in here with it: callers
	 * take the card's size as its shape, the same as for box art. */
	SDL_Surface *s = SDL_CreateRGBSurfaceWithFormat(0, cw = px(cw), ch = px(ch),
	                                                32, SDL_PIXELFORMAT_ARGB8888);
	SDL_Texture *t;
	int y;
	if (!s) return NULL;

	/* A vertical gradient, darker at the foot, so a wall of generated cards
	 * still has some depth to it. */
	for (y = 0; y < ch; y++) {
		float k = (float)y / ch;
		Uint8 v = (Uint8)(38 - 18 * k);
		SDL_FillRect(s, &(SDL_Rect){ 0, y, cw, 1 },
		             SDL_MapRGBA(s->format, (Uint8)(v * 0.86f), (Uint8)(v * 0.92f),
		                         (Uint8)(v * 1.20f), 255));
	}

	draw_watermark(s, title, rgb);

	/* The system's color as a band rather than a wash: a generated card
	 * should read as "this system, no art" at a glance in the row. */
	SDL_FillRect(s, &(SDL_Rect){ 0, 0, cw, px(6) },
	             SDL_MapRGBA(s->format, (Uint8)(rgb >> 16), (Uint8)(rgb >> 8),
	                         (Uint8)rgb, 255));

	/* The title at the top and hard left, because that is the edge the eye
	 * runs down when the row is moving. A rule under it rather than across
	 * the card: it is the end of the name, not a divider between halves. */
	if (fonts[UI_F_CARD]) {
		/* Not at the top edge. Started at 76 it left the bottom half of the
		 * card empty for the one-line titles that are most of a shelf, and the
		 * bleed does not fill it - the face darkens toward the foot and takes
		 * the letter's tail with it. Four lines still fit below this. */
		int y = draw_wrapped(s, fonts[UI_F_CARD], title, cw - px(96),
		                     (int)(ch * 0.38f), px(48));

		SDL_FillRect(s, &(SDL_Rect){ px(48), y + px(12), px(90), px(3) },
		             SDL_MapRGBA(s->format, (Uint8)(rgb >> 16),
		                         (Uint8)(rgb >> 8), (Uint8)rgb, 220));
	}

	if (round) round_corners(s, px(CARD_RADIUS));
	t = SDL_CreateTextureFromSurface(r, s);
	SDL_FreeSurface(s);
	if (t) { *w = cw; *h = ch; SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND); }
	return t;
}

#if defined(PLATFORM_ANDROID)
void ui_app_card(SDL_Surface **s, unsigned rgb)
{
	int cw = px(CARD_W), ch = px(CARD_H), side = cw * 56 / 100, w, h, y;
	SDL_Surface *card = SDL_CreateRGBSurfaceWithFormat(0, cw, ch, 32, SDL_PIXELFORMAT_ARGB8888);
	SDL_Surface *in = SDL_ConvertSurfaceFormat(*s, SDL_PIXELFORMAT_ARGB8888, 0), *icon = NULL;

	if (card && in && in->w > 0 && in->h > 0) {
		w = in->w >= in->h ? side : side * in->w / in->h;
		h = in->h >= in->w ? side : side * in->h / in->w;
		icon = SDL_CreateRGBSurfaceWithFormat(0, w > 0 ? w : 1, h > 0 ? h : 1, 32, SDL_PIXELFORMAT_ARGB8888);
	}
	if (icon) {
		for (y = 0; y < ch; y++) {     /* make_card's face */
			Uint8 v = (Uint8)(38 - 18 * (float)y / ch);

			SDL_FillRect(card, &(SDL_Rect){ 0, y, cw, 1 },
			             SDL_MapRGBA(card->format, (Uint8)(v * 0.86f), (Uint8)(v * 0.92f),
			                         (Uint8)(v * 1.20f), 255));
		}
		SDL_FillRect(card, &(SDL_Rect){ 0, 0, cw, px(6) },
		             SDL_MapRGBA(card->format, (Uint8)(rgb >> 16), (Uint8)(rgb >> 8), (Uint8)rgb, 255));
		SDL_SetSurfaceBlendMode(in, SDL_BLENDMODE_NONE);
		SDL_SoftStretchLinear(in, NULL, icon, NULL);
		SDL_SetSurfaceBlendMode(icon, SDL_BLENDMODE_BLEND);
		SDL_BlitSurface(icon, NULL, card, &(SDL_Rect){ (cw - icon->w) / 2, (ch - icon->h) / 2, 0, 0 });
		round_corners(card, px(CARD_RADIUS));
		SDL_FreeSurface(*s);
		*s = card;
		card = NULL;
	}
	SDL_FreeSurface(icon);
	SDL_FreeSurface(in);
	SDL_FreeSurface(card);
}
#endif

SDL_Texture *ui_make_card(SDL_Renderer *r, const char *title, unsigned rgb,
                          int *w, int *h)
{
	return make_card(r, title, rgb, CARD_W, CARD_H, true, w, h);
}

SDL_Texture *ui_make_cover(SDL_Renderer *r, const char *title, unsigned rgb,
                           int *w, int *h)
{
	return make_card(r, title, rgb, CARD_W, CARD_W, false, w, h);
}


/* ---- the play modes' marks ---------------------------------------------- */

/* Each mark is a few strokes and a few arrowheads in a unit square, y down,
 * rendered into a white texture with 4x4 supersampling - which is the whole of
 * the antialiasing - and tinted when drawn. Strokes are segments with round
 * ends; a curve is a few of them. */

typedef struct { float x0, y0, x1, y1; } g_seg;
typedef struct { float ax, ay, bx, by, cx, cy; } g_tri;

#define G_W   0.055f            /* half a stroke */
#define G_MAX 24

typedef struct {
	g_seg seg[G_MAX];
	g_tri tri[4];
	int   nseg, ntri;
	float w[G_MAX];              /* each stroke's half width */
} g_shape;

static void g_line(g_shape *s, float x0, float y0, float x1, float y1, float w)
{
	if (s->nseg == G_MAX) return;
	s->w[s->nseg] = w;
	s->seg[s->nseg++] = (g_seg){ x0, y0, x1, y1 };
}

/* A quarter of a circle as six strokes, from angle a0 to a1 (radians, y down). */
static void g_arc(g_shape *s, float cx, float cy, float r, float a0, float a1)
{
	int i;

	for (i = 0; i < 6; i++) {
		float t0 = a0 + (a1 - a0) * (float)i / 6.0f;
		float t1 = a0 + (a1 - a0) * (float)(i + 1) / 6.0f;

		g_line(s, cx + r * cosf(t0), cy + r * sinf(t0),
		       cx + r * cosf(t1), cy + r * sinf(t1), G_W);
	}
}

/* An arrowhead with its tip at (tx, ty), pointing along (dx, dy), a unit
 * vector. */
static void g_head(g_shape *s, float tx, float ty, float dx, float dy)
{
	float bx = tx - dx * 0.17f, by = ty - dy * 0.17f;
	float px = -dy * 0.13f, py = dx * 0.13f;

	if (s->ntri == 4) return;
	s->tri[s->ntri++] = (g_tri){ tx, ty, bx + px, by + py, bx - px, by - py };
}

static void g_build(ui_glyph g, g_shape *s)
{
	const float pi = 3.14159265f;

	memset(s, 0, sizeof *s);
	if (g == UI_GLYPH_LOCK) {
		/* A padlock: the shackle, a half circle on two legs, over a body
		 * filled with wide strokes whose round ends round its corners.
		 * Close enough together that the sides come out straight. */
		float y;

		g_arc(s, 0.50f, 0.34f, 0.17f, pi, 1.5f * pi);
		g_arc(s, 0.50f, 0.34f, 0.17f, 1.5f * pi, 2.0f * pi);
		g_line(s, 0.33f, 0.34f, 0.33f, 0.48f, G_W);
		g_line(s, 0.67f, 0.34f, 0.67f, 0.48f, G_W);
		for (y = 0.56f; y < 0.77f; y += 0.05f)
			g_line(s, 0.32f, y, 0.68f, y, 0.10f);
		return;
	}
	if (g == UI_GLYPH_SHUFFLE) {
		/* Two paths that cross, both arriving on the right. */
		g_line(s, 0.10f, 0.32f, 0.30f, 0.32f, G_W);
		g_line(s, 0.30f, 0.32f, 0.60f, 0.68f, G_W);
		g_line(s, 0.60f, 0.68f, 0.72f, 0.68f, G_W);
		g_head(s, 0.89f, 0.68f, 1.0f, 0.0f);
		g_line(s, 0.10f, 0.68f, 0.30f, 0.68f, G_W);
		g_line(s, 0.30f, 0.68f, 0.60f, 0.32f, G_W);
		g_line(s, 0.60f, 0.32f, 0.72f, 0.32f, G_W);
		g_head(s, 0.89f, 0.32f, 1.0f, 0.0f);
		return;
	}
	/* The loop: two arrows chasing each other round a rounded rectangle, one
	 * up the left and along the top, one down the right and along the
	 * bottom. */
	g_line(s, 0.12f, 0.60f, 0.12f, 0.42f, G_W);
	g_arc(s, 0.30f, 0.42f, 0.18f, pi, 1.5f * pi);
	g_line(s, 0.30f, 0.24f, 0.68f, 0.24f, G_W);
	g_head(s, 0.86f, 0.24f, 1.0f, 0.0f);
	g_line(s, 0.88f, 0.40f, 0.88f, 0.58f, G_W);
	g_arc(s, 0.70f, 0.58f, 0.18f, 0.0f, 0.5f * pi);
	g_line(s, 0.70f, 0.76f, 0.32f, 0.76f, G_W);
	g_head(s, 0.14f, 0.76f, -1.0f, 0.0f);
	if (g == UI_GLYPH_REPEAT_ONE) {
		/* A 1 in the middle, lighter than the loop and clear of it. */
		g_line(s, 0.50f, 0.38f, 0.50f, 0.62f, 0.04f);
		g_line(s, 0.50f, 0.38f, 0.445f, 0.43f, 0.04f);
	}
}

static int g_inside(const g_shape *s, float x, float y)
{
	int i;

	for (i = 0; i < s->nseg; i++) {
		const g_seg *g = &s->seg[i];
		float vx = g->x1 - g->x0, vy = g->y1 - g->y0;
		float len2 = vx * vx + vy * vy;
		float t = len2 > 0 ? ((x - g->x0) * vx + (y - g->y0) * vy) / len2 : 0;
		float dx, dy;

		if (t < 0) t = 0;
		if (t > 1) t = 1;
		dx = x - (g->x0 + t * vx);
		dy = y - (g->y0 + t * vy);
		if (dx * dx + dy * dy <= s->w[i] * s->w[i]) return 1;
	}
	for (i = 0; i < s->ntri; i++) {
		const g_tri *t = &s->tri[i];
		float d1 = (x - t->bx) * (t->ay - t->by) - (t->ax - t->bx) * (y - t->by);
		float d2 = (x - t->cx) * (t->by - t->cy) - (t->bx - t->cx) * (y - t->cy);
		float d3 = (x - t->ax) * (t->cy - t->ay) - (t->cx - t->ax) * (y - t->ay);
		int neg = d1 < 0 || d2 < 0 || d3 < 0, pos = d1 > 0 || d2 > 0 || d3 > 0;

		if (!(neg && pos)) return 1;
	}
	return 0;
}

static SDL_Texture *g_render(SDL_Renderer *r, ui_glyph g, int size)
{
	SDL_Surface *s = SDL_CreateRGBSurfaceWithFormat(0, size, size, 32,
	                                                SDL_PIXELFORMAT_ARGB8888);
	SDL_Texture *t;
	g_shape shape;
	int x, y, i, j;

	if (!s) return NULL;
	g_build(g, &shape);
	for (y = 0; y < size; y++) {
		Uint32 *row = (Uint32 *)((Uint8 *)s->pixels + (size_t)y * s->pitch);

		for (x = 0; x < size; x++) {
			int hit = 0;

			for (j = 0; j < 4; j++)
				for (i = 0; i < 4; i++)
					hit += g_inside(&shape, ((float)x + ((float)i + 0.5f) / 4.0f) / (float)size,
					                ((float)y + ((float)j + 0.5f) / 4.0f) / (float)size);
			row[x] = (Uint32)(hit * 255 / 16) << 24 | 0x00FFFFFFu;
		}
	}
	t = SDL_CreateTextureFromSurface(r, s);
	SDL_FreeSurface(s);
	if (t) SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND);
	return t;
}

/* A handful of (mark, size) pairs is all a screen asks for. */

static void glyphs_free(void)
{
	int i;

	for (i = 0; i < GLYPH_CACHE; i++)
		if (rc->glyphs[i].tex) { SDL_DestroyTexture(rc->glyphs[i].tex); rc->glyphs[i].tex = NULL; }
}

void ui_glyph_draw(SDL_Renderer *r, ui_glyph g, int cx, int cy, int size,
                   SDL_Color col)
{
	SDL_Texture *t = NULL;
	int i, free_slot = -1, unit = size;

	if (g < 0 || g >= UI_GLYPH_COUNT || size <= 0) return;
	size = px(size);   /* the cache and the raster are in pixels */
	rc_use(r);
	for (i = 0; i < GLYPH_CACHE; i++) {
		if (rc->glyphs[i].tex && rc->glyphs[i].g == g && rc->glyphs[i].size == size) {
			t = rc->glyphs[i].tex;
			break;
		}
		if (!rc->glyphs[i].tex && free_slot < 0) free_slot = i;
	}
	if (!t) {
		if (free_slot < 0) { glyphs_free(); free_slot = 0; }
		t = g_render(r, g, size);
		if (!t) return;
		if (ts != 1.0f) SDL_SetTextureScaleMode(t, SDL_ScaleModeNearest);
		rc->glyphs[free_slot].g = g;
		rc->glyphs[free_slot].size = size;
		rc->glyphs[free_slot].tex = t;
	}
	SDL_SetTextureColorMod(t, col.r, col.g, col.b);
	SDL_SetTextureAlphaMod(t, col.a);
	if (ts == 1.0f) {
		SDL_RenderCopy(r, t, NULL, &(SDL_Rect){ cx - size / 2, cy - size / 2, size, size });
		return;
	}
	SDL_RenderCopyF(r, t, NULL, &(SDL_FRect){ snap(cx - unit / 2.0f),
		snap(cy - unit / 2.0f), size / ts, size / ts });
}

/* ---- touch targets (plorpos-3yv.23) -------------------------------------- */

#ifdef UI_TOUCH
#define HIT_MAX 64

typedef struct { SDL_Rect r; int button, n; bool id, act;   /* id: n is an id */
#ifdef UI_VSCROLL
	bool row;                                       /* n is a list's row */
#endif
} ui_target;
typedef struct {
	ui_target t[HIT_MAX];
	int       n;
	bool      modal;
	SDL_Rect  panel;
} ui_targets;
/* The frame being drawn, and the one on the screen. */
/* Two sets: the primary's screen, and the RG DS's secondary when it shows a
 * list of its own beside the primary's (the queue, plorpos-rgds.18.3.4).
 * ui_hit_set picks the one that drawing records into and taps are found in. */
static ui_targets hits_draw[2], hits_shown[2];
static int hit_set;
#define hit_draw  hits_draw[hit_set]
#define hit_shown hits_shown[hit_set]

void ui_hit_set(int k) { hit_set = k ? 1 : 0; }

void ui_hit(const SDL_Rect *r, int button, int n)
{
	if (hit_draw.n < HIT_MAX) hit_draw.t[hit_draw.n++] = (ui_target){ *r, button, n, false, false };
}

void ui_hit_act(const SDL_Rect *r, int button, int n)
{
	if (hit_draw.n < HIT_MAX) hit_draw.t[hit_draw.n++] = (ui_target){ *r, button, n, false, true };
}

void ui_hit_id(const SDL_Rect *r, int id)
{
	if (hit_draw.n < HIT_MAX) hit_draw.t[hit_draw.n++] = (ui_target){ *r, 0, id, true, false };
}

#ifdef UI_VSCROLL
void ui_hit_row(const SDL_Rect *r, int i, bool selected, bool act)
{
	if (r->h > 0 && hit_draw.n < HIT_MAX)
		hit_draw.t[hit_draw.n++] = (ui_target){ .r = *r, .button = selected, .n = i, .act = act, .row = true };
}

static int hit_row = -1;
void ui_hit_row_give(int i) { hit_row = i; }
int  ui_hit_row_take(void) { int i = hit_row; hit_row = -1; return i; }
#endif

void ui_hit_clear(void)
{
	hit_draw.n = 0;
	hit_draw.modal = false;
}

static int hit_given = -1;

void ui_hit_give(int id) { hit_given = id; }

int ui_hit_take(void)
{
	int id = hit_given;

	hit_given = -1;
	return id;
}

void ui_hit_modal(const SDL_Rect *panel)
{
	hit_draw.n = 0;
	hit_draw.modal = true;
	hit_draw.panel = *panel;
}

void ui_hit_frame(void)
{
	hit_shown = hit_draw;
	hit_draw.n = 0;
	hit_draw.modal = false;
}

ui_hit_kind ui_hit_find(int x, int y, int *button, int *n, bool *act)
{
	SDL_Point p = { x, y };
	int i;

	/* Last recorded is drawn on top. */
	for (i = hit_shown.n - 1; i >= 0; i--)
		if (SDL_PointInRect(&p, &hit_shown.t[i].r)) {
			*button = hit_shown.t[i].button;
			*n = hit_shown.t[i].n;
			*act = hit_shown.t[i].act;
#ifdef UI_VSCROLL
			if (hit_shown.t[i].row) return UI_HIT_ROW;
#endif
			return hit_shown.t[i].id ? UI_HIT_ID : UI_HIT_ITEM;
		}
	if (hit_shown.modal)
		return SDL_PointInRect(&p, &hit_shown.panel) ? UI_HIT_NONE : UI_HIT_OUTSIDE;
	return hit_shown.n > 0 ? UI_HIT_NONE : UI_HIT_UNMAPPED;
}
#endif

/* A face button as a chip and what it does beside it: the keyboard's hint
 * bar, and the lists' help footer (plorpos-era). */
void ui_hint(SDL_Renderer *r, int x, int y, const char *btn,
                      const char *label)
{
	TTF_Font *fm = ui_font(UI_F_META);
	int bw = ui_text_width(fm, btn = ab_text(btn));
	/* The chip was sized to the LINE SKIP and the glyph drawn from the em
	 * box's top, so all of the unused descender depth landed below the text
	 * and every button sat high in its own box. These labels are A, B, X, Y,
	 * L/R, START, MENU - nothing in them descends at all, so the gap was pure
	 * and visible.
	 *
	 * Height from the em box, and the ink centered in it the way menu_draw
	 * centers its rows. Descent is negative, so half of it subtracted moves
	 * the line down onto the middle of the chip. */
	int fh = fm ? ui_font_box(fm) : ui_font_line(UI_F_META);
	int ink = fm ? -ui_font_descent(fm) / 2 : 0;
	int padv = 3;
	SDL_Rect chip = { x, y - padv, bw + 14, fh + padv * 2 };

	ui_round_rect(r, &chip, 6, (SDL_Color){ 52, 56, 70, 255 });
	ui_text(r, fm, btn, x + 7, y + ink, -1, UI_TEXT_SOFT);
	ui_text(r, fm, label, x + chip.w + 6, y + ink, -1, UI_TEXT_DIM);
}

int ui_hint_width(const char *btn, const char *label)
{
	TTF_Font *fm = ui_font(UI_F_META);
	return ui_text_width(fm, ab_text(btn)) + 14 + 6 + ui_text_width(fm, label) + 18;
}
