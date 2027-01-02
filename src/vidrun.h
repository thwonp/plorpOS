/* SPDX-License-Identifier: MIT */
#ifndef TORTOS_VIDRUN_H
#define TORTOS_VIDRUN_H

#include "vid.h"

/* The launcher's side of src/video/session.h: writing the session, reading
 * the status. No SDL: tools/vidui-check.c holds it. */

typedef struct {
	const char *title, *subtitle;      /* any may be NULL */
	bool has_next;
	const char *sink, *ca, *alang, *slang, *status;
	int turn;                          /* vp_turn: 0 upright, 1 left, 2 right */
	bool abswap;                       /* Swap A and B in Menus */
	const vid_track *auds, *subs;      /* what a conversion can be asked for with instead */
	int naud, nsub;
	bool paused;                       /* it was, when it was left for this one */
	const char *notice;                /* said over the first picture */
	const char *next;                  /* with second: the episode to offer at the end */
	bool hw;                           /* decoded by the video engine, if it takes it (vidhw.h) */
	bool second;                       /* on the RG DS's secondary, by touch: plat_beside_start */
#if defined(PLATFORM_ANDROID)
	bool soft;                         /* MediaCodec hung in it */
#endif
} vr_session;

/* 0600, and new: a file or link already there is removed, never written
 * through. False when it cannot be written; the file is then gone. */
bool vr_write(const char *path, const vid_play *p, const vr_session *s);

typedef enum { VPL_NONE, VPL_LOADING, VPL_PLAYING, VPL_PAUSED, VPL_ENDED, VPL_FAILED } vr_state;
typedef enum { VRE_NONE, VRE_TOP, VRE_BOTTOM, VRE_RIGHT } vr_edge;
typedef struct {
	vr_state state;
	long at_ms, len_ms;
	bool next, gone;
	int turn;
	long idle_ms;                      /* paused, and no button for this long */
	char why[160], alang[32], slang[32];
	int aud, sub;                      /* chosen of auds and subs, from 1; 0: as it was */
	bool swap;                         /* left to be played on from at_ms with those */
	/* With `second`. Counts, from 0 in each play: act when one has changed. */
	int touches;                       /* fingers put down: plat_beside_refocus */
	int edges;                         /* swipes in from an edge that is the launcher's... */
	vr_edge edge;                      /* ...and where the last of them came from */
	bool fast;                         /* playing, and wants the CPU at its full clock */
	bool paused;                       /* failed: it was not to play */
} vr_status;

/* False (and *out as it was) when there is no whole status there: the player
 * has not written one, or was killed first. */
bool vr_read(const char *path, vr_status *out);

/* Seen to the end: past 90 %, or the player says it ended there. */
bool vr_done(const vr_status *st, long len_ms);

#endif
