/* SPDX-License-Identifier: MIT */
/* The video player (plorpos-b94k.2): a program of its own, run by the
 * launcher the way a port is, with a session file as its only argument
 * (session.h). libmpv decodes in software (on TrimUI's
 * Bricks in the video engine: session.h, hw) and draws through its OpenGL render
 * API into a window of the device's own SDL2.
 *
 * On the RG DS it can also play on the second screen, beside the shelf or a
 * game (session.h, second=1): the pad is then theirs, and this has touch.
 *
 * Two threads. The first has the window, the GL context and the pad, and
 * waits on nothing but the screen. The second, `control`, has every other
 * libmpv call, the display, the sound's device and the status file. Between
 * them: a small queue of button presses one way, mpv's wakeup the other.
 *
 * While it runs plat_run (platform.c) has power, sleep, the lid, the levels
 * and Menu held down, as for any port, and freezes this process for them.
 *
 * On Android (github.com/thwonp/plorp-android, native/video) main is a thread of a
 * process of its own, SDL's calls are answered over EGL, MediaCodec decodes,
 * and what freezes this elsewhere holds it: player.h, vp_held. */
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/eventfd.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include <SDL.h>
#include <mpv/client.h>
#include <mpv/render_gl.h>

#include "../abswap.h"
#include "../outgate.h"
#include "../platform.h"
#include "player.h"
#include "session.h"
#ifdef VIDEO_HOST
#include "host.h"
#endif
#ifdef PLATFORM_ANDROID
#define main vp_main
#define _exit vp_exit           /* the process is the app's to end */
#endif

#define OSD_MS      3000
#define TOAST_MS    2000
#define LEVEL_MS    1500       /* the volume and brightness bar, as in a game */
#define REST_MS     1500       /* X and Y: no other press for this long takes the track */
#define OFFER_MS    10000      /* the next episode, as the launcher's own Up Next */
#define GIVE_UP_MS  30000      /* to load, or to come back after a drop */
#define STALE_MS    20000      /* asleep this long: the server's connection is not trusted */
#define QUIET_SEEK_MS 5000     /* a conversion that sends nothing: see quiet() */
#define QUIET_MS    10000
#define NUDGE_MS    8000       /* more than the segments servers make */
#ifndef PLATFORM_ANDROID
#define HUNG_MS     4000       /* one picture in the video engine: 0.01 s, and at most 1 s with a damaged file */
#define HUNG_B_MS   1000
#endif

/* mk/cedardec.c, in the players that have it: since when it is in the engine's library, in ms_now's time; 0 not. */
extern atomic_llong cedar_since __attribute__((weak));
extern atomic_int cedar_given __attribute__((weak));   /* packets it has been given */

static vp_session ses;
static mpv_handle *mpv;
static mpv_render_context *rctx;
static int wake_fd = -1;
static atomic_bool leaving;            /* control -> window: close */
static atomic_int exit_code;
static atomic_int turn;            /* vp_turn; without meaning unless the panel is upright */
static atomic_bool panel_up;
static atomic_int win_w, win_h;
static atomic_int redraws;             /* frames to draw again though mpv has none */
static volatile sig_atomic_t got_term;
static atomic_llong last_beat;         /* the window loop's clock before a freeze */
#ifdef PLATFORM_ANDROID
static atomic_llong last_round;        /* control's: old when mpv does not answer it */
static atomic_bool hard;               /* the picture is MediaCodec's */
#endif

static long long ms_now(void)
{
	struct timespec t;

	clock_gettime(CLOCK_BOOTTIME, &t);         /* counts a suspend */
	return t.tv_sec * 1000LL + t.tv_nsec / 1000000;
}

static void poke(void)
{
	uint64_t one = 1;

	if (write(wake_fd, &one, sizeof one) < 0) { }
}

/* ---- presses, window -> control ---- */

typedef struct { enum { E_PRESS, E_THAW, E_DOWN, E_TOUCH } kind; in_button b; int n; long ms; } vp_event;

static vp_event queue[32];
static int q_in, q_out;
static pthread_mutex_t q_mu = PTHREAD_MUTEX_INITIALIZER;

static void q_put(vp_event e)
{
	pthread_mutex_lock(&q_mu);
	if ((q_in + 1) % 32 != q_out) { queue[q_in] = e; q_in = (q_in + 1) % 32; }
	pthread_mutex_unlock(&q_mu);
	mpv_wakeup(mpv);
}

static bool q_take(vp_event *e)
{
	bool got = false;

	pthread_mutex_lock(&q_mu);
	if (q_in != q_out) { *e = queue[q_out]; q_out = (q_out + 1) % 32; got = true; }
	pthread_mutex_unlock(&q_mu);
	return got;
}

/* ---- control: what is going on ---- */

static struct {
	enum { LOADING, PLAYING, WAITING /* to load again */ } st;
	bool opened;                   /* the file is, since the last load */
	bool played;                   /* a frame has been shown since the start */
	bool paused, stale;
	long at, len;
	long long t_load, t_retry, t_stall, t_lost;
	long lost_at;                  /* where the connection dropped */
	vp_err err;                    /* what mpv's log has said since the load */

	bool seeking;                  /* one is on its way */
	long want, sent;               /* where to; -1 nowhere */
	long long t_seek;
	long quiet_at;                 /* where a conversion sent nothing, see quiet() */
	int quiet_n;                   /* ways round it tried */

	long long bar_until, toast_until;
	char toast[120];
	bool menu, menu_paused;        /* open; it paused the video */
	int menu_sel;
	bool fill;
	double sub_delay;
	long long t_touch;             /* the last button, or what else ended being left alone */

	char alang[64], slang[64];     /* as last chosen */
	bool sub_file;                 /* the session's own subtitle file is the one shown */
	int srv_want[2];               /* chosen of the server's audio and subtitles */
	long long t_take;              /* X or Y chose one: taken then */
	bool swap;                     /* left for another conversion, with those */
	bool next;
	long long t_offer;             /* it has ended, and offers the next episode since then; 0 not */
	bool over;                     /* the last status is written */
	char what[64];                 /* "h264 1280x720", and frames dropped, for the log */
	int64_t drops[2];
	int touches, edges, edge;      /* as in vp_status */
#ifdef PLATFORM_ANDROID
	bool fingers;                  /* a finger was last, not a button */
#endif
} c;

static double pd(const char *name)
{
	double v = NAN;

	mpv_get_property(mpv, name, MPV_FORMAT_DOUBLE, &v);
	return v;
}

static int64_t pi(const char *name, int64_t none)
{
	int64_t v = none;

	return mpv_get_property(mpv, name, MPV_FORMAT_INT64, &v) < 0 ? none : v;
}

static bool pf(const char *name)
{
	int v = 0;

	mpv_get_property(mpv, name, MPV_FORMAT_FLAG, &v);
	return v != 0;
}

static void set(const char *name, const char *v) { mpv_set_property_string(mpv, name, v); }

static void toast(const char *fmt, const char *a)
{
	snprintf(c.toast, sizeof c.toast, fmt, a);
	c.toast_until = ms_now() + TOAST_MS;
}

static void show_bar(void) { c.bar_until = ms_now() + OSD_MS; }

/* A paused picture keeps its bar until B takes it away. */
static bool bar_shown(void) { return c.bar_until > ms_now() || (c.paused && c.bar_until); }

/* The server's tracks (session.h), in place of the file's own: a conversion has
 * only the ones it was asked for with. */
static bool served(bool sub) { return ses.converted && (sub ? ses.nstrack : ses.natrack) > 1; }

static int served_first(bool sub)
{
	const vp_track *t = sub ? ses.strack : ses.atrack;
	int n = sub ? ses.nstrack : ses.natrack;

	for (int i = 0; i < n; i++) if (t[i].on) return i;
	return 0;
}

static int served_new(bool sub)
{
	return served(sub) && c.srv_want[sub] != served_first(sub) ? c.srv_want[sub] + 1 : 0;
}

static void finish(vp_state s, vp_err why)
{
	vp_status st = { s, c.want >= 0 ? c.want : c.at, c.len, NULL, c.next, "", "", false, atomic_load(&turn), 0,
	                 served_new(false), served_new(true), c.swap, c.touches, c.edges, c.edge, false };

	if (c.over) return;
	c.over = true;
	/* A file cut off half way ends too, but where it stopped. */
	if (s == VP_ENDED && c.len > 0 && !vp_cut_short(c.at, c.len)) st.at_ms = c.len;
	if (s == VP_FAILED) { st.why = vp_err_text(why); st.gone = why == VP_E_GONE; st.paused = c.paused; }
	snprintf(st.alang, sizeof st.alang, "%s", c.alang);
	snprintf(st.slang, sizeof st.slang, "%s", c.slang);
	vp_status_write(ses.status, &st);
	/* One line a run, and nothing in it that says what was watched. */
	fprintf(stderr, "video: %s%s%s at %ld s, %s, dropped %lld decoding %lld showing\n",
	        s == VP_FAILED ? "failed: " : s == VP_ENDED ? "ended" : "left",
	        st.why ? st.why : "", c.swap ? " for other tracks" : c.next ? " for the next" : "", st.at_ms / 1000,
	        c.what[0] ? c.what : "no picture", (long long)c.drops[0], (long long)c.drops[1]);
	atomic_store(&exit_code, s == VP_FAILED ? 1 : 0);
	atomic_store(&leaving, true);
	poke();
}

static void load(long at)
{
	const char *cmd[] = { "loadfile", ses.url, "replace", NULL };
	char s[32];

	snprintf(s, sizeof s, "%ld.%03ld", at / 1000, at % 1000);
	/* From the beginning without a seek: in a Jellyfin conversion one to 0 can
	 * open at its second piece, 3 s on. */
	set("start", at > 0 ? s : "none");
	c.st = LOADING;
	c.at = at;
	c.seeking = false;
	c.want = -1;
	c.stale = false;
	c.opened = false;
	c.err = VP_E_NONE;
	c.t_stall = 0;
	c.t_load = ms_now();
	if (mpv_command_async(mpv, 0, cmd) < 0) finish(VP_FAILED, VP_E_FORMAT);
}

