/* SPDX-License-Identifier: MIT */
/* An Android app (github.com/thwonp/plorp-android): the launcher is libmain.so
 * inside an SDLActivity, and this file is its device. What the other device
 * files read from the kernel comes from SDL (video, pads, fingers) and from
 * the app through pd_bridge.h (battery, the game's surface, the screen).
 *
 * Android owns the volume keys, the brightness, sleep and the power button, so
 * none of them reaches the launcher: mixer_fd and disp_fd stay -1, the levels
 * unknown, and nothing is ever sent to diatom about them. The resident diatom
 * is a service of the app in a process of its own; its picture is a second
 * surface over ours, raised and lowered by screen_yield and plat_present. */
#include "platform.h"
#include "platform_dev.h"
#include "p8stage.h"
#include "touch.h"
#include "ui.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pd_bridge.h"

#define PD_FILES "/data/data/com.plorp.android/files"
#define PD_CARD  "/storage/emulated/0/plorp"

/* The app sets the TORTOS_ variables; these are the same places. */
const char *P_ROOT     = PD_FILES "/res";
const char *P_CARD     = PD_CARD;
const char *P_ROMS     = PD_CARD "/Roms";
const char *P_USERDATA = PD_FILES "/userdata/android";
const char *P_SHARED   = PD_FILES "/userdata/shared";
const char *P_WEB      = PD_FILES "/res/res/web";
const char *P_FONT     = PD_FILES "/res/menu.ttf";

/* No game runs as a child here. */
const char *const plat_child_env[] = { "PLATFORM=android", "DEVICE=android", NULL };
const char plat_child_libpath[] = "";
const char *const plat_pico8_preload = NULL;
const char *const plat_pico8_path = NULL;

/* Both places are Pico8.java's too, which tells the core about them. */
void plat_pico8_core(char *out, size_t n)
{
	const char *curl = getenv("PD_CURL"), *end = curl ? strrchr(curl, '/') : NULL;

	snprintf(out, n, "%.*s/libpico8_native_libretro.so", end ? (int)(end - curl) : 0, curl ? curl : "");
}

/* PICO-8 says "no permanent storage" when it sees no folder in its carts folder.
 * Elsewhere "." is one, but Android's shared storage does not list that. Splore and
 * file managers hide this one (pdroid-0v3.12). */
static void p8_carts(void)
{
	static const char *const sub[] = { "Saves", "Pico-8", "carts", ".keep-this-folder" };
	char dir[512];
	int n = snprintf(dir, sizeof dir, "%s", P_CARD);

	for (int i = 0; i < 4 && n < (int)sizeof dir; i++) {
		n += snprintf(dir + n, sizeof dir - (size_t)n, "/%s", sub[i]);
		if (mkdir(dir, 0755) != 0 && errno != EEXIST) fprintf(stderr, "pico8: %s: %s\n", dir, strerror(errno));
	}
}

const char *plat_pico8_stage(void)
{
	const char *files = getenv("PD_FILES"), *why;
	char bios[512], dir[512];

	snprintf(bios, sizeof bios, "%s/Bios", P_CARD);
	snprintf(dir, sizeof dir, "%s/pico8", files ? files : PD_FILES);
	why = p8_stage(bios, dir);
	if (why) fprintf(stderr, "pico8: %s\n", why);
	else p8_carts();
	return why;
}

const char *plat_pico8_blame(void)
{
	char bios[512];

	snprintf(bios, sizeof bios, "%s/Bios", P_CARD);
	return p8_blame(bios);
}

bool plat_is_brick_pro(void) { return false; }
const char *plat_bright_keys(void) { return "Android"; }

static SDL_Window *win;
static SDL_Renderer *ren;
SDL_Renderer *plat_renderer(void) { return ren; }

/* ---- video ----------------------------------------------------------- */

static unsigned size_gen;
unsigned plat_size_generation(void) { return size_gen; }

/* Where a finger is, kept in dx and dy, which nothing here reads. SDL's renderer
 * maps every finger event by the viewport of that moment, on Android's thread,
 * while a list sets one per row on ours: some said the screen's very edge, and
 * the list jumped there for a frame. This watch runs before it. The time is
 * the touch's own too: a fling's speed by when events were delivered, two of
 * them now and then a millisecond apart, was anybody's guess. */
