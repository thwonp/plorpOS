/* SPDX-License-Identifier: MIT */
/* See vidsrv.h.
 *
 * Threads, all started by the first thing that needs them: one per list asked
 * for (a list left behind while its server does not answer must not hold up
 * the next one's cached rows), one worker for plays, reports and small errands
 * in the order they were asked, one for downloads, and coverq's for posters.
 * `mu` guards what they share; it is never held over a request or a slow
 * write. The rows shown belong to the main thread alone. */
#if !defined(PLATFORM_MIYOO)
#include "vidsrv.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/syscall.h>
#include <sys/vfs.h>
#include <time.h>
#include <unistd.h>
#include <utime.h>

#include "atomic.h"
#include "net.h"
#include "plat_tmp.h"
#include "tailscale.h"
#include "vidhw.h"
#include "vidmark.h"
#include "vidname.h"

#define PAGE_FIRST   50        /* a screenful at once ... */
#define PAGE         500       /* ... then the rest in fewer requests */
#define FRESH_S      600       /* the libraries' cache is shown without asking again this long */
#define ASKS_MAX     6
#define ITEMS        40        /* marked items asked after in one request */
#define REPORT_MS    10000
#define RETRY_MS     30000
#define STACK        (256 * 1024)
#define LOCAL_MAX    32
#define SIDES        3
#define TWIN         ".check-card"        /* part_twin() */
#define PARTS        "Videos/.parts"
#define LIVE_MAX     8
#if defined(PLATFORM_ANDROID)
#include "pd_bridge.h"
#define ROOM         (1LL << 30)        /* the device's own storage: Android and plorp's saves need some of it */
#else
#define ROOM         (64LL << 20)       /* left free on the card, always */
#endif
#define SEG_SYNC     4                  /* segments between two journal lines */
#ifndef FLUSH
#define FLUSH        (8LL << 20)        /* an original is flushed to the card each time this much more is there */
#endif
#define CONV_GAP     2000               /* after a converted play: the next one of it may be coming */
#define PLACE_MS     2000               /* a file on the card waits this long for the server's place */
#define END_MS       1500               /* the way out waits this long for a server */
#define FAT_MAX      0xFFFFFFFFLL       /* FAT32's largest file */
#define FAT_MAGIC    0x4d44

enum { VJ_PLAY, VJ_REPORT, VJ_STOP, VJ_CLOSE, VJ_WATCHED, VJ_NEXT, VJ_ORIG, VJ_SEASON, VJ_ERASE, VJ_PART, VJ_PLACE, VJ_ERRANDS };

/* A download: wanted ('Q'), here ('D') or given up ('F'). The card is the
 * user's: what is here is removed only while it is as we made it, by its size
 * as by its name, and nothing is ever written over. */
typedef struct { char ext[8]; long long size; unsigned long long sum; } side_t;    /* "show": its show's poster.jpg */

typedef struct {
	vid_item it;
	char st;
	bool orig;
	char path[420];                /* 'D': under the card, else "" (it is a part: part_path) */
	char why[160];                 /* 'F': the reason, until a restart */
	long long size;
	side_t side[SIDES];            /* what we put beside it */
} dl_t;

/* An episode of the season asked about. */
typedef struct { vid_item it; vid_orig orig; long long size; } sep_t;
typedef struct { sep_t *e; int n, cap; } sep_list;

typedef struct vjob {
	int kind;
	int pl;                        /* VJ_PLAY, VJ_PLACE: of which play */
	unsigned seq;
	unsigned long long srv;        /* where `id` is from */
	char id[64], sid[64], src[64];
	vid_track aud, sub;            /* VJ_PLAY: wanted, with has_aud, has_sub */
	dl_t *d;                       /* VJ_ERASE: its record */
	unsigned long long key;        /* VJ_PART */
	bool has_aud, has_sub, conv, on, first, left;   /* left: from where it was left, not from `at` */
	int  what;
	long at, len, when;
	struct vjob *next;
} vjob;

typedef struct { unsigned long long srv; char id[64]; vsrv_late what; long at; } late_id;

/* A play: asked for, ready or on. */
typedef struct {
	unsigned pseq; int pst;        /* 0 waiting, 1 ready, -1 failed */
	vid_play pout;
	vsrv_sess cur;
	vid_track tracks[VID_SUBS]; int ntracks;
	vid_track auds[VP_AUDS]; int nauds;
	unsigned place_ms;             /* a file on the card, waiting since then for the server's place; 0 not */
	volatile int play_off;         /* the play being opened is not wanted any more */
	bool playing_conv;             /* a conversion is being watched, or asked for: downloads' wait */
	char why[160], why_ui[160];    /* not the first one's: that is the source's */
	char rp_id[512], rp_sid[64]; bool rp_paused; unsigned rp_ms;   /* the main thread's */
} vplay;

struct vsrv {
	const vsrv_ops *o;
	char card[512], dir[700];
	pthread_mutex_t mu;
	pthread_attr_t at;

	/* the list shown: the main thread's */
	vid_item *rows; int n, cap;
	unsigned gen, dl_seen;
	vid_list_kind kind; char parent[512];
	vid_sort sort;
	vid_state st;
	bool ask_wait, ask_refresh;
	/* what its thread has read since the last poll, under mu */
	unsigned seq;
	struct { vid_item *r; int n, cap, total; bool any, replace, fresh; vid_state st; } in;
	int asks;                      /* list threads alive */
	/* how many films [0] and shows [1] this server has, -1 not known, under mu */
	struct { unsigned long long srv; int n[2]; bool read; } cnt;

	char why[160], why_ui[160], dl_why[160], dl_why_ui[160];
	/* places and marks made here, newer than a cached list, under mu */
	struct { unsigned long long srv; char id[64]; long at; bool watched; long when; } local[LOCAL_MAX];
	int nlocal;
	long touched;                  /* when the last of them was made */

	/* the worker */
	pthread_t th; bool up;
	pthread_cond_t cv;
	vjob *q, *now; int busy;       /* waiting, being done; busy: how many of them tell the server something */

	/* the plays */
	vplay pl[VSRV_PLAYS];
	unsigned conv_end;             /* when the last conversion ended */
	unsigned picks;                /* how often tracks were saved on the server */
	unsigned quiet_ms;             /* a report found no server then: none for a while */

	/* Up Next */
	unsigned nseq; int nst; vid_item nout;

	/* can an original be downloaded */
	unsigned oseq; vid_orig ost;

	/* a season, to be downloaded whole */
	unsigned sseq; int sst;        /* as nst */
	sep_list season; long long sroom;

	/* conversions the server may still be running, under mu; stale: to be stopped */
	struct { char sid[64]; bool stale; } live[LIVE_MAX];
	int nlive;
	late_id *late; int nlate;      /* the items late.tsv has, under mu */
	pthread_mutex_t late_mu; bool ending;   /* vsrv_end writes it too */
	unsigned last_errand;
	bool errand_out;

	/* downloads, under mu */
	pthread_t dth; bool dup;
	pthread_cond_t dcv;
	dl_t *dl; int ndl, cdl;
	unsigned dl_gen;
	int moved;                     /* copies that came to the card or left it, this run */
	char dl_id[512]; unsigned long long dl_srv; char dl_part[1000]; long long dl_size; int dl_pct; int dl_done;
	bool dl_wait_net;
	volatile int dl_stop;
	bool kicked;

	/* posters: the main thread's */
	coverq *cq;
	struct { unsigned long long h; unsigned ms; } wish[64];
	int nwish;
};

#define LOCK()   pthread_mutex_lock(&v->mu)
#define UNLOCK() pthread_mutex_unlock(&v->mu)
#define now_ms   msrv_now_ms
/* What another thread's request is told to stop by. */
#define GET(x)   __atomic_load_n(&(x), __ATOMIC_RELAXED)
#define SET(x, to) __atomic_store_n(&(x), to, __ATOMIC_RELAXED)

/* ---- small helpers ------------------------------------------------------------- */

static unsigned long long fnv(unsigned long long h, const char *s)
{
	for (; *s; s++) h = (h ^ (unsigned char)*s) * 1099511628211ull;
	return (h ^ 0x1f) * 1099511628211ull;     /* so "ab","c" is not "a","bc" */
}
#define FNV0 14695981039346656037ull

/* The server and account signed in to, as vid_item's srv. An id means nothing
 * without it: every Plex server has an item 1. */
static unsigned long long scope(vsrv *v)
{
	unsigned long long h;
	char id[300];

	v->o->identity(id, sizeof id);
	h = fnv(FNV0, id);
	return h ? h : 1;
}

static unsigned long long srv_of(vsrv *v, const vid_item *it) { return it->srv ? it->srv : scope(v); }

/* Now, for a field whose 0 is "not". */
static unsigned stamp(void) { unsigned t = now_ms(); return t ? t : 1; }

static bool offline(vsrv *v) { return msrv_get_offline(v->o->muse()); }

static void why_set(vsrv *v, const char *s)
{
	LOCK(); snprintf(v->why, sizeof v->why, "%s", s); UNLOCK();
}

/* A status in the user's words. */
static const char *why_of(vsrv *v, int code)
{
	if (offline(v)) return "Offline Mode is on";
	if (!net_online()) return "No network";
	switch (code) {
	case 0: case -1: return "The server did not answer";
	case 401: return "The server wants a new sign-in";
	case 403: return "The server does not allow this";
	case 404: return "Not on the server any more";
	}
	return "The server could not do this";
}

static const char OTHER[] = "This is from another server or account";

static bool ok2(int code) { return code >= 200 && code < 300; }

void vsrv_new_sid(char *out, size_t n)
{
	unsigned char r[12];
	int fd = open("/dev/urandom", O_RDONLY), i;
	size_t o;

	if (fd < 0 || read(fd, r, sizeof r) != (ssize_t)sizeof r)
		for (i = 0; i < (int)sizeof r; i++) r[i] = (unsigned char)(rand() ^ (int)now_ms());
	if (fd >= 0) close(fd);
	o = (size_t)snprintf(out, n, "plv-");
	for (i = 0; i < (int)sizeof r && o + 3 < n; i++) o += (size_t)snprintf(out + o, n - o, "%02x", r[i]);
}

static void tmpf(vsrv *v, const char *tag, char *out, size_t n)
{
	static unsigned seq;

	snprintf(out, n, PLAT_TMP "/tortos-v%s-%s-%ld-%u", v->o->tag, tag, (long)getpid(),
	         __atomic_add_fetch(&seq, 1, __ATOMIC_RELAXED));
}

/* A GET of the core's own to a server address, signed; it ends early when
 * `go_on` says no. */
/* An address out of a server's reply: one with a line break in it would go on
 * as another line of curl's or the player's settings. */
static bool url_ok(const char *s)
{
	for (; *s; s++) if ((unsigned char)*s < ' ' || *s == 0x7f) return false;
	return true;
}

static int fetch_while(vsrv *v, const char *url, const char *dest, long long from, int *rc, int timeout_s,
                       const volatile int *cancel, bool (*go_on)(void *), void *arg)
{
	char hdr[600];
	const char *h[1] = { hdr };
	int nh = v->o->hdr(hdr, sizeof hdr), code;

	if (rc) *rc = -1;
	if (offline(v)) return 0;
	if (!url_ok(url)) return -1;
	code = net_fetch_from(url, h, nh, dest, from, rc, 5, timeout_s, cancel, go_on, arg);
	memset(hdr, 0, sizeof hdr);
	if (code == 0) v->o->no_answer();
	return code;
}

static int fetch(vsrv *v, const char *url, const char *dest, long long from, int *rc, int timeout_s,
                 const volatile int *cancel)
{
	return fetch_while(v, url, dest, from, rc, timeout_s, cancel, NULL, NULL);
}

static int fetch_text(vsrv *v, const char *url, char **text, int timeout_s, const volatile int *cancel)
{
	char tmp[128];
	size_t len;
	int code, rc;

	tmpf(v, "m3u", tmp, sizeof tmp);
	code = fetch(v, url, tmp, 0, &rc, timeout_s, cancel);
	*text = code == 200 && rc == 0 ? msrv_slurp(tmp, &len) : NULL;
	unlink(tmp);
	if (code == 200 && !*text) code = rc == 0 ? -1 : 0;
	return code;
}

int vsrv_rows(jsv arr, vsrv_item_fn fn, bool mixed, vid_item **rows, int *got)
{
	jsv it = { 0 }, e;
	int n = 0, cap = 0;

	*rows = NULL;
	*got = 0;
	while (js_next(arr, &it, &e)) {
		++*got;
		if (n == cap) {
			vid_item *r = realloc(*rows, sizeof *r * (size_t)(cap = cap ? cap * 2 : 32));

			if (!r) break;
			*rows = r;
		}
		if (fn(e, mixed, &(*rows)[n])) n++;
	}
	return n;
}

void vsrv_each(jsv arr, vsrv_item_fn fn, vsrv_media_fn mf, vsrv_each_fn each, void *arg)
{
	vp_media *m = malloc(sizeof *m * VP_MEDIA);
	vid_item *it = malloc(sizeof *it);
	jsv i = { 0 }, e;

	while (m && it && js_next(arr, &i, &e))
		if (fn(e, false, it)) each(arg, it, m, mf(e, m, VP_MEDIA));
	free(m); free(it);
}

/* ---- jobs ------------------------------------------------------------------------ */

static void *worker(void *arg);

static void push(vsrv *v, vjob *j)
{
	vjob **p;

	LOCK();
	j->next = NULL;
	for (p = &v->q; *p; p = &(*p)->next) {}
	*p = j;
	if (j->kind == VJ_REPORT || j->kind == VJ_STOP || j->kind == VJ_WATCHED) v->busy++;
	if (!v->up && (v->up = pthread_create(&v->th, &v->at, worker, v) == 0)) pthread_detach(v->th);
	pthread_cond_signal(&v->cv);
	UNLOCK();
}

static vjob *job(int kind, unsigned long long srv, const char *id)
{
	vjob *j = calloc(1, sizeof *j);

	if (!j) return NULL;
	j->kind = kind;
	j->srv = srv;
	j->when = (long)time(NULL);
	if (id) snprintf(j->id, sizeof j->id, "%.63s", id);
	return j;
}

/* ---- lists ------------------------------------------------------------------------ */

static void list_path(vsrv *v, unsigned long long srv, vid_list_kind k, vid_sort by, const char *parent, char *out, size_t n)
{
	static const char *const BY[VSO_COUNT] = { "", "-year", "-added" };

	snprintf(out, n, "%s/lists/%016llx-%d-%08x%s.tsv", v->dir, srv, (int)k, (unsigned)fnv(FNV0, parent), BY[by]);
}

/* Rows for the main thread to take at its next poll: theirs now. False when
 * another list has been asked for since. */
static bool put(vsrv *v, unsigned seq, vid_item *r, int n, int total, bool replace, bool fresh, vid_state st)
{
	LOCK();
	if (seq != v->seq) { UNLOCK(); free(r); return false; }
	if (replace || !v->in.r) {
		free(v->in.r);
		v->in.r = r;
		v->in.n = v->in.cap = n;
		if (replace) v->in.replace = true;
	} else if (n) {
		if (v->in.n + n > v->in.cap) {
			int cap = v->in.n + n + PAGE;
			vid_item *x = realloc(v->in.r, sizeof *x * (size_t)cap);

			if (x) { v->in.r = x; v->in.cap = cap; }
			else n = 0;
		}
		memcpy(v->in.r + v->in.n, r, sizeof *r * (size_t)n);
		v->in.n += n;
		free(r);
	} else free(r);
	v->in.any = true;
	v->in.fresh = fresh;
	if (total > v->in.total) v->in.total = total;
	v->in.st = st;
	UNLOCK();
	return true;
}

static unsigned long long row_hash(unsigned long long h, const vid_item *it)
{
	char nums[120];

	snprintf(nums, sizeof nums, "%d %d %d %d %d %ld %ld %d %ld", (int)it->kind, it->year, it->season, it->episode,
	         it->count, it->dur_ms, it->at_ms, it->watched, it->added);
	return fnv(fnv(fnv(fnv(fnv(h, it->id), it->title), it->show), it->thumb), nums);
}

