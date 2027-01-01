/* SPDX-License-Identifier: MIT */
/* The lists' touch scrolling (src/vscroll.c) against what Android does. */
#include "../src/vscroll.h"
#include "../src/fingers.h"
#include "../src/edge.h"

#include <math.h>
#include <stdio.h>

static int fails;
static void ok(int c, const char *what) { printf("%s %s\n", c ? "ok  " : "FAIL", what); fails += !c; }
static int near_(double a, double b, double e) { return fabs(a - b) <= e; }

#define VIEW 600.0f
#define LONG 20000.0f

/* OverScroller's own table: 100 samples by bisection, straight between them. */
static double table(double at)
{
	double p[101], x_min = 0;
	int i;

	for (i = 0; i < 100; i++) {
		double alpha = i / 100.0, hi = 1, x, c;

		for (;;) {
			double tx;
			x = x_min + (hi - x_min) / 2;
			c = 3 * x * (1 - x);
			tx = c * ((1 - x) * 0.175 + x * 0.35) + x * x * x;
			if (fabs(tx - alpha) < 1e-5) break;
			if (tx > alpha) hi = x; else x_min = x;
		}
		p[i] = c * ((1 - x) * 0.5 + x) + x * x * x;
	}
	p[100] = 1;
	i = (int)(at * 100);
	return i >= 100 ? 1 : p[i] + (at * 100 - i) * (p[i + 1] - p[i]);
}

#ifdef __linux__
/* A pinch as a panel reports it: the slot is named only when it changes. */
static fingers_did pinch(fingers_raw *r)
{
	static int id;
	fingers_did did = FINGERS_NONE, d;
#define EV(t, c, v) do { d = fingers_read(r, &(struct input_event){ .type = t, .code = c, .value = v }, 480); if (d) did = d; } while (0)
	EV(EV_ABS, ABS_MT_TRACKING_ID, ++id); EV(EV_ABS, ABS_MT_POSITION_X, 100); EV(EV_ABS, ABS_MT_POSITION_Y, 200); EV(EV_SYN, SYN_REPORT, 0);
	EV(EV_ABS, ABS_MT_SLOT, 1);
	EV(EV_ABS, ABS_MT_TRACKING_ID, ++id); EV(EV_ABS, ABS_MT_POSITION_X, 400); EV(EV_ABS, ABS_MT_POSITION_Y, 200); EV(EV_SYN, SYN_REPORT, 0);
	for (int x = 380; x >= 180; x -= 20) { EV(EV_ABS, ABS_MT_POSITION_X, x); EV(EV_SYN, SYN_REPORT, 0); }
	EV(EV_ABS, ABS_MT_TRACKING_ID, -1); EV(EV_SYN, SYN_REPORT, 0);
	EV(EV_ABS, ABS_MT_SLOT, 0);
	EV(EV_ABS, ABS_MT_TRACKING_ID, -1); EV(EV_SYN, SYN_REPORT, 0);
#undef EV
	return did;
}

/* `n` fingers down one report apart, the first then moved `move` px, and all
 * up `ms` after the first came down. How many FINGERS_THREE that made. */
static int taps(int n, int ms, int move)
{
	fingers_raw r = { 0 };
	int got = 0;
#define EV(at, t, c, v) got += fingers_read(&r, &(struct input_event){ .input_event_sec = (at) / 1000, .input_event_usec = (at) % 1000 * 1000, \
	.type = t, .code = c, .value = v }, 480) == FINGERS_THREE
	for (int i = 0; i < n; i++) {
		EV(900, EV_ABS, ABS_MT_SLOT, i); EV(900, EV_ABS, ABS_MT_TRACKING_ID, 10 + i);
		EV(900, EV_ABS, ABS_MT_POSITION_X, 100 + 90 * i); EV(900, EV_ABS, ABS_MT_POSITION_Y, 200); EV(900, EV_SYN, SYN_REPORT, 0);
	}
	if (move) { EV(900, EV_ABS, ABS_MT_SLOT, 0); EV(900, EV_ABS, ABS_MT_POSITION_Y, 200 + move); EV(900, EV_SYN, SYN_REPORT, 0); }
	for (int i = 0; i < n; i++) {
		EV(900 + ms, EV_ABS, ABS_MT_SLOT, i); EV(900 + ms, EV_ABS, ABS_MT_TRACKING_ID, -1); EV(900 + ms, EV_SYN, SYN_REPORT, 0);
	}
	EV(900 + ms, EV_SYN, SYN_REPORT, 0);
