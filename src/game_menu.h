/* SPDX-License-Identifier: MIT */
/* What the game info screen contains, as rows rather than as pixels.
 *
 * Split out of main.c under ADR-0001 so a check can ask what this screen says
 * about a game without a card, a renderer or a device. Nothing here may
 * include SDL - tools/menu-check.c links it without one.
 *
 * gi_gather stays in main.c, because reading a card is exactly the half that
 * does not belong here. */
#ifndef GAME_MENU_H
#define GAME_MENU_H

#include <stdbool.h>
#include <time.h>

#include "menu.h"
#include "library.h"

/* Save slots. Six the player picks from, plus the resume slot the exit funnel
 * owns - which is NAMED "auto" and is not one of the numbered ones.
 *
 * Here rather than in main.c so a check can see it. The carousel used to map
 * its Auto entry to a hardcoded 9, MinUI's number for the same idea, and when
 * the resume slot was renamed on 2026-08-27 every use of the CONSTANT was
 * updated and that literal was not. Loading Auto from the in-game menu asked
 * for a `.9.state` for ten days, and the state_rejected that came back was
 * misread as a dead emulator - which started a second one over the top of the
 * first and wedged the display. A number nothing could test. */
#define GM_SLOTS  6
#define SLOT_AUTO (GM_SLOTS + 1)

/* The carousel shows Auto first, then the numbered slots. This is the only
 * place that mapping is written down. */
static inline int gm_slot_at(int carousel_index)
{
	return carousel_index == 0 ? SLOT_AUTO : carousel_index;
}

/* Which slot the Save carousel opens on: the first EMPTY one, or the LAST slot
 * when every slot is taken.
 *
 * The menu is A to open Save and A to choose, so a double-tap used to
 * overwrite slot 1 every time - the one press people make without looking,
 * aimed at the slot most likely to hold something they wanted.
 *
 * The full case landed on the OLDEST save first, on the reasoning that least
 * recent means least wanted. That is backwards. A save is often old BECAUSE it
 * is deliberately kept - the finished playthrough, the one before a point of
 * no return, the thing you set aside and stopped touching. Recency measures
 * activity, not value, and position measures intent: people put what matters
 * in a low slot and let scratch pile up in high ones.
 *
 * The last slot is also PREDICTABLE, which the oldest never is. "When full it
 * reuses the last slot" is a rule you can learn and plan around; "it reuses
 * whichever is oldest" moves the target and can land on the one save you were
 * protecting. Slot 1 stays five presses away and never chosen by accident.
 *
 * `have` is indexed 1..GM_SLOTS; index 0 is the Auto slot and Save cannot aim
 * at it. Pure, so tools/menu-check.c can enumerate the cases. */
static inline int gm_save_slot(const bool *have)
{
	int i;

	for (i = 1; i <= GM_SLOTS; i++)
		if (!have[i]) return i;
	return GM_SLOTS;
}

/* Which carousel entry Load opens on: the filled slot whose state is newest
 * (plorpos-lxzb.34), or -1 when none is filled. Equal times keep the earlier
 * entry, Auto first; a filled slot with no readable time (0 or less) drops the
 * comparison and gives the first filled one.
 *
 * `have` and `when` are indexed by carousel entry, 0 (Auto)..GM_SLOTS. A time
 * written under a wrong clock only moves where the strip starts. */
static inline int gm_load_slot(const bool *have, const time_t *when)
{
	int i, first = -1, newest = -1;

	for (i = 0; i <= GM_SLOTS; i++) {
		if (!have[i]) continue;
		if (first < 0) first = newest = i;
		if (when[i] <= 0) return first;
		if (when[i] > when[newest]) newest = i;
	}
	return newest;
}

#define GI_MAX 8          /* four facts at most, four actions */

/* The genre line, from the scrape. Sized from the card rather than guessed:
 * measured 2026-09-17 over 1,704 rows, the whole comma-separated value has a
 * median of 15 characters, a 90th percentile of 36 and a longest of 63 - one
 * game in three carries a second genre and one in forty a third. 80 holds all
 * of them with room, which is what stops this being the row that truncates. */
#define GI_GENRE_MAX 80

/* Everything worth saying about one game, gathered once.
 *
 * Gathered rather than watched: this screen is a still. It reads the card, the
 * save directory and the achievement set when it opens, and again after an
 * action changes one of them. Polling would mean a stat storm every frame for
 * numbers that only move when the player does something. */
typedef struct {
	char  cheevos[64];
	char  year[8];         /* from the scrape, empty when it said nothing */
	char  genre[GI_GENRE_MAX];   /* the same, comma separated */
	bool  has_cheevos;     /* there is a set to open, not just a count to read */
	bool  has_art;         /* chooses the action's label; no longer a row */
	/* Whether this game has a row in the card's games table at all, and
	 * whether that row carries a synopsis. Two flags rather than one, because
	 * they answer different questions: a game nobody has scraped shows neither
	 * row, and a game that was scraped and came back without prose says so
	 * rather than looking unscraped. */
	bool  scraped;
	bool  has_synopsis;
	bool  deletable;       /* a file on the card: everything but Splore */
	bool  overrides;       /* diatom plays it: Game Overrides is listed (plorpos-bn9.5) */
} game_info;

