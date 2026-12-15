/* SPDX-License-Identifier: MIT */
/* Does Muse play the tracks it should, in the order it should?
 *
 *     make check-musequeue
 *
 * Every mode walked through the places a player gets wrong: the last track, the
 * first one, running out while shuffled, a track that will not open, and the
 * mode changing under a track that is playing - which must not change the
 * track. Shuffle is checked as a permutation, every track once a round, and
 * never the same track twice running across a reshuffle.
 *
 * No SDL, no daemon, no device.
 */
#include <stdio.h>
#include <string.h>

#include "../src/musequeue.h"

static int failures;

#define CHECK(cond, ...)                                                      \
	do {                                                                      \
		if (!(cond)) {                                                        \
			printf("  FAIL: ");                                               \
			printf(__VA_ARGS__);                                              \
			printf("\n        at %s:%d: %s\n", __FILE__, __LINE__, #cond);    \
			failures++;                                                       \
		}                                                                     \
	} while (0)

/* Each track exactly once in the order. */
static int is_permutation(const muq *q)
{
	int seen[64] = { 0 }, i;

	for (i = 0; i < q->n; i++) {
		if (q->order[i] < 0 || q->order[i] >= q->n || seen[q->order[i]]) return 0;
		seen[q->order[i]] = 1;
	}
	return 1;
}

static void in_order(void)
{
	muq q;

	printf("in order\n");
	muq_init(&q, 5, 2, MUQ_IN_ORDER, 1);
	CHECK(muq_current(&q) == 2, "starts on the track chosen: %d", muq_current(&q));
	CHECK(muq_upcoming(&q) == 3, "the next is the next: %d", muq_upcoming(&q));
	CHECK(muq_upcoming_n(&q, 2) == 4 && muq_upcoming_n(&q, 3) == -1,
	      "two on is the last, three on is nothing (plorpos-1lw.22)");
	CHECK(muq_ended(&q) == 3 && muq_ended(&q) == 4, "plays on in album order");
	CHECK(muq_upcoming(&q) == -1, "nothing follows the last track");
	CHECK(muq_ended(&q) == -1, "and it stops there");
	CHECK(muq_next(&q) == -1 && muq_current(&q) == 4, "R1 on the last goes nowhere");
	CHECK(muq_prev(&q) == 3, "L1 goes back one");
	muq_free(&q);
	muq_init(&q, 5, 0, MUQ_IN_ORDER, 1);
	CHECK(muq_prev(&q) == -1 && muq_current(&q) == 0,
	      "L1 on the first goes nowhere - the caller restarts the track");
	muq_free(&q);
}

static void repeat_all(void)
{
	muq q;

	printf("repeat all\n");
	muq_init(&q, 3, 2, MUQ_REPEAT_ALL, 1);
	CHECK(muq_upcoming(&q) == 0, "the last is followed by the first");
	CHECK(muq_upcoming_n(&q, 2) == 1 && muq_upcoming_n(&q, 3) == -1,
	      "ahead wraps, but never round to the one playing");
	CHECK(muq_ended(&q) == 0, "and plays it");
	CHECK(muq_prev(&q) == 2, "L1 from the first wraps to the last");
	CHECK(muq_next(&q) == 0, "R1 from the last wraps to the first");
	muq_free(&q);
}

static void repeat_one(void)
{
	muq q;

	printf("repeat one\n");
	muq_init(&q, 4, 1, MUQ_REPEAT_ONE, 1);
	CHECK(muq_upcoming(&q) == 1, "what follows is itself");
	CHECK(muq_upcoming_n(&q, 2) == -1, "and nothing further ahead");
	CHECK(muq_ended(&q) == 1 && muq_ended(&q) == 1, "and it plays again, and again");
	CHECK(muq_failed(&q) == 2, "a track that will not open is not repeated");
	CHECK(muq_next(&q) == 3, "R1 still moves on");
	CHECK(muq_next(&q) == 0, "and wraps");
	muq_free(&q);
}

static void shuffle(void)
{
	muq q;
	int played[16] = { 0 }, i, t, last, twice = 0, round;

	printf("shuffle\n");
	muq_init(&q, 10, 3, MUQ_SHUFFLE, 12345);
	CHECK(muq_current(&q) == 3, "the chosen track plays first: %d", muq_current(&q));
	CHECK(is_permutation(&q), "the order is every track once");
	played[3] = 1;
	for (i = 1; i < 10; i++) {
		t = muq_ended(&q);
		CHECK(t >= 0 && t < 10 && !played[t], "a round plays each track once: %d", t);
		if (t >= 0 && t < 10) played[t] = 1;
	}
	for (i = 0; i < 10; i++) CHECK(played[i], "track %d was played", i);
	CHECK(muq_upcoming(&q) == -1, "what follows a round is not decided yet");

	/* Many rounds, because the reshuffle's one rule - not the same track twice
	 * running - is a chance event on any single round. */
	for (round = 0; round < 200; round++) {
		last = muq_current(&q);
		t = muq_ended(&q);
		CHECK(t >= 0, "a shuffle keeps going after a round");
		if (t == last) twice++;
		CHECK(is_permutation(&q), "the new round is every track once");
		for (i = 1; i < 10; i++) muq_ended(&q);
	}
	CHECK(twice == 0, "never the same track twice across a reshuffle: %d times", twice);

	muq_free(&q);
	muq_init(&q, 5, 0, MUQ_SHUFFLE, 99);
	t = muq_current(&q);
	muq_ended(&q);
	CHECK(muq_prev(&q) == t, "L1 goes back along the order actually played");
	CHECK(muq_prev(&q) == -1, "and stops at the first");
	muq_free(&q);

	muq_init(&q, 1, 0, MUQ_SHUFFLE, 7);
	CHECK(muq_ended(&q) == 0 && muq_ended(&q) == 0, "one track shuffled plays on");
	muq_free(&q);
}

static void changing_mode(void)
{
	muq q;
	int i, identity = 1;

	printf("changing mode\n");
	muq_init(&q, 8, 5, MUQ_IN_ORDER, 42);
	muq_set_mode(&q, MUQ_SHUFFLE);
	CHECK(muq_current(&q) == 5, "into shuffle, the same track is still playing: %d",
	      muq_current(&q));
	CHECK(q.pos == 0 && is_permutation(&q), "with the rest shuffled after it");
	muq_ended(&q);
	muq_ended(&q);
	i = muq_current(&q);
	muq_set_mode(&q, MUQ_IN_ORDER);
	CHECK(muq_current(&q) == i, "out of shuffle, the same track is still playing");
	for (int k = 0; k < q.n; k++) if (q.order[k] != k) identity = 0;
	CHECK(identity, "and album order is back");
	CHECK(muq_upcoming(&q) == (i + 1 < 8 ? i + 1 : -1),
	      "picking up from that track: %d", muq_upcoming(&q));

	muq_set_mode(&q, MUQ_REPEAT_ONE);
	CHECK(muq_current(&q) == i && muq_ended(&q) == i, "repeat one keeps the track");
	muq_set_mode(&q, MUQ_REPEAT_ALL);
	CHECK(muq_current(&q) == i, "and so does repeat all");
	muq_free(&q);
}

static void empty(void)
{
	muq q;

	printf("an empty queue\n");
	muq_init(&q, 0, 0, MUQ_SHUFFLE, 1);
	CHECK(muq_current(&q) == -1 && muq_ended(&q) == -1 && muq_next(&q) == -1 &&
	      muq_prev(&q) == -1 && muq_upcoming(&q) == -1 && muq_failed(&q) == -1,
	      "answers nothing, and does not fall over");
	muq_set_mode(&q, MUQ_IN_ORDER);
	muq_free(&q);
}

static bool even(int t, void *ctx) { (void)ctx; return t % 2 == 0; }
static bool none(int t, void *ctx) { (void)ctx; (void)t; return false; }

static void pick(void)
{
	int out[200], i, k;
	unsigned seed = 7;
	bool seen[1000] = { false }, dup = false, odd = false, moved = false;
	int n;

	printf("Shuffle All's batch\n");
	n = muq_pick(&seed, 1000, 150, 3000, even, NULL, out);
	for (i = 0; i < n; i++) {
		if (out[i] < 0 || out[i] >= 1000 || seen[out[i]]) dup = true;
		else seen[out[i]] = true;
		if (out[i] % 2) odd = true;
	}
	CHECK(n == 150 && !dup && !odd, "a big library: 150 different tracks, every one allowed");
	n = muq_pick(&seed, 10, 150, 3000, NULL, NULL, out);
	memset(seen, 0, sizeof seen);
	for (i = k = 0; i < n; i++) { if (!seen[out[i]]) k++; seen[out[i]] = true; if (out[i] != i) moved = true; }
	CHECK(n == 10 && k == 10 && moved, "a small one: all of it, shuffled");
	CHECK(muq_pick(&seed, 1000, 150, 50, even, NULL, out) <= 50, "tries are bounded: a short batch");
	CHECK(muq_pick(&seed, 1000, 150, 3000, none, NULL, out) == 0 &&
	      muq_pick(&seed, 0, 150, 3000, NULL, NULL, out) == 0, "nothing allowed, or no library: none");
}

/* Shuffle All's window (plorpos-v5ex), as musec and the launcher run it: a
 * library of 1000 tracks, batches of 150 none of them in the window, slid
 * on 10 from the end keeping 50 played. ids[] stands for musec's paths. */
#define W_LIB 1000
#define W_BATCH 150
#define W_LEFT 10
#define W_KEEP 50
typedef struct { const int *ids; int n; } win;
static bool not_in(int t, void *ctx)
{
	const win *w = ctx;

	for (int i = 0; i < w->n; i++) if (w->ids[i] == t) return false;
	return true;
}

static void window_run(muq_mode mode)
{
	static int ids[W_KEEP + 1 + W_LEFT + W_BATCH + 1], nids[sizeof ids / sizeof ids[0]];
	int add[W_BATCH], map[sizeof ids / sizeof ids[0]], heard[1001], nheard = 0;
	unsigned seed = 11;
	muq q;
	win w;
	int n, slides = 0, steps;
	bool kept = true, capped = true, dup = false, back = true, place = true, early = false;

	n = muq_pick(&seed, W_LIB, W_BATCH, W_BATCH * 20, NULL, NULL, ids);
	muq_init_mix(&q, n, 0, mode, 5);
	for (steps = 0; steps < 1000; steps++) {
		int playing = ids[muq_current(&q)], before = q.pos, k, i, m;

		heard[nheard++] = playing;
		if (q.n - 1 - q.pos <= W_LEFT) {
			w = (win){ ids, q.n };
			k = muq_pick(&seed, W_LIB, W_BATCH, W_BATCH * 20, not_in, &w, add);
			m = muq_slide(&q, W_KEEP, k, map);
			for (i = 0; i < m; i++) nids[i] = map[i] >= 0 ? ids[map[i]] : add[i - (m - k)];
			memcpy(ids, nids, sizeof ids[0] * (size_t)m);
			slides++;
			if (ids[muq_current(&q)] != playing) place = false;
			if (q.pos != (before < W_KEEP ? before : W_KEEP)) kept = false;
			if (q.n > W_KEEP + 1 + W_LEFT + W_BATCH) capped = false;
			for (i = 0; i < q.n; i++)
				for (int j = i + 1; j < q.n; j++) if (ids[i] == ids[j]) dup = true;
			/* L1 back across the slide: what was heard, newest first. */
			before = q.pos;
			for (i = 1; i <= before; i++) {
				int t = muq_prev(&q);

				if (t < 0 || ids[t] != heard[nheard - 1 - i]) back = false;
			}
			while (q.pos < before) muq_next(&q);
			if (ids[muq_current(&q)] != playing) place = false;
		}
		if (steps == 300) {             /* a mode change does not move the place */
			int at = q.pos;

			muq_set_mode(&q, mode == MUQ_SHUFFLE ? MUQ_IN_ORDER : MUQ_SHUFFLE);
			muq_set_mode(&q, mode);
			if (q.pos != at) early = true;
		}
		if (muq_ended(&q) < 0) break;
	}
	CHECK(steps == 1000 && slides >= 6, "plays on, batch after batch");
	CHECK(place, "the track playing stays where it is");
	CHECK(kept, "a slide keeps the last 50 played");
	CHECK(capped, "the queue never grows past 50 + 1 + 10 + 150");
	CHECK(back, "L1 goes back across a slide through what was heard");
	CHECK(!dup, "no track twice in the window");
	CHECK(!early, "a mode change leaves the place alone");
	muq_free(&q);
}

static void window(void)
{
	muq q;
	int map[8];

	printf("Shuffle All's window\n");
	window_run(MUQ_IN_ORDER);
	window_run(MUQ_SHUFFLE);
	window_run(MUQ_REPEAT_ALL);
	muq_init_mix(&q, 0, 0, MUQ_IN_ORDER, 1);
	CHECK(muq_slide(&q, W_KEEP, 3, map) == 3 && muq_current(&q) == 0 && map[0] == -1,
	      "an empty one slid on starts on its first new track");
	muq_free(&q);
	{
		/* Jellyfin's start (plorpos-v5ex): 15 from memory playing, the
		 * server's 150 landing behind them on the first track. */
		static int big[15 + 150];
		int i, at, ok = 1;

		muq_init_mix(&q, 15, 0, MUQ_SHUFFLE, 1);
		CHECK(muq_slide(&q, W_KEEP, 150, big) == 165 && q.pos == 0 && muq_current(&q) == 0,
		      "a batch behind the first track: nothing moves");
		for (i = 0; i < 15; i++) if (big[i] != i) ok = 0;
		for (; i < 165; i++) if (big[i] != -1) ok = 0;
		CHECK(ok, "the first 15 kept in order, the 150 after them");
		for (i = 0; i < 16; i++) muq_next(&q);
		at = muq_current(&q);
		CHECK(at == 16 && muq_prev(&q) == 15 && muq_prev(&q) == 14,
		      "L1 from the server's tracks back into the first ones");
		muq_free(&q);
	}
}

int main(void)
{
	printf("musequeue: the play modes\n");
	in_order();
	repeat_all();
	repeat_one();
	shuffle();
	changing_mode();
	empty();
	pick();
	window();
	if (failures) {
		printf("\n%d failure%s\n", failures, failures == 1 ? "" : "s");
		return 1;
	}
	printf("ok\n");
	return 0;
}
