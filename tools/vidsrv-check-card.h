/* SPDX-License-Identifier: MIT */
/* vidsrv-check's second half: two sources, each signed in to one server or
 * another, on a card with the user's own files. */
#include "../src/db.h"
#include "../src/vidmark.h"
#include "../src/vidname.h"

/* ---- the servers ---- */

typedef struct {
	const char *who, *id, *title, *show;
	int season, episode;
	long size;
	const char *how;            /* how the file comes: fast, slow, cut (after 100 KB), none */
	bool sub;
	long at; bool watched;      /* what the server has; under g_mx */
	int told, late;             /* how often it was told of the item, and late */
} film_t;

static film_t FILMS[] = {
	{ "s1", "1", "Alpha", "", 0, 0, 60000, "fast", true, 0, false, 0, 0 },
	{ "s1", "2", "Once Upon a Time... in Check", "", 0, 0, 50000, "fast", false, 0, false, 0, 0 },
	{ "s1", "3", "Slow One", "", 0, 0, 1200000, "slow", false, 0, false, 0, 0 },
	{ "s1", "4", "Never Whole", "", 0, 0, 900000, "cut", false, 0, false, 0, 0 },
	{ "s1", "5", "Film", "", 0, 0, 40000, "fast", true, 0, false, 0, 0 },
	{ "s1", "6", "Not There", "", 0, 0, 40000, "none", false, 0, false, 0, 0 },
	{ "s1", "e1", "Pilot", "Show", 1, 1, 30000, "fast", true, 0, false, 0, 0 },
	{ "s1", "e2", "Second", "Show", 1, 2, 31000, "fast", false, 0, false, 0, 0 },
	{ "s1", "o1", "One", "Other Show", 1, 1, 32000, "fast", false, 0, false, 0, 0 },
	{ "s1", "o2", "Two", "Other Show", 1, 2, 33000, "fast", false, 0, false, 0, 0 },
	{ "s1", "l1", "One", "Long", 1, 1, 30000, "fast", false, 0, false, 0, 0 },
	{ "s1", "l2", "Two", "Long", 1, 2, 1200000, "slow", false, 0, false, 0, 0 },
	{ "s1", "l3", "Three", "Long", 1, 3, 30000, "fast", false, 0, false, 0, 0 },
	{ "s1", "l4", "Four", "Long", 1, 4, 30000, "fast", false, 0, false, 0, 0 },
	{ "s1", "l5", "Five", "Long", 1, 5, 30000, "fast", false, 0, false, 0, 0 },
	{ "s1", "l6", "Six", "Long", 1, 6, 30000, "fast", false, 0, false, 0, 0 },
	{ "s2", "1", "Beta", "", 0, 0, 61000, "fast", false, 0, false, 0, 0 },
	{ "j1", "a", "Alpha", "", 0, 0, 62000, "fast", true, 0, false, 0, 0 },
	{ "j1", "c", "Slow One", "", 0, 0, 1200000, "slow", false, 0, false, 0, 0 },
};
#define NFILMS ((int)(sizeof FILMS / sizeof *FILMS))
#define MIN 60000L

static pthread_mutex_t g_mx = PTHREAD_MUTEX_INITIALIZER;
static const char *g_who[2] = { "s1", "j1" };       /* "": signed out */
static bool g_mute, g_badurl, g_nodl;               /* no answer; an address with a line break; downloads refused */
static int g_closed;

static void sign(int src, const char *who) { pthread_mutex_lock(&g_mx); g_who[src] = who; pthread_mutex_unlock(&g_mx); }
static void mute(bool on) { pthread_mutex_lock(&g_mx); g_mute = on; pthread_mutex_unlock(&g_mx); }

static film_t *film_of(int src, const char *id)
{
	for (int i = 0; i < NFILMS; i++) if (!strcmp(FILMS[i].who, g_who[src]) && !strcmp(FILMS[i].id, id)) return &FILMS[i];
	return NULL;
}

static void row_of(const film_t *f, vid_item *it)
{
	memset(it, 0, sizeof *it);
	it->kind = f->show[0] ? VK_EPISODE : VK_MOVIE;
	snprintf(it->id, sizeof it->id, "%s", f->id);
	snprintf(it->title, sizeof it->title, "%s", f->title);
	snprintf(it->show, sizeof it->show, "%s", f->show);
	snprintf(it->thumb, sizeof it->thumb, "%s-%s", f->who, f->id);
	it->season = f->season; it->episode = f->episode;
	it->dur_ms = 100 * MIN; it->at_ms = f->at; it->watched = f->watched;
}

static int c_item(int src, const char *id, vid_item *it, char *show, size_t sn, vp_media *m, int max, int *nm)
{
	film_t *f;
	int code = 404;

	(void)max;
	*nm = 0;
	pthread_mutex_lock(&g_mx);
	if (g_mute) code = 0;
	else if ((f = film_of(src, id))) {
		row_of(f, it);
		snprintf(show, sn, "%s", f->show);
		memset(m, 0, sizeof *m);
		*nm = 1;
		snprintf(m->id, sizeof m->id, "%s", id);
		snprintf(m->container, sizeof m->container, "mkv");
		snprintf(m->vcodec, sizeof m->vcodec, "h264");
		m->w = 1280; m->h = 720; m->depth = 8; m->fps = 24; m->parts = 1; m->dur_ms = 100 * MIN; m->size = f->size;
		if (f->sub) {
			m->nsub = 1;
			m->sub[0] = (vp_sub){ .id = "7", .label = "English", .ext = "srt", .external = true };
		}
		code = 200;
	}
	pthread_mutex_unlock(&g_mx);
	return code;
}

static int c_items(int src, const vid_item *want, int n, vid_item **rows, int *made)
{
	film_t *f;
	int code = 0;

	pthread_mutex_lock(&g_mx);
	if (!g_mute) {
		code = 200;
		*rows = malloc(sizeof **rows * (size_t)n);
		for (int i = n - 1; i >= 0; i--) if ((f = film_of(src, want[i].id))) row_of(f, &(*rows)[(*made)++]);
	}
	pthread_mutex_unlock(&g_mx);
	return code;
}

/* The season's id is its show's name. */
static int c_season(int src, const char *id, vsrv_each_fn each, void *arg)
{
	vp_media *m = malloc(sizeof *m);
	vid_item it;
	char show[100];
	int code = 200, nm;

	for (int i = 0; i < NFILMS && code; i++) {
		if (strcmp(FILMS[i].show, id) || !film_of(src, FILMS[i].id)) continue;
		if ((code = c_item(src, FILMS[i].id, &it, show, sizeof show, m, 1, &nm))) each(arg, &it, m, nm);
	}
	free(m);
	return code;
}

static int c_page(int src, vid_list_kind k, vid_sort by, int start, vid_item **rows, int *made, int *got, int *total)
{
	int n = 0, code = 0;

	pthread_mutex_lock(&g_mx);
	if (!g_mute) {
		code = 200;
		*rows = malloc(sizeof **rows * NFILMS);
		for (int i = 0; i < NFILMS && !start; i++)
			if (!strcmp(FILMS[i].who, g_who[src]) && (k == VL_MOVIES) == !FILMS[i].show[0]) row_of(&FILMS[i], &(*rows)[n++]);
		for (int i = 0; i < n; i++) (*rows)[i].added = 1000 + atoi((*rows)[i].id);
		if (by != VSO_NAME) vn_sort(*rows, n, by);      /* by name: as they stand */
		*made = *got = *total = n;
	}
	pthread_mutex_unlock(&g_mx);
	return code;
}

static bool c_url(int src, const char *id, char *url, size_t n)
{
	film_t *f;
	bool ok;

	pthread_mutex_lock(&g_mx);
	if ((ok = (f = film_of(src, id)) != NULL))
		snprintf(url, n, "http://127.0.0.1:%d/f/%s/%s/%ld/%s%s", g_port, f->who, id, f->size, f->how,
		         g_badurl ? "\noutput = \"evil\"" : "");
	pthread_mutex_unlock(&g_mx);
	return ok;
}

