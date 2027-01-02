/* SPDX-License-Identifier: MIT */
#include "vid.h"

#if !defined(PLATFORM_MIYOO)

#include "atomic.h"
#include "db.h"
#include "vidmark.h"
#include "vidhw.h"
#include "vidname.h"

#include <dirent.h>
#include <errno.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

/* The card's own videos (plorpos-b94k.3): <card>/Videos/Movies, files or a
 * folder per movie, and <card>/Videos/TV Shows/<show>/<season>/.
 *
 * A thread walks the folders, so the screen never waits for the card. What it
 * found is kept in <shared>/video/local.tsv and shown at once the next time,
 * while the walk runs again behind it. The walk reads every folder every time:
 * a folder's own time cannot be trusted to say it changed, because Windows and
 * macOS do not touch it when they add a file on exFAT. What the kept table
 * saves is the slow part, opening each file for its size and length: a file
 * with the same size and time is not opened again.
 *
 * Where a video was left, and what was watched, are this handheld's
 * (db_dev, "vid.p.<path>" = "at_ms dur_ms watched when") and stay when a file
 * goes: the card may only be another one today. The db is used from the main
 * thread alone. */

#define ROOT_MOVIES "Movies"
#define ROOT_SHOWS  "TV Shows"
#define KEY         "vid.p."
#define SAVE_S      30          /* a playing video's place is written this often */
#define SEA_SPECIAL 10000       /* season order: Specials after the numbers, */
#define SEA_NAMED   10001       /* then folders with a name, */
#define SEA_NONE    10002       /* then episodes in no season */

typedef struct {
	char *rel;                  /* under Videos/ */
	char *poster;               /* an image beside it, under Videos/, or NULL */
	int64_t size;
	long mtime;
	bool probed, solo;          /* solo: the only video in a movie's folder, so named by it */
	vn_probe_t p;
	/* from the name, not kept */
	bool ep;
	char *title, *show, *show_title, *sea;   /* sea: "2", or the folder's name */
	int year, show_year, sea_no, ep_no;
} ent;

typedef struct { char *dir, *poster; } dirpic;    /* a show's or season's own */
typedef struct { ent *e; int n, cap; dirpic *d; int nd, capd; } tab;

typedef struct { char *rel; long at, dur, when; bool watched; } place;

static char g_root[1024], g_cache[1024];

/* Shared with the scan's thread, under g_mx. */
static pthread_mutex_t g_mx = PTHREAD_MUTEX_INITIALIZER;
static tab *g_new;              /* a table the main thread has not taken */
static bool g_run, g_again, g_walked;
static bool g_badcard;
static int g_films = -1, g_shows = -1;   /* how many, -1 not known */
static volatile bool g_playing; /* the scan leaves the card to the video */

/* The main thread's. */
static tab *g_tab;
static place *g_pl;
static int g_npl, g_cappl;
static bool g_pl_loaded, g_asked, g_dirty;
static vid_list_kind g_kind;
static vid_sort g_sort;
static char g_parent[512];
static vid_item *g_rows;
static int g_nrows, g_caprows;
static unsigned g_gen;
static char g_why[96];
static vid_item g_next;
static int g_next_st = -1;
static struct lplay {
	vid_play p;
	int st;                 /* 0 none, 1 ready, -1 failed */
	bool on, was_paused;
	time_t saved;
	char why[96];           /* the second's; the first's is g_why */
} g_plays[2];                   /* the second: vid_src.beside's */

/* ---- tables ---------------------------------------------------------------- */

static char *copy(const char *s) { return s ? strdup(s) : NULL; }

static void ent_free(ent *e)
{
	free(e->rel); free(e->poster); free(e->title); free(e->show); free(e->show_title); free(e->sea);
}

static void tab_free(tab *t)
{
	if (!t) return;
	for (int i = 0; i < t->n; i++) ent_free(&t->e[i]);
	for (int i = 0; i < t->nd; i++) { free(t->d[i].dir); free(t->d[i].poster); }
	free(t->e); free(t->d); free(t);
}

static ent *tab_add(tab *t)
{
	if (t->n == t->cap) {
		int cap = t->cap ? t->cap * 2 : 64;
		ent *e = realloc(t->e, (size_t)cap * sizeof *e);

		if (!e) return NULL;
		t->e = e;
		t->cap = cap;
	}
	memset(&t->e[t->n], 0, sizeof *t->e);
	return &t->e[t->n++];
}

static void tab_dir(tab *t, const char *dir, const char *poster)
{
	if (t->nd == t->capd) {
		int cap = t->capd ? t->capd * 2 : 32;
		dirpic *d = realloc(t->d, (size_t)cap * sizeof *d);

		if (!d) return;
		t->d = d;
		t->capd = cap;
	}
	t->d[t->nd++] = (dirpic){ strdup(dir), strdup(poster) };
}

static const char *dir_poster(const tab *t, const char *dir)
{
	for (int i = 0; i < t->nd; i++) if (!strcmp(t->d[i].dir, dir)) return t->d[i].poster;
	return NULL;
}

static const char *base(const char *p) { const char *s = strrchr(p, '/'); return s ? s + 1 : p; }

