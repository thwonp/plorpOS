/* SPDX-License-Identifier: MIT */
/* The GKD 350H Ultra on vendor ROCKNIX, under sway: the device file for
 * PLATFORM=gkd, as platform_brick.c is for the Brick.
 *
 * Video, input and paths are real (plorpos-gkd.3.3), levels and battery too
 * (gkd.3.4), power and sleep too (gkd.7). The rest are stubs answering "not
 * here". diatom's port/gkd.c is the reference for all of it - same
 * window setup, same buttons - so the launcher and a game agree on the
 * device. */
#include "db.h"
#include "platform.h"
#include "audioout.h"
#include "platform_dev.h"
#include "ui.h"
#include "touch.h"
#include "fingers.h"
#include "edge.h"

#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <poll.h>
#include <signal.h>
#include <pthread.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

/* Where everything is, unless TORTOS_* says otherwise - see paths_init(). The
 * SD card, as ROCKNIX mounts it; userdata per device, as on the Brick. */
/* The Anbernic RG DS (plorpos-rgds) shares this file: ROCKNIX, sway, PipeWire
 * and libmali as on the GKD. PLATFORM_RGDS marks where its hardware differs -
 * the pad (InputPlumber's virtual one) and the top panel's backlight - and its
 * own userdata folder. */
/* And the GKD on the BasedOS fork (plorpos-gkd.94, PLATFORM=gkdb): the same
 * device and kernel under another system - no sway, systemd or ConnMan.
 * PLATFORM_BASEDOS marks where that shows here: the card's mount point, the
 * sleep, and the window (to come). The folders under the card, userdata
 * included, are the ROCKNIX build's, so a card moves over with its settings. */
#if defined(PLATFORM_BASEDOS)
#define CARD "/mnt/SDCARD"
#else
#define CARD "/storage/games-external"
#endif
const char *P_ROOT = CARD "/plorpOS";
const char *P_CARD = CARD;
const char *P_ROMS = CARD "/Roms";
#ifdef PLATFORM_RGDS
const char *P_USERDATA = CARD "/.userdata/rgds";
#else
const char *P_USERDATA = CARD "/.userdata/gkd";
#endif
const char *P_SHARED = CARD "/.userdata/shared";
const char *P_WEB = CARD "/plorpOS/res/web";
const char *P_FONT = CARD "/plorpOS/menu.ttf";

/* What a game's process is told about the device - see build_child_env(). */
const char *const plat_child_env[] = {
#ifdef PLATFORM_RGDS
	"PLATFORM=rgds", "DEVICE=rgds",
#else
	"PLATFORM=gkd350h", "DEVICE=gkd350h",
#endif
	"SDCARD_PATH=" CARD,
	"BIOS_PATH=" CARD "/Bios",
	"CHEATS_PATH=" CARD "/Cheats",
	"SAVES_PATH=" CARD "/Saves",
	NULL
};
const char plat_child_libpath[] = "";
const char *const plat_pico8_preload = NULL;
#if defined(PLATFORM_BASEDOS)
/* BusyBox's wget, as on the H700: the shim's folder first. (unverified) */
const char *const plat_pico8_path = CARD "/plorpOS/pico8";
#else
const char *const plat_pico8_path = NULL;   /* ROCKNIX's wget is GNU, with TLS */
#endif

bool plat_is_brick_pro(void) { return false; }
bool plat_two_sticks(void) { return false; }
/* Home turns the volume keys into brightness keys, as it does in a game. */
#ifdef PLATFORM_RGDS
/* Anbernic (Menu) + volume is the top screen, Home + volume the bottom
 * (plorpos-rgds.27). */
const char *plat_bright_keys(void) { return "Menu/Home+Vol"; }
#else
const char *plat_bright_keys(void) { return "Home+Vol"; }
#endif

/* ---- video ------------------------------------------------------------
 *
 * A fullscreen Wayland window under sway, which rotates the portrait panel
 * (transform 270) to 1600x1440: 1.5625 panel pixels to the layout unit, and
 * 921 units tall. */
static SDL_Window *win;
static SDL_Renderer *ren;
#ifdef PLATFORM_RGDS
static SDL_Window *bwin;      /* the bottom panel's (plorpos-rgds.18) */
static SDL_Renderer *bren;
static Uint32 b_session_t0;   /* Muse on it, until its first frame (plat_bottom_session) */
#endif

SDL_Renderer *plat_renderer(void) { return ren; }

bool plat_video_init(void)
{
	int w = 0, h = 0;

	/* Without it the Mali driver hands sway AFBC-compressed buffers and the
	 * window composites as solid black (diatom, 2026-09-29). */
	setenv("MALI_WAYLAND_AFBC", "0", 0);
	SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "1");
	SDL_SetHint(SDL_HINT_RENDER_DRIVER, "opengles2");
	if (SDL_InitSubSystem(SDL_INIT_VIDEO) != 0) {
		fprintf(stderr, "video init: %s\n", SDL_GetError());
		return false;
	}
	SDL_ShowCursor(SDL_DISABLE);
	/* At the output's own size: asking for 0x0 leaves SDL's Wayland backend
	 * a 1x1 window that fullscreen never grows (diatom, 2026-09-29). */
	{
		SDL_DisplayMode dm = { 0 };
		if (SDL_GetDesktopDisplayMode(0, &dm) != 0) { dm.w = 0; dm.h = 0; }
		win = SDL_CreateWindow("plorpOS", SDL_WINDOWPOS_UNDEFINED, SDL_WINDOWPOS_UNDEFINED,
		                       dm.w, dm.h, SDL_WINDOW_FULLSCREEN_DESKTOP | SDL_WINDOW_SHOWN);
	}
	if (!win) {
		fprintf(stderr, "window: %s\n", SDL_GetError());
		return false;
	}
#ifdef PLATFORM_RGDS
	touch_time_init(win);
#endif
	ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
	if (!ren) {
		fprintf(stderr, "renderer: %s\n", SDL_GetError());
		return false;
	}
	SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
	/* sway sizes the window in its first configure, which arrives after
	 * SDL_CreateWindow returns. Bounded, so a compositor that never answers
	 * fails visibly rather than hanging. */
	for (int i = 0; i < 100; i++) {
		SDL_PumpEvents();
		SDL_GetRendererOutputSize(ren, &w, &h);
		if (w > 1 && h > 1) break;
		SDL_Delay(10);
	}
	plat_geometry_init(ren);
	/* The same two lines as the Brick's, for the same reasons: vsync is a
	 * request, and render targets are worth knowing about. */
	SDL_RendererInfo info;
	if (SDL_GetRendererInfo(ren, &info) == 0) {
		fprintf(stderr, "renderer: %s, driver: %s, output %dx%d, vsync %s\n",
		        info.name, SDL_GetCurrentVideoDriver(), w, h,
		        (info.flags & SDL_RENDERER_PRESENTVSYNC) ? "granted"
		                                                 : "DECLINED (requested)");
		fprintf(stderr, "renderer: render-to-texture %s\n",
		        (info.flags & SDL_RENDERER_TARGETTEXTURE) ? "available"
		                                                  : "MISSING");
	}
	return true;
}

/* sway takes the frozen child off the screen (child_hide), so the menu over
 * it is an ordinary window. */
bool plat_video_init_over_child(void) { return plat_video_init(); }

static bool resident_away_pending;
static bool place_pending;      /* RG DS: the launcher onto the primary after the next present */
static int place_tries;
#ifdef PLATFORM_RGDS
static bool b_move;             /* Primary Bottom: the secondary over to DSI-2 once mapped */
static int move_tries;
static bool bottom_over(void);
static void osd2_draw(void);
static void note_draw(void);
#endif
static void resident_place(bool on_screen);
static bool helper(char *const argv[]);
static bool launcher_place(bool on_screen);

#ifdef PLATFORM_RGDS
/* Muse's last frame, kept (plorpos-rgds.37): a press on the primary lets it
 * draw once more, read at its present, before the session ends. */
#define SNAP_WAIT_MS 150
static bool b_snap_want;
static int b_snap_state;                  /* 0, 1 asked for, 2 read */
static Uint32 b_snap_t0;
static SDL_Texture *b_snap;
static SDL_Renderer *b_snap_r;
static void snap_read(SDL_Renderer *r);
static void rest_tap_give(void);
#endif
void plat_present(SDL_Renderer *r)
{
#ifdef PLATFORM_RGDS
	ui_hit_frame();   /* a tap now means what this frame shows */
	/* A screen run on the secondary (Muse, Quick Settings, the switcher)
	 * presents here, not through plat_bottom_end: its level bar too
	 * (plorpos-rgds.28), in panel pixels whatever that screen's scale. */
	if (r == bren && bren) {
		float sx, sy;

		SDL_RenderGetScale(r, &sx, &sy);
		SDL_RenderSetScale(r, 1.0f, 1.0f);
		if (b_snap_state == 1) { snap_read(r); b_snap_state = 2; }
		rest_tap_give();
		osd2_draw();
		note_draw();
		SDL_RenderSetScale(r, sx, sy);
	}
#endif
	SDL_RenderPresent(r);
#ifdef PLATFORM_RGDS
	if (b_session_t0 && r == bren) {
		fprintf(stderr, "bottom: Muse up in %u ms\n", SDL_GetTicks() - b_session_t0);
		b_session_t0 = 0;
	}
#endif
	/* Retried until sway has mapped the window and the move lands: the
	 * criteria match nothing before that (swaymsg fails). A few frames. */
	if (place_pending && (launcher_place(true) || ++place_tries > 30)) place_pending = false, place_tries = 0;
#ifdef PLATFORM_RGDS
	if (b_move && (bottom_over() || ++move_tries > 30)) b_move = false, move_tries = 0;
#endif
	/* The menu's first frame is up: only now does the paused game go
	 * (screen_yield). */
	if (resident_away_pending) {
		resident_away_pending = false;
		launcher_place(true);
		resident_place(false);
		SDL_RenderSetVSync(r, 1);
	}
}

void plat_video_quit(void)
{
#ifdef PLATFORM_RGDS
	plat_bottom_off();
	if (bren) { SDL_DestroyRenderer(bren); bren = NULL; }
	if (bwin) { SDL_DestroyWindow(bwin); bwin = NULL; }
#endif
	if (ren) { SDL_DestroyRenderer(ren); ren = NULL; }
	if (win) { SDL_DestroyWindow(win); win = NULL; }
	SDL_QuitSubSystem(SDL_INIT_VIDEO);
}

/* Each side stays mapped on a separate workspace until it has a fresh frame.
 * Remapping the launcher exposed a black EGL buffer even with the Rotate's
 * draw-then-hide handover (plorpos-f5d). A paused Diatom keeps its last frame:
 *
 *   pause:  the launcher draws its first frame off-screen, is moved onto
 *           workspace 1, THEN the game goes to the hidden workspace
 *           (plat_present) - the menu is there complete the instant it is.
 *   resume: the game comes back on top, still showing its paused frame,
 *           THEN the launcher moves to its own hidden workspace.
 *
 * Diatom hiding its own window first left sway's black background up until
 * the launcher's first buffer. At a game's start and
 * end there is no resident window to move; the move fails quietly. */
#ifdef PLATFORM_RGDS
/* Primary Screen (plorpos-rgds.18.1.3): which panel the launcher and a
 * single-screen game use; the secondary window gets the other. A DS game
 * always has the top for its top screen (rgds_game_top, set at its launch). */
static bool g_prim_bottom;
bool rgds_game_top;
/* PokeDaisy reads the finger on its own picture (diatom_port_touch_core): one
 * held there is the game's, not Menu (plorpos-0spp.34). */
bool rgds_game_touch;
static bool sec_dark(void);
static void primary_mark(void);
static void osd2_tick(void);
#define SEC_OUT  (g_prim_bottom ? "DSI-2" : "DSI-1")

/* Workspace 1 - the launcher, a game, a port: everything placed "on the
 * screen" goes there - onto the primary panel, lit. While a DS game runs
 * that is the top whatever Primary Screen says. */
static bool ws1_bottom;        /* where workspace 1 was last put */
static bool rp_pending;        /* a game's window still to be put on workspace 1 */
static bool cp_pending;        /* a port's, likewise */
static int cp_tries;
static int rp_tries;

static void swap_tick(void);

/* The crash fallback's Diatom, run alone (plorpos-rgds.34): it asks for
 * fullscreen on SDL's display 0, the top panel - the secondary's with
 * Primary Bottom, so the game showed up there and the bottom stayed black.
 * Its own window, by pid and never the resident's, onto workspace 1 once
 * sway has mapped it: at 10 Hz, 5 s at most. */
void plat_rgds_alone_tick(void)
{
	static pid_t pid_was;
	static int tries;
	char c[160];
	char *argv[] = { "swaymsg", c, NULL };
	pid_t pid = plat_run_child();

	swap_tick();
	if (pid != pid_was) { pid_was = pid; tries = 0; }
	if (pid <= 0 || !g_prim_bottom || tries > 50) return;
	snprintf(c, sizeof c, "[pid=%d title=\"^diatom$\"] move container to workspace 1, focus, fullscreen enable", (int)pid);
	if (helper(argv)) { tries = 51; rgds_beside_place(); }
	else tries++;
}

/* The game's window, once sway has mapped it: at a launch it can open on
 * another workspace than 1 while the panels are being rearranged. From the
 * launcher's 10 Hz tick during a game; up to 5 s. With Primary Bottom that is
 * the secondary's, where its fullscreen ends that of a video there: the video's
 * again after it, here and for a port (plorpos-b94k.49). */
void plat_rgds_game_tick(void)
{
	char c[160];
	char *argv[] = { "swaymsg", c, NULL };
	pid_t pid = diatom_pid();

	swap_tick();
	if (!rp_pending || pid <= 0) return;
	snprintf(c, sizeof c, "[pid=%d title=\"^diatom$\"] move container to workspace 1, focus, fullscreen enable", (int)pid);
	if (helper(argv)) { rp_pending = false; rgds_beside_place(); }
	else if (++rp_tries > 50) rp_pending = false;
}

/* A port or native PICO-8 asks for fullscreen on SDL's display 0, the top
 * panel, whatever has the focus: with Primary Bottom, its window is taken
 * onto workspace 1 once it is there. From the native tick, for as long as the
 * child runs: 10 Hz for the first 5 s, then once a second. Not only the
 * first window and not only 5 s - a port can map its game's window late
 * (Celeste) or after a patcher's or splash's (Gato Roboto); that window was
 * left on the top panel's hidden workspace, black and frozen
 * (plorpos-rgds.9). plat_window_show(true) ends it. */
#define CP_AWAY "title=\"^(?!plorpOS|diatom)\" workspace=\"^(?!1$|plorpos-launcher$|plorpos-hidden$)\""
void plat_rgds_child_tick(void)
{
	static Uint32 next;
	/* Ren'Py keeps its own size (pm-run.sh, plorpos-rgds.31): moved, not
	 * fullscreened. An X11 window has no app_id, so it needs its own
	 * criteria; sway runs every part, also after one that matches nothing. */
	char *argv[] = { "swaymsg",
		"[" CP_AWAY " app_id=\"^(?!startRENPY$)\"] move container to workspace 1, focus, fullscreen enable; "
		"[" CP_AWAY " shell=\"xwayland\"] move container to workspace 1, focus, fullscreen enable; "
		"[" CP_AWAY " app_id=\"^startRENPY$\"] move container to workspace 1, focus, move position center",
		NULL };

	swap_tick();

	if (!cp_pending) return;
	if (cp_tries < 50) cp_tries++;
	else if ((Sint32)(SDL_GetTicks() - next) < 0) return;
	else next = SDL_GetTicks() + 1000;
	helper(argv);
	rgds_beside_place();
}
static bool helper(char *const argv[]);

static void ws1_place(void)
{
	bool down = g_prim_bottom && !rgds_game_top;
	char *argv[] = { "swaymsg", (char *)(down
	        ? "workspace 1, move workspace to output DSI-1, output DSI-1 power on"
	        : "workspace 1, move workspace to output DSI-2, output DSI-2 power on"), NULL };

	/* Top, and already there: nothing to do - one swaymsg fewer per menu. */
	if (!g_prim_bottom && !ws1_bottom) return;
	if (helper(argv)) ws1_bottom = down;
}
#endif

static void resident_place(bool on_screen)
{
	char crit[256];
	char *cmd[] = { "swaymsg", crit, NULL };
	pid_t pid = diatom_pid();

	if (pid <= 0) return;
	/* By title too: on the RG DS a DS game has a second window, on the
	 * bottom panel, which stays where it is (plorpos-rgds.17). */
#ifdef PLATFORM_RGDS
	if (on_screen) {
		/* Workspace 1 placed and focused first, on its own: a game's window
		 * opens wherever the focus is, and at its start there is none yet
		 * for the move below to find. */
		ws1_place();
		snprintf(crit, sizeof crit, "[pid=%d title=\"^diatom$\"] move container to workspace 1, focus, fullscreen enable", (int)pid);
		rp_pending = !helper(cmd);   /* not mapped yet: plat_rgds_game_tick tries again */
		rp_tries = 0;
		if (!rp_pending) rgds_beside_place();
		return;
	}
	rp_pending = false;
#endif
	snprintf(crit, sizeof crit, on_screen
	         ? "[pid=%d title=\"^diatom$\"] move container to workspace 1, focus, fullscreen enable"
	         : "[pid=%d title=\"^diatom$\"] move container to workspace plorpos-hidden", (int)pid);
	helper(cmd);
}

#ifdef PLATFORM_RGDS
/* ---- the bottom panel (plorpos-rgds.18) -------------------------------------
 *
 * A second window, titled so that ROCKNIX's sway config puts it on DSI-1 and
 * lights that panel (".*Bottom.*"), with a renderer of its own and no vsync:
 * it is drawn only when what it shows changes, and a vsync wait there would
 * be the shelf's frame lost. Only while the launcher itself is on the
 * screen: a game has both panels (a DS game draws its bottom screen there,
 * diatom port/gkd.c), so leaving the screen hides it and turns the panel off. */
static int bw, bh;
static bool b_shown, b_away;
static unsigned b_epoch;
static int b_swipe;
static int b_tap_x = -1, b_tap_y = -1;   /* a tap's panel pixel, -1 none */
static bool b_keep;                       /* stays up during a one-screen game */
static bool b_session;                    /* Muse runs there (plat_bottom_session) */
static bool b_queue;                      /* it shows the queue (plat_bottom_queue) */
static bool b_game;                       /* the session is beside a running game */
static void (*b_want_fn)(void);           /* opens Muse there: plat_bottom_on_want */
static float b_drag, b_ly;                /* the queue's drag: px moved, last y */
static bool b_primary_tap;                /* the primary touched during a session */
/* What ends a session for its screen: SELECT for Muse; MENU for the others
 * (switcher, Quick Settings), which unwinds every menu they opened - in
 * those SELECT is Muse (plorpos-rgds.33.3). */
static in_button b_close_key = IN_SELECT;
/* Focus follows the finger (plorpos-rgds.18.3.7): a finger landing on the
 * panel that is not live asks for the switch, and its events so far are kept
 * here and handed to the touch engine on the other side once it is live -
 * the same swipe carries on. Too old to belong to the finger: dropped. */
#define HELD_MAX 32
#define HELD_MS  300
static SDL_Event b_held[HELD_MAX];
static int b_nheld;
static Uint32 b_held_at;
static bool b_want;                       /* a finger on the resting secondary */
static Uint32 b_carry_until;              /* a switch's finger outlives the flushes till then */
static bool b_pad_again[IN_COUNT];        /* pressed during a session: the primary's */

static void held_add(const SDL_Event *e)
{
	if (b_nheld == 0) b_held_at = SDL_GetTicks();
	if (b_nheld < HELD_MAX) b_held[b_nheld++] = *e;
}

static void held_give(float w, float h)
{
	if (SDL_GetTicks() - b_held_at <= HELD_MS)
		for (int i = 0; i < b_nheld; i++) touch_event(&b_held[i], w, h);
	b_nheld = 0;
}
/* A whole tap that opens the resting Muse, lifted before the session began (the
 * bottom band's always is). Muse drops what was tapped before its screen, so
 * it waits for the first frame and lands on what that shows (plorpos-lxzb.42). */
