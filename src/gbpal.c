/* SPDX-License-Identifier: MIT */
#include "gbpal.h"

#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#if defined(PLATFORM_ANDROID)
/* arqGBA's arq_gba_gb_screen, and the nearest of the palettes PokeDaisy over arqGB has, by mGBA's names. */
static const struct { const char *label, *value, *pokedaisy; } PAL[GBPAL_COUNT] = {
	{ "Grayscale",   "grayscale",       "Grayscale" },
	{ "Game Boy",    "measured",        "DMG Green" },
	{ "GB Pocket",   "pocket measured", "GB Pocket" },
	{ "GB Light",    "light",           "GB Light" },
};
#else
/* Values exactly as mgba 0.11 declares mgba_gb_colors - arrows and all, they
 * are the buttons held at a Game Boy Color's boot - and labels without the
 * arrows, which the menu font may not have.
 *
 * Auto is what a Game Boy Color does with nothing held: mgba_gb_colors_preset
 * 1 looks the game up in the GBC boot ROM's table (144 games - Pokemon Red
 * comes out red) and anything not in it gets Dark Green, the GBC's own
 * default. The preset is read at load, so switching TO Auto mid-game shows the
 * fallback until the next launch; every fixed palette applies at once. Checked
 * on the GKD 2026-10-03 with one-shots: Pokemon Red under Auto red and green,
 * a homebrew game under Auto identical to Dark Green, and a resume state made
 * under Auto loaded grey under Grayscale - a state does not carry the palette,
 * so the choice holds on a game already played. */
static const struct { const char *label, *value, *gambatte, *arqgba; } PAL[GBPAL_COUNT] = {
	{ "Auto",            "GBC Dark Green →A", NULL },
	{ "Grayscale",       "Grayscale", "GBC - Grayscale", "grayscale" },
	{ "DMG Green",       "DMG Green", "GB - DMG", "measured" },
	{ "GB Pocket",       "GB Pocket", "GB - Pocket", "pocket measured" },
	{ "GB Light",        "GB Light", "GB - Light", "light" },
	{ "GBC Brown",       "GBC Brown ↑", "GBC - Brown" },
	{ "GBC Red",         "GBC Red ↑A", "GBC - Red" },
	{ "GBC Dark Brown",  "GBC Dark Brown ↑B", "GBC - Dark Brown" },
	{ "GBC Pale Yellow", "GBC Pale Yellow ↓", "GBC - Pastel Mix" },
	{ "GBC Orange",      "GBC Orange ↓A", "GBC - Orange" },
	{ "GBC Yellow",      "GBC Yellow ↓B", "GBC - Yellow" },
	{ "GBC Blue",        "GBC Blue ←", "GBC - Blue" },
	{ "GBC Dark Blue",   "GBC Dark Blue ←A", "GBC - Dark Blue" },
	{ "GBC Gray",        "GBC Gray ←B", "GBC - Grayscale" },
	{ "GBC Green",       "GBC Green →", "GBC - Green" },
	{ "GBC Dark Green",  "GBC Dark Green →A", "GBC - Dark Green" },
	{ "GBC Reverse",     "GBC Reverse →B", "GBC - Inverted" },
};
#endif

const char *gbpal_label(int i)
{
	return i >= 0 && i < GBPAL_COUNT ? PAL[i].label : PAL[0].label;
}

int gbpal_find(const char *label)
{
	int i;

	if (!label) return 0;
	for (i = 0; i < GBPAL_COUNT; i++)
		if (!strcmp(PAL[i].label, label)) return i;
	return 0;
}

int gbpal_range(const char *core, int *first)
{
#if defined(PLATFORM_ANDROID)
	(void)core;                      /* the list is those four there */
	*first = 0;
	return GBPAL_COUNT;
#else
	const bool arq = !strcmp(core, "armgba");

	*first = arq ? 1 : 0;
	return arq ? 4 : GBPAL_COUNT;
#endif
}

int gbpal_opts(int i, const char *core, char *preset, size_t pcap, char *colors, size_t ccap)
{
	int a, b;

	if (i < 0 || i >= GBPAL_COUNT) i = 0;
#if defined(PLATFORM_ANDROID)
	if (!strcmp(core, "pokedaisy_gbc")) {
	a = snprintf(preset, pcap, "mgba_gb_colors_preset=0");
	b = snprintf(colors, ccap, "mgba_gb_colors=%s", PAL[i].pokedaisy);
	} else {
	a = snprintf(preset, pcap, "arq_gba_gb_screen=%s", PAL[i].value);
	b = snprintf(colors, ccap, "arq_gba_gb_contrast=0");   /* its default; the right stick turns it */
	}
#else
	if (!strcmp(core, "armgba")) {
	/* arqGBA (plorpos-ov4a) has the original's screens alone, one option read as the game runs. */
	a = snprintf(preset, pcap, "arq_gba_gb_screen=%s", PAL[i].arqgba ? PAL[i].arqgba : PAL[1].arqgba);
	b = snprintf(colors, ccap, "%s", "");
	return a > 0 && (size_t)a < pcap && b == 0;
	}
	if (!strcmp(core, "gambatte")) {
	/* Gambatte (plorpos-f1p.77, every port's since plorpos-ssa): a colorization mode, and under Internal
	 * the palette's name. Both apply as the game runs, Auto included once the core re-reads them, but
	 * Auto's per-game table is read at load, as mgba's was. Auto sends a fixed one beside it, which
	 * the core ignores, so a switch from a fixed palette to Auto is the same pair of keys. Grayscale
	 * and GBC Gray are the one palette there (the owner's call). */
	a = snprintf(preset, pcap, "gambatte_gb_colorization=%s", i == 0 ? "auto" : "internal");
	b = snprintf(colors, ccap, "gambatte_gb_internal_palette=%s", i == 0 ? "GBC - Dark Green" : PAL[i].gambatte);
	} else {
	a = snprintf(preset, pcap, "mgba_gb_colors_preset=%d", i == 0 ? 1 : 0);
	b = snprintf(colors, ccap, "mgba_gb_colors=%s", PAL[i].value);
	}
#endif
	return a > 0 && (size_t)a < pcap && b > 0 && (size_t)b < ccap;
}

