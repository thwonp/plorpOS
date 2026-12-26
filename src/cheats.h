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

/* The most cheats read from a file, against a broken one: the largest of
 * libretro's database has 30,911. */
#define CHEATS_MAX 100000
/* The most codes on at once: Diatom's own bound. */
#define CHEATS_ON_MAX 4096

typedef enum {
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
	CHT_A26,       /* the same, by the 2600's own addresses */
	CHT_A78,       /* and the 7800's */
	CHT_FBNEO,     /* the core's own files, <game>.ini (cheatmem.h) */
	CHT_MEMORY,    /* no codes: RetroArch's memory entries alone */
	CHT_LUA,       /* PICO-8: a line of Lua, run in the cart (plorpos-4k08.3) */
} cheat_kind;

/* What a core takes: the table is in cheats.c. */
typedef struct {
	const char *name, *tag; /* tag: only for this system's games; NULL: any */
	cheat_kind  kind;
	int         max;        /* codes it holds at once */
	unsigned    mem;        /* bytes of memory that can be written, 0 for none; MEM_ANY (cheatmem.h) */
} cheat_core;

typedef struct {
	char    *desc;
	char    *codes;   /* a line each: retro_cheat_set strings, or Diatom's @poke */
	int      n;       /* how many */
	unsigned id;      /* of its words and code: what is remembered */
	bool     on;
	bool     sent;    /* among those last written for Diatom */
	bool     failed;  /* on, and the core turned it off over an error in it */
	bool     stopped; /* that was running too long: neither sent again nor kept, until turned on anew */
	int      group;   /* of these only one is on; 0: its own */
} cheat;

typedef struct {
	cheat     *e;
	int        n;
	int        skipped;   /* in the file with a code, and not for this core */
	int        codes;     /* of the cheats that are on */
	const cheat_core *core;
	int       *at;        /* by id: its place in e, from 1 */
	unsigned   places;    /* of `at`, a power of two; e has room for half */
} cheat_list;

/* What `core` takes for a game of the system `tag`; NULL: nothing. */
const cheat_core *cheats_core(const char *core, const char *tag);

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
/* Marks those of the cheats that are on which the core turned off over an
 * error: `which` is Diatom's failed= list, "0,2", counted over the lines
 * cheats_write last wrote, and `stopped` those of them that ran for too long. True: there is a new
 * one of these, so what cheats_saved gives has changed. */
bool  cheats_failed(cheat_list *l, const char *which, const char *stopped);
/* The codes that are on, for Diatom. */
bool cheats_write(cheat_list *l, const char *path);

#endif
