/* SPDX-License-Identifier: MIT */
/* See musec.h. The protocol is src/muse/muse.c's. */
#include "plat_tmp.h"
#include "musec.h"

#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include "muselib.h"
#include "musequeue.h"
#include "platproc.h"
#include "tailscale.h"
#if defined(PLATFORM_ANDROID)
#include "pd_bridge.h"
#endif
#include "replace.h"

#define MUSE_SOCK PLAT_TMP "/muse.sock"
#if defined(PLATFORM_ANDROID)
#define PLACE_FILE PLAT_TMP "/muse.place"    /* src/muse/queue_android.h */
static void place_take(void);
static void sleep_found(const char *line);
#endif

static char    g_bin[256], g_root[256];
static int     g_fd = -1;
static char    g_in[4096];
static size_t  g_have;
static unsigned g_spawned_ms;
static int     g_spawned;

/* Covers the daemon has answered about and nobody has taken yet. A handful:
 * they are asked for one screen at a time, and one dropped here is asked for
 * again by a caller whose answer never came - see musec_cover_ask. */
#define COVER_RING 8
static struct { char base[LIB_PATH * 2], file[LIB_PATH * 2 + 8]; } g_cov[COVER_RING];
static int     g_cov_head, g_cov_n;
/* The one year answer not taken yet: they are asked for one at a time. */
static char    g_year_path[LIB_PATH * 2];
static int     g_year;
static bool    g_year_have;
static bool g_lyr_have, g_lyr_ok;    /* see musec_lyrics_ask */

/* Who folders are by, answered and not yet taken, the same way. */
#define ARTIST_RING 8
static struct { char dir[LIB_PATH * 2], name[256]; } g_art[ARTIST_RING];
static int     g_art_head, g_art_n;

static char  **g_q;                 /* the queue, relative paths, ours */
static int     g_qn;
static unsigned g_queue_generation;
static muq     g_order;             /* which of them plays when: the mode */
static muq_mode g_mode = MUQ_IN_ORDER;
static int     g_pending;           /* a PLAY waiting for the connection */
static bool    g_advanced;          /* the next track is asked for; see event() */
static int     g_skips;             /* consecutive tracks that would not open */
static char    g_artist[128], g_album[128];
static mu_now  g_now;
/* The track just asked for has no title on show until the daemon's META says
 * the file's own tag (plorpos-974): the file's name would flash first. If META
 * has none, or the file never opens, this name stands in. */
static char    g_title_wait[96];
static bool    g_book;              /* the queue is a book: in order, always */
/* Playback Settings > ReplayGain (plorpos-rhfw): 0 Off, 1 Track, 2 Album.
 * Music only: a book or a podcast is never sent it. */
static int     g_rg;
static const char *const RG_NAME[] = { "off", "track", "album" };
/* The Equalizer profile for the output in use (plorpos-3rzo), "" none. */
static char    g_eq[256], g_eq_pre[16];
/* Gapless (plorpos-lit6): the next track as NEXT last told the daemon, "" none,
 * and the queue entry it stands for. Music on the card - a server's track
 * too once it is downloaded or pre-fetched (plorpos-4xu6); a stream or a book
 * plays on as before, END then PLAY. g_quiet: the daemon already moved on, so
 * play_current only follows. */
static char    g_next_said[LIB_PATH * 2 + 8];
static bool    g_gapless = true;     /* Audio Settings > Gapless Playback */
static char    g_next_for[LIB_PATH * 2 + 8];
static bool    g_quiet;
static bool  (*g_on_card)(const char *rel, char *out, size_t n);
/* ReplayGain from the server's loudness (plorpos-rhfw.1): the figures for a
 * server's track, sent with its PLAY or NEXT (rgf=), or in an RG once they
 * arrive - g_gain_wait is the queue entry still waiting on them, "" none. */
static int   (*g_gain)(const char *rel, char *out, size_t n);
static int     g_gain_wait = -1;
static unsigned g_gain_since;
static double  g_start_at;          /* where the first PLAY of a queue starts */
static bool    g_ran_out;           /* see musec_take_ran_out */
static bool    g_end_cut;           /* see musec_end_cut */
static double  g_speed = 1.0;       /* see musec_set_speed */
/* The playing file's chapters, from the daemon's CHAPTER lines. */
#define MAX_CHAPTERS 256
static double  g_ch_at[MAX_CHAPTERS];
static char    g_ch_title[MAX_CHAPTERS][96];
static int     g_nch;
/* A seek on its way: where to, and when it was asked for. See seek_to. */
static bool    g_seeking;
static double  g_seek_to;
static unsigned g_seek_ms;

/* The output, which Muse holds for its whole life and has to be HANDED a
 * headset: see musec_sink in musec.h. */
static char     g_sink_sent[128];   /* what it was last asked for, "" unknown */
static char     g_sink_said[128];   /* what it last reported, "" not yet */
static unsigned g_sink_ms;          /* when the ask went */
static bool     g_sink_waiting;     /* asked, and no answer yet */
static bool     g_asked;            /* PLAY or RESUME sent, not yet answered */
/* A resume the launcher holds until it has asked a server where the book is
 * (plorpos-9rf.9): shown as playing, sent once musec_resume_release says. */
static bool   (*g_resume_hold)(const char *rel);
static bool     g_held;
/* Play on a stopped queue, asked first (musec_on_play_stopped): true when
 * the launcher played something else instead - a finished book from its
 * beginning (plorpos-5tm.18). */
static bool   (*g_play_stopped)(void);
static bool     g_restored;         /* the queue came from the card and has not played */
static char     g_orphan[LIB_PATH * 2 + 8]; /* what Muse plays, outside that queue (adopt) */
/* See musec_set_remote. g_len_fixed: the length the resolver gave, which a
 * stream's META (a transcode says 0) must not take away. */
static bool  (*g_resolve)(const char *rel, musec_remote *out);
static bool  (*g_failed)(const char *rel);
static bool  (*g_online)(void);     /* musec_set_online */
static int     g_net_fail;          /* musec_take_net_fail */
static bool    g_auto_rewind;       /* musec_set_auto_rewind */
static time_t  g_paused_at;         /* when it went to paused, by the wall clock; 0 unknown */
static int     g_retried = -1;      /* the queue entry tried again after an ERROR */
static bool  (*g_owns)(const char *daemon_path, const char *rel);
static double  g_len_fixed;
static bool    g_wait_remote;      /* a resolve said wait: PLAY again on each poll */
static unsigned g_wait_ms;
static bool     g_probed;           /* the one look for a Muse already running */
static unsigned g_pause_until;    /* musec_pause held until then, 0 none */
static void   (*g_before_heard)(void);
static void   (*g_on_arrive)(const char *sink);
static void   (*g_on_state)(mu_state st);
/* A named sink that fell back to the codec is asked for again, twice, 2.5 s
 * apart: the usual cause is the game still letting go of a DAC (Busy), and
 * the sound then sat on the speaker for good (plorpos-7wu.6). */
static char     g_want[128];
static int      g_retries;
static unsigned g_pause_sent;       /* a toggle sent PAUSE at this time; the daemon has not said so yet */
static bool     g_fell_back;        /* its last answer was the codec, not the sink asked for */
static unsigned g_retry_at;

/* A DAC or a headset: what btvol_set can set, and what needs the arrival cap. */
static bool sink_named(const char *s)
{
	return !strncmp(s, "plughw:CARD=", 12) || !strncmp(s, "dacvol:CARD=", 12) ||
	       !strncmp(s, "bt_", 3);
}

static void seek_to(double t);

void musec_init(const char *muse_bin, const char *root)
{
	snprintf(g_bin, sizeof g_bin, "%s", muse_bin);
	snprintf(g_root, sizeof g_root, "%s", root);
}

#if defined(PLATFORM_ANDROID)
static int  g_start_pos = -1;       /* the queue's place g_start_at is for, -1 any */
static bool g_placed;               /* paused by Muse's place file, with no Muse */
static void start_here(double at)
{
	g_start_at = at;
	g_start_pos = g_order.order ? g_order.pos : -1;
}
#endif

/* `why` is logged when a live connection ends: it is when "Muse vanished"
 * happened, which on 2026-09-25 could only be inferred afterwards - #42. */
static void drop(const char *why, int err)
{
	if (g_fd >= 0) {
		fprintf(stderr, "muse: connection lost: %s%s%s (state %s, sink %s)\n", why,
		        err ? ", " : "", err ? strerror(err) : "",
		        g_now.state == MU_PLAYING ? "playing" : g_now.state == MU_PAUSED ? "paused" : "stopped",
		        g_sink_said[0] ? g_sink_said : "?");
		close(g_fd);
	}
	g_fd = -1;
	g_have = 0;
#if defined(PLATFORM_ANDROID)
	/* The service ends after a while paused: play starts at this place. */
	if (g_now.state == MU_PAUSED || g_now.state == MU_PLAYING) start_here(g_now.at);
	g_placed = false;
#endif
	if (g_now.state != MU_OFF) g_now.state = MU_OFF;
	/* A new connection may be a new daemon, so its output is not known
	 * until it says; its READY announcement does. */
	g_sink_sent[0] = g_sink_said[0] = '\0';
	g_sink_waiting = g_asked = false;
}

static void sendf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void sendf(const char *fmt, ...)
{
	char line[2600];   /* a Plex transcode URL is ~1 KB (plorpos-1lw) */
	va_list ap;
	int n;

	if (g_fd < 0) return;
	va_start(ap, fmt);
	n = vsnprintf(line, sizeof line - 1, fmt, ap);
	va_end(ap);
	/* Not sent at all rather than sent cut short: a PLAY cut short plays a
	 * file nobody asked for, and a COVER cut short writes a picture under a
	 * name nobody will look for. Nothing the launcher builds is this long -
	 * two paths of LIB_PATH each - so this is a guard, not a case. */
	if (n < 0 || n > (int)sizeof line - 2) {
		fprintf(stderr, "muse: a line too long to send\n");
		return;
	}
	line[n++] = '\n';
	if (send(g_fd, line, (size_t)n, MSG_NOSIGNAL | MSG_DONTWAIT) < 0 &&
	    errno != EAGAIN)
		drop("send failed", errno);      /* it went away; the next poll starts it */
}