static int c_place(int src, const char *id, long at, int watched, bool late)
{
	film_t *f;
	int code = 404;

	pthread_mutex_lock(&g_mx);
	if (g_mute) code = 0;
	else if ((f = film_of(src, id))) {
		f->at = at;
		if (watched >= 0) f->watched = watched;
		f->told++;
		f->late += late;
		code = 200;
	}
	pthread_mutex_unlock(&g_mx);
	return code;
}

static int c_poster(const char *t, const char *dest)
{
	FILE *f = fopen(dest, "w");

	if (!f) return 0;
	fprintf(f, "the poster of %s", t);
	fclose(f);
	return 200;
}

static int c_close(const char *sid) { (void)sid; g_closed++; return 200; }
static bool c_dl(void) { return !g_nodl; }
static bool c_sub(const char *id, const vp_media *m, const vp_sub *u, char *url, size_t n)
{
	(void)id; (void)m; (void)u;
	snprintf(url, n, "http://127.0.0.1:%d/words.srt", g_port);
	return true;
}

#define BACKEND(S, TAG) \
	static vsrv *V##S; \
	static bool ready##S(void) { return g_who[S][0] != '\0'; } \
	static void who##S(char *o, size_t n) { pthread_mutex_lock(&g_mx); snprintf(o, n, "%s/me", g_who[S]); pthread_mutex_unlock(&g_mx); } \
	static bool pcb##S(const char *t, const char *b) { return vsrv_poster_fetch(V##S, t, b); } \
	static int page##S(vid_list_kind k, const char *p, vid_sort by, int s, int n, vid_item **r, int *m, int *g, int *t) { (void)p; (void)n; return c_page(S, k, by, s, r, m, g, t); } \
	static int items##S(const vid_item *w, int n, vid_item **r, int *m) { return c_items(S, w, n, r, m); } \
	static int item##S(const char *id, vid_item *it, char *sh, size_t sn, vp_media *m, int max, int *nm) { return c_item(S, id, it, sh, sn, m, max, nm); } \
	static int season##S(const char *id, vsrv_each_fn e, void *a) { return c_season(S, id, e, a); } \
	static bool direct##S(const char *id, const vp_media *m, const char *sid, char *u, size_t n) { (void)m; (void)sid; return c_url(S, id, u, n); } \
	static bool file##S(const char *id, const vp_media *m, char *u, size_t n) { (void)m; return c_url(S, id, u, n); } \
	static int report##S(const vsrv_report *r) { return c_place(S, r->id, r->at_ms, -1, false); } \
	static int watched##S(const char *id, bool on) { return c_place(S, id, 0, on, false); } \
	static int late##S(const char *id, vsrv_late w, long at, long len, long when) { (void)len; (void)when; \
		return c_place(S, id, w == VT_PLACE ? at : 0, w == VT_PLACE ? -1 : w == VT_WATCHED, true); } \
	static int next##S(const char *id, vid_item *o) { (void)id; (void)o; return 0; } \
	static const vsrv_ops OPS##S = { \
		.name = TAG, .tag = TAG, .dir = TAG, .muse = plex_src, .ready = ready##S, .identity = who##S, .poster_cb = pcb##S, \
		.page = page##S, .items = items##S, .item = item##S, .poster = c_poster, .direct = direct##S, .file = file##S, .slow = no, \
		.open = open_conv, .close = c_close, .sub = c_sub, .hdr = hdr, .no_answer = quiet, .downloads = c_dl, \
		.report = report##S, .watched = watched##S, .late = late##S, .next = next##S, .season = season##S, \
	}
BACKEND(0, "srva");
BACKEND(1, "srvb");

/* ---- the card ---- */

#define SOON(c) ({ int i_; for (i_ = 0; !(c) && i_ < 1500; i_++) usleep(10000); (c); })

static char g_sh[80];

static void restart(void)
{
	vsrv_end(V0);
	vsrv_end(V1);
	V0 = vsrv_new(&OPS0, g_card, g_sh);
	V1 = vsrv_new(&OPS1, g_card, g_sh);
}

static void put(const char *rel, const char *text)
{
	char p[400];
	FILE *f;

	snprintf(p, sizeof p, "%s/%s", g_card, rel);
	for (char *c = p + strlen(g_card) + 1; *c; c++) if (*c == '/') { *c = '\0'; mkdir(p, 0755); *c = '/'; }
	if ((f = fopen(p, "w"))) { fputs(text, f); fclose(f); }
}

static long there(const char *rel)
{
	char p[400];
	struct stat st;

	snprintf(p, sizeof p, "%s/%s", g_card, rel);
	return stat(p, &st) == 0 ? (long)st.st_size : -1;
}

/* Every byte of `rel` is that server's. */
static bool is(const char *rel, const char *who, const char *id)
{
	char p[400];
	FILE *f;
	long i = 0;
	bool good = true;
	int c;

	snprintf(p, sizeof p, "%s/%s", g_card, rel);
	if (!(f = fopen(p, "r"))) return false;
	for (; (c = getc(f)) != EOF; i++) good &= (char)c == byte_of(who, id, i);
	fclose(f);
	for (c = 0; c < NFILMS; c++) if (!strcmp(FILMS[c].who, who) && !strcmp(FILMS[c].id, id)) good &= i == FILMS[c].size;
	return good;
}

static int parts(void)
{
	char p[200];
	struct dirent *e;
	DIR *d;
	int n = 0;

	snprintf(p, sizeof p, "%s/Videos/.parts", g_card);
	if (!(d = opendir(p))) return 0;
	while ((e = readdir(d)))
		n += !strncmp(e->d_name, "srv", 3) && strspn(e->d_name + 5, "0123456789abcdef") == 16 && e->d_name[21] == '.';
	closedir(d);
	return n;
}

/* Every file under Videos/ with its md5. */
static char *tree(void)
{
	static char t[2][8000];
	static int k;
	char cmd[300], *o = t[k++ % 2];
	size_t n;
	FILE *f;

	snprintf(cmd, sizeof cmd, "cd %s && find Videos -type f -print0 | sort -z | xargs -0 md5sum", g_card);
	if (!(f = popen(cmd, "r"))) return strcpy(o, "?");
	n = fread(o, 1, sizeof t[0] - 1, f);
	o[n] = '\0';
	pclose(f);
	return o;
}

static char g_before[8000];

/* All that was there before is there still, as it was. */
static bool intact(void)
{
	char *now = tree(), was[8000], *l, *sv;

	strcpy(was, g_before);
	for (l = strtok_r(was, "\n", &sv); l; l = strtok_r(NULL, "\n", &sv))
		if (!strstr(now, l)) { printf("  changed or gone: %s\n", l); return false; }
	return true;
}

static bool row(vsrv *v, vid_list_kind k, const char *id, vid_item *out)
{
	const vid_item *r = NULL;
	vid_state st = VS_WAIT;
	unsigned g;
	int n = 0;

	vsrv_ask(v, k, "x", true);
	for (int i = 0; i < 1500 && (st == VS_WAIT || st == VS_MORE); i++) {
		usleep(5000);
		st = vsrv_poll(v, &r, &n, &g);
	}
	for (int i = 0; i < n; i++) if (!strcmp(r[i].id, id)) { *out = r[i]; return true; }
	return false;
}

static vid_item want(vsrv *v, const char *id)
{
	vid_item it = { .kind = VK_MOVIE };

	OK(row(v, id[0] == 'e' || id[0] == 'o' ? VL_EPISODES : VL_MOVIES, id, &it), "no row %s", id);
	return it;
}

/* What became of the download: vid_item's dl, 0 no longer listed. */
static int state(vsrv *v, const vid_item *it)
{
	const vid_item *r;
	unsigned g;
	int n;

	vsrv_ask(v, VL_DOWNLOADS, NULL, false);
	vsrv_poll(v, &r, &n, &g);
	for (int i = 0; i < n; i++) if (r[i].srv == it->srv && !strcmp(r[i].id, it->id)) return r[i].dl;
	return 0;
}