static SDL_Event b_rest_tap[2];
static bool b_rest_wait;

static void rest_tap_give(void)
{
	if (!b_rest_wait) return;
	b_rest_wait = false;
	touch_event(&b_rest_tap[0], bw, bh);
	touch_event(&b_rest_tap[1], bw, bh);
}
static void bottom_touch(const SDL_Event *e);

void plat_bottom_keep(bool on) { b_keep = on; }
void plat_bottom_close_key(in_button b) { b_close_key = b; }
static void (*b_poll_fn)(void);
void plat_bottom_poll_hook(void (*fn)(void)) { b_poll_fn = fn; }
void plat_bottom_end_session(void) { if (b_session) b_primary_tap = true; }
static bool b_ended;                      /* the session's end was pressed */
bool plat_bottom_ended(void) { return b_ended; }

/* Edge swipes on the secondary (plorpos-rgds.33.4), whatever it shows: down
 * from its top edge is Muse+ on or off, up from its bottom edge the recent
 * games. A finger landing in either band is the swipe's - not the page's,
 * nor Muse's - and it fires once it has come far enough in (edge.h). In from
 * the right (plorpos-b94k.40) only where the launcher asks for it, and never in
 * a session: there a swipe from either side is Back (touch.c). */
_Static_assert(EDGE_BAND_PX == GESTURE_BAND_PX, "edge.h and platform.h disagree");
#define EDGE_FRESH_MS 500
static edge_finger e_f;
static int b_edge;         /* fired, for plat_bottom_edge */
static bool b_right;       /* the right edge is one too */
static bool b_edge_brief;  /* not kept for whoever asks much later */
static Uint32 b_edge_at;

void plat_bottom_right(bool on) { b_right = on; }
static bool b_band_taps;
void plat_bottom_band_taps(bool on) { b_band_taps = on; }

void plat_bottom_edge_give(int e)
{
	if (b_session) return;
	b_edge = e;
	b_edge_brief = true;
	b_edge_at = SDL_GetTicks();
}

static bool edge_watch(const SDL_Event *e)
{
	float x = e->tfinger.x * bw, y = e->tfinger.y * bh;
	int from;
	static SDL_Event down;

	if (e->type == SDL_FINGERDOWN) {
		down = *e;
		return edge_down(&e_f, x, y, bw, bh, b_right && !b_session && !b_queue);
	}
	if (!e_f.from) return false;
	if ((from = edge_moved(&e_f, x, y)) == EDGE_RIGHT) plat_bottom_edge_give(from);
	else if (from) {
		b_edge = from;
		b_edge_brief = false;
		if (b_session) b_primary_tap = true;   /* ends Muse or the switcher there */
	}
	if (e->type == SDL_FINGERUP) {
		/* Put down and lifted there is a tap on what a session shows - a
		 * list's tabs lie in the bottom band - as it is on the primary. */
		if (b_session && b_band_taps && edge_tap(&e_f)) { touch_event(&down, bw, bh); touch_event(e, bw, bh); }
		/* On Muse resting there it opens it, as a tap above the band. */
		if (!b_session && b_keep && b_shown && !b_queue && edge_tap(&e_f)) {
			b_want = true;
			b_nheld = 0;
			held_add(&down);
			held_add(e);
		}
		e_f.from = EDGE_NONE;
	}
	return true;
}

int plat_bottom_edge(void)
{
	int d = b_edge_brief && SDL_GetTicks() - b_edge_at > EDGE_FRESH_MS ? 0 : b_edge;

	b_edge = 0;
	return d;
}

/* During a game: only the fingers, for the secondary's buttons - the rest of
 * the queue is the launcher's own, read when it is back. */
void plat_bottom_pump(void)
{
	SDL_Event e[8];
	int n;

	if (!bwin || !b_shown || b_session) return;   /* a session's poll reads them */
	osd2_tick();                           /* its bar's end, beside a game */
	SDL_PumpEvents();
	while ((n = SDL_PeepEvents(e, 8, SDL_GETEVENT, SDL_FINGERDOWN, SDL_FINGERMOTION)) > 0)
		for (int i = 0; i < n; i++) {
			if (e[i].tfinger.windowID != SDL_GetWindowID(bwin) || sec_dark()) continue;
			if (edge_watch(&e[i])) continue;
			/* Muse rests there: a finger opens it beside the game and
			 * carries on (plorpos-rgds.18.3.5), as on the shelf. */
			if (b_keep && !b_session) {
				if (e[i].type == SDL_FINGERDOWN && !b_want) { b_want = true; b_nheld = 0; }
				if (b_want) held_add(&e[i]);
			} else if (e[i].type != SDL_FINGERMOTION) bottom_touch(&e[i]);
		}
}
static float b_x0, b_y0;
static bool b_down;

static bool sway_cmd(const char *cmd);

SDL_Renderer *plat_bottom_begin(int *w, int *h)
{
	if ((b_away && !b_shown) || !win) return NULL;   /* away: only a kept one */
	if (!bwin) {
		bwin = SDL_CreateWindow("plorpOS Bottom", SDL_WINDOWPOS_UNDEFINED_DISPLAY(1),
		                        SDL_WINDOWPOS_UNDEFINED_DISPLAY(1), 640, 480,
		                        SDL_WINDOW_FULLSCREEN_DESKTOP | SDL_WINDOW_SHOWN);
		if (bwin) bren = SDL_CreateRenderer(bwin, -1, SDL_RENDERER_ACCELERATED);
		if (!bwin || !bren) {
			fprintf(stderr, "bottom: no window: %s\n", SDL_GetError());
			if (bwin) SDL_DestroyWindow(bwin);
			bwin = NULL;
			b_away = true;       /* not again this time on the screen */
			return NULL;
		}
		SDL_SetRenderDrawBlendMode(bren, SDL_BLENDMODE_BLEND);
	}
	if (!b_shown) {
		for (int i = 0; i < 100; i++) {   /* sway's first configure, as above */
			SDL_PumpEvents();
			SDL_GetRendererOutputSize(bren, &bw, &bh);
			if (bw > 1 && bh > 1) break;
			SDL_Delay(10);
		}
		/* Onto the secondary panel after its next present (bottom_over):
		 * sway's rule puts a new "Bottom" window on DSI-1, and a parked one
		 * (plat_bottom_off) is on no panel at all. */
		b_move = true;
		b_shown = true;
		fprintf(stderr, "bottom: on, %dx%d\n", bw, bh);
	}
	*w = bw;
	*h = bh;
	return bren;
}

SDL_Renderer *plat_bottom_renderer(void) { return bren; }

void plat_bottom_on_want(void (*fn)(void)) { b_want_fn = fn; }

void plat_bottom_queue(bool on)
{
	if (on == b_queue) return;
	b_queue = on;
	b_down = false;
	b_drag = 0;
	b_tap_x = b_tap_y = -1;
}

int plat_bottom_drag(void)
{
	int d = (int)b_drag;

	b_drag -= d;
	return d;
}

bool plat_bottom_want(void)
{
	/* Not taken in time (a menu over the shelf, say): that finger is gone. */
	if (b_want && SDL_GetTicks() - b_held_at > HELD_MS) { b_want = false; b_nheld = 0; }
	return b_want;
}

void plat_bottom_session(bool on, bool game)
{
	b_session = on;
	b_ended = false;
	b_game = on && game;
	if (on) b_snap_state = 0, b_snap_want = false;
	b_session_t0 = on ? SDL_GetTicks() : 0;
	b_down = false;
	b_tap_x = b_tap_y = -1;
	b_swipe = 0;
	b_want = false;
	b_primary_tap = false;
	touch_reset();                         /* the other panel's gesture ends here */
	/* The finger that asked for the switch, carried on where it is - and
	 * kept through the flushes the screens opening there make. */
	b_carry_until = SDL_GetTicks() + HELD_MS;
	b_rest_wait = on && b_band_taps && b_nheld == 2 && b_held[1].type == SDL_FINGERUP;
	if (b_rest_wait) {
		memcpy(b_rest_tap, b_held, sizeof b_rest_tap);
		b_nheld = 0;
	}
	if (on) held_give(bw, bh);
	else if (!game) held_give(plat_screen_w * plat_scale(), plat_screen_h * plat_scale());
	else {
		/* Beside a game the pad and the panel were the game's all along. */
		b_nheld = 0;
		memset(b_pad_again, 0, sizeof b_pad_again);
	}
}

static void osd2_draw(void);

void plat_bottom_end(void)
{
	if (!bren || !b_shown) return;
	osd2_draw();
	note_draw();
	SDL_RenderPresent(bren);
}

static void snap_read(SDL_Renderer *r)
{
	SDL_Surface *s;
	int w, h;

	if (SDL_GetRendererOutputSize(r, &w, &h) ||
	    !(s = SDL_CreateRGBSurfaceWithFormat(0, w, h, 32, SDL_PIXELFORMAT_ARGB8888))) return;
	if (b_snap && b_snap_r != r) plat_bottom_snap_drop();
	if (!b_snap) {
		b_snap = SDL_CreateTexture(r, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, w, h);
		b_snap_r = r;
	}
	if (b_snap && (SDL_RenderReadPixels(r, NULL, SDL_PIXELFORMAT_ARGB8888, s->pixels, s->pitch) ||
	               SDL_UpdateTexture(b_snap, NULL, s->pixels, s->pitch)))
		plat_bottom_snap_drop();
	SDL_FreeSurface(s);
}

void plat_bottom_snap_want(bool on) { b_snap_want = on; }
bool plat_bottom_snapped(void) { return b_snap_state == 2 && b_snap && b_snap_r == bren; }

bool plat_bottom_snap_draw(SDL_Renderer *r)
{
	float sx, sy;

	if (!b_snap || r != b_snap_r) return false;
	SDL_RenderGetScale(r, &sx, &sy);
	SDL_RenderSetScale(r, 1.0f, 1.0f);
	SDL_RenderCopy(r, b_snap, NULL, NULL);
	SDL_RenderSetScale(r, sx, sy);
	return true;
}

void plat_bottom_snap_drop(void)
{
	if (b_snap) SDL_DestroyTexture(b_snap);
	b_snap = NULL;
	b_snap_r = NULL;
}

/* The secondary's workspace, on its panel and lit. */
static void sec_ws_show(void)
{
	char c[200];
	char *argv[] = { "swaymsg", c, NULL };
	const char *out = g_prim_bottom ? "DSI-2" : "DSI-1";

	/* Its own workspace, shown on the secondary panel: otherwise whatever is
	 * left there - the launcher's hidden one, after a DS game - is what
	 * shows. The focus back on workspace 1: the next game opens there. */
	snprintf(c, sizeof c, "workspace plorpos-secondary, move workspace to output %s, workspace 1", out);
	helper(argv);
	/* Lit in the background: sway takes 350 ms to bring a DSI panel up
	 * (measured), all of it the shelf's frame otherwise. */
	snprintf(c, sizeof c, "swaymsg output %s power on > /dev/null 2>&1 &", out);
	if (system(c) != 0) fprintf(stderr, "bottom: swaymsg did not start\n");
}

/* The secondary window onto the secondary panel, lit; false while sway has
 * not mapped it yet. */
static bool bottom_over(void)
{
	char c[200];
	char *argv[] = { "swaymsg", c, NULL };

	snprintf(c, sizeof c, "[pid=%d title=\"^plorpOS Bottom$\"] move window to workspace plorpos-secondary", (int)getpid());
	if (!helper(argv)) return false;
	sec_ws_show();
	snprintf(c, sizeof c, "[pid=%d title=\"^plorpOS Bottom$\"] fullscreen enable", (int)getpid());
	helper(argv);
	rgds_beside_place();                   /* a video there: over it again */
	return true;
}

/* ---- the video there (plat_beside_start, plorpos-b94k.47) ----
 *
 * Its window lies over ours on the same workspace, both fullscreen: sway shows
 * the one that was made so last. Two rules, in sway before the window is: it
 * opens on that workspace, not over the shelf or the game, and does not take
 * the focus from them. Sway keeps its rules for as long as it runs, and a
 * launcher can start more than once in that time: a mark says whose sway has
 * them. */
#define BESIDE_TITLE "title=\"^plorpOS Video$\""
#define BESIDE_MARK  "/tmp/plorpos-sway-video"

void rgds_beside_rules(void)
{
	static bool sent;
	const char *sock = getenv("SWAYSOCK");
	char now[80] = "", was[80] = "";
	struct stat st;
	FILE *f;

	if (sent) return;
	if (sock && stat(sock, &st) == 0)
		snprintf(now, sizeof now, "%lu %ld.%09ld", (unsigned long)st.st_ino, (long)st.st_ctim.tv_sec, (long)st.st_ctim.tv_nsec);
	if (now[0] && (f = fopen(BESIDE_MARK, "re"))) {
		if (fgets(was, sizeof was, f) && !strcmp(was, now)) sent = true;
		fclose(f);
	}
	if (sent || !(sent = sway_cmd("no_focus [" BESIDE_TITLE "]") &&
	                     sway_cmd("assign [" BESIDE_TITLE "] workspace plorpos-secondary"))) return;
	fprintf(stderr, "beside: sway has the rules\n");
	if (now[0] && (f = fopen(BESIDE_MARK, "we"))) { fputs(now, f); fclose(f); }
}

static bool b_over;                       /* ours lies over it for now: plat_bottom_over */

static void bottom_full(void)
{
	char c[200];

	snprintf(c, sizeof c, "[pid=%d title=\"^plorpOS Bottom$\" workspace=\"^plorpos-secondary$\"] fullscreen enable", (int)getpid());
	sway_cmd(c);
}

bool rgds_beside_place(void)
{
	pid_t pid = plat_beside_pid();
	char c[200];

	if (pid <= 0) return false;
	if (!b_shown) sec_ws_show();           /* nothing of ours has put it up */
	snprintf(c, sizeof c, "[pid=%d " BESIDE_TITLE "] move container to workspace plorpos-secondary%s", (int)pid,
	         b_over ? "" : ", fullscreen enable");
	if (!sway_cmd(c)) return false;
	if (b_over) bottom_full();
	return true;
}

/* Ours is there again as it was, and the focus where the next game opens. */
void rgds_beside_gone(void)
{
	bottom_full();
	plat_beside_refocus();
}

void plat_bottom_over(bool on)
{
	b_over = on;
	if (plat_beside_pid() <= 0) return;
	if (on) { bottom_full(); return; }
	rgds_beside_place();                   /* not mapped yet: plat_beside_poll goes on trying */
	plat_beside_refocus();                 /* a finger was on ours */
}

void plat_beside_refocus(void) { sway_cmd("workspace 1"); }

void plat_bottom_off(void)
{
	if (!b_shown) return;      /* never the panel a DS game is using */
	/* Parked, not hidden: a hidden window maps anew when shown, and sway's
	 * rule puts a new "Bottom" window on DSI-1 - the primary with Primary
	 * Bottom, so the panels swapped for a moment after a game
	 * (plorpos-rgds.32). */
	{
		char c[160];

		snprintf(c, sizeof c, "[pid=%d title=\"^plorpOS Bottom$\"] move window to workspace plorpos-parked",
		         (int)getpid());
		sway_cmd(c);
	}
	/* Not the top panel a DS game is about to use (Primary Bottom). */
	if (!(b_away && g_prim_bottom && rgds_game_top))
		sway_cmd(g_prim_bottom ? "output DSI-2 power off" : "output DSI-1 power off");
	b_shown = false;
	b_down = false;
	b_epoch++;                 /* whoever draws it next starts over */
}

unsigned plat_bottom_epoch(void) { return b_epoch; }

/* Primary Screen changed or read at start: the secondary off its old panel
 * (now the primary), the launcher onto the new primary; the next draw brings
 * the secondary up on the other one. */
void plat_set_primary_bottom(bool on)
{
	if (on == g_prim_bottom) return;
	plat_bottom_off();
	g_prim_bottom = on;
	/* After the next present: at start the window is not mapped before its
	 * first frame, and sway's criteria would find nothing to move. */
	if (win && !b_away) place_pending = true;
	sway_cmd(on ? "output DSI-2 power off" : "output DSI-1 power off");   /* lit again when drawn */
	b_epoch++;
	/* The levels go with the roles: each panel takes its new role's. */
	primary_mark();
	if (cur_bright >= 0) apply_brightness(cur_bright);
}

bool plat_bottom_tap(int *x, int *y)
{
	if (b_tap_x < 0) return false;
	*x = b_tap_x; *y = b_tap_y;
	b_tap_x = b_tap_y = -1;
	return true;
}

int plat_bottom_swipe(void)
{
	int s = b_swipe;

	b_swipe = 0;
	return s;
}

/* A finger on the bottom panel: a swipe is mostly sideways and a sixth of the
 * panel's width or more. */
static void bottom_touch(const SDL_Event *e)
{
	float dx, dy;

	if (!bwin || !b_shown || e->tfinger.windowID != SDL_GetWindowID(bwin)) return;
	if (e->type == SDL_FINGERDOWN) { b_down = true; b_x0 = e->tfinger.x; b_y0 = b_ly = e->tfinger.y; return; }
	if (e->type == SDL_FINGERMOTION) {
		if (b_down && b_queue) { b_drag += (e->tfinger.y - b_ly) * bh; b_ly = e->tfinger.y; }
		return;
	}
	if (e->type != SDL_FINGERUP || !b_down) return;
	b_down = false;
	dx = (e->tfinger.x - b_x0) * bw;
	dy = (e->tfinger.y - b_y0) * bh;
	if (dx * dx > dy * dy && (dx > bw / 6.0f || dx < -bw / 6.0f)) b_swipe = dx < 0 ? 1 : -1;
	/* A tap: the finger moved less than a twentieth of the panel. */
	else if (dx * dx + dy * dy < (bw / 20.0f) * (bw / 20.0f)) {
		b_tap_x = (int)(e->tfinger.x * bw);
		b_tap_y = (int)(e->tfinger.y * bh);
	}
}
#endif

static bool launcher_place(bool on_screen)
{
#ifdef PLATFORM_RGDS
	if (on_screen) rp_pending = false;
	/* The secondary stays up beside a one-screen game (plorpos-rgds.18.1.4,
	 * .33: Muse+ or Quick Settings); a DS game has both panels. */
	if (!on_screen) { b_away = true; if (rgds_game_top) plat_bottom_off(); }
	else if (b_away) { b_away = false; b_epoch++; }
#endif
	char cmd[256];
	char *argv[] = { "swaymsg", cmd, NULL };

	/* By title too: the RG DS's Details window on the bottom panel is this
	 * process's as well, and stays there (plorpos-rgds.18). */
#ifdef PLATFORM_RGDS
	/* On the primary panel, lit: a DS game's end may have turned DSI-1 off. */
	if (on_screen) {
		ws1_place();
		snprintf(cmd, sizeof cmd, "[pid=%d title=\"^plorpOS$\"] move container to workspace 1, focus, fullscreen enable",
		         (int)getpid());
	} else
#endif
	/* Off the screen, the focus kept on workspace 1: the game or port opens
	 * wherever it is, and sway would hand it to Muse beside it (.18.1.4). */
	snprintf(cmd, sizeof cmd, on_screen
	         ? "[pid=%d title=\"^plorpOS$\"] move container to workspace 1, focus, fullscreen enable"
	         : "[pid=%d title=\"^plorpOS$\"] move container to workspace plorpos-launcher; workspace 1", (int)getpid());
	return helper(argv);
}

#if defined(PLATFORM_BASEDOS)
static void kms_note(void);
static void kms_restore(void);
#endif