/* The cached list: its rows (malloc'd), -1 without one. */
static int cache_read(vsrv *v, unsigned long long srv, const char *path, vid_item **out, unsigned long long *hash, long *mtime)
{
	FILE *f = fopen(path, "r");
	struct stat st;
	char line[1800];
	vid_item *r = NULL;
	int n = 0, cap = 0, want = 0, i, k;

	*out = NULL;
	*hash = FNV0;
	if (!f) return -1;
	*mtime = fstat(fileno(f), &st) == 0 ? (long)st.st_mtime : 0;
	if (!fgets(line, sizeof line, f) || sscanf(line, "v1 %d", &want) != 1) { fclose(f); return -1; }
	while (fgets(line, sizeof line, f)) {
		if (n == cap) {
			vid_item *x = realloc(r, sizeof *r * (size_t)(cap = cap ? cap * 2 : want > 0 && want < 100000 ? want : 32));

			if (!x) break;
			r = x;
		}
		if (vp_row_read(line, &r[n])) { r[n].srv = srv; *hash = row_hash(*hash, &r[n]); n++; }
	}
	fclose(f);
	LOCK();
	for (k = 0; k < v->nlocal; k++) {
		if (v->local[k].srv != srv || v->local[k].when < *mtime) continue;
		for (i = 0; i < n; i++)
			if (!strcmp(r[i].id, v->local[k].id)) { r[i].at_ms = v->local[k].at; r[i].watched = v->local[k].watched; }
	}
	UNLOCK();
	*out = r;
	return n;
}

/* Under Offline Mode a list is what of it is on the card. */
static int only_here(vsrv *v, vid_list_kind k, vid_item *r, int n)
{
	int i, d, o = 0;

	LOCK();
	for (i = 0; i < n; i++)
		for (d = 0; d < v->ndl; d++) {
			const dl_t *x = &v->dl[d];
			bool same = k == VL_SHOWS ? x->it.kind == VK_EPISODE && !strcmp(x->it.show, r[i].title)
			          : k == VL_SEASONS ? x->it.kind == VK_EPISODE && !strcmp(x->it.show, r[i].show) && x->it.season == r[i].season
			          : !strcmp(x->it.id, r[i].id);

			if (x->st != 'D' || x->it.srv != r[i].srv || !same) continue;
			if (o != i) r[o] = r[i];
			o++;
			break;
		}
	UNLOCK();
	return o;
}

/* Films, and what is in progress, among the downloads themselves. */
static int from_here(vsrv *v, vid_list_kind k, vid_item **out)
{
	int d, n = 0;
	vid_item *r;

	LOCK();
	r = malloc(sizeof *r * (size_t)(v->ndl ? v->ndl : 1));
	for (d = 0; r && d < v->ndl; d++) {
		const dl_t *x = &v->dl[d];

		if (x->st == 'D' && (k == VL_MOVIES ? x->it.kind == VK_MOVIE : x->it.at_ms > 0 && !x->it.watched)) r[n++] = x->it;
	}
	UNLOCK();
	*out = r;
	return n;
}

typedef struct {
	vsrv *v;
	unsigned seq;
	vid_list_kind k; char parent[512];
	vid_sort by;
	bool refresh;
	vid_item *mine; int nmine;     /* a list of marks: its rows */
} ask_t;

/* What was just watched is told first, so the reply knows it. */
static void told_first(vsrv *v)
{
	bool more;
	int w;

	for (w = 0; w < 80; w++) {
		LOCK(); more = v->busy > 0; UNLOCK();
		if (!more) break;
		usleep(50 * 1000);
	}
}

static dl_t *dl_find(vsrv *v, unsigned long long srv, const char *id);

/* Marked items as the server has them now. One it does not have stays as it
 * was: only the player takes a mark away. */
static void marks_read(vsrv *v, ask_t *a)
{
	unsigned long long srv = scope(v);
	bool *got = calloc((size_t)a->nmine, sizeof *got);
	int i, k, at, code = got ? 200 : 0;

	told_first(v);
	for (at = 0; code == 200 && at < a->nmine; at += ITEMS) {
		int n = a->nmine - at < ITEMS ? a->nmine - at : ITEMS, made = 0;
		vid_item *r = NULL;

		code = v->o->items(a->mine + at, n, &r, &made);
		if (code == 404) { code = 200; made = 0; }        /* not one of them */
		if (scope(v) != srv) code = 0;
		for (i = 0; code == 200 && i < made; i++)
			for (k = at; k < at + n; k++)
				if (!strcmp(a->mine[k].id, r[i].id)) { a->mine[k] = r[i]; a->mine[k].srv = srv; got[k] = true; }
		free(r);
	}
	if (code == 200) {
		LOCK();
		for (k = 0; k < a->nmine; k++) {
			const dl_t *d = got[k] ? NULL : dl_find(v, srv, a->mine[k].id);

			if (d) { a->mine[k].at_ms = d->it.at_ms; a->mine[k].watched = d->it.watched; }
		}
		UNLOCK();
		put(v, a->seq, a->mine, a->nmine, a->nmine, true, true, VS_DONE);
		a->mine = NULL;
	} else put(v, a->seq, NULL, 0, 0, false, false, VS_DONE);
	free(got);
}

/* ---- how many ---- */

/* Under the lock: the counts are this server's. */
static void count_for(vsrv *v, unsigned long long srv)
{
	if (v->cnt.srv == srv) return;
	v->cnt.srv = srv;
	v->cnt.n[0] = v->cnt.n[1] = -1;
	v->cnt.read = false;
}

/* The kept lists' own counts, of the newest one of each kind. */
static void *count_main(void *arg)
{
	vsrv *v = arg;
	unsigned long long srv = scope(v);
	int n[2] = { -1, -1 };

	for (int k = 0; k < 2; k++) {
		time_t newest = 0;

		for (int s = 0; s < VSO_COUNT; s++) {
			char path[900], line[32];
			struct stat st;
			int c;
			FILE *f;

			list_path(v, srv, k ? VL_SHOWS : VL_MOVIES, (vid_sort)s, "", path, sizeof path);
			if (!(f = fopen(path, "r"))) continue;
			if (fgets(line, sizeof line, f) && sscanf(line, "v1 %d", &c) == 1 && fstat(fileno(f), &st) == 0 && st.st_mtime >= newest) {
				newest = st.st_mtime;
				n[k] = c;
			}
			fclose(f);
		}
	}
	LOCK();
	if (v->cnt.srv == srv) for (int k = 0; k < 2; k++) if (v->cnt.n[k] < 0) v->cnt.n[k] = n[k];   /* a list read meanwhile knows better */
	UNLOCK();
	return NULL;
}

void vsrv_count(vsrv *v, int *films, int *shows, int *card)
{
	unsigned long long srv = scope(v);
	pthread_t th;
	bool read;

	LOCK();
	count_for(v, srv);
	read = !v->cnt.read;
	v->cnt.read = true;
	*films = v->cnt.n[0];
	*shows = v->cnt.n[1];
	*card = v->moved;
	UNLOCK();
	if (read && pthread_create(&th, &v->at, count_main, v) == 0) pthread_detach(th);
}

/* Rows kept from before have the place their own list last read; the record of
 * a copy is told by every list and play since. True: one differed. */
static bool from_copies(vsrv *v, vid_item *r, int n)
{
	bool differs = false;

	LOCK();
	for (int d = 0; d < v->ndl; d++) {
		const dl_t *x = &v->dl[d];

		for (int i = 0; x->st == 'D' && i < n; i++) {
			if (r[i].srv != x->it.srv || strcmp(r[i].id, x->it.id)) continue;
			if (r[i].at_ms == x->it.at_ms && r[i].watched == x->it.watched) continue;
			r[i].at_ms = x->it.at_ms;
			r[i].watched = x->it.watched;
			differs = true;
		}
	}
	UNLOCK();
	return differs;
}

static void list_read(vsrv *v, const ask_t *a)
{
	char path[900], tmp[930], *text = NULL;
	size_t len = 0;
	vid_item *r, *last = NULL;
	unsigned long long was, h = FNV0, srv = scope(v);
	long mtime = 0, now = (long)time(NULL);
	int n, had, start = 0, count = 0, total = 0, code = 0, nlast = 0, s;
	bool lib = a->k == VL_MOVIES || a->k == VL_SHOWS, more = true, stale, moved;
	FILE *f;

	list_path(v, srv, a->k, a->by, a->parent, path, sizeof path);
	if (offline(v) && (a->k == VL_MOVIES || a->k == VL_CONTINUE)) {
		n = from_here(v, a->k, &r);
		if (lib) vn_sort(r, n, a->by);
		put(v, a->seq, r, n, n, true, false, VS_DONE);
		return;
	}
	had = cache_read(v, srv, path, &r, &was, &mtime);
	/* Never read in this order: until it is, another order's rows in this one. */
	for (s = 0; lib && had < 0 && s < VSO_COUNT; s++) {
		list_path(v, srv, a->k, (vid_sort)s, a->parent, tmp, sizeof tmp);
		if ((had = cache_read(v, srv, tmp, &r, &was, &mtime)) < 0) continue;
		vn_sort(r, had, a->by);
		was = 0;
		mtime = 0;
	}
	moved = had > 0 && from_copies(v, r, had);
	if (offline(v)) {
		n = had > 0 ? only_here(v, a->k, r, had) : 0;
		put(v, a->seq, r, n, n, true, false, VS_DONE);
		return;
	}
	LOCK(); stale = moved || v->touched >= mtime; UNLOCK();
	if (had >= 0) {
		bool done = lib && !a->refresh && !stale && now >= mtime && now - mtime < FRESH_S;

		if (!put(v, a->seq, r, had, had, true, false, done ? VS_DONE : had ? VS_MORE : VS_WAIT) || done) return;
	}
	told_first(v);
	/* In memory first: a list that did not change is not written again. */
	if ((f = open_memstream(&text, &len))) fprintf(f, "v1 %08d\n", 0);
	for (;;) {
		int made = 0, got = 0, tot = 0, i, k;

		r = NULL;
		code = v->o->page(a->k, a->parent, a->by, start, start ? PAGE : PAGE_FIRST, &r, &made, &got, &tot);
		if (code == 200 && scope(v) != srv) code = 0;      /* another server's rows by now */
		if (code != 200) { free(r); break; }
		if (tot > total) total = tot;
		start += got;
		/* Pages can overlap when the library changes between two (Jellyfin
		 * 12 does it by itself): a row of the page before is not shown twice. */
		for (i = k = 0; i < made; i++) {
			int j;

			for (j = 0; j < nlast && strcmp(last[j].id, r[i].id); j++) {}
			if (j < nlast) continue;
			if (k != i) r[k] = r[i];
			r[k].srv = srv;
			h = row_hash(h, &r[k]);
			if (f) vp_row_write(f, &r[k]);
			k++;
		}
		free(last);
		last = k ? malloc(sizeof *last * (size_t)k) : NULL;
		nlast = last ? k : 0;
		if (last) memcpy(last, r, sizeof *last * (size_t)k);
		count += k;
		more = got > 0 && (total > 0 ? start < total : got >= (start == got ? PAGE_FIRST : PAGE));
		if (had >= 0) {
			free(r);                          /* the cached rows stand until the end */
			LOCK(); k = v->seq == a->seq; UNLOCK();
			if (!k) break;
		} else if (!put(v, a->seq, r, k, total, false, true, more ? VS_MORE : VS_DONE)) break;
		if (!more) break;
	}
	free(last);
	if (code != 200 || more) {                /* no answer, or another list wanted */
		if (f) { fclose(f); free(text); }
		if (code != 200) {
			why_set(v, why_of(v, code));
			put(v, a->seq, NULL, 0, 0, false, false, had >= 0 || count ? VS_DONE : VS_FAILED);
		}
		return;
	}
	if (lib) {
		LOCK();
		count_for(v, srv);
		v->cnt.n[a->k == VL_SHOWS] = count;
		UNLOCK();
	}
	if (f) {
		bool good = !ferror(f), same = had >= 0 && h == was && count == had;
		char head[16];

		good &= fclose(f) == 0;
		if (same) utime(path, NULL);            /* as good as new: see FRESH_S */
		else {
			snprintf(tmp, sizeof tmp, "%s.%u", path, a->seq);
			if (good && (good = (f = fopen(tmp, "w")) != NULL)) {
				snprintf(head, sizeof head, "v1 %08d\n", count);
				memcpy(text, head, strlen(head));
				good = fwrite(text, 1, len, f) == len;
				good &= fclose(f) == 0;
				/* Out of the way first: some of our kernels never free an exFAT
				 * file that is renamed over (plorpos-7ny.48). */
				if (good) unlink(path);
				good = good && rename(tmp, path) == 0;
				if (!good) unlink(tmp);
			}
			if (!good && had >= 0) had = -2;
		}
		free(text);
	}
	if (had == -1) return;                    /* shown page by page already */
	if (had >= 0 && h == was && count == had && !stale) {
		put(v, a->seq, NULL, 0, 0, false, true, VS_DONE);
		return;
	}
	if (had == -2 || (n = cache_read(v, srv, path, &r, &was, &mtime)) < 0) {
		why_set(v, "The " VID_CARD " could not be written");
		put(v, a->seq, NULL, 0, 0, false, false, VS_DONE);
		return;
	}
	put(v, a->seq, r, n, n, true, true, VS_DONE);
}

static void *list_main(void *arg)
{
	ask_t *a = arg;
	vsrv *v = a->v;

	if (a->mine) marks_read(v, a);
	else list_read(v, a);
	LOCK(); v->asks--; UNLOCK();
	free(a->mine);
	free(a);
	return NULL;
}

static void list_start(vsrv *v)
{
	ask_t *a;
	pthread_t th;
	bool room;

	LOCK(); room = v->asks < ASKS_MAX; if (room) v->asks++; UNLOCK();
	v->ask_wait = !room;
	if (!room) return;                        /* poll tries again */
	if ((a = calloc(1, sizeof *a))) {
		*a = (ask_t){ .v = v, .seq = v->seq, .k = v->kind, .refresh = v->ask_refresh };
		snprintf(a->parent, sizeof a->parent, "%s", v->parent);
		if (v->kind == VL_MOVIES || v->kind == VL_SHOWS) a->by = v->sort;
		if (vid_list_marks(v->kind) && (a->mine = malloc(sizeof *a->mine * (size_t)v->n))) {
			memcpy(a->mine, v->rows, sizeof *a->mine * (size_t)v->n);
			a->nmine = v->n;
		}
		if ((a->mine || !vid_list_marks(v->kind)) && pthread_create(&th, &v->at, list_main, a) == 0) { pthread_detach(th); return; }
		free(a->mine);
		free(a);
	}
	LOCK(); v->asks--; UNLOCK();
	v->st = VS_FAILED;
}

/* vid_item's dl. One given up is neither here nor coming: it can be asked for again. */
static signed char dl_mark(const dl_t *d) { return d->st == 'D' ? 1 : d->st == 'Q' ? 2 : 0; }

/* A place or mark made here that the server may not have yet: waiting in
 * late.tsv, or still with the worker. Under the lock. */
static bool unsent(vsrv *v, unsigned long long srv, const char *id)
{
	const vjob *j;
	int i;

	for (i = 0; i < v->nlate; i++) if (v->late[i].srv == srv && !strcmp(v->late[i].id, id)) return true;
	for (j = v->now ? v->now : v->q; j; j = j == v->now ? v->q : j->next)
		if ((j->kind == VJ_REPORT || j->kind == VJ_STOP || j->kind == VJ_WATCHED) && j->srv == srv && !strcmp(j->id, id)) return true;
	return false;
}

static int cmp_here(const void *pa, const void *pb)
{
	const vid_item *a = pa, *b = pb;
	int c;

	if ((a->dl == 2) != (b->dl == 2)) return a->dl == 2 ? -1 : 1;     /* on its way first */
	if ((c = strcasecmp(a->show[0] ? a->show : a->title, b->show[0] ? b->show : b->title))) return c;
	if (a->season != b->season) return a->season - b->season;
	if (a->episode != b->episode) return a->episode - b->episode;
	return strcmp(a->id, b->id);
}

static void dl_save(vsrv *v);

static void rows_from_downloads(vsrv *v)
{
	int d;

	LOCK();
	v->n = 0;
	if (v->ndl > v->cap) {
		vid_item *r = realloc(v->rows, sizeof *r * (size_t)v->ndl);

		if (r) { v->rows = r; v->cap = v->ndl; }
	}
	for (d = 0; d < v->ndl && v->n < v->cap; d++) {
		v->rows[v->n] = v->dl[d].it;
		v->rows[v->n++].dl = v->dl[d].st == 'F' ? v->dl[d].orig ? -1 : -2 : dl_mark(&v->dl[d]);
	}
	v->dl_seen = v->dl_gen;
	UNLOCK();
	if (v->n) qsort(v->rows, (size_t)v->n, sizeof *v->rows, cmp_here);
	v->gen++;
}

static void dress(vsrv *v, int from, bool fresh);

