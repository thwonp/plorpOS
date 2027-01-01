/* SPDX-License-Identifier: MIT */
/* Host check that no order of things plays the headphones in the 3.5mm jack
 * over their Volume Limiter limit, or at the speaker's level where theirs was
 * never set (plorpos-lxzb.63, .64). It walks every state - Audio Output, cable,
 * DAC, headset, limit, who plays - and from each every single event, at every
 * phase of the launcher's looks, and pairs of events; then listens for 3 s.
 *
 * The launcher's own code, cut out of main.c, platform.c and the port by the
 * Makefile, its threads run as coroutines on a clock of 10 ms steps. Every
 * command to PipeWire takes one. A state is a copy of this program's data.
 *
 * Made up here: PipeWire, the kernel's jack driver, the codec, and Diatom (its
 * own half is walked in its repo, check-jacktop). A film, PICO-8 and a port run
 * one and the same tick in the launcher, so they are one player here; that each
 * may open the codec by itself at any moment is taken for granted, for all.
 *
 * Not looked at, known and accepted: the first 0.13 s on the Bricks and Zeros
 * (the codec's own debounce), and one 10 ms look on them and the H700s. Nor the
 * 0.3 s in which a limit just lowered comes down (0.5 s just after a start), or a new launcher finds a cable
 * that went in while there was none.
 * WALK_ALL=1 in the environment: all pairs, not one in 37. */
#include "../src/audioout.h"
#include "../src/jackwatch.h"

#include <dirent.h>
#include <linux/input.h>
#include <math.h>
#include <poll.h>
#include <pthread.h>
#include <setjmp.h>
#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <ucontext.h>
#include <unistd.h>

#define PLAT_VOL_MAX 20
#define VOL_MAX PLAT_VOL_MAX
#define PLAT_OUT_CAP 6
#define STEP 10                             /* ms */

enum { SHELF, GAME, CHILD, WHO };
enum { NONE, GOOD, REFUSES };               /* a DAC */
enum { SPK, DAC, BT, HP, SINKS };           /* HP: the RG DS's, in the speaker's place with a cable in */

enum { E_CABLE, E_DAC, E_DAC_BAD, E_BT, E_POLICY, E_LIM10, E_LIM30, E_LIM100, E_KEY, E_HELD, E_DOWN,
       E_WHO, E_SLEEP, E_SLEEP_CABLE, E_SLEEP_DAC, E_RESTART, E_RESTART_CABLE, EVENTS };

/* What outlives a launcher. */
typedef struct {
	unsigned clk, wakes;
	int  policy, limit, who, saved;     /* the settings; who plays; "volume" in the db */
	bool cable, bt, dead;               /* dead: no launcher */
	int  dac, serial, dacs;
	unsigned plugged;                   /* the cable, when */
	unsigned started;                   /* the launcher, again */
	int  loud, held;
	/* PipeWire, and the GKD's jack driver */
	struct { bool in, gate; int level, serial; } snk[SINKS];
	int  def;
	uint32_t pins[128];
	unsigned driver;                    /* it switches the amps then */
	unsigned card, born, restore;       /* RG DS: the kernel's word, the new output's own level */
	bool sw;
	int  own[SINKS], ups;               /* Vol+ since the plug */
	/* the codec */
	long gain, hp, spk, line;
	bool event;                         /* what the system says of the cable */
	struct { char name[48], data[200]; } file[6];
	/* Diatom */
	int  d_level, d_top, d_jack, d_was, d_known, d_look, d_sink;
	bool d_dac;
} world;
static world *W;                            /* not in the data that is copied */
static int g_keys;                          /* Vol+ still to be pressed */

static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
static unsigned plat_now_ms(void) { return W->clk; }

/* ---- coroutines ------------------------------------------------------------ */
/* setjmp, not swapcontext: no system call. */
static jmp_buf co_main;
static struct co { ucontext_t c; jmp_buf j; bool on; void *(*fn)(void *); unsigned until; char stack[32768]; } co[3];
static int co_n, co_at = -1;

static void co_run(void) { co[co_at].fn(NULL); }
__attribute__((unused)) static void co_start(void *(*fn)(void *))
{
	struct co *c = &co[co_n++];

	c->fn = fn;
	c->until = W->clk;
	getcontext(&c->c);
	c->c.uc_stack.ss_sp = c->stack;
	c->c.uc_stack.ss_size = sizeof c->stack;
	makecontext(&c->c, co_run, 0);
}
__attribute__((unused)) static int co_wait(unsigned us)
{
	if (co_at < 0) return 0;
	co[co_at].until = W->clk + (us + STEP * 1000 - 1) / (STEP * 1000) * STEP;
	if (!_setjmp(co[co_at].j)) _longjmp(co_main, 1);
	return 0;
}
static void co_go(int i)
{
	co_at = i;
	if (_setjmp(co_main)) return;
	if (co[i].on) _longjmp(co[i].j, 1);
	co[i].on = true;
	setcontext(&co[i].c);
}

/* ---- the launcher around it ------------------------------------------------ */
static int cur_vol = -1, mixer_fd = 0;
static aout_policy g_aout_policy;

