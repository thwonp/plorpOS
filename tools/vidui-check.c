/* SPDX-License-Identifier: MIT */
/* Video without a screen or a player (ADR-0001): what its rows and menus say
 * (src/vidmenu.c), and the two files that pass between launcher and player
 * (src/vidrun.c). */
#include "../src/vidmenu.h"
#include "../src/vidname.h"
#include "../src/vidhw.h"
#include "../src/vidrun.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int fails, runs;
#define OK(c, ...) do { runs++; if (!(c)) { fails++; printf("  !! %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static const char *labels(const menu_row *r, int n)
{
	static char b[512];

	b[0] = 0;
	for (int i = 0; i < n; i++) { strcat(b, r[i].label ? r[i].label : "-"); if (i + 1 < n) strcat(b, "|"); }
	return b;
}

static void items(void)
{
	vid_item m = { .kind = VK_MOVIE, .title = "The Matrix", .year = 1999, .dur_ms = 8160000 };
	vid_item e = { .kind = VK_EPISODE, .title = "Halloween", .show = "The Office", .season = 2, .episode = 5,
	               .dur_ms = 1320000, .at_ms = 600000 };
	vid_item s = { .kind = VK_SHOW, .title = "The Office", .count = 1 };
	vm_item_ui u = { .it = &m, .can_del = true };
	menu_row r[16];
	vm_item_row id[16];
	const char *h;
	char t[256], v[64], un[3][160];
	int n;

	vm_row(&m, VL_MOVIES, t, sizeof t, v, sizeof v);
	OK(!strcmp(t, "The Matrix") && !strcmp(v, "1999"), "%s / %s", t, v);
	n = vm_under(&m, VL_MOVIES, un, 3);
	OK(n == 1 && !strcmp(un[0], "1999, 2 h 16 min"), "%d %s", n, un[0]);
	vm_row(&e, VL_EPISODES, t, sizeof t, v, sizeof v);
	OK(!strcmp(t, "5. Halloween") && !v[0], "%s / %s", t, v);
	vm_row(&e, VL_CONTINUE, t, sizeof t, v, sizeof v);
	OK(!strcmp(t, "The Office") && !strcmp(v, "S2 E5"), "%s / %s", t, v);
	n = vm_under(&e, VL_CONTINUE, un, 3);
	OK(n == 3 && !strcmp(un[0], "Halloween") && !strcmp(un[1], "22 min") && !strcmp(un[2], "12 min left"), "%d %s", n, un[2]);
	n = vm_under(&s, VL_SHOWS, un, 3);
	OK(n == 1 && !strcmp(un[0], "1 episode"), "%s", un[0]);
	vm_episode(&e, t, sizeof t);
	OK(!strcmp(t, "S2 E5 - Halloween"), "%s", t);

	n = vm_item_build(&u, r, id, 16, &h);
	OK(!strcmp(labels(r, n), "Play|Mark Watched|Add to Watchlist|Delete") && !strcmp(h, "The Matrix"), "local: %s", labels(r, n));
	u.listed = true;
	n = vm_item_build(&u, r, id, 16, &h);
	OK(!strcmp(r[2].label, "Remove from Watchlist") && id[2] == VMI_WATCHLIST, "on it: %s", labels(r, n));
	u.listed = false; u.it = &s;
	n = vm_item_build(&u, r, id, 16, &h);
	OK(!strcmp(labels(r, n), "Add to Watchlist") && !strcmp(h, "The Office"), "a show: %s", labels(r, n));
	vm_row(&e, VL_FAV_SHOWS, t, sizeof t, v, sizeof v);
	OK(!strcmp(t, "The Office") && !strcmp(v, "S2 E5"), "a favorite episode: %s / %s", t, v);
	n = vm_under(&e, VL_FAV_SHOWS, un, 3);
	OK(n == 3 && !strcmp(un[0], "Halloween"), "and its name: %s", un[0]);
	u.it = &e; u.can_del = false; u.can_dl = u.can_subs = true; u.conv = vm_conv(VCQ_SCREEN, 480);
	n = vm_item_build(&u, r, id, 16, &h);
	OK(!strcmp(labels(r, n), "Resume|Play from Start|Play with Subtitles|Mark Watched|Download Original|Download Converted") &&
	   !strcmp(r[5].value, "480p"), "server: %s", labels(r, n));
	u.narrow = true;
	n = vm_item_build(&u, r, id, 16, &h);
	OK(!strcmp(r[5].label, "Converted Copy") && id[5] == VMI_DL_CONV, "upright: %s", labels(r, n));
	u.narrow = false;
	OK(!strcmp(vm_conv(VCQ_SCREEN, 768), "768p") && !strcmp(vm_conv(VCQ_720, 480), "720p") && !strcmp(vm_conv(VCQ_LOW, 480), "Low Data"),
	   "the value the Converted Quality row chose");
	OK(!strcmp(r[0].value, "10:00") && !strcmp(h, "The Office\nS2 E5 - Halloween"), "%s", h);
	u.second = VM2_PLAY;
	n = vm_item_build(&u, r, id, 16, &h);
	OK(!strcmp(r[3].label, "Play on Second Screen") && id[3] == VMI_SECOND && id[4] == VMI_WATCHED, "RG DS: %s", labels(r, n));
	u.second = VM2_STOP;
	n = vm_item_build(&u, r, id, 16, &h);
	OK(!strcmp(r[3].label, "Stop on Second Screen"), "on there: %s", labels(r, n));
	u.it = &s;
	n = vm_item_build(&u, r, id, 16, &h);
	OK(n == 1, "never a show: %s", labels(r, n));
	u.it = &e; u.second = VM2_NONE;
	e.dl = 2; u.can_del = true;
	n = vm_item_build(&u, r, id, 16, &h);
	OK(id[4] == VMI_DL_CANCEL && n == 5 , "coming down: %s", labels(r, n));
	for (int d = -2; d < 0; d++) {
		char out[3][160];

		e.dl = (signed char)d;
		n = vm_item_build(&u, r, id, 16, &h);
		OK(!strcmp(labels(r, n), "Resume|Play from Start|Play with Subtitles|Mark Watched|Try Again|Delete"), "given up: %s", labels(r, n));
		n = vm_under(&e, VL_DOWNLOADS, out, 3);
		OK(n && !strcmp(out[n - 1], "Download failed"), "given up, in words: %s", n ? out[n - 1] : "");
	}
	e.dl = 1; e.at_ms = 0; e.watched = true;
	n = vm_item_build(&u, r, id, 16, &h);
	OK(!strcmp(labels(r, n), "Play|Play with Subtitles|Mark Unwatched|Delete"), "on the card: %s", labels(r, n));
}

