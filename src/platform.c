/* SPDX-License-Identifier: MIT AND PolyForm-Noncommercial-1.0.0 */
#include "plat_tmp.h"
#include "abswap.h"
#include "atomic.h"
#include "btnmap.h"
#include "clock.h"   /* CLOCK_ZONES[].posix: plat_clock_zone without a zone file */
#include "db.h"
#include "platform.h"
#include "portsnd.h"
#include "procwait.h"
#ifdef __linux__
#include "chldwait.h"
#endif
#include "audioout.h"

#include "ui.h"   /* the settings line shares the rail's weight and palette */
#include "platform_dev.h"
#if defined(PLATFORM_ANDROID)
#include "pd_bridge.h"
#endif
#include "shortcut.h"
#include "config.h"   /* CFG_MAX_SYSTEMS: one hotkey row per shelf */

#include <ctype.h>
#include <dirent.h>
#include <dlfcn.h>
#include <glob.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#ifdef __linux__
#include <linux/fb.h>
#include <linux/input.h>
#include <linux/rtc.h>
#include <sys/mman.h>
#include <sys/ioctl.h>
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <poll.h>
#include <stdarg.h>
#include <sys/file.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/time.h>
#include <sys/types.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

/* Hold-to-repeat. Short delay and a quick rate: this is a shelf you sweep
 * along, and waiting on a key repeat is the most obvious kind of slow. */
#define REPEAT_DELAY_MS 300
#define REPEAT_RATE_MS  90
/* How long the music may be stopped in the dark before the suspend goes on:
 * Playback Settings' Paused Sleep Delay, which main.c sets before each run
 * (plorpos-5tm.22). 0 never. */
static unsigned music_grace_ms = 60000u;
void plat_set_music_grace(unsigned ms) { music_grace_ms = ms; }
#define SKIP_HOLD_MS    500   /* a volume key held this long, Muse playing: a track skip */

int fd_power = -1; /* axp2202-pek: KEY_POWER */

/* ---- core options, read once from the library database ------------------- */
/* Lines before any [SECTION] apply to every game; a [TAG] section applies only
 * to that system, keyed on the same tag systems.cfg uses for saves and states.
 *
 * The per-system half exists because mgba_gb_model cannot be set globally.
 * Autodetect is right for Game Boy Color and GBA and wrong only for Game Boy,
 * where it reads the SGB flag and boots a Super Game Boy - a SNES accessory -
 * so a DMG cartridge comes out colorized and framed in a border, on a shelf
 * that says Game Boy. Pinning the model globally would force GBC titles into
 * DMG mode too, and a 0xC0 cartridge would refuse to boot. */
static struct { char tag[8]; char kv[192]; } coreopts[PLAT_COREOPT_MAX];
static int  ncoreopts = -1;   /* -1 = not read yet */

static bool coreopt_row(const char *key, const char *value, void *ctx)
{
	const char *rest = key + strlen("coreopt.");
	const char *dot = strchr(rest, '.');
	char kv[192];

	(void)ctx;
	if (!dot) return true;
	if (ncoreopts >= PLAT_COREOPT_MAX) {
		/* Once per row per load: the scan goes on so every dropped key is named, and a full table is
		 * not a silent option that never reaches its core (plorpos-0spp.19). */
		fprintf(stderr, "coreopts: table full (%d), dropping: %.60s\n", PLAT_COREOPT_MAX, key);
		return true;
	}

	/* Refused, not stored short. Half a key=value pair is still a
	 * valid-looking one, and it would be sent to a core as though someone
	 * meant it. */
	if ((size_t)(dot - rest) >= sizeof coreopts[0].tag ||
	    snprintf(kv, sizeof kv, "%s=%s", dot + 1, value) >= (int)sizeof kv) {
		fprintf(stderr, "coreopts: entry too long, ignoring: %.40s\n", key);
		return true;
	}
	snprintf(coreopts[ncoreopts].tag, sizeof coreopts[0].tag, "%.*s",
	         (int)(dot - rest), rest);
	snprintf(coreopts[ncoreopts].kv, sizeof coreopts[0].kv, "%s", kv);
	ncoreopts++;
	return true;
}

/* Keys are "coreopt.<tag>.<option>", with an empty tag for a global - so
 * "coreopt..mgba_sgb_borders" is global and "coreopt.GB.mgba_gb_model" is not.
 * The empty segment looks odd and is the point: one prefix scan brings back
 * both kinds, and coreopt_nth below still decides precedence. */
static void coreopts_load(void)
{
	ncoreopts = 0;
	db_each_prefix(db_lib(), "coreopt.", coreopt_row, NULL);
}

/* Global entries first, then this tag's, so a system can override a global. */
static int coreopt_nth(const char *tag, int want, const char **out)
{
	int pass, i, seen = 0;
	for (pass = 0; pass < 2; pass++)
		for (i = 0; i < ncoreopts; i++) {
			bool global = coreopts[i].tag[0] == '\0';
			if (pass == 0 ? !global : global) continue;
			if (pass == 1 && (!tag || strcmp(coreopts[i].tag, tag))) continue;
			if (seen++ == want) { if (out) *out = coreopts[i].kv; return 1; }
		}
	return 0;
}

/* The library's coreopt.* rows have changed (the launcher wrote one): read them again at the next launch. */
void plat_coreopts_reload(void) { ncoreopts = -1; }

int plat_coreopt_count(const char *tag)
{
	int n = 0;
	if (ncoreopts < 0) coreopts_load();
	while (coreopt_nth(tag, n, NULL)) n++;
	return n;
}

const char *plat_coreopt(const char *tag, int i)
{
	const char *kv = "";
	if (ncoreopts < 0) coreopts_load();
	coreopt_nth(tag, i, &kv);
	return kv;
}

/* ---- hotkeys, read once from the library, player-editable at runtime -----
 * One canonical binding string per system tag - "l2:ff,r2:rewind,x:savestate,
 * y:loadstate" - handed to Diatom as SETHOTKEYS after RUN, the same way
 * turbo's map already rides SETMAP. See diatom's ADR-0035.
 *
 * Unlike turbo, there is no shipped default: this is new and opt-in, and
 * seeding a binding the player never asked for is not what "opt-in" means.
 * A tag with no hotkey.<tag> row plays exactly as it always has. */
/* One row per shelf there can be. It was 16, and the RG DS has 19 shelves: the
 * 17th and later rows were dropped without a word (plorpos-rgds.15). */
#define HOTKEY_MAX CFG_MAX_SYSTEMS
static struct { char tag[8]; char map[320]; } hotkeys[HOTKEY_MAX];
static int nhotkeys = -1;                     /* -1 = not read yet */

static bool hotkey_row(const char *key, const char *value, void *ctx)
{
	const char *tag = key + strlen("hotkey.");

	(void)ctx;
	if (nhotkeys >= HOTKEY_MAX) {
		fprintf(stderr, "hotkey: more than %d rows; %s and later ignored\n", HOTKEY_MAX, key);
		return false;
	}
	if (strlen(tag) >= sizeof hotkeys[0].tag ||
	    strlen(value) >= sizeof hotkeys[0].map) {
		fprintf(stderr, "hotkey: entry too long, ignoring: %.32s\n", tag);
		return true;
	}
	snprintf(hotkeys[nhotkeys].tag, sizeof hotkeys[0].tag, "%s", tag);
	snprintf(hotkeys[nhotkeys].map, sizeof hotkeys[0].map, "%s", value);
	nhotkeys++;
	return true;
}

static void hotkeys_load(void)
{
	nhotkeys = 0;
	db_each_prefix(db_lib(), "hotkey.", hotkey_row, NULL);
}

/* A hotkey list as Diatom takes it. Diatom refuses a whole list that names an action it does not have,
 * and "hud" (the HUD Focus hotkey of PokeDaisy's own SDL host) is none of its: dropped, so the
 * fast-forward, rewind and state hotkeys beside it still work. PokeDaisy as a core puts the HUD
 * cursor on a core option button instead. */
void plat_hotkeys_for_diatom(const char *spec, char *out, size_t cap)
{
	size_t n = 0;

	if (!cap) return;
	out[0] = '\0';
	for (const char *p = spec ? spec : ""; *p;) {
		const char *e = strchr(p, ','), *colon;
		size_t len = e ? (size_t)(e - p) : strlen(p);

		colon = memchr(p, ':', len);
		if (!(colon && len - (size_t)(colon + 1 - p) == 3 && !memcmp(colon + 1, "hud", 3)) &&
		    n + len + 2 < cap) {
			memcpy(out + n, p, len);
			n += len;
			out[n++] = ',';
			out[n] = '\0';
		}
		p += len + (e ? 1 : 0);
	}
	if (n) out[n - 1] = '\0';
}

/* The binding string for this system, or "" for one with none set - never
 * NULL, so a caller building a SETHOTKEYS line needs no extra branch (an
 * empty spec is itself valid: Diatom's hotkeys_set("") means "no bindings",
 * which is exactly what "none set" should send). */
const char *plat_hotkey_map(const char *tag)
{
	int i;

	if (nhotkeys < 0) hotkeys_load();
	if (!tag) return "";
	for (i = 0; i < nhotkeys; i++)
		if (!strcmp(hotkeys[i].tag, tag)) return hotkeys[i].map;
	/* The DS on a unit with a right stick: its click is Stylus Tap until
	 * the player binds anything (plorpos-6ei.6) - a default, not a seed. */
	if (!strcmp(tag, "NDS") && plat_two_sticks()) return "d.r3:stylus";
	return "";
}

/* Persists AND updates the cache in the same call - unlike turbo's map,
 * this is written from a live settings screen, not only ever read, so a
 * second lookup on the same tag before the next full reload must see what
 * was just set rather than a stale row. */
void plat_hotkey_set(const char *tag, const char *spec)
{
	char key[16];
	int i;

	if (nhotkeys < 0) hotkeys_load();
	if (!tag) return;
	snprintf(key, sizeof key, "hotkey.%s", tag);
	db_set_str(db_lib(), key, spec ? spec : "");

	for (i = 0; i < nhotkeys; i++)
		if (!strcmp(hotkeys[i].tag, tag)) break;
	if (i == nhotkeys && nhotkeys < HOTKEY_MAX) nhotkeys++;
	if (i < HOTKEY_MAX) {
		snprintf(hotkeys[i].tag, sizeof hotkeys[0].tag, "%s", tag);
		snprintf(hotkeys[i].map, sizeof hotkeys[0].map, "%s", spec ? spec : "");
	}
}

/* ---- the hotkey modifiers: the keys a binding may be held under (diatom's
 * ADR-0038, plorpos-gkd.43.1). Each binding names its own since plorpos-6ei.6
 * ("l3+a:ff"); hkmod, once a row of the Hotkeys screen, is now only what a
 * spec saved before means. The stick click is the two-stick units'; R3 left
 * the set to be a trigger of its own (plorpos-6ei.6). */
#if defined(PLATFORM_GKD)
/* The GKD's free Home key and its stick click as well (ADR-0037). */
static const char *const HKMOD_WIRE[]  = { "menu", "home", "l3", "select" };
static const char *const HKMOD_LABEL[] = { "Menu", "Home", "Stick Click", "Select" };
#else
static const char *const HKMOD_WIRE[]  = { "menu", "select", "l3" };
static const char *const HKMOD_LABEL[] = { "Menu", "Select", "L Stick Click" };
#endif

int plat_hotkey_modifiers(const char *const **wire, const char *const **label)
{
	*wire = HKMOD_WIRE;
	*label = HKMOD_LABEL;
#if defined(PLATFORM_GKD)
	return 4;
#else
	return plat_two_sticks() ? 3 : 2;
#endif
}

/* The stored choice if this device offers it, else the default - never NULL. */
const char *plat_hotkey_modifier(void)
{
	static char cur[16];
	const char *const *wire, *const *label;
	int i, n = plat_hotkey_modifiers(&wire, &label);

	db_get_str(db_dev(), "hkmod", cur, sizeof cur, wire[0]);
	for (i = 0; i < n; i++)
		if (!strcmp(cur, wire[i])) return wire[i];
	return wire[0];
}

const char *P_CORES, *P_STATES;

void paths_init(void)
{
	static char cores[512], states[512];
	const char *v;
	if ((v = getenv("TORTOS_ROOT"))) P_ROOT = v;
	if ((v = getenv("TORTOS_CARD"))) P_CARD = v;
	if ((v = getenv("TORTOS_ROMS"))) P_ROMS = v;
	if ((v = getenv("TORTOS_USERDATA"))) P_USERDATA = v;
	if ((v = getenv("TORTOS_SHARED"))) P_SHARED = v;
	if ((v = getenv("TORTOS_WEB")))    P_WEB = v;
	if ((v = getenv("TORTOS_FONT"))) P_FONT = v;
	snprintf(cores, sizeof cores, "%s/cores", P_ROOT);
	P_CORES = (v = getenv("TORTOS_CORES")) ? v : cores;
#if defined(PLATFORM_ANDROID)
	/* Where a plorpOS card has them: one card, one set of states. */
	snprintf(states, sizeof states, "%s/.userdata/shared/.tortos", P_CARD);
#else
	snprintf(states, sizeof states, "%s/.tortos", P_SHARED);
#endif
	P_STATES = states;
}

unsigned plat_now_ms(void) { return SDL_GetTicks(); }

/* Set from main's SIGTERM handler. Surfaced here rather than checked at each
 * call site because `quit_requested` is already polled by every loop in the
 * program, so one assignment reaches all of them - including modal loops that
 * were written later and would otherwise have to remember. The keyboard was
 * exactly that case: it checked quit_requested and not main's want_quit, so
 * SIGTERM was ignored while it was open and `make adb-restart` silently did
 * nothing until the process was killed with -9. */
volatile sig_atomic_t g_terminating;

void plat_terminate(void) { g_terminating = 1; }

void set_btn(in_state *st, in_button b, bool down)
{
	if (b == IN_ACCEPT || b == IN_BACK)      /* Swap A and B in Menus */
		b = ab_press(b == IN_BACK, down) ? IN_BACK : IN_ACCEPT;
	set_btn_as(st, b, down);
}

static sc_start start_w;
_Static_assert(IN_COUNT <= SC_BTNS, "SC_BTNS < IN_COUNT");
void plat_start_spent(void) { start_w.alone = false; }
void start_flushed(void) { sc_start_flush(&start_w, plat_now_ms()); }
void start_replayed(void) { start_w.alone = true; }

void set_btn_as(in_state *st, in_button b, bool down)
{
	if (b == IN_NONE) return;
	if (sc_start_step(&start_w, b == IN_START, b, down, plat_now_ms())) st->pressed[IN_START_TAP] = true;
	if (down && !st->down[b]) {
		st->pressed[b] = true;
		st->down_since[b] = SDL_GetTicks();
		st->last_repeat[b] = 0;
	}
	st->down[b] = down;
}

bool in_repeat(in_state *st, in_button b)
{
	if (st->pressed[b]) return true;
	if (!st->down[b]) return false;
	Uint32 now = SDL_GetTicks();
	if (now - st->down_since[b] < REPEAT_DELAY_MS) return false;
	if (now - st->last_repeat[b] < REPEAT_RATE_MS) return false;
	st->last_repeat[b] = now;
	return true;
}

/* Whether the last game ended because the player hit power rather than because
 * they quit. The launcher owns the shutdown sequence, so it has to be able to
 * tell the two apart when control comes back. */
static bool run_power_pressed;

static unsigned run_asleep_ms;
static unsigned run_menu_at;   /* plat_now_ms of the last Menu press */
bool plat_run_power_pressed(void) { return run_power_pressed; }
unsigned plat_run_asleep_ms(void) { return run_asleep_ms; }
unsigned plat_run_menu_age_ms(void) { return plat_now_ms() - run_menu_at; }
void plat_note_power_pressed(void) { run_power_pressed = true; }

extern char **environ;

/* The environment a child starts with: this process's, with `envkv` laid over
 * it - each "KEY=VALUE" replacing any KEY already there. Built BEFORE the fork
 * and handed to execve, so between fork and exec the child calls nothing but
 * chdir, setsid, execve, write and _exit.
 *
 * Both forks below used to putenv each pair in the child, and one reported a
 * failed exec with fprintf. Neither is async-signal-safe, which is all POSIX
 * promises a child of a threaded process may call before it execs - and this
 * process has threads, the art resizer among them writing to stderr. Whether
 * glibc's own fork makes those two safe anyway was never checked; building the
 * environment first removes the question.
 *
 * The strings are borrowed, not copied: environ's and the caller's both outlive
 * the exec that uses them. Only the array is allocated, and the parent frees it
 * once the fork is done. */
static char **child_environ(const char *const envkv[])
{
	size_t have = 0, add = 0, i, k, n = 0;
	char **out;

	while (environ && environ[have]) have++;
	while (envkv && envkv[add]) add++;
	if (!(out = malloc((have + add + 2) * sizeof *out))) return NULL;   /* one more: plat_run */
	for (i = 0; i < have; i++) {
		const char *eq = strchr(environ[i], '=');
		size_t klen = eq ? (size_t)(eq - environ[i]) : strlen(environ[i]);
		bool replaced = false;

		for (k = 0; k < add && !replaced; k++)
			replaced = !strncmp(envkv[k], environ[i], klen) && envkv[k][klen] == '=';
		if (!replaced) out[n++] = environ[i];
	}
	for (k = 0; k < add; k++)
		if (strchr(envkv[k], '=')) out[n++] = (char *)envkv[k];
	out[n] = NULL;
	return out;
}

#ifdef __linux__
/* The child's end ends plat_run's wait: only keys did, so the way back to the
 * list began with whatever was left of a 100 ms nap (plorpos-b94k.13). */
static chld_wait g_end = { .fd = -1 };

#if defined(PLAT_STILL)
/* This much in it is the child's own word that its window is gone: what is
 * left of the video player's way out (0.2 s on the Brick) shows nothing. */
#define CHLD_OFF_SCREEN (1ull << 32)
static char off_screen_env[40];
#endif
#endif

/* fork and exec, with the environment child_environ built before the fork. */
static pid_t run_fork(char *const argv[], char **env, const char *workdir)
{
	size_t alen = strlen(argv[0]);
	pid_t pid = fork();

	if (pid == 0) {
		ssize_t w;

		setpgid(0, 0);   /* a group of its own: see group_term */
		if (workdir) {
			if (chdir(workdir) != 0) { /* still try to run */ }
		}
#if defined(PLAT_STILL)
		if (g_end.fd >= 0) fcntl(g_end.fd, F_SETFD, 0);   /* off_screen_env's */
#endif
		if (portsnd_enter()) execve(argv[0], argv, env);
		/* write, not fprintf - see child_environ. */
		w = write(2, "execve ", 7);
		w = write(2, argv[0], alen);
		w = write(2, ": failed\n", 9);
		(void)w;
		_exit(127);
	}
	if (pid > 0) setpgid(pid, pid);   /* both sides, so no signal beats it */
	return pid;
}

#ifdef __linux__
/* A child is a process group of its own (run_fork), and is frozen, thawed and
 * killed as one: a PortMaster port is a script whose game is its grandchild,
 * which a signal to the script alone never reached (plorpos-3yv.86.3). For
 * Diatom and PICO-8 the group is the one process, as before. */
static void group_kill(pid_t pid, int sig)
{
	if (kill(-pid, sig) != 0) kill(pid, sig);
}

/* Ending a child: TERM to the group but its leader, so a port's script
 * outlives its game and runs its own cleanup after it (pm_finish, westonwrap
 * cleanup: gptokeyb, the runtimes' mounts) - and not to the script's tee
 * (exec > >(tee log.txt)), whose end would take the script down with SIGPIPE
 * mid-cleanup. A child with nothing under it gets the TERM itself. CONT as
 * well: a stopped process does not act on TERM. After 3 s KILL to those same
 * processes, if still there (Sopwith ignores TERM) - not to the cleanup the
 * script started since, which a KILL to the group then cut short, leaving
 * /tmp/godot mounted (plorpos-3yv.86.4). The whole group only at
 * GROUP_KILL_MS, if the script is still there. */
#define GROUP_KILL_MS 8000
#define GROUP_MAX     64

typedef struct { pid_t p[GROUP_MAX]; int n; } termed;

static void group_term(pid_t pid, termed *t)
{
	DIR *d = opendir("/proc");
	struct dirent *e;

	t->n = 0;
	while (d && (e = readdir(d))) {
		pid_t p = (pid_t)atoi(e->d_name);
		char path[64], comm[32] = "";
		FILE *f;

		if (p <= 0 || p == pid || getpgid(p) != pid) continue;
		snprintf(path, sizeof path, "/proc/%d/comm", (int)p);
		if ((f = fopen(path, "r"))) {
			if (!fgets(comm, sizeof comm, f)) comm[0] = '\0';
			fclose(f);
		}
		if (!strcmp(comm, "tee\n") || t->n == GROUP_MAX) continue;
		kill(p, SIGTERM);
		t->p[t->n++] = p;
	}
	if (d) closedir(d);
	if (!t->n) t->p[t->n++] = pid, kill(pid, SIGTERM);
	group_kill(pid, SIGCONT);
}

static void group_term_kill(pid_t pid, const termed *t)
{
	for (int i = 0; i < t->n; i++)
		if (t->p[i] == pid || getpgid(t->p[i]) == pid) kill(t->p[i], SIGKILL);
}
#endif

#ifdef __linux__
/* End a child and wait for it: TERM, then KILL after 3 s. CONT as well, as a
 * stopped process does not act on TERM. For Reset, which has to know the old
 * one is gone before it starts the new. */
static void run_end(pid_t pid)
{
	int ms, status;
	termed t;

	group_term(pid, &t);
	for (ms = 0; ms < GROUP_KILL_MS; ms += 100) {
		if (waitpid(pid, &status, WNOHANG) != 0) break;
		if (ms == 3000) group_term_kill(pid, &t);
		usleep(100 * 1000);
	}
	if (ms >= GROUP_KILL_MS) {
		group_kill(pid, SIGKILL);
		waitpid(pid, &status, 0);
	}
	kill(-pid, SIGKILL);   /* anything of it the script left behind */
}

static void level_nudge(bool bright, int d)
{
	if (bright) plat_brightness_nudge(d);
	else        plat_volume_nudge(d);
}

/* What the volume keys ask of Muse while a game runs, for the launcher's game
 * tick to carry out - platform.c does not know Muse. Posted by plat_run's own
 * key reads (PortMaster, native PICO-8) and by Diatom's "SKIP dir=..." line
 * (plorpos-7wu.3, .5). One slot: the tick is ten a second. */
static int g_musickey;
static int g_skip_keys = 3;     /* plat_skip_keys: bit 0 Vol+, bit 1 Vol- */
int plat_musickey_take(void)
{
	int v = g_musickey;

	g_musickey = MUSICKEY_NONE;
	return v;
}

/* A level key held in native PICO-8 repeats at the shelf's pace,
 * REPEAT_DELAY_MS then REPEAT_RATE_MS (plorpos-xpt.1.1), as it does in a
 * Diatom game now. One hold at a time, keeping the kind its press had; the
 * kernel is asked before each step whether the key is still down, and the hold
 * is dropped when the menu opens or the device sleeps - a key held into the
 * menu stepping on after Continue was why holds were taken out here before
 * (plorpos-gkd.50.26). */
typedef struct { int fd, code, d; bool bright; unsigned next; bool skip; } lv_hold;

/* Whether Muse plays (plat_run's tick says), and the two keys' state across
 * the three nodes they can arrive on: down, and whether the press's own step
 * changed the level (so a skip or a chord can take it back). [0] Vol+. */
static bool lv_muse, lv_down[2], lv_moved[2];
static unsigned lv_t[2];        /* when each went down */

/* Asked of the kernel. The loop drops what is pending after a menu and a
 * sleep, so a release can be lost and a key read as held for the rest of the
 * run: every lone Vol+ was then a chord and toggled Muse (plorpos-7wu.5). */
