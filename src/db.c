/* SPDX-License-Identifier: MIT */
/* See db.h. No SDL and no platform header, deliberately, so the check can link
 * it without a window - the same reason atomic.c is kept clean. */
#include <dlfcn.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#if defined(PLATFORM_ANDROID)
#include <sys/system_properties.h>
#endif

#include "cards.h"
#include "clock.h"
#include "db.h"

/* --- libsqlite3, declared rather than included ---------------------------
 * There is no sqlite3.h on the device or in the sysroot. These nine entry
 * points are the whole surface this file uses, and the C ABI for them has been
 * stable since 3.x. The device ships 3.12.2. */
typedef struct sqlite3 sqlite3;
typedef struct sqlite3_stmt sqlite3_stmt;

static int  (*sq_open_v2)(const char *, sqlite3 **, int, const char *);
static int  (*sq_close)(sqlite3 *);
static int  (*sq_exec)(sqlite3 *, const char *, void *, void *, char **);
static int  (*sq_prepare)(sqlite3 *, const char *, int, sqlite3_stmt **, const char **);
static int  (*sq_step)(sqlite3_stmt *);
static int  (*sq_finalize)(sqlite3_stmt *);
static int  (*sq_bind_text)(sqlite3_stmt *, int, const char *, int, void *);
static int  (*sq_bind_int)(sqlite3_stmt *, int, int);
static const unsigned char *(*sq_column_text)(sqlite3_stmt *, int);
static void (*sq_free)(void *);

#define SQ_OK    0
#define SQ_BUSY  5
#define SQ_ROW   100
#define SQ_DONE  101
#define SQ_OPEN_RW_CREATE 0x00000006      /* READWRITE | CREATE */
#define SQ_TRANSIENT ((void *)-1)

struct db { sqlite3 *h; };

static int loaded;      /* 0 not tried, 1 ok, -1 failed */

static void *dl_sqlite(void)
{
	static const char *names[] = {
		"libsqlite3.so.0",      /* what the device actually ships */
		"libsqlite3.so",        /* and the Android app's own build */
		"libsqlite3.dylib",     /* so the check runs on a dev machine */
	};
	for (unsigned i = 0; i < sizeof names / sizeof *names; i++) {
		void *h = dlopen(names[i], RTLD_NOW);
		if (h) return h;
	}
	return NULL;
}

bool db_available(void)
{
	void *h;

	if (loaded) return loaded > 0;
	loaded = -1;
	if (!(h = dl_sqlite())) return false;

	sq_open_v2    = dlsym(h, "sqlite3_open_v2");
	sq_close      = dlsym(h, "sqlite3_close");
	sq_exec       = dlsym(h, "sqlite3_exec");
	sq_prepare    = dlsym(h, "sqlite3_prepare_v2");
	sq_step       = dlsym(h, "sqlite3_step");
	sq_finalize   = dlsym(h, "sqlite3_finalize");
	sq_bind_text  = dlsym(h, "sqlite3_bind_text");
	sq_bind_int   = dlsym(h, "sqlite3_bind_int");
	sq_column_text = dlsym(h, "sqlite3_column_text");
	sq_free       = dlsym(h, "sqlite3_free");

	if (!sq_open_v2 || !sq_close || !sq_exec || !sq_prepare || !sq_step ||
	    !sq_finalize || !sq_bind_text || !sq_bind_int || !sq_column_text)
		return false;
	loaded = 1;
	return true;
}

/* --- the defaults, compiled in ------------------------------------------
 * Shipped in the binary rather than as a .db in the payload, so there is no
 * second artifact to drift from this code and a deleted database self-heals
 * into a working one. These values are what config/tortos.cfg shipped. */
static const db_default device_defaults[] = {
	/* A RUNG, 0..PLAT_VOL_MAX, which is what a nudge stores. config/tortos.cfg
	 * shipped 40 percent and the launcher converted; keeping the percentage
	 * here would put two units under one key, and 15 percent would then be
	 * indistinguishable from rung 15. (40 * 20 + 50) / 100 = 8. */
	{ "volume",     "8"  },
	{ "brightness", "7"  },
	{ "audioout",   "auto" },  /* auto | speaker - see src/audioout.h */
	{ "autooff",    "60" },    /* Auto Sleep, seconds without input, 0 is off -
	                              NextUI's Screen timeout default */
	{ "autopoweroff", "0"  },  /* Auto Off, seconds without input, 0 is off -
	                              mutually exclusive with autooff */
	{ "wifi",       "0"  },    /* what THIS device was last doing, not the */
	{ "bluetooth",  "0"  },    /* shipped default - seeding merges the two */
	{ "font",       "quicksand" },   /* UI Settings > Body Font (plorpos-8m1.3) */
	{ "headfont",   "fredoka" },     /* UI Settings > Header Font (plorpos-3yv.60) */
	{ "cards",      CARDS_DEFAULT },
	{ "gamelist_layout", GAMELIST_DEFAULT },
	{ "sys_order",  "year" },  /* SYS_ORDER_DEFAULT, config.h */
};

