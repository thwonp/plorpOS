/* SPDX-License-Identifier: MIT */
/* NOT SHIPPED: a server source with made-up films, for looking at Video's
 * screens and paths on the host (mk/shots.sh, make -f mk/native.mk VID_STUB=1).
 * Nothing here is compiled without VID_STUB, and a device build refuses it.
 *
 * TORTOS_VID_FAKE: "ok" (the default), "slow" (lists and plays take seconds,
 * lists come in pages), "fail" (nothing answers), "signin" (not signed in),
 * "empty" (a server with no videos). */
#ifdef VID_STUB
#if defined(__aarch64__) || defined(__arm__)
#error "VID_STUB is for the host only"
#endif

#include "platform_dev.h"
#include "ui.h"
#include "vid.h"
#include "vidmark.h"
#include "vidname.h"

#include <SDL_image.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define NMOV 60
#define NSHOW 9
#define NEP (NSHOW * 3 * 8)

static vid_item g_mov[NMOV], g_ep[NEP], g_rows[NMOV + NEP];
static int g_n;
static unsigned g_gen, g_due, g_play_due;
static vid_list_kind g_kind;
static vid_sort g_sort;
static char g_parent[64];
static vid_item g_next;
static int g_next_st, g_play;
static vid_play g_p;
static unsigned g_dl_at;
static vid_item *g_dl_it;                   /* the one on its way */

static unsigned now_ms(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return (unsigned)(t.tv_sec * 1000 + t.tv_nsec / 1000000);
}

static bool mode(const char *m)
{
	const char *e = getenv("TORTOS_VID_FAKE");

	return !strcmp(e ? e : "ok", m);
}

static void make(void)
{
	static const char *const A[] = { "The Last", "A Quiet", "Midnight", "Paper", "Iron", "Golden", "Lost", "Electric", "Winter", "Silent" };
	static const char *const B[] = { "Harbour", "Lighthouse", "Orchard of a Thousand Lanterns", "Signal", "Kingdom", "Parade" };
	static const char *const S[NSHOW] = { "Beacon Street", "Cold Water", "Department of Small Miracles and Lost Umbrellas", "Echo Park",
		"Foundry", "Glasshouse", "Night Ferry", "The Understudies", "Zero Hour Bakery" };

	if (g_mov[0].id[0]) return;
	for (int i = 0; i < NMOV; i++) {
		vid_item *m = &g_mov[i];

		m->kind = VK_MOVIE;
		snprintf(m->id, sizeof m->id, "m%d", i);
		snprintf(m->title, sizeof m->title, "%s %s", A[i % 10], B[i / 10]);
		snprintf(m->thumb, sizeof m->thumb, "%d", i);
		m->year = 1960 + i;
		m->dur_ms = (80 + i) * 60000L;
		if (i % 11 == 3) m->at_ms = m->dur_ms / 3;
		if (i % 7 == 1) m->watched = true;
		if (i % 9 == 4) m->dl = 1;
		if (i % 18 == 7) m->dl = -1;           /* given up: only the Downloads list says so */
	}
	for (int i = 0; i < NEP; i++) {
		vid_item *e = &g_ep[i];
		int sh = i / 24, se = i / 8 % 3 + 1, ep = i % 8 + 1;

		e->kind = VK_EPISODE;
		snprintf(e->id, sizeof e->id, "e%d", i);
		snprintf(e->title, sizeof e->title, ep == 3 ? "Episode 3" : "The One With the %s", B[ep % 6]);
		snprintf(e->show, sizeof e->show, "%s", S[sh]);
		snprintf(e->thumb, sizeof e->thumb, "%d", 100 + sh);
		e->season = se;
		e->episode = ep;
		e->dur_ms = 24 * 60000L;
		if (sh < 3 && se == 1 && ep < 4) e->watched = true;
		if (sh < 3 && se == 1 && ep == 4) e->at_ms = 9 * 60000L;
	}
}

static vid_item *real(const vid_item *it)
{
	int i = atoi(it->id + 1);

	return it->id[0] == 'm' ? &g_mov[i] : &g_ep[i];
}