static bool lv_key_held(int fd, int code)
{
	unsigned char keys[KEY_MAX / 8 + 1];

	memset(keys, 0, sizeof keys);
	return fd >= 0 && ioctl(fd, EVIOCGKEY(sizeof keys), keys) >= 0 &&
	       (keys[code / 8] & (1u << (code % 8)));
}

static void lv_hold_start(lv_hold *h, int fd, int code, bool bright, int d)
{
	*h = (lv_hold){ fd, code, d, bright, plat_now_ms() + REPEAT_DELAY_MS, false };
	if (!h->next) h->next = 1;
}

/* A level key went down. Volume, with the other key already down: both
 * together are Muse's pause/play, and the first one's step is taken back.
 * Otherwise a step - and while Muse plays, a hold of SKIP_HOLD_MS is the next
 * (Vol+) or previous (Vol-) track instead of the repeat (plorpos-7wu.2, .5).
 * Brightness (a modifier held) is only ever the step and its repeat. */
static void lv_press(lv_hold *h, int fd, int code, bool bright, int d)
{
	int k = d > 0 ? 0 : 1;

	if (!bright) {
		unsigned now = plat_now_ms();

		/* A key tracked as down for over a second that the kernel says is up
		 * lost its release: not a chord. */
		if (lv_down[1 - k] && now - lv_t[1 - k] > 1000 &&
		    !lv_key_held(fd, k == 0 ? KEY_VOLUMEDOWN : KEY_VOLUMEUP))
			lv_down[1 - k] = false;
		lv_down[k] = true;
		lv_t[k] = now;
		if (lv_down[1 - k]) {
			if (lv_moved[1 - k]) plat_volume_nudge(k == 0 ? +1 : -1);
			lv_moved[1 - k] = lv_moved[k] = false;
			h->next = 0;
			g_musickey = MUSICKEY_TOGGLE;
			return;
		}
	}
	{
		int before = bright ? 0 : plat_volume_get();

		level_nudge(bright, d);
		lv_moved[k] = !bright && plat_volume_get() != before;
	}
	lv_hold_start(h, fd, code, bright, d);
	if (!bright && lv_muse && (g_skip_keys >> k & 1)) {
		h->skip = true;
		h->next = plat_now_ms() + SKIP_HOLD_MS;
		if (!h->next) h->next = 1;
	}
}

static void lv_release(lv_hold *h, int fd, int code)
{
	if (code == KEY_VOLUMEUP)   lv_down[0] = false;
	if (code == KEY_VOLUMEDOWN) lv_down[1] = false;
	if (h->fd == fd && h->code == code) h->next = 0;
}

/* Due: step again if the key is still held. True when it stepped. */
static bool lv_hold_tick(lv_hold *h)
{
	unsigned char keys[KEY_MAX / 8 + 1];

	if (!h->next || (int)(plat_now_ms() - h->next) < 0) return false;
	memset(keys, 0, sizeof keys);
	if (ioctl(h->fd, EVIOCGKEY(sizeof keys), keys) < 0 ||
	    !(keys[h->code / 8] & (1u << (h->code % 8)))) {
		h->next = 0;
		return false;
	}
	if (h->skip) {   /* held long enough: a skip, once, and the step goes back */
		int k = h->d > 0 ? 0 : 1;

		h->next = 0;
		if (lv_moved[k]) plat_volume_nudge(-h->d);
		g_musickey = h->d > 0 ? MUSICKEY_NEXT : MUSICKEY_PREV;
		return false;
	}
	h->next = plat_now_ms() + REPEAT_RATE_MS;
	if (!h->next) h->next = 1;
	level_nudge(h->bright, h->d);
	return true;
}

/* How long poll may sleep: the usual 100 ms, or until the hold is due. */
static int lv_hold_wait(const lv_hold *h)
{
	int left;

	if (!h->next) return 100;
	left = (int)(h->next - plat_now_ms());
	return left < 0 ? 0 : left > 100 ? 100 : left;
}
#endif

/* Where a child's sound goes, for native PICO-8's pico8sdl.so
 * (plorpos-7ny.35) and the video player (plorpos-b94k.2) to follow: "-"
 * nothing, "" the default device, else the headset's PCM and its link id - a
 * headset that went and came back reopens. tmpfs. Under PipeWire the streams
 * move by themselves, and the player only learns from it that a headset went. */
#define PICO8_AUDIO     PLAT_TMP "/plorpos-pico8-audio"       /* tools/pico8sdl.c's too */
#define PICO8_AUDIO_NOW PLAT_TMP "/plorpos-pico8-audio-now"   /* what it has open */

static char pa_said[192];

void plat_child_audio(const char *dev, const char *link)
{
	char want[192];
	FILE *f;

	snprintf(want, sizeof want, "%s\t%s\n", dev ? dev : "-",
	         dev && dev[0] && link ? link : "");
	if (!strcmp(want, pa_said)) return;
	if (!(f = fopen(PICO8_AUDIO ".tmp", "w"))) return;
	fputs(want, f);
	if (fclose(f) != 0 || rename(PICO8_AUDIO ".tmp", PICO8_AUDIO) != 0) return;
	snprintf(pa_said, sizeof pa_said, "%s", want);
}

void plat_child_audio_reset(void)
{
	unlink(PICO8_AUDIO);
	unlink(PICO8_AUDIO_NOW);
	pa_said[0] = '\0';
}

/* plat_run_own_menu's: for the next run, and of this one. */
static bool own_menu_next, run_own_menu;
void plat_run_own_menu(void) { own_menu_next = true; }

/* A level key while the video player runs: nothing of the launcher's is on
 * the screen then, so the player is told and draws the bar (plorpos-lxzb.45).
 * tmpfs; video/audio.c reads it. */
#define VIDEO_LEVEL "/tmp/plorpos-video-level"

#if !defined(PLAT_PIPEWIRE)
/* Before the menu freezes it: a headset PICO-8 holds is let go first, so Muse
 * started from the menu can have it - a bluealsa PCM takes one opener, and a
 * frozen process lets go of nothing. Costs the menu one headset close, only
 * while PICO-8 is on the headset (the user's choice, 2026-10-07). */
static void child_audio_release(void)
{
	char now[192] = "";
	unsigned t0 = plat_now_ms();
	FILE *f = fopen(PICO8_AUDIO_NOW, "r");

	if (!f) return;
	if (!fgets(now, sizeof now, f)) now[0] = '\0';
	fclose(f);
	if (!now[0] || now[0] == '-') return;
	/* PICO-8 shares the codec; the video player opens it as Muse does, and
	 * on the H700 only one of them can have it. */
	if (now[0] == '\t' && !run_own_menu) return;
	/* The Bricks name the codec (AOUT_CODEC_PCM): dmix shares it, so there is
	 * nothing to let go of and no reason to keep the menu waiting for it. */
	if (AOUT_CODEC_PCM[0] && !strncmp(now, AOUT_CODEC_PCM "\t", sizeof AOUT_CODEC_PCM))
		return;
	plat_child_audio(NULL, NULL);
	while (plat_now_ms() - t0 < 400) {
		usleep(5000);
		if (!(f = fopen(PICO8_AUDIO_NOW, "r"))) break;
		if (!fgets(now, sizeof now, f)) now[0] = '\0';
		fclose(f);
		if (now[0] == '-') break;
	}
	fprintf(stderr, "run: sound %s in %u ms\n",
	        now[0] == '-' ? "let go" : "NOT let go", plat_now_ms() - t0);
}
#endif

/* See platform_dev.h. */
static struct { bool held, spent, swpulse; unsigned t0; } mf;

void menu_filter_reset(bool held_now)
{
	mf.held = mf.spent = held_now;
	mf.swpulse = false;
}

void menu_filter(in_state *st)
{
	bool raw = st->down[IN_MENU];
	int b;

	if (mf.swpulse) { st->down[IN_SWITCHER] = false; mf.swpulse = false; }
	st->pressed[IN_MENU] = false;            /* never on the press */
	if (raw && !mf.held) {
		mf.held = true;
		mf.spent = false;
		mf.t0 = plat_now_ms();
	}
	if (mf.held && raw) {
		for (b = 0; b < IN_COUNT; b++)
			if (b != IN_MENU && st->pressed[b]) mf.spent = true;   /* a chord */
		if (!mf.spent && plat_now_ms() - mf.t0 >= SWITCHER_HOLD_MS) {
			mf.spent = true;
			st->pressed[IN_SWITCHER] = st->down[IN_SWITCHER] = true;
			mf.swpulse = true;
		}
	}
	if (mf.held && !raw) {
		mf.held = false;
		if (!mf.spent) st->pressed[IN_MENU] = true;
	}
}

/* Menu Hold off (plorpos-bn9.21): SETHOTKEYS says hold=off, and no run loop
 * here pauses a game for a hold. */
static bool menu_hold_off;
void plat_menu_hold(bool on) { menu_hold_off = !on; }

static gesture run_menu_why;

gesture plat_run_menu_why(void) { return run_menu_why; }

bool plat_abs_pressed(int fd, const struct input_event *ev)
{
#ifdef __linux__
	struct input_absinfo ai;

	if (fd >= 0 && ioctl(fd, EVIOCGABS(ev->code), &ai) == 0 && ai.maximum > ai.minimum)
		return ev->value > ai.minimum + (ai.maximum - ai.minimum) / 2;
#endif
	(void)fd;
	return ev->value > 0;
}
/* The running port's quiet, from outside plat_run's loop: Muse open on the
 * RG DS's secondary beside it runs the tick itself (plorpos-rgds.18.3.5). */
static pid_t g_run_pid = -1;
void plat_child_quiet(bool quiet) { if (g_run_pid > 0) child_quiet(g_run_pid, quiet); }
pid_t plat_run_child(void) { return g_run_pid; }
#if defined(PLATFORM_RGDS)
bool plat_run_gone(void)
{
	siginfo_t si = { 0 };

	return g_run_pid > 0 && waitid(P_PID, (id_t)g_run_pid, &si, WEXITED | WNOHANG | WNOWAIT) == 0 && si.si_pid == g_run_pid;
}
#endif


#if defined(PLATFORM_ROTATE)
/* The swivel over a running game (plorpos-5eq.1): closing is a POWER tap or
 * the swipe that opens Muse, opening is the swipe that opens the switcher.
 * The other Open rows only wake while a game runs (owner), unless the game
 * is not kept: then "main shelf" ends it (plorpos-5eq.23). */
static int sw_closed_act, sw_open_act;
static bool sw_keep_game = true;

void plat_set_swivel(int closed, int open, bool keep_game)
{
	sw_closed_act = closed;
	sw_open_act = open;
	sw_keep_game = keep_game;
}

static gesture swivel_in_game(bool *tap)
{
	switch (plat_swivel_take()) {
	case SWIVEL_CLOSED:
		if (sw_closed_act == SWC_SLEEP) *tap = true;
		else if (sw_closed_act == SWC_MUSE) return GESTURE_MUSE;
		break;
	case SWIVEL_OPENED:
		if (sw_open_act == SWO_RECENTS) return GESTURE_RECENTS;
		if (sw_open_act == SWO_SHELF && !sw_keep_game) return GESTURE_SHELF;
		break;
	default:
		break;
	}
	return GESTURE_NONE;
}
#endif

#if defined(PLAT_STILL)
static SDL_Surface *still;

void plat_still_keep(SDL_Renderer *r)
{
	int w, h;

	plat_still_drop();
	if (SDL_GetRendererOutputSize(r, &w, &h) != 0) return;
	still = SDL_CreateRGBSurfaceWithFormat(0, w, h, 32, SDL_PIXELFORMAT_ARGB8888);
	if (still && SDL_RenderReadPixels(r, NULL, SDL_PIXELFORMAT_ARGB8888, still->pixels, still->pitch) != 0)
		plat_still_drop();
}

/* As plat_present over a frozen child: ARGB8888 is fb0's own order, and the
 * RG28XX's panel stands on its side. A new window clears its pages as it is
 * made, two or three of them, so the picture goes on the fourth where fb0 has
 * one (21 on the Brick), and on all of them where not. */
