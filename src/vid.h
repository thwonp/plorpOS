/* SPDX-License-Identifier: MIT */
#ifndef TORTOS_VID_H
#define TORTOS_VID_H

#include <stdbool.h>
#include <stddef.h>

/* Video (plorpos-b94k): movies and shows from the card, Plex and Jellyfin.
 *
 * Three parts meet here. A SOURCE (vid_src) lists and prepares; the launcher's
 * screens show what it lists; the PLAYER (src/video/) is a program of its own,
 * run the way a port is, with the launcher's tick reading back where it is.
 *
 * Every source call returns at once. A list is asked for, then polled each
 * frame; it grows while pages come in, so a long library shows its first page
 * straight away. Nothing here touches SDL. */

/* Where the files are, in what is said. */
#if defined(PLATFORM_ANDROID)
#define VID_CARD "device"
#else
#define VID_CARD "card"
#endif

typedef enum { VK_MOVIE, VK_SHOW, VK_SEASON, VK_EPISODE } vid_kind;

typedef struct {
	vid_kind kind;
	char id[512];        /* the source's own: a card path, a ratingKey, a Jellyfin id */
	unsigned long long srv;   /* the server and account the id is of (two servers use the same ones); 0 on Local */
	char title[256];     /* an episode's own title */
	char show[160];      /* an episode's or season's show, "" for a movie */
	char thumb[512];     /* what vid_src.poster takes; "" for none */
	int  year;           /* 0 unknown */
	int  season, episode;   /* 0 unknown; season 0 of a known episode is Specials */
	int  count;          /* a show's or season's episodes, 0 unknown */
	long dur_ms, at_ms;  /* 0 unknown; where it was left, 0 at the start */
	long added;          /* to the library or the card, in epoch seconds, 0 unknown */
	bool watched;
	signed char dl;      /* on the card: 0 no, 1 yes, 2 queued or being fetched. In VL_DOWNLOADS alone, given
	                      * up: -1 the original, -2 a converted one (dl_add again, or dl_cancel to drop it) */
	bool heavy;          /* a card file known to be over vid_caps_device(): it may play in jerks */
} vid_item;

typedef enum {
	VL_CONTINUE,         /* in progress and next up, newest first */
	VL_MOVIES, VL_SHOWS,
	VL_SEASONS,          /* parent: a show's id */
	VL_EPISODES,         /* parent: a season's id */
	VL_DOWNLOADS,        /* this source's copies on the card */
	/* What the player marked (vidmark.h), whether or not the server answers. */
	VL_WATCHLIST,        /* newest first */
	VL_FAV_MOVIES,
	VL_FAV_SHOWS,        /* the shows, then single episodes */
	VL_COUNT
} vid_list_kind;

/* Sort By: the years and the additions newest first. */
typedef enum { VSO_NAME, VSO_YEAR, VSO_ADDED, VSO_COUNT } vid_sort;

typedef enum { VS_WAIT, VS_MORE, VS_DONE, VS_FAILED } vid_state;   /* MORE: some rows, still reading */

/* What the panel and CPU can take: a file inside it is played as it is, over
 * it the server converts. From vid_caps() for this device. */
typedef struct {
	int w, h;            /* the converted picture's box: the panel */
	int kbps;            /* and its bit rate */
	int h264_h, hevc_h;  /* the tallest picture decoded smoothly, 0 none */
	int h264_kbps, hevc_kbps;   /* and the most bits a second of it */
	int h264_60_h;       /* h264_h for H.264 at 50 or 60 frames; 0: 720, as for the rest */
	int h264_60_kbps;    /* and their bits, from a card; 0: h264_kbps */
	int hevc_60_h;       /* hevc_h for HEVC at 50 or 60 frames; 0: 720 */
	int hevc_ten_h;      /* hevc_h for 10-bit HEVC up to 30 frames; 0: two thirds of it, as for all 10-bit */
	int hw_kbps, hw60_kbps; /* a decoder of its own for 8-bit H.264 and HEVC up to 1080, and the most bits it is
	                       * given, up to 30 frames a second and up to 60. 0: none */
} vid_caps_t;
#define VN_NO_LIMIT 1000000    /* as the caps' lines: nothing is over it, whatever its bit rate, depth or frames */
/* The user's two choices (Video's menu) are in what these return, good on the
 * calling thread until it asks again. Converted Quality is the box and bit rate
 * of both; Convert Videos moves the limits of vid_caps() alone: to nothing for
 * Always, to VN_NO_LIMIT for Never. */
