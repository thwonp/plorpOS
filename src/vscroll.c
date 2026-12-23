/* SPDX-License-Identifier: MIT */
/* See vscroll.h. The constants are Android's: OverScroller, ViewConfiguration
 * and VelocityTracker's lsq2. */
#include "vscroll.h"

#include <math.h>
#include <string.h>

#define FRICTION     0.015
#define DECEL        2.358201815        /* ln 0.78 / ln 0.9 */
#define INFLEXION    0.35
#define P1           (0.5 * INFLEXION)
#define P2           (1.0 - (1.0 - INFLEXION))
#define FLING_MIN    0.05f              /* dp/ms */
#define FLING_MAX    8.0f
#define HORIZON_MS   100
#define STOPPED_MS   40

void vs_track_add(vs_track *k, unsigned t, float y)
{
	int cap = (int)(sizeof k->p / sizeof k->p[0]);

	if (k->n && t - k->p[k->n - 1].t > STOPPED_MS) k->n = 0;
	if (k->n && k->p[k->n - 1].t == t) k->n--;       /* the later of one moment */
	if (k->n == cap) memmove(k->p, k->p + 1, (size_t)--k->n * sizeof k->p[0]);
	k->p[k->n].t = t;
	k->p[k->n++].y = y;
}

float vs_track_speed(const vs_track *k, unsigned now)
{
	double sx = 0, sx2 = 0, sx3 = 0, sx4 = 0, sy = 0, sxy = 0, sx2y = 0, d, line;
	int i, m = 0;

	if (k->n < 2 || now - k->p[k->n - 1].t > STOPPED_MS) return 0;
	for (i = k->n - 1; i >= 0; i--, m++) {
		double x = -(double)(k->p[k->n - 1].t - k->p[i].t), y = k->p[i].y - k->p[k->n - 1].y;

		if (x < -HORIZON_MS) break;
		sx += x; sx2 += x * x; sx3 += x * x * x; sx4 += x * x * x * x;
		sy += y; sxy += x * y; sx2y += x * x * y;
	}
	if (m < 2) return 0;
	d = sx2 - sx * sx / m;
	line = d > 0 ? (sxy - sx * sy / m) / d : 0;
	if (m > 2) {
		double sxx = sx2 - sx * sx / m, scxy = sxy - sx * sy / m, sxx2 = sx3 - sx * sx2 / m;
		double sx2_y = sx2y - sx2 * sy / m, sx2x2 = sx4 - sx2 * sx2 / m;

		d = sxx * sx2x2 - sxx2 * sxx2;
		if (fabs(d) > 1e-6) {
			double v = (scxy * sx2x2 - sx2_y * sxx2) / d;

			/* The curve's end may point back where a finger only slowed down. */
			return (float)(v * line < 0 ? line : v);
		}
	}
	return (float)line;
}

static double coeff(float density) { return 9.80665 * 39.37 * density * 160.0 * 0.84; }
static double decel(float v, float density)
{
	return log(INFLEXION * fabs(v) * 1000.0 / (FRICTION * coeff(density)));
}

float vs_fling_px(float v, float density)
{
	return v == 0 ? 0 : (float)(FRICTION * coeff(density) * exp(DECEL / (DECEL - 1.0) * decel(v, density)));
}

float vs_fling_ms(float v, float density)
{
	return v == 0 ? 0 : (float)(1000.0 * exp(decel(v, density) / (DECEL - 1.0)));
}

float vs_spline(float at)
{
	double lo = 0, hi = 1, x = 0.5;
	int i;

	if (at <= 0) return 0;
	if (at >= 1) return 1;
	for (i = 0; i < 24; i++) {
		x = (lo + hi) / 2;
		if (3 * x * (1 - x) * ((1 - x) * P1 + x * P2) + x * x * x > at) hi = x; else lo = x;
	}
	return (float)(3 * x * (1 - x) * ((1 - x) * 0.5 + x) + x * x * x);
}

bool vs_step(vscroll *s, const vs_touch *t, unsigned now, float density, float content, float view)
{
	float was = s->off, most = content > view ? content - view : 0;

	if (t->touched || t->down) s->flinging = false;
	if (t->drag || t->up) {
		if (!s->dragging) s->seen = 0;
		s->dragging = true;
		s->off -= t->y - s->seen;      /* back from an end at once, as Android */
		s->seen = t->y;
	}
	if (!t->drag) s->dragging = false;
	if (t->up && fabsf(t->v) >= FLING_MIN * density) {
		float v = -t->v, top = FLING_MAX * density;

		v = v > top ? top : v < -top ? -top : v;
		s->flinging = true;
		s->from = s->off;
		s->dist = copysignf(vs_fling_px(v, density), v);
		s->ms = vs_fling_ms(v, density);
		s->t0 = now;
	}
	if (s->flinging) {
		float x = (float)(now - s->t0) / s->ms;

		s->off = s->from + s->dist * vs_spline(x);
		if (x >= 1 || (s->dist < 0 ? s->off <= 0 : s->off >= most)) s->flinging = false;
	}
	if (s->off > most) s->off = most;
	if (s->off < 0) s->off = 0;
	return s->off != was;
}