bool plat_still_show(void)
{
#ifdef __linux__
	struct fb_fix_screeninfo fix;
	struct fb_var_screeninfo v;
	uint8_t *fb = MAP_FAILED;
	uint32_t page = 0, pages;
	bool turned;
	int fd = still ? open("/dev/fb0", O_RDWR | O_CLOEXEC) : -1;

	if (fd < 0) return false;
	if (ioctl(fd, FBIOGET_FSCREENINFO, &fix) != 0 || ioctl(fd, FBIOGET_VSCREENINFO, &v) != 0) goto no;
	turned = v.xres != v.yres && (int)v.yres == still->w && (int)v.xres == still->h;
	if (v.bits_per_pixel != 32 || v.red.offset != 16 || v.green.offset != 8 || v.blue.offset != 0 ||
	    v.xoffset != 0 || v.yres == 0 ||
	    (!turned && ((int)v.xres != still->w || (int)v.yres != still->h))) goto no;
	pages = fix.smem_len / (v.yres * fix.line_length);
	if (pages > v.yres_virtual / v.yres) pages = v.yres_virtual / v.yres;
	if (pages > 4) pages = 4;
	if (pages == 4) page = 3;
	fb = mmap(NULL, fix.smem_len, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
	if (fb == MAP_FAILED) goto no;
	for (; page < pages; page++) {
		uint8_t *to = fb + (size_t)page * v.yres * fix.line_length;

		for (int y = 0; y < still->h; y++) {
			const uint32_t *s = (const uint32_t *)((uint8_t *)still->pixels + (size_t)y * (size_t)still->pitch);

			if (!turned) { memcpy(to + (size_t)y * fix.line_length, s, (size_t)still->w * 4); continue; }
			for (int x = 0; x < still->w; x++)
				*(uint32_t *)(to + (size_t)(still->w - 1 - x) * fix.line_length + (size_t)y * 4) = s[x];
		}
	}
	munmap(fb, fix.smem_len);
	if (pages == 4) v.yoffset = 3 * v.yres;
#if !defined(PLATFORM_ZERO28)                /* its panel shows a copy made on a pan */
	if (pages == 4)
#endif
		ioctl(fd, FBIOPAN_DISPLAY, &v);
	close(fd);
	return true;
no:
	close(fd);
#endif
	return false;
}

void plat_still_drop(void)
{
	SDL_FreeSurface(still);
	still = NULL;
}
#endif

#if defined(PLATFORM_RGDS)
/* ---- a video beside the shelf or a game (platform.h, plorpos-b94k.47) ---- */
#define BESIDE_KILL_MS 2500        /* the player gives itself 2 s to go */

static struct {
	pid_t pid;                 /* 0 none */
	bool placed, over;         /* over: not told yet, `rc` how */
	int rc;
	unsigned place_at, start_at;
	unsigned term_at;          /* when it was told to end, 0 not */
	char prog[512];
} bs;
static char run_prog[512];         /* plat_run's child, while it runs */

static bool beside_reap(void);

pid_t plat_beside_pid(void) { return bs.pid > 0 ? bs.pid : -1; }

bool plat_beside_start(char *const argv[], const char *const envkv[], const char *workdir)
{
	char **env;
	pid_t pid;

	/* The player would go with the thread that forked it. */
	if ((pid_t)syscall(SYS_gettid) != getpid()) { fprintf(stderr, "beside: not from this thread\n"); return false; }
	/* One that a stop could not end in time may have gone since. */
	if (!beside_reap() || (g_run_pid > 0 && !strcmp(run_prog, argv[0]))) {
		fprintf(stderr, "beside: a player is on already\n");
		return false;
	}
	if (!(env = child_environ(envkv))) return false;
	rgds_beside_rules();
	pid = run_fork(argv, env, workdir);
	free(env);
	if (pid <= 0) return false;
	memset(&bs, 0, sizeof bs);
	bs.pid = pid;
	bs.start_at = plat_now_ms();
	snprintf(bs.prog, sizeof bs.prog, "%s", argv[0]);
	return true;
}

/* Gone, or not yet; never waits. */
static bool beside_reap(void)
{
	pid_t pid = bs.pid, r;
	int st = 0;

	if (pid <= 0) return true;
	if ((r = waitpid(pid, &st, WNOHANG)) == 0 || (r < 0 && errno == EINTR)) return false;
	kill(-pid, SIGKILL);       /* anything of it left behind */
	bs.pid = 0;
	bs.over = true;
	bs.rc = r == pid && WIFEXITED(st) ? WEXITSTATUS(st) : -1;
	fprintf(stderr, "beside: over, exit %d%s\n", bs.rc, bs.term_at ? ", as told" : "");
	rgds_beside_gone();
	return true;
}

plat_beside plat_beside_poll(int *rc)
{
	unsigned now = plat_now_ms();

	if (beside_reap()) {
		if (!bs.over) return BESIDE_NONE;
		bs.over = false;
		if (rc) *rc = bs.rc;
		return BESIDE_OVER;
	}
	if (bs.term_at) {
		if ((int)(now - bs.term_at) > BESIDE_KILL_MS) group_kill(bs.pid, SIGKILL);
		return BESIDE_ON;
	}
	/* Until sway has mapped the window: every 100 ms, later once a second. */
	if (!bs.placed && now - bs.place_at >= (now - bs.start_at < 5000 ? 100 : 1000)) {
		bs.placed = rgds_beside_place();
		bs.place_at = plat_now_ms();
		if (bs.placed) fprintf(stderr, "beside: window up in %u ms\n", bs.place_at - bs.start_at);
	}
	return BESIDE_ON;
}

void plat_beside_stop(bool wait)
{
	if (beside_reap()) return;
	if (!bs.term_at) {
		group_kill(bs.pid, SIGTERM);
		group_kill(bs.pid, SIGCONT);   /* a stopped one does not act on it */
		bs.term_at = plat_now_ms() | 1;
	}
	while (wait && !beside_reap()) {
		int ms = (int)(plat_now_ms() - bs.term_at);

		if (ms > BESIDE_KILL_MS) group_kill(bs.pid, SIGKILL);
		if (ms > BESIDE_KILL_MS + 1000) break;     /* stuck in the kernel: poll has it */
		usleep(5000);
	}
}

static bool bs_frozen, bs_slept;

bool plat_beside_slept(void)
{
	bool was = bs_slept;

	bs_slept = bs_frozen;
	return was;
}

void plat_beside_freeze(bool on)
{
	bs_frozen = on;
	if (on) bs_slept = true;
	if (bs.pid > 0 && !bs.term_at) group_kill(bs.pid, on ? SIGSTOP : SIGCONT);
}
#endif

static pwr_action run_idle;
void plat_run_idle(pwr_action what) { run_idle = what; }

/* After a sleep, before the child is thawed: it is told where its sound goes
 * now, at the level sent again, and not left with what was true before
 * (plorpos-lxzb.48). A DAC the wake makes anew gets a second to come back, or a
 * film would pause as if it had been pulled. */
static void child_wake(run_tick_fn on_tick, void *ctx)
{
#if !defined(PLAT_PIPEWIRE)
	bool dac = strstr(pa_said, "CARD=") != NULL;
	unsigned t0 = plat_now_ms();

	if (!on_tick) return;
	for (;;) {
		on_tick(ctx);
		if (!dac || strstr(pa_said, "CARD=") || plat_now_ms() - t0 > 1000) return;
		usleep(20000);
	}
#else
	(void)on_tick; (void)ctx;
#endif
}

int plat_run(char *const argv[], const char *const envkv[], const char *workdir,
             run_menu_fn on_menu, run_tick_fn on_tick, void *ctx)
{
	pid_t pid;
	char **env = child_environ(envkv);
	int status = 0;

	run_own_menu = own_menu_next;
	own_menu_next = false;
	if (!env) return -1;
	if (run_own_menu) unlink(VIDEO_LEVEL);   /* the last run's */
#if defined(PLATFORM_RGDS)
	/* A video over the whole screen: never two players. */
	if (bs.pid > 0 && !strcmp(bs.prog, argv[0])) plat_beside_stop(true);
	snprintf(run_prog, sizeof run_prog, "%s", argv[0]);
#endif
	run_idle = PWR_NONE;
	run_power_pressed = false;
	run_asleep_ms = 0;
#ifdef __linux__
	cw_open(&g_end);
#if defined(PLAT_STILL)
	{
		int n = 0;

		while (env[n]) n++;
		snprintf(off_screen_env, sizeof off_screen_env, "PLORPOS_OFF_SCREEN_FD=%d", g_end.fd);
		if (g_end.fd >= 0) { env[n] = off_screen_env; env[n + 1] = NULL; }
	}
#endif
#endif
	pid = run_fork(argv, env, workdir);
	if (pid < 0) goto out;
	g_run_pid = pid;
#ifdef __linux__
	cw_start(&g_end, pid);
	/* Power as in a resident game: a tap sleeps with the child frozen and
	 * thawed on wake, a hold ends it and powers off (the caller's
	 * plat_run_power_pressed). The hold is also the escape hatch for a core
	 * that dead-ends on an error screen that eats no input. Menu, when
	 * asked, freezes the child under the caller's menu: native PICO-8 has
	 * no menu a pad can reach.
	 *
	 * Woken by the keys, not a 100 ms nap: the menu has to be up within
	 * 100 ms of the press (user, 2026-10-02), and the nap alone was up to
	 * all of it. The timeout is for the hold and the TERM->KILL clock. */
	struct input_event ev;
	bool pwr_down = false;
	int menu_code = 0;
	int fd_menu = on_menu ? menu_key(&menu_code) : -1;
	int fd_lv = levels_fd();
	int fd_ges = on_menu ? gesture_fd() : -1;
	struct pollfd pfd[5] = { { fd_power, POLLIN, 0 }, { fd_menu, POLLIN, 0 },
	                         { fd_lv, POLLIN, 0 }, { fd_ges, POLLIN, 0 }, { g_end.fd, POLLIN, 0 } };
	if (fd_ges >= 0) gesture_read();          /* touches from before the run */
	while (fd_power >= 0 && read(fd_power, &ev, sizeof ev) == (ssize_t)sizeof ev)
		; /* drain stale events */
	while (fd_menu >= 0 && read(fd_menu, &ev, sizeof ev) == (ssize_t)sizeof ev)
		;
	while (fd_lv >= 0 && read(fd_lv, &ev, sizeof ev) == (ssize_t)sizeof ev)
		;
	unsigned term_at = 0;   /* when TERM went, 0: not ending it */
	bool term_killed = false;   /* its game KILLed, the script let finish */
	termed ending;              /* what the TERM went to (group_term) */
	lv_hold hold = { 0 };
#if defined(PLATFORM_MIYOO)
#define FLIP_NO_DARK 1          /* the Flip pauses and mutes music in sleep (f1p.55) */
#else
#define FLIP_NO_DARK 0
#endif
	bool dark = false;               /* a power tap while Muse plays: screen off, music on */
	unsigned dark_t0 = 0, dark_stopped = 0;   /* when it began; when the music stopped, 0 playing */
	lv_down[0] = lv_down[1] = lv_moved[0] = lv_moved[1] = lv_muse = false;
	/* Every port alike since plorpos-gl5.4 (the Brick and the GKD read a
	 * press before): Menu is the brightness modifier too (Menu+Vol): a tap goes on its
	 * release, as pad_read and diatom have it, and only if no level key
	 * went with it. Opened on the press, the menu met the release as a tap
	 * of its own and closed again at once (plorpos-7ny.14). */
	bool menu_held = false, menu_spent = false;
	unsigned menu_t0 = 0;   /* held SWITCHER_HOLD_MS: the switcher (plorpos-gl5.3) */
	const int menu_value = 0;
	for (;;) {
		pid_t r = waitpid(pid, &status, WNOHANG);
		if (r == pid) break;
		if (r < 0) { pid = -1; goto out; }
		if (poll(pfd, 5, lv_hold_wait(&hold)) > 0 && pfd[4].revents) {
			uint64_t n;

			if (read(g_end.fd, &n, sizeof n) == (ssize_t)sizeof n) {   /* twice a run at most */
#if defined(PLAT_STILL)
				/* Not when it was ended: then the list may not be next. */
				if (n >= CHLD_OFF_SCREEN && !term_at) plat_still_show();
#endif
				continue;
			}
		}
		bool quit = false, menu = false;
		gesture swipe = fd_ges >= 0 ? gesture_read() : GESTURE_NONE;
#if defined(PLATFORM_ROTATE)
		bool sw_tap = false, sw_wake = false;

		/* In the music dark an opening wakes, as a tap does; nothing else. */
		if (dark) sw_wake = plat_swivel_dark();
		else if (!term_at) {
			gesture g = swivel_in_game(&sw_tap);

			if (on_menu && swipe == GESTURE_NONE) swipe = g;
		}
#endif
		if (on_tick && !term_at) {
			run_sound other = on_tick(ctx);

			lv_muse = other == RUN_MUSIC;
			child_quiet(pid, other != RUN_HEARD);
#if defined(PLATFORM_RGDS)
			/* Before Anbernic's release is read: it opens nothing (plorpos-j9cm). */
			if (rgds_swap_take()) menu_spent = true;
#endif
		}
		/* The volume keys: volume, or brightness with Home held, a step per
		 * press and, held, the shelf's repeat (lv_hold). */
		while (fd_lv >= 0 && read(fd_lv, &ev, sizeof ev) == (ssize_t)sizeof ev) {
			int d = ev.code == KEY_VOLUMEUP ? 1 : ev.code == KEY_VOLUMEDOWN ? -1 : 0;

			if (ev.type != EV_KEY || !d) continue;
			if (ev.value == 1) {
				bool bright = levels_alt();
#if defined(PLATFORM_RGDS)
				/* Anbernic is Menu, followed from its own events: asking
				 * the kernel would empty them out (platform_gkd.c
				 * swap_tick). It goes before Home, as in keys_read, and
				 * its release then opens nothing (plorpos-b94k.21). */
				if (menu_held) {
					rgds_bright_top();
					bright = menu_spent = true;
				}
#endif
				lv_press(&hold, fd_lv, ev.code, bright, d);
			} else if (ev.value == 0) {
				lv_release(&hold, fd_lv, ev.code);
			}
		}
#if defined(PLATFORM_H700) || defined(PLATFORM_RGDS)
		bool lid_tap = false;
#endif
		while (fd_power >= 0 && read(fd_power, &ev, sizeof ev) == (ssize_t)sizeof ev) {
#if defined(PLATFORM_MIYOO)
			if (ev.type == EV_KEY) plat_note_key(ev.code, ev.value);
#endif
			if (ev.type == EV_KEY && ev.code == KEY_POWER)
				pwr_down = ev.value != 0;
#if defined(PLATFORM_RGDS)
			/* Down and up both waiting: a session on the second screen took
			 * longer to close than the tap (plorpos-b94k.56). As a lid's. */
			if (ev.type == EV_KEY && ev.code == KEY_POWER && ev.value) lid_tap = true;
#endif
			/* The Rotate's volume keys share POWER's node (platform_rotate.c
			 * levels_fd) and were dropped here: no volume or brightness in
			 * a port or native PICO-8, and Menu+Vol held on into the switcher
			 * (plorpos-3yv.86.5). Elsewhere this node has POWER alone. */
			if (ev.type == EV_KEY && (ev.code == KEY_VOLUMEUP || ev.code == KEY_VOLUMEDOWN)) {
				int d = ev.code == KEY_VOLUMEUP ? 1 : -1;

				if (ev.value == 1) {
					bool bright = levels_alt();

					lv_press(&hold, fd_power, ev.code, bright, d);
					if (bright) menu_spent = true;
				} else if (ev.value == 0) {
					lv_release(&hold, fd_power, ev.code);
				}
			}
#if defined(PLATFORM_H700)
			if (ev.type == EV_KEY && ev.code == LID_CLOSE_KEY && ev.value == 1)
				lid_tap = true;
#endif
		}
#if defined(PLATFORM_RGDS)
		lid_tap |= rgds_lid_take();      /* the hall, debounced (plorpos-rgds.35) */
#endif
#if defined(PLATFORM_H700) || defined(PLATFORM_RGDS)
		/* A closed lid is a POWER tap: down, and up on the call below. Not
		 * in the music dark, where a tap wakes (plorpos-5tm.21). */
#if defined(PLATFORM_ROTATE)
		if (sw_tap) lid_tap = true;
#endif
		if (lid_tap && !term_at && !pwr_down && !dark) plat_power_tap_or_hold(true);
#endif
		if (!term_at) {
			pwr_action pa = plat_power_tap_or_hold(pwr_down);

			if (pa == PWR_NONE) pa = run_idle;
			run_idle = PWR_NONE;

#if defined(PLATFORM_ROTATE)
			if (dark && sw_wake && pa == PWR_NONE) pa = PWR_SLEEP;   /* the wake below */
#endif
			if (dark) {
				/* Music dark: a tap wakes; the music stopping for the grace
				 * period goes on to the suspend it was holding off. The
				 * volume keys and the tick, above, stay live throughout. */
				unsigned now = plat_now_ms();

				if (pa == PWR_SLEEP) {
					plat_screen(true);
					group_kill(pid, SIGCONT);
					plat_beside_freeze(false);
					dark = false;
					run_asleep_ms += now - dark_t0;
					fprintf(stderr, "sleep: music dark %us, woke (child)\n", (now - dark_t0) / 1000);
					pa = PWR_NONE;
					pwr_down = false;
				} else if (pa == PWR_NONE) {
					if (lv_muse) dark_stopped = 0;
					else if (!dark_stopped) dark_stopped = now ? now : 1;
					else if (music_grace_ms && now - dark_stopped >= music_grace_ms) {
						bool awake = plat_light_sleep(now - dark_stopped);

						if (awake) child_wake(on_tick, ctx);
						group_kill(pid, SIGCONT);
						plat_beside_freeze(false);
						dark = false;
						run_asleep_ms += plat_now_ms() - dark_t0;
						fprintf(stderr, "sleep: music stopped, %s after %us (child)\n",
						        awake ? "awake" : "no suspend, powering off",
						        (plat_now_ms() - dark_t0) / 1000);
						pwr_down = false;
						if (!awake) pa = PWR_POWEROFF;
					}
				}
			} else if (pa == PWR_SLEEP && lv_muse && !FLIP_NO_DARK) {
				/* Suspend is where the sound would stop (the DAC goes with
				 * it): the screen off, the child frozen, Muse playing on. */
				group_kill(pid, SIGSTOP);
				plat_beside_freeze(true);
				plat_screen(false);
				hold.next = 0;
				lv_down[0] = lv_down[1] = false;
				dark = true;
				dark_t0 = plat_now_ms();
				dark_stopped = 0;
				pwr_down = false;
				pa = PWR_NONE;
			} else if (pa == PWR_SLEEP) {
				unsigned t0 = plat_now_ms();
				bool awake;

				hold.next = 0;
				lv_down[0] = lv_down[1] = false;   /* releases may go unseen */
				group_kill(pid, SIGSTOP);
				plat_beside_freeze(true);
				awake = plat_light_sleep(0);
				if (awake) child_wake(on_tick, ctx);
				group_kill(pid, SIGCONT);
				plat_beside_freeze(false);
				run_asleep_ms += plat_now_ms() - t0;
				fprintf(stderr, "sleep: %s after %us (child)\n",
				        awake ? "awake" : "no suspend, powering off",
				        (plat_now_ms() - t0) / 1000);
				pwr_down = false;
				if (!awake) pa = PWR_POWEROFF;
			}
			if (pa == PWR_POWEROFF) {
				run_power_pressed = true;
				quit = true;
			}
		}
		while (fd_menu >= 0 && read(fd_menu, &ev, sizeof ev) == (ssize_t)sizeof ev) {
			bool bright = false;
			int d = ev.type == EV_KEY && ev.value != 2 ? levels_key(ev.code, &bright) : 0;

			/* The Brick's level keys share the pad's node (plorpos-reo.10). */
			if (d && ev.value == 0) {
				lv_release(&hold, fd_menu, ev.code);
				continue;
			}
			if (d) {
				lv_press(&hold, fd_menu, ev.code, bright, d);
				if (bright) menu_spent = true;
				continue;
			}
			/* Another button with Menu held is a chord - one of the
			 * game's own hotkeys (PokeDaisy's, plorpos-wjw.3) - so
			 * Menu's release opens nothing. A d-pad hat or an analogue
			 * trigger counts as a button. */
			if (menu_held && ev.code != menu_code &&
			    ((ev.type == EV_KEY && ev.value == 1) ||
			     (ev.type == EV_ABS && ev.value != 0 &&
			      (ev.code == ABS_HAT0X || ev.code == ABS_HAT0Y)) ||
			     (ev.type == EV_ABS && (ev.code == ABS_Z || ev.code == ABS_RZ) &&
			      plat_abs_pressed(fd_menu, &ev))))
				menu_spent = true;
			if (ev.type == EV_KEY && ev.code == menu_code && ev.value == 1) {
				menu_held = true;
				menu_spent = false;
				menu_t0 = plat_now_ms();
				continue;
			}
			if (ev.type == EV_KEY && ev.code == menu_code && ev.value == 0) {
				bool tap = menu_held && !menu_spent;

				menu_held = false;
				if (!tap || run_own_menu) continue;
			}
			if (ev.type == EV_KEY && ev.code == menu_code && ev.value == menu_value) {
				struct timespec now;

				/* The press's own time, on the clock the kernel stamped it
				 * with, carried over to plat_now_ms - what the caller's
				 * press-to-menu figure is measured from. */
				clock_gettime(CLOCK_REALTIME, &now);
				run_menu_at = plat_now_ms() -
				    (unsigned)((now.tv_sec - ev.time.tv_sec) * 1000 +
				               (now.tv_nsec / 1000 - ev.time.tv_usec) / 1000);
				menu = true;
			}
		}
#if defined(PLATFORM_RGDS)
		/* Anbernic + Home swaps the screens (plorpos-rgds.33.2, the tick
		 * does it): no Menu, no switcher. */
		if (menu_held && rgds_home_held()) menu_spent = true;
#endif
		/* Menu held alone 700 ms: the switcher, and its release is then
		 * nothing (plorpos-gl5.3). */
		if (menu_held && !menu_spent && !menu &&
		    plat_now_ms() - menu_t0 >= SWITCHER_HOLD_MS) {
			menu_spent = true;
			swipe = GESTURE_SWITCHER;
		}
		/* Menu Hold off (plorpos-bn9.21): a hold - or a swipe up - is
		 * nothing, so the child is not frozen and the menu not set up for
		 * a screen that would close at once. Its release stays spent. */
		if (swipe == GESTURE_SWITCHER && menu_hold_off) swipe = GESTURE_NONE;
		/* An edge swipe opens the same frozen-child screen, told why
		 * (plorpos-3yv.45): Menu wins a tie. */
		if (dark) { menu = false; swipe = GESTURE_NONE; }   /* no menu in the dark */
		run_menu_why = menu ? GESTURE_NONE : swipe;
		if (swipe != GESTURE_NONE) menu = true;
		if (!term_at && !menu) lv_hold_tick(&hold);
		if (menu && !quit && !term_at) {
			run_choice c = RUN_QUIT;

			hold.next = 0;       /* no hold carries through the menu */

#if !defined(PLAT_PIPEWIRE)
			child_audio_release();
#endif
			group_kill(pid, SIGSTOP);
			if (child_hide(pid)) {
				fprintf(stderr, "run: menu, child %d frozen\n", (int)pid);
				c = on_menu(ctx);
				child_restore(pid, c == RUN_CONTINUE);
				fprintf(stderr, "run: %s\n", c == RUN_CONTINUE ? "continue"
				        : c == RUN_RESET ? "reset" : "quit");
				/* What the menu was driven with is not for this loop. */
				while (fd_power >= 0 && read(fd_power, &ev, sizeof ev) == (ssize_t)sizeof ev)
					;
				while (fd_menu >= 0 && read(fd_menu, &ev, sizeof ev) == (ssize_t)sizeof ev)
					;
				if (fd_ges >= 0) gesture_read();   /* the screen's own touches */
				pwr_down = false;
				lv_down[0] = lv_down[1] = false;   /* drained above: releases lost */
			}
			if (c == RUN_CONTINUE) {
				/* Muse may have started or stopped in the menu: said before
				 * the game makes a sound, as game_menu does. */
#if defined(PLATFORM_GKD)
				/* pactl gets no answer about a stopped stream: said first it
				 * held the way back for its 30 s. A port may be heard for the
				 * 30 ms it takes now (plorpos-b94k.23). */
				group_kill(pid, SIGCONT);
				if (on_tick) child_quiet(pid, on_tick(ctx));
#else
				if (on_tick) child_quiet(pid, on_tick(ctx));
				group_kill(pid, SIGCONT);
#endif
			}
			else if (c == RUN_RESET) {
				run_end(pid);
				cw_stop(&g_end);
				if ((pid = run_fork(argv, env, workdir)) < 0) goto out;
				g_run_pid = pid;
				cw_start(&g_end, pid);
			} else quit = true;
		}
		/* The launcher itself told to quit: the child goes the same way, or
		 * the signal waits on a game nobody is ending (plorpos-gkd.58). */
		if (g_terminating) quit = true;
		if (quit && !term_at) {
			if (dark) {      /* a frozen child cannot act on the TERM */
				plat_screen(true);
				group_kill(pid, SIGCONT);
				dark = false;
			}
			group_term(pid, &ending);
			term_at = plat_now_ms() | 1;
			term_killed = false;
		}
		/* Signed: term_at is now | 1, one ahead of a clock that has not
		 * moved, and unsigned that read as 49 days gone - KILL straight
		 * after the TERM, about every other quit (plorpos-3yv.86.4). */
		if (term_at && !term_killed && (int)(plat_now_ms() - term_at) > 3000) {
			group_term_kill(pid, &ending);
			term_killed = true;
		}
		if (term_at && (int)(plat_now_ms() - term_at) > GROUP_KILL_MS) {
			group_kill(pid, SIGKILL);
			term_at = 0;
		}
	}
	if (dark) { plat_screen(true); plat_beside_freeze(false); }   /* it died in the dark: a video beside it is still there */
	kill(-pid, SIGKILL);   /* anything of it the script left behind */
#else
	(void)on_menu; (void)on_tick; (void)ctx;
	if (waitpid(pid, &status, 0) < 0) pid = -1;
#endif
out:
#ifdef __linux__
	cw_close(&g_end);
#endif
	g_run_pid = -1;
	free(env);
	return pid > 0 && WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

#if defined(PLATFORM_ANDROID)
/* The player pauses and holds by itself while its surface is down or the app
 * in the background, so nothing is frozen here. */
int plat_run_video(const char *session, run_menu_fn on_menu, run_tick_fn on_tick, void *ctx)
{
	int rc = -2;
	unsigned held = 0, ticked = 0;
	bool spent = false, ending = false;

	run_power_pressed = false;
	run_asleep_ms = 0;
	gesture_read();                          /* touches from before the run */
	if (!pd_video_start(session)) return -2;
	plat_video_yield(true);
	while (pd_video_poll(&rc) == PD_VIDEO_ON) {
		bool away = plat_android_pump();
		gesture why = gesture_read();
		unsigned now = plat_now_ms();

		if (now - ticked >= 100) { ticked = now; on_tick(ctx); }
		if (!ending && pd_video_gone_back(ab_swapped())) { ending = true; pd_video_stop(); }
		/* A tap of Menu is the player's; held alone it is the switcher. */
		if (!pd_video_menu_held()) { held = 0; spent = false; }
		else if (!held) held = now | 1;
		else if (!spent && (int)(now - held) >= SWITCHER_HOLD_MS) { spent = true; why = GESTURE_SWITCHER; }
		if (why == GESTURE_SWITCHER && menu_hold_off) why = GESTURE_NONE;
		if (why != GESTURE_NONE && !away && !ending && !g_terminating) {
			run_menu_why = why;
			plat_video_yield(false);
			if (on_menu(ctx) == RUN_QUIT) ending = true;
			else plat_video_yield(true);
			gesture_read();                  /* the screen's own touches */
			spent = true;
			if (ending) pd_video_stop();
		} else if (g_terminating && !ending) {
			ending = true;
			pd_video_stop();
		}
		SDL_Delay(away ? 100 : 10);
	}
	plat_video_yield(false);
	pd_home_event();                         /* a Home from during the video is over */
	return rc;
}
#endif

/* Start a child that outlives this process. Double-forked, so the middle
 * child is reaped here and the grandchild is inherited by init rather than
 * becoming a zombie nobody waits for. */
bool plat_spawn_detached(char *const argv[], const char *const envkv[],
                         const char *workdir)
{
	char **env = child_environ(envkv);
	struct rlimit rl;
	int top = 1024, fd;
	pid_t pid;

	/* EVERYTHING ABOVE STDERR IS CLOSED IN THE CHILD, before it becomes the
	 * program asked for.
	 *
	 * Fork hands a child every descriptor this process has open: the resident
	 * emulator's socket, Muse's, the display, the GPU, four input devices,
	 * the font. A short-lived child drops them when it exits. A DAEMON keeps
	 * them for as long as it lives, and Muse is meant to outlive the launcher.
	 * That froze the Brick on 2026-09-18: Muse held a dead launcher's end of
	 * Diatom's socket, so Diatom never saw it close, and the restarted
	 * launcher blocked in connect before its first frame. Diatom's half is
	 * its ADR-0033; this is ours.
	 *
	 * By number up to the limit, not by listing /proc/self/fd: listing
	 * allocates, and after fork in a threaded process only async-signal-safe
	 * calls are safe - close is one. The limit is read here, before fork, for
	 * the same reason. 1024 on the Brick, with about thirty open. stdout and
	 * stderr stay: they are the log, and a daemon's lines belong in it. */
	if (getrlimit(RLIMIT_NOFILE, &rl) == 0 && rl.rlim_cur != RLIM_INFINITY)
		top = rl.rlim_cur < 65536 ? (int)rl.rlim_cur : 65536;

	/* vfork, both times, not fork: a vfork child borrows this process's
	 * memory until its exec or _exit, where a fork has to fit a copy of all
	 * of it in what is free. On the Flip (128 MB, overcommit by guess) a
	 * launcher holding the Plex library is too big for that, and Muse never
	 * started (plorpos-1lw.26). Neither child does anything but system calls
	 * before it execs or exits. */
	if (!env) return false;
	pid = vfork();
	if (pid < 0) { free(env); return false; }
	if (pid == 0) {
		if (vfork() == 0) {
			setsid();
			for (fd = 3; fd < top; fd++) close(fd);
			if (workdir) { if (chdir(workdir) != 0) { /* still try */ } }
			execve(argv[0], argv, env);
			_exit(127);
		}
		_exit(0);
	}
	free(env);
	waitpid(pid, NULL, 0);
	return true;
}


/* ---------------- the Diatom transport ---------------------------------- */

/* One connection, held across games. Diatom is fine with that - it is the
 * fifo pair that needed reopening per game - and holding it means peer death
 * is a POLLHUP here rather than a pid file that lies after a crash. */
static int    dsock = -1;
static char   dbuf[4096];
static size_t dused;
static char   d_preview[1024];
static SDL_Rect d_rect;
static bool     d_rect_known;
static SDL_Rect d_top, d_bottom;
static bool     d_split_known;
static char     d_mode[24];     /* DISPLAY's mode=, "" until said */
static int    d_pend_vol = -1, d_pend_vol_n;      /* LEVEL events, held until */
static int    d_pend_bri = -1, d_pend_bri_n;      /* EXIT hands levels back  */
/* Diatom's QUIET, its ADR-0032: what the launcher wants, and what this
 * connection was last told. -1 is "never told", which a new connection is. */
static int    d_quiet, d_quiet_said = -1;
static int    d_skip_said = -1;      /* the SETSKIP mask Diatom last heard */

const char *plat_resident_socket(void)
{
	const char *v = getenv("TORTOS_DIATOM_SOCKET");
	return v ? v : PLAT_TMP "/diatom.sock";
}

static void dclose(void)
{
	if (dsock >= 0) close(dsock);
	dsock = -1;
	dused = 0;
}

/* Diatom owes an answer, and since when: the limits are diatom_wait's. On
 * Android also how long a process may hold the save lock; and a panel asks
 * there where elsewhere Menu is held, for a held Back is Home on some devices. */
#if defined(PLATFORM_ANDROID)
#define HANG_MS       3000u
#else
#define HANG_MS       15000u
#define HANG_HOLD_MS  2000u
#endif
#define HANG_STOP_MS  30000u
#define HANG_ASK_MS   500u      /* past a tap: its answer must not land in the menu */

static bool     d_owed;
static unsigned d_owed_at;
static bool     d_gave_up;      /* it never came, and the player ended the game */

static void d_owe(void) { d_owed = true; d_owed_at = plat_now_ms(); }

/* This game was told to end, by whatever asked: Quit, a power hold, a TERM. */
static bool d_told_stop;

bool plat_resident_told_stop(void) { return d_told_stop; }

bool dsend(const char *fmt, ...)
{
	char line[4096];   /* what Diatom takes; RUN carries seven paths */
	va_list ap;
	int n;

	if (dsock < 0) return false;
	va_start(ap, fmt);
	n = vsnprintf(line, sizeof line - 1, fmt, ap);
	va_end(ap);
	if (n < 0) return false;
	if (n >= (int)sizeof line - 1) n = (int)sizeof line - 2;
	if (n == 0 || line[n - 1] != '\n') line[n++] = '\n';
	if (n >= 5 && !strncmp(line, "STOP", 4) && (line[4] == '\n' || line[4] == '\t')) d_told_stop = true;
	/* send and MSG_NOSIGNAL, not write. Nothing in this process ignores
	 * SIGPIPE, so a write into a connection Diatom had closed - it restarted,
	 * or a newer client displaced this one (its ADR-0033) - killed the
	 * launcher outright, and launch.sh had to bring it back. A closed socket
	 * is an answer here, not a crash: the next call connects again. */
	if (send(dsock, line, (size_t)n, MSG_NOSIGNAL) != n) { dclose(); return false; }
	return true;
}

/* One line, or NULL once timeout_ms has passed with nothing complete. The
 * deadline is fixed on entry: bytes of a line still arriving do not extend it,
 * and a timeout already spent (0 or less) only reads what is there now. */
/* A second fd that ends dline's wait early, with no line - set only while
 * diatom_wait runs, whose loop reads it. Every other caller is waiting for
 * an answer and would read an early NULL as a timeout. */
static int d_wake_fd = -1;

static char *dline(int timeout_ms)
{
	static char out[2048];
	unsigned deadline = plat_now_ms() + (unsigned)(timeout_ms > 0 ? timeout_ms : 0);

	for (;;) {
		char *nl = memchr(dbuf, '\n', dused);
		int left = (int)(deadline - plat_now_ms());
		struct pollfd p = { dsock, POLLIN, 0 };
		ssize_t n;

		if (nl) {
			size_t len = (size_t)(nl - dbuf);
			if (len >= sizeof out) len = sizeof out - 1;
			memcpy(out, dbuf, len);
			out[len] = '\0';
			memmove(dbuf, nl + 1, dused - (size_t)(nl - dbuf) - 1);
			dused -= (size_t)(nl - dbuf) + 1;
			return out;
		}
		if (dsock < 0) return NULL;
		{
			struct pollfd pp[2] = { p, { d_wake_fd, POLLIN, 0 } };

			if (poll(pp, 2, left > 0 ? left : 0) <= 0) return NULL;
			if (!(pp[0].revents & (POLLIN | POLLHUP | POLLERR))) return NULL;
		}
		n = read(dsock, dbuf + dused, sizeof dbuf - dused);
		if (n <= 0) { dclose(); return NULL; }
		dused += (size_t)n;
	}
}

/* Whether Diatom has said EXIT or PAUSED and nobody has read it yet - or is
 * gone. Reads what has arrived into the line buffer and consumes nothing:
 * plat_resident_wait reads it as ever. For screens that run under a game
 * without that loop turning (the RG DS's secondary, plorpos-rgds.33.3), so
 * they end when the game does. */
bool plat_resident_ending(void)
{
	struct pollfd p = { dsock, POLLIN, 0 };
	size_t i;

	if (dsock < 0) return true;
	if (dused < sizeof dbuf && poll(&p, 1, 0) > 0 && (p.revents & (POLLIN | POLLHUP | POLLERR))) {
		ssize_t n = read(dsock, dbuf + dused, sizeof dbuf - dused);

		if (n <= 0) return true;   /* dline sees the EOF and closes */
		dused += (size_t)n;
	}
	for (i = 0; i < dused; i++)
		if ((i == 0 || dbuf[i - 1] == '\n') &&
		    ((dused - i >= 6 && !memcmp(dbuf + i, "PAUSED", 6)) ||
		     (dused - i >= 4 && !memcmp(dbuf + i, "EXIT", 4))))
			return true;
	return false;
}

/* Diatom's LEVEL lines that have arrived, applied now and taken out of the
 * buffer; every other line stays, in order, for plat_resident_wait. For the
 * same screens as plat_resident_ending: a level set in the game shows its bar
 * on the RG DS's secondary while something runs there (plorpos-rgds.28). */
static void d_note_level(const char *l);

/* Diatom's last DISC answer, whoever read it: the RG DS's Quick Settings asks
 * without waiting (plorpos-rgds.33.5) and takes it from here. gen counts the
 * answers, 0 none yet. */
static int d_disc_i, d_disc_n;
static unsigned d_disc_gen;

static void d_note_disc(const char *l)
{
	const char *i = strstr(l, "\tindex="), *n = strstr(l, "\tcount=");

	d_disc_i = i ? atoi(i + 7) : 0;
	d_disc_n = n ? atoi(n + 7) : 0;
	d_disc_gen++;
}

unsigned plat_resident_disc_seen(int *index, int *count)
{
	*index = d_disc_i;
	*count = d_disc_n;
	return d_disc_gen;
}

void plat_resident_levels(void)
{
	struct pollfd p = { dsock, POLLIN, 0 };
	size_t i = 0, o = 0;

	if (dsock < 0) return;
	if (dused < sizeof dbuf && poll(&p, 1, 0) > 0 && (p.revents & POLLIN)) {
		ssize_t n = read(dsock, dbuf + dused, sizeof dbuf - dused);

		if (n <= 0) return;        /* dline sees the EOF and closes */
		dused += (size_t)n;
	}
	while (i < dused) {
		char *nl = memchr(dbuf + i, '\n', dused - i);
		size_t len;

		if (!nl) break;            /* a partial line: kept */
		len = (size_t)(nl - (dbuf + i)) + 1;
		if ((len > 6 && !memcmp(dbuf + i, "LEVEL\t", 6)) || (len > 5 && !memcmp(dbuf + i, "DISC\t", 5))) {
			char l[256];
			size_t k = len - 1 < sizeof l - 1 ? len - 1 : sizeof l - 1;

			memcpy(l, dbuf + i, k);
			l[k] = '\0';
			if (l[0] == 'L') d_note_level(l);
			else d_note_disc(l);   /* plorpos-rgds.33.5 */
		} else {
			memmove(dbuf + o, dbuf + i, len);
			o += len;
		}
		i += len;
	}
	memmove(dbuf + o, dbuf + i, dused - i);
	dused = o + (dused - i);
}

/* Whoever is on the other end of the socket. Not a pid file: only the Brick's
 * launch.sh wrote one, so on the GKD - and on the Brick after respawn_resident
 * started Diatom - there was no pid to escalate to, and a core wedged inside
 * retro_run kept the screen until someone ran kill -9 (plorpos-gkd.58). */
pid_t diatom_pid(void)
{
	struct ucred cr;
	socklen_t len = sizeof cr;

	if (dsock < 0 ||
	    getsockopt(dsock, SOL_SOCKET, SO_PEERCRED, &cr, &len) != 0 ||
	    cr.pid <= 0)
		return -1;
	return cr.pid;
}

static char d_audio_dev[128];
static bool d_audio_known;

/* Bumped on every successful connect. State the launcher pushed into a PREVIOUS
 * Diatom has to be pushed again into a new one, and this is how a caller tells
 * "still the same emulator" from "a different one that knows nothing". */
static unsigned d_generation;

unsigned plat_resident_generation(void) { return d_generation; }

#if defined(PLATFORM_ANDROID)
/* RUN is sent and its end not read yet. The connection is that game's: Android
 * may end :game at any time, and a new one knows nothing of it, so until then
 * a lost connection is never made again (pdroid-e3k.66). */
static bool d_game;
static bool d_gone_away;

bool plat_resident_lost(void)
{
	struct pollfd p = { dsock, 0, 0 };

	/* Not by reading: its last lines may still be there. */
	return d_game && (dsock < 0 || (poll(&p, 1, 0) > 0 && (p.revents & (POLLHUP | POLLERR))));
}

bool plat_resident_gone_away(void) { return d_gone_away; }

/* The game ends with nothing written: the next plat_resident_wait reads RES_DEAD. */
void plat_resident_end(void)
{
	pid_t pid = diatom_pid();

	if (pid > 0) kill(pid, SIGKILL);
	else dclose();
}

/* The last connect's peer when it never said READY; 0: it closed the socket
 * instead; -1: there was none, or it is fine. */
static pid_t d_silent;
static bool (*d_on_saving)(bool first);
void plat_resident_on_saving(bool (*fn)(bool first)) { d_on_saving = fn; }
static bool (*d_on_slow)(bool first);
void plat_resident_on_slow(bool (*fn)(bool first)) { d_on_slow = fn; }

static bool (*d_on_hung)(bool first);
void plat_resident_on_hung(bool (*fn)(bool first)) { d_on_hung = fn; }

/* diatom holds this lock from before a save until it is on the card, and says
 * in it who it is and if a file is being written (its save.c). WRITING: by a
 * process that runs, so it ends by itself and is never cut off. HELD: the core
 * has not given its state yet, or the process is stopped; that may be a hang. */
enum { SAVE_NONE, SAVE_HELD, SAVE_WRITING };
static int d_saving(pid_t *pid)
{
	char b[16] = "", p[64], st[512] = "";
	const char *q;
	int fd = open(PLAT_TMP "/saving", O_RDWR | O_CLOEXEC), r = SAVE_HELD, holder;

	if (pid) *pid = 0;
	if (fd < 0) return SAVE_NONE;
	if (flock(fd, LOCK_EX | LOCK_NB) == 0) { close(fd); return SAVE_NONE; }
	if (pread(fd, b, sizeof b - 1, 0) >= 11 && (holder = atoi(b)) > 0) {
		if (pid) *pid = holder;
		if (b[10] == 'w') {
			int f;

			snprintf(p, sizeof p, "/proc/%d/stat", holder);
			if ((f = open(p, O_RDONLY | O_CLOEXEC)) >= 0) {
				if (read(f, st, sizeof st - 1) < 0) st[0] = '\0';
				close(f);
			}
			q = strrchr(st, ')');   /* "pid (name) S ..." */
			if (!q || (q[1] && q[2] != 'T' && q[2] != 't')) r = SAVE_WRITING;
		}
	}
	close(fd);
	return r;
}

/* Waits for a save on its way, under a panel after a second. 0: there was none;
 * 1: it is done; -1: HANG_STOP_MS went by and nothing was being written, so it
 * may be ended; -2: leave it alone, the player did not want to wait or the app
 * is closing, whose UI thread waits for this one. Passes count, not the clock,
 * which runs on while Android has both processes frozen (pdroid-e3k.62). */
static int d_save_wait(void)
{
	unsigned t0 = plat_now_ms(), ms = 0, hung = 0;
	bool shown = false;
	int s, r = 0;

	while ((s = d_saving(NULL)) != SAVE_NONE) {
		unsigned step = ms < 200 ? 5 : 50;

		if (g_terminating) { r = -2; break; }
		if (hung >= HANG_STOP_MS) { r = -1; break; }
		r = 1;
		if (ms >= 1000 && d_on_saving) {
			if (d_on_saving(!shown)) { r = -2; break; }
			shown = true;
		} else plat_android_pump();
		usleep(step * 1000);
		ms += step;
		hung = s == SAVE_WRITING ? 0 : hung + step;
	}
	if (r) fprintf(stderr, "diatom: a save, %s after %u ms\n", r > 0 ? "done" : r == -1 ? "HUNG" : "left alone", plat_now_ms() - t0);
	return r;
}

/* While a start waits for :game. False: no longer, the player gave up or the
 * app is closing. Time in the background is not time waited: *t0 moves. */
static bool d_starting, d_start_shown, d_start_off;
static bool d_start_wait(unsigned *t0)
{
	unsigned t = plat_now_ms();

	if (!d_starting || g_terminating) return false;
	if (t - *t0 < 1500 || !d_on_slow) { plat_android_pump(); return true; }
	d_start_off = d_on_slow(!d_start_shown);
	d_start_shown = true;
	if (plat_now_ms() - t > 1000) *t0 += plat_now_ms() - t;
	return !d_start_off;
}
#define D_SLICE(left) (d_starting && (left) > 50 ? 50 : (left))
#else
#define D_SLICE(left) (left)
static inline bool d_start_wait(unsigned *t0) { (void)t0; return false; }
#endif

/* Connect if not connected, and cope with what READY says. state=running
 * means a previous launcher died mid-game and this one just started: the
 * game on screen is real, but this launcher believes it owns the display, so
 * end the session and start clean rather than draw over live output. */
/* `ready_ms`: how long Diatom has to say READY once the socket is open. An
 * open socket is a Diatom that is up, and right after a cold boot it opens it
 * BEFORE premapping its cores - about 3.5 s, from a cold card - and answers
 * only after. A launch that gave it 400 ms, as every caller once did, lost
 * that race on every resume at power-on and fell back to a standalone
 * emulator, where Menu ends the game (plorpos-7ny.34). */
/* `connect_ms`: how long to wait for the socket to exist at all. No file
 * yet is a Diatom still starting - launch.sh removes the socket and starts
 * it only once the speaker's sink is up, up to 5 s on the Rotate - and a
 * resume at power-on gets here ~0.4 s into the launcher. Without the wait
 * it fell back to a standalone emulator every time (plorpos-3yv.66), the
 * case ready_ms was meant to remove. A dead Diatom leaves its file, which
 * refuses at once, so that fallback is still immediate. */
static bool dconnect_within(unsigned connect_ms, unsigned ready_ms)
{
	struct sockaddr_un a;
	const char *path = plat_resident_socket();
	char *l;
	unsigned t0;
	int left;

#if defined(PLATFORM_ANDROID)
	d_silent = -1;
#endif
	if (dsock >= 0) {
		/* A connection the resident has closed since: it re-execs itself
		 * between games when a core left megabytes behind (plorpos-f1p.45),
		 * and a launcher that trusted the old descriptor ran the next game
		 * of a switcher chain standalone, where Menu ends the game. EOF or a
		 * reset means reconnect; a quiet socket is a live one. */
		char c;
		ssize_t n = recv(dsock, &c, 1, MSG_PEEK | MSG_DONTWAIT);

		if (n > 0 || (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)))
			return true;
		dclose();
	}
#if defined(PLATFORM_ANDROID)
	if (d_game) return false;
#endif
	if (!path) return false;

	/* A new socket may be a new Diatom, which starts on its default output.
	 * Forgetting what the old one reported is what stops the launcher from
	 * believing a sink that this process was never told about. The generation
	 * bump is how a caller notices the same thing without polling for it. */
	d_audio_known = false;
	d_audio_dev[0] = '\0';
	d_quiet_said = -1;
	d_generation++;

	dsock = socket(AF_UNIX, SOCK_STREAM, 0);
	if (dsock < 0) return false;
	memset(&a, 0, sizeof a);
	a.sun_family = AF_UNIX;
	snprintf(a.sun_path, sizeof a.sun_path, "%s", path);
	t0 = plat_now_ms();
	while (connect(dsock, (struct sockaddr *)&a, sizeof a) != 0) {
#if defined(PLATFORM_ANDROID)
		/* A service on its way up leaves its last process's socket there,
		 * which refuses until the new one binds; and a socket whose connect
		 * was refused is used up on some kernels. */
		if (errno == ECONNREFUSED && plat_now_ms() - t0 < connect_ms) {
			close(dsock);
			if ((dsock = socket(AF_UNIX, SOCK_STREAM, 0)) < 0) return false;
			if (!d_start_wait(&t0)) { dclose(); return false; }
			usleep(50 * 1000);
			continue;
		}
#endif
		if (errno != ENOENT || plat_now_ms() - t0 >= connect_ms) { dclose(); return false; }
#if defined(PLATFORM_ANDROID)
		/* A :game that starts afresh after a game (N64, PSP, Dreamcast) takes its file with it. */
		if (d_starting && !d_start_wait(&t0)) { dclose(); return false; }
#endif
		usleep(50 * 1000);
	}
	if (plat_now_ms() - t0 >= 100)
		fprintf(stderr, "diatom: socket up after %u ms\n", plat_now_ms() - t0);

	t0 = plat_now_ms();
	while (dsock >= 0 && (left = (int)(ready_ms - (plat_now_ms() - t0))) > 0) {
		if (!(l = dline(D_SLICE(left)))) {
			if (!d_start_wait(&t0)) break;
			continue;
		}
		if (strncmp(l, "READY", 5) == 0) {
			if (plat_now_ms() - t0 >= 400)
				fprintf(stderr, "diatom: ready after %u ms (still starting)\n",
				        plat_now_ms() - t0);
			if (strstr(l, "state=running")) {
				unsigned t0 = plat_now_ms();
				fprintf(stderr, "diatom: had a game running; stopping it\n");
				dsend("STOP");
				while ((l = dline(D_SLICE(500))) || plat_now_ms() - t0 < 4000) {
					if (l && strncmp(l, "EXIT", 4) == 0) break;
#if defined(PLATFORM_ANDROID)
					if (dsock < 0) break;
					if (!l && d_starting && !d_start_wait(&t0)) { dclose(); return false; }
#endif
				}
			}
			return true;
		}
	}
	/* No READY inside the window: not our protocol on the other end. */
#if defined(PLATFORM_ANDROID)
	d_silent = dsock >= 0 ? diatom_pid() : 0;
#endif
	dclose();
	return false;
}

static bool dconnect(void) { return dconnect_within(0, 400); }

bool plat_resident_ready(void)
{
	return dconnect();
}

#if defined(PLATFORM_ANDROID)
void plat_resident_restart(void)
{
	pid_t pid = dconnect() ? diatom_pid() : -1;

	if (pid > 0) kill(pid, SIGTERM);
	dclose();
}
#endif

#if defined(PLATFORM_ANDROID)
/* A connection from the last game says nothing about the :game behind it. */
static bool d_answers(unsigned ms)
{
	unsigned t0 = plat_now_ms();
	char *l;

	dsend("SPEED");
	while (dsock >= 0 && plat_now_ms() - t0 < ms) {
		if ((l = dline(50))) {
			if (strncmp(l, "SPEED\t", 6) == 0) return true;
		} else if (!d_start_wait(&t0)) break;
	}
	d_silent = dsock >= 0 ? diatom_pid() : 0;
	dclose();
	return false;
}
#endif

bool plat_resident_ready_wait(void)
{
#if defined(PLATFORM_ANDROID)
	/* First the last game's save, whatever the socket says: a :game about to
	 * go (N64, PSP, Dreamcast) closes it while it still writes, and would be
	 * taken for one that never came (pdroid-e3k.61).
	 *
	 * A :game that takes the connection and says nothing for 8 s is stuck, and
	 * would fail every start until the app is force-stopped (pdroid-e3k.54): it
	 * is ended, and its successor tried once. Idle, running and paused games
	 * all answer within a frame; only a load or a save is silent, and the
	 * longest load measured is 5.2 s. One that REFUSES is left alone: it is
	 * starting. The player can give up before that (pdroid-e3k.58). */
	bool ended = false, asked = false, ok = false;
	int saved = d_save_wait();
	pid_t holder;

	if (saved == -2) return false;
	if (saved == -1 && d_saving(&holder) == SAVE_HELD && holder > 0) {
		fprintf(stderr, "diatom: pid %d hangs in a save, ending it\n", (int)holder);
		pw_kill_wait(holder, 1000);
		dclose();
	}
	d_starting = true;
	d_start_shown = d_start_off = false;
	for (int dying = 0; ; ) {
		if ((ok = dconnect_within(6000, 8000) && d_answers(8000)) || g_terminating) break;
		/* A process on its way out still takes a connection for a moment, then drops it. */
		if (d_silent == 0 && dying++ < 20) {
			fprintf(stderr, "diatom: closed before READY, trying again\n");
			usleep(50 * 1000);
			continue;
		}
		if (d_silent <= 0) break;
		saved = d_save_wait();
		if (saved == -2) break;
		if (saved > 0 && !asked && !d_start_off) { asked = true; continue; }
		fprintf(stderr, "diatom: pid %d never said READY, ending it\n", (int)d_silent);
		if (!pw_kill_wait(d_silent, 1000) || ended || d_start_off) break;
		ended = true;
	}
	d_starting = false;
	return ok;
#else
	return dconnect_within(6000, 8000);
#endif
}

/* Diatom's EXIT comes before the game's state is on the card. It holds this lock
 * (its save.c) from before the EXIT until the state is written and, where it
 * starts itself again (N64, PSP, Dreamcast), its old socket is gone. So the
 * socket says nothing here: one still there may be about to close, and a RUN
 * sent into it was taken for a dead emulator, killed while it wrote. */
bool plat_resident_saving(void)
{
#if defined(PLATFORM_ANDROID)
	return d_saving(NULL) != SAVE_NONE;
#else
	bool held;
	int fd;

	if ((fd = open("/tmp/diatom.saving", O_RDWR | O_CLOEXEC)) < 0) return false;
	held = flock(fd, LOCK_EX | LOCK_NB) != 0;
	close(fd);
	return held;
#endif
}



static void (*d_on_unlock)(int id);

void plat_resident_on_unlock(void (*fn)(int id)) { d_on_unlock = fn; }

static void (*d_on_shot)(bool ok, const char *path);
void plat_resident_on_shot(void (*fn)(bool ok, const char *path)) { d_on_shot = fn; }
static void (*d_on_notice)(const char *code);
void plat_resident_on_notice(void (*fn)(const char *code)) { d_on_notice = fn; }
static void (*d_on_progress)(int percent);
void plat_resident_on_progress(void (*fn)(int percent)) { d_on_progress = fn; }
static void (*d_on_toggle)(const char *name, bool on);
void plat_resident_on_toggle(void (*fn)(const char *name, bool on)) { d_on_toggle = fn; }

/* Per host button (BM_SRC index), the turbo it fires plus one; 0 is none.
 * This game only (plorpos-c4l: any turbo on any button). */
static int  d_turbo[BM_SRC_N];
static bool d_turbo_gba;
static char d_tag[16];            /* the running game's system, for its Button Mapping */
static char d_file[512];          /* and its rom's file name, for its own settings (plorpos-bn9.4) */
static char d_turbo_key[600];     /* "turbomap.<TAG>/<rom file>": this game's saved turbo */
static char d_turbo_old[600];     /* "turbo.<TAG>/<rom file>": the bits it replaced */
/* The running game's hotkeys and Button Mapping, resolved at RUN and changed
 * by the in-game Hotkeys screen for this session (plorpos-bn9.4). */
static char d_hk[320], d_bm[160];
/* Every volume SETLEVEL carries the Volume Limiter's ceiling (plorpos-bn9.20):
 * Diatom then never sets or shows a level above it. vol_top is set below.
 * maxjack is the one a cable has, for when it goes in (plorpos-lxzb.56) or a DAC
 * beside it is pulled (.61): the cable's own also while a DAC plays. */
#define SETLEVEL_VOLUME "SETLEVEL\tkind=volume\tindex=%d\tcount=%d\tmax=%d\tmaxjack=%d"
static int vol_top;

bool plat_save_overrides(void) { return db_get_int(db_dev(), "saveoverrides", 1) != 0; }

/* The shelf's default turbo, turbomap.<TAG> (plorpos-bn9.4); "" for none. */
static void d_turbo_shelf(const char *tag, char *v, size_t n)
{
	char key[32];

	snprintf(key, sizeof key, "turbomap.%s", tag);
	db_get_str(db_lib(), key, v, n, "");
}

/* Every change, as this game's own when Save Per-Game Overrides is on
 * (plorpos-bn9.4; it was Persistent Turbo Assignments, plorpos-pyz.9, whose
 * persistturbo row is no longer read). Off is this session only. A game
 * left with none where the shelf has some keeps an empty row: none is its
 * choice, not the default's. */
static void d_turbo_save(void)
{
	char v[64], shelf[64];

	if (!plat_save_overrides() || !d_turbo_key[0]) return;
	d_turbo_shelf(d_tag, shelf, sizeof shelf);
	if (bm_turbo_format(d_turbo, v, sizeof v) || shelf[0]) db_set_str(db_lib(), d_turbo_key, v);
	else db_del(db_lib(), d_turbo_key);
	db_del(db_lib(), d_turbo_old);   /* converted; never read back again */
}

/* At RUN: the game's saved turbo, or the bits a launcher before plorpos-c4l
 * kept (bit i: button i turbos itself), converted, or the shelf's default.
 * A saved one always applies, whatever Save Per-Game Overrides says now. */
static void d_turbo_load(void)
{
	char v[64];
	int i, bits;

	if (db_get_str(db_lib(), d_turbo_key, v, sizeof v, NULL)) {
		bm_turbo_parse(v, d_turbo);
		return;
	}
	memset(d_turbo, 0, sizeof d_turbo);
	if ((bits = db_get_int(db_lib(), d_turbo_old, 0))) {
		for (i = 0; i < BM_SRC_N; i++)
			if (bits & (1 << i)) d_turbo[i] = i + 1;
		return;
	}
	d_turbo_shelf(d_tag, v, sizeof v);
	bm_turbo_parse(v, d_turbo);
}
static void d_turbo_send(void);

static void (*d_on_tick)(void);

void plat_resident_on_tick(void (*fn)(void)) { d_on_tick = fn; }

/* Has THIS GAME reported RUNNING yet?
 *
 * A session-long fact, so it cannot live in diatom_wait: the launcher calls
 * that in a loop, returning to it after every in-game menu, and a local reset
 * to 0 on each re-entry made a running game look like one that never started.
 * The cost was not cosmetic - see the ERROR arm in diatom_wait. */
static volatile int d_got_running;
static bool d_text, d_no_textbox;   /* PAUSED for=text; TEXTBOX on=0, for the pause it came with (plorpos-prsg.8) */
static bool d_no_states;   /* STATES on=0: for the pause or the exit it came with, so gone at the next RUNNING or STOPPING */

/* True once Diatom has said RUNNING for the game last sent; any thread. */
bool plat_resident_running(void) { return d_got_running != 0; }

/* Asks Diatom to put its SRAM on the card and says when it has. The pause no
 * longer waits for that write (plorpos-2wl.12), so what needs it done - a
 * sleep, which may never wake - asks here, with the screen already dark.
 * Diatom answers FLUSHED whether a game is up, paused or none, so this is
 * safe to call at any sleep; a Diatom that does not answer costs the timeout. */
void plat_resident_flush(unsigned timeout_ms)
{
	unsigned t0 = plat_now_ms();
	char *l;

	if (dsock < 0 || !dsend("FLUSH")) return;
	while (plat_now_ms() - t0 < timeout_ms) {
		l = dline(100);
		if (l && strncmp(l, "FLUSHED", 7) == 0) return;
		if (dsock < 0) return;
	}
	fprintf(stderr, "flush: Diatom did not answer in %u ms\n", timeout_ms);
}

/* The launcher has told the game to end (STOP), from the menu or the power
 * button; its EXIT is on the way. Until then the game is not handed the
 * screen back (screen_yield): Quit's last frame stays up instead. */
static bool d_stopping;
static bool d_ending;   /* and so Diatom says itself (STOPPING), Save and Quit on a hotkey too */
#if defined(PLATFORM_ANDROID)
static unsigned d_run_at, d_stop_at;   /* RUN sent, STOP sent */
#define SLOW_START_MS 8000   /* the longest healthy start measured: 5.2 s, an N64 game building its shaders */
#endif

bool plat_resident_stopping(void) { return d_stopping; }
bool plat_resident_leaving(void) { return d_stopping || d_ending; }

/* Diatom's last CHEATS line in a game that nobody waited for. */
static char d_cheats_line[900];

bool plat_resident_send(const plat_game *g)
{
	const char *tag = g->tag;
#if defined(PLATFORM_RGDS)
	extern bool rgds_game_top, rgds_game_touch;

	rgds_game_top = tag && !strcmp(tag, "NDS");   /* a DS game keeps the top panel */
#endif

	run_power_pressed = false;
	d_stopping = d_ending = false;
	d_told_stop = false;
	d_gave_up = d_owed = false;
#if defined(PLATFORM_ANDROID)
	app_left = false;
#endif
	/* A new game has not reported RUNNING yet. Cleared HERE rather than in
	 * diatom_wait, because the launcher re-enters that after every in-game
	 * menu and the answer must survive those. */
	d_got_running = 0;
	d_cheats_line[0] = '\0';   /* the last game's: this one may end before RUNNING */

	{
		char *l;
		int vol, bri;

		if (!dconnect()) return false;
		while ((l = dline(0))) { }                 /* drop stale events */
		/* The drain is also what finds a connection Diatom closed under us:
		 * it reads the EOF and closes our end. Connect again rather than
		 * send a game into nothing - which failed the first launch after
		 * Diatom restarted, or after something displaced this connection. */
		if (!dconnect()) return false;
		d_preview[0] = '\0';
		d_rect_known = false;
		d_split_known = false;
		d_mode[0] = '\0';
		d_pend_vol = d_pend_bri = -1;

		/* Before RUN, not after. mgba_sgb_borders and mgba_use_bios are both
		 * marked (Restart) by the core, meaning they are read during
		 * retro_load_game; a SETOPT that arrives after the game is up applies
		 * to the NEXT launch and looks like it did nothing. Diatom holds a
		 * value for a key the active core has not declared and applies it when
		 * one does, so sending the whole list every time is correct. */
		{
			int i;
			for (i = 0; i < plat_coreopt_count(tag); i++) {
				const char *kv = plat_coreopt(tag, i), *eq = strchr(kv, '=');
				if (!eq) continue;
				dsend("SETOPT\tkey=%.*s\tvalue=%s",
				      (int)(eq - kv), kv, eq + 1);
			}
			for (i = 0; i < (int)(sizeof g->opts / sizeof g->opts[0]); i++) {
				const char *kv = g->opts[i], *eq = kv ? strchr(kv, '=') : NULL;
				if (!eq) continue;
				dsend("SETOPT\tkey=%.*s\tvalue=%s",
				      (int)(eq - kv), kv, eq + 1);
			}
		}

		/* PokeDaisy draws its own frame (the game, the companion, the HUD and the quick
		 * menu on one canvas), so it is shown at a whole scale and its canvas is a third
		 * of the panel: 341x256 on the Brick's 1024x768, the same pixels at 3x. The mode
		 * is this launch's only: the shelf's own setting is not touched, and mGBA's
		 * launch keeps it. */
		const char *mode = g->mode ? g->mode : "";
		if (g->core && (strstr(g->core, "pokedaisy_gbc_libretro") || strstr(g->core, "pokedaisy_gba_libretro"))) {
			mode = "integer";
			dsend("SETOPT\tkey=pokedaisy_canvas\tvalue=%dx%d", plat_panel_w / 3, plat_panel_h / 3);
			/* The core now picks its own canvas from the panel (EXPAND at the game's whole scale, ZOOM OUT one
			 * less); the canvas above is the fallback for a panel the core does not list. */
			dsend("SETOPT\tkey=pokedaisy_panel\tvalue=%dx%d", plat_panel_w, plat_panel_h);
		}
		/* PokeDaisy DS composes the DS screens, the companion and the HUD into one 512x384 frame itself (its own
		 * DS LAYOUT), so the shelf's DS display mode (a split of two screens) has nothing to place: the frame is
		 * fitted whole, as the panel allows (plorpos-oe0.44). */
		if (g->core && strstr(g->core, "pokedaisy_ds_libretro")) mode = "aspect";

		/* Quiet BEFORE RUN, and on every RUN. Diatom holds it across RUN
		 * (its ADR-0032), so sent first it is in force from the game's first
		 * sample - a game started while music plays never makes a sound -
		 * and sent every time, a resident that restarted cannot start loud. */
		if (dsend("SETQUIET\ton=%d", d_quiet)) d_quiet_said = d_quiet;
		/* And which volume holds are Muse's, beside it (plorpos-5eq.14). */
		if (dsend("SETSKIP\tindex=%d", g_skip_keys)) d_skip_said = g_skip_keys;
		/* Game Settings > Rumble Enabled, before the core asks for the
		 * motor at load (plorpos-5tm.5). */
		dsend("SETRUMBLE\tindex=%d", db_get_int(db_dev(), "rumble", 1) != 0);

		/* The shader before RUN too (plorpos-reo.4.2). RUN's warmup draws
		 * three frames before Diatom reads another message, so a chain sent
		 * after it showed the game plain first - and on the Brick, where a
		 * chain means a GL window, plain, then None's window down, then the
		 * chain's up: a black flash on every launch. Sent here, the first
		 * frame is drawn with it. None first: a chain Diatom refuses then
		 * leaves the plain picture, not the last game's (ADR-0041).
		 *
		 * mode= with it: Diatom answers each SETDISPLAY with a DISPLAY, and
		 * without one here that answer names the last game's mode, which
		 * Quick Settings then showed (plorpos-lxzb.22). */
		if (g->shader) {
			dsend("SETDISPLAY\tmode=%s\tshader=none", mode);
			if (*g->shader) dsend("SETDISPLAY\t%s", g->shader);
		}

		/* console and cheevos on RUN rather than after it, so a set is
		 * watched from the first frame - an achievement can fire in the
		 * opening seconds and Diatom cannot evaluate what it has not been
		 * given yet. Both are ignored by an older Diatom, which is what
		 * ADR-0009 promises about unknown keys. */
		/* disc= only when there is one to ask for: absent is the core's own
		 * choice, and diatom reads 0 as the first disc (plorpos-gkd.47). */
		char disc[24] = "";
		if (g->disc > 0) snprintf(disc, sizeof disc, "\tdisc=%d", g->disc - 1);
		/* fill= with mode=, for the same first frames (plorpos-6ei.13). */
		char fill[24] = "";
		if (g->fill) snprintf(fill, sizeof fill, "\tfill=%s", g->fill);
		/* shots= is the Screenshot hotkey's folder (plorpos-gkd.86.2), at
		 * the card's root beside Roms and Saves, where a player looks; Diatom
		 * makes it on the first shot. */
		/* mode= on RUN, not a SETDISPLAY after it: RUN's warmup draws three
		 * frames before Diatom reads another message, so a GBA in Aspect or
		 * a DS layout showed full-screen first (2026-10-25, the shader's
		 * flash above over again). */
#if defined(PLATFORM_ANDROID)
		d_run_at = plat_now_ms();
		d_stop_at = 0;
#endif
		if (!dsend("RUN\tcore=%s\trom=%s\ttag=%s\tmode=%s"
		           "\tresume=%s\tolder=%s\texit_state=%s\tpreview=%s\tsave=%s"
		           "\tconsole=%d\tcheevos=%s\tcheats=%s%s%s%s\tshots=%s/Screenshots\texit_preview=%s\tbezel=%s",
		           g->core, g->rom, tag, mode,
		           g->resume ? g->resume : "", g->older ? g->older : "",
		           g->exit_state ? g->exit_state : "",
		           g->preview ? g->preview : "", g->save ? g->save : "",
		           g->console, g->cheevos ? g->cheevos : "", g->cheats ? g->cheats : "", disc, fill,
		           /* only when on: absent is the plain pad, which is also what an older Diatom gives */
		           g->dualshock ? "\tpad=dualshock" : g->analog ? "\tpad=analog" : "", P_CARD,
		           g->exit_preview ? g->exit_preview : "", g->bezel ? g->bezel : ""))
			return false;

		/* Turbo Assign's map (plorpos-tkh), empty at every RUN.
		 * AFTER RUN, never before: RUN resets the map to identity (Diatom's
		 * ADR-0020, so a table sent for one game cannot silently govern the
		 * next), and a map sent first would be discarded by the very launch it
		 * was meant for. The race is benign - no input reaches a core before
		 * RUNNING, which Diatom emits once the load completes.
		 *
		 * Logged either way. A map that does nothing looks identical to one
		 * that was never sent, one that was refused, and a test rig that could
		 * not press the button - which cost an hour on 2026-08-31. Diatom logs
		 * the receiving half for the same reason. */
		{
			const char *f = g->rom ? strrchr(g->rom, '/') : NULL;

			snprintf(d_file, sizeof d_file, "%s", f ? f + 1 : g->rom ? g->rom : "");
			snprintf(d_turbo_key, sizeof d_turbo_key, "turbomap.%s/%s", tag ? tag : "", d_file);
			snprintf(d_turbo_old, sizeof d_turbo_old, "turbo.%s/%s", tag ? tag : "", d_file);
		}
		snprintf(d_tag, sizeof d_tag, "%s", tag ? tag : "");
		/* The game's own hotkeys and Button Mapping, else the shelf's
		 * (plorpos-bn9.4): the mapping rides the turbo map just below. */
		plat_game_keys(d_tag, d_file, d_hk, sizeof d_hk, d_bm, sizeof d_bm);
		d_turbo_load();
		/* GBA has no L2/R2, so they are cleared for mGBA - but PokeDaisy's core takes its quick menu, companion and HUD cursor
		 * on them (its SETTINGS rows), so it keeps them (plorpos-oe0.17). */
		d_turbo_gba = tag && !strcmp(tag, "GBA") &&
		              !(g->core && (strstr(g->core, "pokedaisy_gbc_libretro") || strstr(g->core, "pokedaisy_gba_libretro")));
		d_turbo_send();

		/* Same reasoning as the SETMAP above: AFTER RUN, which resets
		 * Diatom's bindings to none (its ADR-0035), so a table sent first
		 * would be discarded by the very launch it was meant for. Sent even
		 * when empty - unlike the map, which skips identity - so a game
		 * that HAD bindings last session and had them cleared this one
		 * actually loses them rather than keeping whatever the previous
		 * RUN left behind (Diatom resets to none on every RUN regardless,
		 * so this is belt and suspenders, not load-bearing; sent anyway for
		 * the same "a state that does nothing looks identical to a bug"
		 * reasoning the comment above already gives). */
		{
			const char *hk = d_hk;
			char kept[256];

			plat_hotkeys_for_diatom(hk, kept, sizeof kept);
			hk = kept;
			fprintf(stderr, "hotkey: %s %s\n", tag ? tag : "?",
			        hk && *hk ? hk : "(none)");
			dsend("SETHOTKEYS\thotkeys=%s\tmodifier=%s\thold=%s", hk ? hk : "",
			      plat_hotkey_modifier(), menu_hold_off ? "off" : "pause");
		}
		/* The player's rewind speed (plorpos-gkd.40): Diatom resets it to
		 * its build default on every RUN, so it is re-sent every run, as
		 * SETHOTKEYS is. Set on the Hotkeys screen. */
		{
			int every = plat_rewind_never(tag) ? 0
			            : db_get_int(db_dev(), "rewindspeed", 0);
			dsend("SETREWINDSPEED\tevery=%d", every);
		}
		/* And the fast-forward hotkey's speed (plorpos-pyz.5), the same way:
		 * Diatom puts it back to 4 at every RUN. Game Settings. */
		dsend("SETFFSPEED\tspeed=%d", db_get_int(db_dev(), "ffspeed", 4));
#if !defined(PLATFORM_GKD) && !defined(PLATFORM_ROTATE)
		/* What moves the DS stylus (plorpos-reo.21.7): a unit with two sticks
		 * uses one, the left unless Game Settings says the right, and leaves
		 * the d-pad to the game; any other unit's d-pad is the cursor. */
		dsend("SETSTYLUSSTICK\tstick=%s", !plat_two_sticks() ? "dpad"
		      : db_get_int(db_dev(), "stylusstick", 1) ? "right" : "left");
#endif

		/* The launcher owns levels while it draws (Diatom's ADR-0020), and
		 * it is done drawing the moment the game is up - so the last thing
		 * it does is hand over WHERE THE LEVELS ARE. Without this, a game
		 * starts at whatever the mixer was left at rather than at the
		 * volume the shelf shows.
		 *
		 * `count` is POSITIONS, not the top index - Diatom answers with
		 * BRIGHT_LEVELS + 1 and rescales by it. Brightness said 11 for a
		 * twelve-rung ladder, so every level handed to a game arrived one rung
		 * too bright, and the inbound rescale then took a rung off on the way
		 * back. The two canceled often enough to look like nothing was wrong.
		 * Both are written off the shared maxima now. */
		vol = plat_volume_get();
		bri = plat_brightness_get();
		if (vol >= 0) dsend(SETLEVEL_VOLUME, vol, PLAT_VOL_MAX + 1, vol_top,
		                    aout_limit_level(AOUT_WIRED, PLAT_VOL_MAX));
		if (bri >= 0) dsend("SETLEVEL\tkind=brightness\tindex=%d\tcount=%d",
		                    bri, PLAT_BRIGHT_MAX + 1);
#ifdef PLATFORM_RGDS
		{
			/* The secondary panel's own level (plorpos-rgds.27). */
			extern int cur_bright2;
			if (cur_bright2 >= 0) dsend("SETLEVEL\tkind=brightness2\tindex=%d\tcount=%d",
			                            cur_bright2, PLAT_BRIGHT_MAX + 1);
		}
#endif
		/* And the mute, ON EVERY RUN and not only when it changes. A state
		 * sent only on transition is wrong exactly once - the first time -
		 * which here means a game started with the switch already down comes
		 * up loud. Diatom's ADR-0031. */
		dsend("SETMUTE\ton=%d", plat_muted() ? 1 : 0);
		/* Answered from the first turn of the game's loop: see diatom_wait. */
		if (dsend("SPEED")) d_owe();
#if defined(PLATFORM_RGDS)
		/* Once the game is sent: plat_resident_wait takes it back. */
		{
			const char *core = g->core ? strrchr(g->core, '/') : NULL;

			core = core ? core + 1 : g->core;
			rgds_game_touch = core && !strncmp(core, "pokedaisy", 9);
		}
#endif
#if defined(PLATFORM_ANDROID)
		d_game = true;
#endif
		return true;
	}

}

void plat_resident_quiet(bool on)
{
	d_quiet = on ? 1 : 0;
	/* Only over a connection that exists. Asking to connect for this would
	 * start nothing useful - with no connection there is no game to quiet,
	 * and the next RUN sends it anyway. */
	if (dsock >= 0 && d_quiet != d_quiet_said && dsend("SETQUIET\ton=%d", d_quiet))
		d_quiet_said = d_quiet;
}

/* A vibration motor Diatom can drive (plorpos-5tm.4), found as its ports
 * find it: the Bricks' GPIO line, or an input node with FF_RUMBLE (the H700,
 * the Rotate). Looked for once. */
bool plat_rewind_never(const char *tag)
{
	/* Never for the Dreamcast, on any device (plorpos-0spp.11): Diatom keeps no rewind while a core holds a hardware
	 * context (plorpos-0spp.1.3), so a Rewind hotkey would do nothing. */
	if (tag && !strcmp(tag, "DC")) return true;
#if !defined(PLATFORM_GKD) && !defined(PLATFORM_ROTATE)
	/* Off for the DS (plorpos-reo.21): a capture is a 6 MB state that takes
	 * ~20 ms, which no frame of a heavy 3D scene can spare on four
	 * Cortex-A53s. And the Saturn (plorpos-0spp.16): a 10 MB state, 16 ms a
	 * capture on the Zero 28; with rewind every 2 Dark Savior's attract
	 * skipped 41 % of its draws and dropped audio, without it 10 draws in
	 * 6461 frames at a third less CPU. And the Nintendo 64 (plorpos-0spp.12.1.3.1):
	 * Diatom keeps no rewind while a core holds a hardware context
	 * (plorpos-0spp.1.3), so a Rewind hotkey would do nothing. */
	return tag && (!strcmp(tag, "NDS") || !strcmp(tag, "SATURN") || !strcmp(tag, "N64"));
#else
	(void)tag;
	return false;
#endif
}

bool plat_has_rumble(void)
{
#if defined(PLATFORM_ANDROID)
	return true;   /* the app shakes the pad or the device itself */
#endif
	static int has = -1;

	if (has >= 0) return has;
	has = 0;
#if defined(__linux__) && defined(PLATFORM_MIYOO)
	/* The Flip's motor is GPIO 48, which launch.sh exports (plorpos-5tm.6). */
	if (access("/sys/class/gpio/gpio48/value", W_OK) == 0) has = 1;
#elif defined(__linux__)
	if (access("/sys/class/gpio/gpio227/value", W_OK) == 0) has = 1;
	for (int i = 0; i < 32 && !has; i++) {
		unsigned long bits[FF_MAX / (8 * sizeof(unsigned long)) + 1] = { 0 };
		char path[32];
		int fd;

		snprintf(path, sizeof path, "/dev/input/event%d", i);
		if ((fd = open(path, O_RDONLY | O_CLOEXEC)) < 0) continue;
		if (ioctl(fd, EVIOCGBIT(EV_FF, sizeof bits), bits) >= 0 &&
		    (bits[FF_RUMBLE / (8 * sizeof(unsigned long))] >>
		     (FF_RUMBLE % (8 * sizeof(unsigned long))) & 1))
			has = 1;
		close(fd);
	}
#endif
	return has;
}

void plat_skip_keys(int mask)
{
	g_skip_keys = mask & 3;
	if (dsock >= 0 && g_skip_keys != d_skip_said && dsend("SETSKIP\tindex=%d", g_skip_keys))
		d_skip_said = g_skip_keys;
}

bool plat_resident_line(const char *fmt, ...)
{
	char line[1600];
	va_list ap;

	/* Connect if we are not already. dsend refuses on a closed socket, and
	 * before the first game of a session there IS no socket - the connection
	 * was only ever made by plat_resident_send on the way into a game.
	 *
	 * That made every state write from the shelf a silent no-op. ADR-0029's
	 * audio output is the first state the launcher sets while nothing is
	 * running, and it spent 2026-09-05 announcing routes in the log that
	 * Diatom had never been told about, because the line went nowhere and
	 * nobody looked at the return.
	 *
	 * Cheap when it fails: connecting to a unix socket that is not there
	 * returns immediately. */
#if defined(PLATFORM_ANDROID)
	if (!strncmp(fmt, "STOP", 4)) d_told_stop = true;   /* wanted, also when the game is gone already */
#endif
	if (!dconnect()) return false;

	va_start(ap, fmt);
	vsnprintf(line, sizeof line, fmt, ap);
	va_end(ap);
	if (!strncmp(line, "STOP", 4) && (!line[4] || line[4] == '\t'))
#if defined(PLATFORM_ANDROID)
	{
		d_stop_at = plat_now_ms();
		d_stopping = true;
	}
#else
		d_stopping = true;   /* Quit sends STOP\tlazy=1 */
#endif
	if (dsend("%s", line)) return true;
	/* Closed under us - Diatom restarted, or a newer client displaced this
	 * connection (its ADR-0033). dsend has closed our end, so this is a fresh
	 * connection, and nothing of the line reached the old one to repeat. */
	if (!dconnect()) return false;
	return dsend("%s", line);
}

bool plat_resident_volume_set(int index)
{
	return plat_resident_line(SETLEVEL_VOLUME, index, PLAT_VOL_MAX + 1, vol_top,
	                          aout_limit_level(AOUT_WIRED, PLAT_VOL_MAX));
}

const char *plat_resident_last_preview(void) { return d_preview; }
bool plat_resident_no_states(void) { return d_no_states; }
bool plat_resident_text(void) { return d_text; }
bool plat_resident_no_textbox(void) { return d_no_textbox; }

/* Block until the game is over, watching the power button throughout -- the
 * same job plat_run does for the one-shot binary, except the signal ends the
 * GAME rather than the process, so residency survives to serve the next one. */
/* One LEVEL line: "LEVEL\tkind=volume\tindex=8\tcount=21". The values are
 * held rather than applied - Diatom owns the hardware while the game runs
 * (its ADR-0020), and applying over the top is exactly the fight the state
 * plane exists to end. They are applied when EXIT hands ownership back. */
/* Where Diatom says the sound ACTUALLY is (its ADR-0029). Not necessarily
 * where it was told to put it: a sink that will not open, or one that died
 * under it, makes the port fall back and say so. Reported to the launcher so a
 * menu can show the truth instead of the request. */
static void d_note_audio(const char *l)
{
	const char *d = strstr(l, "device=");

	if (!d) return;
	snprintf(d_audio_dev, sizeof d_audio_dev, "%s", d + 7);
	d_audio_dev[strcspn(d_audio_dev, "\r\n")] = '\0';
	d_audio_known = true;
}

int plat_resident_volume(int *count)
{
	if (count) *count = d_pend_vol_n;
	return d_pend_vol_n > 1 ? d_pend_vol : -1;
}

void plat_resident_audio_asked(void) { d_audio_known = false; }

bool plat_resident_audio(char *out, size_t cap)
{
	if (!d_audio_known) return false;
	if (out && cap) snprintf(out, cap, "%s", d_audio_dev);
	return true;
}

static void d_note_level(const char *l)
{
	const char *k = strstr(l, "kind=");
	const char *i = strstr(l, "index=");
	const char *c = strstr(l, "count=");
	int idx, cnt;

	if (!k || !i || !c) return;
	idx = atoi(i + 6);
	cnt = atoi(c + 6);
	if (cnt < 2) return;
	if (strncmp(k + 5, "volume", 6) == 0)          { d_pend_vol = idx; d_pend_vol_n = cnt; }
#ifdef PLATFORM_RGDS
	/* The secondary's, set in the game: it is on its panel already; kept now,
	 * with its bar there - that panel is the launcher's (plorpos-rgds.27). */
	else if (strncmp(k + 5, "brightness2", 11) == 0) {
		extern void rgds_brightness2_set(int level, bool show);
		rgds_brightness2_set((idx * PLAT_BRIGHT_MAX + (cnt - 1) / 2) / (cnt - 1), true);
	}
#endif
	else if (strncmp(k + 5, "brightness", 10) == 0) { d_pend_bri = idx; d_pend_bri_n = cnt; }
}

/* "CHEEVO\tid=24698\tstate=unlocked". Diatom sends this the moment a
 * condition fires, which is mid-game, when the emulator owns the display and
 * this process cannot draw a thing. So it is recorded and shown at the next
 * moment the launcher owns the screen: the in-game menu, or the shelf. */
static void d_note_cheevo(const char *l)
{
	const char *i = strstr(l, "id=");
	const char *st = strstr(l, "state=");

	if (!i || !st) return;
	if (strncmp(st + 6, "unlocked", 8) != 0) return;
	if (d_on_unlock) d_on_unlock(atoi(i + 3));
}

/* "SHOT\tpath=/.../Screenshots/Game-20261005-101500.png\tok=1": the path runs
 * to the tab, and a game's name can hold anything but one. */
static void d_note_shot(const char *l)
{
	const char *p = strstr(l, "path="), *ok = strstr(l, "\tok=");
	char path[1024];

	if (!p || !ok || ok < p || !d_on_shot) return;
	snprintf(path, sizeof path, "%.*s", (int)(ok - (p + 5)), p + 5);
	d_on_shot(ok[4] == '1', path);
}

/* "NOTICE\tcode=state_compat_failed\tpath=...": the code runs to the next tab or the end. */
static void d_note_notice(const char *l)
{
	const char *c = strstr(l, "code=");
	char code[48];
	size_t n;

	if (!c || !d_on_notice) return;
	n = strcspn(c + 5, "\t");
	snprintf(code, sizeof code, "%.*s", (int)(n < sizeof code - 1 ? n : sizeof code - 1), c + 5);
	d_on_notice(code);
}

/* "TOGGLE\tname=dpadstick\ton=1" */
static void d_note_toggle(const char *l)
{
	const char *n = strstr(l, "name="), *on = strstr(l, "\ton=");
	char name[32];

	if (!n || !on || on < n || !d_on_toggle) return;
	snprintf(name, sizeof name, "%.*s", (int)(on - (n + 5)), n + 5);
	d_on_toggle(name, on[4] == '1');
}

/* ---- turbo (plorpos-tkh; Turbo Assignments under Hotkeys, plorpos-5tm.26) --
 * This keeps which turbo each button fires for the game now running and
 * sends each change as the whole map (ADR-0020,
 * ADR-0028: `x:a~3` is X sending A pressed three frames and released three,
 * about ten a second). Emptied at RUN, so a game's turbo ends with it; the
 * menu and Muse leave it alone, and so does Diatom's map across PAUSE.
 *
 * The map also carries the system's Button Mapping (plorpos-c4l): a turbo is
 * "what that button sends", so hotkey + A + X on a system where A was moved
 * to B makes X a turbo B. A button's turbo wins over its mapping.
 *
 * Game Boy Advance's L2 and R2 are mGBA's own Turbo L and R. Mapped to none
 * on GBA, always, so those two are free for hotkeys like everywhere else -
 * the reason fixed X/Y turbo went too. */
#define TURBO_FRAMES 3

static void d_btnmap_get(const char *tag, char *out, size_t n)
{
	char key[32];

	snprintf(key, sizeof key, "btnmap.%s", tag);
	if (!db_get_str(db_lib(), key, out, n, "")) out[0] = '\0';
}

const char *plat_btnmap(const char *tag)
{
	static char spec[160];

	d_btnmap_get(tag ? tag : "", spec, sizeof spec);
	return spec;
}

static void d_turbo_send(void)
{
	char map[200];
	const char *spec = d_bm;   /* the running game's, own or its shelf's (plorpos-bn9.4) */
	int i, n = 0;

	map[0] = '\0';
	for (i = 0; i < BM_SRC_N; i++) {
		const char *tgt = bm_target(d_tag, spec, i), *tt = NULL;

		if (d_turbo[i]) tt = bm_target(d_tag, spec, d_turbo[i] - 1);
		if (d_turbo_gba && i >= 6)             /* l2, r2 */
			n += snprintf(map + n, sizeof map - (size_t)n, "%s%s:none", n ? "," : "", BM_SRC[i]);
		else if (tt && strcmp(tt, "none"))
			n += snprintf(map + n, sizeof map - (size_t)n, "%s%s:%s~%d", n ? "," : "",
			              BM_SRC[i], tt, TURBO_FRAMES);
		else if (strcmp(tgt, BM_SRC[i]))
			n += snprintf(map + n, sizeof map - (size_t)n, "%s%s:%s", n ? "," : "", BM_SRC[i], tgt);
	}
	fprintf(stderr, "turbo: %s\n", n ? map : "identity");
	dsend("SETMAP\tmap=%s", n ? map : "identity");
}

void plat_btnmap_set(const char *tag, const char *spec)
{
	char key[32];

	if (!tag) return;
	snprintf(key, sizeof key, "btnmap.%s", tag);
	if (spec && *spec) db_set_str(db_lib(), key, spec);
	else               db_del(db_lib(), key);
}

/* ---- one game's own hotkeys and Button Mapping (plorpos-bn9.4) -----------
 * ghotkey.<TAG>/<file> and gbtnmap.<TAG>/<file> in the library db, beside
 * turbomap.<TAG>/<file>: a full copy of the shelf's two taken at the first
 * edit and written together, so later shelf changes do not reach a game that
 * has its own. Not "hotkey.": hotkeys_load reads every row under that prefix
 * into a table of one per shelf. The file is the rom's name, as turbo's is. */
static void g_key(char *out, size_t n, const char *kind, const char *tag, const char *file)
{
	const char *b = file ? strrchr(file, '/') : NULL;

	snprintf(out, n, "%s.%s/%s", kind, tag ? tag : "", b ? b + 1 : file ? file : "");
}

bool plat_game_keys(const char *tag, const char *file, char *hk, size_t hkn, char *bm, size_t bmn)
{
	char key[600];
	bool own_hk, own_bm;

	g_key(key, sizeof key, "ghotkey", tag, file);
	own_hk = file && db_get_str(db_lib(), key, hk, hkn, NULL);
	if (!own_hk) snprintf(hk, hkn, "%s", plat_hotkey_map(tag));
	g_key(key, sizeof key, "gbtnmap", tag, file);
	own_bm = file && db_get_str(db_lib(), key, bm, bmn, NULL);
	if (!own_bm) d_btnmap_get(tag ? tag : "", bm, bmn);
	return own_hk || own_bm;
}

void plat_game_keys_set(const char *tag, const char *file, const char *hk, const char *bm)
{
	char key[600];

	g_key(key, sizeof key, "ghotkey", tag, file);
	db_set_str(db_lib(), key, hk ? hk : "");
	g_key(key, sizeof key, "gbtnmap", tag, file);
	db_set_str(db_lib(), key, bm ? bm : "");
}

void plat_game_keys_clear(const char *tag, const char *file)
{
	char key[600];

	g_key(key, sizeof key, "ghotkey", tag, file);
	db_del(db_lib(), key);
	g_key(key, sizeof key, "gbtnmap", tag, file);
	db_del(db_lib(), key);
}

void plat_live_keys(const char **hk, const char **bm)
{
	*hk = d_hk;
	*bm = d_bm;
}

void plat_live_keys_set(const char *hk, const char *bm, bool save)
{
	char wire[256];

	snprintf(d_hk, sizeof d_hk, "%s", hk ? hk : "");
	snprintf(d_bm, sizeof d_bm, "%s", bm ? bm : "");
	plat_hotkeys_for_diatom(d_hk, wire, sizeof wire);
	dsend("SETHOTKEYS\thotkeys=%s\tmodifier=%s\thold=%s", wire, plat_hotkey_modifier(),
	      menu_hold_off ? "off" : "pause");
	d_turbo_send();
	if (save) plat_game_keys_set(d_tag, d_file, d_hk, d_bm);
}

void plat_live_turbo(int *t) { memcpy(t, d_turbo, sizeof d_turbo); }

void plat_live_turbo_set(const int *t)
{
	memcpy(d_turbo, t, sizeof d_turbo);
	d_turbo_send();
	d_turbo_save();
}

/* "DISPLAY\tmode=native\tfilter=nearest\trect=256x224+384+272" */
static void d_note_display(const char *l)
{
	const char *r = strstr(l, "rect="), *m = strstr(l, "mode=");
	const char *top = strstr(l, "\ttop="), *bottom = strstr(l, "\tbottom=");
	int w, h, x, y;

	d_split_known = false;
	if (m) snprintf(d_mode, sizeof d_mode, "%.*s", (int)strcspn(m + 5, "\t\n"), m + 5);
	if (!r || sscanf(r + 5, "%dx%d+%d+%d", &w, &h, &x, &y) != 4) return;
	if (w <= 0 || h <= 0) return;
	d_rect.w = w; d_rect.h = h; d_rect.x = x; d_rect.y = y;
	d_rect_known = true;
	/* Optional DS screen destinations, already calculated by Diatom for
	 * the active layout and actual panel. Older/single-screen replies keep
	 * the original one-rectangle path. */
	if (top && bottom &&
	    sscanf(top + 5, "%dx%d+%d+%d", &d_top.w, &d_top.h, &d_top.x, &d_top.y) == 4 &&
	    sscanf(bottom + 8, "%dx%d+%d+%d", &d_bottom.w, &d_bottom.h,
	           &d_bottom.x, &d_bottom.y) == 4 &&
	    d_top.w >= 0 && d_top.h >= 0 && d_bottom.w >= 0 && d_bottom.h >= 0)
		d_split_known = true;
}

const char *plat_resident_mode(void) { return d_mode[0] ? d_mode : NULL; }

bool plat_resident_rect(SDL_Rect *out)
{
	if (!d_rect_known) return false;
	*out = d_rect;
	return true;
}

/* ---- geometry --------------------------------------------------------- */

int plat_screen_w = 1024, plat_screen_h = 768;
int plat_panel_w = 1024, plat_panel_h = 768;
static float g_scale = 1.0f;

float plat_scale(void) { return g_scale; }

/* At scale 1 the renderer is left exactly as SDL made it, so the Brick draws
 * the same bytes it did before there was a scale.
 *
 * The scale fits 1024x768 - the Brick's screen, which every layout was tuned
 * on - inside the panel, and the longer side gets the rest. A panel wider than
 * 4:3 must not scale by its width: the RG SP's 720x480 would then be 683
 * units tall, and the shelf's 768-unit stage (CF_STAGE_H) would hang off the
 * top and bottom. */
void plat_geometry_init(SDL_Renderer *r)
{
	int w = 0, h = 0;

	if (SDL_GetRendererOutputSize(r, &w, &h) != 0 || w <= 0 || h <= 0) return;
	g_scale = (float)w / 1024 < (float)h / 768 ? (float)w / 1024 : (float)h / 768;
	/* A portrait panel (the Zero 40's 480x800, plorpos-auv.3) fits 768 across
	 * instead: 1024 would shrink everything to 0.47, and 768 at 0.625 is the
	 * RG SP's scale - at the Zero 40's 233 ppi the same text size, which the
	 * SP's owners read every day. The height takes the rest (1280 units). */
	if (h > w) g_scale = (float)w / 768;
	plat_panel_w = w;
	plat_panel_h = h;
	plat_screen_w = (int)(w / g_scale);
	plat_screen_h = (int)(h / g_scale);
	if (g_scale != 1.0f) SDL_RenderSetScale(r, g_scale, g_scale);
}

/* Diatom's rect is in panel pixels, so this one copy is made at scale 1: the
 * frame lands where the game is, at the game's size, with no second resample.
 * A render scale set on the default target is not reset by switching targets,
 * so restoring it is enough. */
void plat_draw_paused(SDL_Renderer *r, SDL_Texture *bg)
{
	SDL_Rect d;
	int w = 0, h = 0;

	if (!plat_resident_rect(&d)) { SDL_RenderCopy(r, bg, NULL, NULL); return; }
	if (g_scale != 1.0f) SDL_RenderSetScale(r, 1.0f, 1.0f);
	if (d_split_known && SDL_QueryTexture(bg, NULL, NULL, &w, &h) == 0 && w > 0 && h > 1) {
		SDL_Rect src = { 0, 0, w, h / 2 };
		if (d_top.w > 0 && d_top.h > 0) SDL_RenderCopy(r, bg, &src, &d_top);
		src.y = h / 2;
		if (d_bottom.w > 0 && d_bottom.h > 0) SDL_RenderCopy(r, bg, &src, &d_bottom);
	} else {
		SDL_RenderCopy(r, bg, NULL, &d);
	}
	if (g_scale != 1.0f) SDL_RenderSetScale(r, g_scale, g_scale);
}

/* Only safe while Diatom is paused, which is the only place it is called from:
 * a game that is running can send EXIT, and this would eat it. Paused, the only
 * traffic is what our own SETDISPLAY provoked. */
bool plat_resident_sync_rect(int timeout_ms)
{
	unsigned t0 = SDL_GetTicks();
	char *l;

	if (dsock < 0) return false;
	for (;;) {
		int left = timeout_ms - (int)(SDL_GetTicks() - t0);

		if (left <= 0 || !(l = dline(left))) break;
		if (strncmp(l, "DISPLAY\t", 8) == 0) { d_note_display(l); return true; }
		/* Refused: no DISPLAY is coming (a shader diatom could not build,
		 * plorpos-gkd.72.4), so do not wait the timeout out for one. */
		if (strncmp(l, "ERROR\t", 6) == 0) { fprintf(stderr, "resident: %s\n", l); return false; }
		if (strncmp(l, "LEVEL\t", 6) == 0) d_note_level(l);
		else if (strncmp(l, "AUDIO\t", 6) == 0) d_note_audio(l);
	}
	return false;
}

#if !defined(PLATFORM_GKD) && !defined(PLATFORM_H700)
/* Diatom's answer to a SETAUDIO, at the shelf where nothing else reads the
 * socket: true once it says it is on `want` ("" the default). Answers to
 * earlier SETAUDIOs wait unread here - one saying the same device the boot
 * left it on matched at once - so they are drained before the SETAUDIO this
 * waits for. plorpos-cdd. */
void plat_resident_audio_drain(void)
{
	char *l;

	while ((l = dline(0))) {
		if (strncmp(l, "AUDIO\t", 6) == 0) d_note_audio(l);
		else if (strncmp(l, "DISPLAY\t", 8) == 0) d_note_display(l);
		else if (strncmp(l, "LEVEL\t", 6) == 0) d_note_level(l);
	}
}

bool plat_resident_audio_wait(const char *want, int timeout_ms)
{
	unsigned t0 = SDL_GetTicks();
	char *l;

	if (dsock < 0) return false;
	while (!(d_audio_known && !strcmp(d_audio_dev, want))) {
		int left = timeout_ms - (int)(SDL_GetTicks() - t0);

		if (left <= 0 || !(l = dline(left))) break;
		if (strncmp(l, "AUDIO\t", 6) == 0) d_note_audio(l);
		else if (strncmp(l, "DISPLAY\t", 8) == 0) d_note_display(l);
		else if (strncmp(l, "LEVEL\t", 6) == 0) d_note_level(l);
	}
	return d_audio_known && !strcmp(d_audio_dev, want);
}
#endif

bool plat_resident_saved(const char *path, int timeout_ms)
{
	unsigned t0 = SDL_GetTicks();
	char *l;

	if (dsock < 0) return true;
	for (;;) {
		int left = timeout_ms - (int)(SDL_GetTicks() - t0);

		if (left <= 0 || !(l = dline(left))) break;
		/* The path, not just the word: a manual Save a moment earlier left
		 * its own SAVED unread on this socket. */
		if (strncmp(l, "SAVED\tpath=", 11) == 0 && !strcmp(l + 11, path))
			return true;
		if (strncmp(l, "ERROR\tcode=save_failed\tmsg=", 27) == 0 && !strcmp(l + 27, path)) return false;
		if (strncmp(l, "DISPLAY\t", 8) == 0) d_note_display(l);
		else if (strncmp(l, "LEVEL\t", 6) == 0) d_note_level(l);
		else if (strncmp(l, "AUDIO\t", 6) == 0) d_note_audio(l);
	}
	return true;
}

/* Lines a wait read but is not the one to act on, put back in front of the
 * rest in the order they came: plat_resident_wait reads them as ever. Asked
 * of a RUNNING game (the RG DS's Quick Settings, plorpos-rgds.33.5) the
 * reply can share the socket with an EXIT, PAUSED or CHEEVO, which this
 * wait used to throw away. */
static char d_back[1024];
static size_t d_back_n;

static void d_keep_back(const char *l)
{
	size_t n = strlen(l);

	if (d_back_n + n + 1 > sizeof d_back) {
		fprintf(stderr, "resident: no room to keep \"%.40s\"\n", l);
		return;
	}
	memcpy(d_back + d_back_n, l, n);
	d_back[d_back_n + n] = '\n';
	d_back_n += n + 1;
}

static void d_put_back(void)
{
	if (!d_back_n) return;
	if (d_back_n + dused > sizeof dbuf) {
		fprintf(stderr, "resident: no room to put %zu bytes back\n", d_back_n);
	} else {
		memmove(dbuf + d_back_n, dbuf, dused);
		memcpy(dbuf, d_back, d_back_n);
		dused += d_back_n;
	}
	d_back_n = 0;
}

/* Diatom's next line that starts with `want`, or NULL when none came in time. */
static char *d_answer(const char *want, int timeout_ms)
{
	unsigned t0 = SDL_GetTicks();
	char *l = NULL;

	while (dsock >= 0) {
		int left = timeout_ms - (int)(SDL_GetTicks() - t0);

		l = left > 0 ? dline(left) : NULL;
		if (!l || strncmp(l, want, strlen(want)) == 0) break;
		/* A refused SETDISC says ERROR and then DISC anyway, so the ERROR
		 * is logged and the wait goes on for the state it leaves. */
		if (strncmp(l, "ERROR\t", 6) == 0) fprintf(stderr, "resident: %s\n", l);
		else if (strncmp(l, "DISPLAY\t", 8) == 0) d_note_display(l);
		else if (strncmp(l, "LEVEL\t", 6) == 0) d_note_level(l);
		else if (strncmp(l, "AUDIO\t", 6) == 0) d_note_audio(l);
		else d_keep_back(l);
		l = NULL;
	}
	d_put_back();
	return l;
}

bool plat_resident_disc(int *index, int *count, int timeout_ms)
{
	const char *l = d_answer("DISC\t", timeout_ms), *i, *n;

	if (!l) return false;
	i = strstr(l, "\tindex=");
	n = strstr(l, "\tcount=");
	*index = i ? atoi(i + 7) : 0;
	*count = n ? atoi(n + 7) : 0;
	return true;
}

static bool d_cheats(const char *l, char *failed, char *stopped, size_t n)
{
	const char *f = strstr(l, "\tfailed="), *s = strstr(l, "\tstopped=");

	snprintf(failed, n, "%s", f ? f + 8 : "");
	snprintf(stopped, n, "%s", s ? s + 9 : "");
	return true;
}

bool plat_resident_cheats(char *failed, char *stopped, size_t n, int timeout_ms)
{
	const char *l = d_answer("CHEATS\t", timeout_ms);

	d_cheats_line[0] = '\0';   /* counted over the list before this one */
	return l && d_cheats(l, failed, stopped, n);
}

bool plat_resident_cheats_end(char *failed, char *stopped, size_t n)
{
	return d_cheats_line[0] && d_cheats(d_cheats_line, failed, stopped, n);
}

static void d_apply_levels(void)
{
	/* Through the public setters (defined below, past this point in the
	 * file): they own the device handles. Both sides use the same ladders, so
	 * `count` matches and the rescale is the identity - but it is written as a
	 * rescale anyway, because a launcher should not break if the emulator ever
	 * changes its scale.
	 *
	 * The rescale has to target THIS side's top of range. It read 10 while the
	 * brightness ladder had grown to twelve rungs, which is not the identity:
	 * a level of 7 came back as 6, and every brightness set inside a game lost
	 * a rung on the way out. That is why the maxima are in platform.h now. */
	if (d_pend_vol >= 0 && d_pend_vol_n > 1)
		plat_volume_set_pct((d_pend_vol * 100 + (d_pend_vol_n - 1) / 2)
		                    / (d_pend_vol_n - 1));
	if (d_pend_bri >= 0 && d_pend_bri_n > 1)
		plat_brightness_set((d_pend_bri * PLAT_BRIGHT_MAX + (d_pend_bri_n - 1) / 2)
		                    / (d_pend_bri_n - 1));
	d_pend_vol = d_pend_bri = -1;
}

/* A mid-game tap asked Diatom to PAUSE so the device can sleep; the PAUSED
 * it answers with is that, not the menu. */
static bool d_sleep_asked;

bool plat_resident_sleep_asked(void)
{
	bool was = d_sleep_asked;
	d_sleep_asked = false;
	return was;
}

/* A mid-game edge swipe asked Diatom to PAUSE: the PAUSED is Muse or the
 * switcher, not the menu (plorpos-3yv.45). */
static gesture d_gesture_asked;

gesture plat_resident_gesture_asked(void)
{
	gesture was = d_gesture_asked;
	d_gesture_asked = GESTURE_NONE;
	return was;
}

#ifndef UI_TOUCH
void plat_touch_free(bool on) { (void)on; }
bool plat_touch_drag_get(touch_drag_state *d) { memset(d, 0, sizeof *d); return false; }
void plat_touch_catch(void) { }
#endif
#if !defined(PLATFORM_ROTATE) && !defined(PLATFORM_RGDS) && !defined(PLATFORM_ZERO40) && !defined(PLATFORM_ANDROID)
/* No touch panel: nothing to read, nothing ever swiped. */
int     gesture_fd(void) { return -1; }
void    gesture_tight(bool on) { (void)on; }
gesture gesture_read(void) { return GESTURE_NONE; }
#endif

/* Who the resident was, kept past the socket closing - diatom_pid() answers
 * only while connected - so a RES_DEAD can wait for the process itself
 * (plorpos-0spp.29). d_peer_keep: it died ERRORing before RUNNING, a game that
 * would not load; the resident is alive and idle, not saving, so it stays. */
static pid_t d_peer_pid;
static bool  d_peer_keep, d_dead;
#if defined(PLATFORM_ANDROID)
static bool  d_left;   /* it is saving, and nobody waits for it: not to be ended */
#endif

/* After a RES_DEAD: true once the old emulator is really gone, so a one-shot
 * may run. Each call while it is not sends SIGKILL again. */
bool plat_resident_cleared(void)
{
	if (!d_dead || d_peer_pid <= 0) return true;
	if (pw_gone(d_peer_pid)) { d_dead = false; return true; }
	kill(d_peer_pid, SIGKILL);
	return false;
}

/* A core that hangs - loading, in its first frame, in the game or ending -
 * leaves Diatom silent, and nothing may be drawn over it to say so. The way
 * out is Menu, held HANG_HOLD_MS once Diatom has owed an answer for
 * HANG_MS: the game is killed and the shelf comes back (plorpos-0spp.58).
 * Never by the clock alone.
 *
 * SPEED is the question: Diatom answers it from its frame loop only, and
 * nothing else asks it. RUN is followed by one, because RUNNING is said
 * BEFORE the first frame, and an N64 game compiles its shaders in that. In
 * the game a held Menu asks. The longest healthy starts seen on the Brick
 * are 10.1 s (DS) and 13.9 s (N64, no shader cache); the longest exit save is
 * 10.4 s, and one gets the 30 s a STOP allows it below. */
bool plat_resident_gave_up(void) { return d_gave_up; }

#if !defined(PLATFORM_ANDROID)   /* there: pd_menu_pressed */
/* Menu's level, asked of the kernel through a descriptor of its own: asking
 * empties the asker's queue, and the pad's own descriptor has readers during
 * a game (the RG DS's swap_tick). Kept open: closing one costs a game's
 * exit an RCU wait. */
static bool menu_down(void)
{
#ifdef __linux__
	static int fd = -1;
	unsigned char bits[KEY_MAX / 8 + 1] = { 0 };
	int code = 0, pad = menu_key(&code);

	if (pad < 0) return false;
	if (fd < 0) {
		char path[32];

		snprintf(path, sizeof path, "/proc/self/fd/%d", pad);
		if ((fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC)) < 0) return false;
	}
	if (ioctl(fd, EVIOCGKEY(sizeof bits), bits) >= 0) return bits[code / 8] >> (code % 8) & 1;
	close(fd);
	fd = -1;
#endif
	return false;
}
#endif