static const db_default library_defaults[] = {
	{ "timezone",       "America/New_York" },
	{ "startup_system", "NES" },

	/* No turbo.<tag>: X and Y were turbo A and B here until plorpos-tkh.
	 * Turbo is chosen in the game now (Turbo Assign) and lasts only for it;
	 * db_open drops the rows a card still carries. */

	/* Core options. The segment after "coreopt." is the system tag and an
	 * EMPTY one means global, which is why the first key has two dots. A
	 * tagged entry overrides a global of the same name. */
	{ "coreopt..mgba_sgb_borders",  "OFF" },
	{ "coreopt.GB.mgba_gb_model",   "Game Boy" },
	/* The Game Boy and Color shelves' core is Gambatte (plorpos-f1p.77, plorpos-ssa). Its own default corrects GBC
	 * colors; the picture mgba drew was uncorrected, so that stays. The palette is sent at every launch
	 * (palette.<TAG>.<file>). */
	{ "coreopt..gambatte_gbc_color_correction", "disabled" },
	/* arqGBA v2.4 (plorpos-lxzb.6, owner 2026-12-15): full bit depth and bass like
	 * armGBA 1.6 had, not the GBA speaker's; plorpOS's own hotkeys fast-forward, so
	 * the core leaves L2/R2 and L3 alone; flash saves skip their per-byte timeout
	 * (the saved bytes are the same). */
	{ "coreopt.GBA.arq_gba_gba_audio_output", "disabled" },
	{ "coreopt.GBA.arq_gba_l2_r2",            "off" },
	{ "coreopt.GBA.arq_gba_l3_button",        "off" },
	{ "coreopt.GBA.arq_gba_fast_flash_saves", "enabled" },
	/* The same buttons on the shelves where arqGBA is a choice (plorpos-ov4a), and no start-up logo: it is six
	 * seconds of its own boot ROM, where Gambatte starts the game at once. */
	{ "coreopt.GB.arq_gba_gb_boot_rom",       "disabled" },
	{ "coreopt.GBC.arq_gba_gb_boot_rom",      "disabled" },
	{ "coreopt.GB.arq_gba_l2_r2",             "off" },
	{ "coreopt.GB.arq_gba_l3_button",         "off" },
	{ "coreopt.GBC.arq_gba_l2_r2",            "off" },
	{ "coreopt.GBC.arq_gba_l3_button",        "off" },
	/* snes9x2010 ships with frameskip disabled. Star Fox (Super FX) runs at
	 * 91.6% on the Flip without it; auto drops only the drawing of a late
	 * frame, never emulation or the Super FX clock (plorpos-f1p.28). */
	{ "coreopt.SFC.snes9x_2010_frameskip", "auto" },
	/* The Flip's SNES core (plorpos-f1p.70): the same auto frameskip, under its own key. */
	{ "coreopt.SFC.snes9x_2005_frameskip", "auto" },
	/* PicoDrive's own default, PAR, reports square pixels: Genesis 1.4286,
	 * Master System 1.3333. CRT is a television's shape, within 3% of what
	 * genesis_plus_gx reported for all three Sega systems before PicoDrive
	 * replaced it - so the picture keeps the shape it had (plorpos-xpt.7). */
	{ "coreopt..picodrive_aspect",  "CRT" },
	/* No mgba_gb_colors: a Game Boy game's palette is its own, palette.GB.<file>
	 * and Auto without one, sent at every launch after these (plorpos-gkd.76). */
	/* Neo Geo boots the AES BIOS, Europe/Asia (English): neo-epo.bin in
	 * Bios/neogeo.zip. Not the Universe BIOS, which it was until
	 * plorpos-gkd.57: RetroAchievements supports no Neo Geo set under
	 * UniBIOS, since it allows cheats, and its sets hold their achievements
	 * reset while it runs - Metal Slug's Mission 1 cleared, nothing unlocked.
	 * A game with no BIOS dipswitch keeps its own default BIOS - FBNeo hides
	 * the option for it. */
	{ "coreopt.NEOGEO.fbneo-neogeo-mode", "AES_EUR" },
	/* Saturn (plorpos-0spp.16): no 6Player. Yabanjin's Auto plugs one in for a disc that lists it (the 240p Test
	 * Suite, the party games), and with it in no button reached the game under Diatom (Zero 28, 2026-12-15). One
	 * player holds a handheld. */
	{ "coreopt.SATURN.yabanjin_multitap_port1", "disabled" },
#if defined(PLATFORM_MIYOO)
	/* The Flip's FBNeo runs the 68000 on Cyclone (ARM assembly; the core's default is its C emulator): CPS-1 and
	 * CPS-2 hold full speed with it and not without. On from the first FBNeo release there, because a state made
	 * with one 68000 crashes the other and nothing in the state says which made it (plorpos-f1p.95.7, .12). */
	{ "coreopt..fbneo-cyclone", "enabled" },
#endif
#if defined(PLATFORM_GKD) && !defined(PLATFORM_RGDS)
	/* PlayStation 3D at twice the resolution, on the GKD only (the RG DS defines PLATFORM_GKD too: native there, owner
	 * 2026-12-17, plorpos-0spp.40; its PlayStation shelf has the Resolution row to pick 2x): a 1600-wide
	 * panel shows the difference and its A72s can afford it. The Brick's
	 * A53s run pcsx_rearmed at native resolution, as NextUI ships it. */
	{ "coreopt.PS.pcsx_rearmed_neon_enhancement_enable", "enabled" },
#endif
	/* arqN64's GL renderer, Edge Coverage (the N64's edge anti-aliasing) off on every device (plorpos-0spp.1.8).
	 * Where the driver offers framebuffer fetch (Panfrost on the Rotate, the Brick's PowerVR) Auto runs it in the
	 * shader: three times the GPU's fragment time, Ocarina of Time 31-46 fps on the Rotate where off holds 60. The
	 * H700's Mali blob offers no fetch and never runs it, so off changes nothing there. The core's own option. */
	{ "coreopt..arq_n64_gl_coverage", "disabled" },
#if defined(PLATFORM_BRICK) || defined(PLATFORM_OAKMOSS)
	/* Dreamcast on the A133P (the Brick, Zero 40 and Zero 28): the PowerVR GE8300 is the limit at Flycastrophe's own
	 * 640x480. Sonic Adventure 2's City Escape drew 33-35 frames a second there and 54-56 at 320x240 on the Brick
	 * (plorpos-0spp.12.2, owner yes 2026-12-16). The H700 and the Rotate keep 640x480: no gain at 320x240 on the H700,
	 * where the GPU is not the limit (plorpos-0spp.11). The core's own option. */
	{ "coreopt.DC.reicast_internal_resolution", "320x240" },
#endif
	/* Dreamcast memory cards (plorpos-0spp.11, owner 2026-12-16): one VMU per game in Saves/Dreamcast/, where every
	 * other system's saves are and where Syncthing shares them, instead of Flycastrophe's default of one card shared by
	 * every game in Bios/dc/. The core's own option. */
	{ "coreopt.DC.reicast_per_content_vmus", "VMU A1" },
#if defined(PLATFORM_ROTATE) || defined(PLATFORM_GKD)
	/* The Nintendo DS (plorpos-3yv.47): melonDS DS stacks the two screens
	 * top over bottom in one frame and Diatom lays them out (Display Mode,
	 * its ds-a/ds-b); one layout, no gap, so the frame is always that
	 * shape. The panel is the stylus: touch mode, and no cursor drawn
	 * over the bottom screen. JIT and the threaded renderer are what hold
	 * 60 fps on the T618 (ds-spike.md: no JIT misses 27% of frames). */
	{ "coreopt.NDS.melonds_touch_mode",                "touch" },
	{ "coreopt.NDS.melonds_show_cursor",               "disabled" },
	{ "coreopt.NDS.melonds_number_of_screen_layouts",  "1" },
	{ "coreopt.NDS.melonds_screen_layout1",            "top-bottom" },
	{ "coreopt.NDS.melonds_screen_gap",                "0" },
	{ "coreopt.NDS.melonds_jit_enable",                "enabled" },
	{ "coreopt.NDS.melonds_render_mode",               "software" },
	{ "coreopt.NDS.melonds_threaded_renderer",         "enabled" },
	{ "coreopt.NDS.melonds_show_current_layout",       "disabled" },
#endif
#if !defined(PLATFORM_GKD) && !defined(PLATFORM_ROTATE)
	/* The Brick (plorpos-reo.21): the d-pad is the stylus (Stylus Mode), so
	 * the core's pointer is "touch" and it draws no cursor over the bottom
	 * screen - Diatom stamps its own. One stacked layout, no gap, as the GKD;
	 * Diatom shows one screen at a time. No performance option is set: the
	 * 59.83 fps measured was on the core's defaults. */
	{ "coreopt.NDS.melonds_touch_mode",                "touch" },
	{ "coreopt.NDS.melonds_show_cursor",               "disabled" },
	{ "coreopt.NDS.melonds_number_of_screen_layouts",  "1" },
	{ "coreopt.NDS.melonds_screen_layout1",            "top-bottom" },
	{ "coreopt.NDS.melonds_screen_gap",                "0" },
#endif
#if defined(PLATFORM_H700) && !defined(PLATFORM_ROTATE) && !defined(PLATFORM_MIYOO)
	/* The BaseOS H700 family (RG34XXSP, RG SP, RG35XXSP, RG28XX; plorpos-oe0.53). PokeDaisy DS declares
	 * dsperate_threads with "free" first, which is right on the Brick, but on the 34XXSP "layout" is clearly
	 * faster for it (HeartGold: emulation 9.24 ms vs 10.68, 21 vs 363 unpresented frames; Black 2 equal).
	 * The key is per system, so the DS shelf core (DSperate) reads it too: layout is already its default
	 * (anything but "free" is layout), so for it this changes nothing. Seeded only when absent, at every
	 * open, so it also reaches an existing card and never overwrites a saved choice. */
	{ "coreopt.NDS.dsperate_threads",                  "layout" },
#endif
#if defined(PLATFORM_GKD) && defined(PLATFORM_BASEDOS) && !defined(PLATFORM_RGDS)
	/* The GKD 350H Ultra on BasedOS (plorpos-me11.6). DSperate 4.x's default dsperate_threads=layout pins the
	 * aux/2D-A/2D-B/emu threads to the first four cpus, which on the RK3576 are the LITTLE A53s (cpu4-7 are the
	 * A72s): MKDS ran ~32 fps, vs 59.83 with the pinning released. "free" is also PokeDaisy DS's own default. Seeded
	 * only when absent, at every open, so existing cards get it and a saved choice is never overwritten. */
	{ "coreopt.NDS.dsperate_threads",                  "free" },
#endif
#if defined(PLATFORM_ANDROID)
	/* As on the GKD: the first four cores are the slow ones of any phone chip. */
	{ "coreopt.NDS.dsperate_threads",                  "free" },
#endif
#if defined(PLATFORM_GKD)
	/* No panel on the GKD (plorpos-46o.4): "touch" is still the pointer,
	 * which Diatom moves with the stick and presses with Stylus - R2,
	 * which the DS has no button for. Its own cursor is Diatom's, so
	 * melonDS draws none. FF and rewind stay off the stick, which is the
	 * cursor while a DS game runs. */
	{ "hotkey.NDS",                                    "x:swap,d.r2:stylus" },
#endif
#if defined(PLATFORM_ROTATE)
	/* The real mic, always listening like a DS's (plorpos-3yv.75): the
	 * core's default is Hold, on RetroPad L3, which the Rotate does not
	 * have - so out of the box the mic would never open. */
	{ "coreopt.NDS.melonds_mic_input",                 "microphone" },
	{ "coreopt.NDS.melonds_mic_input_active",          "always" },
	/* Display Mode on Menu+X out of the box: the DS's own X stays a game
	 * button alone (plorpos-3yv.47). */
	{ "hotkey.NDS",                                    "x:swap" },
#endif
#if defined(PLATFORM_ANDROID)
	/* The last A133_DEFAULTS rows are for the A133 only (Mini Zero 28), whose PowerVR GE8300 is the limit; db_defaults
	 * leaves them out elsewhere. Dreamcast as on plorpOS's A133P above. arqN64's simpler shaders: F-Zero X's first race
	 * runs at 56 fps with them, 40 without (pdroid-40n.31). */
#define A133_DEFAULTS 2
	{ "coreopt.DC.reicast_internal_resolution",        "320x240" },
	{ "coreopt..arq_n64_gl_shaders",                   "fast" },
#endif
};

