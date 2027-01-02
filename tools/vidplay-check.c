/* SPDX-License-Identifier: MIT */
/* A play from its ask to its result (src/vidplay.c, plorpos-b94k.48), against a
 * source and a player made up here: the one beside everything else as muse_poll
 * ticks it, and the steps the full screen's loop takes. */
#include "../src/video/session.h"
#include "../src/vidplay.h"
#include "../src/video/session.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int fails, runs;
#define OK(c, ...) do { runs++; if (!(c)) { fails++; printf("  !! %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

/* ---- a source: what was asked of it, in a line ---- */

static char g_log[2000];
static int g_ready;                  /* what play_poll says */
static vid_play g_p;
static bool g_two;                   /* it has tracks to choose from */

static void note(const char *f, const char *a, long b)
{
	size_t n = strlen(g_log);

	snprintf(g_log + n, sizeof g_log - n, f, a, b);
}
static bool was(const char *w)
{
	bool same = !strcmp(g_log, w);

	if (!same) printf("  is: %s\n", g_log);
	g_log[0] = '\0';
	return same;
}

static bool ready(void) { return true; }
static const char *why(void) { return "no answer"; }
static void play_as(const vid_item *it, long ms, const vid_track *a, const vid_track *u)
{
	note("ask %s %ld", it->id, ms);
	if (it->at_ms < 0) note(" same%s", "", 0);
	if (a) note(" a:%s", a->id[0] ? a->id : a->lang, 0);
	if (u) note(" s:%s", u->id[0] ? u->id : u->lang[0] ? u->lang : "-", 0);
	note(";%s", "", 0);
	g_p.start_ms = ms;
}
static int play_poll(vid_play *o) { if (g_ready == 1) *o = g_p; return g_ready; }
static void play_cancel(void) { note("cancel;%s", "", 0); }
static void report(const vid_item *it, const vid_play *p, bool z, long at, long len)
{
	(void)p; (void)len;
	note(z ? "paused %s %ld;" : "at %s %ld;", it->id, at);
}
static void stopped(const vid_item *it, const vid_play *p, long at, long len, bool done)
{
	(void)p; (void)len;
	note(done ? "done %s %ld;" : "stopped %s %ld;", it->id, at);
}
static const vid_track AUD[] = { { "a1", "English", true, "eng" }, { "a2", "Spanish", false, "spa" } };
static const vid_track SUB[] = { { "", "Off", true, "off" }, { "s1", "French", false, "fre" } };
static int auds(const vid_track **o) { *o = AUD; return g_two ? 2 : 0; }
static int subs(const vid_track **o) { *o = SUB; return g_two ? 2 : 0; }

static const vid_src S2 = { .name = "X", .ready = ready, .why = why, .play_as = play_as, .play_poll = play_poll, .play_cancel = play_cancel,
                            .report = report, .stopped = stopped, .auds = auds, .subs = subs };
static int g_next;                   /* next_poll's; its answer is the episode "e2" */
static void next_ask(const vid_item *it) { note("next? %s;", it->id, 0); }
static vid_item item(const char *id, vid_kind k);
static int next_poll(vid_item *out) { if (g_next == 1) *out = item("e2", VK_EPISODE); return g_next; }
static const vid_src S = { .next_ask = next_ask, .next_poll = next_poll, .name = "X", .ready = ready, .why = why, .play_as = play_as, .play_poll = play_poll, .play_cancel = play_cancel,
                           .report = report, .stopped = stopped, .auds = auds, .subs = subs, .beside = &S2 };

/* The server a card file came from: its own play and the one beside it. */
static void o_report(const vid_item *it, const vid_play *p, bool z, long at, long len) { (void)p; (void)z; (void)len; note("also %s %ld;", it->id, at); }
static void o_stopped(const vid_item *it, const vid_play *p, long at, long len, bool d) { (void)p; (void)d; (void)len; note("also stopped %s %ld;", it->id, at); }
static void o_wrong(const vid_item *it, const vid_play *p, long at, long len, bool d) { (void)p; (void)d; (void)len; note("WRONG %s %ld;", it->id, at); }
static const vid_src O2 = { .name = "O", .report = o_report, .stopped = o_stopped };
static const vid_src O = { .name = "O", .report = o_report, .stopped = o_wrong, .beside = &O2 };
const vid_src *vid_server_of(const char *path, vid_item *out)
{
	(void)path;
	memset(out, 0, sizeof *out);
	snprintf(out->id, sizeof out->id, "there");
	return &O;
}