static int get(vsrv *v, const vid_item *it)
{
	int st;

	vsrv_dl_add(v, it, true);
	(void)SOON((st = state(v, it)) != 2);
	return st;
}

static void drop(vsrv *v, const vid_item *it, const char *rel)
{
	OK(vsrv_del(v, it), "delete %s", rel);
	OK(SOON(there(rel) < 0), "%s is still there", rel);
	OK(state(v, it) == 0, "still listed");
}

static bool play(vsrv *v, const vid_item *it, long ms, vid_play *p)
{
	int st;

	vsrv_play_ask(v, 0, it, ms, NULL);
	(void)SOON((st = vsrv_play_poll(v, 0, p)) != 0);
	return st == 1;
}

/* What is still to come, "id id id". */
static const char *coming(vsrv *v, int *pct)
{
	static vid_item q[64];
	static char o[600];
	int n = vsrv_dl_queue(v, q, 64, pct);

	o[0] = '\0';
	for (int i = 0; i < n && i < 64; i++) sprintf(o + strlen(o), "%s%s", i ? " " : "", q[i].id);
	return o;
}

/* ---- a season at once ---- */

static bool season(vsrv *v, const char *id, vid_season *s)
{
	vid_item it = { .kind = VK_SEASON };
	int st;

	snprintf(it.id, sizeof it.id, "%s", id);
	vsrv_season_ask(v, &it);
	(void)SOON((st = vsrv_season_poll(v, s)) != 0);
	return st == 1;
}

#define LONG(n, t) "Videos/TV Shows/Long/Season 1/Long - S01E0" #n " - " t ".mkv"

/* First: it forks. */
static void seasons(const char *dir)
{
	static const char *const IDS[] = { "l1", "l2", "l3", "l4", "l5", "l6" };
	const vid_item *r;
	vid_season s;
	unsigned g;
	pid_t pid;
	int pct, n, i, here = 0, full = 0;

	snprintf(g_card, sizeof g_card, "%s", dir);
	snprintf(g_sh, sizeof g_sh, "%s/shared", dir);
	if (!(pid = fork())) {                       /* the launcher ends in the second episode */
		V0 = vsrv_new(&OPS0, g_card, g_sh);
		if (season(V0, "Long", &s)) vsrv_season_add(V0, true);
		sleep(30);
		_exit(0);
	}
	OK(SOON(there(LONG(1, "One")) > 0), "the first episode came");
	usleep(300000);
	kill(pid, SIGKILL);
	waitpid(pid, NULL, 0);
	V0 = vsrv_new(&OPS0, g_card, g_sh);
	OK(!strcmp(coming(V0, &pct), "l2 l3 l4 l5 l6"), "the rest is known after it, in order: %s", coming(V0, &pct));
	vsrv_tick(V0);
	OK(season(V0, "Long", &s) && s.n == 6 && s.here == 1 && s.going == 5 && !s.todo, "%d: %d here, %d going, %d to do", s.n, s.here, s.going, s.todo);
	OK(vsrv_season_add(V0, true) == 0, "nothing is asked for twice");
	vsrv_dl_cancel(V0, &(vid_item){ .id = "l5" });
	OK(SOON(!coming(V0, &pct)[0]), "it goes on by itself: %s", coming(V0, &pct));
	OK(is(LONG(2, "Two"), "s1", "l2") && is(LONG(6, "Six"), "s1", "l6") && there(LONG(5, "Five")) < 0, "all but the one cancelled");
	OK(season(V0, "Long", &s) && s.here == 5 && s.todo == 1 && s.orig == 30000 && !s.heavy && !s.never, "%d here, %d to do", s.here, s.todo);

	OK(vsrv_del(V0, &(vid_item){ .id = "l2" }) && SOON(there(LONG(2, "Two")) < 0), "one deleted");
	season(V0, "Long", &s);
	OK(vsrv_season_add(V0, true) == 2, "only what is not here");
	OK(!strcmp(coming(V0, &pct), "l2 l5"), "%s", coming(V0, &pct));
	usleep(200000);
	OK(vsrv_season_cancel(V0) == 2 && !coming(V0, &pct)[0], "the season cancelled");
	OK(SOON(parts() == 0), "with what had come of it");
	OK(season(V0, "Long", &s) && s.here == 4 && s.todo == 2, "the rest stays: %d", s.here);

	/* Taken away in Local or on a computer, the folder too: to do again. */
	{
		char cmd[300], off[200], on[200];

		snprintf(on, sizeof on, "%s/Videos", g_card);
		snprintf(off, sizeof off, "%s/no-card", g_card);
		OK(!rename(on, off) && season(V0, "Long", &s) && s.here == 4, "no card in: nothing is forgotten: %d", s.here);
		OK(!rename(off, on), "the card back");
		snprintf(cmd, sizeof cmd, "rm -rf '%s/TV Shows/Long'", on);
		OK(!system(cmd) && season(V0, "Long", &s) && s.here == 0 && s.todo == 6, "taken away: %d here, %d to do", s.here, s.todo);
		vsrv_end(V0);
		V0 = vsrv_new(&OPS0, g_card, g_sh);
		OK(season(V0, "Long", &s) && vsrv_season_add(V0, true) == 6 && SOON(!coming(V0, &pct)[0]) &&
		   is(LONG(1, "One"), "s1", "l1") && is(LONG(6, "Six"), "s1", "l6"), "and fetched again");
	}

	/* A card with room for some of them. */
	for (i = 0; i < 6; i++) vsrv_del(V0, &(vid_item){ .kind = VK_EPISODE, .id = { IDS[i][0], IDS[i][1] } });
	OK(SOON(on_card(g_card) >= 0 && there(LONG(6, "Six")) < 0), "deleted");
	usleep(100000);
	card_has(ROOM + 100000);
	OK(season(V0, "Long", &s) && s.todo == 6 && s.room >= 90000 && s.room <= 100000 && s.orig == 1350000, "%lld of %lld", s.orig, s.room);
	OK(vsrv_season_add(V0, true) == 6 && SOON(!coming(V0, &pct)[0]), "all six are tried");
	vsrv_ask(V0, VL_DOWNLOADS, NULL, false);
	vsrv_poll(V0, &r, &n, &g);
	for (i = 0; i < n; i++) { here += r[i].dl == 1; full += r[i].dl == -1 && strstr(vsrv_dl_why(V0, &r[i]), "space") != NULL; }
	vsrv_check_free(g_card);
	OK(here == 3 && full == 3 && g_least >= ROOM, "%d came, %d say there is no room, %lld KB free", here, full, g_least >> 10);
	g_size = 1LL << 40;
	season(V0, "Long", &s);
	OK(vsrv_season_add(V0, true) == 3 && !strcmp(coming(V0, &pct), "l2 l5 l6"), "tried again in order: %s", coming(V0, &pct));
	OK(vsrv_season_cancel(V0) == 3, "cancelled");
	for (i = 0; i < 6; i++) vsrv_del(V0, &(vid_item){ .kind = VK_EPISODE, .id = { IDS[i][0], IDS[i][1] } });
	OK(SOON(there(LONG(1, "One")) < 0 && parts() == 0), "cleared up");
	g_nodl = true;
	OK(!season(V0, "Long", &s) && strstr(vsrv_why(V0), "not allow"), "forbidden: %s", vsrv_why(V0));
	g_nodl = false;
	mute(true);
	OK(!season(V0, "Long", &s) && vsrv_why(V0)[0], "no answer: %s", vsrv_why(V0));
	mute(false);
	g_least = 1LL << 40;
}

/* ---- a power cut ---- */

/* The launcher is killed with half a film here, and what the card had not
 * written yet comes back as noise. */
