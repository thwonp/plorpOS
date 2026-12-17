/* SPDX-License-Identifier: MIT */
/* The update's release notes (plorpos-mjqs): a short plain-text file the
 * payload carries as plorpOS/RELEASE-NOTES.txt, shown once on the first boot
 * of a new build. No SDL: tools/relnotes-check.c links this file alone.
 *
 * Format: one note per line, at most ~12 lines. A line starting '#' is a
 * comment. A line starting '@name ' is for that device only (name is rn's
 * `plat`, lower case: "rotate"); '@a,b ' is for either, '@!name ' (or '@!a,b ') for
 * every device but those. Names: brick (also the Brick Pro), h700, rotate, flip, gkd, gkdb, rgds,
 * zero40, zero28. */
#ifndef RELNOTES_H
#define RELNOTES_H

#include <stddef.h>

#define RN_MAX 1536   /* bytes kept; the rest of a longer file is dropped */

/* Reads `path` and writes the lines meant for `plat` into out (LF only, no
 * comments, no blank lines, '@name ' removed). Returns the length, 0 if the
 * file is missing, unreadable or has nothing for this device. */
size_t rn_load(const char *path, const char *plat, char *out, size_t n);

/* The same from text already in memory. */
size_t rn_filter(const char *raw, const char *plat, char *out, size_t n);

/* A nonzero id of `text`: the db remembers it, so a note shows once and a
 * changed text shows again. */
int rn_id(const char *text);

/* Pages for notes of note_lines[i] rows each, `per` rows to a page: a page break falls between notes, never
 * in the middle of one, unless a note is longer than a page. Writes each page's first row to starts[] (at
 * most max) and returns the page count. */
int rn_pages(const int *note_lines, int nnotes, int per, int *starts, int max);

#endif