/* ---- a player ---- */

static char g_status[] = "/tmp/vidplay-XXXXXX";
static bool g_on, g_nostart, g_exits;
static int g_rc, g_starts;
static char g_said[200], g_notice[80];
static bool g_paused;

static void status(const char *t)
{
	FILE *f = fopen(g_status, "w");

	if (f) { fputs(t, f); fclose(f); }
}

static unsigned g_now = 1000;
static void tick(void) { vpb_tick(g_now += 100); }

static bool start(vid_on *o)
{
	unlink(g_status);
	vpb_tick(g_now += 1000);             /* as from a loop it runs: nothing */
	if (g_nostart) return false;
	g_starts++;
	g_on = true;
	g_exits = false;
	g_paused = o->paused;
	snprintf(g_notice, sizeof g_notice, "%s", o->notice ? o->notice : "");
	note("player %s %ld;", o->it.id, o->p.start_ms);
	return true;
}
static bool over(int *rc)
{
	if (!g_exits) return false;
	*rc = g_rc;
	g_on = false;
	return true;
}
static void stop(void) { g_on = false; note("end%s;", "", 0); }
static void say(const char *m) { snprintf(g_said, sizeof g_said, "%s", m); }
static bool g_auto;
static bool autonext(void) { return g_auto; }
static const vpb_ops OPS = { g_status, start, over, stop, say, autonext };

static char g_al[VPL_LANG], g_sl[VPL_LANG];
static int g_kept;
static void keep(bool subs) { (void)subs; g_kept++; }
static const vpl_langs LANGS = { g_al, g_sl, keep };

static vid_item item(const char *id, vid_kind k)
{
	vid_item it = { .kind = k, .dur_ms = 100000 };

	snprintf(it.id, sizeof it.id, "%s", id);
	return it;
}

static void fresh(bool conv)
{
	vpb_stop();
	g_log[0] = g_said[0] = g_notice[0] = '\0';
	memset(&g_p, 0, sizeof g_p);
	g_p.converted = conv;
	g_p.dur_ms = 100000;
	g_ready = 1;
	g_two = conv;
	g_nostart = g_exits = g_on = false;
	g_rc = 0;
	g_al[0] = g_sl[0] = '\0';
	g_kept = 0;
	g_now += 60000;
}

static void play(const char *id, long ms) { vid_item it = item(id, VK_MOVIE); vpb_play(&OPS, &S, false, &LANGS, &it, ms, NULL, g_now); }
static void ends(const char *t, int rc) { status(t); g_rc = rc; g_exits = true; tick(); }
static void begun(bool conv) { fresh(conv); play("film", 20000); tick(); status("state=playing\nat_ms=30000\nlen_ms=100000\n"); tick(); g_log[0] = '\0'; }

