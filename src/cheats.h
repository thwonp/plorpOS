/* SPDX-License-Identifier: MIT */
/* A game's cheats: a RetroArch .cht file read, which of its cheats are on, and
 * the codes that are on written the way the game's core reads them
 * (plorpos-4a6l). No SDL and no database: tools/cheats-check.c links it alone.
 *
 * libretro gives a code no format. Each core reads its own, a few misread the
 * rest - PicoDrive writes a Master System RAM code into the ROM, Supafaust
 * ends on a code it does not know - and what they take is not what the files
 * hold. So a code is checked and put in the core's own form here, and one the
 * core cannot use is counted rather than offered. */
#ifndef CHEATS_H
#define CHEATS_H

#include <stdbool.h>
#include <stddef.h>

/* The most cheats a game lists: 2 files in 1000 of libretro's database for the
 * systems here hold more, up to 30,911. */
#define CHEATS_MAX 1000

typedef enum {
	CHT_NONE,      /* the core takes no codes */
	CHT_NES,       /* Game Genie, Pro Action Replay, xxxx:xx */
	CHT_SNES,      /* Game Genie xxxx-xxxx, Pro Action Replay xxxxxxxx */
	CHT_SNES_GG,   /* the first of the two; of the second what is work RAM, by cheatmem.h */
	CHT_GB,        /* Game Genie xxx-xxx(-xxx), GameShark xxxxxxxx */
	CHT_GBA,       /* CodeBreaker 8+4, GameShark and Action Replay 8+8 */
	CHT_GBA_CB,    /* 8+4 */
	CHT_MD,        /* Game Genie xxxx-xxxx, xxxxxx:xxxx */
	CHT_SMS,       /* Game Genie xxx-xxx(-xxx); Action Replay 00xx-xxxx by cheatmem.h */
	CHT_PCE,       /* xxxxxx:xx */
	CHT_PS,        /* GameShark 8+4 */
	CHT_N64,       /* GameShark 8+4 */
	CHT_SATURN,    /* Action Replay 8+4 */
	CHT_PSP,       /* CWCheat, _L 0x... 0x... */
	CHT_DS,        /* Action Replay DS 8+8, cheats_ds.h */
	CHT_NGP,       /* xxxx:xx, written into memory (cheatmem.h) */
	CHT_FBNEO,     /* the core's own files, <game>.ini (cheatmem.h) */
	CHT_MEMORY,    /* no codes: RetroArch's memory entries alone */
	CHT_LUA,       /* PICO-8: a line of Lua, run in the cart (plorpos-4k08.3) */
} cheat_kind;

typedef struct {
	char    *desc;
	char    *codes;   /* a line each: retro_cheat_set strings, or Diatom's @poke */
	int      n;       /* how many */
	unsigned id;      /* of its words and code: what is remembered */
	bool     on;
	int      group;   /* of these only one is on; 0: its own */
} cheat;

typedef struct {
	cheat     *e;
	int        n;
	int        skipped;   /* in the file, and not for this core */
	int        more;      /* past CHEATS_MAX */
	cheat_kind kind;
	int        max_codes; /* the most the core holds at once */
} cheat_list;

/* What `core` reads for a game of the system `tag`, and the most codes it
 * holds. CHT_NONE for a core not listed. */
const char *cheats_core(const char *core);
cheat_kind cheats_kind(const char *core, const char *tag, int *max_codes);

/* The game's file, <dir>/<folder>/<game>.cht with the game's extension kept or
 * not (a PICO-8 cart's is .p8.png), or <game>.ini, FBNeo's. False: there is
 * none. */
bool cheats_find(const char *dir, const char *folder, const char *game, char *out, size_t n);

/* False: the file cannot be read; the list is empty then. A broken file gives
 * what can be made out of it. */
bool cheats_load(cheat_list *l, const char *path, const char *core, const char *tag);
void cheats_free(cheat_list *l);

/* The cheats that are on, as text to keep, and back. Ids rather than
 * positions, so a newer file for the game keeps the player's choices. The
 * caller frees what cheats_saved returns ("" with none on). */
char *cheats_saved(const cheat_list *l);
void  cheats_restore(cheat_list *l, const char *saved);

int  cheats_on(const cheat_list *l);
/* Turns one over, and the others of its group off. False: the core has no room
 * for it. */
bool cheats_toggle(cheat_list *l, int i);
/* The codes that are on, for Diatom. */
bool cheats_write(const cheat_list *l, const char *path);

#endif
