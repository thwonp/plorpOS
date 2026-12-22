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
#include <sys/vfs.h>
#include <time.h>
#include <unistd.h>

#include "atomic.h"
#include "net.h"
#include "tailscale.h"

#define PAGE_FIRST   50        /* a screenful at once ... */
#define PAGE         500       /* ... then the rest in fewer requests */
#define FRESH_S      600       /* the libraries' cache is shown without asking again this long */
#define ASKS_MAX     6
#define REPORT_MS    10000
#define RETRY_MS     30000
#define STACK        (256 * 1024)
#define LOCAL_MAX    32
#define LIVE_MAX     8
#define ROOM         (64LL << 20)       /* left free on the card, always */
#define SEG_SYNC     4                  /* segments between two journal lines */
#define END_MS       1500               /* the way out waits this long for a server */
#define FAT_MAX      0xFFFFFFFFLL       /* FAT32's largest file */
#define FAT_MAGIC    0x4d44

enum { VJ_PLAY, VJ_REPORT, VJ_STOP, VJ_CLOSE, VJ_WATCHED, VJ_NEXT, VJ_ORIG, VJ_ERASE, VJ_ERRANDS };

typedef struct vjob {
	int kind;
	unsigned seq;
	char id[64], sid[64], src[64], sub[48];
	char path[420];
	bool has_sub, conv, on, first;
	int  what;
	long at, len, when;
	struct vjob *next;
} vjob;

/* A download: wanted ('Q'), here ('D') or given up ('F'). */
typedef struct {
	vid_item it;
	char st;
	bool orig;
	char scope[20];
	char path[420];                /* under the card; with its extension once here */
	char why[160];                 /* 'F': the reason, until a restart */
	long long size;
} dl_t;

struct vsrv {
	const vsrv_ops *o;
	char card[512], dir[700];
	pthread_mutex_t mu;
	pthread_attr_t at;

	/* the list shown: the main thread's */
	vid_item *rows; int n, cap;
	unsigned gen, dl_seen;
	vid_list_kind kind; char parent[512];
	vid_state st;
	bool ask_wait, ask_refresh;
	/* what its thread has read since the last poll, under mu */
	unsigned seq;
	struct { vid_item *r; int n, cap, total; bool any, replace, fresh; vid_state st; } in;
	int asks;                      /* list threads alive */

	char why[160], why_ui[160], dl_why[160], dl_why_ui[160];
	/* places and marks made here, newer than a cached list, under mu */
	struct { char id[64]; long at; bool watched; long when; } local[LOCAL_MAX];
	int nlocal;
	long touched;                  /* when the last of them was made */

	/* the worker */
	pthread_t th; bool up;
	pthread_cond_t cv;
	vjob *q, *now; int busy;       /* waiting, being done; busy: how many of them tell the server something */

	/* the play */
	unsigned pseq; int pst;        /* 0 waiting, 1 ready, -1 failed */
	vid_play pout;
	vsrv_sess cur;
	vid_track tracks[VP_SUBS + 1]; int ntracks;
	volatile int play_off;         /* the play being opened is not wanted any more */
	bool playing_conv;             /* a conversion is being watched: downloads' wait */
	char rp_id[512], rp_sid[64]; bool rp_paused; unsigned rp_ms;   /* the main thread's */
	unsigned quiet_ms;             /* a report found no server then: none for a while */

	/* Up Next */
	unsigned nseq; int nst; vid_item nout;

	/* can an original be downloaded */
	unsigned oseq; vid_orig ost;

	/* conversions the server may still be running, under mu; stale: to be stopped */
	struct { char sid[64]; bool stale; } live[LIVE_MAX];
	int nlive;
	volatile bool late;            /* late.tsv has something */
	pthread_mutex_t late_mu; bool ending;   /* vsrv_end writes it too */
	unsigned last_errand;
	bool errand_out;

	/* downloads, under mu */
	pthread_t dth; bool dup;
	pthread_cond_t dcv;
	dl_t *dl; int ndl, cdl;
	unsigned dl_gen;
	char dl_id[512]; char dl_part[1000]; long long dl_size; int dl_pct; int dl_done;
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

/* ---- small helpers ------------------------------------------------------------- */

static unsigned long long fnv(unsigned long long h, const char *s)
{
	for (; *s; s++) h = (h ^ (unsigned char)*s) * 1099511628211ull;
	return (h ^ 0x1f) * 1099511628211ull;     /* so "ab","c" is not "a","bc" */
}
#define FNV0 14695981039346656037ull

static void scope(vsrv *v, char *out, size_t n)
{
	char id[300];

	v->o->identity(id, sizeof id);
	snprintf(out, n, "%016llx", fnv(FNV0, id));
}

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

	snprintf(out, n, "/tmp/tortos-v%s-%s-%ld-%u", v->o->tag, tag, (long)getpid(),
	         __atomic_add_fetch(&seq, 1, __ATOMIC_RELAXED));
}

/* A GET of the core's own to a server address, signed; it ends early when
 * `go_on` says no. */
