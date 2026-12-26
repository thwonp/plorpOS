/* SPDX-License-Identifier: MIT */
/* Button Mapping. See btnmap.h. */
#include <stdio.h>
#include <string.h>

#include "btnmap.h"

const char *const BM_SRC[BM_SRC_N] = { "a", "b", "x", "y", "l1", "r1", "l2", "r2" };
const char *const BM_SRC_LABEL[BM_SRC_N] = { "A", "B", "X", "Y", "L1", "R1", "L2", "R2" };

/* Labels and targets read from each core's input descriptors (2026-10-30):
 * PicoDrive Y=A B=B A=C L=X X=Y R=Z and Button 1 = B on the Master System;
 * beetle-pce-fast A=I B=II; mednafen_ngp B=A A=B; fake08 B=O A=X; FBNeo's
 * Neo Geo on the plain joypad Diatom sets (its classic layout, every game)
 * B=A A=B Y=C X=D;
 * arqATR 1.3 (2026-12-26, its libretro.c) on the 2600 B=fire, A=fire too (a Genesis pad's second
 * button), L/R=difficulty L2=colour; on the 7800 B=left A=right X=Pause L/R=difficulty;
 * pcsx_rearmed the usual RetroPad-as-DualShock;
 * Yabanjin (2026-12-15, its libretro.c) B=A A=B R=C Y=X X=Y L=Z L2=L R2=R;
 * arqN64 1.7 (2026-12-17, its libretro.c) B=A Y=B A=C-Down X=C-Left L2=Z L=L R=R;
 * Flycastrophe (2026-12-16, its libretro.cpp) B=A A=B Y=X X=Y, L2/R2 the triggers;
 * PPSSPP (2026-12-16, its libretro.cpp) B=Cross A=Circle Y=Square X=Triangle L=L R=R. */
static const bm_row GENERIC[] = { { "A", "a" }, { "B", "b" }, { "X", "x" }, { "Y", "y" },
	{ "L1", "l1" }, { "R1", "r1" }, { "L2", "l2" }, { "R2", "r2" } };
static const bm_row SNES[]  = { { "A", "a" }, { "B", "b" }, { "X", "x" }, { "Y", "y" },
	{ "L", "l1" }, { "R", "r1" } };
static const bm_row TWO[]   = { { "A", "a" }, { "B", "b" } };
static const bm_row GBA[]   = { { "A", "a" }, { "B", "b" }, { "L", "l1" }, { "R", "r1" } };
static const bm_row SMS[]   = { { "1", "b" }, { "2", "a" } };
static const bm_row MD[]    = { { "A", "y" }, { "B", "b" }, { "C", "a" },
	{ "X", "l1" }, { "Y", "x" }, { "Z", "r1" } };
static const bm_row A2600[] = { { "Fire", "b" }, { "Fire 2", "a" }, { "Left Difficulty", "l1" },
	{ "Right Difficulty", "r1" }, { "Color / B&W", "l2" } };
static const bm_row A7800[] = { { "Left Button", "b" }, { "Right Button", "a" }, { "Pause", "x" },
	{ "Left Difficulty", "l1" }, { "Right Difficulty", "r1" } };
static const bm_row PCE[]   = { { "I", "a" }, { "II", "b" } };
static const bm_row NGP[]   = { { "A", "b" }, { "B", "a" } };
static const bm_row NEOGEO[] = { { "A", "b" }, { "B", "a" }, { "C", "y" }, { "D", "x" } };
static const bm_row PICO8[] = { { "O", "b" }, { "X", "a" } };
static const bm_row SATURN[] = { { "A", "b" }, { "B", "a" }, { "C", "r1" },
	{ "X", "y" }, { "Y", "x" }, { "Z", "l1" }, { "L", "l2" }, { "R", "r2" } };
static const bm_row N64[]   = { { "A", "b" }, { "B", "y" }, { "C-Down", "a" }, { "C-Left", "x" },
	{ "Z", "l2" }, { "L", "l1" }, { "R", "r1" } };
static const bm_row DC[] = { { "A", "b" }, { "B", "a" }, { "X", "y" }, { "Y", "x" },
	{ "L", "l2" }, { "R", "r2" } };
static const bm_row PS[]    = { { "Cross", "b" }, { "Circle", "a" }, { "Square", "y" },
	{ "Triangle", "x" }, { "L1", "l1" }, { "R1", "r1" }, { "L2", "l2" }, { "R2", "r2" } };
static const bm_row PSP[]   = { { "Cross", "b" }, { "Circle", "a" }, { "Square", "y" },
	{ "Triangle", "x" }, { "L", "l1" }, { "R", "r1" } };

