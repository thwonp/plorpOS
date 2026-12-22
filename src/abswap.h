/* SPDX-License-Identifier: MIT */
/* Swap A and B in Menus (plorpos-ip8t): the button printed B confirms and A
 * goes back, everywhere the launcher reads the pad. Games, native PICO-8 and
 * ports read it themselves and never see this.
 *
 * set_btn (platform.c) asks ab_press as each port hands it a button, so no
 * port has a part in it; a finger's A and B are not the pad's and stay. */
#ifndef TORTOS_ABSWAP_H
#define TORTOS_ABSWAP_H

#include <stdbool.h>

void ab_swap_set(bool on);
bool ab_swapped(void);

/* The button printed A (0) or B (1) went down or up: which of the two it
 * counts as. A release counts as its press did, so the press that changes
 * the setting is not still held as the other button. */
int ab_press(int printed, bool down);

/* A text of ours that names A or B, with the button that really does it:
 * "A: set    X: clear" becomes "B: set    X: clear". Every such text goes
 * through here (make check-abswap looks), and nothing else may - a game's
 * name can have an A in it. The answer stays good for a screen's life. */
const char *ab_text(const char *s);

#endif