void screen_yield(bool to_game)
{
	if (!win) return;
#if defined(PLATFORM_BASEDOS)
	/* A Diatom that is killed takes its scanout with it, as those children do.
	 * No frame of ours since the last one (resumed after a sleep): what is on
	 * the panel is Diatom's, so the older note stays. */
	if (!to_game) kms_restore();
	else if (!resident_away_pending) kms_note();
#endif
	if (to_game) {
		resident_away_pending = false;
		resident_place(true);
		launcher_place(false);
	} else {
		/* Keep the launcher mapped off-screen. Remapping with ShowWindow
		 * exposes its stale/black EGL buffer before the menu is drawn (f5d).
		 * Hidden surfaces get no frame callbacks: submit this first fresh
		 * frame without waiting for vsync, then bring it on-screen. */
		SDL_RenderSetVSync(ren, 0);
		resident_away_pending = true;
	}
}

#if defined(PLATFORM_BASEDOS)
/* The display a native child leaves behind (plorpos-gkd.94.15). An SDL child
 * puts back the scanout it found when it quits (KMSDRM_VideoQuit); one that
 * does not - gmloader's GameMaker ports - leaves the primary plane with no
 * framebuffer once its own go with its fd, and every page flip of ours then
 * fails with EBUSY: the launcher black for good, and from BasedOS 0.0.4 on
 * hung for good. There the flip is made by a helper thread of BasedOS's
 * rotation library after SDL was told it went well, and SDL waits without end
 * for an event that never comes. So the launcher's scanout is noted before a
 * child or a game - its front buffer stays SDL's until our next flip - and set
 * again on the way back if the CRTC has none. Raw ioctls: the
 * sysroot has no libdrm, and these four are all it takes. The sysroot's SDL
 * headers come from a build without KMSDRM; the device's SDL has it, and the
 * kmsdrm member of SDL_SysWMinfo is unchanged since 2.0.16. */
#ifndef SDL_VIDEO_DRIVER_KMSDRM
#define SDL_VIDEO_DRIVER_KMSDRM 1
#endif
#include <SDL_syswm.h>
#include <drm/drm.h>
#include <drm/drm_mode.h>

static struct drm_mode_crtc kms_saved;
static uint32_t kms_conn;
static int kms_fd = -1;

static void kms_note(void)
{
	struct drm_mode_card_res res = { 0 };
	uint32_t crtcs[8], conns[8];
	SDL_SysWMinfo wm;
	int fd;

	kms_fd = -1;
	SDL_VERSION(&wm.version);
	if (!win || !SDL_GetWindowWMInfo(win, &wm) || wm.subsystem != SDL_SYSWM_KMSDRM) return;
	fd = wm.info.kmsdrm.drm_fd;
	if (ioctl(fd, DRM_IOCTL_MODE_GETRESOURCES, &res) != 0 ||
	    res.count_crtcs > 8 || res.count_connectors > 8) return;
	res.count_fbs = res.count_encoders = 0;
	res.fb_id_ptr = res.encoder_id_ptr = 0;
	res.crtc_id_ptr = (uintptr_t)crtcs;
	res.connector_id_ptr = (uintptr_t)conns;
	if (ioctl(fd, DRM_IOCTL_MODE_GETRESOURCES, &res) != 0) return;
	for (uint32_t i = 0; i < res.count_crtcs; i++) {
		struct drm_mode_crtc c = { .crtc_id = crtcs[i] };

		if (ioctl(fd, DRM_IOCTL_MODE_GETCRTC, &c) != 0 || !c.fb_id || !c.mode_valid) continue;
		/* The panel's connector, once: the one whose encoder drives this CRTC. */
		for (uint32_t j = 0; !kms_conn && j < res.count_connectors; j++) {
			struct drm_mode_get_connector k = { .connector_id = conns[j] };
			struct drm_mode_get_encoder e = { 0 };

			if (ioctl(fd, DRM_IOCTL_MODE_GETCONNECTOR, &k) != 0 || !k.encoder_id) continue;
			e.encoder_id = k.encoder_id;
			if (ioctl(fd, DRM_IOCTL_MODE_GETENCODER, &e) == 0 && e.crtc_id == c.crtc_id)
				kms_conn = conns[j];
		}
		if (!kms_conn) return;
		kms_saved = c;
		kms_fd = fd;
		return;
	}
}

static void kms_restore(void)
{
	struct drm_mode_crtc c = { .crtc_id = kms_saved.crtc_id };

	if (kms_fd < 0) return;
	if (ioctl(kms_fd, DRM_IOCTL_MODE_GETCRTC, &c) == 0 && c.fb_id) return;   /* put back already */
	c = kms_saved;
	c.set_connectors_ptr = (uintptr_t)&kms_conn;
	c.count_connectors = 1;
	if (ioctl(kms_fd, DRM_IOCTL_MODE_SETCRTC, &c) != 0)
		fprintf(stderr, "run: the child left no scanout, and ours would not go back: %s\n", strerror(errno));
	else
		fprintf(stderr, "run: the child left no scanout; ours put back\n");
}
#endif

/* A native child's run (run_alone) and its menu keep the launcher's window,
 * as on the Rotate - but moved between workspaces, never unmapped, for the
 * reason screen_yield gives (f5d). Shown: its next frame is drawn off-screen
 * and plat_present brings it onto workspace 1, the frozen child having been
 * moved off already (child_hide). Hidden: off to its own workspace, so the
 * child has workspace 1 to itself. Saves the menu a renderer (a Mali GL
 * context, 35-60 ms) and the first frame of a new surface (plorpos-46o.9). */
void plat_window_show(bool on)
{
	if (!win) return;
	if (on) {
#if defined(PLATFORM_BASEDOS)
		kms_restore();
#endif
		SDL_RenderSetVSync(ren, 0);
		resident_away_pending = true;
#ifdef PLATFORM_RGDS
		cp_pending = false;           /* the child is done: its windows too */
#endif
	} else {
#if defined(PLATFORM_BASEDOS)
		if (!resident_away_pending) kms_note();   /* as in screen_yield */
#endif
		resident_away_pending = false;
		launcher_place(false);
#ifdef PLATFORM_RGDS
		cp_pending = g_prim_bottom;   /* the child's window, once it is up */
		cp_tries = 0;
#endif
	}
}

/* ---- input ------------------------------------------------------------
 *
 * Straight from evdev, found by name: the pad (gkd_atom_joypad) and the
 * volume keys (gpio-keys). No SDL joystick, and no EVIOCGRAB - a game's
 * diatom reads the same nodes the same way. The map is diatom's padmap: the
 * face buttons are NOT crossed as on the Brick (BTN_EAST is the A printed on
 * the shell), MODE is Menu, the stick is a second d-pad, and Home is only a
 * modifier - held, it turns the volume keys into brightness keys. L2/R2, the
 * stick click, Home and the stick's own directions are reported too, but only
 * the Hotkeys screen's press-to-bind listens (plorpos-gkd.43.3). */
static int fd_pad = -1, fd_keys = -1;
#ifdef PLATFORM_RGDS
/* The RG DS's buttons, sticks and vibrator are held by ROCKNIX's InputPlumber,
 * which shows them as one virtual DualSense (/usr/share/inputplumber/devices/
 * 01-rg-ds.yaml). Its buttons carry the codes padmap already has; the d-pad
 * comes as a hat and the stick as 0..255 around 128 (pad_read). The volume
 * keys are their own node. */
#define PAD_NAME  "Sony Interactive Entertainment DualSense Wireless Controller"
#define KEYS_NAME "gpio-keys-volume"
/* Home/Back is not on the pad: InputPlumber's map sends it as F1 on its
 * virtual keyboard. The Anbernic key is the pad's BTN_MODE, Menu as on the GKD. */
#define HOME_NAME "InputPlumber Keyboard"
static int fd_home = -1;
#else
#define PAD_NAME  "gkd_atom_joypad"
#define KEYS_NAME "gpio-keys"
#endif
static bool home_down;
#ifdef PLATFORM_RGDS
/* The Anbernic key (BTN_MODE, Menu) is also the top panel's brightness
 * modifier (plorpos-rgds.27), so it is held back as the Rotate's Menu is:
 * down only with another button (a chord), spent by a volume key, and
 * otherwise a one-poll press on release (anb_pulse: up the next poll). */
static bool anb_down, anb_sent, anb_spent, anb_pulse;
static bool swap_req;     /* Anbernic + Home: the screens' swap, at the next poll (rgds.33.2) */
static int fd_hall = -1;  /* gpio-keys-hall: the lid (rgds.35) */
static bool lid_up;       /* the lid's POWER tap: up at the next poll */
static bool home_missed;  /* home_down changed without pad_read seeing the event */
static bool bright_top;   /* the next brightness press is the top panel's (Anbernic) */
#endif
/* The d-pad and the stick each keep their own state, so letting go of one
 * does not release a direction the other still holds. Left, right, up, down -
 * IN_LEFT..IN_DOWN's order. */
static bool pad_dir[4], stick_dir[4];

static const struct { int code; in_button b; } padmap[] = {
	{ BTN_EAST,   IN_ACCEPT }, { BTN_SOUTH,  IN_BACK },
	{ BTN_NORTH,  IN_X      }, { BTN_WEST,   IN_Y    },
	{ BTN_TL,     IN_L1     }, { BTN_TR,     IN_R1   },
	{ BTN_SELECT, IN_SELECT }, { BTN_START,  IN_START },
	{ BTN_MODE,   IN_MENU   },
	{ BTN_TL2,    IN_L2     }, { BTN_TR2,    IN_R2   },
	{ BTN_THUMBL, IN_L3     },
};

/* Range -900..899, right = +X, up = -Y. Half travel to press, a third to let
 * go, as on the Brick: the gap stops a stick resting near the line from
 * chattering. */
#define STICK_PRESS   450
#define STICK_RELEASE 300

/* Found by name, not by number: the numbering is probe order. The name is
 * read from sysfs, and only the node that matches is opened: closing an
 * evdev node costs 7-26 ms on the RG DS, and opening every node to ask its
 * name closed about twenty of them, 440 ms of the launcher's boot
 * (plorpos-rgds.12). */
static int evdev_open(const char *want)
{
	char path[48], name[128];

	for (int i = 0; i < 32; i++) {
		snprintf(path, sizeof path, "/sys/class/input/event%d/device/name", i);
		FILE *f = fopen(path, "r");
		if (!f) continue;
		bool match = false;
		if (fgets(name, sizeof name, f)) {
			name[strcspn(name, "\n")] = 0;
			match = !strcmp(name, want);
		}
		fclose(f);
		if (!match) continue;
		snprintf(path, sizeof path, "/dev/input/event%d", i);
		int fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
		if (fd >= 0) return fd;
	}
	fprintf(stderr, "input: %s not found\n", want);
	return -1;
}

bool plat_input_init(void)
{
	if (fd_pad < 0)  fd_pad  = evdev_open(PAD_NAME);
	if (fd_keys < 0) fd_keys = evdev_open(KEYS_NAME);
#ifdef PLATFORM_RGDS
	if (fd_home < 0) fd_home = evdev_open(HOME_NAME);
#endif
	/* Read though logind is reading it too: launch.sh's inhibitor only stops
	 * logind acting on it. */
	if (fd_power < 0) fd_power = evdev_open("rk805 pwrkey");
#ifdef PLATFORM_RGDS
	if (fd_hall < 0) fd_hall = evdev_open("gpio-keys-hall");
#endif
	return true;
}

static void drain(int fd)
{
	struct input_event ev;
	while (fd >= 0 && read(fd, &ev, sizeof ev) == (ssize_t)sizeof ev) { }
}

void plat_input_flush(void)
{
	SDL_Event e;
#ifdef PLATFORM_RGDS
	bool carry = (Sint32)(b_carry_until - SDL_GetTicks()) > 0;
#else
	bool carry = false;
#endif
	SDL_PumpEvents();
	if (carry) {                     /* all but the fingers (plat_bottom_session) */
		SDL_FlushEvents(SDL_FIRSTEVENT, SDL_FINGERDOWN - 1);
		SDL_FlushEvents(SDL_FINGERMOTION + 1, SDL_LASTEVENT);
	} else {
		while (SDL_PollEvent(&e)) { }
	}
	drain(fd_pad);
	drain(fd_keys);
#ifdef PLATFORM_RGDS
	/* A session beside a game leaves POWER for the game's loop, which sleeps:
	 * plat_input_poll ends it for that, and it flushes on its way out. */
	if (!(b_session && b_game))
#endif
	drain(fd_power);
#ifdef PLATFORM_RGDS
	drain(fd_home);
	home_down = home_missed = false;
	{
		/* An Anbernic key still held is spent: its release must not arrive
		 * as a fresh Menu and close what its press opened. */
		unsigned long bits[KEY_MAX / (8 * sizeof(unsigned long)) + 1] = { 0 };

		anb_down = fd_pad >= 0 && ioctl(fd_pad, EVIOCGKEY(sizeof bits), bits) >= 0 &&
		           (bits[BTN_MODE / (8 * sizeof bits[0])] >> (BTN_MODE % (8 * sizeof bits[0])) & 1);
		anb_spent = anb_down;
		anb_sent = anb_pulse = false;
	}
	if (!carry) touch_reset();
#endif
	/* Their releases were in what was just thrown away. */
	memset(pad_dir, 0, sizeof pad_dir);
	memset(stick_dir, 0, sizeof stick_dir);
	home_down = false;
	{
		unsigned long bits[KEY_MAX / (8 * sizeof(unsigned long)) + 1] = { 0 };

		start_flushed();
		menu_filter_reset(fd_pad >= 0 && ioctl(fd_pad, EVIOCGKEY(sizeof bits), bits) >= 0 &&
		                  (bits[BTN_MODE / (8 * sizeof bits[0])] >> (BTN_MODE % (8 * sizeof bits[0])) & 1));
	}
}

/* The nodes stay open, as on the Brick: they are display-independent, and
 * plat_run watches power and Menu on them while a game it started has the
 * screen. Closing them here left that watch reading nothing, so a stuck
 * game run the slow way could not be ended (plorpos-gkd.50.11). What queues
 * meanwhile is thrown away by plat_input_flush on the way back. */
void plat_input_quit(void) { }

int menu_key(int *code)
{
	*code = BTN_MODE;
	return fd_pad;
}

int levels_fd(void) { return fd_keys; }
/* Its level keys are on their own node, levels_fd's. */
int levels_key(int code, bool *bright) { (void)code; (void)bright; return 0; }

/* Asked of the kernel, not home_down: while plat_run has the pad, only it
 * reads it, and only for Menu. */
#ifdef PLATFORM_RGDS
bool rgds_home_held(void);
/* plat_run's: Anbernic is held, so the next step is the top panel's. */
void rgds_bright_top(void) { bright_top = true; }

/* Home is on a node of its own here, and Home's is the bottom panel. */
bool levels_alt(void)
{
	bool held = rgds_home_held();

	if (held) bright_top = false;
	return held;
}
#else
bool levels_alt(void)
{
	unsigned char bits[KEY_MAX / 8 + 1] = { 0 };

	return fd_pad >= 0 && ioctl(fd_pad, EVIOCGKEY(sizeof bits), bits) >= 0 &&
	       (bits[BTN_TRIGGER_HAPPY1 / 8] >> (BTN_TRIGGER_HAPPY1 % 8) & 1);
}
#endif

/* A helper to completion - swaymsg - with its chatter kept out of the
 * log. true when it ran and said 0. */
static bool helper(char *const argv[])
{
	extern char **environ;
	posix_spawn_file_actions_t fa;
	pid_t pid;
	int st = 0;
	bool ok;

	posix_spawn_file_actions_init(&fa);
	posix_spawn_file_actions_addopen(&fa, 1, "/dev/null", O_WRONLY, 0);
	ok = posix_spawnp(&pid, argv[0], &fa, NULL, argv, environ) == 0 &&
	     waitpid(pid, &st, 0) == pid && WIFEXITED(st) && WEXITSTATUS(st) == 0;
	posix_spawn_file_actions_destroy(&fa);
	return ok;
}

#ifdef PLATFORM_RGDS
/* adb over USB (plorpos-rgds.11). The marker is what sd/rgds/launch.sh reads
 * at boot; adb.sh, beside adbd on the card, starts and stops it now. */
static void adb_path(char *out, size_t n, bool marker)
{
	if (marker) snprintf(out, n, "%s/adb", P_USERDATA);
	else        snprintf(out, n, "%s/rgds/adb/adb.sh", P_ROOT);
}

bool plat_adb_on(void)
{
	char p[512];

	adb_path(p, sizeof p, true);
	return access(p, F_OK) == 0;
}

void plat_adb_set(bool on)
{
	char p[512], sh[512];
	char *cmd[] = { "/bin/sh", sh, on ? "start" : "stop", NULL };

	adb_path(p, sizeof p, true);
	adb_path(sh, sizeof sh, false);
	if (on) {
		/* Not on unless it started: the row then still reads off. */
		if (!helper(cmd)) { fprintf(stderr, "adb: did not start\n"); return; }
		FILE *f = fopen(p, "a");
		if (f) fclose(f);
	} else {
		unlink(p);
		helper(cmd);
	}
}
#endif

/* Only one fullscreen window may be mapped (screen_yield), so the frozen
 * child moves to a workspace of its own, where it is not drawn. Not the
 * scratchpad: that makes it a floating window of another size, and sway
 * keeps drawing a client's old frame, on top, until it answers the resize -
 * which a frozen child never does. Its last frame covered the launcher's
 * menu, half of it and then all of it (2026-10-02). Another workspace on the
 * same output keeps it fullscreen at the same size, so there is nothing to
 * answer. The pad is grabbed too: the child's own read of it would otherwise
 * hold every press made in the menu and act on them when it thaws. */
#define HIDE_WS "plorpos-hidden"

/* By workspace, not by pid: a PortMaster port's window is its game's, the
 * script's grandchild, and sway knows only the game (plorpos-46o.5). Here
 * that is exact - the launcher has no window while a child runs (it tears
 * its own down for it, and its menu's goes again before the child thaws), so
 * whatever is on workspace 1 is the child's, and whatever is on HIDE_WS. One
 * swaymsg each way: the menu's own time to come up is the budget. */
#if !defined(PLATFORM_BASEDOS)
static bool sway_cmd(const char *cmd)
{
	char *argv[] = { "swaymsg", (char *)cmd, NULL };

	return helper(argv);
}
#endif

bool child_hide(pid_t pid)
{
	(void)pid;
#if !defined(PLATFORM_BASEDOS)
	/* BasedOS has no compositor: the frozen child flips no more, and the
	 * menu's first present puts the launcher's frame on the panel. */
	if (!sway_cmd("[workspace=1] move container to workspace " HIDE_WS)) {
		fprintf(stderr, "run: sway would not hide the child\n");
		return false;
	}
#endif
	if (fd_pad >= 0 && ioctl(fd_pad, EVIOCGRAB, 1) != 0)
		fprintf(stderr, "run: pad grab failed: %s\n", strerror(errno));
	return true;
}

void child_restore(pid_t pid, bool show)
{
	(void)pid;
	if (fd_pad >= 0) ioctl(fd_pad, EVIOCGRAB, 0);
#if !defined(PLATFORM_BASEDOS)
#ifdef PLATFORM_RGDS
	/* A fullscreen window stays fullscreen across the move, and Ren'Py's
	 * floating one must keep its size (plorpos-rgds.31). */
	if (show && !sway_cmd("[workspace=" HIDE_WS "] move container to workspace 1, focus"))
#else
	if (show && !sway_cmd("[workspace=" HIDE_WS "] move container to workspace 1, focus, fullscreen enable"))
#endif
		fprintf(stderr, "run: sway would not show the child\n");
#else
	(void)show;   /* the thawed child's next flip is on the panel again */
#endif
	/* Then the launcher's window off, also when the child is not coming
	 * back: a reset's new child maps next, and after a quit run_alone
	 * shows the window again (plat_window_show). */
	plat_window_show(false);
}

/* The child's own PipeWire stream, found by its pid. pactl is a process,
 * ~30 ms each way (measured 2026-10-02), so the stream is looked for at most
 * twice a second until it appears - a cart may never open one - and a mute
 * is sent only when it changes. */
/* The child's, or a process in its group's: a port's game is its script's
 * grandchild (plorpos-46o.5, as platform_rotate.c). */