static void settings(void)
{
	vm_set_ui u = { .slang = "", .alang = "", .autonext = true };
	menu_row r[16];
	vm_set_row id[16];
	const char *h;
	int n = vm_set_build(&u, r, id, 16, &h);

	OK(!strcmp(labels(r, n), "Rescan Folder|Subtitles|Audio|Autoplay Next|Sleep When Paused"), "no servers: %s", labels(r, n));
	u.servers = true; u.src = VSRC_PLEX; u.slang = "off"; u.alang = "ja";
	u.queue = 12;
	n = vm_set_build(&u, r, id, 16, &h);
	OK(!strcmp(labels(r, n), "Source|Refresh|Download Queue|Convert Videos|Converted Quality|Subtitles|Audio|Autoplay Next|Sleep When Paused|Sign In") &&
	   !strcmp(r[2].value, "12"), "Plex: %s", labels(r, n));
	u.queue = 0;
	n = vm_set_build(&u, r, id, 16, &h);
	OK(id[2] == VMS_QUEUE && !strcmp(r[2].value, "0"), "the last came while the menu is up: the rows below stay: %s", labels(r, n));
	u.queued = false;
	n = vm_set_build(&u, r, id, 16, &h);
	OK(!strstr(labels(r, n), "Queue"), "nothing on its way: no row");
	OK(!strcmp(r[0].value, "Plex") && !strcmp(r[2].value, "When Needed") && !strcmp(r[3].value, "Match Screen") &&
	   !strcmp(r[4].value, "Off") && !strcmp(r[5].value, "Japanese"), "%s %s", r[4].value, r[5].value);
	u.sorts = true;
	n = vm_set_build(&u, r, id, 16, &h);
	OK(!strncmp(labels(r, n), "Source|Sort By|Refresh|", 23) && !strcmp(r[1].value, "Name"), "films or shows: %s", labels(r, n));
	u.sort = VSO_ADDED;
	n = vm_set_build(&u, r, id, 16, &h);
	OK(!strcmp(r[1].value, "Recently Added") && !strcmp(vm_sort(VSO_YEAR), "Year"), "%s", r[1].value);
	u.sorts = false;
	{
		static const struct { int f, s; const char *want; } C[] = {
			{ 12, 3, "12 movies, 3 shows" }, { 1, 1, "1 movie, 1 show" }, { 5, 0, "5 movies" }, { 0, 2, "2 shows" }, { 7, -1, "7 movies" },
			{ 0, 0, "no movies or shows" }, { -1, -1, "Movies and TV shows" }, { 0, -1, "Movies and TV shows" } };

		for (size_t i = 0; i < sizeof C / sizeof *C; i++) {
			char l[64];

			vm_shelf(C[i].f, C[i].s, l, sizeof l);
			OK(!strcmp(l, C[i].want), "the shelf: %s", l);
		}
	}
	u.narrow = true;
	n = vm_set_build(&u, r, id, 16, &h);
	OK(!strncmp(labels(r, n), "Source|Refresh|Convert|Quality|", 31), "upright: %s", labels(r, n));
	OK(strstr(labels(r, n), "|Paused Sleep|") && !strcmp(r[7].value, "off"), "upright: %s", labels(r, n));
	u.narrow = false;
	u.src = VSRC_LOCAL;
	n = vm_set_build(&u, r, id, 16, &h);
	OK(!strncmp(labels(r, n), "Source|Rescan Folder|Subtitles|", 31), "nothing to convert on the card: %s", labels(r, n));
	u.src = VSRC_PLEX;
	n = vm_set_build(&u, r, id, 16, &h);
	for (int i = 0; i < n; i++) OK(r[i].live == (id[i] != VMS_COUNT), "row %d", i);
	OK(vm_lang_at("fre") == vm_lang_at("fr") && vm_lang_at("fra") >= 0 && vm_lang_at("") == -1 && !strcmp(vm_lang_name("tlh"), "tlh"),
	   "languages");
	OK(strstr(vm_empty(VSRC_PLEX, VL_MOVIES, false, false, ""), "sign in") &&
	   strstr(vm_empty(VSRC_PLEX, VL_MOVIES, false, false, "No answer."), "sign in") &&
	   strstr(vm_empty(VSRC_LOCAL, VL_MOVIES, false, false, ""), "Videos/Movies/") &&
	   strstr(vm_empty(VSRC_PLEX, VL_MOVIES, true, false, "No answer."), "No answer."), "empty lists");
	OK(strstr(vm_empty(VSRC_LOCAL, VL_WATCHLIST, true, false, ""), "Press X") && strstr(vm_empty(VSRC_PLEX, VL_FAV_SHOWS, true, false, ""), "Hold Y"),
	   "how a mark is made, and how the favorites are left");
	vm_touch = true;
	OK(strstr(vm_empty(VSRC_PLEX, VL_MOVIES, true, false, "No answer."), "Tap here") && strstr(vm_empty(VSRC_PLEX, VL_MOVIES, false, false, ""), "Tap here") &&
	   !strstr(vm_empty(VSRC_LOCAL, VL_WATCHLIST, true, false, ""), "Press"), "the same for a finger");
	vm_touch = false;
}