static int SDLCALL finger_raw(void *unused, SDL_Event *e)
{
	(void)unused;
	if (e->type == SDL_FINGERDOWN || e->type == SDL_FINGERUP || e->type == SDL_FINGERMOTION) {
		e->tfinger.dx = e->tfinger.x;
		e->tfinger.dy = e->tfinger.y;
		if (pd_touch_time()) e->tfinger.timestamp = pd_touch_time();
	}
	return 0;
}

bool plat_video_init(void)
{
	SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "1");
	SDL_SetHint(SDL_HINT_RENDER_DRIVER, "opengles2");
	/* Else SDL holds this thread in the next poll until the app is back, and
	 * bg_wait's hook with it. Read when the video starts. */
	SDL_SetHint(SDL_HINT_ANDROID_BLOCK_ON_PAUSE, "0");
	SDL_SetHint(SDL_HINT_ANDROID_TRAP_BACK_BUTTON, "1");
	/* The shelf follows Android's screen timeout; what must not be cut off
	 * asks with pd_keep_screen_on. */
	SDL_SetHint(SDL_HINT_VIDEO_ALLOW_SCREENSAVER, "1");
	if (SDL_InitSubSystem(SDL_INIT_VIDEO) != 0) {
		fprintf(stderr, "video init: %s\n", SDL_GetError());
		return false;
	}
	/* SDL makes every window the activity's size; RESIZABLE lets it follow a
	 * turned or folded screen. */
	{
		int w = 1280, h = 720;
		Uint32 flags = SDL_WINDOW_OPENGL | SDL_WINDOW_SHOWN | SDL_WINDOW_FULLSCREEN | SDL_WINDOW_RESIZABLE;
#if !defined(__ANDROID__)
		/* A host build of this port, to look at any phone's shape without
		 * the phone: PD_SIZE=1080x2400 with --shot. */
		if (getenv("PD_SIZE") && sscanf(getenv("PD_SIZE"), "%dx%d", &w, &h) == 2) flags = SDL_WINDOW_HIDDEN;
#endif
		win = SDL_CreateWindow("plorp", 0, 0, w, h, flags);
	}
	if (!win) {
		fprintf(stderr, "window: %s\n", SDL_GetError());
		return false;
	}
	SDL_AddEventWatch(finger_raw, NULL);   /* before the renderer, which adds its own */
	ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
	if (!ren) {
		fprintf(stderr, "renderer: %s\n", SDL_GetError());
		return false;
	}
	SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
	plat_geometry_init(ren);
	fprintf(stderr, "renderer: %dx%d, %dx%d units, %.0f Hz\n", plat_panel_w, plat_panel_h,
	        plat_screen_w, plat_screen_h, (double)pd_refresh_hz());
	return true;
}

/* Nothing here freezes a child and draws over it. */
bool plat_video_init_over_child(void) { return false; }

void plat_video_quit(void)
{
	if (ren) { SDL_DestroyRenderer(ren); ren = NULL; }
	if (win) { SDL_DestroyWindow(win); win = NULL; }
	SDL_QuitSubSystem(SDL_INIT_VIDEO);
}

/* The game's surface is lowered only after a frame of ours is under it: until
 * the first one after a game or a pause, the game's last frame stays up. */
static bool lower_game, lower_video;

void plat_present(SDL_Renderer *r)
{
	SDL_RenderPresent(r);
	ui_hit_frame();   /* a tap now means what this frame shows */
	if (lower_game) {
		lower_game = false;
		pd_game_show(false);
	}
	if (lower_video) {
		lower_video = false;
		pd_video_show(false);
	}
}

float plat_density(void)
{
	static float d;

	if (d <= 0 && (SDL_GetDisplayDPI(0, &d, NULL, NULL) != 0 || d <= 0)) d = 240;
	return d >= 40 ? d / 160 : 1.5f;
}

/* ---- the app in the background ---------------------------------------- */

static bool in_bg;
bool app_left;
static void (*bg_fn)(bool entering);
void plat_on_background(void (*fn)(bool entering)) { bg_fn = fn; }

static void event(const SDL_Event *e, in_state *st);

/* With no window there is no GL context, and a texture made now would be lost,
 * so the launcher's thread waits here until the app is back. The hook runs ten
 * times a second meanwhile: Muse plays on. */