static void power_cut(const char *dir)
{
	char p[400], idx[500] = ".", line[100];
	vid_item it;
	long safe = 0, n = 0, len;
	pid_t pid;
	FILE *f;

	snprintf(g_card, sizeof g_card, "%s", dir);
	snprintf(g_sh, sizeof g_sh, "%s/shared", dir);
	if (!(pid = fork())) {                       /* killed with the film there, and not yet written down as such */
		snprintf(g_die, sizeof g_die, "%s/Videos/Movies/Alpha.mkv", dir);
		V0 = vsrv_new(&OPS0, g_card, g_sh);
		it = want(V0, "1");
		get(V0, &it);
		_exit(0);
	}
	waitpid(pid, NULL, 0);
	OK(there("Videos/Movies/Alpha.mkv") > 0 && there("Videos/Movies/Alpha.srt") > 0, "in place");
	if (!(pid = fork())) {
		V0 = vsrv_new(&OPS0, g_card, g_sh);
		it = want(V0, "3");
		get(V0, &it);
		_exit(0);
	}
	snprintf(p, sizeof p, "%s/Videos/.parts", dir);
	(void)SOON(on_card(p) > 700000);
	kill(pid, SIGKILL);
	waitpid(pid, NULL, 0);
	usleep(200000);                              /* its curl goes with it */
	{
		DIR *d = opendir(p);
		struct dirent *e;

		while (d && (e = readdir(d))) if (strstr(e->d_name, ".idx")) snprintf(idx, sizeof idx, "%s/%s", p, e->d_name);
		if (d) closedir(d);
	}
	if ((f = fopen(idx, "r"))) {
		while (fgets(line, sizeof line, f)) if (sscanf(line, "s %ld", &len) == 1) safe = len;
		fclose(f);
	}
	*strrchr(idx, '.') = '\0';
	if ((f = fopen(idx, "r+"))) {
		fseek(f, 0, SEEK_END);
		n = ftell(f);
		fseek(f, safe, SEEK_SET);
		for (len = safe; len < n; len++) fputc('#', f);
		fclose(f);
	}
	OK(safe > 0 && n > safe && n < 1200000, "cut at %ld of which %ld are safe", n, safe);
	V0 = vsrv_new(&OPS0, g_card, g_sh);
	V1 = vsrv_new(&OPS1, g_card, g_sh);
	g_srv->ranged = 0;
	vsrv_tick(V0);
	it = want(V0, "3");
	OK(SOON(state(V0, &it) == 1), "goes on by itself");
	OK(g_srv->ranged >= 1 && g_srv->from == safe, "from %d, not %ld", g_srv->from, safe);
	OK(is("Videos/Movies/Slow One.mkv", "s1", "3"), "the film is whole after a power cut");
	drop(V0, &it, "Videos/Movies/Slow One.mkv");
	it = want(V0, "1");
	OK(it.dl == 1, "the one put in place is known");
	drop(V0, &it, "Videos/Movies/Alpha.mkv");
	OK(SOON(there("Videos/Movies/Alpha.jpg") < 0 && there("Videos/Movies/Alpha.srt") < 0), "and what is beside it");
}

/* ---- the user's files ---- */

