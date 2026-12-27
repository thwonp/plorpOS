/* SPDX-License-Identifier: MIT */
/* Host check of the volume a USB DAC or headset gets under a child of the
 * launcher - the video player, native PICO-8 (plorpos-lxzb.44): main.c's own
 * vlim_follow, bt_volume_follow and child_volume, cut out of it by the
 * Makefile, on a made-up DAC that wakes at full volume. The PipeWire ports are
 * pwvol-check.c's. */
#include "../src/audioout.h"
#include "../src/jackwatch.h"
#include "../src/outgate.h"

#include <dirent.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define PLAT_VOL_MAX 20
#define PLAT_OUT_CAP 6
#define DAC "plughw:CARD=AUDIO,DEV=0"
#define BT  "bt_00_11_22_33_44_55"

static unsigned g_clk = 100000;
static int g_level, g_top = PLAT_VOL_MAX;   /* the launcher's, and its keys' ceiling */
static int g_game = -1, g_asked = -1;       /* a game's, and what it was asked for */
static int g_dac = 127;                     /* the output's own, of 127 */
static bool g_refuses;                      /* its mixer does not open */
static const char *g_link = "";

/* The Bricks' and Zeros' codec, with platform_brick.c's own lines: the speaker
 * and the headphones each have their range of the one register. */
#define VOL_MAX PLAT_VOL_MAX
#define cur_vol g_level
static bool g_jack;
static long g_gain = -1;                    /* the register: 0 loudest */
static int  g_writes;
static int  muted;
static int jack_present(void) { return g_jack; }
static long g_hp;                           /* their shared stage: 7 is its quiet end */
static int ctl_io(const char *name, long *val, int write)
{
	long *at = !strcmp(name, "digital volume") ? &g_gain : !strcmp(name, "Headphone Volume") ? &g_hp : NULL;

	if (!at) return 0;
	if (!write) { *val = *at; return 0; }
	*at = *val;
	g_writes += at == &g_gain;
	return 0;
}
#include "jackvol.inc"

static unsigned plat_now_ms(void) { return g_clk; }
static int plat_volume_get(void) { return g_level; }
static void plat_volume_ceiling(int top) { g_top = top; }
static void plat_volume_nudge(int d)
{
	g_level += d;
	if (g_level < 0) g_level = 0;
	if (g_level > (d > 0 ? g_top : PLAT_VOL_MAX)) g_level = d > 0 ? g_top : PLAT_VOL_MAX;
	apply_volume(g_level);
}
static int plat_resident_volume(int *count) { *count = g_game < 0 ? 0 : PLAT_VOL_MAX + 1; return g_game; }
static bool plat_resident_volume_set(int v) { g_asked = v; return true; }
static const char *aout_link(const aout_state *s) { return aout_named(s) ? g_link : ""; }
static unsigned plat_wakes(void) { return 0; }
static bool btvol_set(const char *out, int v, bool afresh)
{
	(void)out; (void)afresh;
	if (g_refuses) return false;
	g_dac = v;
	return true;
}

#include "outnodes.inc"
static char g_bt_link[48];
#include "childvol.inc"

static int fails;
static void ck(bool ok, const char *what)
{
	printf("  %s %s\n", ok ? "ok  " : "FAIL", what);
	if (!ok) fails++;
}

static aout_state on(const char *usb, const char *bt)
{
	return (aout_state){ .policy = AOUT_AUTO, .usb_sink = usb, .bt_sink = bt, .codec = "Playback" };
}

/* btplayer: the headset takes its volume (outgate-check.c has the ones that don't). */
static void answer(void)
{
	char who[32];
	int v;
	long ask;
	FILE *f = fopen("build-native/og/bt_want", "r");

	if (!f) return;
	if (fscanf(f, "%31s %d %ld", who, &v, &ask) != 3) ask = 0;
	fclose(f);
	if (!(f = fopen("build-native/og/bt_mode", "w"))) return;
	fprintf(f, "%s hard %ld\n", who, ask);
	fclose(f);
}