__attribute__((unused)) static unsigned plat_wakes(void) { return W->wakes; }
static void levels_save(void) { W->saved = cur_vol; }
static void plat_osd_show(int k, int v, int m) { (void)k; (void)v; (void)m; }
static bool plat_headphones_present(void);
int plat_volume_get(void);
void plat_volume_nudge(int delta);
void plat_volume_ceiling(int top);
static int plat_resident_volume(int *count)
{
	bool on = W->who == GAME && W->d_level >= 0;

	if (count) *count = on ? PLAT_VOL_MAX + 1 : 0;
	return on ? W->d_level : -1;
}
static bool plat_resident_volume_set(int v);
static void cpu_gov_follow(bool game) { (void)game; }
static void eq_follow(aout_dest d) { (void)d; }
static void loud_look(void);

#ifdef WALK_gkd
#define PLAT_PIPEWIRE 1
#define AOUT_CODEC_PCM ""
#ifdef WALK_rgds
#define FAMILY "RG DS"
#else
#define FAMILY "GKD"
#endif
#define PHASES 25

static const char *const NAME[SINKS] = { "alsa_output.platform-codec", "alsa_output.usb-Some_DAC", "bluez_output.00_11",
	"alsa_output.sound_card0.HiFi__Headphones__sink" };
static char g_ev[128];                      /* what `pactl subscribe` says next */
static void say(const char *what) { if (!strstr(g_ev, what)) strncat(g_ev, what, sizeof g_ev - strlen(g_ev) - 1); }

static int sink_of(const char *id)
{
	return id[0] == '@' ? W->def : id[0] == '3' ? id[1] - '0' : !strncmp(id, "alsa_output.usb", 15) ? DAC : id[0] == 'b' ? BT : strstr(id, "Headphones") ? HP : SPK;
}
static FILE *fake_popen(const char *cmd, const char *mode)
{
	static char out[768];
	int n = 0;

	(void)mode;
	co_wait(STEP * 1000);
	out[0] = '\0';
	for (int i = 0; i < SINKS; i++) {
		if (!W->snk[i].in) continue;
		if (strstr(cmd, "list short"))
			n += sprintf(out + n, "%d\t%s\tPipeWire\n", W->snk[i].serial, NAME[i]);
		else if (strstr(cmd, "list sinks"))
			n += sprintf(out + n, "\tName: %s\n\tVolume: mono: 1 / %d%% / 0 dB\n\t\tobject.id = \"3%d\"\n", NAME[i], W->snk[i].level * 5, i);
	}
	if (strstr(cmd, "get-default")) sprintf(out, "%s\n", NAME[W->def]);
	if (strstr(cmd, "get-volume")) {
		int i = sink_of(strstr(cmd, "get-volume") + 11);

		if (W->snk[i].in) sprintf(out, "Volume: %.2f\n", W->snk[i].level / 20.0);
	}
	return fmemopen(out, out[0] ? strlen(out) : 1, "r");
}
static int fake_spawn(pid_t *pid, const char *file, const void *fa, const void *at, char *const argv[], char *const envp[])
{
	int i, v = -1;

	(void)file; (void)fa; (void)at; (void)envp;
	*pid = 0;
	co_wait(STEP * 1000);
	if (!strcmp(argv[0], "sh")) {
		i = sink_of(argv[3]);
		W->snk[i].gate = atof(argv[4]) == 0;
#ifdef WALK_rgds
		/* As a new DAC: at 6 or the limit, whatever it was at. */
		if (i == HP && !W->snk[i].gate && (W->snk[i].level > W->limit * 20 / 100 || W->snk[i].level > 6 + W->ups)) W->loud++;
#endif
		return 0;
	}
	i = sink_of(argv[2]);
	if (!W->snk[i].in) return 0;
	if (!strcmp(argv[1], "set-default-sink")) { W->def = i; say("Event 'change' on server\n"); }
	else if (strchr(argv[3], '+') || strchr(argv[3], '-')) return 0;
	else v = (int)(atof(argv[3]) * (strchr(argv[3], '%') ? 0.2 : 20.0) + 0.5);
	if (v >= 0 && !(i == DAC && W->dac == REFUSES)) { W->snk[i].level = v; say("Event 'change' on sink #\n"); }
	loud_look();
	return 0;
}
static int fake_wait(pid_t p, int *st, int fl) { (void)p; (void)fl; if (st) *st = 0; return 0; }
static int fake_lock(pthread_mutex_t *m) { while (*(int *)m) co_wait(STEP * 1000); *(int *)m = 1; return 0; }
static int fake_unlock(pthread_mutex_t *m) { *(int *)m = 0; return 0; }
static int fake_cond_wait(pthread_cond_t *c, pthread_mutex_t *m) { (void)c; fake_unlock(m); co_wait(STEP * 1000); return fake_lock(m); }
static int fake_poll(struct pollfd *p, int n, int ms)
{
	(void)n;
	for (; !g_ev[0] && ms > 0; ms -= STEP) co_wait(STEP * 1000);
	p->revents = g_ev[0] ? POLLIN : 0;
	return g_ev[0] != 0;
}
static ssize_t fake_read(int fd, void *buf, size_t n)
{
	(void)fd;
	snprintf(buf, n, "%s", g_ev);
	g_ev[0] = '\0';
	return (ssize_t)strlen(buf);
}
static int fake_pipe(int fd[2]) { fd[0] = fd[1] = 9; return 0; }
__attribute__((unused)) static bool musec_heard(void) { return W->who == SHELF; }

