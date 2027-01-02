/* SPDX-License-Identifier: MIT */
/* See controls.h. The pages, and nothing else. */
#include "controls.h"
#include "abswap.h"

#include <stddef.h>

static const char *const NAMES[CTL_PAGES] = {
	[CTL_MOVING]   = "Moving",
	[CTL_SHELF]    = "On the shelf",
	[CTL_GAME]     = "In a game",
	[CTL_MUSE]     = "In Muse+",
	[CTL_ANYWHERE] = "Anywhere",
#if defined(PLATFORM_ROTATE) || defined(PLATFORM_RGDS) || defined(PLATFORM_ANDROID)
	[CTL_TOUCH]    = "Touch",
#endif
};

const char *ctl_page_name(ctl_page p)
{
	return NAMES[(unsigned)p < CTL_PAGES ? p : CTL_MOVING];
}

/* A PAIR OF BUTTONS IS WRITTEN "L1/R1", with no air around the slash. Eric's,
 * 2026-09-20: spaced out it reads as two separate things rather than one
 * control with two ends, and it is not how he writes them.
 *
 * EVERY PAGE FITS, so none of them moves while it is being read.
 *
 * The panel holds seven rows under a one-line heading, and the last of the
 * seven is the footer. Six lines of content, measured against the shipped text
 * size 2026-09-19: at eight the footer was drawn half off the panel, and a
 * cursorless list that does not fit scrolls itself, which is right for a
 * synopsis and wrong for a table you are trying to read a button off.
 *
 * That ceiling is why the shelf is two pages. Its seven buttons split where
 * the hand does: the pad and the shoulders get you around, and the four face
 * buttons do something to what you have landed on. */
static int moving(ctl_dir dir, menu_row *out)
{
	int n = 0;

	/* A list steps down the column; the coverflow along the row. */
	if (dir == CTL_LIST) {
		out[n++] = (menu_row){ "Up/Down",    "Move",           false };
		out[n++] = (menu_row){ "Left/Right", "Jump by letter", false };
	} else {
		out[n++] = (menu_row){ "Left/Right", "Move",           false };
		out[n++] = (menu_row){ "Up/Down",    "Jump by letter", false };
	}
	out[n++] = (menu_row){ "L1/R1", "A screenful", false };
	return n;
}

/* How MENU is held. main sets another where Android takes a held one. */
const char *ctl_hold_keys = "MENU (held)";
/* What System Settings > Shortcuts says (plorpos-b94k.64): NULL when nothing,
 * and its row goes. main sets them. */
const char *ctl_select_does = "Muse+";
const char *ctl_select_game = "Muse+, in that menu";
const char *ctl_select_muse = "Close Muse+";
const char *ctl_hold_does = "Recent";
const char *ctl_hold_game = "Recent";
const char *ctl_menu_does = "Settings";
const char *ctl_start_does;

static int shelf(menu_row *out)
{
	int n = 0;

	out[n++] = (menu_row){ ab_text("A"), "Open or play", false };
	out[n++] = (menu_row){ ab_text("B"), "Back",         false };
	out[n++] = (menu_row){ "X", "Game details", false };
	out[n++] = (menu_row){ "Y", "Favorite",     false };
	if (ctl_start_does)
		out[n++] = (menu_row){ "START", ctl_start_does, false };
	if (ctl_hold_does)
		out[n++] = (menu_row){ ctl_hold_keys, ctl_hold_does, false };
	return n;
}

static int game(menu_row *out)
{
	int n = 0;

	out[n++] = (menu_row){ "MENU",   "Pause and menu",     false };
	if (ctl_hold_game)
		out[n++] = (menu_row){ ctl_hold_keys, ctl_hold_game, false };
	if (ctl_select_game)
		out[n++] = (menu_row){ "SELECT", ctl_select_game, false };
#if !defined(PLATFORM_ANDROID)
	out[n++] = (menu_row){ "POWER",  "Tap sleep, hold off", false };
#endif
	/* No turbo row: X/Y and GBA's L2/R2 turbo were retired for Turbo
	 * Assign, a hotkey the player binds (plorpos-tkh). */
	return n;
}

static int muse(menu_row *out)
{
	int n = 0;

	/* A on Muse's SHELF opens an album, which the shelf page already says.
	 * These are the player's own buttons, the ones a shelf does not have. */
	out[n++] = (menu_row){ ab_text("A"), "Play or pause", false };
	out[n++] = (menu_row){ "L1/R1",      "Track or chapter", false };
	/* Ten seconds a tap and further held - see seek_step in main.c. Said as
	 * what it does, since the numbers do not fit in a value. */
	out[n++] = (menu_row){ "Left/Right", "Seek, faster held", false };
	/* Y does two things in Muse, so it says where (plorpos-3yv.98, the
	 * user's wording 2026-10-25): on the album shelf it marks a favorite and,
	 * held, shows only those; on Now Playing it is the play mode, or a book's
	 * speed (2026-09-30).
	 *
	 * "flow", not "coverflow": with the longer name the row did not fit
	 * the Flip's panel and the value slid (plorpos-lxzb.31). */
	out[n++] = (menu_row){ "Y (flow)",        "Favorite (hold: view)", false };
	out[n++] = (menu_row){ "Y (Now Playing)", "Mode/speed", false };
	/* B is not here. It goes back in Muse exactly as it does everywhere else,
	 * and the shelf's page already says so. */
	out[n++] = (menu_row){ "SELECT",     ctl_select_muse,  false };
	return n;
}

