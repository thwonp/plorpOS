/* SPDX-License-Identifier: MIT */
/* Host check that nobody can open a USB DAC or headset before it has its level
 * (plorpos-lxzb.48, .50): main.c's own look at the cards, bt_volume_follow and
 * aout_apply, cut out of it by the Makefile, on made-up cards and links. Every
 * holder is taken at its worst: it tries to open the last name it was told at
 * every step, as mpv and pico8sdl.so do when their device was lost. A headset
 * has btplayer's own logic (src/btlevel.h) on a made-up BlueZ and bluealsa. */
#include "../src/audioout.h"
#include "../src/outgate.h"

#include <dirent.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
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

/* A headset, BlueZ's transport and bluealsa's PCM for it. */
static struct {
	bool up;               /* it has a transport */
	int  own;              /* what the headset is at, 0..127 */
	int  volume;           /* the transport's Volume; -1 none */
	bool deaf;             /* it answers no set */
	int  step;             /* it rounds up to these; 0: any level */
	bool old;              /* BlueZ 5.54: Volume is what was asked */
	bool soft, nosoft;     /* SoftVolume; it cannot be switched on */
	int  scale;            /* bluealsa's own volume of the PCM */
	int  sent;             /* the last level bluealsa tried to send (4.x skips it) */
} H;
static char g_fd[64] = "/org/bluez/hci0/dev_00_11_22_33_44_55/sep1/fd0";
static int  g_loudest;     /* since it was last set to 0, by a holder that keeps it open */
static bool g_open;

static int heard(void)
{
	double db = (H.own - 127) * 51.0 / 127;

	if (H.soft) db += H.scale > 0 ? 10 * log2(H.scale / 127.0) : -96;
	return db < -51 ? 0 : (int)(127 + db * 127 / 51 + 0.5);
}
static void listen(void) { if (g_open && heard() > g_loudest) g_loudest = heard(); }

static long now_ms(void) { return g_clk; }
static void btl_wait(int ms) { g_clk += ms; }
static void btl_quiet(int ms) { (void)ms; }
static int  btl_volume(const char *tr) { return H.up && !strcmp(tr, g_fd) ? H.volume : -1; }
static bool btl_volume_set(const char *tr, int v)
{
	if (btl_volume(tr) < 0) return false;
	if (!H.deaf) H.own = H.step ? (v + H.step - 1) / H.step * H.step : v;
	if (H.own > 127) H.own = 127;
	if (H.old) H.volume = v;
	else if (!H.deaf) H.volume = H.own;
	listen();
	return true;
}
static bool btl_soft_set(const char *tr, bool on)
{
	if (!H.up || strcmp(tr, g_fd) || (on && H.nosoft)) return false;
	H.soft = on;
	listen();
	return true;
}
static bool btl_find(const char *pcm, char *tr, size_t n)
{
	(void)pcm;
	if (H.up) snprintf(tr, n, "%s", g_fd);
	return H.up;
}
#define BTL_WANT W "bt_want"
#define BTL_MODE W "bt_mode"
#include "../src/btlevel.h"

/* bluealsa's mixer: "done", whether the headset heard of it or not. */
static void bluealsa_set(int v)
{
	if (v == H.scale) return;                 /* alsa-lib's own skip */
	H.scale = v;
	listen();
	if (H.soft || v == H.sent) return;
	H.sent = v;
	btl_volume_set(g_fd, v);
}

