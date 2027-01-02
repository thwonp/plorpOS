/* SPDX-License-Identifier: MIT */
/* The game info screen's rows. See src/game_menu.h. */
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include "game_menu.h"
#include "shaderlist.h"

int gi_rows(menu_row *out, const game_info *gi, bool net)
{
	int n = 0;

	/* THE GAME FIRST, THEN WHAT YOU CAN DO ABOUT IT. Eric's order, 2026-09-17,
	 * and it reverses the one this screen shipped with a day earlier.
	 *
	 * That first order led with what the cursor could act on, which is the
	 * right rule for a menu of actions and the wrong one here: this screen is
	 * opened to find out what a game IS. So the three that describe it come
	 * first - what it is about, when it came out, what kind of thing it is -
	 * and the two that do something follow.
	 *
	 * Synopsis leads and is still selectable, because the prose does not fit
	 * on a row and the row is how you get to it.
	 *
	 * Cheevos stays, below them, for the reason it is worth opening BEFORE a
	 * game rather than during one: seeing what there is to shoot for is part
	 * of deciding whether to start. Its count is also the one thing here that
	 * changes while you play.
	 *
	 * All three scraped rows are absent until a scrape has spoken for this
	 * game. Before that they would say "unknown" on every game on the card,
	 * which is a row asking to be ignored rather than a fact. A scrape that
	 * came back without a year or a genre simply says nothing; one that came
	 * back without prose says "none", the way the in-game Cheevos row does,
	 * because the difference between "not looked up" and "looked up, nothing
	 * there" is worth a word. */
	if (gi->scraped)
		out[n++] = (menu_row){ "Synopsis", gi->has_synopsis ? NULL : "none",
		                       gi->has_synopsis };
	if (gi->scraped && gi->year[0])
		out[n++] = (menu_row){ "Year",  gi->year,  false };
	if (gi->scraped && gi->genre[0])
		out[n++] = (menu_row){ "Genre", gi->genre, false };
	/* The count opens the same list the in-game menu opens - which is where it
	 * comes from. Reading "4/54" and having nowhere to go with it is the
	 * question half-answered: which four, and what are the other fifty. A game
	 * with no set has nothing to open and says so. */
	out[n++] = (menu_row){ "Achievements", gi->cheevos, gi->has_cheevos };
	/* WHAT THIS SCREEN NO LONGER SAYS, and why, because each was removed on a
	 * reason rather than to make the list shorter:
	 *
	 * File. The panel is headed by the game's name and the shelf behind it is
	 * showing the same game, so the row spent its width repeating what was
	 * already on screen twice over, plus a region tag and an extension. What
	 * goes with it is the one place the exact bytes of a filename could be
	 * read, which is a real loss on the day a scrape misses - and still not
	 * worth a permanent row that every player reads past every time.
	 *
	 * Size. The size of a cartridge ROM has no consequence on a card with room
	 * for a thousand of them, and it is not a number anybody acts on.
	 *
	 * Box Art, as a count of bytes. The cover is on the shelf behind this
	 * panel, so whether there is one is already answered by looking; the only
	 * part worth saying is whether the action below gets one or replaces one,
	 * which that row says in its own label.
	 *
	 * Favorite. Y does it from the shelf, on both screens that have a cursor,
	 * and a second way to do the same thing is a second thing to keep working.
	 * The row also had to rebuild the Favorites shelf under its own cursor and
	 * decide whether the game it was describing had moved out from under it.
	 *
	 * Saves. The save carousel shows them when you load, which is the moment
	 * anyone cares, and it shows the actual frames rather than a count. This
	 * row was the only one here about your copy rather than the game, and it
	 * cost a stat of the whole slot set every time the screen opened.
	 *
	 * Players, and the rest of the scrape. The card carries publisher,
	 * developer, players, genres, ESRB and their score out of 20, and only
	 * genre is here. Measured over the 1,705 rows on 2026-09-17: ESRB is empty
	 * on 53% of them, which makes it a row that is blank half the time;
	 * players is 1-player on 1,008 of them and moot on a handheld nobody else
	 * is holding; publisher and developer run to 214 and 417 distinct values
	 * of pure trivia. They stay stored - re-scraping to add a column is an
	 * hour - and stay off this screen. */
	/* Owner's order (plorpos-bn9.23): Game Overrides, Rename, Box Art, then
	 * Delete. Game Overrides is this one game's own settings, the shelf's
	 * defaults until it has them (plorpos-bn9.5). */
	if (gi->overrides)
		out[n++] = (menu_row){ "Game Overrides", NULL, true };
	/* The player's own name for it (plorpos-gkd.86.4): a game on the card,
	 * like Delete - Splore's entry is not one to rename. */
	if (gi->deletable)
		out[n++] = (menu_row){ "Rename", NULL, true };
	out[n++] = (menu_row){ gi->has_art ? "Replace Box Art" : "Get Box Art",
	                       net ? NULL : "needs Wi-Fi", net };
	/* Last: the one that cannot be undone, asked
	 * again before it happens (plorpos-gkd.69). */
	if (gi->deletable)
		out[n++] = (menu_row){ "Delete Game", NULL, true };
	return n;
}