static bool child_pid(pid_t p, pid_t pid) { return p > 0 && (p == pid || getpgid(p) == pid); }

static int quiet_stream(pid_t pid)
{
	enum { MAX_IN = 32 };
	char line[256];
	int cur = -1, idx = -1, n = 0, in_idx[MAX_IN], in_client[MAX_IN];
	FILE *f = popen("pactl list sink-inputs 2>/dev/null", "r");

	if (!f) return -1;
	while (fgets(line, sizeof line, f)) {
		const char *k = strstr(line, "application.process.id = \"");

		if (!strncmp(line, "Sink Input #", 12)) {
			cur = atoi(line + 12);
			if (n < MAX_IN) in_idx[n] = cur, in_client[n++] = -1;
		} else if (!strncmp(line, "\tClient: ", 9) && n > 0 && in_idx[n - 1] == cur)
			in_client[n - 1] = atoi(line + 9);
		else if (idx < 0 && k && child_pid((pid_t)atoi(k + 26), pid)) idx = cur;
	}
	pclose(f);
	if (idx >= 0 || n == 0) return idx;
	/* A native PipeWire stream - ALSA through the pipewire plugin, as SDL's
	 * ALSA-only build on BasedOS plays (plorpos-gkd.94.19) - carries the pid
	 * on its client only. */
	if (!(f = popen("pactl list clients 2>/dev/null", "r"))) return -1;
	cur = -1;
	while (idx < 0 && fgets(line, sizeof line, f)) {
		const char *k = strstr(line, "application.process.id = \"");

		if (!strncmp(line, "Client #", 8)) cur = atoi(line + 8);
		else if (k && cur >= 0 && child_pid((pid_t)atoi(k + 26), pid))
			for (int i = 0; i < n; i++)
				if (in_client[i] == cur) { idx = in_idx[i]; break; }
	}
	pclose(f);
	return idx;
}

void child_quiet(pid_t pid, bool on)
{
	static pid_t q_pid;
	static int q_idx = -1, q_said = -1;
	static unsigned q_look_at;
	char idx[16];
	char *cmd[] = { "pactl", "set-sink-input-mute", idx, on ? "1" : "0", NULL };

	if (pid != q_pid) { q_pid = pid; q_idx = -1; q_said = -1; q_look_at = 0; }
	if (q_said == (int)on) return;
	if (q_idx < 0) {
		if (q_look_at && plat_now_ms() - q_look_at < 500) return;
		q_look_at = plat_now_ms() | 1;
		if ((q_idx = quiet_stream(pid)) < 0) return;
	}
	snprintf(idx, sizeof idx, "%d", q_idx);
	if (helper(cmd)) {
		q_said = on;
		fprintf(stderr, "run: child %s\n", on ? "quiet" : "heard");
	} else {
		q_idx = -1;   /* the stream went: look again */
	}
}

static void stick_axis(bool *neg_pos, int v)
{
	neg_pos[0] = neg_pos[0] ? v <= -STICK_RELEASE : v <= -STICK_PRESS;
	neg_pos[1] = neg_pos[1] ? v >=  STICK_RELEASE : v >=  STICK_PRESS;
}

static void pad_read(in_state *st)
{
	struct input_event ev;

	while (fd_pad >= 0 && read(fd_pad, &ev, sizeof ev) == (ssize_t)sizeof ev) {
		if (ev.type == EV_ABS) {
#ifdef PLATFORM_RGDS
			/* 0..255 around 128, onto the GKD's -900..899. */
			if (ev.code == ABS_X) stick_axis(&stick_dir[0], (ev.value - 128) * 7);
			if (ev.code == ABS_Y) stick_axis(&stick_dir[2], (ev.value - 128) * 7);
			/* The d-pad, a hat here. A press counts when it comes, as the
			 * GKD's d-pad keys below. */
			/* L2 and R2 come as the DualSense's analog triggers, 0..255. */
			if (ev.code == ABS_Z)  set_btn(st, IN_L2, ev.value >= 128);
			if (ev.code == ABS_RZ) set_btn(st, IN_R2, ev.value >= 128);
			if (ev.code == ABS_HAT0X || ev.code == ABS_HAT0Y) {
				int i = ev.code == ABS_HAT0X ? 0 : 2;
				pad_dir[i]     = ev.value < 0;
				pad_dir[i + 1] = ev.value > 0;
				if (ev.value) set_btn(st, (in_button)(IN_LEFT + i + (ev.value > 0)), true);
			}
#else
			if (ev.code == ABS_X) stick_axis(&stick_dir[0], ev.value);
			if (ev.code == ABS_Y) stick_axis(&stick_dir[2], ev.value);
#endif
			continue;
		}
		if (ev.type != EV_KEY || ev.value == 2) continue;
		bool down = ev.value == 1;
#ifdef PLATFORM_RGDS
		if (ev.code == BTN_MODE) {
			anb_down = down;
			/* With Home held: the swap, and no Menu on the release. */
			if (down) {
				anb_sent = false;
				anb_spent = home_down;
				if (home_down) swap_req = true;
				continue;
			}
			if (anb_sent) set_btn(st, IN_MENU, false);
			else if (!anb_spent) { set_btn(st, IN_MENU, true); anb_pulse = true; }
			anb_sent = false;
			continue;
		}
		if (down && anb_down && !anb_sent && !anb_spent) {
			set_btn(st, IN_MENU, true);
			anb_sent = true;
		}
#endif
		switch (ev.code) {
		/* A press counts when it comes, not only if it is still held after
		 * the read: a quick tap's release can arrive in the same read, and
		 * the tap was lost (plorpos-3yv.97). */
		case BTN_DPAD_LEFT:  pad_dir[0] = down; if (down) set_btn(st, IN_LEFT, true);  continue;
		case BTN_DPAD_RIGHT: pad_dir[1] = down; if (down) set_btn(st, IN_RIGHT, true); continue;
		case BTN_DPAD_UP:    pad_dir[2] = down; if (down) set_btn(st, IN_UP, true);    continue;
		case BTN_DPAD_DOWN:  pad_dir[3] = down; if (down) set_btn(st, IN_DOWN, true);  continue;
		case BTN_TRIGGER_HAPPY1: home_down = down; set_btn(st, IN_HOME, down); continue;
		}
		for (size_t k = 0; k < sizeof padmap / sizeof padmap[0]; k++)
			if (padmap[k].code == ev.code) set_btn(st, padmap[k].b, down);
	}
#ifdef PLATFORM_RGDS
	while (fd_home >= 0 && read(fd_home, &ev, sizeof ev) == (ssize_t)sizeof ev)
		if (ev.type == EV_KEY && ev.code == KEY_F1 && ev.value != 2) {
			home_down = ev.value == 1;
			set_btn(st, IN_HOME, home_down);
			if (home_down && anb_down && !anb_sent) anb_spent = swap_req = true;
		}
	if (home_missed) set_btn(st, IN_HOME, home_down);
	home_missed = false;
	if (anb_down) plat_start_spent();      /* Anbernic + START, a spent one too */
#endif
	for (int i = 0; i < 4; i++) {
		set_btn(st, (in_button)(IN_LEFT + i), pad_dir[i] || stick_dir[i]);
		set_btn(st, (in_button)(IN_SLEFT + i), stick_dir[i]);
	}
}

/* A press goes to volume or brightness by whether Home is held at the time;
 * a release lets go of both, so letting go of Home first strands nothing. */
static void keys_read(in_state *st)
{
	struct input_event ev;

	while (fd_keys >= 0 && read(fd_keys, &ev, sizeof ev) == (ssize_t)sizeof ev) {
		if (ev.type != EV_KEY || ev.value == 2) continue;
		in_button vol, bright;
		if      (ev.code == KEY_VOLUMEUP)   { vol = IN_VOLUP; bright = IN_BRIGHTUP; }
		else if (ev.code == KEY_VOLUMEDOWN) { vol = IN_VOLDN; bright = IN_BRIGHTDN; }
		else continue;
#ifdef PLATFORM_RGDS
		/* Anbernic + volume: the top panel; Home + volume: the bottom. */
		if (ev.value == 1 && (anb_down || home_down)) {
			bright_top = anb_down;
			if (anb_down) anb_spent = true;
			set_btn(st, bright, true);
			continue;
		}
#endif
		if (ev.value == 1) set_btn(st, home_down ? bright : vol, true);
		else { set_btn(st, vol, false); set_btn(st, bright, false); }
	}
}

static void power_read(in_state *st)
{
	struct input_event ev;

	while (fd_power >= 0 && read(fd_power, &ev, sizeof ev) == (ssize_t)sizeof ev)
		if (ev.type == EV_KEY && ev.code == KEY_POWER && ev.value != 2)
			set_btn(st, IN_POWER, ev.value == 1);
}

#ifdef PLATFORM_RGDS
/* The lid (plorpos-rgds.35). ROCKNIX's logind suspended on the hall sensor's
 * every close, and it reports one by itself now and then: "Lid closed.
 * Suspending... Lid opened." within a second, mid-game. launch.sh now keeps
 * the lid from logind too, and a close counts here only once the lid has
 * read closed for LID_DWELL_MS - then it is a POWER tap, as the H700 SPs'
 * lid is. Read as a level every 100 ms, not as events: a blip between two
 * reads is never seen at all. Closed at the first read: the baseline, so a
 * unit started shut does not sleep by itself. */
#define LID_DWELL_MS 1000u
static bool lid_fire;              /* fired, not yet taken */

static void lid_watch(void)
{
	static unsigned next, since;
	static int first = 1;
	static bool spent;             /* this close has fired; wait for it to open */
	unsigned long sw[SW_MAX / (8 * sizeof(unsigned long)) + 1] = { 0 };
	unsigned now = plat_now_ms();
	bool closed;

	if (fd_hall < 0 || (int)(now - next) < 0) return;
	next = now + 100;
	closed = ioctl(fd_hall, EVIOCGSW(sizeof sw), sw) >= 0 &&
	         (sw[SW_LID / (8 * sizeof sw[0])] >> (SW_LID % (8 * sizeof sw[0])) & 1);
	if (first) { first = 0; spent = closed; }
	if (!closed) { since = 0; spent = false; return; }
	if (spent) return;
	if (!since) { since = now ? now : 1; return; }
	if (now - since < LID_DWELL_MS) return;
	spent = true;
	lid_fire = true;
	fprintf(stderr, "lid: closed %u ms, sleep\n", now - since);
}

bool rgds_lid_take(void)
{
	lid_watch();
	if (!lid_fire) return false;
	lid_fire = false;
	return true;
}
#endif

#ifdef PLATFORM_RGDS
/* ---- touch over a game: edge swipes from evdev (plorpos-rgds.24.3) -------
 *
 * As the RG Rotate's (platform_rotate.c): during a game the launcher's window
 * hears nothing, so the game's panel is read here, alongside sway (nothing
 * grabbed), first finger only. A swipe in from the top edge is Muse, from the
 * bottom the switcher. Two panels, two "Goodix Capacitive TouchScreen"s, told
 * apart by their controller (fe5c0000 top, fe5e0000 bottom): the game's is
 * the primary's, or the top for a DS game - its bottom panel is the stylus,
 * so no swipe is ever taken from it and the Rotate's tight band is not
 * needed here. */
static int fd_gtouch[2] = { -2, -2 };   /* top, bottom; -2: not looked for */
static int g_tmax_x[2], g_tmax_y[2];
static struct {
	int  slot, rx, ry;
	bool down_pending, up_pending, on, fired;
	int  edge;                     /* +1 top, -1 bottom, 0 none */
	float x0, y0;
	unsigned t0;
	bool more;                     /* another finger came down: not a hold */
} gs;

/* Held still this long, the in-game menu - the Rotate's diatom hold
 * (TOUCH_HOLD_MS, 600) read here: diatom's own window hears no touch on the
 * RG DS's game panel. */
#define GS_HOLD_MS  600
#define GS_STILL_PX 30

static int gtouch_open(const char *phys, int k)
{
	char path[64], name[64], real[256];

	for (int i = 0; i < 32; i++) {
		FILE *f;
		bool goodix = false;
		struct input_absinfo ax, ay;
		int fd;

		snprintf(path, sizeof path, "/sys/class/input/event%d/device/name", i);
		if (!(f = fopen(path, "r"))) continue;
		goodix = fgets(name, sizeof name, f) && strstr(name, "Goodix");
		fclose(f);
		snprintf(path, sizeof path, "/sys/class/input/event%d/device", i);
		if (!goodix || !realpath(path, real) || !strstr(real, phys)) continue;
		snprintf(path, sizeof path, "/dev/input/event%d", i);
		if ((fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC)) < 0) return -1;
		g_tmax_x[k] = ioctl(fd, EVIOCGABS(ABS_MT_POSITION_X), &ax) == 0 ? ax.maximum : 639;
		g_tmax_y[k] = ioctl(fd, EVIOCGABS(ABS_MT_POSITION_Y), &ay) == 0 ? ay.maximum : 479;
		return fd;
	}
	return -1;
}

static int gtouch_panel(void) { return g_prim_bottom && !rgds_game_top ? 1 : 0; }

int gesture_fd(void)
{
	int k = gtouch_panel();

	if (fd_gtouch[k] == -2) fd_gtouch[k] = gtouch_open(k ? "fe5e0000" : "fe5c0000", k);
	return fd_gtouch[k];
}

void gesture_tight(bool on) { (void)on; }

static fingers_raw pinch;

gesture gesture_read(void)
{
	struct input_event ev;
	gesture out = GESTURE_NONE;
	int fd = gesture_fd(), k = gtouch_panel();
	int mx = g_tmax_x[k], my = g_tmax_y[k];

	if (fd < 0) return GESTURE_NONE;
	while (read(fd, &ev, sizeof ev) == (ssize_t)sizeof ev) {
		/* A DS game too: this is not the panel it takes touches from. */
		fingers_did did = fingers_read(&pinch, &ev, my + 1);

		if (did == FINGERS_IN) { gs.fired = true; out = GESTURE_SWITCHER; }
		if (did == FINGERS_THREE) { gs.fired = true; out = GESTURE_MENU; }
		if (ev.type == EV_ABS) {
			if (ev.code == ABS_MT_SLOT) gs.slot = ev.value;
			else if (gs.slot != 0) {
				if (ev.code == ABS_MT_TRACKING_ID && ev.value >= 0) gs.more = true;
				continue;
			} else if (ev.code == ABS_MT_TRACKING_ID) {
				if (ev.value < 0) gs.up_pending = true;
				else gs.down_pending = true;
			} else if (ev.code == ABS_MT_POSITION_X) gs.rx = ev.value;
			else if (ev.code == ABS_MT_POSITION_Y) gs.ry = ev.value;
			continue;
		}
		if (ev.type != EV_SYN || ev.code != SYN_REPORT) continue;
		if (gs.down_pending) {
			int band = GESTURE_BAND_PX;

			gs.down_pending = false;
			gs.on = true;
			gs.fired = false;
			gs.more = false;
			gs.x0 = gs.rx;
			gs.y0 = gs.ry;
			gs.t0 = plat_now_ms();
			/* The sides win the corners, as on the shelf. */
			gs.edge = gs.rx < band || gs.rx > mx - band ? 0
			        : gs.ry < band ? 1 : gs.ry > my - band ? -1 : 0;
		} else if (gs.on && gs.edge && !gs.fired && (gs.ry - gs.y0) * gs.edge >= GESTURE_IN_PX) {
			gs.fired = true;
			out = gs.edge > 0 ? GESTURE_TOP : GESTURE_SWITCHER;
		}
		if (gs.up_pending) { gs.up_pending = false; gs.on = false; }
	}
	/* Still where it came down, alone, long enough: checked on every call,
	 * as a finger that stays put sends nothing. */
	if (out == GESTURE_NONE && gs.on && !gs.fired && !gs.more && !rgds_game_touch &&
	    plat_now_ms() - gs.t0 >= GS_HOLD_MS) {
		float dx = gs.rx - gs.x0, dy = gs.ry - gs.y0;

		gs.fired = true;
		if (dx * dx + dy * dy <= GS_STILL_PX * GS_STILL_PX) out = GESTURE_MENU;
	}
	return out;
}
#endif

#ifdef PLATFORM_RGDS
/* Anbernic + Home: the two panels swap roles (plorpos-rgds.33.2) - the
 * launcher or the game on workspace 1 goes to the other panel, the secondary
 * to this one, and each takes the other's brightness by role. Not in a DS
 * game, which has both panels whatever Primary Screen says. */
static void (*swap_fn)(bool bottom);
void plat_on_swap(void (*fn)(bool bottom)) { swap_fn = fn; }

static void swap_primary(void)
{
	if (rgds_game_top) return;
	g_prim_bottom = !g_prim_bottom;
	ws1_place();
	if (b_shown) bottom_over();
	else if (!rgds_beside_place()) sway_cmd(g_prim_bottom ? "output DSI-2 power off" : "output DSI-1 power off");
	b_epoch++;
	primary_mark();
	if (cur_bright >= 0) apply_brightness(cur_bright);
	fprintf(stderr, "screens: primary %s\n", g_prim_bottom ? "bottom" : "top");
	if (swap_fn) swap_fn(g_prim_bottom);
}

/* In a game the pad is the game's and its events are not read here: both
 * keys held, asked of the kernel at the game's 10 Hz tick. Once per hold. */
static bool key_held(int fd, int code)
{
	unsigned long k[KEY_MAX / (8 * sizeof(unsigned long)) + 1] = { 0 };

	return fd >= 0 && ioctl(fd, EVIOCGKEY(sizeof k), k) >= 0 &&
	       (k[code / (8 * sizeof k[0])] >> (code % (8 * sizeof k[0])) & 1);
}

/* plat_run's Menu watch: Home held makes Anbernic a chord, not Menu. */
bool rgds_home_held(void)
{
	bool held = key_held(fd_home, KEY_F1);

	/* The asking took the press or release out of the queue: pad_read's to
	 * hand on. */
	if (held != home_down) home_missed = true;
	return home_down = held;
}

/* plat_run: the tick swapped the screens since the last call. The swap takes
 * longer than a quick press, so Home may be up again by the time it asks. */
static bool swapped;
bool rgds_swap_take(void) { bool s = swapped; swapped = false; return s; }

static void swap_tick(void)
{
	static bool held_was;
	/* Home first: asking for a node's held keys (EVIOCGKEY) empties its queue
	 * of key events, and the pad's are plat_run's to read. Asked every tick,
	 * Menu never reached it: no switcher over a video, a port or native
	 * PICO-8, bar a press that fell between the two (plorpos-b94k). */
	bool held = rgds_home_held() && key_held(fd_pad, BTN_MODE);

	if (held && !held_was) { swap_primary(); swapped = true; }
	held_was = held;
}
#endif

bool plat_pad_init(void) { return plat_input_init() && fd_pad >= 0; }

void plat_pad_poll(in_state *st)
{
	memset(st->pressed, 0, sizeof st->pressed);
#ifdef PLATFORM_RGDS
	if (anb_pulse) { set_btn(st, IN_MENU, false); anb_pulse = false; }
	swap_req = false;                /* Anbernic + Home: the launcher's to do */
#endif
	pad_read(st);
	keys_read(st);
	menu_filter(st);
}

#ifdef PLATFORM_RGDS
float plat_density(void) { return 1.25f; }    /* 4 in, 640x480: 200 dpi */
#endif