static void users_card(const char *dir)
{
	static const char *const MINE[] = {
		"Movies/Alpha.mkv", "Movies/alpha.srt", "Movies/Alpha.jpg", "Movies/FILM.mp4", "Movies/Film.srt", "Movies/Film.jpg",
		"Movies/Once Upon a Time... in Check.mkv", "Movies/Never Whole.mkv", "Movies/Never Whole.part", "Movies/Slow One.avi",
		"Movies/Not There.mkv", "Movies/Not There.srt", "Movies/Not There.jpg", "Movies/Beta.mkv",
		"TV Shows/Show/poster.jpg", "TV Shows/Show/Season 1/notes.txt", "TV Shows/Show/Season 1/Show - S01E01 - Pilot.mkv",
		".parts/holiday.part", ".parts/srva-notes.part", ".parts/srva-0123456789abcdefg.part",
	};
	char p[300], q[400];
	vid_item a, b, c, d, e, f;
	vid_play pl;
	int i;

	(void)dir;
	snprintf(p, sizeof p, "rm -rf %s/Videos", g_card);
	if (system(p)) { }
	for (i = 0; i < (int)(sizeof MINE / sizeof *MINE); i++) {
		snprintf(p, sizeof p, "Videos/%s", MINE[i]);
		snprintf(q, sizeof q, "the user's own %s", MINE[i]);
		put(p, q);
	}
	strcpy(g_before, tree());
	restart();

	/* One title on the card, and wanted from both sources at once. */
	a = want(V0, "1");
	b = want(V1, "a");
	OK(a.dl == 0 && a.srv && b.srv && a.srv != b.srv, "rows say where they are from");
	vsrv_dl_add(V0, &a, true);
	vsrv_dl_add(V1, &b, true);
	OK(SOON(state(V0, &a) != 2 && state(V1, &b) != 2) && state(V0, &a) == 1 && state(V1, &b) == 1, "both came");
	i = is("Videos/Movies/Alpha (2).mkv", "s1", "1") ? 2 : 3;
	snprintf(p, sizeof p, "Videos/Movies/Alpha (%d).mkv", i);
	snprintf(q, sizeof q, "Videos/Movies/Alpha (%d).mkv", 5 - i);
	OK(is(p, "s1", "1") && is(q, "j1", "a"), "each its own");
	OK(there("Videos/Movies/Alpha (2).srt") > 0 && there("Videos/Movies/Alpha (3).jpg") > 0, "with what goes beside them");
	OK(intact(), "after two of one title");
	snprintf(p, sizeof p, "%s/Videos/Movies/Alpha (%d).mkv", g_card, i);
	OK(vsrv_owns_file(V0, p, &c) && c.srv == a.srv && !strcmp(c.id, "1") && !vsrv_owns_file(V1, p, &c), "whose file it is");

	/* Large ones together: a part each. */
	c = want(V0, "3");
	d = want(V1, "c");
	vsrv_dl_add(V0, &c, true);
	vsrv_dl_add(V1, &d, true);
	OK(SOON(parts() >= 4), "two parts and their journals: %d", parts());
	OK(SOON(state(V0, &c) != 2 && state(V1, &d) != 2), "both over");
	i = is("Videos/Movies/Slow One (2).mkv", "s1", "3") ? 2 : 3;
	snprintf(p, sizeof p, "Videos/Movies/Slow One (%d).mkv", i);
	snprintf(q, sizeof q, "Videos/Movies/Slow One (%d).mkv", 5 - i);
	OK(is(p, "s1", "3") && is(q, "j1", "c"), "neither has the other's bytes");
	OK(parts() == 0 && intact(), "after two large ones: %d", parts());
	drop(V0, &c, p);
	drop(V1, &d, q);

	/* The user puts a video beside a copy: what is named after both stays. */
	put("Videos/Movies/alpha (2).MP4", "another cut");
	put("Videos/Movies/Alpha (3).mp4", "another cut");
	snprintf(p, sizeof p, "Videos/Movies/Alpha (%d).mkv", is("Videos/Movies/Alpha (2).mkv", "s1", "1") ? 2 : 3);
	drop(V0, &a, p);
	snprintf(p, sizeof p, "Videos/Movies/Alpha (%d).mkv", is("Videos/Movies/Alpha (2).mkv", "j1", "a") ? 2 : 3);
	drop(V1, &b, p);
	usleep(200000);
	OK(there("Videos/Movies/Alpha (2).srt") > 0 && there("Videos/Movies/Alpha (2).jpg") > 0 &&
	   there("Videos/Movies/Alpha (3).srt") > 0 && there("Videos/Movies/Alpha (3).jpg") > 0, "shared with another video");
	snprintf(p, sizeof p, "rm -f %s/Videos/Movies/*lpha\\ \\(*", g_card);
	if (system(p)) { }

	/* A copy the user has put another file over is the user's. */
	e = want(V0, "5");
	OK(get(V0, &e) == 1 && is("Videos/Movies/Film (2).mkv", "s1", "5"), "beside FILM.mp4: another name");
	OK(intact(), "after a name in another case");
	put("Videos/Movies/Film (2).mkv", "a better one");
	put("Videos/Movies/Film (2).srt", "corrected by hand");
	snprintf(p, sizeof p, "%s/Videos/Movies/Film (2).mkv", g_card);
	OK(!vsrv_owns_file(V0, p, &c), "not ours any more");
	OK(play(V0, &e, 0, &pl) && !strncmp(pl.url, "http", 4), "nor played for it: %s", pl.url);
	vsrv_play_cancel(V0, 0);
	OK(get(V0, &e) == 1 && is("Videos/Movies/Film (3).mkv", "s1", "5"), "fetched again under a new name");
	put("Videos/Movies/Film (3).srt", "the file, byte for bytE");      /* as long as it was */
	OK(there("Videos/Movies/Film (3).srt") == (long)sizeof BODY - 1, "of one length");
	drop(V0, &e, "Videos/Movies/Film (3).mkv");
	OK(SOON(there("Videos/Movies/Film (3).jpg") < 0) && there("Videos/Movies/Film (3).srt") > 0 &&
	   there("Videos/Movies/Film (2).mkv") > 0, "only what is as we made it goes");
	snprintf(p, sizeof p, "rm -f %s/Videos/Movies/Film\\ \\(*", g_card);
	if (system(p)) { }

	/* One of the user's appears at the last moment, on either kind of card. */
	for (i = 0; i < 2; i++) {
		g_old_fs = i;
		snprintf(g_plant, sizeof g_plant, "%s/Videos/Movies/Film (2).mkv", g_card);
		OK(get(V0, &e) == 1 && is("Videos/Movies/Film (3).mkv", "s1", "5") && !g_plant[0], "the next name");
		OK(there("Videos/Movies/Film (2).mkv") == 14 && there("Videos/Movies/Film (2).jpg") < 0, "the new file is as it was");
		/* The record has what is beside it even if the launcher dies this moment. */
		restart();
		drop(V0, &e, "Videos/Movies/Film (3).mkv");
		OK(SOON(there("Videos/Movies/Film (3).jpg") < 0 && there("Videos/Movies/Film (3).srt") < 0), "nothing of ours is left");
		OK(there("Videos/Movies/Film (2).mkv") == 14, "and there still");
		snprintf(p, sizeof p, "rm -f %s/Videos/Movies/Film\\ \\(*", g_card);
		if (system(p)) { }
	}
	g_old_fs = false;

	/* Given up, then deleted; given up, then Try Again; dots in the title. */
	f = want(V0, "6");
	OK(get(V0, &f) == -1, "not on the server");
	OK(intact(), "after a failure");
	vsrv_dl_cancel(V0, &f);
	OK(SOON(parts() == 0) && intact(), "a failed one deleted");
	f = want(V0, "2");
	g_nodl = true;
	OK(get(V0, &f) == -1, "refused");
	g_nodl = false;
	OK(get(V0, &f) == 1 && is("Videos/Movies/Once Upon a Time... in Check (2).mkv", "s1", "2"), "Try Again");
	OK(intact(), "after Try Again");
	restart();
	OK(state(V0, &f) == 1, "remembered, dots and all");
	drop(V0, &f, "Videos/Movies/Once Upon a Time... in Check (2).mkv");
	OK(intact(), "and deleted");

	/* Cancelled: under way, between two tries, and before it began. */
	c = want(V0, "3");
	vsrv_dl_add(V0, &c, true);
	f = want(V0, "2");
	vsrv_dl_add(V0, &f, true);
	OK(SOON(on_card(g_card) > 0 && parts() == 2), "under way");
	usleep(300000);
	vsrv_dl_cancel(V0, &f);
	vsrv_dl_cancel(V0, &c);
	OK(SOON(parts() == 0), "cancelled under way: %d", parts());
	c = want(V0, "4");
	vsrv_dl_add(V0, &c, true);
	{
		char st[80] = "";

		OK(SOON(vsrv_dl_status(V0, st, sizeof st) && strstr(st, "waiting") && parts() == 2), "between two tries: %s", st);
		usleep(100000);
	}
	vsrv_dl_cancel(V0, &c);
	OK(SOON(parts() == 0), "cancelled between two tries: %d", parts());
	OK(intact(), "after the cancels");

	/* A show the user has some of, and one that is all ours. */
	a = want(V0, "e1");
	b = want(V0, "e2");
	OK(get(V0, &a) == 1 && get(V0, &b) == 1, "episodes");
	OK(is("Videos/TV Shows/Show/Season 1/Show - S01E01 - Pilot (2).mkv", "s1", "e1"), "a second pilot");
	OK(intact(), "after episodes");
	drop(V0, &b, "Videos/TV Shows/Show/Season 1/Show - S01E02 - Second.mkv");
	drop(V0, &a, "Videos/TV Shows/Show/Season 1/Show - S01E01 - Pilot (2).mkv");
	OK(SOON(there("Videos/TV Shows/Show/Season 1/Show - S01E01 - Pilot (2).srt") < 0) && intact(), "after deleting them");
	a = want(V0, "o1");
	b = want(V0, "o2");
	OK(get(V0, &a) == 1 && get(V0, &b) == 1 && there("Videos/TV Shows/Other Show/poster.jpg") > 0, "a show with a poster of ours");
	restart();
	drop(V0, &a, "Videos/TV Shows/Other Show/Season 1/Other Show - S01E01 - One.mkv");
	usleep(100000);
	OK(there("Videos/TV Shows/Other Show/poster.jpg") > 0, "the poster is the other one's too");
	/* Signed out, a copy can still be deleted. */
	sign(0, "");
	drop(V0, &b, "Videos/TV Shows/Other Show/Season 1/Other Show - S01E02 - Two.mkv");
	OK(SOON(there("Videos/TV Shows/Other Show") < 0), "and nothing of the show is left");
	sign(0, "s1");

	/* Local deletes the video and what is named after it by itself, and says
	 * so (plorpos-b94k.46): the show's poster of ours goes with the last one. */
	for (int own = 0; own < 2; own++) {
		static const char *const EP[] = { "One", "Two" };

		a = want(V0, "o1");
		b = want(V0, "o2");
		OK(get(V0, &a) == 1 && get(V0, &b) == 1, "the show again");
		if (own) put("Videos/TV Shows/Other Show/poster.jpg", "the user's own");
		for (int i = 0; i < 2; i++) {
			char cmd[300];

			snprintf(cmd, sizeof cmd, "cd '%s/Videos/TV Shows/Other Show/Season 1' && rm 'Other Show - S01E0%d - %s'.*", g_card, i + 1, EP[i]);
			OK(system(cmd) == 0, "%s", cmd);
			if (i) { snprintf(cmd, sizeof cmd, "%s/Videos/TV Shows/Other Show/Season 1", g_card); rmdir(cmd); }
			snprintf(cmd, sizeof cmd, "%s/Videos/TV Shows/Other Show/Season 1/Other Show - S01E0%d - %s.mkv", g_card, i + 1, EP[i]);
			vsrv_local_removed(cmd);
			if (!i) OK(there("Videos/TV Shows/Other Show/poster.jpg") > 0, "gone with an episode left");
		}
		OK(own ? there("Videos/TV Shows/Other Show/poster.jpg") > 0 : there("Videos/TV Shows/Other Show") < 0, "own %d: the show's folder", own);
		vsrv_del(V0, &a);
		vsrv_del(V0, &b);
		(void)SOON(state(V0, &a) == 0 && state(V0, &b) == 0);
	}
	{
		char cmd[300];

		snprintf(cmd, sizeof cmd, "rm -r '%s/Videos/TV Shows/Other Show'", g_card);   /* the check's own */
		OK(system(cmd) == 0, "%s", cmd);
	}

	/* A part no download is left for goes at a start; one that is wanted stays. */
	c = want(V0, "4");
	vsrv_dl_add(V0, &c, true);
	OK(SOON(parts() == 2), "a part: %d", parts());
	sign(0, "");
	vsrv_play_cancel(V0, 0);                        /* wakes the old thread: nothing for it now */
	usleep(300000);
	put("Videos/.parts/srva-00000000000000aa.part", "left over");
	put("Videos/.parts/srva-00000000000000aa.part.idx", "left over");
	put("Videos/.parts/srvb-00000000000000aa.part.old", "left over");
	restart();
	sign(0, "s1");
	OK(SOON(there("Videos/.parts/srva-00000000000000aa.part") < 0 && there("Videos/.parts/srva-00000000000000aa.part.idx") < 0 &&
	        there("Videos/.parts/srvb-00000000000000aa.part.old") < 0), "left over parts go");
	OK(parts() == 2, "a wanted one stays: %d", parts());
	vsrv_dl_cancel(V0, &c);
	OK(SOON(parts() == 0), "until it is not");

	/* Cut off while one was moved in: here already, not yet, or never - and
	 * the user has a file of that name by now. */
	a = want(V0, "1");
	b = want(V0, "2");
	c = want(V0, "5");
	put("Videos/Movies/Moved.mkv", "0123456789");
	snprintf(p, sizeof p, "%s/srva/video/downloads.tsv", g_sh);
	{
		FILE *t = fopen(p, "w");

		fprintf(t, "F\t1\t%016llx\tVideos/Movies/Moved.mkv\t10\t\t", a.srv); vp_row_write(t, &a);
		fprintf(t, "F\t1\t%016llx\tVideos/Movies/Empty.mkv\t10\t\t", a.srv); vp_row_write(t, &b);
		fprintf(t, "F\t1\t%016llx\tVideos/Movies/Beta.mkv\t10\t\t", a.srv); vp_row_write(t, &c);
		fclose(t);
	}
	restart();
	OK(state(V0, &a) == 1 && state(V0, &b) == -1 && state(V0, &c) == -1, "%d %d %d", state(V0, &a), state(V0, &b), state(V0, &c));
	vsrv_dl_cancel(V0, &b);
	vsrv_dl_cancel(V0, &c);
	drop(V0, &a, "Videos/Movies/Moved.mkv");
	OK(intact(), "after cut off moves");

	/* ... and with both names on the card: on FAT these are one file's clusters. */
	c = want(V0, "4");
	vsrv_dl_add(V0, &c, true);
	OK(SOON(parts() == 2), "a part: %d", parts());
	sign(0, "");
	vsrv_play_cancel(V0, 0);
	usleep(300000);
	snprintf(q, sizeof q, "%s", part_of("srva-"));
	put("Videos/Movies/Twin.mkv", "0123456789");
	snprintf(p, sizeof p, "%s/srva/video/downloads.tsv", g_sh);
	{
		FILE *t = fopen(p, "w");

		fprintf(t, "Q\t1\t%016llx\tVideos/Movies/Twin.mkv\t10\t\t", c.srv); vp_row_write(t, &c);
		fclose(t);
	}
	restart();
	sign(0, "s1");
	OK(state(V0, &c) == 1, "it is here");
	strcat(q, ".check-card");
	drop(V0, &c, "Videos/Movies/Twin.mkv");
	restart();
	usleep(200000);
	OK(there(q) == 100000, "its other name is never deleted");
	snprintf(p, sizeof p, "rm -f %s/Videos/.parts/*.check-card %s/Videos/.parts/*.idx", g_card, g_card);
	if (system(p)) { }

	/* Everything gone again: the card is as it was, to the byte. */
	usleep(200000);
	{
		char *now = tree();

		OK(!strcmp(now, g_before), "the card was\n%s and is\n%s", g_before, now);
	}
}

