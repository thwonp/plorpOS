/* SPDX-License-Identifier: MIT */
/* The Local source (src/vidlocal.c) on a card made here: what is found and in
 * what order, posters, Continue Watching, places kept across a restart, the
 * next episode, deleting, and the kept table shown before the walk is done. */
#include "../src/db.h"
#include "../src/vid.h"
#include "../src/vidmark.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <utime.h>

void vid_local_init(const char *card, const char *shared);
const vid_caps_t *vid_caps_device(void) { static const vid_caps_t c = { 1024, 576, 3500, 720, 480, 15000, 8000, 0, 0, 0, 0, 0, 0 }; return &c; }

static int fails, runs;
#define OK(c, ...) do { runs++; if (!(c)) { fails++; printf("  !! %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static char T[64];
static const vid_item *R;
static int N;

static void put(const char *rel, const char *text)
{
	char p[512];
	FILE *f;

	snprintf(p, sizeof p, "%s/card/Videos/%s", T, rel);
	for (char *c = p + strlen(T) + 1; *c; c++) if (*c == '/') { *c = 0; mkdir(p, 0755); *c = '/'; }
	if ((f = fopen(p, "w"))) { fputs(text, f); fclose(f); }
}

/* An MKV's header, which says its picture's size and nothing more. */
static void put_mkv(const char *rel, int w, int h)
{
	unsigned char b[] = { 0x1A, 0x45, 0xDF, 0xA3, 0x84, 0, 0, 0, 0, 0x18, 0x53, 0x80, 0x67, 0x01, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
	                      0x16, 0x54, 0xAE, 0x6B, 0xA0, 0xAE, 0x9E, 0x83, 0x81, 1, 0x86, 0x8F, 'V', '_', 'M', 'P', 'E', 'G', '4', '/', 'I', 'S', 'O', '/',
	                      'A', 'V', 'C', 0xE0, 0x88, 0xB0, 0x82, (unsigned char)(w >> 8), (unsigned char)w, 0xBA, 0x82, (unsigned char)(h >> 8), (unsigned char)h };
	char p[512];
	FILE *f;

	put(rel, "");
	snprintf(p, sizeof p, "%s/card/Videos/%s", T, rel);
	if ((f = fopen(p, "w"))) { fwrite(b, 1, sizeof b, f); fclose(f); }
}

static bool there(const char *rel)
{
	char p[512];

	snprintf(p, sizeof p, "%s/card/Videos/%s", T, rel);
	return access(p, F_OK) == 0;
}

static vid_state get(vid_list_kind k, const char *parent, bool refresh)
{
	unsigned gen;
	vid_state s = VS_WAIT;

	vid_local()->ask(k, parent, refresh);
	for (int i = 0; i < 2000; i++) {
		s = vid_local()->poll(&R, &N, &gen);
		if (s == VS_DONE || s == VS_FAILED) break;
		usleep(1000);
	}
	return s;
}

static const char *all(void)
{
	static char b[2048];

	b[0] = 0;
	for (int i = 0; i < N; i++) { strcat(b, R[i].title); strcat(b, i + 1 < N ? "|" : ""); }
	return b;
}
#define IS(want) OK(!strcmp(all(), want), "[%s] not [%s]", all(), want)

static vid_item row(const char *title)
{
	static const vid_item none;

	for (int i = 0; i < N; i++) if (!strcmp(R[i].title, title)) return R[i];
	OK(false, "no row %s in [%s]", title, all());
	return none;
}

static void play(const vid_item *it, long at, long len, bool done)
{
	vid_play p;

	vid_local()->play_ask(it, it->at_ms, NULL);
	OK(vid_local()->play_poll(&p) == 1 && strstr(p.url, it->id), "play %s", it->id);
	vid_local()->report(it, &p, false, at / 2, len);
	vid_local()->stopped(it, &p, at, len, done);
}

