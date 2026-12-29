/* SPDX-License-Identifier: MIT */
#ifndef PLORPOS_MUSEMOVE_H
#define PLORPOS_MUSEMOVE_H

#include <stdbool.h>
#include <stddef.h>

/* Everything Muse keeps under a file's or a folder's name, taken along when
 * the transfer page renames it (plorpos-b94k.63). From Eric Reinsmidt's in
 * TortOS (38933d76), which moved covers, Album Art's memory and a book's
 * place; the rest is what this fork keeps besides.
 *
 *   beside the folder   .media/<name>.jpg|png, its cover; <track>.lrc
 *   per device          book. (place), bookspeed., bookdone., booklast.
 *   per card            mfav. (favorite), museart., muse.year.
 *   muse-timeline.tsv, muse-bookmarks.tsv   by folder and by the file's
 *                       number in name order, which a rename can change
 *   muse-plays.tsv, muse-queue.txt, Music/Playlists/<name>.m3u
 *
 * What goes by an Audiobookshelf item ("abs:<item>", "absplace.") has no name
 * in it and stays. */

/* One rename that was made, both paths relative to the card. A list of them is
 * in the order they were made: a folder's files, then the folder. */
typedef struct { const char *from, *to; } mm_move;

/* Where `path` is after the renames; false when it did not move. Case does not
 * count, as on the card: a playlist made on a PC may spell it another way. */
bool mm_path(const mm_move *mv, int n, const char *path, char *out, size_t on);

/* After the renames, on the main thread: all of the above but the queue in
 * memory (musec_queue_follow). `userdata` is where the .tsv files are. */
void mm_follow(const char *card, const char *userdata, const mm_move *mv, int n);

#endif