#undef EV
	return got;
}
#endif

int main(void)
{
	vs_touch none = { 0 };
	vscroll s = { 0 };
	vs_track k = { 0 };
	unsigned t;
	float off, last;
	int i, good;

	/* Follow: pixel for pixel, both ways, and at an end no way back to make up. */
	for (good = 1, i = 1; i <= 300; i++) {
		vs_step(&s, &(vs_touch){ .down = true, .drag = true, .y = (float)-i, .touched = i == 1 }, (unsigned)i, 1.5f, LONG, VIEW);
		good &= s.off == (float)i;
	}
	ok(good, "the content follows the finger 1:1");
	vs_step(&s, &(vs_touch){ .down = true, .drag = true, .y = 100 }, 301, 1.5f, LONG, VIEW);
	ok(s.off == 0, "it stops at the top");
	vs_step(&s, &(vs_touch){ .down = true, .drag = true, .y = 90 }, 302, 1.5f, LONG, VIEW);
	ok(s.off == 10, "and turns with the finger there at once");
	vs_step(&s, &none, 303, 1.5f, LONG, VIEW);
	ok(!s.dragging && !s.flinging && s.off == 10, "a touch taken away ends the drag: no fling");
	vs_step(&s, &(vs_touch){ .up = true, .y = -5, .v = 0.01f }, 304, 1.5f, LONG, VIEW);
	ok(!s.flinging && s.off == 15, "lifted slowly: no fling");
	vs_step(&s, &(vs_touch){ .down = true, .drag = true, .y = 0 }, 305, 1.5f, LONG, VIEW);
	ok(s.off == 15, "a new drag starts where the content is");

	/* Fling. 3 px/ms at 240 dpi, worked by hand from OverScroller:
	 * l = ln(.35*3000/(.015*9.80665*39.37*240*.84)), 1000 e^(l/1.3582), ... */
	{
		double c = 9.80665 * 39.37 * 240 * 0.84, l = log(0.35 * 3000 / (0.015 * c));

		ok(near_(vs_fling_px(3, 1.5f), 0.015 * c * exp(2.358201815 / 1.358201815 * l), 0.1), "a fling's way is OverScroller's");
		ok(near_(vs_fling_ms(3, 1.5f), 1000 * exp(l / 1.358201815), 0.1), "and its time");
		printf("     3 px/ms at 240 dpi: %.0f px in %.0f ms\n", vs_fling_px(3, 1.5f), vs_fling_ms(3, 1.5f));
	}
	for (good = 1, i = 0; i <= 1000; i++) good &= near_(vs_spline(i / 1000.0f), table(i / 1000.0), 0.001);
	ok(good, "and its curve, within a thousandth");
	s = (vscroll){ .off = 1000 };
	vs_step(&s, &(vs_touch){ .up = true, .v = -3 }, 5000, 1.5f, LONG, VIEW);
	for (good = 1, last = s.off, t = 5016; s.flinging && t < 20000; t += 16) {
		vs_step(&s, &none, t, 1.5f, LONG, VIEW);
		good &= s.off >= last;
		last = s.off;
	}
	ok(good && near_(s.off, 1000 + vs_fling_px(3, 1.5f), 0.5), "it runs that far, never back");

	/* Catch, ends, shrink. */
	s = (vscroll){ .off = 1000 };
	vs_step(&s, &(vs_touch){ .up = true, .v = -3 }, 0, 1.5f, LONG, VIEW);
	vs_step(&s, &none, 200, 1.5f, LONG, VIEW);
	off = s.off;
	vs_step(&s, &(vs_touch){ .touched = true }, 216, 1.5f, LONG, VIEW);
	ok(off > 1000 && s.off == off && !s.flinging, "a touch stops it where it is, however short");
	vs_step(&s, &(vs_touch){ .up = true, .v = -12 }, 300, 1.5f, 3000, VIEW);
	for (t = 316; s.flinging && t < 20000; t += 16) vs_step(&s, &none, t, 1.5f, 3000, VIEW);
	ok(s.off == 2400 && t < 2000, "a fling ends at the last row");
	vs_step(&s, &none, t, 1.5f, 1000, VIEW);
	ok(s.off == 400, "a shorter list keeps the offset inside");
	vs_step(&s, &none, t, 1.5f, 300, VIEW);
	ok(s.off == 0, "one that fits is at its top");

	/* Speed. */
	for (i = 0; i <= 10; i++) vs_track_add(&k, (unsigned)(i * 16), i * 16 * -2.0f);
	ok(near_(vs_track_speed(&k, 165), -2, 0.001), "speed: a steady finger");
	ok(vs_track_speed(&k, 250) == 0, "none once it rested");
	k.n = 0;
	for (i = 0; i <= 40; i++) vs_track_add(&k, (unsigned)(i * 4), 0.01f * (i * 4) * (i * 4));
	ok(near_(vs_track_speed(&k, 160), 3.2, 0.01), "and of one speeding up, its last");
	/* 60 px, then nearly none: slower at the lift, never backwards. */
	k.n = 0;
	{
		static const float Y[] = { 0, -60, -120, -170, -200, -212, -214 };

		for (i = 0; i < 7; i++) vs_track_add(&k, (unsigned)(i * 16), Y[i]);
		ok(vs_track_speed(&k, 96) <= 0, "one that slowed down does not turn round");
	}
	k.n = 0;
	vs_track_add(&k, 10, 5);
	ok(vs_track_speed(&k, 10) == 0, "one place is no speed");

#ifdef __linux__
	{
		fingers_raw r = { 0 };

		ok(pinch(&r) == FINGERS_IN, "a pinch over a game");
		fingers_read(&r, &(struct input_event){ .type = EV_SYN, .code = SYN_DROPPED }, 480);
		ok(pinch(&r) == FINGERS_IN, "and the first one after reports were lost");
	}
	ok(taps(3, 150, 0) == 1, "a three-finger tap over a game, once");
	ok(!taps(2, 150, 0), "two are no such tap");
	ok(!taps(3, 700, 0), "nor three held");
	ok(!taps(3, 150, 100), "nor three with one that moved");
#endif
	/* The RG DS's secondary, 640x480: swipes in from its edges (plorpos-b94k.40). */
	{
		edge_finger f;

		ok(edge_down(&f, 620, 240, 640, 480, true) && edge_moved(&f, 570, 240) == EDGE_NONE &&
		   edge_moved(&f, 560, 240) == EDGE_RIGHT && edge_moved(&f, 300, 240) == EDGE_NONE, "in from the right, once, 60 px in");
		ok(!edge_down(&f, 620, 240, 640, 480, false) && edge_moved(&f, 300, 240) == EDGE_NONE, "with the row off it is the page's");
		ok(!edge_down(&f, 600, 240, 640, 480, true) && edge_moved(&f, 300, 240) == EDGE_NONE, "Details' page swipe from elsewhere is its own");
		ok(edge_down(&f, 630, 470, 640, 480, true) && edge_moved(&f, 500, 470) == EDGE_NONE && edge_moved(&f, 630, 400) == EDGE_BOTTOM,
		   "a corner is the bottom's");
		ok(edge_down(&f, 630, 5, 640, 480, true) && edge_moved(&f, 630, 70) == EDGE_TOP, "or the top's");
		ok(!edge_down(&f, 5, 240, 640, 480, true), "the left edge is nobody's here");
		edge_down(&f, 420, 455, 640, 480, false);
		ok(edge_moved(&f, 424, 450) == EDGE_NONE && edge_tap(&f), "a tap on a tab in the bottom band is one");
		edge_down(&f, 420, 455, 640, 480, false);
		edge_moved(&f, 420, 415);
		ok(!edge_tap(&f), "a swipe that turned back is not");
	}
	printf(fails ? "%d FAILED\n" : "vscroll: all as Android's\n", fails);
	return fails != 0;
}