static void init(void)
{
	char a[128], b[128], l[128], e[128];

	snprintf(a, sizeof a, "%s/dev.db", T);
	snprintf(l, sizeof l, "%s/lib.db", T);
	snprintf(e, sizeof e, "%s/boot.env", T);
	db_init(a, l, e);
	snprintf(a, sizeof a, "%s/card", T);
	snprintf(b, sizeof b, "%s/shared", T);
	mkdir(b, 0755);
	vid_local_init(a, b);
}

static void dated(const char *rel, long t)
{
	char p[512];

	snprintf(p, sizeof p, "%s/card/Videos/%s", T, rel);
	utime(p, &(struct utimbuf){ t, t });
}

/* Sort By, and what is marked. */
static void lists(void)
{
	vid_item x, far = { .kind = VK_MOVIE, .id = "77", .srv = 5, .title = "Far", .year = 2000 }, *r;
	int n;

	dated("Movies/The Matrix (1999).mkv", 3000);
	dated("Movies/Heat (1995)/heat.1995.1080p.mkv", 1000);
	dated("Movies/Alien.1979.720p.BluRay.mkv", 2000);
	dated("TV Shows/Loose Show S03E04.mkv", 2000000000);
	get(VL_MOVIES, "", true);
	vid_local()->sort(VSO_YEAR);
	get(VL_MOVIES, "", false);
	IS("The Matrix|Heat|Alien");
	vid_local()->sort(VSO_ADDED);
	get(VL_MOVIES, "", false);
	IS("The Matrix|Alien|Heat");
	get(VL_SHOWS, "", false);
	OK(N == 3 && !strcmp(R[0].title, "Loose Show"), "the newest episode's show first: [%s]", all());

	get(VL_WATCHLIST, "", false);
	OK(N == 0, "nothing marked");
	get(VL_MOVIES, "", false);
	for (int i = 0; i < 3; i++) { x = R[i]; OK(vmk_set("Local", &x, VMK_WATCH, true), "marked"); }
	x = row("Heat");
	vmk_set("Local", &x, VMK_FAV, true);
	get(VL_SHOWS, "", false);
	x = row("The Office");
	vmk_set("Local", &x, VMK_FAV, true);
	vmk_set("Local", &x, VMK_WATCH, true);
	get(VL_EPISODES, "TV Shows/Firefly|", false);
	x = row("The Train Job");
	vmk_set("Local", &x, VMK_FAV, true);
	get(VL_WATCHLIST, "", false);
	IS("The Office|Heat|Alien|The Matrix");
	OK(R[0].kind == VK_SHOW && R[0].count == 6, "a show, whole");
	get(VL_FAV_MOVIES, "", false);
	IS("Heat");
	get(VL_FAV_SHOWS, "", false);
	IS("The Office|The Train Job");
	vid_local()->sort(VSO_NAME);

	/* a file gone, and back */
	put("Movies/Brief.mkv", "x");
	get(VL_MOVIES, "", true);
	x = row("Brief");
	vmk_set("Local", &x, VMK_WATCH, true);
	{ char p[512]; snprintf(p, sizeof p, "%s/card/Videos/Movies/Brief.mkv", T); unlink(p); }
	get(VL_WATCHLIST, "", true);
	IS("The Office|Heat|Alien|The Matrix");
	OK(vmk_is("Local", &x, VMK_WATCH), "not listed, not forgotten");
	vmk_set("Local", &x, VMK_WATCH, false);

	/* another source's, and one mark without the other */
	OK(vmk_set("Plex", &far, VMK_FAV, true) && vmk_set("Plex", &far, VMK_WATCH, true) && vmk_set("Plex", &far, VMK_FAV, false), "both, then one");
	OK(!vmk_is("Plex", &far, VMK_FAV) && vmk_is("Plex", &far, VMK_WATCH) && !vmk_is("Jellyfin", &far, VMK_WATCH), "one is left");
	n = vmk_rows("Plex", 5, VL_WATCHLIST, &r);
	OK(n == 1 && r[0].srv == 5 && !strcmp(r[0].title, "Far") && r[0].year == 2000, "as it was seen: %d", n);
	free(r);
	OK(vmk_rows("Plex", 6, VL_WATCHLIST, &r) == 0, "not another server's");
	free(r);
	snprintf(far.title, sizeof far.title, "Farther");
	vmk_seen("Plex", &far, 1);
}