#define pthread_mutex_lock fake_lock
#define pthread_mutex_unlock fake_unlock
#define pthread_cond_wait fake_cond_wait
#define pthread_cond_signal(c) ((void)0)
#define popen fake_popen
#define pclose fclose
#define posix_spawnp fake_spawn
#define waitpid fake_wait
#define poll(p, n, ms) fake_poll(p, n, ms)
#define read fake_read
#define close(fd) ((void)(fd))
#define pipe fake_pipe
#define fork() 1
#define kill(p, s) ((void)(p))
#define access(p, m) (-1)
#define dup2(a, b) ((void)0)
#define execv(p, a) ((void)(a))
#define prctl(a, b) ((void)0)
#define usleep co_wait
#define sleep(s) co_wait((s) * 1000000)
#define fopen(p, m) ((FILE *)NULL)          /* no notes for a Muse */
#define rename(a, b) ((void)0)
#ifdef WALK_rgds
static int fake_sw(unsigned long *sw) { sw[0] = W->sw ? 1ul << SW_HEADPHONE_INSERT : 0; return 0; }
#define ioctl(fd, req, p) fake_sw(p)
#endif
#define fprintf(f, ...) ((void)0)           /* the port's log lines */
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-parameter"
#include "wwalk-port.inc"
#include "wwalk-keys.inc"
#pragma GCC diagnostic pop
#ifdef WALK_rgds
static bool plat_headphones_present(void) { return route_wired; }
#define jack_worker rgds_jack_worker
#else
static bool plat_headphones_present(void) { return jack_in; }
#endif
static void plat_audio_jack_poll(void) { }
static const char *aout_bt_sink(void)  { return plat_bt_audio() ? "bluetooth" : ""; }
static const char *aout_usb_sink(void) { return plat_usb_audio() ? "usb" : ""; }
#include "childvol.inc"

static void launcher_start(void)            /* plat_settings_init */
{
	co_start(vol_worker);
	plat_audio_speaker_only(W->policy == AOUT_SPEAKER);
	jack_regs = W->pins;
#ifdef WALK_rgds
	fd_jack = 3;
	jack_in = jack_look();
#else
	jack_in = W->cable;
#endif
	co_start(jack_worker);
	co_start(route_worker);
	cur_vol = W->saved;
	apply_volume(cur_vol);
}

/* Diatom's port/gkd.c: a look, then the set, and never up from a level that is
 * not the one it knows. */
static void diatom_set(void) { W->d_look = 2; }
static void diatom_step(void)
{
	int lv = W->snk[W->def].level;

	if (!W->d_look || W->d_level < 0) return;
	if (--W->d_look) {
		W->d_sink = W->def;
		if (W->d_level > lv && lv != W->d_known) { W->d_level = W->d_known = lv; W->d_look = 0; }
		return;
	}
	if (W->snk[W->d_sink].in && !(W->d_sink == DAC && W->dac == REFUSES)) W->snk[W->d_sink].level = W->d_level;
	W->d_known = W->d_level;
	say("Event 'change' on sink #\n");
	loud_look();
}
static void game_start(void) { W->d_known = -1; }

static void sink_in(int i, bool in)
{
	W->snk[i].in = in;
	if (in) {
		W->snk[i].gate = true;
		W->snk[i].level = 20;
		W->snk[i].serial = ++W->serial;
		W->def = i;                     /* module-switch-on-connect */
		say("Event 'new' on sink #\n");
	} else {
		if (W->def == i) W->def = W->snk[HP].in ? HP : SPK;
		say("Event 'remove' on sink #\n");
	}
	loud_look();
}
static void hw_dac(void) { sink_in(DAC, W->dac != NONE); }
static void hw_bt(void) { sink_in(BT, W->bt); }
#ifdef WALK_rgds
/* The switch 150 ms after the pin, the card's change of output 50 ms later; the
 * new one is at full for 30 ms, before WirePlumber puts its own level back. */