/* ---- places, servers and addresses ---- */

static long at_of(const char *who, const char *id)
{
	long at = -1;

	pthread_mutex_lock(&g_mx);
	for (int i = 0; i < NFILMS; i++) if (!strcmp(FILMS[i].who, who) && !strcmp(FILMS[i].id, id)) at = FILMS[i].at;
	pthread_mutex_unlock(&g_mx);
	return at;
}

static int late_of(const char *who, const char *id)
{
	int n = 0;

	pthread_mutex_lock(&g_mx);
	for (int i = 0; i < NFILMS; i++) if (!strcmp(FILMS[i].who, who) && !strcmp(FILMS[i].id, id)) n = FILMS[i].late;
	pthread_mutex_unlock(&g_mx);
	return n;
}

static void at_set(const char *who, const char *id, long at)
{
	pthread_mutex_lock(&g_mx);
	for (int i = 0; i < NFILMS; i++) if (!strcmp(FILMS[i].who, who) && !strcmp(FILMS[i].id, id)) { FILMS[i].at = at; FILMS[i].watched = false; }
	pthread_mutex_unlock(&g_mx);
}

static void servers(void)
{
	vid_item a, b, c, x, y;
	vid_play p;
	char path[300];

	/* Item 1 of two servers: Alpha here, Beta there. */
	restart();
	a = want(V0, "1");
	OK(get(V0, &a) == 1, "Alpha");
	sign(0, "s2");
	b = want(V0, "1");
	OK(!strcmp(b.title, "Beta") && b.dl == 0 && b.srv != a.srv, "Beta is not on the card");
	OK(play(V0, &b, 0, &p) && strstr(p.url, "/f/s2/1/"), "Beta plays from its server: %s", p.url);
	vsrv_stopped(V0, 0, &b, &p, 7 * MIN, 100 * MIN, false);
	OK(SOON(at_of("s2", "1") == 7 * MIN) && at_of("s1", "1") == 0, "and its place goes there");
	OK(!vsrv_del(V0, &b) && there("Videos/Movies/Alpha (2).mkv") > 0, "there is no copy of Beta to delete");
	OK(state(V0, &a) == 1 && row(V0, VL_DOWNLOADS, "1", &x) && !strcmp(x.title, "Alpha") && !x.at_ms, "Alpha is listed still");
	OK(play(V0, &x, 0, &p) && strstr(p.url, "Alpha (2).mkv"), "and plays: %s", p.url);
	vsrv_stopped(V0, 0, &x, &p, 30 * MIN, 100 * MIN, false);
	snprintf(path, sizeof path, "%s/Videos/Movies/Alpha (2).mkv", g_card);
	OK(vsrv_owns_file(V0, path, &y) && y.srv == a.srv && y.at_ms == 30 * MIN, "its place is kept with it");
	OK(get(V0, &b) == 1 && is("Videos/Movies/Beta (2).mkv", "s2", "1") && state(V0, &a) == 1, "both, one id");
	vsrv_tick(V0);
	usleep(300000);
	OK(at_of("s2", "1") == 7 * MIN, "Beta's place is Beta's: %ld", at_of("s2", "1"));

	/* What waits for one server keeps nothing back from another: Beta's place
	 * there is newer than the card's. */
	at_set("s2", "1", 50 * MIN);
	usleep(1100000);                             /* a cache knows its age in seconds */
	b = want(V0, "1");
	OK(b.dl == 1 && b.at_ms == 50 * MIN, "the server's place: %ld", b.at_ms / MIN);
	OK(row(V0, VL_DOWNLOADS, "1", &x), "listed");
	OK(vsrv_owns_file(V0, (snprintf(path, sizeof path, "%s/Videos/Movies/Beta (2).mkv", g_card), path), &y) && y.at_ms == 50 * MIN,
	   "on its copy too: %ld", y.at_ms / MIN);
	OK(late_of("s2", "1") == 0, "and nothing old is sent");

	/* Back at the first: told what waited, and only that. */
	sign(0, "s1");
	restart();
	OK(at_of("s1", "1") == 0, "not told yet");
	c = want(V0, "1");
	OK(c.at_ms == 30 * MIN, "a place not sent yet is the one shown: %ld", c.at_ms / MIN);
	vsrv_tick(V0);
	OK(SOON(at_of("s1", "1") == 30 * MIN) && late_of("s1", "1") == 1 && late_of("s2", "1") == 0, "told now");
	drop(V0, &c, "Videos/Movies/Alpha (2).mkv");
	OK(there("Videos/Movies/Beta (2).mkv") > 0, "Beta stays");
	drop(V0, &b, "Videos/Movies/Beta (2).mkv");
}