const db_default *db_defaults(db_scope scope, size_t *count)
{
	if (scope == DB_DEVICE) {
		*count = sizeof device_defaults / sizeof *device_defaults;
		return device_defaults;
	}
	*count = sizeof library_defaults / sizeof *library_defaults;
#if defined(PLATFORM_ANDROID)
	char hw[PROP_VALUE_MAX] = "";

	__system_property_get("ro.hardware", hw);
	if (strncmp(hw, "sun50iw10", 9)) *count -= A133_DEFAULTS;
#endif
	return library_defaults;
}

/* --- schema --------------------------------------------------------------
 * WAL and synchronous=NORMAL for both. NORMAL leaves the same ~33 s writeback
 * window an unsynced write has, which is the right trade for a volume level:
 * losing the last nudge to a power cut costs nothing, and FULL costs 5x per
 * write to prevent it. Measured, see tools/storeprobe.c. */
static const char SCHEMA[] =
	"PRAGMA journal_mode=WAL;"
	"PRAGMA synchronous=NORMAL;"
	"CREATE TABLE IF NOT EXISTS settings("
	"  key TEXT PRIMARY KEY NOT NULL,"
	"  value TEXT NOT NULL"
	");";

/* The card's games, one row each. Library scope only - a handheld has no
 * business holding a synopsis for a card that is not in it. See db.h. */