/* Connected, or on the way. The daemon is started at most once every two
 * seconds, so a Muse that cannot start does not become a fork a frame. */
/* A Muse that is already running, or nothing: never starts one. */
static int connect_only(void)
{
	struct sockaddr_un sa = { .sun_family = AF_UNIX };
	int fd;

	snprintf(sa.sun_path, sizeof sa.sun_path, "%s", MUSE_SOCK);
	/* Non-blocking by fcntl rather than SOCK_NONBLOCK, which is Linux's: the
	 * host build compiles this too, and a Unix-socket connect either answers
	 * at once or fails at once either way. */
	fd = socket(AF_UNIX, SOCK_STREAM, 0);
	if (fd >= 0) fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) | O_NONBLOCK);
	if (fd >= 0 && connect(fd, (struct sockaddr *)&sa, sizeof sa) == 0) {
		g_fd = fd;
		g_have = 0;
		if (g_now.state == MU_OFF) g_now.state = MU_STOPPED;
		/* Muse may have been playing all along - it outlives a launcher
		 * that restarts or crashes. Ask, rather than read it as stopped
		 * until its next event: a native PICO-8 started meanwhile was not
		 * quieted (plorpos-2ru). A Muse just started answers "stopped". */
		sendf("STATUS");
		return 1;
	}
	if (fd >= 0) close(fd);
	return 0;
}

/* Connected, or Muse started on the way there. */
static int connected(void)
{
	if (g_fd >= 0 || connect_only()) return 1;
	if (!g_bin[0]) return 0;
	if (!g_spawned || plat_now_ms() - g_spawned_ms > 2000) {
#if defined(PLATFORM_ANDROID)
		pd_muse_service_start();     /* its socket follows */
#else
		char *argv[] = { g_bin, NULL };

		plat_spawn_detached(argv, NULL, NULL);
#endif
		g_spawned = 1;
		g_spawned_ms = plat_now_ms();
		fprintf(stderr, "muse: started %s\n", g_bin);
	}
	return 0;
}

static void play_current(void);
static void next_say(void);

/* Set at start and on a change; a change reaches the music already playing
 * (sendf says nothing while Muse is not connected). */
/* Said now and again before every PLAY, so a daemon that restarted has it;
 * the daemon ignores the same path twice. */
void musec_set_eq(const char *path, const char *pre)
{
	if (!strcmp(path, g_eq) && !strcmp(pre, g_eq_pre)) return;
	snprintf(g_eq, sizeof g_eq, "%s", path);
	snprintf(g_eq_pre, sizeof g_eq_pre, "%s", pre);
	sendf("EQ\tpath=%s\tpre=%s", g_eq, g_eq_pre);
}

static bool g_play_remote;           /* the last PLAY was a remote track's */

/* The server's loudness figures for queue entry t: music, ReplayGain on. */
static int gain_state(int t, char *out, size_t n)
{
	out[0] = '\0';
	return g_gain && !g_book && g_rg && t >= 0 && t < g_qn ? g_gain(g_q[t], out, n) : -1;
}

static bool gain_of(int t, char *out, size_t n) { return gain_state(t, out, n) == 1; }

/* Gapless Playback (owner): off, no NEXT is told, so each track ends and the
 * next one is started on its own. */
void musec_set_gapless(bool on)
{
	g_gapless = on;
	next_say();
}

void musec_set_replaygain(int mode)
{
	char rgf[48];
	int t = muq_current(&g_order);

	g_rg = mode >= 0 && mode <= 2 ? mode : 0;
	if (g_book || g_qn <= 0) return;
	/* A server's track: its figures with the mode, or once they come. */
	if (g_play_remote && gain_of(t, rgf, sizeof rgf)) {
		sendf("RG\tmode=%s\trgf=%s", RG_NAME[g_rg], rgf);
		return;
	}
	sendf("RG\tmode=%s", RG_NAME[g_rg]);
	if (g_play_remote && g_rg) {
		g_gain_wait = t;
		g_gain_since = plat_now_ms();
	}
}

/* The resolver's word on what a remote track is, for when the daemon's
 * META has no rate in it. */
static char g_codec_remote[32];
static bool g_names_remote;          /* see musec_remote.names */


static bool has_digit(const char *s)
{
	for (; *s; s++) if (*s >= '0' && *s <= '9') return true;
	return false;
}

void musec_jump(int i)
{
	if (i < 0 || i >= g_qn || !g_order.order) return;
	g_order.pos = i;
	play_current();
}

static void play_current(void)
{
	int t = muq_current(&g_order);
	const char *q;

	if (t < 0 || t >= g_qn) return;
	q = g_q[t];
	g_restored = false;
#if defined(PLATFORM_ANDROID)
	if (g_start_pos >= 0 && g_order.pos != g_start_pos) g_start_at = 0;
	g_start_pos = -1;
	g_placed = false;
#endif
	/* Held until the daemon has said which output it is on - its READY
	 * announcement ends with SINK - or the route below has nothing to go by
	 * and the first track of a fresh daemon starts on the speaker. */
	if (!connected() || !g_sink_said[0]) { g_pending = 1; return; }
	g_pending = 0;
	{
		static musec_remote r;   /* 2 KB: off the stack of a 10 Hz game tick */
		bool remote = g_resolve && g_resolve(q, &r);

		snprintf(g_codec_remote, sizeof g_codec_remote, "%s", remote ? r.codec : "");
		g_names_remote = remote && r.names;
		g_now.codec[0] = '\0';

		if (remote && (r.offline || r.unreachable ||
		               (g_online && !g_online() && (r.wait || strstr(r.url, "://"))))) {
			/* A stream, or a track fetched first, with no network: not
			 * tried - it would wait out a timeout and say nothing - and
			 * said so (musec_take_net_fail). What played before stops, as
			 * for a track that waits; the place asked for stays, so play
			 * starts there once the network is back (plorpos-5eq.13). */
			sendf("STOP");
			snprintf(g_now.title, sizeof g_now.title, "%s", r.title);
			snprintf(g_now.artist, sizeof g_now.artist, "%s", r.artist[0] ? r.artist : g_artist);
			snprintf(g_now.album, sizeof g_now.album, "%s", r.names ? "" : r.album[0] ? r.album : g_album);
			g_now.len = g_len_fixed = r.len;
			g_now.at = g_start_at;
			g_now.state = MU_STOPPED;
			g_now.index = g_order.pos;
			g_now.count = g_qn;
			g_wait_remote = false;
			g_asked = false;
			g_net_fail = r.offline ? 3 : r.unreachable ? 2 : 1;
			memset(r.url, 0, sizeof r.url);
			return;
		}
		if (remote && r.wait) {
			/* Not playable yet (fetched first): shown as the track asked
			 * for, stopped, and asked for again on each poll. What played
			 * before stops now, not when this one is ready. */
			if (!g_wait_remote) {
				sendf("STOP");
				g_asked = false;
				snprintf(g_now.title, sizeof g_now.title, "%s", r.title);
				snprintf(g_now.artist, sizeof g_now.artist, "%s", r.artist[0] ? r.artist : g_artist);
				snprintf(g_now.album, sizeof g_now.album, "%s", r.album[0] ? r.album : g_album);
				g_now.len = g_len_fixed = r.len;
				g_now.at = 0;
				g_now.state = MU_STOPPED;
				g_now.index = g_order.pos;
				g_now.count = g_qn;
			}
			g_wait_remote = true;
			g_wait_ms = plat_now_ms();
			memset(r.url, 0, sizeof r.url);
			return;
		}
		g_wait_remote = false;
		/* Routed BEFORE the PLAY goes, so the track starts where it is heard
		 * rather than on the speaker for however long the route takes. The
		 * daemon runs its commands in order, so a SINK sent now lands first. */
		g_asked = !g_quiet;
		g_play_remote = remote;
		if (!g_quiet) {
			if (g_before_heard) g_before_heard();
			sendf("EQ\tpath=%s\tpre=%s", g_eq, g_eq_pre);
			/* Only the queue's first PLAY starts part way: every track after it
			 * is one the queue moved on to, from its beginning. */
			if (remote) {
				/* A stream goes the way the launcher's own requests do: through
				 * tailscaled where Tailscale is userspace (ts_proxy). */
				const char *px = ts_proxy();
				char rgf[48];
				int gs = gain_state(t, rgf, sizeof rgf);

				/* Figures on their way: the daemon holds it silent until
				 * the RG that brings them (rhfw.1), not loud then quieter. */
				sendf("PLAY\tpath=%s\tat=%.1f\tspeed=%.2f%s%s%s%s%s%s%s", r.url, g_start_at, g_speed,
				      px ? "\tproxy=" : "", px ? px : "",
				      g_rg && !g_book ? "\trg=" : "", g_rg && !g_book ? RG_NAME[g_rg] : "",
				      gs == 1 ? "\trgf=" : "", gs == 1 ? rgf : "", gs == 0 ? "\trgw=1" : "");
			} else
				sendf("PLAY\tpath=%s/%s\tat=%.1f\tspeed=%.2f%s%s", g_root, q, g_start_at, g_speed,
				      g_rg && !g_book ? "\trg=" : "", g_rg && !g_book ? RG_NAME[g_rg] : "");
		}
		/* A server's track whose figures are not known yet gets them in an RG
		 * when they come; one the daemon went straight on to gets its own
		 * now - its NEXT may have gone before they were known. */
		g_gain_wait = -1;
		if (remote && g_rg && !g_book) {
			char rgf[48];

			if (!gain_of(t, rgf, sizeof rgf)) {
				g_gain_wait = t;
				g_gain_since = plat_now_ms();
			} else if (g_quiet)
				sendf("RG\tmode=%s\trgf=%s", RG_NAME[g_rg], rgf);
		}
		g_next_said[0] = '\0';        /* a PLAY, or a switch, used the last NEXT */
		g_nch = 0;                     /* the new file says its own */
		/* No title until META: the tag, or the name the file has if it has none. */
		if (remote) snprintf(g_title_wait, sizeof g_title_wait, "%s", r.title);
		else ml_track_name(strrchr(q, '/') ? strrchr(q, '/') + 1 : q,
		                   g_title_wait, sizeof g_title_wait);
		/* A source's own title is the right one already: no flash to wait out. */
		if (g_names_remote) snprintf(g_now.title, sizeof g_now.title, "%s", r.title);
		else g_now.title[0] = '\0';
		snprintf(g_now.artist, sizeof g_now.artist, "%s",
		         remote && r.artist[0] ? r.artist : g_artist);
		snprintf(g_now.album, sizeof g_now.album, "%s", g_names_remote ? ""
		         : remote && r.album[0] ? r.album : g_album);
		g_len_fixed = remote ? r.len : 0;
		memset(r.url, 0, sizeof r.url);
	}
	g_now.at = g_start_at;
	g_now.speed = g_speed;
	g_start_at = 0;
	g_seeking = false;
	g_now.len = g_len_fixed;
	g_now.index = g_order.pos;
	g_now.count = g_qn;
	next_say();
}

