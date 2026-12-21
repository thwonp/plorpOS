/* SPDX-License-Identifier: MIT */
#ifndef TORTOS_VIDPARSE_H
#define TORTOS_VIDPARSE_H

#include <stdbool.h>
#include <stddef.h>

/* What a video file's name and first bytes say (plorpos-b94k.3): the title,
 * year, season and episode in its name, and the picture's size and length in
 * its header. No SDL, no state: tools/vidparse-check.c holds it. The naming
 * rules follow the owner's htpcstation (MIT). */

typedef struct {
	char title[256];
	int  year;              /* 0 none */
	int  season;            /* -1 none said; 0 Specials */
	int  episode;           /* 0 none said */
	char show[160];         /* what stood before the S01E02, "" none */
} vp_name;

bool vp_is_video(const char *name);

/* "The Matrix (1999) - x265 1080p.mkv", or a movie's folder. */
void vp_movie(const char *name, vp_name *out);
/* "Show - S01E02 - Name.mkv", "1x02 Name", "02 - Name". */
void vp_episode(const char *name, vp_name *out);
/* A season folder's number: "Season 01", "S2", "Specials" (0); -1 a name of
 * its own ("Extras"). */
int vp_season(const char *folder);

/* A to Z as a person sorts: numbers by value, case and a leading The/A/An aside. */
int vp_cmp(const char *a, const char *b);

typedef enum { VC_UNKNOWN, VC_H264, VC_HEVC, VC_VP9, VC_AV1, VC_OTHER } vp_codec;
typedef struct {
	int w, h;               /* 0 unknown */
	long dur_ms;            /* 0 unknown */
	vp_codec codec;
} vp_probe_t;

/* A few small reads of an MP4/MOV or MKV/WebM header. False for any other
 * container, a damaged file, or one that says nothing of its picture. */
bool vp_probe(const char *path, vp_probe_t *out);

/* Whether a picture is over the tallest a device decodes smoothly. A wide
 * film is measured by its width: 1920x800 is as much work as 1080 lines,
 * near enough. Unknown is never heavy: the user would be warned for nothing. */
bool vp_heavy(const vp_probe_t *p, int h264_h, int hevc_h);

#endif