/* A server can leave one part of a conversion unanswered. Plex: a part made
 * before, asked for again once the start was asked for (Start Over and back, or
 * a new load, which looks at the first part): all of it comes, and no end; from
 * a part not made yet all is well. Jellyfin: the last part of a run that a seek cut
 * short, until the run of now gets there; only from past it all is well. So a
 * conversion that sends nothing is asked from a little earlier, and if it stops
 * there again, from a little later. By a new load: a seek would wait behind the
 * read that hangs. */
static bool quiet(long long now, long long since, long ms)
{
	long at = c.want >= 0 ? c.want : c.at;

	if (!ses.converted || !c.played || c.quiet_n > 1 || now - since < ms) return false;
	if (!c.seeking || c.want == c.sent) {     /* else to where it was moved meanwhile */
		if (!c.quiet_n) c.quiet_at = at;
		at = vp_seek_clamp(c.quiet_at, c.quiet_n++ ? NUDGE_MS : -NUDGE_MS, c.len);
	}
	load(at);
	return true;
}

/* On after a sleep, or long in a screen of the launcher's. A conversion is
 * made anew, by the launcher: the server may have dropped it by now, and to
 * load it again is what Plex hangs on (quiet). */
static void refresh(long at)
{
	c.at = at;
	c.want = -1;
	if (ses.converted) finish(VP_FAILED, VP_E_GONE);
	else load(at);
}

static bool swap_due(void) { return served_new(false) || served_new(true); }

/* On with the tracks chosen: the launcher asks for a conversion with them. */
static void swap_now(void)
{
	c.swap = true;
	finish(c.paused ? VP_PAUSED : VP_PLAYING, VP_E_NONE);
}

static void set_pause(bool on)
{
	c.paused = on;
	if (!on && swap_due()) { swap_now(); return; }
	set("pause", on ? "yes" : "no");
	show_bar();
	if (!on && c.stale) refresh(c.want >= 0 ? c.want : c.at);
}

/* The stream broke after it had played: from the same place, for a while
 * (watch). */
static void lost(void)
{
	long long now = ms_now();

	/* Its list is not there any more: asking again gets the same answer. */
	if (!c.opened && c.err == VP_E_GONE) { finish(VP_FAILED, VP_E_GONE); return; }
	if (!c.t_lost) { c.t_lost = now; c.lost_at = c.at; }
	c.st = WAITING;
	c.seeking = false;
	if (c.want >= 0) { c.at = c.want; c.want = -1; }
	c.t_retry = now + 2000;
}

/* ---- control: seeking ----
 *
 * To key frames: the decoder has no time to spare for the frames between.
 * One at a time - each may cost a server a new start - and presses made
 * meanwhile move the place it goes to next, which the bar shows at once. */

static void seek_send(void)
{
	char by[32];
	double at = pd("time-pos");
	const char *cmd[] = { "seek", by, "relative+keyframes", NULL };

	if (isnan(at)) at = c.at / 1000.0;
	/* Relative: mpv then lands past the mark going forward and before it
	 * going back, so no press is swallowed by the frame it started on. */
	snprintf(by, sizeof by, "%.3f", c.want / 1000.0 - at);
	c.sent = c.want;
	c.seeking = true;
	c.t_seek = ms_now();
	mpv_command_async(mpv, 0, cmd);
}

static void seek_by(long ms)
{
	if (c.st != PLAYING) return;
	c.want = vp_seek_clamp(c.want >= 0 ? c.want : c.at, ms, c.len);
	show_bar();
	if (c.stale) { refresh(c.want); return; }
	if (!c.seeking) seek_send();
}

static void chapter_by(int d)
{
	int64_t n = pi("chapters", 0), at = pi("chapter", -1);
	char key[48], s[32], *name;

	if (c.st != PLAYING) return;
	if (n < 2) { seek_by(d * 60000L); return; }
	if (c.seeking || c.stale) return;
	/* Back goes to this chapter's start first, unless it is just past it. */
	snprintf(key, sizeof key, "chapter-list/%d/time", (int)(at < 0 ? 0 : at));
	if (d < 0 && at >= 0 && c.at / 1000.0 - pd(key) > 5) d = 0;
	at += d;
	if (at < 0) at = 0;
	if (at >= n) { toast("%s", "Last chapter"); return; }
	snprintf(key, sizeof key, "chapter-list/%d/time", (int)at);
	c.want = c.sent = (long)(pd(key) * 1000);
	c.seeking = true;
	c.t_seek = ms_now();
	snprintf(s, sizeof s, "%d", (int)at);
	mpv_set_property_async(mpv, 0, "chapter", MPV_FORMAT_STRING, &(char *){ s });
	snprintf(key, sizeof key, "chapter-list/%d/title", (int)at);
	name = mpv_get_property_string(mpv, key);
	if (name && name[0]) toast("%s", name);
	else {
		snprintf(s, sizeof s, "Chapter %d of %d", (int)at + 1, (int)n);
		toast("%s", s);
	}
	mpv_free(name);
	show_bar();
}

/* ---- control: tracks ---- */

typedef struct { int64_t id; char lang[32], name[80]; bool on, given; } track;

/* The tracks of one kind ("audio", "sub") as the menu names them. */
static int tracks(const char *type, track *t, int max)
{
	int n = 0, all = (int)pi("track-list/count", 0);
	char key[64];

	for (int i = 0; i < all && n < max; i++) {
		char *ty, *lang, *title, *file;
		const char *known;

#define KEY(f) (snprintf(key, sizeof key, "track-list/%d/" f, i), key)
		ty = mpv_get_property_string(mpv, KEY("type"));
		if (!ty || strcmp(ty, type)) { mpv_free(ty); continue; }
		mpv_free(ty);
		t[n].id = pi(KEY("id"), 0);
		t[n].on = pf(KEY("selected"));
		lang = mpv_get_property_string(mpv, KEY("lang"));
		title = mpv_get_property_string(mpv, KEY("title"));
		file = ses.sub[0] ? mpv_get_property_string(mpv, KEY("external-filename")) : NULL;
#undef KEY
		t[n].given = file && !strcmp(file, ses.sub);
		mpv_free(file);
		snprintf(t[n].lang, sizeof t[n].lang, "%s", lang ? lang : "");
		known = vp_lang_name(lang);
		/* "English", "English (Commentary)", "Commentary", "Track 2" */
		if (known && title && title[0] && strcasecmp(title, known) && strcasecmp(title, lang))
			snprintf(t[n].name, sizeof t[n].name, "%s (%s)", known, title);
		else if (known) snprintf(t[n].name, sizeof t[n].name, "%s", known);
		else if (title && title[0]) snprintf(t[n].name, sizeof t[n].name, "%s", title);
		else if (lang && lang[0]) snprintf(t[n].name, sizeof t[n].name, "%s", lang);
		else snprintf(t[n].name, sizeof t[n].name, "Track %d", n + 1);
		mpv_free(lang);
		mpv_free(title);
		n++;
	}
	return n;
}

static const char *track_now(const char *type, char *out, size_t cap)
{
	track t[32];
	int n = tracks(type, t, 32);

	snprintf(out, cap, "Off");
	for (int i = 0; i < n; i++) if (t[i].on) snprintf(out, cap, "%s", t[i].name);
	return out;
}

/* The session's subtitle file, which every load forgets. */
static void sub_file(void)
{
	const char *cmd[] = { "sub-add", ses.sub, c.sub_file ? "select" : "auto", NULL };

	if (ses.sub[0]) mpv_command_async(mpv, 0, cmd);
}

/* Chosen here, taken once: when the menu closes, or after a rest (`say`). */
static void served_step(bool sub, int d, bool say)
{
	const vp_track *t = sub ? ses.strack : ses.atrack;
	int n = sub ? ses.nstrack : ses.natrack, to = (c.srv_want[sub] + d + n) % n;

	if (c.st != PLAYING) return;
	c.srv_want[sub] = to;
	c.t_take = say && swap_due() ? ms_now() + REST_MS : 0;
	if (say) toast(sub ? "Subtitles: %s" : "Audio: %s", t[to].name);
}

/* The next track (or, d < 0, the one before); subtitles have "off" too. */
static void track_step(bool sub, int d, bool say)
{
	track t[32];
	int n = tracks(sub ? "sub" : "audio", t, 32), at = -1, stops = sub ? n + 1 : n;
	char id[24];

	if (served(sub)) { served_step(sub, d, say); return; }
	if (ses.converted) { toast("%s", sub ? "No subtitles" : "Only one audio track"); return; }
	if (c.st != PLAYING) return;
	if (!n || (!sub && n < 2)) {
		if (say) toast("%s", sub ? "No subtitles" : n ? "Only one audio track" : "No sound in this video");
		return;
	}
	for (int i = 0; i < n; i++) if (t[i].on) at = i;
	if (at < 0) at = sub ? n : 0;               /* n: off */
	at = (at + d + stops) % stops;
	if (at == n) {
		set("sid", "no");
		c.sub_file = false;
		snprintf(c.slang, sizeof c.slang, "off");
		if (say) toast("%s", "Subtitles: Off");
		return;
	}
	snprintf(id, sizeof id, "%lld", (long long)t[at].id);
	if (sub) {
		/* The one face here with kana in it; libass takes one per file. */
		set("sub-font", vp_same_lang(t[at].lang, "ja") ? "Kosugi Maru" : "Lato");
		snprintf(c.slang, sizeof c.slang, "%s", t[at].lang);
		c.sub_file = t[at].given;
	} else snprintf(c.alang, sizeof c.alang, "%s", t[at].lang);
	set(sub ? "sid" : "aid", id);
	if (say) toast(sub ? "Subtitles: %s" : "Audio: %s", t[at].name);
}

/* ---- control: the menu ---- */

typedef enum { M_RESUME, M_AUDIO, M_SUBS, M_DELAY, M_ASPECT, M_TURN, M_NEXT, M_RESTART, M_QUIT } row_id;

