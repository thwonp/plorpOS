/* SPDX-License-Identifier: MIT */
/* Anbernic's H700 handhelds on BaseOS (plorpos-7ny): the RG SP first. BaseOS
 * is the stock Anbernic kernel and Mali blob under a BusyBox userland, and
 * starts us from the card's System/launch_frontend.sh (sd/h700/). The panel
 * is fbdev, drawn through the Mali fbdev EGL winsys by our own SDL2's "mali"
 * driver (mk/fetch-h700-sysroot.sh), so the shape of this file is the
 * Brick's: one display, no compositor, diatom on the same fb0.
 *
 * Not here yet, by plan: deep sleep, the lid and the jack's own ladder
 * (plorpos-7ny.6), Wi-Fi (.5, wifi.c's host stubs meanwhile), Bluetooth (v2,
 * bt.c's host stubs). The power key's tap still turns the screen off, which
 * is platform.c's light sleep and needs nothing from this file. */
#include "atomic.h"
#include "db.h"
#include "platform.h"
#include "audioout.h"
#include "jackwatch.h"

#include <errno.h>
#include <fcntl.h>
#include <linux/fb.h>
#include <linux/input.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#include "platform_dev.h"

/* BaseOS mounts the frontend card at /mnt/sdcard and links /mnt/SDCARD to
 * it, so the Brick's spelling holds. The userdata directory is the device's:
 * launch_frontend.sh sets TORTOS_USERDATA from /etc/baseos-release, and this
 * default is the RG SP's, the card's existing one. */
const char *P_ROOT = "/mnt/SDCARD/plorpOS";
const char *P_CARD = "/mnt/SDCARD";
const char *P_ROMS = "/mnt/SDCARD/Roms";
const char *P_USERDATA = "/mnt/SDCARD/.userdata/rgsp";
const char *P_SHARED = "/mnt/SDCARD/.userdata/shared";
const char *P_WEB = "/mnt/SDCARD/plorpOS/res/web";
const char *P_FONT = "/mnt/SDCARD/plorpOS/menu.ttf";

/* What a game's process is told about the device - see build_child_env(). */
const char *const plat_child_env[] = {
	"PLATFORM=h700", "DEVICE=rgsp",
	"SDCARD_PATH=/mnt/SDCARD",
	"BIOS_PATH=/mnt/SDCARD/Bios",
	"CHEATS_PATH=/mnt/SDCARD/Cheats",
	"SAVES_PATH=/mnt/SDCARD/Saves",
	NULL
};
/* Our SDL2 lives on the card; BaseOS has no aarch64 one. */
const char plat_child_libpath[] = ":/mnt/SDCARD/plorpOS/lib";
/* Native PICO-8 quiet while Muse plays, as on the Brick (child_quiet). */
const char *const plat_pico8_preload = "/mnt/SDCARD/plorpOS/pico8sdl.so";
/* Splore downloads with wget, and BaseOS's BusyBox wget has no TLS: the
 * shim in this folder hands them to its curl (sd/tortos/pico8/wget). */
const char *const plat_pico8_path = "/mnt/SDCARD/plorpOS/pico8";

bool plat_is_brick_pro(void) { return false; }
/* The RG35XX H has two sticks and the RG SP none, from the same build: the
 * pad node says which, by whether it reports the axes (probe_sticks). */
static bool has_sticks;
bool plat_two_sticks(void) { return has_sticks; }
/* No brightness keys: Menu held turns the volume keys into them. */
const char *plat_bright_keys(void) { return "Menu+Vol"; }

/* The RG SP's "ANBERNIC-keys" (event1): every button, the d-pad as hat 0,
 * and the volume keys. The power key is the PMIC's (event0). Pressed and
 * logged 2026-10-06; X and Y cross their evdev names, as on the Brick. */
#define PAD_NODE   "/dev/input/event1"
#define POWER_NODE "/dev/input/event0"
#define CODE_MENU  312   /* BTN_TL2 by name */
static const struct { int code; in_button b; } padmap[] = {
	{ 304, IN_ACCEPT }, { 305, IN_BACK }, { 306, IN_Y }, { 307, IN_X },
	{ 308, IN_L1 }, { 309, IN_R1 }, { 314, IN_L2 }, { 315, IN_R2 },
	{ 310, IN_SELECT }, { 311, IN_START },
	/* The stick clicks: only the RG35XX H reports them. */
	{ 313, IN_L3 }, { 316, IN_R3 },
};
/* The same buttons for native PICO-8's SDL. With no mapping SDL guesses one
 * from the evdev names, and these cross them: Start (BTN_TR) went to the
 * right shoulder, which PICO-8 ignores, and R2 (BTN_START) paused it
 * (plorpos-7ny.41). SDL numbers the buttons by code from BTN_JOYSTICK up:
 * b0..b8 = 304..312, b9 = 314, b10 = 315. Menu (b8) is left out - it is the
 * launcher's. The GUID is bus 0x19, vendor 1, product 1, version 0x100 with
 * no name CRC, which SDL matches whatever the name. */
const char plat_pico8_pad[] =
	"SDL_GAMECONTROLLERCONFIG=19000000010000000100000000010000,ANBERNIC-keys,"
	"a:b0,b:b1,y:b2,x:b3,leftshoulder:b4,rightshoulder:b5,back:b6,start:b7,"
	"lefttrigger:b9,righttrigger:b10,"
	"dpup:h0.1,dpright:h0.2,dpdown:h0.4,dpleft:h0.8,platform:Linux,";

static SDL_Window *win;
static SDL_Renderer *ren;
static int fd_pad = -1;

/* Order: left, right, up, down. */
static bool hat_dir[4], stick_dir[4], rstick_dir[4];
/* The RG35XX H's sticks, measured 2026-10-27: ABS_Z/ABS_RX are the left
 * stick's X and Y, ABS_RY/ABS_RZ the right's, each -4096..4096 with up and
 * left negative. Half travel presses and a third lets go, as on the Brick Pro,
 * so a stick resting near the line cannot chatter. */
static int stick_press = 2048, stick_release = 1365;
/* Menu is a modifier as well as a button: held with another button it goes
 * down with it (the hotkey combos), with a volume key it is spent on
 * brightness, and alone it is a press on release. menu_pulse lets that
 * release-press go up on the next poll. */
static bool menu_down, menu_sent, menu_spent, menu_pulse;
/* Held alone for SWITCHER_HOLD_MS it is the game switcher instead, and its
 * release is then nothing (plorpos-gl5.2). */