static int fetch_while(vsrv *v, const char *url, const char *dest, long long from, int *rc, int timeout_s,
                       const volatile int *cancel, bool (*go_on)(void *), void *arg)
{
	char hdr[600];
	const char *h[1] = { hdr };
	int nh = v->o->hdr(hdr, sizeof hdr), code;

	if (rc) *rc = -1;
	if (offline(v)) return 0;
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

static vjob *job(int kind, const char *id)
{
	vjob *j = calloc(1, sizeof *j);

	if (!j) return NULL;
	j->kind = kind;
	j->when = (long)time(NULL);
	if (id) snprintf(j->id, sizeof j->id, "%.63s", id);
	return j;
}

/* ---- lists ------------------------------------------------------------------------ */

static void list_path(vsrv *v, vid_list_kind k, const char *parent, char *out, size_t n)
{
	char sc[20];

	scope(v, sc, sizeof sc);
	snprintf(out, n, "%s/lists/%s-%d-%08x.tsv", v->dir, sc, (int)k, (unsigned)fnv(FNV0, parent));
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

	snprintf(nums, sizeof nums, "%d %d %d %d %d %ld %ld %d", (int)it->kind, it->year, it->season, it->episode,
	         it->count, it->dur_ms, it->at_ms, it->watched);
	return fnv(fnv(fnv(fnv(fnv(h, it->id), it->title), it->show), it->thumb), nums);
}

/* The cached list: its rows (malloc'd), -1 without one. */
static int cache_read(vsrv *v, const char *path, vid_item **out, unsigned long long *hash, long *mtime)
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
		if (vp_row_read(line, &r[n])) { *hash = row_hash(*hash, &r[n]); n++; }
	}
	fclose(f);
	LOCK();
	for (k = 0; k < v->nlocal; k++) {
		if (v->local[k].when < *mtime) continue;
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

			if (x->st != 'D' || !same) continue;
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

typedef struct { vsrv *v; unsigned seq; vid_list_kind k; char parent[512]; bool refresh; } ask_t;

static void list_read(vsrv *v, const ask_t *a)
{
	char path[900], tmp[930];
	vid_item *r, *last = NULL;
	unsigned long long was, h = FNV0;
	long mtime = 0, now = (long)time(NULL);
	int n, had, start = 0, count = 0, total = 0, code = 0, nlast = 0, w;
	bool lib = a->k == VL_MOVIES || a->k == VL_SHOWS, more = true, stale;
	FILE *f;

	list_path(v, a->k, a->parent, path, sizeof path);
	if (offline(v) && (a->k == VL_MOVIES || a->k == VL_CONTINUE)) {
		n = from_here(v, a->k, &r);
		put(v, a->seq, r, n, n, true, false, VS_DONE);
		return;
	}
	had = cache_read(v, path, &r, &was, &mtime);
	if (offline(v)) {
		n = had > 0 ? only_here(v, a->k, r, had) : 0;
		put(v, a->seq, r, n, n, true, false, VS_DONE);
		return;
	}
	LOCK(); stale = v->touched >= mtime; UNLOCK();
	if (had >= 0) {
		bool done = lib && !a->refresh && !stale && now >= mtime && now - mtime < FRESH_S;

		if (!put(v, a->seq, r, had, had, true, false, done ? VS_DONE : had ? VS_MORE : VS_WAIT) || done) return;
	}
	/* What was just watched is told first, so the reply knows it. */
	for (w = 0; w < 80; w++) {
		LOCK(); more = v->busy > 0; UNLOCK();
		if (!more) break;
		usleep(50 * 1000);
	}
	snprintf(tmp, sizeof tmp, "%s.%u", path, a->seq);
	if ((f = fopen(tmp, "w"))) fprintf(f, "v1 %08d\n", 0);
	for (;;) {
		int made = 0, got = 0, tot = 0, i, k;

		r = NULL;
		code = v->o->page(a->k, a->parent, start, start ? PAGE : PAGE_FIRST, &r, &made, &got, &tot);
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
		if (f) { fclose(f); unlink(tmp); }
		if (code != 200) {
			why_set(v, why_of(v, code));
			put(v, a->seq, NULL, 0, 0, false, false, had >= 0 || count ? VS_DONE : VS_FAILED);
		}
		return;
	}
	if (f) {
		bool good;

		rewind(f);
		fprintf(f, "v1 %08d\n", count);
		good = !ferror(f);
		good &= fclose(f) == 0;
		if (!good || rename(tmp, path) != 0) { unlink(tmp); if (had >= 0) had = -2; }
	}
	if (had == -1) return;                    /* shown page by page already */
	if (had >= 0 && h == was && count == had && !stale) {
		put(v, a->seq, NULL, 0, 0, false, true, VS_DONE);
		return;
	}
	if (had == -2 || (n = cache_read(v, path, &r, &was, &mtime)) < 0) {
		why_set(v, "The card could not be written");
		put(v, a->seq, NULL, 0, 0, false, false, VS_DONE);
		return;
	}
	put(v, a->seq, r, n, n, true, true, VS_DONE);
}

static void *list_main(void *arg)
{
	ask_t *a = arg;
	vsrv *v = a->v;

	list_read(v, a);
	LOCK(); v->asks--; UNLOCK();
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
		if (pthread_create(&th, &v->at, list_main, a) == 0) { pthread_detach(th); return; }
		free(a);
	}
	LOCK(); v->asks--; UNLOCK();
	v->st = VS_FAILED;
}

/* vid_item's dl. One given up is neither here nor coming: it can be asked for again. */
static signed char dl_mark(const dl_t *d) { return d->st == 'D' ? 1 : d->st == 'Q' ? 2 : 0; }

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
	/* A long library's memory goes back when another list is shown. */
	if (v->cap > 1000) { free(v->rows); v->rows = NULL; v->cap = 0; }
	list_start(v);
}

/* What is known here about rows from..n: on the card or not, and for one that
 * is, the newer of the two places. */
static void dress(vsrv *v, int from, bool fresh)
{
	int d, i;

	LOCK();
	for (i = from; i < v->n; i++) v->rows[i].dl = 0;
	for (d = 0; d < v->ndl; d++) {
		dl_t *x = &v->dl[d];

		for (i = from; i < v->n; i++) {
			vid_item *r = &v->rows[i];

			if (strcmp(r->id, x->it.id)) continue;
			r->dl = dl_mark(x);
			if (fresh && !v->late) { x->it.at_ms = r->at_ms; x->it.watched = r->watched; }
			else if (v->late) { r->at_ms = x->it.at_ms; r->watched = x->it.watched; }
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
	}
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

		fprintf(f, "%c\t%d\t%s\t%s\t%lld\t", d->st, d->orig, d->scope, d->path, d->size);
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

static void dl_load(vsrv *v)
{
	char p[760], line[2400];
	FILE *f;

	dl_file(v, p, sizeof p);
	if (!(f = fopen(p, "r"))) return;
	while (fgets(line, sizeof line, f)) {
		char *t[6] = { line };
		int n = 1;
		dl_t d = { 0 }, *x;

		while (n < 6 && (t[n] = strchr(t[n - 1], '\t'))) *t[n]++ = '\0', n++;
		if (n < 6 || !strchr("QDF", t[0][0]) || strstr(t[3], "..") || !vp_row_read(t[5], &d.it)) continue;
		d.st = t[0][0];
		d.orig = atoi(t[1]) != 0;
		snprintf(d.scope, sizeof d.scope, "%s", t[2]);
		snprintf(d.path, sizeof d.path, "%s", t[3]);
		d.size = atoll(t[4]);
		if ((x = dl_push(v))) *x = d;
	}
	fclose(f);
}

/* Under the lock. */
static dl_t *dl_find(vsrv *v, const char *id)
{
	int i;

	for (i = 0; i < v->ndl; i++) if (!strcmp(v->dl[i].it.id, id)) return &v->dl[i];
	return NULL;
}

static void dl_drop(vsrv *v, dl_t *d)
{
	int i = (int)(d - v->dl);

	memmove(d, d + 1, sizeof *d * (size_t)(v->ndl - 1 - i));
	v->ndl--;
	dl_save(v);
}

static bool is_file(const char *p)
{
	struct stat st;

	return stat(p, &st) == 0 && S_ISREG(st.st_mode) && st.st_size > 0;
}

static void card_path(vsrv *v, const char *rel, char *out, size_t n) { snprintf(out, n, "%s/%s", v->card, rel); }

/* A path without its extension. */
static void stem(const char *path, char *out, size_t n)
{
	const char *d = strrchr(path, '.');

	snprintf(out, n, "%.*s", (int)(d && !strchr(d, '/') ? (size_t)(d - path) : strlen(path)), path);
}

/* ---- places ------------------------------------------------------------------------- */

/* A place or a mark made here, on everything this side keeps. The main thread's. */
static void mark(vsrv *v, const char *id, long at, bool watched)
{
	dl_t *d;
	int i;

	for (i = 0; i < v->n; i++)
		if (!strcmp(v->rows[i].id, id)) { v->rows[i].at_ms = at; v->rows[i].watched = watched; v->gen++; }
	LOCK();
	for (i = 0; i < v->nlocal && strncmp(v->local[i].id, id, sizeof v->local[0].id - 1); i++) {}
	if (i == LOCAL_MAX) {
		memmove(&v->local[0], &v->local[1], sizeof v->local[0] * (LOCAL_MAX - 1));
		i--;
	} else if (i == v->nlocal) v->nlocal++;
	snprintf(v->local[i].id, sizeof v->local[i].id, "%.63s", id);
	v->local[i].at = at;
	v->local[i].watched = watched;
	v->touched = v->local[i].when = (long)time(NULL);
	if ((d = dl_find(v, id))) { d->it.at_ms = at; d->it.watched = watched; dl_save(v); }
	UNLOCK();
}

/* late.tsv: "<what> <id> <at> <len> <when> <scope>", one line an item. The
 * worker's, and vsrv_end's: late_mu. */
static void late_file(vsrv *v, char *out, size_t n) { snprintf(out, n, "%s/late.tsv", v->dir); }

typedef struct { int what; char id[64]; long at, len, when; char scope[20]; } late_t;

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

			if (sscanf(line, "%d\t%63[^\t]\t%ld\t%ld\t%ld\t%19s", &x.what, x.id, &x.at, &x.len, &x.when, x.scope) != 6) continue;
			if (!(y = realloc(l, sizeof *l * (size_t)(n + 1)))) break;
			l = y;
			l[n++] = x;
		}
		fclose(f);
	}
	*out = l;
	return n;
}