static int diatom_wait(void)
{
	int sent_stop = 0;
	bool stopping = false;   /* Diatom said STOPPING: out of the frame loop, saving */
	unsigned stop_at = 0, start = plat_now_ms();
	(void)stop_at;
	int autostop_s = getenv("TORTOS_AUTOSTOP_S") ? atoi(getenv("TORTOS_AUTOSTOP_S")) : 0;
	bool pwr_down = false;   /* the button's level, not just its edges - see below */
#if defined(PLATFORM_ANDROID)
	bool slow = false;       /* d_on_slow has been called */
	bool panel = false, hung = false;
	unsigned menu_at = 0, turn = plat_now_ms(), stop_all = 0, stop_ms = 0;

	/* Back from the menu's Save and Quit: the same limits as any other STOP
	 * (pdroid-e3k.55). */
	if (d_stopping) sent_stop = 1;
	pd_menu_pressed();       /* from before */
#else
	bool menu_was = false, asked = false;
	unsigned menu_at = 0;

	if (d_stopping) d_owe();   /* back from the menu's Quit: EXIT is due */
#endif

	d_peer_pid = diatom_pid();
	d_peer_keep = false;
#ifdef __linux__
	{
		struct input_event ev;
		while (fd_power >= 0 && read(fd_power, &ev, sizeof ev) == (ssize_t)sizeof ev)
			; /* drain stale presses */
	}
#endif

	for (;;) {
		char *l;

		if (dsock < 0) return RES_DEAD;
		/* THE MUTE SWITCH IS READ DURING A GAME TOO, and this is the half
		 * that matters: a player reaching for it is almost always reaching
		 * for it because a game is loud. plat_input_poll is not called from
		 * here, so without this the switch does nothing for as long as
		 * anything is playing.
		 *
		 * This loop turns every 100ms - dline's timeout - which is the whole
		 * reason the launcher can own the switch at all. An earlier design
		 * assumed this side was blocked and handed the job to the emulator.
		 *
		 * The cut reaches the game's audio because HpSpeaker Switch sits
		 * below the mixer: measured 2026-09-16 by muting a tone played from a
		 * second process while Diatom held the dmix slave. See BACKLOG 28 and
		 * Diatom's ADR-0031. */
		plat_mute_poll(false);
		if (d_peer_pid <= 0) d_peer_pid = diatom_pid();
#if defined(PLATFORM_ANDROID)
		if (!d_got_running && !sent_stop && d_on_slow && plat_now_ms() - d_run_at >= SLOW_START_MS) {
			/* It reads the input itself: the pump would drop the keys. */
			if (d_on_slow(!slow)) {
				fprintf(stderr, "game: given up %u ms after RUN\n", plat_now_ms() - d_run_at);
				dclose();
				return RES_DEAD;   /* plat_resident_wait kills it */
			}
			slow = true;
		} else if (!panel && !hung) plat_android_pump();
#endif
		while ((l = dline(100))) {
			if      (strncmp(l, "RUNNING", 7) == 0) {
#if defined(PLATFORM_ANDROID)
				bool first = !d_got_running;
#endif

				d_got_running = 1;
				d_no_states = d_no_textbox = false;
#if defined(PLATFORM_ANDROID)
				if (first) {
					screen_yield(true);   /* its first frame is there: over ours */
					fprintf(stderr, "game: up %u ms after RUN\n", plat_now_ms() - d_run_at);
					if (d_owed) d_owed_at = plat_now_ms();   /* the load was no silence */
				}
#endif
			}
			else if (strcmp(l, "STATES\ton=0") == 0) d_no_states = true;
			else if (strcmp(l, "TEXTBOX\ton=0") == 0) d_no_textbox = true;
			else if (strncmp(l, "CHEATS\t", 7) == 0) snprintf(d_cheats_line, sizeof d_cheats_line, "%s", l);
#if defined(PLATFORM_ANDROID)
			else if (strncmp(l, "STOPPING", 8) == 0) { stopping = d_ending = true; d_no_states = false; }
			else if (strncmp(l, "SPEED\t", 6) == 0) { d_owed = false; menu_at = 0; }
#else
			else if (strncmp(l, "STOPPING", 8) == 0) { stopping = d_ending = true; d_no_states = false; d_owe(); }
			else if (strncmp(l, "SPEED\t", 6) == 0) d_owed = stopping || d_stopping;
#endif
			else if (strncmp(l, "PAUSED", 6) == 0) {
				d_owed = false;
				/* A sleep's PAUSE overtaken by a hold's STOP: the game is
				 * ending, and its EXIT is what to wait for. */
				if (d_sleep_asked && sent_stop) { d_sleep_asked = false; continue; }
				if (d_gesture_asked && sent_stop) { d_gesture_asked = GESTURE_NONE; continue; }
#if defined(PLATFORM_ANDROID)
				if (sent_stop) continue;   /* the Menu taps of a game that woke up after the STOP */
#endif
				d_text = strstr(l, "\tfor=text") != NULL;
				if (d_text && sent_stop) continue;
				/* Menu held 700 ms in the game: Diatom's word for the
				 * switcher, read the way a swipe's PAUSE is (plorpos-gl5.3). */
				if (strstr(l, "\tfor=switcher") && d_gesture_asked == GESTURE_NONE)
					d_gesture_asked = GESTURE_SWITCHER;
				return RES_PAUSED;
			}
			else if (strncmp(l, "PREVIEW\tpath=", 13) == 0)
				snprintf(d_preview, sizeof d_preview, "%s", l + 13);
			else if (strncmp(l, "LEVEL\t", 6) == 0) d_note_level(l);
			else if (strncmp(l, "DISC\t", 5) == 0) d_note_disc(l);   /* an unwaited answer */
			else if (strncmp(l, "SKIP\t", 5) == 0)
				g_musickey = strstr(l, "dir=toggle") ? MUSICKEY_TOGGLE :
				             strstr(l, "dir=prev") ? MUSICKEY_PREV : MUSICKEY_NEXT;
			else if (strncmp(l, "AUDIO\t", 6) == 0) d_note_audio(l);
			else if (strncmp(l, "DISPLAY\t", 8) == 0) d_note_display(l);
			else if (strncmp(l, "CHEEVO\t", 7) == 0) d_note_cheevo(l);
			else if (strncmp(l, "SHOT\t", 5) == 0) d_note_shot(l);
			else if (strncmp(l, "TOGGLE\t", 7) == 0) d_note_toggle(l);
			else if (strncmp(l, "NOTICE\t", 7) == 0) d_note_notice(l);
			else if (strncmp(l, "PROGRESS\tpercent=", 17) == 0) {
				if (d_on_progress) d_on_progress(atoi(l + 17));
#if defined(PLATFORM_ANDROID)
				d_owed_at = plat_now_ms();   /* at work, so not hung */
#endif
			}
			else if (strncmp(l, "EXIT", 4) == 0) {
				/* A crash and a quit arrive on the SAME line, and only the
				 * reason tells them apart. This threw the line away and
				 * returned, so a game that died of SIGSEGV was logged as
				 * "exit: back in 50 ms" - identical to backing out of a
				 * game normally, and the only hint that anything was wrong
				 * came later, from the resident being gone.
				 *
				 * Diatom has always sent it: on_crash emits
				 * "EXIT reason=crash signal=SIGSEGV" from the signal
				 * handler, and ADR-0009 makes `signal=` free to add because
				 * unknown keys are ignored. It was reported and discarded,
				 * which is worse than never having been sent - it looks
				 * like a firmware with nothing to say about the failure.
				 *
				 * Only the ones that are not a clean quit. Logging every
				 * EXIT would put a line in the log for every game anyone
				 * ever finishes, and a log that says something on every
				 * exit says nothing about the interesting ones. */
				if (strncmp(l, "EXIT\treason=user", 16) != 0)
					fprintf(stderr, "diatom: %s\n", l);
				d_apply_levels();
#if defined(PLATFORM_ANDROID)
				if (d_stop_at) fprintf(stderr, "game: over %u ms after STOP\n", plat_now_ms() - d_stop_at);
#endif
				return RES_EXIT;
			}
			else if (strncmp(l, "ERROR", 5) == 0) {
				fprintf(stderr, "diatom: %s\n", l);
				/* Before RUNNING it means the game never started and the
				 * display is still ours. After, it is a failed menu op the
				 * menu already showed; the game is still going.
				 *
				 * Getting this wrong is expensive, which is why the flag is
				 * no longer a local. Reported 2026-09-06: Load -> Auto asked
				 * for a state that could not exist, the ERROR arrived on a
				 * re-entry where the local had reset, and a failed menu
				 * operation was read as a dead emulator. The launcher then
				 * started a SECOND emulator while the first still held the
				 * framebuffer - two presenters, which wedges the display
				 * engine in-kernel, and the supervisor powered the device
				 * off.
				 *
				 * Except a refused shader (plorpos-9lq): the chain is sent
				 * before RUN, and Diatom keeps the None sent ahead of it and
				 * starts the game. */
				if (!d_got_running) {
					if (strncmp(l, "ERROR\tcode=bad_shader\t", 22) != 0) {
						d_peer_keep = strncmp(l, "ERROR\tcode=crash", 16) != 0;
						return RES_DEAD;
					}
					fprintf(stderr, "resident: shader refused, the game starts without it\n");
				}
			}
		}
		if (dsock < 0) return RES_DEAD;            /* EOF mid-game */

		/* The launcher's own slice of the game session. Bounded work only -
		 * see plat_resident_on_tick. */
		if (d_on_tick) d_on_tick();

#if defined(PLATFORM_ROTATE)
		gesture sw_swipe = GESTURE_NONE;    /* the swivel's, read below */
#endif
#ifdef __linux__
		{
			struct input_event ev;
#if defined(PLATFORM_H700) || defined(PLATFORM_RGDS)
			bool lid_tap = false;
#endif
			while (fd_power >= 0 &&
			       read(fd_power, &ev, sizeof ev) == (ssize_t)sizeof ev) {
#if defined(PLATFORM_MIYOO)
				if (ev.type == EV_KEY) plat_note_key(ev.code, ev.value);
#endif
				if (ev.type == EV_KEY && ev.code == KEY_POWER)
					pwr_down = ev.value != 0;
#if defined(PLATFORM_RGDS)
				/* Down and up both waiting, as in plat_run: a lid's tap. */
				if (ev.type == EV_KEY && ev.code == KEY_POWER && ev.value) lid_tap = true;
#endif
#if defined(PLATFORM_H700)
				if (ev.type == EV_KEY && ev.code == LID_CLOSE_KEY && ev.value == 1)
					lid_tap = true;
#endif
			}
#if defined(PLATFORM_ROTATE)
			/* Taken only when it can be acted on: a turn made while the
			 * game is starting or already pausing stays in the level, for
			 * the next pass here or for the menu's swivel_check. */
			if (d_got_running && !sent_stop && !d_sleep_asked &&
			    d_gesture_asked == GESTURE_NONE)
				sw_swipe = swivel_in_game(&lid_tap);
#endif
#if defined(PLATFORM_RGDS)
			lid_tap |= rgds_lid_take();   /* the hall, debounced (plorpos-rgds.35) */
#endif
#if defined(PLATFORM_H700) || defined(PLATFORM_RGDS)
			/* A closed lid is a POWER tap here too, as on the shelf and in a
			 * one-shot child: down, and up on the call below (plorpos-31p). */
			if (lid_tap && !sent_stop && !pwr_down) plat_power_tap_or_hold(true);
#endif

			/* plat_input_poll isn't running - the game owns input - so this
			 * is the only place watching the level at all; checked every
			 * pass regardless of whether a new event just arrived, the same
			 * as the shelf/menu path checks a->in.down every frame. */
			if (!sent_stop) {
				pwr_action pa = plat_power_tap_or_hold(pwr_down);
				/* Asleep in-process, as minarch is: the game stops first.
				 * PAUSE, and the PAUSED that answers it comes back to
				 * launch() as a sleep rather than the menu - see
				 * plat_resident_sleep_asked. */
				if (pa == PWR_SLEEP) {
					if (!d_sleep_asked) { d_sleep_asked = true; dsend("PAUSE"); }
				} else if (pa == PWR_POWEROFF) {
					run_power_pressed = true;
					sent_stop = 1;
					stop_at = plat_now_ms();
					dsend("STOP");
				}
			}
		}
#endif
		/* An edge swipe over the game: PAUSE, and the PAUSED that answers
		 * comes back to launch() as Muse or the switcher - see
		 * plat_resident_gesture_asked. One at a time, and never over a
		 * sleep's PAUSE or an ending game. */
		{
			gesture g = gesture_read();

#if defined(PLATFORM_ROTATE)
			if (g == GESTURE_NONE) g = sw_swipe;
#endif
			/* A swipe up with Menu Hold off: nothing (plorpos-bn9.21). */
			if (g == GESTURE_SWITCHER && menu_hold_off) g = GESTURE_NONE;
			if (g != GESTURE_NONE && d_got_running && !sent_stop &&
			    !d_sleep_asked && d_gesture_asked == GESTURE_NONE) {
				d_gesture_asked = g;
				dsend("PAUSE");
			}
		}

#if !defined(PLATFORM_ANDROID)   /* below, there */
		/* Not once a hold or a TERM sent STOP: that ends on its own clock. */
		if (!sent_stop) {
			unsigned now = plat_now_ms();
			bool down = menu_down();
			bool saving = stopping || d_stopping;

			if (down && !menu_was) { menu_at = now; asked = false; }
			menu_was = down;
			if (down && !d_owed && !asked && now - menu_at >= HANG_ASK_MS) {
				asked = true;
				if (dsend("SPEED")) d_owe();
			}
			if (down && d_owed && now - menu_at >= HANG_HOLD_MS &&
			    now - d_owed_at >= (saving ? HANG_STOP_MS : HANG_MS) &&
			    (now - d_owed_at >= HANG_STOP_MS || !plat_resident_saving())) {
				fprintf(stderr, "diatom: silent for %u ms and Menu held, ending it\n",
				        now - d_owed_at);
				/* As if told to stop, so it is not started again. */
				d_gave_up = d_told_stop = true;
				if (d_peer_pid > 0) kill(d_peer_pid, SIGKILL);
				dclose();
				return RES_DEAD;
			}
		}
#endif

		/* A termination arriving mid-game. Without this the loop waits for a
		 * game that nobody is going to end, and the process cannot be
		 * signaled out of it - which is how `killall tortos.elf` came to do
		 * nothing at all while a game was up. STOP, then the existing
		 * escalation below applies if the core will not honor it. */
		if (g_terminating && !sent_stop) {
			sent_stop = 1;
			stop_at = plat_now_ms();
			dsend("STOP");
		}

		if (autostop_s > 0 && !sent_stop &&
		    plat_now_ms() - start > (unsigned)autostop_s * 1000u) {
			sent_stop = 1;
			stop_at = plat_now_ms();
			dsend("STOP");
		}

#if defined(PLATFORM_ANDROID)
		/* A game that froze in play: a Menu press it does not answer
		 * brings a panel, which goes if it wakes up. The panel's B is a
		 * STOP like any other: a game that was only slow still saves. */
		if (!sent_stop) {
			unsigned now = plat_now_ms();
			bool was = hung;

			if (pd_menu_pressed() && !menu_at) menu_at = now ? now : 1;
			if (menu_at && !d_owed && now - menu_at >= HANG_ASK_MS && dsend("SPEED")) { d_owe(); now = d_owed_at; }
			hung = d_on_hung && d_got_running && menu_at && d_owed &&
			       now - menu_at >= HANG_ASK_MS && now - d_owed_at >= HANG_MS;
			if (hung != was) screen_yield(!hung);
			if (hung && d_on_hung(!was)) {
				fprintf(stderr, "game: no answer for %u ms, told to stop\n", now - d_owed_at);
				hung = false;
				sent_stop = 1;
				dsend("STOP");
			}
		} else {
			/* As below, but a file being written is never cut off, and turns
			 * count, not the clock (pdroid-e3k.62). */
			int s = d_saving(NULL);
			unsigned step = plat_now_ms() - turn;

			if (step > 250) step = 250;
			stop_all += step;
			if (s != SAVE_WRITING) stop_ms += step;
			if (stop_ms > (s || stopping ? HANG_STOP_MS : 5000u)) {
				fprintf(stderr, "diatom: no EXIT %u ms after STOP, ending it\n", stop_all);
				d_gave_up = true;
				if (d_peer_pid > 0) kill(d_peer_pid, SIGKILL);
				dclose();
				return RES_DEAD;
			}
			if (!s && !stopping && stop_ms > 2500 && d_peer_pid > 0) kill(d_peer_pid, SIGTERM);
			if (stop_all >= 1000) {
				/* The app is closing: Android's UI thread waits for this
				 * one, the save does not need it (pdroid-e3k.63). */
				bool leave = g_terminating && (s || stopping);

				if (!g_terminating && d_on_saving) {
					/* The STOP still stands: it saves, then idles. One that
					 * does not save is not left behind frozen. */
					leave = d_on_saving(!panel) && (s || stopping);
					panel = true;
				}
				if (leave) {
					fprintf(stderr, "diatom: left to its save %u ms after STOP\n", stop_all);
					d_left = true;
					dclose();
					return RES_DEAD;
				}
			}
		}
		turn = plat_now_ms();
#else
		/* STOP is a request; a core wedged inside retro_run cannot honor
		 * it. Escalate on the clock: SIGTERM still flushes saves, SIGKILL
		 * is the end of the line and reports the emulator dead.
		 *
		 * Not once Diatom has said STOPPING: it left the frame loop and is
		 * writing the exit saves, which is not a wedge. A DS game's 7.7 MB
		 * state took 2.4 s on the Brick's card, and the TERM at 2.5 s then
		 * ended the RESIDENT after the game, so the next one ran as a
		 * one-shot (plorpos-44vk). A save that never finishes still ends
		 * in the KILL, later. The lock is a save it began without saying. */
		if (sent_stop && stop_at) {
			unsigned waited = plat_now_ms() - stop_at;
			pid_t pid = diatom_pid();
			if (waited > 30000u || (waited > 5000u && !stopping && !plat_resident_saving())) {
				if (pid > 0) kill(pid, SIGKILL);
				dclose();
				return RES_DEAD;
			}
			if (!stopping && waited > 2500 && pid > 0) kill(pid, SIGTERM);
		}
#endif
	}
}

