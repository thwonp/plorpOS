/* SPDX-License-Identifier: MIT */
/* The touch engine (touch.c): gestures become the buttons every screen
 * answers - tap, drag and flick, edge swipes, long press, two- and
 * three-finger taps - and the free drag lists and the switcher read.
 * w, h: the panel the finger is on, in pixels. */
#ifndef TORTOS_TOUCH_H
#define TORTOS_TOUCH_H

#include <SDL.h>
#include "platform.h"
#include "vscroll.h"

void touch_event(const SDL_Event *e, float w, float h);
void touch_poll(in_state *st);
/* The Y now pressed is a long press's, not the button's: asked once per Y,
 * by a screen where the two differ (plorpos-5eq.19). */
bool touch_long_take(void);
/* Two fingers spread apart (Android), once: it closes the switcher. */
bool touch_spread_take(void);
#ifdef UI_VSCROLL
/* One finger, where it came down and is, or last was, in layout units: 1 down,
 * 0 lifted, -1 not to go by (a second one joined, or Android took it). */
int touch_one(int *x0, int *y0, int *x);
/* A list's drag (vscroll.h), asked for around its own poll: past the slop the
 * axis is locked, up and down move the list and are no steps. TOUCH_STEPS:
 * sideways steps as ever (a menu row's value). TOUCH_STILL: the list fits, a
 * drag along it is nothing. `moving`: it is under way, so a touch stops it and
 * drags from there, no slop, no tap. */
enum { TOUCH_LIST = 1, TOUCH_STEPS = 2, TOUCH_STILL = 4 };
void touch_scroll(int how, bool moving);
void touch_scroll_get(vs_touch *t);
#endif
void touch_reset(void);     /* a flush: all but the screen's free-drag ask */
/* Any finger at all - a drag too - is somebody using it: the idle clock asks
 * whether this count moved (plorpos-rgds.42). touch_note counts one. */
void touch_note(void);
unsigned touch_activity(void);

#endif