/* `net` is whether there is a network, asked by the caller and passed in: the
 * two rows that need one say so instead of quietly doing nothing. */
int gi_rows(menu_row *out, const game_info *gi, bool net);

/* ---------- core settings (plorpos-0spp.27, .18) -----------------------------
 *
 * A setting of the system's core that is the player's to change: kept as the
 * core option's own row in the library database (`key`, the coreopt.* rows the
 * launcher passes at every launch) and so read by the core at its next launch.
 * All three GL cores read the first two when their renderer is created and size
 * the picture then, so no SETOPT could change a game already running. Frame Skip (PSP, plorpos-5usn) is read as the game
 * runs, so it is in the in-game menu too.
 *
 * Both are edited with no game running - <Shelf> Defaults and a game's Game Overrides, each under Display Mode, Resolution
 * then N64's Edge Coverage, Dreamcast's Language or PSP's 30 FPS Limit and Frame Skip. The game's own is db_dev's
 * res.<TAG>.<rom> / edge.<TAG>.<rom> / language.<TAG>.<rom> / limit30.<TAG>.<rom> / frameskip.<TAG>.<rom>,
 * a core value; it beats the shelf's, which beats the built-in one. */
typedef struct {
	const char *tag;             /* the system */
	const char *label;           /* the row */
	const char *key;             /* the db key */
	const char *dflt;            /* the core's value when there is no row */
	int         n;
	const char *val[6];          /* the core's values... */
	const char *name[6];         /* ...and what the row says for each */
	bool        res;             /* the system's Resolution; else Edge Coverage, Language, 30 FPS Limit, or... */
	bool        skip;            /* ...Frame Skip */
} core_setting;

/* The system's i'th setting; NULL: no more. */
const core_setting *core_setting_for(const char *tag, int i);
/* The system's Resolution, and its other setting (N64's Edge Coverage, Dreamcast's Language, PSP's 30 FPS Limit);
 * NULL: none. */
const core_setting *core_setting_res(const char *tag);
const core_setting *core_setting_other(const char *tag);
/* PSP's Frame Skip; NULL: none. */
const core_setting *core_setting_skip(const char *tag);
/* A game's own value for `cs` (NULL: none, or not one of the list's) as the "option=value" a launch sends after the
 * shelf's rows, so it wins over them. False, and `out` untouched, when the game has no usable value. */
bool core_setting_game_opt(const core_setting *cs, const char *game_value, char *out, size_t n);
/* The same for Frame Skip, and false too when the shelf (its value, NULL: no row) already gives what the game asks for:
 * with Off nothing is sent. */
bool core_setting_skip_opt(const core_setting *cs, const char *game_value, const char *shelf_value, char *out, size_t n);
/* The index into cs->val of `value`; -1: NULL or not in the list. */
int core_setting_index(const core_setting *cs, const char *value);
/* The row's value for what the database holds (NULL: no row): its name, or the value itself if the list does not know it. */
const char *core_setting_name(const core_setting *cs, const char *stored);
/* The value after `stored` in the list, d steps on. */
const char *core_setting_step(const core_setting *cs, const char *stored, int d);

/* ---------- Game Overrides (plorpos-bn9.5) ---------------------------------
 *
 * The X menu's per-game settings: each row "Shelf Default" until the game has
 * its own, else that one. Core is greyed where the shelf has one core (and on
 * PICO-8); Display (the DS's fill), Shader and Palette are there only where
 * they mean something, as in the in-game menu. */
typedef enum { GO_CORE, GO_DISPLAY, GO_RES, GO_EDGE, GO_SKIP, GO_PAD, GO_FILL, GO_BEZEL, GO_SHADER, GO_GOVERNOR, GO_HOTKEYS, GO_PALETTE, GO_COLOR, GO_BLEND,
               GO_ROWS } go_row;

/* Each value NULL for the shelf's default, else the game's own label. */
typedef struct {
	const char *core;     bool core_live;   /* a shelf with more than one core */
	const char *dmode;    bool nds;         /* the DS: the mode row is Layout */
	const char *res;      bool res_shown;   /* the system's Resolution (core_setting_res): N64, Dreamcast, PSP, PS1 on the RG DS/GKD */
	const char *edge;     bool edge_shown;  /* core_setting_other: N64's Edge Coverage, Dreamcast's Language, PSP's 30 FPS Limit... */
	const char *edge_label;                 /* ...and which it is */
	const char *skip;     bool skip_shown;  /* PSP's Frame Skip (core_setting_skip) */
	bool        dualshock, pad_shown;       /* PlayStation's Controller, where the device has a stick; no shelf default */
	const char *fill;     bool fill_shown;  /* the DS's Display, where the panel has more than one */
	const char *bezel;    bool bezel_shown; /* Bezel, where the card has art for the system and panel */
	const char *shader;   bool shaders;     /* a list to pick from */
	const char *governor; bool governors;   /* the launcher sets one (H700 family, plorpos-6u0z) */
	bool        gov_only;                   /* a game diatom does not play: Governor is the only row */
	const char *palette;  bool palette_shown; /* a Game Boy game with no colour of its own, or a NES game */
	const char *color;    bool color_shown;   /* Color Correction: a Game Boy Color or Advance game */
	const char *blend;    bool blend_shown;   /* Frame Blending: a Game Boy, Color or Advance game, on a core that has it */
	bool        hotkeys, turbo;             /* the game has its own */
} go_ui;