static int menu_rows(row_id *r)
{
	bool tr = c.st == PLAYING;
	track t[2];
	int n = 0;

	r[n++] = M_RESUME;
	if (tr && (served(false) || (!ses.converted && tracks("audio", t, 2) > 1))) r[n++] = M_AUDIO;
	if (tr && (served(true) || (!ses.converted && tracks("sub", t, 2) > 0))) {
		r[n++] = M_SUBS;
		if (pi("sid", 0) > 0) r[n++] = M_DELAY;
	}
	r[n++] = M_ASPECT;
	if (atomic_load(&panel_up)) r[n++] = M_TURN;
	if (ses.has_next) r[n++] = M_NEXT;
	r[n++] = M_RESTART;
	r[n++] = M_QUIT;
	return n;
}

static void menu_open(void)
{
	c.menu = true;
	c.menu_sel = 0;
	c.t_take = 0;                      /* when it closes */
	c.menu_paused = !c.paused;
	if (c.menu_paused) { c.paused = true; set("pause", "yes"); }
}

static void menu_close(bool resume)
{
	c.menu = false;
	c.bar_until = 0;
	if (swap_due()) {
		if (resume || c.menu_paused) c.paused = false;
		swap_now();
		return;
	}
	if (resume || c.menu_paused) set_pause(false);
	else show_bar();
}

static void delay_by(int d)
{
	char s[24];

	c.sub_delay = round((c.sub_delay + d * 0.1) * 10) / 10;
	if (fabs(c.sub_delay) > 60) c.sub_delay = copysign(60, c.sub_delay);
	snprintf(s, sizeof s, "%.1f", c.sub_delay);
	set("sub-delay", s);
}

static void menu_press(in_button b, int n)
{
	row_id r[VP_MENU_MAX];
	int count = menu_rows(r), d = b == IN_LEFT ? -1 : 1;

	if (c.menu_sel >= count) c.menu_sel = count - 1;
	switch (b) {
	case IN_UP:   if (!n || c.menu_sel) c.menu_sel = (c.menu_sel + count - 1) % count; return;
	case IN_DOWN: if (!n || c.menu_sel < count - 1) c.menu_sel = (c.menu_sel + 1) % count; return;
	case IN_BACK: case IN_MENU: if (!n) menu_close(false); return;
	case IN_START: if (!n) menu_close(true); return;
	case IN_LEFT: case IN_RIGHT: case IN_ACCEPT: break;
	default: return;
	}
	if (n && r[c.menu_sel] != M_DELAY) return;
	switch (r[c.menu_sel]) {           /* the rows with a value: Left, Right and A */
	case M_AUDIO:  track_step(false, d, false); return;
	case M_SUBS:   track_step(true, d, false); return;
	case M_DELAY:  delay_by(d); return;
	case M_TURN:   atomic_store(&turn, (atomic_load(&turn) + d + VP_TURNS) % VP_TURNS); poke(); return;
	case M_ASPECT: c.fill = !c.fill; set("panscan", c.fill ? "1.0" : "0.0"); return;
	default: break;
	}
	if (b != IN_ACCEPT) return;
	switch (r[c.menu_sel]) {
	case M_RESUME: menu_close(true); break;
	case M_NEXT:   c.next = true; finish(c.paused && !c.menu_paused ? VP_PAUSED : VP_PLAYING, VP_E_NONE); break;
	case M_RESTART:
		c.stale = c.stale || c.st != PLAYING;
		c.at = 0;
		c.want = c.stale ? -1 : 0;     /* not where a seek was going */
		if (!c.stale && !c.seeking) seek_send();
		menu_close(true);
		break;
	default:       finish(VP_PAUSED, VP_E_NONE); break;
	}
}

static void press(in_button b, int n)
{
	if (c.menu) { menu_press(b, n); return; }
	if (n && b != IN_LEFT && b != IN_RIGHT && b != IN_L1 && b != IN_R1) return;   /* held */
	switch (b) {
	case IN_ACCEPT: case IN_START: set_pause(!c.paused); break;
	case IN_BACK:
		if (c.st == PLAYING && bar_shown()) c.bar_until = 0;
		else finish(c.paused ? VP_PAUSED : VP_PLAYING, VP_E_NONE);
		break;
	case IN_LEFT:  seek_by(-vp_seek_step(n)); break;
	case IN_RIGHT: seek_by(vp_seek_step(n)); break;
	case IN_L1:    seek_by(-300000); break;
	case IN_R1:    seek_by(300000); break;
	case IN_UP:    chapter_by(1); break;
	case IN_DOWN:  chapter_by(-1); break;
	case IN_X:     track_step(true, 1, true); break;
	case IN_Y:     track_step(false, 1, true); break;
	case IN_MENU:  menu_open(); break;
	default: break;
	}
}

/* The next episode offered: wanted, or not after all. */
static void offered(bool yes) { c.next = yes; finish(VP_ENDED, VP_E_NONE); }

#ifdef PLATFORM_ANDROID
/* The menu by a finger that came up at `at`, x << 16 | y of the window: a row is
 * pressed, a swipe to a side changes the marked one's value. */
static bool touched_menu(vp_touch t, long at)
{
	row_id r[VP_MENU_MAX];
	vp_osd o = { .w = atomic_load(&win_w), .h = atomic_load(&win_h) };
	int row;

	c.fingers = true;
	if (!c.menu) return false;
	o.menu_n = menu_rows(r);
	switch (t) {
	case VP_T_TAP:
		row = vp_osd_row(&o, (float)(at >> 16), (float)(at & 0xffff));
		if (row == -2) menu_close(false);
		if (row < 0) break;
		c.menu_sel = row;
		menu_press(IN_ACCEPT, 0);
		break;
	case VP_T_LEFT:  menu_press(IN_LEFT, 0); break;
	case VP_T_RIGHT: menu_press(IN_RIGHT, 0); break;
	case VP_T_LEAVE: menu_close(false); break;
	default: break;
	}
	return true;
}
#endif

/* On the second screen, where there is no menu and nothing else to press. */
static void touched(vp_touch t)
{
	if (c.t_offer && (t == VP_T_TAP || t == VP_T_LEAVE)) { offered(false); return; }
	if (c.t_offer && (t == VP_T_LEFT || t == VP_T_RIGHT)) return;
	switch (t) {
	case VP_T_TAP:   set_pause(!c.paused); break;
	case VP_T_LEFT:  seek_by(-vp_seek_step(0)); break;
	case VP_T_RIGHT: seek_by(vp_seek_step(0)); break;
	case VP_T_LEAVE: finish(c.paused ? VP_PAUSED : VP_PLAYING, VP_E_NONE); break;
	case VP_T_TOP: case VP_T_BOTTOM: case VP_T_RIGHT_EDGE: c.edge = t; c.edges++; break;
	case VP_T_NONE:  break;
	}
}

/* ---- control: the sound's device ---- */

#ifndef PLAT_PIPEWIRE
/* In front of libasound's, for mpv: it opens a DAC that was pulled and put back
 * again by itself, and not before that one has its level (outgate.h). */
int snd_pcm_open(void **pcm, const char *name, int stream, int mode);
int snd_pcm_open(void **pcm, const char *name, int stream, int mode)
{
	static int (*real)(void **, const char *, int, int);

	if (!outgate_ok(name)) return -EBUSY;
	if (!real) *(void **)&real = dlsym(RTLD_NEXT, "snd_pcm_open");
	return real ? real(pcm, name, stream, mode) : -ENOSYS;
}
#endif

static struct { char raw[200]; bool named, none, open; int tries; long long t_try; } snd;

#ifndef PLAT_PIPEWIRE
static void sound_to(const char *dev)
{
	char d[200];

	snprintf(d, sizeof d, "alsa/%s", dev[0] ? dev : "default");
	set("audio-device", d);
}
#endif

static void sound_tick(void)
{
	vp_sink k;
	char raw[200];
	bool was_named = snd.named;

#ifdef PLATFORM_ANDROID
	/* After the last answer was acted on: the focus that went is not asked
	 * for again before this is paused. */
	vp_sink_playing(!c.paused);
#endif
	if (!vp_sink_read(&k, raw, sizeof raw)) return;
	if (strcmp(raw, snd.raw)) {
		snprintf(snd.raw, sizeof snd.raw, "%s", raw);
		snd.none = k.none;
		snd.named = k.named;
		snd.open = false;
		snd.tries = 0;
		snd.t_try = 0;
		/* Muse took the sound, or the headset went: paused either way, and
		 * it stays so, as Muse does. */
		if (k.none && c.t_offer) { offered(false); return; }
		if (k.none && !c.paused) { set_pause(true); c.menu_paused = false; }
		else if (was_named && !k.named && !k.none) {
			if (!c.paused || (c.menu && c.menu_paused)) { set_pause(true); c.menu_paused = false; }
			toast("%s", "Headphones disconnected");
		}
#ifndef PLAT_PIPEWIRE
		if (k.none) set("ao", "null");
		else {
			sound_to(k.dev);
			set("ao", "alsa");
		}
#endif
	}
#ifndef PLAT_PIPEWIRE
	/* What is open, said when it is; one that will not open is asked again:
	 * a headset may still be coming up, or its PCM held by the last user.
	 * Seldom after a while: bluealsa logs each try, on the card. A file still
	 * loading has no output at all: no try, and looked at again at once. */
	if (!snd.open && ms_now() >= snd.t_try) {
		char *ao = mpv_get_property_string(mpv, "current-ao");
		bool null = !ao || !strcmp(ao, "null");

		if (null == snd.none) { snd.open = true; vp_sink_now(snd.none ? NULL : snd.raw); }
		else if (ao && !snd.none) mpv_command_string(mpv, "ao-reload");
		snd.t_try = ms_now() + (snd.none ? 0 : !ao ? 100 : ++snd.tries < 10 ? 500 : 10000);
		mpv_free(ao);
	}
#endif
#ifdef PLATFORM_ANDROID
#ifdef PD_DEBUG
	{                                  /* plorp's VideoTest: no device opens */
		static bool was;
		bool off = access(PLAT_TMP "/debug-sound", F_OK) == 0;

		if (off != was) set("ao", off ? "null" : "aaudio");
		if (off && !was) mpv_command_string(mpv, "ao-reload");
		was = off;
	}
#endif
	/* mpv follows a change of route by itself, but tries once: too early, and
	 * it is silent from then on. */
	if (c.st == PLAYING && !c.paused && !snd.none && ms_now() >= snd.t_try) {
		char *ao = mpv_get_property_string(mpv, "current-ao");
		bool null = ao && !strcmp(ao, "null");

		if (null) {
			if (!snd.tries) fprintf(stderr, "video: no sound, asking again\n");
			mpv_command_string(mpv, "ao-reload");
		}
		snd.tries = null ? snd.tries + 1 : 0;
		snd.t_try = ms_now() + (snd.tries < 10 ? 500 : 10000);
		mpv_free(ao);
	}
#endif
}