/* An old list, and a place made elsewhere since. */
static void old_list(void)
{
	vid_item a, b;
	vid_play p;

	at_set("s1", "1", 10 * MIN);
	at_set("s1", "5", 10 * MIN);
	a = want(V0, "1");
	b = want(V0, "5");
	OK(get(V0, &b) == 1, "a copy");
	b = want(V0, "5");
	at_set("s1", "1", 50 * MIN);
	at_set("s1", "5", 50 * MIN);
	OK(play(V0, &a, a.at_ms, &p) && p.start_ms == 50 * MIN, "resumed at %ld", p.start_ms / MIN);
	vsrv_play_cancel(V0, 0);
	OK(play(V0, &a, 0, &p) && !p.start_ms, "Start Over starts over");
	vsrv_play_cancel(V0, 0);
	OK(play(V0, &a, 20 * MIN, &p) && p.start_ms == 20 * MIN, "a place of the launcher's own stands");
	vsrv_play_cancel(V0, 0);
	OK(play(V0, &b, b.at_ms, &p) && p.url[0] == '/' && p.start_ms == 50 * MIN, "a copy at %ld", p.start_ms / MIN);
	vsrv_play_cancel(V0, 0);
	OK(play(V0, &b, 0, &p) && p.url[0] == '/' && !p.start_ms, "and over");
	vsrv_play_cancel(V0, 0);
	/* One not told yet is newer than the server's. */
	mute(true);
	b.at_ms = 60 * MIN;
	OK(play(V0, &b, b.at_ms, &p) && p.start_ms == 60 * MIN, "no answer: as the list has it");
	vsrv_stopped(V0, 0, &b, &p, 61 * MIN, 100 * MIN, false);
	usleep(1200000);
	mute(false);
	b.at_ms = 61 * MIN;
	OK(play(V0, &b, b.at_ms, &p) && p.start_ms == 61 * MIN, "not sent yet: %ld", p.start_ms / MIN);
	vsrv_play_cancel(V0, 0);
	restart();
	vsrv_tick(V0);
	OK(SOON(at_of("s1", "5") == 61 * MIN), "sent");
	drop(V0, &b, "Videos/Movies/Film (2).mkv");
}

/* A list's cache is written when the list changed, and is as good as new when
 * it did not. */
static void same_list(void)
{
	struct stat was, now;
	glob_t g;
	char pat[200], line[400];
	const char *p = NULL;
	bool told = false;
	FILE *f;

	at_set("s1", "1", 10 * MIN);
	want(V0, "1");
	snprintf(pat, sizeof pat, "%s/*/video/lists/*-%d-*.tsv", g_sh, (int)VL_MOVIES);
	OK(glob(pat, 0, NULL, &g) == 0, "a cache in %s", pat);
	for (size_t i = 0; i < g.gl_pathc; i++) {          /* the one just written */
		struct stat st;

		if (!stat(g.gl_pathv[i], &st) && (!p || st.st_mtime >= was.st_mtime)) { p = g.gl_pathv[i]; was = st; }
	}
	if (!p) return;
	OK(!utime(p, &(struct utimbuf){ 1000, 1000 }) && !stat(p, &was), "an old one");
	/* Held open, its number is not given to a new file. */
	f = fopen(p, "r");
	want(V0, "1");
	OK(!stat(p, &now) && now.st_ino == was.st_ino && now.st_mtime > 1000, "the same list is not written again, and fresh");
	at_set("s1", "1", 50 * MIN);
	want(V0, "1");
	OK(!stat(p, &now) && now.st_ino != was.st_ino, "a changed one is");
	if (f) fclose(f);
	if ((f = fopen(p, "r"))) {
		snprintf(pat, sizeof pat, "%ld", 50 * MIN);
		while (fgets(line, sizeof line, f)) told |= strstr(line, pat) != NULL;
		fclose(f);
	}
	OK(told, "with what changed");
	globfree(&g);
	snprintf(pat, sizeof pat, "%s/*/video/lists/*.tsv.*", g_sh);
	OK(glob(pat, 0, NULL, &g) == GLOB_NOMATCH, "nothing half written stays");
}

/* Line breaks from a server are not curl's next option. */
static void addresses(void)
{
	static const char TEXT[] = "one\noutput = \"evil-body\"\r\n\\two\\n \"three\"\n";
	char url[300], out[200], got[200] = "", evil[200], h0[300];
	const char *h[2] = { h0, "Content-Type: text/plain" };
	vid_item a;
	vid_play p;
	FILE *f;

	snprintf(evil, sizeof evil, "%s/evil", g_card);
	snprintf(out, sizeof out, "%s/echo", g_card);
	snprintf(url, sizeof url, "http://127.0.0.1:%d/echo", g_port);
	snprintf(h0, sizeof h0, "X-Token: a\noutput = \"%s\"", evil);
	OK(net_fetch_body(url, "POST", h, 2, TEXT, out, 5, 5, NULL) == 200, "a body with line breaks");
	if ((f = fopen(out, "r"))) { got[fread(got, 1, sizeof got - 1, f)] = '\0'; fclose(f); }
	OK(!strcmp(got, TEXT), "arrives as it is: %s", got);
	OK(access(evil, F_OK) != 0, "a header is one line");
	/* As a feed may leave one: the address before it still works. */
	snprintf(url, sizeof url, "http://127.0.0.1:%d/x\r\noutput = \"%s\"\n", g_port, evil);
	unlink(out);
	OK(net_fetch(url, "GET", NULL, 0, out, 5, 5, NULL) == 200 && access(out, F_OK) == 0 && access(evil, F_OK) != 0, "an address is one line");
	unlink(out);
	pthread_mutex_lock(&g_mx); g_badurl = true; pthread_mutex_unlock(&g_mx);
	a = want(V0, "1");
	OK(!play(V0, &a, 0, &p) && vsrv_why(V0)[0], "refused for the player: %s", vsrv_why(V0));
	vsrv_play_cancel(V0, 0);
	pthread_mutex_lock(&g_mx); g_badurl = false; pthread_mutex_unlock(&g_mx);
}

/* A list to its end, its ids in a row. */
static const char *ids(vsrv *v, vid_list_kind k)
{
	static char s[200];
	const vid_item *r;
	unsigned g;
	int n = 0;

	vsrv_ask(v, k, NULL, true);
	(void)SOON(vsrv_poll(v, &r, &n, &g) >= VS_DONE);
	s[0] = '\0';
	for (int i = 0; i < n; i++) snprintf(s + strlen(s), sizeof s - strlen(s), "%s ", r[i].id);
	return s;
}
#define IDS(v, k, want) do { const char *s_ = ids(v, k); OK(!strcmp(s_, want), "[%s] not [%s]", s_, want); } while (0)

/* downloads.tsv as 2.0.3's first builds wrote it: no date in its rows. */
static void undated(const char *file)
{
	char *t = NULL, line[2600];
	size_t n;
	FILE *f = fopen(file, "r"), *o = open_memstream(&t, &n);

	OK(f && o, "%s", file);
	while (f && fgets(line, sizeof line, f)) {
		char *dot = strstr(line, "\t.\n"), *tab;

		if (!dot) continue;
		*dot = '\0';
		if ((tab = strrchr(line, '\t'))) *tab = '\0';
		fprintf(o, "%s\t.\n", line);
	}
	if (f) fclose(f);
	fclose(o);
	if ((f = fopen(file, "w"))) { fputs(t, f); fclose(f); }
	free(t);
}

/* On the Watchlist (item 1 alone is), queued, on the card, deleted: the mark
 * stays, the row says which, and Local is told that files came or went. */
static void marked_and_here(void)
{
	vid_item a = want(V0, "1");
	const vid_item *r;
	char p[300];
	unsigned g;
	int n, f, s, was, now;

#define LISTED(want_) (vsrv_poll(V0, &r, &n, &g), n == 1 && r[0].dl == (want_))
	vsrv_count(V0, &f, &s, &was);
	IDS(V0, VL_WATCHLIST, "1 ");
	OK(LISTED(0), "not here yet: %d", r[0].dl);
	vsrv_dl_add(V0, &a, true);
	OK(SOON(LISTED(1)), "it came while the list was up");
	vsrv_count(V0, &f, &s, &now);
	OK(now == was + 1, "one came: %d, %d", was, now);
	snprintf(p, sizeof p, "%s/srva/video/downloads.tsv", g_sh);
	undated(p);
	restart();
	OK(state(V0, &a) == 1, "a record without dates");
	IDS(V0, VL_WATCHLIST, "1 ");
	OK(LISTED(1), "after a restart: %d", r[0].dl);
	vsrv_count(V0, &f, &s, &was);
	OK(vsrv_del(V0, &a) && LISTED(0), "deleted, and still listed");
	OK(SOON((vsrv_count(V0, &f, &s, &now), now == was + 1)), "one went: %d, %d", was, now);
	OK(vmk_is("srva", &a, VMK_WATCH), "marked still");
}