static void fill(void)
{
	int sh = atoi(g_parent), se = strchr(g_parent, '/') ? atoi(strchr(g_parent, '/') + 1) : 0;

	g_n = 0;
	g_gen++;
	if (mode("empty")) return;
	if (vid_list_marks(g_kind)) {
		vid_item *m;

		g_n = vmk_rows("Plex", 0, g_kind, &m);
		if (g_n) memcpy(g_rows, m, sizeof *m * (size_t)g_n);
		free(m);
		if (g_kind != VL_WATCHLIST) vn_sort(g_rows, g_n, g_sort);
		return;
	}
	for (int i = 0; i < NMOV; i++)
		if (g_kind == VL_MOVIES || (g_kind == VL_CONTINUE && g_mov[i].at_ms) || (g_kind == VL_DOWNLOADS && g_mov[i].dl))
			{ g_rows[g_n] = g_mov[i]; if (g_kind != VL_DOWNLOADS && g_mov[i].dl < 0) g_rows[g_n].dl = 0; g_n++; }
	for (int i = 0; i < NEP; i++) {
		vid_item *e = &g_ep[i], *o;

		if ((g_kind == VL_CONTINUE && e->at_ms) || (g_kind == VL_DOWNLOADS && e->dl) ||
		    (g_kind == VL_EPISODES && i / 24 == sh && e->season == se)) { g_rows[g_n++] = *e; continue; }
		if ((g_kind != VL_SHOWS || i % 24) && (g_kind != VL_SEASONS || i % 8 || i / 24 != sh)) continue;
		o = &g_rows[g_n++];
		memset(o, 0, sizeof *o);
		o->kind = g_kind == VL_SHOWS ? VK_SHOW : VK_SEASON;
		snprintf(o->thumb, sizeof o->thumb, "%s", e->thumb);
		if (o->kind == VK_SHOW) {
			snprintf(o->id, sizeof o->id, "%d", i / 24);
			snprintf(o->title, sizeof o->title, "%s", e->show);
			o->year = 2000 + i / 24;
			o->count = 24;
		} else {
			snprintf(o->id, sizeof o->id, "%d/%d", sh, e->season);
			snprintf(o->title, sizeof o->title, "Season %d", e->season);
			snprintf(o->show, sizeof o->show, "%s", e->show);
			o->season = e->season;
			o->count = 8;
		}
	}
	if (g_kind == VL_MOVIES || g_kind == VL_SHOWS) vn_sort(g_rows, g_n, g_sort);
}

static int waiting(vid_item *out, int max)
{
	int n = 0;

	for (int i = 0; i < NMOV + NEP; i++) {
		vid_item *it = i < NMOV ? &g_mov[i] : &g_ep[i - NMOV];

		if (it->dl != 2 || it == g_dl_it) continue;
		if (n < max) out[n] = *it;
		n++;
	}
	return n;
}

static void dl_next(void)
{
	vid_item first;

	g_dl_it = NULL;
	if (waiting(&first, 1)) { g_dl_it = real(&first); g_dl_at = now_ms(); }
}

static bool f_ready(void) { return !mode("signin"); }
static const char *f_why(void) { return mode("fail") ? "The server did not answer." : ""; }

static void f_sort(vid_sort by) { g_sort = by; }
static void f_count(int *f, int *s, int *c) { *f = mode("empty") ? 0 : NMOV; *s = mode("empty") ? 0 : NSHOW; *c = 0; }

static void f_ask(vid_list_kind k, const char *p, bool refresh)
{
	(void)refresh;
	make();
	g_kind = k;
	snprintf(g_parent, sizeof g_parent, "%s", p ? p : "");
	fill();
	g_due = now_ms() + (mode("slow") ? 1500 : 0);
}

static vid_state f_poll(const vid_item **r, int *n, unsigned *gen)
{
	int late = (int)(now_ms() - g_due), show = g_n;

	if (g_dl_it && now_ms() - g_dl_at > 4000) { g_dl_it->dl = 1; dl_next(); fill(); }
	*r = g_rows;
	*gen = g_gen;
	*n = 0;
	if (mode("signin")) return VS_FAILED;
	if (mode("fail")) return VS_FAILED;
	if (late < 0) return VS_WAIT;
	if (mode("slow") && late < 6000 && g_n > 12) show = 12 + (g_n - 12) * (late / 1000) / 6;
	*n = show;
	*gen = g_gen * 1000 + (unsigned)show;
	return show < g_n ? VS_MORE : VS_DONE;
}

