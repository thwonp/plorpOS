/* SPDX-License-Identifier: MIT */
/* lyrics-check: LRC parses - several times on a line, [offset:], tags that
 * are not lines - plain lyrics stay plain, and the line at a time is the
 * last one started (plorpos-au1t). */
#include "../src/lyrics.h"

#include <stdio.h>
#include <string.h>

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

int main(void)
{
	lyrics ly;

	CHECK(lyrics_parse("[ar:Someone]\n[ti:Song]\n[00:01.50]First\n[00:10.00][00:30.25]Chorus\n[00:20]Second\r\n[00:40.00]\n", &ly), "parse");
	CHECK(ly.synced && ly.n == 5, "synced %d n %d", ly.synced, ly.n);
	CHECK(ly.n == 5 && !strcmp(ly.l[0].text, "First") && ly.l[0].t > 1.49 && ly.l[0].t < 1.51, "first %s %f", ly.l[0].text, ly.l[0].t);
	CHECK(ly.n == 5 && !strcmp(ly.l[1].text, "Chorus") && !strcmp(ly.l[3].text, "Chorus"), "chorus twice");
	CHECK(ly.n == 5 && !strcmp(ly.l[2].text, "Second") && ly.l[2].t == 20, "second (CRLF, no fraction)");
	CHECK(ly.n == 5 && ly.l[4].text[0] == '\0', "an empty timed line stays (a pause)");
	CHECK(lyrics_at(&ly, 0.5) == -1, "before the first");
	CHECK(lyrics_at(&ly, 1.5) == 0, "on the first");
	CHECK(lyrics_at(&ly, 25) == 2, "between");
	CHECK(lyrics_at(&ly, 99) == 4, "after the last");
	lyrics_free(&ly);

	CHECK(lyrics_parse("[offset:500]\n[00:02.00]Late\n", &ly) && ly.n == 1 && ly.l[0].t > 1.49 && ly.l[0].t < 1.51, "offset");
	lyrics_free(&ly);

	CHECK(lyrics_parse("\nVerse one\n\nVerse two\n\n", &ly), "plain");
	CHECK(!ly.synced && ly.n == 3, "plain n %d", ly.n);
	CHECK(ly.n == 3 && !strcmp(ly.l[0].text, "Verse one") && !ly.l[1].text[0], "plain lines");
	CHECK(lyrics_at(&ly, 5) == -1, "plain has no line at a time");
	lyrics_free(&ly);

	CHECK(lyrics_parse("", &ly) && ly.n == 0, "empty");
	lyrics_free(&ly);

	if (fails) { printf("lyrics-check: %d failed\n", fails); return 1; }
	printf("lyrics-check: ok\n");
	return 0;
}
