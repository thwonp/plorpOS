/* SPDX-License-Identifier: MIT */
#ifndef NOTSAVED_H
#define NOTSAVED_H

#include <stdbool.h>

/* A save the card refused, full or broken (plorpos-0spp.67): what Diatom says of it (its ADR-0016), and the Auto
 * card's picture, which is changed before it is known whether its state was written. No SDL: make check-notsaved. */

/* The player's words, 20 characters at most, for what was lost since the last call; NULL when nothing was.
 * *state: only save states, not the game's own save. */
const char *notsaved_take(bool *state);

/* Before the picture `shot` is replaced by the one of `state`, which is still on its way. */
void notsaved_shot_keep(const char *shot, const char *state);
/* And after: whether it was. */
void notsaved_shot_new(bool ok);
/* The write is over, and notsaved_take was asked: if it was of that state, the picture from before comes back. */
void notsaved_shot_done(void);

#endif
