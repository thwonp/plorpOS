/* SPDX-License-Identifier: MIT */
#ifndef TORTOS_VIDSRV_H
#define TORTOS_VIDSRV_H

#include <stdbool.h>
#include <stddef.h>

#include "msrv.h"
#include "vid.h"
#include "vidparse.h"

/* A video server as a source (plorpos-b94k.4-.6): what Plex and Jellyfin
 * share, as msrv.h is for Muse. The core runs the threads, the lists and their
 * cache, posters, plays, what is reported about them, and downloads; the
 * requests themselves are the backend's (vsrv_ops), over Muse's sign-in.
 *
 * Kept in <P_SHARED>/<dir>/video/: lists/ and posters/ (caches, safe to
 * delete), downloads.tsv (what is on the card or wanted there, and the server
 * item each file is), late.tsv (what the server has not been told yet) and
 * live.tsv (conversions running, stopped at the next start if we never did). A
 * download on its way is in Videos/.parts/ on the card, under a name of ours. */

typedef struct vsrv vsrv;

/* One conversion or play the server knows of. */
typedef struct {
	char sid[64];        /* its name on the server */
	char item[64], src[64];   /* the item, and its version where the server names those */
	bool conv;
} vsrv_sess;

typedef struct {
	const char *id;      /* the item */
	const char *src;     /* its version, "" unknown */
	const char *sid;     /* the play, "" none */
	bool conv;
	enum { VR_START, VR_PLAYING, VR_PAUSED, VR_STOPPED } what;   /* START: the first of a play */
	long at_ms, len_ms;
} vsrv_report;

/* What the server has not heard: a place, or watched on or off. */
typedef enum { VT_PLACE, VT_WATCHED, VT_UNWATCHED } vsrv_late;

typedef void (*vsrv_each_fn)(void *arg, const vid_item *it, const vp_media *m, int nm);

typedef struct {
	const char *name, *tag, *dir;        /* "Plex", "plex" (log, scratch files), "plex" */
	msrv *(*muse)(void);                 /* Muse's side: Offline Mode */
	bool (*ready)(void);
	void (*identity)(char *out, size_t n);        /* server and account: its caches' own */
	coverq_fetch_fn poster_cb;           /* calls vsrv_poster_fetch on this source */
	bool burns;                          /* a converted download has a text file's subtitles in the picture too */

	/* Everything below runs on a worker and answers with the HTTP status, 0
	 * for no answer. */

	/* Up to `n` rows from `start` into *rows (malloc'd), films and shows in
	 * the order `by`: how many it made,
	 * how many the reply had (*got: 0 ends the list) and the list's length
	 * (*total, 0 unknown). */
	int  (*page)(vid_list_kind k, const char *parent, vid_sort by, int start, int n, vid_item **rows, int *made, int *got, int *total);
	/* These items as they are now, in any order; one it no longer has is left out. */
	int  (*items)(const vid_item *want, int n, vid_item **rows, int *made);
	/* The item itself, its show's poster, and its versions. */
	int  (*item)(const char *id, vid_item *it, char *show_thumb, size_t stn, vp_media *m, int max, int *nm);
	/* A season's episodes in order, each with its versions, to `each`. */
	int  (*season)(const char *id, vsrv_each_fn each, void *arg);
	int  (*poster)(const char *thumb, const char *dest);
	/* A file as it is: an address for the player (it may carry the token),
	 * and one for a download (with `hdr`). */
	bool (*direct)(const char *id, const vp_media *m, const char *sid, char *url, size_t n);
	bool (*file)(const char *id, const vp_media *m, char *url, size_t n);
	bool (*slow)(void);                  /* the way there is a relay: nothing is played as it is */
	/* Before open, for tracks the user picked, on a server that converts only
	 * the ones saved for the item: m->ask_aud ("" not picked) and sub (NULL not
	 * picked, "" none) are saved. NULL: open is told them. */
	int  (*choose)(const vp_media *m, const char *sub);
	/* A conversion to the caps' box, of the whole item, asked for; s->sid is set
	 * (made here or the server's), url: its master playlist. sub: "" none, else a
	 * vp_sub id, burned in. */
	int  (*open)(const char *id, const vp_media *m, int mi, const vid_caps_t *c, const char *sub,
	             vsrv_sess *s, char *url, size_t n, char *why, size_t wn);
	int  (*close)(const char *sid);
	/* A subtitle as a file. */
	bool (*sub)(const char *id, const vp_media *m, const vp_sub *u, char *url, size_t n);
	int  (*hdr)(char *out, size_t n);    /* the header that signs a request of the core's own; 1 set */
	void (*no_answer)(void);
	bool (*downloads)(void);             /* false: this account may not download */

	int  (*report)(const vsrv_report *r);
	int  (*watched)(const char *id, bool on);
	/* Told late: 200 also when the server knows something newer than `when`. */
	int  (*late)(const char *id, vsrv_late what, long at_ms, long len_ms, long when);
	int  (*next)(const char *id, vid_item *out);  /* 200 found, 404 none */
} vsrv_ops;