/* Tell the daemon what follows this track, when that changed: after each
 * PLAY and on every POS, so a queue, shuffle or repeat change is picked up
 * within a second without a hook in each. */
static void next_say(void)
{
	/* A server's next track not on the card yet: looked for again every 2 s,
	 * not on every POS, as its pre-fetch finishes (a few stats each look). */
	static int miss_t = -1;
	static unsigned miss_ms;
	char want[sizeof g_next_said] = "";
	int t = -1;

	char rgf[48] = "";

	if (g_gapless && !g_book && g_qn > 0 && (t = muq_upcoming(&g_order)) >= 0) {
		if (!g_play_remote)
			snprintf(want, sizeof want, "%s/%s", g_root, g_q[t]);
		else if (t == miss_t && plat_now_ms() - miss_ms < 2000)
			return;
		else {
			/* Asked now so they are known by the time it plays. */
			gain_of(t, rgf, sizeof rgf);
			if (!g_on_card || !g_on_card(g_q[t], want, sizeof want)) want[0] = '\0';
			/* Looked at again in 2 s either way: a pre-fetch that finishes, or
			 * figures that arrive, change what NEXT says. */
			miss_t = t;
			miss_ms = plat_now_ms();
		}
	}
	if (!strcmp(want, g_next_said)) return;
	snprintf(g_next_said, sizeof g_next_said, "%s", want);
	snprintf(g_next_for, sizeof g_next_for, "%s", want[0] ? g_q[t] : "");
	sendf("NEXT\tpath=%s%s%s%s%s", want, g_rg && want[0] ? "\trg=" : "", g_rg && want[0] ? RG_NAME[g_rg] : "",
	      rgf[0] && want[0] ? "\trgf=" : "", want[0] ? rgf : "");
}

/* END with next=: the daemon went straight on to the file NEXT named. The
 * queue moves on as for any end; if it lands on that file the launcher just
 * follows, and if the queue changed in the last moment it plays what it
 * says instead. */
static void arrived(const char *next)
{
	int t = muq_ended(&g_order);

	if (t >= 0) {
		g_quiet = !strcmp(next, g_next_said) && !strcmp(g_q[t], g_next_for);
		play_current();
		g_quiet = false;
		return;
	}
	sendf("STOP");
	g_now.state = MU_STOPPED;
	g_ran_out = true;
}

/* The next track the queue's mode names, or the end. `failed` is a track that
 * would not play rather than one that finished - see muq_failed. */
/* Sleep Timer End of Chapter on a book of files (plorpos-olr7): at this
 * file's end the queue moves on to the next and waits there, stopped - A
 * starts it - rather than playing it. */
static bool g_stop_after, g_stopped_after;

static void advance(bool failed)
{
	int t = failed ? muq_failed(&g_order) : muq_ended(&g_order);

	if (!failed && g_stop_after && t >= 0) {
		t = muq_current(&g_order);
		g_stop_after = false;
		g_stopped_after = true;
		g_start_at = 0;
		g_now.state = MU_STOPPED;
		g_now.index = g_order.pos;
		g_now.count = g_qn;
		g_now.at = 0;
		if (t >= 0 && t < g_qn)
			ml_track_name(strrchr(g_q[t], '/') ? strrchr(g_q[t], '/') + 1 : g_q[t],
			              g_now.title, sizeof g_now.title);
		return;
	}
	if (t >= 0) {
		play_current();
		g_advanced = true;
	} else {
		g_now.state = MU_STOPPED;
		if (!failed) g_ran_out = true;
	}
}

/* `key=` in a tab-separated line, or "". */
static void field(const char *line, const char *key, char *out, size_t n)
{
	size_t kl = strlen(key);
	const char *p = line;

	out[0] = '\0';
	while ((p = strchr(p, '\t'))) {
		p++;
		if (!strncmp(p, key, kl) && p[kl] == '=') {
			size_t len = strcspn(p + kl + 1, "\t");

			if (len >= n) len = n - 1;
			memcpy(out, p + kl + 1, len);
			out[len] = '\0';
			return;
		}
	}
}

static void queue_set(const char *const *paths, int n, int start, double at, bool book,
                      double speed, const char *artist, const char *album);

/* The first STATE after a queue was restored: a Muse that outlived the last
 * launcher may be playing in it. On its track: the queue goes on from there,
 * so the next track follows this one. Not in it - restarted within the five
 * seconds before a save, or a book: the queue is not this music's and goes,
 * and what Muse plays is still known to be playing - and kept as the orphan,
 * for the launcher to give a book its files back (musec_adopt). */
static void adopt(const char *line, const char *state)
{
	char path[LIB_PATH * 2 + 8];
	size_t rl = strlen(g_root);
	int i;

	g_restored = false;
#if defined(PLATFORM_ANDROID)
	/* From the place it was at: Muse went on through this queue by itself,
	 * and a track in it twice is the next of the two. Stopped counts too,
	 * where the list ran out meanwhile. */
	int k;

	field(line, "path", path, sizeof path);
	if (!path[0] || (!strcmp(state, "stopped") && g_qn == 0)) return;
	for (k = 0, i = g_qn; k < g_qn; k++) {
		int t = g_order.order ? g_order.order[(g_order.pos + k) % g_qn] : k;

		if ((!strncmp(path, g_root, rl) && path[rl] == '/' && !strcmp(path + rl + 1, g_q[t])) ||
		    (g_owns && g_owns(path, g_q[t]))) {
			i = t;
			if (g_order.order) g_order.pos = (g_order.pos + k) % g_qn;
			g_play_remote = strstr(path, "://") || strncmp(path, g_root, rl) || strcmp(path + rl + 1, g_q[t]);
			break;
		}
	}
	if (i == g_qn && !strcmp(state, "stopped")) return;
#else
	if (!strcmp(state, "stopped")) return;
	field(line, "path", path, sizeof path);
	for (i = 0; i < g_qn; i++)
		if ((!strncmp(path, g_root, rl) && path[rl] == '/' && !strcmp(path + rl + 1, g_q[i])) ||
		    (g_owns && g_owns(path, g_q[i])))
			break;
#endif
	if (i == g_qn) {
		queue_set(NULL, 0, 0, 0, false, 1.0, "", "");
		g_now.index = g_now.count = 0;
		if (!strncmp(path, g_root, rl) && path[rl] == '/')
			snprintf(g_orphan, sizeof g_orphan, "%s", path + rl + 1);
		else if (strstr(path, "://"))
			/* A stream (an Audiobookshelf book's file): the launcher maps
			 * it back to its library's path (abs_rel_of). Carries a token:
			 * kept here, never logged. */
			snprintf(g_orphan, sizeof g_orphan, "%s", path);
		return;
	}
	if (i != muq_current(&g_order)) {
		bool mix = g_order.mix;

		muq_free(&g_order);
		(mix ? muq_init_mix : muq_init)(&g_order, g_qn, i, g_mode, plat_now_ms() * 2654435761u + 1);
	}
	g_now.index = g_order.pos;
	g_now.count = g_qn;
	/* Taken up without a PLAY, so nothing stands in for a title the file's
	 * tags lack - a Plex stream, or a copy downloaded from one, has none
	 * (plorpos-1lw). The META before this STATE has been and gone. */
	{
		static musec_remote r;

		if (g_resolve && g_resolve(g_q[i], &r)) {
			if (!g_now.title[0]) snprintf(g_now.title, sizeof g_now.title, "%s", r.title);
			if (r.artist[0]) snprintf(g_now.artist, sizeof g_now.artist, "%s", r.artist);
			if (r.album[0] && !g_now.album[0]) snprintf(g_now.album, sizeof g_now.album, "%s", r.album);
			g_len_fixed = r.len;
			if (g_now.len <= 0) g_now.len = r.len;
			snprintf(g_codec_remote, sizeof g_codec_remote, "%s", r.codec);
			g_names_remote = r.names;
			if (r.names) {
				snprintf(g_now.title, sizeof g_now.title, "%s", r.title);
				g_now.album[0] = '\0';
			}
			if (!has_digit(g_now.codec) && r.codec[0])
				snprintf(g_now.codec, sizeof g_now.codec, "%s", r.codec);
			memset(r.url, 0, sizeof r.url);
		} else if (!g_now.title[0]) {
			ml_track_name(strrchr(g_q[i], '/') ? strrchr(g_q[i], '/') + 1 : g_q[i],
			              g_now.title, sizeof g_now.title);
		}
	}
}

/* The name stands in for a title that did not come. */
static void title_fallback(void)
{
	if (g_title_wait[0] && !g_now.title[0])
		snprintf(g_now.title, sizeof g_now.title, "%s", g_title_wait);
	g_title_wait[0] = '\0';
}