static const char GAMES_SCHEMA[] =
	"CREATE TABLE IF NOT EXISTS games("
	"  folder TEXT NOT NULL,"
	"  file TEXT NOT NULL,"
	"  title TEXT,"
	"  year TEXT,"
	"  publisher TEXT,"
	"  developer TEXT,"
	"  players TEXT,"
	"  genres TEXT,"
	"  esrb TEXT,"
	"  note TEXT,"
	"  synopsis TEXT,"
	"  scraped INTEGER,"
	"  custom_title TEXT,"
	"  PRIMARY KEY(folder, file)"
	");";

static bool run(db *d, const char *sql)
{
	char *err = NULL;
	int rc = sq_exec(d->h, sql, NULL, NULL, &err);
	if (err && sq_free) sq_free(err);
	return rc == SQ_OK;
}

/* The retired turbo.<tag> rows (plorpos-tkh): fixed X/Y turbo is gone, so
 * nothing reads them, and left in place they would only say otherwise in a
 * dump. Collected first, then deleted - not from inside the walk. */
static bool turbo_key(const char *key, const char *value, void *ctx)
{
	char (*keys)[32] = ctx;
	int i;

	(void)value;
	for (i = 0; i < 16 && keys[i][0]; i++) ;
	if (i < 16) snprintf(keys[i], sizeof keys[i], "%s", key);
	return i < 15;
}

static void drop_turbo(db *d)
{
	char keys[16][32] = { { 0 } };
	int i;

	db_each_prefix(d, "turbo.", turbo_key, keys);
	for (i = 0; i < 16 && keys[i][0]; i++) db_del(d, keys[i]);
}

/* armGBA 1.6 is gone (plorpos-lxzb.1): a game or shelf whose engine.<TAG>[/<file>] row names its core, "armgba16", loses
 * the row and plays on the shelf's default, arqGBA. (shelf_core's fallback for an unknown name does the same; this keeps
 * the db clean.) */
#define ENGINE_KEY_MAX 512

static bool armgba16_key(const char *key, const char *value, void *ctx)
{
	char (*keys)[ENGINE_KEY_MAX] = ctx;
	size_t i;

	if (strcmp(value, "armgba16")) return true;
	for (i = 0; i < 64 && keys[i][0]; i++) ;
	if (i < 64) snprintf(keys[i], ENGINE_KEY_MAX, "%s", key);
	return i < 63;
}

void db_drop_armgba16(db *d)
{
	static char keys[64][ENGINE_KEY_MAX];
	int i, pass;

	/* Batches of 64, so a card with more (a whole shelf turned to it) takes a few passes. */
	for (pass = 0; pass < 16; pass++) {
		memset(keys, 0, sizeof keys);
		db_each_prefix(d, "engine.", armgba16_key, keys);
		for (i = 0; i < 64 && keys[i][0]; i++) db_del(d, keys[i]);
		if (!keys[63][0]) break;
	}
}

