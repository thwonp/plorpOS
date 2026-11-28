/* SPDX-License-Identifier: MIT */
/* Muse's parametric EQ (plorpos-3rzo): an Equalizer APO "ParametricEQ.txt" -
 * what AutoEQ and squig.link export - as a cascade of RBJ biquads on both
 * channels, after the preamp.
 *
 *   Preamp: -6.2 dB
 *   Filter 1: ON PK Fc 105 Hz Gain 3.0 dB Q 0.70
 *   Filter 2: ON LSC Fc 105 Hz Gain 6.0 dB Q 0.70     (LS/LSC, HS/HSC shelves)
 *   Filter 3: ON HP Fc 20 Hz                           (LP/LPQ, HP/HPQ)
 *
 * Lines that are OFF, of another type, or not understood are skipped. The
 * launcher picks the file (one per output); the daemon only runs it. */
#ifndef MUSE_EQ_H
#define MUSE_EQ_H

#include <stdint.h>

#define EQ_MAX_BANDS 20

typedef struct { float b0, b1, b2, a1, a2; } eq_band;

typedef struct {
	float   pre;                      /* the preamp, linear */
	int     n;
	eq_band band[EQ_MAX_BANDS];
	float   z[EQ_MAX_BANDS][2][2];    /* per band, per channel: the two states */
} eq;

/* A profile's text at `rate` Hz into *e; the number of bands, or -1 when the
 * text has neither a preamp nor a filter (not a profile). */
int eq_parse(const char *text, double rate, eq *e);

/* |H| in dB at `hz`, for the check and nothing else. */
double eq_response_db(const eq *e, double hz, double rate);

/* What plays: the current profile (NULL = off) and, for one chunk after a
 * change, the one before it, faded out under it so a switch does not click. */
typedef struct { eq *cur, *old; } eq_live;

/* Takes ownership of `e` (NULL = off); frees what it replaces. */
void eq_live_set(eq_live *l, eq *e);
/* Interleaved stereo frames in place. Off and settled: nothing is done. */
void eq_live_run(eq_live *l, int16_t *s, int frames);

#endif
