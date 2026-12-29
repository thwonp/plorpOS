/* SPDX-License-Identifier: MIT */
/* Can a browser get at the card without the PIN?
 *
 *     make check-hare
 *
 * check-xfer proves a path cannot climb out of a root. This proves the routes
 * that use it are actually behind the lock - which is a separate claim, and the
 * one that fails when somebody adds a convenient endpoint and forgets. Every
 * route is tried twice: once with no session at all, and once with a session,
 * so a route that is accidentally public shows up as a pass where a 401 was
 * wanted.
 *
 * Also here: the lockout, which is the entire reason a four-digit PIN is a lock
 * rather than a doorbell. Ten thousand guesses is seconds of scripting; five
 * tries and a wait is not.
 *
 * A real server on a real socket, against a real directory tree in /tmp.
 */
#include <dirent.h>
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/stat.h>

#include "../src/hare.h"
#include "../src/xfer.h"

static int failures;

#define CHECK(cond, ...)                                                      \
	do {                                                                      \
		if (!(cond)) {                                                        \
			printf("  FAIL: ");                                               \
			printf(__VA_ARGS__);                                              \
			printf("\n        at %s:%d: %s\n", __FILE__, __LINE__, #cond);    \
			failures++;                                                       \
		}                                                                     \
	} while (0)

static char g_root[128], g_card[160], g_roms[160], g_web[160], g_shared[160];
static char g_cookie[128];

/* ---- the server on its own thread ------------------------------------ */

static pthread_t    g_thread;
static volatile int g_stop;

static void *server_loop(void *u)
{
	(void)u;
	while (!g_stop) { hare_poll(); usleep(200); }
	return NULL;
}

static bool serve_up(void)
{
	g_stop = 0;
	if (!hare_start(g_roms, g_card, g_shared, g_web)) return false;
	pthread_create(&g_thread, NULL, server_loop, NULL);
	return true;
}

static void serve_down(void)
{
	if (g_thread) { g_stop = 1; pthread_join(g_thread, NULL); g_thread = 0; }
	hare_stop();
}

/* ---- an ordinary client ---------------------------------------------- */

static bool complete(const char *out, size_t got)
{
	const char *blank = strstr(out, "\r\n\r\n");
	const char *cl;
	long len;

	if (!blank) return false;
	cl = strstr(out, "Content-Length: ");
	if (!cl || cl > blank) return false;
	len = strtol(cl + 16, NULL, 10);
	return (size_t)(blank + 4 - out) + (size_t)len <= got;
}

/* One request, one answer. Returns the status, and copies the body out. */
static int req(const char *method, const char *path, const char *cookie,
               const void *body, size_t blen, char *outbody, size_t outn)
{
	struct sockaddr_in a;
	struct timeval tv = { 3, 0 };
	static char resp[2 << 20];     /* a big folder's listing, whole */
	char head[1024];
	size_t got = 0, sent = 0;
	int fd, n, status = 0;

	fd = socket(AF_INET, SOCK_STREAM, 0);
	memset(&a, 0, sizeof a);
	a.sin_family = AF_INET;
	a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	a.sin_port = htons((unsigned short)hare_port());
	if (connect(fd, (struct sockaddr *)&a, sizeof a) != 0) {
		printf("  FAIL: connect: %s\n", strerror(errno));
		failures++;
		close(fd);
		return -1;
	}
	setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
	setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);

	n = snprintf(head, sizeof head,
	             "%s %s HTTP/1.1\r\nHost: x\r\n%s%s%s"
	             "Content-Length: %zu\r\nConnection: close\r\n\r\n",
	             method, path,
	             cookie ? "Cookie: hare=" : "", cookie ? cookie : "",
	             cookie ? "\r\n" : "", blen);
	while (sent < (size_t)n) {
		ssize_t w = write(fd, head + sent, (size_t)n - sent);
		if (w <= 0) break;
		sent += (size_t)w;
	}
	sent = 0;
	while (sent < blen) {
		ssize_t w = write(fd, (const char *)body + sent, blen - sent);
		if (w <= 0) break;
		sent += (size_t)w;
	}
	while (got + 1 < sizeof resp) {
		ssize_t r = recv(fd, resp + got, sizeof resp - got - 1, 0);
		if (r <= 0) break;
		got += (size_t)r;
		resp[got] = '\0';
		if (complete(resp, got)) break;
	}
	resp[got] = '\0';
	close(fd);
	sscanf(resp, "HTTP/1.1 %d", &status);
	if (outbody) {
		const char *b = strstr(resp, "\r\n\r\n");
		snprintf(outbody, outn, "%s", b ? b + 4 : "");
	}
	/* Stash a session cookie if one was handed out. */
	{
		const char *sc = strstr(resp, "Set-Cookie: hare=");
		if (sc) {
			sc += 17;
			snprintf(g_cookie, sizeof g_cookie, "%.*s",
			         (int)strcspn(sc, ";\r\n"), sc);
		}
	}
	return status;
}