void plat_input_poll(in_state *st)
{
#ifdef PLATFORM_RGDS
	bool end;
	int ask = touch_scroll_hold();

	if (b_poll_fn) b_poll_fn();
	if (swap_req) { swap_req = false; swap_primary(); }
	/* A finger on the secondary's resting Muse, from any screen's loop - a
	 * menu, the in-game menu (plorpos-rgds.18.3.8): Muse opens there now,
	 * and this poll goes on once it is back. */
	if (b_want_fn && !b_session && !b_queue && plat_bottom_want()) b_want_fn();
	touch_scroll_back(ask);
#endif
	memset(st->pressed, 0, sizeof st->pressed);
	if (g_terminating) st->quit_requested = true;
#ifdef PLATFORM_RGDS
	if (anb_pulse) { set_btn(st, IN_MENU, false); anb_pulse = false; }
	osd2_tick();
	/* The secondary still to be moved over, as plat_present does: a screen
	 * that presents once and waits (What's new) left its panel off
	 * (plorpos-lxzb.40). */
	if (b_move && (bottom_over() || ++move_tries > 30)) b_move = false, move_tries = 0;
#endif
	SDL_Event e;
	while (SDL_PollEvent(&e)) {
		if (e.type == SDL_QUIT) {
			if (!st->quit_requested) fprintf(stderr, "input: SDL_QUIT\n");
			st->quit_requested = true;
		}
#ifdef PLATFORM_RGDS
		/* The secondary's fingers are its own (Details, Muse); the
		 * launcher's are the touch engine's, every gesture the Rotate has
		 * (plorpos-rgds.24.2). */
		if (e.type == SDL_FINGERDOWN || e.type == SDL_FINGERUP || e.type == SDL_FINGERMOTION) {
			bool sec = bwin && e.tfinger.windowID == SDL_GetWindowID(bwin);

			if (sec && sec_dark()) continue;   /* dark: its touches are nobody's */
			touch_note();                      /* the secondary's resting touches too */
			if (sec && edge_watch(&e)) continue;

			if (b_session) {
				if (sec) touch_event(&e, bw, bh);
				else {                       /* the primary's: back over there */
					if (e.type == SDL_FINGERDOWN) b_primary_tap = true;
					if (b_primary_tap) held_add(&e);
				}
			} else if (sec && b_queue) {
				bottom_touch(&e);            /* the queue: taps and drags */
			} else if (sec && b_keep && b_shown) {
				/* Muse rests there: the finger opens it and carries on. */
				if (e.type == SDL_FINGERDOWN && !b_want) { b_want = true; b_nheld = 0; }
				if (b_want) held_add(&e);
			} else if (sec) {
				if (e.type != SDL_FINGERMOTION) bottom_touch(&e);
			} else touch_event(&e, plat_screen_w * plat_scale(), plat_screen_h * plat_scale());
		}
#endif
	}
#ifdef PLATFORM_RGDS
	if (b_session) {
		/* The pad is the primary's (owner, .18.3.7): a press ends Muse on
		 * the secondary and is the primary's once it is back. */
		in_state ps = *st;

		pad_read(&ps);
		for (int b = 0; b < IN_COUNT; b++) {
			/* Home is half of brightness (Home + volume): not a press. */
			if (!ps.pressed[b] || st->pressed[b] || b == IN_HOME) continue;
			/* Beside a game the pad is the game's: what runs on the
			 * secondary - Muse, Quick Settings, the switcher - stays up
			 * through play, and only Menu (the in-game menu) ends it
			 * (plorpos-rgds.33.3, owner). */
			if (b_game && b != IN_MENU) continue;
			b_pad_again[b] = true;
			b_primary_tap = true;
		}
	} else {
		pad_read(st);
		int again = 0;

		for (int b = 0; b < IN_COUNT; b++)
			if (b_pad_again[b]) { st->pressed[b] = true; b_pad_again[b] = false; again++; }  /* once: a held one fired already */
		if (again == 1 && st->pressed[IN_START]) start_replayed();   /* its release is still to come */
	}
#else
	pad_read(st);
#endif
	keys_read(st);
#ifdef PLATFORM_RGDS
	/* Beside a game the level keys are Diatom's, which reads them too: here
	 * they would step the level a second time (plorpos-rgds.28). Beside a
	 * video or a port nobody else does: plat_run waits in its tick. */
	if (b_session && b_game && plat_run_child() <= 0)
		for (int k = IN_VOLUP; k <= IN_BRIGHTDN; k++)   /* the four, in a row */
			st->pressed[k] = st->down[k] = false;
	if (b_session && b_game) {
		/* Beside a game the power button and the game's panel are the game
		 * loop's to read (diatom_wait, plat_run): anything waiting on them
		 * ends Muse here, unread, and they have it a moment later. */
		struct pollfd pf[2] = { { fd_power, POLLIN, 0 }, { gesture_fd(), POLLIN, 0 } };

		if (poll(pf, 2, 0) > 0 && ((pf[0].revents & POLLIN) || (pf[1].revents & POLLIN)))
			b_primary_tap = true;
	} else
#endif
	power_read(st);
#ifdef PLATFORM_RGDS
	/* The lid: a POWER tap, down now and up at the next poll. Beside a game
	 * the game loop's, as power is: the session ends and it is taken there. */
	if (lid_up) { set_btn(st, IN_POWER, false); lid_up = false; }
	lid_watch();
	if (lid_fire && b_session && b_game) b_primary_tap = true;
	else if (rgds_lid_take()) { set_btn(st, IN_POWER, true); lid_up = true; }
#endif
#ifdef PLATFORM_RGDS
	touch_poll(st);      /* before menu_filter: three fingers are a Menu tap */
#ifdef PLATFORM_RGDS
	if (b_session) {
		/* No switcher from Muse on the secondary: a game it opened would
		 * start with the launcher on the wrong panel. */
		st->pressed[IN_SWITCHER] = false;
	}
	end = b_session && b_primary_tap;
	/* Muse's place is kept (plorpos-rgds.37): one more frame of it first,
	 * read at its present - not for an edge swipe, which turns Muse+ off. */
	if (end && b_snap_want && !b_edge && b_snap_state != 2 &&
	    !(b_snap_state == 1 && SDL_GetTicks() - b_snap_t0 >= SNAP_WAIT_MS)) {
		if (!b_snap_state) { b_snap_state = 1; b_snap_t0 = SDL_GetTicks(); ui_redraw_now(); }
		end = false;                       /* b_primary_tap stays: next poll */
	} else b_primary_tap = false;
#endif
#endif
	menu_filter(st);
#ifdef PLATFORM_RGDS
	/* After the filter, which takes a MENU on its press away. */
	if (end) st->pressed[b_close_key] = b_ended = true;
#endif
	plat_sink_follow(false);
}

void plat_leds_off(void) { }

/* ---- levels ---- */

/* diatom's ladder (port/gkd.c), so a level means the same panel on both
 * sides of a handover: this backlight is non-linear already, raw 40 is the
 * first step that reads as distinct, and above it every 8 units are visible -
 * so twelve rungs evenly spaced from 40 to 255. */
#ifdef PLATFORM_RGDS
/* The RG DS's backlights run 0..1666: the same twelve rungs, scaled, over
 * an off rung 0 - each panel has its own level and the secondary can be
 * dark; the primary never goes below rung 1 (plorpos-rgds.27). diatom's
 * port/gkd.c has the same ladder. */
#define BL_RAW_MAX 1666
static const unsigned short bright_ladder[] = {
	0, 261, 392, 516, 647, 771, 902, 1026, 1156, 1281, 1411, 1535, 1666
};
#else
#define BL_RAW_MAX 255
static const unsigned short bright_ladder[] = {
	40, 60, 79, 99, 118, 138, 157, 177, 196, 216, 235, 255
};
#endif
#define BRIGHT_MAX ((int)(sizeof bright_ladder / sizeof bright_ladder[0]) - 1)
_Static_assert(BRIGHT_MAX == PLAT_BRIGHT_MAX, "ladder and platform.h disagree");
#define VOL_MAX PLAT_VOL_MAX
#ifdef PLATFORM_RGDS
/* The top panel (DSI-2); backlight0 is the bottom one (disp2_fd). */
#define BACKLIGHT "/sys/class/backlight/backlight1/brightness"
#else
#define BACKLIGHT "/sys/class/backlight/backlight/brightness"
#endif

/* disp_fd is the backlight's brightness file, kept open. There is no mixer
 * device - volume is PipeWire's - so mixer_fd is 0 once the worker below is
 * running: "present", so the nudges run. */
int mixer_fd = -1, disp_fd = -1;
#ifdef PLATFORM_RGDS
static int disp2_fd = -1;    /* the bottom panel's backlight0 */
#endif
int cur_vol = -1, cur_bright = -1;
#ifdef PLATFORM_RGDS
/* Two levels kept by ROLE, not by panel (plorpos-rgds.27): cur_bright is the
 * primary screen's, cur_bright2 the secondary's. Switching Primary Screen
 * then swaps what the panels show with no more to do - the owner's rule:
 * "if secondary was at 0 and becomes primary, it automatically raises
 * brightness and the other screen goes to 0". bright_top: the panel the
 * next brightness press is for - the Anbernic key's (top) or Home's. */
int cur_bright2 = -1;
#endif
int clampi(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

/* As on the Brick: the player's levels in the device db, and boot.env
 * following them so a launch script can light the panel before we run. */
void levels_save(void)
{
	db_set_int(db_dev(), "volume", cur_vol);
	db_set_int(db_dev(), "brightness", cur_bright);
#ifdef PLATFORM_RGDS
	db_set_int(db_dev(), "brightness2", cur_bright2);
#endif
	db_write_boot_env();
}

/* wpctl is a process, tens of ms - far too slow for the frame loop, and a
 * nudge lands in the frame loop - so sets go to a worker. Latest wins: a held
 * rocker is one write of where it ended, not a queue of stale ones. Same as
 * diatom's vol_worker. */
static pthread_mutex_t vol_mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  vol_cv = PTHREAD_COND_INITIALIZER;
static int             vol_want = -1;
/* A new DAC or headset (plorpos-lxzb.44). route_eval holds sink_mu while it
 * looks at the outputs and moves the default, so no level set lands in between;
 * out_new (under vol_mu) says the sound went to one, and that cur_vol is still
 * the last output's - a set from it goes nowhere until sink_new was read. */
static pthread_mutex_t sink_mu = PTHREAD_MUTEX_INITIALIZER;
static bool            out_new;
/* The new output's first seconds in use (wpctl_level_safe). Under sink_mu, but
 * for out_game, which the main thread tells. */
static char            out_id[16];         /* its object id, "" when that is over */
static aout_dest       out_is;             /* what it is */
static unsigned        out_since;
static int             out_asked;          /* the level it came at, then the last one set here */
static int             out_over;           /* the last one seen that nobody asked for */
static bool            out_game;           /* Diatom has the level */

/* The start (plorpos-lxzb.68). The speaker comes up at the level WirePlumber has
 * stored, on the RG DS now and then ROCKNIX's 60 %, and a set before there is an
 * output is lost. So vol_worker waits for one (vol_ready), and another level on
 * the speaker is no change from outside yet, for plat_sink_follow to save: the
 * player's is set again. Until START_MS after it was first seen there, or the
 * sound goes to a DAC, headset or the headphones, which come at their own. */
#define START_MS      10000
#define START_HOLD_MS 6000          /* so long for one of those that is there but not safe yet */
static bool            vol_ready;          /* under vol_mu, as the next */
static int             vol_last = -1;      /* the last level set here */
static bool            starting = true;    /* the route thread's, as the rest */
static bool            start_again;        /* not at the player's level: look again */
static unsigned        start_first, start_right;   /* the first look; first seen at that level */

/* One at a time: the volume worker's set, and the jack's way down before the
 * driver switches (plorpos-lxzb.63). Held for a command or two. */
static pthread_mutex_t jack_mu = PTHREAD_MUTEX_INITIALIZER;
static int jack_hold(int want, char **sink);

static void *vol_worker(void *arg)
{
	extern char **environ;
	(void)arg;
	for (;;) {
		char pct[16];
		char *argv[] = { "wpctl", "set-volume", "@DEFAULT_AUDIO_SINK@", pct, NULL };
		pid_t pid;
		int st, want;

		pthread_mutex_lock(&vol_mu);
		while (vol_want < 0 || !vol_ready) pthread_cond_wait(&vol_cv, &vol_mu);
		pthread_mutex_unlock(&vol_mu);

		pthread_mutex_lock(&sink_mu);
		pthread_mutex_lock(&vol_mu);
		want = vol_want;            /* -1: a new output came meanwhile */
		vol_want = -1;
		pthread_mutex_unlock(&vol_mu);
		if (want >= 0) out_asked = want;

		pthread_mutex_lock(&jack_mu);
		want = jack_hold(want, &argv[2]);
		snprintf(pct, sizeof pct, "%d%%", want * 100 / VOL_MAX);
		if (want >= 0 && posix_spawnp(&pid, argv[0], NULL, NULL, argv, environ) == 0)
			waitpid(pid, &st, 0);
		pthread_mutex_unlock(&jack_mu);
		pthread_mutex_unlock(&sink_mu);
	}
	return NULL;
}

void apply_volume(int v)
{
	cur_vol = v;
	if (mixer_fd < 0) return;
	pthread_mutex_lock(&vol_mu);
	if (!out_new) vol_want = v;
	vol_last = v;
	pthread_cond_signal(&vol_cv);
	pthread_mutex_unlock(&vol_mu);
}

static void backlight_write(int raw)
{
	char s[8];
	int n = snprintf(s, sizeof s, "%d\n", raw);

	if (disp_fd >= 0 && pwrite(disp_fd, s, n, 0) != n)
		fprintf(stderr, "settings: backlight write %d failed\n", raw);
#ifdef PLATFORM_RGDS
	/* The bottom panel at the same level, dark with it too: one brightness
	 * for both (plorpos-rgds.23; sleep left it lit, .18.2). sway's output
	 * power, not this, decides whether that panel is on at all. */
	if (disp2_fd >= 0 && pwrite(disp2_fd, s, n, 0) != n)
		fprintf(stderr, "settings: bottom backlight write %d failed\n", raw);
#endif
}

#ifdef PLATFORM_RGDS
/* What each panel shows: the primary at its level (never below rung 1), the
 * secondary at its own - dark at 0 - but lit at 1 at least while a DS game
 * has both panels (rgds_game_top). */
static void bright_raws(int *top, int *bot)
{
	int p = clampi(cur_bright, 1, BRIGHT_MAX);
	int q = clampi(cur_bright2 < 0 ? p : cur_bright2, rgds_game_top ? 1 : 0, BRIGHT_MAX);

	*top = bright_ladder[g_prim_bottom ? q : p];
	*bot = bright_ladder[g_prim_bottom ? p : q];
}

/* The secondary dark: its touches are nobody's (plorpos-rgds.27). */
static bool sec_dark(void)
{
	return cur_bright2 == 0 && !rgds_game_top;
}

static void bl_put(int fd, int raw, const char *which)
{
	char s[8];
	int n = snprintf(s, sizeof s, "%d\n", raw);

	if (fd >= 0 && pwrite(fd, s, n, 0) != n)
		fprintf(stderr, "settings: %s backlight write %d failed\n", which, raw);
}

void apply_brightness(int b)
{
	int top, bot;

	cur_bright = clampi(b, 1, BRIGHT_MAX);
	bright_raws(&top, &bot);
	bl_put(disp_fd, top, "top");
	bl_put(disp2_fd, bot, "bottom");
}

/* /run, for diatom: which panel a one-screen game is on, so its brightness
 * keys know which level is which (port/gkd.c RGDS_PRIMARY). */
static void primary_mark(void)
{
	FILE *f = fopen("/run/plorpos-primary", "w");

	if (!f) return;
	fputs(g_prim_bottom ? "bottom\n" : "top\n", f);
	fclose(f);
}

/* The secondary's own bar, on its window (plat_bottom_end): the level OSD
 * shows on the screen being changed. Drawn when the secondary next draws -
 * b_epoch makes it - and gone with one more draw when its time is up. */
static Uint32 osd2_until;
static int    osd2_val;

static void osd2_show(int val)
{
	osd2_val = val;
	osd2_until = SDL_GetTicks() + 900;
	b_epoch++;
	/* A screen running there draws on its own clock: draw it now. */
	if (b_session) ui_redraw_now();
}

static void osd2_draw(void)
{
	SDL_Color fill = UI_OSD_BRIGHT;
	int h = UI_BAR_H, pad = 3;

	if (!osd2_until || !bren) return;
	if ((Sint32)(SDL_GetTicks() - osd2_until) > 0) return;
	SDL_SetRenderDrawBlendMode(bren, SDL_BLENDMODE_BLEND);
	SDL_SetRenderDrawColor(bren, 0, 0, 0, 128);
	SDL_RenderFillRect(bren, &(SDL_Rect){ 0, 0, bw, h + pad * 2 });
	SDL_SetRenderDrawColor(bren, 60, 62, 72, 255);
	SDL_RenderFillRect(bren, &(SDL_Rect){ 0, pad, bw, h });
	SDL_SetRenderDrawColor(bren, fill.r, fill.g, fill.b, 255);
	SDL_RenderFillRect(bren, &(SDL_Rect){ 0, pad, bw * osd2_val / BRIGHT_MAX, h });
}

/* The launcher's word on the secondary, over whatever it shows (plat_bottom_note). */
static void (*note_fn)(SDL_Renderer *r);
static Uint32 note_until;

void plat_bottom_note(void (*fn)(SDL_Renderer *r), unsigned ms)
{
	note_fn = fn;
	note_until = SDL_GetTicks() + ms;
	b_epoch++;
	if (b_session) ui_redraw_now();
}

static void note_draw(void)
{
	if (note_until && bren && (Sint32)(SDL_GetTicks() - note_until) <= 0) note_fn(bren);
}

/* One more draw of the secondary once the bar's time is up, to take it off;
 * the note's likewise. */
static void osd2_tick(void)
{
	if (note_until && (Sint32)(SDL_GetTicks() - note_until) > 0) {
		note_until = 0;
		b_epoch++;
		if (b_session) ui_redraw_now();
	}
	if (osd2_until && (Sint32)(SDL_GetTicks() - osd2_until) > 0) {
		osd2_until = 0;
		b_epoch++;
		if (b_session) ui_redraw_now();   /* and off it again */
	}
}

/* Anbernic + volume is the top panel, Home + volume the bottom; whichever is
 * the primary never goes below rung 1, the secondary goes down to dark. */
void rgds_brightness_nudge(int delta)
{
	bool prim = bright_top != g_prim_bottom;

	if (disp_fd < 0) return;
	if (prim) {
		apply_brightness(clampi(cur_bright + delta, 1, BRIGHT_MAX));
		plat_osd_show(1, cur_bright, BRIGHT_MAX);
	} else {
		cur_bright2 = clampi(cur_bright2 + delta, 0, BRIGHT_MAX);
		apply_brightness(cur_bright);
		osd2_show(cur_bright2);
	}
	levels_save();
}

/* The secondary's level from a game (diatom's LEVEL kind=brightness2): it is
 * on the panel already; kept, and its bar shown there. */
void rgds_brightness2_set(int level, bool show)
{
	level = clampi(level, 0, BRIGHT_MAX);
	/* diatom answers every game's start with the level it was sent: no bar
	 * for that, only for a change. */
	if (level == cur_bright2) return;
	cur_bright2 = level;
	/* Not applied: diatom has lit both panels already, and the primary's
	 * level it may have changed too comes back only at the game's end - an
	 * apply here put the primary back to the launcher's old one. */
	levels_save();
	if (show) osd2_show(cur_bright2);
}
#else
void apply_brightness(int b)
{
	cur_bright = b;
	backlight_write(bright_ladder[b]);
}
#endif

/* Dark, not rung 0 (raw 40 is a dim screen); cur_bright is kept so
 * apply_brightness(cur_bright) brings the player's level back. */
void backlight_off(void) { backlight_write(0); }

void jack_forget(void) { }
void mute_forget(void) { }

/* The headphone jack, which the kernel switches and sometimes gets wrong.
 *
 * ROCKNIX's es9018k2m driver owns three pins on gpio4: hp-det (the jack), and
 * hp-con / spk-con (the two amps). On an edge it waits 100 ms, reads hp-det
 * once and re-arms for the opposite edge only - so when the plug's rings are
 * still crossing the detect contact after that read, the last edge is lost
 * and the amps stay set for headphones that are gone: a silent speaker, with
 * the stream still running, until the next edge. Seen 2026-09-29 (plorpos-
 * gkd.9.1), rare, and nothing in userspace makes the driver look again.
 *
 * So this looks instead: every 250 ms, and once the pin has read the same
 * twice, amps that disagree with it are set to match. The data register is
 * write-masked per pin (high half), so this touches only those two pins and
 * cannot race the driver's own writes. Pin numbers are this board's device
 * tree; jack_names_ok() checks it is still that tree, or none of this runs.
 *
 * Audio Output = Speaker overrides the jack here too (user, 2026-09-29): the
 * amps are set for the speaker with headphones in. The kernel still switches
 * to them on a plug, 100 ms after it: that is put right at the next look, and
 * the level is down for that moment (plorpos-lxzb.63). */
#ifndef PLATFORM_RGDS
#define JACK_BANK     0x2ae40000u   /* gpio4 */
#define JACK_DR_L     (0x00 / 4)    /* data out, pins 0-15, write-masked */
#define JACK_EXT      (0x70 / 4)    /* pin levels */
#define JACK_HP_CON   2             /* gpio-130 */
#define JACK_SPK_CON  4             /* gpio-132 */
#define JACK_DET      6             /* gpio-134 */
#endif

static volatile uint32_t *jack_regs;
static bool               jack_in;
static bool               route_speaker_only;   /* Audio Output = Speaker */

#ifndef PLATFORM_RGDS            /* its jack: rgds_jack_worker */
/* The 3.5mm limit on the built-in output, between the plug and the driver's
 * switch to the headphones 100 ms later (plorpos-lxzb.56): the launcher's own
 * look is up to 0.35 s away. Its level is the speaker's too, as when the
 * launcher caps it. */
static void jack_cap(bool look);
static int  jack_lower(int top, bool look);
static void jack_set(int level);
static int  jack_back = -1;         /* Speaker: the level to go back to once the amps are right; under jack_mu */
#define JACK_DIP_MS  300            /* the driver has switched by then */
#define JACK_LOOK_MS 10
#define JACK_FIX_MS  250

static bool jack_names_ok(void)
{
	static const char *want[] = {
		"GPIOs 128-159, parent: platform/2ae40000.gpio",
		"gpio-130 (", "avrman-hp-con",
		"gpio-132 (", "avrman-spk-con",
		"gpio-134 (", "avrman-hp-det",
	};
	char line[256];
	int  seen = 0;
	FILE *f = fopen("/sys/kernel/debug/gpio", "r");

	if (!f) return false;
	while (fgets(line, sizeof line, f)) {
		if (strstr(line, want[0])) seen |= 1;
		for (int i = 1; i < 7; i += 2)
			if (strstr(line, want[i]) && strstr(line, want[i + 1])) seen |= 2 << (i / 2);
	}
	fclose(f);
	return seen == 15;
}

static void *jack_worker(void *arg)
{
	const uint32_t mask = 1u << (16 + JACK_HP_CON) | 1u << (16 + JACK_SPK_CON);
	int  last  = -1, seen = -1, looks = 0;
	bool fixed = false, dip = false;    /* dip: a plug the driver has not followed yet */
	bool put = false;
	unsigned plugged = 0;
	(void)arg;

	for (;; usleep(JACK_LOOK_MS * 1000)) {
		int      det = jack_regs[JACK_EXT] >> JACK_DET & 1;

		if (det && seen == 0) {
			__atomic_store_n(&jack_in, true, __ATOMIC_RELAXED);
			plugged = plat_now_ms();
			dip = true;
			jack_cap(false);
		}
		seen = det;
		if (__atomic_load_n(&route_speaker_only, __ATOMIC_RELAXED)) {
			/* The driver goes to the headphones all the same. */
			bool on = jack_regs[JACK_DR_L] >> JACK_HP_CON & 1;

			if (on) {
				jack_regs[JACK_DR_L] = mask | 1u << JACK_SPK_CON;
				if (!put) fprintf(stderr, "jack: amps set for the speaker\n");
			}
			put = on;
			if (dip) {
				int top = aout_limit_level(AOUT_WIRED, VOL_MAX), was;

				pthread_mutex_lock(&jack_mu);
				dip = !on && plat_now_ms() - plugged < JACK_DIP_MS;
				/* Again until then: Diatom may set a level too. */
				was = dip ? jack_lower(top < PLAT_OUT_CAP ? top : PLAT_OUT_CAP, jack_back >= 0) : -1;
				if (was >= 0) jack_back = was;
				if (!dip && jack_back >= 0) jack_set(jack_back);
				if (!dip) jack_back = -1;
				pthread_mutex_unlock(&jack_mu);
			}
		} else if (dip) {
			pthread_mutex_lock(&jack_mu);
			jack_back = -1;
			pthread_mutex_unlock(&jack_mu);
			dip = plat_now_ms() - plugged < JACK_DIP_MS;
		}
		if (looks++ % (JACK_FIX_MS / JACK_LOOK_MS)) continue;
		uint32_t out = jack_regs[JACK_DR_L];
		int      hp  = out >> JACK_HP_CON & 1, spk = out >> JACK_SPK_CON & 1;
		int      phones = det && !__atomic_load_n(&route_speaker_only, __ATOMIC_RELAXED);
		bool     fix = det == last && (hp != phones || spk == phones);

		__atomic_store_n(&jack_in, det == 1, __ATOMIC_RELAXED);
		if (fix) {
			/* From Speaker to Auto with a cable in: the limit first, and the
			 * sound already on its way to the amps played out, as long as the
			 * driver waits (plorpos-lxzb.62). */
			if (phones) {
				jack_cap(true);
				usleep(100000);
				if (__atomic_load_n(&route_speaker_only, __ATOMIC_RELAXED)) continue;
			}
			jack_regs[JACK_DR_L] = mask | (uint32_t)phones << JACK_HP_CON
			                            | (uint32_t)!phones << JACK_SPK_CON;
			/* Once per run of fixes, so a driver that fights back cannot
			 * fill the card's log. */
			if (!fixed) fprintf(stderr, "jack: amps set for %s\n",
			                    phones ? "headphones" : "the speaker");
		}
		fixed = fix;
		last  = det;
	}
	return NULL;
}

static void jack_init(void)
{
	pthread_t t;
	void *p;
	int fd;

	if (!jack_names_ok()) {
		fprintf(stderr, "jack: not the expected gpio layout, no jack watch\n");
		return;
	}
	fd = open("/dev/mem", O_RDWR | O_SYNC | O_CLOEXEC);
	if (fd < 0) return;
	p = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_SHARED, fd, JACK_BANK);
	close(fd);
	if (p == MAP_FAILED) return;
	jack_regs = p;
	jack_in = jack_regs[JACK_EXT] >> JACK_DET & 1;      /* before the first level is set */
	if (pthread_create(&t, NULL, jack_worker, NULL) == 0) pthread_detach(t);
}
#endif