/* ---- control: the loop ---- */

static void on_log(const mpv_event_log_message *m)
{
	/* Never printed: any line may hold the address. The first that says
	 * something is kept, as a kind of failure. */
	vp_err e = vp_err_from_log(m->text);

#ifdef VIDEO_HOST                          /* never in a device's build */
	if (getenv("VIDEO_LOG")) fprintf(stderr, "[%s] %s", m->prefix, m->text);
#endif
	if (e != VP_E_NONE && (c.err == VP_E_NONE || c.err == VP_E_OPEN)) c.err = e;
}

static void on_end(const mpv_event_end_file *f)
{
	bool remote = vp_remote(ses.url);

	if (f->reason == MPV_END_FILE_REASON_EOF && c.played) {
		if (remote && vp_cut_short(c.at, c.len)) lost();
		else if (ses.second && ses.next[0] && !vp_cut_short(c.at, c.len)) {
			if (c.len > 0) c.at = c.len;
			c.want = -1;
			c.seeking = false;
			c.t_offer = ms_now();
		} else finish(VP_ENDED, VP_E_NONE);
	} else if (f->reason == MPV_END_FILE_REASON_ERROR || f->reason == MPV_END_FILE_REASON_EOF) {
		if (remote && c.played) lost();
		else finish(VP_FAILED, !remote || c.err == VP_E_NONE ||
		            (f->error == MPV_ERROR_UNKNOWN_FORMAT && c.err == VP_E_OPEN)
		            ? VP_E_FORMAT : c.err);
	}
}

#ifdef PLATFORM_ANDROID
/* Whichever decoder it has come to, known with the first picture: 10 bits
 * decoded on the CPU are as ten_bit says; MediaCodec's never leave the GPU. */
static atomic_bool to_eight;
static void hard_or_soft(void)
{
	char *hw = mpv_get_property_string(mpv, "hwdec-current");
	bool soft = !hw || !hw[0] || !strcmp(hw, "no");

	hard = !soft;
	if (soft && atomic_exchange(&to_eight, false)) set("vf", "format=yuv420p");
	if (!strstr(c.what, "ware")) {
		size_t n = strlen(c.what);

		snprintf(c.what + n, sizeof c.what - n, soft ? " software" : " hardware");
	}
	vp_frame_rate(pd("container-fps"));
	mpv_free(hw);
}

/* MediaCodec failed or was given up, and mpv decodes on the CPU by itself, but
 * from the next key frame on: the packets before it are gone. Told so it goes
 * back to the place. */
static void now_soft(void)
{
	char *hw = mpv_get_property_string(mpv, "hwdec-current");
	size_t n = strlen(c.what);

	if (hw && !strcmp(hw, "no")) {
		hard = false;
		set("hwdec", "no");
		snprintf(c.what + n, sizeof c.what - n, ", then software");
		toast("%s", "Hardware decoding failed: it may stutter now");
	}
	mpv_free(hw);
}
#endif

static void on_restart(void)
{
	double at = pd("time-pos");

	c.st = PLAYING;
	if (!c.played) {
		char *codec = mpv_get_property_string(mpv, "video-format");

		if (codec) snprintf(c.what, sizeof c.what, "%s %dx%d", codec, (int)pi("width", 0), (int)pi("height", 0));
		mpv_free(codec);
		c.played = true;
		if (!c.bar_until) show_bar();
		if (ses.notice[0]) toast("%s", ses.notice);
	}
	if (!isnan(at)) c.at = (long)(at * 1000);
	c.t_stall = 0;
#ifdef PLATFORM_ANDROID
	hard_or_soft();
#endif
	if (c.seeking && c.want != c.sent) { seek_send(); return; }
	c.seeking = false;
	c.want = -1;
}

/* A clock moved on by the time asleep - to now at most: it may have been
 * started since, before the thaw was heard of. */
static void slept(long long *t, long asleep)
{
	long long now = ms_now();

	if (*t) *t = *t + asleep < now ? *t + asleep : now;
}

static void on_thaw(long asleep)
{
	/* Slept, or a screen of the launcher's was up: paused at the place, with
	 * the bar to say so. Drawn a few times, as that screen may have drawn
	 * over every buffer. Nothing plays by itself after it. */
	if (c.t_offer) { offered(false); return; }
	if (vp_remote(ses.url) && asleep > STALE_MS) c.stale = true;
	/* Time asleep is not time waited. */
	slept(&c.t_load, asleep);
	slept(&c.t_seek, asleep);
	slept(&c.t_stall, asleep);
	slept(&c.t_lost, asleep);
	c.t_touch = ms_now();
	if (c.menu) c.menu_paused = false;
	c.t_take = 0;                      /* when it plays on */
	if (!c.paused) set_pause(true);
	show_bar();
	atomic_store(&redraws, 4);
	poke();
}

/* The clocks: position, loads and stalls that take too long. `now` is from
 * before the thaw was looked for: a freeze since then does not count. */
static void thin_out(void);
static bool thin_wanted;               /* lighten() */

#ifndef PLATFORM_ANDROID                           /* now_soft, there */
/* The video engine did not take it, or gave up: what software needs then. mpv is
 * in software by itself. Told so, it opens the decoder again and seeks to the
 * place, for the packets the engine had are gone: not where it never had any,
 * as with VP9, or 10 bits, which plays on as it began. */
static void in_software(void)
{
	char *by = mpv_get_property_string(mpv, "hwdec-current");

	if (by && !strcmp(by, "no")) {
		fprintf(stderr, "video: not in the video engine\n");
		ses.hw = false;
		if (thin_wanted || (&cedar_given && atomic_load(&cedar_given))) set("hwdec", "no");
		if (thin_wanted) thin_out();
	}
	mpv_free(by);
}
#endif

static void watch(long long now)
{
	double at = pd("time-pos"), len = pd("duration");
	bool stalled;

	if (!isnan(len) && len > 0) c.len = (long)(len * 1000);
	if (c.st == WAITING) {
		if (now - c.t_lost > GIVE_UP_MS) finish(VP_FAILED, VP_E_LOST);
		else if (now >= c.t_retry) load(c.at);
		return;
	}
	if (c.st == LOADING) {
		if (c.opened && quiet(now, c.t_load, QUIET_MS)) return;
		if (now - (c.t_lost ? c.t_lost : c.t_load) > GIVE_UP_MS)
			finish(VP_FAILED, c.played ? VP_E_LOST : vp_remote(ses.url) ? VP_E_OPEN : VP_E_FORMAT);
		return;
	}
#ifdef PLATFORM_ANDROID
	if (hard) now_soft();
#else
	if (ses.hw) in_software();
#endif
	if (!isnan(at) && !c.seeking) c.at = (long)(at * 1000);
	c.drops[0] = pi("decoder-frame-drop-count", 0);
	c.drops[1] = pi("frame-drop-count", 0);
	/* Back for good only once away from where it dropped, either way: a server
	 * that cuts off at one place must not be asked for it for ever. */
	if (c.t_lost && labs(c.at - c.lost_at) > 10000) c.t_lost = 0;
	if (c.quiet_n && labs(c.at - c.quiet_at) > NUDGE_MS + 4000) c.quiet_n = 0;
	stalled = pf("paused-for-cache") || c.seeking;
	if (!stalled) c.t_stall = 0;
	else if (!c.t_stall) c.t_stall = now;
	else if (c.seeking ? quiet(now, c.t_seek, QUIET_SEEK_MS) : quiet(now, c.t_stall, c.quiet_n ? QUIET_SEEK_MS : QUIET_MS)) return;
	else if (now - c.t_stall > GIVE_UP_MS) {
		if (vp_remote(ses.url)) finish(VP_FAILED, VP_E_LOST);
		else { c.seeking = false; c.want = -1; }
	}
}

static const char *busy_text(void)
{
	long long now = ms_now();

	if (c.t_lost && c.st != PLAYING) return "Reconnecting";
	if (c.st != PLAYING) return "Loading";
	/* Not for a seek or a hiccup that is over before it can be read. */
	if (c.t_stall && now - c.t_stall > 600) return now - c.t_stall > 6000 ? "Waiting for the server" : "Buffering";
	return NULL;
}

static bool sub_is_text(void)
{
	char *k = mpv_get_property_string(mpv, "current-tracks/sub/codec");
	bool text = k && (!strcmp(k, "subrip") || !strcmp(k, "webvtt") || !strcmp(k, "mov_text") || !strcmp(k, "text"));

	mpv_free(k);
	return text;
}

static void overlay(int id, const char *text, int rx, int ry);