/* Is this JSON, structurally?
 *
 * The check used to look for substrings - strstr(body, "\"roms\"") - and
 * passed with flying colors over a reply that no parser would accept: a
 * hand-counted string literal had swallowed the opening bracket, so the
 * listing read "entries":{...},{...}] and the page died on it. A check that
 * looks for words in a document it never parses is checking that the words
 * are there, which is not the claim being made.
 *
 * Not a full parser: brackets and braces balanced, in order, ignoring
 * anything inside a string. That is enough to catch every way a hand-built
 * emitter goes wrong, which is by dropping or doubling a delimiter. */
static bool json_ok(const char *s)
{
	int depth = 0;
	bool instr = false;

	if (!s || *s != '{') return false;
	for (; *s; s++) {
		if (instr) {
			if (*s == '\\' && s[1]) s++;
			else if (*s == '"') instr = false;
			continue;
		}
		if (*s == '"') { instr = true; continue; }
		if (*s == '{' || *s == '[') depth++;
		else if (*s == '}' || *s == ']') { if (--depth < 0) return false; }
	}
	return depth == 0 && !instr;
}

/* An "entries" array, opened with a bracket rather than whatever else. */
static bool has_array(const char *s, const char *key)
{
	char pat[64];

	snprintf(pat, sizeof pat, "\"%s\":[", key);
	return strstr(s, pat) != NULL;
}

static int get(const char *path, const char *cookie)
{
	return req("GET", path, cookie, NULL, 0, NULL, 0);
}
static int post(const char *path, const char *cookie)
{
	return req("POST", path, cookie, NULL, 0, NULL, 0);
}

/* ---- a small tree to serve --------------------------------------------- */

static void mkfile(const char *path, const char *text)
{
	FILE *f = fopen(path, "wb");
	if (f) { fputs(text, f); fclose(f); }
}

static void build_tree(void)
{
	char p[256];

	snprintf(g_root, sizeof g_root, "/tmp/tortos-hare-%ld", (long)getpid());
	snprintf(g_card, sizeof g_card, "%s/card", g_root);
	snprintf(g_roms, sizeof g_roms, "%s/card/Roms", g_root);
	snprintf(g_web,  sizeof g_web,  "%s/web", g_root);
	snprintf(g_shared, sizeof g_shared, "%s/shared", g_root);

	mkdir(g_root, 0777);
	mkdir(g_card, 0777);
	mkdir(g_roms, 0777);
	mkdir(g_web, 0777);
	mkdir(g_shared, 0777);
	snprintf(p, sizeof p, "%s/.tortos", g_shared);      mkdir(p, 0777);
	snprintf(p, sizeof p, "%s/.tortos/NES", g_shared);  mkdir(p, 0777);
	snprintf(p, sizeof p, "%s/.tortos/NES/Contra.state", g_shared);
	mkfile(p, "STATEDATA");
	/* The launcher's own, in the same directory as the states. */
	snprintf(p, sizeof p, "%s/.tortos/cheevos.cfg", g_shared);
	mkfile(p, "1447\t6850\ts\n");
	snprintf(p, sizeof p, "%s/Bios", g_card);   mkdir(p, 0777);
	snprintf(p, sizeof p, "%s/Saves", g_card);  mkdir(p, 0777);
	snprintf(p, sizeof p, "%s/NES", g_roms);    mkdir(p, 0777);
	snprintf(p, sizeof p, "%s/NES/Contra.nes", g_roms); mkfile(p, "ROMDATA");
	snprintf(p, sizeof p, "%s/index.html", g_web);      mkfile(p, "<h1>hare</h1>");
	/* Outside every root, and the thing an escape would be aiming at. */
	snprintf(p, sizeof p, "%s/secret.txt", g_card);     mkfile(p, "TOPSECRET");
}

static void rmtree(const char *dir)
{
	DIR *d = opendir(dir);
	struct dirent *e;

	if (!d) return;
	while ((e = readdir(d))) {
		char full[512];
		struct stat st;

		if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
		snprintf(full, sizeof full, "%s/%s", dir, e->d_name);
		if (stat(full, &st) == 0 && S_ISDIR(st.st_mode)) rmtree(full);
		else remove(full);
	}
	closedir(d);
	rmdir(dir);
}

