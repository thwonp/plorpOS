/* SPDX-License-Identifier: MIT */
/* The pre-update warning (plorpos-lmh.4): a release's body may carry one line,
 *
 *     <!-- plorpos-warn: This update changes save states: ... -->
 *
 * which the update check shows BEFORE the download. No SDL, no network: this
 * only finds and cleans the text, and tools/otawarn-check.c links this file
 * alone. Anything it cannot make sense of is "no warning" - the update then
 * goes ahead as it always did. */
#ifndef OTAWARN_H
#define OTAWARN_H

#include <stddef.h>

#define OTAWARN_MAX 300   /* bytes shown; a longer warning is cut at a character */

/* The first non-empty `plorpos-warn:` comment in `body` (a release's markdown),
 * written to out (capacity n, at least OTAWARN_MAX + 1): control characters
 * and line breaks become single spaces, invalid UTF-8 is dropped, the ends are
 * trimmed. Returns the length, 0 if there is none. NULL body is none. */
size_t otawarn_find(const char *body, char *out, size_t n);

#endif