static void draw(void)
{
	static char last[24000], text[24000];
	static int last_w, last_h;
	static int sub_pos = 100;
	vp_osd o = { 0 };
	row_id r[VP_MENU_MAX];
	int ux, uy;

	o.w = atomic_load(&win_w);
	o.h = atomic_load(&win_h);
	if (o.w < 1 || o.h < 1) return;
	o.bar = bar_shown() || c.st == LOADING || c.st == WAITING;
	o.paused = c.paused;
	o.busy = busy_text();
	o.title = ses.title;
	o.subtitle = ses.subtitle;
	o.at_ms = c.want >= 0 ? c.want : c.at;
	o.len_ms = c.len;
	if (c.toast_until > ms_now()) o.toast = c.toast;
	else if (ses.second && o.bar) o.toast = c.paused ? "Tap: Play   Swipe: 10 s   Swipe down: Close"
	                                               : "Tap: Pause   Swipe: 10 s   Swipe down: Close";
#ifdef PLATFORM_ANDROID
	else if (c.fingers && o.bar && !c.menu) o.toast = o.w * 3 < o.h * 4 ? "Swipe down: Close   From a side: Menu"
	                                     : "Swipe: 10 s   Swipe down: Close   From a side: Menu";
#endif
	if (c.menu) {
		static const char *const names[] = { "Resume", "Audio", "Subtitles", "Subtitle Delay",
		                                     "Aspect", "Rotate", "Next Episode", "Start Over", "Quit" };
		static const char *const turns[VP_TURNS] = { "Off", "Left", "Right" };

		o.menu_n = menu_rows(r);
		if (c.menu_sel >= o.menu_n) c.menu_sel = o.menu_n - 1;
		o.menu_sel = c.menu_sel;
		for (int i = 0; i < o.menu_n; i++) {
			o.menu[i].label = names[r[i]];
			if (r[i] == M_AUDIO || r[i] == M_SUBS) {
				bool sub = r[i] == M_SUBS;

				if (served(sub)) snprintf(o.menu[i].value, sizeof o.menu[i].value, "%s",
				                          (sub ? ses.strack : ses.atrack)[c.srv_want[sub]].name);
				else track_now(sub ? "sub" : "audio", o.menu[i].value, sizeof o.menu[i].value);
			}
			if (r[i] == M_DELAY) snprintf(o.menu[i].value, sizeof o.menu[i].value, "%+.1f s",
			                              c.sub_delay == 0 ? 0.0 : c.sub_delay);
			if (r[i] == M_ASPECT) snprintf(o.menu[i].value, sizeof o.menu[i].value, "%s",
			                               c.fill ? "Fill" : "Fit");
			if (r[i] == M_TURN) snprintf(o.menu[i].value, sizeof o.menu[i].value, "%s",
			                             turns[atomic_load(&turn)]);
		}
	}
	if (c.t_offer) {
		long long left = c.t_offer + OFFER_MS - ms_now();

		o.bar = false;
		o.busy = NULL;
		o.title = "Up Next";
		o.toast = "Tap: Cancel";
		o.menu_n = 2;
		o.menu_sel = -1;
		o.menu[0].label = ses.next;
		o.menu[1].label = "Plays in";
		snprintf(o.menu[1].value, sizeof o.menu[1].value, "%d s", left > 0 ? (int)((left + 999) / 1000) : 0);
	}
	/* Subtitles stand clear of the bar while it is up, and on an upright panel
	 * right under the picture: those that are text, as the others have their
	 * place in it. */
	{
		int pos = o.h > o.w && sub_is_text() ? vp_sub_pos(o.h, (int)pi("osd-dimensions/mb", 0)) : 100;
		int most = !o.bar || o.menu_n ? 100 : o.h > o.w ? 83 : 74;
		char v[16];

		if (pos > most) pos = most;
		if (pos != sub_pos) {
			sub_pos = pos;
			snprintf(v, sizeof v, "%d", pos);
			set("sub-pos", v);
		}
	}
	vp_osd_draw(&o, text, sizeof text);
	if (o.w != last_w || o.h != last_h)
		/* mpv sizes subtitles by the height, which a portrait panel has more of. */
		set("sub-scale", o.h > o.w ? "0.75" : "1.0");
	if (!strcmp(text, last) && o.w == last_w && o.h == last_h) return;
	strcpy(last, text);
	last_w = o.w;
	last_h = o.h;
	vp_osd_size(o.w, o.h, &ux, &uy);
	overlay(1, text, ux, uy);
}

static void overlay(int id, const char *text, int rx, int ry)
{
	char *keys[] = { "name", "id", "format", "data", "res_x", "res_y" };
	mpv_node v[6] = {
		{ .u.string = "osd-overlay", .format = MPV_FORMAT_STRING },
		{ .u.int64 = id, .format = MPV_FORMAT_INT64 },
		{ .u.string = text[0] ? "ass-events" : "none", .format = MPV_FORMAT_STRING },
		{ .u.string = (char *)text, .format = MPV_FORMAT_STRING },
		{ .u.int64 = rx, .format = MPV_FORMAT_INT64 },
		{ .u.int64 = ry, .format = MPV_FORMAT_INT64 },
	};
	mpv_node_list l = { 6, v, keys };
	mpv_node cmd = { .u.list = &l, .format = MPV_FORMAT_NODE_MAP };

	mpv_command_node_async(mpv, 0, &cmd);
}

/* The bar of a level key the launcher took (vp_level_read), on an overlay of
 * its own: nothing is drawn, and nothing asked of mpv, while it is not up. */
static void level_tick(void)
{
	static unsigned seen;
	static long long until;
	static int drawn_w, drawn_h;
	static vp_level l;
	vp_level now;
	char text[1024];
	int w = atomic_load(&win_w), h = atomic_load(&win_h);
	bool changed = vp_level_read(&now) && now.n != seen;

	if (changed) {
		l = now;
		seen = now.n;
		until = ms_now() + LEVEL_MS;
	}
	if (until && ms_now() >= until) {
		until = 0;
		overlay(2, "", 0, 0);
	}
	if (until && w > 0 && h > 0 && (changed || w != drawn_w || h != drawn_h)) {
		vp_osd_level(w, h, &l, text, sizeof text);
		overlay(2, text, w, h);
		drawn_w = w;
		drawn_h = h;
	}
}

static bool sixty;                     /* lighten(): above 720 lines at 50 or 60 fps */

static void say(void)
{
	static vp_status last = { .state = -1 };
	static long long next;
	vp_status s = { c.t_offer ? VP_ENDED : c.st != PLAYING ? VP_LOADING : c.paused ? VP_PAUSED : VP_PLAYING,
	                c.want >= 0 ? c.want : c.at, c.len, NULL, false, "", "", false, atomic_load(&turn), 0,
	                served_new(false), served_new(true), false, c.touches, c.edges, c.edge, false };

	if (!c.paused || !c.t_touch) c.t_touch = ms_now();
	s.idle_ms = (long)(ms_now() - c.t_touch);
	s.fast = sixty && ses.hw && s.state == VP_PLAYING;
	snprintf(s.alang, sizeof s.alang, "%s", c.alang);
	snprintf(s.slang, sizeof s.slang, "%s", c.slang);
	if (ms_now() < next && s.state == last.state && !strcmp(s.alang, last.alang) &&
	    !strcmp(s.slang, last.slang) && s.touches == last.touches && s.edges == last.edges && s.fast == last.fast) return;
	vp_status_write(ses.status, &s);
	last = s;
	next = ms_now() + 1000;
}

static void lighten(void);

static void *control(void *arg)
{
	long long next = 0;

	(void)arg;
	c.want = -1;
	c.len = ses.dur_ms;
	snprintf(c.alang, sizeof c.alang, "%s", ses.alang);
	snprintf(c.slang, sizeof c.slang, "%s", ses.slang);
	c.sub_file = ses.sub_on;
	for (int sub = 0; sub < 2; sub++) c.srv_want[sub] = served_first(sub);
	if (ses.paused) { c.paused = true; set("pause", "yes"); }
	c.at = ses.start_ms;
	if (c.len && c.at > c.len - 5000) c.at = 0;
	if (!vp_remote(ses.url) && access(ses.url, R_OK) != 0) { finish(VP_FAILED, VP_E_FILE); return NULL; }
	/* Frames for "Loading" before there is a picture. Only now: it needs the
	 * render context, which main has made since mpv started. */
	set("force-window", "immediate");
	mpv_hook_add(mpv, 0, "on_preloaded", 0);
	load(c.at);
	while (!c.over) {
#ifdef PLATFORM_ANDROID
		mpv_event *e = mpv_wait_event(mpv, vp_held() ? 0.25 : 0.05);
#else
		mpv_event *e = mpv_wait_event(mpv, 0.05);
#endif
		vp_event ev;
		long long now;
		bool awake;

#ifdef PLATFORM_ANDROID
		atomic_store(&last_round, ms_now());
#endif
		switch (e->event_id) {
		case MPV_EVENT_LOG_MESSAGE: on_log(e->data); break;
		case MPV_EVENT_HOOK:                  /* on_preloaded, the only one */
			lighten();
			mpv_hook_continue(mpv, ((mpv_event_hook *)e->data)->id);
			break;
		case MPV_EVENT_FILE_LOADED: c.opened = true; sub_file(); break;
		case MPV_EVENT_PLAYBACK_RESTART: on_restart(); break;
		case MPV_EVENT_END_FILE: on_end(e->data); break;
		case MPV_EVENT_SHUTDOWN: got_term = 1; break;
		default: break;
		}
		if (got_term) finish(c.t_offer ? VP_ENDED : c.paused ? VP_PAUSED : VP_PLAYING, VP_E_NONE);
		/* This thread can be the first to run after a freeze. The window's has
		 * queued the thaw once its clock moves again; till then no wait is
		 * judged, or the time asleep would count as waited. */
		now = ms_now();
		awake = now - atomic_load(&last_beat) < 500;
		while (!c.over && q_take(&ev)) {
			if (ev.kind == E_THAW) on_thaw(ev.ms);
			else if (ev.kind == E_DOWN) { c.t_touch = ms_now(); c.touches++; }
#ifdef PLATFORM_ANDROID
			else if (ev.kind == E_TOUCH && touched_menu((vp_touch)ev.n, ev.ms)) { }
#endif
			else if (ev.kind == E_TOUCH) touched((vp_touch)ev.n);
			else {
				c.t_touch = ms_now();
#ifdef PLATFORM_ANDROID
				c.fingers = false;
#endif
				press(atomic_load(&panel_up) ? vp_turned(ev.b, atomic_load(&turn)) : ev.b, ev.n);
			}
		}
		if (c.over) break;
		if (awake && c.t_take && now >= c.t_take) { swap_now(); break; }
		if (awake && c.t_offer && now - c.t_offer >= OFFER_MS) { offered(true); break; }
		if (awake && !c.t_offer && now >= next) { next = now + 100; watch(now); }
		if (c.over) break;
		sound_tick();
		draw();
		level_tick();
		say();
	}
	return NULL;
}