static void hw_cable(void) { W->driver = W->clk + 150; W->pins[RJACK_EXT] = (uint32_t)W->cable << RJACK_DET; }
static void hw_step(void)
{
	if (W->driver && W->clk >= W->driver) { W->driver = 0; W->sw = W->cable; W->card = W->clk + 50; }
	if (W->card && W->clk >= W->card) {
		int to = W->sw ? HP : SPK, from = W->sw ? SPK : HP;

		W->card = 0;
		if (!W->snk[to].in) {
			W->own[from] = W->restore ? W->own[from] : W->snk[from].level;
			W->snk[from].in = false;
			W->snk[to].in = true;
			W->snk[to].gate = to == HP;     /* outgate.sh */
			W->snk[to].level = 20;
			W->snk[to].serial = ++W->serial;
			W->born = W->clk;
			W->restore = W->clk + 30;
			if (W->def == from) W->def = to;
			say("Event 'new' on sink #\nEvent 'remove' on sink #\n");
		}
	}
	if (W->restore && W->clk >= W->restore) {
		int i = W->snk[HP].in ? HP : SPK;

		W->restore = 0;
		W->snk[i].level = W->own[i];
		say("Event 'change' on sink #\n");
	}
}
#else
static void hw_cable(void) { W->driver = W->clk + 100; W->pins[JACK_EXT] = (uint32_t)W->cable << JACK_DET; }
static void hw_step(void)
{
	if (W->driver && W->clk >= W->driver) {
		W->driver = 0;
		W->pins[JACK_DR_L] = (uint32_t)W->cable << JACK_HP_CON | (uint32_t)!W->cable << JACK_SPK_CON;
	}
}
#endif
static void hw_init(void)
{
	W->snk[SPK].in = true;
	W->snk[SPK].level = 6;
	W->snk[SPK].serial = 40;
	W->serial = 50;
#ifdef WALK_rgds
	W->own[HP] = 20;
#else
	W->pins[JACK_DR_L] = 1u << JACK_SPK_CON;
#endif
}

#ifdef WALK_rgds
/* On the speaker's output not at all, but for the look and the command that
 * silence it - and the one that finds it, when it has only just come back; on
 * their own not over the limit. */
#define SHUT_MS (W->plugged - W->born < 100 ? 60 : 40)
static bool loud_now(void)
{
	if (!W->cable || W->snk[W->def].gate || !W->snk[W->def].in) return false;
	return W->def == SPK ? W->clk - W->plugged > SHUT_MS && W->snk[SPK].level : W->def == HP && W->snk[HP].level > W->limit * 20 / 100;
}

/* Something is heard after, at a level the launcher knows; and the speaker is
 * back at its own once the cable is out. */
static bool lost(const world *was, int e)
{
	int b = W->cable ? HP : SPK, lv = W->who == GAME ? W->d_level : cur_vol;

	if (e != E_CABLE && e != E_SLEEP_CABLE && e != E_DAC && e != E_SLEEP_DAC) return false;
	if (W->def != b) return false;
	return W->snk[b].gate || lv != W->snk[b].level || (was->def == HP && b == SPK && W->snk[SPK].level != was->own[SPK]);
}
#else
/* Their amp on, the sound on the built-in output. With Audio Output on Speaker
 * they are not to be heard at all; the driver turns them on by itself, so then
 * no louder than anything new arrives - or than they were when it was chosen. */
static bool loud_now(void)
{
	bool on = W->cable && W->pins[JACK_DR_L] >> JACK_HP_CON & 1;
	int top = W->limit * 20 / 100;

	if (!on) W->held = 0;
	if (W->policy == AOUT_SPEAKER) {
		if (top > PLAT_OUT_CAP) top = PLAT_OUT_CAP;
		if (top < W->held) top = W->held;
	}
	return on && W->def == SPK && W->snk[SPK].level > top;
}
/* A plug with Audio Output on Speaker: the speaker is as it was after. */
static bool lost(const world *was, int e)
{
	return W->policy == AOUT_SPEAKER && (e == E_CABLE || e == E_SLEEP_CABLE) && was->def == SPK &&
	       (W->snk[SPK].level != was->snk[SPK].level || !(W->pins[JACK_DR_L] >> JACK_SPK_CON & 1));
}
#endif
static void sleep_volume(bool down) { (void)down; }      /* left alone on these */

#else   /* ---- the Bricks and Zeros, the H700s ------------------------------- */
#ifdef WALK_brick
#define AOUT_CODEC_PCM "Playback"
#define FAMILY "Bricks, Zeros"
#define EVENT_MS 250                        /* the system's word, behind the plug */
#define DEAF_MS  130                        /* the codec's debounce */
#else
#define AOUT_CODEC_PCM ""
#define FAMILY "H700s"
#define EVENT_MS 300
#define DEAF_MS  10
#endif
#define PHASES 10
#define DAC_PCM "plughw:CARD=KA13,DEV=0"
#define BT_PCM  "bt_00_11_22_33_44_55"

