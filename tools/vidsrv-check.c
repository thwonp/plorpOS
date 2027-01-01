/* SPDX-License-Identifier: MIT */
/* Download Original, and the way out, through the servers' core (src/vidsrv.c)
 * with made-up backends and a server of our own on this machine: what is asked
 * about an item, the files themselves, two sources and several servers sharing
 * one card, and above all that no file of the user's changes. Needs curl. */
#include <arpa/inet.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <glob.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <utime.h>

#include "../src/net.h"
#include "../src/plex.h"
#include "../src/vidsrv.h"

static int fails, runs;
#define OK(c, ...) do { runs++; if (!(c)) { fails++; printf("  !! %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

/* Never, so that a download is seen to take no notice of it; and a device
 * whose limit is 720 lines. */
static vid_caps_t DEV = { 640, 480, 1500, 720, 480, 8000, 3000, 0, 0, 0, 0, 0, 0 }, ANY = { 640, 480, 1500, VN_NO_LIMIT, VN_NO_LIMIT, 8000, 3000, 0, 0, 0, 0, 0, 0 };
static vid_caps_t ALWAYS = { 640, 480, 1500, 0, 0, 8000, 3000, 0, 0, 0, 0, 0, 0 };
static const vid_caps_t *g_caps = &ALWAYS;
const vid_caps_t *vid_caps(void) { return g_caps; }
const vid_caps_t *vid_caps_beside(void) { return g_caps; }
const vid_caps_t *vid_caps_device(void) { return &DEV; }

static const char BODY[] = "the file, byte for byte";
static int g_port;
static volatile int g_converted;
static char g_asked[80];               /* the tracks the last conversion was asked for with */
static bool g_allowed = true;
static volatile bool g_net = true;
bool vsrv_check_online(void) { return g_net; }

/* The last look before a file gets its name has passed: is one of the user's
 * put there just now? And a file system without the kernel's own check. */
static char g_plant[400];
static bool g_old_fs;

int vsrv_check_rename(const char *from, const char *to)
{
	FILE *f = g_plant[0] && !strcmp(to, g_plant) ? fopen(to, "w") : NULL;

	if (f) { fputs("just put there", f); fclose(f); g_plant[0] = '\0'; }
	if (g_old_fs) { errno = EINVAL; return -1; }
	return renameat2(AT_FDCWD, from, AT_FDCWD, to, RENAME_NOREPLACE);
}

/* atomic.c's, for a card: here it would wait for all this computer is writing. */
void sync(void) { }

/* The launcher's end, just as a film is in place and its journal goes. */
static char g_die[400];
int unlink(const char *p)
{
	const char *x = strrchr(p, '.');

	if (g_die[0] && x && !strcmp(x, ".idx") && access(g_die, F_OK) == 0) _exit(0);
	return unlinkat(AT_FDCWD, p, 0);
}

/* The card: what the check says it holds, less what the downloads wrote. Once
 * `g_eat_at` bytes are written another program takes all but `g_leave`. */
#define ROOM   (64LL << 20)
#define FILM   2000000                 /* "slow": the original, sent over about 2 s */
#define SEGS   10                      /* "hls": a conversion, a segment every 6 s of it */
#define SEG    100000
static char g_card[64];
static volatile long long g_size = 1LL << 40, g_eat_at, g_leave, g_least = 1LL << 40;
static struct { volatile int hits, ranged, from, seg[SEGS]; } *g_srv;      /* what the server was asked for */

static char film(long i) { return (char)(i * 31 + i / 251); }

static long long on_card(const char *dir)
{
	DIR *d = opendir(dir);
	struct dirent *e;
	struct stat st;
	long long n = 0;
	char p[1200];

	while (d && (e = readdir(d))) {
		if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
		snprintf(p, sizeof p, "%s/%s", dir, e->d_name);
		if (stat(p, &st) == 0) n += S_ISDIR(st.st_mode) ? on_card(p) : (long long)st.st_size;
	}
	if (d) closedir(d);
	return n;
}

long long vsrv_check_free(const char *card)
{
	char p[100];
	long long used, left;

	snprintf(p, sizeof p, "%s/Videos", card);
	used = on_card(p);
	if (g_eat_at && used >= g_eat_at) { g_size = used + g_leave; g_eat_at = 0; }
	left = g_size - used;
	if (left < g_least) g_least = left;
	return left;
}

/* A card with `n` bytes free now. */
static void card_has(long long n)
{
	g_eat_at = 0;
	g_size = 1LL << 40;
	g_size = n + ((1LL << 40) - vsrv_check_free(g_card));
	g_least = 1LL << 40;
}

/* ... and all but `leave` of them gone once `n` more are written. */
static void eaten(long long n, long long leave)
{
	g_leave = leave;
	g_eat_at = g_size - vsrv_check_free(g_card) + n;
}

/* "hlsm" is as on Plex: the tracks saved are the ones chosen and converted
 * with, whoever asks. */
static volatile int g_mixaud = 1, g_mixopen;

static bool yes(void) { return true; }
static bool no(void) { return false; }
static bool allowed(void) { return g_allowed; }
static void ident(char *o, size_t n) { snprintf(o, n, "me"); }
static int hdr(char *o, size_t n) { (void)o; (void)n; return 0; }
static void quiet(void) { }
static int poster(const char *t, const char *d) { (void)t; (void)d; return 404; }
static bool poster_cb(const char *t, const char *b) { (void)t; (void)b; return false; }