/* Everything a path says: called for a file just found and for a kept one. */
static void name_it(ent *e)
{
	vn_name n;

	if (!strncmp(e->rel, ROOT_SHOWS "/", sizeof ROOT_SHOWS)) {
		const char *in = e->rel + sizeof ROOT_SHOWS, *sl = strchr(in, '/');
		char dir[512], sea[256] = "";
		vn_name s;

		e->ep = true;
		vn_episode(base(e->rel), &n);
		e->title = strdup(n.title);
		e->ep_no = n.episode;
		if (sl) {
			const char *s2 = strchr(sl + 1, '/');

			snprintf(dir, sizeof dir, "%.*s", (int)(sl - in), in);
			if (s2) snprintf(sea, sizeof sea, "%.*s", (int)(s2 - sl - 1), sl + 1);
		} else {
			/* A file on its own: its show is in its name. */
			snprintf(dir, sizeof dir, "%s", n.show[0] ? n.show : n.title);
			for (char *c = dir; *c; c++) if (*c == '/') *c = ' ';
		}
		vn_movie(dir, &s);                   /* "The Office (2005)" */
		e->show_title = strdup(s.title);
		e->show_year = s.year ? s.year : n.year;
		{
			char id[640];

			snprintf(id, sizeof id, ROOT_SHOWS "/%s", dir);
			e->show = strdup(id);
		}
		/* The folder says the season, else the name does. */
		{
			int k = sea[0] ? vn_season(sea) : n.season;
			char key[256];

			if (k >= 0) snprintf(key, sizeof key, "%d", k);
			else        snprintf(key, sizeof key, "%s", sea);
			e->sea = strdup(key);
			e->sea_no = k > 0 ? k : k == 0 ? SEA_SPECIAL : sea[0] ? SEA_NAMED : SEA_NONE;
		}
		return;
	}
	if (e->solo) {
		char dir[512];

		snprintf(dir, sizeof dir, "%.*s", (int)(base(e->rel) - e->rel - 1), e->rel);
		vn_movie(base(dir), &n);
	} else vn_movie(base(e->rel), &n);
	e->title = strdup(n.title);
	e->year = n.year;
}

static int ent_cmp(const void *a, const void *b)
{
	const ent *x = a, *y = b;
	int c;

	if (x->ep != y->ep) return x->ep - y->ep;
	if (x->ep) {
		if ((c = vn_cmp(x->show_title, y->show_title))) return c;
		if ((c = strcmp(x->show, y->show))) return c;
		if (x->sea_no != y->sea_no) return x->sea_no < y->sea_no ? -1 : 1;
		if ((c = vn_cmp(x->sea, y->sea))) return c;
		/* no number: after the ones with */
		if (x->ep_no != y->ep_no) return !x->ep_no ? 1 : !y->ep_no ? -1 : x->ep_no < y->ep_no ? -1 : 1;
	} else {
		if ((c = vn_cmp(x->title, y->title))) return c;
		if (x->year != y->year) return x->year - y->year;
	}
	return strcmp(x->rel, y->rel);
}

/* ---- the kept table --------------------------------------------------------- */

/* A line a file: V size mtime probed solo w h codec dur <tab> path <tab> image.
 * D <tab> folder <tab> image. */
static char *tab_text(const tab *t, size_t *n)
{
	char *buf = NULL;
	FILE *f = open_memstream(&buf, n);

	if (!f) return NULL;
	fprintf(f, "plorpos-video 2\n");
	for (int i = 0; i < t->n; i++) {
		const ent *e = &t->e[i];

		fprintf(f, "V %lld %ld %d %d %d %d %d %ld %d %d\t%s\t%s\n", (long long)e->size, e->mtime, e->probed, e->solo,
		        e->p.w, e->p.h, (int)e->p.codec, e->p.dur_ms, e->p.fps, e->p.ten, e->rel, e->poster ? e->poster : "");
	}
	for (int i = 0; i < t->nd; i++) fprintf(f, "D\t%s\t%s\n", t->d[i].dir, t->d[i].poster);
	if (fclose(f) != 0) { free(buf); return NULL; }
	return buf;
}

static bool safe_rel(const char *rel)
{
	return (!strncmp(rel, ROOT_MOVIES "/", sizeof ROOT_MOVIES) || !strncmp(rel, ROOT_SHOWS "/", sizeof ROOT_SHOWS)) &&
	       !strstr(rel, "/../");
}

static tab *tab_parse(char *text)
{
	tab *t = calloc(1, sizeof *t);
	char *line, *sv;

	if (!t) return NULL;
	line = strtok_r(text, "\n", &sv);
	if (!line || strcmp(line, "plorpos-video 2")) return t;
	while ((line = strtok_r(NULL, "\n", &sv))) {
		char *a = strchr(line, '\t'), *b = a ? strchr(a + 1, '\t') : NULL;
		long long size;
		long mt, dur;
		int pr, solo, w, h, c, fps, ten;
		ent *e;

		if (!b) continue;
		*a++ = *b++ = '\0';
		if (line[0] == 'D') { tab_dir(t, a, b); continue; }
		if (sscanf(line, "V %lld %ld %d %d %d %d %d %ld %d %d", &size, &mt, &pr, &solo, &w, &h, &c, &dur, &fps, &ten) != 10 ||
		    !safe_rel(a) || !(e = tab_add(t))) continue;
		e->size = size;
		e->mtime = mt;
		e->probed = pr;
		e->solo = solo;
		e->p = (vn_probe_t){ .w = w, .h = h, .dur_ms = dur, .codec = (vn_codec)c, .fps = fps, .ten = ten != 0 };
		e->rel = strdup(a);
		e->poster = *b ? strdup(b) : NULL;
		name_it(e);
	}
	if (t->n) qsort(t->e, (size_t)t->n, sizeof *t->e, ent_cmp);
	return t;
}

/* ---- the walk (its own thread) ----------------------------------------------- */

typedef struct { char **v; int n, cap; } names;

