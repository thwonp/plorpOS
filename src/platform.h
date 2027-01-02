/* SPDX-License-Identifier: MIT AND PolyForm-Noncommercial-1.0.0 */
#ifndef TORTOS_PLATFORM_H
#define TORTOS_PLATFORM_H

#include "plat_tmp.h"
#include <SDL.h>
#include <stdbool.h>
#include <time.h>
#include "platproc.h"

/* PipeWire owns the sound (the GKD under ROCKNIX, the Rotate under Armbian):
 * every stream mixes, the default sink is the output and moves the streams
 * with it, and nothing hands the codec over. The audio paths in main.c and
 * platform.c that the GKD wrote for it are the Rotate's too. */
#if defined(PLATFORM_GKD) || defined(PLATFORM_ROTATE) || defined(PLATFORM_ANDROID)   /* Android mixes the same way */
#define PLAT_PIPEWIRE 1
#endif

/* Everything that knows it is running on a TrimUI Brick lives here: the
 * display, the buttons that arrive on three different devices, the panel
 * backlight, the codec, the battery, and the pipe to the resident emulator.
 * The rest of TortOS talks to this file and to SDL, and to nothing else. */

/* Layout is in units of a screen at least 1024 wide and 768 tall on every
 * landscape device, and 768 wide on a portrait one (the Zero 40's 480x800 is
 * 768x1280, plorpos-auv.3); the panel is plat_scale() pixels to the unit. Whichever side the
 * panel's shape leaves longer grows - 768 tall on the Brick, 921 on the GKD's
 * 1600x1440, 1152 wide on the RG SP's 720x480 - so both are variables, set
 * once by plat_video_init, that read like constants. */
#define TORTOS_SCREEN_W plat_screen_w
#define TORTOS_SCREEN_H plat_screen_h
extern int plat_screen_w, plat_screen_h;
/* Taller than wide: the layouts that stack what landscape puts side by side
 * (the shelf's vertical cover flow, art above a list) ask this. */
#define UI_PORTRAIT (plat_screen_h > plat_screen_w)
/* The panel in its own pixels, as Diatom draws on it (plorpos-6ei.17). */
extern int plat_panel_w, plat_panel_h;
float plat_scale(void);
/* For plat_video_init, once the renderer knows its output size: derives the
 * scale and height from it and sets the renderer's scale to match. */
void plat_geometry_init(SDL_Renderer *r);

/* launch.sh polls for this and powers the device down when it appears. */
#define TORTOS_POWEROFF_FLAG PLAT_TMP "/tortos_poweroff"
/* And reboots it: the Rotate's new device tree, an installed update (plorpos-koo). */
#define TORTOS_REBOOT_FLAG PLAT_TMP "/tortos_reboot"

/* Overridable at runtime so the launcher can be pointed at a test tree. */
extern const char *P_ROOT;     /* /mnt/SDCARD/plorpOS      */
extern const char *P_CARD;     /* /mnt/SDCARD             */
extern const char *P_ROMS;     /* /mnt/SDCARD/Roms        */
extern const char *P_CORES;    /* P_ROOT/cores, or TORTOS_CORES */
extern const char *P_STATES;   /* save states and their previews: P_SHARED/.tortos; on Android
                                * the same place on P_CARD, where they outlive the app */
extern const char *P_USERDATA; /* /mnt/SDCARD/.userdata/tg3040 */
extern const char *P_SHARED;   /* /mnt/SDCARD/.userdata/shared */
extern const char *P_WEB;      /* /mnt/SDCARD/plorpOS/res/web - Hare's page */
extern const char *P_FONT;     /* the UI typeface          */
void paths_init(void);

/* TG4040 rather than TG3040: the Brick Pro. Same panel, codec and PMIC; the
 * differences are its sticks, its buttons and one more ring of LEDs. */
bool plat_is_brick_pro(void);

/* The keys that change brightness, as the Controls page names them. */
const char *plat_bright_keys(void);

/* What a game's process is told about the device, which the launcher cannot
 * derive from its own paths: NULL-terminated "KEY=VALUE" pairs, and the
 * library directories searched after $P_ROOT/lib (":dir..." or empty). Both
 * from the device file; main.c's build_child_env() adds the rest. */
extern const char *const plat_child_env[];
extern const char plat_child_libpath[];
/* A library preloaded into native PICO-8 (pico8_64), or NULL. */
extern const char *const plat_pico8_preload;
/* A folder put first on native PICO-8's PATH alone, or NULL: the Brick's
 * holds a wget that can do HTTPS (sd/tortos/pico8/wget). */
extern const char *const plat_pico8_path;

/* Two sticks (the Brick Pro): the first is then labelled "L Stick" (diatom
 * ADR-0044). */
bool plat_two_sticks(void);
#if defined(PLATFORM_ANDROID)
bool plat_has_pad(void);
/* While the on-screen keyboard is up, a real one types: its letters come from
 * plat_typed (0: no more) and are no buttons, and its Enter is START. */
void plat_typing(bool on);
int  plat_typed(void);
#endif

/* The codec's own name, for aout_state.codec. The Bricks' alsa-lib settles
 * what "default" means once per process, and a process that met a USB DAC
 * there goes on meaning the DAC - Diatom asked for default and held the DAC;
 * a Muse started with one plugged in failed every open after (plorpos-8wc.8).
 * So there the codec is always named: the firmware's own shared path,
 * /etc/asound.conf's Playback (softvol over dmix), which is all default is
 * without a DAC - not sysdefault, the bare card, which would not share. Muse
 * gets the same name in MUSE_CODEC for its own fallback. */
#if !defined(PLATFORM_GKD) && !defined(PLATFORM_H700) && !defined(PLATFORM_ANDROID) && defined(__aarch64__)
#define AOUT_CODEC_PCM "Playback"   /* the Bricks; not the desktop build */
#else
#define AOUT_CODEC_PCM ""
#endif

#define SWITCHER_HOLD_MS 700

typedef enum {
	IN_LEFT, IN_RIGHT, IN_UP, IN_DOWN,
	IN_ACCEPT, IN_BACK, IN_X, IN_Y,
	IN_L1, IN_R1, IN_START, IN_SELECT, IN_MENU,
	IN_VOLUP, IN_VOLDN, IN_BRIGHTUP, IN_BRIGHTDN,
	IN_POWER,
	/* For the Hotkeys screen's press-to-bind (plorpos-gkd.43.3) - nothing
	 * else acts on them. The stick still drives IN_LEFT..IN_DOWN as well, so
	 * every menu scrolls with it as before; IN_SLEFT..IN_SDOWN say it was the
	 * stick, set in the same frame. Order: left, right, up, down. */
	IN_L2, IN_R2, IN_L3, IN_HOME,
	IN_SLEFT, IN_SRIGHT, IN_SUP, IN_SDOWN,
	/* The Brick Pro's right stick: its click and its directions, which
	 * drive nothing else (diatom's ADR-0044). Same order. */
	IN_R3, IN_RSLEFT, IN_RSRIGHT, IN_RSUP, IN_RSDOWN,
	/* The Bricks' function keys, Fn1 the left: hotkey triggers since
	 * brightness moved to MENU + Volume (plorpos-reo.22). */
	IN_FN1, IN_FN2,
	/* Not a key: Menu held for SWITCHER_HOLD_MS with nothing else pressed,
	 * or a swipe up from the bottom of a touch panel - the game switcher
	 * (plorpos-gl5). One poll down, the next up, as the touch presses are. */
	IN_SWITCHER,
	/* Not a key either: START pressed and let go with nothing else pressed
	 * (shortcut.h). The press itself is IN_START, as ever. */
	IN_START_TAP,
	IN_COUNT,
	IN_NONE = -1,
} in_button;

