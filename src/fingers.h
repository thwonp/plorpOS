/* SPDX-License-Identifier: MIT */
/* Gestures of more than one finger: every finger followed from where it came
 * down. Positions in pixels, `side` the screen's short side. */
#ifndef FINGERS_H
#define FINGERS_H
#include <math.h>
#include <stdbool.h>
#include <string.h>

#define FINGERS_TAP_MS   500       /* a tap: all down and up again within this ... */
#define FINGERS_TAP_SLOP 0.06f     /* ... and none went farther, of `side` */

#define FINGERS_PINCH    0.15f     /* two fingers closer, or apart, by this much of `side` ... */
#define FINGERS_LEFT     0.70f     /* ... and the shorter way at most this part of the longer */

typedef enum { FINGER_DOWN, FINGER_MOVE, FINGER_UP } finger_ev;
typedef enum { FINGERS_NONE, FINGERS_IN, FINGERS_OUT, FINGERS_THREE } fingers_did;
typedef struct {
	struct { bool down; long long id; float x0, y0, x, y; } f[5];
	int  n, most;
	float apart;                   /* the two, when the second came down */
	bool strayed, done;
} fingers;

static inline float fingers_apart(const fingers *m)
{
	int a = -1;

	for (int i = 0; i < 5; i++) {
		if (!m->f[i].down) continue;
		if (a >= 0) return hypotf(m->f[a].x - m->f[i].x, m->f[a].y - m->f[i].y);
		a = i;
	}
	return 0;
}

/* FINGERS_IN or _OUT once a touch, the moment two fingers have pinched together
 * or spread; never where a third came down. */
static inline fingers_did fingers_step(fingers *m, finger_ev ev, long long id, float x, float y, float side)
{
	int i;

	for (i = 0; i < 5 && !(m->f[i].down && m->f[i].id == id); i++) { }
	if (ev == FINGER_DOWN) {
		if (i == 5) for (i = 0; i < 5 && m->f[i].down; i++) { }
		if (i == 5) return FINGERS_NONE;
		if (!m->n) memset(m, 0, sizeof *m);
		if (!m->f[i].down) m->n++;
		m->f[i].down = true;
		m->f[i].id = id;
		m->f[i].x0 = m->f[i].x = x;
		m->f[i].y0 = m->f[i].y = y;
		if (m->n > m->most) m->most = m->n;
		if (m->n == 2) m->apart = fingers_apart(m);
		return FINGERS_NONE;
	}
	if (i == 5) return FINGERS_NONE;                    /* came down before we looked */
	m->f[i].x = x;
	m->f[i].y = y;
	if (hypotf(x - m->f[i].x0, y - m->f[i].y0) > FINGERS_TAP_SLOP * side) m->strayed = true;
	if (ev == FINGER_UP) { m->f[i].down = false; m->n--; }
	else if (!m->done && m->n == 2 && m->most == 2) {
		float d = fingers_apart(m);

		if (m->apart - d >= FINGERS_PINCH * side && d <= FINGERS_LEFT * m->apart) { m->done = true; return FINGERS_IN; }
		if (d - m->apart >= FINGERS_PINCH * side && m->apart <= FINGERS_LEFT * d) { m->done = true; return FINGERS_OUT; }
	}
	return FINGERS_NONE;
}

#ifdef __linux__
#include <linux/input.h>
#ifndef input_event_sec
#define input_event_sec  time.tv_sec
#define input_event_usec time.tv_usec
#endif
/* The same from a panel's own reports (type B slots), over a game. */
typedef struct {
	fingers m;
	int  slot;
	long long t0;                  /* ms, when the first of them came down */
	struct { int x, y; bool on, was, moved; } s[5];
} fingers_raw;

static inline fingers_did fingers_read(fingers_raw *r, const struct input_event *ev, float side)
{
	fingers_did did = FINGERS_NONE, d;

	if (ev->type == EV_SYN && ev->code == SYN_DROPPED) {
		/* Reports lost while nobody read: a finger long gone would stay down.
		 * The slot is named only when it changes, and one finger is slot 0. */
		memset(r, 0, sizeof *r);
	} else if (ev->type == EV_ABS && ev->code == ABS_MT_SLOT) r->slot = ev->value;
	else if (ev->type == EV_ABS && r->slot >= 0 && r->slot < 5) {
		if (ev->code == ABS_MT_TRACKING_ID) r->s[r->slot].on = ev->value >= 0;
		else if (ev->code == ABS_MT_POSITION_X) { r->s[r->slot].x = ev->value; r->s[r->slot].moved = true; }
		else if (ev->code == ABS_MT_POSITION_Y) { r->s[r->slot].y = ev->value; r->s[r->slot].moved = true; }
	} else if (ev->type == EV_SYN && ev->code == SYN_REPORT)
		for (int i = 0; i < 5; i++) {
			if (!r->s[i].on && !r->s[i].was) continue;
			if (r->s[i].on != r->s[i].was || r->s[i].moved) {
				if (r->s[i].on && !r->s[i].was && !r->m.n)
					r->t0 = (long long)ev->input_event_sec * 1000 + ev->input_event_usec / 1000;
				d = fingers_step(&r->m, !r->s[i].on ? FINGER_UP : !r->s[i].was ? FINGER_DOWN : FINGER_MOVE,
				                 i, r->s[i].x, r->s[i].y, side);
				if (d != FINGERS_NONE) did = d;
			}
			r->s[i].was = r->s[i].on;
			r->s[i].moved = false;
		}
	/* A quick tap of three, once all are up: MENU, as on the shelf. */
	if (ev->type == EV_SYN && ev->code == SYN_REPORT && !r->m.n && r->m.most >= 3 && !r->m.done && !r->m.strayed &&
	    (long long)ev->input_event_sec * 1000 + ev->input_event_usec / 1000 - r->t0 <= FINGERS_TAP_MS) {
		r->m.done = true;
		did = FINGERS_THREE;
	}
	return did;
}
#endif
#endif
