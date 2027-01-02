/* SPDX-License-Identifier: MIT */
/* Cheats beyond a core's own codes (plorpos-4k08.1), for cheats.c:
 *
 * - RetroArch's memory entries ("handler 1": an address, a size, a value), and
 *   RAM codes a core cannot read. Both become "@poke ..." lines, which Diatom
 *   writes into the game's memory each frame itself (its ADR-0051).
 * - FBNeo's own cheat files, <game>.ini. */
#ifndef CHEATMEM_H
#define CHEATMEM_H

#include "cheats.h"

/* A memory entry's fields, RetroArch's names and defaults. */
typedef struct {
	unsigned type, size, big, address, value, count, address_step, value_step, mask;
	bool     placed;  /* it has an address */
	bool     bad;     /* a field that is no number */
} mem_entry;

#define MEM_ENTRY ((mem_entry){ .type = 1, .size = 3, .count = 1, .address_step = 1 })

/* cheat<N>_<field> = value. False: not a field of these. */
bool mem_field(mem_entry *m, const char *field, const char *value);

/* A core's memory (cheat_core.mem) when the size is the game's. */
#define MEM_ANY 0xFFFFFFFFu

/* The entry's line, in at most MEM_LINE bytes. False: it cannot work in `size`
 * bytes of memory. */
#define MEM_LINE 112
bool mem_line(const mem_entry *m, unsigned size, char *out);
/* The database's Atari entries hold the console's addresses, not places in the
 * memory Diatom sees: puts the entry's right. False: that address is not RAM. */
bool mem_place(cheat_kind kind, mem_entry *m);
static inline bool mem_is_condition(const mem_entry *m) { return m->type >= 4; }
static inline bool mem_writes(const mem_entry *m) { return m->type >= 1 && m->type <= 3 && m->count; }

/* A RAM code that `kind` does not read, as such a line:
 *   Master System, Game Gear  00AA-AAVV, Action Replay
 *   SNES with Supafaust       7EAAAAVV, Pro Action Replay
 *   Game Boy with Gambatte    9BVVaaAA, GameShark, into bank B
 *   Neo Geo Pocket            AAAA:VV, from the start of its RAM
 *   Atari 2600, 7800          AAAA:VV or AA:VV, by the console's addresses */
bool mem_code(cheat_kind kind, const char *s, size_t n, char *out);

/* An FBNeo cheat file into the list: a row for each value a cheat offers. */
void ini_load(cheat_list *l, char *text, const char *path);

/* ---------- cheats.c's, for the above ------------------------------------- */

/* Adds a cheat; takes `codes`. `code` is what tells it from others of its name.
 * Of those that share a `group` (0: none) only one is on at a time. */
void  cheats_add(cheat_list *l, const char *desc, const char *code, int index, char *codes, int n, int group);
char *cheats_read_all(const char *path, size_t *len);

#endif
