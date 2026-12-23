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
} vr_session;

/* 0600, and new: a file or link already there is removed, never written
 * through. False when it cannot be written; the file is then gone. */
bool vr_write(const char *path, const vid_play *p, const vr_session *s);

typedef enum { VPL_NONE, VPL_LOADING, VPL_PLAYING, VPL_PAUSED, VPL_ENDED, VPL_FAILED } vr_state;
typedef struct {
	vr_state state;
	long at_ms, len_ms;
	bool next, gone;
	int turn;
	long idle_ms;                      /* paused, and no button for this long */
	char why[160], alang[32], slang[32];
} vr_status;

/* False (and *out as it was) when there is no whole status there: the player
 * has not written one, or was killed first. */
bool vr_read(const char *path, vr_status *out);

/* Seen to the end: past 90 %, or the player says it ended there. */
bool vr_done(const vr_status *st, long len_ms);

#endif