/* Where the sound goes (plorpos-gkd.9.3). Every player opens ALSA's "default",
 * which is PipeWire's default sink, and PipeWire moves running streams when
 * that changes - so routing here is choosing the default sink, and Diatom and
 * Muse are never told a device. ROCKNIX's module-switch-on-connect already
 * makes a new headset the default; this adds the launcher's rules on top:
 * a USB DAC wins, then a cable (the kernel puts it on the built-in sink),
 * Speaker never uses a DAC or Bluetooth, and a headset or DAC going away while
 * it was playing pauses Muse, as a phone does.
 *
 * Driven by `pactl subscribe` - one child for the launcher's life, woken only
 * when a sink comes, goes or the default changes - plus the jack watchdog's
 * pin and the player's setting, both looked at every 250 ms for nothing. */
static bool route_bt;               /* PipeWire has a Bluetooth sink */
static bool route_usb;              /* PipeWire has a USB DAC's sink */
static int  sink_level = -1;        /* the default sink's volume, in rungs */
static int  wpctl_level(void);
#ifdef PLATFORM_RGDS
/* The headphones have an output of their own there, which comes and goes with the
 * cable; the speaker's goes when it comes. Taken as a DAC's: silent from its
 * creation, capped, then opened. The launcher is told of the cable only then. */
static bool route_wired;
#define cable_in() __atomic_load_n(&jack_in, __ATOMIC_RELAXED)
static bool out_wired(const char *name) { return strstr(name, "HiFi__Headphones__") != NULL; }
#else
#define cable_in() plat_headphones_present()
static bool out_wired(const char *name) { (void)name; return false; }
#endif

static aout_dest out_dest(const char *name)
{
	return out_wired(name) ? AOUT_WIRED : !strncmp(name, "bluez_output.", 13) ? AOUT_BT : AOUT_USB;
}

void plat_audio_speaker_only(bool on) { __atomic_store_n(&route_speaker_only, on, __ATOMIC_RELAXED); }
bool plat_bt_audio(void) { return __atomic_load_n(&route_bt, __ATOMIC_RELAXED); }
bool plat_usb_audio(void) { return __atomic_load_n(&route_usb, __ATOMIC_RELAXED); }

/* The same note btplayer leaves on the Brick for a headset's own buttons, and
 * musec reads it wherever Muse matters; tmpfs, so nothing reaches the card. */
static void btkey_write(const char *act)
{
	struct timespec t;
	FILE *f = fopen("/tmp/tortos_btkey.new", "w");

	if (!f) return;
	clock_gettime(CLOCK_MONOTONIC, &t);
	fprintf(f, "%s %ld\n", act, (long)t.tv_sec * 1000 + t.tv_nsec / 1000000);
	if (fclose(f) == 0) rename("/tmp/tortos_btkey.new", "/tmp/tortos_btkey");
}

enum { ON_BUILTIN, ON_BT, ON_USB };   /* which sink route_eval chose last */