/* A poster of its own colour for each, as a BMP: 200x300. */
static bool f_poster(const vid_item *it, char *path, size_t n)
{
	enum { W = 200, H = 300 };
	unsigned char hd[54] = { 'B', 'M' }, px[W * 3];
	int k = atoi(it->thumb), size = W * H * 3 + 54;
	FILE *f;

	if (k % 8 == 5) return false;               /* some never come */
	mkdir("/tmp/vidfake", 0755);
	snprintf(path, n, "/tmp/vidfake/%d.bmp", k);
	if (access(path, R_OK) == 0) return true;
	if (!(f = fopen(path, "wb"))) return false;
	for (int i = 0; i < 4; i++) {
		hd[2 + i] = (unsigned char)(size >> 8 * i);
		hd[18 + i] = (unsigned char)(W >> 8 * i);
		hd[22 + i] = (unsigned char)(H >> 8 * i);
	}
	hd[10] = 54; hd[14] = 40; hd[26] = 1; hd[28] = 24;
	fwrite(hd, 1, 54, f);
	for (int y = 0; y < H; y++) {
		for (int x = 0; x < W; x++) {
			bool band = (x + y + k * 13) / 40 % 2;

			px[x * 3]     = (unsigned char)(k * 47 % 200 + (band ? 40 : 0));
			px[x * 3 + 1] = (unsigned char)(k * 91 % 160 + y / 6);
			px[x * 3 + 2] = (unsigned char)(k * 29 % 200 + (band ? 30 : 10));
		}
		fwrite(px, 1, sizeof px, f);
	}
	fclose(f);
	return true;
}

static void f_play_ask(const vid_item *it, long start_ms, const char *sub)
{
	memset(&g_p, 0, sizeof g_p);
	snprintf(g_p.url, sizeof g_p.url, "http://server.invalid/%s?token=SECRETTOKEN", it->id);
	snprintf(g_p.session, sizeof g_p.session, "fake");
	/* every file there is 4K: over any device's limit */
	g_p.converted = sub != NULL || vid_caps()->h264_h < 2160;
	g_p.heavy = !g_p.converted;
	g_p.start_ms = start_ms;
	g_p.dur_ms = it->dur_ms;
	g_play = mode("fail") ? -1 : 1;
	g_play_due = now_ms() + (mode("slow") ? 2500 : 0);
}

static int f_play_poll(vid_play *o)
{
	if ((int)(now_ms() - g_play_due) < 0) return 0;
	if (g_play == 1) *o = g_p;
	return g_play;
}

static void f_play_cancel(void) { g_play = 0; fprintf(stderr, "fake: play cancelled\n"); }

static int f_subs(const vid_track **out)
{
	static const vid_track T[] = { { "", "Off", false }, { "1", "English", true }, { "2", "English (SDH)", false }, { "3", "Spanish (Latin America)", false } };

	*out = T;
	return 4;
}

static void f_report(const vid_item *it, const vid_play *p, bool paused, long at, long len)
{
	(void)p;
	fprintf(stderr, "fake: report %s %s %ld/%ld\n", it->id, paused ? "paused" : "playing", at, len);
	real(it)->at_ms = at;
}

static void f_stopped(const vid_item *it, const vid_play *p, long at, long len, bool done)
{
	vid_item *r = real(it);

	(void)p;
	fprintf(stderr, "fake: stopped %s %ld/%ld%s\n", it->id, at, len, done ? " done" : "");
	r->at_ms = done ? 0 : at;
	if (done) r->watched = true;
	fill();
}

static void f_watched(const vid_item *it, bool on) { real(it)->watched = on; real(it)->at_ms = 0; fill(); }

static void f_next_ask(const vid_item *it)
{
	int i = atoi(it->id + 1);

	g_next_st = it->id[0] == 'e' && (i + 1) % 24 ? 1 : -1;
	if (g_next_st == 1) g_next = g_ep[i + 1];
}
static int f_next_poll(vid_item *o) { if (g_next_st == 1) *o = g_next; return g_next_st; }

