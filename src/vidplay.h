/* SPDX-License-Identifier: MIT */
#ifndef TORTOS_VIDPLAY_H
#define TORTOS_VIDPLAY_H

#include "vid.h"
#include "vidrun.h"

/* A play from its ask to its result (plorpos-b94k.48): the steps the full
 * screen's (vid_play_from, which waits between them) and the one on the RG DS's
 * other screen (vpb_, ticked) have in common. No SDL and no screens: what there
 * is to say is left in `say`. tools/vidplay-check.c holds it. */

/* The tracks of a conversion (plorpos-b94k.35): the ones asked for, not has_:
 * the server's choice. Kept for the episodes after. */
typedef struct { bool has_aud, has_sub; vid_track aud, sub; } vpl_want;

#define VPL_LANG 32
typedef struct { char *alang, *slang; void (*keep)(bool subs); } vpl_langs;   /* [VPL_LANG] each; keep: that one changed */

typedef struct {
	/* this run of the player */
	const vid_src *s, *also;         /* also: the server a card file was downloaded from */
	vid_item it, also_it;
	vid_play p;
	vr_status st;
	bool any, quit;                  /* a status was read; the menu over it ended it */
	bool hw;                         /* it was let use the video engine (vidhw.h) */
	bool shown;                      /* there was a picture */
	char alang[VPL_LANG], slang[VPL_LANG];       /* the settings it was started with */
	vr_state told;
	unsigned told_at;
	long at, len;                    /* where it ended */
	bool done;
	vid_track aud[VID_AUDS], sub[VID_SUBS];      /* what it can be asked for with, as the player's menu has them */
	int naud, nsub;

	/* and from one run to the next */
	const vpl_langs *l;
	bool local;                      /* s plays the card's files */
	long start_ms;
	vpl_want want, was;              /* was: before the change being made */
	vpl_want old;                    /* what it played with then */
	bool back;                       /* to those: the server may have saved the new ones */
	const char *change, *notice;     /* that change, in words; it failed */
	bool same, paused;               /* on in the same video; it was paused */
#if defined(PLATFORM_ANDROID)
	bool soft;                       /* MediaCodec hung in it */
#endif
	unsigned again;                  /* when a new conversion was last asked for */
	const char *say;                 /* why it is over, for the user; NULL: nothing */
} vid_on;

typedef enum {
	VPL_OVER,                        /* `say`, then nothing more */
	VPL_AGAIN,                       /* vpl_ask once more */
	VPL_GO,                          /* the answer is a play: vpl_ready, then the player */
	VPL_NEXT,                        /* the episode after is wanted: vpl_next with it */
} vpl_step;

/* `sub`: a vid_track id, "" none, NULL as the source has it. */
void vpl_begin(vid_on *o, const vid_src *s, bool local, const vpl_langs *l, const vid_item *it, long start_ms, const char *sub);
void vpl_ask(vid_on *o);
/* r: play_poll's into o->p, or 0 given up. */
vpl_step vpl_answer(vid_on *o, int r);
void vpl_ready(vid_on *o);
/* The player's status read, and its place told; each tick of it. */
void vpl_report(vid_on *o, const char *status, unsigned now);
/* It has ended, its last status read: the place told, the languages kept. */
void vpl_ended(vid_on *o);
/* After vpl_ended. rc: the player's exit, -2 it was never started. */
vpl_step vpl_result(vid_on *o, int rc, bool autonext, unsigned now);
void vpl_next(vid_on *o, const vid_item *it);

/* ---- the play beside everything else ------------------------------------- */

/* One at a time, with files of its own, on vid_src.beside. All from the main
 * thread, and nothing here waits but vpb_stop and start's own. */
typedef struct {
	const char *status;
	bool (*start)(vid_on *o);        /* the player, for o->p */
	bool (*over)(int *rc);           /* it has ended, and how */
	void (*stop)(void);              /* ends it, and waits for that */
	void (*say)(const char *msg);
	bool (*autonext)(void);          /* the episode after follows, once the player has offered it (session.h, next) */
} vpb_ops;

typedef enum { VPB_OFF, VPB_ASKED, VPB_ON } vpb_state;

/* Ends the one there is first. */
void vpb_play(const vpb_ops *ops, const vid_src *s, bool local, const vpl_langs *l, const vid_item *it, long start_ms,
              const char *sub, unsigned now);
void vpb_tick(unsigned now);
/* One that is heavy (vid.h) starts only on a yes, which holds for the episodes
 * after it too. vpb_asker: somebody is there to be asked, once vpb_doubt says so;
 * then vpb_sure or vpb_stop. With nobody there, as for a next episode that is the
 * first heavy one, it is not started, and says so. */
void vpb_asker(bool on);
bool vpb_doubt(void);
void vpb_sure(void);
/* It slept, or Muse began: until a finger touches it a player started for it, the
 * first or one in another's place, is paused, and no next episode follows. */
void vpb_hold(void);
/* Muse and it are not heard together: the one asked for last goes on, however
 * long the other's stream takes to open. Each tick, on or not; asked: Muse plays or
 * is about to. True: Muse is to be paused. */
bool vpb_muse(bool asked, bool playing);
bool vpb_yields(void);               /* it is to be paused, for as long as Muse is asked for */
long vpb_stop(void);                 /* its place told; an ask forgotten. That place, -1 when none was on */
/* The same, for it to go on elsewhere: *it and *start_ms ask for that very place.
 * The source's own is no help: a server keeps none near a film's start or end. */
void vpb_take(vid_item *it, long *start_ms);
bool vpb_has(const vid_src *s, const vid_item *it);      /* it is the one on */
vpb_state vpb_is(void);
const vid_item *vpb_next(void);      /* start's: the episode to offer at the end, NULL none */
const vid_on *vpb_on(void);          /* what is on or asked for: it, st; NULL when off */

#endif