db *db_open(const char *path, db_scope scope)
{
	db *d;
	const db_default *def;
	size_t n, i;
	int rc;

	if (!path || !*path || !db_available()) return NULL;
	if (!(d = calloc(1, sizeof *d))) return NULL;

	if (sq_open_v2(path, &d->h, SQ_OPEN_RW_CREATE, NULL) != SQ_OK) {
		if (d->h) sq_close(d->h);
		free(d);
		return NULL;
	}
	/* A full card has no room for the -shm beside the database, and then not
	 * even reading works: every setting and favorite looked lost. With the
	 * database to itself sqlite keeps that part in memory (plorpos-0spp.67). */
	rc = sq_exec(d->h, SCHEMA, NULL, NULL, NULL);
	if (rc == SQ_BUSY) { db_close(d); return NULL; }   /* another process has it: not for this one alone */
	if (rc != SQ_OK) {
		sq_close(d->h);
		d->h = NULL;
		if (sq_open_v2(path, &d->h, SQ_OPEN_RW_CREATE, NULL) != SQ_OK ||
		    !run(d, "PRAGMA locking_mode=EXCLUSIVE;") || !run(d, SCHEMA)) {
			db_close(d);
			return NULL;
		}
	}
	if (scope == DB_LIBRARY && !run(d, GAMES_SCHEMA)) { db_close(d); return NULL; }
	/* A card's database from before titles has no title column. Adding it is
	 * the whole migration, and trying it on every open is simpler than asking
	 * first: on a database that already has it, sqlite refuses with
	 * "duplicate column name" and nothing changes. */
	if (scope == DB_LIBRARY) run(d, "ALTER TABLE games ADD COLUMN title TEXT;");
	/* And the player's own name for a game, from the shelf's X menu
	 * (plorpos-gkd.86.4), by the same migration. */
	if (scope == DB_LIBRARY) run(d, "ALTER TABLE games ADD COLUMN custom_title TEXT;");

	/* The device database holds the RetroAchievements session token, so it
	 * asks for 0600. Sidecars included: a -wal holding the same pages at 0644
	 * would be the same secret in a different file. After the schema and not
	 * before, because journal_mode=WAL is what creates them.
	 *
	 * ON THE CARD THIS ACHIEVES NOTHING. /mnt/SDCARD is exfat mounted
	 * fmask=0022; exfat has no Unix permissions, so everything on it reads
	 * back 0755 whatever was asked for. Measured 2026-09-06.
	 *
	 * So do not delete this as dead, and do not trust it as protection. It is
	 * honored on ext4, on a development host, and on any card that is not
	 * exfat. */
	if (scope == DB_DEVICE) {
		char side[1100];
		chmod(path, 0600);
		snprintf(side, sizeof side, "%s-wal", path); chmod(side, 0600);
		snprintf(side, sizeof side, "%s-shm", path); chmod(side, 0600);
	}

	/* Seed only what is absent, so a default never overwrites a choice. That
	 * is the bug the old tortos.cfg had until 2026-08: it was applied over
	 * the top of levels.cfg at every boot, putting the config ahead of the
	 * player. */
	def = db_defaults(scope, &n);
	for (i = 0; i < n; i++)
		if (!db_has(d, def[i].key))
			db_set_str(d, def[i].key, def[i].value);
	if (scope == DB_LIBRARY) drop_turbo(d);
	if (scope == DB_DEVICE) db_drop_armgba16(d);
#if defined(PLATFORM_RGDS)
	/* The RG DS was seeded "enabled" (2x) by the line above's table until 2026-12-17, and nothing let anyone change it, so
	 * a stored "enabled" there is the seed's. Once: native now, and the PlayStation shelf's Resolution row for 2x. */
	if (scope == DB_LIBRARY && !db_has(d, "migrated.ps1native")) {
		char v[16];

		if (db_get_str(d, "coreopt.PS.pcsx_rearmed_neon_enhancement_enable", v, sizeof v, NULL) && !strcmp(v, "enabled"))
			db_set_str(d, "coreopt.PS.pcsx_rearmed_neon_enhancement_enable", "disabled");
		db_set_str(d, "migrated.ps1native", "1");
	}
#endif

	return d;
}

void db_close(db *d)
{
	if (!d) return;
	if (d->h) sq_close(d->h);
	free(d);
}

bool db_get_str(db *d, const char *key, char *out, size_t n, const char *fallback)
{
	sqlite3_stmt *st = NULL;
	const unsigned char *v;
	bool got = false;

	if (out && n) out[0] = '\0';
	if (d && key && out && n &&
	    sq_prepare(d->h, "SELECT value FROM settings WHERE key=?;", -1, &st, NULL) == SQ_OK) {
		sq_bind_text(st, 1, key, -1, SQ_TRANSIENT);
		if (sq_step(st) == SQ_ROW && (v = sq_column_text(st, 0))) {
			snprintf(out, n, "%s", (const char *)v);
			got = true;
		}
		sq_finalize(st);
	}
	if (!got && out && n) snprintf(out, n, "%s", fallback ? fallback : "");
	return got;
}

int db_get_int(db *d, const char *key, int fallback)
{
	char buf[64];
	char *end;
	long v;

	if (!db_get_str(d, key, buf, sizeof buf, NULL) || !buf[0]) return fallback;
	v = strtol(buf, &end, 10);
	/* A value that is not a number is not a zero. Saying so beats silently
	 * turning a typo into a setting. */
	if (end == buf || *end) return fallback;
	return (int)v;
}

bool db_has(db *d, const char *key)
{
	sqlite3_stmt *st = NULL;
	bool found = false;

	if (!d || !key) return false;
	if (sq_prepare(d->h, "SELECT 1 FROM settings WHERE key=?;", -1, &st, NULL) != SQ_OK)
		return false;
	sq_bind_text(st, 1, key, -1, SQ_TRANSIENT);
	found = sq_step(st) == SQ_ROW;
	sq_finalize(st);
	return found;
}

bool db_set_str(db *d, const char *key, const char *val)
{
	sqlite3_stmt *st = NULL;
	bool ok;

	if (!d || !key || !val) return false;
	/* INSERT OR REPLACE rather than UPSERT: 3.12.2 predates ON CONFLICT,
	 * and the device is the oldest sqlite this has to run against. */
	if (sq_prepare(d->h, "INSERT OR REPLACE INTO settings(key,value) VALUES(?,?);",
	               -1, &st, NULL) != SQ_OK)
		return false;
	sq_bind_text(st, 1, key, -1, SQ_TRANSIENT);
	sq_bind_text(st, 2, val, -1, SQ_TRANSIENT);
	ok = sq_step(st) == SQ_DONE;
	sq_finalize(st);
	return ok;
}

bool db_set_int(db *d, const char *key, int val)
{
	char buf[32];
	snprintf(buf, sizeof buf, "%d", val);
	return db_set_str(d, key, buf);
}

bool db_del_prefix(db *d, const char *prefix)
{
	sqlite3_stmt *st = NULL;
	bool ok;

	if (!d || !prefix || !*prefix) return false;
	if (sq_prepare(d->h, "DELETE FROM settings WHERE substr(key, 1, length(?1)) = ?1;", -1, &st, NULL) != SQ_OK)
		return false;
	sq_bind_text(st, 1, prefix, -1, SQ_TRANSIENT);
	ok = sq_step(st) == SQ_DONE;
	sq_finalize(st);
	return ok;
}

