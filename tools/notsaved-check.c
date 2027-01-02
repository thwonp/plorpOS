/* SPDX-License-Identifier: MIT */
/* src/notsaved.c: make check-notsaved. */
#include <stdio.h>
#include <string.h>
#include <sys/time.h>
#include <unistd.h>

#include "../src/notsaved.h"

static int fails;
static void ck(int ok, const char *what) { printf("  %s  %s\n", ok ? "ok  " : "FAIL", what); fails += !ok; }

static const char *SHOT = "build-native/notsaved.png";

static void put(const char *p, const char *s) { FILE *f = fopen(p, "w"); if (f) { fputs(s, f); fclose(f); } }
static int is(const char *p, const char *want)
{
	char b[64] = "";
	FILE *f = fopen(p, "r");

	if (!f) return !want;
	if (!fgets(b, sizeof b, f)) b[0] = 0;
	fclose(f);
	return want && !strcmp(b, want);
}

int main(void)
{
	const char *w;
	bool st = false;

	unlink(NOTSAVED_FILE);
	ck(!notsaved_take(&st), "nothing was lost: nothing to say");
	put(NOTSAVED_FILE, "state full /c/a b full.state\n");
	w = notsaved_take(&st);
	ck(w && st && !strcmp(w, "The card is full"), "a state, the card full");
	ck(!notsaved_take(&st), "said once");
	put(NOTSAVED_FILE, "save error /c/The full game.srm\n");
	w = notsaved_take(&st);
	ck(w && !st && !strcmp(w, "Card write error"), "the game's save, the card broken, \"full\" in its name");

	put(SHOT, "old");
	notsaved_shot_keep(SHOT, "/c/a.state");
	put(SHOT, "new"); notsaved_shot_new(true);
	notsaved_shot_done();
	ck(is(SHOT, "new"), "the state was written: its picture stays");

	put(SHOT, "old");
	notsaved_shot_keep(SHOT, "/c/a.state");
	put(SHOT, "new"); notsaved_shot_new(true);
	put(NOTSAVED_FILE, "state full /c/a.state\n");
	notsaved_take(&st); notsaved_shot_done();
	ck(is(SHOT, "old"), "it was not: the older state's picture is back");

	notsaved_shot_keep(SHOT, "/c/a.state");
	put(SHOT, "new"); notsaved_shot_new(true);
	put(NOTSAVED_FILE, "state full /c/a.1.state\n");
	notsaved_take(&st); notsaved_shot_done();
	ck(is(SHOT, "new"), "another slot's failure leaves it alone");

	unlink(SHOT);
	notsaved_shot_keep(SHOT, "/c/a.state");
	put(SHOT, "new"); notsaved_shot_new(true);
	put(NOTSAVED_FILE, "state error /c/a.state\n");
	notsaved_take(&st); notsaved_shot_done();
	ck(is(SHOT, NULL), "no state before: no picture either");

	notsaved_shot_keep(SHOT, "/c/a.state");          /* the old one is at .kept */
	put(SHOT, "new"); notsaved_shot_new(true);
	put(SHOT, "old"); utimes(SHOT, (struct timeval[2]){ { 1000000000, 0 }, { 1000000000, 0 } });
	put(NOTSAVED_FILE, "save full /c/a.srm\nstate full /c/a.state\n");
	w = notsaved_take(&st); notsaved_shot_done();
	ck(is(SHOT, "old"), "the one Diatom put back itself stays");
	ck(w && !st, "the save and the state lost: the save is said");

	if (fails) { printf("notsaved: %d FAILED\n", fails); return 1; }
	printf("notsaved: ok\n");
	return 0;
}
