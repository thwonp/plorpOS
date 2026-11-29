/* SPDX-License-Identifier: MIT */
#ifndef TORTOS_LYRICS_H
#define TORTOS_LYRICS_H

/* Lyrics for Now Playing (plorpos-au1t): an LRC file's lines - synced, each
 * with its time, or plain - and LRCLIB (lrclib.net, free, no account) asked
 * for a song's when the card has none. */

#include <stdbool.h>
#include <stddef.h>

typedef struct { double t; const char *text; } lyr_line;
typedef struct {
	lyr_line *l;
	int n;
	bool synced;    /* every line has a time, in order */
	char *buf;      /* the text the lines point into */
} lyrics;

/* `text` (LRC or plain) into `out`. False only when out of memory; text
 * with no lines is n = 0. [mm:ss.xx] tags, several on a line, and [offset:]
 * are read; [ar:] and the like are not lines. Free with lyrics_free. */
bool lyrics_parse(const char *text, lyrics *out);
void lyrics_free(lyrics *ly);

/* The line being sung at `t` seconds: the last one started, -1 before the
 * first. Synced lyrics only. */
int lyrics_at(const lyrics *ly, double t);

/* LRCLIB: the song's lyrics into `dest` - synced if it has them, else plain,
 * else an empty file (it has none, so it is not asked again). One at a time.
 * poll: 0 working, 1 done (dest written), -1 no answer. */
void lyrics_fetch_start(const char *artist, const char *title, const char *album, double len,
                        const char *dest);
int  lyrics_poll(void);

#endif
