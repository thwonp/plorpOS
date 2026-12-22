/* SPDX-License-Identifier: MIT */
/* See bt_menu.h. No SDL, deliberately. */
#include "bt_menu.h"
#include "abswap.h"

#include <stdio.h>
#include <string.h>

const char *bt_menu_footer(const bt_ui *u)
{
	if (!u) return "";
	if (u->note[0]) return u->note;
	/* No adapter means the stack was never started, which only launch.sh can
	 * do and only at boot. A toggle is still worth offering - it saves the
	 * preference - but it must not promise anything for right now. */
	if (u->state == BT_NO_ADAPTER && u->live_start)
		return u->pref ? ab_text("A: turn off") : ab_text("A: turn on");
	if (u->state == BT_NO_ADAPTER)  return ab_text("A: turn on at the next boot");
	if (u->state == BT_POWERED_OFF) return ab_text("A: turn on");
	if (u->scanning)                return "Searching...";
	if (u->n == 0)                  return "Y: search";
	/* On the toggle row rather than a device. */
	/* Not "turn Bluetooth off": the heading and the row it is under both
	 * say Bluetooth already, and a footer repeating it is noise. */
	if (u->cursor < 0) return ab_text("A: turn off   Y: search");
	if (u->cursor >= u->n) return "Y: search";
	if (u->dev[u->cursor].connected)
		return ab_text("A: disconnect   Y: search   X: forget");
	if (u->dev[u->cursor].bonded)
		return ab_text("A: connect   Y: search   X: forget");
	return ab_text("A: pair   Y: search");
}

int bt_menu_build(const bt_ui *u, menu_row *out, int max, int visible)
{
	int nrows = 0, i;

	if (!u || !out || max < 3) return 0;

	/* The toggle first, the way the Wi-Fi screen leads with its own. Without
	 * it there was no way to turn the radio off at all from the device.
	 *
	 * Live even with no adapter, because it still does something there: it
	 * saves the preference launch.sh reads at the next boot, which is the
	 * only thing that can start the stack. Drawn quiet while the footer said
	 * to press it would have been the screen contradicting itself. */
	/* With a live start, "no adapter" is either off, or on and waiting for
	 * one (a dongle not yet plugged in, or the stack still coming up). Said
	 * as "on · waiting": "on · no adapter" did not fit beside the label on
	 * the Zero 40's 480 px screen and sat cut at "no adapte" while the stack
	 * came up (plorpos-ryxz). */
	out[nrows++] = (menu_row){ "Bluetooth",
	                           u->state == BT_NO_ADAPTER
	                               ? (!u->live_start ? "no adapter"
	                                  : u->pref ? "on · waiting" : "off")
	                           : u->state == BT_READY ? "on" : "off",
	                           true };

	for (i = u->top; i < u->n && nrows < max - 2 && i < u->top + visible; i++)
		out[nrows++] = (menu_row){ u->dev[i].name, u->vals[i], true };

	/* A footer says something about the list rather than offering anything,
	 * so it sits under a rule - the same reason and the same shape as the key
	 * legend and the Wi-Fi screen's. */
	out[nrows++] = MENU_RULE;
	out[nrows++] = MENU_NOTE(bt_menu_footer(u));
	return nrows;
}