/* A copy watched on after its lists were read: with no server after a restart
 * it starts where it was left, from Favorites and from Movies. */
static void marked_and_played(void)
{
	vid_item a = want(V0, "5"), m = { 0 };
	const vid_item *r;
	vid_play p;
	unsigned g;
	long was;
	int n;

	vmk_set("srva", &a, VMK_FAV, true);
	IDS(V0, VL_FAV_MOVIES, "5 ");
	OK(get(V0, &a) == 1, "a copy");
	a = want(V0, "5");
	was = a.at_ms;
	OK(play(V0, &a, a.at_ms, &p) && p.url[0] == '/', "played from the list of films");
	vsrv_stopped(V0, 0, &a, &p, 40 * MIN, 100 * MIN, false);
	OK(SOON(at_of("s1", "5") == 40 * MIN), "told");
	mute(true);
	restart();
	IDS(V0, VL_FAV_MOVIES, "5 ");
	vsrv_poll(V0, &r, &n, &g);
	if (n == 1) m = r[0];
	OK(m.at_ms == 40 * MIN, "the favorite's place: %ld", m.at_ms / MIN);
	OK(play(V0, &m, m.at_ms, &p) && p.url[0] == '/' && p.start_ms == 40 * MIN, "and it starts at %ld", p.start_ms / MIN);
	vsrv_play_cancel(V0, 0);
	OK(row(V0, VL_MOVIES, "5", &m) && m.at_ms == 40 * MIN, "in the kept list of films: %ld", m.at_ms / MIN);
	mute(false);
	/* Put back on the server to what the kept list had: that counts. */
	at_set("s1", "5", was);
	OK(row(V0, VL_MOVIES, "5", &m) && m.at_ms == was, "as the server has it now: %ld", m.at_ms / MIN);
	OK(row(V0, VL_DOWNLOADS, "5", &m) && m.at_ms == was, "and its copy: %ld", m.at_ms / MIN);
	/* The same with a list read in this run, and the copy told by another one. */
	usleep(1100000);                             /* a cache knows its age in seconds */
	want(V0, "5");
	at_set("s1", "5", 50 * MIN);
	IDS(V0, VL_FAV_MOVIES, "5 ");
	at_set("s1", "5", was);
	OK(row(V0, VL_MOVIES, "5", &m) && m.at_ms == was, "again: %ld", m.at_ms / MIN);
	vmk_set("srva", &a, VMK_FAV, false);
	drop(V0, &a, "Videos/Movies/Film (2).mkv");
	at_set("s1", "5", 0);
}

/* Sort By, and what the player marked. */
static void lists(void)
{
	vid_item a, gone = { .kind = VK_MOVIE, .id = "99", .title = "Gone" };
	const vid_item *r;
	char p[3][200];
	unsigned g;
	int n, f, s, c;

	for (n = 0; n < 3; n++) snprintf(p[n], sizeof p[n], "%s/check%d.db", g_sh, n);
	if (!db_init(p[0], p[1], p[2])) { OK(false, "no database"); return; }
	vsrv_count(V0, &f, &s, &c);
	IDS(V0, VL_MOVIES, "1 2 3 4 5 6 ");
	IDS(V0, VL_SHOWS, "e1 e2 o1 o2 l1 l2 l3 l4 l5 l6 ");
	vsrv_count(V0, &f, &s, &c);
	OK(f == 6 && s == 10, "how many: %d %d", f, s);
	mute(true);
	restart();
	(void)SOON((vsrv_count(V0, &f, &s, &c), f >= 0 && s >= 0));
	OK(f == 6 && s == 10, "after a restart, no server: %d %d", f, s);
	sign(0, "s2");
	vsrv_count(V0, &f, &s, &c);
	OK(f != 6, "not another server's: %d", f);
	sign(0, "s1");
	mute(false);
	vsrv_sort(V0, VSO_ADDED);
	IDS(V0, VL_MOVIES, "6 5 4 3 2 1 ");
	mute(true);
	IDS(V0, VL_MOVIES, "6 5 4 3 2 1 ");
	vsrv_sort(V0, VSO_NAME);
	IDS(V0, VL_MOVIES, "1 2 3 4 5 6 ");
	vsrv_sort(V0, VSO_YEAR);                        /* never read, and none is known: by name */
	IDS(V0, VL_MOVIES, "1 5 4 6 2 3 ");
	mute(false);
	vsrv_sort(V0, VSO_NAME);

	at_set("s1", "1", 10 * MIN);
	a = want(V0, "1");
	gone.srv = a.srv;
	OK(vmk_set("srva", &gone, VMK_WATCH, true) && vmk_set("srva", &a, VMK_WATCH, true), "marked");
	a = want(V0, "e1");
	vmk_set("srva", &a, VMK_FAV, true);
	at_set("s1", "1", 30 * MIN);
	IDS(V0, VL_WATCHLIST, "1 99 ");
	vsrv_poll(V0, &r, &n, &g);
	OK(n == 2 && r[0].at_ms == 30 * MIN && !strcmp(r[1].title, "Gone"), "as the server has it now, and what it no longer has");
	IDS(V0, VL_FAV_SHOWS, "e1 ");
	IDS(V0, VL_FAV_MOVIES, "");
	mute(true);
	restart();
	IDS(V0, VL_WATCHLIST, "1 99 ");
	vsrv_poll(V0, &r, &n, &g);
	OK(n == 2 && r[0].at_ms == 30 * MIN && r[0].thumb[0], "no answer: as it was last seen");
	sign(0, "s2");
	IDS(V0, VL_WATCHLIST, "");
	sign(0, "s1");
	mute(false);
	vmk_set("srva", &gone, VMK_WATCH, false);
	IDS(V0, VL_WATCHLIST, "1 ");
	marked_and_here();
	marked_and_played();
	db_shutdown();
	at_set("s1", "1", 0);
}

/* Download Queue: the one on its way, then the rest as they will be fetched. */
static void queue(void)
{
	vid_item a = want(V0, "1"), slow = want(V0, "3"), e = want(V0, "o1");
	int pct = 0;

	OK(!coming(V0, &pct)[0] && pct == -1, "nothing on its way: %s", coming(V0, &pct));
	vsrv_dl_add(V0, &slow, true);
	OK(SOON((coming(V0, &pct), pct > 0)), "its percent: %d", pct);
	vsrv_dl_add(V0, &e, true);
	vsrv_dl_add(V0, &a, true);
	OK(!strcmp(coming(V0, &pct), "3 o1 1"), "in order: %s", coming(V0, &pct));
	OK(vsrv_dl_queue(V0, NULL, 0, &pct) == 3, "counted alone");
	vsrv_dl_cancel(V0, &e);
	OK(!strcmp(coming(V0, &pct), "3 1"), "one cancelled: %s", coming(V0, &pct));
	vsrv_dl_cancel(V0, &slow);
	OK(!strcmp(coming(V0, &pct), "1") || !coming(V0, &pct)[0], "the one on its way: %s", coming(V0, &pct));
	OK(SOON(state(V0, &a) == 1) && !coming(V0, &pct)[0], "the last came");
	OK(vsrv_del(V0, &a) && SOON(parts() == 0), "cleared up");
	usleep(200000);
}

static void settings(void)
{
	char *now;

	servers();
	old_list();
	same_list();
	addresses();
	lists();
	queue();
	usleep(200000);
	now = tree();
	OK(!strcmp(now, g_before), "in the end the card was\n%s and is\n%s", g_before, now);
}