typedef struct {
	bool   down[IN_COUNT];
	bool   pressed[IN_COUNT];   /* this frame only */
	Uint32 down_since[IN_COUNT];
	Uint32 last_repeat[IN_COUNT];
	bool   quit_requested;
} in_state;

bool plat_video_init(void);
void plat_video_quit(void);
SDL_Renderer *plat_renderer(void);
/* Video for a menu drawn while a frozen child still holds the display, and
 * the present every frame of it goes through. Only the Brick differs: no
 * compositor, so no window either (plorpos-reo.8). */
bool plat_video_init_over_child(void);
#if defined(PLATFORM_ROTATE) || defined(PLATFORM_GKD)
/* The launcher's window kept across a child's run, hidden and shown again:
 * under sway nothing needs it gone (plorpos-3yv.20). */
void plat_window_show(bool on);
#endif
void plat_present(SDL_Renderer *r);
#if defined(PLATFORM_ANDROID)
/* Called when the app leaves the screen (entering) and then ten times a second
 * until it is back; the launcher's thread waits in plat_input_poll meanwhile. */
void plat_on_background(void (*fn)(bool entering));
/* Counts the screen's changes of size: a turned or folded phone. */
unsigned plat_size_generation(void);
/* The resident ends (saving first) and the app starts it again: it keeps every
 * core it has loaded, so one that was updated is the old one until then. */
void plat_resident_restart(void);
/* SDL's events while a game runs, from diatom_wait. True: the app is in the
 * background, where nothing may be drawn. */
bool plat_android_pump(void);
extern bool app_left;   /* the app has been in the background; cleared when a game plays on */
/* The video player's surface up, with the pad, or down again with our next
 * frame. dim: it is up, and the screen may go dark by itself. */
void plat_video_yield(bool to_video);
void plat_video_dim(bool dim);
/* A game still not RUNNING SLOW_START_MS after its RUN: a big one, or a core
 * that hangs. fn is called from plat_resident_wait ten times a second from then
 * on, `first` on its first call, with the input and the screen its own; true
 * ends the emulator (RES_DEAD). Nothing is ended by the clock. So too from
 * plat_resident_ready_wait, after 1.5 s without an answer. */
void plat_resident_on_slow(bool (*fn)(bool first));
/* fn the same way while a game does not answer the Menu button; true tells it
 * to STOP, and it is ended only if it does not answer that either. */
void plat_resident_on_hung(bool (*fn)(bool first));
/* fn the same way while a save holds up a start or the emulator's end; true
 * goes back to the shelf, and the save goes on. */
void plat_resident_on_saving(bool (*fn)(bool first));
/* PICO-8's core, which is in the app and not among the downloaded ones. */
void plat_pico8_core(char *out, size_t n);
/* The player's PICO-8 made ready to start: NULL, or what is wrong with it. */
const char *plat_pico8_stage(void);
/* After a start that failed: which of the player's two files to replace. */
const char *plat_pico8_blame(void);
#endif
#if !defined(PLATFORM_ROTATE) && !defined(PLATFORM_GKD) && !defined(PLATFORM_MIYOO) && !defined(PLATFORM_ANDROID)
/* Where the launcher's window goes for a child and is made again after it,
 * a third of a second on the Brick (plorpos-b94k.13): the frame just drawn, not
 * presented, is kept over the run, and put on the panel by the CPU as soon as
 * the child is gone - no GPU, so no second EGL client. False when it is not
 * on the glass. It stays kept until it is dropped. */
#define PLAT_STILL 1
void plat_still_keep(SDL_Renderer *r);
bool plat_still_show(void);
void plat_still_drop(void);
#endif
#if defined(PLATFORM_MIYOO)
/* Draw the next frame at half size and let the present upscale it: a quarter
 * of the pixels while a shelf moves (plorpos-f1p.14.3). Lasts for one present;
 * ask again before every frame that wants it. */
void plat_lowres(bool on);
#endif

bool plat_input_init(void);
void plat_input_quit(void);
void plat_input_poll(in_state *st);
/* The START now down has done its work, or is half of a chord: letting go of
 * it is no IN_START_TAP. */
void plat_start_spent(void);
void plat_input_flush(void);
/* The buttons alone, for a program that plat_run runs (the video player,
 * plorpos-b94k.2): the same nodes and the same Menu rules, but no SDL events,
 * touch, power, lid or sound, which are the launcher's while it runs.
 * plat_input_flush goes with either. */
bool plat_pad_init(void);
void plat_pad_poll(in_state *st);
bool in_repeat(in_state *st, in_button b);

/* Tell the input layer the process is going away. The next plat_input_poll
 * raises quit_requested, which every loop already checks. */
void plat_terminate(void);

/* What the menu over a frozen child chose. */
typedef enum { RUN_CONTINUE, RUN_RESET, RUN_QUIT } run_choice;
/* Called with the child frozen and off the screen. The display is the
 * callee's while it runs: it brings its own video up and takes it down again
 * before returning. */
typedef run_choice (*run_menu_fn)(void *ctx);
/* Called about ten times a second while the child runs, for the launcher's
 * own work during the run (Muse's queue). Says what else is heard, for which
 * plat_run silences the child: RUN_QUIET for no more than that, RUN_MUSIC while
 * it is Muse, which plays on with the screen dark and has the volume keys' holds.
 * Must not block: the same loop watches the power button. */
typedef enum { RUN_HEARD, RUN_QUIET, RUN_MUSIC } run_sound;
typedef run_sound (*run_tick_fn)(void *ctx);

/* Run a child to completion, watching the power button while it runs - and
 * Menu too when on_menu is given, for a child with no menu a pad can reach
 * (native PICO-8). Menu freezes it and hands the screen to on_menu where the
 * device can take a frozen window off the screen (the GKD, under sway);
 * elsewhere Menu ends it, as a power hold does. Reset starts the same argv
 * again. on_tick, when given, runs throughout. envkv is a NULL-terminated
 * array of "KEY=value" strings. */
int  plat_run(char *const argv[], const char *const envkv[], const char *workdir,
              run_menu_fn on_menu, run_tick_fn on_tick, void *ctx);
#if defined(PLATFORM_ANDROID)
/* plat_run for the video player, a process of the app's: `session` is its
 * argument, and there is no Reset. Its last picture stays until our next frame.
 * -2: it never started. */
int  plat_run_video(const char *session, run_menu_fn on_menu, run_tick_fn on_tick, void *ctx);
#endif
/* The next plat_run's child has a menu of its own on Menu (the video player,
 * plorpos-b94k.2): a tap is the child's, and only a hold or an edge swipe
 * freezes it under on_menu. Levels and power stay plat_run's. */