vsrv *vsrv_new(const vsrv_ops *ops, const char *card, const char *shared);
bool vsrv_poster_fetch(vsrv *v, const char *thumb, const char *base);
void vsrv_new_sid(char *out, size_t n);
/* Rows of a reply's array through the backend's parser: how many it made. */
typedef bool (*vsrv_item_fn)(jsv o, bool mixed, vid_item *it);
int  vsrv_rows(jsv arr, vsrv_item_fn fn, bool mixed, vid_item **rows, int *got);
/* ... and with their versions, one at a time: vsrv_ops.season's. */
typedef int (*vsrv_media_fn)(jsv o, vp_media *out, int max);
void vsrv_each(jsv arr, vsrv_item_fn fn, vsrv_media_fn mf, vsrv_each_fn each, void *arg);

/* vid_init calls these, after Muse's plex_init and jellyfin_init: what a last
 * run left (a conversion, downloads, places) is seen to from vid_src.tick. */
/* Local removed the video at `path` (a whole path): the show's poster we put
 * there goes with the last episode. A weak nothing in vidlocal.c. */
void vsrv_local_removed(const char *path);
void vid_plex_init(const char *card, const char *shared);
void vid_jellyfin_init(const char *card, const char *shared);

/* A file on the card that is a server's download: its source and item, so a
 * play from the Local list still reports there. NULL for any other file. */
const vid_src *vid_server_of(const char *path, vid_item *out);
bool vid_jellyfin_owns(const char *path, vid_item *out);
bool vsrv_owns_file(vsrv *v, const char *path, vid_item *out);

/* ---- the source's calls, for the backend's vid_src ---- */

bool vsrv_ready(vsrv *v);
const char *vsrv_why(vsrv *v);
void vsrv_ask(vsrv *v, vid_list_kind k, const char *parent, bool refresh);
vid_state vsrv_poll(vsrv *v, const vid_item **rows, int *n, unsigned *gen);
void vsrv_sort(vsrv *v, vid_sort by);
void vsrv_count(vsrv *v, int *films, int *shows, int *card);
bool vsrv_poster(vsrv *v, const vid_item *it, char *path, size_t n);
/* The play calls name the play: 0, or 1 for one beside it (vid_src.beside),
 * which nothing asked of the other disturbs. */
#define VSRV_PLAYS 2
const char *vsrv_play_why(vsrv *v, int pl);
void vsrv_play_ask(vsrv *v, int pl, const vid_item *it, long start_ms, const char *sub);
void vsrv_play_as(vsrv *v, int pl, const vid_item *it, long start_ms, const vid_track *aud, const vid_track *sub);
int  vsrv_play_poll(vsrv *v, int pl, vid_play *out);
void vsrv_play_cancel(vsrv *v, int pl);
int  vsrv_subs(vsrv *v, int pl, const vid_track **out);
int  vsrv_auds(vsrv *v, int pl, const vid_track **out);
void vsrv_reported(vsrv *v, int pl, const vid_item *it, const vid_play *p, bool paused, long at_ms, long len_ms);
void vsrv_stopped(vsrv *v, int pl, const vid_item *it, const vid_play *p, long at_ms, long len_ms, bool done);
void vsrv_set_watched(vsrv *v, const vid_item *it, bool on);
void vsrv_next_ask(vsrv *v, const vid_item *it);
int  vsrv_next_poll(vsrv *v, vid_item *out);
void vsrv_end(vsrv *v);
void vsrv_dl_ask(vsrv *v, const vid_item *it);
vid_orig vsrv_dl_poll(vsrv *v);
void vsrv_dl_add(vsrv *v, const vid_item *it, bool original);
void vsrv_dl_cancel(vsrv *v, const vid_item *it);
const char *vsrv_dl_why(vsrv *v, const vid_item *it);
bool vsrv_del(vsrv *v, const vid_item *it);
bool vsrv_dl_status(vsrv *v, char *out, size_t n);
int  vsrv_dl_queue(vsrv *v, vid_item *out, int max, int *pct);
void vsrv_season_ask(vsrv *v, const vid_item *it);
int  vsrv_season_poll(vsrv *v, vid_season *out);
int  vsrv_season_add(vsrv *v, bool original);
int  vsrv_season_cancel(vsrv *v);
void vsrv_tick(vsrv *v);

/* vid_src's calls take no source: a set of them bound to `V`, the play's to
 * its play `PL`. */