static void names_add(names *l, const char *s)
{
	if (l->n == l->cap) {
		int cap = l->cap ? l->cap * 2 : 16;
		char **v = realloc(l->v, (size_t)cap * sizeof *v);

		if (!v) return;
		l->v = v;
		l->cap = cap;
	}
	if ((l->v[l->n] = strdup(s))) l->n++;
}

static void names_free(names *l)
{
	for (int i = 0; i < l->n; i++) free(l->v[i]);
	free(l->v);
}

static bool image(const char *n)
{
	const char *d = strrchr(n, '.');

	return d && (!strcasecmp(d, ".jpg") || !strcasecmp(d, ".jpeg") || !strcasecmp(d, ".png"));
}

/* Samples and trailers sit beside films and are not films. */
static bool extra(const char *name)
{
	static const char *const W[] = { "sample", "trailer", "samples", "trailers" };
	size_t n = strlen(name), k;
	const char *dot = vn_is_video(name) ? strrchr(name, '.') : NULL;

	if (dot) n = (size_t)(dot - name);
	for (size_t i = 0; i < sizeof W / sizeof *W; i++) {
		k = strlen(W[i]);
		if (n == k && !strncasecmp(name, W[i], k)) return true;
		if (n > k + 1 && strchr("-._", name[n - k - 1]) && !strncasecmp(name + n - k, W[i], k)) return true;
	}
	return false;
}

/* One folder's videos, images and folders. A name with a control character
 * (a line break among them) would break the files it is written into. */
static bool list(const char *rel, names *vid, names *img, names *sub)
{
	char path[2048];
	DIR *d;
	struct dirent *de;

	snprintf(path, sizeof path, "%s/%s", g_root, rel);
	if (!(d = opendir(path))) return false;
	while ((de = readdir(d))) {
		const unsigned char *c = (const unsigned char *)de->d_name;
		bool dir = de->d_type == DT_DIR;

		while (*c >= ' ') c++;
		if (*c || de->d_name[0] == '.' || de->d_name[0] == '@' || de->d_name[0] == '$') continue;
		if (de->d_type == DT_UNKNOWN || de->d_type == DT_LNK) {
			struct stat st;

			if (fstatat(dirfd(d), de->d_name, &st, 0) != 0) continue;
			dir = S_ISDIR(st.st_mode);
		}
		if (extra(de->d_name)) continue;
		if (dir) names_add(sub, de->d_name);
		else if (vn_is_video(de->d_name)) names_add(vid, de->d_name);
		else if (image(de->d_name)) names_add(img, de->d_name);
	}
	closedir(d);
	return true;
}

static const char *folder_image(const names *img)
{
	static const char *const W[] = { "poster.", "folder.", "cover." };

	for (size_t w = 0; w < 3; w++)
		for (int i = 0; i < img->n; i++)
			if (!strncasecmp(img->v[i], W[w], strlen(W[w])) && strchr(img->v[i], '.') == strrchr(img->v[i], '.'))
				return img->v[i];
	return NULL;
}

/* "Film.jpg" beside "Film.mkv", or as Kodi names them "Film-poster.jpg". */
static const char *own_image(const names *img, const char *video)
{
	size_t n = (size_t)(strrchr(video, '.') - video);

	for (int i = 0; i < img->n; i++) {
		const char *e = img->v[i] + n;

		if (strlen(img->v[i]) <= n || strncasecmp(img->v[i], video, n)) continue;
		if (*e == '.' || !strncasecmp(e, "-poster.", 8) || !strncasecmp(e, "-thumb.", 7)) return img->v[i];
	}
	return NULL;
}

static void add_file(tab *t, const char *rel, const char *name, const char *pic, bool solo)
{
	char p[1024], full[2200];
	struct stat st;
	ent *e;

	if (snprintf(p, sizeof p, "%s/%s", rel, name) >= (int)sizeof p) return;
	snprintf(full, sizeof full, "%s/%s", g_root, p);
	if (stat(full, &st) != 0 || !S_ISREG(st.st_mode) || !(e = tab_add(t))) return;
	e->rel = strdup(p);
	e->size = st.st_size;
	e->mtime = (long)st.st_mtime;
	e->solo = solo;
	if (pic) {
		snprintf(p, sizeof p, "%s/%s", rel, pic);
		e->poster = strdup(p);
	}
	name_it(e);
}

static void walk(tab *t, const char *rel, bool shows, int depth)
{
	names vid = { 0 }, img = { 0 }, sub = { 0 };
	const char *pic;
	char p[1024];

	if (depth > 4) return;
	if (!list(rel, &vid, &img, &sub)) {
		if (errno != ENOENT) { pthread_mutex_lock(&g_mx); g_badcard = true; pthread_mutex_unlock(&g_mx); }
		return;
	}
	pic = depth ? folder_image(&img) : NULL;
	if (shows && pic && depth <= 2) {
		snprintf(p, sizeof p, "%s/%s", rel, pic);
		tab_dir(t, rel, p);
	}
	for (int i = 0; i < vid.n; i++) {
		bool solo = !shows && depth && vid.n == 1;
		const char *own = own_image(&img, vid.v[i]);

		add_file(t, rel, vid.v[i], own ? own : solo ? pic : NULL, solo);
	}
	for (int i = 0; i < sub.n; i++)
		if (snprintf(p, sizeof p, "%s/%s", rel, sub.v[i]) < (int)sizeof p) walk(t, p, shows, depth + 1);
	names_free(&vid);
	names_free(&img);
	names_free(&sub);
}

static int rel_cmp(const void *a, const void *b)
{
	return strcmp((*(ent *const *)a)->rel, (*(ent *const *)b)->rel);
}