/* Another start of the launcher. Its first poll must have the rows already
 * kept, while files changed since are found by the walk after it. */
static int second(void)
{
	unsigned gen;
	bool early = false;
	int f = -1, s = -1, c;

	init();
	for (int i = 0; i < 2000 && f < 0; i++) { vid_local()->count(&f, &s, &c); usleep(1000); }
	OK(f == 2 && s == 3, "the kept library, counted before Video is opened: %d %d", f, s);
	vid_local()->ask(VL_MOVIES, "", false);
	for (int i = 0; i < 2000; i++) {
		vid_state s = vid_local()->poll(&R, &N, &gen);

		if (s == VS_MORE && N) early = true;
		if (s == VS_DONE) break;
		usleep(200);
	}
	(void)early;                      /* a fast disk may finish the walk first */
	IS("Alien|Heat|The Matrix|New One");
	vid_local()->count(&f, &s, &c);
	OK(f == 4 && s == 3, "and the walk's: %d %d", f, s);
	OK(row("Heat").at_ms == 1000000 && row("Heat").dur_ms == 6000000, "Heat's place: %ld", row("Heat").at_ms);
	OK(row("Alien").watched, "Alien is seen");
	{
		vid_item *r;

		OK(vmk_rows("Plex", 5, VL_WATCHLIST, &r) == 1 && !strcmp(r[0].title, "Farther"), "a mark, kept as last seen");
		free(r);
	}
	get(VL_WATCHLIST, "", false);
	IS("The Office|Heat|Alien|The Matrix");
	return fails;
}