/* The marks of this server and account, as they were last seen. */
static void rows_from_marks(vsrv *v)
{
	int i, k;

	free(v->rows);
	v->n = v->cap = vmk_rows(v->o->name, scope(v), v->kind, &v->rows);
	if (v->kind != VL_WATCHLIST) vn_sort(v->rows, v->n, v->sort);
	from_copies(v, v->rows, v->n);
	LOCK();
	for (k = 0; k < v->nlocal; k++)
		for (i = 0; i < v->n; i++)
			if (v->rows[i].srv == v->local[k].srv && !strcmp(v->rows[i].id, v->local[k].id)) {
				v->rows[i].at_ms = v->local[k].at;
				v->rows[i].watched = v->local[k].watched;
			}
	UNLOCK();
	dress(v, 0, false);
}

void vsrv_sort(vsrv *v, vid_sort by) { v->sort = by; }

void vsrv_ask(vsrv *v, vid_list_kind k, const char *parent, bool refresh)
{
	LOCK();
	v->seq++;
	free(v->in.r);
	memset(&v->in, 0, sizeof v->in);
	v->why[0] = '\0';
	UNLOCK();
	v->kind = k;
	snprintf(v->parent, sizeof v->parent, "%s", parent ? parent : "");
	v->n = 0;
	v->gen++;
	v->st = VS_WAIT;
	v->ask_refresh = refresh;
	v->ask_wait = false;
	if (k == VL_DOWNLOADS) { rows_from_downloads(v); v->st = VS_DONE; return; }
	if (vid_list_marks(k)) {
		rows_from_marks(v);
		v->st = v->n && !offline(v) ? VS_MORE : VS_DONE;
		if (v->st == VS_MORE) list_start(v);
		return;
	}
	/* A long library's memory goes back when another list is shown. */
	if (v->cap > 1000) { free(v->rows); v->rows = NULL; v->cap = 0; }
	list_start(v);
}

/* What is known here about rows from..n: on the card or not, and for one that
 * is, the newer of the two places: the server's (`fresh`: these rows are what
 * it says now), but for one it has not been told yet. */
static void dress(vsrv *v, int from, bool fresh)
{
	bool learned = false;
	int d, i;

	LOCK();
	for (i = from; i < v->n; i++) v->rows[i].dl = 0;
	for (d = 0; d < v->ndl; d++) {
		dl_t *x = &v->dl[d];

		for (i = from; i < v->n; i++) {
			vid_item *r = &v->rows[i];

			if (r->srv != x->it.srv || strcmp(r->id, x->it.id)) continue;
			r->dl = dl_mark(x);
			if (unsent(v, r->srv, r->id)) { r->at_ms = x->it.at_ms; r->watched = x->it.watched; }
			else if (fresh && (x->it.at_ms != r->at_ms || x->it.watched != r->watched)) {
				x->it.at_ms = r->at_ms;
				x->it.watched = r->watched;
				learned = true;
			}
		}
	}
	if (learned) dl_save(v);
	for (d = 0; d < v->nlate; d++) {
		const late_id *l = &v->late[d];

		for (i = from; i < v->n; i++) {
			vid_item *r = &v->rows[i];

			if (r->srv != l->srv || strcmp(r->id, l->id)) continue;
			r->at_ms = l->what == VT_PLACE ? l->at : 0;
			if (l->what != VT_PLACE) r->watched = l->what == VT_WATCHED;
		}
	}
	v->dl_seen = v->dl_gen;
	UNLOCK();
}

vid_state vsrv_poll(vsrv *v, const vid_item **rows, int *n, unsigned *gen)
{
	vid_item *r = NULL;
	int k = 0, total = 0;
	bool any, replace = false, fresh = false, dl;

	if (v->ask_wait) list_start(v);
	LOCK();
	if ((any = v->in.any)) {
		r = v->in.r; k = v->in.n; total = v->in.total;
		replace = v->in.replace; fresh = v->in.fresh;
		v->st = v->in.st;
		v->in.r = NULL;
		v->in.n = v->in.cap = 0;
		v->in.any = v->in.replace = false;
	}
	dl = v->dl_seen != v->dl_gen;
	UNLOCK();
	if (any && (replace || k)) {
		int from = replace ? 0 : v->n;

		if (replace || (!v->n && !v->cap && total <= k)) {
			free(v->rows);
			v->rows = r; v->n = v->cap = k;
			r = NULL;
		} else {
			if (v->n + k > v->cap) {
				int cap = v->n + k > total ? v->n + k : total;
				vid_item *x = realloc(v->rows, sizeof *x * (size_t)cap);

				if (x) { v->rows = x; v->cap = cap; }
			}
			if (v->n + k <= v->cap) { memcpy(v->rows + v->n, r, sizeof *r * (size_t)k); v->n += k; }
		}
		dress(v, from, fresh);
		v->gen++;
		if (fresh && vid_list_marks(v->kind)) vmk_seen(v->o->name, v->rows, v->n);
	} else if (any && fresh) dress(v, 0, true);       /* the cached rows are the server's too */
	free(r);
	if (dl) {
		if (v->kind == VL_DOWNLOADS) rows_from_downloads(v);
		else { dress(v, 0, false); v->gen++; }
	}
	*rows = v->rows;
	*n = v->n;
	*gen = v->gen;
	return v->st;
}

/* ---- downloads: the record --------------------------------------------------------- */

static void dl_file(vsrv *v, char *out, size_t n) { snprintf(out, n, "%s/downloads.tsv", v->dir); }

/* Under the lock: a few KB, renamed in and flushed behind. */
static void dl_save(vsrv *v)
{
	char p[760];
	FILE *f;
	int i;

	dl_file(v, p, sizeof p);
	v->dl_gen++;
	if (!(f = atomic_open(p, 0644))) return;
	for (i = 0; i < v->ndl; i++) {
		const dl_t *d = &v->dl[i];

		fprintf(f, "%c\t%d\t%016llx\t%s\t%lld\t", d->st, d->orig, d->it.srv, d->path, d->size);
		for (int k = 0; k < SIDES && d->side[k].size; k++) fprintf(f, "%s:%lld:%llx ", d->side[k].ext, d->side[k].size, d->side[k].sum);
		fputc('\t', f);
		vp_row_write(f, &d->it);
	}
	atomic_commit_lazy(f, p);
}

static dl_t *dl_push(vsrv *v)
{
	if (v->ndl == v->cdl) {
		int cap = v->cdl ? v->cdl * 2 : 16;
		dl_t *d = realloc(v->dl, sizeof *d * (size_t)cap);

		if (!d) return NULL;
		v->dl = d; v->cdl = cap;
	}
	memset(&v->dl[v->ndl], 0, sizeof *v->dl);
	return &v->dl[v->ndl++];
}

static void card_path(vsrv *v, const char *rel, char *out, size_t n) { snprintf(out, n, "%s/%s", v->card, rel); }

static long long size_of(const char *p)
{
	struct stat st;

	return stat(p, &st) == 0 ? (long long)st.st_size : 0;
}

/* A path under Videos/ and nowhere else. "Once Upon a Time... in" is one. */
static bool in_videos(const char *rel)
{
	const char *p;

	if (strncmp(rel, "Videos/", 7)) return false;
	for (p = rel; p; p = strchr(p, '/')) {
		p += *p == '/';
		if (!strncmp(p, "..", 2) && (p[2] == '/' || !p[2])) return false;
	}
	return true;
}

/* The copy is on the card, and is the one we made; `p`: where. */
static bool ours(vsrv *v, const dl_t *d, char *p, size_t n)
{
	card_path(v, d->path, p, n);
	return d->path[0] && d->size > 0 && size_of(p) == d->size;
}

static void part_path(vsrv *v, unsigned long long key, char *out, size_t n);
static unsigned long long part_key(const vid_item *it);

/* A power cut in the middle of moving a film in can leave it on the card under
 * both names. FAT and exFAT then have two files on the same clusters: with one
 * deleted, the other's could be given to the next file written. The part gets
 * a name that nothing here ever touches, whatever becomes of the film. */
static void part_twin(vsrv *v, const dl_t *d)
{
	char p[1000], q[1020];

	card_path(v, d->path, p, sizeof p);
	if (!d->path[0] || access(p, F_OK) != 0) return;
	part_path(v, part_key(&d->it), p, sizeof p);
	if (access(p, F_OK) != 0) return;
	snprintf(q, sizeof q, "%s" TWIN, p);
	if (rename(p, q) == 0) fprintf(stderr, "%s: a video was moved in when the power went: check the card on a computer\n", v->o->tag);
}

static void dl_load(vsrv *v)
{
	char p[1000], line[2600];
	FILE *f;

	dl_file(v, p, sizeof p);
	if (!(f = fopen(p, "r"))) return;
	while (fgets(line, sizeof line, f)) {
		char *t[7] = { line }, *s;
		int n = 1, used;
		dl_t d = { 0 }, *x;

		while (n < 7 && (t[n] = strchr(t[n - 1], '\t'))) *t[n]++ = '\0', n++;
		if (n < 7 || !strchr("QDF", t[0][0]) || (t[3][0] && !in_videos(t[3])) || !vp_row_read(t[6], &d.it)) continue;
		d.st = t[0][0];
		d.orig = atoi(t[1]) != 0;
		if (!(d.it.srv = strtoull(t[2], NULL, 16))) continue;
		snprintf(d.path, sizeof d.path, "%s", t[3]);
		d.size = atoll(t[4]);
		for (n = 0, s = t[5]; n < SIDES && sscanf(s, "%7[a-z]:%lld:%llx %n", d.side[n].ext, &d.side[n].size, &d.side[n].sum, &used) == 3; n++) s += used;
		/* Cut off between moving it in and writing that down: it is here. */
		if (d.st != 'D' && d.path[0]) {
			if (ours(v, &d, p, sizeof p)) d.st = 'D';
			else {
				d.path[0] = '\0';
				d.size = 0;
				memset(d.side, 0, sizeof d.side);
			}
		}
		if (d.st == 'D') part_twin(v, &d);
		if ((x = dl_push(v))) *x = d;
	}
	fclose(f);
}

/* Under the lock. */
static dl_t *dl_find(vsrv *v, unsigned long long srv, const char *id)
{
	int i;

	for (i = 0; i < v->ndl; i++) if (v->dl[i].it.srv == srv && !strcmp(v->dl[i].it.id, id)) return &v->dl[i];
	return NULL;
}

static void dl_out(vsrv *v, dl_t *d)
{
	int i = (int)(d - v->dl);

	memmove(d, d + 1, sizeof *d * (size_t)(v->ndl - 1 - i));
	v->ndl--;
}

static void dl_drop(vsrv *v, dl_t *d) { dl_out(v, d); dl_save(v); }

static bool is_file(const char *p)
{
	struct stat st;

	return stat(p, &st) == 0 && S_ISREG(st.st_mode) && st.st_size > 0;
}

/* A path without its extension. */
static void stem(const char *path, char *out, size_t n)
{
	const char *d = strrchr(path, '.');

	snprintf(out, n, "%.*s", (int)(d && !strchr(d, '/') ? (size_t)(d - path) : strlen(path)), path);
}

/* ---- places ------------------------------------------------------------------------- */

/* A place or a mark made here, on everything this side keeps. The main thread's. */
static void mark(vsrv *v, unsigned long long srv, const char *id, long at, bool watched)
{
	dl_t *d;
	int i;

	for (i = 0; i < v->n; i++)
		if (v->rows[i].srv == srv && !strcmp(v->rows[i].id, id)) { v->rows[i].at_ms = at; v->rows[i].watched = watched; v->gen++; }
	LOCK();
	for (i = 0; i < v->nlocal && (v->local[i].srv != srv || strncmp(v->local[i].id, id, sizeof v->local[0].id - 1)); i++) {}
	if (i == LOCAL_MAX) {
		memmove(&v->local[0], &v->local[1], sizeof v->local[0] * (LOCAL_MAX - 1));
		i--;
	} else if (i == v->nlocal) v->nlocal++;
	v->local[i].srv = srv;
	snprintf(v->local[i].id, sizeof v->local[i].id, "%.63s", id);
	v->local[i].at = at;
	v->local[i].watched = watched;
	v->touched = v->local[i].when = (long)time(NULL);
	if ((d = dl_find(v, srv, id))) { d->it.at_ms = at; d->it.watched = watched; dl_save(v); }
	UNLOCK();
}

/* late.tsv: "<what> <id> <at> <len> <when> <srv>", one line an item. One that
 * cannot be sent, its server being signed out of, keeps nothing else back. The
 * worker's, and vsrv_end's: late_mu. */
static void late_file(vsrv *v, char *out, size_t n) { snprintf(out, n, "%s/late.tsv", v->dir); }

typedef struct { int what; char id[64]; long at, len, when; unsigned long long srv; } late_t;

static int late_read(vsrv *v, late_t **out)
{
	char p[760], line[300];
	late_t *l = NULL, x;
	int n = 0;
	FILE *f;

	late_file(v, p, sizeof p);
	if ((f = fopen(p, "r"))) {
		while (fgets(line, sizeof line, f)) {
			late_t *y;

			if (sscanf(line, "%d\t%63[^\t]\t%ld\t%ld\t%ld\t%llx", &x.what, x.id, &x.at, &x.len, &x.when, &x.srv) != 6) continue;
			if (!(y = realloc(l, sizeof *l * (size_t)(n + 1)))) break;
			l = y;
			l[n++] = x;
		}
		fclose(f);
	}
	*out = l;
	return n;
}

static void late_known(vsrv *v, const late_t *l, int n)
{
	late_id *k = n ? malloc(sizeof *k * (size_t)n) : NULL;
	int i;

	if (!k) n = 0;
	for (i = 0; i < n; i++) {
		k[i] = (late_id){ .srv = l[i].srv, .what = (vsrv_late)l[i].what, .at = l[i].at };
		snprintf(k[i].id, sizeof k[i].id, "%s", l[i].id);
	}
	LOCK();
	free(v->late);
	v->late = k;
	v->nlate = n;
	UNLOCK();
}

static void late_write(vsrv *v, const late_t *l, int n)
{
	char p[760];
	FILE *f;
	int i;

	late_file(v, p, sizeof p);
	late_known(v, l, n);
	if (!n) { unlink(p); return; }
	if (!(f = atomic_open(p, 0644))) return;
	for (i = 0; i < n; i++)
		fprintf(f, "%d\t%s\t%ld\t%ld\t%ld\t%016llx\n", l[i].what, l[i].id, l[i].at, l[i].len, l[i].when, l[i].srv);
	atomic_commit(f, p);
}

static void late_add(vsrv *v, unsigned long long srv, const char *id, vsrv_late what, long at, long len, long when)
{
	late_t *l, *y;
	int n, i, o = 0;

	pthread_mutex_lock(&v->late_mu);
	n = late_read(v, &l);

	for (i = 0; i < n; i++) if (l[i].srv != srv || strcmp(l[i].id, id)) l[o++] = l[i];
	if ((y = realloc(l, sizeof *l * (size_t)(o + 1)))) {
		l = y;
		l[o] = (late_t){ .what = (int)what, .at = at, .len = len, .when = when, .srv = srv };
		snprintf(l[o].id, sizeof l[o].id, "%s", id);
		o++;
	}
	late_write(v, l, o);
	pthread_mutex_unlock(&v->late_mu);
	free(l);
}

/* The server has it now: an older one waiting is not to undo it. */
static void late_forget(vsrv *v, unsigned long long srv, const char *id)
{
	late_t *l;
	int n, i, o = 0;

	LOCK(); n = v->nlate; UNLOCK();
	if (!n) return;
	pthread_mutex_lock(&v->late_mu);
	n = late_read(v, &l);
	for (i = 0; i < n; i++) if (l[i].srv != srv || strcmp(l[i].id, id)) l[o++] = l[i];
	if (o != n) late_write(v, l, o);
	pthread_mutex_unlock(&v->late_mu);
	free(l);
}

static void late_send(vsrv *v)
{
	late_t *l;
	int n = late_read(v, &l), i, o = 0, sent = 0;
	bool dead = false;

	for (i = 0; i < n; i++) {
		int code = 0;

		if (!dead && l[i].srv == scope(v)) {
			code = v->o->late(l[i].id, (vsrv_late)l[i].what, l[i].at, l[i].len, l[i].when);
			dead = code <= 0;
		}
		/* An item gone from the server has nobody to tell. */
		if (ok2(code) || code == 404) sent++;
		else l[o++] = l[i];
	}
	pthread_mutex_lock(&v->late_mu);
	if (v->ending) sent = 0;                       /* the file has more in it by now */
	if (sent) {
		late_write(v, l, o);
		fprintf(stderr, "%s: %d video places made offline sent, %d kept\n", v->o->tag, sent, o);
	}
	pthread_mutex_unlock(&v->late_mu);
	free(l);
}