int plat_resident_wait(void)
{
	int r;

	screen_yield(true);
	d_wake_fd = gesture_fd();
	gesture_read();                  /* touches from before the game */
#if defined(PLATFORM_ANDROID)
	if (!plat_resident_lost()) app_left = false;   /* it plays from here */
#endif
	r = diatom_wait();
#if defined(PLATFORM_ANDROID)
	d_gone_away = r == RES_DEAD && dsock < 0 && app_left;
	if (r != RES_PAUSED) d_game = false;
#endif
	d_wake_fd = -1;
	d_stopping = d_ending = false;
	/* RES_DEAD sends the launcher to the one-shot fallback, which must not
	 * run beside the first emulator: a TERM or KILL is a request, and one
	 * still writing its exit save (or already EOF'd, mid-teardown) holds the
	 * card, the GL context and the audio. SIGKILL and give it a second, with
	 * nothing drawn - its presenter dies with it, and the launcher drawing
	 * while it lives is the display wedge. Anything slower is the caller's:
	 * plat_resident_cleared, polled under a notice (plorpos-0spp.29). */
	d_dead = r == RES_DEAD && !d_peer_keep && d_peer_pid > 0;
#if defined(PLATFORM_ANDROID)
	if (d_dead && (d_left || d_save_wait() == -2)) d_dead = false;
	d_left = false;
#endif
	if (d_dead) pw_kill_wait(d_peer_pid, 1000);
#if defined(PLATFORM_RGDS)
	{
		extern bool rgds_game_top, rgds_game_touch;

		if (r != RES_PAUSED) rgds_game_touch = false;   /* a port's hold is Menu again */
		if (r != RES_PAUSED && rgds_game_top) {
			rgds_game_top = false;   /* over: the launcher's panels again */
			/* And a secondary kept dark lit only for the DS game goes dark
			 * again: its levels were applied with the game still on
			 * (plorpos-rgds.27). */
			apply_brightness(cur_bright);
		}
	}
#endif
	screen_yield(false);
#if !defined(PLAT_PIPEWIRE)
	/* A pause hands the input back too, and with it the level: take the
	 * game's now, not at EXIT. Otherwise the jack poll below re-applies this
	 * side's older level the moment the menu opens, and the game resumes at
	 * it - every in-game menu "reset" the volume (h700 2026-10-06; Brick
	 * user report 2026-10-09, measured 63 -> 33, plorpos-7ny.13). */
	if (r == RES_PAUSED) d_apply_levels();
#endif

	/* Input ownership just came back to this process, so anything remembered
	 * about the jack was formed while something else was driving.
	 *
	 * A cable that went in or out DURING the game was seen by Diatom and not
	 * by this side, which leaves jack_was describing a world that is over. The
	 * poll then compares the hardware against that memory, finds them equal,
	 * and returns without re-mapping - so a headphone-window value stays in
	 * the register with the jack out. Measured 2026-09-05: 29, against a
	 * speaker window whose quiet end is 39, which is a working speaker at
	 * almost no volume.
	 *
	 * It is here rather than at the call site because forgetting it is not
	 * optional and a caller cannot be relied on to remember. Diatom does the
	 * same on its side, in diatom_port_level_invalidate. */
	jack_forget();
	mute_forget();
	return r;
}