int main(int argc, char **argv)
{
	vid_item x, y;
	char p[512];

	if (!db_available()) { printf("vidlocal-check: no sqlite\n"); return 77; }
	if (argc > 1) { snprintf(T, sizeof T, "%s", argv[1]); return second() ? 1 : 0; }
	strcpy(T, "/tmp/vidlocal-XXXXXX");
	if (!mkdtemp(T)) return 1;
	init();

	OK(get(VL_MOVIES, "", false) == VS_DONE && N == 0 && !vid_local()->ready(), "an empty card");
	OK(!vid_local()->why()[0], "and no failure: %s", vid_local()->why());

	put("Movies/The Matrix (1999).mkv", "x");
	put("Movies/The Matrix (1999).jpg", "x");
	put("Movies/Heat (1995)/heat.1995.1080p.mkv", "x");
	put("Movies/Heat (1995)/heat-sample.mkv", "x");
	put("Movies/Heat (1995)/Folder.JPG", "x");
	put("Movies/Alien.1979.720p.BluRay.mkv", "x");
	put("Movies/Alien.1979.720p.BluRay.srt", "x");
	put("Movies/._Alien.mkv", "x");
	put("Movies/notes.txt", "x");
	put("Movies/bad\nname.mkv", "x");
	put("TV Shows/The Office (2005)/Season 1/The Office - S01E01 - Pilot.mkv", "x");
	put("TV Shows/The Office (2005)/Season 1/The Office - S01E02 - Diversity Day.mkv", "x");
	put("TV Shows/The Office (2005)/Season 1/poster.png", "x");
	put("TV Shows/The Office (2005)/Season 2/02x01 The Dundies.mkv", "x");
	put("TV Shows/The Office (2005)/Season 10/10x01 Far.mkv", "x");
	put("TV Shows/The Office (2005)/Specials/S00E01 - Webisode.mkv", "x");
	put("TV Shows/The Office (2005)/Bonus/Gag Reel.mkv", "x");
	put("TV Shows/The Office (2005)/poster.jpg", "x");
	put("TV Shows/Firefly/01 - Serenity.mkv", "x");
	put("TV Shows/Firefly/02 - The Train Job.mkv", "x");
	put("TV Shows/Loose Show S03E04.mkv", "x");

	OK(get(VL_MOVIES, "", true) == VS_DONE, "movies");
	IS("Alien|Heat|The Matrix");
	OK(vid_local()->ready(), "ready");
	x = row("The Matrix");
	OK(x.year == 1999 && x.kind == VK_MOVIE && vid_local()->poster(&x, p, sizeof p) && strstr(p, "(1999).jpg"), "its poster");
	x = row("Heat");
	OK(vid_local()->poster(&x, p, sizeof p) && strstr(p, "Folder.JPG"), "the folder's poster");
	x = row("Alien");
	OK(!vid_local()->poster(&x, p, sizeof p), "no poster");

	get(VL_SHOWS, "", false);
	IS("Firefly|Loose Show|The Office");
	x = row("The Office");
	OK(x.count == 6 && x.year == 2005 && !x.watched && x.thumb[0], "the show: %d %d", x.count, x.year);
	get(VL_SEASONS, x.id, false);
	IS("Season 1|Season 2|Season 10|Specials|Bonus");
	y = row("Season 1");
	OK(y.count == 2 && strstr(y.thumb, "Season 1/poster.png"), "its own poster: %s", y.thumb);
	x = row("Season 2");
	OK(strstr(x.thumb, "(2005)/poster.jpg"), "the show's: %s", x.thumb);
	get(VL_EPISODES, y.id, false);
	IS("Pilot|Diversity Day");
	x = row("Pilot");
	OK(x.season == 1 && x.episode == 1 && !strcmp(x.show, "The Office"), "S1E1 of %s", x.show);

	/* Continue Watching: a part-seen episode, then the one after a seen one */
	get(VL_CONTINUE, "", false);
	OK(N == 0, "nothing begun: [%s]", all());
	play(&x, 600000, 1300000, false);
	get(VL_CONTINUE, "", false);
	IS("Pilot");
	OK(R[0].at_ms == 600000 && R[0].dur_ms == 1300000, "its place");
	x = R[0];
	play(&x, 1290000, 1300000, true);
	get(VL_CONTINUE, "", false);
	IS("Diversity Day");
	OK(R[0].at_ms == 0, "from its start");
	x = R[0];
	vid_local()->next_ask(&x);
	OK(vid_local()->next_poll(&y) == 1 && !strcmp(y.title, "The Dundies") && y.season == 2, "next: %s", y.title);
	get(VL_EPISODES, "TV Shows/The Office (2005)|Bonus", false);
	x = row("Gag Reel");
	vid_local()->next_ask(&x);
	OK(vid_local()->next_poll(&y) == -1, "none after the last");
	get(VL_EPISODES, "TV Shows/Firefly|", false);
	IS("Serenity|The Train Job");

	sleep(1);
	get(VL_MOVIES, "", false);
	x = row("Heat");
	play(&x, 1000000, 6000000, false);
	x = row("The Matrix");
	play(&x, 9000, 6000000, false);              /* nine seconds: not begun */
	x = row("Alien");
	vid_local()->set_watched(&x, true);
	get(VL_CONTINUE, "", false);
	IS("Heat|Diversity Day");

	{
		int f, s, c;

		vid_local()->count(&f, &s, &c);
		OK(f == 3 && s == 3 && !c, "how many: %d %d", f, s);
	}
	lists();

	/* deleting: the file and what is named after it, nothing else */
	get(VL_MOVIES, "", false);
	x = row("Heat");
	OK(!vid_local_sides(&x), "a folder's picture is not named after it");
	x = row("The Matrix");
	OK(vid_local_sides(&x), "more than the file goes, and the question says so");
	OK(vid_local()->del(&x), "del");
	get(VL_MOVIES, "", false);
	IS("Alien|Heat");
	for (int i = 0; i < 1000 && there("Movies/The Matrix (1999).jpg"); i++) usleep(1000);
	OK(!there("Movies/The Matrix (1999).mkv") && !there("Movies/The Matrix (1999).jpg") && there("Movies/Heat (1995)/Folder.JPG"),
	   "what is left");
	/* another video of the name keeps what is named after both */
	put("Movies/Twice.mkv", "x"); put("Movies/twice.MP4", "y"); put("Movies/Twice.srt", "s"); put("Movies/Twice.jpg", "j");
	get(VL_MOVIES, "", true);
	snprintf(x.id, sizeof x.id, "Movies/Twice.mkv");
	OK(vid_local()->del(&x), "del");
	for (int i = 0; i < 1000 && there("Movies/Twice.mkv"); i++) usleep(1000);
	usleep(100000);
	OK(!there("Movies/Twice.mkv") && there("Movies/twice.MP4") && there("Movies/Twice.srt") && there("Movies/Twice.jpg"), "shared files stay");
	snprintf(x.id, sizeof x.id, "Movies/twice.MP4");
	OK(vid_local()->del(&x), "del");
	for (int i = 0; i < 1000 && there("Movies/twice.MP4"); i++) usleep(1000);
	put("Movies/Twice.srt", "s");

	snprintf(x.id, sizeof x.id, "Movies/../../dev.db");
	OK(!vid_local()->del(&x), "a path out of Videos is refused");
	{                                              /* one beside it (plorpos-b94k.48) */
		const vid_src *b = vid_local()->beside;
		vid_item heat, alien;
		vid_play p, q;

		get(VL_MOVIES, "", true);
		heat = row("Heat");
		alien = row("Alien");
		b->play_ask(&heat, 5000, NULL);
		vid_local()->play_ask(&alien, 0, NULL);
		vid_local()->play_cancel();
		OK(b->play_poll(&p) == 1 && strstr(p.url, heat.id) && p.start_ms == 5000, "another asked for leaves it");
		put_mkv("Movies/Tall.mkv", 1920, 1080);        /* asked about beside a game (plorpos-b94k.50) */
		put_mkv("Movies/Small.mkv", 1280, 720);
		vid_local_rescan();
		get(VL_MOVIES, "", true);
		{
			vid_item tall = row("Tall"), small = row("Small");

			b->play_ask(&tall, 0, NULL);
			OK(b->play_poll(&p) == 1 && p.heavy, "over 720p");
			b->play_ask(&small, 0, NULL);
			OK(b->play_poll(&p) == 1 && !p.heavy, "720p");
			vid_local()->play_ask(&tall, 0, NULL);
			OK(vid_local()->play_poll(&p) == 1 && !p.heavy, "full screen it is the row that says");
			for (int i = 0; i < 2; i++) {
				char f[1024];

				snprintf(f, sizeof f, "%s/card/Videos/%s", T, i ? tall.id : small.id);
				unlink(f);
			}
			vid_local_rescan();
		}
		vid_local()->play_ask(&alien, 0, NULL);
		b->play_cancel();
		OK(b->play_poll(&p) == 0 && vid_local()->play_poll(&q) == 1 && strstr(q.url, alien.id), "and its end the other");
		vid_local()->play_cancel();
	}
	vid_local()->play_ask(&y, 0, NULL);
	snprintf(y.id, sizeof y.id, "Movies/gone.mkv");
	vid_local()->play_ask(&y, 0, NULL);
	{ vid_play pl; OK(vid_local()->play_poll(&pl) == -1 && vid_local()->why()[0], "a file gone"); }

	usleep(200000);                               /* the walk after the deletion, and its table */
	put("Movies/New One.mkv", "x");
	put("Movies/The Matrix (1999).mkv", "x");
	db_shutdown();
	{
		char cmd[256];
		int st;

		snprintf(cmd, sizeof cmd, "%s %s", argv[0], T);
		st = system(cmd);
		OK(st == 0, "the second start");
		snprintf(cmd, sizeof cmd, "rm -rf %s", T);
		if (system(cmd) != 0) printf("  could not clean %s\n", T);
	}
	if (fails) { printf("vidlocal-check: %d of %d FAILED\n", fails, runs); return 1; }
	printf("vidlocal-check: %d cases\n", runs);
	return 0;
}
