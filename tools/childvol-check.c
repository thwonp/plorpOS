/* SPDX-License-Identifier: MIT */
/* Host check of the volume a USB DAC or headset gets under a child of the
 * launcher - the video player, native PICO-8 (plorpos-lxzb.44): main.c's own
 * vlim_follow, bt_volume_follow and child_volume, cut out of it by the
 * Makefile, on a made-up DAC that wakes at full volume. Built twice, the second
 * time as under PipeWire. */
#include "../src/audioout.h"

#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#define PLAT_VOL_MAX 20
#define PLAT_OUT_CAP 6
#define DAC "plughw:CARD=AUDIO,DEV=0"
#define BT  "bt_00_11_22_33_44_55"

static unsigned g_clk = 100000;
static int g_level, g_top = PLAT_VOL_MAX;   /* the launcher's, and its keys' ceiling */
static int g_game = -1, g_asked = -1;       /* a game's, and what it was asked for */
static int g_dac = 127;                     /* the output's own, of 127 */
static bool g_refuses;                      /* its mixer does not open */
static int g_followed;
static const char *g_link = "";

static unsigned plat_now_ms(void) { return g_clk; }
static int plat_volume_get(void) { return g_level; }
static void plat_volume_ceiling(int top) { g_top = top; }
static void plat_volume_nudge(int d)
{
	g_level += d;
	if (g_level < 0) g_level = 0;
	if (g_level > (d > 0 ? g_top : PLAT_VOL_MAX)) g_level = d > 0 ? g_top : PLAT_VOL_MAX;
}
static int plat_resident_volume(int *count) { *count = g_game < 0 ? 0 : PLAT_VOL_MAX + 1; return g_game; }
static bool plat_resident_volume_set(int v) { g_asked = v; return true; }
#if defined(PLAT_PIPEWIRE)
static void plat_sink_follow(bool game) { (void)game; g_followed++; }
#else
static const char *aout_link(const aout_state *s) { return aout_named(s) ? g_link : ""; }
static bool btvol_set(const char *out, int v)
{
	(void)out;
	if (g_refuses) return false;
	g_dac = v;
	return true;
}
#endif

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

int main(void)
{
	aout_state spk = on("", ""), dac = on(DAC, "");
	const char *out;

	g_level = 17;                /* the owner's, 2026-12-26 */
#if defined(PLAT_PIPEWIRE)
	out = child_volume(&spk);
	ck(out && g_level == 17 && g_top == 20, "PipeWire: the speaker is left alone");
	aout_limit_set(AOUT_USB, 50);
	child_volume(&dac);
	ck(g_level == 10 && g_top == 10, "PipeWire: a DAC's limit holds, for the keys too");
	ck(g_followed == 2, "PipeWire: and the level follows the output's own");
#else
	aout_state bt = on("", BT);

	(void)muse_arrived;             /* Muse's way in, not a child's */
	out = child_volume(&spk);
	ck(out && !strcmp(out, "Playback") && g_level == 17, "the speaker is left alone");

	g_link = "001/002#1";
	g_refuses = true;
	ck(!child_volume(&dac), "a DAC that has not taken a level yet is not given to the child");
	ck(g_level == 6, "and the level is at the cap already");
	g_refuses = false;
	g_clk += 100;
	ck(!child_volume(&dac), "nor until it is asked again");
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
	g_refuses = true;
	out = child_volume(&bt);
	ck(out && !strcmp(out, BT) && g_level == 6, "a headset is capped, and never waited for");
	g_refuses = false;

	child_volume(&spk);
	g_game_ticking = true;
	g_game = 17;
	g_link = "001/005#4";
	vlim_follow(AOUT_USB);
	bt_volume_follow(DAC, g_link);
	ck(g_asked == 4 && g_dac == 25, "in a Diatom game the cap goes to the game");
#endif
	(void)g_followed;
	(void)plat_now_ms;
	(void)g_link;
	(void)g_refuses;
	(void)g_asked;
	(void)g_dac;
	return fails != 0;
}
