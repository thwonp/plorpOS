/* SPDX-License-Identifier: MIT */
#ifndef TORTOS_VIDHW_H
#define TORTOS_VIDHW_H

#include <stdbool.h>
#include <stddef.h>

/* The A133P's video engine (plorpos-kqcd). TrimUI's firmware has Allwinner's
 * CedarC for it, closed and with no version to ask for, so the player uses it
 * (mk/cedardec.c) only where the files are ones that were tried, by their
 * contents. After a firmware update with others in it video is decoded in
 * software again, until they are added in vidhw.c. oakMOSS (the Zeros) has none. */
#if defined(PLATFORM_BRICK)
bool vid_hw(void);                       /* it is one of those. Any thread; read once */
/* Around a play of `id` (vid_item.id). start: whether it may use the engine -
 * not a video the player went down with before, or the device did. */
bool vid_hw_start(const char *id);
void vid_hw_done(const char *id, bool crashed);
#else
static inline bool vid_hw(void) { return false; }
static inline bool vid_hw_start(const char *id) { (void)id; return false; }
static inline void vid_hw_done(const char *id, bool crashed) { (void)id; (void)crashed; }
#endif

/* The videos kept from it, the last eight: "1f2e3d4c 5b6a7988". */
#define VID_HW_LIST (8 * 9 + 1)
bool vid_hw_listed(const char *list, const char *id);
void vid_hw_add(char list[VID_HW_LIST], const char *id);     /* unless it is there */

#endif
