/* SPDX-License-Identifier: MIT */
/* The in-game Palette list for Game Boy games (plorpos-gkd.76): a choice per
 * game, turned into the two mgba core options that make it. Split out of
 * main.c under ADR-0001 so tools/gbpal-check.c drives it with no SDL. */
#ifndef TORTOS_GBPAL_H
#define TORTOS_GBPAL_H

#include <stddef.h>

/* Auto first, then mgba's four plain palettes and the twelve a Game Boy Color
 * offers at boot. Its 32 Super Game Boy palettes are left out: "SGB 2-F"
 * tells a player nothing. */
#define GBPAL_COUNT 17

/* The menu's label, and what palette.GB.<file> stores. */
const char *gbpal_label(int i);

/* The entry labelled `label`; 0 (Auto) for NULL, "" or a label not listed. */
int gbpal_find(const char *label);

/* The part of the list `core` can draw: how many entries, from *first. arqGBA
 * has the four screens after Auto; the others have all of it. */
int gbpal_range(const char *core, int *first);

/* The two core options that make entry i, in the shape plat_coreopt hands
 * out: "mgba_gb_colors_preset=N" and "mgba_gb_colors=<value>" for an mGBA core
 * (mGBA, PokeDaisy's Game Boy core), Gambatte's colorization pair for
 * "gambatte", and one with `colors` empty for "armgba" (arqGBA). One list for both, kept by label, so a game's palette and a
 * shelf's default survive a change of core (plorpos-ssa). False if either
 * does not fit. */
int gbpal_opts(int i, const char *core, char *preset, size_t pcap, char *colors, size_t ccap);

/* The NES shelf's list is FCEUmm's. Default is first, then every palette the
 * core declares except Raw, which needs a decoder shader, and Custom, which
 * needs a palette file. */
#define NESPAL_COUNT 24

/* As gbpal_label and gbpal_find; entry 0 is Default. */
const char *nespal_label(int i);
int nespal_find(const char *label);

/* The entry with fceumm_palette's `value`; 0 (Default) for NULL or one not
 * listed. */
int nespal_value(const char *value);

/* Writes the core option for entry i, "fceumm_palette=<value>". False if it
 * does not fit. */
int nespal_opt(int i, char *opt, size_t cap);

/* The core option ("key=value") that turns color correction on or off in a
 * Game Boy Color or Advance game on `core`, the core's name as the shelf has
 * it ("gambatte", "gpsp"), on shelf `tag`. NULL for a core with no such option. */
const char *colorcorr_opt(const char *tag, const char *core, int on);

/* The core options ("key=value") that turn frame blending on or off on `core`: i = 0 is the switch itself, i = 1 what it
 * needs beside it (arqGBA's On alone), NULL for none. NULL at 0: a core with no such option. `mono`: an original Game Boy
 * game, whose screen arqGBA makes slower. */
const char *frameblend_opt(const char *core, int mono, int on, int i);

#endif