/* What the last table knew of the files that have not changed. */
static void carry(tab *t, const tab *was)
{
	ent **ix = was && was->n ? malloc((size_t)was->n * sizeof *ix) : NULL;

	if (!ix) return;
	for (int i = 0; i < was->n; i++) ix[i] = &was->e[i];
	if (was->n) qsort(ix, (size_t)was->n, sizeof *ix, rel_cmp);
	for (int i = 0; i < t->n; i++) {
		ent *me = &t->e[i], **o = bsearch(&me, ix, (size_t)was->n, sizeof *ix, rel_cmp);

		if (o && (*o)->probed && (*o)->size == me->size && (*o)->mtime == me->mtime) {
			me->probed = true;
			me->p = (*o)->p;
		}
	}
	free(ix);
}

static tab *tab_copy(const tab *t)
{
	tab *c = calloc(1, sizeof *c);

	if (!c) return NULL;
	for (int i = 0; i < t->n; i++) {
		const ent *e = &t->e[i];
		ent *o = tab_add(c);

		if (!o) break;
		*o = *e;
		o->rel = copy(e->rel); o->poster = copy(e->poster); o->title = copy(e->title);
		o->show = copy(e->show); o->show_title = copy(e->show_title); o->sea = copy(e->sea);
	}
	for (int i = 0; i < t->nd; i++) tab_dir(c, t->d[i].dir, t->d[i].poster);
	return c;
}

static void publish(const tab *t, bool walked)
{
	tab *c = tab_copy(t);

	pthread_mutex_lock(&g_mx);
	if (c) { tab_free(g_new); g_new = c; }
	if (walked && !g_again) g_walked = true;     /* asked again since: not the answer yet */
	pthread_mutex_unlock(&g_mx);
}

static char *slurp(const char *path, size_t *n)
{
	FILE *f = fopen(path, "rb");
	char *b = NULL;
	long sz;

	*n = 0;
	if (!f) return NULL;
	if (fseek(f, 0, SEEK_END) == 0 && (sz = ftell(f)) >= 0 && sz < 32 << 20 && fseek(f, 0, SEEK_SET) == 0 &&
	    (b = malloc((size_t)sz + 1))) {
		*n = fread(b, 1, (size_t)sz, f);
		b[*n] = '\0';
	}
	fclose(f);
	return b;
}

static void count(const tab *t, bool walked)
{
	int films = 0, shows = 0;

	for (int i = 0; i < t->n; i++) {
		if (!t->e[i].ep) films++;
		else if (!i || !t->e[i - 1].ep || strcmp(t->e[i - 1].show, t->e[i].show)) shows++;
	}
	pthread_mutex_lock(&g_mx);
	if (walked ? !g_badcard : g_films < 0) { g_films = films; g_shows = shows; }
	pthread_mutex_unlock(&g_mx);
}

/* For the count alone, Video not opened yet: the kept library, then what the
 * folders hold now. No file is opened. */
static void *count_main(void *arg)
{
	size_t n;
	char *b = slurp(g_cache, &n);
	tab *t = b ? tab_parse(b) : NULL;

	(void)arg;
	if (t) count(t, false);
	tab_free(t);
	free(b);
	if (!(t = calloc(1, sizeof *t))) return NULL;
	walk(t, ROOT_MOVIES, false, 0);
	walk(t, ROOT_SHOWS, true, 0);
	if (t->n) qsort(t->e, (size_t)t->n, sizeof *t->e, ent_cmp);
	count(t, true);
	tab_free(t);
	return NULL;
}

static void *scan_main(void *arg)
{
	static tab *was;            /* this thread's; one runs at a time */
	static char *kept;          /* the file as it is on the card */
	static size_t nkept;

	(void)arg;
	if (!was) {
		char *t = NULL;

		if ((kept = slurp(g_cache, &nkept)) && (t = strdup(kept)) && (was = tab_parse(t)) && was->n)
			publish(was, false);
		free(t);
	}
	for (;;) {
		tab *t = calloc(1, sizeof *t);
		int news = 0;
		size_t n = 0;
		char *text;

		pthread_mutex_lock(&g_mx);
		g_again = g_badcard = false;
		pthread_mutex_unlock(&g_mx);
		if (!t) break;
		walk(t, ROOT_MOVIES, false, 0);
		walk(t, ROOT_SHOWS, true, 0);
		carry(t, was);
		if (t->n) qsort(t->e, (size_t)t->n, sizeof *t->e, ent_cmp);
		publish(t, true);
		count(t, true);
		tab_free(was);
		was = t;
		/* The names are on screen; now what only the files say. */
		for (int i = 0; i < t->n; i++) {
			char full[2200];

			if (t->e[i].probed) continue;
			while (g_playing) usleep(500000);
			snprintf(full, sizeof full, "%s/%s", g_root, t->e[i].rel);
			(void)vn_probe(full, &t->e[i].p);
			t->e[i].probed = true;
			news++;
		}
		if (news) publish(t, true);
		text = tab_text(t, &n);
		if (text && (!kept || n != nkept || memcmp(text, kept, n))) {
			FILE *f = atomic_open(g_cache, 0644);

			if (f) { fwrite(text, 1, n, f); atomic_commit_lazy(f, g_cache); }
			free(kept);
			kept = text;
			nkept = n;
		} else free(text);
		pthread_mutex_lock(&g_mx);
		if (!g_again) { g_run = false; pthread_mutex_unlock(&g_mx); return NULL; }
		pthread_mutex_unlock(&g_mx);
	}
	pthread_mutex_lock(&g_mx);
	g_run = false;
	pthread_mutex_unlock(&g_mx);
	return NULL;
}