static void late_write(vsrv *v, const late_t *l, int n)
{
	char p[760];
	FILE *f;
	int i;

	late_file(v, p, sizeof p);
	v->late = n > 0;
	if (!n) { unlink(p); return; }
	if (!(f = atomic_open(p, 0644))) return;
	for (i = 0; i < n; i++)
		fprintf(f, "%d\t%s\t%ld\t%ld\t%ld\t%s\n", l[i].what, l[i].id, l[i].at, l[i].len, l[i].when, l[i].scope);
	atomic_commit(f, p);
}

static void late_add(vsrv *v, const char *id, vsrv_late what, long at, long len, long when)
{
	late_t *l, *y;
	int n, i, o = 0;

	pthread_mutex_lock(&v->late_mu);
	n = late_read(v, &l);

	for (i = 0; i < n; i++) if (strcmp(l[i].id, id)) l[o++] = l[i];
	if ((y = realloc(l, sizeof *l * (size_t)(o + 1)))) {
		l = y;
		l[o] = (late_t){ .what = (int)what, .at = at, .len = len, .when = when };
		snprintf(l[o].id, sizeof l[o].id, "%s", id);
		scope(v, l[o].scope, sizeof l[o].scope);
		o++;
	}
	late_write(v, l, o);
	pthread_mutex_unlock(&v->late_mu);
	free(l);
}

/* The server has it now: an older one waiting is not to undo it. */
static void late_forget(vsrv *v, const char *id)
{
	late_t *l;
	int n, i, o = 0;

	if (!v->late) return;
	pthread_mutex_lock(&v->late_mu);
	n = late_read(v, &l);
	for (i = 0; i < n; i++) if (strcmp(l[i].id, id)) l[o++] = l[i];
	if (o != n) late_write(v, l, o);
	pthread_mutex_unlock(&v->late_mu);
	free(l);
}