static unsigned menu_t0;
static bool switcher_pulse;

SDL_Renderer *plat_renderer(void) { return ren; }

/* ---- video ----------------------------------------------------------- */

/* A portrait panel shown landscape (the RG28XX, plorpos-7ny.44): launch_frontend.sh
 * sets SDL_PANEL_CCW=90 from BaseOS's BASEOS_PANEL_ROTATION_CCW. The GL window's
 * turn is our SDL's (mk/patches/sdl2-h700.patch); this surface is ours to turn. */
static bool panel_ccw90(void)
{
	const char *e = getenv("SDL_PANEL_CCW");
	return e && atoi(e) == 90;
}

/* 60 Hz on the RG28XX (plorpos-7ny.44.11): its vendor timing, 606x686 at
 * 24 MHz, refreshes at 57.73 Hz, so 60 fps games ran ~4% slow paced to the
 * panel. BaseOS PR #42 (spruceUI) shortens only the front porches, to 584x685
 * = 59.994 Hz, in the boot package's device tree; until a BaseOS with it is
 * on the card, the same two totals go into TCON LCD0 here, at start and after
 * every wake (a resume programs the device tree's again). Only while the
 * registers hold exactly that stock 480x640 timing, so every other panel - and
 * a BaseOS that already sets 60 Hz - is left alone. Diatom reads the rate
 * back from these registers. */
#define TCON0_BASE   0x06511000UL
#define TCON0_BASIC0 (0x48 / 4)   /* (x-1)<<16 | (y-1) */
#define TCON0_BASIC1 (0x4c / 4)   /* (ht-1)<<16 | (hbp-1) */
#define TCON0_BASIC2 (0x50 / 4)   /* (vt*2)<<16 | (vbp-1) */
static void panel_60hz(void)
{
	int fd = open("/dev/mem", O_RDWR | O_SYNC | O_CLOEXEC);
	volatile uint32_t *t;

	if (fd < 0) return;
	t = mmap(NULL, 0x1000, PROT_READ | PROT_WRITE, MAP_SHARED, fd, TCON0_BASE);
	close(fd);
	if (t == MAP_FAILED) return;
	if (t[TCON0_BASIC0] == ((479u << 16) | 639u) &&
	    (t[TCON0_BASIC1] >> 16) == 605u && (t[TCON0_BASIC2] >> 16) == 1372u) {
		t[TCON0_BASIC1] = (583u << 16) | (t[TCON0_BASIC1] & 0xfffu);
		t[TCON0_BASIC2] = (1370u << 16) | (t[TCON0_BASIC2] & 0xfffu);
		fprintf(stderr, "panel: 606x686 -> 584x685, 57.73 -> 59.99 Hz\n");
	}
	munmap((void *)t, 0x1000);
}

bool plat_video_init(void)
{
	panel_60hz();
	/* The window is the panel's size, read off fb0: 720x480 on the RG SP,
	 * 640x480 on the RG35XX H. Asked for 720 on a 640 panel, the launcher
	 * laid out for 720 and the right 80 px were cropped. */
	int panel_w = 720, panel_h = 480;

	/* Diatom grows fb0 to three pages (below) before it listens, and the
	 * window has to be made after that. A cold boot's launcher is slower than
	 * Diatom; started together with warm caches - Restart to install, a
	 * frontend respawn - it was not, and the window came up black under the
	 * resize (plorpos-koo). So wait for the socket, at most 2 s: no wait at
	 * all once it is there. launch_frontend.sh removes it before a new Diatom. */
	{
		const char *sock = getenv("TORTOS_DIATOM_SOCKET");
		struct stat st;

		for (int i = 0; sock && i < 200 && stat(sock, &st) != 0; i++) SDL_Delay(10);
	}
	SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "1");
	SDL_SetHint(SDL_HINT_RENDER_DRIVER, "opengles2");
	if (SDL_InitSubSystem(SDL_INIT_VIDEO) != 0) {
		fprintf(stderr, "video init: %s\n", SDL_GetError());
		return false;
	}
	SDL_ShowCursor(SDL_DISABLE);
	/* TWO PAGES FOR US, THE TOP ONE FOR DIATOM. Diatom grows fb0 to three
	 * pages and parks a paused game on the top one, trusting a GL launcher
	 * to double-buffer on the two below (its present_stop). But Mali's fbdev
	 * winsys takes every page the virtual height offers, fixed when the window
	 * is made - and diatom starts first, so the launcher triple-buffered over
	 * the park page and the in-game menu flickered against the game
	 * (2026-10-06). So the window is made on two pages and the height put
	 * back; a window keeps the buffers it was made with. */
	{
		int fd = open("/dev/fb0", O_RDWR | O_CLOEXEC);
		struct fb_var_screeninfo v, two;

		if (fd >= 0 && ioctl(fd, FBIOGET_VSCREENINFO, &v) == 0 && v.xres > 0 && v.yres > 0) {
			panel_w = (int)v.xres;
			panel_h = (int)v.yres;
			/* A portrait panel turned to landscape (RG28XX): SDL's GLES2
			 * renderer turns each frame, so we draw landscape. */
			if (panel_ccw90() && panel_h > panel_w) {
				panel_w = (int)v.yres;
				panel_h = (int)v.xres;
			}
		}
		if (fd >= 0 && ioctl(fd, FBIOGET_VSCREENINFO, &v) == 0 && v.yres_virtual > 2 * v.yres) {
			two = v;
			two.yres_virtual = 2 * v.yres;
			two.yoffset = 0;
			if (ioctl(fd, FBIOPUT_VSCREENINFO, &two) == 0) {
				/* The mali driver makes every window the whole panel. */
				win = SDL_CreateWindow("plorpOS", 0, 0, panel_w, panel_h,
				                       SDL_WINDOW_OPENGL | SDL_WINDOW_SHOWN);
				v.yoffset = 0;
				ioctl(fd, FBIOPUT_VSCREENINFO, &v);
			}
		}
		if (fd >= 0) close(fd);
	}
	if (!win)
		win = SDL_CreateWindow("plorpOS", 0, 0, panel_w, panel_h, SDL_WINDOW_OPENGL | SDL_WINDOW_SHOWN);
	if (!win) {
		fprintf(stderr, "window: %s\n", SDL_GetError());
		return false;
	}
	plat_still_show();                   /* after a child: three pages, all just cleared */
	ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
	if (!ren) {
		fprintf(stderr, "renderer: %s\n", SDL_GetError());
		return false;
	}
	SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
	plat_geometry_init(ren);
	SDL_RendererInfo info;
	if (SDL_GetRendererInfo(ren, &info) == 0)
		fprintf(stderr, "renderer: %s, driver: %s, vsync %s, render-to-texture %s\n",
		        info.name, SDL_GetCurrentVideoDriver(),
		        (info.flags & SDL_RENDERER_PRESENTVSYNC) ? "granted" : "DECLINED (requested)",
		        (info.flags & SDL_RENDERER_TARGETTEXTURE) ? "available" : "MISSING");
	return true;
}