static void beside(void)
{
	vid_item it;

	/* asked for, on, told of once a second, seen to its end */
	fresh(true);
	g_ready = 0;
	OK(vpb_is() == VPB_OFF && !vpb_on(), "nothing on");
	play("film", 20000);
	OK(vpb_is() == VPB_ASKED && !strcmp(vpb_on()->it.id, "film"), "asked for");
	tick(); tick();
	OK(vpb_is() == VPB_ASKED && was("ask film 20000;"), "it waits, and asks once");
	g_ready = 1;
	tick();
	OK(vpb_is() == VPB_ON && was("player film 20000;"), "it has its player");
	status("state=loading\nat_ms=20000\n");
	tick();
	OK(was(""), "loading: nothing to tell");
	status("state=playing\nat_ms=21000\nlen_ms=100000\n");
	for (int i = 0; i < 9; i++) tick();
	OK(was("at film 21000;"), "told once in a second");
	status("state=paused\nat_ms=22000\nlen_ms=100000\n");
	tick();
	OK(was("paused film 22000;") && vpb_on()->st.state == VPL_PAUSED, "a pause at once");
	ends("state=ended\nat_ms=100000\nlen_ms=100000\n", 0);
	OK(vpb_is() == VPB_OFF && was("done film 100000;") && !g_said[0], "the end: %s", g_said);
	tick();
	OK(was(""), "and nothing after it");

	/* left in the middle */
	begun(true);
	ends("state=paused\nat_ms=40000\nlen_ms=100000\n", 0);
	OK(vpb_is() == VPB_OFF && was("stopped film 40000;") && !g_said[0], "left: %s", g_said);

	/* what goes wrong */
	begun(false);
	ends("state=failed\nat_ms=0\nwhy=It broke\n", 1);
	OK(vpb_is() == VPB_OFF && was("stopped film 20000;") && !strcmp(g_said, "It broke"), "failed: %s", g_said);
	begun(false);
	ends("state=playing\nat_ms=50000\nlen_ms=100000\n", -1);
	OK(was("stopped film 50000;") && strstr(g_said, "unexpectedly"), "killed: %s", g_said);
	begun(false);
	ends("state=ended\nat_ms=50000\nlen_ms=100000\n", 0);
	OK(was("stopped film 50000;") && strstr(g_said, "incomplete"), "a file cut short: %s", g_said);
	fresh(false);
	g_ready = -1;
	play("film", 0);
	tick();
	OK(vpb_is() == VPB_OFF && was("ask film 0;cancel;") && !strcmp(g_said, "no answer"), "never opened: %s", g_said);
	fresh(false);
	g_nostart = true;
	play("film", 20000);
	tick();
	OK(vpb_is() == VPB_OFF && was("ask film 20000;stopped film 20000;") && strstr(g_said, "started"), "no player: %s", g_said);

	/* the conversion is lost: a new one from there, but not twice in a row */
	begun(true);
	ends("state=failed\nat_ms=45000\nlen_ms=100000\ngone=1\n", 1);
	OK(vpb_is() == VPB_ASKED && was("stopped film 45000;ask film 45000 same;") && !g_said[0], "asked for again");
	tick();
	OK(vpb_is() == VPB_ON && was("player film 45000;"), "and on");
	ends("state=failed\nat_ms=46000\nlen_ms=100000\ngone=1\nwhy=Lost\n", 1);
	OK(vpb_is() == VPB_OFF && was("stopped film 46000;") && !strcmp(g_said, "Lost"), "lost at once: over: %s", g_said);
	begun(true);
	ends("state=failed\nat_ms=45000\nlen_ms=100000\ngone=1\n", 1);
	tick();
	g_now += 20000;
	ends("state=failed\nat_ms=60000\nlen_ms=100000\ngone=1\n", 1);
	OK(vpb_is() == VPB_ASKED, "lost again after a while: again");
	g_ready = -1;                        /* the server is gone too */
	tick();
	OK(vpb_is() == VPB_OFF && !strcmp(g_said, "no answer"), "and no server: %s", g_said);

	/* other tracks */
	begun(true);
	ends("state=paused\nat_ms=45000\nlen_ms=100000\naud=2\nswap=1\n", 0);
	OK(vpb_is() == VPB_ASKED && was("stopped film 45000;ask film 45000 same a:a2;"), "the sound picked");
	OK(!strcmp(vpb_on()->change, "Changing audio..."), "and what it waits for");
	tick();
	OK(vpb_is() == VPB_ON && g_paused && !g_notice[0], "paused as it was");
	status("state=playing\nat_ms=45000\nlen_ms=100000\n");
	tick();
	ends("state=paused\nat_ms=46000\nlen_ms=100000\nalang=spa\n", 0);
	OK(vpb_is() == VPB_OFF && !strcmp(g_al, "spa") && g_kept == 1, "its language is kept: %s", g_al);
	begun(true);
	ends("state=playing\nat_ms=45000\nlen_ms=100000\nsub=2\nswap=1\n", 0);
	g_log[0] = '\0';
	g_ready = -1;
	tick();
	OK(vpb_is() == VPB_ASKED && was("cancel;ask film 45000 same a:a1 s:off;"), "refused: the old ones");
	g_ready = 1;
	tick();
	OK(vpb_is() == VPB_ON && !strcmp(g_notice, "The change did not work") && !g_said[0], "said over the picture");

	/* in the last tenth: the place told, not seen yet (plorpos-b94k.45) */
	begun(true);
	ends("state=playing\nat_ms=95000\nlen_ms=100000\naud=2\nswap=1\n", 0);
	OK(was("stopped film 95000;ask film 95000 same a:a2;"), "a change near the end: %s", g_log);
	tick();
	g_log[0] = '\0';
	ends("state=failed\nat_ms=95000\nlen_ms=100000\nwhy=No\n", 1);
	OK(was("stopped film 95000;ask film 95000 same a:a1 s:off;"), "nor when the new ones never come: %s", g_log);

	/* dropped before a picture, as in a long sleep: the pick again, then the old */
	g_now += 20000;
	begun(true);
	ends("state=playing\nat_ms=45000\nlen_ms=100000\naud=2\nswap=1\n", 0);
	tick();
	g_log[0] = '\0';
	ends("state=failed\nat_ms=45000\nlen_ms=100000\ngone=1\n", 1);
	OK(was("stopped film 45000;ask film 45000 same a:a2;"), "the pick once more: %s", g_log);
	tick();
	g_log[0] = '\0';
	ends("state=failed\nat_ms=45000\nlen_ms=100000\ngone=1\n", 1);
	OK(was("stopped film 45000;ask film 45000 same a:a1 s:off;"), "and then the old ones: %s", g_log);

	/* picked, and left before it was taken: the language is kept */
	begun(true);
	ends("state=paused\nat_ms=45000\nlen_ms=100000\naud=2\n", 0);
	OK(vpb_is() == VPB_OFF && !strcmp(g_al, "spa") && g_kept == 1, "left with a pick: %s %d", g_al, g_kept);

	/* two asks at once, and a stop: the first is forgotten, no player for it */
	fresh(true);
	g_ready = 0;
	g_starts = 0;
	play("one", 0);
	tick();
	play("two", 0);
	OK(was("ask one 0;cancel;ask two 0;"), "one at a time");
	g_ready = 1;
	tick();
	OK(g_starts == 1 && !strcmp(vpb_on()->it.id, "two"), "the last");
	fresh(true);
	g_ready = 0;
	g_starts = 0;
	play("one", 0);
	tick();
	OK(vpb_stop() == -1 && vpb_is() == VPB_OFF && was("ask one 0;cancel;"), "stopped while asked for");
	g_ready = 1;
	tick();
	OK(!g_starts && !g_said[0], "it does not come later");
	begun(true);
	ends("state=failed\nat_ms=45000\nlen_ms=100000\ngone=1\n", 1);
	g_log[0] = '\0';
	vpb_stop();
	OK(vpb_is() == VPB_OFF && was("cancel;"), "stopped between two conversions: its place was told");

	/* one that is on makes way */
	begun(true);
	OK(vpb_stop() == 30000 && !g_on && was("end;stopped film 30000;"), "stopped, its place told");
	OK(vpb_stop() == -1 && was(""), "once");
	begun(true);
	play("other", 0);
	OK(!g_on && was("end;stopped film 30000;ask other 0;"), "told before the next is asked for");

	/* a server's file from the card: its play beside, not the one a screen has */
	fresh(false);
	it = item("file", VK_MOVIE);
	vpb_play(&OPS, &S, true, &LANGS, &it, 0, NULL, g_now);
	tick();
	status("state=playing\nat_ms=30000\nlen_ms=100000\n");
	tick();
	ends("state=paused\nat_ms=31000\nlen_ms=100000\n", 0);
	OK(was("ask file 0;player file 0;at file 30000;also there 30000;stopped file 31000;also stopped there 31000;"), "both told");
}