int main(void)
{
	aout_state spk = on("", ""), dac = on(DAC, "");
	const char *out;

	g_level = 17;                /* the owner's, 2026-12-26 */
	aout_state bt = on("", BT);

	(void)muse_arrived;             /* Muse's way in, not a child's */
	out = child_volume(&spk);
	ck(out && !strcmp(out, "Playback") && g_level == 17, "the speaker is left alone");

	g_link = "001/002#1";
	g_refuses = true;
	out = child_volume(&dac);
	ck(!strcmp(out, "Playback"), "a DAC that has not taken a level yet is not given to the child");
	ck(g_level == 6, "and the level is at the cap already");
	g_refuses = false;
	g_clk += 100;
	ck(!strcmp(child_volume(&dac), "Playback"), "nor until it is asked again");
	g_clk += 2000;
	out = child_volume(&dac);
	ck(out && !strcmp(out, DAC) && g_dac == 38, "then it is, at level 6");

	plat_volume_nudge(+3);
	child_volume(&dac);
	ck(g_level == 9 && g_dac == 57, "the keys raise it from there");
	bt_volume_follow(DAC, g_link);
	ck(g_level == 9, "the shelf after the film does not cap the same one again");

	g_link = "001/003#2";
	g_dac = 127;
	out = child_volume(&dac);
	ck(out && g_level == 6 && g_dac == 38, "pulled and put back is a new one");
	g_dac = 127;
	g_link = "001/004#3";
	child_volume(&dac);
	ck(g_dac == 38, "and gets its level though the level is the same");

	aout_limit_set(AOUT_USB, 20);
	child_volume(&dac);
	ck(g_level == 4 && g_dac == 25, "a DAC limit under the cap holds");
	plat_volume_nudge(+5);
	child_volume(&dac);
	ck(g_level == 4 && g_dac == 25, "and the keys stop at it");

	child_volume(&spk);
	plat_volume_nudge(+20);
	ck(g_level == 20, "back on the speaker the keys go all the way");
	g_link = "128";
	mkdir("build-native/og/bt", 0755);
	mkdir("build-native/og/bt/hci0:128", 0755);
	nodes_bt(&g_bt_nodes, g_link);
	snprintf(g_bt_link, sizeof g_bt_link, "%s", g_link);
	g_refuses = true;
	out = child_volume(&bt);
	ck(!strcmp(out, "Playback") && g_level == 6, "a headset is capped, and waited for like a DAC");
	answer();
	child_volume(&bt);
	g_refuses = false;
	g_clk += 2000;
	ck(!strcmp(child_volume(&bt), BT) && g_dac == 38, "then given to the child, at its level");
	plat_volume_nudge(+3);
	g_refuses = true;
	ck(!strcmp(child_volume(&bt), BT) && g_dac == 38, "a later level it does not take leaves it where it is");
	g_refuses = false;
	g_clk += 2000;

	rmdir("build-native/og/bt/hci0:128");
	child_volume(&spk);
	g_game_ticking = true;
	g_game = 17;
	g_link = "001/005#4";
	vlim_follow(AOUT_USB);
	bt_volume_follow(DAC, g_link);
	ck(g_asked == 4 && g_dac == 25, "in a Diatom game the cap goes to the game");

	/* Wired headphones in a video, on the Bricks and Zeros. */
	aout_state wired = on("", "");

	wired.wired = true;
	g_game_ticking = false;
	g_game = -1;
	g_link = "";
	child_volume(&spk);
	plat_volume_nudge(10 - g_level);
	g_writes = 0;
	child_volume(&spk);
	ck(g_gain == 20 && !g_writes, "the speaker's range, and nothing written while nothing changes");
	g_jack = true;
	child_volume(&wired);
	ck(g_level == 10 && g_gain == 35, "a cable plugged in gets the headphones' range at once");
	g_jack = false;
	child_volume(&spk);
	ck(g_level == 10 && g_gain == 20, "and the speaker its own when it is out");
	aout_limit_set(AOUT_WIRED, 30);
	g_jack = true;
	child_volume(&wired);
	ck(g_level == 6 && g_gain == 45, "with a 3.5mm limit, no louder than that");
	g_jack = false;
	child_volume(&spk);
	plat_volume_nudge(4 - g_level);
	g_jack = true;
	child_volume(&wired);
	ck(g_level == 4 && g_gain == 50, "and a level under it is not raised");
	g_jack = false;
	child_volume(&spk);
	g_link = "001/006#5";
	aout_state both = dac;
	both.wired = g_jack = true;
	g_dac = 127;
	g_clk += 3000;               /* past the refusal above */
	child_volume(&both);
	ck(g_level == 4 && g_dac == 25, "a cable and a DAC together: the DAC's level as ever");

	/* Between the plug and the jack's event (plorpos-lxzb.56). */
	jackwatch w = { 0 };

	aout_limit_set(AOUT_WIRED, 100);
	g_link = "";
	g_jack = false;
	child_volume(&spk);
	plat_volume_nudge(10 - g_level);
	ck(jw_step(&w, false, g_jack, 1000, 400) == JW_NONE, "nothing moves, nothing is done");
	ck(jw_step(&w, true, g_jack, 1010, 400) == JW_QUIET, "the interrupt, before the event: down");
	ck(jack_quiet() && g_hp == HP_CTL_QUIET && g_gain == 20, "by the shared stage, the level untouched");
	ck(jw_step(&w, false, g_jack, 1130, 400) == JW_NONE && g_hp == HP_CTL_QUIET, "and it stays down");
	g_jack = true;
	ck(jw_step(&w, false, g_jack, 1140, 400) == JW_NONE, "the event: the level's owner is next");
	child_volume(&wired);
	ck(g_hp == 0 && g_gain == 35, "who puts the headphones' range and the stage back");
	ck(jw_step(&w, true, g_jack, 3000, 400) == JW_NONE, "a button on the cable does nothing");
	ck(jw_step(&w, true, false, 4000, 400) == JW_NONE, "nor does the cable coming out, its event seen with the interrupt");
	g_jack = false;
	child_volume(&spk);
	ck(jw_step(&w, true, g_jack, 5000, 400) == JW_QUIET && jack_quiet(), "an interrupt with no event after it");
	ck(jw_step(&w, false, g_jack, 5400, 400) == JW_BACK, "is given up");
	jack_loud();
	ck(g_hp == 0 && g_gain == 20, "and the speaker is as it was");
	apply_volume(0);
	ck(!jack_quiet(), "a sound that is cut is not turned down");
	jack_loud();
	ck(g_hp == HP_CTL_QUIET, "nor put back");

	/* The thread's own look: a level written while it waits, by a key here or
	 * by a game, is the speaker's (plorpos-lxzb.56). */
	w = (jackwatch){ 0 };
	apply_volume(10);
	jack_step(&w, true, 6000);
	apply_volume(11);
	jack_step(&w, false, 6010);
	ck(g_hp == HP_CTL_QUIET, "a key between the interrupt and the event: down again at the next look");
	g_jack = true;
	jack_step(&w, false, 6120);
	apply_volume(11);
	jack_step(&w, false, 6130);
	ck(g_hp == 0, "after the event a level stays");
	g_jack = false;
	jack_step(&w, false, 7000);
	apply_volume(0);
	jack_step(&w, true, 8000);
	apply_volume(10);
	jack_step(&w, false, 8010);
	ck(g_hp == HP_CTL_QUIET, "the same for a mute that comes off");
	jack_step(&w, false, 8400);
	ck(g_hp == 0 && g_gain == 20, "and put back when no cable came");
	/* In and out while launcher and game are busy: neither wrote a level. */
	jack_step(&w, true, 9000);
	g_jack = true;
	jack_step(&w, false, 9120);
	ck(g_hp == HP_CTL_QUIET, "a cable nobody has seen yet: still down");
	g_jack = false;
	jack_step(&w, true, 9400);
	ck(g_hp == 0 && g_gain == 20, "and out again: the speaker is as it was");
	apply_volume(0);
	g_jack = true;
	jack_step(&w, false, 9500);
	g_jack = false;
	jack_step(&w, false, 9900);
	ck(g_hp == HP_CTL_QUIET, "a cable pulled does not undo a mute");

	/* A game hears of the cable's limit before there is a cable. */
	g_game_ticking = true;
	g_game = 10;
	vlim_follow(AOUT_SPK);
	g_asked = -1;
	vlim_follow(AOUT_SPK);
	ck(g_asked == -1, "in a game: told once");
	aout_limit_set(AOUT_WIRED, 30);
	vlim_follow(AOUT_SPK);
	ck(g_asked == 10, "a new 3.5mm limit is told on the speaker too, the level kept");
	/* Nor while a DAC plays: pulled, Diatom is on the cable before we look. */
	aout_limit_set(AOUT_USB, 100);
	vlim_follow(AOUT_USB);
	g_asked = -1;
	aout_limit_set(AOUT_WIRED, 50);
	vlim_follow(AOUT_USB);
	ck(g_asked == 10, "and while a DAC plays");
	return fails != 0;
}