bool db_del(db *d, const char *key)
{
	sqlite3_stmt *st = NULL;
	bool ok;

	if (!d || !key) return false;
	if (sq_prepare(d->h, "DELETE FROM settings WHERE key=?;", -1, &st, NULL) != SQ_OK)
		return false;
	sq_bind_text(st, 1, key, -1, SQ_TRANSIENT);
	ok = sq_step(st) == SQ_DONE;
	sq_finalize(st);
	return ok;
}

/* --- the games table ------------------------------------------------------ */

void db_game_titles(db *d, const char *folder,
                    void (*fn)(void *ctx, const char *file, const char *title),
                    void *ctx)
{
	sqlite3_stmt *st = NULL;

	if (!d || !folder || !fn) return;
	/* The player's name over the gamelist's, wherever there is one. */
	if (sq_prepare(d->h, "SELECT file,COALESCE(NULLIF(custom_title,''),title) FROM games"
	               " WHERE folder=? AND (title<>'' OR custom_title<>'');",
	               -1, &st, NULL) != SQ_OK)
		return;
	sq_bind_text(st, 1, folder, -1, SQ_TRANSIENT);
	while (sq_step(st) == SQ_ROW) {
		const unsigned char *file = sq_column_text(st, 0), *title = sq_column_text(st, 1);

		if (file && title) fn(ctx, (const char *)file, (const char *)title);
	}
	sq_finalize(st);
}

bool db_game_rename(db *d, const char *folder, const char *file, const char *title)
{
	sqlite3_stmt *st = NULL;
	bool ok;

	if (!d || !folder || !file) return false;
	/* No ON CONFLICT on the device's sqlite 3.12.2 (see db_game_set): make
	 * the row if the game has none - nothing scraped or imported it - then
	 * set the one column. */
	if (sq_prepare(d->h, "INSERT OR IGNORE INTO games(folder,file) VALUES(?1,?2);",
	               -1, &st, NULL) != SQ_OK)
		return false;
	sq_bind_text(st, 1, folder, -1, SQ_TRANSIENT);
	sq_bind_text(st, 2, file,   -1, SQ_TRANSIENT);
	ok = sq_step(st) == SQ_DONE;
	sq_finalize(st);
	if (!ok || sq_prepare(d->h, "UPDATE games SET custom_title=NULLIF(?3,'')"
	                            " WHERE folder=?1 AND file=?2;", -1, &st, NULL) != SQ_OK)
		return false;
	sq_bind_text(st, 1, folder, -1, SQ_TRANSIENT);
	sq_bind_text(st, 2, file,   -1, SQ_TRANSIENT);
	sq_bind_text(st, 3, title ? title : "", -1, SQ_TRANSIENT);
	ok = sq_step(st) == SQ_DONE;
	sq_finalize(st);
	return ok;
}

int db_game_import(db *d, const char *folder, const char *file,
                   const game_meta *m, bool overwrite)
{
	game_meta had;

	if (overwrite || !db_game_get(d, folder, file, &had))
		return db_game_set(d, folder, file, m) ? 1 : -1;
	/* A row a scrape wrote before titles existed still wants one, and
	 * without this an import that fills gaps would never give it. */
	if (had.title[0] || !m->title[0]) return 0;
	snprintf(had.title, sizeof had.title, "%s", m->title);
	return db_game_set(d, folder, file, &had) ? 1 : -1;
}

static void col_str(sqlite3_stmt *st, int i, char *out, size_t n)
{
	const unsigned char *v = sq_column_text(st, i);
	snprintf(out, n, "%s", v ? (const char *)v : "");
}

bool db_game_get(db *d, const char *folder, const char *file, game_meta *out)
{
	sqlite3_stmt *st = NULL;
	bool got = false;

	if (out) memset(out, 0, sizeof *out);
	if (!d || !folder || !file || !out) return false;
	if (sq_prepare(d->h,
	               "SELECT year,publisher,developer,players,genres,esrb,note,synopsis,"
	               "title"
	               /* A row only a rename made (db_game_rename) describes
	                * nothing - every column but the name is empty - so it is
	                * no row here: an import fills it whole, and the info
	                * screen says nothing was scraped. */
	               " FROM games WHERE folder=? AND file=? AND COALESCE(scraped,year,"
	               "publisher,developer,players,genres,esrb,note,synopsis,title) IS NOT NULL;",
	               -1, &st, NULL) != SQ_OK)
		return false;
	sq_bind_text(st, 1, folder, -1, SQ_TRANSIENT);
	sq_bind_text(st, 2, file, -1, SQ_TRANSIENT);
	if (sq_step(st) == SQ_ROW) {
		col_str(st, 0, out->year,      sizeof out->year);
		col_str(st, 1, out->publisher, sizeof out->publisher);
		col_str(st, 2, out->developer, sizeof out->developer);
		col_str(st, 3, out->players,   sizeof out->players);
		col_str(st, 4, out->genres,    sizeof out->genres);
		col_str(st, 5, out->esrb,      sizeof out->esrb);
		col_str(st, 6, out->note,      sizeof out->note);
		col_str(st, 7, out->synopsis,  sizeof out->synopsis);
		col_str(st, 8, out->title,     sizeof out->title);
		got = true;
	}
	sq_finalize(st);
	return got;
}

