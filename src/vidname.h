/* SPDX-License-Identifier: MIT */
#ifndef TORTOS_VIDNAME_H
#define TORTOS_VIDNAME_H

#include <stdbool.h>

#include "vid.h"
#include <stddef.h>

/* What a video file's name and first bytes say (plorpos-b94k.3): the title,
 * year, season and episode in its name, and the picture's size and length in
 * its header. No SDL, no state: tools/vidname-check.c holds it. The naming
 * rules follow the owner's htpcstation (MIT). */

typedef struct {
	char title[256];
	int  year;              /* 0 none */
	int  season;            /* -1 none said; 0 Specials */
	int  episode;           /* 0 none said */
	char show[160];         /* what stood before the S01E02, "" none */
} vn_name;

bool vn_is_video(const char *name);

/* Is there a file beside `stem` (a path without its extension) named after it:
 * "Film.anything" for "Film", in any case, as FAT and exFAT compare names; or,
 * with `videos`, a video "Film.<ext>". True when that cannot be told. */
bool vn_stem_used(const char *stem, bool videos);

/* "The Matrix (1999) - x265 1080p.mkv", or a movie's folder. */
void vn_movie(const char *name, vn_name *out);
/* "Show - S01E02 - Name.mkv", "1x02 Name", "02 - Name". */
void vn_episode(const char *name, vn_name *out);
/* A season folder's number: "Season 01", "S2", "Specials" (0); -1 a name of
 * its own ("Extras"). */
int vn_season(const char *folder);

/* A to Z as a person sorts: numbers by value, case and a leading The/A/An aside. */
int vn_cmp(const char *a, const char *b);
/* Films or shows in the order asked for, by what is known of them. Episodes
 * among them come after, by show and number. */
void vn_sort(vid_item *rows, int n, vid_sort by);

typedef enum { VC_UNKNOWN, VC_H264, VC_HEVC, VC_VP9, VC_AV1, VC_OTHER } vn_codec;
typedef struct {
	int w, h;               /* 0 unknown */
	long dur_ms;            /* 0 unknown */
	vn_codec codec;
	int fps;                /* 0 unknown */
	bool ten;               /* ten bits a sample */
} vn_probe_t;

/* A few small reads of an MP4/MOV or MKV/WebM header. False for any other
 * container, a damaged file, or one that says nothing of its picture. */
bool vn_probe(const char *path, vn_probe_t *out);

/* Whether a picture is over the tallest a device decodes smoothly. A wide
 * film is measured by its width: 1920x800 is as much work as 1080 lines,
 * near enough. The limits are for 8 bits at 24 to 30 frames, as measured: ten
 * bits get two thirds of the lines (the player converts them first), and 50 or
 * 60 frames no more than 720, but for 8 bits where the caps say so
 * (h264_60_h, _kbps, hevc_60_h), and 10-bit HEVC's (hevc_ten_h). kbps: the file's average, 0 unknown, held to the caps' own.
 * Unknown is never heavy: the user would be warned for nothing.
 * Card files and the servers' (vp_direct) are both judged here. */
bool vn_heavy(const vn_probe_t *p, long kbps, const vid_caps_t *c);
/* Over 720p, a wide film by its width: asked about before it plays beside a
 * game (plorpos-b94k.50). Unknown is not. */
bool vn_tall(int w, int h);
bool vn_tall_file(const char *path);    /* by vn_probe */

#endif
