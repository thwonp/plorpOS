/* SPDX-License-Identifier: MIT */
/* When a finger moved, on the sway ports (the RG Rotate and the RG DS). SDL 2
 * drops the time Wayland gives and stamps a finger event when it is pumped:
 * the reports that waited while a frame was drawn all get one time, and a
 * fling's speed (vscroll.h) was anybody's guess. So a wl_touch of our own
 * beside SDL's hears the same reports, first, and an event watch puts their
 * time on SDL's events. No Wayland headers: the RG DS's sysroot has none, and
 * these few calls of the client library are all it takes. */
#if defined(PLATFORM_ROTATE) || defined(PLATFORM_RGDS)
#include "platform_dev.h"
#include "touch.h"

#include <dlfcn.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#ifndef SDL_VIDEO_DRIVER_WAYLAND
#define SDL_VIDEO_DRIVER_WAYLAND 1
#endif
#include <SDL_syswm.h>

struct wl_proxy;
struct wl_interface;
static struct wl_proxy *(*send)(struct wl_proxy *, uint32_t op, const struct wl_interface *, uint32_t version, uint32_t flags, ...);
static int (*listen_to)(struct wl_proxy *, void (**)(void), void *);
static const struct wl_interface *i_registry, *i_seat, *i_touch;
static struct wl_proxy *touch_px;
static uint32_t at;             /* the last report's time; 0: none yet */

static void t_down(void *d, struct wl_proxy *p, uint32_t serial, uint32_t time, struct wl_proxy *surface, int32_t id, int32_t x, int32_t y)
{ (void)d; (void)p; (void)serial; (void)surface; (void)id; (void)x; (void)y; at = time; }
static void t_up(void *d, struct wl_proxy *p, uint32_t serial, uint32_t time, int32_t id)
{ (void)d; (void)p; (void)serial; (void)id; at = time; }
static void t_motion(void *d, struct wl_proxy *p, uint32_t time, int32_t id, int32_t x, int32_t y)
{ (void)d; (void)p; (void)id; (void)x; (void)y; at = time; }
static void t_none(void *d, struct wl_proxy *p) { (void)d; (void)p; }

/* wl_seat: capabilities (4 is touch), version 1 has no other event. */
static void s_caps(void *d, struct wl_proxy *seat, uint32_t caps)
{
	static void (*l[])(void) = { (void (*)(void))t_down, (void (*)(void))t_up, (void (*)(void))t_motion,
	                             (void (*)(void))t_none, (void (*)(void))t_none };   /* frame, cancel */

	(void)d;
	if (!(caps & 4) || touch_px) return;
	touch_px = send(seat, 2, i_touch, 1, 0, NULL);           /* get_touch */
	if (touch_px) listen_to(touch_px, l, NULL);
}

static void r_global(void *d, struct wl_proxy *reg, uint32_t name, const char *what, uint32_t version)
{
	static void (*l[])(void) = { (void (*)(void))s_caps };
	struct wl_proxy *seat;

	(void)d; (void)version;
	if (strcmp(what, "wl_seat") != 0) return;
	seat = send(reg, 0, i_seat, 1, 0, name, "wl_seat", 1u, NULL);   /* bind */
	if (seat) listen_to(seat, l, NULL);
}
static void r_gone(void *d, struct wl_proxy *reg, uint32_t name) { (void)d; (void)reg; (void)name; }

static int SDLCALL stamp(void *unused, SDL_Event *e)
{
	(void)unused;
	if (at && (e->type == SDL_FINGERDOWN || e->type == SDL_FINGERUP || e->type == SDL_FINGERMOTION))
		e->tfinger.timestamp = at;
	return 0;
}

/* After each SDL_CreateWindow of the main window: SDL's connection is new
 * then, and the old one's objects went with it. */
void touch_time_init(SDL_Window *win)
{
	static void (*l[])(void) = { (void (*)(void))r_global, (void (*)(void))r_gone };
	static void *lib;
	SDL_SysWMinfo wm;
	struct wl_proxy *reg;

	at = 0;
	touch_px = NULL;
	SDL_VERSION(&wm.version);
	if (!SDL_GetWindowWMInfo(win, &wm) || wm.subsystem != SDL_SYSWM_WAYLAND) return;
	if (!lib) {
		if (!(lib = dlopen("libwayland-client.so.0", RTLD_NOW))) return;
		*(void **)&send      = dlsym(lib, "wl_proxy_marshal_flags");
		*(void **)&listen_to = dlsym(lib, "wl_proxy_add_listener");
		i_registry = dlsym(lib, "wl_registry_interface");
		i_seat     = dlsym(lib, "wl_seat_interface");
		i_touch    = dlsym(lib, "wl_touch_interface");
		SDL_AddEventWatch(stamp, NULL);
	}
	if (!send || !listen_to || !i_registry || !i_seat || !i_touch) {
		fprintf(stderr, "touch: no Wayland touch times\n");
		return;
	}
	reg = send((struct wl_proxy *)wm.info.wl.display, 1, i_registry, 1, 0, NULL);   /* get_registry */
	if (reg) listen_to(reg, l, NULL);
}
#endif
