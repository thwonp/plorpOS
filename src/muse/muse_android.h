/* SPDX-License-Identifier: MIT */
#ifndef MUSE_ANDROID_H
#define MUSE_ANDROID_H
#include <stdbool.h>

/* Muse as a library in the app's :muse process (native/muse/). Its socket and
 * protocol are muse.c's; these are what MuseService adds. */

/* What is playing, for the media session. The strings last for the call. */
typedef struct {
	int         state;               /* 0 stopped, 1 playing, 2 paused */
	const char *path, *title, *artist, *album, *art;   /* art: a picture file, or "" */
	double      at, len, speed;
	bool        book, next;          /* next: a track follows */
} muse_info;

/* Called from Muse's socket thread on every change, seeks included, and not
 * once a second. Set before muse_main. */
extern void (*muse_on_change)(const muse_info *);

/* The daemon's main(): returns only when it cannot start. */
int muse_main(void);

/* One protocol line from the service, from any thread: PAUSE, RESUME, SEEK,
 * STOP, SKIP by=1|-1|0 (0: play again what stopped). */
void muse_ctl(const char *line);

/* Quieter while another app makes a short sound. */
void pcm_duck(bool on);
#endif
