/* SPDX-License-Identifier: MIT */
/* Action Replay DS codes, as GBATEK describes them ("DS Cartridge Cheat Action
 * Replay DS"). plorpos-4k08.2
 *
 * The core runs them, on its own engine: a code may change the game's
 * instructions, and only the core can tell its recompiler. That engine does
 * what a code says, for as long as it says, so a broken one is caught here:
 * libretro's database has cheats that copy a gigabyte every frame. */
#ifndef CHEATS_DS_H
#define CHEATS_DS_H

/* The code as the core reads it, one line, or NULL if it cannot work: not
 * pairs of eight digits, a line no Action Replay has, a write outside main
 * memory (the cartridge's own "master code" is nothing but those), an end that
 * comes too early, no write at all, or more work than a frame has room for. An
 * address the game works out as it runs is not known here. The caller frees it. */
char *cheats_ds_code(const char *code);

#endif