static int item(const char *id, vid_item *it, char *show, size_t sn, vp_media *m, int max, int *nm)
{
	memset(it, 0, sizeof *it);
	it->kind = VK_MOVIE;
	snprintf(it->id, sizeof it->id, "%s", id);
	snprintf(it->title, sizeof it->title, "Film %s", id);
	snprintf(show, sn, "%s", "");
	if (!strcmp(id, "gone")) return 404;
	memset(m, 0, sizeof *m);
	*nm = max ? 1 : 0;
	snprintf(m->id, sizeof m->id, "v%s", id);
	if (!strcmp(id, "pair") && max > 1) *nm = 2;
	snprintf(m->container, sizeof m->container, "%s", !strcmp(id, "wmv") ? "asf" : "mkv");
	snprintf(m->vcodec, sizeof m->vcodec, "%s", !strcmp(id, "wmv") ? "wmv3" : "h264");
	m->w = !strcmp(id, "big") || !strcmp(id, "pair") || !strcmp(id, "hls3") ? 1920 : 1280;
	m->h = m->w == 1920 ? 1080 : 720;
	m->depth = 8; m->fps = 24; m->parts = 1; m->dur_ms = 60000;
	if (!strncmp(id, "hls", 3) && id[3]) { /* "hls2": the next episode, its tracks in another order */
		static const char *const L[] = { "eng", "spa", "jpn" };

		for (m->naud = 0; m->naud < 3; m->naud++) {
			vp_sub *a = &m->aud[m->naud];

			snprintf(a->id, sizeof a->id, "%d", m->naud + 1);
			snprintf(a->lang, sizeof a->lang, "%s", L[id[3] == '2' ? 2 - m->naud : m->naud]);
			snprintf(a->label, sizeof a->label, "Sound %s", L[id[3] == '2' ? 2 - m->naud : m->naud]);
			a->chosen = m->naud == (id[3] == 'm' ? g_mixaud - 1 : 0);
			m->sub[m->naud] = *a;
		}
		m->nsub = 3;
	}
	if (*nm == 2) { m[1] = m[0]; m[1].w = 1280; m[1].h = 720; strcpy(m[1].id, "vsmall"); }
	m->size = !strcmp(id, "slow") ? FILM : !strcmp(id, "nosize") ? 0 : (long long)sizeof BODY - 1;
	return 200;
}

static bool file_url(const char *id, const vp_media *m, char *url, size_t n)
{
	(void)m;
	snprintf(url, n, "http://127.0.0.1:%d/%s", g_port, id);
	return true;
}

/* As Plex: the tracks picked are to be saved first. */
static char g_saved[80];
static int g_save = 200;

static int choose(const vp_media *m, const char *sub)
{
	snprintf(g_saved, sizeof g_saved, "a%s s%s", m->ask_aud, sub ? sub : "?");
	return g_save;
}

static int open_conv(const char *id, const vp_media *m, int mi, const vid_caps_t *c, const char *sub, vsrv_sess *s, char *url,
                     size_t n, char *why, size_t wn)
{
	(void)mi; (void)c; (void)s;
	snprintf(g_asked, sizeof g_asked, "a%s s%s", m->ask_aud, sub ? sub : "?");
	if (!strcmp(id, "hlsm")) { g_mixopen++; snprintf(url, n, "http://127.0.0.1:%d/m%d/hls.m3u8", g_port, g_mixaud); return 200; }
	if (!strncmp(id, "hls", 3)) { snprintf(url, n, "http://127.0.0.1:%d/hls.m3u8", g_port); return 200; }
	g_converted++;
	snprintf(why, wn, "converting");
	return 403;
}

/* A server that takes its time: the launcher does not wait for it. */
static int report(const vsrv_report *r) { (void)r; sleep(6); return 0; }

static const vsrv_ops OPS = {
	.name = "Fake", .tag = "fake", .dir = "fake", .muse = plex_src, .ready = yes, .identity = ident, .poster_cb = poster_cb, .burns = true, .choose = choose,
	.item = item, .poster = poster, .file = file_url, .slow = no, .open = open_conv, .hdr = hdr, .no_answer = quiet, .downloads = allowed, .report = report,
};

static char byte_of(const char *who, const char *id, long i)
{
	unsigned h = 7;

	for (; *who; who++) h = h * 31 + (unsigned char)*who;
	for (; *id; id++) h = h * 31 + (unsigned char)*id;
	return (char)(film(i) ^ (char)(h ^ h >> 8));
}

