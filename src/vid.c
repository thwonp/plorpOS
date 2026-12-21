/* SPDX-License-Identifier: MIT */
#include "vid.h"

#if !defined(PLATFORM_MIYOO)

void vid_local_init(const char *card, const char *shared);   /* vidlocal.c */

/* No server sources until plorpos-b94k.4 and .5 are merged: weak, so theirs
 * take over by being linked. */
__attribute__((weak)) const vid_src *vid_plex(void) { return NULL; }
__attribute__((weak)) const vid_src *vid_jellyfin(void) { return NULL; }

__attribute__((weak)) void vid_init(const char *card, const char *shared)
{
	vid_local_init(card, shared);
}

#endif