void plat_run_own_menu(void);
bool plat_run_power_pressed(void);
/* An analogue trigger's evdev event (ABS_Z, ABS_RZ) as a button: past the
 * middle of the range fd's node reports (plorpos-wjw.6). */
struct input_event;
bool plat_abs_pressed(int fd, const struct input_event *ev);
/* How long the last plat_run spent asleep (a power tap), to keep out of
 * Play Time. */
unsigned plat_run_asleep_ms(void);
/* How long ago the Menu press that opened plat_run's menu was made. */
unsigned plat_run_menu_age_ms(void);
/* Say that something equivalent to a power press has happened, for the paths
 * the evdev watchdog cannot see: a screen the launcher is drawing over a
 * paused game, where plat_resident_wait is not running and so nothing is
 * reading the power key. Auto Off expiring in the in-game menu is exactly
 * that. Cleared with the flag, at the start of the next game. */
void plat_note_power_pressed(void);

/* The resident emulator. plat_resident_send() hands over a game and returns
 * at once - the launcher draws nothing over the load, because it and the
 * emulator presenting together wedges the display (see launch() in main.c),
 * and a warm launch leaves nothing to cover anyway; plat_resident_wait()
 * blocks until the game is over - or, on the Diatom transport, until the
 * player opens the in-game menu, which the launcher draws (the emulator hands
 * the display over rather than drawing its own).
 *
 * One transport: Diatom's socket protocol, where peer death is EOF, the stop
 * signal is a message, and the reply is a line saying what actually happened.
 * TORTOS_DIATOM_SOCKET overrides the path for tests. */
#define RES_DEAD   0   /* emulator missing, dead, or the game never started */
#define RES_EXIT   1   /* the game ran and is over */
#define RES_PAUSED 2   /* Diatom only: menu open, the launcher owns the display */
const char *plat_resident_socket(void);
bool plat_resident_ready(void);
/* The same, for a launch: a Diatom that is up but still starting gets up to
 * 8 s to say READY rather than 400 ms (plorpos-7ny.34). */
bool plat_resident_ready_wait(void);
/* The last game's state is still on its way to the card: no start, no power off
 * before it is there (plorpos-0spp.60). */
bool plat_resident_saving(void);
/* STOP was sent, or Diatom ends the game itself: it draws nothing over it from then on. */
bool plat_resident_leaving(void);
/* A child's sound device, followed by native PICO-8's pico8sdl.so and by the
 * video player: NULL nothing, "" the default, else a PCM name with the
 * headset's link id (plorpos-7ny.35, the Brick's plorpos-cdd). */
void plat_child_audio(const char *dev, const char *link);
void plat_child_audio_reset(void);
#if defined(PLATFORM_H700)
/* An SDL game-controller mapping for the pad, as SDL_GAMECONTROLLERCONFIG
 * wants it, for native PICO-8 (plorpos-7ny.41). */
extern const char plat_pico8_pad[];
#endif
/* One game for the resident. `console` is a RetroAchievements console id and
 * `cheevos` a set file for Diatom to watch; 0 and NULL mean the game has no
 * achievements, which is the ordinary case (Diatom ADR-0026). `save` is the
 * game's save dir; NULL leaves it at Diatom's --save (plorpos-aev). `opts`
 * are this game's own core options, "key=value" or NULL, sent after the
 * system's so they win - a Game Boy game's palette (plorpos-gkd.76). */
typedef struct {
	const char *tag, *core, *rom;
	const char *resume, *exit_state, *preview;
	const char *older;          /* a free slot: `resume` goes there when the game's save is newer (plorpos-lxzb.17) */
	const char *exit_preview;   /* exit_state's card picture: a save hotkey writes it (plorpos-rgds.43) */
	const char *save;
	int         console;
	const char *cheevos;
	const char *cheats; /* a file of the codes that are on (plorpos-4a6l); NULL: none */
	const char *opts[6];
	int         disc;   /* an .m3u's disc to start on, 1-based; 0 = the core's choice (plorpos-gkd.47) */
	const char *bezel;  /* the folder of this system's bezels; NULL: none */
	const char *shader; /* SETDISPLAY fields for the chain, "" for None, NULL with no shader list */
	const char *mode;   /* Diatom display mode for the first frame, e.g. "aspect"; NULL = its own */
	const char *fill;   /* the DS's "aspect"|"stretch" for the first frame (plorpos-6ei.13); NULL: not sent */
	bool        dualshock; /* a DualShock in port 1, not the plain pad (plorpos-gkd.48) */
	bool        analog;    /* the game reads the left stick: it is not the D-pad too (plorpos-6m3j) */
} plat_game;
bool plat_resident_send(const plat_game *g);
int  plat_resident_wait(void);
/* After a RES_DEAD: true once the old emulator is really gone, so a one-shot
 * may run; poll it (it re-sends SIGKILL) and give up on a clock
 * (plorpos-0spp.29). */
bool plat_resident_cleared(void);
/* The game last sent was told to end, so a resident that died after that is no
 * reason to start it again (plorpos-d4g6). */
bool plat_resident_told_stop(void);
/* The game last sent hung and the player held Menu to end it (plorpos-0spp.58).
 * On Android: it did not answer STOP, and was ended. */
bool plat_resident_gave_up(void);
bool plat_resident_running(void);
#if defined(PLATFORM_ANDROID)
/* The game last sent has lost its process, and nobody has read that yet. */
bool plat_resident_lost(void);
/* After a RES_DEAD: it did so after the app was left, not while it was played. */
bool plat_resident_gone_away(void);
void plat_resident_end(void);
#endif
/* Diatom has said EXIT or PAUSED, unread (or is gone): see platform.c. */
bool plat_resident_ending(void);
/* Diatom's LEVEL lines that have arrived, applied; the rest left unread. */
void plat_resident_levels(void);
/* Diatom's last DISC answer, read by whichever loop saw it; returns how many
 * have come (0 none), so a caller can tell a new one. */
unsigned plat_resident_disc_seen(int *index, int *count);
void plat_resident_flush(unsigned timeout_ms);
void plat_screen_off(void);

/* Called from inside plat_resident_wait when Diatom reports an achievement
 * unlocked. A callback rather than a queue because the wait blocks: anything
 * buffered would have to be sized against a play session, and this has nothing
 * to size. NULL to stop. */
void plat_resident_on_unlock(void (*fn)(int id));

/* The same, when the Screenshot hotkey's file is on the card or failed
 * (Diatom's SHOT, plorpos-gkd.86.2): whether it worked, and the file. */
void plat_resident_on_shot(void (*fn)(bool ok, const char *path));

/* The same, when a hotkey flips a mode in the game (Diatom's TOGGLE,
 * plorpos-0spp.21): its name ("dpadstick", "stylusmode") and the new state. */
void plat_resident_on_toggle(void (*fn)(const char *name, bool on));