static void season(void)
{
	vid_item it = { .kind = VK_SEASON, .show = "The Office", .title = "Season 2", .season = 2 };
	vm_season_ui u = { .it = &it, .conv = "480p", .s = { .n = 12, .todo = 12, .room = 5LL << 30, .orig = 4LL << 30, .conv = 6LL << 30 } };
	menu_row r[8];
	vm_season_row id[8];
	const char *h;
	char q[160];
	int n = vm_season_build(&u, r, id, VMN_COUNT + 2, &h);

	OK(!strcmp(labels(r, n), "Download Original|Download Converted") && !strcmp(r[1].value, "480p"), "season: %s", labels(r, n));
	OK(!strcmp(h, "The Office\nSeason 2, all 12 episodes"), "%s", h);
	OK(!vm_season_ask(&u.s, true, q, sizeof q), "nothing to ask: %s", q);
	OK(vm_season_ask(&u.s, false, q, sizeof q) && !strncmp(q, "May need 6.0 GB, and 5.0 GB is free.", 36), "%s", q);
	u.s.heavy = 3;
	OK(vm_season_ask(&u.s, true, q, sizeof q) && !strncmp(q, "3 episodes are more", 19), "%s", q);
	u.s.orig = 14LL << 30;
	OK(vm_season_ask(&u.s, true, q, sizeof q) && !strcmp(q, "Needs 14 GB, and 5.0 GB is free. 3 may also stutter here."), "one question: %s", q);
	u.s.room = -1; u.s.heavy = 0;
	OK(!vm_season_ask(&u.s, true, q, sizeof q), "free space not known: %s", q);
	u.s.todo = 7; u.s.here = 2; u.s.going = 3;
	n = vm_season_build(&u, r, id, VMN_COUNT + 2, &h);
	OK(!strcmp(labels(r, n), "Download Original|Download Converted|Cancel Download|-|2 on the card, 3 on the way") && id[2] == VMN_CANCEL,
	   "partly: %s", labels(r, n));
	OK(strstr(h, "Season 2, 7 more episodes"), "%s", h);
	u.s.todo = u.s.here = 0; u.s.going = 12;
	n = vm_season_build(&u, r, id, VMN_COUNT + 2, &h);
	OK(!strcmp(labels(r, n), "Cancel Download|-|12 on the way"), "all of it: %s", labels(r, n));
}

