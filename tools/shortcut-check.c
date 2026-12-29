/* SPDX-License-Identifier: MIT */
/* System Settings > Shortcuts' rules (src/shortcut.h, plorpos-b94k.64):
 *
 *     make check-shortcut
 *
 * No SDL, no device. */
#include <stdio.h>

#include "../src/shortcut.h"

static int fails;

static void ck(int cond, const char *what)
{
	if (!cond) { printf("  FAIL %s\n", what); fails++; }
}

static int menus(const int *set)
{
	int n = 0;

	for (int b = 0; b < SCB_COUNT; b++) n += set[b] == SC_MENU;
	return n;
}

static bool is(const int *set, int start, int press, int hold, int sel)
{
	return set[SCB_START] == start && set[SCB_MENU] == press && set[SCB_HOLD] == hold && set[SCB_SELECT] == sel;
}

static void loading(void)
{
	int d[SCB_COUNT], none[SCB_COUNT] = { SC_MUSE, SC_OFF, SC_SWITCHER, SC_OFF };
	int bad[SCB_COUNT] = { -1, 99, SC_COUNT, 4 }, kept[SCB_COUNT] = { SC_MENU, SC_OFF, SC_MUSE, SC_SWITCHER };

	printf("what the database holds\n");
	ck(SC_MUSE == 0 && SC_SWITCHER == 1 && SC_OFF == 2 && SC_MENU == 3, "the stored numbers never move");
	memcpy(d, SC_DEFAULT, sizeof d);
	sc_fix(d);
	ck(is(d, SC_OFF, SC_MENU, SC_SWITCHER, SC_MUSE), "the defaults stand");
	sc_fix(none);
	ck(is(none, SC_MUSE, SC_MENU, SC_SWITCHER, SC_OFF), "no Menu among them: Menu Press is Menu, the rest stay");
	sc_fix(bad);
	ck(is(bad, SC_OFF, SC_MENU, SC_SWITCHER, SC_MUSE), "unknown numbers are the defaults");
	sc_fix(kept);
	ck(is(kept, SC_MENU, SC_OFF, SC_MUSE, SC_SWITCHER), "Menu on START: Menu Press may be Off");
}

static void stepping(void)
{
	int s[SCB_COUNT];

	printf("one is always Menu\n");
	memcpy(s, SC_DEFAULT, sizeof s);
	ck(!sc_step(s, SCB_MENU, 1) && !sc_step(s, SCB_MENU, -1) && s[SCB_MENU] == SC_MENU, "the last Menu stays");
	ck(sc_step(s, SCB_START, 1) && s[SCB_START] == SC_MENU, "Off goes round to Menu");
	ck(sc_step(s, SCB_MENU, 1) && s[SCB_MENU] == SC_SWITCHER, "with two, the other may leave: Switcher");
	ck(sc_step(s, SCB_MENU, 1) && s[SCB_MENU] == SC_MUSE, "then Muse+");
	ck(sc_step(s, SCB_MENU, 1) && s[SCB_MENU] == SC_OFF, "then Off");
	ck(sc_step(s, SCB_MENU, -1) && s[SCB_MENU] == SC_MUSE, "and back");
	ck(!sc_step(s, SCB_START, 1), "now START is the last");
	/* Every set of four, every button, both ways. */
	for (int i = 0; i < 256; i++)
		for (int b = 0; b < SCB_COUNT; b++)
			for (int dir = -1; dir <= 1; dir += 2) {
				int t[SCB_COUNT] = { i & 3, i >> 2 & 3, i >> 4 & 3, i >> 6 & 3 };

				sc_fix(t);
				sc_step(t, (sc_button)b, dir);
				if (!menus(t)) { ck(0, "a step left no Menu"); return; }
			}
}

static void doing(void)
{
	const int s[SCB_COUNT] = { SC_SWITCHER, SC_MUSE, SC_OFF, SC_MENU };

	printf("what a button gives\n");
	ck(sc_does(s, SCB_START, false, false) == SC_SWITCHER && sc_does(s, SCB_MENU, false, false) == SC_MUSE &&
	   sc_does(s, SCB_HOLD, false, false) == SC_OFF && sc_does(s, SCB_SELECT, false, false) == SC_MENU, "on the shelf, its row");
	ck(sc_does(s, SCB_MENU, true, false) == SC_MENU, "over a game MENU is the menu");
	ck(sc_does(s, SCB_START, true, false) == SC_SWITCHER && sc_does(s, SCB_SELECT, true, false) == SC_MENU, "and the others their rows");
	ck(sc_does(s, SCB_MENU, false, true) == SC_MENU && sc_does(s, SCB_SELECT, false, true) == SC_MUSE &&
	   sc_does(s, SCB_START, false, true) == SC_OFF, "on the secondary MENU and SELECT close");
}

enum { ST, SEL, UP };
static sc_start w;
static bool ev(int b, bool down, unsigned now) { return sc_start_step(&w, b == ST, b, down, now); }

static void start_alone(void)
{
	printf("START alone\n");
	ck(!ev(ST, true, 10) && ev(ST, false, 90), "a tap, on the release");
	ck(!ev(ST, false, 91), "once");
	ck(!ev(ST, true, 100) && !ev(UP, false, 110) && ev(ST, false, 120), "another button's release is nothing");
	ev(ST, true, 200); ev(SEL, true, 210); ev(SEL, false, 220);
	ck(!ev(ST, false, 230), "START then SELECT is no tap");
	ev(SEL, true, 300); ev(ST, true, 9000);
	ck(!ev(ST, false, 9010), "SELECT held, however long, then START");
	ev(SEL, false, 9020); ev(ST, true, 9030);
	ck(ev(ST, false, 9040), "SELECT let go: a tap again");
	ev(ST, true, 9100); sc_start_flush(&w, 9110);
	ck(!ev(ST, false, 9120), "a new screen under a held START");
	ev(SEL, true, 9200); sc_start_flush(&w, 9210); ev(ST, true, 9300);
	ck(!ev(ST, false, 9310), "SELECT opened a screen and is still held");
	ev(ST, true, 9210 + SC_LOST_MS);
	ck(ev(ST, false, 9300 + SC_LOST_MS), "a release lost with the queue does not deaden START");
}

int main(void)
{
	printf("shortcuts: what START, MENU and SELECT open\n");
	loading();
	stepping();
	doing();
	start_alone();
	if (fails) {
		printf("\n%d failure%s\n", fails, fails == 1 ? "" : "s");
		return 1;
	}
	printf("ok\n");
	return 0;
}
