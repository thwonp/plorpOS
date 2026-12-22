/* SPDX-License-Identifier: MIT */
/* Download Original, and the way out, through the servers' core (src/vidsrv.c)
 * with a made-up backend: what is asked about an item, then the file itself from a server of
 * our own on this machine. That half needs curl and a network up. */
#include <arpa/inet.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "../src/net.h"
#include "../src/plex.h"
#include "../src/vidsrv.h"

static int fails, runs;
#define OK(c, ...) do { runs++; if (!(c)) { fails++; printf("  !! %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

/* Never, so that a download is seen to take no notice of it; and a device
 * whose limit is 720 lines. */
static vid_caps_t DEV = { 640, 480, 1500, 720, 480, 8000, 3000 }, ANY = { 640, 480, 1500, VN_NO_LIMIT, VN_NO_LIMIT, 8000, 3000 };
static vid_caps_t ALWAYS = { 640, 480, 1500, 0, 0, 8000, 3000 };
static const vid_caps_t *g_caps = &ALWAYS;
const vid_caps_t *vid_caps(void) { return g_caps; }
const vid_caps_t *vid_caps_device(void) { return &DEV; }

static const char BODY[] = "the file, byte for byte";
static int g_port;
static volatile int g_converted;
static bool g_allowed = true;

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
	snprintf(m->container, sizeof m->container, "%s", !strcmp(id, "wmv") ? "asf" : "mkv");
	snprintf(m->vcodec, sizeof m->vcodec, "%s", !strcmp(id, "wmv") ? "wmv3" : "h264");
	m->w = !strcmp(id, "big") ? 1920 : 1280;
	m->h = !strcmp(id, "big") ? 1080 : 720;
	m->depth = 8; m->fps = 24; m->parts = 1; m->dur_ms = 60000;
	m->size = sizeof BODY - 1;
	return 200;
}

static bool file_url(const char *id, const vp_media *m, char *url, size_t n)
{
	(void)m;
	snprintf(url, n, "http://127.0.0.1:%d/%s", g_port, id);
	return true;
}

static int open_conv(const char *id, const vp_media *m, int mi, const vid_caps_t *c, const char *sub, vsrv_sess *s, char *url,
                     size_t n, char *why, size_t wn)
{
	(void)id; (void)m; (void)mi; (void)c; (void)sub; (void)s; (void)url; (void)n;
	g_converted++;
	snprintf(why, wn, "converting");
	return 403;
}

/* A server that takes its time: the launcher does not wait for it. */
static int report(const vsrv_report *r) { (void)r; sleep(6); return 0; }

static const vsrv_ops OPS = {
	.name = "Fake", .tag = "fake", .dir = "fake", .muse = plex_src, .ready = yes, .identity = ident, .poster_cb = poster_cb,
	.item = item, .poster = poster, .file = file_url, .slow = no, .open = open_conv, .hdr = hdr, .no_answer = quiet, .downloads = allowed, .report = report,
};

static pid_t serve(void)
{
	struct sockaddr_in a = { .sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK) };
	socklen_t l = sizeof a;
	int s = socket(AF_INET, SOCK_STREAM, 0);
	pid_t p;

	if (s < 0 || bind(s, (void *)&a, sizeof a) || listen(s, 4) || getsockname(s, (void *)&a, &l)) return -1;
	g_port = ntohs(a.sin_port);
	if ((p = fork())) { close(s); return p; }
	for (;;) {
		char b[2048];
		int c = accept(s, NULL, NULL);

		if (c < 0) _exit(0);
		if (read(c, b, sizeof b) > 0)
			dprintf(c, "HTTP/1.1 200 OK\r\nContent-Length: %zu\r\nConnection: close\r\n\r\n%s", sizeof BODY - 1, BODY);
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

int main(void)
{
	char dir[] = "/tmp/vidsrv-XXXXXX", sh[64], cmd[80];
	vid_item w = { .kind = VK_MOVIE, .id = "wmv" };
	pid_t srv = serve();
	vsrv *v;

	if (srv < 0 || !mkdtemp(dir)) { printf("vidsrv-check: could not start\n"); return 1; }
	snprintf(sh, sizeof sh, "%s/shared", dir);
	mkdir(sh, 0755);
	plex_init(dir, sh);
	v = vsrv_new(&OPS, dir, sh);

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
	if (net_online()) {
		OK(fetched(v, "small", true) == 1 && same(dir, "Videos/Movies/Film small.mkv"), "the original");
		OK(fetched(v, "big", true) == 1 && same(dir, "Videos/Movies/Film big.mkv"), "the original, over the limits");
		OK(!g_converted, "no conversion was asked for");
		OK(fetched(v, "wmv", true) == -1 && strstr(vsrv_dl_why(v, &w), "converted"), "given up, and why: %s", vsrv_dl_why(v, &w));
		OK(!g_converted, "nor behind the user's back");
		OK(fetched(v, "conv", false) == -2 && g_converted == 1, "for this device: converted");
	} else printf("  (no network or curl: the downloads themselves are not checked)\n");

	{
		vid_item a = { .kind = VK_MOVIE, .id = "seen" }, b = { .kind = VK_MOVIE, .id = "half" };
		vid_play p = { .session = "s" };
		char late[200], line[300], all[900] = "";
		struct timespec t0, t1;
		FILE *f;

		vsrv_stopped(v, &a, &p, 60000, 60000, true);
		vsrv_stopped(v, &b, &p, 30000, 60000, false);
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
	kill(srv, SIGTERM);
	waitpid(srv, NULL, 0);
	snprintf(cmd, sizeof cmd, "rm -rf %s", dir);
	if (system(cmd)) { }
	if (fails) { printf("vidsrv-check: %d of %d FAILED\n", fails, runs); return 1; }
	printf("vidsrv-check: %d cases\n", runs);
	return 0;
}