static bool spawn(void *(*fn)(void *), void *arg)
{
	pthread_t th;
	pthread_attr_t at;
	bool ok;

	pthread_attr_init(&at);
	pthread_attr_setdetachstate(&at, PTHREAD_CREATE_DETACHED);
	ok = pthread_create(&th, &at, fn, arg) == 0;
	pthread_attr_destroy(&at);
	return ok;
}

static void scan(void)
{
	bool go;

	pthread_mutex_lock(&g_mx);
	go = !g_run;
	g_run = true;
	g_walked = false;
	if (!go) g_again = true;
	pthread_mutex_unlock(&g_mx);
	if (go && !spawn(scan_main, NULL)) {
		pthread_mutex_lock(&g_mx);
		g_run = false;
		g_walked = true;
		pthread_mutex_unlock(&g_mx);
	}
}

/* ---- places ------------------------------------------------------------------- */

static int place_find(const char *rel, bool *found)
{
	int lo = 0, hi = g_npl;

	while (lo < hi) {
		int m = (lo + hi) / 2, c = strcmp(g_pl[m].rel, rel);

		if (!c) { *found = true; return m; }
		if (c < 0) lo = m + 1;
		else hi = m;
	}
	*found = false;
	return lo;
}

static place *place_at(const char *rel, bool make)
{
	bool found;
	int i = place_find(rel, &found);

	if (found) return &g_pl[i];
	if (!make) return NULL;
	if (g_npl == g_cappl) {
		int cap = g_cappl ? g_cappl * 2 : 64;
		place *p = realloc(g_pl, (size_t)cap * sizeof *p);

		if (!p) return NULL;
		g_pl = p;
		g_cappl = cap;
	}
	memmove(&g_pl[i + 1], &g_pl[i], (size_t)(g_npl - i) * sizeof *g_pl);
	g_pl[i] = (place){ .rel = strdup(rel) };
	g_npl++;
	return &g_pl[i];
}

static bool place_row(const char *key, const char *value, void *ctx)
{
	long at, dur, when;
	int w;
	place *p;

	(void)ctx;
	if (sscanf(value, "%ld %ld %d %ld", &at, &dur, &w, &when) == 4 && (p = place_at(key + strlen(KEY), true))) {
		p->at = at; p->dur = dur; p->watched = w; p->when = when;
	}
	return true;
}

static void places_load(void)
{
	if (g_pl_loaded) return;
	g_pl_loaded = true;
	db_each_prefix(db_dev(), KEY, place_row, NULL);
}

static void place_save(const char *rel)
{
	char key[1100], v[96];
	place *p = place_at(rel, false);

	snprintf(key, sizeof key, KEY "%s", rel);
	if (!p || (!p->at && !p->watched)) { db_del(db_dev(), key); return; }
	snprintf(v, sizeof v, "%ld %ld %d %ld", p->at, p->dur, p->watched, p->when);
	db_set_str(db_dev(), key, v);
}

/* A place in the first 15 seconds is the start. */
#define NEAR_START 15000

static void place_set(const char *rel, long at, long len, int watched, bool save)
{
	place *p;

	places_load();
	if (!(p = place_at(rel, true))) return;
	p->at = at < NEAR_START ? 0 : at;
	if (len > 0) p->dur = len;
	if (watched >= 0) p->watched = watched;
	p->when = (long)time(NULL);
	g_dirty = true;
	if (save) place_save(rel);
}

/* ---- rows --------------------------------------------------------------------- */

static vid_item *row_add(void)
{
	if (g_nrows == g_caprows) {
		int cap = g_caprows ? g_caprows * 2 : 64;
		vid_item *r = realloc(g_rows, (size_t)cap * sizeof *r);

		if (!r) return NULL;
		g_rows = r;
		g_caprows = cap;
	}
	memset(&g_rows[g_nrows], 0, sizeof *g_rows);
	return &g_rows[g_nrows++];
}

/* fits: a path longer than an id cannot be found again, so it is not shown. */
static bool set_id(vid_item *o, const char *id)
{
	return snprintf(o->id, sizeof o->id, "%s", id) < (int)sizeof o->id;
}

static void season_dir(const ent *e, char *out, size_t n)
{
	const char *in = e->rel + strlen(e->show), *sl = *in == '/' ? strchr(in + 1, '/') : NULL;

	snprintf(out, n, "%.*s", sl ? (int)(sl - e->rel) : 0, e->rel);
}

static void thumb(vid_item *o, const ent *e, bool own)
{
	char dir[1024];
	const char *p = own ? e->poster : NULL;

	if (!p && e->ep && o->kind != VK_SHOW) { season_dir(e, dir, sizeof dir); if (dir[0]) p = dir_poster(g_tab, dir); }
	if (!p && e->ep) p = dir_poster(g_tab, e->show);
	if (p && snprintf(o->thumb, sizeof o->thumb, "%s", p) >= (int)sizeof o->thumb) o->thumb[0] = '\0';
}