static void event(const char *line)
{
	char v[256];

	if (!strncmp(line, "READY", 5)) {
		if (g_pending) play_current();
#if defined(PLATFORM_ANDROID)
	} else if (!strncmp(line, "SLEEP", 5)) {
		sleep_found(line);
	} else if (!strncmp(line, "MOVED", 5)) {
		/* Muse went on by itself (queue_say): the STATE after this says to
		 * which track, and the queue follows it as after a restart. */
		g_restored = g_qn > 0;
		g_asked = false;
		g_next_said[0] = '\0';
#endif
	} else if (!strncmp(line, "STATE", 5)) {
		field(line, "state", v, sizeof v);
#if defined(PLATFORM_ANDROID)
		/* A Muse just started knows less than the place does. */
		if (g_placed && g_fd >= 0 && !strcmp(v, "stopped")) return;
		if (g_fd >= 0) g_placed = false;
#endif
		/* A queue restored, or none at all (a book is never kept in the
		 * file): what an outliving Muse plays is taken up (plorpos-9rf.5). */
		if (g_restored || g_qn == 0) adopt(line, v);
#if defined(PLATFORM_ANDROID)
		if (g_fd >= 0 && !g_orphan[0]) unlink(PLACE_FILE);      /* heard live */
#endif
		/* The track that ended says "stopped" AFTER its END, and by then the
		 * next one has already been asked for. Taken at its word, the queue
		 * reads as stopped for the moment between two tracks - and a game
		 * follows musec_playing to decide whether it is heard, so its sound
		 * came up for a tenth of a second at every track change. */
		if (g_advanced && !strcmp(v, "stopped")) { g_advanced = false; return; }
		g_advanced = false;
		/* A PLAY or RESUME on its way is answered by "playing", or by an ERROR
		 * first - so "stopped" or "paused" meanwhile is older news. A Muse
		 * just started sends one in reply to the connect's STATUS, after the
		 * PLAY has gone: read as an answer, it cleared the ask while a stream
		 * still opened (23 s over a Tailscale relay), and A sent a second
		 * PLAY, from 0 - the book jumped back to the start of the file and
		 * that place went to the server. */
		if (g_asked && strcmp(v, "playing")) return;
		g_asked = false;
		g_pause_sent = 0;
		{
			mu_state was = g_now.state;

			g_now.state = !strcmp(v, "playing") ? MU_PLAYING
			            : !strcmp(v, "paused")  ? MU_PAUSED : MU_STOPPED;
			/* By the wall clock: a night asleep is a night paused. */
			if (g_now.state == MU_PAUSED && was != MU_PAUSED) g_paused_at = time(NULL);
			else if (g_now.state != MU_PAUSED) g_paused_at = 0;
		}
		if (g_now.state == MU_PLAYING) {
			g_skips = 0;
			g_retried = -1;
			/* A pause asked for while Muse was between states - see
			 * musec_pause - lands on the first "playing" after it. */
			if (g_pause_until && (int)(g_pause_until - plat_now_ms()) > 0) sendf("PAUSE");
		}
		g_pause_until = 0;
	} else if (!strncmp(line, "CHAPTER", 7)) {
		int i;

		field(line, "i", v, sizeof v);
		i = atoi(v);
		if (i >= 0 && i < MAX_CHAPTERS) {
			field(line, "at", v, sizeof v);
			g_ch_at[i] = atof(v);
			field(line, "title", g_ch_title[i], sizeof g_ch_title[i]);
			if (i + 1 > g_nch) g_nch = i + 1;
		}
	} else if (!strncmp(line, "META", 4)) {
		/* The CHAPTER lines follow, and are this file's alone. */
		g_nch = 0;
		/* The file's own tags win where it has them; the folder names stand
		 * in where it does not, which on this card is the artist almost
		 * every time - the rips carry an album tag and no artist one. */
		field(line, "title", v, sizeof v);
		if (v[0] && !g_names_remote) snprintf(g_now.title, sizeof g_now.title, "%s", v);
		title_fallback();
		field(line, "artist", v, sizeof v);
		if (v[0] && !g_names_remote) snprintf(g_now.artist, sizeof g_now.artist, "%s", v);
		field(line, "album", v, sizeof v);
		if (v[0] && !g_names_remote) snprintf(g_now.album, sizeof g_now.album, "%s", v);
		field(line, "len", v, sizeof v);
		g_now.len = atof(v) > 0 ? atof(v) : g_len_fixed;
		field(line, "codec", v, sizeof v);
		snprintf(g_now.codec, sizeof g_now.codec, "%s",
		         !has_digit(v) && g_codec_remote[0] ? g_codec_remote : v);
	} else if (!strncmp(line, "POS", 3)) {
#if defined(PLATFORM_ANDROID)
		if (g_placed) return;
		if (!g_restored && !g_orphan[0]) unlink(PLACE_FILE);
#endif
		next_say();
		double at;

		field(line, "len", v, sizeof v); if (atof(v) > 0) g_now.len = atof(v);
		field(line, "at", v, sizeof v);  at = atof(v);
		/* Before a PLAY or RESUME is answered, a position is from before it,
		 * as for STATE above: a fresh Muse's reply to STATUS said 0:00 over
		 * the place a book was opening at. "playing" comes ahead of the
		 * first POS that counts. */
		if (g_asked) return;
		/* While a seek is on its way, a position that is not the seek's is
		 * from before it: the once-a-second report sent as the SEEK went
		 * out, or an earlier seek of a held d-pad landing. Taken at its
		 * word it pulled the clock back and then forward again - measured
		 * 2026-09-28, a 635.8 between seeks to 630 and 640, and an M4B,
		 * whose seeks take 700 ms, showing 1010 after 1050 was asked for.
		 * And the next press counts from the shown position, so a held
		 * d-pad also lost ground. Three seconds at most, for a seek that
		 * never lands; speed goes up to 2x, so that is the slack. */
		if (g_seeking) {
			double since = (plat_now_ms() - g_seek_ms) / 1000.0;

			if (at >= g_seek_to - 0.5 && at <= g_seek_to + since * 2 + 1.5)
				g_seeking = false;                          /* it landed */
			else if (since < 3.0)
				return;
			else
				g_seeking = false;
		}
		g_now.at = at;
	} else if (!strncmp(line, "END", 3)) {
		char cut[4], next[sizeof g_next_said];

		field(line, "cut", cut, sizeof cut);
		field(line, "next", next, sizeof next);
		if (next[0]) { arrived(next); return; }
		g_end_cut = cut[0] == '1';
		/* A book's stream cut short stops where it is: on to the next file
		 * skipped the rest of this one, and off the last one the book read
		 * as finished (plorpos-9rf.13). Its place is kept (book_keep). */
		if (g_end_cut && g_book) { g_now.state = MU_STOPPED; g_ran_out = true; return; }
		advance(false);
	} else if (!strncmp(line, "SINK", 4)) {
		char prev[sizeof g_sink_said];

		snprintf(prev, sizeof prev, "%s", g_sink_said);
		field(line, "device", g_sink_said, sizeof g_sink_said);
		g_sink_waiting = false;
		/* The sound is back on a DAC or headset after an unplanned stay on the
		 * speaker: whatever level it was raised to there, to be heard, is not
		 * one for that (plorpos-7wu.6). Not for the planned hand-offs - the
		 * menu takes the DAC and gives it back - which keep the player's
		 * level. Before the play below. */
		if (g_on_arrive && g_fell_back && sink_named(g_sink_said) && strcmp(prev, g_sink_said))
			g_on_arrive(g_sink_said);
		g_fell_back = sink_named(g_sink_sent) && strcmp(g_sink_sent, g_sink_said);
		if (g_fell_back) {
			if (g_retries < 2) {
				g_retries++;
				snprintf(g_want, sizeof g_want, "%s", g_sink_sent);
				g_retry_at = plat_now_ms() + 2500;
				if (!g_retry_at) g_retry_at = 1;
			}
		} else {
			g_retries = 0;
			g_retry_at = 0;
		}
		/* Taken as the starting point only when nothing has been asked of
		 * this daemon yet. After that, what was ASKED stands: re-asking
		 * because Muse fell back would retry a dead headset every tick,
		 * which is the loop aout_apply's comment in main.c describes. */
		if (!g_sink_sent[0])
			snprintf(g_sink_sent, sizeof g_sink_sent, "%s", g_sink_said);
		if (g_pending) play_current();
	} else if (!strncmp(line, "COVER", 5)) {
		int k = (g_cov_head + g_cov_n) % COVER_RING;

		if (g_cov_n == COVER_RING) {           /* the oldest makes room */
			g_cov_head = (g_cov_head + 1) % COVER_RING;
			g_cov_n--;
			k = (g_cov_head + g_cov_n) % COVER_RING;
		}
		field(line, "base", g_cov[k].base, sizeof g_cov[k].base);
		field(line, "file", g_cov[k].file, sizeof g_cov[k].file);
		g_cov_n++;
	} else if (!strncmp(line, "LYRICS", 6)) {
		field(line, "ok", v, sizeof v);
		g_lyr_ok = v[0] == '1';
		g_lyr_have = true;
	} else if (!strncmp(line, "YEAR", 4)) {
		field(line, "path", g_year_path, sizeof g_year_path);
		field(line, "year", v, sizeof v);
		g_year = atoi(v);
		g_year_have = true;
	} else if (!strncmp(line, "ARTIST", 6)) {
		int k = (g_art_head + g_art_n) % ARTIST_RING;

		if (g_art_n == ARTIST_RING) {          /* the oldest makes room */
			g_art_head = (g_art_head + 1) % ARTIST_RING;
			g_art_n--;
			k = (g_art_head + g_art_n) % ARTIST_RING;
		}
		field(line, "dir", g_art[k].dir, sizeof g_art[k].dir);
		field(line, "name", g_art[k].name, sizeof g_art[k].name);
		g_art_n++;
	} else if (!strncmp(line, "ERROR", 5)) {
		int k;

		field(line, "why", v, sizeof v);
		fprintf(stderr, "muse: %s\n", v);
		title_fallback();
		/* A track that will not open is skipped rather than ending the
		 * album - but not forever: a whole album of files that fail is a
		 * folder problem, and walking it at a frame a track says nothing. */
		/* Except an output that is busy - a game or a headset still holding
		 * it: the next track would find it busy too, and an album ran out a
		 * track a second that way (plorpos-ggv.24). Stopped where it is,
		 * pause/play starts it again. */
		if (strstr(v, "busy")) { g_asked = false; g_now.state = MU_STOPPED; }
		/* A remote track whose server stopped answering - Wi-Fi changed
		 * under it: tried once more, once the resolver has found the server
		 * again, rather than skipped (plorpos-1lw.19). */
		else if (g_failed && (k = muq_current(&g_order)) >= 0 && k < g_qn && k != g_retried &&
		         g_failed(g_q[k])) { g_retried = k; play_current(); }
		/* A book's stream that will not open - its server gone - is a cut,
		 * not a bad file: stopped where it was, its place kept, rather than
		 * skipped on to the last file (plorpos-9rf.13). */
		else if (g_book && g_play_remote) {
			g_asked = false;
			g_now.state = MU_STOPPED;
			g_end_cut = g_ran_out = true;
			g_net_fail = g_online && !g_online() ? 1 : 2;
		}
		/* A server's track that will not open, tried twice: stopped and
		 * said so, not skipped past - the next one has the same server
		 * (plorpos-5eq.13). */
		else if (g_play_remote) {
			g_asked = false;
			g_now.state = MU_STOPPED;
			g_net_fail = g_online && !g_online() ? 1 : 2;
		}
		else if (++g_skips < 8) advance(true); else g_now.state = MU_STOPPED;
	}
}