/* The values are the ones FCEUmm declares for fceumm_palette. The Flip's build
 * (libretro-fceumm e0f3086) and the prebuilt core the other ports ship declare
 * the same ones. The labels are the core's own, shortened to fit the menu. The
 * core reads the option as the game runs, so a choice shows on Continue. */
static const struct { const char *label, *value; } NES[NESPAL_COUNT] = {
	{ "Default",              "default" },
	{ "ASQ Real",             "asqrealc" },
	{ "Restored Wii VC",      "restored-wii-vc" },
	{ "Wii VC",               "wii-vc" },
	{ "Nintendo RGB",         "rgb" },
	{ "FBX YUV-V3",           "yuv-v3" },
	{ "FBX Unsaturated",      "unsaturated-final" },
	{ "Sony CXA2025AS",       "sony-cxa2025as-us" },
	{ "PAL",                  "pal" },
	{ "BMF Final 2",          "bmf-final2" },
	{ "BMF Final 3",          "bmf-final3" },
	{ "FBX Smooth",           "smooth-fbx" },
	{ "FBX Composite Direct", "composite-direct-fbx" },
	{ "FBX PVM D93",          "pvm-style-d93-fbx" },
	{ "FBX NTSC Hardware",    "ntsc-hardware-fbx" },
	{ "FBX NES Classic FS",   "nes-classic-fbx-fs" },
	{ "NESCAP",               "nescap" },
	{ "Wavebeam",             "wavebeam" },
	{ "FBX Digital Prime",    "digital-prime-fbx" },
	{ "FBX Magnum",           "magnum-fbx" },
	{ "FBX Smooth V2",        "smooth-v2-fbx" },
	{ "FBX NES Classic",      "nes-classic-fbx" },
	{ "Royaltea",             "royaltea" },
	{ "Mugicha",              "mugicha" },
};

const char *nespal_label(int i)
{
	return i >= 0 && i < NESPAL_COUNT ? NES[i].label : NES[0].label;
}

int nespal_find(const char *label)
{
	int i;

	if (!label) return 0;
	for (i = 0; i < NESPAL_COUNT; i++)
		if (!strcmp(NES[i].label, label)) return i;
	return 0;
}

int nespal_value(const char *value)
{
	int i;

	for (i = 0; value && i < NESPAL_COUNT; i++)
		if (!strcmp(NES[i].value, value)) return i;
	return 0;
}

int nespal_opt(int i, char *opt, size_t cap)
{
	int a;

	if (i < 0 || i >= NESPAL_COUNT) i = 0;
	a = snprintf(opt, cap, "fceumm_palette=%s", NES[i].value);
	return a > 0 && (size_t)a < cap;
}

/* Each core's color correction option, off and on, as the cores that ship declare it (2.1: Gambatte 77f2567, the
 * Flip's gpSP, mGBA 0.11, arqGBA 2.4 under its core name armgba, PokeDaisy on arqGBA). mGBA's Auto corrects for the
 * console the game runs on. Off is each core's own default but Gambatte's (db.c seeds it off). pokedaisy_gbc has none:
 * it carries mGBA's key but does not declare it. arqGBA has a second one, arq_gba_gb_color_correction, for the
 * Game Boy shelves (plorpos-ov4a). */
static const struct { const char *core, *off, *on; } CC[] = {
	{ "gambatte",      "gambatte_gbc_color_correction=disabled", "gambatte_gbc_color_correction=GBC only" },
	{ "gpsp",          "gpsp_color_correction=disabled",         "gpsp_color_correction=enabled" },
	{ "armgba",        "arq_gba_color_correction=disabled",      "arq_gba_color_correction=enabled" },
	{ "pokedaisy_gba", "arq_gba_color_correction=disabled",      "arq_gba_color_correction=enabled" },
	{ "mgba",          "mgba_color_correction=OFF",              "mgba_color_correction=Auto" },
};

const char *colorcorr_opt(const char *tag, const char *core, int on)
{
	size_t k;

	if (!strcmp(core, "armgba") && strcmp(tag, "GBA"))
		return on ? "arq_gba_gb_color_correction=enabled" : "arq_gba_gb_color_correction=disabled";
	for (k = 0; k < sizeof CC / sizeof CC[0]; k++)
		if (!strcmp(CC[k].core, core)) return on ? CC[k].on : CC[k].off;
	return NULL;
}