static void bg_wait(in_state *st)
{
	SDL_Event e;
	bool entering = true;

	if (!in_bg) return;
	while (in_bg && !g_terminating) {
		if (bg_fn) bg_fn(entering);
		entering = false;
		SDL_Delay(100);
		while (SDL_PollEvent(&e)) event(&e, st);
	}
	ui_redraw_now();
}

/* diatom_wait's: nothing else reads SDL's queue while a game runs, and SDL
 * gives up its surface on Android's word only when it is read. */
bool plat_android_pump(void)
{
	SDL_Event e;

	while (SDL_PollEvent(&e)) event(&e, NULL);
	if (in_bg && bg_fn) bg_fn(false);
	return in_bg;
}

void screen_yield(bool to_game)
{
	if (to_game) {
		/* Not before the game's first frame (diatom_wait asks again at
		 * RUNNING), and not for one that is ending. */
		if (!plat_resident_running() || plat_resident_stopping()) return;
		lower_game = false;
		pd_game_show(true);
		pd_keep_screen_on(true);
		return;
	}
	pd_keep_screen_on(false);
	lower_game = true;
	plat_android_pump();
	bg_wait(NULL);
}

static bool video_dim;
void plat_video_dim(bool dim)
{
	if (dim == video_dim) return;
	video_dim = dim;
	pd_keep_screen_on(!dim);
}

void plat_video_yield(bool to_video)
{
	lower_video = !to_video;
	video_dim = !to_video;
	pd_keep_screen_on(to_video);
	if (!to_video) return;
	pd_video_show(true);
	/* Black under it: ours shows for a moment between two plays, as when a
	 * converted video comes again with another track. */
	SDL_SetRenderTarget(plat_renderer(), NULL);
	SDL_SetRenderDrawColor(plat_renderer(), 0, 0, 0, 255);
	SDL_RenderClear(plat_renderer());
	SDL_RenderPresent(plat_renderer());
}

/* ---- input ------------------------------------------------------------ */

/* By the letters on the buttons, as every other port. */
static const struct { SDL_GameControllerButton c; in_button b; } padmap[] = {
	{ SDL_CONTROLLER_BUTTON_A, IN_ACCEPT },       { SDL_CONTROLLER_BUTTON_B, IN_BACK },
	{ SDL_CONTROLLER_BUTTON_X, IN_X },            { SDL_CONTROLLER_BUTTON_Y, IN_Y },
	{ SDL_CONTROLLER_BUTTON_LEFTSHOULDER, IN_L1 },{ SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, IN_R1 },
	{ SDL_CONTROLLER_BUTTON_LEFTSTICK, IN_L3 },   { SDL_CONTROLLER_BUTTON_RIGHTSTICK, IN_R3 },
	{ SDL_CONTROLLER_BUTTON_START, IN_START },    { SDL_CONTROLLER_BUTTON_BACK, IN_SELECT },
	{ SDL_CONTROLLER_BUTTON_GUIDE, IN_MENU },
};
/* A keyboard, and Android's Back, which is Menu here as it is in a game. */
static const struct { SDL_Keycode k; in_button b; } keymap[] = {
	{ SDLK_AC_BACK, IN_MENU }, { SDLK_ESCAPE, IN_MENU }, { SDLK_MENU, IN_MENU },
	{ SDLK_RETURN, IN_ACCEPT }, { SDLK_KP_ENTER, IN_ACCEPT }, { SDLK_SELECT, IN_ACCEPT },
	{ SDLK_BACKSPACE, IN_BACK }, { SDLK_x, IN_X }, { SDLK_y, IN_Y },
	{ SDLK_q, IN_L1 }, { SDLK_w, IN_R1 }, { SDLK_TAB, IN_SELECT }, { SDLK_SPACE, IN_START },
};

static bool typing;
void plat_typing(bool on) { while (pd_text_take()) ; typing = on; }
int  plat_typed(void)     { return pd_text_take(); }

/* Order: left, right, up, down. */
static bool hat_dir[4], key_dir[4], stick_dir[4], rstick_dir[4];
/* Start is held and Select came with it: the pair is Menu, for a pad with
 * neither a Guide nor a Back button. */
static bool chord;
/* A pad there has a stick (pd_has_sticks). */
static bool sticks;
/* L2 and R2: an axis past half way, a button, or both at once on pads that
 * send both; pressed while either is. */
