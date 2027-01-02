/* SPDX-License-Identifier: MIT */
/* Host check of the level a new DAC or headset gets on the PipeWire ports
 * (plorpos-lxzb.44): main.c's vlim_follow and child_volume, platform.c's
 * volume keys and the port's own output code, cut out of them by the Makefile,
 * on a made-up PipeWire. A DAC is plugged in during a video, and a key pressed
 * or the tick run at every single command of the route thread. Built for
 * platform_gkd.c (GKD, RG DS) and platform_rotate.c. */
#include "../src/audioout.h"

#include <linux/input.h>
#include <poll.h>
#include <pthread.h>
#include <spawn.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#define PLAT_PIPEWIRE 1
#define PLAT_VOL_MAX 20
#define VOL_MAX PLAT_VOL_MAX
#define PLAT_OUT_CAP 6
#define SPK_NAME "alsa_output.platform-codec"
#ifndef PWVOL_GATE
#define PWVOL_GATE true          /* false: as before outgate.sh, for a look at old code */
#endif

/* ---- the made-up PipeWire: two sinks, a default, levels of 20 -------------- */
static const char *g_name = "alsa_output.usb-Some_DAC";
static pthread_mutex_t pw = PTHREAD_MUTEX_INITIALIZER;
static int  g_spk = 17, g_dac = 20;
static bool g_in, g_def_dac;     /* the DAC is there; it is the default */
static int  g_serial = 50;       /* the DAC's */
static bool g_gate;              /* outgate.sh's rule: silent until opened */
static int  g_loud;              /* the loudest the DAC was heard at */
static bool g_nudge;             /* and a step up on it was heard */
static int  g_steps;             /* a headset with so many volume steps, 0 fine ones */
static bool g_up, g_split;       /* it rounds up; only its node shows that, not wpctl */
static int  g_pct;               /* and is at, in percent */
static int  g_noid;              /* so many long lists without object ids */
static bool g_deaf;              /* sets by id don't reach the DAC */
static int  g_late = -1;         /* its own level, restored after the first cap */
static char g_conf[64];          /* the default last set, which PipeWire goes back to */
static int  g_lost;              /* so many level sets still that come to nothing */
static bool g_set;               /* a level went to the DAC through the default */
static int  g_calls, g_hook_at;  /* the route thread's commands; act at this one */
static void (*g_hook)(void);
static __thread bool on_route;

static int dac_pct(void) { return g_steps ? g_pct : g_dac * 5; }

static void heard(void)
{
	int lv = (dac_pct() * 20 + 50) / 100;

	if (g_in && g_def_dac && !g_gate && lv > g_loud) g_loud = lv;
}

/* The headset takes the step next to what it is told, and says that one. */
static void dac_put(int v)
{
	g_dac = v;
	if (g_steps) {
		double k = v / 20.0 * g_steps;
		g_pct = (int)((int)(k + (g_up ? 0.999 : 0.5)) * 100.0 / g_steps + 0.5);
	}
}

static void called(void)
{
	if (on_route && ++g_calls == g_hook_at && g_hook) {
		on_route = false;
		g_hook();
		on_route = true;
	}
}

static FILE *fake_popen(const char *cmd, const char *mode)
{
	char out[512] = "";
	(void)mode;

	called();
	pthread_mutex_lock(&pw);
	if (strstr(cmd, "list short sinks")) {
		int n = snprintf(out, sizeof out, "40\t" SPK_NAME "\tPipeWire\n");
		if (g_in) snprintf(out + n, sizeof out - n, "%d\t%s\tPipeWire\n", g_serial, g_name);
	} else if (strstr(cmd, "list sinks"))
		snprintf(out, sizeof out, "\tName: " SPK_NAME "\n\tVolume: mono: 1 / %d%% / 0 dB\n\t\tobject.id = \"30\"\n"
		         "\tName: %s\n\tVolume: front-left: 1 /  %d%% / 0 dB\n\t\t%s = \"31\"\n",
		         g_spk * 5, g_name, dac_pct(), g_noid > 0 && g_noid-- ? "x" : "object.id");
	else if (strstr(cmd, "get-default-sink"))
		snprintf(out, sizeof out, "%s\n", g_def_dac ? g_name : SPK_NAME);
	else if (strstr(cmd, "get-volume"))
		snprintf(out, sizeof out, "Volume: %.2f\n",
		         (strstr(cmd, " 31 ") || (strstr(cmd, "@DEFAULT") && g_def_dac) ? (g_split ? g_dac * 5 : dac_pct()) : g_spk * 5) / 100.0);
	pthread_mutex_unlock(&pw);
	FILE *f = tmpfile();
	fputs(out, f);
	rewind(f);
	return f;
}