static void answer(int c, const char *q)
{
	const char *r = strcasestr(q, "\r\nRange: bytes=");
	long from = r ? atol(r + 15) : 0;
	char b[20000], who[16], id[16], how[16];
	long size;
	int k;

	/* /f/<who>/<id>/<size>/<how>: a file no other server has the like of. */
	if (sscanf(q, "GET /f/%15[^/]/%15[^/]/%ld/%15[a-z] ", who, id, &size, how) == 4) {
		long at = from, end = !strcmp(how, "cut") && size > 100000 ? 100000 : size;

		if (from) { g_srv->ranged++; g_srv->from = (int)from; }
		if (!strcmp(how, "none")) { dprintf(c, "HTTP/1.1 404 No\r\nContent-Length: 0\r\nConnection: close\r\n\r\n"); return; }
		if (from) dprintf(c, "HTTP/1.1 206 Partial\r\nContent-Range: bytes %ld-%ld/%ld\r\n", from, size - 1, size);
		else dprintf(c, "HTTP/1.1 200 OK\r\n");
		dprintf(c, "Content-Length: %ld\r\nConnection: close\r\n\r\n", size - from);
		while (at < end) {
			for (k = 0; k < (int)sizeof b && at < end; k++) b[k] = byte_of(who, id, at++);
			if (write(c, b, (size_t)k) != k) return;
			if (strcmp(how, "fast")) usleep(20 * 1000);
		}
	} else if (!strncmp(q, "POST /echo ", 11)) {
		const char *body = strstr(q, "\r\n\r\n");

		body = body ? body + 4 : "";
		dprintf(c, "HTTP/1.1 200 OK\r\nContent-Length: %zu\r\nConnection: close\r\n\r\n%s", strlen(body), body);
	} else if (!strncmp(q, "GET /slow ", 10) || !strncmp(q, "GET /nosize ", 12)) {
		g_srv->hits++;
		g_srv->ranged += from > 0;
		if (from) dprintf(c, "HTTP/1.1 206 Partial\r\nContent-Range: bytes %ld-%d/%d\r\n", from, FILM - 1, FILM);
		else dprintf(c, "HTTP/1.1 200 OK\r\n");
		dprintf(c, "Content-Length: %ld\r\nConnection: close\r\n\r\n", FILM - from);
		while (from < FILM) {
			for (k = 0; k < (int)sizeof b && from < FILM; k++) b[k] = film(from++);
			if (write(c, b, (size_t)k) != k) return;
			usleep(20 * 1000);
		}
	} else if (!strncmp(q, "GET /hls.m3u8 ", 14) || (sscanf(q, "GET /m%d/%15[a-z]", &k, id) == 2 && !strcmp(id, "hls"))) {
		char t[1000] = "#EXTM3U\n#EXT-X-TARGETDURATION:6\n";

		for (k = 0; k < SEGS; k++) sprintf(t + strlen(t), "#EXTINF:6.0,\n%d.ts\n", k);
		strcat(t, "#EXT-X-ENDLIST\n");
		dprintf(c, "HTTP/1.1 200 OK\r\nContent-Length: %zu\r\nConnection: close\r\n\r\n%s", strlen(t), t);
	} else if (sscanf(q, "GET /m%ld/%d.ts ", &size, &k) == 2 && k >= 0 && k < SEGS) {      /* the sound, in every byte */
		g_srv->seg[k]++;
		usleep(150 * 1000);
		dprintf(c, "HTTP/1.1 200 OK\r\nContent-Length: %d\r\nConnection: close\r\n\r\n", SEG);
		memset(b, (int)size * 16 + k, sizeof b);
		for (k = 0; k < SEG; k += (int)sizeof b) if (write(c, b, sizeof b) < 0) return;
	} else if (sscanf(q, "GET /%d.ts ", &k) == 1 && k >= 0 && k < SEGS) {
		g_srv->seg[k]++;
		dprintf(c, "HTTP/1.1 200 OK\r\nContent-Length: %d\r\nConnection: close\r\n\r\n", SEG);
		memset(b, 'a' + k, sizeof b);
		for (k = 0; k < SEG; k += (int)sizeof b) if (write(c, b, sizeof b) < 0) return;
	} else
		dprintf(c, "HTTP/1.1 200 OK\r\nContent-Length: %zu\r\nConnection: close\r\n\r\n%s", sizeof BODY - 1, BODY);
}

static pid_t serve(void)
{
	struct sockaddr_in a = { .sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK) };
	socklen_t l = sizeof a;
	int s = socket(AF_INET, SOCK_STREAM, 0);
	pid_t p;

	if (s < 0 || bind(s, (void *)&a, sizeof a) || listen(s, 16) || getsockname(s, (void *)&a, &l)) return -1;
	g_port = ntohs(a.sin_port);
	signal(SIGPIPE, SIG_IGN);
	g_srv = mmap(NULL, sizeof *g_srv, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
	if (g_srv == MAP_FAILED) return -1;
	if ((p = fork())) { close(s); return p; }
	prctl(PR_SET_PDEATHSIG, SIGKILL);
	signal(SIGCHLD, SIG_IGN);
	for (;;) {
		char b[2048];
		int c = accept(s, NULL, NULL);

		if (c < 0) _exit(0);
		ssize_t r = read(c, b, sizeof b - 1);

		if (r > 0 && !fork()) { b[r] = '\0'; answer(c, b); _exit(0); }
		close(c);
	}
}

static vid_orig ask(vsrv *v, const char *id)
{
	vid_item it = { .kind = VK_MOVIE };
	vid_orig r;

	snprintf(it.id, sizeof it.id, "%s", id);
	vsrv_dl_ask(v, &it);
	for (int i = 0; !(r = vsrv_dl_poll(v)) && i < 1000; i++) usleep(5000);
	return r;
}

/* The row of a download in its list, once it is over: 1, -1 or -2. */
static int fetched(vsrv *v, const char *id, bool orig)
{
	vid_item it = { .kind = VK_MOVIE };
	const vid_item *r;
	unsigned g;
	int n;

	snprintf(it.id, sizeof it.id, "%s", id);
	vsrv_dl_add(v, &it, orig);
	for (int i = 0; i < 1000; i++) {
		vsrv_ask(v, VL_DOWNLOADS, NULL, false);
		vsrv_poll(v, &r, &n, &g);
		for (int k = 0; k < n; k++) if (!strcmp(r[k].id, id) && r[k].dl != 2) return r[k].dl;
		usleep(10000);
	}
	return 0;
}