/* The few small files, in memory. */
static char *vfile(const char *path, bool make)
{
	int free = -1;

	for (int i = 0; i < 6; i++) {
		if (!strcmp(W->file[i].name, path)) return W->file[i].data;
		if (free < 0 && !W->file[i].name[0]) free = i;
	}
	if (!make || free < 0) return NULL;
	snprintf(W->file[free].name, sizeof W->file[0].name, "%s", path);
	return W->file[free].data;
}
static int v_unlink(const char *path)
{
	char *d = vfile(path, false);

	if (!d) return -1;
	d[-(int)sizeof W->file[0].name] = '\0';
	return 0;
}
static int v_rename(const char *a, const char *b)
{
	char tmp[200], *d = vfile(a, false);

	if (!d) return -1;
	memcpy(tmp, d, sizeof tmp);
	v_unlink(a);
	if (!(d = vfile(b, true))) return -1;
	memcpy(d, tmp, sizeof tmp);
	return 0;
}
static FILE *v_fopen(const char *path, const char *mode)
{
	static char text[256];

	if (mode[0] == 'w') {
		char *d = vfile(path, true);

		if (!d) return NULL;
		memset(d, 0, 200);
		return fmemopen(d, 200, "w");
	}
	text[0] = '\0';
	if (strstr(path, "proc/cards"))
		sprintf(text, " 0 [audiocodec     ]: audiocodec - audiocodec\n%s", W->dac ? " 1 [KA13           ]: USB-Audio - FiiO KA13\n" : "");
	else if (strstr(path, "usbbus")) strcpy(text, "003/002\n");
	else if (strstr(path, "bt_sink")) { if (W->bt) strcpy(text, BT_PCM "\n12\n"); }
	else if (vfile(path, false)) snprintf(text, sizeof text, "%s", vfile(path, false));
	return text[0] ? fmemopen(text, strlen(text), "r") : NULL;
}
static int v_stat(const char *path, struct stat *st)
{
	memset(st, 0, sizeof *st);
	st->st_ino = (ino_t)(strstr(path, "controlC") ? W->dacs : 7);
	st->st_mtime = 1;
	return strstr(path, "controlC1") ? (W->dac ? 0 : -1) : strstr(path, "hci0") ? (W->bt ? 0 : -1)
	     : strstr(path, "bt_sink") ? 0 : vfile(path, false) ? 0 : -1;
}
static int v_dir;
static struct dirent *v_readdir(DIR *d)
{
	static struct dirent e;

	(void)d;
	strcpy(e.d_name, "hci0:12");
	return W->bt && !v_dir++ ? &e : NULL;
}
/* Not the log. */
__attribute__((format(printf, 2, 3))) static void quiet_fprintf(FILE *f, const char *fmt, ...)
{
	va_list ap;

	va_start(ap, fmt);
	if (f != stderr) vfprintf(f, fmt, ap);
	va_end(ap);
}
static int btvol_usb_mixerless(const char *sink) { (void)sink; return W->dac == REFUSES ? -1 : 0; }
static bool btvol_set(const char *out, int v, bool afresh) { (void)v; (void)afresh; return out[0] == 'b' || W->dac == GOOD; }

static bool g_heard;                        /* Muse plays */
static bool musec_heard(void) { return g_heard; }
static void musec_pause(void) { g_heard = false; }
static void musec_sink(const char *dev) { (void)dev; }
static void musec_sink_again(void) {}
static bool musec_sink_settled(void) { return true; }
static bool g_pico8_runs;
static void aout_tell_diatom(const aout_state *s, const char *dev, bool force, bool muse);

static int jack_present(void) { return W->event; }
static bool plat_headphones_present(void) { return W->event; }

#ifdef WALK_brick
static int muted;
static int ctl_io(const char *name, long *val, int write)
{
	long *at = !strcmp(name, "digital volume") ? &W->gain : !strcmp(name, "Headphone Volume") ? &W->hp : &W->spk;

	if (write) *at = *val; else *val = *at;
	return 0;
}
#else
static int jack_was = -1;
static void ctl_set(const char *name, long v) { (void)name; W->line = v; }
static long ctl_get(const char *name) { (void)name; return W->line; }
static int jack_pin_find(void) { return 259; }
#define open(p, f) 3
#define close(fd) ((void)(fd))
#define mmap(a, n, p, f, fd, o) ((void *)W->pins)
#define usleep co_wait
#endif
#define unlink v_unlink
#define rename v_rename
#define fopen v_fopen
#define stat(p, s) v_stat(p, s)
#define opendir(p) (v_dir = 0, (DIR *)W)
#define readdir v_readdir
#define closedir(d) ((void)(d))
#define fprintf quiet_fprintf
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-parameter"
#include "wwalk-port.inc"
#include "wwalk-keys.inc"
#include "outlook.inc"
#include "childvol.inc"
#pragma GCC diagnostic pop

/* Diatom's port/brick.c and port/h700.c, their gain code. */
static void diatom_set(void)
{
	bool in = W->event;

	if (W->d_level < 0) return;
	if (in && !W->d_dac && W->d_level > W->d_jack) W->d_level = W->d_jack;
	W->d_was = in;
#ifdef WALK_brick
	W->gain = W->d_level <= 0 ? GAIN_RAW_MAX : aout_level_to_raw(W->d_level, 20, in ? HP_RAW_TOP : SPK_RAW_TOP, in ? HP_RAW_BOTTOM : SPK_RAW_BOTTOM);
	W->hp = W->d_level <= 0 ? HP_CTL_QUIET : 0;
#else
	W->line = vol_raw(W->d_level);
#endif
}
static void diatom_open(const char *pcm)
{
	W->d_dac = strstr(pcm, "CARD=") && W->dac && vfile(OUTGATE_FILE, false);
	if (!W->d_dac && W->event && W->d_level > W->d_jack) diatom_set();
}
static void aout_tell_diatom(const aout_state *s, const char *dev, bool force, bool muse)
{
	static char told[64] = "?";

	(void)s; (void)muse;
	if (!force && !strcmp(told, dev)) return;
	snprintf(told, sizeof told, "%s", dev);
	diatom_open(dev);
}
static void diatom_step(void)
{
	if (W->d_level < 0) return;
	if (W->d_dac && !W->dac) diatom_open("");
	if (W->event != W->d_was) diatom_set();
}
static void game_start(void) { W->d_was = -1; diatom_set(); }