/* ---- Tidy names ------------------------------------------------------- */

static char g_before[8][512], g_moves[16][512];
static int g_nbefore, g_nmoves, g_nafter;

static void on_before(const char *abs) { snprintf(g_before[g_nbefore++ % 8], 512, "%s", abs); }

static void on_after(const hare_move *mv, int n)
{
	g_nafter++;
	g_nmoves = 0;
	for (int i = 0; i < n && i < 16; i++)
		snprintf(g_moves[g_nmoves++], 512, "%s > %s", strrchr(mv[i].from, '/') + 1, strrchr(mv[i].to, '/') + 1);
}

static void card_file(const char *rel, const char *text)
{
	char p[512];

	snprintf(p, sizeof p, "%s/%s", g_card, rel);
	for (char *s = p + strlen(g_card) + 1; (s = strchr(s, '/')); *s++ = '/') { *s = '\0'; mkdir(p, 0777); }
	mkfile(p, text);
}

/* The file at `rel` holds `text`. */
static bool card_has(const char *rel, const char *text)
{
	char p[512], got[64] = "";
	FILE *f;

	snprintf(p, sizeof p, "%s/%s", g_card, rel);
	if (!(f = fopen(p, "r"))) return false;
	got[fread(got, 1, sizeof got - 1, f)] = '\0';
	fclose(f);
	return !strcmp(got, text);
}

/* The POST for the plan in `body`, for the folder `p`. */
static int tidy_post(const char *p, const char *plan_body, char *body, size_t n)
{
	const char *s = strstr(plan_body, "\"plan\":\"");
	char q[512];

	snprintf(q, sizeof q, "/api/tidy?p=%s&plan=%.16s", p, s ? s + 8 : "");
	return req("POST", q, g_cookie, NULL, 0, body, n);
}