/* The episode after it, which the player offers and the launcher asks for. */
static void after(void)
{
	static const char END[] = "state=ended\nat_ms=100000\nlen_ms=100000\nnext=1\n";
	vid_item it = item("e1", VK_EPISODE);

#define E1() do { fresh(true); vpb_play(&OPS, &S, false, &LANGS, &it, 0, NULL, g_now); tick(); } while (0)
	g_auto = true;
	g_next = 1;
	E1();
	OK(vpb_is() == VPB_ON && vpb_next() && !strcmp(vpb_next()->id, "e2") && was("next? e1;ask e1 0;player e1 0;"), "known before it starts");
	status("state=ended\nat_ms=100000\nlen_ms=100000\n");     /* offered */
	tick();
	OK(vpb_is() == VPB_ON && was(""), "nothing asked for while it is offered");
	ends(END, 0);
	OK(vpb_is() == VPB_ASKED && was("done e1 100000;next? e2;ask e2 0;") && !strcmp(vpb_on()->it.id, "e2"), "reported, then the next");
	tick();
	OK(was("player e2 0;") && !g_paused, "it plays");
	E1();
	ends("state=ended\nat_ms=100000\nlen_ms=100000\n", 0);
	OK(vpb_is() == VPB_OFF && !strcmp(g_log, "next? e1;ask e1 0;player e1 0;done e1 100000;"), "cancelled: %s", g_log);
	E1();
	g_auto = false;                      /* turned off during it */
	ends(END, 0);
	OK(vpb_is() == VPB_OFF, "not wanted any more");
	E1();
	OK(!vpb_next() && was("ask e1 0;player e1 0;"), "off: not looked for");
	g_auto = true;
	g_next = 0;                          /* no answer to it */
	E1();
	OK(vpb_is() == VPB_ASKED, "waits a moment for it");
	for (int i = 0; i < 6; i++) tick();
	OK(vpb_is() == VPB_ON && !vpb_next(), "then goes without");
	g_next = -1;
	E1();
	OK(vpb_is() == VPB_ON && !vpb_next(), "the last one");
	g_next = 1;
	E1();
	ends("state=failed\nat_ms=45000\nlen_ms=100000\ngone=1\n", 1);
	g_log[0] = '\0';
	tick();
	OK(vpb_next() && was("player e1 45000;"), "a new conversion of it: still known");
	fresh(true);
	g_ready = 0;
	vpb_play(&OPS, &S, false, &LANGS, &it, 0, NULL, g_now);
	tick();
	vpb_hold();                          /* slept, or Muse began */
	g_ready = 1;
	tick();
	OK(vpb_is() == VPB_ON && g_paused, "held while it was asked for: paused");
	g_auto = false;
	fresh(true);
#undef E1
}