void plat_request_poweroff(void)
{
	FILE *f = fopen(TORTOS_POWEROFF_FLAG, "w");
	if (f) fclose(f);
}

/* The device file's ladders are the header's extents - platform_brick.c
 * asserts it - so the shared half can use the published ones. */
#define VOL_MAX    PLAT_VOL_MAX
#define BRIGHT_MAX PLAT_BRIGHT_MAX

void plat_screen(bool on)
{
	if (on) apply_brightness(cur_bright);
	else    backlight_off();
}

/* ---- power: sleep and the button. The Brick's, shared unchanged - only
 * plat_sleep() and plat_sleep_supported() are the device file's. */

/* The low-battery safety net (plorpos-gmsm): 5% or under, not charging, for a
 * minute - a game loading can dip the gauge for a moment, and that must not
 * end anything. Left alone, the device ran to the power chip's cutoff: no save
 * of the game, a write to the card cut short, and a cell sitting at empty.
 * NextUI and PakUI do the same as that, so this is plorpOS's own. Read every
 * 5 s: two sysfs files. Awake only; asleep, nothing runs to look.
 *
 * The voltage has to agree for the whole minute (plorpos-lxzb.28). At 5% the
 * cell curves at hand rest at 3.49 to 3.68 V, less 50 mV or more with the
 * device on, and fall fast from there to 3.4 V at 0. So a true 5% is under
 * 3.60 V at once or soon after, and a gauge stuck low is overruled until the
 * cell itself is low. */
