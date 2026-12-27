/* SPDX-License-Identifier: MIT */
/* The wait between a cable going into the headphone jack and the system saying
 * so (plorpos-lxzb.56). On the Bricks, Zeros and H700s the headphones play from
 * the first contact, at the speaker's level, and the jack's event comes up to
 * 0.4 s later. The hardware shows the plug sooner: the port turns the sound
 * down on that, and whoever holds the level - launcher or Diatom - puts it at
 * the headphones' own when the event comes. */
#ifndef JACKWATCH_H
#define JACKWATCH_H

#include <stdbool.h>

typedef enum {
	JW_NONE,
	JW_QUIET,        /* a cable goes in: turn it down */
	JW_BACK          /* it was nothing: put it back */
} jw_do;

typedef struct {
	bool     plugged;    /* what the system said last time */
	bool     waiting;    /* turned down, no word from the system yet */
	unsigned since;
} jackwatch;

/* edge: the hardware saw something move since the last look; plugged: what the
 * system says; hold_ms: when it would have said so by. An edge with the cable
 * in is it coming out, or a button on it. */
static inline jw_do jw_step(jackwatch *w, bool edge, bool plugged, unsigned now, unsigned hold_ms)
{
	bool was = w->plugged;

	w->plugged = plugged;
	if (plugged) {
		w->waiting = false;
	} else if (w->waiting) {
		if (now - w->since < hold_ms) return JW_NONE;
		w->waiting = false;
		return JW_BACK;
	} else if (edge && !was) {
		w->waiting = true;
		w->since = now;
		return JW_QUIET;
	}
	return JW_NONE;
}

#endif