/* It slept, or Muse began (plorpos-b94k.53): paused whatever player comes, until a finger. */
static void held(void)
{
	static const char GONE[] = "state=failed\nat_ms=45000\nlen_ms=100000\ngone=1\n";
	vid_item it = item("e1", VK_EPISODE);

	fresh(true);
	g_ready = 0;
	play("film", 0);
	tick();
	vpb_hold();
	g_ready = 1;
	tick();
	ends("state=failed\nat_ms=0\nlen_ms=100000\ngone=1\n", 1);
	tick();
	OK(vpb_is() == VPB_ON && g_paused, "held while asked for, that conversion gone: the new one paused");
	begun(true);
	status("state=loading\nat_ms=45000\nlen_ms=100000\n");
	tick();
	vpb_hold();
	ends(GONE, 1);
	tick();
	OK(vpb_is() == VPB_ON && g_paused, "held while it reconnects: paused");
	begun(true);
	vpb_hold();
	status("state=playing\nat_ms=45000\nlen_ms=100000\ntouches=1\n");
	tick();
	ends(GONE, 1);
	tick();
	OK(vpb_is() == VPB_ON && !g_paused, "a finger played it since: it plays on");
	begun(true);
	vpb_hold();
	ends("state=failed\nat_ms=45000\nlen_ms=100000\ngone=1\ntouches=1\n", 1);
	tick();
	OK(vpb_is() == VPB_ON && !g_paused, "the finger that found it gone too");
	/* a swipe in from an edge, or a tap that pauses, ends no hold */
	begun(true);
	vpb_hold();
	status("state=paused\nat_ms=45000\nlen_ms=100000\ntouches=1\nedges=1\nedge=top\n");
	tick();
	ends("state=failed\nat_ms=45000\nlen_ms=100000\ngone=1\ntouches=1\npaused=1\n", 1);
	tick();
	OK(vpb_is() == VPB_ON && g_paused, "swiped, and gone: still paused");
	/* and a conversion gone while paused comes back paused, held or not */
	begun(true);
	ends("state=failed\nat_ms=45000\nlen_ms=100000\ngone=1\npaused=1\n", 1);
	tick();
	OK(vpb_is() == VPB_ON && g_paused, "gone while paused: paused");
	g_auto = true;
	g_next = 1;
	fresh(true);
	vpb_play(&OPS, &S, false, &LANGS, &it, 0, NULL, g_now);
	tick();
	vpb_hold();
	ends("state=ended\nat_ms=100000\nlen_ms=100000\nnext=1\n", 0);
	OK(vpb_is() == VPB_OFF, "held as it left for the next: that does not start");
	play("film", 0);
	tick();
	OK(!g_paused, "another picked: it plays");
	g_auto = false;
	fresh(true);
}