/* Its exit status, -1 if it could not be started. */
static int pactl_run(char *const argv[])
{
	extern char **environ;
	pid_t pid;
	int st = 0;

	if (posix_spawnp(&pid, argv[0], NULL, NULL, argv, environ) != 0) return -1;
	waitpid(pid, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : 1;
}

/* A headset or DAC is a new node too, at 1.0 until WirePlumber's restore
 * reaches it - and it can miss, as the speaker's did (plorpos-3yv.63): IEMs on
 * a DAC at 100% is hearing damage (plorpos-3yv.68). So each new one gets a
 * real change and back at its own stored level - the route, which wpctl
 * reads; pactl reads the node - before it can become the default. wpctl
 * takes the object id, which only pactl's long list gives by name. */
#define OUT_CAP PLAT_OUT_CAP   /* the highest level a headset or DAC arrives at */

/* The node's own level, -1 unknown, and its object id, "" if not listed. */
static int sink_look(const char *name, char id[16])
{
	char line[256];
	bool mine = false;
	int lv = -1;
	FILE *f = popen("pactl list sinks 2>/dev/null", "r");

	id[0] = '\0';
	if (!f) return -1;
	while (fgets(line, sizeof line, f)) {
		char *v = line + strspn(line, " \t"), *pct;
		if (!strncmp(v, "Name: ", 6)) { v += 6; v[strcspn(v, "\n")] = '\0'; mine = !strcmp(v, name); }
		else if (mine && !strncmp(v, "Volume: ", 8) && (pct = strchr(v, '/')))
			lv = (atoi(pct + 1) * VOL_MAX + 50) / 100;
		/* Whole key: a bluez sink lists spa.object.id first. */
		else if (mine && !strncmp(v, "object.id = \"", 13) && !id[0])
			snprintf(id, 16, "%.*s", (int)strcspn(v + 13, "\""), v + 13);
	}
	pclose(f);
	return lv;
}

#ifdef PLATFORM_RGDS
/* The Volume Limiter's, of the DAC, headset or headphones that came last. */
int rgds_out_limit(void) { return aout_limit_level(out_is, VOL_MAX); }
static bool on_wired;               /* the sound is on the headphones, whatever was chosen since */
bool rgds_on_wired(void) { return __atomic_load_n(&on_wired, __ATOMIC_ACQUIRE); }
#endif

/* The highest level a new one may be at: OUT_CAP (plorpos-3yv.73), or its Volume
 * Limiter limit when that is lower (plorpos-bn9.9). */
static int out_top(aout_dest d)
{
	int top = aout_limit_level(d, VOL_MAX);

	return top < OUT_CAP ? top : OUT_CAP;
}

/* An object's level as wpctl has it, the route's; -1 if it cannot say. */
static int wpctl_get(const char *id)
{
	char line[64];
	float v;
	int lv = -1;
	FILE *f;

	snprintf(line, sizeof line, "wpctl get-volume %s 2>/dev/null", id);
	if (!(f = popen(line, "r"))) return -1;
	if (fscanf(f, "Volume: %f", &v) == 1) lv = clampi((int)(v * VOL_MAX + 0.5f), 0, VOL_MAX);
	pclose(f);
	return lv;
}

static void wpctl_set(char *id, int level)
{
	char v[8];
	char *set[] = { "wpctl", "set-volume", id, v, NULL };

	snprintf(v, sizeof v, "%.2f", (float)level / VOL_MAX);
	pactl_run(set);
}

/* A DAC or headset. */
typedef struct {
	int      serial;
	char     id[16];            /* wpctl's */
	bool     open;              /* in use: outgate.sh's rule lifted from it */
	unsigned since;             /* first seen */
	int      over;              /* what it read last time */
	int      less;              /* so many levels under the cap are asked for */
	int      was;               /* the loudest it read */
	bool     nudged;
	bool     wired;             /* the RG DS's headphones */
	bool     shut;              /* and in use, but not heard yet: wired_open */
} out_dev;

/* WirePlumber restores a DAC's level 20-30 ms after the node. A headset says its
 * own volume once AVRCP is up, which BlueZ starts 2 s after the sound. */
#define HOLD_USB_MS 1000
#define HOLD_BT_MS  4000

static bool out_gate(char *id, bool open);

/* One look at an output not in use: its level, once it may be used; -1 until
 * then. outgate.sh's rule keeps it silent from its creation (plorpos-lxzb.49) until
 * it has been there long enough for a level of its own to come, and both its
 * route and its node are seen at or under the cap. No waiting in here: the
 * route thread looks again every 250 ms. */
static int sink_resync(const char *name, out_dev *h)
{
	char *id = h->id;
	bool bt = !strncmp(name, "bluez_output.", 13);
	int top = out_top(out_dest(name)), now = sink_look(name, id), lv, over;
	bool same, lowest;

	if (!id[0]) return -1;
	/* Open from before a new `pactl subscribe`: not heard during what follows. */
	if (!h->nudged) out_gate(id, false);
	lv = wpctl_get(id);
	over = lv > now ? lv : now;
	if (over > h->was) h->was = over;
	/* The same again after a set: it has steps of its own and rounded up, so
	 * one level less each time. When its lowest step is over a low limit, that
	 * one: or it is never heard. */
	same   = over > top && over == h->over;
	lowest = same && h->less >= top - 1 && over <= OUT_CAP;
	h->over = over;
	if (over > top && !lowest && (lv > top || same)) {
		if (same && h->less < top - 1) h->less++;
		wpctl_set(id, top - h->less);
		return -1;
	}
	/* A real change and back, once, and when only the node is over. */
	if (!h->nudged || (over > top && !lowest)) {
		char *up[] = { "wpctl", "set-volume", id, "0.01+", NULL };
		char *dn[] = { "wpctl", "set-volume", id, "0.01-", NULL };

		h->nudged = true;
		pactl_run(up);
		pactl_run(dn);
		return -1;
	}
	if (now < 0 || plat_now_ms() - h->since < (bt ? HOLD_BT_MS : HOLD_USB_MS)) return -1;
	return now;
}

/* Heard, or silent whatever its level: the ceiling outgate.sh's rule sets. */
static bool out_gate(char *id, bool open)
{
	char *argv[] = { "sh", "-c", "exec pw-cli s $0 Props \"{ params = [ \\\"channelmix.max-volume\\\" $1 ] }\" > /dev/null",
	                 id, open ? "10.0" : "0.0", NULL };
	int rc = pactl_run(argv);

	return !rc || rc == 127;            /* 127, no pw-cli: outgate.sh has set no rule either */
}

/* Into use, just seen at `level`. */
static bool out_open(const char *name, out_dev *h, int level)
{
	int top = out_top(out_dest(name));

	h->shut = h->wired;
	if (!h->shut && !out_gate(h->id, true)) return false;
	if (h->was > top) fprintf(stderr, "audio: new output %s capped at level %d (was %d)\n", name, level, h->was);
	else              fprintf(stderr, "audio: new output %s re-synced\n", name);
	h->open = true;
	h->over = h->less = h->was = 0;
	snprintf(out_id, sizeof out_id, "%s", h->id);
	out_is = out_dest(name);
	out_since = plat_now_ms();
	out_asked = level;
	out_over  = -1;
	return true;
}

/* Out of use: its level is not watched then, so silent until it is looked at
 * again. PipeWire may also go to it by itself when another one is pulled. */
static void out_close(out_dev *h)
{
	h->open = false;
	out_gate(h->id, false);
	if (!strcmp(out_id, h->id)) out_id[0] = '\0';
}

/* The default sink's level, for sink_level. A headset can say its own volume
 * later than the hold, and PipeWire then plays at that: for the first 10 s in
 * use, a level over the cap that neither the player's keys here nor Diatom's
 * asked for is set back, and not told on. */
#define OUT_WATCH_MS 10000

static int wpctl_level_safe(void)
{
	int cur = __atomic_load_n(&sink_level, __ATOMIC_RELAXED);
	int game, allow, lv;

	if (out_id[0] && plat_now_ms() - out_since >= OUT_WATCH_MS) out_id[0] = '\0';
	if (!out_id[0]) return wpctl_level();
	pthread_mutex_lock(&sink_mu);
	allow = out_top(out_is);
	if (out_asked > allow) allow = out_asked;
	/* As Diatom's line comes in: it does so before its set lands.
	 * Its keys go in steps; a leap is what it read off the output. */
	game = __atomic_load_n(&out_game, __ATOMIC_RELAXED) ? plat_resident_volume(NULL) : -1;
	if (game > allow && game <= cur + 4) allow = game;
	lv = wpctl_get(out_id);
	/* Near what was asked, and there again after a set: its own rounding. */
	if (lv > allow && (lv != out_over || lv > allow + 3)) {
		if (lv != out_over)
			fprintf(stderr, "audio: new output went to level %d by itself, back to %d\n", lv, allow);
		out_over = lv;
		wpctl_set(out_id, allow);
		lv = wpctl_get(out_id);
	}
	if (lv <= allow || (lv == out_over && lv <= allow + 3)) cur = wpctl_level();
	pthread_mutex_unlock(&sink_mu);
	return cur;
}

static char builtin_sink[128];      /* its name, for jack_cap; under vol_mu */

#ifndef PLATFORM_RGDS
/* The built-in output's level, whatever the default is. */
static void jack_set(int level)
{
	char name[128], pct[16];
	char *set[] = { "pactl", "set-sink-volume", name, pct, NULL };

	pthread_mutex_lock(&vol_mu);
	snprintf(name, sizeof name, "%s", builtin_sink);
	pthread_mutex_unlock(&vol_mu);
	snprintf(pct, sizeof pct, "%d%%", level * 100 / VOL_MAX);
	if (name[0]) pactl_run(set);
}

/* Down to `top`: what it was, -1 if it was no louder. `look`: ask PipeWire,
 * whatever sink_level says. */
static int jack_lower(int top, bool look)
{
	char name[128], id[16];
	int lv;

	pthread_mutex_lock(&vol_mu);
	snprintf(name, sizeof name, "%s", builtin_sink);
	pthread_mutex_unlock(&vol_mu);
	if (!name[0]) return -1;
	/* The level known is the default output's; a headset's or DAC's says nothing
	 * here. Set under a DAC too: pulled, the sound is here at once. */
	lv = look || __atomic_load_n(&route_bt, __ATOMIC_RELAXED) ||
	     __atomic_load_n(&route_usb, __ATOMIC_RELAXED) ? -1 : __atomic_load_n(&sink_level, __ATOMIC_RELAXED);
	if (lv < 0) lv = sink_look(name, id);
	if (lv >= 0 && lv <= top) return -1;
	jack_set(top);
	fprintf(stderr, "jack: headphones in, level %d down to %d\n", lv, top);
	return lv;
}

/* Headphones that are to be heard: their 3.5mm limit. */
static void jack_cap(bool look)
{
	int top = aout_limit_level(AOUT_WIRED, VOL_MAX);

	if (top >= VOL_MAX || __atomic_load_n(&route_speaker_only, __ATOMIC_RELAXED)) return;
	pthread_mutex_lock(&jack_mu);
	jack_lower(top, look);
	pthread_mutex_unlock(&jack_mu);
}
#endif

#define FRESH 4
static out_dev outs[FRESH];         /* the DACs and headsets there are */
static int nouts;
static bool sink_holding;           /* one is not safe yet: looked at again */

/* The sound is on the speaker, or on nothing yet. */
static bool spk_alone(void)
{
	for (int i = 0; i < nouts; i++) if (outs[i].open) return false;
	return true;
}

#ifndef PLATFORM_RGDS
/* A level about to be set on the output in use, `sink`: not over the 3.5mm limit
 * when that is the headphones, for the launcher may not have seen the cable yet.
 * Over it, it is a DAC's or headset's: to that one by its id, not to the default,
 * which is the headphones the moment it is pulled. -1: not now, jack_worker sets
 * it once the amps are right. Under sink_mu and jack_mu. */
static int jack_hold(int want, char **sink)
{
	int top = aout_limit_level(AOUT_WIRED, VOL_MAX);

	if (want >= 0 && jack_back >= 0) { jack_back = want; return -1; }
	if (want <= top || !plat_headphones_present() || __atomic_load_n(&route_speaker_only, __ATOMIC_RELAXED)) return want;
	for (int i = 0; i < nouts; i++) if (outs[i].open) { *sink = outs[i].id; return want; }
	return top;
}
#else
/* ---- the RG DS's jack (plorpos-lxzb.57) ----
 *
 * The socket hangs on the same codec output as the speaker's amps, so a plug is
 * heard at the contact, at the speaker's level. The kernel tells of it 150 ms
 * later, and only then does WirePlumber change the card from the Speaker output
 * to the Headphones one. So the pin is looked at every 10 ms, and the speaker's
 * output is silenced at once - its ceiling, not its level, which WirePlumber
 * keeps for when the cable goes. The headphones' output is silent from its
 * creation (outgate.sh) and gets its level as a new DAC does (sink_resync).
 * Audio Output = Speaker cannot keep the sound out of the socket here: a cable
 * wins over it. */
#define RJACK_EXT     (0x70 / 4)    /* gpio4's pin levels */
#define RJACK_DET     18            /* GPIO4_C2, high with a cable in */
#define RJACK_LOOK_MS 10
#define SPK_NEW_MS    500           /* WirePlumber has put its level back by then */

static int      fd_jack = -1;       /* the kernel's word, SW_HEADPHONE_INSERT */
/* The speaker's output, under jack_mu; only the route thread changes which. */
static char     spk_id[16];
static int      spk_serial = -1;
static int      spk_shut = -1;      /* silenced; -1 not known, from before this launcher */
static unsigned spk_since;
static bool     spk_fresh;          /* new, its level not made sure of yet */
static int      spk_own = -1;       /* its level when last in use, -1 not known */
static int      spk_start = -1;     /* the level saved when the launcher started */

static void jack_cap(bool look) { (void)look; }     /* never on the speaker's output */

static bool jack_look(void)
{
	unsigned long sw[SW_MAX / (8 * sizeof(unsigned long)) + 1] = { 0 };

	/* Either one: when they disagree, quiet. */
	if (jack_regs && jack_regs[RJACK_EXT] >> RJACK_DET & 1) return true;
	return fd_jack >= 0 && ioctl(fd_jack, EVIOCGSW(sizeof sw), sw) >= 0 &&
	       (sw[SW_HEADPHONE_INSERT / (8 * sizeof sw[0])] >> (SW_HEADPHONE_INSERT % (8 * sizeof sw[0])) & 1);
}

/* Silent with a cable in, heard without - not yet when it comes for the first time
 * since the start, until spk_tend has it at no more than the level saved
 * (plorpos-lxzb.69). Under jack_mu. Opened only by the route thread: an id is used
 * again, and only that one has just seen whose it is. */
static void spk_gate(bool may_open)
{
	int in = cable_in() || (spk_fresh && spk_own < 0 && spk_start >= 0 && !starting);

	if (!spk_id[0] || spk_shut == in || (!in && !may_open)) return;
	if (out_gate(spk_id, !in)) spk_shut = in;
}

/* Which one it is now, "" none. False: PipeWire does not say its id yet. */
static bool spk_note(const char *name, int serial)
{
	char id[16] = "";
	bool known;

	if (!name[0]) serial = -1;
	if (serial != spk_serial && name[0]) sink_look(name, id);
	pthread_mutex_lock(&jack_mu);
	if (serial != spk_serial) {
		snprintf(spk_id, sizeof spk_id, "%s", id);
		spk_serial = id[0] ? serial : -1;
		spk_shut   = -1;
		spk_since  = plat_now_ms();
		spk_fresh  = id[0] != '\0';
	}
	spk_gate(true);
	known = !name[0] || spk_id[0];
	pthread_mutex_unlock(&jack_mu);
	return known;
}

/* The route thread's every look. True: the output's level is to be read again. */
static bool spk_tend(void)
{
	char *up[] = { "wpctl", "set-volume", spk_id, "0.01+", NULL };
	char *dn[] = { "wpctl", "set-volume", spk_id, "0.01-", NULL };
	bool done;

	pthread_mutex_lock(&jack_mu);
	spk_gate(true);
	/* A real change and back at its own level, as for a DAC: the node can miss
	 * WirePlumber's restore and play at full (plorpos-3yv.63). A game that went
	 * on meanwhile may have set it to the headphones' level. */
	done = spk_fresh && !cable_in() && plat_now_ms() - spk_since >= SPK_NEW_MS;
	if (done) {
		pactl_run(up);
		if (spk_own >= 0) wpctl_set(spk_id, spk_own);
		else {
			pactl_run(dn);
			/* Not in use since the start, for a cable: at the system's stored
			 * level. Down to the one saved, never up to it: that may be the
			 * headphones' or a DAC's (plorpos-lxzb.69). */
			if (!starting && spk_start >= 0 && wpctl_get(spk_id) > spk_start) wpctl_set(spk_id, spk_start);
		}
		spk_fresh = false;
		spk_gate(true);
	}
	pthread_mutex_unlock(&jack_mu);
	return done;
}

/* The headphones are heard some looks after they got the sound: by then the
 * launcher and a game know their limit, and a key held goes no further. */
#define WIRED_TELL_MS 250

static void wired_open(void)
{
	int top = aout_limit_level(AOUT_WIRED, VOL_MAX), lv;

	for (int i = 0; i < nouts; i++) {
		if (!outs[i].open || !outs[i].shut || plat_now_ms() - out_since < WIRED_TELL_MS) continue;
		pthread_mutex_lock(&sink_mu);
		lv = wpctl_get(outs[i].id);
		if (lv > top) wpctl_set(outs[i].id, top);
		else if (lv >= 0 && out_gate(outs[i].id, true)) {
			outs[i].shut = false;
			fprintf(stderr, "jack: headphones heard, level %d\n", lv);
		}
		pthread_mutex_unlock(&sink_mu);
	}
}

/* Between two outputs: the default's level is not one to go by. */
static bool out_between(void) { return spk_alone() && (cable_in() || spk_fresh); }

static void *rgds_jack_worker(void *arg)
{
	bool was = false, told = false;
	unsigned since = 0;
	(void)arg;

	for (;; usleep(RJACK_LOOK_MS * 1000)) {
		bool in = jack_look();

		__atomic_store_n(&jack_in, in, __ATOMIC_RELAXED);
		if (in && !was) {
			pthread_mutex_lock(&jack_mu);
			spk_gate(false);
			pthread_mutex_unlock(&jack_mu);
			since = plat_now_ms();
			told = false;
		}
		if (in != was) fprintf(stderr, "jack: cable %s\n", in ? "in, speaker silenced" : "out");
		was = in;
		if (in && !told && plat_now_ms() - since > 5000) {
			told = true;
			if (!__atomic_load_n(&route_wired, __ATOMIC_RELAXED))
				fprintf(stderr, "jack: cable in, but no headphones output came: silent\n");
		}
	}
	return NULL;
}

/* As above. To the output in use by its id, never to one still silent: that would
 * be the speaker's level on the headphones, or theirs on the speaker. */
static int jack_hold(int want, char **sink)
{
	int top = aout_limit_level(AOUT_WIRED, VOL_MAX);

	for (int i = 0; i < nouts; i++) {
		if (!outs[i].open) continue;
		*sink = outs[i].id;
		return outs[i].wired && want > top ? top : want;
	}
	return cable_in() ? -1 : want;
}
#endif

/* True: the sound went to a new DAC or headset, and sink_level is its level. */
static bool route_eval(int *on)
{
	static char set_last[128];          /* the default this process set last */
	char line[256], bt[128] = "", usb[128] = "", wired[128] = "", builtin[128] = "", def[128] = "";
	char name[FRESH][128];
	int at[FRESH], n = 0, use, spk = -1;
	out_dev h[FRESH];
	const char *want;
	bool speaker = __atomic_load_n(&route_speaker_only, __ATOMIC_RELAXED);
	FILE *f = popen("pactl list short sinks 2>/dev/null", "r");

	if (!f) return false;
	/* By name, not by order: a USB DAC is an alsa_output too, and taking the
	 * first one as the built-in only worked while it happened to list second.
	 * PipeWire names every USB card's sink alsa_output.usb-<vendor>_<product>,
	 * whatever the DAC. */
	while (fgets(line, sizeof line, f)) {
		char sink[128];
		int id;
		if (sscanf(line, "%d %127s", &id, sink) != 2) continue;
		if (!strncmp(sink, "bluez_output.", 13) || !strncmp(sink, "alsa_output.usb-", 16) || out_wired(sink)) {
			if (n == FRESH) continue;
			/* pactl's index is the serial: never reused. */
			h[n] = (out_dev){ .serial = id, .since = plat_now_ms(), .wired = out_wired(sink) };
			for (int i = 0; i < nouts; i++) if (outs[i].serial == id) h[n] = outs[i];
			snprintf(name[n++], sizeof name[0], "%s", sink);
		}
		else if (!strncmp(sink, "alsa_output.", 12) && !builtin[0]) {
			snprintf(builtin, sizeof builtin, "%s", sink);
			spk = id;
		}
	}
	pclose(f);
#ifdef PLATFORM_RGDS
	bool holding = !spk_note(builtin, spk), came;
#else
	bool holding = false, came;
	(void)spk;
#endif
	if (builtin[0]) {
		pthread_mutex_lock(&vol_mu);
		snprintf(builtin_sink, sizeof builtin_sink, "%s", builtin);
		pthread_mutex_unlock(&vol_mu);
		/* A cable in since before the start, or since before this name was
		 * known, under a DAC: pulled, the sound is here at once. */
		if (plat_headphones_present()) jack_cap(true);
	}
	for (int i = 0; i < n; i++) {
		at[i] = h[i].open ? 0 : sink_resync(name[i], &h[i]);
		if (at[i] < 0) {
			/* As if it were not there, until a look finds it safe. */
			if (!sink_holding) fprintf(stderr, "audio: new output %s not used yet\n", name[i]);
			holding = true;
			continue;
		}
		if (h[i].wired) { snprintf(wired, sizeof wired, "%.127s", name[i]); continue; }
		/* Two headsets, or two DACs: keep the one in use. */
		bool isbt = !strncmp(name[i], "bluez_output.", 13);
		if (isbt && (!bt[0] || h[i].open))   snprintf(bt, sizeof bt, "%.127s", name[i]);
		if (!isbt && (!usb[0] || h[i].open)) snprintf(usb, sizeof usb, "%.127s", name[i]);
	}
	if ((f = popen("pactl get-default-sink 2>/dev/null", "r"))) {
		if (fgets(def, sizeof def, f)) def[strcspn(def, "\n")] = '\0';
		pclose(f);
	}
	/* The one chosen is opened only now. */
	for (;;) {
		if (wired[0] && (speaker || !usb[0])) want = wired;
		else if (speaker)                    want = builtin;
		else if (usb[0])                     want = usb;
		else if (cable_in() || !bt[0])       want = builtin;
		else                                 want = bt;
		for (use = n - 1; use >= 0 && strcmp(name[use], want); use--) ;
		came = use >= 0 && !h[use].open;
		if (!came || out_open(name[use], &h[use], at[use])) break;
		holding = true;
		if (want == usb) usb[0] = '\0'; else if (want == wired) wired[0] = '\0'; else bt[0] = '\0';
	}
	/* One that went is said now, one that came below, once it has the sound. */
	if (!bt[0])  __atomic_store_n(&route_bt, false, __ATOMIC_RELAXED);
	if (!usb[0]) __atomic_store_n(&route_usb, false, __ATOMIC_RELAXED);
#ifdef PLATFORM_RGDS
	/* The level known was theirs, not the speaker's. */
	if (!wired[0] && plat_headphones_present()) {
		__atomic_store_n(&sink_level, -1, __ATOMIC_RELEASE);
		__atomic_store_n(&route_wired, false, __ATOMIC_RELEASE);
	}
#endif

	if ((*on == ON_BT && !bt[0]) || (*on == ON_USB && !usb[0])) {
		fprintf(stderr, "audio: %s gone, pausing Muse\n", *on == ON_USB ? "USB DAC" : "headset");
		btkey_write("pause");
	}
	*on = want == usb ? ON_USB : want == bt ? ON_BT : ON_BUILTIN;
	/* Also when PipeWire already fell back to it: the default WirePlumber
	 * keeps is the one last SET, so a DAC that left stays it and on its
	 * return takes the streams at once (as platform_rotate.c). */
	if (want[0] && (strcmp(want, def) || strcmp(want, set_last))) {
		char *argv[] = { "pactl", "set-default-sink", (char *)want, NULL };

		snprintf(set_last, sizeof set_last, "%s", want);
		fprintf(stderr, "audio: output %s\n",
		        want == usb ? "USB DAC" : want == bt ? "bluetooth" : want == wired ? "3.5mm headphones" : "built-in");
		pactl_run(argv);
	}
	for (int i = 0; i < n; i++) if (h[i].open && i != use) out_close(&h[i]);
	if (n || builtin[0]) {              /* or pactl had no answer */
		memcpy(outs, h, n * sizeof h[0]);
		nouts = n;
	}
	sink_holding = holding;
	/* The level first, then the output it is of: main.c reads them the other
	 * way round. A level still on its way is the last output's: dropped. */
	if (came) __atomic_store_n(&sink_level, at[use], __ATOMIC_RELEASE);
	__atomic_store_n(&route_bt, bt[0] != '\0', __ATOMIC_RELEASE);
	__atomic_store_n(&route_usb, usb[0] != '\0', __ATOMIC_RELEASE);
#ifdef PLATFORM_RGDS
	__atomic_store_n(&route_wired, wired[0] != '\0', __ATOMIC_RELEASE);
	__atomic_store_n(&on_wired, wired[0] && want == wired, __ATOMIC_RELEASE);
#endif
	if (came) {
		pthread_mutex_lock(&vol_mu);
		vol_want = -1;
		out_new = true;
		pthread_mutex_unlock(&vol_mu);
	}
	return came;
}

/* The route thread's every look while it is the start. True: the output's level
 * is to be read again. */
static bool start_tend(void)
{
	unsigned now = plat_now_ms();
	bool alone = spk_alone(), other = sink_holding && !__atomic_load_n(&route_speaker_only, __ATOMIC_RELAXED), ready;
	char name[128], id[16];
	int want;

	if (!starting) return false;
#ifdef PLATFORM_RGDS
	other |= cable_in();
#endif
	if (!start_first) start_first = now;
	pthread_mutex_lock(&vol_mu);
	snprintf(name, sizeof name, "%s", builtin_sink);
	want = vol_last;
#ifdef PLATFORM_RGDS
	if (spk_start < 0) spk_start = want;
#endif
	if (!alone || (name[0] && (!other || now - start_first >= START_HOLD_MS))) vol_ready = true;
	ready = vol_ready;
	pthread_cond_signal(&vol_cv);
	pthread_mutex_unlock(&vol_mu);

	/* Under a DAC or headset the level saved may be that one's, and the speaker's
	 * own lower: only brought down to it, for when that one goes. */
	if (name[0] && want >= 0 && !start_right && (!alone || !ready)) {
		pthread_mutex_lock(&jack_mu);
		if (sink_look(name, id) > want && id[0]) wpctl_set(id, want);
		pthread_mutex_unlock(&jack_mu);
	}
	if (!alone ||
	    (start_right && (__atomic_load_n(&out_game, __ATOMIC_RELAXED) || now - start_right >= START_MS)))
		starting = false;
	return starting && start_again;
}

/* The level just read, for sink_level; -1 while it is not the player's. */
static int start_level(int lv)
{
	int want;

	if (!starting) return lv;
	pthread_mutex_lock(&vol_mu);
	want = vol_last;                    /* -1: plat_settings_init has not got to it */
#ifndef PLATFORM_RGDS
	/* As jack_hold sets it. */
	if (plat_headphones_present() && !__atomic_load_n(&route_speaker_only, __ATOMIC_RELAXED) &&
	    want > aout_limit_level(AOUT_WIRED, VOL_MAX)) want = aout_limit_level(AOUT_WIRED, VOL_MAX);
#endif
	start_again = !vol_ready || lv != want;
	if (start_again && vol_ready) {
		if (!out_new) vol_want = vol_last;
		pthread_cond_signal(&vol_cv);
	}
	pthread_mutex_unlock(&vol_mu);
	if (start_again) {
		static int said = -1;

		if (lv >= 0 && lv != said) fprintf(stderr, "audio: start: output at level %d, the player's is %d\n", lv, want);
		said = lv;
		return -1;
	}
	if (!start_right) start_right = plat_now_ms();
	return lv;
}

static void *route_worker(void *arg)
{
	int on = ON_BUILTIN;
	(void)arg;

	/* The start scripts' sign that PipeWire is still coming up; not for ever. */
	for (int i = 0; i < 80 && access("/run/plorpos/sound-wait", F_OK) == 0; i++) usleep(100000);

	for (;;) {
		char *argv[] = { "pactl", "subscribe", NULL };
		int fd[2];
		pid_t pid;
		bool speaker = !route_speaker_only, jack = !cable_in();

		nouts = 0;                              /* a new session: serials start again */
		out_id[0] = '\0';

		if (pipe(fd) < 0) { sleep(2); continue; }
		/* Not posix_spawn: pactl ignores SIGPIPE itself, so a launcher that
		 * died would leave it writing into a pipe nobody reads, one more per
		 * restart. The kernel ends it with the launcher instead - with this
		 * thread, strictly, which lives as long. */
		pid_t parent = getpid();
		pid = fork();
		if (pid == 0) {
			prctl(PR_SET_PDEATHSIG, SIGTERM);
			if (getppid() != parent) _exit(1);      /* died before the prctl */
			dup2(fd[1], STDOUT_FILENO);
			close(fd[0]);
			close(fd[1]);
			execv("/usr/bin/pactl", argv);
			_exit(127);
		}
		close(fd[1]);

		while (pid > 0) {
			struct pollfd p = { fd[0], POLLIN, 0 };
			char buf[1024];
			bool dirty = false;

			/* The first look at once: a cable may be in, over its limit. */
			if (poll(&p, 1, start_first ? 250 : 0) > 0) {
				ssize_t n = read(fd[0], buf, sizeof buf - 1);
				if (n <= 0) break;          /* pipewire-pulse went away */
				buf[n] = '\0';
				dirty = strstr(buf, "'new' on sink #") || strstr(buf, "'remove' on sink #")
				     || strstr(buf, "on server");
			}
			if (speaker != route_speaker_only || jack != cable_in()) {
				speaker = route_speaker_only;
				jack    = cable_in();
				dirty   = true;
			}
			/* No speaker seen yet: its 'new' may have come before us. */
			if (sink_holding || (starting && !vol_ready)) dirty = true;
			bool came = false;
			/* The 3.5mm limit lowered in the menu, maybe under a DAC. */
			static int wired = VOL_MAX;
			int limit = aout_limit_level(AOUT_WIRED, VOL_MAX);
			if (limit < wired && plat_headphones_present()) jack_cap(true);
			wired = limit;
			if (dirty) {
				pthread_mutex_lock(&sink_mu);
				came = route_eval(&on);
				pthread_mutex_unlock(&sink_mu);
			}
#ifdef PLATFORM_RGDS
			if (spk_tend()) dirty = true;
			wired_open();
			if (out_between()) {
				if (!came) __atomic_store_n(&sink_level, -1, __ATOMIC_RELAXED);
				came = true;
			}
#endif
			/* A DAC or headset gone: the built-in output is a new one too. A
			 * volume key counted from the level of what went would set the
			 * speaker to it. */
			static int on_was;
			if (!came && on == ON_BUILTIN && on_was != ON_BUILTIN) {
				pthread_mutex_lock(&vol_mu);
				vol_want = -1;
				out_new = true;
				pthread_mutex_unlock(&vol_mu);
			}
			on_was = on;
			if (start_tend()) dirty = true;
			/* After route_eval, so a new default is the one read. Every
			 * volume set - ours, Diatom's, a headset's - is a sink change. */
			if (!came && (dirty || out_id[0] || (p.revents && strstr(buf, "'change' on sink #"))))
				__atomic_store_n(&sink_level, start_level(wpctl_level_safe()), __ATOMIC_RELAXED);
#ifdef PLATFORM_RGDS
			if (!came && spk_alone()) spk_own = __atomic_load_n(&sink_level, __ATOMIC_RELAXED);
#endif
		}
		close(fd[0]);
		if (pid > 0) { kill(pid, SIGTERM); waitpid(pid, NULL, 0); }
		sleep(1);
	}
	return NULL;
}

/* ---- headset buttons ---------------------------------------------------
 *
 * btplayer's job on the Brick (tools/btplayer.c), without its D-Bus half:
 * BlueZ gives each AVRCP headset a keyboard named `<headset> (AVRCP)` that
 * comes and goes with the connection, so the list is read again every two
 * seconds and a node that has gone is closed. The WF-C510 sends PLAYCD or
 * PAUSECD for a press, by its own idea of the state, NEXTSONG for two and
 * PREVIOUSSONG for three; a hold stays on the earbud. No volume keys: the GKD
 * owns the level. */
#define HEADSETS 4

/* btplayer's key_action, for the same reasons. */
static const char *avrcp_action(unsigned code)
{
	switch (code) {
	case KEY_PLAYCD: case KEY_PLAYPAUSE: case KEY_PLAY: return "toggle";
	case KEY_PAUSECD: case KEY_STOPCD: case KEY_PAUSE:  return "pause";
	case KEY_NEXTSONG: case KEY_FASTFORWARD:           return "next";
	case KEY_PREVIOUSSONG: case KEY_REWIND:            return "prev";
	}
	return NULL;
}

static void *avrcp_worker(void *arg)
{
	struct pollfd p[HEADSETS];
	char node[HEADSETS][24];
	int n = 0;
	(void)arg;

	for (;;) {
		FILE *f = fopen("/proc/bus/input/devices", "r");
		char line[256], *ev;
		bool avrcp = false;

		while (f && fgets(line, sizeof line, f)) {
			char path[24];
			int i;

			if (!strncmp(line, "N: Name=", 8)) {
				avrcp = strstr(line, " (AVRCP)\"") != NULL;
				continue;
			}
			if (!avrcp || strncmp(line, "H: Handlers=", 12) || !(ev = strstr(line, "event")))
				continue;
			avrcp = false;
			snprintf(path, sizeof path, "/dev/input/%.*s", (int)strspn(ev, "event0123456789"), ev);
			for (i = 0; i < n && strcmp(node[i], path); i++) ;
			if (i < n || n == HEADSETS) continue;
			if ((p[n].fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC)) < 0) continue;
			p[n].events = POLLIN;
			snprintf(node[n++], sizeof node[0], "%s", path);
			fprintf(stderr, "audio: headset keys on %s\n", path);
		}
		if (f) fclose(f);

		poll(p, n, 2000);
		for (int i = 0; i < n; i++) {
			struct input_event e;
			ssize_t got;

			if (!p[i].revents) continue;
			while ((got = read(p[i].fd, &e, sizeof e)) == (ssize_t)sizeof e) {
				const char *act = e.type == EV_KEY && e.value == 1 ? avrcp_action(e.code) : NULL;
				if (act) btkey_write(act);
			}
			if (got < 0 && errno != EAGAIN) {   /* the headset went */
				close(p[i].fd);
				p[i] = p[--n];
				memcpy(node[i], node[n], sizeof node[0]);
				i--;
			}
		}
	}
	return NULL;
}