static const core_setting CORE_SETTINGS[] = {
	/* Every row's list stops at what the weakest device that has the core can push at a playable speed; a higher one is
	 * for a player who wants it. Defaults are the cores' own (db.c has the A133P's 320x240). */
	/* Flycastrophe renders at the height in the option; 640x480 is its own default, and 320x240 is the A133P's (db.c). */
	{ "DC", "Resolution", "coreopt.DC.reicast_internal_resolution", "640x480", 3,
	  { "320x240", "640x480", "960x720" }, { "320x240", "640x480", "960x720" }, true, false },
	/* The console's own language setting, which the core writes into the flash at every start; the BIOS and discs with
	 * several languages follow it. Its "Default" (whatever the flash holds) is left out (plorpos-8454). */
	{ "DC", "Language", "coreopt.DC.reicast_language", "English", 6,
	  { "English", "Japanese", "German", "French", "Spanish", "Italian" },
	  { "English", "Japanese", "German", "French", "Spanish", "Italian" }, false, false },
#if defined(PLATFORM_GKD)
	/* PCSX-ReARMed's 2x 3D (neon_enhancement_enable). Native is the core's own default; the GKD's seed is "enabled" (db.c),
	 * and the RG DS, which shares this build, starts native with this row to pick 2x (plorpos-0spp.40). The A53 and
	 * Allwinner ports have no row: native is what their GPUs hold. */
	{ "PS", "Resolution", "coreopt.PS.pcsx_rearmed_neon_enhancement_enable", "disabled", 2,
	  { "disabled", "enabled" }, { "Native", "2x" }, true, false },
#endif
	/* arqN64's GL scale (arq_n64_resolution; its Auto fits the display, which is not a number to pick). Native is its own
	 * default and nothing is shipped over it. */
	{ "N64", "Resolution", "coreopt..arq_n64_resolution", "1", 3,
	  { "1", "2", "3" }, { "Native", "2x", "3x" }, true, false },
	/* On, Auto of arqN64's own list is left out: it is Native only and not the player's question. Global key, seeded
	 * "disabled" (db.c), so no row is added. */
	{ "N64", "Edge Coverage", "coreopt..arq_n64_gl_coverage", "disabled", 2,
	  { "disabled", "enabled" }, { "Off", "On" }, false, false },
	/* PPSSPP's own default is 1x (480x272); no row is shipped over it. Named by the size: "3x (1440x816)" is wider than
	 * the panel on a 1024-unit screen (menu_std_width), and the value would be cut. 360x204 is ours
	 * (ppsspp-scale-below-native.patch): on the H700 God of War goes from 48 to 54 % of full speed, Ghost of Sparta from
	 * 54 to 81 % (plorpos-0spp.28). */
	{ "PSP", "Resolution", "coreopt.PSP.ppsspp_internal_resolution", "480x272", 4,
	  { "360x204", "480x272", "960x544", "1440x816" }, { "360x204", "480x272", "960x544", "1440x816" }, true, false },
	/* The game's pictures held back to one in two refreshes (ppsspp-limit-30fps.patch). Auto is the list in compat.ini: both
	 * God of War games, Silent Hill: Origins and Syphon Filter: Logan's Shadow (plorpos-0spp.77). */
	{ "PSP", "30 FPS Limit", "coreopt.PSP.ppsspp_limit_30fps", "auto", 3,
	  { "auto", "enabled", "disabled" }, { "Auto", "On", "Off" }, false, false },
	/* Frames not drawn after each drawn one. Measured on the Brick Pro (plorpos-5usn): God of War 53 % of full speed, 74 %
	 * with 1, 82 % with 2; 3 adds 4 for a quarter fewer pictures, and PPSSPP's Auto also skips in games at full speed. */
	{ "PSP", "Frame Skip", "coreopt.PSP.ppsspp_frameskip", "disabled", 3,
	  { "disabled", "1", "2" }, { "Off", "1", "2" }, false, true },
};