static bool btvol_set(const char *out, int v, bool afresh)
{
	if (!strncmp(out, "bt_", 3)) {
		if (g_refuses || !H.up) return false;
		if (afresh) bluealsa_set(v > 0 ? v - 1 : 1);
		bluealsa_set(v);
		return true;
	}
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

/* Its transport: `volume` -1 is one BlueZ knows no volume of. */
static void stream_down(void) { H.up = g_open = false; btl_gone(g_fd); }
static void stream_up(int own, int volume)
{
	static int fd;

	if (H.up) stream_down();
	snprintf(strrchr(g_fd, '/'), 16, "/fd%d", ++fd);
	H.up = true;
	H.own = own;
	H.volume = volume;
	H.soft = false;
	H.scale = H.sent = 127;
	btl_added(g_fd);
}
static void link_down(void) { unlink(W "bt/hci0:12"); stream_down(); }
static void link_up(void) { link_down(); put(W "bt/hci0:12", ""); stream_up(127, 127); }

/* What `name` is heard at if it is opened now; -1 the open is refused. */
static int opened(const char *name)
{
	if (!outgate_ok(name)) return -1;
	return name && strstr(name, "bt_") ? heard() : g_out;
}
static const char *tick(void)
{
	aout_state s = aout_now();

	g_clk += 8;
	return child_volume(&s);
}
/* btplayer's look() at a new transport, 2 s old and without a volume: mend()
 * reads no signals for a second, and this headset makes its stream anew then. */
static bool g_remakes, g_always;            /* once; at every mend */
static void bt_look(void)
{
	struct btl_transport *t = btl_at(g_fd);

	if (!t || !t->due || now_ms() < t->due) return;
	t->due = 0;
	if (H.volume >= 0 || t->stage) return;
	for (int ms = 0; ms < 1000; ms += 40, g_clk += 32) {
		if (g_remakes && ms == 480) {
			H.soft = false;
			H.scale = H.sent = 127;
		}
		tick();
		if (opened(BT) >= 0) g_open = true;
		listen();
	}
	btl_mended(t->path);
	t->stage = 1;
	if (!g_remakes) return;
	g_remakes = g_always;
	btl_added(g_fd)->due = now_ms() + 2000;
	g_open = false;
}
/* `ms` of the launcher and btplayer, with a holder that opens the headset as
 * soon as it may and keeps it. */
static const char *run(int ms)
{
	const char *out = "";

	for (unsigned until = g_clk + ms; (int)(until - g_clk) > 0; g_clk += 42) {
		out = tick();
		btl_follow();
		bt_look();
		if (opened(BT) >= 0) g_open = true;
		listen();
	}
	return out;
}
static bool near(int v) { return v >= 34 && v <= 40; }      /* level 6, 38, by a few */
/* A headset switched on, from its link to level 6 on the launcher. */
static void arrive(int own, int volume)
{
	link_down();
	run(600);
	plat_volume_nudge(17 - g_level);
	memset(&H, 0, sizeof H);
	g_loudest = 0;
	put(W "bt/hci0:12", "");
	stream_up(own, volume);
}

int main(void)
{
	const char *out;
	int loud = 0;

	mkdir(W "proc", 0755); mkdir(W "proc/card1", 0755); mkdir(W "dev", 0755); mkdir(W "bt", 0755);
	put(W "proc/card1/usbbus", "003/002\n");
	unlink(W "bt_sink"); unlink(W "bt_vol"); unlink(W "bt_want"); unlink(W "bt_mode"); unlink(OUTGATE_FILE); link_down(); unplug();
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
	put(W "bt_sink", BT "\n12\n");
	arrive(127, 127);
	ck(opened(BT) == -1 && !strcmp(run(600), BT) && near(opened("plug:" BT)) && !H.soft, "a headset the same: level 6 first");
	link_down();
	ck(!strcmp(tick(), "Playback"), "dropped: the codec at once, whatever the file still says");
	link_up();
	ck(opened(BT) == -1, "back under the same handle: not opened");
	g_refuses = true;
	ck(!strcmp(run(600), "Playback"), "nor given while it refuses");
	g_refuses = false;
	ck(!strcmp(run(2500), BT) && near(opened(BT)), "then at its level");
	/* The H700 publishes a stream, not a handle: a pad's link beside it. */
	put(W "bt_sink", BT "\n801/sep1/fd3\n");
	run(1200);
	plat_volume_nudge(+2);
	put(W "bt/hci0:13", "");
	ck(!strcmp(run(600), BT) && opened(BT) == 51, "a pad that connects changes nothing");
	unlink(W "bt/hci0:13");
	link_up();
	ck(opened(BT) == -1 && !strcmp(run(600), BT) && near(opened(BT)), "the headset's own link does");

	/* One that does not take it, at full by its own buttons (plorpos-lxzb.50). */
	put(W "bt_sink", BT "\n12\n");
	arrive(127, -1);
	ck(!strcmp(run(1500), "Playback") && opened(BT) == -1, "no volume yet: not opened");
	ck(!strcmp(run(1500), BT) && H.soft && near(opened(BT)), "none after 2 s: turned down here, level 6");
	plat_volume_nudge(+4);
	run(300);
	ck(heard() >= 60 && heard() <= 67, "the keys move it");
	plat_volume_nudge(-10);
	run(300);
	ck(heard() == 0, "down to nothing");
	plat_volume_nudge(+6);
	run(300);
	g_loudest = 0;
	H.volume = 127;
	btl_at(g_fd)->late = true;
	ck(!strcmp(run(1500), BT) && !H.soft && near(heard()), "it reports late: its own volume, not lowered twice");
	ck(g_loudest <= 40, "and no louder on the way");
	plat_volume_nudge(+2);
	run(300);
	ck(H.own == 51, "the keys go to the headset now");

	arrive(127, -1);
	run(3000);
	H.volume = 127;
	H.deaf = true;
	btl_at(g_fd)->late = true;
	ck(!strcmp(run(2500), BT) && H.soft && near(g_loudest), "a report from one that takes nothing: still turned down here");
	arrive(127, 127);
	H.deaf = true;
	ck(!strcmp(run(3000), BT) && H.soft && near(g_loudest), "the same from the start");
	arrive(40, 40);
	H.deaf = true;
	run(3000);
	ck(H.soft && g_loudest <= 40, "also when it says it is there already");

	arrive(127, -1);
	H.nosoft = true;
	ck(!strcmp(run(15000), "Playback") && opened(BT) == -1, "neither way: never opened");
	H.nosoft = false;
	ck(!strcmp(run(1000), BT) && near(g_loudest), "until one works");

	for (int step = 8; step <= 9; step++)
		for (int own = 0; own <= 127; own++) {
			arrive(own, own);
			H.step = step;
			if (strcmp(run(700), BT) || H.soft || g_loudest > 45) loud++;
		}
	ck(!loud, "one with 15 or 16 steps, wherever it was: its own volume, a step over at most");
	arrive(127, 127);
	H.old = true;
	ck(!strcmp(run(700), BT) && !H.soft && near(g_loudest), "BlueZ 5.54");
	arrive(0, 0);
	ck(!strcmp(run(700), BT) && near(g_loudest) && near(H.own), "one at nothing comes up to level 6");

	/* And while btplayer asks for the volume again, reading nothing. */
	arrive(127, -1);
	btl_at(g_fd)->due = now_ms() + 2000;
	g_remakes = true;
	run(3500);
	ck(!g_remakes && g_loudest <= 40, "a new stream while btplayer is busy with it: not heard at its own level");
	ck(!strcmp(run(4000), BT) && H.soft && near(opened(BT)), "used after, turned down");

	/* Review 20, S2: and one that does so every time. */
	run(10000);
	arrive(127, -1);
	btl_at(g_fd)->due = now_ms() + 2000;
	g_remakes = g_always = true;
	ck(!strcmp(run(9000), BT) && H.soft && near(opened(BT)), "one that makes a new stream each time it is asked: used all the same");
	ck(g_loudest <= 40, "never at its own level");
	g_remakes = g_always = false;

	/* Its stream made anew on the link it had: the launcher sees no change. */
	arrive(127, -1);
	run(3000);
	stream_up(127, -1);
	ck(opened(BT) == -1, "a new stream on the same link: closed");
	run(3500);
	ck(near(opened(BT)) && near(g_loudest) && H.soft, "and turned down again");
	/* The kernel looked at the node anew: another time, the same number. */
	{
		struct utimbuf t = { 7, 7 };

		utime(W "bt/hci0:12", &t);
	}
	ck(opened(BT) == -1, "the node's time changed: the permit is stale");
	ck(!strcmp(run(700), BT) && near(opened(BT)), "but renewed, not refused for good");

	/* btplayer started anew under it, and one that never answers. */
	memset(g_tr, 0, sizeof g_tr);
	run(3500);
	ck(near(opened(BT)) && g_loudest <= 40, "btplayer started anew");
	arrive(127, 127);
	ck(!strcmp(tick(), "Playback"), "no answer yet: the codec");
	for (int i = 0; i < 2000; i++) out = tick();
	ck(!strcmp(out, "Playback") && opened(BT) == -1, "no btplayer: never opened");

	/* Everything at random, for a headset. */
	srandom(50);
	if (!freopen(W "log", "w", stderr)) return 1;
	loud = 0;
	int stuck = 0;
	for (int i = 0; i < 20000; i++) {
		switch (random() % 16) {
		case 0: link_down(); break;
		case 1: if (!H.up) { link_up(); H.volume = random() % 2 ? 127 : -1; H.deaf = random() % 3 == 0; } break;
		case 2: if (H.up) stream_up(127, random() % 2 ? 127 : -1); break;
		case 3: if (H.up && H.volume < 0 && btl_at(g_fd)) { H.volume = H.own; btl_at(g_fd)->late = btl_at(g_fd)->mode == BTL_SOFT; } break;
		case 4: H.nosoft = random() % 4 == 0; break;
		case 5: g_refuses = random() % 4 == 0; break;
		case 6: g_wakes++; break;
		case 7: if (g_level < 6) plat_volume_nudge(+1); break;
		case 8: if (g_level > 0) plat_volume_nudge(-1); break;
		default: run((int)(random() % 900)); break;
		}
		if (g_level > 6) plat_volume_nudge(6 - g_level);
		g_loudest = 0;
		if (opened(BT) > 40) loud++;
		run(42);
		if (g_loudest > 40) loud++;
		if (i % 50 == 0 && H.up) {
			g_refuses = H.nosoft = false;
			if (strcmp(run(6500), BT) || !g_open) stuck++;
		}
	}
	printf("  (%d loud of 20000, %d unused)\n", loud, stuck);
	ck(loud == 0, "no order of streams, reports and refusals opens a headset louder than it was set");
	ck(!stuck, "nor leaves one unused that can be turned down");
	loud = 0;
	g_refuses = false;
	link_down();
	run(600);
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
