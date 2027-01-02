/* SPDX-License-Identifier: MIT */
/* The video player without a picture (ADR-0001): the files that pass between
 * it and the launcher, written by one side and read by the other
 * (src/vidrun.c, src/video/session.c), that no address gets into its words,
 * and its small decisions about places, languages, sound and the display. */
#include "../src/video/player.h"
#include "../src/vidrun.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int fails, runs;
#define OK(c, ...) do { runs++; if (!(c)) { fails++; printf("  !! %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static char dir[] = "/tmp/video-check-XXXXXX", path[64];

static void put(const char *text)
{
	FILE *f = fopen(path, "w");

	if (!f) { perror(path); exit(1); }
	fputs(text, f);
	fclose(f);
}

static void session(void)
{
	static vid_play p = { .proxy = "http://127.0.0.1:1055", .sub = "/mnt/x/Film = 1.srt", .sub_on = true,
	                      .start_ms = 61500, .dur_ms = 7200000, .converted = true };
	vr_session v = { .title = "A=B\nurl=http://evil", .subtitle = NULL, .has_next = true, .sink = "",
	                 .ca = "/c.pem", .alang = "en", .slang = "off", .status = "/tmp/st", .turn = 2, .abswap = true,
	                 .auds = (vid_track[]){ { .id = "2", .label = "English (AAC)", .lang = "eng" }, { .id = "3", .label = "Track\n2", .on = true } },
	                 .naud = 2, .paused = true, .notice = "a b", .second = true, .hw = true, .next = "S1 E2 - B" };
	static vp_session s;
	static char big[6000];

	snprintf(p.url, sizeof p.url, "%s", "https://h/a?x=1&token=s=");
	OK(vr_write(path, &p, &v), "session not written");
	OK(vp_session_read(path, &s), "session not read");
	OK(access(path, F_OK) != 0, "session file left behind");
	OK(!strcmp(s.url, p.url) && !strcmp(s.proxy, p.proxy), "url or proxy: [%s]", s.url);
	OK(!strcmp(s.title, "A=B url=http://evil"), "title [%s]", s.title);
	OK(!strcmp(s.sub, p.sub) && s.sub_on, "sub [%s] %d", s.sub, s.sub_on);
	OK(s.start_ms == 61500 && s.dur_ms == 7200000 && s.converted && s.has_next, "numbers");
	OK(!s.subtitle[0] && !s.sink[0] && !strcmp(s.ca, "/c.pem") && !strcmp(s.alang, "en") &&
	   !strcmp(s.slang, "off") && !strcmp(s.status, "/tmp/st") && s.turn == VP_RIGHT && s.abswap, "the rest");

	OK(s.natrack == 2 && !s.nstrack && !s.atrack[0].on && !strcmp(s.atrack[0].lang, "eng") && !strcmp(s.atrack[0].name, "English (AAC)") &&
	   s.atrack[1].on && !s.atrack[1].lang[0] && !strcmp(s.atrack[1].name, "Track 2") && s.paused && !strcmp(s.notice, "a b") && s.second && s.hw && !strcmp(s.next, "S1 E2 - B"), "the tracks");

	put("title=x\nstart_ms=-5\n");
	OK(!vp_session_read(path, &s) && s.start_ms == 0, "no url, but taken");
	put("url=/a.mkv\nturn=7\n");
	OK(vp_session_read(path, &s) && s.turn == VP_UPRIGHT, "turned %d", s.turn);
	put("junk\nurl=/a.mkv\r\nnew_key=1\n");
	OK(vp_session_read(path, &s) && !strcmp(s.url, "/a.mkv") && !s.sub_on && !s.second && !s.hw, "old session [%s]", s.url);
	snprintf(big, sizeof big, "url=%05000d\n", 1);
	put(big);
	OK(!vp_session_read(path, &s), "a url cut short was taken");
	OK(!vp_session_read("/nowhere/x", &s), "no file");
}

static void status(void)
{
	static const struct { vp_state a; vr_state b; vp_touch from; vr_edge edge; } st[] = {
		{ VP_LOADING, VPL_LOADING, VP_T_NONE, VRE_NONE }, { VP_PLAYING, VPL_PLAYING, VP_T_TOP, VRE_TOP },
		{ VP_PAUSED, VPL_PAUSED, VP_T_BOTTOM, VRE_BOTTOM }, { VP_ENDED, VPL_ENDED, VP_T_RIGHT_EDGE, VRE_RIGHT },
		{ VP_FAILED, VPL_FAILED, VP_T_TAP, VRE_NONE } };
	struct stat sb;

	for (size_t i = 0; i < sizeof st / sizeof *st; i++) {
		vp_status w = { st[i].a, 1234, 99999, vp_err_text(VP_E_CERT), true, "jpn", "off", i % 2, VP_LEFT, 61000, 2, 3, i % 2, 7, 4, (int)st[i].from, i % 2 };
		vr_status r = { 0 };

		OK(vp_status_write(path, &w) && vr_read(path, &r), "status %zu", i);
		OK(r.state == st[i].b && r.at_ms == 1234 && r.len_ms == 99999 && r.next && r.gone == w.gone &&
		   !strcmp(r.why, w.why) && !strcmp(r.alang, "jpn") && !strcmp(r.slang, "off") && r.turn == VP_LEFT && r.idle_ms == 61000 && r.aud == 2 && r.sub == 3 && r.swap == w.swap, "status %zu read back", i);
		OK(r.touches == 7 && r.edges == 4 && r.edge == st[i].edge && r.fast == w.fast, "status %zu: the fingers, the clock", i);
	}
	OK(stat(path, &sb) == 0 && (sb.st_mode & 0777) == 0600, "status mode");
	OK(!vp_status_write("", &(vp_status){ 0 }), "no status path");
}

