/* SPDX-License-Identifier: MIT */
#ifndef TORTOS_VIDHW_H
#define TORTOS_VIDHW_H

#include <stdbool.h>
#include <stddef.h>

#include "vid.h"

/* The A133P's video engine (plorpos-kqcd). TrimUI's firmware has Allwinner's
 * CedarC for it, closed and with no version to ask for, so the player uses it
 * (mk/cedardec.c) only where the files are ones that were tried, by their
 * contents. After a firmware update with others in it video is decoded in
 * software again, until they are added in vidhw.c. oakMOSS (the Zeros) has none. */
#if defined(PLATFORM_BRICK)
bool vid_hw(void);                       /* it is one of those. Any thread; read once */
/* Around a play of `id` (vid_item.id). start: whether it may use the engine -
 * not a video the player went down with before, or, twice, the device did: once
 * is as likely an empty battery. */
bool vid_hw_start(const char *id);
void vid_hw_done(const char *id, bool crashed);
bool vid_hw_off(const char *id);         /* it is such a video. Any thread */
#else
static inline bool vid_hw(void) { return false; }
static inline bool vid_hw_start(const char *id) { (void)id; return false; }
static inline void vid_hw_done(const char *id, bool crashed) { (void)id; (void)crashed; }
static inline bool vid_hw_off(const char *id) { (void)id; return false; }
#endif

/* The limits for that one: a video kept from the engine is as heavy as without it. */
static inline void vid_hw_caps(vid_caps_t *c, const char *id) { if (vid_hw_off(id)) c->hw_kbps = c->hw60_kbps = 0; }

/* The videos kept from it, the last eight: "1f2e3d4c 5b6a7988". */
#define VID_HW_LIST (8 * 9 + 1)
bool vid_hw_listed(const char *list, const char *id);
void vid_hw_add(char list[VID_HW_LIST], const char *id);     /* unless it is there */
/* `name`, from such a list, was cut off in a play: into `once`, and the second time
 * from there into `off`. False when it is no name. One seen through is out of `once`. */
bool vid_hw_cut(char off[VID_HW_LIST], char once[VID_HW_LIST], const char *name);
bool vid_hw_whole(char once[VID_HW_LIST], const char *id);

#endif