/* ---- conversions running ------------------------------------------------------------- */

/* Under the lock. */
static void live_save(vsrv *v)
{
	char p[760];
	FILE *f;
	int i;

	snprintf(p, sizeof p, "%s/live.tsv", v->dir);
	if (!v->nlive) { unlink(p); return; }
	if (!(f = atomic_open(p, 0600))) return;
	for (i = 0; i < v->nlive; i++) fprintf(f, "%s\n", v->live[i].sid);
	atomic_commit_lazy(f, p);
}

static void live_add(vsrv *v, const char *sid)
{
	LOCK();
	if (v->nlive < LIVE_MAX) {
		snprintf(v->live[v->nlive].sid, sizeof v->live[0].sid, "%s", sid);
		v->live[v->nlive++].stale = false;
		live_save(v);
	}
	UNLOCK();
}

/* Told to stop; with no answer it is told again by the errands. */
static void conv_close(vsrv *v, const char *sid)
{
	int code, i;

	if (!sid[0]) return;
	code = v->o->close(sid);
	if (code <= 0) { usleep(300 * 1000); code = v->o->close(sid); }
	LOCK();
	for (i = 0; i < v->nlive && strcmp(v->live[i].sid, sid); i++) {}
	if (i < v->nlive) {
		if (code > 0) {
			memmove(&v->live[i], &v->live[i + 1], sizeof v->live[0] * (size_t)(v->nlive - 1 - i));
			v->nlive--;
			live_save(v);
		} else v->live[i].stale = true;
	}
	UNLOCK();
	if (code <= 0) fprintf(stderr, "%s: a video conversion could not be stopped yet\n", v->o->tag);
}

static void live_load(vsrv *v)
{
	char p[760], line[80];
	FILE *f;

	snprintf(p, sizeof p, "%s/live.tsv", v->dir);
	if (!(f = fopen(p, "r"))) return;
	while (v->nlive < LIVE_MAX && fgets(line, sizeof line, f)) {
		line[strcspn(line, "\r\n")] = '\0';
		if (!line[0]) continue;
		snprintf(v->live[v->nlive].sid, sizeof v->live[0].sid, "%.63s", line);
		v->live[v->nlive++].stale = true;
	}
	fclose(f);
}

static void live_sweep(vsrv *v)
{
	int i;

	for (;;) {
		char sid[64] = "";

		LOCK();
		for (i = 0; i < v->nlive; i++)
			if (v->live[i].stale) { snprintf(sid, sizeof sid, "%s", v->live[i].sid); v->live[i].stale = false; break; }
		UNLOCK();
		if (!sid[0]) return;
		conv_close(v, sid);
		LOCK();
		for (i = 0; i < v->nlive && !v->live[i].stale; i++) {}
		i = i < v->nlive && !strcmp(v->live[i].sid, sid);
		UNLOCK();
		if (i) return;                          /* no answer: later */
		fprintf(stderr, "%s: stopped a video conversion left running\n", v->o->tag);
	}
}

/* The server the job is about can be told now. */
static bool told(vsrv *v, const vjob *j) { return j->srv == scope(v) && !offline(v) && net_online(); }

/* ---- the play --------------------------------------------------------------------------- */

/* A download is to leave the server's converter alone, under the lock. For a
 * moment after a play too: with other tracks it goes on in a new conversion. */
static bool conv_busy(const vsrv *v)
{
	for (int i = 0; i < VSRV_PLAYS; i++) if (v->pl[i].playing_conv) return true;
	return v->conv_end && now_ms() - v->conv_end < CONV_GAP;
}

/* Where a play's failure is said. */
static char *play_why(vsrv *v, int pl) { return pl ? v->pl[pl].why : v->why; }

/* The subtitle to use: `want` NULL the server's choice, "" none, else an id.
 * *file: it goes beside the video as a file (`loose`: one that can does),
 * rather than into the picture. */
static const vp_sub *sub_pick(const vp_media *m, const char *want, bool direct, bool loose, bool *file)
{
	int i;

	*file = false;
	if (want && !want[0]) return NULL;
	for (i = 0; i < m->nsub; i++) {
		const vp_sub *u = &m->sub[i];

		if (want ? strcmp(u->id, want) != 0 : !u->chosen) continue;
		*file = loose && u->external && u->ext[0];
		return *file || !direct ? u : NULL;
	}
	return NULL;
}

/* It can be asked for: as a file, or in the picture. */
static bool sub_offered(const vp_sub *u, bool direct) { return !direct || (u->external && u->ext[0]); }

/* The one of `u` that `w` means: by its id, else its name, else its language.
 * Among the subtitles only one that can be had. NULL: none is like it. */
static const vp_sub *track_like(const vp_sub *u, int n, const vid_track *w, bool subs, bool direct)
{
	for (int by = 0; by < 3; by++) {
		const char *want = by == 0 ? w->id : by == 1 ? w->label : w->lang;

		for (int i = 0; want[0] && i < n; i++)
			if (!strcmp(by == 0 ? u[i].id : by == 1 ? u[i].label : u[i].lang, want) &&
			    (!subs || sub_offered(&u[i], direct))) return &u[i];
	}
	return NULL;
}

/* The audio tracks a conversion could be asked for with. */
static int aud_tracks(const vp_media *m, bool direct, vid_track *t)
{
	int i, on = 0;

	if (direct || m->naud < 2) return 0;
	for (i = 0; i < m->naud; i++) if (m->ask_aud[0] ? !strcmp(m->aud[i].id, m->ask_aud) : m->aud[i].chosen) on = i;
	for (i = 0; i < m->naud; i++) {
		snprintf(t[i].id, sizeof t[i].id, "%s", m->aud[i].id);
		if (m->aud[i].label[0]) snprintf(t[i].label, sizeof t[i].label, "%s", m->aud[i].label);
		else snprintf(t[i].label, sizeof t[i].label, "Track %d", i + 1);
		snprintf(t[i].lang, sizeof t[i].lang, "%s", m->aud[i].lang);
		t[i].on = i == on;
	}
	return m->naud;
}

/* The subtitles that could be asked for instead, as the user picks them. */
static int sub_tracks(const vp_media *m, const vp_sub *on, bool direct, vid_track *t)
{
	int i, n = 1;

	memset(&t[0], 0, sizeof t[0]);
	snprintf(t[0].label, sizeof t[0].label, "Off");
	snprintf(t[0].lang, sizeof t[0].lang, "off");
	t[0].on = !on;
	for (i = 0; i < m->nsub; i++) {
		const vp_sub *u = &m->sub[i];

		if (!sub_offered(u, direct)) continue;
		snprintf(t[n].id, sizeof t[n].id, "%s", u->id);
		snprintf(t[n].label, sizeof t[n].label, "%s", u->label[0] ? u->label : "Subtitles");
		snprintf(t[n].lang, sizeof t[n].lang, "%s", u->lang);
		t[n++].on = u == on;
	}
	return n > 1 ? n : 0;
}

/* A conversion asked for, its media playlist's address in `url`. The session
 * is on record from the moment it may be running.
 *
 * It is never told a place to start from: both servers start wherever the
 * first segment asked for is. Told one, Plex answers the segments before it
 * with empty ones and then hangs when the first it made is asked for again,
 * which is what a player opening the list and seeking does (71-100 s without
 * a picture on the GKD, 4 s without a place); Jellyfin refuses segments whose
 * address carries one. */
static int conv_open(vsrv *v, const char *id, const vp_media *m, int mi, const vid_caps_t *c, const char *sub,
                     vsrv_sess *s, char *url, size_t n, char *why, size_t wn, const volatile int *cancel)
{
	char *master = (char *)malloc(4096), *text = NULL, uri[2400];
	int code;

	why[0] = '\0';
	memset(s, 0, sizeof *s);
	if (!master) return -1;
	code = v->o->open(id, m, mi, c, sub, s, master, 4096, why, wn);
	s->conv = true;
	if (code == 200) {
		live_add(v, s->sid);
		code = fetch_text(v, master, &text, 40, cancel);
		if (code == 200) {
			if (vp_hls_variant(text, uri, sizeof uri)) vp_url_join(master, uri, url, n);
			else snprintf(url, n, "%s", master);
			if (strlen(url) + 1 >= n) code = -1;    /* cut short: no address at all */
		}
		free(text);
		if (code != 200) { conv_close(v, s->sid); s->sid[0] = '\0'; }
	} else s->sid[0] = '\0';
	memset(master, 0, 4096);
	free(master);
	return code;
}

static void do_play(vsrv *v, vjob *j)
{
	vplay *y = &v->pl[j->pl];
	vp_media *m = malloc(sizeof *m * VP_MEDIA);
	vid_item *it = malloc(sizeof *it);
	vid_play p = { 0 };
	vsrv_sess s = { 0 };
	vid_track *t = calloc(VP_SUBS + 1 + VP_AUDS, sizeof *t);     /* the subtitles, then the audio */
	const vp_sub *u = NULL, *beside = NULL;
	const char *want = NULL;
	char show[320], why[160] = "", url[1200];
	const char *px;
	vid_caps_t c, dev;
	int code = -1, nm = 0, mi, i, nt = 0, na = 0;
	bool direct = false, file = false, wanted, left, tall = false, orig = false;

	LOCK();
	wanted = j->seq == y->pseq;
	if (wanted) SET(y->play_off, 0);
	UNLOCK();
	if (!m || !it || !t || !wanted) goto out;
	code = v->o->item(j->id, it, show, sizeof show, m, VP_MEDIA, &nm);
	if (code == 200 && !nm) { code = -1; snprintf(why, sizeof why, "The server has no file for this"); }
	LOCK(); wanted = j->seq == y->pseq; UNLOCK();
	if (code != 200 || !wanted) goto out;
again:
	c = j->pl ? *vid_caps_beside() : *vid_caps();
	dev = *vid_caps_device();
	vid_hw_caps(&c, j->id);
	vid_hw_caps(&dev, j->id);
	if (orig || c.h264_h >= VN_NO_LIMIT) {       /* orig: below. Convert Videos: Never */
		mi = orig ? vp_small(m, nm, &dev) : -1;
		if (mi < 0) mi = vp_original(m, nm, &dev, &p.heavy);
		direct = mi >= 0;
		if (!direct) mi = 0;
	} else mi = vp_pick(m, nm, &c, &direct);
	if (v->o->slow()) direct = false;
	/* Beside a game nothing over 720p: another version, else converted
	 * whatever Convert Videos says (plorpos-b94k.50). */
	tall = j->pl && vn_tall(m[mi].w, m[mi].h);
	if (tall && !orig) {
		int small = direct ? vp_small(m, nm, &c) : -1;

		direct = small >= 0;
		if (direct) { mi = small; tall = false; }
	}
	if (j->has_sub) {
		u = track_like(m[mi].sub, m[mi].nsub, &j->sub, true, direct);
		if (u) want = u->id;
		else if (!strcmp(j->sub.lang, "off") || !(j->sub.label[0] || j->sub.lang[0])) want = "";
	}
	if (j->has_aud && !direct) {
		const vp_sub *w = track_like(m[mi].aud, m[mi].naud, &j->aud, false, direct);

		if (w) snprintf(m[mi].ask_aud, sizeof m[mi].ask_aud, "%s", w->id);
	}
	if (!direct && v->o->choose) {
		if (!ok2(v->o->choose(&m[mi], want))) {
			fprintf(stderr, "%s: the tracks chosen could not be saved\n", v->o->tag);
			p.refused = true;
			m[mi].ask_aud[0] = '\0';
			want = NULL;
		}
		LOCK(); v->picks++; UNLOCK();
	}
	u = sub_pick(&m[mi], want, direct, direct, &file);
	nt = sub_tracks(&m[mi], u, direct, t);
	na = aud_tracks(&m[mi], direct, t + VP_SUBS + 1);
	if (file) beside = u;
	if (direct && !beside)                       /* offered in the player's own menu */
		for (i = 0; i < m[mi].nsub && !beside; i++)
			if (m[mi].sub[i].external && m[mi].sub[i].ext[0]) beside = &m[mi].sub[i];
	if (direct) {
		vsrv_new_sid(s.sid, sizeof s.sid);
		code = v->o->direct(j->id, &m[mi], s.sid, p.url, sizeof p.url) ? 200 : 0;
	} else
		code = conv_open(v, j->id, &m[mi], mi, &c, u ? u->id : "", &s, p.url, sizeof p.url,
		                 why, sizeof why, &y->play_off);
	if (code == 200 && !url_ok(p.url)) { code = -1; snprintf(why, sizeof why, "The server gave an address that cannot be used"); }
	/* The server answered that it cannot: the original, which is asked about. */
	if (tall && !direct && code != 200 && (code > 0 || why[0]) && !v->o->slow() && !GET(y->play_off) &&
	    vp_original(m, nm, &dev, &p.heavy) >= 0) {
		if (s.conv) conv_close(v, s.sid);
		memset(&s, 0, sizeof s);
		memset(&p, 0, sizeof p);
		why[0] = '\0';
		want = NULL;
		orig = true;
		goto again;
	}
	if (code != 200) { if (s.conv) conv_close(v, s.sid); goto out; }
	if (beside && v->o->sub(j->id, &m[mi], beside, url, sizeof url)) {
		snprintf(p.sub, sizeof p.sub, PLAT_TMP "/tortos-v%s-sub%s.%s", v->o->tag, j->pl ? "2" : "", beside->ext);
		unlink(p.sub);
		if (fetch(v, url, p.sub, 0, NULL, 15, NULL) != 200) p.sub[0] = '\0';
		else p.sub_on = file && beside == u;
	}
	if ((px = ts_proxy())) snprintf(p.proxy, sizeof p.proxy, "%s", px);
	snprintf(p.session, sizeof p.session, "%s", s.sid);
	snprintf(s.item, sizeof s.item, "%s", j->id);
	snprintf(s.src, sizeof s.src, "%s", m[mi].id);
	p.converted = !direct;
	p.heavy = direct && (j->pl ? tall : p.heavy);
	/* The list the play came from may be old: this was played elsewhere since. */
	LOCK(); left = j->left && !unsent(v, j->srv, j->id); UNLOCK();
	p.start_ms = left ? it->at_ms : j->at;
	/* A conversion opens at the end of the piece asked for, up to 3 s on: rather
	 * some of it again than some of it missed. */
	if (!direct && p.start_ms > 0) p.start_ms = p.start_ms > 3000 ? p.start_ms - 3000 : 0;
	p.dur_ms = m[mi].dur_ms > 0 ? m[mi].dur_ms : it->dur_ms;
	fprintf(stderr, "%s: video %dx%d %s %d-bit %d kbps %s\n", v->o->tag, m[mi].w, m[mi].h, m[mi].vcodec,
	        m[mi].depth, m[mi].kbps, direct ? "as it is" : "converted");
out:
	LOCK();
	wanted = j->seq == y->pseq;
	if (wanted) {
		if (code == 200) {
			y->pout = p;
			y->cur = s;
			memcpy(y->tracks, t, sizeof *t * (VP_SUBS + 1));
			y->ntracks = nt;
			memcpy(y->auds, t + VP_SUBS + 1, sizeof *t * VP_AUDS);
			y->nauds = na;
			y->playing_conv = !direct;
			y->pst = 1;
		} else {
			if (!why[0]) snprintf(why, sizeof why, "%s", why_of(v, code));
			snprintf(play_why(v, j->pl), sizeof v->why, "%s", why);
			y->playing_conv = false;
			y->pst = -1;
		}
	}
	UNLOCK();
	if (!wanted && code == 200 && s.conv) conv_close(v, s.sid);
	memset(&p, 0, sizeof p);
	free(m); free(it); free(t);
}

/* Where the server has it, for a file played from the card. */
static void do_place(vsrv *v, vjob *j)
{
	vplay *y = &v->pl[j->pl];
	vp_media *m = malloc(sizeof *m * VP_MEDIA);
	vid_item *it = malloc(sizeof *it);
	char show[320];
	int nm, code = m && it && told(v, j) ? v->o->item(j->id, it, show, sizeof show, m, VP_MEDIA, &nm) : 0;

	LOCK();
	if (j->seq == y->pseq && y->place_ms) {
		if (code == 200 && !unsent(v, j->srv, j->id)) y->pout.start_ms = it->at_ms;
		y->place_ms = 0;
		y->pst = 1;
	}
	UNLOCK();
	free(m); free(it);
}