const core_setting *core_setting_for(const char *tag, int n)
{
	size_t i;

	for (i = 0; tag && i < sizeof CORE_SETTINGS / sizeof CORE_SETTINGS[0]; i++)
		if (!strcmp(tag, CORE_SETTINGS[i].tag) && n-- == 0) return &CORE_SETTINGS[i];
	return NULL;
}

const core_setting *core_setting_res(const char *tag)
{
	const core_setting *cs;
	int i;

	for (i = 0; (cs = core_setting_for(tag, i)); i++) if (cs->res) return cs;
	return NULL;
}

const core_setting *core_setting_other(const char *tag)
{
	const core_setting *cs;
	int i;

	for (i = 0; (cs = core_setting_for(tag, i)); i++) if (!cs->res && !cs->skip) return cs;
	return NULL;
}

const core_setting *core_setting_skip(const char *tag)
{
	const core_setting *cs;
	int i;

	for (i = 0; (cs = core_setting_for(tag, i)); i++) if (cs->skip) return cs;
	return NULL;
}

bool core_setting_skip_opt(const core_setting *cs, const char *game_value, const char *shelf_value, char *out, size_t n)
{
	if (game_value && !strcmp(game_value, shelf_value ? shelf_value : cs->dflt)) return false;
	return core_setting_game_opt(cs, game_value, out, n);
}

static int cs_index(const core_setting *cs, const char *stored)
{
	int i;

	for (i = 0; cs && stored && i < cs->n; i++) if (!strcmp(stored, cs->val[i])) return i;
	return -1;
}

int core_setting_index(const core_setting *cs, const char *value) { return cs_index(cs, value); }

bool core_setting_game_opt(const core_setting *cs, const char *game_value, char *out, size_t n)
{
	/* "coreopt.<tag>.<option>": the option is what follows the second dot (the tag may be empty). */
	const char *opt = strchr(cs->key + strlen("coreopt."), '.');

	if (!opt || cs_index(cs, game_value) < 0) return false;
	snprintf(out, n, "%s=%s", opt + 1, game_value);
	return true;
}

const char *core_setting_name(const core_setting *cs, const char *stored)
{
	int i = cs_index(cs, stored ? stored : cs->dflt);

	return i >= 0 ? cs->name[i] : stored;
}

const char *core_setting_step(const core_setting *cs, const char *stored, int d)
{
	int i = cs_index(cs, stored ? stored : cs->dflt);

	if (i < 0) i = cs_index(cs, cs->dflt);
	return cs->val[((i + d) % cs->n + cs->n) % cs->n];
}