bool db_game_set(db *d, const char *folder, const char *file, const game_meta *m)
{
	sqlite3_stmt *st = NULL;
	bool ok;

	if (!d || !folder || !file || !m) return false;
	/* INSERT OR REPLACE for the same reason db_set_str uses it: the device
	 * ships sqlite 3.12.2, which predates ON CONFLICT.
	 *
	 * An empty title keeps the one the row already has. A gamelist is the only
	 * source of titles; a ScreenScraper reply and a --meta record from an older
	 * importer carry none, and a whole-row replace would otherwise blank the
	 * shelf name a gamelist gave. The VALUES are evaluated before the old row
	 * is replaced, so the subquery still sees it.
	 *
	 * The player's own name (custom_title) is never an import's to change, so
	 * it is carried over the same way, always: a gamelist imported again over
	 * a renamed game keeps the rename. */
	if (sq_prepare(d->h,
	               "INSERT OR REPLACE INTO games(folder,file,year,publisher,developer,"
	               "players,genres,esrb,note,synopsis,scraped,title,custom_title)"
	               " VALUES(?1,?2,?3,?4,?5,?6,?7,?8,?9,?10,?11,"
	               "COALESCE(NULLIF(?12,''),"
	               "(SELECT title FROM games WHERE folder=?1 AND file=?2)),"
	               "(SELECT custom_title FROM games WHERE folder=?1 AND file=?2));",
	               -1, &st, NULL) != SQ_OK)
		return false;
	sq_bind_text(st,  1, folder,        -1, SQ_TRANSIENT);
	sq_bind_text(st,  2, file,          -1, SQ_TRANSIENT);
	sq_bind_text(st,  3, m->year,       -1, SQ_TRANSIENT);
	sq_bind_text(st,  4, m->publisher,  -1, SQ_TRANSIENT);
	sq_bind_text(st,  5, m->developer,  -1, SQ_TRANSIENT);
	sq_bind_text(st,  6, m->players,    -1, SQ_TRANSIENT);
	sq_bind_text(st,  7, m->genres,     -1, SQ_TRANSIENT);
	sq_bind_text(st,  8, m->esrb,       -1, SQ_TRANSIENT);
	sq_bind_text(st,  9, m->note,       -1, SQ_TRANSIENT);
	sq_bind_text(st, 10, m->synopsis,   -1, SQ_TRANSIENT);
	/* When, so a re-scrape can skip what it already has and a stale row can be
	 * told from one that was never written. Not in game_meta: nothing on a
	 * screen asks for it. */
	sq_bind_int(st, 11, (int)time(NULL));
	sq_bind_text(st, 12, m->title,      -1, SQ_TRANSIENT);
	ok = sq_step(st) == SQ_DONE;
	sq_finalize(st);
	return ok;
}

void db_each_prefix(db *d, const char *prefix, db_each_fn fn, void *ctx)
{
	sqlite3_stmt *st = NULL;
	const unsigned char *k, *v;
	char hi[256];
	size_t n;

	if (!d || !prefix || !fn) return;
	/* A range rather than LIKE: no escaping question for keys that contain
	 * the wildcards, and it uses the primary key index. The upper bound is
	 * the prefix with its last byte incremented, which is the next key that
	 * cannot share it. */
	n = strlen(prefix);
	if (!n || n + 1 >= sizeof hi) return;
	memcpy(hi, prefix, n + 1);
	hi[n - 1]++;

	if (sq_prepare(d->h, "SELECT key,value FROM settings "
	                     "WHERE key >= ? AND key < ? ORDER BY key;",
	               -1, &st, NULL) != SQ_OK)
		return;
	sq_bind_text(st, 1, prefix, -1, SQ_TRANSIENT);
	sq_bind_text(st, 2, hi, -1, SQ_TRANSIENT);
	while (sq_step(st) == SQ_ROW) {
		k = sq_column_text(st, 0);
		v = sq_column_text(st, 1);
		if (!fn(k ? (const char *)k : "", v ? (const char *)v : "", ctx)) break;
	}
	sq_finalize(st);
}

/* Whether a key's VALUE is a credential, by the name it was given.
 *
 * A convention rather than a list, so a key added next year is covered by
 * having been named honestly rather than by somebody remembering this
 * function. Two exist today: ra.token and ss.password. */
static bool secret_key(const char *k)
{
	size_t n = k ? strlen(k) : 0;
	const char *suffix[] = { ".token", ".password" };
	size_t i, m;

	for (i = 0; i < sizeof suffix / sizeof suffix[0]; i++) {
		m = strlen(suffix[i]);
		if (n >= m && strcmp(k + n - m, suffix[i]) == 0) return true;
	}
	return false;
}

void db_dump(db *d, FILE *out)
{
	sqlite3_stmt *st = NULL;
	const unsigned char *k, *v;

	if (!d || !out) return;
	if (sq_prepare(d->h, "SELECT key,value FROM settings ORDER BY key;",
	               -1, &st, NULL) != SQ_OK) {
		fprintf(out, "  (cannot read settings)\n");
		return;
	}
	while (sq_step(st) == SQ_ROW) {
		k = sq_column_text(st, 0);
		v = sq_column_text(st, 1);
		/* THE SECRETS ARE COUNTED, NOT PRINTED. This tool exists because
		 * there is no sqlite3 on the device, so it is run over adb and its
		 * output lands in a terminal, a log, a paste or a screen share. It
		 * printed ra.token from the day the account arrived and would have
		 * printed ss.password from today - and unlike a token, that one is
		 * the credential itself and is reusable.
		 *
		 * A length is still worth having: it is what tells "nothing stored"
		 * apart from "stored, and something is wrong with it". */
		if (secret_key(k ? (const char *)k : "")) {
			fprintf(out, "  %-16s [hidden, %d characters]\n",
			        (const char *)k, v ? (int)strlen((const char *)v) : 0);
			continue;
		}
		fprintf(out, "  %-16s %s\n", k ? (const char *)k : "?",
		        v ? (const char *)v : "");
	}
	sq_finalize(st);
}

/* --- the two open handles ------------------------------------------------ */
static db *g_dev, *g_lib;
static char g_boot_env[1024];

bool db_init(const char *device_path, const char *library_path,
             const char *boot_env_path)
{
	db_shutdown();
	g_dev = db_open(device_path, DB_DEVICE);
	g_lib = db_open(library_path, DB_LIBRARY);
	snprintf(g_boot_env, sizeof g_boot_env, "%s", boot_env_path ? boot_env_path : "");
	return g_dev && g_lib;
}

void db_shutdown(void)
{
	db_close(g_dev); g_dev = NULL;
	db_close(g_lib); g_lib = NULL;
	g_boot_env[0] = '\0';
}

db *db_dev(void) { return g_dev; }
db *db_lib(void) { return g_lib; }