const vid_caps_t *vid_caps(void);          /* for a play */
const vid_caps_t *vid_caps_beside(void);   /* for a play beside: as vid_caps, converted no larger than the screen */
const vid_caps_t *vid_caps_device(void);   /* the device's own limits: a card file, a download */
typedef enum { VCV_NEEDED, VCV_ALWAYS, VCV_NEVER, VCV_COUNT } vid_convert;
typedef enum { VCQ_SCREEN, VCQ_1080, VCQ_720, VCQ_480, VCQ_LOW, VCQ_COUNT } vid_quality;
bool vid_quality_ok(int q);                /* one this device can play */
void vid_caps_choose(vid_convert cv, vid_quality q);   /* from the main thread */
void vid_caps_turned(bool on);     /* an upright panel plays films along its length */

/* One play, ready for the player. Holds a secret (url): never logged. */
typedef struct {
	char url[2400];      /* a path or an address */
	char proxy[96];      /* http proxy for it, "" none */
	char session[64];    /* the server's name for this play, "" for a file */
	bool converted;      /* the server is converting: one audio track, subtitles burned in */
	bool heavy;          /* the original, and over vid_caps_device(): the user is asked first. In a play
	                      * beside (vid_src.beside): over 720p, and nothing else (plorpos-b94k.50) */
	bool refused;        /* converted, but not with the tracks asked for: the server would not save them */
	bool goes_on;        /* set for `stopped`: another play of it follows, so not seen to its end yet */
	long start_ms;       /* where the player seeks to, on the item's own timeline (0: its beginning).
	                      * A converted url is always the whole item too: nothing is offset. */
	long dur_ms;
	char sub[128];       /* a subtitle file to load beside it, "" none */
	bool sub_on;         /* and show it from the start */
} vid_play;

/* A subtitle or audio choice. lang: "eng", "" unknown, "off" for no subtitles. */
typedef struct { char id[48], label[96]; bool on; char lang[8]; } vid_track;
#define VID_SUBS 101       /* "Off" and 100 more: a film can have 80 */
#define VID_AUDS 16

/* An original: VO_HEAVY is over the device's limits, VO_NEVER nothing the
 * player can open, VO_FAILED: why() says it. */
typedef enum { VO_FAILED = -1, VO_WAIT, VO_YES, VO_HEAVY, VO_NEVER } vid_orig;

/* What downloading a whole season would come to: of its n episodes, `here` are
 * on the card, `going` on their way and `todo` neither; the rest is of those. */
typedef struct {
	int n, here, going, todo;
	int heavy, never;            /* originals: over vid_caps_device(), and nothing the player opens */
	long long orig, conv, room;  /* bytes: the originals (those known), converted copies at most; free on the card, -1 unknown */
} vid_season;