static int fake_spawn(pid_t *pid, const char *file, const void *fa, const void *at,
                      char *const argv[], char *const envp[])
{
	(void)file; (void)fa; (void)at; (void)envp;
	*pid = 0;
	called();
	pthread_mutex_lock(&pw);
	if (!strcmp(argv[0], "sh")) { if (strstr(argv[2], "pw-cli s $0") && !strcmp(argv[3], "31")) g_gate = argv[4] && atof(argv[4]) == 0; }
	else if (!strcmp(argv[1], "set-sink-volume")) {
		if (!strcmp(argv[2], SPK_NAME)) g_spk = atoi(argv[3]) / 5;
	}
	else if (!strcmp(argv[1], "set-default-sink")) {
		g_def_dac = !strcmp(argv[2], g_name);
		snprintf(g_conf, sizeof g_conf, "%s", argv[2]);
	}
	else if (!strcmp(argv[1], "set-volume") && g_lost > 0) g_lost--;
	else if (!strcmp(argv[1], "set-volume") && !strchr(argv[3], '+') && !strchr(argv[3], '-')) {
		bool def = !strcmp(argv[2], "@DEFAULT_AUDIO_SINK@"), dac = def ? g_def_dac : !strcmp(argv[2], "31");
		int v = (int)(atof(argv[3]) * (strchr(argv[3], '%') ? 0.2 : 20.0) + 0.5);

		if (!dac) g_spk = v;
		else if (def || !g_deaf) dac_put(v);
		if (dac && !def && g_late >= 0) { dac_put(g_late); g_late = -1; }
		if (dac && def) g_set = true;
	}
	else if (!strcmp(argv[1], "set-volume") && strchr(argv[3], '+') && !strcmp(argv[2], "31"))
		g_nudge |= g_in && g_def_dac && !g_gate;
	heard();
	pthread_mutex_unlock(&pw);
	return 0;
}

static void fake_wait(pid_t p, int *st, int fl) { (void)p; (void)fl; *st = 0; }

/* The volume worker has nothing to do while it is in here and no level waits. */
static bool g_idle;
static void fake_cond_wait(pthread_cond_t *c, pthread_mutex_t *m)
{
	g_idle = true;
	pthread_cond_wait(c, m);
	g_idle = false;
}

static inline int no_wait(unsigned us) { (void)us; return 0; }

/* The GKD's jack watch: a look at every wait, until it has had enough. */
static __thread int g_looks;
static __thread unsigned g_waited;
static __thread void (*g_look)(void);
__attribute__((unused)) static int look_wait(unsigned us)
{
	g_waited += us;
	if (!g_look) return 0;
	g_look();
	if (!--g_looks) pthread_exit(NULL);
	return 0;
}

#define pthread_cond_wait fake_cond_wait
#define popen fake_popen
#define pclose fclose
#define posix_spawnp fake_spawn
#define fopen(p, m) ((FILE *)NULL)          /* no notes for a Muse */
#define waitpid fake_wait

/* ---- the launcher around it ------------------------------------------------ */
static unsigned g_clk = 100000;
static int g_game = -1, g_asked = -1;       /* a game's level, and what it was asked for */
static int mixer_fd = 0, cur_vol = 17;

static unsigned plat_now_ms(void) { return g_clk; }
static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
static int g_saved = -1;                    /* in the settings */
static void levels_save(void) { g_saved = cur_vol; }
static int g_bar;                           /* the volume bar, shown so often */
static void plat_osd_show(int k, int v, int m) { (void)k; (void)v; (void)m; g_bar++; }
static int plat_resident_volume(int *count) { if (count) *count = g_game < 0 ? 0 : PLAT_VOL_MAX + 1; return g_game; }
static bool plat_resident_volume_set(int v) { g_asked = v; return true; }
int plat_volume_get(void);
void plat_volume_nudge(int delta);
void plat_volume_ceiling(int top);
static bool g_cable;             /* in the GKD's own socket */
__attribute__((unused)) static bool plat_headphones_present(void) { return g_cable; }
__attribute__((unused)) static bool musec_heard(void) { return false; }
#define fprintf(f, ...) ((void)0)           /* the port's log lines */
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-parameter"
#define usleep look_wait
#include "pwvol-port.inc"
#undef usleep
#include "pwvol-keys.inc"
#pragma GCC diagnostic pop
#undef fprintf
static void plat_audio_jack_poll(void) { }  /* as on these ports */
#include "childvol.inc"

#ifdef PWVOL_gkd
/* Speaker to Auto with a cable in: what the headphones were heard at. */
static uint32_t g_pins[JACK_EXT + 1];
static int      g_phones = -1;     /* the loudest */
static unsigned g_quiet;           /* waited since the level came down */
static void jack_look(void)
{
	if (g_pins[JACK_DR_L] >> JACK_HP_CON & 1 && g_spk > g_phones) g_phones = g_spk;
	if (g_spk > 6) g_waited = 0;
	if (!(g_pins[JACK_DR_L] >> JACK_HP_CON & 1)) g_quiet = g_waited;
}
static void *jack_run(void *arg)
{
	g_looks = 200;
	g_look = jack_look;
	return jack_worker(arg);
}
#endif