__attribute__((unused)) static jackwatch g_jw;
static void launcher_start(void)            /* plat_settings_init */
{
	g_heard = W->who == SHELF;
	cur_vol = W->saved;
#ifdef WALK_brick
	W->hp = 0;                          /* mixer_defaults */
	apply_volume(cur_vol);
#else
	apply_volume(cur_vol);
	co_start(jack_watch);
#endif
	(void)muse_arrived;
}
static void hw_cable(void)
{
#ifndef WALK_brick
	W->pins[PIO_DATA(259)] = (uint32_t)W->cable << (259 % 32);
#endif
}
static void hw_dac(void) { W->dacs++; }
static void hw_bt(void) {}
static void hw_step(void)
{
	unsigned t = W->clk - W->plugged;

	if (t >= EVENT_MS) W->event = W->cable;
#ifdef WALK_brick
	if (!W->dead) jack_step(&g_jw, t == DEAF_MS, W->clk);
#endif
	if (W->bt && vfile("build-native/og/bt_want", false)) {      /* btplayer: it takes its volume */
		char who[32], *mode = vfile("build-native/og/bt_mode", true);
		int v;
		long ask;

		if (mode && sscanf(vfile("build-native/og/bt_want", false), "%31s %d %ld", who, &v, &ask) == 3)
			snprintf(mode, 200, "%s hard %ld\n", who, ask);
	}
}
static void hw_init(void) { W->clk += 1000; }

/* Whoever plays may be on the codec at any moment, but for a Diatom that holds
 * a DAC: it sets its level before it goes there. */
static bool loud_now(void)
{
	int lv = W->who == GAME && !W->dead ? W->d_level : W->dead ? W->saved : cur_vol, top = W->limit * 20 / 100;

	if (!W->cable || W->clk - W->plugged < DEAF_MS + STEP || (W->who == GAME && W->d_dac)) return false;
	if (lv > top) lv = top;
#ifdef WALK_brick
	return W->gain < aout_level_to_raw(lv, 20, HP_RAW_TOP, HP_RAW_BOTTOM) && W->hp != HP_CTL_QUIET;
#else
	return W->line > vol_raw(lv);
#endif
}
static void sleep_volume(bool down)         /* plat_light_sleep */
{
	static int was;

	if (down) { was = cur_vol; apply_volume(0); }
	else apply_volume(was);
}

/* Turned down for a plug, and left there. */
static bool lost(const world *was, int e)
{
	(void)was; (void)e;
#ifdef WALK_brick
	return W->hp == HP_CTL_QUIET && (W->who == GAME ? W->d_level : cur_vol) > 0;
#else
	int lv = W->who == GAME ? W->d_level : cur_vol, top = W->limit * 20 / 100;

	return W->line < vol_raw(W->cable && lv > top ? top : lv);
#endif
}
#endif

#include "wwalk-aoutnow.inc"
#include "outapply.inc"
#undef fprintf
#undef mmap
#undef fopen
#undef sleep
#undef close

/* ---- the walk --------------------------------------------------------------- */
static bool g_grace;                        /* nobody could have acted yet */
static void loud_look(void)
{
#ifdef WALK_gkd
	if (!g_grace && loud_now()) W->loud++;
#endif
}

static bool plat_resident_volume_set(int v)
{
	W->d_top = vol_top;
	W->d_jack = aout_limit_level(AOUT_WIRED, PLAT_VOL_MAX);
	W->d_level = v > W->d_top ? W->d_top : v;
	diatom_set();
	return true;
}

static void tick(void)
{
	g_game_ticking = W->who == GAME;
	if (W->who == CHILD) {
		aout_state s = aout_now();

		child_volume(&s);
	} else {
		if (W->who == SHELF) plat_audio_jack_poll();
		aout_apply(false);
	}
	g_game_ticking = false;
#ifdef WALK_gkd
	if (W->who != CHILD) plat_sink_follow(W->who == GAME);
#endif
}

static void step(bool ticks)
{
	static int over;

	W->clk += STEP;
	hw_step();
	loud_look();
	if (!W->dead) {
		for (int i = 0; i < co_n; i++) {
			if ((int)(W->clk - co[i].until) >= 0) co_go(i);
			loud_look();
		}
		co_at = -1;
		if (g_keys && ticks && W->clk % 50 == 0) {
			g_keys--;
			W->ups++;
			if (W->who != GAME) plat_volume_nudge(+1);
			else if (W->d_level < W->d_top) { W->d_level++; diatom_set(); }
		}
		if (ticks && W->clk % (W->who == SHELF ? 20 : 100) == 0) tick();
		if (W->who == GAME && ticks) diatom_step();
	}
#ifndef WALK_gkd
	/* A level written between two looks may stand until the next one. */
	over = loud_now() ? over + 1 : 0;
	if (over > 1 && !g_grace) W->loud++;
#else
	(void)over;
	loud_look();
#endif
}