/* ---- the window ---- */

static void on_update(void *ctx) { (void)ctx; poke(); }
static void on_term(int s) { (void)s; got_term = 1; }
/* The way out took too long (a server that does not answer): the status is
 * written and the picture gone, so nothing is lost by leaving now. */
static void on_alarm(int s) { (void)s; _exit(atomic_load(&exit_code)); }

static void *gl_proc(void *ctx, const char *name) { (void)ctx; return SDL_GL_GetProcAddress(name); }

static void die(const char *what, const char *why)
{
	vp_status s = { .state = VP_FAILED, .at_ms = ses.start_ms, .len_ms = ses.dur_ms,
	                .why = "The video player couldn't start.", .turn = ses.turn };

	fprintf(stderr, "video: %s: %s\n", what, why);
	snprintf(s.alang, sizeof s.alang, "%s", ses.alang);
	snprintf(s.slang, sizeof s.slang, "%s", ses.slang);
	vp_status_write(ses.status, &s);
	_exit(1);
}

static void opt(const char *k, const char *v)
{
	int rc = mpv_set_option_string(mpv, k, v);

	if (rc < 0) die(k, mpv_error_string(rc));
}

/* libass loads a whole folder of fonts, and the card's lie among much else:
 * a folder of links to the ones this needs. */
#define FONT_DIR PLAT_TMP "/plorpos-video-fonts"
static void fonts(void)
{
	static const char *const names[] = { "menu.ttf", "head.ttf", "lato.ttf", "jp.ttf" };
	char dir[512], from[560], to[sizeof FONT_DIR + 16], *slash;
	const char *env = getenv("VIDEO_FONTS");
	ssize_t n = readlink("/proc/self/exe", dir, sizeof dir - 1);

	dir[n > 0 ? n : 0] = '\0';
	if ((slash = strrchr(dir, '/'))) *slash = '\0';
	if (env) snprintf(dir, sizeof dir, "%s", env);
	mkdir(FONT_DIR, 0755);
	for (size_t i = 0; i < sizeof names / sizeof names[0]; i++) {
		snprintf(from, sizeof from, "%s/%s", dir, names[i]);
		snprintf(to, sizeof to, FONT_DIR "/%s", names[i]);
		unlink(to);
		if (symlink(from, to) != 0) fprintf(stderr, "video: %s: %s\n", to, strerror(errno));
	}
}

static void mpv_setup(void)
{
	/* A server's drop is waited out inside FFmpeg first: each part is asked
	 * for again after 0, 1 and 3 s, and one part up to eight times. */
	static const char retry[] = "reconnect=1,reconnect_streamed=1,reconnect_on_network_error=1,reconnect_delay_max=4";
	char s[200];

	if (!(mpv = mpv_create())) die("mpv", "no memory");
	opt("config", "no");
	opt("terminal", "no");
	opt("input-default-bindings", "no");
	opt("input-vo-keyboard", "no");
	opt("vo", "libmpv");
#ifdef PLATFORM_ANDROID
	opt("hwdec", ses.soft ? "no" : "mediacodec");      /* and what that cannot, on the CPU */
#else
	/* mk/cedardec.c. What it refuses or fails with mpv decodes in software: in_software. */
	opt("hwdec", ses.hw ? "cedar-copy" : "no");
#endif
	opt("profile", "fast");
	opt("idle", "yes");
	opt("audio-display", "no");
	opt("osd-level", "0");
	/* A start in the middle: to the frame for a stream, which is loaded again
	 * after a sleep and must not jump back a whole segment, and is small
	 * enough to decode the way there quickly. A file on the card may be
	 * 1080p: it starts at the key frame before. */
	opt("hr-seek", vp_remote(ses.url) ? "absolute" : "no");
	opt("demuxer-max-bytes", "32MiB");
	opt("demuxer-max-back-bytes", "8MiB");
	opt("cache-pause-wait", "2");
	/* With subtitles on, Matroska is read from 10 s earlier at each seek and
	 * track change, for a line that began before: that is seconds of waiting
	 * over Wi-Fi. */
	if (vp_remote(ses.url)) opt("demuxer-mkv-subtitle-preroll", "no");

	opt("sub-font-provider", "none");
	opt("sub-fonts-dir", FONT_DIR);
	opt("sub-font", "Lato");
	opt("sub-font-size", "46");
	/* libass keeps up to 128 MB of drawn text, which is too much to spend on
	 * the 1 GB devices. */
	opt("sub-bitmap-max-size", "24");
	opt("sub-glyph-limit", "2000");
	opt("sub-auto", "exact");          /* Film.srt and Film.en.srt beside Film.mkv */
	opt("osd-font-provider", "none");
	opt("osd-fonts-dir", FONT_DIR);
	opt("osd-font", "Kosugi Maru");    /* for what the display's own faces lack */

	opt("user-agent", "plorpOS");
	opt("network-timeout", "20");
	opt("tls-verify", "yes");
	if (ses.ca[0]) opt("tls-ca-file", ses.ca);
	if (ses.proxy[0]) opt("http-proxy", ses.proxy);
	opt("stream-lavf-o", retry);
	snprintf(s, sizeof s, "%s,seg_max_retry=8", retry);
	opt("demuxer-lavf-o", s);

	opt("audio-channels", "stereo");
	opt("gapless-audio", "no");             /* a device that went is left at once, not drained */
	opt("audio-fallback-to-null", "yes");   /* no sound to be had: the picture still plays */
#ifdef VIDEO_HOST
	opt("ao", getenv("VIDEO_AO") ? getenv("VIDEO_AO") : "null");
#elif defined(PLATFORM_ANDROID)
	opt("ao", "aaudio");
#else
	opt("ao", "alsa");
#endif
#ifndef PLATFORM_ANDROID
	snprintf(s, sizeof s, "alsa/%s", ses.sink[0] ? ses.sink : "default");
	opt("audio-device", s);
#endif
	if (ses.alang[0]) opt("alang", ses.alang);
	if (!strcmp(ses.slang, "off")) opt("sid", "no");
	else if (ses.slang[0]) {
		opt("slang", ses.slang);
		if (vp_same_lang(ses.slang, "ja")) opt("sub-font", "Kosugi Maru");
	}

#ifdef VIDEO_HOST
	mpv_request_log_messages(mpv, getenv("VIDEO_LOG") ? getenv("VIDEO_LOG") : "warn");
#else
	mpv_request_log_messages(mpv, "warn");  /* for on_log alone */
#endif
	if (mpv_initialize(mpv) < 0) die("mpv", "would not start");
}

/* H.264 over 720 lines at 50 or 60 frames is more than four A53 cores decode
 * (plorpos-b94k, 2026-12-21, Brick Pro: 11 fps of 60). So:
 *  - with B-frames, those nothing else needs are left out, never two in a row:
 *    30 to 40 pictures a second, each at its own time (mk/mpv-thin.patch);
 *  - no deblocking but in key frames: next to nothing to see on a small panel
 *    (SSIM 0.996 of the full picture), and what lets a file without B-frames
 *    - a phone's, a game capture's - keep all its 60, up to 13 Mbit/s: over
 *    that every second one is shown (20 Mbit/s: 47 a second, unevenly, or 30);
 *  - eight pictures decoded ahead (25 MB), for the scenes that take longer;
 *  - pictures handed to the PowerVR through a buffer: a third less work. Not to
 *    the H700's Mali: 79 % of the CPU for 65, and five times the drops.
 * The RG DS's four A55s need the same (2026-12-22): 20 uneven pictures a second
 * without it and 36 with, or 42 and all 60 without B-frames.
 * The Brick is at its limit in the busy scenes once it is warm (63 C: 1.6 GHz
 * of 2.0): 24 pictures ahead (75 MB) and the drawing thread, the process's
 * first, before the decoders: none lost in five runs, not 101 (2026-12-22).
 * Asked before the decoder starts; anything lighter is left as it was.
 * The Bricks' video engine has time to spare for all of it, but not for every
 * picture by itself: of the above it needs the last two. */
#if (defined(PLATFORM_H700) && !defined(PLATFORM_ROTATE)) || defined(PLATFORM_BRICK) || defined(PLATFORM_OAKMOSS) || defined(PLATFORM_RGDS)
#define FOUR_A53 1
#else
#define FOUR_A53 0
#endif
static void thin_out(void)
{
	set("vd-lavc-thin", pd("file-size") * 8 / pd("duration") > 13e6 ? "half" : "yes");
	set("vd-lavc-skiploopfilter", "nonkey");
}

static void lighten(void)
{
	for (int i = 0, n = (int)pi("track-list/count", 0); FOUR_A53 && i < n; i++) {
		char key[64], *type, *codec;
		bool h264, hevc;

#define KEY(f) (snprintf(key, sizeof key, "track-list/%d/" f, i), key)
		type = mpv_get_property_string(mpv, KEY("type"));
		codec = mpv_get_property_string(mpv, KEY("codec"));
		h264 = type && codec && !strcmp(type, "video") && !strcmp(codec, "h264");
		hevc = type && codec && !strcmp(type, "video") && !strcmp(codec, "hevc");
		mpv_free(type);
		mpv_free(codec);
		if (!(h264 || (hevc && ses.hw)) || !(pd(KEY("demux-fps")) > 31)) continue;
		if (pi(KEY("demux-h"), 0) <= 736 && pi(KEY("demux-w"), 0) <= 1296) continue;
#undef KEY
		thin_wanted = h264;
		sixty = true;
		if (h264 && !ses.hw) thin_out();
		set("vd-queue-enable", "yes");
#ifdef PLATFORM_BRICK
		set("vd-queue-max-samples", "24");
		set("vd-queue-max-bytes", "160MiB");
		setpriority(PRIO_PROCESS, (id_t)getpid(), -15);
#else
		set("vd-queue-max-samples", "8");
		set("vd-queue-max-bytes", "64MiB");
#endif
#ifndef PLATFORM_H700
		set("opengl-pbo", "yes");
#endif
		return;
	}
}