/* --- boot.env, see db.h -------------------------------------------------- */
bool db_write_boot_env(void)
{
	static char last[512];
	char body[512], tz[64];
	char tmp[1100];
	FILE *f;
	int n, btq;

	if (!g_dev || !g_lib || !g_boot_env[0]) return false;

	/* Shell-sourced, so every value is quoted and nothing is computed here.
	 * The launcher already resolved "the player's choice, else the shipped
	 * default" by seeding, which is why this is four lines and launch.sh no
	 * longer needs a fallback for each one. */
	db_get_str(g_lib, "timezone", tz, sizeof tz, "America/New_York");
	btq = db_get_int(g_dev, "bt.quality", 1);
	n = snprintf(body, sizeof body,
	             "# Written by TortOS from the settings database. Derived, not\n"
	             "# authoritative: delete it and the next settings change\n"
	             "# rewrites it. Sourced by launch.sh before tortos.elf runs.\n"
	             "BRIGHTNESS='%d'\n"
	             "WIFI='%d'\n"
	             "BLUETOOTH='%d'\n"
	             /* Muse's Bluetooth Quality (plorpos-g50z): radio.sh starts
	              * the Bluetooth audio daemon with it. 0 High, 1 Balanced,
	              * 2 Most Stable. */
	             "BT_QUALITY='%d'\n"
	             /* A single quote in a timezone name would break the shell that
	              * sources this. None exist, and a value that could is dropped
	              * rather than escaped: a wrong TZ is cheaper than an
	              * unbootable launch.sh. */
	             "TIMEZONE='%s'\n",
	             db_get_int(g_dev, "brightness", 7),
	             db_get_int(g_dev, "wifi", 0) ? 1 : 0,
	             db_get_int(g_dev, "bluetooth", 0) ? 1 : 0,
	             btq >= 0 && btq <= 2 ? btq : 0,
	             strchr(tz, '\'') ? "UTC" : tz);
	if (n < 0 || n >= (int)sizeof body) return false;
#if defined(PLATFORM_MIYOO) || defined(PLATFORM_OAKMOSS) || defined(PLATFORM_BASEDOS)
	/* The Flip's and the oakMOSS boards' ssh switch (plorpos-f1p.62.2, plorpos-auv):
	 * launch.sh starts dropbear. And the GKD's on the BasedOS fork: sshd. */
	{
		int m = snprintf(body + n, sizeof body - (size_t)n, "SSH='%d'\n",
		                 db_get_int(g_dev, "ssh", 0) ? 1 : 0);
		if (m < 0 || m >= (int)sizeof body - n) return false;
		n += m;
	}
#endif
#if defined(PLATFORM_OAKMOSS) || defined(PLATFORM_BASEDOS)
	/* The zone's rule (plorpos-5tm.11): oakMOSS has no zone file for it, and
	 * launch.sh starts Diatom, which would otherwise keep Shanghai's. BasedOS
	 * has no zone files at all (UTC). */
	{
		int z = clock_zone_find(tz);
		int m = snprintf(body + n, sizeof body - (size_t)n, "TZRULE='%s'\n",
		                 z >= 0 ? CLOCK_ZONES[z].posix : "UTC0");
		if (m < 0 || m >= (int)sizeof body - n) return false;
	}
#endif

	/* NOTHING TO DO IF NOTHING CHANGED, and this is not an optimization for
	 * its own sake. levels_save calls this on every nudge of the volume
	 * rocker, including while a game is running - and volume is not one of the
	 * four values here. Writing anyway put a file replacement back on the path
	 * the database was meant to take it off: measured at 3.03 ms median and
	 * 9.27 ms at the tail, against a 16.7 ms frame. */
	/* Unless it is not there. The memo is about avoiding a rewrite, not about
	 * refusing to create the file: this thing's whole license to be a cache is
	 * that deleting it costs nothing, and skipping here would make a deleted
	 * boot.env stay deleted until some unrelated setting moved. */
	/* And the memo starts as what is ON THE CARD, not as nothing. Empty, it
	 * made every launcher start rewrite an unchanged file, and a hard reset
	 * in the ~30 s before that write reached the card - the RG SP's reset
	 * button is easy to hit - left no boot.env: both radios off for that
	 * boot (plorpos-7ny.29). A file that is missing, short or different is
	 * still rewritten, so a lost one still heals at the next start. */
	if (!last[0] && (f = fopen(g_boot_env, "r"))) {
		size_t got = fread(last, 1, sizeof last - 1, f);
		last[got] = '\0';
		fclose(f);
	}
	{
		struct stat sb;
		if (!strcmp(body, last) && stat(g_boot_env, &sb) == 0) return true;
	}

	/* Written to a temporary, synced, renamed, and the directory synced.
	 * rename is what makes it atomic, so launch.sh can never source half a
	 * file. The syncs are what make it survive a hard reset: losing it costs
	 * a boot with the radios off, and on the RG SP that reset is one stray
	 * press away (plorpos-7ny.29). Only a real change gets here (above). */
	snprintf(tmp, sizeof tmp, "%s.new", g_boot_env);
	if (!(f = fopen(tmp, "w"))) return false;
	if (fputs(body, f) == EOF || fflush(f) != 0 || fsync(fileno(f)) != 0) {
		fclose(f);
		unlink(tmp);
		return false;
	}
	if (fclose(f) != 0) { unlink(tmp); return false; }
	if (rename(tmp, g_boot_env) != 0) { unlink(tmp); return false; }
	{
		char dir[1100];
		char *sl;
		int fd;

		snprintf(dir, sizeof dir, "%s", g_boot_env);
		sl = strrchr(dir, '/');
		if (sl) {
			*(sl == dir ? sl + 1 : sl) = '\0';
			if ((fd = open(dir, O_RDONLY)) >= 0) { fsync(fd); close(fd); }
		}
	}

	snprintf(last, sizeof last, "%s", body);
	return true;
}