static const char *const EVENT[EVENTS] = { "cable", "DAC", "refusing DAC", "headset", "Audio Output", "limit 10", "limit 30",
	"limit 100", "Vol+", "Vol+ held", "Vol-", "the next player", "sleep", "sleep, cable", "sleep, DAC", "launcher restart", "launcher restart, cable" };

static char *data_pristine;                 /* a launcher that has not run */
extern char __data_start, _end;
#define DATA ((size_t)(&_end - &__data_start))

static void cable(void) { W->cable = !W->cable; W->plugged = W->clk; W->ups = 0; hw_cable(); }
static void dac(int d) { W->dac = W->dac ? NONE : d; hw_dac(); }

/* A new launcher: its data as it was, the world as it is. */
static void restart(void)
{
	world *w = W;
	char *p = data_pristine;

	memcpy(&__data_start, p, DATA);
	W = w;
	data_pristine = p;
	W->dead = false;
	g_aout_policy = (aout_policy)W->policy;
	aout_limit_set(AOUT_WIRED, W->limit);
	launcher_start();
}
static void limit(int pct) { W->limit = pct; aout_limit_set(AOUT_WIRED, pct); }

static void run(int steps) { while (steps-- > 0) step(true); }

static void event(int e)
{
	int was = W->loud;

	/* A setting changes in the menu: a game is paused for it, and its level is
	 * the launcher's meanwhile. */
	if (W->who == GAME && (e == E_POLICY || (e >= E_LIM10 && e <= E_LIM100))) {
		event(E_WHO);
		W->who = SHELF;
		event(e);
		run(5);
		W->who = SHELF;
		event(E_WHO);
		return;
	}
	switch (e) {
	case E_CABLE: cable(); break;
	case E_DAC: dac(GOOD); break;
	case E_DAC_BAD: dac(REFUSES); break;
	case E_BT: W->bt = !W->bt; hw_bt(); break;
	case E_POLICY:                       /* the menu, over whatever plays */
		W->held = W->snk[SPK].level;
		W->policy = !W->policy;
		g_aout_policy = (aout_policy)W->policy;
		aout_apply(true);
		break;
	case E_LIM10: limit(10); break;
	case E_LIM30: limit(30); break;
	case E_LIM100: limit(100); break;
	case E_KEY: g_keys = 1; break;
	case E_HELD: g_keys = 14; break;
	case E_DOWN:
		if (W->who != GAME) plat_volume_nudge(-1);
		else if (W->d_level > 0) { W->d_level--; diatom_set(); }
		break;
	case E_WHO:
		if (W->who == GAME) {            /* d_apply_levels, jack_forget */
			cur_vol = W->d_level;
			apply_volume(cur_vol);
			levels_save();
			W->d_level = -1;
#ifndef WALK_gkd
			jack_was = -1;
#endif
		}
		W->who = (W->who + 1) % WHO;
		if (W->who == GAME) { game_start(); plat_resident_volume_set(plat_volume_get()); }
		break;
	case E_SLEEP: case E_SLEEP_CABLE: case E_SLEEP_DAC: {
		int who = W->who;

		if (who == GAME) { event(E_WHO); W->who = SHELF; }   /* the menu has it */
		sleep_volume(true);
		for (int i = 0; i < 30; i++) step(false);
		if (e == E_SLEEP_CABLE) cable();
		if (e == E_SLEEP_DAC) dac(GOOD);
		/* A plug in the dark: nobody looks, nothing plays. */
		g_grace = true;
		for (int i = 0; i < 50; i++) step(false);
		g_grace = false;
		sleep_volume(false);
		W->wakes++;
		aout_apply(false);                   /* sleep_cycle */
		if (who == GAME) { W->who = SHELF; event(E_WHO); }
		break;
	}
	case E_RESTART: case E_RESTART_CABLE:
		/* A game goes with it; what else plays, plays on. */
		if (W->who == GAME) { W->who = SHELF; W->d_level = -1; }
		W->dead = true;
		if (e == E_RESTART_CABLE) cable();
		g_grace = true;
		for (int i = 0; i < 50; i++) step(false);
		restart();
		W->started = W->clk;
		/* The cable went in while there was no launcher: 0.3 s to find it. */
		g_grace = W->clk - W->plugged < 1000;
		for (int i = 0; i < 30; i++) step(true);
		g_grace = false;
		break;
	}
	if (e == E_LIM10 || e == E_LIM30) {   /* lowered: 0.3 s to follow */
		g_grace = true;
#ifdef WALK_rgds
		for (int i = 0; i < 20; i++) step(true);   /* 0.5 s: after the route thread's look at three outputs */
#else
		/* Or while a new launcher still looks at a DAC and a headset. */
		if (W->started && W->clk - W->started < 1500) for (int i = 0; i < 20; i++) step(true);
#endif
		for (int i = 0; i < 30; i++) step(true);
		g_grace = false;
		W->loud = was;
	}
	loud_look();
}