/* The same, for Diatom's NOTICE (state-compat): its code ("state_compat_failed", "state_kept"). Unknown codes are the callback's to ignore. */
void plat_resident_on_notice(void (*fn)(const char *code));
/* The core works before its first picture: how far it is, up to 100. */
void plat_resident_on_progress(void (*fn)(int percent));

/* Called from inside plat_resident_wait roughly ten times a second, which is
 * the rate its socket poll already runs at. For work the launcher wants to do
 * WHILE a game is running and cannot do anywhere else, because this process is
 * blocked here for the whole session.
 *
 * Must not block. This loop is also the power button's watchdog, and the one
 * control that always has to work stops working for as long as anything here
 * takes. NULL to stop. */
void plat_resident_on_tick(void (*fn)(void));
/* Diatom only: one protocol line (RESUME, STOP, SAVE\tpath=...), newline added. */
bool plat_resident_line(const char *fmt, ...);
/* Diatom's volume, `index` of PLAT_VOL_MAX + 1, with the Volume Limiter's
 * ceiling as max= (plorpos-bn9.20): every volume SETLEVEL goes through here,
 * since one without max= clears Diatom's ceiling. */
bool plat_resident_volume_set(int index);
/* Whether the game should be heard - Diatom's QUIET, its ADR-0032. Sent when it
 * changes, and before every RUN whether it changed or not, so it is safe to
 * call as often as the answer might have moved. */
void plat_resident_quiet(bool on);
/* Where Diatom says its sound actually is (its ADR-0029), which may not be
 * where it was asked to put it - a sink that will not open, or one that died,
 * makes the port fall back and report the fallback. False until it has said. */
bool plat_resident_audio(char *out, size_t cap);
/* Forget that report: a SETAUDIO has just gone, and until Diatom answers it -
 * its audio_set always does - what it said last describes the moment before. */
void plat_resident_audio_asked(void);
/* The volume Diatom last reported while a game runs - an index on its own
 * ladder, with the ladder's length in *count - or -1 when it has said nothing
 * since the game started. It is applied to this side only when the game ends
 * (see d_apply_levels), so a headset that has to follow the keys DURING a game
 * reads it here. */
int  plat_resident_volume(int *count);
/* What the volume keys asked of Muse during a game (Diatom's SKIP line, or
 * plat_run's own key reads): a hold while Muse plays is next/previous track,
 * both keys together are pause/play. Taken once by the launcher's game tick. */
enum { MUSICKEY_NONE = 0, MUSICKEY_NEXT, MUSICKEY_PREV, MUSICKEY_TOGGLE };
/* Which volume keys' holds are Muse's while a game runs: bit 0 Vol+, bit 1
 * Vol-. A key whose Hotkeys row is None keeps its volume repeat instead
 * (plorpos-5eq.14). Told to Diatom (SETSKIP) and to plat_run's own reads. */
void plat_skip_keys(int mask);

/* Whether the device has a vibration motor a game can shake (plorpos-5tm.4).
 * Game Settings > Rumble Enabled is greyed where it has none. */
bool plat_has_rumble(void);
/* Whether a shelf never rewinds, whatever Rewind Speed says: the DS everywhere
 * but the GKD and Rotate (plorpos-reo.21). Its Hotkeys row is hidden there
 * (plorpos-5tm.8). */
bool plat_rewind_never(const char *tag);
int  plat_musickey_take(void);
/* Increments each time the launcher connects to a resident emulator. Anything
 * the launcher pushed into the last one has to be pushed into a new one. */
unsigned plat_resident_generation(void);
/* Path from the most recent PREVIEW message, or "" - the menu's backdrop. */
const char *plat_resident_last_preview(void);
/* What Diatom said right before the last PAUSED or EXIT (STATES on=0): the core has no save states, or wrote none. */
bool plat_resident_no_states(void);
/* The last PAUSED: the game's text box opened (for=text), and whether the core cannot tell of one (TEXTBOX on=0). */
bool plat_resident_text(void);
bool plat_resident_no_textbox(void);
/* Core options the launcher wants applied to every game, read once from
 * the coreopt. namespace. Diatom keeps no per-core knowledge (its ADR-0019
 * and register section 12), so the per-core opinions live here. Each entry is
 * a whole "key=value" string; a core that does not declare the key ignores it.
 * Applied BEFORE the game loads, because options marked (Restart) are read at
 * retro_load_game and setting one afterwards does nothing until next launch. */
/* How many coreopt.* rows the launcher keeps, all tags together (plorpos-0spp.19), and the size of the argv a
 * launch builds from them. Rows past it are logged and dropped; tools/coreopt-count.c checks every port's
 * seeded rows plus the Game Menu's core settings fit. */
#define PLAT_COREOPT_MAX 48
void        plat_coreopts_reload(void);
int         plat_coreopt_count(const char *tag);
const char *plat_coreopt(const char *tag, int i);

/* The hotkey submenu's binding for this system - "l2:ff,r2:rewind,..." - or
 * "" for none set. Never NULL: an empty spec is itself a valid SETHOTKEYS
 * value (diatom's ADR-0035). plat_hotkey_set persists it and updates the
 * cache in the same call, for the settings screen that edits it live. */
const char *plat_hotkey_map(const char *tag);
/* The same list without the actions Diatom does not have (see platform.c). */
void plat_hotkeys_for_diatom(const char *spec, char *out, size_t cap);
void        plat_hotkey_set(const char *tag, const char *spec);

/* Button Mapping (plorpos-c4l): the system's spec (btnmap.h), "" for its
 * defaults. Setting it persists it; the shelf's default since plorpos-bn9.4,
 * so it no longer reaches a running game (plat_live_keys_set does). */
const char *plat_btnmap(const char *tag);
void        plat_btnmap_set(const char *tag, const char *spec);

/* Save Per-Game Overrides (plorpos-bn9.4), Game Settings: on, a change made
 * in a game is kept as that game's own; off, it lasts the session. A saved
 * one applies either way. db_dev "saveoverrides", default on. */
bool        plat_save_overrides(void);

/* One game's own hotkeys and Button Mapping (plorpos-bn9.4), keyed on the
 * rom's file name: the game's when it has them (returns true), else the
 * shelf's. Set writes both, a full copy; clear goes back to the shelf's. */
bool        plat_game_keys(const char *tag, const char *file, char *hk, size_t hkn,
                           char *bm, size_t bmn);
void        plat_game_keys_set(const char *tag, const char *file, const char *hk, const char *bm);
void        plat_game_keys_clear(const char *tag, const char *file);
/* The running game's, as resolved at RUN; set sends both to it at once and,
 * with `save`, keeps them as its own. */
void        plat_live_keys(const char **hk, const char **bm);
void        plat_live_keys_set(const char *hk, const char *bm, bool save);
/* The running game's turbo, BM_SRC_N entries (plorpos-5tm.26): the in-game
 * Turbo Assignments screen reads it, and its changes go to Diatom at once and
 * are kept as this game's own when Save Per-Game Overrides is on. */
void        plat_live_turbo(int *t);
void        plat_live_turbo_set(const int *t);

/* The hotkey modifier (diatom's ADR-0038): the choices this device offers as
 * parallel wire-name/label arrays (count returned, first = default), the
 * stored choice (validated, never NULL) - what a binding that names no
 * modifier holds (plorpos-6ei.6). Global, db_dev. */
