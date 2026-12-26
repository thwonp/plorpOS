/* SPDX-License-Identifier: MIT */
#ifndef TORTOS_VIDPARSE_H
#define TORTOS_VIDPARSE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>

#include "rajson.h"
#include "vid.h"

/* The pure half of the server video sources (plorpos-b94k): replies read into
 * rows and media, the play decision, playlists, and a download's names and
 * journal. No network, no threads - tools/vid-check.c runs it on canned
 * replies. */

/* ---- items ---- */

/* A listing's element as a row: false for one that is not a movie, show,
 * season or episode, or has no file (Jellyfin lists missing episodes).
 * `mixed`: a list of films and episodes together, where an episode carries
 * its show's poster instead of its own still. */
bool vp_plex_item(jsv o, bool mixed, vid_item *it);
bool vp_jf_item(jsv o, bool mixed, vid_item *it);

/* A row as a line of the list cache and the downloads record, and back
 * (`line` is cut up). Neither holds an address or a token. */
void vp_row_write(FILE *f, const vid_item *it);
bool vp_row_read(char *line, vid_item *it);
#define VP_ROW_FIELDS 14           /* 13 in a line written before `added` */

/* "2026-12-21T17:04:00.1234567Z" as epoch seconds, 0 if it is not one. */
long vp_iso(const char *s);

/* ---- media ---- */

#define VP_SUBS  (VID_SUBS - 1)
#define VP_AUDS  VID_AUDS
#define VP_MEDIA 6

typedef struct {
	char id[24];             /* Plex's stream id, Jellyfin's stream index */
	char label[96], ext[8];  /* ext: as a file, "" when it is not text */
	char lang[8];            /* "eng", "" unknown */
	char key[128];           /* Plex: where an external one is fetched */
	bool external, chosen;   /* a file beside the video; the server's own choice */
} vp_sub;

typedef struct {
	char part[320];          /* Plex: the file's key */
	char id[64];             /* Jellyfin: the MediaSourceId */
	char container[16], vcodec[24];
	int  w, h, depth, kbps, parts;
	double fps;
	bool hdr, interlaced;
	long long size;
	long dur_ms;
	vp_sub sub[VP_SUBS]; int nsub;
	vp_sub aud[VP_AUDS]; int naud;   /* id, label, lang and chosen */
	char ask_aud[24];        /* set by the core: the one a conversion is to have, "" the server's choice */
} vp_media;

/* The versions of an item: how many. */
int vp_plex_media(jsv item, vp_media *out, int max);
int vp_jf_media(jsv item, vp_media *out, int max);

/* The device plays it as it is. */
bool vp_direct(const vp_media *m, const vid_caps_t *c);
/* The version to play: the tallest that plays as it is, else (*direct false)
 * the first, to be converted. */
int  vp_pick(const vp_media *m, int n, const vid_caps_t *c, bool *direct);
/* The version for one who wants the original: the tallest the device plays
 * smoothly, else (*heavy) the tallest the player can open, else -1. */
int  vp_original(const vp_media *m, int n, const vid_caps_t *device, bool *heavy);
/* The tallest up to 720p that plays as it is, else -1. */
int  vp_small(const vp_media *m, int n, const vid_caps_t *c);

/* The H.264 level a conversion into this box needs, times ten: 3.1 holds no
 * more than 1280x720. */
int  vp_level(int w, int h);

/* ---- HLS ---- */

/* A master playlist's first variant; false when `text` is a media playlist. */
bool vp_hls_variant(const char *text, char *uri, size_t n);
/* A media playlist: how many segments, the address of segment `want` (as
 * written) and where it starts. */
int  vp_hls_segment(const char *text, int want, char *uri, size_t n, long *start_ms);
/* The segment that `at_ms` falls in. */
int  vp_hls_at(const char *text, long at_ms);
/* `ref` as `base` means it. */
void vp_url_join(const char *base, const char *ref, char *out, size_t n);

/* ---- downloads ---- */

/* exFAT's forbidden characters out, no leading or trailing dot or space, cut
 * without splitting a character. */
void vp_safe_name(const char *in, char *out, size_t max);
/* Where a copy goes, under the card and without its extension, as the Local
 * source reads it: "Videos/Movies/Title (Year)" or
 * "Videos/TV Shows/Show/Season 2/Show - S02E05 - Title". */
void vp_dest(const vid_item *it, char *out, size_t n);
/* A Plex or Jellyfin container as a file extension. */
const char *vp_ext(const char *container);

/* A conversion's journal: "h <segments> <w>x<h> <kbps>", then "<next segment> <file length>
 * <its start in ms>" after each stretch that is safely on the card. The last
 * stretch the file still holds (`have` bytes); false: from the beginning. */
bool vp_journal(const char *text, long long have, int *nseg, int *next, long long *len, long *start_ms);

#endif