static void queue(void)
{
	static vm_queue_ui u;
	static vid_item q[VMQ_MAX];
	menu_row r[VMQ_MAX + 8];
	const char *h;
	int n;

	OK(vm_queue_build(&u, r, VMQ_MAX + 8, &h) == 0, "empty: it closes");
	q[0] = (vid_item){ .kind = VK_EPISODE, .id = "1", .show = "The Office", .title = "Halloween", .season = 2, .episode = 5 };
	q[1] = (vid_item){ .kind = VK_MOVIE, .id = "2", .title = "The Matrix" };
	q[2] = (vid_item){ .kind = VK_EPISODE, .id = "3", .show = "The Office", .title = "The Fight", .season = 2, .episode = 6 };
	vm_queue_take(&u, q, 3);
	u.pct = 40;
	strcpy(u.foot, "1 of 3, 40%");
	n = vm_queue_build(&u, r, VMQ_MAX + 8, &h);
	OK(!strcmp(labels(r, n), "The Office|The Matrix|The Office|-|1 of 3, 40%|X: cancel this download"), "queue: %s", labels(r, n));
	OK(!strcmp(r[0].value, "S2 E5, 40%") && !r[1].value && !strcmp(r[2].value, "S2 E6"), "%s", r[0].value);
	u.pct = -1;
	vm_queue_build(&u, r, VMQ_MAX + 8, &h);
	OK(!strcmp(r[0].value, "S2 E5, waiting"), "%s", r[0].value);

	/* The first ends under the cursor: its row is still its own. */
	vm_queue_take(&u, q + 1, 2);
	OK(u.rows == 3 && !strcmp(u.it[0].id, "1") && u.over[0] && !u.over[1] && !u.over[2], "no row moves up");
	u.over[0] = "done";
	u.pct = 7;
	n = vm_queue_build(&u, r, VMQ_MAX + 8, &h);
	OK(!strcmp(r[0].value, "S2 E5, done") && r[0].live && !strcmp(r[1].value, "7%") && n == 6, "%s, %s", r[0].value, r[1].value);
	u.over[1] = "cancelled";
	vm_queue_take(&u, q + 2, 1);
	OK(u.rows == 3 && !strcmp(u.over[0], "done") && !strcmp(u.over[1], "cancelled") && u.now == 2, "what is said of them stays");
	vm_queue_take(&u, q, 0);
	OK(vm_queue_build(&u, r, VMQ_MAX + 8, &h) == 0, "nothing to come: it closes");

	u.rows = 0;
	for (int i = 0; i < VMQ_MAX; i++) { q[i] = q[2]; snprintf(q[i].id, sizeof q[i].id, "%d", i); }
	vm_queue_take(&u, q, VMQ_MAX + 12);
	n = vm_queue_build(&u, r, VMQ_MAX + 8, &h);
	OK(n == VMQ_MAX + 4 && !strcmp(r[VMQ_MAX + 1].label, "and 12 more"), "a long one: %d rows", n);
	memmove(q, q + 1, sizeof *q * (VMQ_MAX - 1));
	strcpy(q[VMQ_MAX - 1].id, "next");
	vm_queue_take(&u, q, VMQ_MAX + 11);
	n = vm_queue_build(&u, r, VMQ_MAX + 8, &h);
	OK(n == VMQ_MAX + 4 && !strcmp(r[VMQ_MAX + 1].label, "and 12 more"), "one of it ended, 12 are still not shown: %s", r[VMQ_MAX + 1].label);
}

