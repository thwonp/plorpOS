/* SPDX-License-Identifier: MIT */
#ifndef VIDEO_PLAYER_H
#define VIDEO_PLAYER_H

#include <stdbool.h>
#include <stddef.h>

#include "../platform.h"

/* The video player's own parts (plorpos-b94k.2). session.h has what it shares
 * with the launcher. session.c and osd.c touch neither mpv nor SDL, so
 * tools/video-check.c can test them. */

/* ---- session.c ---- */

/* A track the server can convert with (session.h). */
typedef struct { bool on; char lang[8], name[80]; } vp_track;
#define VP_ATRACKS 16           /* VID_AUDS and VID_SUBS */
#define VP_STRACKS 101

typedef struct {
	char url[4096];              /* secret: never logged, shown or passed on */
	char proxy[160], title[256], subtitle[256];
	char sink[160], ca[512], alang[64], slang[64], status[256];
	long start_ms, dur_ms;
	int turn;                    /* vp_turn */
	bool abswap;                 /* Swap A and B in Menus */
	char sub[300];               /* a subtitle file to go with it */
	bool converted, has_next, sub_on, paused;
	char notice[80];
	vp_track atrack[VP_ATRACKS], strack[VP_STRACKS];
	int natrack, nstrack;
	char next[256];              /* second: offered at the end */
	bool hw;                     /* the video engine may be used */
	bool second;                 /* on the RG DS's secondary, by touch */
#ifdef PLATFORM_ANDROID
	bool soft;                   /* not in MediaCodec */
#endif
} vp_session;

/* Reads the file and unlinks it, whether or not it was any good. */
bool vp_session_read(const char *path, vp_session *s);

/* On an upright panel: which way the picture's top points. */
typedef enum { VP_UPRIGHT, VP_LEFT, VP_RIGHT, VP_TURNS } vp_turn;
/* The d-pad of a device held that way. */
in_button vp_turned(in_button b, vp_turn t);
/* mpv's sub-pos on an upright panel `h` high whose picture ends `below` over
 * its foot: two lines right under the picture, where there is room. */
int vp_sub_pos(int h, int below);

typedef enum { VP_LOADING, VP_PLAYING, VP_PAUSED, VP_ENDED, VP_FAILED } vp_state;

typedef struct {
	vp_state state;
	long at_ms, len_ms;
	const char *why;             /* one of session.c's or player.c's sentences */
	bool next;
	char alang[64], slang[64];
	bool gone;                   /* failed: the server no longer has what `url` names */
	int turn;
	long idle_ms;                /* paused, and no button for this long */
	int aud, sub;                /* the atrack and strack chosen, from 1; 0 as it was */
	bool swap;                   /* left for them */
	int touches, edges;          /* second: fingers put down, edge swipes */
	int edge;                    /* the last of those: VP_T_TOP, _BOTTOM or _RIGHT_EDGE */
	bool fast;                   /* wants the CPU at its full clock */
	bool paused;                 /* failed: it was not to play */
} vp_status;

bool vp_status_write(const char *path, const vp_status *s);

bool vp_remote(const char *url);

/* Why a video would not play, in words with no address in them. A log line
 * only picks one: its own text goes nowhere. */
typedef enum { VP_E_NONE, VP_E_OPEN, VP_E_LOST, VP_E_GONE, VP_E_REFUSED, VP_E_CERT, VP_E_FORMAT, VP_E_FILE } vp_err;
vp_err vp_err_from_log(const char *text);
const char *vp_err_text(vp_err e);

/* How far the n-th step of a held Left or Right goes, in ms (0 the press). */
long vp_seek_step(int n);
/* Where `from` + `by` lands in a video `len` long (0 unknown): never before
 * the start, and never so near the end that it would finish by itself. */
long vp_seek_clamp(long from, long by, long len);
/* A stream that ended at `at` of `len` was cut off, not finished. */
bool vp_cut_short(long at, long len);

/* What a finger asks for on the RG DS's secondary. A swipe in from the top, the
 * bottom or the right edge is the launcher's: told in the status, no more. */
typedef enum { VP_T_NONE, VP_T_TAP, VP_T_LEFT, VP_T_RIGHT, VP_T_LEAVE,
               VP_T_TOP, VP_T_BOTTOM, VP_T_RIGHT_EDGE } vp_touch;