#define BATT_OFF_PCT     5
#define BATT_OFF_MV      3600
#define BATT_OFF_HOLD_MS 60000

static bool batt_critical(void)
{
	static unsigned last, low_since;
	static bool primed, crit;
	unsigned now = plat_now_ms();
	int  pct = 100;
	bool charging = false;

	if (primed && now - last < 5000) return crit;
	primed = true;
	last = now;
	if (!plat_battery(&pct, &charging) ||
	    !plat_battery_low(pct, charging, BATT_OFF_PCT, BATT_OFF_MV)) {
		low_since = 0;
		return crit = false;
	}
	if (!low_since) low_since = now ? now : 1;
	if (!crit && now - low_since >= BATT_OFF_HOLD_MS)
		fprintf(stderr, "power: battery %d%%, %d mV -> power off\n", pct, plat_battery_mv());
	return crit = now - low_since >= BATT_OFF_HOLD_MS;
}

/* BEGIN PolyForm-Noncommercial-1.0.0 - NextUI-derived: light sleep, NextUI's PWR_sleep, PLAT_shouldWake, resume_tick and PLAT_isUSBConnected. See NOTICE. */
#ifdef __linux__
/* Blocks up to ms for a POWER event with this value - 1 a press, 0 a
 * release - reading whatever else is queued on the way.
 *
 * Light sleep waits for the RELEASE, as NextUI's PLAT_shouldWake wakes on
 * SDL_KEYUP of POWER: waking on the press would leave its release for the
 * tap dispatcher to read as a fresh tap, and put the device straight back to
 * sleep. plat_sleep's retries look for the PRESS, and its release is drained
 * with the rest when it returns. */