static bool same(const char *dir, const char *rel)
{
	char p[300], b[64] = "";
	FILE *f;

	snprintf(p, sizeof p, "%s/%s", dir, rel);
	if (!(f = fopen(p, "r"))) return false;
	b[fread(b, 1, sizeof b - 1, f)] = '\0';
	fclose(f);
	return !strcmp(b, BODY);
}

/* The size of a file on the check's card, -1 without one; *good: every byte is
 * the one the server has there. */
static long whole(const char *rel, bool hls, bool *good)
{
	char p[300];
	long i = 0;
	int c;
	FILE *f;

	*good = true;
	snprintf(p, sizeof p, "%s/%s", g_card, rel);
	if (!(f = fopen(p, "r"))) return -1;
	for (; (c = getc(f)) != EOF; i++) *good &= (char)c == (hls ? (char)('a' + i / SEG) : film(i));
	fclose(f);
	return i;
}

/* The part there is, under the card, of the source `tag`. */
static const char *part_of(const char *tag)
{
	static char p[300];
	struct dirent *e;
	DIR *d;

	snprintf(p, sizeof p, "%s/Videos/.parts", g_card);
	if (!(d = opendir(p))) return "none";
	strcpy(p, "none");
	while ((e = readdir(d))) {
		const char *x = strstr(e->d_name, ".part");

		if (x && !x[5] && !strncmp(e->d_name, tag, strlen(tag)) && strlen(e->d_name) == strlen(tag) + 16 + 5) snprintf(p, sizeof p, "Videos/.parts/%.200s", e->d_name);
	}
	closedir(d);
	return p;
}

/* 64 MB stay free on the card, whatever else writes to it (plorpos-b94k.6). */
static void full_card(vsrv *v)
{
	static const char NOROOM[] = "Not enough space on the card";
	vid_item s = { .kind = VK_MOVIE, .id = "slow" }, h = { .kind = VK_MOVIE, .id = "hls" };
	vid_item z = { .kind = VK_MOVIE, .id = "nosize" }, a = { .kind = VK_MOVIE, .id = "again" };
	bool good;
	long n;
	int i;

	vsrv_dl_cancel(v, &(vid_item){ .id = "wmv" });
	vsrv_dl_cancel(v, &(vid_item){ .id = "conv" });
	g_srv->ranged = 0;
	for (i = 0; i < 200 && strcmp(part_of("fake-"), "none"); i++) usleep(10000);
	card_has(ROOM + FILM - 1000);
	OK(fetched(v, "slow", true) == -1 && !strcmp(vsrv_dl_why(v, &s), NOROOM), "no room for it: %s", vsrv_dl_why(v, &s));
	OK(!g_srv->hits && whole(part_of("fake-"), false, &good) <= 0, "refused before it starts");

	card_has(ROOM + FILM + 1000000);
	eaten(500000, ROOM + 300000);
	OK(fetched(v, "slow", true) == -1 && !strcmp(vsrv_dl_why(v, &s), NOROOM), "the room went: %s", vsrv_dl_why(v, &s));
	n = whole(part_of("fake-"), false, &good);
	OK(n >= 500000 && n < FILM && good, "what came is kept: %ld", n);
	vsrv_check_free(g_card);
	OK(g_least >= ROOM, "an original left %lld KB free", g_least >> 10);

	card_has(ROOM + FILM - n + 100000);
	OK(fetched(v, "slow", true) == 1 && !vsrv_dl_why(v, &s)[0], "room again: %s", vsrv_dl_why(v, &s));
	OK(g_srv->hits == 2 && g_srv->ranged == 1, "only the rest was asked for: %d %d", g_srv->hits, g_srv->ranged);
	OK(whole("Videos/Movies/Film slow.mkv", false, &good) == FILM && good, "and it is whole");
	vsrv_check_free(g_card);
	OK(g_least >= ROOM, "a resumed one left %lld KB free", g_least >> 10);

	card_has(ROOM + (16 << 20));                    /* a server that does not say how large it is */
	eaten(500000, ROOM + 1000000);
	OK(fetched(v, "nosize", true) == -1 && !strcmp(vsrv_dl_why(v, &z), NOROOM), "size not known: %s", vsrv_dl_why(v, &z));
	vsrv_check_free(g_card);
	OK(g_least >= ROOM, "one of unknown size left %lld KB free", g_least >> 10);

	vsrv_dl_cancel(v, &z);
	for (i = 0; i < 200 && strcmp(part_of("fake-"), "none"); i++) usleep(10000);
	card_has(ROOM + 1000000);
	OK(fetched(v, "hls", false) == -2 && !strcmp(vsrv_dl_why(v, &h), NOROOM), "no room to convert: %s", vsrv_dl_why(v, &h));
	OK(!g_srv->seg[0], "nothing was converted for it");

	card_has(ROOM + (16 << 20));
	eaten(6 * SEG, ROOM + SEG / 2);
	OK(fetched(v, "hls", false) == -2 && !strcmp(vsrv_dl_why(v, &h), NOROOM), "the room went: %s", vsrv_dl_why(v, &h));
	n = whole(part_of("fake-"), true, &good);
	OK(n == 6 * SEG && good, "six segments are kept: %ld", n);
	vsrv_check_free(g_card);
	OK(g_least >= ROOM, "a conversion left %lld KB free", g_least >> 10);

	card_has(ROOM + (16 << 20));
	OK(fetched(v, "hls", false) == 1 && !vsrv_dl_why(v, &h)[0], "room again: %s", vsrv_dl_why(v, &h));
	for (i = 0; i < 4 && g_srv->seg[i] == 1; i++) {}
	OK(i == 4, "segment %d was asked for %d times", i, i < 4 ? g_srv->seg[i] : 1);
	OK(whole("Videos/Movies/Film hls.ts", true, &good) == SEGS * SEG && good, "and it is whole");

	card_has(1LL << 39);                            /* Try Again: the same reason, then none */
	g_allowed = false;
	for (i = 0; i < 2; i++)
		OK(fetched(v, "again", true) == -1 && strstr(vsrv_dl_why(v, &a), "not allow"), "try %d: %s", i, vsrv_dl_why(v, &a));
	g_allowed = true;
	OK(fetched(v, "again", true) == 1 && !vsrv_dl_why(v, &a)[0], "Try Again: %s", vsrv_dl_why(v, &a));
	OK(same(g_card, "Videos/Movies/Film again.mkv"), "and it is there");
}

