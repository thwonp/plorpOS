/* SPDX-License-Identifier: MIT */
/* A swipe in from an edge of the RG DS's secondary (platform_gkd.c edge_watch,
 * plorpos-rgds.33.4, plorpos-b94k.40), in panel pixels. The player has the same
 * for its own window there (video/session.c vp_finger_). */
#ifndef EDGE_H
#define EDGE_H
#include <math.h>
#include <stdbool.h>

#define EDGE_BAND_PX 32   /* GESTURE_BAND_PX, as the primary's: the footers' hints stay tappable */
#define EDGE_IN_PX   60
#define EDGE_TAP_PX  20

enum { EDGE_NONE = 0, EDGE_TOP = 1, EDGE_BOTTOM = -1, EDGE_RIGHT = 2 };
typedef struct { int from; bool fired; float x0, y0, far; } edge_finger;

/* A finger came down: whether it is a swipe's, not the page's. Top and bottom
 * have the corners. right: that edge is one too. */
static inline bool edge_down(edge_finger *f, float x, float y, int w, int h, bool right)
{
	f->from = y < EDGE_BAND_PX ? EDGE_TOP : y > h - EDGE_BAND_PX ? EDGE_BOTTOM :
	          right && x > w - EDGE_BAND_PX ? EDGE_RIGHT : EDGE_NONE;
	f->x0 = x;
	f->y0 = y;
	f->fired = false;
	f->far = 0;
	return f->from != EDGE_NONE;
}

/* It moved, or went up: its edge, once, when it has come far enough in. */
static inline int edge_moved(edge_finger *f, float x, float y)
{
	float in = f->from == EDGE_RIGHT ? f->x0 - x : (y - f->y0) * f->from;

	f->far = fmaxf(f->far, fmaxf(fabsf(x - f->x0), fabsf(y - f->y0)));
	if (f->from == EDGE_NONE || f->fired || in < EDGE_IN_PX) return EDGE_NONE;
	f->fired = true;
	return f->from;
}

/* It went up (after edge_moved): whether it was a tap all along. */
static inline bool edge_tap(const edge_finger *f)
{
	return f->from != EDGE_NONE && !f->fired && f->far <= EDGE_TAP_PX;
}
#endif
