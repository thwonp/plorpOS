/* SPDX-License-Identifier: MIT */
#ifndef TORTOS_VIDMARK_H
#define TORTOS_VIDMARK_H

#include <stdbool.h>

#include "vid.h"

/* Video's favorites and Watchlist (plorpos-b94k.31, .32): one store, two
 * marks. A marked item is a row of the card's library database, as other
 * favorites are, with what a list shows of it, so that it is shown with its
 * server out of reach. Never told to a server.
 *
 *   vmark.<source>.<server and account>.<item id> =
 *       <favorite since> <on the Watchlist since> <tab> <vp_row_write's line>
 *
 * Main thread alone, as the database is. `src` is vid_src.name. */
typedef enum { VMK_FAV, VMK_WATCH, VMK_MARKS } vid_mark;

static inline bool vid_list_marks(vid_list_kind k) { return k == VL_WATCHLIST || k == VL_FAV_MOVIES || k == VL_FAV_SHOWS; }

bool vmk_is(const char *src, const vid_item *it, vid_mark m);
/* False when the card could not be written; nothing is changed then. */
bool vmk_set(const char *src, const vid_item *it, vid_mark m, bool on);
/* The rows of one of the lists of marks, the newest mark first, as they were
 * last seen: how many, *rows malloc'd (NULL for none). */
int  vmk_rows(const char *src, unsigned long long srv, vid_list_kind k, vid_item **rows);
/* Marked items as they are now: kept for when the server is out of reach. */
void vmk_seen(const char *src, const vid_item *rows, int n);

#endif