int go_rows(const go_ui *u, menu_row *out, go_row *ids)
{
#define V(x) ((x) ? (x) : GO_DEFAULT)
	int n = 0;

	if (u->gov_only) {
		if (u->governors) { ids[n] = GO_GOVERNOR; out[n++] = (menu_row){ "Governor", V(u->governor), true }; }
		return n;
	}
	ids[n] = GO_CORE;    out[n++] = (menu_row){ "Core", V(u->core), u->core_live };
	ids[n] = GO_DISPLAY; out[n++] = (menu_row){ u->nds ? "Layout" : "Display Mode", V(u->dmode), true };
	if (u->res_shown) { ids[n] = GO_RES; out[n++] = (menu_row){ "Resolution", V(u->res), true }; }
	if (u->edge_shown) { ids[n] = GO_EDGE; out[n++] = (menu_row){ u->edge_label, V(u->edge), true }; }
	if (u->skip_shown) { ids[n] = GO_SKIP; out[n++] = (menu_row){ "Frame Skip", V(u->skip), true }; }
	if (u->pad_shown) { ids[n] = GO_PAD; out[n++] = (menu_row){ "Controller", u->dualshock ? "DualShock" : "Standard", true }; }
	if (u->fill_shown) { ids[n] = GO_FILL; out[n++] = (menu_row){ "Display", V(u->fill), true }; }
#if defined(PLATFORM_RGDS)
	/* Both panels, always, on the RG DS: nothing to lay out or fit (plorpos-rgds.18.1). */
	if (u->nds) for (int i = 1; i < n; i++) out[i].live = false;
#endif
	if (u->bezel_shown) { ids[n] = GO_BEZEL; out[n++] = (menu_row){ "Bezel", V(u->bezel), true }; }
	if (u->shaders) { ids[n] = GO_SHADER; out[n++] = (menu_row){ SHADER_LABEL, u->shader ? SHADER_VALUE(u->shader) : GO_DEFAULT, true }; }
	if (u->scaling_shown) { ids[n] = GO_SCALING; out[n++] = (menu_row){ "Scaling", V(u->scaling), true }; }
	if (u->governors) { ids[n] = GO_GOVERNOR; out[n++] = (menu_row){ "Governor", V(u->governor), true }; }
	/* Turbo Assignments is a row inside Hotkeys (plorpos-5tm.26). */
	ids[n] = GO_HOTKEYS; out[n++] = (menu_row){ "Hotkeys", u->hotkeys || u->turbo ? "custom" : GO_DEFAULT, true };
	if (u->palette_shown) { ids[n] = GO_PALETTE; out[n++] = (menu_row){ "Palette", V(u->palette), true }; }
	if (u->color_shown) { ids[n] = GO_COLOR; out[n++] = (menu_row){ "Color Correction", V(u->color), true }; }
	return n;
#undef V
}