/* What a conversion is asked for with. */
static bool g_refused;
static const char *asked(vsrv *v, const char *id, const vid_track *aud, const vid_track *sub)
{
	vid_item it = { .kind = VK_EPISODE };
	vid_play p;

	snprintf(it.id, sizeof it.id, "%s", id);
	g_asked[0] = '\0';
	vsrv_play_as(v, 0, &it, 0, aud, sub);
	for (int i = 0; !vsrv_play_poll(v, 0, &p) && i < 1000; i++) usleep(5000);
	g_refused = p.refused;
	return g_asked;
}

static void tracks(vsrv *v)
{
	vid_track a, u, gone = { .label = "Sound fre", .lang = "fre" }, old = { .id = "77" }, both = { .id = "2", .label = "Sound spa", .lang = "spa" };
	const vid_track *t;

	OK(!strcmp(asked(v, "hls1", NULL, NULL), "a s1"), "the server's choice: %s", g_asked);
	OK(vsrv_auds(v, 0, &t) == 3 && t[0].on && !t[1].on && !strcmp(t[1].lang, "spa"), "the sound to choose from");
	a = t[2];
	OK(vsrv_subs(v, 0, &t) == 4 && !t[0].on && t[1].on && !strcmp(t[0].lang, "off"), "the subtitles");
	u = t[0];
	OK(!strcmp(asked(v, "hls1", &a, &u), "a3 s"), "Japanese, none: %s", g_asked);
	OK(vsrv_auds(v, 0, &t) == 3 && t[2].on && !t[0].on, "and it says so");
	OK(!strcmp(asked(v, "hls1", &both, &both), "a2 s2"), "by id: %s", g_asked);
	a.id[0] = '\0';
	OK(!strcmp(asked(v, "hls2", &a, &u), "a1 s"), "the next episode, by name: %s", g_asked);
	a.label[0] = '\0';
	OK(!strcmp(asked(v, "hls2", &a, &a), "a1 s1"), "by language: %s", g_asked);
	OK(!strcmp(asked(v, "hls1", &gone, &gone), "a s1"), "none like it: the server's: %s", g_asked);
	OK(!strcmp(asked(v, "hls1", NULL, &old), "a s"), "an id that is gone: %s", g_asked);
	asked(v, "hls1", NULL, NULL);
	OK(!strcmp(g_saved, "a s?") && !g_refused, "nothing picked, nothing to save: %s", g_saved);
	asked(v, "hls1", &both, &u);
	OK(!strcmp(g_saved, "a2 s") && !g_refused, "picked: %s", g_saved);
	g_save = 403;
	OK(!strcmp(asked(v, "hls1", &both, &both), "a s1") && g_refused, "not saved: as the server has it: %s", g_asked);
	OK(vsrv_auds(v, 0, &t) == 3 && t[0].on && vsrv_subs(v, 0, &t) == 4 && t[1].on, "and it says so");
	g_save = 200;
	vsrv_play_cancel(v, 0);
}

/* ---- a converted download, and the tracks changed on the server (plorpos-b94k.44) ---- */

static int g_mixslow;                  /* ms the server takes to save them */
static int m_choose(const vp_media *m, const char *sub)
{
	(void)sub;
	usleep((unsigned)g_mixslow * 1000);
	if (m->ask_aud[0]) g_mixaud = atoi(m->ask_aud);
	return 200;
}
static int m_report(const vsrv_report *r) { (void)r; return 200; }
static int m_watched(const char *id, bool on) { (void)id; (void)on; return 200; }

static void m_play(vsrv *v, vid_item *it, const vid_track *aud, vid_play *p)
{
	vsrv_play_as(v, 0, it, 0, aud, NULL);
	for (int i = 0; !vsrv_play_poll(v, 0, p) && i < 2000; i++) usleep(5000);
}

/* The sound the copy on the card is in; 0: not whole, or in two of them. */
static int m_sound(void)
{
	char p[300];
	int c, aud = 0;
	long i = 0;
	FILE *f;

	snprintf(p, sizeof p, "%s/Videos/Movies/Film hlsm.ts", g_card);
	if (!(f = fopen(p, "r"))) return -1;
	for (; (c = getc(f)) != EOF; i++) {
		if (!i) aud = c / 16;
		if (c != aud * 16 + i / SEG) aud = 0;
	}
	fclose(f);
	return i == SEGS * SEG ? aud : 0;
}

