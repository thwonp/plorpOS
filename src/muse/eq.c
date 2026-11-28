/* SPDX-License-Identifier: MIT */
/* Muse's parametric EQ (plorpos-3rzo). See eq.h. */
#include "eq.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

enum { T_PK, T_LS, T_HS, T_LP, T_HP };

/* RBJ's Audio EQ Cookbook, normalised by a0. */
static int design(eq_band *b, int type, double fc, double gain, double q, double rate)
{
	double A = pow(10.0, gain / 40.0), w = 2 * M_PI * fc / rate;
	double c = cos(w), al = sin(w) / (2 * q), sa = 2 * sqrt(A) * al;
	double b0, b1, b2, a0, a1, a2;

	if (fc <= 0 || fc >= rate / 2 || q <= 0) return 0;
	switch (type) {
	case T_PK:
		b0 = 1 + al * A; b1 = -2 * c; b2 = 1 - al * A;
		a0 = 1 + al / A; a1 = -2 * c; a2 = 1 - al / A;
		break;
	case T_LS:
		b0 = A * ((A + 1) - (A - 1) * c + sa); b1 = 2 * A * ((A - 1) - (A + 1) * c);
		b2 = A * ((A + 1) - (A - 1) * c - sa);
		a0 = (A + 1) + (A - 1) * c + sa; a1 = -2 * ((A - 1) + (A + 1) * c);
		a2 = (A + 1) + (A - 1) * c - sa;
		break;
	case T_HS:
		b0 = A * ((A + 1) + (A - 1) * c + sa); b1 = -2 * A * ((A - 1) + (A + 1) * c);
		b2 = A * ((A + 1) + (A - 1) * c - sa);
		a0 = (A + 1) - (A - 1) * c + sa; a1 = 2 * ((A - 1) - (A + 1) * c);
		a2 = (A + 1) - (A - 1) * c - sa;
		break;
	case T_LP:
		b0 = (1 - c) / 2; b1 = 1 - c; b2 = (1 - c) / 2;
		a0 = 1 + al; a1 = -2 * c; a2 = 1 - al;
		break;
	default:   /* T_HP */
		b0 = (1 + c) / 2; b1 = -(1 + c); b2 = (1 + c) / 2;
		a0 = 1 + al; a1 = -2 * c; a2 = 1 - al;
		break;
	}
	b->b0 = (float)(b0 / a0); b->b1 = (float)(b1 / a0); b->b2 = (float)(b2 / a0);
	b->a1 = (float)(a1 / a0); b->a2 = (float)(a2 / a0);
	return 1;
}

/* The number after `key` on the line ("Fc", "Gain", "Q"), or `def`. */
static double after(const char *line, const char *key, double def)
{
	const char *p = line;
	size_t k = strlen(key);

	while ((p = strcasestr(p, key))) {
		char *end;
		double v;

		if ((p == line || p[-1] == ' ' || p[-1] == '\t') && (p[k] == ' ' || p[k] == '\t')) {
			v = strtod(p + k, &end);
			if (end != p + k) return v;
		}
		p += k;
	}
	return def;
}

static int type_of(const char *w)
{
	static const struct { const char *name; int t; } T[] = {
		{ "PK", T_PK }, { "PEQ", T_PK }, { "LS", T_LS }, { "LSC", T_LS }, { "HS", T_HS },
		{ "HSC", T_HS }, { "LP", T_LP }, { "LPQ", T_LP }, { "HP", T_HP }, { "HPQ", T_HP },
	};
	size_t i;

	for (i = 0; i < sizeof T / sizeof T[0]; i++)
		if (!strcasecmp(w, T[i].name)) return T[i].t;
	return -1;
}

int eq_parse(const char *text, double rate, eq *e)
{
	const char *p = text;
	int seen = 0;

	memset(e, 0, sizeof *e);
	e->pre = 1.0f;
	if (!strncmp(p, "\xEF\xBB\xBF", 3)) p += 3;     /* a BOM from Windows editors */
	while (*p) {
		char line[256], w1[16] = "", w2[16] = "";
		size_t len = strcspn(p, "\r\n");

		if (len >= sizeof line) len = sizeof line - 1;
		memcpy(line, p, len);
		line[len] = '\0';
		p += strcspn(p, "\r\n");
		p += strspn(p, "\r\n");
		if (!strncasecmp(line, "Preamp:", 7)) {
			e->pre = (float)pow(10.0, strtod(line + 7, NULL) / 20.0);
			seen = 1;
		} else if (!strncasecmp(line, "Filter", 6) && e->n < EQ_MAX_BANDS) {
			const char *c = strchr(line, ':');
			int t;

			if (!c || sscanf(c + 1, "%15s %15s", w1, w2) != 2) continue;
			seen = 1;
			if (strcasecmp(w1, "ON") || (t = type_of(w2)) < 0) continue;
			if (design(&e->band[e->n], t, after(line, "Fc", 0), after(line, "Gain", 0),
			           after(line, "Q", 0.7071), rate))
				e->n++;
		}
	}
	return seen ? e->n : -1;
}