static bool fill(vid_item *o, const ent *e)
{
	const place *p = place_at(e->rel, false);
	vid_caps_t c = *vid_caps_device();

	memset(o, 0, sizeof *o);
	o->kind = e->ep ? VK_EPISODE : VK_MOVIE;
	if (!set_id(o, e->rel)) return false;
	vid_hw_caps(&c, o->id);
	snprintf(o->title, sizeof o->title, "%s", e->title);
	o->year = e->year;
	o->added = e->mtime;
	if (e->ep) {
		snprintf(o->show, sizeof o->show, "%s", e->show_title);
		o->season = e->sea_no < SEA_SPECIAL ? e->sea_no : 0;
		o->episode = e->ep_no;
	}
	o->dur_ms = e->p.dur_ms ? e->p.dur_ms : p ? p->dur : 0;
	if (p) { o->at_ms = p->at; o->watched = p->watched; }
	o->heavy = vn_heavy(&e->p, e->p.dur_ms > 0 ? (long)(e->size * 8 / e->p.dur_ms) : 0, &c);
	thumb(o, e, true);
	return true;
}

static bool is_watched(const ent *e)
{
	const place *p = place_at(e->rel, false);

	return p && p->watched && !p->at;
}

static void sea_title(const ent *e, char *out, size_t n)
{
	if (e->sea_no < SEA_SPECIAL) snprintf(out, n, "Season %d", e->sea_no);
	else if (e->sea_no == SEA_SPECIAL) snprintf(out, n, "Specials");
	else snprintf(out, n, "%s", e->sea[0] ? e->sea : "Episodes");
}

/* The next thing to see of the show whose episodes are e[a..b): the last one
 * touched if it is part seen, else the one after it. NULL when it was never
 * started, or is seen to the end. */
static const ent *next_up(int a, int b, long *when)
{
	int last = -1;

	*when = 0;
	for (int i = a; i < b; i++) {
		const place *p = place_at(g_tab->e[i].rel, false);

		if (p && (p->at || p->watched) && p->when >= *when) { *when = p->when; last = i; }
	}
	if (last < 0) return NULL;
	if (!is_watched(&g_tab->e[last])) return &g_tab->e[last];
	for (int i = last + 1; i < b; i++)
		if (!is_watched(&g_tab->e[i])) return &g_tab->e[i];
	return NULL;
}

typedef struct { const ent *e; long when; } cont;
static int cont_cmp(const void *a, const void *b)
{
	const cont *x = a, *y = b;

	return x->when != y->when ? (x->when > y->when ? -1 : 1) : strcmp(x->e->rel, y->e->rel);
}

static int show_end(int a)
{
	int b = a + 1;

	while (b < g_tab->n && !strcmp(g_tab->e[b].show, g_tab->e[a].show)) b++;
	return b;
}

static void rows_continue(void)
{
	cont *c = malloc((size_t)(g_tab->n ? g_tab->n : 1) * sizeof *c);
	int n = 0;

	if (!c) return;
	for (int i = 0; i < g_tab->n;) {
		const ent *e = &g_tab->e[i];

		if (e->ep) {
			int b = show_end(i);
			long when;
			const ent *x = next_up(i, b, &when);

			if (x) c[n++] = (cont){ x, when };
			i = b;
		} else {
			const place *p = place_at(e->rel, false);

			if (p && p->at) c[n++] = (cont){ e, p->when };
			i++;
		}
	}
	if (n) qsort(c, (size_t)n, sizeof *c, cont_cmp);
	for (int i = 0; i < n; i++) {
		vid_item *o = row_add();

		if (o && !fill(o, c[i].e)) g_nrows--;
	}
	free(c);
}

/* The show, or the season, whose episodes are e[a..b). */
static bool fill_group(vid_item *o, int a, int b, bool byshow)
{
	const ent *e = &g_tab->e[a];
	char id[900];
	int seen = 0;

	memset(o, 0, sizeof *o);
	for (int i = a; i < b; i++) {
		seen += is_watched(&g_tab->e[i]);
		if (g_tab->e[i].mtime > o->added) o->added = g_tab->e[i].mtime;   /* its newest episode's */
	}
	o->kind = byshow ? VK_SHOW : VK_SEASON;
	if (byshow) {
		snprintf(id, sizeof id, "%s", e->show);
		snprintf(o->title, sizeof o->title, "%s", e->show_title);
		o->year = e->show_year;
	} else {
		snprintf(id, sizeof id, "%s|%s", e->show, e->sea);
		sea_title(e, o->title, sizeof o->title);
		snprintf(o->show, sizeof o->show, "%s", e->show_title);
		o->season = e->sea_no < SEA_SPECIAL ? e->sea_no : 0;
	}
	o->count = b - a;
	o->watched = seen == o->count;
	thumb(o, e, false);
	return set_id(o, id);
}

static int ent_index(const char *rel);

/* What is marked and on the card: a mark stays when its file goes. */
static void rows_marks(void)
{
	vid_item *m;
	int n = vmk_rows("Local", 0, g_kind, &m);

	for (int i = 0; i < n; i++) {
		int a = m[i].kind == VK_SHOW ? 0 : ent_index(m[i].id);
		vid_item *o;

		if (m[i].kind == VK_SHOW) while (a < g_tab->n && (!g_tab->e[a].ep || strcmp(g_tab->e[a].show, m[i].id))) a++;
		if (a < 0 || a == g_tab->n || !(o = row_add())) continue;
		if (!(m[i].kind == VK_SHOW ? fill_group(o, a, show_end(a), true) : fill(o, &g_tab->e[a]))) g_nrows--;
	}
	free(m);
	if (g_kind != VL_WATCHLIST) vn_sort(g_rows, g_nrows, g_sort);
}