static void late_send(vsrv *v)
{
	late_t *l;
	char sc[20];
	int n = late_read(v, &l), i, o = 0, sent = 0;
	bool dead = false;

	scope(v, sc, sizeof sc);
	for (i = 0; i < n; i++) {
		int code = 0;

		if (!dead && !strcmp(l[i].scope, sc)) {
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
	if (!v->ending) v->late = o > 0;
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

/* ---- the play --------------------------------------------------------------------------- */

/* The subtitle to use: `want` NULL the server's choice, "" none, else an id.
 * *file: it goes beside the video as a file, rather than into the picture. */
static const vp_sub *sub_pick(vsrv *v, const vp_media *m, const char *want, bool direct, bool *file)
{
	int i;

	*file = false;
	if (want && !want[0]) return NULL;
	for (i = 0; i < m->nsub; i++) {
		const vp_sub *u = &m->sub[i];
		bool loose = u->external && u->ext[0];

		if (want ? strcmp(u->id, want) != 0 : !u->chosen) continue;
		if (direct) { *file = loose; return loose ? u : NULL; }
		if (v->o->burns) return u;
		if (loose) { *file = true; return u; }
		return u->chosen ? u : NULL;             /* the server burns only its own choice */
	}
	return NULL;
}

/* The subtitles that could be asked for instead, as the user picks them. */
static int sub_tracks(vsrv *v, const vp_media *m, const vp_sub *on, bool direct, vid_track *t)
{
	int i, n = 1;

	memset(&t[0], 0, sizeof t[0]);
	snprintf(t[0].label, sizeof t[0].label, "Off");
	t[0].on = !on;
	for (i = 0; i < m->nsub; i++) {
		const vp_sub *u = &m->sub[i];
		bool loose = u->external && u->ext[0];

		if (!(loose || (!direct && (v->o->burns || u->chosen)))) continue;
		snprintf(t[n].id, sizeof t[n].id, "%s", u->id);
		snprintf(t[n].label, sizeof t[n].label, "%s", u->label[0] ? u->label : "Subtitles");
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
	vp_media *m = malloc(sizeof *m * VP_MEDIA);
	vid_item *it = malloc(sizeof *it);
	vid_play p = { 0 };
	vsrv_sess s = { 0 };
	vid_track *t = calloc(VP_SUBS + 1, sizeof *t);
	const vp_sub *u = NULL, *beside = NULL;
	char show[320], why[160] = "", url[1200];
	const char *px;
	vid_caps_t c;
	int code = -1, nm = 0, mi, i, nt = 0;
	bool direct = false, file = false, wanted;

	LOCK();
	wanted = j->seq == v->pseq;
	if (wanted) v->play_off = 0;
	UNLOCK();
	if (!m || !it || !t || !wanted) goto out;
	code = v->o->item(j->id, it, show, sizeof show, m, VP_MEDIA, &nm);
	if (code == 200 && !nm) { code = -1; snprintf(why, sizeof why, "The server has no file for this"); }
	LOCK(); wanted = j->seq == v->pseq; UNLOCK();
	if (code != 200 || !wanted) goto out;
	c = *vid_caps();
	if (c.h264_h >= VN_NO_LIMIT) {               /* Convert Videos: Never */
		mi = vp_original(m, nm, vid_caps_device(), &p.heavy);
		direct = mi >= 0;
		if (!direct) mi = 0;
	} else mi = vp_pick(m, nm, &c, &direct);
	if (v->o->slow()) direct = false;
	u = sub_pick(v, &m[mi], j->has_sub ? j->sub : NULL, direct, &file);
	nt = sub_tracks(v, &m[mi], u, direct, t);
	if (file) beside = u;
	if (direct && !beside)                       /* offered in the player's own menu */
		for (i = 0; i < m[mi].nsub && !beside; i++)
			if (m[mi].sub[i].external && m[mi].sub[i].ext[0]) beside = &m[mi].sub[i];
	if (direct) {
		vsrv_new_sid(s.sid, sizeof s.sid);
		code = v->o->direct(j->id, &m[mi], s.sid, p.url, sizeof p.url) ? 200 : 0;
	} else
		code = conv_open(v, j->id, &m[mi], mi, &c, u && !file ? u->id : "", &s, p.url, sizeof p.url,
		                 why, sizeof why, &v->play_off);
	if (code != 200) goto out;
	if (beside && v->o->sub(j->id, &m[mi], beside, url, sizeof url)) {
		snprintf(p.sub, sizeof p.sub, "/tmp/tortos-v%s-sub.%s", v->o->tag, beside->ext);
		unlink(p.sub);
		if (fetch(v, url, p.sub, 0, NULL, 15, NULL) != 200) p.sub[0] = '\0';
		else p.sub_on = file && beside == u;
	}
	if ((px = ts_proxy())) snprintf(p.proxy, sizeof p.proxy, "%s", px);
	snprintf(p.session, sizeof p.session, "%s", s.sid);
	snprintf(s.item, sizeof s.item, "%s", j->id);
	snprintf(s.src, sizeof s.src, "%s", m[mi].id);
	p.converted = !direct;
	p.heavy &= direct;
	p.start_ms = j->at;
	p.dur_ms = m[mi].dur_ms > 0 ? m[mi].dur_ms : it->dur_ms;
	fprintf(stderr, "%s: video %dx%d %s %d-bit %d kbps %s\n", v->o->tag, m[mi].w, m[mi].h, m[mi].vcodec,
	        m[mi].depth, m[mi].kbps, direct ? "as it is" : "converted");
out:
	LOCK();
	wanted = j->seq == v->pseq;
	if (wanted) {
		if (code == 200) {
			v->pout = p;
			v->cur = s;
			memcpy(v->tracks, t, sizeof *t * (VP_SUBS + 1));
			v->ntracks = nt;
			v->playing_conv = !direct;
			v->pst = 1;
		} else {
			if (!why[0]) snprintf(why, sizeof why, "%s", why_of(v, code));
			snprintf(v->why, sizeof v->why, "%s", why);
			v->pst = -1;
		}
	}
	UNLOCK();
	if (!wanted && code == 200 && s.conv) conv_close(v, s.sid);
	memset(&p, 0, sizeof p);
	free(m); free(it); free(t);
}

void vsrv_play_ask(vsrv *v, const vid_item *it, long start_ms, const char *sub)
{
	char path[1000] = "";
	bool gone = false;
	dl_t *d;
	vjob *j;

	vsrv_play_cancel(v);
	LOCK();
	v->why[0] = '\0';
	v->pst = 0;
	v->ntracks = 0;
	if ((d = dl_find(v, it->id)) && d->st == 'D') {
		card_path(v, d->path, path, sizeof path);
		if (is_file(path)) {
			memset(&v->pout, 0, sizeof v->pout);
			memset(&v->cur, 0, sizeof v->cur);
			snprintf(v->pout.url, sizeof v->pout.url, "%s", path);
			v->pout.start_ms = start_ms;
			v->pout.dur_ms = d->it.dur_ms;
			v->pst = 1;
			UNLOCK();
			return;
		}
		/* Removed some other way. A card not in yet looks the same, so only
		 * with the folder it was in there is the record dropped. */
		*strrchr(path, '/') = '\0';
		gone = access(path, F_OK) == 0;
		if (gone) dl_drop(v, d);
	}
	UNLOCK();
	if (!(j = job(VJ_PLAY, it->id))) { v->pst = -1; return; }
	j->seq = v->pseq;
	j->at = start_ms > 0 ? start_ms : 0;
	if (sub) { j->has_sub = true; snprintf(j->sub, sizeof j->sub, "%s", sub); }
	push(v, j);
}

int vsrv_play_poll(vsrv *v, vid_play *out)
{
	int st;

	LOCK();
	if ((st = v->pst) == 1) *out = v->pout;
	UNLOCK();
	return st;
}

int vsrv_subs(vsrv *v, const vid_track **out)
{
	*out = v->tracks;
	return v->pst == 1 ? v->ntracks : 0;
}

/* The play is over or was never wanted: its number moves on, so a late answer
 * to it is thrown away, and stopped by the worker that got it. */
static void play_end(vsrv *v, bool close)
{
	char sid[64] = "";
	vjob *j;

	LOCK();
	v->pseq++;
	v->play_off = 1;
	if (close && v->pst == 1 && v->cur.conv) snprintf(sid, sizeof sid, "%s", v->cur.sid);
	v->pst = 0;
	v->playing_conv = false;
	memset(&v->pout, 0, sizeof v->pout);
	memset(&v->cur, 0, sizeof v->cur);
	pthread_cond_signal(&v->dcv);
	UNLOCK();
	if (sid[0] && (j = job(VJ_CLOSE, NULL))) { snprintf(j->sid, sizeof j->sid, "%s", sid); push(v, j); }
}

void vsrv_play_cancel(vsrv *v) { play_end(v, true); }

static void job_play(vsrv *v, vjob *j, const vid_play *p)
{
	snprintf(j->sid, sizeof j->sid, "%s", p->session);
	j->conv = p->converted;
	LOCK();
	if (!strcmp(v->cur.sid, p->session)) snprintf(j->src, sizeof j->src, "%s", v->cur.src);
	UNLOCK();
}

void vsrv_reported(vsrv *v, const vid_item *it, const vid_play *p, bool paused, long at_ms, long len_ms)
{
	unsigned now = now_ms();
	bool same = !strcmp(v->rp_id, it->id) && !strcmp(v->rp_sid, p->session) && v->rp_ms;
	vjob *j;

	if (at_ms <= 0) at_ms = p->start_ms;          /* still loading: not the beginning */
	if (same && paused == v->rp_paused && now - v->rp_ms < REPORT_MS) return;
	snprintf(v->rp_id, sizeof v->rp_id, "%s", it->id);
	snprintf(v->rp_sid, sizeof v->rp_sid, "%s", p->session);
	v->rp_ms = now ? now : 1;
	/* One still waiting to go says this instead. */
	LOCK();
	for (j = v->q; j; j = j->next)
		if (j->kind == VJ_REPORT && !strncmp(j->id, it->id, sizeof j->id - 1)) {
			j->at = at_ms; j->len = len_ms;
			j->on |= paused && !v->rp_paused;
			j->what = paused ? VR_PAUSED : VR_PLAYING;
			break;
		}
	UNLOCK();
	if (!j && (j = job(VJ_REPORT, it->id))) {
		job_play(v, j, p);
		j->first = !same;
		j->what = paused ? VR_PAUSED : VR_PLAYING;
		j->on = paused && !(same && v->rp_paused);
		j->at = at_ms;
		j->len = len_ms > 0 ? len_ms : it->dur_ms;
		push(v, j);
	}
	v->rp_paused = paused;
}

void vsrv_stopped(vsrv *v, const vid_item *it, const vid_play *p, long at_ms, long len_ms, bool done)
{
	vjob *j = job(VJ_STOP, it->id);

	if (len_ms <= 0) len_ms = it->dur_ms;
	if (at_ms <= 0) at_ms = p->start_ms;
	done |= len_ms > 0 && at_ms >= len_ms / 10 * 9;
	if (j) {
		job_play(v, j, p);
		j->first = strcmp(v->rp_id, it->id) || strcmp(v->rp_sid, p->session) || !v->rp_ms;
		j->on = done;
		j->at = at_ms;
		j->len = len_ms;
	}
	v->rp_id[0] = '\0';
	v->rp_ms = 0;
	play_end(v, false);
	if (j) push(v, j);
	mark(v, it->id, done ? 0 : at_ms, done || it->watched);
}

void vsrv_set_watched(vsrv *v, const vid_item *it, bool on)
{
	vjob *j = job(VJ_WATCHED, it->id);

	if (j) { j->on = on; push(v, j); }
	mark(v, it->id, 0, on);
}

static void do_report(vsrv *v, vjob *j)
{
	vsrv_report r = { .id = j->id, .src = j->src, .sid = j->sid, .conv = j->conv, .at_ms = j->at, .len_ms = j->len };
	int code = 0;

	/* With no server there, a film from the card asks again once a minute. */
	if (!offline(v) && net_online() && (!v->quiet_ms || now_ms() - v->quiet_ms > 60000)) {
		if (j->first) { r.what = VR_START; code = v->o->report(&r); }
		r.what = j->what;
		if (!j->first || (ok2(code) && j->what == VR_PAUSED)) code = v->o->report(&r);
		v->quiet_ms = code > 0 ? 0 : now_ms();
		if (ok2(code)) late_forget(v, j->id);
	}
	if (code <= 0 && j->on) late_add(v, j->id, VT_PLACE, j->at, j->len, j->when);   /* paused: sleep may follow */
}

static void do_stop(vsrv *v, vjob *j)
{
	vsrv_report r = { .id = j->id, .src = j->src, .sid = j->sid, .conv = j->conv, .at_ms = j->at, .len_ms = j->len };
	int code = 0;

	v->quiet_ms = 0;
	if (!offline(v) && net_online()) {
		if (j->first) { r.what = VR_START; code = v->o->report(&r); }
		if (!j->first || ok2(code)) { r.what = VR_STOPPED; code = v->o->report(&r); }
		if (ok2(code) && j->on) code = v->o->watched(j->id, true);
	}
	if (j->conv) conv_close(v, j->sid);
	if (ok2(code)) late_forget(v, j->id);
	else late_add(v, j->id, j->on ? VT_WATCHED : VT_PLACE, j->at, j->len, j->when);
}

/* ---- Up Next ------------------------------------------------------------------------------ */

/* The nearest later episode of the show on the card. */
static bool next_here(vsrv *v, const char *id, vid_item *out)
{
	const dl_t *me, *best = NULL;
	int i;

	LOCK();
	if ((me = dl_find(v, id)))
		for (i = 0; i < v->ndl; i++) {
			const dl_t *d = &v->dl[i];

			if (d->st != 'D' || d->it.kind != VK_EPISODE || strcmp(d->it.show, me->it.show)) continue;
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
	int code = offline(v) ? 0 : v->o->next(j->id, &it), st = code == 200 ? 1 : -1;

	if (code <= 0 && next_here(v, j->id, &it)) st = 1;
	LOCK();
	if (j->seq == v->nseq) {
		if (st == 1) {
			dl_t *d = dl_find(v, it.id);

			it.dl = d ? dl_mark(d) : 0;
			v->nout = it;
		}
		v->nst = st;
	}
	UNLOCK();
}

void vsrv_next_ask(vsrv *v, const vid_item *it)
{
	vjob *j = it->kind == VK_EPISODE ? job(VJ_NEXT, it->id) : NULL;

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

static void erase(vsrv *v, const char *rel);

static void do_orig(vsrv *v, vjob *j)
{
	vp_media *m = malloc(sizeof *m * VP_MEDIA);
	vid_item *it = malloc(sizeof *it);
	char show[320];
	const char *why = NULL;
	int code = -1, nm = 0;
	vid_orig st = VO_FAILED;
	bool heavy;

	if (m && it) code = offline(v) ? 0 : v->o->item(j->id, it, show, sizeof show, m, VP_MEDIA, &nm);
	if (code != 200) why = why_of(v, code);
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
	vjob *j = job(VJ_ORIG, it->id);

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
		if (j->kind == VJ_STOP) late_add(v, j->id, j->on ? VT_WATCHED : VT_PLACE, j->at, j->len, j->when);
		if (j->kind == VJ_WATCHED) late_add(v, j->id, j->on ? VT_WATCHED : VT_UNWATCHED, 0, 0, j->when);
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
		case VJ_REPORT:  do_report(v, j); break;
		case VJ_STOP:    do_stop(v, j); break;
		case VJ_CLOSE:   conv_close(v, j->sid); break;
		case VJ_NEXT:    do_next(v, j); break;
		case VJ_ORIG:    do_orig(v, j); break;
		case VJ_ERASE:   erase(v, j->path); break;
		case VJ_WATCHED:
			code = offline(v) ? 0 : v->o->watched(j->id, j->on);
			if (code <= 0) late_add(v, j->id, j->on ? VT_WATCHED : VT_UNWATCHED, 0, 0, j->when);
			else late_forget(v, j->id);
			break;
		case VJ_ERRANDS:
			live_sweep(v);
			if (v->late) late_send(v);
			LOCK(); v->errand_out = false; UNLOCK();
			break;
		}
		LOCK();
		v->now = NULL;
		if (j->kind == VJ_REPORT || j->kind == VJ_STOP || j->kind == VJ_WATCHED) v->busy--;
		UNLOCK();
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

static void poster_base(vsrv *v, const char *thumb, char *out, size_t n)
{
	char sc[20];

	scope(v, sc, sizeof sc);
	snprintf(out, n, "%s/posters/%016llx", v->dir, fnv(fnv(FNV0, sc), thumb));
}

bool vsrv_poster(vsrv *v, const vid_item *it, char *path, size_t n)
{
	char base[800];
	unsigned now = now_ms();
	dl_t *d;
	int i;

	if (it->thumb[0]) {
		poster_base(v, it->thumb, base, sizeof base);
		snprintf(path, n, "%s.jpg", base);
		if (access(path, F_OK) == 0) return true;
		if (!offline(v)) {
			unsigned long long h = fnv(FNV0, it->thumb);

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
	if ((d = dl_find(v, it->id)) && d->st == 'D') stem(d->path, base, sizeof base);
	UNLOCK();
	if (!base[0]) return false;
	snprintf(path, n, "%s/%s.jpg", v->card, base);
	if (access(path, F_OK) == 0) return true;
	path[0] = '\0';
	return false;
}

/* ---- downloads: the work ------------------------------------------------------------------------- */

static const char NO_ROOM[] = "Not enough space on the card";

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

static long long size_of(const char *p)
{
	struct stat st;

	return stat(p, &st) == 0 ? (long long)st.st_size : 0;
}

/* A copy and what was put beside it, then the folders it leaves empty. Never
 * outside Videos/. A folder with anything else in it stays. */
static void erase(vsrv *v, const char *rel)
{
	static const char *const EXT[] = { ".jpg", ".srt", ".ass", ".vtt", ".part", ".part.idx" };
	char st[420], p[1000];
	size_t i;

	if (strncmp(rel, "Videos/", 7) || strstr(rel, "..")) return;
	card_path(v, rel, p, sizeof p);
	unlink(p);
	stem(rel, st, sizeof st);
	for (i = 0; i < sizeof EXT / sizeof EXT[0]; i++) {
		snprintf(p, sizeof p, "%s/%s%s", v->card, st, EXT[i]);
		unlink(p);
	}
	if (!strncmp(rel, "Videos/TV Shows/", 16)) {
		DIR *d;
		struct dirent *e;
		int others = 0;

		card_path(v, rel, p, sizeof p);
		*strrchr(p, '/') = '\0';
		rmdir(p);
		*strrchr(p, '/') = '\0';
		if (!(d = opendir(p))) return;
		while ((e = readdir(d)))
			others += strcmp(e->d_name, ".") && strcmp(e->d_name, "..") && strcmp(e->d_name, "poster.jpg");
		closedir(d);
		if (others) return;
		snprintf(p + strlen(p), sizeof p - strlen(p), "/poster.jpg");
		unlink(p);
		*strrchr(p, '/') = '\0';
		rmdir(p);
	}
}

/* The place of a new copy, with no name another file has. */
static void dest_pick(vsrv *v, const vid_item *it, const char *ext, char *rel, size_t n)
{
	char base[400], p[1000];
	int k, i;
	bool taken;

	vp_dest(it, base, sizeof base);
	for (k = 1; k < 50; k++) {
		if (k == 1) snprintf(rel, n, "%s.%s", base, ext);
		else snprintf(rel, n, "%s (%d).%s", base, k, ext);
		card_path(v, rel, p, sizeof p);
		taken = access(p, F_OK) == 0;
		LOCK();
		for (i = 0; i < v->ndl; i++) taken |= !strcmp(v->dl[i].path, rel) && strcmp(v->dl[i].it.id, it->id);
		UNLOCK();
		if (!taken) return;
	}
}

static void copy_file(const char *from, const char *to)
{
	size_t len;
	char *b = msrv_slurp(from, &len);
	FILE *f = b && len ? fopen(to, "wb") : NULL;

	if (f) {
		bool ok = fwrite(b, 1, len, f) == len;

		if (fclose(f) != 0 || !ok) unlink(to);
	}
	free(b);
}

/* A poster at `to`, from the cache or the server; one there already stays. */
static void poster_to(vsrv *v, const char *thumb, const char *to)
{
	char base[800], jpg[820];

	if (!thumb[0] || access(to, F_OK) == 0) return;
	poster_base(v, thumb, base, sizeof base);
	snprintf(jpg, sizeof jpg, "%s.jpg", base);
	if (access(jpg, F_OK) == 0 || vsrv_poster_fetch(v, thumb, base)) copy_file(jpg, to);
}

/* The fetched file into place, with what goes beside it. */
/* Why a download fails: said now, and kept with its entry when it gives up. */
static void dl_err(vsrv *v, const char *s)
{
	why_set(v, s);
	snprintf(v->dl_why, sizeof v->dl_why, "%s", s);      /* the download thread's own */
}

static dl_res dl_finish(vsrv *v, dl_t *d, const vid_item *it, const char *show, const vp_media *m,
                        const vp_sub *u, const char *part)
{
	char dest[1000], st[420], p[1100], url[1200];
	int fd = open(part, O_RDONLY);

	card_path(v, d->path, dest, sizeof dest);
	if (fd >= 0) { fsync(fd); close(fd); }
	stem(d->path, st, sizeof st);
	snprintf(p, sizeof p, "%s/%s.jpg", v->card, st);
	poster_to(v, it->thumb, p);
	if (u && v->o->sub(it->id, m, u, url, sizeof url)) {
		snprintf(p, sizeof p, "%s/%s.%s", v->card, st, u->ext);
		if (access(p, F_OK) != 0 && fetch(v, url, p, 0, NULL, 20, &v->dl_stop) != 200) unlink(p);
	}
	if (it->kind == VK_EPISODE) {
		snprintf(p, sizeof p, "%s", dest);
		*strrchr(p, '/') = '\0';
		snprintf(strrchr(p, '/'), 20, "/poster.jpg");
		poster_to(v, show, p);
	}
	if (rename(part, dest) != 0) { dl_err(v, "The card could not be written"); return DL_FAIL; }
	snprintf(p, sizeof p, "%s.idx", part);
	unlink(p);
	d->size = size_of(dest);
	return DL_OK;
}

typedef struct { vsrv *v; const char *part; long long size; } dl_fit;

/* Does what is still to come of an original fit? Asked all the while it comes:
 * other things write to the card too. With no size known, or more sent than was
 * said, a few MB stand for what is written between two looks. */
static bool still_fits(void *arg)
{
	const dl_fit *f = arg;
	long long have = card_free(f->v), left = f->size - size_of(f->part);

	if (!f->size || left < 0) left = 8 << 20;
	return have < 0 || have > left + ROOM;
}

/* The file as the server has it, the rest of it asked for by range. The
 * journal holds which file it is, so a part of another is not added to. */
static dl_res dl_original(vsrv *v, dl_t *d, const vp_media *m, const char *part)
{
	char url[1200], idx[1010], tag[420], *was;
	long long have = size_of(part);
	int code, rc;
	size_t len;
	FILE *f;
	dl_fit fit = { v, part, m->size };

	snprintf(idx, sizeof idx, "%s.idx", part);
	snprintf(tag, sizeof tag, "o %s %lld\n", m->part[0] ? m->part : m->id, m->size);
	was = msrv_slurp(idx, &len);
	if (!was || strcmp(was, tag) || (m->size && have > m->size)) {
		unlink(part);
		have = 0;
		if (!(f = fopen(idx, "w"))) { free(was); dl_err(v, "The card could not be written"); return DL_FAIL; }
		fputs(tag, f);
		fclose(f);
	}
	free(was);
	if (m->size > FAT_MAX && card_is_fat(v)) {
		dl_err(v, "Too large for this card's format (FAT32)");
		return DL_FAIL;
	}
	if (!still_fits(&fit)) { dl_err(v, NO_ROOM); return DL_FAIL; }
	LOCK(); v->dl_size = m->size; UNLOCK();
	if (m->size && have == m->size) return DL_OK;
	if (!v->o->file(d->it.id, m, url, sizeof url)) return DL_RETRY;
	code = fetch_while(v, url, part, have, &rc, 0, &v->dl_stop, still_fits, &fit);
	if (v->dl_stop) return DL_CANCEL;
	if ((code == 200 || code == 206) && rc == 0 && (!m->size || size_of(part) == m->size)) return DL_OK;
	if (!still_fits(&fit)) { dl_err(v, NO_ROOM); return DL_FAIL; }
	if (code == 416 || rc == 33) { unlink(part); return DL_RETRY; }       /* not a place in this file */
	if (rc == 23) { dl_err(v, "The card could not be written"); return DL_FAIL; }
	if (code == 401 || code == 403 || code == 404) {
		dl_err(v, code == 403 ? "This server does not allow downloads" : why_of(v, code));
		return DL_FAIL;
	}
	return DL_RETRY;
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
 * cuts it back to there and asks a new conversion for that segment on. */
static dl_res dl_convert(vsrv *v, dl_t *d, const vp_media *m, int mi, const char *sub, const char *part)
{
	char idx[1010], why[160], seg[128], *url = malloc(2400), *uri = malloc(2400), *at = malloc(4096);
	char *text = NULL, *was;
	int nseg, next, i, n = 0, fd = -1, code = -1, tries;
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
	was = msrv_slurp(idx, &sl);
	if (!was || !vp_journal(was, size_of(part), &nseg, &next, &len, &start)) { nseg = next = 0; len = 0; start = 0; }
	else sscanf(was, "h %*d %dx%d %d", &c.w, &c.h, &c.kbps);   /* the quality it was begun in */
	free(was);
	if (!room_for(v, (long long)c.kbps * 125 * ((m->dur_ms - start) / 1000 + 1))) {
		dl_err(v, NO_ROOM);
		res = DL_FAIL;
		goto out;
	}
	if ((fd = open(part, O_WRONLY | O_CREAT, 0644)) < 0 || ftruncate(fd, (off_t)len) != 0 ||
	    lseek(fd, 0, SEEK_END) != (off_t)len) {
		dl_err(v, "The card could not be written");
		res = DL_FAIL;
		goto out;
	}
	code = conv_open(v, d->it.id, m, mi, &c, sub, &s, url, 2400, why, sizeof why, &v->dl_stop);
	if (code == 200) code = fetch_text(v, url, &text, 40, &v->dl_stop);
	if (v->dl_stop) { res = DL_CANCEL; goto out; }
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
	if (!(j = fopen(idx, next ? "a" : "w"))) { dl_err(v, "The card could not be written"); res = DL_FAIL; goto out; }
	if (!next) { fprintf(j, "h %d %dx%d %d\n", n, c.w, c.h, c.kbps); fflush(j); }
	for (i = next; i < n; i++) {
		long long got;
		int rc = -1;
		bool yield;

		LOCK();
		v->dl_pct = (int)(100LL * i / n);
		yield = v->playing_conv;
		UNLOCK();
		if (yield) { res = DL_WAIT; break; }
		vp_hls_segment(text, i, uri, 2400, NULL);
		vp_url_join(url, uri, at, 4096);
		/* One not converted yet is asked for again; the server is given a minute. */
		for (tries = 0; tries < 60; tries++) {
			code = fetch(v, at, seg, 0, &rc, 60, &v->dl_stop);
			if (v->dl_stop || code <= 0 || (code == 200 && rc == 0)) break;
			if (code == 200) continue;               /* cut off on the way */
			usleep(1000 * 1000);
		}
		if (v->dl_stop) { res = DL_CANCEL; break; }
		if (code != 200 || rc != 0 || (!size_of(seg) && i < n - 1)) break;
		if (!room_for(v, size_of(seg))) { dl_err(v, NO_ROOM); res = DL_FAIL; break; }
		if (len + size_of(seg) > FAT_MAX && card_is_fat(v)) {
			dl_err(v, "Too large for this card's format (FAT32)");
			res = DL_FAIL;
			break;
		}
		if (!append(fd, seg, &got)) { dl_err(v, "The card could not be written"); res = DL_FAIL; break; }
		len += got;
		if ((i + 1) % SEG_SYNC == 0 || i == n - 1) {
			long ms = 0;

			if (fdatasync(fd) != 0) { dl_err(v, "The card could not be written"); res = DL_FAIL; break; }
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

/* Download `d` (a copy of its entry) as far as it goes now; its path and size
 * are the caller's to record. *moved: some more of it came. */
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

	*moved = false;
	if (!m || !it) goto out;
	code = v->o->item(d->it.id, it, show, sizeof show, m, VP_MEDIA, &nm);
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
	LOCK(); yield = v->playing_conv; UNLOCK();
	if (!direct && yield) { res = DL_WAIT; goto out; }
	u = sub_pick(v, &m[mi], NULL, direct, &file);
	if (direct && !u) {
		int i;

		for (i = 0; i < m[mi].nsub && !u; i++)
			if (m[mi].sub[i].external && m[mi].sub[i].ext[0]) { u = &m[mi].sub[i]; file = true; }
	}
	{
		const char *ext = direct ? vp_ext(m[mi].container) : "ts";
		const char *dot = strrchr(d->path, '.');
		dl_t *x;

		if (!d->path[0] || !dot || strcmp(dot + 1, ext)) {
			if (d->path[0]) erase(v, d->path);       /* begun the other way */
			dest_pick(v, it, ext, d->path, sizeof d->path);
			LOCK();
			if ((x = dl_find(v, d->it.id))) { snprintf(x->path, sizeof x->path, "%s", d->path); dl_save(v); }
			UNLOCK();
		}
	}
	card_path(v, d->path, part, sizeof part);
	*strrchr(part, '/') = '\0';
	msrv_mkdirs(part);
	{
		char st[420];

		stem(d->path, st, sizeof st);
		snprintf(part, sizeof part, "%s/%s.part", v->card, st);
	}
	LOCK();
	snprintf(v->dl_part, sizeof v->dl_part, "%s", direct ? part : "");
	v->dl_size = 0;
	v->dl_pct = 0;
	UNLOCK();
	before = size_of(part);
	res = direct ? dl_original(v, d, &m[mi], part)
	             : dl_convert(v, d, &m[mi], mi, u && !file ? u->id : "", part);
	*moved = size_of(part) > before;
	if (res == DL_OK) {
		it->at_ms = d->it.at_ms;
		res = dl_finish(v, d, it, show, &m[mi], file ? u : NULL, part);
		if (res == DL_OK) {
			LOCK();
			if (v->late) it->watched = d->it.watched;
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

	for (;;) {
		dl_t *d = malloc(sizeof *d), *x;
		char sc[20];
		dl_res res;
		bool have = false, moved;
		int i;

		if (!d) { dl_nap(v, 5000); continue; }
		scope(v, sc, sizeof sc);
		LOCK();
		v->dl_id[0] = '\0';
		for (i = 0; i < v->ndl && !have; i++)
			if (v->dl[i].st == 'Q' && !strcmp(v->dl[i].scope, sc)) { *d = v->dl[i]; have = true; }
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
		if (strcmp(last, d->it.id)) { snprintf(last, sizeof last, "%s", d->it.id); fails = 0; }
		LOCK();
		if (!dl_find(v, d->it.id)) { UNLOCK(); free(d); continue; }    /* cancelled just now */
		snprintf(v->dl_id, sizeof v->dl_id, "%s", d->it.id);
		v->dl_stop = 0;
		UNLOCK();
		res = dl_one(v, d, &moved);
		LOCK();
		v->dl_part[0] = '\0';
		x = dl_find(v, d->it.id);
		if (res == DL_OK && x) {
			long at = x->it.at_ms;

			*x = *d;
			x->it.at_ms = at;
			x->st = 'D';
			v->dl_done++;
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
		if (!x && d->path[0]) erase(v, d->path);     /* cancelled while it ran */
		if (res == DL_WAIT) dl_nap(v, 3000);
		if (res == DL_RETRY) {
			fails++;
			if (fails == 1) fprintf(stderr, "%s: a video download was cut off, trying again\n", v->o->tag);
			if (fails > 20 && net_online()) {        /* the server answers, this does not work */
				LOCK();
				if ((x = dl_find(v, d->it.id))) {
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
	char sc[20];
	dl_t *d;

	if (it->kind != VK_MOVIE && it->kind != VK_EPISODE) return;
	scope(v, sc, sizeof sc);
	LOCK();
	if ((d = dl_find(v, it->id)) && d->st != 'F') { UNLOCK(); return; }
	if (!d && (d = dl_push(v))) d->it = *it;
	if (d) {
		d->it.dl = 0;
		d->st = 'Q';
		d->orig = original;
		snprintf(d->scope, sizeof d->scope, "%s", sc);
		dl_save(v);
		dl_kick(v);
	}
	UNLOCK();
}

/* Its entry gone, and its files: by the thread writing them if that is under
 * way, else by the worker - a large file takes a while to go on exFAT. */
static bool dl_remove(vsrv *v, const char *id, bool here)
{
	char path[420] = "";
	bool found = false, running = false;
	vjob *j;
	dl_t *d;

	LOCK();
	if ((d = dl_find(v, id)) && (d->st == 'D') == here) {
		found = true;
		snprintf(path, sizeof path, "%s", d->path);
		dl_drop(v, d);
		running = !strcmp(v->dl_id, id);
		if (running) v->dl_stop = 1;
	}
	UNLOCK();
	if (path[0] && !running && (j = job(VJ_ERASE, NULL))) {
		snprintf(j->path, sizeof j->path, "%s", path);
		push(v, j);
	}
	return found;
}

void vsrv_dl_cancel(vsrv *v, const vid_item *it) { dl_remove(v, it->id, false); }
bool vsrv_del(vsrv *v, const vid_item *it) { return dl_remove(v, it->id, true); }

const char *vsrv_dl_why(vsrv *v, const vid_item *it)
{
	dl_t *d;

	LOCK();
	d = dl_find(v, it->id);
	snprintf(v->dl_why_ui, sizeof v->dl_why_ui, "%s", d && d->st == 'F' ? d->why : "");
	UNLOCK();
	return v->dl_why_ui;
}

bool vsrv_dl_status(vsrv *v, char *out, size_t n)
{
	int i, left = 0, pct;
	char part[1000];
	long long size;
	bool wait;

	LOCK();
	for (i = 0; i < v->ndl; i++) left += v->dl[i].st == 'Q';
	pct = v->dl_pct;
	size = v->dl_size;
	snprintf(part, sizeof part, "%s", v->dl_id[0] ? v->dl_part : "");
	wait = v->dl_wait_net || !v->dl_id[0];
	i = v->dl_done;
	UNLOCK();
	if (!left) { out[0] = '\0'; return false; }
	if (part[0]) pct = size > 0 ? (int)(size_of(part) * 100 / size) : 0;
	if (wait) snprintf(out, n, "%d of %d, waiting", i + 1, i + left);
	else snprintf(out, n, "%d of %d, %d%%", i + 1, i + left, pct);
	return true;
}

bool vsrv_owns_file(vsrv *v, const char *path, vid_item *out)
{
	size_t c = strlen(v->card);
	bool found = false;
	int i;

	if (strncmp(path, v->card, c) || path[c] != '/') return false;
	LOCK();
	for (i = 0; i < v->ndl && !found; i++)
		if (v->dl[i].st == 'D' && !strcmp(v->dl[i].path, path + c + 1)) {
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

void vsrv_tick(vsrv *v)
{
	unsigned now = now_ms();
	bool stale = false;
	vjob *j;
	int i;

	if (offline(v)) {
		LOCK(); if (v->dl_id[0]) v->dl_stop = 1; UNLOCK();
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
	stale = (stale || v->late) && !v->errand_out;
	UNLOCK();
	if (!stale || !net_online() || !(j = job(VJ_ERRANDS, NULL))) return;
	LOCK(); v->errand_out = true; UNLOCK();
	push(v, j);
}

vsrv *vsrv_new(const vsrv_ops *ops, const char *card, const char *shared)
{
	vsrv *v = calloc(1, sizeof *v);
	pthread_condattr_t ca;
	char p[760];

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
	live_load(v);
	late_file(v, p, sizeof p);
	v->late = access(p, F_OK) == 0;
	return v;
}

#endif