static bool trig_axis[2], trig_key[2];
/* The pad that sends each as a key: its axis is left alone from then on. SDL
 * holds a new pad's first pull back and sends it as the trigger lets go, a
 * second press after the key's. */
static SDL_JoystickID trig_pad[2] = { -1, -1 };

#define STICK_PRESS   16384   /* half travel presses, a third lets go */
#define STICK_RELEASE 10923

bool plat_two_sticks(void) { return sticks; }

bool plat_has_pad(void)
{
	for (int i = 0; i < SDL_NumJoysticks(); i++) if (SDL_IsGameController(i)) return true;
	return false;
}

static void trig(in_state *st, int i)
{
	set_btn(st, i ? IN_R2 : IN_L2, trig_axis[i] || trig_key[i]);
}

static void pad_open(int index)
{
	SDL_GameController *c = SDL_IsGameController(index) ? SDL_GameControllerOpen(index) : NULL;

	if (!c) return;
	sticks = pd_has_sticks();
	fprintf(stderr, "input: pad %s, sticks %s\n", SDL_GameControllerName(c), sticks ? "yes" : "no");
}

bool plat_input_init(void)
{
	static bool up;

	if (up) return true;
	SDL_SetHint(SDL_HINT_ACCELEROMETER_AS_JOYSTICK, "0");
	if (SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER) != 0)
		fprintf(stderr, "input: %s\n", SDL_GetError());
	up = true;    /* each pad there now arrives as SDL_CONTROLLERDEVICEADDED */
	return true;
}

void plat_input_quit(void) { }

static void axis(bool *neg_pos, int v)
{
	neg_pos[0] = v < -(neg_pos[0] ? STICK_RELEASE : STICK_PRESS);
	neg_pos[1] = v >  (neg_pos[1] ? STICK_RELEASE : STICK_PRESS);
}