/* The film's download begun, then held by a play of the same film. */
static void m_begin(vsrv *v, vid_item *it, vid_play *p)
{
	char o[80];
	int i;

	g_mixaud = 1;
	for (i = 0; i < SEGS; i++) g_srv->seg[i] = 0;
	vsrv_dl_add(v, it, false);
	for (i = 0; i < 2000 && !g_srv->seg[5]; i++) usleep(5000);
	m_play(v, it, NULL, p);
	usleep(500 * 1000);                             /* it lets go after its segment */
	OK(vsrv_dl_status(v, o, sizeof o) && g_srv->seg[5] == 1 && !g_srv->seg[9], "begun, not done");
}

static void m_end(vsrv *v)
{
	char o[80];

	for (int i = 0; i < 3000 && vsrv_dl_status(v, o, sizeof o); i++) usleep(5000);
}

static void m_again(vsrv *v, const vid_item *it)
{
	char p[300];

	snprintf(p, sizeof p, "%s/Videos/Movies/Film hlsm.ts", g_card);
	vsrv_del(v, it);
	for (int i = 0; i < 1000 && access(p, F_OK) == 0; i++) usleep(5000);
}

static void mixed(const char *dir, const char *sh)
{
	vsrv_ops ops = OPS;
	vid_item it = { .kind = VK_MOVIE, .id = "hlsm" };
	vid_track spa = { .id = "2", .label = "Sound spa", .lang = "spa" };
	vid_play p;
	vsrv *v;
	char idx[400], line[200], rest[600] = "";
	int n, a, b, c, d;
	FILE *f;

	ops.name = ops.tag = ops.dir = "mix";
	ops.choose = m_choose; ops.report = m_report; ops.watched = m_watched;
	v = vsrv_new(&ops, dir, sh);

	m_begin(v, &it, &p);                            /* watched, nothing changed: it goes on */
	vsrv_stopped(v, 0, &it, &p, 30000, 60000, false);
	m_end(v);
	OK(m_sound() == 1 && g_srv->seg[0] == 1 && g_srv->seg[3] == 1, "the rest only: sound %d", m_sound());
	m_again(v, &it);

	/* Other sound picked. The server takes its time to save it, longer than a
	 * waiting download sleeps: that one still opens nothing in between. */
	m_begin(v, &it, &p);
	n = g_mixopen;
	g_mixslow = 3500;
	vsrv_stopped(v, 0, &it, &p, 30000, 60000, false);
	usleep(50 * 1000);
	m_play(v, &it, &spa, &p);
	OK(g_mixopen == n + 1, "%d conversions opened for one change", g_mixopen - n);
	g_mixslow = 0;
	vsrv_stopped(v, 0, &it, &p, 30000, 60000, false);
	usleep(700 * 1000);                             /* the same, with nothing asked for yet */
	OK(g_mixopen == n + 1, "none right after a play");
	m_end(v);
	OK(m_sound() == 2, "one sound, the one picked: %d", m_sound());
	m_again(v, &it);

	/* A journal that names no tracks, and others saved since. */
	m_begin(v, &it, &p);
	snprintf(idx, sizeof idx, "%s/%s.idx", dir, part_of("mix-"));
	if ((f = fopen(idx, "r"))) {
		if (!fgets(line, sizeof line, f)) line[0] = '\0';
		rest[fread(rest, 1, sizeof rest - 1, f)] = '\0';
		fclose(f);
	}
	if (sscanf(line, "h %d %dx%d %d", &a, &b, &c, &d) == 4 && (f = fopen(idx, "w"))) {
		fprintf(f, "h %d %dx%d %d\n%s", a, b, c, d, rest);
		fclose(f);
	} else OK(false, "no journal: %s", idx);
	OK(rest[0] == '4', "it has a part to go on from: %s", rest);
	g_mixaud = 2;
	vsrv_stopped(v, 0, &it, &p, 30000, 60000, false);
	m_end(v);
	OK(m_sound() == 2, "an older part is not mixed: %d", m_sound());
	m_again(v, &it);
	vsrv_end(v);
}

/* ---- a play beside the full screen's (plorpos-b94k.48) ---- */

static char g_shut[200];               /* the conversions told to stop */
static int b_close(const char *sid)
{
	size_t n = strlen(g_shut);

	snprintf(g_shut + n, sizeof g_shut - n, "%s;", sid);
	return 200;
}
static int b_open(const char *id, const vp_media *m, int mi, const vid_caps_t *c, const char *sub, vsrv_sess *s, char *url,
                  size_t n, char *why, size_t wn)
{
	snprintf(s->sid, sizeof s->sid, "of-%s", id);
	return open_conv(id, m, mi, c, sub, s, url, n, why, wn);
}
static char g_told[400];
static int b_report(const vsrv_report *r)
{
	size_t n = strlen(g_told);

	if (r->what == VR_STOPPED) snprintf(g_told + n, sizeof g_told - n, "%s %ld %d;", r->id, r->at_ms, r->conv);
	return 200;
}
static int b_ready(vsrv *v, int pl, vid_play *p)
{
	int st = 0;

	for (int i = 0; !(st = vsrv_play_poll(v, pl, p)) && i < 1000; i++) usleep(5000);
	return st;
}