/* Over a frozen child, as on the Brick: no second EGL client on one Mali, so
 * SDL's software renderer draws into a surface and plat_present copies it
 * onto whichever fb0 page is on glass. */
static SDL_Surface *ov_surf;
static uint8_t *ov_fb;
static int ov_fd = -1;
static struct fb_fix_screeninfo ov_fix;
/* The page on glass as the frozen child left it, written back when the menu
 * goes: Mali transaction elimination skips the child's tiles that match its
 * own last write to that page, so a re-rendered still frame never replaced
 * the menu the CPU copied over it - native PICO-8 flickered between its game
 * and our menu after Continue (plorpos-7ny.36, 2026-10-06). */
static uint8_t *ov_saved;
static size_t ov_saved_at, ov_saved_len;

bool plat_video_init_over_child(void)
{
	struct fb_var_screeninfo v;

	ov_fd = open("/dev/fb0", O_RDWR);
	if (ov_fd < 0 || ioctl(ov_fd, FBIOGET_FSCREENINFO, &ov_fix) != 0 ||
	    ioctl(ov_fd, FBIOGET_VSCREENINFO, &v) != 0) {
		fprintf(stderr, "overlay: fb0: %s\n", strerror(errno));
		plat_video_quit();
		return false;
	}
	if (v.bits_per_pixel != 32 || v.red.offset != 16 || v.green.offset != 8 ||
	    v.blue.offset != 0) {
		fprintf(stderr, "overlay: fb0 is not 32-bit xRGB\n");
		plat_video_quit();
		return false;
	}
	ov_fb = mmap(NULL, ov_fix.smem_len, PROT_READ | PROT_WRITE, MAP_SHARED, ov_fd, 0);
	if (ov_fb == MAP_FAILED) ov_fb = NULL;
	ov_surf = panel_ccw90()
		? SDL_CreateRGBSurfaceWithFormat(0, (int)v.yres, (int)v.xres, 32, SDL_PIXELFORMAT_ARGB8888)
		: SDL_CreateRGBSurfaceWithFormat(0, (int)v.xres, (int)v.yres, 32, SDL_PIXELFORMAT_ARGB8888);
	ren = ov_surf ? SDL_CreateSoftwareRenderer(ov_surf) : NULL;
	if (!ov_fb || !ren) {
		fprintf(stderr, "overlay: %s\n", ov_fb ? SDL_GetError() : "mmap fb0 failed");
		plat_video_quit();
		return false;
	}
	ov_saved_at  = (size_t)v.yoffset * ov_fix.line_length;
	ov_saved_len = (size_t)v.yres * ov_fix.line_length;
	if (ov_saved_at + ov_saved_len <= ov_fix.smem_len &&
	    (ov_saved = malloc(ov_saved_len)) != NULL)
		memcpy(ov_saved, ov_fb + ov_saved_at, ov_saved_len);
	SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
	plat_geometry_init(ren);
	return true;
}

/* Mali transaction elimination: the GPU skips writing a 16x16 tile whose
 * content matches what THIS process last wrote to that buffer. Diatom draws
 * into the same fb0 pages while a game runs, so a launcher frame after a
 * handback kept the game in every tile it drew unchanged - the in-game menu's
 * plain panel after a launch from Muse, or a whole menu in the buffer Continue
 * left it in (plorpos-7ny.31, 2026-10-06). One near-black pixel per tile on
 * the first frames after a handback makes every tile differ; the next frame
 * into each buffer writes them all. Three frames: the window was measured
 * cycling all three pages. Diatom's gl_te_mark is the same cure, its side. */
static int te_mark;   /* frames still to mark */

static void te_mark_draw(SDL_Renderer *r)
{
	static SDL_Point pt[(720 / 16) * (480 / 16)];   /* largest H700 panel */
	SDL_BlendMode bm;
	Uint8 cr, cg, cb, ca;
	float sx, sy;
	int w = 0, h = 0, n = 0, x, y;

	if (SDL_GetRendererOutputSize(r, &w, &h) != 0) return;
	for (y = 0; y < h && y < 480; y += 16)
		for (x = 0; x < w && x < 720; x += 16)
			pt[n++] = (SDL_Point){ x, y };
	SDL_GetRenderDrawBlendMode(r, &bm);
	SDL_GetRenderDrawColor(r, &cr, &cg, &cb, &ca);
	SDL_RenderGetScale(r, &sx, &sy);
	SDL_RenderSetScale(r, 1.0f, 1.0f);
	SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_NONE);
	SDL_SetRenderDrawColor(r, 0, 0, 1, 255);
	SDL_RenderDrawPoints(r, pt, n);
	SDL_SetRenderDrawColor(r, cr, cg, cb, ca);
	SDL_SetRenderDrawBlendMode(r, bm);
	SDL_RenderSetScale(r, sx, sy);
}

void plat_present(SDL_Renderer *r)
{
	if (te_mark > 0 && r == ren && !ov_surf) {
		te_mark--;
		te_mark_draw(r);
	}
	SDL_RenderPresent(r);
	if (ov_surf && r == ren) {
		struct fb_var_screeninfo v;
		size_t row = (size_t)ov_surf->w * 4;
		int y;

		if (ioctl(ov_fd, FBIOGET_VSCREENINFO, &v) != 0 ||
		    ((size_t)v.yoffset + v.yres) * ov_fix.line_length > ov_fix.smem_len)
			return;
		if ((int)v.yres == ov_surf->w && (int)v.xres == ov_surf->h && v.xres != v.yres) {
			/* Turned: logical (x, y) is panel (y, yres - 1 - x). */
			uint8_t *base = ov_fb + (size_t)v.yoffset * ov_fix.line_length + (size_t)v.xoffset * 4;
			for (y = 0; y < ov_surf->h; y++) {
				const uint32_t *s = (const uint32_t *)((uint8_t *)ov_surf->pixels + (size_t)y * (size_t)ov_surf->pitch);
				for (int x = 0; x < ov_surf->w; x++)
					*(uint32_t *)(base + (size_t)(ov_surf->w - 1 - x) * ov_fix.line_length + (size_t)y * 4) = s[x];
			}
			return;
		}
		for (y = 0; y < ov_surf->h; y++)
			memcpy(ov_fb + ((size_t)v.yoffset + (size_t)y) * ov_fix.line_length +
			       (size_t)v.xoffset * 4,
			       (uint8_t *)ov_surf->pixels + (size_t)y * (size_t)ov_surf->pitch, row);
	}
}