bool power_key_within(int ms, int value)
{
	struct pollfd pfd;
	struct input_event ev;
	bool hit = false;

	if (fd_power < 0) { usleep(ms * 1000); return false; }
	pfd.fd = fd_power;
	pfd.events = POLLIN;
	if (poll(&pfd, 1, ms) <= 0) return false;
	while (read(fd_power, &ev, sizeof ev) == (ssize_t)sizeof ev)
		if (ev.type == EV_KEY && ev.code == KEY_POWER && ev.value == value)
			hit = true;
#if defined(PLATFORM_H700)
		else if (ev.type == EV_KEY && ev.code == LID_OPEN_KEY && ev.value == value)
			hit = true;
#endif
	return hit;
}
#endif

/* The one press either caller could currently be watching - a->in.down every
 * frame from the shelf/menu path, or a level tracked locally from raw evdev
 * once a tick during a game. Only one of those runs at a time, so one timer
 * is enough. 0 means no press is open right now. */
static unsigned pwr_since;

/* When the last light sleep ended - NextUI's pwr.resume_tick. A power press
 * that STARTS within a second of it is the tail of the wake, not a request,
 * and plat_power_tap_or_hold drops it whole (api.c's "ignoring spurious
 * power button press (just resumed)"). 0 until the first sleep. */
static unsigned resume_at;

/* Holding power this long powers off, on every port. The Flip had its own
 * 2 s (plorpos-f1p.55) until the owner found it too long (plorpos-f1p.98). */
#define POWER_HOLD_MS 400u

#if defined(PLATFORM_MIYOO)
/* The Flip (plorpos-f1p.55): a hold powers off; a tap or a closed lid
 * sleeps for FLIP_SLEEP_S and then powers off (no suspend here). */
static int flip_sleep_s = 120;            /* Sleep Poweroff; main.c sets it */
void plat_set_sleep_timeout(int seconds) { if (seconds > 0) flip_sleep_s = seconds; }
static bool flip_lid_sleep = true;        /* Lid Close: sleep / nothing */
void plat_set_lid_sleep(bool on) { flip_lid_sleep = on; }

/* The hall sensor on this hardware reports a closed lid by itself (f1p.61). A
 * closed lid covers the face buttons and the D-pad, so one of those pressed
 * means the lid is open: that is how a false close is told from a real one.
 * Shoulder buttons, Start, Select and Menu are not counted: a bag presses
 * them through a closed lid. */
static bool face_key(int code)
{
	return code == KEY_SPACE || code == KEY_LEFTCTRL || code == KEY_LEFTSHIFT ||
	       code == KEY_LEFTALT || code == KEY_LEFT || code == KEY_RIGHT ||
	       code == KEY_UP || code == KEY_DOWN;
}
static unsigned flip_face_ms;             /* the last such press, 0 never */
static unsigned lid_pending;              /* a close edge waiting out LID_DWELL_MS, 0 none */
static bool     lid_sleep_pending;        /* the sleep about to start came from the lid */
#define LID_DWELL_MS 1000u

void plat_note_key(int code, int value)
{
	if (value == 1 && face_key(code)) {
		unsigned t = plat_now_ms();

		flip_face_ms = t ? t : 1;
	}
}
bool plat_lid_closed(void);               /* platform_miyoo.c: the hall sensor */
static int lid_state = -1;                /* -1 not read yet, 0 open, 1 closed */

/* The hall level, debounced (f1p.61): a change counts only once a second read
 * agrees, so one bad read cannot start or end a sleep. Returns the settled
 * state; the first read is taken as is. */
static int hall_filter(bool c)
{
	static int differ;

	if (lid_state < 0 || c == lid_state) { differ = 0; return c; }
	if (++differ >= 2) { differ = 0; return c; }
	return lid_state;
}

/* True once when the lid goes from open to closed. The first read only sets the
 * baseline, so a unit switched on with the lid shut does not sleep by itself.
 * Rate-limited; every caller of plat_power_tap_or_hold runs it. */
static bool lid_closed_edge(void)
{
	static unsigned next;
	unsigned now = plat_now_ms();
	int s;
	bool edge;

	if ((int)(now - next) < 0) return false;
	next = now + 250;
	s = hall_filter(plat_lid_closed());
	edge = lid_state == 0 && s == 1;
	lid_state = s;
	if (edge) {
		/* Not yet: the lid must stay closed LID_DWELL_MS with no face button or
		 * D-pad pressed. A press in that time says the lid is open (f1p.61), and
		 * lid_state stays closed, so no second edge until the sensor has read
		 * open again. */
		lid_pending = now ? now : 1;
		return false;
	}
	if (!lid_pending) return false;
	if (s == 0) { lid_pending = 0; return false; }                 /* it opened again */
	if (flip_face_ms && (int)(flip_face_ms - lid_pending) >= 0) {
		lid_pending = 0;
		fprintf(stderr, "lid: closed but a button was pressed, ignored\n");
		return false;
	}
	if (now - lid_pending < LID_DWELL_MS) return false;
	lid_pending = 0;
	return flip_lid_sleep;
}

/* One 200 ms slice of the wait in plat_light_sleep: 1 = woken (a power release
 * or the lid opened), -1 = the button was held POWER_HOLD_MS (power off now),
 * 0 = nothing. *down_at is the press time, 0 when not pressed. */
static int flip_wake_wait(unsigned *down_at, bool by_lid)
{
	struct pollfd pfd;
	struct input_event ev;
	int r = 0;
	bool button = false;

	if (fd_power < 0) usleep(200000);
	else {
		pfd.fd = fd_power;
		pfd.events = POLLIN;
		if (poll(&pfd, 1, 200) > 0) {
			while (read(fd_power, &ev, sizeof ev) == (ssize_t)sizeof ev)
				if (ev.type == EV_KEY && ev.code == KEY_POWER) {
					if (ev.value == 1) {
						unsigned t = plat_now_ms();

						*down_at = t ? t : 1;   /* never t|1: that can be ahead of now */
					}
					else if (ev.value == 0) r = 1;
				} else if (by_lid && ev.type == EV_KEY && ev.value == 1 && face_key(ev.code))
					button = true;       /* a closed lid covers these: it is not closed */
		}
	}
	if (button && !r) { fprintf(stderr, "lid sleep: button, wake\n"); return 1; }
	if (*down_at && plat_now_ms() - *down_at >= POWER_HOLD_MS) {
		fprintf(stderr, "power: hold in sleep -> power off\n");
		return -1;
	}
	if (r) return 1;
	{
		int s = hall_filter(plat_lid_closed());

		if (lid_state == 1 && s == 0) { lid_state = 0; fprintf(stderr, "lid: open, wake\n"); return 1; }
		lid_state = s;
	}
	return 0;
}
#endif


/* NextUI's PWR_sleep, whole: PWR_enterSleep, PWR_waitForWake, PWR_exitSleep
 * (api.c:4262-4380), for every way into sleep - a tap, Auto Sleep's idle,
 * the game menu's Sleep row. The CPU stays awake; the screen is off and the
 * sound muted, neither persisted (NextUI's SetRawVolume, not SetVolume - a
 * crash asleep must not boot dark and silent).
 *
 * Left unwoken for PLAT_SUSPEND_AFTER_S it escalates into real suspend,
 * plat_sleep(), and returns once that resumes. Charging, or a computer
 * attached, puts the escalation off a minute at a time instead - suspending
 * on external power hangs this kernel (TortOS-2pv), which is why NextUI
 * never does.
 * Returns false only when escalation found no suspend to go to - unsupported,
 * or every attempt failed - which NextUI answers with PWR_powerOff; the
 * caller does, since powering off is the launcher's (main.c's power_off).
 *
 * What NextUI's enter/exit also do and why none of it is here: the LED
 * sleep profile is the player's LED setup set to breathe, and TortOS keeps
 * every LED off, so it stays off; keymon/batmon/audiomon are NextUI daemons
 * TortOS has no counterpart of; the status-poll frequency drop is automatic,
 * the launcher's loop being blocked right here; audio the launcher owns
 * (the music player) is paused by the caller, main.c's sleep_cycle; the
 * haptic pulse is gated on a setting NextUI ships off and TortOS lacks
 * (TortOS-1v7.1.2.11). */
/* The screen off, for a caller that has work to do before it sleeps and
 * should not make anyone watch it (plorpos-2wl.12). */
void plat_screen_off(void)
{
#ifdef __linux__
	backlight_off();
#endif
}

static unsigned light_wakes;
unsigned plat_wakes(void) { return light_wakes; }

bool plat_light_sleep(unsigned waited_ms)
{
	bool awake = true;
#ifdef __linux__
	int saved_vol = cur_vol;
#if defined(PLATFORM_MIYOO)
	/* No suspend to escalate to (f1p.7): the wait is the 2 minute power-off
	 * timer (f1p.55); plat_sleep() is false, so the caller powers off. */
	int timeout_ms = flip_sleep_s * 1000;
	unsigned flip_down = 0;
	bool by_lid = lid_sleep_pending;      /* this sleep came from the lid */

	lid_sleep_pending = false;
#else
	int timeout_ms = PLAT_SUSPEND_AFTER_S * 1000;
#endif
	unsigned since;
#if !defined(PLATFORM_ANDROID)
	int saving = 0;
#endif

	plat_input_flush();                   /* PAD_reset */
	backlight_off();
#if !defined(PLAT_PIPEWIRE)
	if (mixer_fd >= 0) apply_volume(0);
#endif
	/* Dark first: the SRAM write can take a second or two on a slow card, and
	 * nobody should watch the screen wait for it. Before the sync below. */
	plat_resident_flush(8000);
	sync();

	since = plat_now_ms() - waited_ms;    /* already dark that long */
	for (;;) {
#if !defined(PLATFORM_MIYOO)
		bool charging = false;
#endif

		/* A SIGTERM ends the wait (its poll returns EINTR): a restart or a
		 * shutdown during sleep waited systemd's 90 s for the SIGKILL
		 * (plorpos-3yv.87). The caller sees quit_requested next poll. */
		if (g_terminating) break;
#if defined(PLATFORM_MIYOO)
		{
			int w = flip_wake_wait(&flip_down, by_lid);

			if (w > 0) break;
			if (w < 0) { awake = false; break; }
		}
#else
		if (power_key_within(200, 0)) break;
#endif
#if defined(PLATFORM_ROTATE)
		if (plat_swivel_dark()) break;    /* opened: awake (plorpos-5eq.1) */
#endif
		/* Signed: "a minute from now" makes since run ahead of now. */
		if ((int)(plat_now_ms() - since) < timeout_ms) continue;
#if !defined(PLATFORM_MIYOO)             /* the Flip powers off on a charger too */
		plat_battery(NULL, &charging);
		if (charging || plat_usb_host()) {
			since += 60000;               /* check again in a minute */
			continue;
		}
#endif
#if !defined(PLATFORM_ANDROID)
		/* Not in the middle of a state, for up to 30 s more: a round is 200 ms, and a tap still wakes (plorpos-prsg.5). */
		if (saving++ < 150 && plat_resident_saving()) continue;
#endif
		awake = plat_sleep();
		break;
	}

#if defined(PLATFORM_MIYOO)
	if (awake)    /* going on to power off: stay dark, no flash of the shelf */
#endif
	apply_brightness(cur_bright);
#if !defined(PLAT_PIPEWIRE)
	if (mixer_fd >= 0 && saved_vol >= 0) apply_volume(saved_vol);
#else
	/* Not under PipeWire: on the GKD the WF-C510 came back at 0 after a sleep
	 * in a game (plorpos-gkd.94.18), on the RG DS one that dropped and came
	 * back in the dark (plorpos-lxzb.51). Its volume is a sink's, which WirePlumber
	 * saves - the 0 became a headset's stored level - and the default sink
	 * here can be another than at the mute, a headset gone across the
	 * suspend, so the speaker took the headset's level (plorpos-3yv.76).
	 * Nothing plays to be muted: Muse is paused by sleep_cycle, a game by
	 * its menu, and Diatom has let go of the speaker. */
	(void)saved_vol;
#endif
	sync();
	plat_input_flush();                   /* PAD_reset, and whatever was
	                                       * pressed in the dark */
#else
	(void)waited_ms;
#endif
#if defined(PLATFORM_ROTATE)
	(void)plat_swivel_dark();             /* closed while asleep: not a turn */
#endif
	light_wakes++;
	pwr_since = 0;
	resume_at = plat_now_ms();
	if (!resume_at) resume_at = 1;
	return awake;
}

bool plat_usb_host(void)
{
	static int was = -1;
	glob_t g;
	size_t i;
	bool host = false;

	/* NextUI's PLAT_isUSBConnected (tg5040): the UDC says "configured" once
	 * a host has enumerated the device, which a wall charger never does. */
	if (glob("/sys/class/udc/*/state", 0, NULL, &g) != 0) return false;
	for (i = 0; i < g.gl_pathc && !host; i++) {
		char st[32] = "";
		FILE *f = fopen(g.gl_pathv[i], "r");
		if (!f) continue;
		if (fgets(st, sizeof st, f)) host = !strncmp(st, "configured", 10);
		fclose(f);
	}
	globfree(&g);
	/* Allwinner's UDC driver leaves "configured" standing after the cable is
	 * pulled (plorpos-0spp.73). Its PMIC's online is power at the port,
	 * charging or not. Other chips have no such node: the UDC alone. */
	if (host && supply_offline("/sys/class/power_supply/axp2202-usb")) host = false;
	if (host != was) {
		fprintf(stderr, "power: usb host %s\n", host ? "attached" : "detached");
		was = host;
	}
	return host;
}


pwr_action plat_power_tap_or_hold(bool down)
{
	static bool spurious;             /* this press began just after a wake */
	unsigned now = plat_now_ms();

#if defined(PLATFORM_ANDROID)
	(void)down; (void)spurious; (void)now;
	return PWR_NONE;   /* the button, the timers and an empty battery are Android's */
#endif
	/* Before anything a key does: every screen, the music dark, a child and a
	 * resident game ask here, and each already knows how to power off -
	 * saving the game and resuming it at the next start. */
	if (batt_critical()) return PWR_POWEROFF;

#if defined(PLATFORM_MIYOO)
	/* A closed lid is a tap that needs no release (f1p.55). */
	if (lid_closed_edge()) {
		pwr_since = 0;
		lid_sleep_pending = true;
		fprintf(stderr, "power: lid closed -> sleep\n");
		return PWR_SLEEP;
	}
#endif
	/* NextUI's resume_tick check: a press that starts inside a second of
	 * waking is dropped whole - neither its hold nor its release counts. */
	if (down && !pwr_since && !spurious && resume_at &&
	    now - resume_at < 1000) {
		spurious = true;
		fprintf(stderr, "power: press ignored, %ums after a wake\n",
		        now - resume_at);
	}
	if (spurious) {
		if (!down) spurious = false;
		return PWR_NONE;
	}
	if (down) {
		if (!pwr_since) pwr_since = now ? now : 1;
		if (now - pwr_since >= POWER_HOLD_MS) {
			pwr_since = 0;          /* fire once per press */
			fprintf(stderr, "power: hold -> power off\n");
			return PWR_POWEROFF;
		}
		return PWR_NONE;
	}
	if (!pwr_since) return PWR_NONE;   /* not pressed, nothing just ended */
	/* One line per decision, so an unexpected power-off leaves the press
	 * that caused it in the log (TortOS-1v7.1.2.7: one did, and didn't). */
	fprintf(stderr, "power: tap (%ums)\n", now - pwr_since);
	pwr_since = 0;
	/* Not gated on plat_sleep_supported(): NextUI's tap always enters light
	 * sleep, and suspend support only matters at its escalation. */
	return db_get_int(db_dev(), "power.tap", 1) ? PWR_SLEEP : PWR_POWEROFF;
}
/* END PolyForm-Noncommercial-1.0.0 */


/* The settings indicator: a thin line across the very top on any volume or
 * brightness change, tinted by which of the two it is -- warm for brightness,
 * cyan for volume. Diatom draws its own thin bar in game for the same reason,
 * so the feedback is one thing everywhere instead of a launcher line here and
 * another firmware's pill there; the tint is the part Diatom has to be taught
 * to match. Still no glyph and no number: the color and the button you just
 * pressed agree, and neither needs a label. */
#define OSD_LINE_H     UI_BAR_H
#define OSD_PAD        3    /* half-black scrim above and below */
#define OSD_WINDOW_MS  900  /* visible this long after the last change */

static int    osd_kind = 0; /* 0 none, 1 brightness, 2 volume */
static int    osd_val = 0, osd_max = 1;
static Uint32 osd_shown_at = 0;

void plat_osd_show(int kind, int val, int max)
{
	osd_kind = kind;
	osd_max = max > 0 ? max : 1;
	osd_val = val < 0 ? 0 : (val > osd_max ? osd_max : val);
	osd_shown_at = SDL_GetTicks();
	if (run_own_menu && g_run_pid > 0) {
		static unsigned n;
		FILE *f = fopen(VIDEO_LEVEL ".tmp", "w");

		if (!f) return;
		fprintf(f, "%u %d %d %d\n", ++n, osd_kind, osd_val, osd_max);
		if (fclose(f) == 0) rename(VIDEO_LEVEL ".tmp", VIDEO_LEVEL);
	}
}

/* One past the last tick plat_draw_osd still draws it on, since that test is
 * `>`: asking at exactly the window's end would still find it showing. */
Uint32 plat_osd_until(void)
{
	return osd_kind ? osd_shown_at + OSD_WINDOW_MS + 1 : UINT32_MAX;
}

int plat_volume_get(void)
{
#if defined(PLAT_PIPEWIRE)
	/* A DAC or headset came with a level of its own, at most the arrival cap:
	 * that is the level at once, before a key or a limit is reckoned from the
	 * last output's. Nothing is set: the output is at it (plorpos-lxzb.44). */
	if (sink_new()) {
		int lv = plat_sink_level(), was = cur_vol;

		if (lv < 0) lv = was < PLAT_OUT_CAP ? was : PLAT_OUT_CAP;
		/* It may be long ago, and a cable in since: a game got the headset's limit. */
#ifdef PLATFORM_RGDS
		plat_volume_ceiling(rgds_out_limit());   /* a cable has it also on Speaker, beside a DAC */
#else
		plat_volume_ceiling(aout_limit_level(plat_usb_audio() ? AOUT_USB : plat_headphones_present() ? AOUT_WIRED : AOUT_BT, VOL_MAX));
#endif
		if (lv != was) {
			fprintf(stderr, "audio: new output is at level %d, was %d\n", lv, was);
			cur_vol = lv;
			levels_save();
			plat_osd_show(2, cur_vol, VOL_MAX);
		}
	}
#endif
	return cur_vol;
}
int plat_brightness_get(void) { return cur_bright; }

void plat_draw_osd(SDL_Renderer *r)
{
	if (!osd_kind) return;
	if (SDL_GetTicks() - osd_shown_at > OSD_WINDOW_MS) { osd_kind = 0; return; }
	/* Its going is a change too: one more frame when the window ends. */
	ui_redraw_at(plat_osd_until());

	float pct = (float)osd_val / osd_max;
	if (pct < 0) pct = 0; else if (pct > 1) pct = 1;

	SDL_Color fill = osd_kind == 1 ? UI_OSD_BRIGHT : UI_OSD_VOLUME;
	int W = TORTOS_SCREEN_W;
	SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
	SDL_SetRenderDrawColor(r, 0, 0, 0, 128);                 /* scrim */
	SDL_RenderFillRect(r, &(SDL_Rect){ 0, 0, W, OSD_LINE_H + OSD_PAD * 2 });
	SDL_SetRenderDrawColor(r, 60, 62, 72, 255);              /* faint track */
	SDL_RenderFillRect(r, &(SDL_Rect){ 0, OSD_PAD, W, OSD_LINE_H });
	SDL_SetRenderDrawColor(r, fill.r, fill.g, fill.b, 255);
	SDL_RenderFillRect(r, &(SDL_Rect){ 0, OSD_PAD, (int)(W * pct), OSD_LINE_H });
}

/* The Volume Limiter's ceiling for the output in use (plorpos-bn9.9): a step
 * up stops there, and the OSD shows where it stopped. Set by the launcher. */
static int vol_top = PLAT_VOL_MAX;
void plat_volume_ceiling(int top) { vol_top = clampi(top, 0, VOL_MAX); }

void plat_volume_nudge(int delta)
{
	int v = plat_volume_get();

	if (mixer_fd < 0) return;
	v = clampi((v < 0 ? 0 : v) + delta, 0, VOL_MAX);
	if (delta > 0 && v > vol_top) v = vol_top;
	apply_volume(v);
	levels_save();
	plat_osd_show(2, cur_vol, VOL_MAX);
}

void plat_brightness_nudge(int delta)
{
#ifdef PLATFORM_RGDS
	extern void rgds_brightness_nudge(int delta);
	rgds_brightness_nudge(delta);   /* a panel of two: platform_gkd.c */
	return;
#endif
	if (disp_fd < 0) return;
	apply_brightness(clampi(cur_bright + delta, 0, BRIGHT_MAX));
	levels_save();
	plat_osd_show(1, cur_bright, BRIGHT_MAX);
}

void plat_volume_set_pct(int pct)
{
	if (mixer_fd < 0) return;
	apply_volume(clampi((pct * VOL_MAX + 50) / 100, 0, VOL_MAX));
	levels_save();
}

void plat_brightness_set(int level)
{
	if (disp_fd < 0) return;
	apply_brightness(clampi(level, 0, BRIGHT_MAX));
	levels_save();
}

/* ---- Date & Time ---------------------------------------------------------- */

bool plat_clock_set(time_t t)
{
	struct timeval tv = { .tv_sec = t, .tv_usec = 0 };

	if (settimeofday(&tv, NULL) != 0) {
		fprintf(stderr, "clock: settimeofday: %s\n", strerror(errno));
		return false;
	}
#ifdef __linux__
	/* The hardware clock keeps UTC, as the kernel reads it back at boot
	 * (CONFIG_RTC_HCTOSYS). Without this the time set here would last until
	 * the next power-off - on the Pixel 2, back to whatever the clock held
	 * before, 2018 on one never set. */
	{
		struct tm tm;
		struct rtc_time rt;
		int fd = open("/dev/rtc0", O_WRONLY | O_CLOEXEC);

		if (fd < 0) {
			fprintf(stderr, "clock: no hardware clock: %s\n", strerror(errno));
			return true;
		}
		gmtime_r(&t, &tm);
		memset(&rt, 0, sizeof rt);
		rt.tm_year = tm.tm_year; rt.tm_mon = tm.tm_mon; rt.tm_mday = tm.tm_mday;
		rt.tm_hour = tm.tm_hour; rt.tm_min = tm.tm_min; rt.tm_sec = tm.tm_sec;
		if (ioctl(fd, RTC_SET_TIME, &rt) != 0)
			fprintf(stderr, "clock: hardware clock: %s\n", strerror(errno));
		close(fd);
	}
#endif
	return true;
}

void plat_clock_zone(const char *id)
{
	char path[128];
	int z;

	if (!id || !id[0]) return;
	/* No zone file (the Zero 40's oakMOSS has one, Shanghai's): the zone's
	 * rule instead, or glibc shows UTC (plorpos-5tm.11). Muse and the games
	 * inherit TZ, so they agree. */
	snprintf(path, sizeof path, "/usr/share/zoneinfo/%s", id);
	z = clock_zone_find(id);
	setenv("TZ", access(path, R_OK) != 0 && z >= 0 ? CLOCK_ZONES[z].posix : id, 1);
	tzset();
}