static bool b_direct(const char *id, const vp_media *m, const char *sid, char *url, size_t n) { (void)sid; return file_url(id, m, url, n); }

/* Over 720p, on a device that plays 1080p full screen: beside a game converted,
 * or asked about where the server cannot (plorpos-b94k.50). */
static void tall(const char *dir, const char *sh)
{
	static vid_caps_t fhd;
	const vid_caps_t dev = DEV, *was = g_caps;
	vid_item big = { .kind = VK_MOVIE, .id = "big" }, conv = { .kind = VK_MOVIE, .id = "hls3" }, pair = { .kind = VK_MOVIE, .id = "pair" },
	         small = { .kind = VK_MOVIE, .id = "small" }, wmv = { .kind = VK_MOVIE, .id = "wmv" };
	vsrv_ops ops = OPS;
	vid_play p;
	vsrv *v;
	int n;

	ops.name = ops.tag = ops.dir = "tall";
	ops.direct = b_direct;
	ops.open = b_open; ops.close = b_close; ops.report = b_report; ops.watched = m_watched; ops.choose = m_choose;
	v = vsrv_new(&ops, dir, sh);
	DEV.h264_h = 1080;
	fhd = DEV;
	for (int i = 0; i < 2; i++) {                   /* Convert Videos: When Needed, then Never */
		g_caps = i ? &ANY : &fhd;
		vsrv_play_ask(v, 0, &conv, 0, NULL);
		OK(b_ready(v, 0, &p) == 1 && !p.converted && !p.heavy, "full screen: as it is");
		vsrv_play_cancel(v, 0);
		vsrv_play_ask(v, 1, &conv, 0, NULL);
		OK(b_ready(v, 1, &p) == 1 && p.converted && !p.heavy, "beside: converted, nothing asked");
		n = g_converted;
		vsrv_play_ask(v, 1, &big, 7000, NULL);
		OK(b_ready(v, 1, &p) == 1 && !p.converted && p.heavy && g_converted == n + 1 && strstr(p.url, "/big") && p.start_ms == 7000,
		   "the server cannot: the original, asked about");
		n = g_converted;
		vsrv_play_ask(v, 1, &pair, 0, NULL);
		OK(b_ready(v, 1, &p) == 1 && !p.converted && !p.heavy && g_converted == n, "the smaller version");
		vsrv_play_ask(v, 1, &small, 0, NULL);
		OK(b_ready(v, 1, &p) == 1 && !p.converted && !p.heavy && g_converted == n, "720p: as it is");
	}
	g_caps = &ALWAYS;
	vsrv_play_ask(v, 1, &pair, 0, NULL);
	OK(b_ready(v, 1, &p) == 1 && !p.converted && !p.heavy, "Always, and it cannot: the smaller version");
	vsrv_play_ask(v, 1, &wmv, 0, NULL);
	OK(b_ready(v, 1, &p) == -1 && vsrv_play_why(v, 1)[0], "nothing the player opens: its reason");
	vsrv_play_cancel(v, 1);
	vsrv_end(v);
	DEV = dev;
	g_caps = was;
}

static void two(const char *dir, const char *sh)
{
	vsrv_ops ops = OPS;
	vid_item a = { .kind = VK_MOVIE, .id = "hls1" }, b = { .kind = VK_MOVIE, .id = "hls2" }, d = { .kind = VK_MOVIE, .id = "hlsm" },
	         bad = { .kind = VK_MOVIE, .id = "gone" };
	vid_track spa = { .id = "2" };
	const vid_track *t;
	vid_play p, q;
	char o[80];
	vsrv *v;
	int n;

	ops.name = ops.tag = ops.dir = "two";
	ops.open = b_open; ops.close = b_close; ops.report = b_report; ops.watched = m_watched; ops.choose = m_choose;
	v = vsrv_new(&ops, dir, sh);

	/* on there; another title and its subtitles are looked at here */
	vsrv_play_as(v, 1, &a, 0, &spa, NULL);
	OK(b_ready(v, 1, &p) == 1 && p.converted && !strcmp(p.session, "of-hls1"), "on beside");
	vsrv_play_ask(v, 0, &b, 0, NULL);
	OK(b_ready(v, 0, &q) == 1 && !strcmp(q.session, "of-hls2"), "another asked for");
	OK(vsrv_auds(v, 1, &t) == 3 && t[1].on && vsrv_auds(v, 0, &t) == 3 && t[0].on, "each its own tracks");
	vsrv_play_cancel(v, 0);
	vsrv_play_ask(v, 0, &bad, 0, NULL);
	OK(b_ready(v, 0, &q) == -1 && vsrv_play_why(v, 0)[0] && !vsrv_play_why(v, 1)[0], "a failure is its own");
	OK(vsrv_play_poll(v, 1, &p) == 1 && !strcmp(g_shut, "of-hls2;"), "only that one's conversion is stopped: %s", g_shut);

	/* a download waits for it, as for the full screen's */
	n = g_mixopen;
	vsrv_dl_add(v, &d, false);
	usleep(3000 * 1000);                            /* past the pause after the one cancelled */
	OK(vsrv_dl_status(v, o, sizeof o) && g_mixopen == n, "the download waits");

	/* it ends while another is asked for: that ask goes on */
	g_shut[0] = '\0';
	vsrv_play_ask(v, 0, &b, 0, NULL);
	vsrv_reported(v, 1, &a, &p, false, 20000, 60000);
	vsrv_stopped(v, 1, &a, &p, 21000, 60000, false);
	OK(b_ready(v, 0, &q) == 1 && !strcmp(q.session, "of-hls2"), "the ask is not lost");
	usleep(300 * 1000);
	OK(!strcmp(g_shut, "of-hls1;") && !strcmp(g_told, "hls1 21000 1;"), "stopped and told: %s %s", g_shut, g_told);
	usleep(2500 * 1000);
	OK(g_mixopen == n, "the download waits for the other now");

	/* both asked at once, the one beside given up before its answer */
	vsrv_play_cancel(v, 0);
	vsrv_play_ask(v, 1, &a, 0, NULL);
	vsrv_play_ask(v, 0, &b, 0, NULL);
	vsrv_play_cancel(v, 1);
	OK(b_ready(v, 0, &q) == 1 && !strcmp(q.session, "of-hls2") && vsrv_play_poll(v, 1, &p) == 0, "the other one comes");
	vsrv_stopped(v, 0, &b, &q, 10000, 60000, false);
	m_end(v);
	OK(m_sound() > 0 && g_mixopen == n + 1, "and then the download: %d", g_mixopen - n);
	m_again(v, &d);
	vsrv_end(v);
}