static int g_on;
static void route_look(bool dirty)
{
	struct pollfd p = { -1, POLLIN, 0 };
	char buf[] = "";
	int on = g_on;

	on_route = true;
#include "pwvol-look.inc"
	on_route = false;
	g_on = on;
}

/* ---- a video, and what happens in it --------------------------------------- */
static bool g_hooked;

#ifdef PWVOL_rotate
#define vol_ready true
#endif
/* Until the volume worker is done, or held up by the route thread. */
static void settle(void)
{
	bool done = false;

	for (int i = 0; !done && (!g_hooked || i < 20); i++) {
		pthread_mutex_lock(&vol_mu);
		done = g_idle && (vol_want < 0 || !vol_ready);
		pthread_mutex_unlock(&vol_mu);
		if (!done) usleep(50);
	}
}

static void tick(void)
{
	aout_state s = { .policy = route_speaker_only ? AOUT_SPEAKER : AOUT_AUTO, .wired = g_cable, .codec = "",
	                 .usb_sink = plat_usb_audio() ? "usb" : "", .bt_sink = plat_bt_audio() ? "bluetooth" : "" };

	g_clk += 100;
	child_volume(&s);
	settle();
}

static int g_key;
static void key(void)   { if (g_key) plat_volume_nudge(g_key); settle(); }
static void hook(void)  { g_hooked = true; tick(); key(); tick(); g_hooked = false; }

/* The route thread's looks, 250 ms apart, until the new output is open: at most
 * so long. Returns how long. */
static int hold(int ms)
{
	int t = 0;

	for (; t < ms && g_gate; t += 250) { g_clk += 250; route_look(true); }
	return t;
}

/* In use: a second of ticks, and of the looks there are for a change. */
static void second(void)
{
	for (int i = 0; i < 10; i++) { tick(); route_look(i % 3 == 0); }
}

/* A new one, after a while on the speaker. */
static void plug(int spk, int stored, int limit)
{
	aout_limit_set(!strncmp(g_name, "bluez", 5) ? AOUT_BT : AOUT_USB, limit);
	g_in = g_def_dac = false;
	route_look(true);
	second();
	plat_volume_nudge(spk - plat_volume_get());
	settle();
	second();
	g_in = true; dac_put(stored); g_serial++; g_gate = PWVOL_GATE; g_loud = 0;
	route_look(true);
}

/* platform.c's sleep, with what happens in the dark in its first wait. */
static void (*g_dark)(void);
static unsigned light_wakes, pwr_since, resume_at;
static int g_terminating, cur_bright;
static void plat_input_flush(void) { }
static void backlight_off(void) { }
static void apply_brightness(int b) { (void)b; }
static void plat_resident_flush(unsigned ms) { (void)ms; }
static bool plat_resident_saving(void) { return false; }
static void plat_battery(int *pct, bool *charging) { (void)pct; *charging = true; }
static bool plat_usb_host(void) { return false; }
static bool plat_sleep(void) { return true; }
static bool power_key_within(int ms, int fd) { (void)ms; (void)fd; settle(); if (g_dark) g_dark(); return true; }
#define PLAT_SUSPEND_AFTER_S 120
#define sync() ((void)0)
#include "pwvol-sleep.inc"
#undef sync

static void out(void)  { g_in = g_def_dac = false; route_look(true); }
static void in(void)   { g_in = true; g_serial++; g_gate = PWVOL_GATE; route_look(true); hold(6000); }
static void out_in(void) { out(); in(); }

typedef struct { int first, end, peak, back, level, loud; bool set; } result;

/* `stored`: the DAC's own level. `at`: the command of the route thread at which
 * the tick runs and the key is pressed, 0 right after the last one. `early`: it
 * is the default as soon as it is there (GKD, RG DS), not once set. */
static result film(int spk, int stored, int limit, int at, int keyed, bool early)
{
	result r = { 0 };

	aout_limit_set(!strncmp(g_name, "bluez", 5) ? AOUT_BT : AOUT_USB, limit);
	g_in = g_def_dac = false;
	route_look(true);
	for (int i = 0; i < 8; i++) tick();
	plat_volume_nudge(spk - plat_volume_get());
	settle();
	route_look(true);
	for (int i = 0; i < 8; i++) tick();

	g_in = true; g_def_dac = early; dac_put(stored); g_serial++; g_set = false;
	g_gate = PWVOL_GATE; g_loud = 0;
	pthread_mutex_lock(&pw); heard(); pthread_mutex_unlock(&pw);
	g_calls = 0; g_hook_at = at; g_hook = hook; g_key = keyed;
	route_look(true);
	hold(6000);
	g_hook = NULL;
	r.first = g_dac;
	if (!at) key();
	for (int i = 0; i < 12; i++) {
		tick();
		if (g_dac > r.peak) r.peak = g_dac;
		route_look(false);                  /* the sets are sink changes */
		if (i % 3 == 0) route_look(true);
	}
	r.end = g_dac;
	r.level = plat_volume_get();
	r.set = g_set;
	r.loud = g_gate ? -1 : g_loud;

	g_in = g_def_dac = false;               /* out again */
	route_look(true);
	for (int i = 0; i < 8; i++) tick();
	r.back = g_spk;
	return r;
}