#define GO_DEFAULT "Shelf Default"

/* ids[i] is the go_row row i shows. Returns how many. */
int go_rows(const go_ui *u, menu_row *out, go_row *ids);

/* ---------- the in-game menu ---------------------------------------------- */

/* No Sleep row since plorpos-z0d.2: it came before a tap of POWER slept, and
 * the tap does the same thing - sleep_cycle, the game checkpointed first -
 * without opening a menu to get there. */

typedef enum {
	GM_CONTINUE, GM_SAVE, GM_LOAD, GM_TYPE, GM_DISPLAY, GM_FILL, GM_BEZEL, GM_SHADER, GM_PALETTE, GM_COLOR, GM_BLEND, GM_SKIP, GM_DISC,
	GM_CHEATS, GM_CHEEVOS, GM_HOTKEYS, GM_STYLUS, GM_RESET, GM_SPLORE, GM_QUIT,
	GM_ROWS
} gm_row;

/* What the in-game menu needs to know, gathered by the caller. */
typedef struct {
	bool        no_states;   /* a core without save states: no Save or Load, and Quit saves nothing */
	bool        splore;   /* a cart in native PICO-8: Splore ends it and opens Splore */
	bool        type;     /* native PICO-8: Type opens the keyboard, where it does not come by itself (plorpos-prsg.8) */
	const char *dmode;    /* the display mode's label */
	bool        nds;      /* a DS game: the mode row is Layout (plorpos-6ei.13) */
	const char *fill;     /* the DS's Display, "Aspect"|"Stretch"|"Integer"; NULL: no row (not a DS, or a panel where they all draw the same) */
	const char *bezel;    /* Bezel: "Off", "Built-in" or a PNG's name; NULL: none to choose, or no bars (plorpos-nxyf) */
	const char *shader;   /* the shader's name (plorpos-gkd.72.4) */
	bool        shaders;  /* a list to pick from - the GKD's, never a Brick's */
	const char *palette;  /* this game's palette; NULL: not a Game Boy or NES game (plorpos-gkd.76) */
	const char *color;    /* Color Correction, "Off"|"On"; NULL: not a Game Boy Color or Advance game (plorpos-imbk) */
	const char *blend;    /* Frame Blending, "Off"|"On"; NULL: not a Game Boy, Color or Advance game, or a core without it (plorpos-ptoa) */
	const char *skip;     /* Frame Skip, "Off"|"1"|"2"; NULL: not a PSP game (plorpos-5usn) */
	const char *stylus;   /* "Left Stick"|"Right Stick"; NULL: not a DS game on a unit with two sticks (plorpos-reo.21.7) */
	const char *disc;     /* "Disc N"; NULL: not an .m3u, or nothing to swap (plorpos-gkd.47) */
	const char *cheats;   /* "Off"|"3 on"; NULL: no cheat file, or a core that takes no codes (plorpos-4a6l) */
	int         earned;
	int         total;    /* 0: this game has no achievement set */
} gm_ui;

/* Where the Cheevos row's text lives; the caller owns it, because a row holds
 * a pointer rather than a copy. */
typedef struct { char cheevos[24]; } gm_bufs;

int gm_rows(const gm_ui *u, menu_row *out, gm_bufs *b);

/* Native PICO-8's menu (plorpos-gkd.50.16). The game is another process,
 * frozen under it, so only what can be done to a process from outside: no
 * states, and Display is saved for the next start: its flags are read once, at
 * startup (plorpos-zoq). */
typedef enum { GMN_CONTINUE, GMN_DISPLAY, GMN_RESET, GMN_SPLORE, GMN_QUIT, GMN_ROWS } gmn_row;

/* Splore ends the cart and opens Splore (plorpos-gkd.50.21); greyed in
 * Splore itself, where Reset is the same thing. */
/* The rows gm_rows made, less those that can never do anything here:
 * Shader with no list (every Brick), Palette, Color Correction, Frame Blending and Frame Skip on a game
 * that has none, Disc on a game that was not launched from an .m3u, and Cheats on one with no
 * cheat file. Compacted in place; ids[i] is the gm_row that row i now shows, which
 * is how a selection is read back. Cheevos stays when dead: its "none" answers
 * the question the menu was opened to ask. Save and Load go with
 * no_states, and Splore is native PICO-8's. Returns the new count. */
int gm_compact(menu_row *rows, int n, int *ids);

int gm_native_rows(bool in_splore, const char *display, menu_row *out);

#endif