/* Muse and it: the one asked for last is heard (plorpos-b94k.53). */
static void muse(void)
{
	vpb_muse(false, false);
	begun(false);
	OK(!vpb_muse(false, false) && !vpb_yields(), "it alone");
	OK(!vpb_muse(true, false) && vpb_yields(), "Muse asked for: it makes way");
	status("state=paused\nat_ms=30000\nlen_ms=100000\n");
	tick();
	OK(!vpb_muse(true, true) && vpb_yields(), "and Muse plays");
	status("state=playing\nat_ms=30000\nlen_ms=100000\ntouches=1\n");
	tick();
	OK(vpb_muse(true, true) && !vpb_yields(), "a finger: Muse makes way");
	OK(!vpb_muse(false, false), "and has");

	fresh(false);
	vpb_muse(true, false);               /* its stream takes long */
	play("film", 0);
	OK(!vpb_muse(true, false) && !vpb_yields(), "picked since");
	tick();
	OK(vpb_is() == VPB_ON && !g_paused, "it starts playing");
	status("state=playing\nat_ms=1000\nlen_ms=100000\n");
	tick();
	OK(!vpb_muse(true, false) && !vpb_yields(), "and goes on");
	OK(vpb_muse(true, true) && !vpb_yields(), "when the music comes too, which is paused");
	vpb_muse(false, false);

	fresh(false);
	g_ready = 0;
	play("film", 0);
	vpb_muse(true, false);
	g_ready = 1;
	tick();
	OK(vpb_is() == VPB_ON && g_paused && vpb_yields(), "Muse asked for while it is: paused");
	vpb_muse(false, false);
	fresh(true);
}

/* Over 720p (plorpos-b94k.50): on a yes only, and nothing waits for nobody. */
static void asks(void)
{
	static const char END[] = "state=ended\nat_ms=100000\nlen_ms=100000\nnext=1\n";
	vid_item it = item("e1", VK_EPISODE);

#define HEAVY(H, ASKER) do { fresh(false); g_p.heavy = H; vpb_play(&OPS, &S, false, &LANGS, &it, 0, NULL, g_now); vpb_asker(ASKER); tick(); } while (0)
	g_auto = true;
	g_next = 1;
	HEAVY(true, true);
	tick();
	OK(vpb_doubt() && vpb_is() == VPB_ASKED && !g_on, "it waits for an answer");
	vpb_hold();
	vpb_sure();
	vpb_asker(false);
	tick();
	OK(!vpb_doubt() && vpb_is() == VPB_ON && !g_paused, "yes: it plays");
	ends(END, 0);
	tick();
	OK(vpb_is() == VPB_ON && !strcmp(vpb_on()->it.id, "e2") && !g_said[0], "and the next, not asked about");
	HEAVY(true, true);
	g_log[0] = '\0';
	vpb_stop();
	OK(!vpb_doubt() && vpb_is() == VPB_OFF && was("cancel;"), "no");
	HEAVY(true, false);
	OK(vpb_is() == VPB_OFF && !g_on && strstr(g_said, "720p"), "nobody there: not started: %s", g_said);
	HEAVY(false, true);
	vpb_asker(false);
	OK(vpb_is() == VPB_ON && !vpb_doubt(), "a light one: nothing to ask");
	g_p.heavy = true;
	ends(END, 0);
	g_log[0] = '\0';
	tick();
	OK(vpb_is() == VPB_OFF && was("cancel;") && strstr(g_said, "720p"), "the next is the first heavy one: not started: %s", g_said);
#undef HEAVY
	g_auto = false;
	fresh(true);
}

