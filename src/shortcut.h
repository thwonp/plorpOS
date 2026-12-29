/* SPDX-License-Identifier: MIT */
/* System Settings > Shortcuts (plorpos-b94k.64): what START, a MENU press, a
 * MENU hold and SELECT open. The rules alone, no SDL and no device: main.c
 * asks them, platform.c feeds the START half, tools/shortcut-check.c states
 * them. */
#ifndef SHORTCUT_H
#define SHORTCUT_H

#include <stdbool.h>
#include <string.h>

/* What a button opens. The numbers are in the database: only ever add at the
 * end. A plorpOS before Menu reads 3 as its own default, Muse+ or Switcher.
 * 4 is the Apps shelf, in plorp (Android) alone. */
#if defined(PLATFORM_ANDROID)
typedef enum { SC_MUSE, SC_SWITCHER, SC_OFF, SC_MENU, SC_APPS, SC_COUNT } sc_action;
#else
typedef enum { SC_MUSE, SC_SWITCHER, SC_OFF, SC_MENU, SC_COUNT, SC_APPS = SC_COUNT } sc_action;
#endif

/* The four, in the page's order. */
typedef enum { SCB_START, SCB_MENU, SCB_HOLD, SCB_SELECT, SCB_COUNT } sc_button;

static const char *const SC_KEY[SCB_COUNT] =
	{ "shortcut.start", "shortcut.press", "shortcut.hold", "shortcut.select" };
/* The one place a platform's defaults are said, in sc_button's order. */
#if defined(PLATFORM_ANDROID)
#define SC_DEFAULTS { SC_MENU, SC_APPS, SC_SWITCHER, SC_MUSE }   /* MENU is often the pad's Home button, so home */
#else
#define SC_DEFAULTS { SC_OFF, SC_MENU, SC_SWITCHER, SC_MUSE }
#endif
static const int SC_DEFAULT[SCB_COUNT] = SC_DEFAULTS;

/* As read from the database: an unknown number is the default, and with no
 * Menu among the four, Menu Press is Menu. */
static inline void sc_fix(int set[SCB_COUNT])
{
	bool menu = false;

	for (int b = 0; b < SCB_COUNT; b++) {
		if (set[b] < 0 || set[b] >= SC_COUNT) set[b] = SC_DEFAULT[b];
		if (set[b] == SC_MENU) menu = true;
	}
	if (!menu) set[SCB_MENU] = SC_MENU;
}

/* The next choice for `b`, d steps on: Menu, Switcher, Muse+, Off, and round.
 * Apps after Menu where there is one. False, and nothing changed, for the last
 * button on Menu. */
static inline bool sc_step(int set[SCB_COUNT], sc_button b, int d)
{
	static const sc_action order[SC_COUNT] = { SC_MENU,
#if defined(PLATFORM_ANDROID)
		SC_APPS,
#endif
		SC_SWITCHER, SC_MUSE, SC_OFF };
	int i = 0, menus = 0;

	for (int k = 0; k < SCB_COUNT; k++) menus += set[k] == SC_MENU;
	if (set[b] == SC_MENU && menus < 2) return false;
	while (i < SC_COUNT - 1 && (int)order[i] != set[b]) i++;
	set[b] = order[(i + d + SC_COUNT) % SC_COUNT];
	return true;
}

/* What `b` does here. game: the in-game menu, or what it opened short of
 * Muse+, is up - MENU opened it and MENU closes it, whatever Menu Press says.
 * second: on the RG DS's secondary, where START never comes, and MENU and
 * SELECT are also how the platform says the session is over: they close. */
static inline int sc_does(const int set[SCB_COUNT], sc_button b, bool game, bool second)
{
	if (b == SCB_MENU && (game || second)) return SC_MENU;
	if (b == SCB_START && second) return SC_OFF;
	if (b == SCB_SELECT && second && set[b] == SC_MENU) return SC_MUSE;
	return set[b];
}

/* START acts when it is let go, and only pressed alone: START+SELECT, MENU+
 * START and the rest are other things. Every press and release goes through
 * sc_start_step, whose true is that tap. Buttons are the caller's numbers. */
#define SC_BTNS 64
#define SC_LOST_MS 2000u
typedef struct {
	bool     down, alone;
	char     held[SC_BTNS];      /* 1 held, 2 held when the queue was thrown away */
	unsigned lost[SC_BTNS];      /* and when that was */
} sc_start;

static inline bool sc_start_step(sc_start *s, bool start, int b, bool down, unsigned now)
{
	bool tap;

	if (!start) {
		s->held[b] = down;
		if (down) s->alone = false;
		return false;
	}
	if (down) {
		if (s->down) return false;
		s->down = s->alone = true;
		for (int i = 0; i < SC_BTNS; i++)
			if (s->held[i] == 1 || (s->held[i] && now - s->lost[i] < SC_LOST_MS)) s->alone = false;
		return false;
	}
	tap = s->alone;
	s->down = s->alone = false;
	return tap;
}

/* The input queue was thrown away: a START down now is the last screen's. The
 * others may still be held or their release may be gone with the queue, so
 * they count as held for a moment and no longer. */
static inline void sc_start_flush(sc_start *s, unsigned now)
{
	s->down = s->alone = false;
	for (int i = 0; i < SC_BTNS; i++)
		if (s->held[i] == 1) { s->held[i] = 2; s->lost[i] = now; }
}

#endif