void vsrv_play_ask(vsrv *v, int pl, const vid_item *it, long start_ms, const char *sub)
{
	vid_track t = { 0 };

	if (sub) snprintf(t.id, sizeof t.id, "%s", sub);
	vsrv_play_as(v, pl, it, start_ms, NULL, sub ? &t : NULL);
}

void vsrv_play_as(vsrv *v, int pl, const vid_item *it, long start_ms, const vid_track *aud, const vid_track *sub)
{
	vplay *y = &v->pl[pl];
	unsigned long long srv = srv_of(v, it);
	bool cur = srv == scope(v), left = start_ms == it->at_ms, gone = false;
	bool ask = left && cur && v->o->ready() && !offline(v) && net_online();
	char path[1000] = "";
	dl_t *d;
	vjob *j;

	vsrv_play_cancel(v, pl);
	LOCK();
	play_why(v, pl)[0] = '\0';
	y->pst = 0;
	y->ntracks = y->nauds = 0;
	if ((d = dl_find(v, srv, it->id)) && d->st == 'D') {
		if (ours(v, d, path, sizeof path)) {
			memset(&y->pout, 0, sizeof y->pout);
			memset(&y->cur, 0, sizeof y->cur);
			snprintf(y->pout.url, sizeof y->pout.url, "%s", path);
			y->pout.start_ms = start_ms;
			y->pout.dur_ms = d->it.dur_ms;
			if (pl) y->pout.heavy = vn_tall_file(path);
			/* With no server there a moment ago, not even a moment's wait. */
			ask = ask && !unsent(v, srv, it->id) && (!v->quiet_ms || now_ms() - v->quiet_ms > 60000) &&
			      (j = job(VJ_PLACE, srv, it->id));
			if (ask) { y->place_ms = stamp(); j->pl = pl; j->seq = y->pseq; }
			else y->pst = 1;
			UNLOCK();
			if (ask) push(v, j);
			return;
		}
		/* Removed some other way, or another file by now. A card not in yet looks the same, so only
		 * with the folder it was in there is the record dropped. */
		*strrchr(path, '/') = '\0';
		gone = access(path, F_OK) == 0;
		if (gone) { v->moved++; dl_drop(v, d); }
	}
	if (!cur) { snprintf(play_why(v, pl), sizeof v->why, "%s", OTHER); y->pst = -1; }
	UNLOCK();
	if (!cur) return;
	if (!(j = job(VJ_PLAY, srv, it->id))) { y->pst = -1; return; }
	j->pl = pl;
	j->seq = y->pseq;
	j->at = start_ms > 0 ? start_ms : 0;
	j->left = left;
	if ((j->has_aud = aud != NULL)) j->aud = *aud;
	if ((j->has_sub = sub != NULL)) j->sub = *sub;
	LOCK(); y->playing_conv = true; UNLOCK();      /* it may be one: known once the server has answered */
	push(v, j);
}

int vsrv_play_poll(vsrv *v, int pl, vid_play *out)
{
	vplay *y = &v->pl[pl];
	int st;

	LOCK();
	if (y->place_ms && now_ms() - y->place_ms > PLACE_MS) { y->place_ms = 0; y->pst = 1; }
	if ((st = y->pst) == 1) *out = y->pout;
	UNLOCK();
	return st;
}

int vsrv_subs(vsrv *v, int pl, const vid_track **out)
{
	vplay *y = &v->pl[pl];
	*out = y->tracks;
	return y->pst == 1 ? y->ntracks : 0;
}

int vsrv_auds(vsrv *v, int pl, const vid_track **out)
{
	vplay *y = &v->pl[pl];
	*out = y->auds;
	return y->pst == 1 ? y->nauds : 0;
}

/* The play is over or was never wanted: its number moves on, so a late answer
 * to it is thrown away, and stopped by the worker that got it. */
static void play_end(vsrv *v, int pl, bool close)
{
	vplay *y = &v->pl[pl];
	char sid[64] = "";
	vjob *j;

	LOCK();
	y->pseq++;
	SET(y->play_off, 1);
	if (close && y->pst == 1 && y->cur.conv) snprintf(sid, sizeof sid, "%s", y->cur.sid);
	y->pst = 0;
	y->place_ms = 0;
	if (y->playing_conv) v->conv_end = stamp();
	y->playing_conv = false;
	memset(&y->pout, 0, sizeof y->pout);
	memset(&y->cur, 0, sizeof y->cur);
	pthread_cond_signal(&v->dcv);
	UNLOCK();
	if (sid[0] && (j = job(VJ_CLOSE, 0, NULL))) { snprintf(j->sid, sizeof j->sid, "%s", sid); push(v, j); }
}

void vsrv_play_cancel(vsrv *v, int pl) { play_end(v, pl, true); }

static void job_play(vsrv *v, const vplay *y, vjob *j, const vid_play *p)
{
	snprintf(j->sid, sizeof j->sid, "%s", p->session);
	j->conv = p->converted;
	LOCK();
	if (!strcmp(y->cur.sid, p->session)) snprintf(j->src, sizeof j->src, "%s", y->cur.src);
	UNLOCK();
}

void vsrv_reported(vsrv *v, int pl, const vid_item *it, const vid_play *p, bool paused, long at_ms, long len_ms)
{
	vplay *y = &v->pl[pl];
	unsigned long long srv = srv_of(v, it);
	unsigned now = now_ms();
	bool same = !strcmp(y->rp_id, it->id) && !strcmp(y->rp_sid, p->session) && y->rp_ms;
	vjob *j;

	if (at_ms <= 0) at_ms = p->start_ms;          /* still loading: not the beginning */
	if (same && paused == y->rp_paused && now - y->rp_ms < REPORT_MS) return;
	snprintf(y->rp_id, sizeof y->rp_id, "%s", it->id);
	snprintf(y->rp_sid, sizeof y->rp_sid, "%s", p->session);
	y->rp_ms = now ? now : 1;
	/* One still waiting to go says this instead. */
	LOCK();
	for (j = v->q; j; j = j->next)
		if (j->kind == VJ_REPORT && j->srv == srv && !strncmp(j->id, it->id, sizeof j->id - 1)) {
			j->at = at_ms; j->len = len_ms;
			j->on |= paused && !y->rp_paused;
			j->what = paused ? VR_PAUSED : VR_PLAYING;
			break;
		}
	UNLOCK();
	if (!j && (j = job(VJ_REPORT, srv, it->id))) {
		job_play(v, y, j, p);
		j->first = !same;
		j->what = paused ? VR_PAUSED : VR_PLAYING;
		j->on = paused && !(same && y->rp_paused);
		j->at = at_ms;
		j->len = len_ms > 0 ? len_ms : it->dur_ms;
		push(v, j);
	}
	y->rp_paused = paused;
}

void vsrv_stopped(vsrv *v, int pl, const vid_item *it, const vid_play *p, long at_ms, long len_ms, bool done)
{
	vplay *y = &v->pl[pl];
	unsigned long long srv = srv_of(v, it);
	vjob *j = job(VJ_STOP, srv, it->id);

	if (len_ms <= 0) len_ms = it->dur_ms;
	if (at_ms <= 0) at_ms = p->start_ms;
	done |= !p->goes_on && len_ms > 0 && at_ms >= len_ms / 10 * 9;
	if (j) {
		job_play(v, y, j, p);
		j->first = strcmp(y->rp_id, it->id) || strcmp(y->rp_sid, p->session) || !y->rp_ms;
		j->on = done;
		j->at = at_ms;
		j->len = len_ms;
	}
	y->rp_id[0] = '\0';
	y->rp_ms = 0;
	play_end(v, pl, false);
	if (j) push(v, j);
	mark(v, srv, it->id, done ? 0 : at_ms, done || it->watched);
}

void vsrv_set_watched(vsrv *v, const vid_item *it, bool on)
{
	unsigned long long srv = srv_of(v, it);
	vjob *j = job(VJ_WATCHED, srv, it->id);

	if (j) { j->on = on; push(v, j); }
	mark(v, srv, it->id, 0, on);
}

static void do_report(vsrv *v, vjob *j)
{
	vsrv_report r = { .id = j->id, .src = j->src, .sid = j->sid, .conv = j->conv, .at_ms = j->at, .len_ms = j->len };
	unsigned quiet;
	int code = 0;

	/* With no server there, a film from the card asks again once a minute. */
	LOCK(); quiet = v->quiet_ms; UNLOCK();
	if (told(v, j) && (!quiet || now_ms() - quiet > 60000)) {
		if (j->first) { r.what = VR_START; code = v->o->report(&r); }
		r.what = j->what;
		if (!j->first || (ok2(code) && j->what == VR_PAUSED)) code = v->o->report(&r);
		LOCK(); v->quiet_ms = code > 0 ? 0 : stamp(); UNLOCK();
		if (ok2(code)) late_forget(v, j->srv, j->id);
	}
	if (code <= 0 && j->on) late_add(v, j->srv, j->id, VT_PLACE, j->at, j->len, j->when);   /* paused: sleep may follow */
}

static void do_stop(vsrv *v, vjob *j)
{
	vsrv_report r = { .id = j->id, .src = j->src, .sid = j->sid, .conv = j->conv, .at_ms = j->at, .len_ms = j->len };
	int code = 0;

	LOCK(); v->quiet_ms = 0; UNLOCK();
	if (told(v, j)) {
		if (j->first) { r.what = VR_START; code = v->o->report(&r); }
		if (!j->first || ok2(code)) { r.what = VR_STOPPED; code = v->o->report(&r); }
		if (ok2(code) && j->on) code = v->o->watched(j->id, true);
	}
	if (j->conv) conv_close(v, j->sid);
	if (ok2(code)) late_forget(v, j->srv, j->id);
	else late_add(v, j->srv, j->id, j->on ? VT_WATCHED : VT_PLACE, j->at, j->len, j->when);
}

/* ---- Up Next ------------------------------------------------------------------------------ */

/* The nearest later episode of the show on the card. */
static bool next_here(vsrv *v, unsigned long long srv, const char *id, vid_item *out)
{
	const dl_t *me, *best = NULL;
	int i;

	LOCK();
	if ((me = dl_find(v, srv, id)))
		for (i = 0; i < v->ndl; i++) {
			const dl_t *d = &v->dl[i];

			if (d->st != 'D' || d->it.srv != srv || d->it.kind != VK_EPISODE || strcmp(d->it.show, me->it.show)) continue;
			if (d->it.season < me->it.season || (d->it.season == me->it.season && d->it.episode <= me->it.episode)) continue;
			if (!me->it.season && d->it.season) continue;       /* nothing follows the specials */
			if (best && (d->it.season > best->it.season ||
			             (d->it.season == best->it.season && d->it.episode > best->it.episode))) continue;
			best = d;
		}
	if (best) { *out = best->it; out->dl = 1; }
	UNLOCK();
	return best != NULL;
}

static void do_next(vsrv *v, vjob *j)
{
	vid_item it;
	int code = offline(v) || j->srv != scope(v) ? 0 : v->o->next(j->id, &it), st = code == 200 ? 1 : -1;

	it.srv = j->srv;
	if (code <= 0 && next_here(v, j->srv, j->id, &it)) st = 1;
	LOCK();
	if (j->seq == v->nseq) {
		if (st == 1) {
			dl_t *d = dl_find(v, it.srv, it.id);

			it.dl = d ? dl_mark(d) : 0;
			v->nout = it;
		}
		v->nst = st;
	}
	UNLOCK();
}

void vsrv_next_ask(vsrv *v, const vid_item *it)
{
	vjob *j = it->kind == VK_EPISODE ? job(VJ_NEXT, srv_of(v, it), it->id) : NULL;

	LOCK(); v->nseq++; v->nst = j ? 0 : -1; UNLOCK();
	if (!j) return;
	j->seq = v->nseq;
	push(v, j);
}

int vsrv_next_poll(vsrv *v, vid_item *out)
{
	int st;

	LOCK();
	if ((st = v->nst) == 1) *out = v->nout;
	UNLOCK();
	return st;
}

/* ---- the worker ------------------------------------------------------------------------------ */

static void erase(vsrv *v, const dl_t *d);
static void erase_part(vsrv *v, unsigned long long key);
static void do_season(vsrv *v, vjob *j);

static void do_orig(vsrv *v, vjob *j)
{
	vp_media *m = malloc(sizeof *m * VP_MEDIA);
	vid_item *it = malloc(sizeof *it);
	char show[320];
	const char *why = NULL;
	int code = -1, nm = 0;
	vid_orig st = VO_FAILED;
	bool heavy;

	bool cur = j->srv == scope(v);

	if (m && it && cur) code = offline(v) ? 0 : v->o->item(j->id, it, show, sizeof show, m, VP_MEDIA, &nm);
	if (code != 200) why = cur ? why_of(v, code) : OTHER;
	else if (!nm) why = "The server has no file for this";
	else if (!v->o->downloads()) why = "This server does not allow downloads";
	else st = vp_original(m, nm, vid_caps_device(), &heavy) < 0 ? VO_NEVER : heavy ? VO_HEAVY : VO_YES;
	LOCK();
	if (j->seq == v->oseq) {
		v->ost = st;
		if (why) snprintf(v->why, sizeof v->why, "%s", why);
	}
	UNLOCK();
	free(m); free(it);
}

void vsrv_dl_ask(vsrv *v, const vid_item *it)
{
	vjob *j = job(VJ_ORIG, srv_of(v, it), it->id);

	LOCK(); v->oseq++; v->ost = j ? VO_WAIT : VO_FAILED; v->why[0] = '\0'; UNLOCK();
	if (!j) return;
	j->seq = v->oseq;
	push(v, j);
}

vid_orig vsrv_dl_poll(vsrv *v)
{
	vid_orig st;

	LOCK(); st = v->ost; UNLOCK();
	return st;
}

/* The launcher is going, perhaps to a power-off: what the server has not been
 * told in a moment is kept for the next time (late.tsv). */
void vsrv_end(vsrv *v)
{
	unsigned t0 = now_ms();
	vjob *j, now = { 0 };
	bool more;

	if (!v) return;
	for (;;) {
		LOCK(); more = v->busy > 0; UNLOCK();
		if (!more) return;
		if (now_ms() - t0 > END_MS) break;
		usleep(10 * 1000);
	}
	pthread_mutex_lock(&v->late_mu); v->ending = true; pthread_mutex_unlock(&v->late_mu);
	LOCK();
	if (v->now) now = *v->now;
	now.next = v->q;
	v->q = NULL;
	UNLOCK();
	for (j = now.id[0] ? &now : now.next; j; j = j->next) {       /* the oldest first */
		if (j->kind == VJ_STOP) late_add(v, j->srv, j->id, j->on ? VT_WATCHED : VT_PLACE, j->at, j->len, j->when);
		if (j->kind == VJ_WATCHED) late_add(v, j->srv, j->id, j->on ? VT_WATCHED : VT_UNWATCHED, 0, 0, j->when);
	}
}

static void *worker(void *arg)
{
	vsrv *v = arg;

	for (;;) {
		vjob *j;
		int code;

		LOCK();
		while (!v->q) pthread_cond_wait(&v->cv, &v->mu);
		j = v->q;
		v->q = j->next;
		v->now = j;
		UNLOCK();
		switch (j->kind) {
		case VJ_PLAY:    do_play(v, j); break;
		case VJ_PLACE:   do_place(v, j); break;
		case VJ_REPORT:  do_report(v, j); break;
		case VJ_STOP:    do_stop(v, j); break;
		case VJ_CLOSE:   conv_close(v, j->sid); break;
		case VJ_NEXT:    do_next(v, j); break;
		case VJ_ORIG:    do_orig(v, j); break;
		case VJ_SEASON:  do_season(v, j); break;
		case VJ_ERASE:   erase(v, j->d); break;
		case VJ_PART:    erase_part(v, j->key); break;
		case VJ_WATCHED:
			code = told(v, j) ? v->o->watched(j->id, j->on) : 0;
			if (code <= 0) late_add(v, j->srv, j->id, j->on ? VT_WATCHED : VT_UNWATCHED, 0, 0, j->when);
			else late_forget(v, j->srv, j->id);
			break;
		case VJ_ERRANDS:
			live_sweep(v);
			late_send(v);
			LOCK(); v->errand_out = false; UNLOCK();
			break;
		}
		LOCK();
		v->now = NULL;
		if (j->kind == VJ_REPORT || j->kind == VJ_STOP || j->kind == VJ_WATCHED) v->busy--;
		UNLOCK();
		free(j->d);
		free(j);
	}
	return NULL;
}

/* ---- posters ----------------------------------------------------------------------------------- */