/* What was on beside goes on full screen, and settings changed meanwhile stay. */
static void beside_over(void)
{
	static const struct { long at; const char *st; } A[] = { { 3000, "playing" }, { 50000, "paused" }, { 95000, "playing" } };
	vid_item it = item("film", VK_MOVIE);
	char t[100];
	long ms;

	for (int i = 0; i < 3; i++) {
		fresh(true);
		play("film", 0);
		tick();
		snprintf(t, sizeof t, "state=%s\nat_ms=%ld\nlen_ms=100000\n", A[i].st, A[i].at);
		status(t);
		it.at_ms = ms = 1000;
		OK(vpb_has(&S, &it) && !vpb_has(&O, &it), "this one");
		vpb_take(&it, &ms);
		/* -1: not "where it was left", which the source answers with its own place */
		OK(!vpb_on() && ms == A[i].at && it.at_ms == -1, "from its very place: %ld, %ld", ms, it.at_ms);
	}
	begun(true);
	ends("state=failed\nat_ms=45000\nlen_ms=100000\ngone=1\n", 1);
	it.at_ms = ms = 1000;
	vpb_take(&it, &ms);
	OK(ms == 45000 && it.at_ms == -1, "between two conversions too: %ld", ms);
	fresh(true);
	g_ready = 0;
	play("film", 1000);
	it.at_ms = ms = 1000;
	vpb_take(&it, &ms);
	OK(ms == 1000 && it.at_ms == 1000, "only asked for: as it was");

	fresh(false);
	strcpy(g_sl, "eng");
	play("film", 0);
	tick();
	status("state=playing\nat_ms=5000\nlen_ms=100000\nslang=eng\nalang=\n");
	tick();
	strcpy(g_sl, "spa");
	strcpy(g_al, "fre");
	vpb_stop();
	OK(!strcmp(g_sl, "spa") && !strcmp(g_al, "fre") && !g_kept, "languages set meanwhile stay: %s, %s", g_sl, g_al);
}

/* What the full screen's loop asks for besides. */
static void screen(void)
{
	static vid_on o;
	vid_item a = item("e1", VK_EPISODE), b = item("e2", VK_EPISODE);
	vid_track none = { 0 };

	fresh(true);
	b.at_ms = 7000;
	vpl_begin(&o, &S, false, &LANGS, &a, 0, "s1");
	vpl_ask(&o);
	OK(was("ask e1 0 s:s1;"), "with subtitles picked before");
	OK(vpl_answer(&o, play_poll(&o.p)) == VPL_GO, "a play");
	vpl_ready(&o);
	OK(o.naud == 2 && o.nsub == 2, "its tracks");
	o.any = true;
	o.st = (vr_status){ .state = VPL_ENDED, .at_ms = 100000, .len_ms = 100000 };
	vpl_ended(&o);
	OK(o.done && vpl_result(&o, 0, false, 1) == VPL_OVER && !o.say, "no Autoplay Next");
	OK(vpl_result(&o, 0, true, 1) == VPL_NEXT, "Autoplay Next");
	o.st = (vr_status){ .state = VPL_PLAYING, .at_ms = 50000, .len_ms = 100000, .next = true, .aud = 2 };
	OK(vpl_result(&o, 0, false, 1) == VPL_NEXT, "Next Episode");
	g_log[0] = '\0';
	vpl_next(&o, &b);
	OK(!strcmp(g_al, "spa"), "a pick on the way to it is kept: %s", g_al);
	vpl_ask(&o);
	OK(was("ask e2 7000 a:spa;"), "by its language; an id was the last one's");
	OK(o.st.state == VPL_NONE && !o.st.at_ms && !o.st.next && !o.any && !o.p.url[0], "nothing of the last run");

	o.quit = true;
	o.st = (vr_status){ .state = VPL_PLAYING, .gone = true, .next = true };
	OK(vpl_result(&o, 0, true, 1) == VPL_OVER, "the menu's Quit is over");

	OK(vpl_answer(&o, 0) == VPL_OVER && !o.say && was("cancel;"), "B in the wait: nothing said");
	o.p = (vid_play){ .refused = true };
	o.want.has_aud = true;
	o.want.aud = none;
	o.change = "x";
	OK(vpl_answer(&o, 1) == VPL_GO && o.notice && !o.change, "played on with the server's own tracks");
}