static void tidy_names(void)
{
	static const char *const NOT[] = {
		"music", "roms/NES", "music/Singles", "music/Plex", "music/Plex/A.Band.Here",
		"music/Jellyfin/A.Band.Here", "music/Playlists", "books/Sam.Author.Name",
		"books/Sam.Author.Name/The.Copied.Book",
	};
	char plan[8192], body[4096], p[512];
	struct stat st;
	size_t i;

	hare_set_before_change(on_before);
	hare_set_after_rename(on_after);
	card_file("Music/The.Band/The.Band.-.Big.Album.1991.FLAC/01..First.Song.mp3", "1");
	card_file("Music/The.Band/The.Band.-.Big.Album.1991.FLAC/01..First.Song.lrc", "words");
	card_file("Music/The.Band/The.Band.-.Big.Album.1991.FLAC/02.Same.Name.mp3", "2a");
	card_file("Music/The.Band/The.Band.-.Big.Album.1991.FLAC/02_same_name.mp3", "2b");
	card_file("Music/The.Band/The.Band.-.Big.Album.1991.FLAC/03.Taken.Name.mp3", "3a");
	card_file("Music/The.Band/The.Band.-.Big.Album.1991.FLAC/03 Taken Name.mp3", "3b");
	card_file("Music/The.Band/The.Band.-.Big.Album.1991.FLAC/some.other.file.txt", "t");
	card_file("Music/Singles/a.loose.song.mp3", "s");
	card_file("Music/Plex/A.Band.Here/An.Album.Here/a.b.song.mp3", "s");
	card_file("Music/Jellyfin/A.Band.Here/An.Album.Here/a.b.song.mp3", "s");
	card_file("Music/Playlists/x.m3u", "");
	card_file("Audiobooks/Sam.Author.Name/The.Copied.Book/part.one.here.mp3", "s");
	card_file("Audiobooks/Sam.Author.Name/The.Copied.Book/.abs", "li_1");
#define ALBUM "music/The.Band/The.Band.-.Big.Album.1991.FLAC"

	CHECK(get("/api/tidy?p=" ALBUM, NULL) == 401, "names were listed without the PIN");
	CHECK(post("/api/tidy?p=" ALBUM, NULL) == 401, "RENAMED WITHOUT THE PIN");
	for (i = 0; i < sizeof NOT / sizeof NOT[0]; i++) {
		snprintf(p, sizeof p, "/api/tidy?p=%s", NOT[i]);
		CHECK(get(p, g_cookie) == 403, "%s was offered", NOT[i]);
		CHECK(post(p, g_cookie) == 403, "%s was tidied", NOT[i]);
		snprintf(p, sizeof p, "/api/list?p=%s", NOT[i]);
		req("GET", p, g_cookie, NULL, 0, body, sizeof body);
		CHECK(!strstr(body, "\"tidy\":true"), "%s has the button", NOT[i]);
	}
	req("GET", "/api/list?p=" ALBUM, g_cookie, NULL, 0, body, sizeof body);
	CHECK(json_ok(body) && strstr(body, "\"tidy\":true"), "an album has no button: %s", body);

	CHECK(req("GET", "/api/tidy?p=" ALBUM, g_cookie, NULL, 0, plan, sizeof plan) == 200 && json_ok(plan),
	      "no list: %s", plan);
	CHECK(strstr(plan, "\"doing\":3") && strstr(plan, "\"to\":\"01 First Song.mp3\"") &&
	      strstr(plan, "\"to\":\"01 First Song.lrc\"") && strstr(plan, "\"to\":\"Big Album\",\"folder\":true"),
	      "the list is wrong: %s", plan);
	CHECK(strstr(plan, "two files would get this name") && strstr(plan, "already there"),
	      "what is skipped does not say why: %s", plan);
	CHECK(!strstr(plan, ".txt"), "a file that is no track is in the list: %s", plan);
	CHECK(card_has("Music/The.Band/The.Band.-.Big.Album.1991.FLAC/01..First.Song.mp3", "1") && !g_nafter,
	      "looking renamed something");

	/* The folder changes between the look and the go. */
	card_file("Music/The.Band/The.Band.-.Big.Album.1991.FLAC/04.New.One.mp3", "4");
	CHECK(tidy_post(ALBUM, plan, body, sizeof body) == 409, "a list that is out of date was done: %s", body);
	CHECK(card_has("Music/The.Band/The.Band.-.Big.Album.1991.FLAC/01..First.Song.mp3", "1") && !g_nafter &&
	      !g_nbefore, "an out of date list renamed something");

	req("GET", "/api/tidy?p=" ALBUM, g_cookie, NULL, 0, plan, sizeof plan);
	CHECK(tidy_post(ALBUM, plan, body, sizeof body) == 200 && json_ok(body) &&
	      strstr(body, "\"renamed\":4,\"of\":4,\"failed\":\"\",\"folder\":\"Big Album\""), "not done: %s", body);
	CHECK(card_has("Music/The.Band/Big Album/01 First Song.mp3", "1") &&
	      card_has("Music/The.Band/Big Album/01 First Song.lrc", "words") &&
	      card_has("Music/The.Band/Big Album/02.Same.Name.mp3", "2a") &&
	      card_has("Music/The.Band/Big Album/02_same_name.mp3", "2b") &&
	      card_has("Music/The.Band/Big Album/03.Taken.Name.mp3", "3a") &&
	      card_has("Music/The.Band/Big Album/03 Taken Name.mp3", "3b") &&
	      card_has("Music/The.Band/Big Album/04 New One.mp3", "4") &&
	      card_has("Music/The.Band/Big Album/some.other.file.txt", "t"), "A FILE IS NOT WHERE IT SHOULD BE");
	CHECK(g_nbefore == 1 && g_nafter == 1 && g_nmoves == 4 &&
	      !strcmp(g_moves[3], "The.Band.-.Big.Album.1991.FLAC > Big Album"),
	      "the launcher was told %d times of %d renames", g_nafter, g_nmoves);

	/* The card refuses the second rename: the artist's folder cannot be
	 * written, so the track is renamed and the album is not. */
	card_file("Music/Shut.Off.Band/Some.Fine.Album/01.One.Song.mp3", "1");
	snprintf(p, sizeof p, "%s/Music/Shut.Off.Band", g_card);
	if (geteuid() != 0) {
		chmod(p, 0555);
		req("GET", "/api/tidy?p=music/Shut.Off.Band/Some.Fine.Album", g_cookie, NULL, 0, plan, sizeof plan);
		CHECK(tidy_post("music/Shut.Off.Band/Some.Fine.Album", plan, body, sizeof body) == 200 &&
		      strstr(body, "\"renamed\":1,\"of\":2,\"failed\":\"Some.Fine.Album: "),
		      "a failure halfway was not told: %s", body);
		chmod(p, 0777);
		CHECK(card_has("Music/Shut.Off.Band/Some.Fine.Album/01 One Song.mp3", "1"), "the track is gone");
		CHECK(g_nafter == 2 && g_nmoves == 1, "the launcher was not told of what was done");
	}

	/* Rename never goes over something either, and tells the launcher. */
	CHECK(post("/api/rename?p=music/The.Band/Big%20Album/03.Taken.Name.mp3&to=03%20Taken%20Name.mp3",
	           g_cookie) == 409 && card_has("Music/The.Band/Big Album/03 Taken Name.mp3", "3b"),
	      "A RENAME WENT OVER ANOTHER FILE");
	g_nafter = 0;
	CHECK(post("/api/rename?p=music/The.Band/Big%20Album/03.Taken.Name.mp3&to=03%20TAKEN%20name.mp3",
	           g_cookie) == 409, "a rename made two names that differ in case alone");
	CHECK(post("/api/rename?p=music/The.Band&to=Band", g_cookie) == 200 && g_nafter == 1 &&
	      !strcmp(g_moves[0], "The.Band > Band"), "the launcher was not told of a rename");
	CHECK(post("/api/rename?p=roms/NES/Contra.nes&to=C.nes", g_cookie) == 200 &&
	      post("/api/rename?p=roms/NES/C.nes&to=Contra.nes", g_cookie) == 200 && g_nafter == 1,
	      "a game's rename was told as music");

	/* Too many to show is refused, not cut short. */
	for (i = 0; i <= HARE_TIDY_MAX; i++) {
		snprintf(p, sizeof p, "Music/Lots.Of.Them/%04zu.a.song.mp3", i);
		card_file(p, "");
	}
	CHECK(get("/api/tidy?p=music/Lots.Of.Them", g_cookie) == 413, "a folder over the most was listed");
	{
		static char big[512 * 1024];

		CHECK(req("GET", "/api/list?p=music/Lots.Of.Them", g_cookie, NULL, 0, big, sizeof big) == 200 &&
		      strstr(big, "\"dir\":false,\"size\":-1}"), "the card was asked for a thousand sizes");
	}

	snprintf(p, sizeof p, "rm -rf '%s/Music/'* '%s/Audiobooks/'*", g_card, g_card);
	if (system(p) != 0) { }
	snprintf(p, sizeof p, "%s/Music", g_card);
	CHECK(stat(p, &st) == 0, "the root went too");
	hare_set_before_change(NULL);
	hare_set_after_rename(NULL);
}