#define ROWS(t) t, (int)(sizeof t / sizeof t[0])
static const struct { const char *tag; const bm_row *rows; int n; } SYSTEMS[] = {
	{ "A2600", ROWS(A2600) }, { "A7800", ROWS(A7800) },
	{ "NES", ROWS(TWO) }, { "GB", ROWS(TWO) }, { "GBC", ROWS(TWO) },
	{ "GBA", ROWS(GBA) }, { "SFC", ROWS(SNES) }, { "NDS", ROWS(SNES) },
	{ "SMS", ROWS(SMS) }, { "GG", ROWS(SMS) },
	{ "MD", ROWS(MD) }, { "SEGACD", ROWS(MD) }, { "32X", ROWS(MD) },
	{ "PCE", ROWS(PCE) }, { "NGP", ROWS(NGP) }, { "NGPC", ROWS(NGP) },
	{ "NEOGEO", ROWS(NEOGEO) }, { "PICO8", ROWS(PICO8) }, { "PS", ROWS(PS) },
	{ "SATURN", ROWS(SATURN) }, { "N64", ROWS(N64) }, { "DC", ROWS(DC) }, { "PSP", ROWS(PSP) },
};

int bm_rows(const char *tag, const bm_row **rows)
{
	size_t i;

	for (i = 0; tag && i < sizeof SYSTEMS / sizeof SYSTEMS[0]; i++)
		if (!strcmp(SYSTEMS[i].tag, tag)) {
			*rows = SYSTEMS[i].rows;
			return SYSTEMS[i].n;
		}
	*rows = GENERIC;
	return (int)(sizeof GENERIC / sizeof GENERIC[0]);
}

int bm_src_index(const char *name)
{
	int i;

	for (i = 0; i < BM_SRC_N; i++)
		if (!strcmp(BM_SRC[i], name)) return i;
	return -1;
}

void bm_parse(const char *tag, const char *spec, int src_for_row[BM_ROWS_MAX])
{
	const bm_row *rows;
	int n = bm_rows(tag, &rows), r;
	char buf[160], *save = NULL, *tok;

	for (r = 0; r < n; r++) src_for_row[r] = bm_src_index(rows[r].target);
	if (!spec || !*spec) return;

	/* A spec names every row; a row it leaves out (a table that grew) keeps
	 * its default, and an unknown pair is skipped rather than failing the
	 * rest. */
	snprintf(buf, sizeof buf, "%s", spec);
	for (tok = strtok_r(buf, ",", &save); tok; tok = strtok_r(NULL, ",", &save)) {
		char *c = strchr(tok, ':');
		if (!c) continue;
		*c = '\0';
		for (r = 0; r < n; r++)
			if (!strcmp(rows[r].target, tok))
				src_for_row[r] = strcmp(c + 1, "-") ? bm_src_index(c + 1) : -1;
	}
}

void bm_serialize(const char *tag, const int src_for_row[BM_ROWS_MAX],
                  char *out, size_t n)
{
	const bm_row *rows;
	int nr = bm_rows(tag, &rows), r;
	size_t k = 0;
	int dflt = 1;

	for (r = 0; r < nr; r++)
		if (src_for_row[r] != bm_src_index(rows[r].target)) dflt = 0;
	out[0] = '\0';
	if (dflt) return;
	for (r = 0; r < nr && k < n; r++)
		k += (size_t)snprintf(out + k, n - k, "%s%s:%s", r ? "," : "", rows[r].target,
		                      src_for_row[r] < 0 ? "-" : BM_SRC[src_for_row[r]]);
}

const char *bm_target(const char *tag, const char *spec, int src)
{
	const bm_row *rows;
	int n = bm_rows(tag, &rows), r, held[BM_ROWS_MAX];

	bm_parse(tag, spec, held);
	for (r = 0; r < n; r++)
		if (held[r] == src) return rows[r].target;
	for (r = 0; r < n; r++)
		if (!strcmp(rows[r].target, BM_SRC[src])) return "none";
	return BM_SRC[src];
}

void bm_turbo_parse(const char *v, int turbo[BM_SRC_N])
{
	char buf[96], *save = NULL, *tok;

	memset(turbo, 0, BM_SRC_N * sizeof *turbo);
	snprintf(buf, sizeof buf, "%s", v ? v : "");
	for (tok = strtok_r(buf, ",", &save); tok; tok = strtok_r(NULL, ",", &save)) {
		char *c = strchr(tok, ':');
		int h, t;

		if (!c) continue;
		*c = '\0';
		h = bm_src_index(tok);
		t = bm_src_index(c + 1);
		if (h >= 0 && t >= 0) turbo[h] = t + 1;
	}
}

int bm_turbo_format(const int turbo[BM_SRC_N], char *out, size_t n)
{
	size_t len = 0;
	int i, k = 0;

	if (!n) return 0;
	out[0] = '\0';
	for (i = 0; i < BM_SRC_N; i++)
		if (turbo[i] > 0 && turbo[i] <= BM_SRC_N && len < n) {
			len += (size_t)snprintf(out + len, n - len, "%s%s:%s", k ? "," : "",
			                        BM_SRC[i], BM_SRC[turbo[i] - 1]);
			k++;
		}
	return k;
}