#if defined(PLATFORM_ANDROID)
/* MediaCodec hung, and the player with it: on in software, once. */
static void hung(void)
{
	static vid_on o;
	vid_item a = item("e1", VK_EPISODE), b = item("e2", VK_EPISODE);
	vr_session s = { .status = g_status };
	char path[] = "/tmp/vidplay-check-ses.XXXXXX", text[4096] = "";
	int fd = mkstemp(path);
	FILE *f;

	fresh(true);
	vpl_begin(&o, &S, false, &LANGS, &a, 0, NULL);
	vpl_ask(&o);
	vpl_answer(&o, play_poll(&o.p));
	vpl_ready(&o);
	o.any = true;
	o.st = (vr_status){ .state = VPL_PAUSED, .at_ms = 50000, .len_ms = 100000 };
	vpl_ended(&o);
	OK(vpl_result(&o, VP_X_HUNG, true, 1) == VPL_AGAIN && o.soft && o.same && o.paused && o.start_ms == 50000 && o.notice, "on in software");
	s.soft = o.soft;
	OK(fd >= 0 && vr_write(path, &o.p, &s) && (f = fopen(path, "r")), "a session");
	OK(fread(text, 1, sizeof text - 1, f) > 0 && strstr(text, "\nsoft=1\n"), "which says so");
	fclose(f);
	close(fd);
	unlink(path);
	OK(vpl_result(&o, VP_X_HUNG, true, 1) == VPL_OVER && o.say, "not a second time");
	vpl_next(&o, &b);
	OK(!o.soft, "the next one in hardware again");
	o.quit = true;
	OK(vpl_result(&o, VP_X_HUNG, true, 1) == VPL_OVER && !o.soft, "nor after Quit");
}
#endif

/* The player went down in the video engine, or hung there: on from its place. */
static void engine(void)
{
	static const struct { int rc; bool hw, quit, on; } T[] = {
		{ -1, true, false, true }, { VP_X_HUNG, true, false, true }, { VP_X_HUNG_LEFT, true, false, false },
		{ -1, false, false, false }, { -1, true, true, false }, { 0, true, false, false }, { 1, true, false, false },
	};
	vid_item a = item("e1", VK_EPISODE);
	vid_on o;

	for (size_t i = 0; i < sizeof T / sizeof *T; i++) {
		fresh(true);
		vpl_begin(&o, &S, false, &LANGS, &a, 0, NULL);
		vpl_ask(&o);
		vpl_answer(&o, play_poll(&o.p));
		vpl_ready(&o);
		o.any = true;
		o.hw = T[i].hw;
		o.quit = T[i].quit;
		o.st = (vr_status){ .state = VPL_PAUSED, .at_ms = 50000, .len_ms = 100000 };
		vpl_ended(&o);
		OK((vpl_result(&o, T[i].rc, true, 1) == VPL_AGAIN) == T[i].on, "%d, engine %d, quit %d", T[i].rc, T[i].hw, T[i].quit);
		if (T[i].rc == VP_X_HUNG_LEFT) OK(!o.say, "left while it hung: nothing said");
		if (!T[i].on) continue;
		g_log[0] = '\0';
		vpl_ask(&o);
		OK(o.paused && o.notice && was("ask e1 50000 same;") && !o.hw, "from its place, and as it was");
		o.hw = o.any = true;
		o.st = (vr_status){ .state = VPL_PLAYING, .at_ms = 98000, .len_ms = 100000 };
		vpl_ended(&o);
		OK(vpl_result(&o, -1, true, 1) == VPL_AGAIN && o.start_ms == 94000 && !o.paused, "at its end: from %ld", o.start_ms);
	}
}

int main(void)
{
	int fd = mkstemp(g_status);

	if (fd < 0) { printf("vidplay-check: could not start\n"); return 1; }
	close(fd);
	beside();
	after();
	held();
	muse();
	asks();
	beside_over();
	screen();
#if defined(PLATFORM_ANDROID)
	hung();
#endif
	engine();
	unlink(g_status);
	if (fails) { printf("vidplay-check: %d of %d FAILED\n", fails, runs); return 1; }
	printf("vidplay-check: %d cases\n", runs);
	return 0;
}
