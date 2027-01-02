/* SPDX-License-Identifier: MIT */
/* Does the in-game Palette list send what mgba takes?
 *
 * Links src/gbpal.c and NOT SDL. A value mgba does not declare is not an
 * error anywhere - the core keeps its own default and the row looks broken -
 * so every value is checked against the list the shipped core printed:
 * `diatom --list-options` with mgba_libretro.so (mGBA 0.11.0) on the GKD,
 * 2026-10-03.
 */
#include "../src/gbpal.h"

#include <stdio.h>
#include <string.h>

static int fails;

static void ck(int cond, const char *what)
{
	printf("  %s %s\n", cond ? "ok  " : "FAIL", what);
	if (!cond) fails++;
}

static const char *const MGBA[] = {
	"Grayscale", "DMG Green", "GB Pocket", "GB Light",
	"GBC Brown ↑", "GBC Red ↑A", "GBC Dark Brown ↑B", "GBC Pale Yellow ↓",
	"GBC Orange ↓A", "GBC Yellow ↓B", "GBC Blue ←", "GBC Dark Blue ←A",
	"GBC Gray ←B", "GBC Green →", "GBC Dark Green →A", "GBC Reverse →B",
};

/* The values libretro-fceumm e0f3086 (the Flip's build) declares for
 * fceumm_palette. The prebuilt core the other ports ship has every one of
 * them as a string. */
static const char *const FCEUMM[] = {
	"default", "asqrealc", "restored-wii-vc", "wii-vc", "rgb", "yuv-v3", "unsaturated-final",
	"sony-cxa2025as-us", "pal", "bmf-final2", "bmf-final3", "smooth-fbx", "composite-direct-fbx",
	"pvm-style-d93-fbx", "ntsc-hardware-fbx", "nes-classic-fbx-fs", "nescap", "wavebeam",
	"digital-prime-fbx", "magnum-fbx", "smooth-v2-fbx", "nes-classic-fbx", "royaltea", "mugicha",
};

/* Each core's color correction option as the shipped cores declare it: the
 * key, then every value (2.1, read from the .so files' option tables). */
static const struct { const char *tag, *core, *key, *vals[5]; } CC[] = {
	{ "GBC", "gambatte",      "gambatte_gbc_color_correction", { "GBC only", "always", "disabled" } },
	{ "GBA", "gpsp",          "gpsp_color_correction",         { "enabled", "disabled" } },
	{ "GB",  "armgba",        "arq_gba_gb_color_correction",   { "disabled", "enabled" } },
	{ "GBC", "armgba",        "arq_gba_gb_color_correction",   { "disabled", "enabled" } },
	{ "GBA", "armgba",        "arq_gba_color_correction",      { "disabled", "enabled" } },
	{ "GBA", "pokedaisy_gba", "arq_gba_color_correction",      { "disabled", "enabled" } },
	{ "GBC", "mgba",          "mgba_color_correction",         { "OFF", "GBA", "GBC", "Auto" } },
};

static int declared(const char *v)
{
	size_t i;

	for (i = 0; i < sizeof MGBA / sizeof MGBA[0]; i++)
		if (!strcmp(MGBA[i], v)) return 1;
	return 0;
}

/* Each core's frame blending option, as declared by the cores that ship (read from the .so files, 2.1.3). */
static const struct { const char *core, *key, *vals[6]; } FB[] = {
	{ "gambatte", "gambatte_mix_frames",      { "disabled", "mix", "lcd_ghosting", "lcd_ghosting_fast" } },
	{ "gpsp",     "gpsp_frame_mixing",        { "disabled", "enabled" } },
	{ "mgba",     "mgba_interframe_blending", { "OFF", "mix", "mix_smart", "lcd_ghosting", "lcd_ghosting_fast" } },
	{ "armgba",   "arq_gba_lcd_ghosting",     { "disabled", "25", "half", "75", "enabled" } },
};

