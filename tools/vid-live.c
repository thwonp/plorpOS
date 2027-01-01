/* SPDX-License-Identifier: MIT */
/* The server video sources (plorpos-b94k.4-.6) driven against a real server
 * from a PC, through the interface the launcher uses. Not part of `make
 * check`: it needs a server, and a card folder holding .userdata/shared/plex/
 * config or .userdata/shared/jellyfin/config from a device signed in to it.
 *
 *   vid-live <plex|jellyfin> <card folder> <command> ...
 *     list <continue|movies|shows|seasons|episodes|downloads> [parent id]
 *     poster <list> [parent]            the first few rows' posters
 *     play <id> <kind> <start s> [sub id | none | -] [audio id]   leaves it running: url in
 *                                        $VID_URL (0600), then waits for a line
 *     watch <id> <kind> <from s> <to s> <len s> <step s> [wait s] [sub id] [audio id]   plays that, reported, stopped
 *     mark <id> <kind> <on|off>
 *     next <id>
 *     dl <id> <kind> <orig|conv> <seconds, 0 to the end>
 *     season <id> [orig|conv|cancel]  what it comes to; queued or cancelled, idle goes on with it
 *     idle <seconds>                     only the tick: what a last run left
 *     cancel|del <id>
 * Titles are shown only with VID_TITLES=1; addresses and tokens never. */
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "../src/jellyfin.h"
#include "../src/net.h"
#include "../src/plex.h"
#include "../src/vidsrv.h"

static vid_caps_t CAPS = { 640, 480, 1500, 1080, 720, 12000, 5000, 0, 0, 0, 0, 0, 0 };
const vid_caps_t *vid_caps(void) { return &CAPS; }
const vid_caps_t *vid_caps_device(void) { return &CAPS; }
const vid_caps_t *vid_caps_beside(void) { return &CAPS; }

static const vid_src *S;
static unsigned t0;
static double since(void) { return (msrv_now_ms() - t0) / 1000.0; }
static const char *T(const char *s) { return getenv("VID_TITLES") ? s : s[0] ? "*" : ""; }

static vid_list_kind kind_of(const char *s)
{
	static const char *const K[] = { "continue", "movies", "shows", "seasons", "episodes", "downloads", "watchlist", "favmovies", "favshows" };
	int i;

	for (i = 0; i < VL_COUNT; i++) if (!strcmp(s, K[i])) return (vid_list_kind)i;
	exit(2);
}

static vid_item item(const char *id, const char *kind)
{
	vid_item it = { .kind = !strcmp(kind, "movie") ? VK_MOVIE : VK_EPISODE };

	snprintf(it.id, sizeof it.id, "%s", id);
	snprintf(it.title, sizeof it.title, "x");
	return it;
}

static int list(const char *k, const char *parent, bool refresh, const vid_item **rows)
{
	unsigned gen = 0, g = 0;
	int n = 0, first = -1;
	vid_state st;

	t0 = msrv_now_ms();
	S->sort((vid_sort)atoi(getenv("VID_SORT") ? getenv("VID_SORT") : "0"));
	S->ask(kind_of(k), parent, refresh);
	for (;;) {
		st = S->poll(rows, &n, &g);
		if (g != gen) { gen = g; if (n && first < 0) { first = n; printf("  first %d rows at %.2f s\n", n, since()); } }
		if (st == VS_DONE || st == VS_FAILED) break;
		usleep(16000);
	}
	printf("  %d rows, state %d, at %.2f s, %zu bytes a row; why: %s\n", n, (int)st, since(), sizeof(vid_item), S->why());
	return n;
}

