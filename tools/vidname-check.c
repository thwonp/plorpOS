/* SPDX-License-Identifier: MIT */
/* src/vidname.c offline: names as files really carry them, and the header
 * walk on MP4 and MKV files made here, whole, cut short and nonsense.
 * Given paths, prints what it reads from them instead. */
#include "../src/vidname.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int fails, runs;
#define OK(c, ...) do { runs++; if (!(c)) { fails++; printf("  !! " __VA_ARGS__); printf("\n"); } } while (0)

static const struct { const char *in, *title; int year; } MOVIES[] = {
	{ "The Matrix (1999).mkv", "The Matrix", 1999 },
	{ "Coraline - x264 Bluray-1080p.mkv", "Coraline", 0 },
	{ "300 - x265 Bluray-1080p.mkv", "300", 0 },
	{ "300 (2006) Extended.mp4", "300", 2006 },
	{ "Blade.Runner.2049.2017.1080p.BluRay.x264-GROUP.mkv", "Blade Runner 2049", 2017 },
	{ "Blade Runner 2049.mkv", "Blade Runner 2049", 0 },
	{ "Wonder Woman 1984.mkv", "Wonder Woman 1984", 0 },
	{ "1917.mkv", "1917", 0 },
	{ "1917.2019.720p.WEBRip.mp4", "1917", 2019 },
	{ "2001 A Space Odyssey (1968) [1080p].mkv", "2001 A Space Odyssey", 1968 },
	{ "(500) Days of Summer (2009).mkv", "(500) Days of Summer", 2009 },
	{ "Birds of Prey (and the Emancipation of One Harley Quinn) (2020).mkv",
	  "Birds of Prey (and the Emancipation of One Harley Quinn)", 2020 },
	{ "Spider-Man - Into the Spider-Verse (2018) {imdb-tt4633694}.mkv", "Spider-Man - Into the Spider-Verse", 2018 },
	{ "[Group] Akira [BD 1080p].mkv", "Akira", 0 },
	{ "Heat_1995.avi", "Heat", 1995 },
	{ "Am\xC3\xA9lie (2001).mkv", "Am\xC3\xA9lie", 2001 },
	{ "Dr. Strangelove (1964)", "Dr. Strangelove", 1964 },
	{ "Monsters, Inc. (2001)", "Monsters, Inc.", 2001 },
	{ "Paint It Black - TS.avi", "Paint It Black", 0 },
	{ "Cam (2018).mkv", "Cam", 2018 },
	{ "1080p.mkv", "1080p", 0 },
};

static const struct { const char *in, *title, *show; int season, ep; } EPS[] = {
	{ "The Office - S02E05 - Halloween.mkv", "Halloween", "The Office", 2, 5 },
	{ "The.Office.US.S02E05.Halloween.1080p.WEB-DL.DD5.1.H.264.mkv", "Halloween", "The Office US", 2, 5 },
	{ "show.s01e02.mkv", "Episode 2", "show", 1, 2 },
	{ "S01E01-E02 - Pilot.mkv", "Pilot", "", 1, 1 },
	{ "S01E01E02.mkv", "Episode 1", "", 1, 1 },
	{ "s01 e03 Third.mkv", "Third", "", 1, 3 },
	{ "1x04 Fourth.avi", "Fourth", "", 1, 4 },
	{ "Firefly 1x04 - Shindig.avi", "Shindig", "Firefly", 1, 4 },
	{ "Season 3 Episode 12 - Name.mp4", "Name", "", 3, 12 },
	{ "Episode 7.mkv", "Episode 7", "", -1, 7 },
	{ "Ep 07 The One.mkv", "The One", "", -1, 7 },
	{ "02 - Second.mkv", "Second", "", -1, 2 },
	{ "02. Second.mkv", "Second", "", -1, 2 },
	{ "02 Second.mkv", "Second", "", -1, 2 },
	{ "[Sub] Cowboy Bebop - 05 [1080p][ABCD1234].mkv", "Episode 5", "Cowboy Bebop", -1, 5 },
	{ "Show (2005) - S01E01 - Rose.mkv", "Rose", "Show", 1, 1 },
	{ "S00E01 - Christmas Special.mkv", "Christmas Special", "", 0, 1 },
	{ "Clip 1920x1080.mkv", "Clip 1920x1080", "", -1, 0 },
	{ "Behind the Scenes.mkv", "Behind the Scenes", "", -1, 0 },
	{ "24 Hours.mkv", "Hours", "", -1, 24 },     /* a number first is a number */
};