static void start(void)
{
	pthread_t t;

	pthread_create(&t, NULL, vol_worker, NULL);
#ifndef PWVOL_rotate
	starting = false;                       /* boot() has that */
	vol_ready = true;
#endif
#ifdef PWVOL_rgds
	(void)rgds_jack_worker;                 /* wiredwalk-check's */
#endif
}

#ifndef PWVOL_rotate
/* A start (plorpos-lxzb.68): the speaker at `sys`, `saved` in the settings. The
 * first `lost` sets fail; at look `late` the system sets its level again; `keys`
 * steps in the first look; `dac` there already, with a level of its own, pulled
 * again after 5 s when `pull`. False: a level but the player's was saved. */
static bool boot(int sys, int saved, int lost, int late, int keys, int dac, bool pull)
{
	int want = saved + keys;
	bool kept = true;

	pthread_mutex_lock(&vol_mu);
	starting = true;
	vol_ready = start_again = out_new = false;
	start_first = start_right = 0;
	vol_want = vol_last = sink_level = -1;
	pthread_mutex_unlock(&vol_mu);
	nouts = 0;
	out_id[0] = builtin_sink[0] = '\0';
	sink_holding = route_usb = false;
	g_on = 0;
#ifdef PWVOL_rgds
	spk_serial = spk_own = -1;
#endif
	g_name = "alsa_output.usb-Some_DAC";
	aout_limit_set(AOUT_USB, 80);
	g_spk = sys;
	g_in = g_def_dac = dac >= 0;
	g_serial++;
	g_gate = true;
	g_loud = 0;
	if (dac >= 0) dac_put(dac);
	g_lost = lost;
	g_saved = saved;
	apply_volume(saved);                    /* plat_settings_init */
	for (int i = 0; i < 80; i++) {
		if (i == 1 && keys) { plat_volume_nudge(keys); settle(); }
		if (i == late) g_spk = sys;
		if (i == 20 && pull) g_in = g_def_dac = false;
		g_clk += 150;
		route_look(!i || i == late || (i == 1 && keys) || (i == 20 && pull) || sink_holding);
		tick();                             /* 100 ms */
		if (dac < 0) kept &= g_saved == saved || g_saved == want;
	}
	return kept;
}
#endif

#if !defined(PWVOL_NO_MAIN)
static int fails;
static void ck(bool ok, const char *what)
{
	printf("  %s %s\n", ok ? "ok  " : "FAIL", what);
	if (!ok) fails++;
}