/* A headset's own play, pause, next and previous, which btplayer reads off its
 * AVRCP keyboard and writes as `<action> <stamp>` (tools/btplayer.c). Here and
 * not in any one screen, because musec_poll runs wherever Muse matters - the
 * shelf, the menus, a game's tick, Muse's own screens. Only ever Muse, even in
 * a game: pausing the music is what brings the game's sound back (ADR-0032),
 * and a headset's button never reaches into the game itself - Eric's call,
 * 2026-09-26. A new stamp is a new press; the one found at start is only
 * noted. Read every tenth of a second, before anything that could return
 * early, so a press made while Muse was not running is used up, not replayed
 * later. */
static void headset_keys(void)
{
	static unsigned looked;
	static long     seen;
	static bool     primed;
	unsigned now = plat_now_ms();
	char     act[16];
	long     stamp;
	FILE    *f;

	if (primed && now - looked < 100) return;
	looked = now;
	f = fopen(PLAT_TMP "/tortos_btkey", "r");
	if (f && fscanf(f, "%15s %ld", act, &stamp) == 2 && stamp != seen) {
		bool fresh = primed;

		seen = stamp;
		if (fresh) {
			fprintf(stderr, "muse: headset %s\n", act);
			if (!strcmp(act, "toggle"))     musec_toggle();
			else if (!strcmp(act, "pause")) { if (g_now.state == MU_PLAYING) sendf("PAUSE"); }
			/* A book's chapters change only under More > Chapters (i8d.9). */
			else if (!strcmp(act, "next"))  { if (g_book) musec_seek_by(+30); else musec_next(); }
			else if (!strcmp(act, "prev"))  { if (g_book) musec_seek_by(-15); else musec_prev(); }
		}
	}
	if (f) fclose(f);
	primed = true;
}

#if defined(PLATFORM_ANDROID)
/* Where Muse was when it went, said to nobody: this process was frozen or
 * gone. Taken as if Muse were there and paused: the queue goes to it, or it is
 * the orphan of a book the launcher finds the files of; play starts there. */
static void place_take(void)
{
	char line[4096], state[4200], at[32], path[sizeof line];
	FILE *f = fopen(PLACE_FILE, "r");
	bool ok;

	if (!f) return;
	ok = fgets(line, sizeof line, f) != NULL;
	fclose(f);
	unlink(PLACE_FILE);
	if (!ok) return;
	line[strcspn(line, "\n")] = '\0';
	field(line, "at", at, sizeof at);
	field(line, "path", path, sizeof path);
	if (!path[0]) return;
	g_restored = true;
	g_asked = g_seeking = false;
	snprintf(state, sizeof state, "STATE\tstate=paused\tpath=%s", path);
	event(state);
	g_now.at = atof(at);
	start_here(g_now.at);
	g_placed = true;
	fprintf(stderr, "muse: gone, last heard at %.0f s\n", g_now.at);
}
#endif

static void poll_body(void)
{
	ssize_t got;

	headset_keys();
	if (g_wait_remote && plat_now_ms() - g_wait_ms >= 250) play_current();
	if (g_retry_at && (int)(plat_now_ms() - g_retry_at) >= 0) {
		g_retry_at = 0;
		if (g_fd >= 0 && !g_sink_waiting && !strcmp(g_sink_sent, g_want) &&
		    strcmp(g_sink_said, g_want)) {
			g_sink_ms = plat_now_ms();
			g_sink_waiting = true;
			sendf("SINK\tdevice=%s", g_want);
			fprintf(stderr, "muse: %s fell back; trying again (%d of 2)\n", g_want, g_retries);
		}
	}

	/* Reconnect whenever there is a queue to look after, not only when a
	 * play is waiting: a daemon that restarts mid-album would otherwise
	 * finish the track it was on and stop, because its END went to a socket
	 * nobody was reading. */
	if (g_fd < 0) {
		/* A queue only restored, or none: a Muse already running - one that
		 * outlived the last launcher - is asked how it is, once, but none is
		 * started for a queue nobody has played. */
		if (!g_pending && (g_qn == 0 || g_restored)) {
			if (g_probed) return;
			g_probed = true;
			if (!connect_only()) {
#if defined(PLATFORM_ANDROID)
				place_take();
#endif
				return;
			}
#if defined(PLATFORM_ANDROID)
		/* Started for a play, not for a queue at rest: an idle service ends,
		 * and Android lets no app start one from behind another. */
		} else if (!(g_pending ? connected() : connect_only())) return;
#else
		} else if (!connected()) return;
#endif
	}
	for (;;) {
		got = recv(g_fd, g_in + g_have, sizeof g_in - g_have - 1, MSG_DONTWAIT);
		if (got == 0) { drop("closed by Muse", 0); return; }
		if (got < 0) {
			if (errno != EAGAIN && errno != EWOULDBLOCK) drop("receive failed", errno);
			break;
		}
		g_have += (size_t)got;
		g_in[g_have] = '\0';
		for (;;) {
			char *nl = memchr(g_in, '\n', g_have);
			size_t used;

			if (!nl) break;
			*nl = '\0';
			event(g_in);
			if (g_fd < 0) return;              /* the event dropped us */
			used = (size_t)(nl - g_in) + 1;
			memmove(g_in, nl + 1, g_have - used);
			g_have -= used;
		}
		if (g_have >= sizeof g_in - 1) g_have = 0;
	}
}

/* The state, as last told to musec_on_state: compared after every poll, so a
 * change musec made itself (a PLAY, a toggle) counts as well as the daemon's. */
static mu_state g_state_told = MU_OFF;

/* A server's track playing before its figures came: each poll (a table
 * look, no network), so a PLAY held silent for them starts as they land. */
static void gain_tick(void)
{
	char rgf[48];
	int gs;

	if (g_gain_wait < 0) return;
	if (g_gain_wait != muq_current(&g_order) || plat_now_ms() - g_gain_since > 15000) {
		g_gain_wait = -1;
		return;
	}
	if ((gs = gain_state(g_gain_wait, rgf, sizeof rgf)) == 0) return;
	/* None to have: the RG alone lets a held PLAY go. */
	if (gs == 1) sendf("RG\tmode=%s\trgf=%s", RG_NAME[g_rg], rgf);
	else sendf("RG\tmode=%s", RG_NAME[g_rg]);
	g_gain_wait = -1;
}

#if defined(PLATFORM_ANDROID)
/* The order this queue plays in, for Muse to go on through while this process
 * is frozen or gone (src/muse/queue_android.h): a few tracks back, and enough
 * ahead for a day. A stream's address carries a token: the file is in the
 * app's private folder, readable by nobody else. */
#define QUEUE_FILE  PLAT_TMP "/muse.queue"
#define QUEUE_BACK  20
#define QUEUE_AHEAD 200

static bool (*g_art_of)(const char *rel, char *out, size_t n);
void musec_set_art(bool (*art)(const char *rel, char *out, size_t n)) { g_art_of = art; }

static void put_field(FILE *f, const char *key, const char *v)
{
	fprintf(f, "\t%s=", key);
	for (; *v; v++) fputc(*v == '\t' || *v == '\n' || *v == '\r' ? ' ' : *v, f);
}

static void queue_say(void)
{
	static struct { unsigned gen; int fd, pos, n, mode; bool book, gapless; } was = { .fd = -1 }, is;
	static unsigned at_ms;
	int a, b, i, fd;
	bool whole;
	FILE *f;

	memset(&is, 0, sizeof is);
	is.gen = g_queue_generation; is.fd = g_fd; is.pos = g_order.pos; is.n = g_qn; is.mode = (int)g_mode;
	is.book = g_book; is.gapless = g_gapless;
	/* Not for a queue only shown, and again now and then for a server's: its
	 * tracks reach the card, or its address changes. */
	if (g_fd < 0 || g_qn <= 0 || !g_order.order || g_restored || g_wait_remote) return;
	if (!memcmp(&is, &was, sizeof is) && !(g_play_remote && plat_now_ms() - at_ms > 30000)) return;
	was = is;
	at_ms = plat_now_ms();
	a = g_order.pos > QUEUE_BACK ? g_order.pos - QUEUE_BACK : 0;
	b = g_order.pos + QUEUE_AHEAD < g_qn ? g_order.pos + QUEUE_AHEAD : g_qn;
	whole = a == 0 && b == g_qn;
	fd = open(QUEUE_FILE ".part", O_WRONLY | O_CREAT | O_TRUNC, 0600);
	if (fd < 0 || !(f = fdopen(fd, "w"))) { if (fd >= 0) close(fd); return; }
	fprintf(f, "QUEUE\tcur=%d\tloop=%s\tbook=%d\tgapless=%d\n", g_order.pos - a,
	        g_book || g_mode == MUQ_IN_ORDER ? "0" : g_mode == MUQ_REPEAT_ONE ? "one" : whole ? "1" : "0",
	        g_book, g_gapless);
	for (i = a; i < b; i++) {
		static musec_remote r;
		const char *q = g_q[g_order.order[i]];
		char art[LIB_PATH * 2 + 8];

		/* The covers of the next few: asking for one may fetch it. */
		if (i < g_order.pos || i > g_order.pos + 5 || !g_art_of || !g_art_of(q, art, sizeof art)) art[0] = '\0';
		if (g_resolve && g_resolve(q, &r)) {
			bool no = r.wait || r.offline || r.unreachable;

			fputs("T", f);
			put_field(f, "path", no ? "" : r.url);
			put_field(f, "title", r.title);
			put_field(f, "artist", r.artist[0] ? r.artist : g_artist);
			put_field(f, "album", r.names ? "" : r.album[0] ? r.album : g_album);
			memset(r.url, 0, sizeof r.url);
		} else
			fprintf(f, "T\tpath=%s/%s", g_root, q);      /* its tags name it */
		put_field(f, "art", art);
		fputc('\n', f);
	}
	if (fclose(f) == 0 && rename(QUEUE_FILE ".part", QUEUE_FILE) == 0)
		sendf("QUEUE\tfile=%s", QUEUE_FILE);
}