static const struct { const char *in; int n; } SEASONS[] = {
	{ "Season 01", 1 }, { "season 12", 12 }, { "S2", 2 }, { "Series 3", 3 }, { "Season.04", 4 },
	{ "Specials", 0 }, { "Season 0", 0 }, { "Extras", -1 }, { "The Office Season 5", 5 }, { "6", 6 },
	{ "Bonus S", -1 }, { "Season 2 (2006)", 2 },
};

/* ---- files made here ---- */

static unsigned char buf[4096];
static int len;
static void u(unsigned long long v, int n) { while (n--) buf[len++] = (unsigned char)(n < 8 ? v >> (8 * n) : 0); }
static void s(const char *t) { while (*t) buf[len++] = (unsigned char)*t++; }
static int box(const char *t) { int at = len; u(0, 4); s(t); return at; }
static void end(int at) { int n = len - at; for (int i = 0; i < 4; i++) buf[at + i] = (unsigned char)(n >> (24 - 8 * i)); }

static void mk_mp4(const char *cc, int w, int h)
{
	int moov, trak, mdia, minf, stbl, stsd, m, e;

	len = 0;
	m = box("ftyp"); s("isom"); u(0, 4); end(m);
	m = box("mdat"); u(0, 16 / 2); u(0, 8); end(m);
	moov = box("moov");
	m = box("mvhd"); u(0, 4); u(0, 8); u(1000, 4); u(5400000, 4); u(0, 80); end(m);
	for (int t = 0; t < 2; t++) {               /* the sound first: it must not be taken for the picture */
		trak = box("trak"); mdia = box("mdia"); minf = box("minf"); stbl = box("stbl"); stsd = box("stsd");
		u(0, 4); u(1, 4);
		e = len; u(0, 4); s(t ? cc : "mp4a"); u(1, 8);
		if (t) { u(0, 16 / 2); u(0, 8); u((unsigned)w, 2); u((unsigned)h, 2); u(0, 20 / 2); }
		else   { u(2, 8); u(2, 2); u(16, 2); u(48000, 4); u(0, 16 / 2); u(0, 8); }
		end(e); end(stsd); end(stbl); end(minf); end(mdia); end(trak);
	}
	end(moov);
}

static void el(unsigned id, int idn, int size) { u(id, idn); u(0x4000u | (unsigned)size, 2); }

static void mk_mkv(const char *codec, int w, int h)
{
	int cl = (int)strlen(codec), video = 2 * (1 + 2 + 2), track = (1 + 2 + 1) + (1 + 2 + cl) + (1 + 2 + video);
	double d = 5400000.0;
	unsigned long long db;

	memcpy(&db, &d, 8);
	len = 0;
	u(0x1A45DFA3, 4); u(0x84, 1); u(0, 4);
	u(0x18538067, 4); u(0x01FFFFFFFFFFFFFFull, 8);   /* a live recording's: size unknown */
	el(0x1549A966, 4, (3 + 2 + 3) + (2 + 2 + 8));
	el(0x2AD7B1, 3, 3); u(1000000, 3);
	el(0x4489, 2, 8); u(db, 8);
	el(0x1654AE6B, 4, 1 + 2 + track);
	el(0xAE, 1, track);
	el(0x83, 1, 1); u(1, 1);
	el(0x86, 1, cl); s(codec);
	el(0xE0, 1, video);
	el(0xB0, 1, 2); u((unsigned)w, 2);
	el(0xBA, 1, 2); u((unsigned)h, 2);
	u(0x1F43B675, 4); u(0x01FFFFFFFFFFFFFFull, 8);
}

static bool probe(int n, vn_probe_t *o)
{
	char p[] = "/tmp/vidname-XXXXXX";
	int fd = mkstemp(p);
	bool ok = fd >= 0 && write(fd, buf, (size_t)n) == n && vn_probe(p, o);

	if (fd >= 0) { close(fd); unlink(p); }
	return ok;
}

static bool heavy(const vn_probe_t *o, long kbps, int h264_h, int hevc_h)
{
	const vid_caps_t c = { .h264_h = h264_h, .hevc_h = hevc_h, .h264_kbps = 15000, .hevc_kbps = 8000 };

	return vn_heavy(o, kbps, &c);
}