/* By the item's year: within the limits, over them, never. */
static vid_orig g_orig;
static void f_dl_ask(const vid_item *it) { g_orig = (vid_orig)(VO_YES + it->year % 3); }
static vid_orig f_dl_poll(void) { return g_orig; }
static void f_dl_add(const vid_item *it, bool orig) { (void)orig; real(it)->dl = 2; if (!g_dl_it) dl_next(); fill(); }
static const char *f_dl_why(const vid_item *it) { (void)it; return "Too large for this card's format (FAT32)"; }
static void f_dl_cancel(const vid_item *it) { real(it)->dl = 0; if (real(it) == g_dl_it) dl_next(); fill(); }
static bool f_del(const vid_item *it) { real(it)->dl = 0; fill(); return true; }
static bool f_dl_status(char *o, size_t n)
{
	if (!g_dl_it) return false;
	snprintf(o, n, "1 of %d, %u%%", 1 + waiting(NULL, 0), (now_ms() - g_dl_at) / 40);
	return true;
}
static int f_dl_queue(vid_item *out, int max, int *pct)
{
	*pct = (int)(now_ms() - g_dl_at) / 40;
	if (!g_dl_it) return 0;
	if (max > 0) out[0] = *g_dl_it;
	return 1 + waiting(max > 0 ? out + 1 : NULL, max - 1);
}
static int g_season;                 /* its first episode's index */
static void f_season_ask(const vid_item *it)
{
	g_season = atoi(it->id) * 24 + (it->season - 1) * 8;
	g_due = now_ms() + (mode("slow") ? 1500 : 0);
}
static int f_season_poll(vid_season *o)
{
	if ((int)(now_ms() - g_due) < 0) return 0;
	*o = (vid_season){ .n = 8, .room = 9LL << 30 };
	for (int i = 0; i < 8; i++) {
		o->here += g_ep[g_season + i].dl == 1;
		o->going += g_ep[g_season + i].dl == 2;
	}
	o->todo = 8 - o->here - o->going;
	/* the first season: too large; the second: some over the limits; the third: both */
	o->orig = (long long)o->todo << (g_season / 8 % 3 == 1 ? 28 : 31);
	o->conv = (long long)o->todo << 29;
	o->heavy = g_season / 8 % 3 ? o->todo / 2 : 0;
	return 1;
}
static int f_season_add(bool orig)
{
	int n = 0;

	(void)orig;
	for (int i = 0; i < 8; i++) if (!g_ep[g_season + i].dl) { g_ep[g_season + i].dl = 2; n++; }
	if (!g_dl_it) dl_next();
	fill();
	return n;
}
static int f_season_cancel(void)
{
	int n = 0;

	for (int i = 0; i < 8; i++) if (g_ep[g_season + i].dl == 2) { g_ep[g_season + i].dl = 0; n++; }
	dl_next();
	fill();
	return n;
}
static void f_tick(void) { }

#define FAKE(NAME) { .name = NAME, .ready = f_ready, .why = f_why, .ask = f_ask, .poll = f_poll, .sort = f_sort, .count = f_count, .poster = f_poster, \
	.play_ask = f_play_ask, .play_poll = f_play_poll, .play_cancel = f_play_cancel, .subs = f_subs, .report = f_report, \
	.stopped = f_stopped, .set_watched = f_watched, .next_ask = f_next_ask, .next_poll = f_next_poll, \
	.dl_ask = f_dl_ask, .dl_poll = f_dl_poll, .dl_add = f_dl_add, \
	.dl_cancel = f_dl_cancel, .dl_why = f_dl_why, .del = f_del, .dl_status = f_dl_status, .dl_queue = f_dl_queue, .tick = f_tick, \
	.season_ask = f_season_ask, .season_poll = f_season_poll, .season_add = f_season_add, .season_cancel = f_season_cancel }

/* ---- keys from a script ----------------------------------------------------
 *
 * TORTOS_KEYS drives the real screens: button names, "wait:MS", "shot:NAME"
 * (the next frame, to $TORTOS_SHOTS/NAME.png), "yhold" (Y for 700 ms), "start"
 * (down, then up) and "start+select" (SELECT while it is down), one each 120 ms; at the end the
 * launcher quits. TORTOS_GAPS=MS: says when the loop went that long without
 * looking at the buttons. */