static struct { unsigned at; bool end, found, mine; } g_slp;   /* a timer found in Muse */

bool musec_sleep_take(unsigned *at_ms, bool *end)
{
	if (!g_slp.found || g_restored || g_orphan[0] || g_qn == 0) return false;
	g_slp.found = false;
	*at_ms = g_slp.at;
	*end = g_slp.end;
	return true;
}

void musec_sleep(unsigned at_ms, double chapter_end)
{
	static unsigned was_at;
	static double was_end;
	static bool was_file;
	static int was_fd = -1;
	bool any = at_ms || chapter_end > 0 || g_stop_after;

	if (g_fd < 0) { was_fd = -1; return; }
	if (g_slp.found && any) g_slp.found = false;            /* the player's new one wins */
	if (g_slp.found || (!any && !g_slp.mine)) return;       /* not ours to clear */
	if (at_ms == was_at && chapter_end == was_end && g_stop_after == was_file && g_fd == was_fd) return;
	g_slp.mine = true;
	was_at = at_ms;
	was_end = chapter_end;
	was_file = g_stop_after;
	was_fd = g_fd;
	/* 3 s late: the launcher's own comes first. */
	sendf("SLEEP\tin=%.1f\tline=%.1f\tend=%d", at_ms ? (int)(at_ms - plat_now_ms()) / 1000.0 + 3 : 0.0,
	      chapter_end, g_stop_after);
}

static void sleep_found(const char *line)
{
	char v[16];

	if (g_slp.mine) return;
	field(line, "in", v, sizeof v);
	g_slp.at = atof(v) > 3 ? (plat_now_ms() + (unsigned)((atof(v) - 3) * 1000)) | 1u : 0;
	field(line, "line", v, sizeof v);
	g_slp.end = atof(v) > 0;
	field(line, "end", v, sizeof v);
	if (v[0] == '1') g_slp.end = true;
	g_slp.found = true;
}

/* Back from being frozen, or behind another app: what Muse said meanwhile is
 * old news, or was too much for the socket. A new connection starts with how
 * things are, and the queue follows that (adopt). The state shown stays until
 * then: a moment of "stopped" would start a Sleep Timer over. */
static void woke(void)
{
	static unsigned last;
	unsigned now = plat_now_ms(), away = last ? now - last : 0;

	last = now;
	if (away <= 2000 || g_fd < 0 || g_asked) return;
	close(g_fd);
	g_fd = -1;
	g_have = 0;
	if (!connect_only()) { drop("gone meanwhile", 0); g_now.state = MU_OFF; place_take(); return; }
	g_restored = g_qn > 0;
	g_next_said[0] = '\0';
	fprintf(stderr, "muse: connected again after %u ms away\n", away);
}
#endif

void musec_poll(void)
{
#if defined(PLATFORM_ANDROID)
	woke();
#endif
	poll_body();
	gain_tick();
#if defined(PLATFORM_ANDROID)
	queue_say();
#endif
	if (g_now.state != g_state_told) {
		g_state_told = g_now.state;
		if (g_on_state) g_on_state(g_state_told);
	}
}


void musec_play(const char *const *paths, int n, int start, double at, bool book,
                double speed, const char *artist, const char *album)
{
	queue_set(paths, n, start, at, book, speed, artist, album);
	play_current();
}

static void queue_set(const char *const *paths, int n, int start, double at, bool book,
                      double speed, const char *artist, const char *album)
{
	int i, k = 0;

	g_queue_generation++;
	for (i = 0; i < g_qn; i++) free(g_q[i]);
	free(g_q);
	g_q = calloc((size_t)(n > 0 ? n : 1), sizeof *g_q);
	g_qn = 0;
	if (!g_q) return;
	for (i = 0; i < n; i++) {
		/* A tab or a newline is structure on the wire; a name holding one
		 * would arrive as a different path. Nobody names a song that way,
		 * and the one that did is left out rather than misplayed. */
		if (strpbrk(paths[i], "\t\n")) { if (i < start) start--; continue; }
		g_q[k] = strdup(paths[i]);
		if (g_q[k]) k++;
	}
	g_qn = k;
	muq_free(&g_order);
	g_book = book;
	g_speed = speed >= 0.5 && speed <= 2.0 ? speed : 1.0;
	muq_init(&g_order, k, start >= 0 && start < k ? start : 0,
	         book ? MUQ_IN_ORDER : g_mode, plat_now_ms() * 2654435761u + 1);
	g_skips = 0;
	g_start_at = at > 0 ? at : 0;
#if defined(PLATFORM_ANDROID)
	g_start_pos = -1;
#endif
	g_ran_out = false;
	g_end_cut = false;
	g_restored = false;
	g_wait_remote = false;
	g_orphan[0] = '\0';
	snprintf(g_artist, sizeof g_artist, "%s", artist ? artist : "");
	snprintf(g_album, sizeof g_album, "%s", album ? album : "");
}

void musec_load(const char *const *paths, int n, int start, double at, bool book,
                double speed, const char *artist, const char *album)
{
	int t;
	char ralbum[128] = "";

	queue_set(paths, n, start, at, book, speed, artist, album);
	/* Stopped on its first track until played: what Now Playing shows. */
	t = muq_current(&g_order);
	g_now.state = MU_STOPPED;
	g_now.title[0] = '\0';
	g_len_fixed = 0;
	if (t >= 0 && t < g_qn) {
		static musec_remote r;

		if (g_resolve && g_resolve(g_q[t], &r)) {
			snprintf(g_now.title, sizeof g_now.title, "%s", r.title);
			snprintf(ralbum, sizeof ralbum, "%s", r.album);
			g_len_fixed = r.len;
			memset(r.url, 0, sizeof r.url);
		} else {
			ml_track_name(strrchr(g_q[t], '/') ? strrchr(g_q[t], '/') + 1 : g_q[t],
			              g_now.title, sizeof g_now.title);
		}
	}
	snprintf(g_now.artist, sizeof g_now.artist, "%s", g_artist);
	snprintf(g_now.album, sizeof g_now.album, "%s", ralbum[0] ? ralbum : g_album);
	g_now.at = g_start_at;
	g_now.len = g_len_fixed;
	g_now.index = g_order.pos;
	g_now.count = g_qn;
}

const char *musec_orphan(void) { return g_orphan; }

void musec_retitle(void)
{
	static musec_remote r;
	int t = muq_current(&g_order);
	bool live = g_now.state == MU_PLAYING || g_now.state == MU_PAUSED;

	if (t < 0 || t >= g_qn || !g_resolve || (live && g_now.title[0])) return;
	if (!g_resolve(g_q[t], &r) || !r.title[0]) return;
	snprintf(g_now.title, sizeof g_now.title, "%s", r.title);
	if (r.artist[0]) snprintf(g_now.artist, sizeof g_now.artist, "%s", r.artist);
	g_len_fixed = r.len;
	if (g_now.len <= 0) g_now.len = r.len;
	memset(r.url, 0, sizeof r.url);
}

void musec_set_online(bool (*online)(void)) { g_online = online; }

int musec_take_net_fail(void)
{
	int r = g_net_fail;

	g_net_fail = 0;
	return r;
}

void musec_set_on_card(bool (*on_card)(const char *rel, char *out, size_t n))
{
	g_on_card = on_card;
}

void musec_set_gain(int (*gain)(const char *rel, char *out, size_t n))
{
	g_gain = gain;
}

void musec_set_remote(bool (*resolve)(const char *rel, musec_remote *out),
                      bool (*owns)(const char *daemon_path, const char *rel),
                      bool (*failed)(const char *rel))
{
	g_resolve = resolve;
	g_owns = owns;
	g_failed = failed;
}

void musec_adopt(const char *const *paths, int n, int start, bool book, double speed,
                 const char *artist, const char *album)
{
	int t;

	if (n <= 0) { g_orphan[0] = '\0'; return; }
	queue_set(paths, n, start, 0, book, speed, artist, album);
#if defined(PLATFORM_ANDROID)
	if (g_placed) start_here(g_now.at);
#endif
	/* The title too: the one on show is the restored queue's track's. */
	t = muq_current(&g_order);
	g_names_remote = false;
	if (t >= 0 && t < g_qn) {
		static musec_remote r;   /* a server's file: its own title (plorpos-9rf.5) */
		bool remote = g_resolve && g_resolve(g_q[t], &r);

		if (remote && r.title[0])
			snprintf(g_now.title, sizeof g_now.title, "%s", r.title);
		else
			ml_track_name(strrchr(g_q[t], '/') ? strrchr(g_q[t], '/') + 1 : g_q[t],
			              g_now.title, sizeof g_now.title);
		/* A source that names its own tracks (an episode: title, then show)
		 * has no album line, as when it is played (plorpos-ps8.11). */
		g_names_remote = remote && r.names;
		memset(r.url, 0, sizeof r.url);
	}
	snprintf(g_now.artist, sizeof g_now.artist, "%s", g_artist);
	snprintf(g_now.album, sizeof g_now.album, "%s", g_names_remote ? "" : g_album);
	g_now.index = g_order.pos;
	g_now.count = g_qn;
}

void musec_play_mix(const char *const *paths, int n, const char *album)
{
	queue_set(paths, n, 0, 0, false, 1.0, "", album);
	muq_free(&g_order);
	muq_init_mix(&g_order, g_qn, 0, g_mode, plat_now_ms() * 2654435761u + 1);
	play_current();
}