int main(int argc, char **argv)
{
	vn_name n;
	vn_probe_t o;

	if (argc > 1) {
		for (int i = 1; i < argc; i++) {
			bool ok = vn_probe(argv[i], &o);

			printf("%s: %s %dx%d codec %d, %ld ms, %d fps%s\n", argv[i], ok ? "ok" : "--", o.w, o.h, o.codec, o.dur_ms, o.fps,
			       o.ten ? ", 10-bit" : "");
		}
		return 0;
	}
	for (size_t i = 0; i < sizeof MOVIES / sizeof *MOVIES; i++) {
		vn_movie(MOVIES[i].in, &n);
		OK(!strcmp(n.title, MOVIES[i].title) && n.year == MOVIES[i].year, "%s: [%s] %d", MOVIES[i].in, n.title, n.year);
	}
	for (size_t i = 0; i < sizeof EPS / sizeof *EPS; i++) {
		vn_episode(EPS[i].in, &n);
		OK(!strcmp(n.title, EPS[i].title) && !strcmp(n.show, EPS[i].show) && n.season == EPS[i].season &&
		   n.episode == EPS[i].ep, "%s: [%s] [%s] %d %d", EPS[i].in, n.title, n.show, n.season, n.episode);
	}
	for (size_t i = 0; i < sizeof SEASONS / sizeof *SEASONS; i++)
		OK(vn_season(SEASONS[i].in) == SEASONS[i].n, "%s: %d", SEASONS[i].in, vn_season(SEASONS[i].in));
	OK(vn_is_video("a.MKV") && vn_is_video("a.b.mp4") && !vn_is_video("a.srt") && !vn_is_video("mkv") &&
	   !vn_is_video("._a.mkv") && !vn_is_video(".mkv") && !vn_is_video("a.mkv.part"), "vn_is_video");
	OK(vn_cmp("The Office", "Office Space") < 0 && vn_cmp("Episode 2", "Episode 10") < 0 && vn_cmp("a", "B") < 0 &&
	   vn_cmp("x 007", "x 7") != 0 && vn_cmp("same", "same") == 0, "vn_cmp");

	mk_mp4("avc1", 1920, 1080);
	OK(probe(len, &o) && o.w == 1920 && o.h == 1080 && o.codec == VC_H264 && o.dur_ms == 5400000,
	   "mp4: %dx%d %d %ld", o.w, o.h, o.codec, o.dur_ms);
	OK(heavy(&o, 0, 720, 480) && !heavy(&o, 0, 1080, 480), "h264 1080 against 720, 1080");
	for (int k = 0; k < len; k++) (void)probe(k, &o);       /* cut anywhere: no hang, no crash */
	for (int k = 0; k < len; k++) { unsigned char was = buf[k]; buf[k] ^= 0xFF; (void)probe(len, &o); buf[k] = was; }
	mk_mp4("hvc1", 1920, 800);
	OK(probe(len, &o) && o.codec == VC_HEVC && heavy(&o, 0, 1080, 720) && !heavy(&o, 0, 0, 1080), "a wide hevc");
	mk_mkv("V_MPEG4/ISO/AVC", 1280, 720);
	OK(probe(len, &o) && o.w == 1280 && o.h == 720 && o.codec == VC_H264 && o.dur_ms == 5400000,
	   "mkv: %dx%d %d %ld", o.w, o.h, o.codec, o.dur_ms);
	OK(!heavy(&o, 0, 720, 0), "h264 720 against 720");
	for (int k = 0; k < len; k++) (void)probe(k, &o);
	for (int k = 0; k < len; k++) { unsigned char was = buf[k]; buf[k] ^= 0xFF; (void)probe(len, &o); buf[k] = was; }
	mk_mkv("V_MPEGH/ISO/HEVC", 1280, 720);
	OK(probe(len, &o) && heavy(&o, 0, 1080, 480), "hevc 720 against 480");
	mk_mkv("V_AV1", 1280, 720);
	OK(probe(len, &o) && o.codec == VC_AV1 && heavy(&o, 0, 1080, 480), "av1 is held to hevc's limit");
	o = (vn_probe_t){ .w = 1280, .h = 720, .codec = VC_HEVC, .fps = 24, .ten = true };
	OK(heavy(&o, 0, 1080, 720) && !heavy(&o, 0, 1080, 1080), "10-bit 720 against 720, 1080");
	{
		const vid_caps_t c = { .h264_h = 1080, .hevc_h = 720, .h264_kbps = 12000, .hevc_kbps = 5000, .hevc_ten_h = 720 };

		OK(!vn_heavy(&o, 5000, &c) && vn_heavy(&o, 5001, &c), "10-bit hevc 720 where the caps allow it, and hevc's bits");
		o.fps = 60;
		OK(vn_heavy(&o, 0, &c), "10-bit hevc 720 at 60 even there");
		o.fps = 24; o.w = 1920; o.h = 1080;
		OK(vn_heavy(&o, 0, &c), "10-bit hevc 1080");
		o.w = 1280; o.h = 720; o.codec = VC_AV1;
		OK(vn_heavy(&o, 0, &c), "10-bit av1 720: not measured");
	}
	{
		vid_caps_t c = { .h264_h = 1080, .hevc_h = 720, .h264_kbps = 12000, .hevc_kbps = 5000, .hw_kbps = 35000, .hw60_kbps = 25000 };

		o = (vn_probe_t){ .w = 1920, .h = 1080, .codec = VC_HEVC, .fps = 60 };
		OK(!vn_heavy(&o, 25000, &c) && vn_heavy(&o, 25001, &c), "hevc 1080 at 60 in the video engine, and its bits");
		o.codec = VC_H264;
		OK(!vn_heavy(&o, 25000, &c), "h264 too");
		o.fps = 24;
		OK(!vn_heavy(&o, 35000, &c) && vn_heavy(&o, 35001, &c), "more bits at 24");
		o.fps = 120;
		OK(vn_heavy(&o, 0, &c), "not at 120");
		o.fps = 24; o.w = 2560; o.h = 1440;
		OK(vn_heavy(&o, 0, &c), "nor 1440");
		o = (vn_probe_t){ .w = 1280, .h = 720, .codec = VC_HEVC, .fps = 24, .ten = true };
		OK(vn_heavy(&o, 0, &c), "10 bits are for the CPU");
		o = (vn_probe_t){ .w = 1920, .h = 1080, .codec = VC_VP9, .fps = 24 };
		OK(vn_heavy(&o, 0, &c), "and so is vp9");
		o.codec = VC_OTHER;
		OK(vn_heavy(&o, 12001, &c), "and mpeg2");
	}
	o = (vn_probe_t){ .w = 1920, .h = 1080, .codec = VC_H264, .fps = 60 };
	OK(heavy(&o, 0, 1080, 720), "1080 at 60");
	{
		vid_caps_t c = { .h264_h = 1080, .hevc_h = 1080, .h264_kbps = 12000, .hevc_kbps = 5000, .h264_60_h = 1080 };

		OK(!vn_heavy(&o, 12000, &c) && vn_heavy(&o, 12001, &c), "1080 at 60 where the caps allow it, and its bits");
		c.h264_60_kbps = 20000;
		OK(!vn_heavy(&o, 20000, &c) && vn_heavy(&o, 20001, &c), "1080 at 60: bits of its own");
		o.fps = 30;
		OK(!vn_heavy(&o, 12000, &c) && vn_heavy(&o, 12001, &c), "but not at 30");
		o.fps = 60; o.w = 1280; o.h = 720;
		OK(vn_heavy(&o, 12001, &c), "nor 720 at 60");
		o.w = 1920; o.h = 1080;
		o.fps = 120;
		OK(vn_heavy(&o, 0, &c), "1080 at 120");
		o.fps = 60; o.ten = true;
		OK(vn_heavy(&o, 0, &c), "10-bit 1080 at 60");
		o.ten = false; o.codec = VC_HEVC;
		OK(vn_heavy(&o, 0, &c), "hevc 1080 at 60");
		c.hevc_60_h = 1080;
		OK(!vn_heavy(&o, 5000, &c) && vn_heavy(&o, 5001, &c), "hevc 1080 at 60 where the caps allow it, and hevc's bits");
		o.ten = true;
		OK(vn_heavy(&o, 0, &c), "10-bit hevc 1080 at 60 even there");
		o.ten = false; o.fps = 120;
		OK(vn_heavy(&o, 0, &c), "hevc 1080 at 120");
		o.fps = 60; o.codec = VC_AV1;
		OK(vn_heavy(&o, 0, &c), "av1 1080 at 60: not measured");
		o.codec = VC_H264; o.w = 2560; o.h = 1440;
		OK(vn_heavy(&o, 0, &c), "1440 at 60");
		o.w = 1920; o.h = 1080;
	}
	o.fps = 30;
	OK(!heavy(&o, 0, 1080, 720), "1080 at 30");
	OK(vn_tall(1920, 1080) && vn_tall(1920, 800) && vn_tall(1440, 1080) && !vn_tall(1280, 720) && !vn_tall(1280, 536) &&
	   !vn_tall(960, 720) && !vn_tall(0, 0), "over 720p");
	o = (vn_probe_t){ .w = 1280, .h = 720, .codec = VC_H264, .fps = 60 };
	OK(!heavy(&o, 0, 1080, 720), "720 at 60");
	OK(!heavy(&o, 15000, 1080, 720) && heavy(&o, 15001, 1080, 720), "h264's most bits");
	o.codec = VC_HEVC; o.fps = 24;
	OK(!heavy(&o, 8000, 1080, 720) && heavy(&o, 8001, 1080, 720), "hevc's most bits");
	memset(buf, 0, sizeof buf);
	OK(!probe(100, &o) && !heavy(&o, 0, 0, 0), "zeros: unknown, and not heavy");

	if (fails) { printf("vidname-check: %d of %d FAILED\n", fails, runs); return 1; }
	printf("vidname-check: %d names and headers\n", runs);
	return 0;
}