static struct { const char *at; char shot[64], last[64]; unsigned next, seen, yup; bool start; } K;

void vidstub_poll(in_state *st)
{
	static const struct { const char *n; in_button b; } N[] = {
		{ "left", IN_LEFT }, { "right", IN_RIGHT }, { "up", IN_UP }, { "down", IN_DOWN }, { "a", IN_ACCEPT }, { "b", IN_BACK },
		{ "x", IN_X }, { "y", IN_Y }, { "l1", IN_L1 }, { "r1", IN_R1 }, { "l2", IN_L2 }, { "r2", IN_R2 },
		{ "menu", IN_MENU }, { "select", IN_SELECT }, { "hold", IN_SWITCHER },
	};
	char w[64];
	size_t n;

	if (getenv("TORTOS_GAPS")) {
		unsigned gap = now_ms() - K.seen;

		if (K.seen && gap >= (unsigned)atoi(getenv("TORTOS_GAPS"))) fprintf(stderr, "keys: %u ms without a look, after %s\n", gap, K.last);
		K.seen = now_ms();
	}
	if (!K.at) { K.at = getenv("TORTOS_KEYS"); K.next = now_ms() + 1500; }
	if (K.yup) {
		st->down[IN_Y] = (int)(now_ms() - K.yup) < 0;
		if (!st->down[IN_Y]) K.yup = 0;
	}
	if (K.start) { set_btn(st, IN_START, false); K.start = false; }
	if (!K.at || K.shot[0] || (int)(now_ms() - K.next) < 0) return;
	K.at += strspn(K.at, " ");
	n = strcspn(K.at, " ");
	if (!n) { st->quit_requested = true; return; }
	snprintf(w, sizeof w, "%.*s", (int)n, K.at);
	K.at += n;
	K.next = now_ms() + 120;
	if (strncmp(w, "wait:", 5)) snprintf(K.last, sizeof K.last, "%s", w);
	if (!strncmp(w, "wait:", 5)) { K.next = now_ms() + (unsigned)atoi(w + 5); return; }
	if (!strncmp(w, "shot:", 5)) { snprintf(K.shot, sizeof K.shot, "%s", w + 5); ui_redraw_now(); return; }
	if (!strcmp(w, "start") || !strcmp(w, "start+select")) {
		set_btn(st, IN_START, true);
		if (w[5]) { set_btn(st, IN_SELECT, true); set_btn(st, IN_SELECT, false); }
		K.start = true;
		return;
	}
	if (!strcmp(w, "yhold")) {
		st->pressed[IN_Y] = st->down[IN_Y] = true;
		st->down_since[IN_Y] = SDL_GetTicks();
		K.yup = now_ms() + 700;
		K.next = K.yup + 120;
		return;
	}
	for (size_t i = 0; i < sizeof N / sizeof *N; i++)
		if (!strcmp(w, N[i].n)) { st->pressed[N[i].b] = true; ui_redraw_now(); return; }
	fprintf(stderr, "keys: no button \"%s\"\n", w);
}

void vidstub_present(SDL_Renderer *r)
{
	char path[512];
	SDL_Surface *s;
	int w, h;

	if (!K.shot[0] || SDL_GetRendererOutputSize(r, &w, &h) != 0) return;
	s = SDL_CreateRGBSurfaceWithFormat(0, w, h, 32, SDL_PIXELFORMAT_ARGB8888);
	if (s && SDL_RenderReadPixels(r, NULL, SDL_PIXELFORMAT_ARGB8888, s->pixels, s->pitch) == 0) {
		snprintf(path, sizeof path, "%s/%s.png", getenv("TORTOS_SHOTS") ? getenv("TORTOS_SHOTS") : "/tmp", K.shot);
		IMG_SavePNG(s, path);
	}
	SDL_FreeSurface(s);
	K.shot[0] = 0;
	K.seen = 0;                             /* the picture's own time */
	K.next = now_ms() + 120;
}

/* Both names, one library: only one is shown at a time. */
const vid_src *vid_fake(bool jellyfin)
{
	static const vid_src P = FAKE("Plex"), J = FAKE("Jellyfin");

	return jellyfin ? &J : &P;
}
#endif