/* st NULL: a game has the input, only the app's own events count. */
static void event(const SDL_Event *e, in_state *st)
{
	switch (e->type) {
	case SDL_QUIT:
	case SDL_APP_TERMINATING:
		plat_terminate();
		return;
	case SDL_APP_WILLENTERBACKGROUND:
	case SDL_APP_DIDENTERBACKGROUND:
		in_bg = app_left = true;
		return;
	case SDL_APP_DIDENTERFOREGROUND:
		in_bg = false;
		ui_redraw_now();
		return;
	case SDL_WINDOWEVENT:
		if (e->window.event == SDL_WINDOWEVENT_SIZE_CHANGED && ren) {
			int w = 0, h = 0;

			SDL_GetRendererOutputSize(ren, &w, &h);
			if (w == plat_panel_w && h == plat_panel_h) return;
			plat_geometry_init(ren);
			size_gen++;
			fprintf(stderr, "video: now %dx%d, %dx%d units\n", w, h, plat_screen_w, plat_screen_h);
		}
		ui_redraw_now();
		return;
	case SDL_RENDER_DEVICE_RESET:
		/* The GL context was lost while we were away, every texture with it:
		 * made again as after a change of size. */
		size_gen++;
		fprintf(stderr, "video: GL context lost\n");
		ui_redraw_now();
		return;
	case SDL_CONTROLLERDEVICEADDED:
		pad_open(e->cdevice.which);
		return;
	case SDL_CONTROLLERDEVICEREMOVED: {
		SDL_GameController *c = SDL_GameControllerFromInstanceID(e->cdevice.which);

		if (c) { SDL_GameControllerClose(c); sticks = pd_has_sticks(); }
		return;
	}
	default:
		break;
	}
	if (!st) return;
	switch (e->type) {
	case SDL_FINGERDOWN: case SDL_FINGERUP: case SDL_FINGERMOTION:
	{
		SDL_Event f = *e;

		f.tfinger.x = e->tfinger.dx;           /* finger_raw */
		f.tfinger.y = e->tfinger.dy;
		touch_event(&f, (float)plat_panel_w, (float)plat_panel_h);
	}
		break;
	case SDL_CONTROLLERBUTTONDOWN: case SDL_CONTROLLERBUTTONUP: {
		bool down = e->type == SDL_CONTROLLERBUTTONDOWN;
		int  c = e->cbutton.button;

		/* MENU, as the pair or the button, is seen on its release. */
		if (down && c != SDL_CONTROLLER_BUTTON_START) plat_start_spent();
		if (c >= SDL_CONTROLLER_BUTTON_DPAD_UP && c <= SDL_CONTROLLER_BUTTON_DPAD_RIGHT) {
			static const int dir[4] = { 2, 3, 0, 1 };   /* up, down, left, right */
			int d = dir[c - SDL_CONTROLLER_BUTTON_DPAD_UP];

			hat_dir[d] = down;
			/* A tap whose release comes in the same poll still counts. */
			if (down) set_btn(st, (in_button)(IN_LEFT + d), true);
			break;
		}
		if (c == SDL_CONTROLLER_BUTTON_BACK && (down ? st->down[IN_START] : chord)) {
			chord = down;
			set_btn(st, IN_MENU, down);
			break;
		}
		for (size_t k = 0; k < sizeof padmap / sizeof padmap[0]; k++)
			if ((int)padmap[k].c == c) set_btn(st, padmap[k].b, down);
		break;
	}
	/* SDL's Android numbers for L2 and R2 as keys: it maps the triggers to the
	 * axes alone, which a pad may declare and never move. */
	case SDL_JOYBUTTONDOWN: case SDL_JOYBUTTONUP:
		if (e->jbutton.button == 15 || e->jbutton.button == 16) {
			int i = e->jbutton.button - 15;

			trig_pad[i] = e->jbutton.which;
			trig_axis[i] = false;
			trig_key[i] = e->type == SDL_JOYBUTTONDOWN;
			trig(st, i);
		}
		break;
	case SDL_CONTROLLERAXISMOTION: {
		int v = e->caxis.value;

		switch (e->caxis.axis) {
		case SDL_CONTROLLER_AXIS_LEFTX:  axis(&stick_dir[0], v);  break;
		case SDL_CONTROLLER_AXIS_LEFTY:  axis(&stick_dir[2], v);  break;
		case SDL_CONTROLLER_AXIS_RIGHTX: axis(&rstick_dir[0], v); break;
		case SDL_CONTROLLER_AXIS_RIGHTY: axis(&rstick_dir[2], v); break;
		case SDL_CONTROLLER_AXIS_TRIGGERLEFT: case SDL_CONTROLLER_AXIS_TRIGGERRIGHT: {
			int i = e->caxis.axis == SDL_CONTROLLER_AXIS_TRIGGERRIGHT;

			if (e->caxis.which == trig_pad[i]) break;
			trig_axis[i] = v > STICK_PRESS;
			trig(st, i);
			break;
		}
		}
		break;
	}
	case SDL_KEYDOWN: case SDL_KEYUP: {
		bool down = e->type == SDL_KEYDOWN;
		SDL_Keycode k = e->key.keysym.sym;
		int d = k == SDLK_LEFT ? 0 : k == SDLK_RIGHT ? 1 : k == SDLK_UP ? 2 : k == SDLK_DOWN ? 3 : -1;

		if (e->key.repeat) break;
		if (d >= 0) {
			key_dir[d] = down;
			if (down) set_btn(st, (in_button)(IN_LEFT + d), true);
			break;
		}
		if (typing && down) {
			if (k == SDLK_RETURN || k == SDLK_KP_ENTER) { st->pressed[IN_START] = true; break; }
			if (k >= SDLK_SPACE && k < SDLK_DELETE) break;
		}
		for (size_t i = 0; i < sizeof keymap / sizeof keymap[0]; i++)
			if (keymap[i].k == k) set_btn_as(st, keymap[i].b, down);   /* a keyboard's, and Android's Back: no printed A or B */
		break;
	}
	default:
		break;
	}
}

static bool menu_held(void)
{
	const Uint8 *ks = SDL_GetKeyboardState(NULL);

	for (int i = 0; i < SDL_NumJoysticks(); i++) {
		SDL_GameController *c = SDL_GameControllerFromInstanceID(SDL_JoystickGetDeviceInstanceID(i));

		if (c && SDL_GameControllerGetButton(c, SDL_CONTROLLER_BUTTON_GUIDE)) return true;
	}
	return ks && (ks[SDL_SCANCODE_AC_BACK] || ks[SDL_SCANCODE_ESCAPE]);
}

