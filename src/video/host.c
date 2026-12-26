/* SPDX-License-Identifier: MIT */
/* The desktop build's pad and screen, make -f mk/native.mk video: a script of
 * presses and screenshots in place of a device's buttons.
 *
 *   VIDEO_KEYS=FILE   lines of "MS down|up|tap|shot NAME", MS from the start
 *   VIDEO_SIZE=WxH    the window
 *   VIDEO_AUDIO=FILE  what plat_child_audio would write
 *   VIDEO_AO=null     mpv's output
 *   VIDEO_FONTS=DIR   res/fonts
 *
 * With no script the keyboard drives it: arrows, Return A, Backspace B, x, y,
 * m Menu, s Start, [ L1, ] R1. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <SDL.h>
#include <SDL_opengles2.h>

#include "../platform.h"
#include "host.h"

static const struct { const char *name; in_button b; SDL_Scancode key; } keys[] = {
	{ "LEFT", IN_LEFT, SDL_SCANCODE_LEFT }, { "RIGHT", IN_RIGHT, SDL_SCANCODE_RIGHT },
	{ "UP", IN_UP, SDL_SCANCODE_UP }, { "DOWN", IN_DOWN, SDL_SCANCODE_DOWN },
	{ "A", IN_ACCEPT, SDL_SCANCODE_RETURN }, { "B", IN_BACK, SDL_SCANCODE_BACKSPACE },
	{ "X", IN_X, SDL_SCANCODE_X }, { "Y", IN_Y, SDL_SCANCODE_Y },
	{ "L1", IN_L1, SDL_SCANCODE_LEFTBRACKET }, { "R1", IN_R1, SDL_SCANCODE_RIGHTBRACKET },
	{ "START", IN_START, SDL_SCANCODE_S }, { "MENU", IN_MENU, SDL_SCANCODE_M },
};
#define NKEYS ((int)(sizeof keys / sizeof keys[0]))

static struct { unsigned at; char what[8], arg[200]; } step[256];
static int nstep, at_step;
static bool script[NKEYS];
static int tap_up[NKEYS];
static char shot[200];
static Uint32 t0;

bool plat_pad_init(void)
{
	const char *path = getenv("VIDEO_KEYS");
	FILE *f = path ? fopen(path, "r") : NULL;

	t0 = SDL_GetTicks();
	while (f && nstep < 256 &&
	       fscanf(f, "%u %7s %199s", &step[nstep].at, step[nstep].what, step[nstep].arg) == 3) nstep++;
	if (f) fclose(f);
	return true;
}

void plat_input_flush(void) { }

void plat_pad_poll(in_state *st)
{
	const Uint8 *kb = SDL_GetKeyboardState(NULL);

	memset(st->pressed, 0, sizeof st->pressed);
	for (int i = 0; i < NKEYS; i++) if (tap_up[i] && !--tap_up[i]) script[i] = false;
	/* One a poll, so two steps of one moment stay in order. */
	if (at_step < nstep && SDL_GetTicks() - t0 >= step[at_step].at) {
		for (int i = 0; i < NKEYS; i++)
			if (!strcmp(keys[i].name, step[at_step].arg)) {
				script[i] = strcmp(step[at_step].what, "up") != 0;
				if (!strcmp(step[at_step].what, "tap")) tap_up[i] = 3;
			}
		if (!strcmp(step[at_step].what, "shot")) snprintf(shot, sizeof shot, "%s", step[at_step].arg);
		at_step++;
	}
	for (int i = 0; i < NKEYS; i++) {
		bool d = script[i] || kb[keys[i].key];

		if (d && !st->down[keys[i].b]) st->pressed[keys[i].b] = true;
		st->down[keys[i].b] = d;
	}
}

void host_size(int *w, int *h)
{
	const char *e = getenv("VIDEO_SIZE");

	if (e) sscanf(e, "%dx%d", w, h);
}

static void take(int w, int h)
{
	typedef void (*read_fn)(int, int, int, int, unsigned, unsigned, void *);
	static unsigned char *px;       /* the last frame, for a shot between frames */
	static int pw, ph;
	read_fn rd = (read_fn)SDL_GL_GetProcAddress("glReadPixels");
	FILE *f;

	if (w > 0) {
		if (pw != w || ph != h) { px = realloc(px, (size_t)w * h * 4); pw = w; ph = h; }
		if (!px || !rd) return;
		rd(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, px);
	}
	if (!shot[0] || !px || !(f = fopen(shot, "wb"))) return;
	fprintf(f, "P6\n%d %d\n255\n", pw, ph);
	for (int y = ph - 1; y >= 0; y--)
		for (int x = 0; x < pw; x++) fwrite(px + ((size_t)y * pw + x) * 4, 1, 3, f);
	fclose(f);
	shot[0] = '\0';
}

void host_frame(int w, int h) { take(w, h); }
void host_idle(int w, int h) { (void)w; (void)h; if (shot[0]) take(0, 0); }