double eq_response_db(const eq *e, double hz, double rate)
{
	double w = 2 * M_PI * hz / rate, db = 20 * log10(e->pre);
	int i;

	for (i = 0; i < e->n; i++) {
		const eq_band *b = &e->band[i];
		double cr = cos(w), ci = -sin(w), c2r = cos(2 * w), c2i = -sin(2 * w);
		double nr = b->b0 + b->b1 * cr + b->b2 * c2r, ni = b->b1 * ci + b->b2 * c2i;
		double dr = 1 + b->a1 * cr + b->a2 * c2r, di = b->a1 * ci + b->a2 * c2i;

		db += 10 * log10((nr * nr + ni * ni) / (dr * dr + di * di));
	}
	return db;
}

/* A block through one profile, band by band (transposed direct form II):
 * each band's state and coefficients stay in registers across the block,
 * which is what makes ten bands cost little more than the decoder. */
static void run_block(eq *e, float *x, int frames)
{
	int i, k;

	for (i = 0; i < 2 * frames; i++) x[i] *= e->pre;
	for (k = 0; k < e->n; k++) {
		const float b0 = e->band[k].b0, b1 = e->band[k].b1, b2 = e->band[k].b2;
		const float a1 = e->band[k].a1, a2 = e->band[k].a2;
		float l0 = e->z[k][0][0], l1 = e->z[k][0][1], r0 = e->z[k][1][0], r1 = e->z[k][1][1];

		for (i = 0; i < frames; i++) {
			const float xl = x[2 * i], xr = x[2 * i + 1];
			const float yl = b0 * xl + l0, yr = b0 * xr + r0;

			l0 = b1 * xl - a1 * yl + l1;
			r0 = b1 * xr - a1 * yr + r1;
			l1 = b2 * xl - a2 * yl;
			r1 = b2 * xr - a2 * yr;
			x[2 * i] = yl;
			x[2 * i + 1] = yr;
		}
		e->z[k][0][0] = l0; e->z[k][0][1] = l1; e->z[k][1][0] = r0; e->z[k][1][1] = r1;
	}
}

static inline int16_t sat(float v)
{
	if (v >= 32767.0f) return 32767;
	if (v <= -32768.0f) return -32768;
	return (int16_t)(v < 0 ? v - 0.5f : v + 0.5f);
}

void eq_live_set(eq_live *l, eq *e)
{
	free(l->old);
	l->old = l->cur;
	l->cur = e;
	/* From off, the old side is a flat profile, so the new one fades in. */
	if (!l->old && e && (l->old = calloc(1, sizeof *l->old))) l->old->pre = 1.0f;
}

void eq_live_run(eq_live *l, int16_t *s, int frames)
{
	enum { BLOCK = 1024 };
	static float nb[2 * BLOCK], ob[2 * BLOCK];   /* the player thread's alone */
	int at, i;

	if (!l->cur && !l->old) return;
	for (at = 0; at < frames; at += BLOCK) {
		const int n = frames - at < BLOCK ? frames - at : BLOCK;
		int16_t *p = s + 2 * at;

		for (i = 0; i < 2 * n; i++) nb[i] = ob[i] = p[i];
		if (l->cur) run_block(l->cur, nb, n);
		if (l->old) {
			run_block(l->old, ob, n);
			for (i = 0; i < n; i++) {        /* the old one fades out */
				const float t = (float)(i + 1) / (float)n;

				nb[2 * i] = ob[2 * i] + (nb[2 * i] - ob[2 * i]) * t;
				nb[2 * i + 1] = ob[2 * i + 1] + (nb[2 * i + 1] - ob[2 * i + 1]) * t;
			}
			free(l->old);                     /* one block of overlap is the whole fade */
			l->old = NULL;
		}
		for (i = 0; i < 2 * n; i++) p[i] = sat(nb[i]);
	}
}