/* 10-bit video is made 8-bit on the CPU where the GPU is the worse way:
 *  - no 16-bit textures (GL_EXT_texture_norm16): mpv then hands the shader
 *    integers, which the H700's Mali-G31 draws black, with page faults in the
 *    kernel log and every counter looking fine;
 *  - PowerVR (the A133P) has them and draws right, but drops one frame in
 *    twenty at 720p where the converted picture drops one in two hundred.
 * 8-bit video goes through the filter untouched. */
static void ten_bit(void)
{
	const char *(*get)(unsigned) = (const char *(*)(unsigned))SDL_GL_GetProcAddress("glGetString");
	const char *gpu = get ? get(0x1F01 /* GL_RENDERER */) : NULL;
	bool norm16 = SDL_GL_ExtensionSupported("GL_EXT_texture_norm16");

	if (norm16 && !(gpu && strstr(gpu, "PowerVR"))) return;
#ifdef PLATFORM_ANDROID
	atomic_store(&to_eight, true);
#else
	set("vf", "format=yuv420p");
#endif
}

static SDL_Window *window(SDL_GLContext *gc)
{
	SDL_DisplayMode m;

	if (SDL_GetDesktopDisplayMode(0, &m) != 0) die("display", SDL_GetError());
#ifdef VIDEO_HOST
	host_size(&m.w, &m.h);
#endif
	for (int es = 3; es >= 2; es--) {
		SDL_Window *w;

		SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
		SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, es);
		SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
		SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
		SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 0);
		SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 0);
		/* The name must not be the launcher's or Diatom's: the RG DS's sway
		 * places a child's window by not being one of those. On the second
		 * screen it is one that code leaves alone, "plorpOS" first, and sway
		 * makes it fullscreen: SDL would ask for a panel of its own choice
		 * (platform_gkd.c, rgds_beside_place). */
		w = SDL_CreateWindow(ses.second ? "plorpOS Video" : "Video", 0, 0, m.w, m.h, SDL_WINDOW_OPENGL | SDL_WINDOW_SHOWN
#ifndef VIDEO_HOST
		                     | (ses.second ? 0 : SDL_WINDOW_FULLSCREEN_DESKTOP)
#endif
		                     );
		if (w && (*gc = SDL_GL_CreateContext(w))) return w;
		if (w) SDL_DestroyWindow(w);
	}
	die("window", SDL_GetError());
	return NULL;
}

/* The buttons that repeat while held, and since when they are. */
static void pad(in_state *st)
{
	static const in_button held[] = { IN_LEFT, IN_RIGHT, IN_UP, IN_DOWN, IN_L1, IN_R1 };
	static struct { long long next; int n; } rep[6];
	long long now = ms_now();

	plat_pad_poll(st);
	for (int b = 0; b < IN_POWER; b++)
		if (st->pressed[b]) q_put((vp_event){ E_PRESS, (in_button)b, 0, 0 });
	for (int i = 0; i < 6; i++) {
		if (st->pressed[held[i]] || !st->down[held[i]]) { rep[i].next = now + 400; rep[i].n = 0; continue; }
		if (now < rep[i].next) continue;
		q_put((vp_event){ E_PRESS, held[i], ++rep[i].n, 0 });
		rep[i].next = now + (held[i] == IN_L1 || held[i] == IN_R1 ? 400 : 150);
	}
}

/* One finger at a time; the others do nothing. */
static vp_finger fing;
static void finger(const SDL_TouchFingerEvent *e, Uint32 type)
{
	static SDL_FingerID id;
	int w = atomic_load(&win_w), h = atomic_load(&win_h);
	float x = e->x * w, y = e->y * h;
	vp_touch t;

	if (type == SDL_FINGERDOWN) {
		/* Alone on the panel, whatever became of the last one's end. */
		if (fing.down && SDL_GetNumTouchFingers(e->touchId) > 1) return;
		id = e->fingerId;
		vp_finger_down(&fing, x, y, w, h);
		q_put((vp_event){ E_DOWN, IN_NONE, 0, 0 });
		return;
	}
	if (e->fingerId != id) return;
	t = type == SDL_FINGERUP ? vp_finger_up(&fing, x, y, w, h) : vp_finger_move(&fing, x, y);
	if (t != VP_T_NONE) q_put((vp_event){ E_TOUCH, IN_NONE, (int)t, 0 });
}

#ifdef PLATFORM_ANDROID
static atomic_llong t_press, t_back;   /* a press, and one to leave, that control has not come round to since; 0 none */

static void pointer(void)
{
	static bool was;
	int w = atomic_load(&win_w), h = atomic_load(&win_h), is;
	float x, y;
	vp_touch t = VP_T_NONE;

	is = vp_pointer(&x, &y);
	x *= w;
	y *= h;
	if (is == 1 && !was) {
		vp_finger_down(&fing, x, y, w, h);
		q_put((vp_event){ E_DOWN, IN_NONE, 0, 0 });
	} else if (is == 1) t = vp_finger_move(&fing, x, y);
	else if (was && !is) t = vp_finger_up(&fing, x, y, w, h);
	was = is == 1;
	if (t == VP_T_NONE) return;
	q_put((vp_event){ E_TOUCH, IN_NONE, (int)t, (long)x << 16 | (long)y });
	atomic_store(&t_press, ms_now());
	if (t == VP_T_LEAVE && !atomic_load(&t_back)) atomic_store(&t_back, ms_now());
}
#endif

#ifdef PLATFORM_ANDROID
#define SLOW_MS     1000       /* a call into MediaCodec: a few ms, 0.3 s to open it */
#define DEAF_MS     1500       /* mpv, to B or Quit */
#define HUNG_MS     6000       /* MediaCodec: pd_video.c gives it up after 3 s, where it can */
#define DEAD_MS     30000      /* mpv, for whatever else */

/* control waits for mpv, and mpv for MediaCodec (or the sound). The window's
 * loop gives MediaCodec its pictures back, and waits for it too. While one of
 * them hangs no press is acted on: a thread of its own sees to that. */
static void watch_control(long long now, bool held, bool slept)
{
	static long long awake;
	long long beat = atomic_load(&last_beat), round = atomic_load(&last_round), dec = vp_decoder_since();
	vp_status s = { .state = c.st != PLAYING ? VP_LOADING : c.paused ? VP_PAUSED : VP_PLAYING,
	                .at_ms = c.want >= 0 ? c.want : c.at, .len_ms = c.len, .turn = atomic_load(&turn) };
	int rc = 0;

	if (held || slept) awake = now;
	if (round > beat) round = beat;            /* the slower of the two */
	if (held || atomic_load(&t_press) < round) atomic_store(&t_press, 0);
	if ((held && !got_term) || atomic_load(&t_back) < round) atomic_store(&t_back, 0);
	/* The window's loop does not come to read the pad. */
	if (!atomic_load(&t_back) && (got_term || (!held && now - beat > 500 && vp_leave_asked()))) atomic_store(&t_back, now);
	if (dec && (atomic_load(&t_press) || atomic_load(&t_back)) && now - dec > SLOW_MS) vp_decoder_drop();
	if (!dec && hard) dec = beat;
	if (atomic_load(&t_back) && now - atomic_load(&t_back) > DEAF_MS) s.why = "left";
	else if (dec && now - (dec > awake ? dec : awake) > HUNG_MS) { s.why = "MediaCodec hangs"; rc = ses.soft ? 1 : VP_X_HUNG; }
	else if (now - (round > awake ? round : awake) > DEAD_MS) { s.why = "nothing answers"; rc = 1; }
	if (!s.why) return;
	fprintf(stderr, "video: %s at %ld s, without an answer from mpv for %lld ms\n", s.why, s.at_ms / 1000, now - round);
	s.why = NULL;
	if (rc == 1) { s.state = VP_FAILED; s.why = "The player stopped answering."; }
	snprintf(s.alang, sizeof s.alang, "%s", c.alang);
	snprintf(s.slang, sizeof s.slang, "%s", c.slang);
	vp_status_write(ses.status, &s);
	_exit(rc);
}

static void *watcher(void *unused)
{
	long long was = ms_now(), now;

	(void)unused;
	for (; !atomic_load(&leaving); was = now) {
		usleep(50000);
		now = ms_now();
		if (!atomic_load(&leaving)) watch_control(now, vp_held(), now - was > 500);
	}
	alarm(2);                          /* the window's loop may hang before it comes to its own */
	return NULL;
}
#endif

/* The screen is the launcher's from here: more than one's worth in the eventfd
 * it gave us (plat_run, CHLD_OFF_SCREEN). */
static void off_screen(void)
{
	const char *fd = getenv("PLORPOS_OFF_SCREEN_FD");
	uint64_t n = 1ull << 32;

	if (fd && write(atoi(fd), &n, sizeof n) < 0) { }
}

/* mpv waits up to 0.2 s for a frame it handed over to be shown, and the render
 * context does not go before that: about one way out in four was that much
 * longer. So the picture is turned off first, and what still comes is taken. */
static void picture_off(void)
{
	char *no = "no";
	int skip = 1;
	mpv_render_param none[] = { { MPV_RENDER_PARAM_SKIP_RENDERING, &skip }, { 0 } };
	long long t0 = ms_now();

	set("force-window", "no");         /* or a black one takes its place */
	if (mpv_set_property_async(mpv, 0, "vid", MPV_FORMAT_STRING, &no) < 0) return;
	while (ms_now() - t0 < 300) {
		struct pollfd p = { .fd = wake_fd, .events = POLLIN };
		uint64_t v;
		mpv_event *e;

		while ((e = mpv_wait_event(mpv, 0))->event_id != MPV_EVENT_NONE)
			if (e->event_id == MPV_EVENT_SET_PROPERTY_REPLY) return;
		if (mpv_render_context_update(rctx) & MPV_RENDER_UPDATE_FRAME) {
			mpv_render_context_render(rctx, none);
			mpv_render_context_report_swap(rctx);
		}
		poll(&p, 1, 2);
		if (read(wake_fd, &v, sizeof v) < 0) { }
	}
}

