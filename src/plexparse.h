/* SPDX-License-Identifier: MIT */
#ifndef TORTOS_PLEXPARSE_H
#define TORTOS_PLEXPARSE_H

#include <stdbool.h>
#include <stddef.h>

#include "msrv.h"
#include "rajson.h"

/* The pure half of reading Plex's replies (plorpos-v5ex): no network, no
 * threads, so tools/plex-check.c runs it on canned replies. */

/* A field that Plex sends as a string ("ratingKey": "123") or a number. */
long plex_jnum(jsv o, const char *k);
void plex_jstr(jsv o, const char *k, char *out, size_t n);

/* A track of a listing (type=10 Metadata) as the index's record: false for
 * one with no file part or no keys, or no memory. Its strings are malloc'd
 * (msrv_rec_free's). `updated`: its updatedAt, 0 without. */
bool plex_track_rec(jsv t, msrv_rec *x, long *updated);

/* Every track of a listing reply (a MediaContainer) into `out`: how many,
 * -1 when it is not one or memory ran out. */
int plex_tracks_parse(const char *body, size_t len, msrv_set *out);

#endif