int main(void)
{
	char p[64], c[64], what[128];
	int i, j, dup = 0;

	printf("lookup:\n");
	ck(gbpal_find(NULL) == 0 && gbpal_find("") == 0, "nothing is Auto");
	ck(gbpal_find("SGB 2-F") == 0, "a label not listed is Auto");
	ck(!strcmp(gbpal_label(0), "Auto"), "Auto leads");
	ck(!strcmp(gbpal_label(GBPAL_COUNT), "Auto"), "out of range reads Auto");

	printf("options:\n");
	ck(gbpal_opts(0, "mgba", p, sizeof p, c, sizeof c) &&
	   !strcmp(p, "mgba_gb_colors_preset=1") &&
	   !strcmp(c, "mgba_gb_colors=GBC Dark Green →A"),
	   "Auto: the GBC table, Dark Green where a game is not in it");
	ck(gbpal_opts(3, "mgba", p, sizeof p, c, sizeof c) &&
	   !strcmp(p, "mgba_gb_colors_preset=0") &&
	   !strcmp(c, "mgba_gb_colors=GB Pocket"),
	   "a fixed palette turns the table off");
	ck(!gbpal_opts(1, "mgba", p, 8, c, sizeof c), "too small does not fit");
	ck(gbpal_opts(0, "gambatte", p, sizeof p, c, sizeof c) &&
	   !strcmp(p, "gambatte_gb_colorization=auto"),
	   "Gambatte's Auto: its own per-game table");
	ck(gbpal_opts(3, "gambatte", p, sizeof p, c, sizeof c) &&
	   !strcmp(p, "gambatte_gb_colorization=internal") &&
	   !strcmp(c, "gambatte_gb_internal_palette=GB - Pocket"),
	   "the same label is the same palette on Gambatte (plorpos-ssa)");
	for (i = 1; i < GBPAL_COUNT; i++) {
		gbpal_opts(i, "gambatte", p, sizeof p, c, sizeof c);
		snprintf(what, sizeof what, "%-16s %s", gbpal_label(i), c);
		ck(!strncmp(c, "gambatte_gb_internal_palette=G", 30), what);
	}

	printf("arqGBA (2.4 declares grayscale, measured, pocket measured, light):\n");
	{
		static const char *const SCREEN[] = { "grayscale", "measured", "pocket measured", "light" };
		int first, n = gbpal_range("armgba", &first);

		ck(n == 4 && gbpal_range("gambatte", &j) == GBPAL_COUNT && j == 0, "its list is the four screens alone");
		for (i = 0; i < n; i++) {
			ck(gbpal_opts(first + i, "armgba", p, sizeof p, c, sizeof c) && !c[0] &&
			   !strncmp(p, "arq_gba_gb_screen=", 18) && !strcmp(p + 18, SCREEN[i]), gbpal_label(first + i));
		}
		ck(gbpal_opts(6, "armgba", p, sizeof p, c, sizeof c) && !strcmp(p, "arq_gba_gb_screen=grayscale"),
		   "a palette it has not is grayscale");
	}

	printf("every entry:\n");
	for (i = 0; i < GBPAL_COUNT; i++) {
		gbpal_opts(i, "pokedaisy_gbc", p, sizeof p, c, sizeof c);
		snprintf(what, sizeof what, "%-16s %s", gbpal_label(i), c + strlen("mgba_gb_colors="));
		ck(declared(c + strlen("mgba_gb_colors=")) && gbpal_find(gbpal_label(i)) == i, what);
		for (j = 0; j < i; j++)
			if (!strcmp(gbpal_label(i), gbpal_label(j))) dup++;
	}
	ck(dup == 0, "no two labels alike");

	printf("NES:\n");
	ck(nespal_find(NULL) == 0 && nespal_find("GB Pocket") == 0 && !strcmp(nespal_label(0), "Default"),
	   "nothing, or a label not listed, is Default");
	ck(nespal_opt(0, p, sizeof p) && !strcmp(p, "fceumm_palette=default"), "Default is the core's own");
	ck(!nespal_opt(1, p, 8), "too small does not fit");
	ck(nespal_value("pal") == nespal_find("PAL") && nespal_value("raw") == 0 && nespal_value(NULL) == 0,
	   "a core value reads back as its entry; one not listed, or none, is Default");
	for (i = 0, dup = 0; i < NESPAL_COUNT; i++) {
		size_t k, hit = 0;

		nespal_opt(i, p, sizeof p);
		for (k = 0; k < sizeof FCEUMM / sizeof FCEUMM[0]; k++)
			if (!strcmp(FCEUMM[k], p + strlen("fceumm_palette="))) hit = 1;
		snprintf(what, sizeof what, "%-20s %s", nespal_label(i), p + strlen("fceumm_palette="));
		ck(hit && nespal_find(nespal_label(i)) == i, what);
		for (j = 0; j < i; j++)
			if (!strcmp(nespal_label(i), nespal_label(j))) dup++;
	}
	ck(dup == 0, "no two labels alike");

	printf("color correction:\n");
	for (i = 0; i < (int)(sizeof CC / sizeof CC[0]); i++)
		for (j = 0; j < 2; j++) {
			const char *o = colorcorr_opt(CC[i].tag, CC[i].core, j);
			size_t k, len = strlen(CC[i].key);
			int hit = 0;

			for (k = 0; o && k < 5 && CC[i].vals[k]; k++)
				hit |= !strncmp(o, CC[i].key, len) && o[len] == '=' && !strcmp(o + len + 1, CC[i].vals[k]);
			snprintf(what, sizeof what, "%-14s %s %s", CC[i].core, j ? "on " : "off", o ? o : "(none)");
			ck(hit && strcmp(colorcorr_opt(CC[i].tag, CC[i].core, 0), colorcorr_opt(CC[i].tag, CC[i].core, 1)) != 0, what);
		}
	ck(!colorcorr_opt("NES", "fceumm", 1) && !colorcorr_opt("GBC", "pokedaisy_gbc", 1) && !colorcorr_opt("GBC", "", 0),
	   "a core with no such option has none");

	printf("frame blending:\n");
	for (i = 0; i < (int)(sizeof FB / sizeof FB[0]); i++)
		for (j = 0; j < 4; j++) {   /* off and on, a color game and an original Game Boy one */
			const char *o = frameblend_opt(FB[i].core, j >> 1, j & 1, 0);
			size_t k, len = strlen(FB[i].key);
			int hit = -1;

			for (k = 0; o && k < 6 && FB[i].vals[k]; k++)
				if (!strncmp(o, FB[i].key, len) && o[len] == '=' && !strcmp(o + len + 1, FB[i].vals[k])) hit = (int)k;
			snprintf(what, sizeof what, "%-9s%s %s %s", FB[i].core, j >> 1 ? " mono" : "", j & 1 ? "on " : "off", o ? o : "(none)");
			ck(j & 1 ? hit > 0 : hit == 0, what);   /* each list starts with the core's default, off */
		}
	ck(!strcmp(frameblend_opt("armgba", 0, 1, 1), "arq_gba_lcd_effects=enabled") && !frameblend_opt("armgba", 0, 0, 1) &&
	   !frameblend_opt("armgba", 0, 1, 2) && !frameblend_opt("mgba", 0, 1, 1),
	   "arqGBA's On needs LCD Effects too; its Off, and every other core, one option alone");
	ck(!frameblend_opt("pokedaisy_gba", 0, 1, 0) && !frameblend_opt("pokedaisy_gbc", 0, 1, 0) &&
	   !frameblend_opt("fceumm", 0, 1, 0) && !frameblend_opt("", 0, 0, 0), "none on PokeDaisy or any other core");

	printf(fails ? "%d FAILED\n" : "ALL PASS\n", fails);
	return fails != 0;
}