#include "vidsrv-check-card.h"

int main(void)
{
	char dir[] = "/tmp/vidsrv-XXXXXX", sh[64], cmd[80];
	vid_item w = { .kind = VK_MOVIE, .id = "wmv" };
	pid_t srv = serve();
	vsrv *v;

	if (!net_online()) { printf("vidsrv-check: SKIPPED, nothing was checked: no curl on this machine\n"); return 1; }
	if (srv < 0 || !mkdtemp(dir)) { printf("vidsrv-check: could not start\n"); return 1; }
	snprintf(sh, sizeof sh, "%s/shared", dir);
	mkdir(sh, 0755);
	snprintf(g_card, sizeof g_card, "%s", dir);
	plex_init(dir, sh);
	seasons(dir);
	power_cut(dir);                                 /* first: it forks */
	v = vsrv_new(&OPS, dir, sh);

	g_caps = &ALWAYS;
	for (int i = 0; i < 2; i++) {                   /* Convert Videos: Always, then Never */
		g_caps = i ? &ANY : &ALWAYS;
		OK(ask(v, "small") == VO_YES, "within the limits");
		OK(ask(v, "big") == VO_HEAVY, "over them");
		OK(ask(v, "wmv") == VO_NEVER, "nothing the player opens");
	}
	OK(ask(v, "gone") == VO_FAILED && vsrv_why(v)[0], "not there: %s", vsrv_why(v));
	g_allowed = false;
	OK(ask(v, "small") == VO_FAILED && strstr(vsrv_why(v), "not allow"), "forbidden: %s", vsrv_why(v));
	g_allowed = true;

	g_caps = &ALWAYS;
	{
		OK(fetched(v, "small", true) == 1 && same(dir, "Videos/Movies/Film small.mkv"), "the original");
		OK(fetched(v, "big", true) == 1 && same(dir, "Videos/Movies/Film big.mkv"), "the original, over the limits");
		OK(!g_converted, "no conversion was asked for");
		OK(fetched(v, "wmv", true) == -1 && strstr(vsrv_dl_why(v, &w), "converted"), "given up, and why: %s", vsrv_dl_why(v, &w));
		OK(!g_converted, "nor behind the user's back");
		OK(fetched(v, "conv", false) == -2 && g_converted == 1, "converted");
		full_card(v);
		tracks(v);
		mixed(dir, sh);
		g_mixaud = 1;
		two(dir, sh);
		tall(dir, sh);
	}

	{
		vid_item a = { .kind = VK_MOVIE, .id = "seen" }, b = { .kind = VK_MOVIE, .id = "half" };
		vid_play p = { .session = "s" };
		char late[200], line[300], all[900] = "";
		struct timespec t0, t1;
		FILE *f;

		vsrv_stopped(v, 0, &a, &p, 60000, 60000, true);
		vsrv_stopped(v, 0, &b, &p, 30000, 60000, false);
		clock_gettime(CLOCK_MONOTONIC, &t0);
		vsrv_end(v);
		clock_gettime(CLOCK_MONOTONIC, &t1);
		OK(t1.tv_sec - t0.tv_sec <= 2, "the way out took %ld s", (long)(t1.tv_sec - t0.tv_sec));
		snprintf(late, sizeof late, "%s/fake/video/late.tsv", sh);
		if ((f = fopen(late, "r"))) {
			while (fgets(line, sizeof line, f)) strncat(all, line, sizeof all - strlen(all) - 1);
			fclose(f);
		}
		OK(strstr(all, "\tseen\t") && strstr(all, "\thalf\t30000\t"), "both kept for later: %s", all);
	}
	g_caps = &ANY;
	users_card(dir);
	settings();
	kill(srv, SIGTERM);
	waitpid(srv, NULL, 0);
	snprintf(cmd, sizeof cmd, "rm -rf %s", dir);
	if (system(cmd)) { }
	if (fails) { printf("vidsrv-check: %d of %d FAILED\n", fails, runs); return 1; }
	printf("vidsrv-check: %d cases\n", runs);
	return 0;
}