int         plat_hotkey_modifiers(const char *const **wire, const char *const **label);
const char *plat_hotkey_modifier(void);

/* Where Diatom is actually drawing the game, from its DISPLAY message. False
 * until it has said, which is the standalone path and the first moments of a
 * launch. Cached rather than asked for: Diatom reports it from the one place
 * its mode or rect can change, settling included (its ADR-0022), so the last
 * one heard is current. */
bool plat_resident_rect(SDL_Rect *out);
/* The mode Diatom said it is drawing in, the same way: a DS's Display Mode
 * hotkey changes it under the launcher (plorpos-3yv.62). NULL until said. */
const char *plat_resident_mode(void);
/* Draw the paused game's preview where Diatom is drawing the game, or over the
 * whole screen until it has said. Diatom's rect is in the panel's own
 * pixels, which are layout units only where plat_scale() is 1. */
void plat_draw_paused(SDL_Renderer *r, SDL_Texture *bg);
/* Read replies for up to timeout_ms, stopping as soon as a DISPLAY arrives.
 * For changing the mode from the in-game menu: Diatom answers a SETDISPLAY with
 * the new rect, and the menu wants it now so its backdrop can redraw where the
 * game is about to be, rather than on the next wait after resuming. A missed
 * reply costs a stale backdrop, never a hang. */
bool plat_resident_sync_rect(int timeout_ms);
/* Wait up to timeout_ms for Diatom to say it is on `want`, "" the default
 * (Brick, plorpos-cdd). */
bool plat_resident_audio_wait(const char *want, int timeout_ms);
void plat_resident_audio_drain(void);   /* before that SETAUDIO: old answers out */   /* false: timed out, or ERROR */
/* Read replies for up to timeout_ms until Diatom confirms the SAVE to path
 * (its SAVED line). False on an ERROR: nothing was written, so the state's
 * picture stays too. A timeout says nothing of the save, and is true. */
bool plat_resident_saved(const char *path, int timeout_ms);
/* Read replies for up to timeout_ms until Diatom's DISC line, the answer to a
 * DISC or a SETDISC (plorpos-gkd.47). index is 0-based; count 0 means the core
 * has no disc to swap. False on a timeout or no Diatom at all. */
bool plat_resident_disc(int *index, int *count, int timeout_ms);
/* The same for its CHEATS line, the answer to a CHEATS or a SETCHEATS: which
 * of the codes that are on the core turned off over an error, "0,2", or "", and
 * which of those for running too long. */
bool plat_resident_cheats(char *failed, char *stopped, size_t n, int timeout_ms);
/* The same line as Diatom sent it unasked in the game that has ended. */
bool plat_resident_cheats_end(char *failed, char *stopped, size_t n);

void plat_request_poweroff(void);
void plat_leds_off(void);

/* BEGIN PolyForm-Noncommercial-1.0.0 - NextUI-derived: the sleep interface, NextUI's PWR_sleep and PWR_deepSleep. See NOTICE. */
/* Real suspend-to-RAM - NextUI's PWR_deepSleep and its suspend script,
 * reached only from plat_light_sleep's escalation. See platform.c for what
 * "supported" actually probes. plat_sleep() blocks for the whole suspend and
 * returns once the device wakes: true if it suspended, or if POWER was
 * pressed before it managed to (a wake, not a failure); false if it could not
 * (unsupported, or every attempt failed - the script's nonzero exit). Never
 * a crash, never a wrong write, when this kernel does not offer it. */
bool plat_sleep_supported(void);
bool plat_sleep(void);

/* NextUI's PWR_sleep: screen off, sound muted, CPU awake, until the power
 * button is released - or, left for PLAT_SUSPEND_AFTER_S, real suspend via
 * plat_sleep(). The one way into sleep, whatever asked for it. Blocks for the
 * whole of it. Returns false only when escalation found no suspend to go to,
 * which NextUI answers by powering off; the caller does that. waited_ms is
 * time the screen has already been dark (main.c's music_dark, after the
 * music stopped), counted toward PLAT_SUSPEND_AFTER_S; 0 otherwise. */
bool plat_light_sleep(unsigned waited_ms);
unsigned plat_wakes(void);   /* how many of them have ended */
#if defined(PLATFORM_RGDS) || defined(PLATFORM_OAKMOSS)
/* adb over USB (USB Debugging, plorpos-rgds.11): whether it is turned on, and
 * turning it on or off - now, and from every boot (sd/rgds/adb/adb.sh). On
 * the Zero 40 (plorpos-auv.12) off waits for the next boot: plat_adb_restart. */
bool plat_adb_on(void);
void plat_adb_set(bool on);
#endif
#if defined(PLATFORM_OAKMOSS)
bool plat_adb_restart(void);
#endif
#if (defined(PLATFORM_H700) && !defined(PLATFORM_ROTATE) && !defined(PLATFORM_MIYOO)) \
    || defined(PLATFORM_BRICK) || defined(PLATFORM_OAKMOSS)
/* The Bluetooth stack started or stopped now, from the menu's toggle (radio.sh
 * bt_on in the background, bt_off waited for), so turning it on never waits
 * for a reboot (plorpos-7ny.46.7, plorpos-399o) - and on an H700 with no
 * built-in chip, a dongle plugged in later comes up on its own.
 * PLAT_BT_LIVE_START is about how long "Turning on..." may honestly show: the
 * Brick's and Zero 40's bt_on cycle the chip's rail before the attach. */
#if defined(PLATFORM_H700)
#define PLAT_BT_LIVE_START 10000
#else
#define PLAT_BT_LIVE_START 20000
#endif
void plat_bt_start(void);
void plat_bt_stop(void);
#endif
/* Muse's Bluetooth Quality row (plorpos-g50z): the devices whose Bluetooth
 * audio is bluealsa, whose SBC quality radio.sh sets from boot.env.
 * plat_bt_quality_apply restarts it with the saved one, in the background;
 * the headset reconnects at it. */
#if (defined(PLATFORM_H700) && !defined(PLATFORM_ROTATE) && !defined(PLATFORM_MIYOO)) \
    || defined(PLATFORM_BRICK) || defined(PLATFORM_OAKMOSS)
#define PLAT_BT_QUALITY 1
void plat_bt_quality_apply(void);
#endif
#if defined(PLATFORM_RGDS)
/* The bottom panel (DSI-1, plorpos-rgds.18), a second window of the launcher's
 * own. plat_bottom_begin: its renderer to draw a frame into, the panel on and
 * the window made on first use; NULL while the launcher is off the screen (a
 * game has both panels) or the window could not be made. plat_bottom_end
 * presents it. plat_bottom_off: the window hidden and the panel dark.
 * plat_bottom_epoch counts the launcher's returns to the screen, so a caller
 * knows to draw again. plat_bottom_swipe: +1 (finger moved left: next), -1,
 * or 0, since the last call. */