int main(void)
{
	char body[4096];
	char pin[8];

	build_tree();
	printf("hare: the routes, and who may use them\n");

	if (!serve_up()) {
		printf("  FAIL: the server did not start\n");
		rmtree(g_root);
		return 1;
	}
	snprintf(pin, sizeof pin, "%s", hare_pin());
	CHECK(strlen(pin) == 4, "the PIN is \"%s\", wanted four digits", pin);
	{
		int i, digits = 0;
		for (i = 0; pin[i]; i++) if (pin[i] >= '0' && pin[i] <= '9') digits++;
		CHECK(digits == 4, "the PIN is not four digits");
	}

	printf("  the page is reachable without a PIN, because it IS the prompt:\n");
	CHECK(get("/", NULL) == 200, "the page was not served");

	printf("  nothing else is:\n");
	{
		/* Every route, unauthenticated. A 401 each. This is the check that
		 * fails the day somebody adds an endpoint and forgets the session
		 * test - which is why it lists them rather than sampling. */
		CHECK(get("/api/list", NULL) == 401, "listing the roots needed no PIN");
		CHECK(get("/api/list?p=roms", NULL) == 401, "listing ROMs needed no PIN");
		CHECK(get("/api/file?p=roms/NES/Contra.nes", NULL) == 401,
		      "DOWNLOADING A ROM NEEDED NO PIN");
		CHECK(req("PUT", "/api/file?p=roms/NES/x.nes", NULL, "X", 1, NULL, 0) == 401,
		      "UPLOADING NEEDED NO PIN");
		CHECK(post("/api/delete?p=roms/NES/Contra.nes", NULL) == 401,
		      "DELETING NEEDED NO PIN");
		CHECK(post("/api/rename?p=roms/NES/Contra.nes&to=x", NULL) == 401,
		      "RENAMING NEEDED NO PIN");
		CHECK(post("/api/mkdir?p=roms/NES/sub", NULL) == 401,
		      "MAKING A FOLDER NEEDED NO PIN");
		/* And the file is still there. */
		{
			char p[256];
			struct stat st;
			snprintf(p, sizeof p, "%s/NES/Contra.nes", g_roms);
			CHECK(stat(p, &st) == 0, "an unauthenticated call deleted the ROM");
		}
	}

	printf("  a wrong PIN is refused, and a right one is not:\n");
	CHECK(req("POST", "/api/auth", NULL, "0000", 4, NULL, 0) == 401 ||
	      !strcmp(pin, "0000"), "a wrong PIN was accepted");
	g_cookie[0] = '\0';
	CHECK(req("POST", "/api/auth", NULL, pin, 4, NULL, 0) == 200,
	      "the right PIN was refused");
	CHECK(g_cookie[0] != '\0', "no session cookie came back");
	CHECK(strlen(g_cookie) == 32, "the session token is %zu chars, wanted 32",
	      strlen(g_cookie));

	printf("  a made-up cookie is not a session:\n");
	CHECK(get("/api/list", "00000000000000000000000000000000") == 401,
	      "a guessed token was accepted");
	CHECK(get("/api/list", "short") == 401, "a short token was accepted");

	printf("  with a session, the routes work:\n");
	{
		CHECK(req("GET", "/api/list", g_cookie, NULL, 0, body, sizeof body) == 200,
		      "listing the roots failed");
		CHECK(json_ok(body), "the roots listing is not valid JSON: %s", body);
		CHECK(has_array(body, "entries"),
		      "entries is not an array: %s", body);
		CHECK(strstr(body, "\"roms\"") && strstr(body, "\"bios\"") &&
		      strstr(body, "\"saves\""), "the roots listing is wrong: %s", body);

		CHECK(req("GET", "/api/list?p=roms/NES", g_cookie, NULL, 0,
		          body, sizeof body) == 200, "listing NES failed");
		CHECK(json_ok(body), "the NES listing is not valid JSON: %s", body);
		CHECK(has_array(body, "entries"), "entries is not an array: %s", body);
		CHECK(strstr(body, "Contra.nes") != NULL,
		      "the ROM is missing from the listing: %s", body);

		/* A name with the characters JSON cares about, which is the other way
		 * a hand-built emitter breaks: unescaped, the reply stops parsing. */
		{
			char p[512];
			snprintf(p, sizeof p, "%s/NES/quote\"back\\slash.nes", g_roms);
			mkfile(p, "X");
			CHECK(req("GET", "/api/list?p=roms/NES", g_cookie, NULL, 0,
			          body, sizeof body) == 200, "listing after odd name failed");
			CHECK(json_ok(body),
			      "a name with a quote or backslash broke the JSON: %s", body);
			remove(p);
		}

		CHECK(req("GET", "/api/file?p=roms/NES/Contra.nes", g_cookie, NULL, 0,
		          body, sizeof body) == 200, "download failed");
		CHECK(!strcmp(body, "ROMDATA"), "downloaded \"%s\"", body);

		CHECK(req("PUT", "/api/file?p=roms/NES/New.nes", g_cookie,
		          "NEWROM", 6, NULL, 0) == 200, "upload failed");
		{
			char p[256];
			struct stat st;
			snprintf(p, sizeof p, "%s/NES/New.nes", g_roms);
			CHECK(stat(p, &st) == 0 && st.st_size == 6,
			      "the upload did not land");
			/* The part-file is renamed, not left behind. */
			snprintf(p, sizeof p, "%s/NES/New.nes.part", g_roms);
			CHECK(stat(p, &st) != 0, "a part-file was left behind");
		}

		CHECK(post("/api/rename?p=roms/NES/New.nes&to=Renamed.nes", g_cookie) == 200,
		      "rename failed");
		CHECK(post("/api/delete?p=roms/NES/Renamed.nes", g_cookie) == 200,
		      "delete failed");
	}

	printf("  a console's whole set opens, covers and all:\n");
	{
		size_t n = 2 << 20;
		char *big = malloc(n), p[512];
		const char *s;
		int i, seen;

		snprintf(p, sizeof p, "%s/SNES", g_roms);        mkdir(p, 0777);
		CHECK(post("/api/mkdir?p=roms/SNES/.media", g_cookie) == 200,
		      "a covers folder could not be made");
		for (i = 0; i < 4000; i++) {
			static const char *const fmt[] = {
				"%s/SNES/A Game With An Ordinary Long Name %04d (USA) (Rev 1).sfc",
				"%s/SNES/.media/A Game With An Ordinary Long Name %04d (USA) (Rev 1).png",
			};
			snprintf(p, sizeof p, fmt[0], g_roms, i); mkfile(p, "");
			snprintf(p, sizeof p, fmt[1], g_roms, i); mkfile(p, "");
		}
		for (i = 0; i < 2; i++) {
			CHECK(req("GET", i ? "/api/list?p=roms/SNES/.media" : "/api/list?p=roms/SNES",
			          g_cookie, NULL, 0, big, n) == 200, "4000 files did not list: %.80s", big);
			CHECK(json_ok(big), "the big listing is not valid JSON");
			for (seen = 0, s = big; (s = strstr(s, "\"name\":")); s++) seen++;
			/* The games' folder lists .media too. */
			CHECK(seen == (i ? 4000 : 4001), "%d entries came back", seen);
		}
		CHECK(req("PUT", "/api/file?p=roms/SNES/.media/New.png", g_cookie,
		          "PNG", 3, NULL, 0) == 200, "a cover could not be uploaded");
		snprintf(p, sizeof p, "%s/SNES/.media/New.png", g_roms);
		{
			struct stat st;
			CHECK(stat(p, &st) == 0 && st.st_size == 3, "the cover did not land");
		}
		free(big);
	}

	/* The page's extra byte for Safari, the same upload from a page that does
	 * not send one, and an empty file. */
	printf("  an upload of exactly 128 KiB, with the page's extra byte and without:\n");
	{
		static const struct { const char *q; size_t send; long land; } up[] = {
			{ "&pad=1", 131073, 131072 }, { "", 131072, 131072 },
			{ "", 131073, 131073 }, { "", 0, 0 },
		};
		char *big = calloc(1, 131073), p[256], q[128];
		struct stat st;
		size_t i;

		for (i = 0; i < sizeof up / sizeof up[0]; i++) {
			snprintf(p, sizeof p, "%s/NES/Pad.nes", g_roms);
			remove(p);
			snprintf(q, sizeof q, "/api/file?p=roms/NES/Pad.nes%s", up[i].q);
			CHECK(req("PUT", q, g_cookie, big, up[i].send, NULL, 0) == 200,
			      "%zu bytes%s were refused", up[i].send, up[i].q);
			CHECK(stat(p, &st) == 0 && st.st_size == up[i].land,
			      "%zu bytes%s did not land as %ld", up[i].send, up[i].q, up[i].land);
		}
		remove(p);
		CHECK(req("PUT", "/api/file?p=roms/NES/Pad.nes&pad=1", g_cookie, NULL, 0,
		          NULL, 0) == 400, "an extra byte that never came was accepted");
		free(big);
	}

	printf("  and a session does not let a path climb out:\n");
	{
		/* xfer_resolve already refuses these; this proves the ROUTES ask it,
		 * which is a different claim and the one that regresses. */
		CHECK(get("/api/file?p=../secret.txt", g_cookie) == 403,
		      "read a file outside every root");
		CHECK(get("/api/file?p=roms/../../secret.txt", g_cookie) == 403,
		      "climbed out of a root");
		CHECK(get("/api/list?p=roms/..", g_cookie) == 403, "listed above a root");
		CHECK(post("/api/delete?p=roms/../../secret.txt", g_cookie) == 403,
		      "DELETED A FILE OUTSIDE EVERY ROOT");
		{
			char p[256];
			struct stat st;
			snprintf(p, sizeof p, "%s/secret.txt", g_card);
			CHECK(stat(p, &st) == 0, "the file outside the roots was deleted");
		}
		/* A rename names a sibling. If it could name a path, it could move a
		 * file into another root - or out of all of them. */
		CHECK(post("/api/rename?p=roms/NES/Contra.nes&to=../../escaped", g_cookie)
		      != 200, "a rename escaped its directory");
		CHECK(post("/api/rename?p=roms/NES/Contra.nes&to=%2e%2e%2fescaped",
		           g_cookie) != 200, "an encoded rename escaped its directory");
		CHECK(post("/api/rename?p=roms/NES/Contra.nes&to=sub%2fx", g_cookie)
		      != 200, "a rename carried a separator");
	}

	printf("  save states are reachable and the config beside them is not:\n");
	{
		CHECK(req("GET", "/api/file?p=states/NES/Contra.state", g_cookie,
		          NULL, 0, body, sizeof body) == 200,
		      "a save state could not be fetched");
		CHECK(!strcmp(body, "STATEDATA"), "the state came back as \"%s\"", body);
		CHECK(get("/api/file?p=states/cheevos.cfg", g_cookie) == 403,
		      "READ THE UNLOCK STORE THAT SITS BESIDE THE SAVE STATES");
		CHECK(post("/api/delete?p=states/cheevos.cfg", g_cookie) == 403,
		      "DELETED THE ONLY RECORD OF UNSUBMITTED UNLOCKS");
		{
			char p[512];
			struct stat st;
			snprintf(p, sizeof p, "%s/.tortos/cheevos.cfg", g_shared);
			CHECK(stat(p, &st) == 0, "cheevos.cfg was deleted");
		}
	}

	printf("  tidying the names in a folder, as shown and never over anything:\n");
	tidy_names();

	printf("  deleting a folder with what is in it, where that is allowed:\n");
	{
		char p[512], body[1024];
		struct stat st;
		FILE *f;
		int i;

		snprintf(p, sizeof p, "%s/Music/Artist", g_card);          mkdir(p, 0777);
		snprintf(p, sizeof p, "%s/Music/Artist/Album", g_card);    mkdir(p, 0777);
		snprintf(p, sizeof p, "%s/Music/Artist/Album/01 A.mp3", g_card);
		if ((f = fopen(p, "w"))) fclose(f);
		snprintf(p, sizeof p, "%s/Music/Artist/Album/02 B.mp3", g_card);
		if ((f = fopen(p, "w"))) fclose(f);
		snprintf(p, sizeof p, "%s/NES/Kept.nes", g_roms);
		if ((f = fopen(p, "w"))) fclose(f);

		CHECK(req("GET", "/api/count?p=music/Artist", g_cookie, NULL, 0, body, sizeof body) == 200 &&
		      json_ok(body) && strstr(body, "\"files\":2") && strstr(body, "\"folders\":1") &&
		      strstr(body, "\"rule\":\"all\""),
		      "what an artist's folder holds, and that it may go whole: %s", body);
		CHECK(post("/api/delete?p=music/Artist", g_cookie) == 409,
		      "a full folder went without all=1");
		CHECK(post("/api/delete?p=music/Artist&all=1", g_cookie) == 200,
		      "an artist's folder did not go whole");
		snprintf(p, sizeof p, "%s/Music/Artist", g_card);
		CHECK(stat(p, &st) != 0, "the artist's folder is still there");

		CHECK(req("GET", "/api/count?p=roms/NES", g_cookie, NULL, 0, body, sizeof body) == 200 &&
		      strstr(body, "\"rule\":\"empty\""), "a console's folder is empty-only: %s", body);
		CHECK(post("/api/delete?p=roms/NES&all=1", g_cookie) == 409,
		      "A WHOLE CONSOLE'S GAMES WENT IN ONE CLICK");
		snprintf(p, sizeof p, "%s/NES/Kept.nes", g_roms);
		CHECK(stat(p, &st) == 0, "a game went with the refused console folder");

		CHECK(post("/api/delete?p=music", g_cookie) == 403, "an empty root was deleted");
		snprintf(p, sizeof p, "%s/Music", g_card);
		CHECK(stat(p, &st) == 0, "the Music folder is gone");
		CHECK(post("/api/delete?p=roms&all=1", g_cookie) == 403, "THE ROM ROOT WAS DELETED");

		/* Past the limit it is asked for in parts, and nothing is touched. */
		snprintf(p, sizeof p, "%s/Music/Big", g_card);             mkdir(p, 0777);
		for (i = 0; i <= HARE_DELETE_MAX; i++) {
			snprintf(p, sizeof p, "%s/Music/Big/%04d.mp3", g_card, i);
			if ((f = fopen(p, "w"))) fclose(f);
		}
		CHECK(post("/api/delete?p=music/Big&all=1", g_cookie) == 413,
		      "a folder past the limit was deleted");
		snprintf(p, sizeof p, "%s/Music/Big/0000.mp3", g_card);
		CHECK(stat(p, &st) == 0, "a refused folder lost files");
	}

	printf("  the lockout, which is what makes four digits a lock:\n");
	{
		char wrong[5];
		int i, last = 0;

		/* A PIN that is definitely not the right one. */
		snprintf(wrong, sizeof wrong, "%04d",
		         (atoi(pin) + 1) % 10000);
		for (i = 0; i < 6; i++)
			last = req("POST", "/api/auth", NULL, wrong, 4, NULL, 0);
		CHECK(last == 429, "after six wrong PINs the answer was %d, wanted 429",
		      last);
		/* And the right PIN is refused too while locked out - otherwise the
		 * lockout is advice rather than a lock. */
		CHECK(req("POST", "/api/auth", NULL, pin, 4, NULL, 0) == 429,
		      "the lockout let the right PIN through, so it only slows a "
		      "guesser down between attempts");
	}

	printf("  closing the screen takes the whole thing down:\n");
	serve_down();
	CHECK(hare_port() == 0, "still listening after stop");
	CHECK(hare_pin()[0] == '\0', "the PIN outlived the screen");

	rmtree(g_root);
	if (failures) { printf("\n%d check(s) failed\n", failures); return 1; }
	printf("\nok: every check passed\n");
	return 0;
}