typedef struct vid_src {
	const char *name;    /* "Local", "Plex", "Jellyfin" */
	bool (*ready)(void);           /* signed in, or something on the card */
	const char *(*why)(void);      /* the last failure, in the user's words; "" none */

	/* The list. A second ask drops the first. `rows` is the source's, good
	 * until the next poll or ask; `gen` changes when its rows do. */
	void (*ask)(vid_list_kind k, const char *parent, bool refresh);
	vid_state (*poll)(const vid_item **rows, int *n, unsigned *gen);
	/* The order of the films and shows, all or the favorites, from the next ask on. */
	void (*sort)(vid_sort by);

	/* The films and shows in it, by its last complete lists: -1 not known (yet).
	 * `card`: how many copies a server's downloads brought to the card or took
	 * from it, this run. At once, from memory; what is kept on the card is read in the background. */
	void (*count)(int *films, int *shows, int *card);

	/* A poster as a file on the card: true with its path when it is there,
	 * else it is fetched and a later call finds it. */
	bool (*poster)(const vid_item *it, char *path, size_t n);

	/* The play: asked (sub: a vid_track id, "" for none, NULL for the
	 * server's own choice), then polled: 0 waiting, 1 ready, -1 failed.
	 * A start_ms that is the item's own at_ms means "where it was left": a
	 * server that knows a newer place is believed over an old list. */
	void (*play_ask)(const vid_item *it, long start_ms, const char *sub);
	int  (*play_poll)(vid_play *out);      /* a ready one ends in stopped or play_cancel */
	void (*play_cancel)(void);
	/* The subtitles that can be asked for (play_ask's sub) instead, once
	 * play_poll says 1: how many, `on` the one shown, "Off" (id "") first. In a file played as it
	 * is, the tracks inside are the player's to choose and are not here.
	 * Good until the next play_ask. NULL: none (Local). */
	int  (*subs)(const vid_track **out);

	/* A conversion has the one audio track and the subtitles it was asked for
	 * with (plorpos-b94k.35). auds: as subs, the audio tracks one can be asked for
	 * with, none where there is one track. play_as: play_ask with tracks of these
	 * lists, NULL as the server has it. One without its id is found by its name,
	 * else its language: the choice for the last episode. Plex saves them for the
	 * item, so only what the user picked is asked for. Both NULL on Local. */
	int  (*auds)(const vid_track **out);
	void (*play_as)(const vid_item *it, long start_ms, const vid_track *aud, const vid_track *sub);

	/* Where it is, each second while it plays; the source paces what it sends. */
	void (*report)(const vid_item *it, const vid_play *p, bool paused, long at_ms, long len_ms);
	/* It ended: the server's conversion is stopped and the last place sent.
	 * Never blocks the caller; `done` past 90 %, which p->goes_on holds off. */
	void (*stopped)(const vid_item *it, const vid_play *p, long at_ms, long len_ms, bool done);
	void (*set_watched)(const vid_item *it, bool on);

	/* The same source for a second play beside this one's: name, ready, why and
	 * the play's calls above, with a play of its own. What is asked of one of
	 * the two leaves the other's conversion alone; downloads wait for both. */
	const struct vid_src *beside;

	/* The episode after this one, for Up Next: 0 waiting, 1 found, -1 none. */
	void (*next_ask)(const vid_item *it);
	int  (*next_poll)(vid_item *out);

	/* Downloads; NULL on Local, except del, which removes a file. dl_ask: can
	 * the original be had, asked before dl_add(it, true) and then polled. */
	void (*dl_ask)(const vid_item *it);
	vid_orig (*dl_poll)(void);
	void (*dl_add)(const vid_item *it, bool original);   /* else converted to the panel */
	void (*dl_cancel)(const vid_item *it);
	const char *(*dl_why)(const vid_item *it);   /* why one was given up, "" no longer known */
	bool (*del)(const vid_item *it);
	bool (*dl_status)(char *out, size_t n);   /* "2 of 5, 40%"; false when idle */
	/* What is still to come, in the order it is fetched: how many in all,
	 * the first `max` of them in out. *pct: the first one's, -1 while it waits. */
	int (*dl_queue)(vid_item *out, int max, int *pct);
	/* A season at once: asked for, then polled (0 waiting, 1 there, -1
	 * failed: why()); then the season last asked for is queued, what is here
	 * or on its way skipped, or what is on its way cancelled: how many. */
	void (*season_ask)(const vid_item *it);
	int  (*season_poll)(vid_season *out);
	int  (*season_add)(bool original);
	int  (*season_cancel)(void);

	void (*tick)(void);   /* the main loop's, and the tick while a video plays */
	void (*end)(void);    /* the launcher is going: a moment to tell the server the rest; NULL on Local */
} vid_src;

const vid_src *vid_local(void);
void vid_local_rescan(void);     /* files came or went that it did not move itself */
/* A card file has subtitles, pictures or a .nfo named after it, which its
 * del() removes too. */
bool vid_local_sides(const vid_item *it);
const vid_src *vid_plex(void);
const vid_src *vid_jellyfin(void);

/* card: the card's root; shared: P_SHARED. Sources sign in through Muse's
 * plex_* and jellyfin_* and share its account, address and tailnet address. */
void vid_init(const char *card, const char *shared);
/* The server a card file was downloaded from, with the item it is there, or
 * NULL: a play of it from Local is told to that server too. */
const vid_src *vid_server_of(const char *path, vid_item *out);

#endif