void plat_video_quit(void)
{
	bool overlay = ov_fd >= 0;

	if (ren) { SDL_DestroyRenderer(ren); ren = NULL; }
	if (ov_surf) { SDL_FreeSurface(ov_surf); ov_surf = NULL; }
	if (ov_saved && ov_fb) memcpy(ov_fb + ov_saved_at, ov_saved, ov_saved_len);
	free(ov_saved);
	ov_saved = NULL;
	if (ov_fb) munmap(ov_fb, ov_fix.smem_len);
	ov_fb = NULL;
	if (ov_fd >= 0) { close(ov_fd); ov_fd = -1; }
	if (win) { SDL_DestroyWindow(win); win = NULL; }
	if (!overlay) SDL_QuitSubSystem(SDL_INIT_VIDEO);
}

/* One display, no compositor: whoever presents last is on glass. Handed
 * back, the next frames are marked (te_mark). */
void screen_yield(bool to_game) { if (!to_game) te_mark = 3; }

/* ---- input: raw evdev, no SDL joystick --------------------------------- */

static void probe_sticks(int fd)
{
	unsigned char bits[(ABS_MAX + 8) / 8] = { 0 };
	struct input_absinfo ai;

	if (ioctl(fd, EVIOCGBIT(EV_ABS, sizeof bits), bits) < 0) return;
	has_sticks = true;
	for (int c = ABS_Z; c <= ABS_RZ; c++)
		if (!(bits[c / 8] >> (c % 8) & 1)) has_sticks = false;
	if (has_sticks && ioctl(fd, EVIOCGABS(ABS_Z), &ai) == 0 && ai.maximum > 0) {
		stick_press = ai.maximum / 2;
		stick_release = ai.maximum / 3;
	}
}