bool vsrv_poster_fetch(vsrv *v, const char *thumb, const char *base)
{
	char part[900], dest[900];

	if (offline(v)) return false;
	snprintf(part, sizeof part, "%s.%lx", base, (unsigned long)pthread_self());
	snprintf(dest, sizeof dest, "%s.jpg", base);
	if (v->o->poster(thumb, part) == 200 && is_file(part) && rename(part, dest) == 0) return true;
	unlink(part);
	return false;
}

static void poster_base(vsrv *v, unsigned long long srv, const char *thumb, char *out, size_t n)
{
	char h[20];

	snprintf(h, sizeof h, "%016llx", srv);
	snprintf(out, n, "%s/posters/%016llx", v->dir, fnv(fnv(FNV0, h), thumb));
}

bool vsrv_poster(vsrv *v, const vid_item *it, char *path, size_t n)
{
	unsigned long long srv = srv_of(v, it);
	char base[800];
	unsigned now = now_ms();
	dl_t *d;
	int i;

	if (it->thumb[0]) {
		poster_base(v, srv, it->thumb, base, sizeof base);
		snprintf(path, n, "%s.jpg", base);
		if (access(path, F_OK) == 0) return true;
		if (srv == scope(v) && !offline(v)) {
			unsigned long long h = fnv(FNV0, base);

			/* One that could not be had is not asked for again each frame. */
			for (i = 0; i < 64 && v->wish[i].h != h; i++) {}
			if (i < 64 && now - v->wish[i].ms < RETRY_MS) coverq_bump(v->cq, base);
			else {
				if (i == 64) i = v->nwish++ % 64;
				v->wish[i].h = h;
				v->wish[i].ms = now;
				coverq_want(v->cq, it->thumb, base);
			}
		}
	}
	path[0] = '\0';
	if (it->dl <= 0) return false;
	base[0] = '\0';
	LOCK();
	if ((d = dl_find(v, srv, it->id)) && d->st == 'D') stem(d->path, base, sizeof base);
	UNLOCK();
	if (!base[0]) return false;
	snprintf(path, n, "%s/%s.jpg", v->card, base);
	if (access(path, F_OK) == 0) return true;
	path[0] = '\0';
	return false;
}

/* ---- downloads: the work ------------------------------------------------------------------------- */

#if defined(PLATFORM_ANDROID)
static const char NO_ROOM[] = "Not enough space: 1 GB is kept free";
#else
static const char NO_ROOM[] = "Not enough space on the " VID_CARD;
#endif

/* Why a file could not be made or added to. */
static const char *unwritten(void)
{
#if defined(PLATFORM_ANDROID)
	if (!pd_has_files_access()) return "Files access is off. Allow it in the main menu";
#endif
	return "The " VID_CARD " could not be written";
}

typedef enum { DL_OK, DL_RETRY, DL_WAIT, DL_FAIL, DL_CANCEL } dl_res;

#ifdef VIDSRV_CHECK
long long vsrv_check_free(const char *card);
#endif
static long long card_free(vsrv *v)
{
#ifdef VIDSRV_CHECK                           /* tools/vidsrv-check.c has a card of its own */
	return vsrv_check_free(v->card);
#else
	struct statvfs f;

	return statvfs(v->card, &f) == 0 ? (long long)f.f_bavail * (long long)f.f_frsize : -1;
#endif
}

static bool room_for(vsrv *v, long long need)
{
	long long have = card_free(v);

	return have < 0 || have > need + ROOM;
}

static bool card_is_fat(vsrv *v)
{
	struct statfs f;

	return statfs(v->card, &f) == 0 && (unsigned long)f.f_type == FAT_MAGIC;
}

/* The part of a download on its way: one folder for all, and a name that says
 * whose it is - two servers have the same film - and that it is ours. */
static unsigned long long part_key(const vid_item *it)
{
	char h[20];

	snprintf(h, sizeof h, "%016llx", it->srv);
	return fnv(fnv(FNV0, h), it->id);
}

static void part_path(vsrv *v, unsigned long long key, char *out, size_t n)
{
	snprintf(out, n, "%s/" PARTS "/%s-%016llx.part", v->card, v->o->tag, key);
}

/* A part and its journal, unless they are wanted again by now. Moved aside
 * first: gigabytes on exFAT take a while to free. */
static void erase_part(vsrv *v, unsigned long long key)
{
	char p[1000], q[1010];
	bool wanted = false;
	int i;

	part_path(v, key, p, sizeof p);
	LOCK();
	for (i = 0; i < v->ndl; i++) wanted |= v->dl[i].st != 'D' && part_key(&v->dl[i].it) == key;
	if (!wanted) {
		snprintf(q, sizeof q, "%s.idx", p);
		unlink(q);
		snprintf(q, sizeof q, "%s.old", p);
		rename(p, q);
	}
	UNLOCK();
	if (!wanted) unlink(q);
}

/* Parts no download is left for: cancelled just before a power cut, say. */
static void parts_sweep(vsrv *v)
{
	char p[1000];
	size_t t = strlen(v->o->tag);
	struct dirent *e;
	DIR *d;

	card_path(v, PARTS, p, sizeof p);
	if (!(d = opendir(p))) return;
	while ((e = readdir(d))) {
		const char *s = e->d_name;
		char *end, hex[17];
		unsigned long long key;
		bool wanted = false;
		vjob *j;
		int i;

		if (strncmp(s, v->o->tag, t) || s[t] != '-' || strspn(s + t + 1, "0123456789abcdef") != 16) continue;
		snprintf(hex, sizeof hex, "%.16s", s + t + 1);
		key = strtoull(hex, &end, 16);
		s += t + 17;
		if (strcmp(s, ".part") && strcmp(s, ".part.idx") && strcmp(s, ".part.old")) continue;
		LOCK();
		for (i = 0; i < v->ndl; i++) wanted |= v->dl[i].st != 'D' && part_key(&v->dl[i].it) == key;
		UNLOCK();
		if (wanted || !(j = job(VJ_PART, 0, NULL))) continue;
		j->key = key;
		push(v, j);
	}
	closedir(d);
}

static void side_add(dl_t *d, const char *ext, side_t s)
{
	int i;

	for (i = 0; i < SIDES && d->side[i].size; i++) {}
	if (i == SIDES || s.size <= 0) return;
	snprintf(s.ext, sizeof s.ext, "%s", ext);
	d->side[i] = s;
}

static unsigned long long sum_of(const char *b, size_t n)
{
	unsigned long long h = FNV0;

	while (n--) h = (h ^ (unsigned char)*b++) * 1099511628211ull;
	return h;
}

/* `p` is what we put there, to the byte: a subtitle moved by a second is often
 * as long as before. */
static bool side_is(const char *p, const side_t *s)
{
	size_t n = 0;
	char *b = size_of(p) == s->size ? msrv_slurp(p, &n) : NULL;
	bool same = b && (long long)n == s->size && sum_of(b, n) == s->sum;

	free(b);
	return same;
}

/* "Videos/TV Shows/<show>/" of a path there: its length, 0 for a film's. */
static size_t show_dir(const char *rel)
{
	const char *s = strncmp(rel, "Videos/TV Shows/", 16) ? NULL : strchr(rel + 16, '/');

	return s ? (size_t)(s + 1 - rel) : 0;
}

/* Where one of a copy's sides is. */
static void side_path(vsrv *v, const dl_t *d, int i, char *out, size_t n)
{
	char st[420];

	stem(d->path, st, sizeof st);
	if (!strcmp(d->side[i].ext, "show")) snprintf(out, n, "%s/%.*sposter.jpg", v->card, (int)show_dir(d->path), d->path);
	else snprintf(out, n, "%s/%s.%s", v->card, st, d->side[i].ext);
}

static vsrv *g_all[4];

/* The show's poster.jpg, while it is the one we put there (`s`) and all there is
 * in the folder of `rel`'s show: it goes, and the folder with it. */
static void show_drop(vsrv *v, const char *rel, const side_t *s)
{
	char p[1100];
	struct dirent *e;
	bool others = false;
	DIR *dir;

	snprintf(p, sizeof p, "%s/%.*sposter.jpg", v->card, (int)show_dir(rel), rel);
	if (!side_is(p, s)) return;
	*strrchr(p, '/') = '\0';
	if (!(dir = opendir(p))) return;
	while ((e = readdir(dir)))
		others |= strcmp(e->d_name, ".") && strcmp(e->d_name, "..") && strcmp(e->d_name, "poster.jpg");
	closedir(dir);
	if (others) return;
	snprintf(p, sizeof p, "%s/%.*sposter.jpg", v->card, (int)show_dir(rel), rel);
	unlink(p);
	*strrchr(p, '/') = '\0';
	rmdir(p);
}

/* A copy, what we put beside it, and the folders it leaves empty. What is not
 * as we made it, or serves another video by now, stays. */
static void erase(vsrv *v, const dl_t *d)
{
	char st[1000], p[1100];
	bool shared;
	int i;

	if (!in_videos(d->path) || !ours(v, d, p, sizeof p)) return;
	unlink(p);
	LOCK(); v->moved++; UNLOCK();
	stem(p, st, sizeof st);
	shared = vn_stem_used(st, true);
	for (i = 0; i < SIDES && d->side[i].size; i++) {
		if (shared || !strcmp(d->side[i].ext, "show")) continue;
		side_path(v, d, i, p, sizeof p);
		if (side_is(p, &d->side[i])) unlink(p);
	}
	if (!show_dir(d->path)) return;
	card_path(v, d->path, p, sizeof p);
	*strrchr(p, '/') = '\0';
	rmdir(p);
	for (i = 0; i < SIDES && d->side[i].size; i++)
		if (!strcmp(d->side[i].ext, "show")) show_drop(v, d->path, &d->side[i]);
	snprintf(p, sizeof p, "%s/%.*s", v->card, (int)show_dir(d->path) - 1, d->path);
	rmdir(p);
}

/* Local deleted `path`, which may have been a copy of ours: the records of the
 * show's copies still say which poster we put there (plorpos-b94k.46). */
void vsrv_local_removed(const char *path)
{
	vsrv *v;
	size_t k;

	for (k = 0; k < sizeof g_all / sizeof *g_all && (v = g_all[k]); k++) {
		size_t c = strlen(v->card), n;
		const char *rel = path + c + 1;
		side_t s = { 0 };
		int i, j;

		if (strncmp(path, v->card, c) || path[c] != '/' || !(n = show_dir(rel))) continue;
		LOCK();
		for (i = 0; i < v->ndl && !s.size; i++)
			for (j = 0; j < SIDES && !strncmp(v->dl[i].path, rel, n); j++)
				if (!strcmp(v->dl[i].side[j].ext, "show") && v->dl[i].side[j].size) s = v->dl[i].side[j];
		UNLOCK();
		if (s.size) show_drop(v, rel, &s);
	}
}

/* `from` as a new file: no size where there is one already. */
static side_t copy_new(const char *from, const char *to)
{
	size_t len = 0;
	char *b = from[0] ? msrv_slurp(from, &len) : NULL;
	FILE *f = b && len ? fopen(to, "wbx") : NULL;
	side_t s = { 0 };

	if (f) {
		bool ok = fwrite(b, 1, len, f) == len;

		ok &= fclose(f) == 0;
		if (ok) s = (side_t){ .size = (long long)len, .sum = sum_of(b, len) };
		else unlink(to);
	}
	free(b);
	return s;
}

#ifdef VIDSRV_CHECK
int vsrv_check_rename(const char *from, const char *to);
#define rename_new vsrv_check_rename
#elif defined(PLATFORM_ANDROID)
/* Android's shared storage refuses the flag, and before Android 11 an app is
 * killed for the call. */
static int rename_new(const char *from, const char *to)
{
	(void)from; (void)to;
	errno = ENOSYS;
	return -1;
}
#else
static int rename_new(const char *from, const char *to)
{
	return (int)syscall(SYS_renameat2, AT_FDCWD, from, AT_FDCWD, to, 1u /* RENAME_NOREPLACE */);
}
#endif

/* `from` as `to`, and never over a file: false with EEXIST where there is one.
 * The kernel sees to it in one step. */
static bool move_new(const char *from, const char *to)
{
	struct stat st;

	if (rename_new(from, to) == 0) return true;
	if (errno != EINVAL && errno != ENOSYS) return false;
	/* A file system that cannot: looked at just before. */
	if (lstat(to, &st) == 0) { errno = EEXIST; return false; }
	return errno == ENOENT && rename(from, to) == 0;
}

/* A poster in the cache, fetched if need be: its path, "" without one. */
static void poster_file(vsrv *v, unsigned long long srv, const char *thumb, char *out, size_t n)
{
	char base[800];

	out[0] = '\0';
	if (!thumb[0]) return;
	poster_base(v, srv, thumb, base, sizeof base);
	snprintf(out, n, "%s.jpg", base);
	if (access(out, F_OK) != 0 && !vsrv_poster_fetch(v, thumb, base)) out[0] = '\0';
}

/* Why a download fails: said now, and kept with its entry when it gives up. */
static void dl_err(vsrv *v, const char *s)
{
	why_set(v, s);
	snprintf(v->dl_why, sizeof v->dl_why, "%s", s);      /* the download thread's own */
}

/* Both sources put copies into the same folders: one at a time. */
static pthread_mutex_t g_place = PTHREAD_MUTEX_INITIALIZER;

/* `rel` (no extension) is some file's name, or that of a copy on record. */
static bool stem_taken(vsrv *v, const char *rel)
{
	char p[1000], st[420];
	bool taken;
	size_t k;
	int i;

	card_path(v, rel, p, sizeof p);
	taken = vn_stem_used(p, false);
	for (k = 0; !taken && k < sizeof g_all / sizeof *g_all && (v = g_all[k]); k++) {
		LOCK();
		for (i = 0; i < v->ndl && !taken; i++) {
			stem(v->dl[i].path, st, sizeof st);
			taken = !strcasecmp(st, rel);
		}
		UNLOCK();
	}
	return taken;
}

/* Where `d` is, or is about to be, on its entry: false without one by now. */
static bool dl_note(vsrv *v, const dl_t *d)
{
	dl_t *x;

	LOCK();
	if ((x = dl_find(v, d->it.srv, d->it.id))) {
		snprintf(x->path, sizeof x->path, "%s", d->path);
		x->size = d->size;
		memcpy(x->side, d->side, sizeof x->side);
		dl_save(v);
	}
	UNLOCK();
	return x != NULL;
}

/* The fetched file into place under a name nothing there has, with what goes
 * beside it. The name is on record, and the record on the card, before the
 * file has it: after a power cut the next start knows it for ours. */
static dl_res dl_finish(vsrv *v, dl_t *d, const vid_item *it, const char *show, const vp_media *m,
                        const vp_sub *u, const char *ext, const char *part)
{
	char base[400], st[410], dest[1000], p[1100], url[1200], pic[820], spic[820] = "", sub[128] = "";
	int fd = open(part, O_RDONLY), k, i, rc;
	bool ok = false, listed = true;

	if (fd >= 0) { fsync(fd); close(fd); }
	poster_file(v, d->it.srv, it->thumb, pic, sizeof pic);
	if (it->kind == VK_EPISODE) poster_file(v, d->it.srv, show, spic, sizeof spic);
	if (u && v->o->sub(it->id, m, u, url, sizeof url)) {
		tmpf(v, "sub", sub, sizeof sub);
		if (fetch(v, url, sub, 0, &rc, 20, &v->dl_stop) != 200 || rc) { unlink(sub); sub[0] = '\0'; }
	}
	vp_dest(it, base, sizeof base);
	card_path(v, base, dest, sizeof dest);
	*strrchr(dest, '/') = '\0';

	pthread_mutex_lock(&g_place);
	msrv_mkdirs(dest);
	d->size = size_of(part);
	for (k = 1; k < 100 && !ok; k++) {
		if (k == 1) snprintf(st, sizeof st, "%s", base);
		else snprintf(st, sizeof st, "%s (%d)", base, k);
		if (stem_taken(v, st)) continue;
		snprintf(d->path, sizeof d->path, "%s.%s", st, ext);
		card_path(v, d->path, dest, sizeof dest);
		if (!(listed = dl_note(v, d))) break;          /* cancelled just now */
		sync();
		if (!(ok = move_new(part, dest)) && errno != EEXIST) break;
	}
	if (ok) {
		snprintf(p, sizeof p, "%s/%s.jpg", v->card, st);
		side_add(d, "jpg", copy_new(pic, p));
		if (sub[0]) {
			snprintf(p, sizeof p, "%s/%s.%s", v->card, st, u->ext);
			side_add(d, u->ext, copy_new(sub, p));
		}
		if (show_dir(d->path)) {
			side_t s;

			snprintf(p, sizeof p, "%s/%.*sposter.jpg", v->card, (int)show_dir(d->path), d->path);
			if (!(s = copy_new(spic, p)).size) {   /* there already: ours with another episode? */
				LOCK();
				for (i = 0; i < v->ndl; i++)
					for (k = 0; k < SIDES && !strncmp(v->dl[i].path, d->path, show_dir(d->path)); k++)
						if (!strcmp(v->dl[i].side[k].ext, "show")) s = v->dl[i].side[k];
				UNLOCK();
				if (!side_is(p, &s)) s.size = 0;
			}
			side_add(d, "show", s);
		}
		dl_note(v, d);
	}
	pthread_mutex_unlock(&g_place);
	if (sub[0]) unlink(sub);
	if (!ok) {
		d->path[0] = '\0';
		d->size = 0;
		if (!listed) return DL_RETRY;
		dl_note(v, d);
		dl_err(v, unwritten());
		return DL_FAIL;
	}
	snprintf(p, sizeof p, "%s.idx", part);
	unlink(p);
	return DL_OK;
}