#ifndef PLATFORM_ANDROID                           /* watch_control, there */
/* A video engine that does not come back holds up its decoder's thread, and with
 * it everything that asks mpv for something: `control`, so all the buttons. No
 * thread can be got out of there, so the process goes, and the launcher starts
 * another without the engine. `awake`: since the last freeze or sleep, which may
 * have come in the middle of a picture. */
static void watch_engine(long long now, long long awake, bool back)
{
	long long t = &cedar_since ? atomic_load(&cedar_since) : 0;
	bool left = back || got_term;

	if (!t) return;
	if (t < awake) t = awake;
	if (now - t < (left ? HUNG_B_MS : HUNG_MS)) return;
	fprintf(stderr, "video: the video engine hangs\n");
	vp_sink_forget();
	_exit(left ? VP_X_HUNG_LEFT : VP_X_HUNG);
}
#endif

int main(int argc, char **argv)
{
	struct sigaction sa = { .sa_handler = on_term };
	sigset_t cont;
	mpv_opengl_init_params gi = { .get_proc_address = gl_proc };
	mpv_render_param rp[] = { { MPV_RENDER_PARAM_API_TYPE, MPV_RENDER_API_TYPE_OPENGL },
	                          { MPV_RENDER_PARAM_OPENGL_INIT_PARAMS, &gi }, { 0 } };
	const char *turned = getenv("SDL_PANEL_CCW"), *pre = getenv("LD_PRELOAD");
	in_state st = { 0 };
	SDL_GLContext gc;
	SDL_Window *w;
	pthread_t th;
	vp_turn shown;
	int rc;
#ifdef PLATFORM_ANDROID
	bool held = false;
	long long held_at = 0;
#else
	long long awake = 0;
	bool back = false;                 /* B, while the engine had a picture */
#endif

	if (argc != 2) { fprintf(stderr, "usage: plorpos-video SESSION\n"); return 1; }
#ifndef PLATFORM_ANDROID                           /* the service sees to it */
	/* A launcher that crashed is started again, and must not find this one
	 * with the screen and the sound. The signal follows the thread that
	 * forked: the launcher's main one (run_alone). */
	prctl(PR_SET_PDEATHSIG, SIGTERM);
	if (getppid() == 1) return 1;              /* gone before that */
#endif
	/* The RG28XX's panel stands on its side: a program that draws with GL
	 * itself is turned by glrot.so, as its ports are (pm-run.sh). */
	if (turned && !strcmp(turned, "90") && !(pre && strstr(pre, "glrot"))) {
		char v[512];

		snprintf(v, sizeof v, "libglrot.so%s%s", pre ? ":" : "", pre ? pre : "");
		setenv("LD_PRELOAD", v, 1);
		execv("/proc/self/exe", argv);
	}
	setenv("MALI_WAYLAND_AFBC", "0", 0);       /* as the launcher's own window */
	if (!vp_session_read(argv[1], &ses)) die("session", "unreadable");
	ab_swap_set(ses.abswap);
	atomic_store(&turn, ses.turn);

	wake_fd = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
	sigaction(SIGTERM, &sa, NULL);
	sigaction(SIGINT, &sa, NULL);
	sigaction(SIGHUP, &sa, NULL);
	sa.sa_handler = on_alarm;
	sigaction(SIGALRM, &sa, NULL);
	signal(SIGPIPE, SIG_IGN);
	/* Before there are other threads, which take this over: a handler would run
	 * in any of them, and the window's could go on for a while not knowing that
	 * it had been frozen. Blocked, it is there to be found at once. */
	sigemptyset(&cont);
	sigaddset(&cont, SIGCONT);
	sigprocmask(SIG_BLOCK, &cont, NULL);

#ifdef PLATFORM_ANDROID
	c.at = ses.start_ms;
	c.want = -1;
	atomic_store(&last_beat, ms_now());
	atomic_store(&last_round, ms_now());
	if (pthread_create(&th, NULL, watcher, NULL) != 0) die("thread", strerror(errno));
	pthread_detach(th);
#endif
	fonts();
	mpv_setup();                       /* before SDL: it wants the C locale */
	SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1");
	SDL_SetHint(SDL_HINT_VIDEO_ALLOW_SCREENSAVER, "0");
	if (SDL_Init(SDL_INIT_VIDEO) != 0) die("SDL", SDL_GetError());
	w = window(&gc);
	SDL_ShowCursor(SDL_DISABLE);
	SDL_GL_SetSwapInterval(1);
	if (!ses.second && !plat_pad_init()) fprintf(stderr, "video: no pad\n");
	plat_input_flush();                /* the press that started this */
	if ((rc = mpv_render_context_create(&rctx, mpv, rp)) < 0) die("render", mpv_error_string(rc));
	ten_bit();
	mpv_render_context_set_update_callback(rctx, on_update, NULL);
	{
		int ww, wh;

		SDL_GL_GetDrawableSize(w, &ww, &wh);
		shown = wh > ww ? ses.turn : VP_UPRIGHT;
		atomic_store(&panel_up, wh > ww);
		atomic_store(&win_w, shown ? wh : ww);
		atomic_store(&win_h, shown ? ww : wh);
	}
	atomic_store(&last_beat, ms_now());
#ifdef PLATFORM_ANDROID
	atomic_store(&last_round, ms_now());
#endif
	if (pthread_create(&th, NULL, control, NULL) != 0) die("thread", strerror(errno));

	while (!atomic_load(&leaving)) {
		struct pollfd p = { .fd = wake_fd, .events = POLLIN };
		SDL_Event e;
		uint64_t v;
		int ww, wh, flip = 1, block = 0;
		vp_turn way;
		long long now;
		bool frame;

#ifdef PLATFORM_ANDROID
		poll(&p, 1, held ? 100 : 15);
#else
		poll(&p, 1, 15);
#endif
		if (read(wake_fd, &v, sizeof v) < 0) { }
		now = ms_now();                    /* first: frozen after this, it stays an old one */
#ifdef PLATFORM_ANDROID
		/* Paused at once when it is to hold, and told how long it was after. */
		if (vp_held() != held) {
			held = !held;
			if (held) held_at = now;
			memset(&st, 0, sizeof st);
			plat_input_flush();
			q_put((vp_event){ E_THAW, IN_NONE, 0, (long)(now - held_at) });
		}
#else
		if (sigtimedwait(&cont, NULL, &(struct timespec){ 0 }) == SIGCONT) {
			now = ms_now();
			memset(&st, 0, sizeof st);
			plat_input_flush();        /* what was pressed was not for this */
			fing.down = false;
			q_put((vp_event){ E_THAW, IN_NONE, 0, (long)(now - atomic_load(&last_beat)) });
		}
		if (now - atomic_load(&last_beat) > 500) awake = now;
#endif
		atomic_store(&last_beat, now);
		while (SDL_PollEvent(&e)) {
			if (e.type == SDL_QUIT) { got_term = 1; mpv_wakeup(mpv); }
#ifdef PLATFORM_ANDROID
			if (e.type == SDL_WINDOWEVENT) atomic_store(&redraws, 2);
#endif
			if (ses.second && (e.type == SDL_FINGERDOWN || e.type == SDL_FINGERMOTION || e.type == SDL_FINGERUP))
				finger(&e.tfinger, e.type);
		}
#ifdef PLATFORM_ANDROID
		if (!held) {
			pointer();
			pad(&st);
			for (int b = 0; b < IN_POWER; b++) if (st.pressed[b]) atomic_store(&t_press, now);
			if (st.pressed[IN_BACK] && !atomic_load(&t_back)) atomic_store(&t_back, now);
		}
		if (held) continue;                /* nobody sees it, and a frame may never be taken */
#else
		if (!ses.second) pad(&st);
		if (ses.hw) {
			back = &cedar_since && atomic_load(&cedar_since) && (back || st.pressed[IN_BACK]);
			watch_engine(now, awake, back);
		}
#endif
		/* Asked every time: under sway the window gets its size later. */
		SDL_GL_GetDrawableSize(w, &ww, &wh);
		atomic_store(&panel_up, wh > ww);
		way = wh > ww ? atomic_load(&turn) : VP_UPRIGHT;
		if (way != shown || (way ? wh : ww) != atomic_load(&win_w) || (way ? ww : wh) != atomic_load(&win_h)) {
			shown = way;
			atomic_store(&win_w, way ? wh : ww);
			atomic_store(&win_h, way ? ww : wh);
			atomic_store(&redraws, 2);
		}
		frame = mpv_render_context_update(rctx) & MPV_RENDER_UPDATE_FRAME;
		if (!frame && atomic_load(&redraws) <= 0) {
#ifdef VIDEO_HOST
			host_idle(ww, wh);
#endif
			continue;
		}
		if (!frame) atomic_fetch_sub(&redraws, 1);
		mpv_opengl_fbo fbo = { .fbo = 0, .w = ww, .h = wh };
		mpv_render_param dp[] = { { MPV_RENDER_PARAM_OPENGL_FBO, &fbo }, { MPV_RENDER_PARAM_FLIP_Y, &flip },
		                          { MPV_RENDER_PARAM_BLOCK_FOR_TARGET_TIME, &block }, { 0 } };
		if (way) fbo = (mpv_opengl_fbo){ .fbo = (int)vp_turn_begin(wh, ww), .w = wh, .h = ww };
		mpv_render_context_render(rctx, dp);
		if (way) vp_turn_end(ww, wh, way);
#ifdef VIDEO_HOST
		host_frame(ww, wh);
#endif
		SDL_GL_SwapWindow(w);
		mpv_render_context_report_swap(rctx);
	}

	alarm(2);
	pthread_join(th, NULL);
	picture_off();
	mpv_render_context_free(rctx);
	SDL_GL_DeleteContext(gc);
	SDL_DestroyWindow(w);
	if (!c.swap) off_screen();         /* it comes again: the launcher's list is not shown between */
	set("ao", "null");                 /* the sound's device is free for Muse; 0.24 s on the H700 */
	vp_sink_forget();
	SDL_Quit();
	mpv_terminate_destroy(mpv);
	return atomic_load(&exit_code);
}