typedef struct { bool down, fired; vp_touch edge; float x, y; } vp_finger;
/* A finger put down at x, y of a w x h window; moved there; lifted there. */
void vp_finger_down(vp_finger *f, float x, float y, int w, int h);
vp_touch vp_finger_move(vp_finger *f, float x, float y);
vp_touch vp_finger_up(vp_finger *f, float x, float y, int w, int h);

void vp_time(char *out, size_t n, long ms);     /* 4:07, 1:02:03 */
const char *vp_lang_name(const char *code);     /* "eng" -> "English"; NULL unknown */
bool vp_same_lang(const char *a, const char *b);   /* "en" and "eng" are */

/* ---- turn.c: the picture on its side ---- */

/* The framebuffer to draw a w x h picture into. */
unsigned vp_turn_begin(int w, int h);
/* That picture onto the window, w x h, turned. */
void vp_turn_end(int w, int h, vp_turn t);

/* ---- osd.c ---- */

#define VP_MENU_MAX 9

/* A level as the launcher says it (platform.c): `n` counts the changes, kind 1
 * brightness, 2 volume, at `val` of `max`. */
typedef struct { unsigned n; int kind, val, max; } vp_level;

typedef struct {
	int w, h;                    /* the window, in pixels */
	bool bar;                    /* title, bar and times */
	bool paused;
	const char *busy;            /* "Loading", "Buffering"... in the middle, or NULL */
	const char *title, *subtitle;
	long at_ms, len_ms;
	const char *toast;           /* or NULL */
	int menu_n, menu_sel;        /* 0 rows: no menu */
	struct { const char *label; char value[80]; bool adjusts; } menu[VP_MENU_MAX];
} vp_osd;

/* The units osd.c draws in: 480 to the window's shorter side. */
void vp_osd_size(int w, int h, int *ux, int *uy);
/* The menu's row at x, y of the window: -1 none, -2 beside the menu. */
int  vp_osd_row(const vp_osd *o, float x, float y);
/* One ASS event per line, for mpv's osd-overlay. "" when nothing shows. */
void vp_osd_draw(const vp_osd *o, char *out, size_t n);
/* The bar the volume and brightness keys bring up, as a game's, in the
 * window's own pixels: an overlay of its own, with res w x h. */
void vp_osd_level(int w, int h, const vp_level *l, char *out, size_t n);

/* ---- audio.c: where the launcher says the sound is ---- */

typedef struct { bool none, named; char dev[160]; } vp_sink;
/* False when no level key has been pressed in this run (no file). */
bool vp_level_read(vp_level *out);
/* False when it has not said (no file). */
bool vp_sink_read(vp_sink *out, char *raw, size_t n);
bool vp_sink_parse(const char *line, vp_sink *out);
void vp_sink_now(const char *raw);   /* what is open, for plat_run; NULL nothing */
void vp_sink_forget(void);           /* at the end: the file goes */

#if defined(PLATFORM_ANDROID)
/* ---- github.com/thwonp/plorp-android, native/video/pd_video.c ----
 * It has audio.c's part too: `none` is the audio focus lost, a headset pulled
 * out is one answer that is not `named`. */
int  vp_main(int argc, char **argv);
void vp_exit(int rc) __attribute__((noreturn));   /* also from a signal's handler */
/* The app is in the background, or a screen of the launcher's is on top. */
bool vp_held(void);
/* The one finger, over the window, 0 to 1: 1 down, 0 up again, -1 up and what it
 * began is off (a second finger came). */
int  vp_pointer(float *x, float *y);
/* Asked each time round: takes the audio focus when it is to be heard. */
void vp_sink_playing(bool on);
/* MediaCodec does not answer: since when, in ms_now's time, a call into it has not
 * come back (0: none is on), and to go on without it as soon as it does. */
long long vp_decoder_since(void);
void vp_decoder_drop(void);
/* B is down or was pressed, or Quit was asked, and nobody has read it yet. Reads nothing away. */
bool vp_leave_asked(void);
/* For the panel to follow, where it can without a blink. NAN: unknown. */
void vp_frame_rate(double fps);
static inline void explicit_bzero(void *p, size_t n)   /* not in Android's libc */
{
	__builtin_memset(p, 0, n);
	__asm__ volatile("" : : "r"(p) : "memory");
}
#endif

#endif