int main(void)
{
	static const char *const NAME[] = { "alsa_output.usb-Some_DAC", "bluez_output.00_11" };
	static const int LIMIT[] = { 100, 80, 50, 30, 10 };
	bool arrive = true, keys = true, down = true, low = true, spk = true, quiet = true;
	bool silent = true, noid = true, deaf = true, late = true, back = true;
	result r;

	start();
	for (int n = 0; n < 2; n++) for (int early = 0; early < 2; early++) {
		g_name = NAME[n];
		for (int l = 0; l < 5; l++) {
			int top = LIMIT[l] * 20 / 100, cap = top < 6 ? top : 6;

			for (int at = 0; at < 90; at += LIMIT[l] == 80 || at < 9 ? 1 : 7) {
				r = film(17, 20, LIMIT[l], at, 0, early);
				arrive &= r.end == cap && r.peak == cap && r.level == cap;
				spk &= r.back == 17;
				silent &= r.loud == cap;
				/* A key while the launcher is still looking may be lost: never louder. */
				r = film(17, 20, LIMIT[l], at, +1, early);
				keys &= r.peak <= (cap < top ? cap + 1 : cap) && r.end >= cap && r.level == r.end;
				if (!at) keys &= r.end == (cap < top ? cap + 1 : cap);
				r = film(17, 20, LIMIT[l], at, -1, early);
				down &= r.peak <= cap && r.end >= cap - 1 && r.level == r.end;
				if (!at) down &= r.end == cap - 1;
			}
		}
		r = film(17, 3, 80, 0, 0, early);
		low &= r.end == 3 && r.peak == 3 && r.back == 17;
		r = film(2, 20, 80, 0, 0, early);
		quiet &= r.end == 6 && r.back == 2;
		back &= !strcmp(g_conf, SPK_NAME);

		g_noid = 2;
		r = film(17, 20, 80, 0, 0, early);
		noid &= r.end == 6 && r.loud == 6 && r.level == 6 && r.back == 17;
		g_noid = 0;
		g_late = 16;
		r = film(17, 20, 80, 0, 0, early);
		late &= r.end == 6 && r.loud == 6 && r.level == 6 && r.back == 17;
		g_late = -1;
		g_deaf = true;
		r = film(17, 20, 80, 0, 0, early);
		deaf &= r.loud == (PWVOL_GATE ? -1 : 0) && r.back == 17;
		g_deaf = false;
	}
	ck(arrive, "a new DAC or headset is at the arrival level, or its limit if lower, and stays there");
	ck(keys, "Volume Up straight after goes one step up from there, not past a limit");
	ck(down, "and Volume Down one step down");
	ck(low, "one that comes quieter is not raised");
	ck(spk, "the speaker is back at its own level when it goes");
	ck(quiet, "also when that was a quiet one");
	ck(silent, "it is not heard before it is at that level");
	ck(noid, "nor when PipeWire does not list its id at first");
	ck(late, "nor when its stored level comes back after the cap");
	ck(deaf, "one that takes no level is not used");
	ck(back, "once it went, the speaker is the default to go back to");

	/* Review 18, M1: the headset says its own volume, full, so long after it came. */
	{
		static const int AT[] = { 500, 2000, 3500, 5000, 7000, 11000 };
		bool held = true, set = true, mine = true, game = true, wait = true;

		g_name = NAME[1];
		for (int i = 0; i < 6; i++) for (int n = 0; n < 2; n++) {
			plug(17, 6, 100);
			int t = hold(AT[i]);
			if (AT[i] < 4000) {
				held &= g_gate;
				dac_put(20);
				hold(6000);
				second();
				held &= !g_gate && g_loud == 6 && g_dac == 6 && plat_volume_get() == 6;
				continue;
			}
			wait &= t >= 3750 && t <= 4250;
			second();
			/* The player's own keys first, in one of the two. */
			for (int k = 0; k < 3 * n; k++) { plat_volume_nudge(1); settle(); route_look(false); }
			second();
			mine &= g_dac == 6 + 3 * n && plat_volume_get() == g_dac;
			for (; t < AT[i]; t += 1000) second();
			dac_put(20);
			route_look(false);
			set &= g_dac == 6 + 3 * n;
			second();
			set &= g_dac == 6 + 3 * n && plat_volume_get() == g_dac;
			for (int k = 0; k < 12; k++) second();
			dac_put(12);                    /* its own buttons, later on */
			second();
			mine &= g_dac == 12 && plat_volume_get() == 12;
		}
		/* In a Diatom game: its keys go to PipeWire, and its line comes first. */
		plug(17, 6, 100);
		hold(6000);
		second();
		for (int k = 7; k < 12; k++) {
			g_game = k; dac_put(k);
			plat_sink_follow(true);
			route_look(false);
			game &= g_dac == k && plat_sink_level() == k;
		}
		/* Pressed for longer than the output takes to follow. */
		g_asked = -1;
		for (int k = 11; k > 3; k--) { g_game = k; g_clk += 100; plat_sink_follow(true); }
		game &= g_asked == -1;
		g_game = 11;
		dac_put(20);
		route_look(false);
		game &= g_dac == 11 && plat_sink_level() == 11;
		g_game = 20; dac_put(20);               /* a level Diatom read off the output */
		route_look(false);
		game &= g_dac <= 11 && plat_sink_level() <= 11;
		g_game = -1;
		plat_sink_follow(false);

		ck(held, "a headset that says its own volume late is not heard before");
		ck(wait, "it is heard some 4 s after it came");
		ck(set, "one that says it later still is set back, to what was asked for");
		ck(mine, "the player's own keys stay, and its own buttons work after 10 s");
		ck(game, "and so in a Diatom game");
	}

	/* Connected, but the sound is on the speaker or a cable; chosen long after. */
	{
		bool shut = true, quiet = true, soon = true, same = true;

		for (int n = 0; n < 2; n++) for (int cable = 0; cable < 2; cable++) for (int used = 0; used < 2; used++)
		for (int lv = 3; lv <= 20; lv += 17) {
#if defined(PWVOL_rotate) || defined(PWVOL_rgds)
			if (cable) continue;            /* no socket; its own output: wiredwalk-check */
#else
			if (cable && !n) continue;      /* a DAC goes before a cable */
#endif
			g_name = NAME[n];
#define AWAY(on) do { if (cable) g_cable = on; else plat_audio_speaker_only(on); route_look(true); } while (0)
			if (!used) AWAY(true);
			plug(17, 3, 100);
			for (int i = 0; i < 80; i++) { g_clk += 250; route_look(sink_holding); }
			if (used) {
				plat_volume_nudge(6);       /* the player's own, 9 */
				settle();
				AWAY(true);
			}
			second();
			shut &= g_gate && !g_def_dac && !sink_holding;
			dac_put(lv);                    /* 20: it says so only now */
			route_look(false);
			second();
			g_loud = 0;
			AWAY(false);
			int t = 0;
			for (; t < 6000 && (g_gate || !g_def_dac); t += 250) { g_clk += 250; route_look(sink_holding); }
			second();
			soon &= t <= 750;
			quiet &= g_loud <= 6 && g_dac <= 6;
			same &= g_dac == (lv < 6 ? lv : 6) && plat_volume_get() == g_dac;
		}
		ck(shut, "a DAC or headset not in use is silent, and not looked at all the time");
		ck(quiet, "chosen, it does not play at a level it got meanwhile");
		ck(soon, "it is heard within a second then");
		ck(same, "at the arrival level, or its own if that is quieter");
	}

	/* plorpos-lxzb.51: a DAC or headset goes, or comes, while the screen is dark. */
	{
		bool same = true, after = true, fresh = true, spk = true;

		for (int n = 0; n < 2; n++) for (int lv = 1; lv <= 7; lv++) {
			int back = lv < 6 ? lv : 6;     /* it comes as a new one */

			g_name = NAME[n];
			for (int late = 0; late < 2; late++) {
				plug(17, 6, 80);
				hold(6000);
				second();
				plat_volume_nudge(lv - plat_volume_get());
				settle();
				second();
				g_dark = late ? out : out_in;
				plat_light_sleep(0);
				settle();
				second();
				if (late) { spk &= g_spk == 17 && plat_volume_get() == 17; in(); second(); }
				*(late ? &after : &same) &= g_dac == back && plat_volume_get() == back;
				out();
				second();
				spk &= g_spk == 17 && plat_volume_get() == 17;
			}
			dac_put(20);
			g_loud = 0;
			g_dark = in;
			plat_light_sleep(0);
			settle();
			second();
			fresh &= g_dac == 6 && g_loud <= 6 && plat_volume_get() == 6;
		}
		g_dark = NULL;
		ck(same, "one that drops and returns in the dark keeps its level");
		ck(after, "also when it returns after the wake");
		ck(fresh, "a new one plugged in in the dark is at the arrival level");
		ck(spk, "and the speaker has its own after it");
	}

	/* A game ends just as one came: its level, applied then, is the speaker's. */
	{
		bool kept = true;

		for (int n = 0; n < 2; n++) {
			g_name = NAME[n];
			plug(17, 20, 80);
			apply_volume(17);
			settle();
			hold(6000);
			second();
			kept &= g_dac == 6 && g_loud == 6 && plat_volume_get() == 6;
		}
		ck(kept, "a game that ends as one comes does not give it the speaker's level");
	}

	/* S1: headsets with few volume steps of their own. */
	{
		static const int N[] = { 8, 10, 15, 16, 20, 25, 30, 32 };
		bool used = true, cap = true, key = true;

		for (int v = 0; v < 4; v++) for (int l = 0; l < 5; l++) for (int n = 0; n < 8; n++) {
			int top = LIMIT[l] * 20 / 100;

			if (top > 6) top = 6;
			g_steps = N[n]; g_up = v & 1; g_split = v & 2;
			plug(17, 20, LIMIT[l]);
			hold(6000);
			used &= !g_gate;
			/* Or its lowest step, where that is over the limit. */
			cap &= (g_pct * 20 + 50) / 100 <= top || g_pct == (100 + N[n] / 2) / N[n];
			int was = g_pct;
			for (int k = 0; k < 3; k++) { plat_volume_nudge(1); settle(); route_look(false); }
			key &= g_pct > 0;
			second();
			if (LIMIT[l] == 100 && !g_split) key &= g_pct > was && plat_volume_get() == (g_pct * 20 + 50) / 100;
		}
		/* plorpos-lxzb.54: at a limit its step lies over, and left alone there. */
		bool once = true, held = true;
		int over = 0;

		for (int v = 0; v < 2; v++) for (int lim = 10; lim < 100; lim += 10) for (int n = 0; n < 8; n++) {
			int top = lim * 20 / 100, had;

			g_steps = N[n]; g_up = v; g_split = false;
			plug(17, 20, lim);
			hold(6000);
			for (int i = 0; i < 12; i++) second();
			for (int k = 0; k < 20; k++) { plat_volume_nudge(1); settle(); route_look(false); }
			had = g_pct;
			over += (had * 20 + 50) / 100 > top;
			g_bar = 0;
			for (int i = 0; i < 10; i++) { second(); held &= g_pct <= had; }
			once &= g_bar <= 1;
			held &= plat_volume_get() <= top;
			dac_put(20);                    /* its own button, past the limit: back */
			second();
			held &= g_pct <= had && plat_volume_get() <= top;
		}
		ck(once && over, "one whose step lies over the limit does not bring the bar back all the time");
		ck(held, "and gets no louder, nor past the limit by its own buttons");
		g_steps = 0; g_split = false;
		ck(used, "a headset with coarse steps is used");
		ck(cap, "at or under the cap");
		ck(key, "and the keys work on it");
	}

	/* A limit lowered for a DAC or headset not in use. */
	{
		bool low = true;

		for (int n = 0; n < 2; n++) {
			g_name = NAME[n];
			plug(17, 6, 100);
			hold(6000);
			second();
			plat_audio_speaker_only(true);
			route_look(true);
			second();
			aout_limit_set(n ? AOUT_BT : AOUT_USB, 10);
			second();
			g_loud = 0;
			plat_audio_speaker_only(false);
			route_look(true);
			for (int i = 0; i < 24; i++) { g_clk += 250; route_look(sink_holding); }
			second();
			low &= !g_gate && g_def_dac && g_loud && g_loud <= 2 && g_dac <= 2;
		}
		ck(low, "a limit lowered while its output is not in use: not heard over it after");
	}

	/* Review 20, L1: pipewire-pulse went and came back under one that plays. */
	{
		bool low = true, again = true;

		for (int n = 0; n < 2; n++) {
			g_name = NAME[n];
			plug(17, 6, 100);
			hold(6000);
			second();
			nouts = 0;                      /* as route_worker does */
			out_id[0] = '\0';
			g_loud = 0;
			g_nudge = false;
			for (int i = 0; i < 24; i++) { g_clk += 250; route_look(i == 0 || sink_holding); }
			second();
			low &= !g_nudge && g_loud <= 6;
			again &= !g_gate && g_def_dac && g_dac == 6;
		}
		ck(low, "PipeWire's server started anew: one in use is not heard over its level");
		ck(again, "and is used again");
	}

#ifdef PWVOL_rotate
	/* A speaker sink made anew while a DAC plays: re-synced on the output in use. */
	for (int known = 0; known < 2; known++) {
		g_in = g_def_dac = true;
		g_dac = 6;
		route_on_speaker = false;
		sink_level = known ? 6 : -1;
		cur_vol = 17;
		speaker_fresh = true;
		plat_sink_follow(false);
		settle();
		usleep(20000);
		ck(g_dac == 6, known ? "a new speaker sink does not raise the DAC in use"
		                     : "nor while the DAC's level is not known");
	}
#endif

#ifdef PWVOL_gkd
	/* Headphones in the jack: their limit on the built-in output, before the
	 * driver switches to them (plorpos-lxzb.56). */
	g_in = g_def_dac = false;
	route_speaker_only = false;
	route_bt = route_usb = false;
	snprintf(builtin_sink, sizeof builtin_sink, "%s", SPK_NAME);
	g_spk = sink_level = 17;
	aout_limit_set(AOUT_WIRED, 100);
	jack_cap(false);
	ck(g_spk == 17, "headphones without a limit play at the speaker's level");
	aout_limit_set(AOUT_WIRED, 30);
	route_usb = true;
	sink_level = 3;
	jack_cap(false);
	ck(g_spk == 6, "a DAC in use: set too, the sound is there the moment the DAC is pulled");
	route_usb = false;
	g_spk = sink_level = 17;
	jack_cap(false);
	ck(g_spk == 6, "a 3.5mm limit is set at the plug");
	g_spk = sink_level = 4;
	jack_cap(false);
	ck(g_spk == 4, "a level under it is not raised");
	g_spk = 17;
	sink_level = 3;
	route_bt = true;
	jack_cap(false);
	ck(g_spk == 6, "nor is a headset's level taken for the built-in output's");
	route_bt = false;
	/* Review 20, L3: both in at the start, so no plug is seen; the level known
	 * is the DAC's. */
	for (int lv = 4; lv <= 17; lv += 13) {
		builtin_sink[0] = '\0';
		g_name = NAME[0];
		g_cable = g_in = g_def_dac = true;
		g_serial++;
		g_gate = PWVOL_GATE;
		g_spk = lv;
		g_dac = sink_level = 3;
		route_look(true);
		ck(g_spk == (lv < 6 ? lv : 6), lv < 6 ? "a cable and a DAC in at the start: a quiet built-in output is left alone"
		                                      : "a loud one is at the 3.5mm limit before the DAC can be pulled");
	}
	/* The limit lowered in the menu under a DAC that plays. */
	g_spk = 5;
	aout_limit_set(AOUT_WIRED, 10);
	route_look(false);
	ck(g_spk == 2, "the 3.5mm limit lowered under a DAC: the built-in output follows at once");
	aout_limit_set(AOUT_WIRED, 100);
	route_look(false);
	ck(g_spk == 2, "raised again: left alone");
	g_cable = g_in = g_def_dac = false;
	route_look(true);
	{
		pthread_t t;

		jack_regs = g_pins;
		g_pins[JACK_EXT] = 1u << JACK_DET;
		g_pins[JACK_DR_L] = 1u << JACK_SPK_CON;
		aout_limit_set(AOUT_WIRED, 30);
		sink_level = g_spk = 17;
		route_speaker_only = false;
		if (pthread_create(&t, NULL, jack_run, NULL) == 0) pthread_join(t, NULL);
		ck(g_phones == 6, "from Speaker to Auto with a cable in: the 3.5mm limit before the headphones");
		ck(g_quiet >= 100000, "and time for the sound on its way to play out");
		jack_in = false;
	}
#endif

#ifndef PWVOL_rotate
	{
		bool own = true, fail = true, late = true, keys = true, dac = true, after = true, later;

		for (int sys = 0; sys <= 20; sys += 4) for (int lv = 0; lv <= 16; lv++) {
			own  &= boot(sys, lv, 0, -1, 0, -1, false) && g_spk == lv && g_saved == lv && cur_vol == lv;
			fail &= boot(sys, lv, 7, -1, 0, -1, false) && g_spk == lv && g_saved == lv;
			for (int at = 1; at < 30; at += 4) late &= boot(sys, lv, 0, at, 0, -1, false) && g_spk == lv && g_saved == lv;
			keys &= boot(sys, lv, 0, -1, 3, -1, false) && g_spk == lv + 3 && g_saved == lv + 3;
			boot(sys, lv, 0, -1, 0, 20, false);
			dac  &= !g_gate && g_dac == 6 && g_loud == 6 && plat_volume_get() == 6 && g_spk == (sys < lv ? sys : lv);
			boot(sys, lv, 0, -1, 0, 20, true);
			after &= g_spk == (sys < lv ? sys : lv) && plat_volume_get() == g_spk;
		}
		ck(own, "a start: the speaker at the player's level, whatever the system had stored");
		ck(fail, "also when the first sets come to nothing");
		ck(late, "and when the system sets its own again after");
		ck(keys, "volume keys in the first moment count");
		ck(dac, "a DAC in at the start arrives at 6, not at the speaker's level");
		ck(after, "pulled then: the speaker no louder than the level saved");
		boot(12, 3, 0, -1, 0, -1, false);
		g_spk = 9;
		route_look(true);
		second();
		later = g_spk == 9 && g_saved == 9;
		ck(later, "10 s on, a change from outside is taken over as before");
	}
#endif

	/* In a Diatom game the level is the game's: 17 until it answers. */
	aout_limit_set(AOUT_USB, 80);
	aout_limit_set(AOUT_BT, 80);
	g_game_ticking = true;
	g_game = 17;
	vlim_follow(AOUT_SPK);
	__atomic_store_n(&sink_level, 6, __ATOMIC_RELAXED);
	vlim_follow(AOUT_USB);
	ck(g_asked == 6, "a limit does not raise a new DAC in a Diatom game");
	vlim_follow(AOUT_USB);
	ck(g_asked == 6, "nor while the game has not answered");
	g_game = 9;
	g_asked = -1;
	vlim_follow(AOUT_USB);
	ck(g_asked == -1, "and leaves the game's level alone after");
	/* plorpos-lxzb.60: the speaker at 0 or 3, then a DAC or headset with a limit. */
	{
		bool keeps = true, over = true, low = true, later = true;

		for (int n = 0; n < 2; n++) for (int spk = 0; spk <= 3; spk += 3) for (int lv = 1; lv <= 16; lv++) {
			g_game = spk;
			__atomic_store_n(&sink_level, spk, __ATOMIC_RELAXED);
			vlim_follow(AOUT_SPK);
			g_asked = -1;
			__atomic_store_n(&sink_level, lv, __ATOMIC_RELAXED);
			vlim_follow(n ? AOUT_BT : AOUT_USB);
			if (spk)          low   &= g_asked == (lv < spk ? lv : spk);
			else if (lv <= 6) keeps &= g_asked == lv;
			else              over  &= g_asked == 0;
			/* A new limit on it, the output a step behind the keys. */
			g_game = 2;
			__atomic_store_n(&sink_level, 4, __ATOMIC_RELAXED);
			aout_limit_set(n ? AOUT_BT : AOUT_USB, 50);
			vlim_follow(n ? AOUT_BT : AOUT_USB);
			later &= g_asked == 2;
			aout_limit_set(n ? AOUT_BT : AOUT_USB, 80);
			vlim_follow(n ? AOUT_BT : AOUT_USB);
		}
		ck(keeps, "a DAC or headset that comes in a game keeps its own level with the speaker at 0");
		ck(low, "with the speaker at another, no louder than that");
		ck(over, "but none over the arrival cap is taken");
		ck(later, "and a new limit alone does not raise one in use");
	}
	return fails != 0;
}
#endif
