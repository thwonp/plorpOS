/* SPDX-License-Identifier: MIT */
/* Host check that nobody can open a USB DAC or headset before it has its level
 * (plorpos-lxzb.48, .50): main.c's own look at the cards, bt_volume_follow and
 * aout_apply, cut out of it by the Makefile, on made-up cards and links. Every
 * holder is taken at its worst: it tries to open the last name it was told at
 * every step, as mpv and pico8sdl.so do when their device was lost. */
#include "../src/audioout.h"
#include "../src/outgate.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <utime.h>

#define PLAT_VOL_MAX 20
#define PLAT_OUT_CAP 6
#define W "build-native/og/"
#define DAC  "plughw:CARD=KA13,DEV=0"
#define SOFT "dacvol:CARD=KA13"
#define BT   "bt_00_11_22_33_44_55"

static unsigned g_clk = 100000, g_wakes;
static int g_level = 17, g_game = -1;
static char g_diatom[128] = "Playback", g_muse[128] = "Playback";   /* last told */
static bool g_heard;                        /* Muse plays */

/* The output. */
static int  g_out = 127;                    /* its own level, of 127 */
static bool g_refuses, g_mixerless;         /* its mixer does not open; it has no volume */
static int  g_believed;                     /* what mixer and driver think it has */

static unsigned plat_now_ms(void) { return g_clk; }
static unsigned plat_wakes(void) { return g_wakes; }
static int  plat_volume_get(void) { return g_level; }
static void plat_volume_ceiling(int top) { (void)top; }
static void plat_volume_nudge(int d) { g_level += d; }
static void plat_audio_jack_poll(void) {}
static int  plat_resident_volume(int *count) { *count = g_game < 0 ? 0 : PLAT_VOL_MAX + 1; return g_game; }
static bool plat_resident_volume_set(int v) { g_game = v; return true; }

static int btvol_usb_mixerless(const char *sink) { (void)sink; return g_refuses ? -1 : g_mixerless; }
static bool btvol_set(const char *out, int v, bool afresh)
{
	if (g_refuses || (g_mixerless && !strncmp(out, "plughw", 6))) return false;
	if (afresh || v != g_believed) g_out = v;
	g_believed = v;
	return true;
}

#include "outlook.inc"
#include "childvol.inc"

static aout_state aout_now(void)
{
	aout_state s = { .policy = AOUT_AUTO, .codec = "Playback" };

	s.bt_sink = aout_bt_sink();
	s.usb_sink = aout_usb_sink();
	return s;
}

static void cpu_gov_follow(bool game) { (void)game; }
static void eq_follow(aout_dest d) { (void)d; }
static bool musec_heard(void) { return g_heard; }
static void musec_pause(void) { g_heard = false; }
static void musec_sink(const char *dev) { snprintf(g_muse, sizeof g_muse, "%s", dev); }
static void musec_sink_again(void) {}
static bool musec_sink_settled(void) { return true; }
static void aout_tell_diatom(const aout_state *s, const char *dev, bool force, bool muse)
{
	(void)s; (void)force; (void)muse;
	snprintf(g_diatom, sizeof g_diatom, "%s", dev);
}
#include "outapply.inc"

static int fails;
static void ck(bool ok, const char *what)
{
	printf("  %s %s\n", ok ? "ok  " : "FAIL", what);
	if (!ok) fails++;
}

static void put(const char *path, const char *text)
{
	static time_t made = 1000000;
	struct utimbuf t = { made, made };
	FILE *f = fopen(path, "w");

	made++;
	if (!f) return;
	fputs(text, f);
	fclose(f);
	utime(path, &t);
}

static void unplug(void) { unlink(W "dev/controlC1"); put(W "proc/cards", " 0 [audiocodec     ]: audiocodec - audiocodec\n"); }
/* The same name, number and bus address each time, as on oakMOSS. */
static void plug(void)
{
	unlink(W "dev/controlC1");
	put(W "dev/controlC1", "");
	put(W "proc/cards", " 0 [audiocodec     ]: audiocodec - audiocodec\n                      audiocodec\n"
	                    " 1 [KA13           ]: USB-Audio - FiiO KA13\n                      FiiO KA13\n");
	g_out = 127;
	g_believed = -1;
}

static void link_down(void) { unlink(W "bt/hci0:12"); }
static void link_up(void) { link_down(); put(W "bt/hci0:12", ""); g_out = 127; g_believed = -1; }

/* What `name` is heard at if it is opened now; -1 the open is refused. */
static int opened(const char *name) { return outgate_ok(name) ? g_out : -1; }
static const char *tick(void)
{
	aout_state s = aout_now();

	g_clk += 8;
	return child_volume(&s);
}