/* The picture on its side, and subtitles under an upright one. */
static void turned(void)
{
	static const in_button dev[] = { IN_UP, IN_RIGHT, IN_DOWN, IN_LEFT };
	static const in_button l[] = { IN_RIGHT, IN_DOWN, IN_LEFT, IN_UP }, r[] = { IN_LEFT, IN_UP, IN_RIGHT, IN_DOWN };

	for (int i = 0; i < 4; i++) {
		OK(vp_turned(dev[i], VP_LEFT) == l[i] && vp_turned(dev[i], VP_RIGHT) == r[i], "d-pad %d", i);
		OK(vp_turned(dev[i], VP_UPRIGHT) == dev[i], "d-pad upright %d", i);
	}
	OK(vp_turned(IN_ACCEPT, VP_LEFT) == IN_ACCEPT && vp_turned(IN_L1, VP_RIGHT) == IN_L1, "other buttons");
	OK(vp_sub_pos(800, 265) == 82 && vp_sub_pos(800, 0) == 100 && vp_sub_pos(800, 60) == 100 && vp_sub_pos(0, 5) == 100,
	   "subtitles at %d", vp_sub_pos(800, 265));
}

/* A finger on the RG DS's second screen: from, by way of, to. */
static void fingers(void)
{
	static const struct { float x, y, mx, my, ux, uy; vp_touch mid, end; } t[] = {
		{ 320, 240, 325, 243, 322, 240, VP_T_NONE, VP_T_TAP },
		{ 320, 470, 320, 470, 322, 468, VP_T_NONE, VP_T_TAP },            /* near an edge */
		{ 200, 240, 300, 250, 400, 260, VP_T_NONE, VP_T_RIGHT },
		{ 600, 240, 500, 250, 400, 200, VP_T_NONE, VP_T_LEFT },
		{ 320, 100, 320, 200, 330, 300, VP_T_NONE, VP_T_LEAVE },
		{ 320, 300, 320, 200, 330, 100, VP_T_NONE, VP_T_NONE },           /* up: nothing */
		{ 320, 240, 360, 240, 370, 250, VP_T_NONE, VP_T_NONE },           /* neither */
		{ 320, 10, 320, 65, 320, 72, VP_T_NONE, VP_T_TOP },
		{ 320, 10, 320, 80, 320, 400, VP_T_TOP, VP_T_NONE },              /* once, and no more */
		{ 320, 475, 320, 400, 100, 100, VP_T_BOTTOM, VP_T_NONE },
		{ 635, 240, 560, 240, 100, 240, VP_T_RIGHT_EDGE, VP_T_NONE },
		{ 635, 5, 500, 10, 635, 200, VP_T_NONE, VP_T_TOP },               /* a corner */
		{ 5, 240, 100, 240, 200, 240, VP_T_NONE, VP_T_RIGHT },            /* the left edge is nobody's */
		{ 320, 5, 500, 10, 600, 12, VP_T_NONE, VP_T_NONE } };

	for (size_t i = 0; i < sizeof t / sizeof *t; i++) {
		vp_finger f;
		vp_touch m, e;

		vp_finger_down(&f, t[i].x, t[i].y, 640, 480);
		m = vp_finger_move(&f, t[i].mx, t[i].my);
		e = vp_finger_up(&f, t[i].ux, t[i].uy, 640, 480);
		OK(m == t[i].mid && e == t[i].end, "finger %zu: %d %d", i, m, e);
		OK(vp_finger_up(&f, 0, 0, 640, 480) == VP_T_NONE, "finger %zu: lifted twice", i);
	}
}

static void words(void)
{
	static const struct { const char *log; vp_err e; } l[] = {
		{ "http: HTTP error 401 Unauthorized", VP_E_REFUSED }, { "HTTP error 403 Forbidden", VP_E_REFUSED },
		{ "HTTP error 404 Not Found", VP_E_GONE }, { "HTTP error 500 Internal", VP_E_OPEN },
		{ "tcp: Failed to resolve hostname host.example: x", VP_E_OPEN },
		{ "Connection to tcp://10.0.0.9:32400 failed: Connection refused", VP_E_OPEN },
		{ "certificate verify failed", VP_E_CERT }, { "nothing to see", VP_E_NONE } };

	for (size_t i = 0; i < sizeof l / sizeof *l; i++) {
		vp_err e = vp_err_from_log(l[i].log);

		OK(e == l[i].e, "\"%s\" is %d", l[i].log, e);
	}
	for (int e = VP_E_NONE; e <= VP_E_FILE; e++) {
		const char *t = vp_err_text((vp_err)e);

		OK(t[0] && !strstr(t, "://") && !strpbrk(t, "0123456789\n"), "sentence %d: %s", e, t);
	}
}

