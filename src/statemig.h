/* SPDX-License-Identifier: MIT */
#ifndef TORTOS_STATEMIG_H
#define TORTOS_STATEMIG_H

/* Folds a shelf's old per-core states folder into the shelf's own (plorpos-0spp.42).
 *
 * The GKD, GKD BasedOS, RG DS and Rotate once kept DSperate's states in <shelf>/dsperate because melonDS DS held the
 * shelf's own folder; every other port always had them in the shelf's own. One folder now. Each regular file of `from`
 * is renamed into `to` (same card, so nothing is copied and nothing can be half-moved):
 *   - no file of that name in `to`: moved.
 *   - one there, and the old one is newer: the one in `to` (an emulator's state that no longer loads, or an older save)
 *     is renamed <name>.old, then the old one moves in. If <name>.old is already taken, nothing moves.
 *   - one there that is as new or newer: the old one stays where it is, untouched.
 * Nothing is ever deleted or overwritten. `from` is removed only once it is empty. Safe to run on every start: with
 * nothing left to move it does nothing. Returns the number of files moved, or -1 when `from` does not exist. */
int statemig_fold(const char *from, const char *to);

#endif