int main(void)
{
	const char *out;
	int loud = 0;

	mkdir(W "proc", 0755); mkdir(W "proc/card1", 0755); mkdir(W "dev", 0755); mkdir(W "bt", 0755);
	put(W "proc/card1/usbbus", "003/002\n");
	unlink(W "bt_sink"); unlink(W "bt_vol"); unlink(OUTGATE_FILE); link_down(); unplug();
	(void)muse_arrived;

	ck(!strcmp(tick(), "Playback") && opened("Playback") >= 0 && opened("default") >= 0 && opened(NULL) >= 0,
	   "the codec is always there");
	plug();
	g_clk += 500;
	ck(opened(DAC) == -1, "a new DAC cannot be opened before the launcher looked");
	ck(!strcmp(tick(), DAC) && opened(DAC) == 38, "then it is at level 6");

	plug();
	ck(opened(DAC) == -1, "pulled and put back faster than the launcher looks: not opened");
	ck(!strcmp(tick(), DAC) && opened(DAC) == 38 && g_level == 6, "and at level 6 at the next look, not 0.5 s on");

	plat_volume_nudge(+3);
	tick();
	plug();                            /* in a sleep: the clock stands still */
	ck(opened(DAC) == -1, "the same in a sleep");
	g_wakes++;
	ck(!strcmp(tick(), DAC) && opened(DAC) == 38, "the look before the thaw sets it");

	plat_volume_nudge(+3);
	tick();
	g_out = 127;                       /* the kernel kept the card, the DAC lost its power */
	g_wakes++;
	ck(!strcmp(tick(), DAC) && opened(DAC) == 57 && g_level == 9, "a card kept over the sleep gets its level again, uncapped");
	g_out = 127;
	g_wakes++;
	g_refuses = true;
	ck(!strcmp(tick(), "Playback") && opened(DAC) == -1, "or is given up for the codec");
	g_refuses = false;
	g_clk += 2000;
	ck(!strcmp(tick(), DAC) && opened(DAC) == 38, "until it takes one, as a new one");

	unplug();
	tick();
	g_refuses = true;
	plug();
	g_clk += 500;
	tick();
	plat_volume_nudge(20 - g_level);   /* the speaker, meanwhile */
	g_refuses = false;
	g_clk += 2000;
	ck(!strcmp(tick(), DAC) && opened(DAC) == 38 && g_level == 6, "turned up on the speaker while it refused: still arrives at 6");

	/* A game and Muse+. */
	unplug();
	aout_apply(false);
	ck(!strcmp(g_diatom, "Playback"), "pulled: Diatom on the codec");
	g_refuses = g_game_ticking = true;
	g_game = 17;
	plug();
	g_clk += 500;
	aout_apply(false);
	ck(!strcmp(g_diatom, "Playback") && opened(DAC) == -1 && g_game == 6, "a DAC that refuses is not given to a game");
	g_refuses = false;
	g_clk += 2000;
	aout_apply(false);
	ck(!strcmp(g_diatom, DAC) && opened(DAC) == 38, "but once it took its level");
	g_game_ticking = false;
	g_game = -1;
	g_level = 17;
	unplug();
	aout_apply(false);
	g_refuses = g_heard = true;
	plug();
	g_clk += 500;
	aout_apply(false);
	ck(!strcmp(g_muse, "Playback") && !strcmp(g_diatom, "Playback"), "nor to Muse+");
	g_refuses = false;
	g_clk += 2000;
	aout_apply(false);
	ck(!strcmp(g_muse, DAC) && opened(DAC) == 38, "but once it took its level, Muse+ too");
	unplug();
	aout_apply(false);
	ck(!g_heard && !strcmp(g_muse, "Playback"), "pulled under the music: paused");

	/* No volume control of its own. */
	g_mixerless = g_refuses = true;
	plug();
	g_clk += 500;
	ck(!strcmp(tick(), "Playback"), "a mixer that does not open is not taken for one with a volume");
	g_refuses = false;
	g_clk += 2500;
	ck(!strcmp(tick(), SOFT) && opened(SOFT) == 38 && opened(DAC) == -1, "looked at again: through the software volume");
	g_mixerless = false;
	unplug();

	/* A headset, radio.sh's file as it is for up to a pass after a drop. */
	g_level = 17;
	link_up();
	put(W "bt_sink", BT "\n12\n");
	g_clk += 500;
	ck(opened(BT) == -1 && !strcmp(tick(), BT) && opened("plug:" BT) == 38, "a headset the same: level 6 first");
	link_down();
	ck(!strcmp(tick(), "Playback"), "dropped: the codec at once, whatever the file still says");
	link_up();
	ck(opened(BT) == -1, "back under the same handle: not opened");
	g_refuses = true;
	g_clk += 500;
	ck(!strcmp(tick(), "Playback"), "nor given while it refuses");
	g_refuses = false;
	g_clk += 2000;
	ck(!strcmp(tick(), BT) && opened(BT) == 38, "then at its level");
	/* The H700 publishes a stream, not a handle: a pad's link beside it. */
	put(W "bt_sink", BT "\n801/sep1/fd3\n");
	g_clk += 500;
	tick();
	plat_volume_nudge(+2);
	put(W "bt/hci0:13", "");
	g_clk += 500;
	ck(!strcmp(tick(), BT) && opened(BT) == 51, "a pad that connects changes nothing");
	unlink(W "bt/hci0:13");
	link_up();
	ck(opened(BT) == -1 && !strcmp(tick(), BT) && opened(BT) == 38, "the headset's own link does");
	unlink(W "bt_sink");
	g_clk += 500;
	ck(!strcmp(tick(), "Playback") && opened(BT) == -1, "and gone");

	/* All of it at random; a holder tries the last name it was told each time. */
	out = "Playback";
	srandom(48);
	if (!freopen("/dev/null", "w", stderr)) return 1;   /* its thousands of log lines */
	for (int i = 0; i < 200000; i++) {
		static char held[128] = DAC;

		switch (random() % 12) {
		case 0: plug(); break;
		case 1: unplug(); break;
		case 2: g_wakes++; if (random() % 2) g_out = 127; out = tick(); break;
		case 3: g_refuses = !g_refuses; break;
		case 4: g_clk += 700; break;
		case 5: if (g_level < (strcmp(out, "Playback") ? 9 : 20)) plat_volume_nudge(+1); break;
		default: out = tick(); break;
		}
		snprintf(held, sizeof held, "%s", strcmp(out, "Playback") ? out : DAC);
		if (access(W "dev/controlC1", F_OK) == 0 && opened(held) > 57) loud++;
	}
	printf("  (%d loud of 200000)\n", loud);
	ck(loud == 0, "no order of plugs, sleeps and refusals opens a DAC louder than it was set");
	return fails != 0;
}