void musec_refill(const char *const *paths, int n, int keep)
{
	char **add = calloc((size_t)(n > 0 ? n : 0) + 1, sizeof *add), **q = NULL;
	int *map = NULL, k = 0, m, i;

	if (g_qn <= 0 || g_book || !add) { free(add); return; }
	for (i = 0; i < n; i++)
		if (!strpbrk(paths[i], "\t\n") && (add[k] = strdup(paths[i]))) k++;
	if (!(q = calloc((size_t)(g_qn + k) + 1, sizeof *q)) ||
	    !(map = malloc(sizeof *map * ((size_t)(g_qn + k) + 1))) ||
	    (m = muq_slide(&g_order, keep, k, map)) < 0) {
		for (i = 0; i < k; i++) free(add[i]);
		free(add); free(q); free(map);
		return;
	}
	for (i = 0; i < m; i++) {
		if (map[i] >= 0) { q[i] = g_q[map[i]]; g_q[map[i]] = NULL; }   /* kept as they are */
		else q[i] = add[i - (m - k)];
	}
	for (i = 0; i < g_qn; i++) free(g_q[i]);   /* the oldest played, slid off */
	free(g_q);
	free(add);
	free(map);
	g_q = q;
	g_qn = m;
	g_now.index = g_order.pos;
	g_now.count = g_qn;
}

void musec_queue_follow(bool (*to)(void *ctx, const char *path, char *out, size_t n), void *ctx)
{
	char now[LIB_PATH], *p;
	int i;

	/* What the daemon was told comes next is said again on its next POS. */
	for (i = 0; i < g_qn; i++)
		if (to(ctx, g_q[i], now, sizeof now) && (p = strdup(now))) { free(g_q[i]); g_q[i] = p; }
}

int musec_queue(const char *const **paths, int *current, const char **artist,
                const char **album)
{
	*paths = (const char *const *)g_q;
	*current = muq_current(&g_order);
	*artist = g_artist;
	*album = g_album;
	return g_qn;
}

/* The queue and its track kept over a restart and a reboot (plorpos-ggv.25 on
 * the Nano, plorpos-2ru everywhere): written to the card once it has stood
 * still for QUEUE_SETTLE_MS - twenty skips through an album are one write -
 * and loaded stopped at start, for pause/play to go on from that track. Track
 * by track: the place in a song is not kept. A book is not written: its place
 * is kept to the second by the launcher's own book_keep. */
#define QUEUE_SETTLE_MS 5000

static unsigned queue_sig(void)
{
	unsigned h = 2166136261u;
	int i;

	if (g_qn <= 0 || g_book) return 0;
	h = (h ^ (unsigned)g_qn) * 16777619u;
	h = (h ^ (unsigned)muq_current(&g_order)) * 16777619u;
	h = (h ^ (unsigned)g_mode) * 16777619u;
	for (i = 0; g_q[0][i]; i++) h = (h ^ (unsigned char)g_q[0][i]) * 16777619u;
	return h ? h : 1;
}

void musec_queue_save(const char *file)
{
	char tmp[LIB_PATH * 2];
	FILE *f;
	int i;

	if (!queue_sig() || snprintf(tmp, sizeof tmp, "%s.new", file) >= (int)sizeof tmp ||
	    !(f = fopen(tmp, "w")))
		return;
	fprintf(f, "track\t%d\nmode\t%d\nartist\t%s\nalbum\t%s\n%s",
	        muq_current(&g_order), (int)g_mode, g_artist, g_album, g_order.mix ? "mix\t1\n" : "");
	for (i = 0; i < g_qn; i++) fprintf(f, "%s\n", g_q[i]);
	if (fclose(f) == 0) replace_file(tmp, file);
	else unlink(tmp);
}

void musec_queue_keep(const char *file)
{
	static unsigned saved, seen, since;
	unsigned sig = queue_sig(), now = plat_now_ms();

	if (!saved) saved = seen = sig;            /* what start loaded, or nothing */
	if (sig != seen) { seen = sig; since = now; }
	if (sig && sig != saved && now - since >= QUEUE_SETTLE_MS) {
		musec_queue_save(file);
		saved = sig;
	}
}

void musec_queue_restore(const char *file, bool mode_too)
{
	char line[LIB_PATH + 16], artist[128] = "", album[128] = "";
	char **paths = NULL;
	int n = 0, cap = 0, cur = 0, mode = -1, i;
	bool mix = false;
	FILE *f = fopen(file, "r");

	if (!f) return;
	while (fgets(line, sizeof line, f)) {
		line[strcspn(line, "\n")] = '\0';
		if (!strncmp(line, "track\t", 6)) cur = atoi(line + 6);
		else if (!strncmp(line, "mode\t", 5)) mode = atoi(line + 5);
		else if (!strncmp(line, "artist\t", 7)) snprintf(artist, sizeof artist, "%s", line + 7);
		else if (!strncmp(line, "album\t", 6)) snprintf(album, sizeof album, "%s", line + 6);
		else if (!strncmp(line, "mix\t", 4)) mix = atoi(line + 4) != 0;
		else if (line[0]) {
			if (n == cap) {
				char **p = realloc(paths, (size_t)(cap = cap ? cap * 2 : 64) * sizeof *p);

				if (!p) break;
				paths = p;
			}
			if (!(paths[n] = strdup(line))) break;
			n++;
		}
	}
	fclose(f);
	if (mode_too && mode >= 0 && mode < MUQ_MODES) musec_set_mode((muq_mode)mode);
	if (n > 0) {
		musec_load((const char *const *)paths, n, cur, 0, false, 1.0, artist, album);
		if (mix && g_qn > 0) {          /* in its order as played (Shuffle All) */
			int t = muq_current(&g_order);

			muq_free(&g_order);
			muq_init_mix(&g_order, g_qn, t, g_mode, plat_now_ms() * 2654435761u + 1);
			g_now.index = g_order.pos;
		}
		g_restored = true;
	}
	for (i = 0; i < n; i++) free(paths[i]);
	free(paths);
}

/* Pause, and only pause - never the resume a toggle would be. When the output
 * goes away under Muse it is often not "playing" at that instant: it is
 * failing a write and falling back to the codec on its own (measured on the
 * Brick Pro 2026-10-07, a DAC pulled out), and a PAUSE then is refused. So it
 * is held for two seconds and sent at the first "playing" - which is the
 * fallback coming up on the speaker, the one thing it exists to stop. */
void musec_pause(void)
{
	if (g_now.state == MU_PLAYING) { sendf("PAUSE"); return; }
	if (g_now.state == MU_PAUSED || g_now.state == MU_OFF) return;
	g_pause_until = plat_now_ms() + 2000;
	if (!g_pause_until) g_pause_until = 1;
}

/* Auto Rewind (plorpos-5eq.4): a book or an episode paused a while resumes
 * a little back, the longer the pause the further - the Audiobookshelf
 * app's steps. */
double musec_rewind_for(double paused_s)
{
	if (paused_s < 10) return 0;
	if (paused_s < 60) return 3;
	if (paused_s < 300) return 10;
	if (paused_s < 1800) return 20;
	return 30;
}

void musec_set_auto_rewind(bool on) { g_auto_rewind = on; }

static double rewind_due(void)
{
	double back;

	if (!g_auto_rewind || !g_book || !g_paused_at) return 0;
	back = musec_rewind_for(difftime(time(NULL), g_paused_at));
	g_paused_at = 0;
	return back;
}

/* Before a RESUME: the SEEK goes first, so it is heard from there. */
static void rewind_resume(void)
{
	double back = rewind_due();

	if (back > 0 && g_now.at > 0) {
		fprintf(stderr, "muse: auto rewind %.0f s\n", back);
		seek_to(g_now.at > back ? g_now.at - back : 0);
	}
}

void musec_toggle(void)
{
	/* By what the last toggle asked for until the daemon says it happened: its
	 * state follows a PAUSE a moment late, and a second toggle in that moment
	 * read "playing" and paused again - a pause/play chord that would not
	 * resume (plorpos-7wu.5). A PLAY or RESUME not yet answered is playing. */
	bool recent = g_pause_sent && (int)(plat_now_ms() - g_pause_sent) < 1500;
	bool playing = g_asked || (g_now.state == MU_PLAYING && !recent);

#if defined(PLATFORM_ANDROID)
	if (g_placed && g_qn > 0) { start_here(g_now.at); play_current(); return; }   /* paused, by a Muse that has gone */
#endif
	if (g_held) {                        /* pressed again while held: stays paused */
		g_held = g_asked = false;
		return;
	}
	if (playing) {
		g_asked = false;
		g_pause_sent = plat_now_ms() | 1;
		sendf("PAUSE");
	} else if (g_now.state == MU_PAUSED || recent) {
		int t = muq_current(&g_order);

		g_asked = true;
		g_pause_sent = 0;
		if (g_now.state == MU_PAUSED && g_resume_hold && t >= 0 && t < g_qn && g_resume_hold(g_q[t])) {
			g_held = true;
			return;
		}
		if (g_before_heard) g_before_heard();   /* see play_current */
		rewind_resume();
		sendf("RESUME");
	}
	else if (g_qn > 0 && !(g_play_stopped && g_play_stopped())) play_current();
}

void musec_on_before_heard(void (*fn)(void)) { g_before_heard = fn; }
void musec_on_resume(bool (*hold)(const char *rel)) { g_resume_hold = hold; }
void musec_on_play_stopped(bool (*fn)(void)) { g_play_stopped = fn; }

void musec_resume_release(int index, double at)
{
	if (!g_held) return;
	g_held = false;
	if (index < 0 || index >= g_qn || !g_order.order) {
		if (g_before_heard) g_before_heard();
		rewind_resume();
		sendf("RESUME");
		return;
	}
	g_order.pos = index;                 /* a book: in order, so position is file */
	at -= rewind_due();
	g_start_at = at > 0 ? at : 0;
	play_current();
}
void musec_on_arrive(void (*fn)(const char *sink)) { g_on_arrive = fn; }
void musec_on_state(void (*fn)(mu_state st)) { g_on_state = fn; }