static const char *g_aud;
static int play(const vid_item *it, long ms, const char *sub, vid_play *p)
{
	vid_track wa = { 0 }, ws = { 0 };
	int st, i, n;
	const vid_track *t;

	t0 = msrv_now_ms();
	if (g_aud) snprintf(wa.id, sizeof wa.id, "%s", g_aud);
	if (sub) snprintf(ws.id, sizeof ws.id, "%s", sub);
	S->play_as(it, ms, g_aud ? &wa : NULL, sub ? &ws : NULL);
	while (!(st = S->play_poll(p))) usleep(5000);
	printf("play %d at %.2f s: converted %d session %d start %ld len %ld sub '%s' on %d why: %s\n", st, since(),
	       p->converted, p->session[0] != 0, p->start_ms, p->dur_ms, st == 1 ? p->sub : "", p->sub_on, S->why());
	n = st == 1 ? S->subs(&t) : 0;
	for (i = 0; i < n; i++) printf("  sub %s%s%s\n", t[i].id[0] ? t[i].id : "-", t[i].on ? " on " : " ", T(t[i].label));
	n = st == 1 ? S->auds(&t) : 0;
	for (i = 0; i < n; i++) printf("  aud %s%s%s %s\n", t[i].id, t[i].on ? " on " : " ", t[i].lang, T(t[i].label));
	fflush(stdout);
	return st;
}

static void run(double s)
{
	unsigned t = msrv_now_ms();

	while (msrv_now_ms() - t < s * 1000) { S->tick(); usleep(16000); }
}