#ifdef PLATFORM_RGDS
/* The pin only where the device tree says so: the RG DS Plus has another. */
static bool rgds_jack_pin(void)
{
	unsigned char b[64] = { 0 };
	FILE *f = fopen("/proc/device-tree/compatible", "r");
	bool ok;

	if (!f) return false;
	ok = fread(b, 1, sizeof b - 1, f) > 0 && !strcmp((char *)b, "anbernic,rg-ds");
	fclose(f);
	if (!ok || !(f = fopen("/proc/device-tree/sound/simple-audio-card,hp-det-gpios", "r"))) return false;
	/* Bank, pin, flags (0: active high), big-endian. */
	ok = fread(b, 1, 12, f) == 12 && !memcmp(b + 4, "\0\0\0\x12\0\0\0\0", 8);
	fclose(f);
	return ok;
}

static void jack_init(void)
{
	pthread_t t;
	int fd = rgds_jack_pin() ? open("/dev/mem", O_RDONLY | O_SYNC | O_CLOEXEC) : -1;

	if (fd >= 0) {
		void *p = mmap(NULL, 4096, PROT_READ, MAP_SHARED, fd, 0xfe770000);   /* gpio4 */

		close(fd);
		if (p != MAP_FAILED) jack_regs = p;
	}
	fd_jack = evdev_open("rk817_ext Headphones");
	fprintf(stderr, "jack: watching the %s%s\n", jack_regs ? "pin" : "", fd_jack >= 0 ? " and the switch" : "");
	jack_in = jack_look();                              /* before the first level is set */
	if (pthread_create(&t, NULL, rgds_jack_worker, NULL) == 0) pthread_detach(t);
}
#endif

/* What PipeWire is at now, in rungs - once, at start, where the one wpctl run
 * is not in a frame. -1 if it cannot say. */
static int wpctl_level(void)
{
	FILE *f = popen("wpctl get-volume @DEFAULT_AUDIO_SINK@ 2>/dev/null", "r");
	float v;
	int lv = -1;

	if (!f) return -1;
	if (fscanf(f, "Volume: %f", &v) == 1)
		lv = clampi((int)(v * VOL_MAX + 0.5f), 0, VOL_MAX);
	pclose(f);
	return lv;
}

int plat_sink_level(void) { return __atomic_load_n(&sink_level, __ATOMIC_ACQUIRE); }

bool sink_new(void)
{
	bool was;

	pthread_mutex_lock(&vol_mu);
	was = out_new;
	out_new = false;
	pthread_mutex_unlock(&vol_mu);
	return was;
}

/* The output's own volume, when something other than a level set here or by
 * Diatom moved it: a headset's buttons, which PipeWire takes as the sink's
 * (bluez5.hw-volume), or a change of output, since each sink keeps its own.
 * Adopted once the sink has disagreed with the level for half a second - a
 * set of ours lands in tens of ms, and a headset's echo of it rounds to the
 * same rung, so only a change from outside lasts. On the shelf it is a nudge
 * (slider, saved; the sink snaps onto the ladder's 5 % rungs); in a game it
 * goes to Diatom, which owns the level while it runs. */
void plat_sink_follow(bool game)
{
	static unsigned since, over_at;
	static int seen = -1, had = -1, over = -1;
	int count, resident = plat_resident_volume(&count);
	int have = game && resident >= 0 ? resident : plat_volume_get();
	int want = __atomic_load_n(&sink_level, __ATOMIC_RELAXED);
	unsigned now = plat_now_ms();

	__atomic_store_n(&out_game, game, __ATOMIC_RELAXED);
	if (want < 0 || have < 0 || want == have) { seen = -1; return; }
	/* From the last key on: while keys go up in a game the output is behind. */
	if (want != seen || have != had) { seen = want; had = have; since = now; return; }
	if (now - since < 500) return;
	seen = -1;
	/* Again what the limit just refused: a headset whose own step lies over it.
	 * Told once more, without the bar (plorpos-lxzb.54). */
	if (!game && want == over && now - over_at < 2000) { over_at = now; apply_volume(have); return; }
	fprintf(stderr, "audio: output is at level %d, was %d\n", want, have);
	if (game) { plat_resident_volume_set(want); return; }
	plat_volume_nudge(want - have);
	over    = plat_volume_get() == have ? want : -1;
	over_at = now;
}

void plat_settings_init(void)
{
	pthread_t t;
	int v, b;

	disp_fd = open(BACKLIGHT, O_RDWR | O_CLOEXEC);
	if (disp_fd < 0) fprintf(stderr, "settings: no %s\n", BACKLIGHT);
#ifdef PLATFORM_RGDS
	disp2_fd = open("/sys/class/backlight/backlight0/brightness", O_RDWR | O_CLOEXEC);
#endif
	if (pthread_create(&t, NULL, vol_worker, NULL) == 0) {
		pthread_detach(t);
		mixer_fd = 0;
	} else
		fprintf(stderr, "settings: no volume worker\n");
	/* Before the watchdog's first look, or it sets the amps for headphones
	 * until main.c's first aout_apply says Speaker. */
	{
		char ao[32];
		db_get_str(db_dev(), "audioout", ao, sizeof ao, "auto");
		plat_audio_speaker_only(!strcmp(ao, "speaker"));
	}
	jack_init();
	if (pthread_create(&t, NULL, route_worker, NULL) == 0) pthread_detach(t);
	else vol_ready = true;
	if (pthread_create(&t, NULL, avrcp_worker, NULL) == 0) pthread_detach(t);

	/* The player's last choice wins; failing that, whatever the device is at
	 * already, so the first OSD tells the truth. */
	v = db_get_int(db_dev(), "volume", -1);
	b = db_get_int(db_dev(), "brightness", -1);
	if (v < 0) v = wpctl_level();
	if (b < 0 && disp_fd >= 0) {
		char s[16] = { 0 };
		int raw, i;
		if (pread(disp_fd, s, sizeof s - 1, 0) > 0 && (raw = atoi(s)) >= 0) {
			b = 0;
			for (i = 1; i <= BRIGHT_MAX; i++)
				if (abs(bright_ladder[i] - raw) < abs(bright_ladder[b] - raw)) b = i;
		}
	}
	cur_vol    = v >= 0 ? clampi(v, 0, VOL_MAX)    : -1;
	cur_bright = b >= 0 ? clampi(b, 0, BRIGHT_MAX) : BRIGHT_MAX / 2;
#ifdef PLATFORM_RGDS
	/* No brightness2 yet: a level saved on the old ladder, which had no off
	 * rung - one up keeps the same light, and the secondary starts at it. */
	cur_bright2 = db_get_int(db_dev(), "brightness2", -1);
	if (cur_bright2 < 0) {
		if (b >= 0) cur_bright = clampi(b + 1, 1, BRIGHT_MAX);
		cur_bright2 = cur_bright;
		levels_save();
	}
	primary_mark();
#endif
	if (cur_vol >= 0) apply_volume(cur_vol);
	apply_brightness(cur_bright);
	plat_mute_switch_lock(db_get_int(db_dev(), "muteswitch", 0) == 1);
}

void plat_audio_jack_poll(void) { }
#ifdef PLATFORM_RGDS
bool plat_headphones_present(void) { return __atomic_load_n(&route_wired, __ATOMIC_ACQUIRE); }
#else
bool plat_headphones_present(void) { return __atomic_load_n(&jack_in, __ATOMIC_RELAXED); }
#endif
bool plat_mute_poll(bool own_volume) { (void)own_volume; return false; }
/* The Rotate's speaker check (plorpos-3yv.63); whether the GKD needs it is
 * plorpos-3yv.67. */
void plat_audio_settle(unsigned ms) { (void)ms; }
bool plat_muted(void) { return false; }
/* No switch: Playback Settings' Sleep Button Lock stands in for the Brick's
 * switch held down in button lock (gkd.34), under the same db key. */
static bool button_lock;
void plat_mute_switch_lock(bool lock) { button_lock = lock; }
bool plat_hold_switch(void) { return button_lock; }

#if defined(PLATFORM_BASEDOS)
/* No systemd on the BasedOS fork and no hook to wait out: basedos-suspend
 * writes "mem" itself and returns once the device is awake, the DAC's volume
 * put back (the stock driver wakes the chip at full volume). The backlight is
 * written again for the reason given below: the panel wakes at full
 * brightness whatever the file says. Sleep and wake verified on the device
 * (pre.8, 2026-11-25). */
bool plat_sleep_supported(void) { return true; }

bool plat_sleep(void)
{
	extern char **environ;
	/* Without our ALSA default (PipeWire): the script stops PipeWire over the
	 * sleep, and its amixer then waited on it for ever (plorpos-b94k). */
	char *argv[] = { "env", "-u", "ALSA_CONFIG_PATH", "/usr/sbin/basedos-suspend", NULL };
	pid_t pid;
	int st = -1;

	/* The kernel can refuse for a moment - the Wi-Fi driver answered EBUSY
	 * mid-transfer (2026-11-25) - and a refusal here means power off
	 * (plat_light_sleep's caller). It refuses at once, so ask again. */
	for (int tries = 0; tries < 3 && st != 0; tries++) {
		if (tries) sleep(2);
		if (posix_spawnp(&pid, argv[0], NULL, NULL, argv, environ) != 0) return false;
		waitpid(pid, &st, 0);
	}
	apply_brightness(cur_bright);
	fprintf(stderr, "sleep: basedos-suspend %s\n", st == 0 ? "woke" : "failed");
	/* The press that woke it, which would otherwise read as a tap. */
	drain(fd_power);
	return st == 0;
}
#else
/* Real suspend through systemd, so ROCKNIX's system-sleep hook runs - it
 * brings Wi-Fi back, among other things. By starting suspend.target, not
 * `systemctl suspend`: that returns before the device has even gone down
 * (28ms, measured 2026-09-29), while starting the target returns only once
 * systemd-suspend.service has finished, resume hook included. Skipped that
 * way: logind's PrepareForSleep, which nothing on the device waits on (no
 * delay inhibitors).
 *
 * Two things about the wake, both measured 2026-09-29. The panel comes back
 * at full brightness whatever the backlight file says, until someone writes
 * it. And the hook's resume half takes 2s, behind its Wi-Fi reconnect, then
 * writes ES's brightness. So this does not wait for the hook: it watches for
 * the wake itself - suspended time counts on CLOCK_BOOTTIME and not on
 * CLOCK_MONOTONIC - writes the player's level at once and returns, as the
 * Brick's does with its radios still coming up behind it. hook_watch sees
 * the hook out and puts the level back over ES's. */
bool plat_sleep_supported(void) { return true; }

/* The hook's brightness is ES's display.brightness, a percent, and it writes
 * it back into system.cfg itself on every wake through set_setting. Handing
 * it the player's level first makes that write land where the screen already
 * is, so hook_watch has at most a unit of rounding to fix instead of a flash.
 * ROCKNIX's own function and lock; the timeout because wait_lock waits
 * forever on a stale lock, and then the flash is all that is lost. */
static void hook_brightness_sync(void)
{
	static int synced = -1;
	extern char **environ;
	int pct = (bright_ladder[cur_bright] * 100 + BL_RAW_MAX / 2) / BL_RAW_MAX;
	char cmd[128];
	char *argv[] = { "timeout", "2", "sh", "-c", cmd, NULL };
	pid_t pid;
	int st = -1;

	if (pct == synced) return;
	snprintf(cmd, sizeof cmd, ". /etc/profile.d/001-functions && "
	         "set_setting display.brightness %d", pct);
	if (posix_spawnp(&pid, argv[0], NULL, NULL, argv, environ) == 0)
		waitpid(pid, &st, 0);
	if (st == 0) synced = pct;
	else fprintf(stderr, "sleep: display.brightness %d not set (%d)\n", pct, st);
}

static long long asleep_ms(void)
{
	struct timespec b, m;

	clock_gettime(CLOCK_BOOTTIME, &b);
	clock_gettime(CLOCK_MONOTONIC, &m);
	return (b.tv_sec - m.tv_sec) * 1000LL + (b.tv_nsec - m.tv_nsec) / 1000000;
}

/* Until systemctl exits: any backlight value that is neither the player's
 * level nor dark is the hook's, so the level goes back. Dark is left alone -
 * that is a tap sleeping again before the hook is done. */
static void *hook_watch(void *arg)
{
	pid_t pid = (pid_t)(intptr_t)arg;
	int st;

	while (waitpid(pid, &st, WNOHANG) == 0) {
		char s[16] = { 0 };
		int raw;

#ifdef PLATFORM_RGDS
		/* Each panel against its own level: the hook restores both to its
		 * one old value (.23, .27). */
		int want[2], fds[2] = { disp_fd, disp2_fd };

		bright_raws(&want[0], &want[1]);
		for (int k = 0; k < 2; k++) {
			memset(s, 0, sizeof s);
			if (fds[k] >= 0 && pread(fds[k], s, sizeof s - 1, 0) > 0 &&
			    (raw = atoi(s)) != 0 && raw != want[k]) {
				fprintf(stderr, "sleep: %s backlight %d after the wake, back to %d\n",
				        k ? "bottom" : "top", raw, want[k]);
				apply_brightness(cur_bright);
			}
		}
#else
		if (disp_fd >= 0 && pread(disp_fd, s, sizeof s - 1, 0) > 0 &&
		    (raw = atoi(s)) != 0 && raw != bright_ladder[cur_bright]) {
			fprintf(stderr, "sleep: backlight %d after the wake, back to %d\n",
			        raw, bright_ladder[cur_bright]);
			apply_brightness(cur_bright);
		}
#endif
		usleep(10 * 1000);
	}
	return NULL;
}

bool plat_sleep(void)
{
	extern char **environ;
	char *argv[] = { "systemctl", "start", "suspend.target", NULL };
	unsigned t0 = plat_now_ms();
	long long went = asleep_ms();
	pthread_t th;
	pid_t pid;
	int st = -1;

	hook_brightness_sync();
	sync();
	if (posix_spawnp(&pid, argv[0], NULL, NULL, argv, environ) != 0) return false;
	while (waitpid(pid, &st, WNOHANG) == 0) {
		if (asleep_ms() - went > 500) {
			apply_brightness(cur_bright);
			fprintf(stderr, "sleep: woke after %us\n",
			        (plat_now_ms() - t0) / 1000);
			if (pthread_create(&th, NULL, hook_watch, (void *)(intptr_t)pid) == 0)
				pthread_detach(th);
			else
				waitpid(pid, &st, 0);   /* no watcher: wait the hook out */
			/* The press that woke it, which would otherwise read as a tap. */
			drain(fd_power);
			return true;
		}
		usleep(10 * 1000);
	}
	/* Out before a wake was seen: a sleep too short to see (the hook done
	 * too), or systemd would not suspend. */
	fprintf(stderr, "sleep: suspend.target %s\n", st == 0 ? "ok" : "failed");
	drain(fd_power);
	return st == 0;
}
#endif /* PLATFORM_BASEDOS */

bool plat_battery(int *pct, bool *charging)
{
	return battery_read("/sys/class/power_supply/battery", pct, charging);
}