void plat_input_flush(void)
{
	SDL_Event e;

	while (SDL_PollEvent(&e)) event(&e, NULL);
	memset(hat_dir, 0, sizeof hat_dir);
	memset(key_dir, 0, sizeof key_dir);
	memset(stick_dir, 0, sizeof stick_dir);
	memset(rstick_dir, 0, sizeof rstick_dir);
	memset(trig_axis, 0, sizeof trig_axis);
	memset(trig_key, 0, sizeof trig_key);
	chord = false;
	start_flushed();
	touch_reset();
	menu_filter_reset(menu_held());
}

void plat_input_poll(in_state *st)
{
	SDL_Event e;
	bool tapped[4] = { false };

	memset(st->pressed, 0, sizeof st->pressed);
	while (SDL_PollEvent(&e)) event(&e, st);
	bg_wait(st);
	if (g_terminating) st->quit_requested = true;
	touch_poll(st);
	/* touch_poll presses and releases the directions itself: only a direction
	 * a pad or key had a part in is ours to let go. */
	{
		static bool ours[4];

		for (int i = 0; i < 4; i++) {
			bool on = hat_dir[i] || key_dir[i] || stick_dir[i];

			tapped[i] = st->pressed[IN_LEFT + i];
			if (on || (ours[i] && !tapped[i])) set_btn(st, (in_button)(IN_LEFT + i), on);
			else if (tapped[i]) { ours[i] = true; continue; }   /* up on the next poll */
			ours[i] = on;
			set_btn(st, (in_button)(IN_SLEFT + i), stick_dir[i]);
			set_btn(st, (in_button)(IN_RSLEFT + i), rstick_dir[i]);
		}
	}
	{
		/* Android's back gesture is a press and a release at once, both in
		 * this poll: a tap the filter, which goes by the level, cannot see. */
		bool tap = st->pressed[IN_MENU] && !st->down[IN_MENU];

		menu_filter(st);
		if (tap) st->pressed[IN_MENU] = true;
	}
}

/* Over a game, whose fingers the activity reads: a three-finger tap is what
 * Select Shortcut says, a pinch what Menu Hold does, as on the shelf. */
int     gesture_fd(void) { return pd_touch_fd(); }
void    gesture_tight(bool on) { (void)on; }
gesture gesture_read(void)
{
	switch (pd_touch_take()) {
	case 1:  return GESTURE_TOP;
	case 2:  return GESTURE_SWITCHER;
	default: return GESTURE_NONE;
	}
}

void plat_leds_off(void) { }

/* ---- levels: Android's ------------------------------------------------- */

int mixer_fd = -1, disp_fd = -1;
int cur_vol = -1, cur_bright = -1;

int  clampi(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }
void levels_save(void) { }
void apply_volume(int v) { (void)v; }
void apply_brightness(int b) { (void)b; }
void backlight_off(void) { }
void jack_forget(void) { }
void mute_forget(void) { }
void plat_settings_init(void) { }
void plat_audio_jack_poll(void) { }
bool plat_headphones_present(void) { return false; }
bool plat_mute_poll(bool own_volume) { (void)own_volume; return false; }
bool plat_muted(void) { return false; }
void plat_mute_switch_lock(bool lock) { (void)lock; }
bool plat_hold_switch(void) { return false; }

/* Android mixes and routes (PLAT_PIPEWIRE in platform.h). */
void plat_audio_speaker_only(bool on) { (void)on; }
bool plat_bt_audio(void) { return false; }
bool plat_usb_audio(void) { return false; }
void plat_sink_follow(bool game) { (void)game; }
int  plat_sink_level(void) { return -1; }
bool sink_new(void) { return false; }
void plat_audio_settle(unsigned ms) { (void)ms; }

/* ---- sleep and power: Android's ---------------------------------------- */

bool plat_sleep_supported(void) { return false; }
bool plat_sleep(void) { return false; }

bool plat_battery(int *pct, bool *charging)
{
	int p = pd_battery_percent();

	if (p < 0) return false;
	if (pct) *pct = p;
	if (charging) *charging = pd_battery_charging();
	return true;
}

/* ---- plat_run's hooks: no child ever runs here ------------------------- */

int  menu_key(int *code) { *code = 0; return -1; }
int  levels_fd(void) { return -1; }
bool levels_alt(void) { return false; }
int  levels_key(int code, bool *bright) { (void)code; *bright = false; return 0; }
bool child_hide(pid_t pid) { (void)pid; return false; }
void child_restore(pid_t pid, bool show) { (void)pid; (void)show; }
void child_quiet(pid_t pid, bool on) { (void)pid; (void)on; }