/* The in-game rows, carrying the display mode's current label. */
int gm_rows(const gm_ui *u, menu_row *out, gm_bufs *b)
{
	static const char *label[GM_ROWS] = {
		"Continue", "Save", "Load", "Keyboard", "Display Mode", "Display", "Bezel", SHADER_LABEL, "Scaling", "Palette", "Color Correction", "Frame Skip", "Disc",
		"Cheats", "Achievements", "Hotkeys", "Stylus Stick", "Reset", "Splore", "Save and Quit"
	};
	int i;

	for (i = 0; i < GM_ROWS; i++) out[i] = (menu_row){ label[i], NULL, true };
	out[GM_SAVE].live = out[GM_LOAD].live = !u->no_states;
	if (u->no_states) out[GM_QUIT].label = "Quit";
	out[GM_SPLORE].live = u->splore;
	out[GM_TYPE].live = u->type;
	out[GM_DISPLAY].value = u->dmode;
	/* A DS's layouts are Layout, and its Display is how the one big screen
	 * fills the panel - the row beneath, only where that changes anything
	 * (plorpos-6ei.13). */
	if (u->nds) out[GM_DISPLAY].label = "Layout";
	out[GM_FILL].value = u->fill;
	out[GM_FILL].live  = u->fill != NULL;
#if defined(PLATFORM_RGDS)
	/* Both panels, always, on the RG DS, each screen filling its panel:
	 * nothing to lay out or fit (plorpos-rgds.18.1). */
	if (u->nds) out[GM_DISPLAY].live = out[GM_FILL].live = false;
#endif
	/* Under Display, because it is more of the same question - how the game
	 * looks. Where there is nothing to pick from it says None and is passed
	 * over, as Cheevos is with no set. */
	out[GM_BEZEL].value = u->bezel ? u->bezel : "None";
	out[GM_BEZEL].live  = u->bezel != NULL;
	out[GM_SHADER].value = SHADER_VALUE(u->shaders ? u->shader : "None");
	out[GM_SHADER].live  = u->shaders;
	out[GM_SCALING].value = u->scaling ? u->scaling : "None";
	out[GM_SCALING].live  = u->scaling != NULL;
	/* Under Shader, the same question again, and only a Game Boy game has
	 * one, or a NES game - anything else says None and is passed over. */
	out[GM_PALETTE].value = u->palette ? u->palette : "None";
	out[GM_PALETTE].live  = u->palette != NULL;
	out[GM_COLOR].value = u->color ? u->color : "None";
	out[GM_COLOR].live  = u->color != NULL;
	out[GM_SKIP].value = u->skip ? u->skip : "None";
	out[GM_SKIP].live  = u->skip != NULL;
	/* Under Palette, and only for a game launched from an .m3u whose core
	 * has more than one disc to offer - the player's rule: no Disc row on
	 * anything that cannot have a second disc. */
	out[GM_DISC].value = u->disc ? u->disc : "None";
	out[GM_DISC].live  = u->disc != NULL;
	/* Only for a game with a file of them on the card. */
	out[GM_CHEATS].value = u->cheats ? u->cheats : "None";
	out[GM_CHEATS].live  = u->cheats != NULL;
	/* Under Hotkeys, where Stylus Mode is bound: which stick is the stylus. */
	out[GM_STYLUS].value = u->stylus ? u->stylus : "None";
	out[GM_STYLUS].live  = u->stylus != NULL;
	/* No Resolution or Edge Coverage here: read when the core starts, so chosen in Game Overrides and the shelf's Defaults. */

	/* Most of a library has no set, and a row that says so plainly is better
	 * than one that is missing: "none" answers the question the player opened
	 * the menu to ask. Drawn quiet, and does nothing when chosen - so the
	 * cursor steps over it rather than resting on a row that ignores A. */
	if (u->total > 0)
		snprintf(b->cheevos, sizeof b->cheevos, "%d / %d", u->earned, u->total);
	else {
		snprintf(b->cheevos, sizeof b->cheevos, "none");
		out[GM_CHEEVOS].live = false;
	}
	out[GM_CHEEVOS].value = b->cheevos;
	return GM_ROWS;
}

int gm_compact(menu_row *rows, int n, int *ids)
{
	int i, k = 0;

	for (i = 0; i < n; i++) {
		if ((i == GM_DISPLAY || i == GM_FILL || i == GM_BEZEL || i == GM_SHADER || i == GM_SCALING || i == GM_PALETTE || i == GM_COLOR || i == GM_SKIP || i == GM_DISC || i == GM_CHEATS || i == GM_STYLUS) && !rows[i].live)
			continue;
		if ((i == GM_SAVE || i == GM_LOAD || i == GM_TYPE || i == GM_SPLORE) && !rows[i].live) continue;
		rows[k] = rows[i];
		ids[k++] = i;
	}
	return k;
}

int gm_native_rows(bool in_splore, const char *display, menu_row *out)
{
	static const char *label[GMN_ROWS] = { "Continue", "Display Mode", "Reset", "Splore", "Quit" };
	int i;

	for (i = 0; i < GMN_ROWS; i++) out[i] = (menu_row){ label[i], NULL, true };
	out[GMN_DISPLAY].value = display;   /* the shelf's own Display, same names */
	out[GMN_SPLORE].live = !in_splore;
	return GMN_ROWS;
}