static void rows_build(void)
{
	char show[640], sea[256] = "";
	char *bar;

	g_nrows = 0;
	g_gen++;
	if (!g_tab) return;
	if (g_kind == VL_CONTINUE) { rows_continue(); return; }
	if (vid_list_marks(g_kind)) { rows_marks(); return; }
	snprintf(show, sizeof show, "%s", g_parent);
	if (g_kind == VL_EPISODES && (bar = strchr(show, '|'))) {
		*bar = '\0';
		snprintf(sea, sizeof sea, "%s", bar + 1);
	}
	for (int i = 0; i < g_tab->n; i++) {
		const ent *e = &g_tab->e[i];
		vid_item *o = NULL;

		if (g_kind == VL_MOVIES && !e->ep) o = row_add();
		if (g_kind == VL_EPISODES && e->ep && !strcmp(e->show, show) && !strcmp(e->sea, sea)) o = row_add();
		if (o) { if (!fill(o, e)) g_nrows--; continue; }
		if (!e->ep || (g_kind != VL_SHOWS && g_kind != VL_SEASONS)) continue;
		{
			int b = i + 1;
			bool byshow = g_kind == VL_SHOWS;

			while (b < g_tab->n && !strcmp(g_tab->e[b].show, e->show) &&
			       (byshow || (g_tab->e[b].sea_no == e->sea_no && !strcmp(g_tab->e[b].sea, e->sea))))
				b++;
			if ((byshow || !strcmp(e->show, show)) && (o = row_add()) && !fill_group(o, i, b, byshow)) g_nrows--;
			i = b - 1;
		}
	}
	/* The table is by name already. */
	if (g_sort != VSO_NAME && (g_kind == VL_MOVIES || g_kind == VL_SHOWS)) vn_sort(g_rows, g_nrows, g_sort);
}

/* ---- the source ------------------------------------------------------------------ */

static bool l_ready(void) { return g_tab && g_tab->n > 0; }
static const char *l_why(void) { return g_why; }

static void l_sort(vid_sort by) { g_sort = by; }

static void l_count(int *films, int *shows, int *card)
{
	static bool asked;

	pthread_mutex_lock(&g_mx);
	*films = g_films;
	*shows = g_shows;
	pthread_mutex_unlock(&g_mx);
	*card = 0;
	if (*films < 0 && !asked) { asked = true; (void)spawn(count_main, NULL); }
}

void vid_local_rescan(void) { scan(); }

static void l_ask(vid_list_kind k, const char *parent, bool refresh)
{
	g_kind = k;
	snprintf(g_parent, sizeof g_parent, "%s", parent ? parent : "");
	g_dirty = true;
	places_load();
	if (!g_asked || refresh) scan();
	g_asked = true;
}

static vid_state l_poll(const vid_item **rows, int *n, unsigned *gen)
{
	bool walked, bad;

	pthread_mutex_lock(&g_mx);
	if (g_new) { tab_free(g_tab); g_tab = g_new; g_new = NULL; g_dirty = true; }
	walked = g_walked;
	bad = g_badcard;
	pthread_mutex_unlock(&g_mx);
	if (g_dirty) { g_dirty = false; rows_build(); }
	*rows = g_rows;
	*n = g_nrows;
	*gen = g_gen;
	if (!walked) return g_tab ? VS_MORE : VS_WAIT;
	if (bad && !g_tab->n) {
		snprintf(g_why, sizeof g_why, "The " VID_CARD " could not be read.");
		return VS_FAILED;
	}
	return VS_DONE;
}

static bool l_poster(const vid_item *it, char *path, size_t n)
{
	return it->thumb[0] && snprintf(path, n, "%s/%s", g_root, it->thumb) < (int)n;
}

static void play_on(struct lplay *y, bool on)
{
	y->on = on;
	g_playing = g_plays[0].on || g_plays[1].on;
}

static void play_ask(struct lplay *y, char *why, const vid_item *it, long start_ms)
{
	memset(&y->p, 0, sizeof y->p);
	y->p.start_ms = start_ms;
	y->p.dur_ms = it->dur_ms;
	y->st = -1;
	why[0] = '\0';
	if (!safe_rel(it->id) || snprintf(y->p.url, sizeof y->p.url, "%s/%s", g_root, it->id) >= (int)sizeof y->p.url ||
	    access(y->p.url, R_OK) != 0) {
		snprintf(why, sizeof g_why, "The file is not on the " VID_CARD " any more.");
		scan();
		return;
	}
	if (y == &g_plays[1]) y->p.heavy = vn_tall_file(y->p.url);     /* not from the table: it may not say yet */
	y->st = 1;
	play_on(y, true);
	y->saved = time(NULL);
	y->was_paused = false;
}

static int play_poll(const struct lplay *y, vid_play *out)
{
	if (y->st == 1) *out = y->p;
	return y->st;
}

static void play_cancel(struct lplay *y) { y->st = 0; play_on(y, false); }

static void play_report(struct lplay *y, const vid_item *it, bool paused, long at, long len)
{
	time_t now = time(NULL);
	bool save = paused != y->was_paused || now - y->saved >= SAVE_S || now < y->saved;

	if (at <= 0) return;
	y->was_paused = paused;
	if (save) y->saved = now;
	/* A film seen before and begun again keeps its mark until it is done. */
	place_set(it->id, at, len, -1, save);
}

static void play_stopped(struct lplay *y, const vid_item *it, const vid_play *p, long at, long len, bool done)
{
	play_cancel(y);
	if (done) place_set(it->id, 0, len, 1, true);
	else if (at > 0 || p->start_ms > 0) place_set(it->id, at > 0 ? at : p->start_ms, len, -1, true);
}

