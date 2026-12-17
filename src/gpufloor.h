/* SPDX-License-Identifier: MIT */
/* A GPU clock floor while an N64 game runs (plorpos-0spp.30).
 *
 * The RK3576 GKD's Mali sits at 300 MHz under simple_ondemand and never climbs
 * for armN64: 46-55 fps there, 59-60 with the floor at the top step (900 MHz).
 * Nothing else needs it (DC, PSP are fine). So while an N64 game runs the
 * devfreq min_freq is raised to the top of available_frequencies, and given
 * back the moment it is not - on game exit, on a crashed or killed diatom (the
 * launcher sees the game end), on a launcher SIGTERM, and, if the launcher
 * itself died with the floor up, on the next launcher start (gpuf_recover; the
 * original is kept in a tmpfs file).
 *
 * The GPU thermal zone has only a 115 C critical trip, so the floor carries its
 * own guard: at GPUF_HOT_MC it is dropped for the rest of that game.
 *
 * Split out of main.c like clock.c: tools/gpufloor-check.c links this file
 * alone against a fake sysfs tree. */
#ifndef GPUFLOOR_H
#define GPUFLOOR_H

#include <stdbool.h>

/* Per-platform switches. Both are off for 2.0.2 (owner 2026-12-17): the GKD A/B
 * showed no fps gain from the floor (plorpos-0spp.30), so the code ships dormant.
 * Flip GPUFLOOR_GKD to 1 for the GKD (stock and BasedOS builds). The RG DS
 * (RK3566, slower) stays off until its N64 numbers say it gains. */
#define GPUFLOOR_GKD 0
#define GPUFLOOR_RGDS 0
#if defined(PLATFORM_GKD) && GPUFLOOR_GKD && (!defined(PLATFORM_RGDS) || GPUFLOOR_RGDS)
#define GPUFLOOR_ON 1
#else
#define GPUFLOOR_ON 0
#endif

#define GPUF_HOT_MC   85000   /* millidegrees C; the zone's own trip is 115 C */
#define GPUF_CHECK_MS 2000

/* Does a game of this system tag get the floor on this build? */
bool gpuf_applies(const char *tag);

/* Raise (want) or give back the floor. Idempotent: call every frame.
 * `now_ms` is any monotonic ms clock; it paces the thermal reads. A game ends
 * by want=false, which releases at once and re-arms the guard for the next. */
void gpuf_follow(bool want, unsigned now_ms);

/* Put back a floor a dead launcher left (the kept value), once, at start. */
void gpuf_recover(void);

/* Tests: point at another sysfs tree and keep file. */
void gpuf_set_roots(const char *devfreq, const char *thermal, const char *keep);

#endif