#define VSRV_PLAY(V, PL, P) \
	static void P##play_ask(const vid_item *it, long ms, const char *sub) { vsrv_play_ask(V, PL, it, ms, sub); } \
	static int P##play_poll(vid_play *o) { return vsrv_play_poll(V, PL, o); } \
	static void P##play_cancel(void) { vsrv_play_cancel(V, PL); } \
	static int P##subs(const vid_track **o) { return vsrv_subs(V, PL, o); } \
	static int P##auds(const vid_track **o) { return vsrv_auds(V, PL, o); } \
	static void P##play_as(const vid_item *it, long ms, const vid_track *a, const vid_track *u) { vsrv_play_as(V, PL, it, ms, a, u); } \
	static void P##report(const vid_item *it, const vid_play *p, bool z, long a, long l) { vsrv_reported(V, PL, it, p, z, a, l); } \
	static void P##stopped(const vid_item *it, const vid_play *p, long a, long l, bool d) { vsrv_stopped(V, PL, it, p, a, l, d); }
#define VSRV_PLAY_SET(P) \
	.play_ask = P##play_ask, .play_poll = P##play_poll, .play_cancel = P##play_cancel, .subs = P##subs, \
	.auds = P##auds, .play_as = P##play_as, .report = P##report, .stopped = P##stopped

#define VSRV_SRC(V, NAME) \
	VSRV_PLAY(V, 0, s_) \
	VSRV_PLAY(V, 1, s2_) \
	static const char *s2_why(void) { return vsrv_play_why(V, 1); } \
	static bool s_ready(void) { return vsrv_ready(V); } \
	static const char *s_why(void) { return vsrv_why(V); } \
	static void s_ask(vid_list_kind k, const char *p, bool r) { vsrv_ask(V, k, p, r); } \
	static vid_state s_poll(const vid_item **r, int *n, unsigned *g) { return vsrv_poll(V, r, n, g); } \
	static void s_sort(vid_sort by) { vsrv_sort(V, by); } \
	static void s_count(int *f, int *s, int *c) { vsrv_count(V, f, s, c); } \
	static bool s_poster(const vid_item *it, char *p, size_t n) { return vsrv_poster(V, it, p, n); } \
	static void s_set_watched(const vid_item *it, bool on) { vsrv_set_watched(V, it, on); } \
	static void s_next_ask(const vid_item *it) { vsrv_next_ask(V, it); } \
	static int s_next_poll(vid_item *o) { return vsrv_next_poll(V, o); } \
	static void s_end(void) { vsrv_end(V); } \
	static void s_dl_ask(const vid_item *it) { vsrv_dl_ask(V, it); } \
	static vid_orig s_dl_poll(void) { return vsrv_dl_poll(V); } \
	static void s_dl_add(const vid_item *it, bool orig) { vsrv_dl_add(V, it, orig); } \
	static void s_dl_cancel(const vid_item *it) { vsrv_dl_cancel(V, it); } \
	static const char *s_dl_why(const vid_item *it) { return vsrv_dl_why(V, it); } \
	static bool s_del(const vid_item *it) { return vsrv_del(V, it); } \
	static bool s_dl_status(char *o, size_t n) { return vsrv_dl_status(V, o, n); } \
	static int s_dl_queue(vid_item *o, int max, int *pct) { return vsrv_dl_queue(V, o, max, pct); } \
	static void s_season_ask(const vid_item *it) { vsrv_season_ask(V, it); } \
	static int s_season_poll(vid_season *o) { return vsrv_season_poll(V, o); } \
	static int s_season_add(bool orig) { return vsrv_season_add(V, orig); } \
	static int s_season_cancel(void) { return vsrv_season_cancel(V); } \
	static void s_tick(void) { vsrv_tick(V); } \
	static const vid_src SRC2 = { .name = NAME, .ready = s_ready, .why = s2_why, VSRV_PLAY_SET(s2_) }; \
	static const vid_src SRC = { \
		.name = NAME, .ready = s_ready, .why = s_why, .ask = s_ask, .poll = s_poll, .sort = s_sort, .count = s_count, .poster = s_poster, \
		VSRV_PLAY_SET(s_), .beside = &SRC2, .set_watched = s_set_watched, \
		.next_ask = s_next_ask, .next_poll = s_next_poll, .end = s_end, .dl_ask = s_dl_ask, .dl_poll = s_dl_poll, .dl_add = s_dl_add, .dl_cancel = s_dl_cancel, .dl_why = s_dl_why, \
		.del = s_del, .dl_status = s_dl_status, .dl_queue = s_dl_queue, .tick = s_tick, \
		.season_ask = s_season_ask, .season_poll = s_season_poll, .season_add = s_season_add, .season_cancel = s_season_cancel, \
	}

#endif
