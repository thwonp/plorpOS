/* SPDX-License-Identifier: MIT */
/* A list that follows the finger as an Android app's does: the offset, the
 * finger's speed and the fling. No SDL and no clock of its own (ADR-0001);
 * tools/vscroll-check.c holds it to Android's numbers. */
#ifndef TORTOS_VSCROLL_H
#define TORTOS_VSCROLL_H

#include <stdbool.h>

/* The one switch: lists scroll by touch, the view apart from the focus. Where
 * it is off, every list and the touch engine are as they were. */
#if defined(PLATFORM_ROTATE) || defined(PLATFORM_RGDS) || defined(PLATFORM_ZERO40) || defined(PLATFORM_ANDROID)
#define UI_VSCROLL 1
#endif

#define VS_SLOP_DP 8.0f     /* ViewConfiguration's touch slop */

/* The finger's last positions, and its speed as VelocityTracker has it: a
 * parabola through the last 100 ms, none once it rested 40. */
typedef struct { struct { unsigned t; float y; } p[20]; int n; } vs_track;
void  vs_track_add(vs_track *k, unsigned t, float y);
float vs_track_speed(const vs_track *k, unsigned now);     /* px/ms */

/* What a poll says of the finger, in panel pixels. */
typedef struct {
	bool  touched;          /* one came down since the last poll */
	bool  down;             /* one is on the glass */
	bool  drag;             /* it moves the list */
	bool  up;               /* it did, and lifted (once) */
	float y, v;             /* how far it moved the list; px/ms as it lifted */
} vs_touch;

typedef struct {
	float    off;           /* content px above the viewport's top */
	bool     dragging, flinging;
	float    seen;          /* the drag's last y */
	float    from, dist, ms;   /* a fling: where it began, its way, its time */
	unsigned t0;
} vscroll;

/* One poll. Heights in panel pixels; density: 1 is 160 dpi. True when the
 * offset moved. The offset is always inside the content, which may shrink. */
bool  vs_step(vscroll *s, const vs_touch *t, unsigned now, float density, float content, float view);

/* OverScroller's fling at v px/ms: how far and how long, and the part of the
 * way done at part x of the time. */
float vs_fling_px(float v, float density);
float vs_fling_ms(float v, float density);
float vs_spline(float x);

#endif