/* What the two brightness keys are printed as. main sets the Brick Pro's. */
const char *ctl_bright_keys = "F1/F2";

static int anywhere(menu_row *out)
{
	int n = 0;

	if (ctl_select_does)
		out[n++] = (menu_row){ "SELECT",        ctl_select_does, false };
	/* MENU is here rather than on a shelf page because it is the same promise
	 * wherever you are: the settings for whatever is in front of you. In a
	 * game it is a different menu, and that page says so. */
#if defined(PLATFORM_ANDROID)
	if (ctl_menu_does)
		out[n++] = (menu_row){ "MENU",  ctl_menu_does,  false };
	out[n++] = (menu_row){ "MENU is",       "Guide or Back",  false };
	/* For a pad with neither, or one whose held Back is Android's Home. */
	out[n++] = (menu_row){ "Start, then Select", "MENU",     false };
	if (ctl_hold_does)
		out[n++] = (menu_row){ "... held",  ctl_hold_does, false };
#else
	if (ctl_menu_does)
		out[n++] = (menu_row){ "MENU",  ctl_menu_does, false };
	out[n++] = (menu_row){ "Volume rocker", "Sound",      false };
	out[n++] = (menu_row){ ctl_bright_keys, "Brightness", false };
	out[n++] = (menu_row){ "POWER",         "Tap sleep, hold off", false };
#endif
#if defined(PLATFORM_RGDS)
	out[n++] = (menu_row){ "Anbernic+Home", "Swap screens", false };   /* plorpos-rgds.33.2 */
#endif
	return n;
}

#if defined(PLATFORM_ROTATE) || defined(PLATFORM_RGDS) || defined(PLATFORM_ANDROID)
/* What touch_at, touch_drag and touch_poll make of a finger, and the edges
 * gesture_read turns into buttons (plorpos-3yv.59). Taps, drags, the
 * switcher's cards and the DS's lower screen do what they look like they do,
 * so the page leaves them out and fits on one. */
static int touch(menu_row *out)
{
	int n = 0;

	out[n++] = (menu_row){ "Hold",           "Favorite, as Y", false };
	out[n++] = (menu_row){ "Two fingers",    "Game details",   false };
#if defined(PLATFORM_ANDROID)
	/* As SELECT and a Menu hold, on the shelf and in a game (pd_touch.h). */
	if (ctl_select_does)
		out[n++] = (menu_row){ "Three-finger tap", ctl_select_does, false };
	if (ctl_hold_does)
		out[n++] = (menu_row){ "Pinch in",       ctl_hold_does,    false };
	out[n++] = (menu_row){ "Pinch out",      "Close Recent",   false };
	out[n++] = (menu_row){ "Side edge in",   "Back",           false };
#else
	if (ctl_menu_does)
		out[n++] = (menu_row){ "Three fingers",  ctl_menu_does,    false };
	out[n++] = (menu_row){ "Side edge in",   "Back",           false };
	/* A swipe down is SELECT on the shelf (touch.c), so it follows the
	 * setting there (plorpos-bn9.12). */
	if (ctl_select_does)
		out[n++] = (menu_row){ "Top edge down",  ctl_select_does, false };
	/* A swipe up counts as a Menu hold (plorpos-bn9.13). */
	if (ctl_hold_does) {
		out[n++] = (menu_row){ "Bottom edge up", ctl_hold_does, false };
		out[n++] = (menu_row){ "Pinch in",       ctl_hold_does, false };
	}
#endif
	return n;
}
#endif

int ctl_rows(ctl_page p, ctl_dir dir, menu_row *out)
{
	int n;

	switch (p) {
	case CTL_SHELF:    n = shelf(out);       break;
	case CTL_GAME:     n = game(out);        break;
	case CTL_MUSE:     n = muse(out);        break;
	case CTL_ANYWHERE: n = anywhere(out);    break;
#if defined(PLATFORM_ROTATE) || defined(PLATFORM_RGDS) || defined(PLATFORM_ANDROID)
	case CTL_TOUCH:    n = touch(out);       break;
#endif
	default:           n = moving(dir, out); break;
	}
	/* The page is one of several and says so, the way Play Time's footer names
	 * the keys that change its window, under the same rule that divides every
	 * other list from its footer. Eric's, 2026-09-20. The rule is a row here
	 * but a thin one - a few pixels and the air around them, against a row's
	 * full height - which is what lets these pages keep it and still fit. */
	out[n++] = MENU_RULE;
	out[n++] = MENU_NOTE("Left/Right: more");
	return n;
}
