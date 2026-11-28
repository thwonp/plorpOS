/* SPDX-License-Identifier: MIT */
/* Muse's parametric EQ (src/muse/eq.c, plorpos-3rzo): an AutoEQ/squig.link
 * profile parses to the bands it says, each filter type answers with the
 * gain it should at the frequency it should, and a profile switch fades
 * rather than jumps. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/muse/eq.h"

#define RATE 48000.0
static int fails;

static void near(const char *what, double got, double want, double tol)
{
	if (fabs(got - want) > tol) { printf("FAIL %s: %.3f, want %.3f\n", what, got, want); fails++; }
	else printf("ok   %s: %.2f\n", what, got);
}

static double rms_db(const int16_t *s, int n)
{
	double a = 0;
	int i;

	for (i = 0; i < n; i++) a += (double)s[i] * s[i];
	return 10 * log10(a / n);
}

static void sine(int16_t *s, int frames, double hz, double amp)
{
	int i;

	for (i = 0; i < frames; i++) s[2 * i] = s[2 * i + 1] = (int16_t)(amp * sin(2 * M_PI * hz * i / RATE));
}

int main(void)
{
	/* squig.link's export, CRLF and a BOM as Windows tools leave them, one
	 * filter OFF, one type this does not do, one line of junk. */
	static const char *P =
		"\xEF\xBB\xBFPreamp: -6.0 dB\r\n"
		"Filter 1: ON PK Fc 1000 Hz Gain 6.0 dB Q 1.41\r\n"
		"Filter 2: ON LSC Fc 105 Hz Gain 4.0 dB Q 0.70\r\n"
		"Filter 3: ON HSC Fc 10000 Hz Gain -3.0 dB Q 0.70\r\n"
		"Filter 4: OFF PK Fc 3000 Hz Gain 9.0 dB Q 2.00\r\n"
		"Filter 5: ON NO Fc 50 Hz\r\n"
		"this line means nothing\r\n";
	static int16_t a[48000 * 2], b[48000 * 2];
	eq e, *p;
	eq_live live = { 0 };
	int n, i, jump;

	n = eq_parse(P, RATE, &e);
	near("bands parsed (OFF, NO and junk skipped)", n, 3, 0);
	near("preamp -6 dB", 20 * log10(e.pre), -6.0, 0.01);
	near("PK +6 at its Fc (with -6 preamp)", eq_response_db(&e, 1000, RATE), 0.0, 0.3);
	near("low shelf +4 well below it (with -6)", eq_response_db(&e, 20, RATE), -2.0, 0.3);
	near("high shelf -3 well above it (with -6)", eq_response_db(&e, 20000, RATE), -9.0, 0.4);
	near("not a profile", eq_parse("hello\nworld\n", RATE, &e), -1, 0);
	near("Preamp only is a profile, 0 bands", eq_parse("Preamp: -3 dB\n", RATE, &e), 0, 0);
	near("Fc above Nyquist dropped", eq_parse("Filter 1: ON PK Fc 30000 Hz Gain 3 dB Q 1\n", RATE, &e), 0, 0);
	eq_parse("Filter 1: ON HP Fc 100 Hz\nFilter 2: ON LP Fc 8000 Hz Q 0.707\n", RATE, &e);
	near("HP -3 dB at Fc, Q default 0.707", eq_response_db(&e, 100, RATE), -3.0, 0.2);
	near("LP -3 dB at Fc", eq_response_db(&e, 8000, RATE), -3.0, 0.2);

	/* Real samples: a 1 kHz sine through PK +6 dB at 1 kHz, no preamp. */
	p = malloc(sizeof *p);
	eq_parse("Filter 1: ON PK Fc 1000 Hz Gain 6.0 dB Q 1.41\n", RATE, p);
	sine(a, 48000, 1000, 4000);
	memcpy(b, a, sizeof a);
	eq_live_set(&live, p);
	for (i = 0; i < 48000; i += 1024) eq_live_run(&live, b + 2 * i, 48000 - i < 1024 ? 48000 - i : 1024);
	near("1 kHz sine through PK +6 dB", rms_db(b + 9600, 76800) - rms_db(a + 9600, 76800), 6.0, 0.1);

	/* Off -> on -> off on a running sine: no step bigger than the sine's own. */
	memset(&live, 0, sizeof live);
	sine(a, 48000, 200, 8000);
	jump = 0;
	for (i = 0; i < 48000; i += 1024) {
		int k = 48000 - i < 1024 ? 48000 - i : 1024, j;

		if (i == 10240) { p = malloc(sizeof *p); eq_parse("Preamp: -12 dB\n", RATE, p); eq_live_set(&live, p); }
		if (i == 30720) eq_live_set(&live, NULL);
		eq_live_run(&live, a + 2 * i, k);
		for (j = (i ? 0 : 1); j < k; j++) {
			int d = abs(a[2 * (i + j)] - a[2 * (i + j) - 2]);
			if (d > jump) jump = d;
		}
	}
	near("biggest sample step across on/off switches (sine's own max ~210)", jump, 210, 15);
	near("off and settled leaves samples alone", live.cur == NULL && live.old == NULL, 1, 0);
	printf(fails ? "\n%d FAILED\n" : "\nall passed\n", fails);
	return fails != 0;
}