int plat_panel_w = 1024, plat_panel_h = 768;

/* What the two rows come to for a server, which knows vid_caps() alone. */
static void caps(void)
{
	static const vn_probe_t FHD = { .w = 1920, .h = 1080, .codec = VC_H264, .fps = 24 };
	static const vn_probe_t UHD60 = { .w = 3840, .h = 2160, .codec = VC_HEVC, .fps = 60, .ten = true };
	const vid_caps_t *c = vid_caps();

#define OVER(p) vn_heavy(p, 0, c)
	OK(c->w == 1024 && c->h == 768 && !OVER(&FHD) && OVER(&UHD60), "when needed, match screen");
	vid_caps_choose(VCV_ALWAYS, VCQ_SCREEN);
	c = vid_caps();
	OK(OVER(&FHD) && OVER(&UHD60) && c->w == 1024, "always");
	vid_caps_choose(VCV_NEVER, VCQ_SCREEN);
	c = vid_caps();
	OK(!OVER(&FHD) && !OVER(&UHD60) && !vn_heavy(&UHD60, 90000, c), "never: 10-bit, 60 frames and any bit rate too");
	c = vid_caps_device();
	OK(!OVER(&FHD) && OVER(&UHD60), "the device's own limits stay: the warning needs them");
#undef OVER
	for (int q = VCQ_1080; q < VCQ_COUNT; q++) {
		vid_caps_choose(VCV_NEEDED, (vid_quality)q);
		c = vid_caps_device();
		OK(!vid_quality_ok(q) || (c->w % 2 == 0 && abs(c->w * 9 - c->h * 16) <= 16 && c->h <= c->h264_h), "%dx%d", c->w, c->h);
		OK(c->kbps <= (c->h > 720 ? 10000 : 4000) && c->kbps == vid_caps()->kbps, "%d kbps", c->kbps);
	}
	for (int q = 0; q < VCQ_COUNT; q++) {
		vid_caps_choose(VCV_NEVER, (vid_quality)q);
		c = vid_caps_beside();
		OK(c->h <= 768 && c->kbps <= vid_caps()->kbps && (q == VCQ_1080 ? c->w == 1024 : c->w == vid_caps()->w) && c->h264_h == VN_NO_LIMIT,
		   "beside: no larger than the screen: %dx%d", c->w, c->h);
	}
	OK(!vid_quality_ok(-1) && !vid_quality_ok(VCQ_COUNT) && vid_quality_ok(VCQ_SCREEN), "out of range");
	vid_caps_choose(VCV_NEEDED, VCQ_SCREEN);
}