bool musec_heard(void) { return g_now.state == MU_PLAYING || g_asked; }
bool musec_asked(void) { return g_asked; }
bool musec_asked_stream(void) { return g_asked && g_play_remote; }
bool musec_fetching(void) { return g_wait_remote; }
void musec_start_at(double at) { g_start_at = at > 0 ? at : 0; }

void musec_sink(const char *device)
{
	const char *dev = device && device[0] ? device : "default";

	if (g_fd < 0 || !g_sink_said[0]) return;   /* not connected, or not heard from */
	if (!strcmp(dev, g_sink_sent)) return;
	snprintf(g_sink_sent, sizeof g_sink_sent, "%s", dev);
	g_sink_ms = plat_now_ms();
	g_sink_waiting = true;
	sendf("SINK\tdevice=%s", dev);
	fprintf(stderr, "muse: sink -> %s\n", dev);
}

void musec_sink_again(void)
{
	/* Forget what was asked, so the next musec_sink sends even an unchanged
	 * device. Only while connected and heard from: an empty ask otherwise
	 * means "not known yet", which the SINK answer fills in. */
	if (g_fd >= 0 && g_sink_said[0]) g_sink_sent[0] = '\0';
}

bool musec_sink_settled(void)
{
	/* The daemon answers a SINK after its retries, which are a second at
	 * most; a little over that, and it is taken as done either way. */
	if (g_fd < 0 || !g_sink_waiting) return true;
	return plat_now_ms() - g_sink_ms > 1200;
}

const char *musec_sink_now(void)
{
	/* Not while a SINK is unanswered: until then it is the device before -
	 * the same stale-report trouble as Diatom's, see aout_send in main.c. */
	return g_fd >= 0 && g_sink_said[0] && !g_sink_waiting ? g_sink_said : "";
}

void musec_next(void)
{
	if (g_book && g_nch > 1) {
		int c = musec_chapter_now();

		if (c + 1 < g_nch) { seek_to(g_ch_at[c + 1]); return; }
	}
	if (muq_next(&g_order) >= 0) play_current();
}

/* Seek, and hold the shown position there until the daemon says it landed:
 * see the POS case in event(). */
static void seek_to(double t)
{
	g_now.at = t;                  /* shown at once, confirmed by a POS */
	g_seeking = true;
	g_seek_to = t;
	g_seek_ms = plat_now_ms();
	sendf("SEEK\tat=%.1f", t);
}

void musec_prev(void)
{
	/* The way every player does it: three seconds in, "back" means the start
	 * of this track; before that it means the one before - and where there is
	 * none before, the start of this one again. */
	if (g_book && g_nch > 1) {
		int c = musec_chapter_now();
		double into = c >= 0 ? g_now.at - g_ch_at[c] : 0;

		if (c >= 0 && into > 3.0) { seek_to(g_ch_at[c]); return; }
		if (c > 0)                { seek_to(g_ch_at[c - 1]); return; }
	}
	if (g_now.at > 3.0 || muq_prev(&g_order) < 0) seek_to(0);
	else play_current();
}

void musec_seek_by(double delta)
{
	double t = g_now.at + delta;

	if (g_now.state != MU_PLAYING && g_now.state != MU_PAUSED) return;
	if (t < 0) t = 0;
	if (g_now.len > 0 && t > g_now.len - 1) t = g_now.len - 1;
	seek_to(t);
}

/* A seek sent and not yet landed: a held Seek waits for it before its next
 * snippet, so a stream's slow seeks do not queue up (plorpos-5eq.3). */
bool musec_seek_pending(void)
{
	return g_seeking && plat_now_ms() - g_seek_ms < 3000;
}

void musec_jump_at(int i, double at)
{
	if (i < 0 || i >= g_qn || !g_order.order) return;
	if (at < 0) at = 0;
	if (i == g_order.pos && g_now.state == MU_PLAYING) { seek_to(at); return; }
	g_order.pos = i;
	g_start_at = at;
	play_current();
}

void musec_stop(void)
{
	g_wait_remote = false;
	g_asked = false;                    /* the "stopped" it brings is the answer */
	sendf("STOP");
}

void musec_forget(void)
{
	musec_stop();
	queue_set(NULL, 0, 0, 0, false, 1.0, "", "");
	g_asked = g_held = false;
	g_now.state = MU_STOPPED;                 /* the daemon says so a moment later */
	g_now.title[0] = g_now.artist[0] = g_now.album[0] = g_now.codec[0] = '\0';
	g_title_wait[0] = '\0';
	g_now.index = g_now.count = 0;
	g_now.at = g_now.len = 0;
}

bool musec_cover_ask(const char *track, const char *base)
{
	if (strpbrk(track, "\t\n") || strpbrk(base, "\t\n")) return false;
	if (!connected()) return false;
	sendf("COVER\tpath=%s/%s\tbase=%s", g_root, track, base);
	return g_fd >= 0;
}

bool musec_cover_take(char *base, size_t bn, char *file, size_t fn)
{
	if (g_cov_n == 0) return false;
	snprintf(base, bn, "%s", g_cov[g_cov_head].base);
	snprintf(file, fn, "%s", g_cov[g_cov_head].file);
	g_cov_head = (g_cov_head + 1) % COVER_RING;
	g_cov_n--;
	return true;
}

/* LYRICS (plorpos-au1t): a card file's own lyrics into `out`; the answer
 * is taken once (g_lyr_have, g_lyr_ok, above). */
bool musec_lyrics_ask(const char *track, const char *out)
{
	if (strpbrk(track, "\t\n") || strpbrk(out, "\t\n") || !connected()) return false;
	g_lyr_have = false;
	sendf("LYRICS\tpath=%s/%s\tout=%s", g_root, track, out);
	return g_fd >= 0;
}

int musec_lyrics_take(void)
{
	if (!g_lyr_have) return 0;
	g_lyr_have = false;
	return g_lyr_ok ? 1 : -1;
}

bool musec_year_ask(const char *track)
{
	if (strpbrk(track, "\t\n")) return false;
	if (!connected()) return false;
	sendf("YEAR\tpath=%s/%s", g_root, track);
	return g_fd >= 0;
}

bool musec_year_take(char *track, size_t n, int *year)
{
	size_t r = strlen(g_root);
	const char *p = g_year_path;

	if (!g_year_have) return false;
	g_year_have = false;
	if (!strncmp(p, g_root, r) && p[r] == '/') p += r + 1;
	snprintf(track, n, "%s", p);
	*year = g_year;
	return true;
}

bool musec_artist_ask(const char *dir)
{
	if (strpbrk(dir, "\t\n")) return false;
	if (!connected()) return false;
	sendf("ARTIST\tdir=%s/%s", g_root, dir);
	return g_fd >= 0;
}

bool musec_artist_take(char *dir, size_t dn, char *name, size_t nn)
{
	size_t root = strlen(g_root);
	const char *d;

	if (g_art_n == 0) return false;
	d = g_art[g_art_head].dir;
	/* Handed back as it was asked, under the music root. */
	if (!strncmp(d, g_root, root) && d[root] == '/') d += root + 1;
	snprintf(dir, dn, "%s", d);
	snprintf(name, nn, "%s", g_art[g_art_head].name);
	g_art_head = (g_art_head + 1) % ARTIST_RING;
	g_art_n--;
	return true;
}

unsigned musec_queue_generation(void)
{
	return g_queue_generation;
}

const char *musec_track(int i)
{
	return i >= 0 && i < g_qn ? g_q[g_order.order[i]] : NULL;
}

const char *musec_upcoming(void)
{
	return musec_upcoming_n(1);
}

const char *musec_upcoming_n(int k)
{
	int t = muq_upcoming_n(&g_order, k);

	return t >= 0 && t < g_qn ? g_q[t] : NULL;
}

void musec_set_mode(muq_mode m)
{
	if ((int)m < 0 || m >= MUQ_MODES) m = MUQ_IN_ORDER;
	g_mode = m;
	if (g_book) return;                  /* see musec_play */
	muq_set_mode(&g_order, m);
	g_now.index = g_order.pos;
}

bool musec_is_book(void) { return g_book; }
bool musec_is_mix(void) { return g_qn > 0 && g_order.mix; }

void musec_set_speed(double x)
{
	if (x < 0.5 || x > 2.0) return;
	g_speed = x;
	g_now.speed = x;
	if (g_now.state == MU_PLAYING || g_now.state == MU_PAUSED) sendf("SPEED\tx=%.2f", x);
}

double musec_speed(void) { return g_speed; }

int musec_chapters(void) { return g_nch; }

double musec_chapter_at(int i) { return i >= 0 && i < g_nch ? g_ch_at[i] : 0; }

const char *musec_chapter_title(int i) { return i >= 0 && i < g_nch ? g_ch_title[i] : ""; }

int musec_chapter_now(void)
{
	int i, c = -1;

	/* Half a second of slack: a seek to a chapter's start is shown at once
	 * and confirmed a moment later, and should read as that chapter. */
	for (i = 0; i < g_nch; i++)
		if (g_ch_at[i] <= g_now.at + 0.5) c = i;
	return c;
}

bool musec_end_cut(void)
{
	return g_end_cut;
}

void musec_stop_after(bool on) { g_stop_after = on; }

bool musec_take_stopped_after(void)
{
	bool r = g_stopped_after;

	g_stopped_after = false;
	return r;
}

bool musec_take_ran_out(void)
{
	bool r = g_ran_out;

	g_ran_out = false;
	return r;
}

muq_mode musec_mode(void) { return g_mode; }

const mu_now *musec_now(void) { return &g_now; }

const char *musec_path(void)
{
	int t = muq_current(&g_order);

	if (g_now.state == MU_OFF || g_now.state == MU_STOPPED) return "";
	return t >= 0 && t < g_qn ? g_q[t] : "";
}

bool musec_playing(void) { return g_now.state == MU_PLAYING; }

bool musec_stuck(unsigned ms)
{
	static double last = -1;
	static unsigned since;
	unsigned now = plat_now_ms();

	if (g_now.state != MU_PLAYING || g_now.at != last) {
		last = g_now.at;
		since = now;
		return false;
	}
	return now - since >= ms;
}
