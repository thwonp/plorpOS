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

typedef enum { FINGER_DOWN, FINGER_MOVE, FINGER_UP } finger_ev;
typedef struct {
	struct { bool down; long long id; float x0, y0, x, y; } f[5];
	int  n;
	bool strayed;
} fingers;

static inline void fingers_step(fingers *m, finger_ev ev, long long id, float x, float y, float side)
{
	int i;

	for (i = 0; i < 5 && !(m->f[i].down && m->f[i].id == id); i++) { }
	if (ev == FINGER_DOWN) {
		if (i == 5) for (i = 0; i < 5 && m->f[i].down; i++) { }
		if (i == 5) return;
		if (!m->n) memset(m, 0, sizeof *m);
		if (!m->f[i].down) m->n++;
		m->f[i].down = true;
		m->f[i].id = id;
		m->f[i].x0 = m->f[i].x = x;
		m->f[i].y0 = m->f[i].y = y;
		return;
	}
	if (i == 5) return;                    /* came down before we looked */
	m->f[i].x = x;
	m->f[i].y = y;
	if (hypotf(x - m->f[i].x0, y - m->f[i].y0) > FINGERS_TAP_SLOP * side) m->strayed = true;
	if (ev == FINGER_UP) { m->f[i].down = false; m->n--; }
}
#endif