/* An original on its way. After a power cut a file can have its length without
 * its bytes, so the journal says how far it is known to be on the card. The
 * flush has a thread: on a slow card it takes many seconds. */
typedef struct {
	vsrv *v; const char *part; long long size;
	FILE *j;
	long long upto;                /* flushed, or being flushed, so far */
	pthread_t th; bool on; int done;
} dl_fit;

static void *flush_main(void *arg)
{
	dl_fit *f = arg;
	int fd = open(f->part, O_RDONLY);

	if (fd >= 0 && fdatasync(fd) == 0) {
		fprintf(f->j, "s %lld\n", f->upto);
		fflush(f->j);
	}
	if (fd >= 0) close(fd);
	__atomic_store_n(&f->done, 1, __ATOMIC_RELEASE);
	return NULL;
}

/* Does what is still to come of an original fit? Other things write to the
 * card too. With no size known, or more sent than was said, a few MB stand for
 * what is written between two looks. */
static bool still_fits(const dl_fit *f)
{
	long long have = card_free(f->v), left = f->size - size_of(f->part);

	if (!f->size || left < 0) left = 8 << 20;
	return have < 0 || have > left + ROOM;
}

/* Asked all the while it comes. */
static bool dl_watch(void *arg)
{
	dl_fit *f = arg;
	long long have = size_of(f->part);

	if (f->on && __atomic_load_n(&f->done, __ATOMIC_ACQUIRE)) { pthread_join(f->th, NULL); f->on = false; }
	if (!f->on && have - f->upto >= FLUSH) {
		f->upto = have;
		f->done = 0;
		f->on = pthread_create(&f->th, &f->v->at, flush_main, f) == 0;
	}
	return still_fits(f);
}

/* The bytes of a part its journal vouches for; -1: it is not this file's. */
static long long dl_safe(const char *idx, const char *tag, long long have)
{
	size_t n;
	char *was = msrv_slurp(idx, &n), *p, end;
	long long len, safe = 0;

	if (!was || strncmp(was, tag, strlen(tag))) { free(was); return -1; }
	for (p = was + strlen(tag); p && *p; p = strchr(p, '\n'), p += p != NULL)
		if (sscanf(p, "s %lld%c", &len, &end) == 2 && end == '\n' && len > safe && len <= have) safe = len;
	free(was);
	return safe;
}

/* The file as the server has it, the rest of it asked for by range. The
 * journal's first line holds which file it is, so a part of another is not
 * added to. */
static dl_res dl_original(vsrv *v, dl_t *d, const vp_media *m, const char *part)
{
	char url[1200], idx[1010], tag[420];
	long long have = size_of(part), safe;
	dl_res res = DL_RETRY;
	bool wanted;
	int code, rc;
	dl_fit fit = { .v = v, .part = part, .size = m->size };

	snprintf(idx, sizeof idx, "%s.idx", part);
	snprintf(tag, sizeof tag, "o %s %lld\n", m->part[0] ? m->part : m->id, m->size);
	safe = dl_safe(idx, tag, have);
	if (safe < 0 || (m->size && safe > m->size)) { unlink(part); unlink(idx); safe = -1; have = 0; }
	else if (safe < have) have = truncate(part, (off_t)safe) == 0 ? safe : -1;
	if (have < 0 || !(fit.j = fopen(idx, safe < 0 ? "w" : "a"))) { dl_err(v, unwritten()); return DL_FAIL; }
	if (safe < 0) { fputs(tag, fit.j); fflush(fit.j); }
	fit.upto = have;
	if (m->size > FAT_MAX && card_is_fat(v)) {
		dl_err(v, "Too large for this card's format (FAT32)");
		res = DL_FAIL;
		goto out;
	}
	if (!still_fits(&fit)) { dl_err(v, NO_ROOM); res = DL_FAIL; goto out; }
	LOCK(); v->dl_size = m->size; UNLOCK();
	if (m->size && have == m->size) { res = DL_OK; goto out; }
	if (!v->o->file(d->it.id, m, url, sizeof url)) goto out;
	code = fetch_while(v, url, part, have, &rc, 0, &v->dl_stop, dl_watch, &fit);
	if (fit.on) pthread_join(fit.th, NULL);
	if (GET(v->dl_stop)) res = DL_CANCEL;
	else if ((code == 200 || code == 206) && rc == 0 && (!m->size || size_of(part) == m->size)) res = DL_OK;
	else if (!still_fits(&fit)) { dl_err(v, NO_ROOM); res = DL_FAIL; }
	else if (code == 416 || rc == 33) { unlink(part); unlink(idx); goto out; }      /* not a place in this file */
	else if (rc == 23) { dl_err(v, unwritten()); res = DL_FAIL; }
	else if (code == 401 || code == 403 || code == 404) {
		dl_err(v, code == 403 ? "This server does not allow downloads" : why_of(v, code));
		res = DL_FAIL;
	}
	LOCK(); wanted = dl_find(v, d->it.srv, d->it.id) != NULL; UNLOCK();
	if (wanted && size_of(part) > fit.upto) {      /* cut off, not a power cut: all of it counts */
		fit.upto = size_of(part);
		flush_main(&fit);
	}
out:
	fclose(fit.j);
	return res;
}

/* `n` bytes of `seg` added to the open part: false when the card would not. */
static bool append(int fd, const char *seg, long long *added)
{
	char *b = malloc(64 * 1024);
	int in = open(seg, O_RDONLY);
	bool ok = b && in >= 0;
	ssize_t r = 0;

	*added = 0;
	while (ok && (r = read(in, b, 64 * 1024)) > 0) {
		ok = write(fd, b, (size_t)r) == r;
		*added += r;
	}
	if (in >= 0) close(in);
	free(b);
	return ok && r == 0;
}

/* The conversion's segments one after another into one .ts. Every few of them
 * the file is flushed and the journal says how far it is good; a later run
 * cuts it back to there and asks a new conversion for that segment on. Its
 * first line ends in the sound and the subtitles in the picture: with others
 * by now, or none named (an older part), what is not whole starts over.
 * `picks`: v->picks from before `m` was asked for. */
static dl_res dl_convert(vsrv *v, dl_t *d, const vp_media *m, int mi, const char *sub, const char *part, unsigned picks)
{
	char idx[1010], why[160], seg[128], *url = malloc(2400), *uri = malloc(2400), *at = malloc(4096);
	char *text = NULL, *was;
	char trk[120];
	const char *aud = "";
	int nseg, next, i, k, n = 0, fd = -1, code = -1, tries;
	long long len;
	long start;
	vsrv_sess s = { 0 };
	dl_res res = DL_RETRY;
	FILE *j = NULL;
	size_t sl;
	vid_caps_t c = *vid_caps_device();

	tmpf(v, "seg", seg, sizeof seg);
	snprintf(idx, sizeof idx, "%s.idx", part);
	if (!url || !uri || !at) goto out;
	for (i = 0; i < m->naud; i++) if (m->aud[i].chosen) aud = m->aud[i].id;
	snprintf(trk, sizeof trk, " a%s s%s\n", aud, sub);
	was = msrv_slurp(idx, &sl);
	if (was && vp_journal(was, size_of(part), &nseg, &next, &len, &start)) {
		vid_caps_t b = c;

		k = 0;
		sscanf(was, "h %*d %dx%d %d%n", &b.w, &b.h, &b.kbps, &k);
		if (next == nseg || (k && !strncmp(was + k, trk, strlen(trk)))) c = b;   /* the quality it was begun in */
		else {
			fprintf(stderr, "%s: a download starts over, for its tracks\n", v->o->tag);
			unlink(part);
			unlink(idx);
			nseg = next = 0; len = 0; start = 0;
		}
	} else { nseg = next = 0; len = 0; start = 0; }
	free(was);
	if (!room_for(v, (long long)c.kbps * 125 * ((m->dur_ms - start) / 1000 + 1))) {
		dl_err(v, NO_ROOM);
		res = DL_FAIL;
		goto out;
	}
	if ((fd = open(part, O_WRONLY | O_CREAT, 0644)) < 0 || ftruncate(fd, (off_t)len) != 0 ||
	    lseek(fd, 0, SEEK_END) != (off_t)len) {
		dl_err(v, unwritten());
		res = DL_FAIL;
		goto out;
	}
	code = conv_open(v, d->it.id, m, mi, &c, sub, &s, url, 2400, why, sizeof why, &v->dl_stop);
	if (code == 200) code = fetch_text(v, url, &text, 40, &v->dl_stop);
	if (GET(v->dl_stop)) { res = DL_CANCEL; goto out; }
	if (code != 200) {
		if (code == 401 || code == 403 || code == 404 || why[0]) {
			dl_err(v, why[0] ? why : why_of(v, code));
			res = DL_FAIL;
		}
		goto out;
	}
	n = vp_hls_segment(text, -1, NULL, 0, NULL);
	if (n <= 0) goto out;
	if (next && n != nseg) {                       /* not the film it was: from the beginning */
		fprintf(stderr, "%s: a download starts over, the video changed\n", v->o->tag);
		unlink(idx);
		goto out;
	}
	if (!(j = fopen(idx, next ? "a" : "w"))) { dl_err(v, unwritten()); res = DL_FAIL; goto out; }
	if (!next) { fprintf(j, "h %d %dx%d %d%s", n, c.w, c.h, c.kbps, trk); fflush(j); }
	for (i = next; i < n; i++) {
		long long got;
		int rc = -1;
		bool yield;

		LOCK();
		v->dl_pct = (int)(100LL * i / n);
		yield = conv_busy(v) || v->picks != picks;
		UNLOCK();
		if (yield) { res = DL_WAIT; break; }
		vp_hls_segment(text, i, uri, 2400, NULL);
		vp_url_join(url, uri, at, 4096);
		/* One not converted yet is asked for again; the server is given a minute. */
		for (tries = 0; tries < 60; tries++) {
			code = fetch(v, at, seg, 0, &rc, 60, &v->dl_stop);
			if (GET(v->dl_stop) || code <= 0 || (code == 200 && rc == 0)) break;
			if (code == 200) continue;               /* cut off on the way */
			usleep(1000 * 1000);
		}
		if (GET(v->dl_stop)) { res = DL_CANCEL; break; }
		if (code != 200 || rc != 0 || (!size_of(seg) && i < n - 1)) break;
		if (!room_for(v, size_of(seg))) { dl_err(v, NO_ROOM); res = DL_FAIL; break; }
		if (len + size_of(seg) > FAT_MAX && card_is_fat(v)) {
			dl_err(v, "Too large for this card's format (FAT32)");
			res = DL_FAIL;
			break;
		}
		if (!append(fd, seg, &got)) { dl_err(v, unwritten()); res = DL_FAIL; break; }
		len += got;
		if ((i + 1) % SEG_SYNC == 0 || i == n - 1) {
			long ms = 0;

			if (fdatasync(fd) != 0) { dl_err(v, unwritten()); res = DL_FAIL; break; }
			if (i + 1 < n) vp_hls_segment(text, i + 1, NULL, 0, &ms);
			fprintf(j, "%d %lld %ld\n", i + 1, len, ms);
			fflush(j);
		}
		if (i == n - 1) res = DL_OK;
	}
	if (next == n) res = DL_OK;                    /* all of it was here already */
out:
	if (j) fclose(j);
	if (fd >= 0) close(fd);
	unlink(seg);
	conv_close(v, s.sid);
	if (url) memset(url, 0, 2400);
	if (at) memset(at, 0, 4096);
	free(url); free(uri); free(at); free(text);
	return res;
}

/* Download `d` (a copy of its entry) as far as it goes now; what it says of
 * the copy is the caller's to record. *moved: some more of it came. */
static dl_res dl_one(vsrv *v, dl_t *d, bool *moved)
{
	vp_media *m = malloc(sizeof *m * VP_MEDIA);
	vid_item *it = malloc(sizeof *it);
	const vp_sub *u;
	char show[320], part[1000];
	int code, nm = 0, mi;
	bool direct, file, yield;
	dl_res res = DL_RETRY;
	long long before;
	unsigned picks;

	*moved = false;
	if (!m || !it) goto out;
	LOCK(); picks = v->picks; UNLOCK();
	code = v->o->item(d->it.id, it, show, sizeof show, m, VP_MEDIA, &nm);
	it->srv = d->it.srv;
	if (code != 200 || !nm) {
		if (code == 200 || code == 404 || code == 401 || code == 403) {
			dl_err(v, code == 200 ? "The server has no file for this" : why_of(v, code));
			res = DL_FAIL;
		}
		goto out;
	}
	if (!v->o->downloads()) { dl_err(v, "This server does not allow downloads"); res = DL_FAIL; goto out; }
	direct = d->orig;                              /* whatever Convert Videos says: that is for plays */
	if (!direct) mi = vp_pick(m, nm, vid_caps_device(), &file);
	else if ((mi = vp_original(m, nm, vid_caps_device(), &file)) < 0) {
		dl_err(v, "Only a converted copy will work here");
		res = DL_FAIL;
		goto out;
	}
	LOCK(); yield = conv_busy(v); UNLOCK();
	if (!direct && yield) { res = DL_WAIT; goto out; }
	u = sub_pick(&m[mi], NULL, direct, direct || !v->o->burns, &file);
	if (direct && !u) {
		int i;

		for (i = 0; i < m[mi].nsub && !u; i++)
			if (m[mi].sub[i].external && m[mi].sub[i].ext[0]) { u = &m[mi].sub[i]; file = true; }
	}
	card_path(v, PARTS, part, sizeof part);
	msrv_mkdirs(part);
	part_path(v, part_key(&d->it), part, sizeof part);
	LOCK();
	snprintf(v->dl_part, sizeof v->dl_part, "%s", direct ? part : "");
	v->dl_size = 0;
	v->dl_pct = 0;
	UNLOCK();
	before = size_of(part);
	res = direct ? dl_original(v, d, &m[mi], part)
	             : dl_convert(v, d, &m[mi], mi, u && !file ? u->id : "", part, picks);
	*moved = size_of(part) > before;
	if (res == DL_OK) {
		it->at_ms = d->it.at_ms;
		res = dl_finish(v, d, it, show, &m[mi], file ? u : NULL, direct ? vp_ext(m[mi].container) : "ts", part);
		if (res == DL_OK) {
			LOCK();
			if (unsent(v, it->srv, it->id)) it->watched = d->it.watched;
			UNLOCK();
			d->it = *it;                          /* the item in full, whatever list it came from */
		}
	}
out:
	free(m); free(it);
	return res;
}

static void dl_nap(vsrv *v, int ms)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	t.tv_sec += ms / 1000;
	t.tv_nsec += (ms % 1000) * 1000000L;
	if (t.tv_nsec >= 1000000000L) { t.tv_sec++; t.tv_nsec -= 1000000000L; }
	LOCK();
	pthread_cond_timedwait(&v->dcv, &v->mu, &t);
	UNLOCK();
}