/* The videos kept from the video engine. */
static void kept(void)
{
	char l[VID_HW_LIST] = "", id[32];

	OK(!vid_hw_listed(l, "film 0"), "none yet");
	for (int i = 0; i < 9; i++) {
		snprintf(id, sizeof id, "film %d", i);
		vid_hw_add(l, id);
		vid_hw_add(l, id);
		OK(vid_hw_listed(l, id) && strlen(l) == (size_t)(i < 8 ? i + 1 : 8) * 9 - 1, "%s: [%s]", id, l);
	}
	OK(!vid_hw_listed(l, "film 0") && vid_hw_listed(l, "film 1"), "the oldest makes room: [%s]", l);

	/* Cut off in a play: the second time, unless it was seen through between. */
	char off[VID_HW_LIST] = "", once[VID_HW_LIST] = "", a[VID_HW_LIST] = "", b[VID_HW_LIST] = "";

	vid_hw_add(a, "a");
	vid_hw_add(b, "b");
	OK(vid_hw_cut(off, once, a) && vid_hw_cut(off, once, b) && !off[0] && vid_hw_listed(once, "a"), "once: [%s]", once);
	OK(vid_hw_whole(once, "a") && !strcmp(once, b) && !vid_hw_whole(once, "a"), "seen through: [%s]", once);
	OK(vid_hw_cut(off, once, a) && !off[0], "once again");
	OK(vid_hw_cut(off, once, b) && !strcmp(off, b) && !strcmp(once, a), "twice: [%s] [%s]", off, once);
	OK(vid_hw_cut(off, once, a) && !once[0] && vid_hw_listed(off, "a"), "and the other: [%s]", off);
	OK(!vid_hw_cut(off, once, "") && !vid_hw_cut(off, once, "1f2e3d4") && !vid_hw_cut(off, once, "1f2e3d4 ") && !once[0], "half a mark is none");
}

static void files(void)
{
	char dir[] = "/tmp/vidui-XXXXXX", p[64], q[64], b[4096];
	vid_play pl = { .url = "http://h/x?token=SECRET", .converted = true, .start_ms = 5, .dur_ms = 7 };
	vr_session s = { .title = "A\nurl=evil", .has_next = true, .slang = "off", .status = "/tmp/st" };
	vr_status st = { .at_ms = 42 };
	struct stat sb;
	FILE *f;
	size_t n;

	if (!mkdtemp(dir)) { OK(false, "no temporary folder"); return; }
	snprintf(p, sizeof p, "%s/s", dir);
	snprintf(q, sizeof q, "%s/other", dir);
	if ((f = fopen(q, "w"))) { fputs("mine", f); fclose(f); }
	OK(symlink(q, p) == 0, "a link in the way");
	OK(vr_write(p, &pl, &s), "written");
	OK(lstat(p, &sb) == 0 && S_ISREG(sb.st_mode) && (sb.st_mode & 0777) == 0600, "a file of its own, 0600");
	OK(stat(q, &sb) == 0 && sb.st_size == 4, "the link's file is untouched");
	f = fopen(p, "r");
	n = f ? fread(b, 1, sizeof b - 1, f) : 0;
	b[n] = 0;
	if (f) fclose(f);
	OK(strstr(b, "url=http://h/x?token=SECRET\n") == b && strstr(b, "\ntitle=A url=evil\n") && strstr(b, "\nconverted=1\nhas_next=1\n") &&
	   strstr(b, "\nstart_ms=5\ndur_ms=7\n") && strstr(b, "\nslang=off\nturn=0\nabswap=0\nstatus=/tmp/st\n"), "%s", b);

	OK(!vr_read("/nonexistent", &st) && st.at_ms == 42, "none: as it was");
	if ((f = fopen(p, "w"))) { fputs("state=pl", f); fclose(f); }
	OK(!vr_read(p, &st) && st.at_ms == 42, "cut short: as it was");
	if ((f = fopen(p, "w"))) { fputs("state=paused\nat_ms=950\nlen_ms=1000\nnew=1\nnext=1\nslang=eng\n", f); fclose(f); }
	OK(vr_read(p, &st) && st.state == VPL_PAUSED && st.at_ms == 950 && st.next && !strcmp(st.slang, "eng") && !st.touches && !st.edges && !st.edge, "read");
	OK(vr_done(&st, 0), "95 %% is done");
	st.at_ms = 900;
	OK(!vr_done(&st, 0), "90 %% is not past it");
	st.at_ms = 950; st.state = VPL_FAILED;
	OK(!vr_done(&st, 0), "a failure is never done");
	unlink(p); unlink(q); rmdir(dir);
}

int main(void)
{
	items();
	settings();
	queue();
	season();
	caps();
	kept();
	files();
	if (fails) { printf("vidui-check: %d of %d FAILED\n", fails, runs); return 1; }
	printf("vidui-check: %d cases\n", runs);
	return 0;
}