SDL_Renderer *plat_bottom_begin(int *w, int *h);
void plat_bottom_end(void);
/* The secondary's renderer, NULL until its window exists; nothing shown. */
SDL_Renderer *plat_bottom_renderer(void);
/* Muse running on the secondary (plorpos-rgds.18.3.2): while on, its fingers
 * are the touch engine's - every gesture, at its own size - and a finger on
 * the primary is SELECT, which closes Muse from any of its screens. */
void plat_bottom_session(bool on, bool game);   /* game: beside a running one */
/* A finger has landed on the secondary while Muse rests there: open it. */
bool plat_bottom_want(void);
/* What plat_input_poll calls for it, from whatever screen is polling. */
void plat_bottom_on_want(void (*fn)(void));
/* The secondary shows a list of its own (the queue while Muse is on the
 * primary): its fingers are taps (plat_bottom_tap) and a vertical drag,
 * read as pixels moved since the last call (down the panel is +). */
void plat_bottom_queue(bool on);
int  plat_bottom_drag(void);
/* The running port's quiet (Muse playing), set from outside plat_run. */
void plat_child_quiet(bool quiet);
void plat_bottom_off(void);
unsigned plat_bottom_epoch(void);
int  plat_bottom_swipe(void);
/* An edge swipe on the secondary since the last call (plorpos-rgds.33.4): +1 down
 * from its top edge (Muse+), -1 up from its bottom edge (recent games), +2 in
 * from its right edge (Videos, plorpos-b94k.40), 0 none (edge.h). */
int  plat_bottom_edge(void);
/* `fn` draws a word over what the secondary shows, in panel pixels, for `ms`. */
void plat_bottom_note(void (*fn)(SDL_Renderer *r), unsigned ms);
/* Whether the right edge is one: off, a finger there is the page's. */
void plat_bottom_right(bool on);
/* In this session a tap in the edges' bands is the screen's: Video's and Muse's tabs. */
void plat_bottom_band_taps(bool on);
/* The video's window there reports one of its own. Dropped, as any from the
 * right, when nobody asks for it at once. */
void plat_bottom_edge_give(int e);
/* The press that ends a session on the secondary: IN_SELECT (Muse) unless set. */
void plat_bottom_close_key(in_button b);
/* Run at the top of every input poll while set: the game's tick, while a session
 * on the secondary beside it is up. */
void plat_bottom_poll_hook(void (*fn)(void));
/* Ends the session on the secondary at this poll, as a press on the primary would. */
void plat_bottom_end_session(void);
/* The press at this session's end was the end, not the user's own MENU. */
bool plat_bottom_ended(void);
/* Our window over the video's there, which plays on under it, and the video's
 * back. Whether or not one is on: one that starts meanwhile stays under. */
void plat_bottom_over(bool on);
/* A tap on the bottom panel since the last call, in its pixels (plorpos-rgds.18.1.2). */
bool plat_bottom_tap(int *x, int *y);
/* Primary Screen = Bottom: the launcher and single-screen games on the bottom
 * panel, the secondary on the top (plorpos-rgds.18.1.3). */
void plat_set_primary_bottom(bool on);
/* Anbernic + Home swaps the panels' roles (plorpos-rgds.33.2); fn is told the
 * new Primary Screen, to keep it. */
void plat_on_swap(void (*fn)(bool bottom));
bool rgds_home_held(void);
bool rgds_swap_take(void);     /* plat_run: the tick swapped the screens just now */
void rgds_bright_top(void);    /* plat_run: the next brightness step is the top panel's */
/* The lid shut for LID_DWELL_MS (plorpos-rgds.35): true once per close. */
bool rgds_lid_take(void);
/* The crash fallback's Diatom, run alone: its window onto the primary
 * (plorpos-rgds.34). From that run's tick. */
void plat_rgds_alone_tick(void);
/* The child plat_run started last (its pid; -1 before any). */
pid_t plat_run_child(void);
/* That child has ended, and plat_run has yet to see it: it waits in its tick. */
bool plat_run_gone(void);
/* During a game, from its tick: the game's window onto the primary once mapped. */
void plat_rgds_game_tick(void);
void plat_rgds_child_tick(void);   /* a port's window onto the primary */
/* The secondary kept up beside a one-screen game (Muse), and its touches read
 * during one. */
void plat_bottom_keep(bool on);
void plat_bottom_pump(void);
/* Muse's last frame on the secondary, kept when a press on the primary ends
 * it, to rest there until it is opened again at that place (plorpos-rgds.37).
 * snap_want: the session's frame is one to keep; snapped: it was read at the
 * session's end; snap_draw: it, into the secondary's renderer (false: none). */
void plat_bottom_snap_want(bool on);
bool plat_bottom_snapped(void);
bool plat_bottom_snap_draw(SDL_Renderer *r);
void plat_bottom_snap_drop(void);
#endif
/* A video on the RG DS's secondary beside the shelf or a one-screen game
 * (plorpos-b94k.47): the player started and not waited for. Everywhere else
 * nothing starts and nothing is on. All of it from the main thread: the player
 * goes when the thread that forked it does (PR_SET_PDEATHSIG).
 *
 * start:   as plat_run's first three. The session needs second=1 (vidrun.h).
 *          False when it did not start, or a player is there already - this
 *          kind or plat_run's. An end not polled yet is forgotten.
 * poll:    call it about ten times a second for as long as one is on, in a
 *          game's tick too: it puts the window in its place and reaps the
 *          player. BESIDE_OVER once, whatever ended it; `rc` (may be NULL) is
 *          then its exit status, -1 killed. The status file is whole by then.
 * stop:    ends it, frozen or not. It is KILLed when that takes 2.5 s. `wait`:
 *          back only when it is gone, 0.15 s as a rule. The next poll says
 *          BESIDE_OVER either way.
 * freeze:  for a sleep or Muse's dark, whether or not one is on: stopped, sound
 *          and all; its window stays. Thawed it is paused. Saying the same twice
 *          is harmless. plat_run does it for its own.
 * slept:   it is frozen, or has been since this was last asked.
 * refocus: for each touch the player tells of (vr_status.touches): sway has
 *          given its window the focus, and the next game would open there. Not
 *          needed at the end. */
typedef enum { BESIDE_NONE, BESIDE_ON, BESIDE_OVER } plat_beside;
#if defined(PLATFORM_RGDS)
bool plat_beside_start(char *const argv[], const char *const envkv[], const char *workdir);
plat_beside plat_beside_poll(int *rc);
void plat_beside_stop(bool wait);
void plat_beside_freeze(bool on);
bool plat_beside_slept(void);
void plat_beside_refocus(void);
pid_t plat_beside_pid(void);           /* -1 none */
#else
static inline bool plat_beside_start(char *const argv[], const char *const envkv[], const char *workdir)
{
	(void)argv; (void)envkv; (void)workdir;
	return false;
}
static inline plat_beside plat_beside_poll(int *rc) { (void)rc; return BESIDE_NONE; }
static inline void plat_beside_stop(bool wait) { (void)wait; }
static inline void plat_beside_freeze(bool on) { (void)on; }
static inline bool plat_beside_slept(void) { return false; }
static inline void plat_beside_refocus(void) { }
static inline pid_t plat_beside_pid(void) { return -1; }
#endif
/* Paused Sleep Delay for a run's music dark, in ms; 0 never (plorpos-5tm.22). */
void plat_set_music_grace(unsigned ms);
#if defined(PLATFORM_H700) && !defined(PLATFORM_ROTATE) && !defined(PLATFORM_MIYOO)
/* The lid opened since the last call. Light sleep wakes on it by itself
 * (power_key_within); Muse's dark screen asks here (plorpos-ps8.3). */
