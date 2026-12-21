/* SPDX-License-Identifier: MIT */
#include "vid.h"

#if !defined(PLATFORM_MIYOO)

void vid_local_init(const char *card, const char *shared);      /* vidlocal.c */

/* The server sources are plorpos-b94k.4 and .5: weak here, so the launcher is
 * whole without them and theirs take over by being linked. */
__attribute__((weak)) const vid_src *vid_plex(void) { return NULL; }
__attribute__((weak)) const vid_src *vid_jellyfin(void) { return NULL; }
__attribute__((weak)) void vid_plex_init(const char *card, const char *shared) { (void)card; (void)shared; }
__attribute__((weak)) void vid_jellyfin_init(const char *card, const char *shared) { (void)card; (void)shared; }
/* A Local file that is a server's download: so a play of it is told there. */
__attribute__((weak)) const vid_src *vid_server_of(const char *path, vid_item *out) { (void)path; (void)out; return NULL; }

void vid_init(const char *card, const char *shared)
{
	vid_local_init(card, shared);
	vid_plex_init(card, shared);
	vid_jellyfin_init(card, shared);
}

#endif