bool plat_input_init(void)
{
	if (fd_power < 0) fd_power = open(POWER_NODE, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
	if (fd_pad < 0) fd_pad = open(PAD_NODE, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
	if (fd_pad < 0) fprintf(stderr, "input: %s: %s\n", PAD_NODE, strerror(errno));
	else probe_sticks(fd_pad);
	return fd_pad >= 0;
}

void plat_input_flush(void)
{
	struct input_event ev;
	SDL_Event e;

	SDL_PumpEvents();
	while (SDL_PollEvent(&e)) { }
	while (fd_power >= 0 && read(fd_power, &ev, sizeof ev) == (ssize_t)sizeof ev) { }
	while (fd_pad >= 0 && read(fd_pad, &ev, sizeof ev) == (ssize_t)sizeof ev) { }
	memset(hat_dir, 0, sizeof hat_dir);
	memset(stick_dir, 0, sizeof stick_dir);
	memset(rstick_dir, 0, sizeof rstick_dir);
	menu_sent = menu_pulse = switcher_pulse = false;
	start_flushed();
	/* Menu still held - the hold that opened the switcher - is spent: its
	 * release must not arrive as a fresh Menu and close what it opened. */
	{
		unsigned long bits[KEY_MAX / (8 * sizeof(unsigned long)) + 1] = { 0 };

		menu_down = fd_pad >= 0 && ioctl(fd_pad, EVIOCGKEY(sizeof bits), bits) >= 0 &&
		            (bits[CODE_MENU / (8 * sizeof bits[0])] >> (CODE_MENU % (8 * sizeof bits[0])) & 1);
		menu_spent = menu_down;
	}
}

/* The descriptors are display-independent and stay open. */
void plat_input_quit(void) { }

/* Menu on the pad's node, which plat_run reads while a child has the screen.
 * The volume keys are on it too, so they come through levels_key. */
int menu_key(int *code)
{
	*code = CODE_MENU;
	return fd_pad;
}

int levels_fd(void) { return -1; }

/* Asked of the kernel: while plat_run has the pad, only it reads it. */
bool levels_alt(void)
{
	unsigned char bits[KEY_MAX / 8 + 1] = { 0 };

	return fd_pad >= 0 && ioctl(fd_pad, EVIOCGKEY(sizeof bits), bits) >= 0 &&
	       (bits[CODE_MENU / 8] >> (CODE_MENU % 8) & 1);
}

int levels_key(int code, bool *bright)
{
	*bright = levels_alt();
	if (code == KEY_VOLUMEUP)   return +1;
	if (code == KEY_VOLUMEDOWN) return -1;
	return 0;
}

/* The pad is grabbed while native_menu is up over a frozen child, so the
 * child's own read does not hold every press and act on them when it thaws. */
bool child_hide(pid_t pid)
{
	(void)pid;
	if (fd_pad < 0 || ioctl(fd_pad, EVIOCGRAB, 1) != 0) {
		fprintf(stderr, "run: pad grab failed: %s\n", strerror(errno));
		return false;
	}
	memset(hat_dir, 0, sizeof hat_dir);
	return true;
}

void child_restore(pid_t pid, bool show)
{
	(void)pid; (void)show;
	if (fd_pad >= 0) ioctl(fd_pad, EVIOCGRAB, 0);
	memset(hat_dir, 0, sizeof hat_dir);
}

/* Native PICO-8's quiet flag; nothing reads it here. */
/* Native PICO-8 quiet while Muse plays (plorpos-7ny.35), the Brick's way:
 * pico8sdl.so, preloaded into it, writes silence over its audio while this
 * flag exists. On tmpfs: no card writes. */
#define PICO8_QUIET "/tmp/plorpos-pico8-quiet"   /* tools/pico8sdl.c's too */

void child_quiet(pid_t pid, bool on)
{
	static pid_t q_pid;
	static int q_said = -1;

	if (pid != q_pid) { q_pid = pid; q_said = -1; }
	if (q_said == (int)on) return;
	if (on) {
		int fd = open(PICO8_QUIET, O_WRONLY | O_CREAT, 0644);
		if (fd < 0) return;
		close(fd);
	} else if (unlink(PICO8_QUIET) != 0 && errno != ENOENT) {
		return;
	}
	q_said = on;
	fprintf(stderr, "run: child %s\n", on ? "quiet" : "heard");
}

static void pad_read(in_state *st)
{
	struct input_event ev;

	if (menu_pulse) { set_btn(st, IN_MENU, false); menu_pulse = false; }
	if (switcher_pulse) { set_btn(st, IN_SWITCHER, false); switcher_pulse = false; }
	while (fd_pad >= 0 && read(fd_pad, &ev, sizeof ev) == (ssize_t)sizeof ev) {
		if (ev.type == EV_ABS && (ev.code == ABS_HAT0X || ev.code == ABS_HAT0Y)) {
			int base = ev.code == ABS_HAT0X ? 0 : 2;
			bool *d = &hat_dir[base];
			d[0] = ev.value < 0;
			d[1] = ev.value > 0;
			/* A press counts when it comes, not only if it is still held
			 * after the read: a quick tap's release can arrive in the
			 * same read, and the tap was lost (plorpos-3yv.97). */
			for (int j = 0; j < 2; j++)
				if (d[j]) set_btn(st, (in_button)(IN_LEFT + base + j), true);
			continue;
		}
		if (ev.type == EV_ABS && has_sticks && ev.code >= ABS_Z && ev.code <= ABS_RZ) {
			bool *d = ev.code <= ABS_RX ? stick_dir : rstick_dir;
			bool *neg_pos = &d[ev.code == ABS_Z || ev.code == ABS_RY ? 0 : 2];

			neg_pos[0] = ev.value < -(neg_pos[0] ? stick_release : stick_press);
			neg_pos[1] = ev.value >  (neg_pos[1] ? stick_release : stick_press);
			continue;
		}
		if (ev.type != EV_KEY || ev.value == 2) continue;
		bool down = ev.value == 1;
		in_button vol = IN_NONE, bright = IN_NONE;

		if (ev.code == CODE_MENU) {
			menu_down = down;
			if (down) { menu_sent = menu_spent = false; menu_t0 = plat_now_ms(); continue; }
			if (menu_sent) set_btn(st, IN_MENU, false);
			else if (!menu_spent) { set_btn(st, IN_MENU, true); menu_pulse = true; }
			menu_sent = false;
			continue;
		}
		if (ev.code == KEY_VOLUMEUP)   { vol = IN_VOLUP; bright = IN_BRIGHTUP; }
		if (ev.code == KEY_VOLUMEDOWN) { vol = IN_VOLDN; bright = IN_BRIGHTDN; }
		if (vol != IN_NONE) {
			/* A press goes to one or the other by Menu; a release lets go
			 * of both, so letting go of Menu first strands nothing. */
			if (down && menu_down) menu_spent = true;
			if (down) set_btn(st, menu_down ? bright : vol, true);
			else { set_btn(st, vol, false); set_btn(st, bright, false); }
			continue;
		}
		if (down && menu_down && !menu_sent && !menu_spent) {
			set_btn(st, IN_MENU, true);
			menu_sent = true;
		}
		for (size_t k = 0; k < sizeof padmap / sizeof padmap[0]; k++)
			if (padmap[k].code == ev.code) set_btn(st, padmap[k].b, down);
	}
	/* The left stick is a second d-pad; the right one drives only the hotkey
	 * triggers (diatom's ADR-0044). */
	for (int i = 0; i < 4; i++) {
		set_btn(st, (in_button)(IN_LEFT + i), hat_dir[i] || stick_dir[i]);
		set_btn(st, (in_button)(IN_SLEFT + i), stick_dir[i]);
		set_btn(st, (in_button)(IN_RSLEFT + i), rstick_dir[i]);
	}
	if (menu_down) plat_start_spent();      /* MENU + START, a spent MENU too */
	if (menu_down && !menu_sent && !menu_spent &&
	    plat_now_ms() - menu_t0 >= SWITCHER_HOLD_MS) {
		menu_spent = true;
		set_btn(st, IN_SWITCHER, true);
		switcher_pulse = true;
	}
}

static bool lid_opened;   /* plat_lid_opened's: one opening, not yet taken */
static bool lid_pulse;    /* this poll's IN_POWER down is the lid closing */

/* POWER, and the lid closing as a tap of it: down now, up on the next poll.
 * The lid opening is no button - as POWER it would sleep the shelf - but
 * Muse's dark screen wakes on it (plat_lid_opened). */
static void power_read(in_state *st)
{
	struct input_event ev;

	if (lid_pulse) { set_btn(st, IN_POWER, false); lid_pulse = false; }
	while (fd_power >= 0 && read(fd_power, &ev, sizeof ev) == (ssize_t)sizeof ev) {
		if (ev.type != EV_KEY || ev.value == 2) continue;
		if (ev.code == KEY_POWER) set_btn(st, IN_POWER, ev.value == 1);
		else if (ev.code == LID_CLOSE_KEY && ev.value == 1) {
			set_btn(st, IN_POWER, true);
			lid_pulse = true;
		} else if (ev.code == LID_OPEN_KEY && ev.value == 1) {
			lid_opened = true;
		}
	}
}

/* True for the poll whose POWER press is really the lid closing: music dark
 * takes it for no tap, so a closed lid leaves the screen off (plorpos-5tm.21). */
bool plat_lid_closing(void)
{
	return lid_pulse;
}

/* The SP's hall sensor as the PMIC driver shows it: "0" shut, "1" open. A
 * model without a lid has no file and reads open. Read on demand only. */
bool plat_lid_shut(void)
{
	char c = '1';
	int fd = open("/sys/class/power_supply/axp2202-battery/hallkey", O_RDONLY | O_CLOEXEC);

	if (fd >= 0) {
		if (read(fd, &c, 1) != 1) c = '1';
		close(fd);
	}
	return c == '0';
}

bool plat_lid_opened(void)
{
	bool was = lid_opened;

	lid_opened = false;
	return was;
}

static void bl_resume_retry(void);

bool plat_pad_init(void) { return plat_input_init(); }

void plat_pad_poll(in_state *st)
{
	memset(st->pressed, 0, sizeof st->pressed);
	pad_read(st);
}

void plat_input_poll(in_state *st)
{
	SDL_Event e;

	memset(st->pressed, 0, sizeof st->pressed);
	if (g_terminating) st->quit_requested = true;
	/* The jack, on the frame every screen runs and a game does not - see
	 * the Brick's plat_input_poll for why that is the ownership boundary. */
	plat_audio_jack_poll();
	while (SDL_PollEvent(&e))
		if (e.type == SDL_QUIT) st->quit_requested = true;
	pad_read(st);
	power_read(st);
	bl_resume_retry();
}

/* No LEDs to darken. */
void plat_leds_off(void) { }

/* ---- volume and brightness ---------------------------------------------
 *
 * The codec's level is `lineout volume`, 0-31 at 1.5 dB a step with 31 at
 * 0 dB and 0 a mute (its TLV, unlike the Brick's, is the right way up).
 * BaseOS's asound.conf opens every stream with the speaker and line-out
 * switches on and `digital volume` pinned at 63, so those stay its business.
 *
 * PROVISIONAL: position 1 is raw VOL_RAW_FLOOR, ~45 dB down like the
 * Brick's speaker window, and one ladder serves speaker and headphones.
 * Both get set by ear with the jack work (plorpos-7ny.6). */
#define LINEOUT_CTL   "lineout volume"
#define VOL_RAW_TOP   31
#define VOL_RAW_FLOOR 3
#define VOL_MAX       PLAT_VOL_MAX

/* The Allwinner disp2 engine, as on the Brick: no /sys/class/backlight. */
#define DISP_LCD_SET_BRIGHTNESS 0x102
#define DISP_LCD_GET_BRIGHTNESS 0x103
/* The Brick's ladder and diatom's, until judged on this panel. */
static const unsigned char bright_ladder[] = {
	2, 4, 8, 16, 32, 48, 72, 96, 128, 160, 192, 255
};
#define BRIGHT_MAX ((int)(sizeof bright_ladder / sizeof bright_ladder[0]) - 1)
_Static_assert(BRIGHT_MAX == PLAT_BRIGHT_MAX, "bright_ladder vs PLAT_BRIGHT_MAX");

/* The jack: the PMIC's speaker state, 0 while a plug is in. extcon0's
 * HEADPHONE never moves on the SP (both watched while the user replugged,
 * 2026-10-06). */
#define JACK_STATE "/sys/class/power_supply/axp2202-battery/spk_state"

int mixer_fd = -1, disp_fd = -1;
int cur_vol = -1, cur_bright = -1;
static int jack_fd = -1, jack_was = -1;

int clampi(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

void levels_save(void)
{
	db_set_int(db_dev(), "volume", cur_vol);
	db_set_int(db_dev(), "brightness", cur_bright);
	db_write_boot_env();
}

/* From the kernel UAPI (sound/asound.h), as platform_brick.c vendors it: the
 * union at full size, because its size is baked into the request number. */
struct pl_ctl_elem_id {
	unsigned int  numid;
	int           iface;
	unsigned int  device;
	unsigned int  subdevice;
	unsigned char name[44];
	unsigned int  index;
};
struct pl_aes_iec958 {
	unsigned char status[24], subcode[147], pad, dig_subframe[4];
};
struct pl_ctl_elem_value {
	struct pl_ctl_elem_id id;
	unsigned int indirect: 1;
	union {
		union { long value[128]; long *value_ptr; } integer;
		union { long long value[64]; long long *value_ptr; } integer64;
		union { unsigned int item[128]; unsigned int *item_ptr; } enumerated;
		union { unsigned char data[512]; unsigned char *data_ptr; } bytes;
		struct pl_aes_iec958 iec958;
	} value;
	unsigned char reserved[128];
};
#define PL_CTL_ELEM_READ   _IOWR('U', 0x12, struct pl_ctl_elem_value)
#define PL_CTL_ELEM_WRITE  _IOWR('U', 0x13, struct pl_ctl_elem_value)

static void ctl_set(const char *name, long val)
{
	struct pl_ctl_elem_value v;

	if (mixer_fd < 0) return;
	memset(&v, 0, sizeof v);
	v.id.iface = 2;                                 /* SNDRV_CTL_ELEM_IFACE_MIXER */
	snprintf((char *)v.id.name, sizeof v.id.name, "%s", name);
	v.value.integer.value[0] = val;
	if (ioctl(mixer_fd, PL_CTL_ELEM_WRITE, &v) < 0)
		fprintf(stderr, "settings: mixer rejected '%s' = %ld\n", name, val);
}

static long ctl_get(const char *name)
{
	struct pl_ctl_elem_value v;

	if (mixer_fd < 0) return -1;
	memset(&v, 0, sizeof v);
	v.id.iface = 2;
	snprintf((char *)v.id.name, sizeof v.id.name, "%s", name);
	return ioctl(mixer_fd, PL_CTL_ELEM_READ, &v) < 0 ? -1 : v.value.integer.value[0];
}

static int jack_present(void)
{
	char s[32];
	ssize_t n;

	if (jack_fd < 0) return 0;
	n = pread(jack_fd, s, sizeof s - 1, 0);
	if (n <= 0) return 0;
	s[n] = '\0';
	return s[0] == '0';
}

/* 0 is the register's mute; position 1 is the floor and 20 the top. */
static long vol_raw(int v)
{
	return v <= 0 ? 0
	     : VOL_RAW_FLOOR + ((long)(v - 1) * (VOL_RAW_TOP - VOL_RAW_FLOOR) +
	                        (VOL_MAX - 1) / 2) / (VOL_MAX - 1);
}

static bool jack_coming;             /* jack_watch: a cable is in, spk_state does not say so yet */

void apply_volume(int v)
{
	int top = aout_limit_level(AOUT_WIRED, VOL_MAX);

	jack_was = jack_present();
	cur_vol = v;
	/* As on the Bricks: a cable never over its limit, also beside a DAC
	 * (plorpos-lxzb.64). */
	ctl_set(LINEOUT_CTL, vol_raw((jack_was || jack_coming) && v > top ? top : v));
}

bool plat_headphones_present(void) { return jack_present() != 0; }

void plat_audio_jack_poll(void)
{
	static int top_was;
	int top = aout_limit_level(AOUT_WIRED, VOL_MAX);

	/* The limit too, which apply_volume holds a cable to: it can be lowered
	 * under a DAC. */
	if (cur_vol < 0 || (top == top_was && !aout_should_reapply(jack_was, jack_present() != 0, true)))
		return;
	top_was = top;
	apply_volume(cur_vol);
}

void jack_forget(void) { jack_was = -1; }

/* A cable gets its Volume Limiter limit from the plug on, before spk_state
 * says it is in (jackwatch.h, plorpos-lxzb.56). Speaker and headphones are one
 * output with one level, switched by the jack's own contacts; the pin the
 * vendor's driver reads is read here as it stands. Without a limit there is
 * nothing to do: the headphones play at the speaker's position by design. */
#define JACK_LOOK_MS   10
#define JACK_EVENT_MS  1500
#define PIO_REGS       0x0300B000u   /* a bank of 32 pins each 0x24 */
#define PIO_DATA(pin)  ((pin) / 32 * 0x24 / 4 + 0x10 / 4)

/* The pin's number, by the vendor's own label; -1 if it is not there. */
static int jack_pin_find(void)
{
	char line[256];
	int pin, found = -1;
	FILE *f = fopen("/sys/kernel/debug/gpio", "r");

	while (f && found < 0 && fgets(line, sizeof line, f))
		if (strstr(line, "|Headphone detection") && sscanf(line, " gpio-%d", &pin) == 1 && pin < 288)
			found = pin;
	if (f) fclose(f);
	return found;
}

static void *jack_watch(void *arg)
{
	int pin = jack_pin_find(), mem = open("/dev/mem", O_RDONLY | O_SYNC | O_CLOEXEC);
	volatile uint32_t *regs = MAP_FAILED;
	int last = -1, out = -1;         /* out: how the pin reads with no cable in */
	unsigned moved = plat_now_ms();
	long was = -1, set = -1;
	jackwatch w = { 0 };
	bool waited;

	(void)arg;
	if (mem >= 0) {
		if (pin >= 0) regs = mmap(NULL, 4096, PROT_READ, MAP_SHARED, mem, PIO_REGS);
		close(mem);
	}
	if (regs == MAP_FAILED) {
		fprintf(stderr, "jack: its pin is not readable, a 3.5mm limit waits for spk_state\n");
		return NULL;
	}
	for (;;) {
		unsigned now = plat_now_ms();
		int  level = regs[PIO_DATA(pin)] >> (pin % 32) & 1;
		bool in = jack_present() != 0, edge = level != last && last >= 0 && out >= 0 && level != out;

		if (last < 0) out = in ? !level : level;     /* put right below, if a cable was on its way */
		if (level != last) { last = level; moved = now; }
		else if (now - moved > 2 * JACK_EVENT_MS) out = in ? !level : level;
		waited = w.waiting;
		switch (jw_step(&w, edge, in, now, JACK_EVENT_MS)) {
		case JW_QUIET:
			was = -1;
			break;
		case JW_BACK:            /* unless somebody wrote a level meanwhile */
			if (was >= 0 && ctl_get(LINEOUT_CTL) == set) ctl_set(LINEOUT_CTL, was);
			break;
		case JW_NONE:
			if (waited && in) fprintf(stderr, "jack: seen %u ms ahead of spk_state\n", now - w.since);
			break;
		}
		/* Also a level written before spk_state, by a key here or in Diatom. */
		jack_coming = w.waiting;
		if (w.waiting) set = vol_raw(aout_limit_level(AOUT_WIRED, VOL_MAX));
		if (w.waiting && ctl_get(LINEOUT_CTL) > set) {
			was = ctl_get(LINEOUT_CTL);
			ctl_set(LINEOUT_CTL, set);
		}
		usleep(JACK_LOOK_MS * 1000);
	}
	return NULL;
}

/* No mute switch on the H700s. */
bool plat_mute_poll(bool own_volume) { (void)own_volume; return false; }
bool plat_muted(void) { return false; }
void mute_forget(void) { }
void plat_mute_switch_lock(bool lock) { (void)lock; }
bool plat_hold_switch(void) { return false; }

/* The display driver ignores a write of the value it already holds, so the
 * first write after dark goes through a neighbouring value. And for a
 * moment after a deep sleep it drops brightness writes while saying they
 * took (the panel stays dark, its sysfs says lit), so the level is written
 * again every 30 ms for the first 2 s: the screen comes on as soon as
 * the panel can (plorpos-584o, RG34XXSP 2026-11-30: the write at +3 ms
 * was lost, one by +500 ms lit). */
static bool bl_dark = true;
static unsigned bl_resumed_at;           /* 0: no resume to follow up */
#define BL_RESUME_MS  2000
#define BL_RETRY_MS   30

static void bl_resume_retry(void)
{
	static unsigned next;
	unsigned now;

	if (!bl_resumed_at) return;
	now = plat_now_ms();
	if (now - bl_resumed_at >= BL_RESUME_MS) { bl_resumed_at = 0; return; }
	if ((int)(now - next) < 0) return;
	next = now + BL_RETRY_MS;
	if (bl_dark || cur_bright < 0) return;   /* meant to be dark: leave it */
	bl_dark = true;
	apply_brightness(cur_bright);
}

void apply_brightness(int b)
{
	unsigned long a[4] = { 0, 0, 0, 0 };

	cur_bright = b;
	if (disp_fd < 0) return;
	a[1] = bright_ladder[b];
	if (bl_dark) {
		unsigned long k[4] = { 0, a[1] < 255 ? a[1] + 1 : a[1] - 1, 0, 0 };

		ioctl(disp_fd, DISP_LCD_SET_BRIGHTNESS, k);
		bl_dark = false;
	}
	ioctl(disp_fd, DISP_LCD_SET_BRIGHTNESS, a);
}

/* Dark, not dim: rung 0 is still lit. cur_bright is kept for the way back. */
void backlight_off(void)
{
	unsigned long a[4] = { 0, 0, 0, 0 };

	if (disp_fd >= 0) ioctl(disp_fd, DISP_LCD_SET_BRIGHTNESS, a);
	bl_dark = true;
}

void plat_settings_init(void)
{
	int v, b;

	mixer_fd = open("/dev/snd/controlC0", O_RDWR | O_CLOEXEC);
	disp_fd  = open("/dev/disp", O_RDWR | O_CLOEXEC);
	jack_fd  = open(JACK_STATE, O_RDONLY | O_CLOEXEC);
	if (mixer_fd < 0) fprintf(stderr, "settings: no /dev/snd/controlC0\n");
	if (disp_fd  < 0) fprintf(stderr, "settings: no /dev/disp\n");
	if (jack_fd  < 0) fprintf(stderr, "settings: no %s\n", JACK_STATE);

	v = db_get_int(db_dev(), "volume", -1);
	b = db_get_int(db_dev(), "brightness", -1);
	/* Whatever the panel is at already, to the nearest rung, so the first
	 * OSD tells the truth with nothing saved. */
	if (b < 0 && disp_fd >= 0) {
		int raw = ioctl(disp_fd, DISP_LCD_GET_BRIGHTNESS, (unsigned long[4]){ 0, 0, 0, 0 });
		if (raw >= 0) {
			b = 0;
			for (int i = 1; i <= BRIGHT_MAX; i++)
				if (abs(bright_ladder[i] - raw) < abs(bright_ladder[b] - raw)) b = i;
		}
	}
	/* No saved volume is "unknown" (-1), as on the Brick: the codec keeps
	 * what it has and nothing is sent to diatom. Defaulting it to the middle
	 * put every game back at 50% when its menu closed (2026-10-06). */
	cur_vol    = v >= 0 ? clampi(v, 0, VOL_MAX) : -1;
	cur_bright = b >= 0 ? clampi(b, 0, BRIGHT_MAX) : BRIGHT_MAX / 2;
	if (cur_vol >= 0) apply_volume(cur_vol);
	apply_brightness(cur_bright);
	{
		pthread_t t;

		if (jack_fd >= 0 && pthread_create(&t, NULL, jack_watch, NULL) == 0) pthread_detach(t);
	}
}

/* ---- sleep -----------------------------------------------------------
 *
 * Suspend-to-RAM as BaseOS documents it for a frontend (its docs/05): write
 * "mem" to /sys/power/state, which blocks until the device wakes. On the SP,
 * Super Standby (os_sleep = 16, which BaseOS also sets at boot) stops the USB
 * host side and leaves POWER as the wake key - opening the lid alone does not
 * wake it. ALSA's mixer is BaseOS's to save and restore.
 *
 * Reached only from platform.c's light sleep, after PLAT_SUSPEND_AFTER_S,
 * which treats false as "no suspend here" and powers off - so false is kept
 * for a kernel that truly cannot, not for a write that was merely refused. */
#define POWER_STATE "/sys/power/state"
#define OS_SLEEP    "/sys/class/power_supply/axp2202-battery/os_sleep"

bool plat_sleep_supported(void)
{
	char st[64] = "";
	int fd = open(POWER_STATE, O_RDONLY | O_CLOEXEC);
	ssize_t n = fd >= 0 ? read(fd, st, sizeof st - 1) : -1;

	if (fd >= 0) close(fd);
	if (n > 0) st[n] = '\0';
	return strstr(st, "mem") != NULL && access(POWER_STATE, W_OK) == 0;
}

/* One of plorpOS/radio.sh's functions (sd/h700/radio.sh), as the Brick's
 * radio_sh_call does it: the script's path as $0, never pasted into the
 * command, and `fn` always a literal from below. Waited for, or detached for
 * the bring-up after a wake, so its seconds never hold the wake up. */
static void radio_call(const char *fn, bool background)
{
	char script[512], cmd[64];
	char *argv[5];
	pid_t pid;

	snprintf(script, sizeof script, "%s/radio.sh", P_ROOT);
	snprintf(cmd, sizeof cmd, ". \"$0\" && %s", fn);
	argv[0] = (char *)"/bin/sh";
	argv[1] = (char *)"-c";
	argv[2] = cmd;
	argv[3] = script;
	argv[4] = NULL;
	if (background) { plat_spawn_detached(argv, NULL, NULL); return; }
	if ((pid = fork()) < 0) return;
	if (pid == 0) {
		int null = open("/dev/null", O_RDONLY);
		if (null >= 0) { dup2(null, 0); close(null); }
		execv(argv[0], argv);
		_exit(127);
	}
	waitpid(pid, NULL, 0);
}

static bool suspend_mem(void);

void plat_bt_start(void) { radio_call("bt_on", true); }
void plat_bt_stop(void) { radio_call("bt_off", false); }
void plat_bt_quality_apply(void) { radio_call("bt_alsa_restart", true); }

/* Bluetooth down for the sleep and back after it, as on the Brick: the links
 * closed while bluetoothd still owns them, before the kernel suspends under
 * them (radio.sh's bt_off says why the order matters). hci0 exists exactly
 * while the radio is attached, so it is the "was up" answer without a fork.
 * The built-in Wi-Fi is not touched here, as before. */
bool plat_sleep(void)
{
	bool bt_was_up, slept;

	if (!plat_sleep_supported()) return false;
	/* bt_on's reconnect loop, not hci0: a USB dongle is hci0 with Bluetooth
	 * off too, and bringing the stack up after the wake would turn it on. */
	bt_was_up = access("/tmp/tortos_bt_reconnect.pid", F_OK) == 0;
	/* A USB Wi-Fi adapter's driver cannot suspend: unloaded for the sleep,
	 * loaded and rejoined in the background after the wake (radio.sh, which
	 * does nothing when no dongle is bound). */
	radio_call("usbwifi_off", false);
	if (bt_was_up) radio_call("bt_suspend", false);
	slept = suspend_mem();
	if (slept) bl_resumed_at = plat_now_ms() | 1;
	if (bt_was_up) radio_call("bt_resume", true);
	radio_call("usbwifi_on", true);
	return slept;
}

static bool suspend_mem(void)
{
	int tries;

	{
		int fd = open(OS_SLEEP, O_WRONLY | O_CLOEXEC);   /* SP only */
		if (fd >= 0) {
			if (write(fd, "16", 2) < 0) { /* BaseOS set it at boot anyway */ }
			close(fd);
		}
	}
	sync();
	/* A pending wake source makes the kernel refuse with EBUSY rather than
	 * sleep; a few tries a second apart get past a stray one. POWER pressed
	 * meanwhile is the player waking it, which is what a resume gives. */
	for (tries = 0; tries < 5; tries++) {
		int fd = open(POWER_STATE, O_WRONLY | O_CLOEXEC);
		ssize_t n = fd >= 0 ? write(fd, "mem", 3) : -1;

		if (fd >= 0) close(fd);
		if (n == 3) {
			fprintf(stderr, "sleep: resumed\n");
			panel_60hz();
			return true;
		}
		fprintf(stderr, "sleep: suspend refused: %s\n", strerror(errno));
		if (power_key_within(1000, 1)) return true;
	}
	return false;
}

/* ---- battery ---- */

bool plat_battery(int *pct, bool *charging)
{
	return battery_read("/sys/class/power_supply/axp2202-battery", pct, charging);
}