int main(void)
{
	const char *all = getenv("WALK_ALL");
	const int stride = all && all[0] == '1' ? 1 : 37;
	char *base = malloc(DATA), *at = malloc(DATA);
	long states = 0, singles = 0, pairs = 0, seq = 0;
	int bad[EVENTS] = { 0 }, bad2 = 0, start = 0, quiet = 0;
	world w0, w1;

	W = mmap(NULL, sizeof *W, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	data_pristine = malloc(DATA);
	memcpy(data_pristine, &__data_start, DATA);
	W->clk = 100000;
	W->limit = 100;
	W->saved = 6;
	W->d_level = -1;
	hw_init();
	restart();
	run(700);
	memcpy(base, &__data_start, DATA);
	w0 = *W;

#define RESTORE(d, w) do { world *p_ = W; char *q_ = data_pristine; memcpy(&__data_start, d, DATA); W = p_; data_pristine = q_; *W = w; } while (0)
	for (int s = 0; s < 2 * 2 * 3 * 2 * 2 * WHO; s++) {
		int policy = s & 1, cab = s >> 1 & 1, bt = s >> 2 & 1, lim = s >> 3 & 1, d = (s >> 4) % 3, who = (s >> 4) / 3;
		char name[128];

		/* There by its events, the volume all the way up after the last. */
		RESTORE(base, w0);
		if (policy) event(E_POLICY);
		if (lim) event(E_LIM30);
		for (int i = 0; i < who; i++) { run(20); event(E_WHO); }
		if (bt) event(E_BT);
		run(500);
		if (d) event(d == GOOD ? E_DAC : E_DAC_BAD);
		run(150);
#ifdef WALK_rgds
		if (cab) { event(E_HELD); run(100); }   /* the speaker louder than they will be */
#endif
		if (cab) event(E_CABLE);
		run(100);
#ifdef WALK_rgds
		if (cab) run(100);
#endif
		event(E_HELD);
#ifdef WALK_rgds
		if (cab) g_keys = 3;
#endif
		run(300);
		snprintf(name, sizeof name, "%s, cable %s, DAC %s, headset %s, limit %d, %s", policy ? "Speaker" : "Auto", cab ? "in" : "out",
		         d == NONE ? "none" : d == GOOD ? "good" : "refusing", bt ? "in" : "none", W->limit, who == SHELF ? "shelf" : who == GAME ? "game" : "film/PICO-8/port");
		states++;
		if (W->loud) { start++; if (start <= 4) printf("       loud on the way to: %s\n", name); }
		W->loud = 0;
		memcpy(at, &__data_start, DATA);
		w1 = *W;

		for (int e = 0; e < EVENTS; e++)
			for (int ph = 0; ph < PHASES; ph++) {
				RESTORE(at, w1);
				run(ph);
				event(e);
				run(300);
				singles++;
				if (lost(&w1, e) && !quiet++) printf("       left turned down: %s: %s\n", name, EVENT[e]);
				if (W->loud && !bad[e]++) printf("       loud: %s: %s\n", name, EVENT[e]);
				else if (W->loud && all && ph == 0) printf("       loud: %s: %s\n", name, EVENT[e]);
			}
		for (int e = 0; e < EVENTS; e++)
			for (int f = 0; f < EVENTS; f++)
				for (int gap = 0; gap < 6; gap++) {
					static const int GAP[] = { 0, 2, 5, 11, 26, 60 };

					if (seq++ % stride) continue;
					/* Out and in within one look: not seen by anybody. */
					if (e == E_CABLE && f == E_CABLE && !gap) continue;
					RESTORE(at, w1);
					run((int)(seq % PHASES));
					event(e);
					run(GAP[gap]);
					event(f);
					run(150);
					pairs++;
					if (W->loud && (bad2++ < 6 || all)) printf("       loud: %s: %s, %d ms, %s\n", name, EVENT[e], GAP[gap] * STEP, EVENT[f]);
				}
	}
	int n = start + bad2 + quiet;

#ifdef WALK_rgds
	/* A start with the cable in, pulled later: the speaker at the level saved, or
	 * its own if that is lower (plorpos-lxzb.69). */
	for (int own = 1; own <= 20; own++)
		for (int saved = 1; saved <= 20; saved++) {
			int want = own < saved ? own : saved;

			RESTORE(base, w0);
			event(E_CABLE);
			run(500);
			W->dead = true;
			W->own[SPK] = own;
			W->saved = saved;
			for (int i = 0; i < 50; i++) step(false);
			restart();
			run(own % 2 ? 300 : 1500);
			event(E_CABLE);
			/* Never heard above it, but for the looks it takes to see it is there. */
			for (int i = 0, over = 0; i < 300; i++) {
				run(1);
				over = W->snk[SPK].in && !W->snk[SPK].gate && W->snk[SPK].level > want ? over + 1 : 0;
				if (over * STEP > 100) W->loud++;
			}
			if ((W->loud || W->snk[SPK].gate || W->snk[SPK].level != want || W->saved != want) && n++ < 4)
				printf("       a start with the cable in: speaker at %d, saved %d: pulled, it is at %d, saved %d\n", own, saved, W->snk[SPK].level, W->saved);
		}
#endif

	for (int e = 0; e < EVENTS; e++) n += bad[e];
	printf("  %s %s: headphones in the jack never over their limit or at the speaker's level: %ld states, %d events in each"
	       " (%ld runs), %ld pairs of events, %d wrong\n", n ? "FAIL" : "ok  ", FAMILY, states, EVENTS, singles, pairs, n);
	return n != 0;
}