int main(int argc, char **argv)
{
	char shared[600];
	const char *cmd, *a[8] = { 0 };
	const vid_item *rows;
	int i, n;
	bool px;

	if (argc < 4) { fprintf(stderr, "see the top of tools/vid-live.c\n"); return 2; }
	px = !strcmp(argv[1], "plex");
	snprintf(shared, sizeof shared, "%s/.userdata/shared", argv[2]);
	cmd = argv[3];
	for (i = 4; i < argc && i < 12; i++) a[i - 4] = argv[i];
	if (getenv("VID_CAPS")) sscanf(getenv("VID_CAPS"), "%d,%d,%d,%d,%d", &CAPS.w, &CAPS.h, &CAPS.kbps, &CAPS.h264_h, &CAPS.hevc_h);
	if (px) { plex_init(argv[2], shared); vid_plex_init(argv[2], shared); S = vid_plex(); }
	else { jellyfin_init(argv[2], shared); vid_jellyfin_init(argv[2], shared); S = vid_jellyfin(); }
	if (getenv("VID_OFFLINE")) msrv_set_offline(px ? plex_src() : jellyfin_src(), true);
	printf("ready %d (Muse's own: %d)\n", S->ready(), px ? plex_ready() : jellyfin_ready());

	if (!strcmp(cmd, "list")) {
		n = list(a[0], a[1], getenv("VID_REFRESH") != NULL, &rows);
		for (i = 0; i < n; i++)
			if (i < 12 || i >= n - 3)
				printf("%d\t%s\tk%d s%d e%d y%d n%d dur %ld at %ld w%d dl%d %s| %s | %s\n", i, rows[i].id, rows[i].kind, rows[i].season,
				       rows[i].episode, rows[i].year, rows[i].count, rows[i].dur_ms / 1000, rows[i].at_ms / 1000,
				       rows[i].watched, rows[i].dl, rows[i].thumb[0] ? "art " : "", T(rows[i].show), T(rows[i].title));
	} else if (!strcmp(cmd, "poster")) {
		char p[900];
		int got = 0;
		struct stat st;

		n = list(a[0], a[1], false, &rows);
		if (n > 8) n = 8;
		t0 = msrv_now_ms();
		while (since() < 15 && got < n) {
			for (got = i = 0; i < n; i++) got += S->poster(&rows[i], p, sizeof p) || !rows[i].thumb[0];
			usleep(16000);
		}
		printf("%d of %d posters at %.2f s\n", got, n, since());
		for (i = 0; i < n; i++) if (S->poster(&rows[i], p, sizeof p) && stat(p, &st) == 0) printf("  %ld bytes\n", (long)st.st_size);
		if (n) printf("last: %s\n", p);
	} else if (!strcmp(cmd, "play")) {
		vid_item it = item(a[0], a[1]);
		vid_play p = { 0 };

		g_aud = a[4];
		if (a[3] && !strcmp(a[3], "-")) a[3] = NULL;
		if (play(&it, atol(a[2]) * 1000, a[3] ? strcmp(a[3], "none") ? a[3] : "" : NULL, &p) == 1) {
			const char *f = getenv("VID_URL");
			int fd = f ? open(f, O_WRONLY | O_CREAT | O_TRUNC, 0600) : -1;
			char b[8];

			if (fd >= 0) { dprintf(fd, "%s\n", p.url); close(fd); }
			if (read(0, b, sizeof b) < 0) {}
			t0 = msrv_now_ms();
			S->play_cancel();
			printf("cancel returned in %.3f s\n", since());
			run(2);
		}
	} else if (!strcmp(cmd, "watch")) {
		vid_item it = item(a[0], a[1]);
		vid_play p = { 0 };
		double from = atof(a[2]), to = atof(a[3]), len = atof(a[4]), step = atof(a[5]), at;

		g_aud = argc > 12 ? argv[12] : NULL;
		if (play(&it, (long)(from * 1000), a[6] && a[7] ? a[7] : "", &p) != 1) return 1;
		for (at = from; at < to; at += step) { S->report(&it, &p, false, (long)(at * 1000), (long)(len * 1000)); run(1); }
		S->report(&it, &p, true, (long)(at * 1000), (long)(len * 1000));
		run(1);
		t0 = msrv_now_ms();
		S->stopped(&it, &p, (long)(to * 1000), (long)(len * 1000), false);
		printf("stopped returned in %.3f s\n", since());
		run(a[6] ? atof(a[6]) : 4);
	} else if (!strcmp(cmd, "mark")) {
		vid_item it = item(a[0], a[1]);

		S->set_watched(&it, !strcmp(a[2], "on"));
		run(3);
	} else if (!strcmp(cmd, "next")) {
		vid_item it = item(a[0], "episode"), o;
		int st;

		t0 = msrv_now_ms();
		S->next_ask(&it);
		while (!(st = S->next_poll(&o))) usleep(5000);
		if (st == 1) printf("next at %.2f s: %s s%d e%d dl%d %s\n", since(), o.id, o.season, o.episode, o.dl, T(o.title));
		else printf("next: none, at %.2f s\n", since());
	} else if (!strcmp(cmd, "dl")) {
		vid_item it = item(a[0], a[1]);
		double s = atof(a[3]), shown = -9;
		char st[80], was[80] = "";

		t0 = msrv_now_ms();
		S->dl_add(&it, !strcmp(a[2], "orig"));
		while ((!s || since() < s)) {
			run(0.1);
			if (!S->dl_status(st, sizeof st)) break;
			if (strcmp(st, was) && since() - shown > 2) { printf("  %.1f s: %s\n", since(), st); shown = since(); }
			snprintf(was, sizeof was, "%s", st);
			fflush(stdout);
		}
		printf("%.1f s: idle %d; why: %s\n", since(), !S->dl_status(st, sizeof st), S->why());
		if (s && getenv("VID_CRASH")) _exit(9);
		run(1);
	} else if (!strcmp(cmd, "season")) {
		vid_item it = { .kind = VK_SEASON };
		vid_season o;
		int st;

		snprintf(it.id, sizeof it.id, "%s", a[0]);
		t0 = msrv_now_ms();
		S->season_ask(&it);
		while (!(st = S->season_poll(&o))) usleep(5000);
		printf("season %d at %.2f s: %d episodes, %d here, %d going, %d to do (%d heavy, %d never), %lld MB, converted %lld MB at most, %lld MB free; why: %s\n",
		       st, since(), o.n, o.here, o.going, o.todo, o.heavy, o.never, o.orig >> 20, o.conv >> 20, o.room >> 20, S->why());
		if (a[1] && !strcmp(a[1], "cancel")) printf("%d cancelled\n", S->season_cancel());
		else if (a[1]) printf("%d added\n", S->season_add(!strcmp(a[1], "orig")));
		run(1);
	} else if (!strcmp(cmd, "idle")) {
		double s = atof(a[0]);
		char st[80];

		t0 = msrv_now_ms();
		while (since() < s) { run(1); if (a[1] && !S->dl_status(st, sizeof st)) break; }
		printf("%.1f s: %s; why: %s\n", since(), S->dl_status(st, sizeof st) ? st : "idle", S->why());
	} else if (!strcmp(cmd, "cancel") || !strcmp(cmd, "del")) {
		vid_item it = item(a[0], "movie");

		if (cmd[0] == 'c') S->dl_cancel(&it);
		else printf("del %d\n", S->del(&it));
		run(1.5);
	} else return 2;
	return 0;
}