bool plat_lid_opened(void);
bool plat_lid_closing(void);
bool plat_lid_shut(void);
#endif
#if defined(PLATFORM_ROTATE)
/* The swivel (plorpos-5eq.1). System Settings' "Rotate (Closed)" and
 * "Rotate (Open)" say what a turn does; opening always wakes a sleeping unit
 * (the hall switch is a kernel wake source, and nothing at runtime turns
 * that off). The level is read, not the events: every reader of the system
 * node drains it, and a sleep ends with the turn already made. */
typedef enum { SWIVEL_NONE, SWIVEL_CLOSED, SWIVEL_OPENED } swivel_edge;
enum { SWC_NOTHING, SWC_SLEEP, SWC_MUSE, SWC_COUNT };
enum { SWO_WAKE, SWO_SHELF, SWO_RECENTS, SWO_RESUME, SWO_COUNT };
/* The turn made since the last call, once. */
swivel_edge plat_swivel_take(void);
/* For a dark screen or a sleep: true once the unit is open after having been
 * closed, and that opening is left for plat_swivel_take. A closing in the
 * dark is swallowed: nothing closes a sleeping unit further. */
bool plat_swivel_dark(void);
/* The Y just pressed came from a long press on the panel, not the Y button
 * (plorpos-5eq.19). Asked once per Y. */
bool plat_touch_long(void);
/* The rows, for the loops that run a game (platform.c). keep_game: opening
 * never leaves a running game ("Rotate Open Always Resumes Game"). */
void plat_set_swivel(int closed, int open, bool keep_game);
#endif
#if defined(PLATFORM_MIYOO)
/* The Flip's sleep-to-power-off wait, seconds (Sleep Poweroff, f1p.56). */
void plat_set_sleep_timeout(int seconds);
/* Whether closing the lid sleeps the unit (Lid Close, f1p.61); waking on open stays. */
void plat_set_lid_sleep(bool on);
/* Every key event a reader of the pad's node sees, so a press of a face button
 * or the D-pad (not a shoulder button) is known to the lid code (f1p.61). */
void plat_note_key(int code, int value);
#endif

/* END PolyForm-Noncommercial-1.0.0 */
/* The backlight alone, off or back at the player's level - no mute, no input
 * flush, no escalation. For main.c's music_dark, the screen-off that lets an
 * album play on where light sleep would pause it (TortOS-a5k). */
void plat_screen(bool on);

/* Date & Time (src/clock.h). Set the clock to `t`, and the hardware clock with
 * it, which keeps the time while the device is off. False if the system clock
 * would not take it. */
bool plat_clock_set(time_t t);

/* Times read as local time in zone `id` from now on, in this process: a zone
 * database name such as "America/New_York". The setting itself is the
 * library database's "timezone". */
void plat_clock_zone(const char *id);
/* BEGIN PolyForm-Noncommercial-1.0.0 - NextUI-derived: the sleep interface, NextUI's PWR_sleep (plat_screen above is this project's own). See NOTICE. */

/* A computer has enumerated the device - not merely a charger, which never
 * does. With charging, what keeps TortOS awake: it holds the idle clock and
 * postpones light sleep's escalation. NextUI's is_usb_connected, minus the
 * Keep Awake Over USB setting it is gated on there - a computer always counts
 * (TortOS-2pv). Logs each change. Reads sysfs; callers throttle. */
bool plat_usb_host(void);
/* END PolyForm-Noncommercial-1.0.0 */

/* How long light sleep waits unwoken before real suspend, in seconds - fixed,
 * no setting since plorpos-3yv.95 (it was NextUI's Suspend timeout, 30 s by
 * default). On battery only: plat_light_sleep puts it off on a charger. */
#define PLAT_SUSPEND_AFTER_S 10

/* A tap sleeps (or powers off, when "power.tap" says to); a hold still powers off immediately, same as it always has - see
 * platform.c for the 400ms line between the two. Fed the button's current
 * level every time a caller already polls it: once a frame from the
 * shelf/menu path (a->in.down[IN_POWER]), once a tick from diatom_wait()'s
 * raw evdev watchdog during a game. One call handles both grains, because
 * only one of those two ever runs at a time - the same assumption fd_power
 * itself already makes. */
typedef enum { PWR_NONE, PWR_SLEEP, PWR_POWEROFF } pwr_action;
pwr_action plat_power_tap_or_hold(bool down);
/* From plat_run's on_tick: the child sleeps, or ends and powers off, as at a POWER tap or
 * hold. For an idle clock of the caller's. */
void plat_run_idle(pwr_action what);

/* True once, when the RES_PAUSED plat_resident_wait just returned answers a
 * mid-game tap's PAUSE: launch() sleeps and RESUMEs rather than opening the
 * menu. */
bool plat_resident_sleep_asked(void);

/* Edge swipes over a running game (plorpos-3yv.45): the touch panel read
 * straight from evdev, since the game's window has the focus and with it
 * every touch SDL would deliver. A swipe in from the top is Muse, from the
 * bottom the game switcher. Only the Rotate has a panel; elsewhere the fd is
 * -1 and nothing is ever seen.
 *
 * Tight is a Nintendo DS game, whose bottom screen takes touches: the band
 * narrows to GESTURE_TIGHT_PX and a swipe must be GESTURE_IN_PX in within
 * GESTURE_TIGHT_MS, the window Diatom holds such a touch back from the core
 * for - the two sides decide the same way from the same numbers. */
/* GESTURE_MENU: the in-game menu - a three-finger tap over the game (the
 * touch ports, plorpos-vnkw.2), or a finger held still (RG DS,
 * plorpos-rgds.24.4; the Rotate's diatom does its own). */
/* GESTURE_SHELF: the Rotate's swivel opened with "main shelf" and the game
 * not kept (plorpos-5eq.23): the game ends and the shelf is next. */
/* GESTURE_RECENTS: the swivel opened with "recents" - the switcher whatever
 * Shortcuts says, which GESTURE_SWITCHER (a Menu hold, a swipe up) follows
 * (plorpos-bn9.13). */
/* GESTURE_TOP: a swipe down from the top edge over a game - what Shortcuts
 * says of Select, as SELECT on the shelf (plorpos-d98.21); GESTURE_MUSE is
 * Muse+ whatever it says (the Rotate's swivel). */
typedef enum { GESTURE_NONE, GESTURE_MUSE, GESTURE_SWITCHER, GESTURE_MENU,
               GESTURE_SHELF, GESTURE_RECENTS, GESTURE_TOP } gesture;
