/* SPDX-License-Identifier: MIT */
/* res/RELEASE-NOTES.txt (plorpos-mjqs) as main.c's whats_new() lays it out: each note wrapped on its own to
 * menu_std_width, then paged by menu_notes_fit() - 2 with rn_pages (a note stays whole on its page). Measured with SDL_ttf and the shipped menu faces at the
 * sizes ui.c opens them, for every port's screen (the smallest panels first). Fails if the longest device's
 * text needs more than MAX_PAGES pages (two more for the alternate faces, UI Settings > Font), or a line is wider than its room. Same arithmetic as main.c
 * (menu_pad, menu_notes_fit, menu_std_width); keep them together. */
#include "../src/relnotes.h"
#include "../src/textwrap.h"

#include <SDL_ttf.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#define MAX_PAGES 3

static const struct { const char *name, *plat; int w, h; float size; } PORTS[] = {
	{ "rg28xx/35xx h",         "h700",   640, 480, 0.90f },   /* the smallest layout: 4:3, 90 % type */
	{ "rg28xx portrait",       "h700",   480, 640, 0.90f },
	{ "zero 28",               "zero28", 640, 480, 0.90f },
	{ "rg ds",                 "rgds",   640, 480, 0.90f },
	{ "gkd",                   "gkd",    640, 480, 1.00f },
	{ "gkd basedos",           "gkdb",   640, 480, 1.00f },
	{ "rg sp/34xx sp",         "h700",   720, 480, 1.00f },
	{ "brick",                 "brick", 1024, 768, 1.00f },
	{ "brick pro",             "brick", 1024, 768, 0.80f },
	{ "zero 40",               "zero40", 480, 800, 1.00f },
	{ "rotate",                "rotate", 720, 720, 0.90f },
	{ "miyoo flip",            "flip",   752, 560, 1.00f },
};
static const struct { const char *file; float scale; } FACES[] = {
	{ "menu.ttf", 0.98f }, { "josefin.ttf", 1.00f }, { "lato.ttf", 1.03f }, { "jp.ttf", 0.96f },
};
static float g_ts;
static int width(void *font, const char *s)
{
	int w = 0;

	TTF_SizeUTF8((TTF_Font *)font, s, &w, NULL);
	return (int)ceilf(w / g_ts);
}
static int units(int v) { return (int)lroundf(v / g_ts); }
static TTF_Font *open_face(const char *file, float pt)
{
	char path[64];

	snprintf(path, sizeof path, "res/fonts/%s", file);
	return TTF_OpenFont(path, (int)(pt + 0.5f));
}

int main(void)
{
	int fail = 0, worst = 0;

	if (TTF_Init() != 0) { fprintf(stderr, "TTF_Init: %s\n", TTF_GetError()); return 1; }
	for (size_t p = 0; p < sizeof PORTS / sizeof *PORTS; p++) {
		float ts = (float)PORTS[p].w / 1024 < (float)PORTS[p].h / 768 ? (float)PORTS[p].w / 1024
		                                                              : (float)PORTS[p].h / 768;
		char text[RN_MAX];
		int W, H;

		if (PORTS[p].h > PORTS[p].w) ts = (float)PORTS[p].w / 768;
		g_ts = ts;
		W = (int)(PORTS[p].w / ts);
		H = (int)(PORTS[p].h / ts);
		if (!rn_load("res/RELEASE-NOTES.txt", PORTS[p].plat, text, sizeof text)) {
			printf("!! %s: no notes\n", PORTS[p].name);
			fail++;
			continue;
		}
		for (size_t f = 0; f < sizeof FACES / sizeof *FACES; f++) {
			TTF_Font *menu = open_face(FACES[f].file, 32.0f * 1.15f * 1.34f * FACES[f].scale * PORTS[p].size * ts);
			TTF_Font *label = open_face("head.ttf", 32.0f * 1.15f * 1.50f * PORTS[p].size * ts);
			int nl[24], nn = 0, starts[64], row_h, pad, head_h, note_h, avail, per, room, rows = 0, pages, bad = 0;
			const char *s;

			if (!menu || !label) { fprintf(stderr, "font: %s\n", TTF_GetError()); return 1; }
			row_h = units(TTF_FontLineSkip(menu)) * 3 / 2;
			pad = row_h * 3 / 4;
			head_h = units(TTF_FontLineSkip(label)) + pad;
			note_h = units(TTF_FontHeight(menu)) + pad / 3;
			avail = H - 24 * 2 - (head_h + pad / 2) - pad;
			per = (note_h > 0 && avail > note_h ? avail / note_h : 1) - 2;
			if (per < 3) per = 3;
			room = 800 - pad * 2;
			if (room > W - 48 - pad * 2) room = W - 48 - pad * 2;
			for (s = text; *s && nn < 24; ) {
				size_t len = strcspn(s, "\n");
				char one[512], lines[8][TEXTWRAP_LINE];
				int k;

				snprintf(one, sizeof one, "%.*s", (int)len, s);
				s += len + (s[len] ? 1 : 0);
				k = text_wrap(one, room, width, menu, lines, 8);
				for (int l = 0; l < k; l++) bad += width(menu, lines[l]) > room;
				rows += k;
				nl[nn++] = k;
			}
			pages = rn_pages(nl, nn, per, starts, 64);
			if (pages > worst) worst = pages;
			if (f == 0) printf("  %-18s %-7s room %4d  %d notes, %2d rows, %d per page = %d pages\n", PORTS[p].name,
			                   PORTS[p].plat, room, nn, rows, per, pages);
			if (pages > (f == 0 ? MAX_PAGES : MAX_PAGES + 2) || bad) {
				printf("!! %s %s: %d pages, %d lines over\n", PORTS[p].name, FACES[f].file, pages, bad);
				fail++;
			}
			TTF_CloseFont(menu);
			TTF_CloseFont(label);
		}
	}
	TTF_Quit();
	if (fail) { printf("relnotes-pages: %d FAILED\n", fail); return 1; }
	printf("relnotes-pages: ok, at most %d pages (limit %d)\n", worst, MAX_PAGES);
	return 0;
}