static void *dl_main(void *arg)
{
	vsrv *v = arg;
	int fails = 0;
	char last[512] = "";
	unsigned long long last_srv = 0;

	for (;;) {
		dl_t *d = malloc(sizeof *d), *x;
		unsigned long long srv;
		dl_res res;
		bool have = false, moved;
		int i;

		if (!d) { dl_nap(v, 5000); continue; }
		srv = scope(v);
		LOCK();
		v->dl_id[0] = '\0';
		for (i = 0; i < v->ndl && !have; i++)
			if (v->dl[i].st == 'Q' && v->dl[i].it.srv == srv) { *d = v->dl[i]; have = true; }
		if (!have) {
			free(d);
			v->dl_done = 0;
			pthread_cond_wait(&v->dcv, &v->mu);
			UNLOCK();
			continue;
		}
		v->dl_wait_net = false;
		UNLOCK();
		if (offline(v) || !v->o->ready() || !net_online()) {
			LOCK(); v->dl_wait_net = true; UNLOCK();
			free(d);
			dl_nap(v, 5000);
			continue;
		}
		if (last_srv != srv || strcmp(last, d->it.id)) {
			snprintf(last, sizeof last, "%s", d->it.id);
			last_srv = srv;
			fails = 0;
		}
		LOCK();
		if (!dl_find(v, srv, d->it.id)) { UNLOCK(); free(d); continue; }    /* cancelled just now */
		snprintf(v->dl_id, sizeof v->dl_id, "%s", d->it.id);
		v->dl_srv = srv;
		v->dl_size = 0;                            /* not the last one's percent */
		v->dl_pct = 0;
		SET(v->dl_stop, 0);
		UNLOCK();
		res = dl_one(v, d, &moved);
		LOCK();
		v->dl_part[0] = '\0';
		v->dl_id[0] = '\0';                        /* from here on a cancel does its own clearing up */
		x = dl_find(v, srv, d->it.id);
		if (res == DL_OK && x) {
			long at = x->it.at_ms;

			*x = *d;
			x->it.at_ms = at;
			x->st = 'D';
			v->dl_done++;
			v->moved++;
			dl_save(v);
			fprintf(stderr, "%s: a video is on the card, %lld MB\n", v->o->tag, d->size >> 20);
		} else if (res == DL_FAIL && x) {
			x->st = 'F';
			snprintf(x->why, sizeof x->why, "%s", v->dl_why);
			dl_save(v);
			fprintf(stderr, "%s: video download gave up: %s\n", v->o->tag, v->why);
		}
		if (moved) fails = 0;
		UNLOCK();
		if (!x) {                                  /* cancelled while it ran */
			erase(v, d);
			erase_part(v, part_key(&d->it));
		}
		if (res == DL_WAIT) dl_nap(v, 3000);
		if (res == DL_RETRY) {
			fails++;
			if (fails == 1) fprintf(stderr, "%s: a video download was cut off, trying again\n", v->o->tag);
			if (fails > 20 && net_online()) {        /* the server answers, this does not work */
				LOCK();
				if ((x = dl_find(v, srv, d->it.id))) {
					x->st = 'F';
					snprintf(x->why, sizeof x->why, "The download kept failing");
					dl_save(v);
				}
				snprintf(v->why, sizeof v->why, "The download kept failing");
				UNLOCK();
			}
			LOCK(); v->dl_wait_net = true; UNLOCK();
			dl_nap(v, fails < 5 ? 1000 << fails : 30000);
		}
		free(d);
	}
	return NULL;
}

/* Under the lock. */
static void dl_kick(vsrv *v)
{
	if (!v->dup && (v->dup = pthread_create(&v->dth, &v->at, dl_main, v) == 0)) pthread_detach(v->dth);
	pthread_cond_signal(&v->dcv);
}

void vsrv_dl_add(vsrv *v, const vid_item *it, bool original)
{
	unsigned long long srv = srv_of(v, it);
	dl_t *d;

	if (it->kind != VK_MOVIE && it->kind != VK_EPISODE) return;
	LOCK();
	if ((d = dl_find(v, srv, it->id)) && d->st != 'F') { UNLOCK(); return; }
	if (!d && (d = dl_push(v))) d->it = *it;
	if (d) {
		d->it.srv = srv;
		d->it.dl = 0;
		d->st = 'Q';
		d->orig = original;
		dl_save(v);
		dl_kick(v);
	}
	UNLOCK();
}

/* Its entry gone, and its files: by the thread writing them if that is under
 * way, else by the worker - a large file takes a while to go on exFAT. */
static bool dl_remove(vsrv *v, const vid_item *it, bool here)
{
	unsigned long long srv = srv_of(v, it);
	dl_t *d, *was = malloc(sizeof *was);
	bool found = false, running = false;
	vjob *j;

	if (!was) return false;
	LOCK();
	if ((d = dl_find(v, srv, it->id)) && (d->st == 'D') == here) {
		found = true;
		*was = *d;
		dl_drop(v, d);
		running = v->dl_srv == srv && !strcmp(v->dl_id, it->id);
		if (running) SET(v->dl_stop, 1);
	}
	UNLOCK();
	if (found && !running && (j = job(here ? VJ_ERASE : VJ_PART, 0, NULL))) {
		j->key = part_key(&was->it);
		if (here) { j->d = was; was = NULL; }
		push(v, j);
	}
	free(was);
	return found;
}

void vsrv_dl_cancel(vsrv *v, const vid_item *it) { dl_remove(v, it, false); }
bool vsrv_del(vsrv *v, const vid_item *it) { return dl_remove(v, it, true); }

/* ---- a season at once ---- */

static void season_take(void *arg, const vid_item *it, const vp_media *m, int nm)
{
	sep_list *l = arg;
	sep_t *e;
	bool heavy = false;
	int i;

	if (it->kind != VK_EPISODE) return;
	if (l->n == l->cap) {
		int cap = l->cap ? l->cap * 2 : 32;

		if (!(e = realloc(l->e, sizeof *e * (size_t)cap))) return;
		l->e = e; l->cap = cap;
	}
	e = &l->e[l->n++];
	*e = (sep_t){ .it = *it, .orig = VO_FAILED };
	if (!nm) return;                               /* its download says so */
	i = vp_original(m, nm, vid_caps_device(), &heavy);
	e->orig = i < 0 ? VO_NEVER : heavy ? VO_HEAVY : VO_YES;
	if (i >= 0) e->size = m[i].size;
}

/* Copies of these taken away some other way, in Local or on a computer: their
 * records go. Without Videos/ no card is in, and nothing is known. The folder
 * they were in says nothing: Local's Delete takes an empty one along. */
static void season_gone(vsrv *v, const sep_list *l)
{
	char p[1000];
	int was;

	card_path(v, "Videos", p, sizeof p);
	if (access(p, F_OK) != 0) return;
	LOCK();
	was = v->moved;
	for (int i = 0; i < l->n; i++) {
		dl_t *d = dl_find(v, l->e[i].it.srv, l->e[i].it.id);

		if (d && d->st == 'D' && !ours(v, d, p, sizeof p)) { dl_out(v, d); v->moved++; }
	}
	if (v->moved != was) dl_save(v);
	UNLOCK();
}

static void do_season(vsrv *v, vjob *j)
{
	sep_list l = { 0 };
	bool cur = j->srv == scope(v);
	const char *why = NULL;
	long long room;
	int code = !cur || offline(v) ? 0 : v->o->season(j->id, season_take, &l), i;

	if (code != 200) why = cur ? why_of(v, code) : OTHER;
	else if (!v->o->downloads()) why = "This server does not allow downloads";
	for (i = 0; i < l.n; i++) l.e[i].it.srv = j->srv;
	season_gone(v, &l);
	room = card_free(v);
	LOCK();
	if (j->seq == v->sseq) {
		sep_list was = v->season;

		v->season = l;
		l = was;
		v->sroom = room < 0 ? -1 : room > ROOM ? room - ROOM : 0;
		v->sst = why ? -1 : 1;
		if (why) snprintf(v->why, sizeof v->why, "%s", why);
	}
	UNLOCK();
	free(l.e);
}

void vsrv_season_ask(vsrv *v, const vid_item *it)
{
	vjob *j = it->kind == VK_SEASON ? job(VJ_SEASON, srv_of(v, it), it->id) : NULL;

	LOCK();
	v->sseq++;
	v->sst = j ? 0 : -1;
	v->season.n = 0;
	v->why[0] = '\0';
	if (j) j->seq = v->sseq;
	UNLOCK();
	if (j) push(v, j);
}

int vsrv_season_poll(vsrv *v, vid_season *out)
{
	int kbps = vid_caps_device()->kbps, st;

	memset(out, 0, sizeof *out);
	LOCK();
	st = v->sst;
	out->n = v->season.n;
	out->room = v->sroom;
	for (int i = 0; i < v->season.n; i++) {
		const sep_t *e = &v->season.e[i];
		const dl_t *d = dl_find(v, e->it.srv, e->it.id);

		if (d && d->st == 'D') { out->here++; continue; }
		if (d && d->st == 'Q') { out->going++; continue; }
		out->todo++;
		out->heavy += e->orig == VO_HEAVY;
		out->never += e->orig == VO_NEVER;
		out->orig += e->size;
		out->conv += (long long)kbps * 125 * (e->it.dur_ms / 1000 + 1);      /* as dl_convert asks for */
	}
	UNLOCK();
	return st;
}

/* All under one lock and written once: the list is up behind this. */
int vsrv_season_add(vsrv *v, bool original)
{
	int n = 0;

	LOCK();
	for (int i = 0; i < v->season.n; i++) {
		const sep_t *e = &v->season.e[i];
		dl_t *d = dl_find(v, e->it.srv, e->it.id);

		if (d && d->st != 'F') continue;
		if (d) dl_out(v, d);                       /* one given up takes its turn again; its part is kept */
		if (!(d = dl_push(v))) break;
		d->it = e->it;
		d->it.dl = 0;
		d->st = 'Q';
		d->orig = original;
		n++;
	}
	if (n) { dl_save(v); dl_kick(v); }
	UNLOCK();
	return n;
}

int vsrv_season_cancel(vsrv *v)
{
	unsigned long long *part;
	int n = 0, parts = 0;

	LOCK();
	part = malloc(sizeof *part * (size_t)(v->season.n + 1));
	for (int i = 0; part && i < v->season.n; i++) {
		const vid_item *it = &v->season.e[i].it;
		dl_t *d = dl_find(v, it->srv, it->id);

		if (!d || d->st != 'Q') continue;
		if (v->dl_srv == it->srv && !strcmp(v->dl_id, it->id)) SET(v->dl_stop, 1);    /* its thread clears up */
		else part[parts++] = part_key(&d->it);
		dl_out(v, d);
		n++;
	}
	if (n) dl_save(v);
	UNLOCK();
	for (int i = 0; i < parts; i++) {
		vjob *j = job(VJ_PART, 0, NULL);

		if (!j) break;
		j->key = part[i];
		push(v, j);
	}
	free(part);
	return n;
}

const char *vsrv_dl_why(vsrv *v, const vid_item *it)
{
	unsigned long long srv = srv_of(v, it);
	dl_t *d;

	LOCK();
	d = dl_find(v, srv, it->id);
	snprintf(v->dl_why_ui, sizeof v->dl_why_ui, "%s", d && d->st == 'F' ? d->why : "");
	UNLOCK();
	return v->dl_why_ui;
}

/* How far the one on its way is, in percent; -1: none is, or it waits. */
static int dl_percent(vsrv *v)
{
	char part[1000];
	long long size;
	bool wait;
	int pct;

	LOCK();
	pct = v->dl_pct;
	size = v->dl_size;
	snprintf(part, sizeof part, "%s", v->dl_id[0] ? v->dl_part : "");
	wait = v->dl_wait_net || !v->dl_id[0];
	UNLOCK();
	if (part[0]) pct = size > 0 ? (int)(size_of(part) * 100 / size) : 0;
	return wait ? -1 : pct;
}

bool vsrv_dl_status(vsrv *v, char *out, size_t n)
{
	int i, left = 0, pct = dl_percent(v);

	LOCK();
	for (i = 0; i < v->ndl; i++) left += v->dl[i].st == 'Q';
	i = v->dl_done;
	UNLOCK();
	if (!left) { out[0] = '\0'; return false; }
	if (pct < 0) snprintf(out, n, "%d of %d, waiting", i + 1, i + left);
	else snprintf(out, n, "%d of %d, %d%%", i + 1, i + left, pct);
	return true;
}

/* dl_main's order: the one it has, then the record's. Another account's wait
 * until it is signed in to again: last. */
int vsrv_dl_queue(vsrv *v, vid_item *out, int max, int *pct)
{
	unsigned long long srv = scope(v);
	int n = 0;

	*pct = max > 0 ? dl_percent(v) : -1;
	LOCK();
	for (int turn = 0; turn < 3; turn++)
		for (int i = 0; i < v->ndl; i++) {
			const dl_t *d = &v->dl[i];
			int its = d->it.srv != srv ? 2 : v->dl_srv == srv && v->dl_id[0] && !strcmp(d->it.id, v->dl_id) ? 0 : 1;

			if (d->st != 'Q' || its != turn) continue;
			if (n < max) { out[n] = d->it; out[n].dl = 2; }
			n++;
		}
	UNLOCK();
	return n;
}

bool vsrv_owns_file(vsrv *v, const char *path, vid_item *out)
{
	size_t c = strlen(v->card);
	bool found = false;
	char p[1000];
	int i;

	if (strncmp(path, v->card, c) || path[c] != '/') return false;
	LOCK();
	for (i = 0; i < v->ndl && !found; i++)
		if (v->dl[i].st == 'D' && !strcmp(v->dl[i].path, path + c + 1) && ours(v, &v->dl[i], p, sizeof p)) {
			*out = v->dl[i].it;
			out->dl = 1;
			found = true;
		}
	UNLOCK();
	return found;
}

/* ---- the source ------------------------------------------------------------------------------------- */

bool vsrv_ready(vsrv *v)
{
	bool here;

	if (v->o->ready()) return true;
	LOCK(); here = v->ndl > 0; UNLOCK();
	return here;                                  /* signed out, its copies still play */
}

const char *vsrv_why(vsrv *v)
{
	LOCK(); snprintf(v->why_ui, sizeof v->why_ui, "%s", v->why); UNLOCK();
	return v->why_ui;
}

const char *vsrv_play_why(vsrv *v, int pl)
{
	vplay *y = &v->pl[pl];

	if (!pl) return vsrv_why(v);
	LOCK(); memcpy(y->why_ui, y->why, sizeof y->why_ui); UNLOCK();
	return y->why_ui;
}

void vsrv_tick(vsrv *v)
{
	unsigned long long srv = scope(v);
	unsigned now = now_ms();
	bool stale = false;
	vjob *j;
	int i;

	if (offline(v)) {
		LOCK(); if (v->dl_id[0]) SET(v->dl_stop, 1); UNLOCK();
		return;
	}
	if (v->last_errand && now - v->last_errand < RETRY_MS) return;
	v->last_errand = now ? now : 1;
	if (!v->o->ready()) return;
	LOCK();
	if (!v->kicked) {                             /* downloads a last run left */
		for (i = 0; i < v->ndl; i++) if (v->dl[i].st == 'Q') { v->kicked = true; dl_kick(v); break; }
	}
	for (i = 0; i < v->nlive; i++) stale |= v->live[i].stale;
	for (i = 0; i < v->nlate; i++) stale |= v->late[i].srv == srv;
	stale &= !v->errand_out;
	UNLOCK();
	if (!stale || !net_online() || !(j = job(VJ_ERRANDS, 0, NULL))) return;
	LOCK(); v->errand_out = true; UNLOCK();
	push(v, j);
}

vsrv *vsrv_new(const vsrv_ops *ops, const char *card, const char *shared)
{
	vsrv *v = calloc(1, sizeof *v);
	pthread_condattr_t ca;
	char p[760];
	late_t *l;
	int n;

	if (!v) return NULL;
	v->o = ops;
	pthread_mutex_init(&v->mu, NULL);
	pthread_mutex_init(&v->late_mu, NULL);
	v->touched = (long)time(NULL);       /* a place made just before the last end may be newer than any cache */
	pthread_cond_init(&v->cv, NULL);
	pthread_condattr_init(&ca);
	pthread_condattr_setclock(&ca, CLOCK_MONOTONIC);
	pthread_cond_init(&v->dcv, &ca);
	pthread_attr_init(&v->at);
	pthread_attr_setstacksize(&v->at, STACK);
	v->st = VS_DONE;
	snprintf(v->card, sizeof v->card, "%s", card);
	snprintf(v->dir, sizeof v->dir, "%s/%s/video", shared, ops->dir);
	snprintf(p, sizeof p, "%s/lists", v->dir);
	msrv_mkdirs(p);
	snprintf(p, sizeof p, "%s/posters", v->dir);
	msrv_mkdirs(p);
	v->cq = coverq_new(ops->poster_cb);
	dl_load(v);
	for (n = 0; n < (int)(sizeof g_all / sizeof *g_all) - 1 && g_all[n] && strcmp(g_all[n]->dir, v->dir); n++) {}
	g_all[n] = v;
	parts_sweep(v);
	live_load(v);
	n = late_read(v, &l);
	late_known(v, l, n);
	free(l);
	return v;
}

#endif