#define GESTURE_BAND_PX  32
#define GESTURE_TIGHT_PX 12
#define GESTURE_IN_PX    30
#define GESTURE_TIGHT_MS 100
int     gesture_fd(void);
void    gesture_tight(bool on);
/* Drains the panel's queue; the swipe that completed in it, if any. */
gesture gesture_read(void);
/* Like plat_resident_sleep_asked, once: the gesture whose PAUSE the
 * RES_PAUSED plat_resident_wait just returned answers. */
gesture plat_resident_gesture_asked(void);
/* Free drag (plorpos-gl5.5): a screen that moves things under the finger -
 * the switcher's cards - asks the touch layer to stop turning drags into
 * d-pad steps, and reads the drag itself, in panel pixels: where the finger
 * is against where it went down while it is down, and once, on lifting, the
 * same with its speed (px/ms). Taps, the long press and the edge swipes are
 * unchanged. No panel: never active. */
typedef struct {
	bool  active;          /* a one-finger drag is under way */
	bool  released;        /* it just ended (once) */
	float dx, dy;          /* from where it went down */
	float vx, vy;          /* at the release */
	bool  down;            /* a finger is on the glass, moved or not */
} touch_drag_state;
void plat_touch_free(bool on);
bool plat_touch_drag_get(touch_drag_state *d);
/* The touch now down stopped the screen's own coast: it is not a tap
 * (plorpos-3yv.110, a list's fling). */
void plat_touch_catch(void);
#if defined(PLATFORM_ROTATE) || defined(PLATFORM_RGDS) || defined(PLATFORM_ZERO40) || defined(PLATFORM_ANDROID)
float plat_density(void);   /* 1 is 160 dpi, as Android counts */
#endif
#if defined(PLATFORM_ZERO40)
void plat_touch_wait(int ms);   /* until the panel says something, at most ms */
#endif

/* Why plat_run's on_menu was called: Menu (GESTURE_NONE) or a swipe. */
gesture plat_run_menu_why(void);

/* The two level scales, stated once. TortOS shares them verbatim with
 * launch.sh and with Diatom, so a level crossing the socket needs no
 * conversion - which only holds while every place that rescales a level agrees
 * on the top of the range, so they live here rather than beside the ladder
 * table that only the settings code can see. */
#define PLAT_VOL_MAX     20   /* 21 positions, 0..20 */
/* The highest level a headset or DAC arrives at, on every port: a new one
 * wakes at its own stored or full level, and IEMs on a DAC at 100% is hearing
 * damage (plorpos-3yv.68, plorpos-7wu.1). The user raises it from there. */
#define PLAT_OUT_CAP 6
#if defined(PLATFORM_RGDS)
#define PLAT_BRIGHT_MAX  12   /* the twelve rungs over an off rung 0 (plorpos-rgds.27) */
#else
#define PLAT_BRIGHT_MAX  11   /* a 12-rung geometric ladder, 0..11 */
#endif

/* Levels come from the settings database: seeded from the shipped defaults on
 * first run, then overwritten by every nudge of the rocker. There is no longer
 * a saved value and a fallback to reconcile, which is why this takes nothing -
 * it used to be handed the config defaults so the precedence rule lived in one
 * place, and now the precedence has nowhere to disagree with itself.
 *
 * launch.sh applies the same level to the boot animation before this process
 * exists, from the boot.env the launcher exports. See src/db.h. */
void plat_settings_init(void);
int  plat_volume_get(void);
int  plat_brightness_get(void);
void plat_volume_nudge(int delta);
/* Volume Limiter (plorpos-bn9.9): no nudge up takes the level past `top`. */
void plat_volume_ceiling(int top);
/* Menu Hold off (plorpos-bn9.21): a Menu hold in a game is nothing - Diatom
 * told so with SETHOTKEYS hold=off, and a native port's run loop and the
 * Rotate's swipe up do not pause the game for it. */
void plat_menu_hold(bool on);
void plat_brightness_nudge(int delta);
void plat_volume_set_pct(int pct);
void plat_brightness_set(int level);
/* Headphones and the speaker want different volume ladders - the jack covers
 * 61 dB where the speaker covers 45 - so the level has to be re-applied when a
 * plug goes in or comes out, not merely at the next volume press. Call from a
 * periodic path; it is one ioctl and writes nothing unless the state changed.
 * A no-op on the host. */
void plat_audio_jack_poll(void);

/* The hardware mute switch. plat_mute_poll reads it and returns true on the
 * frame it CHANGED, so a caller can tell a running game; plat_muted answers
 * the current position. Muting the launcher's own audio is handled inside. */
/* `own_volume` is false while a game is running: Diatom owns the level then,
 * so only the speaker switch may be touched and never the gain. */
bool plat_mute_poll(bool own_volume);
bool plat_muted(void);
/* Main settings' Mute Switch row (TortOS-ib9). With lock on, the switch never
 * mutes, and plat_hold_switch answers whether it is down - read live, it is a
 * real switch - so music_dark can ignore buttons in a pocket. Loaded from db
 * "muteswitch" at plat_settings_init; the setter is for the menu. */
void plat_mute_switch_lock(bool lock);
bool plat_hold_switch(void);

/* Is a cable in the headphone jack? SW_HEADPHONE_INSERT on the codec's input
 * node, the same switch the volume ladder above already follows.
 *
 * Exposed because ADR-0029 puts the choice of OUTPUT in the launcher, and a
 * cable outranks everything else (src/audioout.c). The port keeps reading the
 * switch for its own reason - which volume window to use - so both halves ask
 * the hardware rather than one telling the other something it could get wrong. */
bool plat_headphones_present(void);
#if defined(PLAT_PIPEWIRE)
/* PipeWire's default sink is the output, chosen in platform_gkd.c (gkd.9.3):
 * the Audio Output setting goes in, whether a Bluetooth sink exists comes
 * out. Nothing is sent to Diatom or Muse; both stay on "default". */
void plat_audio_speaker_only(bool on);
bool plat_bt_audio(void);
bool plat_usb_audio(void);          /* a USB DAC's sink exists */
void plat_sink_follow(bool game);   /* a headset's own volume -> the level */
int  plat_sink_level(void);         /* what the output is at, -1 unknown */
#ifdef PLATFORM_RGDS
bool rgds_on_wired(void);           /* the sound is on the 3.5mm headphones */
#endif
void plat_audio_settle(unsigned ms); /* before a game: the speaker at the level */
#endif
/* kind: 1 = brightness, 2 = volume */
void plat_osd_show(int kind, int val, int max);
void plat_draw_osd(SDL_Renderer *r);
/* When the volume or brightness line will next change on its own - the moment
 * it is due to disappear - or UINT32_MAX while none is showing.
 *
 * It does not fade: it is drawn solid until OSD_WINDOW_MS after the last press
 * and then simply not drawn. So a launcher that only redraws when something
 * changes needs exactly one more frame, at that moment, or the line would
 * stay on screen until the next unrelated redraw. */
Uint32 plat_osd_until(void);

bool plat_battery(int *pct, bool *charging);
/* The cell in millivolts, 0 when unknown; and whether plat_battery's answer is
 * at or under max_pct, not charging, with the voltage under max_mv or unknown
 * (src/battery.c). */
int  plat_battery_mv(void);
bool plat_battery_low(int pct, bool charging, int max_pct, int max_mv);

#endif