/* vid_src's calls for one of the two. sub: chosen in the player. */
#define PLAY(P, Y, WHY) \
	static void P##play_ask(const vid_item *it, long ms, const char *sub) { (void)sub; play_ask(Y, WHY, it, ms); } \
	static int P##play_poll(vid_play *out) { return play_poll(Y, out); } \
	static void P##play_cancel(void) { play_cancel(Y); } \
	static void P##report(const vid_item *it, const vid_play *p, bool z, long at, long len) { (void)p; play_report(Y, it, z, at, len); } \
	static void P##stopped(const vid_item *it, const vid_play *p, long at, long len, bool d) { play_stopped(Y, it, p, at, len, d); }
PLAY(l_, &g_plays[0], g_why)
PLAY(l2_, &g_plays[1], g_plays[1].why)
static const char *l2_why(void) { return g_plays[1].why; }

static void l_set_watched(const vid_item *it, bool on)
{
	place_set(it->id, 0, 0, on, true);
}

static int ent_index(const char *rel)
{
	for (int i = 0; g_tab && i < g_tab->n; i++) if (!strcmp(g_tab->e[i].rel, rel)) return i;
	return -1;
}

static void l_next_ask(const vid_item *it)
{
	int i = ent_index(it->id);

	g_next_st = i >= 0 && g_tab->e[i].ep && i + 1 < g_tab->n && !strcmp(g_tab->e[i].show, g_tab->e[i + 1].show) &&
	            fill(&g_next, &g_tab->e[i + 1]) ? 1 : -1;
}

static int l_next_poll(vid_item *out)
{
	if (g_next_st == 1) *out = g_next;
	return g_next_st;
}

static const char *const SIDE[] = { ".srt", ".ass", ".ssa", ".vtt", ".sub", ".idx", ".nfo", ".jpg", ".jpeg", ".png" };

bool vid_local_sides(const vid_item *it)
{
	const char *dot = strrchr(it->id, '.');
	char p[2400];

	for (size_t i = 0; dot && i < sizeof SIDE / sizeof *SIDE; i++) {
		snprintf(p, sizeof p, "%s/%.*s%s", g_root, (int)(dot - it->id), it->id, SIDE[i]);
		if (access(p, F_OK) == 0) return true;
	}
	return false;
}

/* vidsrv.c's, where the build has servers. */
__attribute__((weak)) void vsrv_local_removed(const char *path) { (void)path; }

/* Gigabytes on exFAT take a while to free: a thread's work. The files named
 * after the video go with it, unless another video has the name (Film.mkv
 * beside Film.mp4), and a folder left empty. */
static void *del_main(void *arg)
{
	char *path = arg, *dot = strrchr(path, '.'), *sl;
	char p[2400];
	bool gone = unlink(path) == 0;

	if (gone) {
		snprintf(p, sizeof p, "%.*s", (int)(dot - path), path);
		for (size_t i = vn_stem_used(p, true) ? sizeof SIDE : 0; i < sizeof SIDE / sizeof *SIDE; i++) {
			snprintf(p, sizeof p, "%.*s%s", (int)(dot - path), path, SIDE[i]);
			(void)unlink(p);
		}
		snprintf(p, sizeof p, "%s", path);
		if ((sl = strrchr(path, '/'))) {
			*sl = '\0';
			if (strcmp(base(path), ROOT_MOVIES) && strcmp(base(path), ROOT_SHOWS)) (void)rmdir(path);
		}
		vsrv_local_removed(p);
	}
	free(path);
	scan();
	return NULL;
}

static bool l_del(const vid_item *it)
{
	char p[2200], *arg;
	int i;

	snprintf(p, sizeof p, "%s/%s", g_root, it->id);
	if (!safe_rel(it->id) || !vn_is_video(base(p)) || (access(p, F_OK) == 0 && access(p, W_OK) != 0) || !(arg = strdup(p)))
		return false;
	if (!spawn(del_main, arg)) { free(arg); return false; }
	snprintf(p, sizeof p, KEY "%s", it->id);
	db_del(db_dev(), p);
	{
		place *pl = place_at(it->id, false);

		if (pl) { pl->at = 0; pl->watched = false; pl->when = 0; }
	}
	if ((i = ent_index(it->id)) >= 0) {
		ent_free(&g_tab->e[i]);
		memmove(&g_tab->e[i], &g_tab->e[i + 1], (size_t)(g_tab->n - i - 1) * sizeof *g_tab->e);
		g_tab->n--;
	}
	g_dirty = true;
	return true;
}

static void l_tick(void) { }

const vid_src *vid_local(void)
{
	static const vid_src S2 = {
		.name = "Local", .ready = l_ready, .why = l2_why, .play_ask = l2_play_ask, .play_poll = l2_play_poll,
		.play_cancel = l2_play_cancel, .report = l2_report, .stopped = l2_stopped,
	};
	static const vid_src S = {
		.name = "Local", .ready = l_ready, .why = l_why, .ask = l_ask, .poll = l_poll, .sort = l_sort, .count = l_count, .poster = l_poster,
		.play_ask = l_play_ask, .play_poll = l_play_poll, .play_cancel = l_play_cancel,
		.report = l_report, .stopped = l_stopped, .beside = &S2, .set_watched = l_set_watched,
		.next_ask = l_next_ask, .next_poll = l_next_poll, .del = l_del, .tick = l_tick,
	};

	return &S;
}

void vid_local_init(const char *card, const char *shared)
{
	char dir[1000];

	snprintf(g_root, sizeof g_root, "%.900s/Videos", card);
	snprintf(dir, sizeof dir, "%.900s/video", shared);
	(void)mkdir(dir, 0755);
	snprintf(g_cache, sizeof g_cache, "%.990s/local.tsv", dir);
}

#endif