static void places(void)
{
	char t[24];

	OK(vp_seek_step(0) == 10000 && vp_seek_step(6) == 30000 && vp_seek_step(40) == 60000, "steps");
	OK(vp_seek_clamp(5000, -10000, 60000) == 0, "before the start");
	OK(vp_seek_clamp(50000, 10000, 60000) == 55000, "near the end: %ld", vp_seek_clamp(50000, 10000, 60000));
	OK(vp_seek_clamp(58000, 10000, 60000) == 58000, "already past that");
	OK(vp_seek_clamp(50000, 300000, 0) == 350000, "no length known");
	OK(vp_cut_short(1000000, 7200000) && !vp_cut_short(7190000, 7200000) && !vp_cut_short(5, 0), "cut short");
	vp_time(t, sizeof t, 247000);  OK(!strcmp(t, "4:07"), "%s", t);
	vp_time(t, sizeof t, 3723999); OK(!strcmp(t, "1:02:03"), "%s", t);
	vp_time(t, sizeof t, -5);      OK(!strcmp(t, "0:00"), "%s", t);
	OK(vp_remote("https://x/y") && !vp_remote("/mnt/a://b.mkv"), "remote");
	OK(vp_same_lang("en-GB", "eng") && vp_same_lang("fre", "fra") && !vp_same_lang("en", "ja") &&
	   vp_same_lang("xyz", "XYZ") && !vp_same_lang("xx", "yy"), "languages");
	OK(!strcmp(vp_lang_name("ger"), "German") && !vp_lang_name("qqq") && !vp_lang_name(NULL), "names");
}

static void sound(void)
{
	vp_sink k;

	OK(vp_sink_parse("-\t\n", &k) && k.none && !k.named, "nothing");
	OK(vp_sink_parse("\t\n", &k) && !k.none && !k.named && !k.dev[0], "the default");
	OK(vp_sink_parse("Playback\tx\n", &k) && !k.named, "the Brick's codec");
	OK(vp_sink_parse("bluealsa:DEV=AA:BB,PROFILE=a2dp\t7\n", &k) && k.named &&
	   !strcmp(k.dev, "bluealsa:DEV=AA:BB,PROFILE=a2dp"), "a headset");
	OK(!vp_sink_parse("half a li", &k), "half a line");
}

static void display(void)
{
	static char out[24000];
	static char longt[700];
	vp_osd o = { .w = 1280, .h = 720, .bar = true, .title = "{\\pos(0,0)}\\N x", .subtitle = "",
	             .at_ms = 5000, .len_ms = 0 };
	int ux, uy;

	vp_osd_size(1280, 720, &ux, &uy); OK(uy == 480 && ux == 853, "%dx%d", ux, uy);
	vp_osd_size(480, 800, &ux, &uy);  OK(ux == 480 && uy == 800, "%dx%d", ux, uy);
	vp_osd_draw(&o, out, sizeof out);
	OK(out[0] && !strstr(out, "{\\pos(0,0)}"), "a title's braces reached libass");
	memset(longt, 'W', sizeof longt - 1);
	o.title = longt;
	vp_osd_draw(&o, out, sizeof out);
	OK(!strstr(out, longt), "a long title is not cut");
	vp_osd_draw(&o, out, 60);
	OK(strlen(out) < 60, "past the buffer");
	vp_osd_draw(&(vp_osd){ .w = 640, .h = 480 }, out, sizeof out);
	OK(!out[0], "something shown with nothing to show");
	vp_osd_level(640, 480, &(vp_level){ .kind = 2, .val = 5, .max = 20 }, out, sizeof out);
	OK(strstr(out, "FFD63D") && strstr(out, "m 0 0 l 160 0 "), "a quarter volume: %s", out);
	vp_osd_level(640, 480, &(vp_level){ .kind = 1, .val = 0, .max = 20 }, out, sizeof out);
	OK(!strstr(out, "80CEFF") && strstr(out, "483E3C"), "brightness at 0 is an empty track");
}

int play_check(int *runs);              /* video-play-check.c */

int main(void)
{
	if (!mkdtemp(dir)) { perror(dir); return 1; }
	snprintf(path, sizeof path, "%s/f", dir);
	session(); status(); turned(); fingers(); words(); places(); sound(); display();
	fails += play_check(&runs);
	unlink(path);
	rmdir(dir);
	printf("video player: %d checks, %d failed\n", runs, fails);
	return fails != 0;
}
