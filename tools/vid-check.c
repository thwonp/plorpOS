/* SPDX-License-Identifier: MIT */
/* Host check for src/vidparse.c (plorpos-b94k.4-.6): Plex's and Jellyfin's
 * replies read into rows and media, the choice between playing a file and
 * having it converted, HLS playlists, a download's name and its journal. The
 * replies are their servers' shapes (Plex 1.43.6, Jellyfin 12.4.0) with
 * names and ids made up. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/vidparse.h"

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static jsv J(const char *s) { return js_root(s, strlen(s)); }

static void plex_items(void)
{
	vid_item it;

	CHECK(vp_plex_item(J("{\"ratingKey\":\"501\",\"type\":\"movie\",\"title\":\"A \\\"Film\\\"\\tof\",\"viewOffset\":200424,"
	                     "\"lastViewedAt\":1775889851,\"year\":1989,\"thumb\":\"/library/metadata/501/thumb/17\","
	                     "\"duration\":6101937}"), false, &it), "a film");
	CHECK(it.kind == VK_MOVIE && !strcmp(it.id, "501") && !strcmp(it.title, "A \"Film\" of") && it.year == 1989 &&
	      it.at_ms == 200424 && it.dur_ms == 6101937 && !it.watched && !strcmp(it.thumb, "/library/metadata/501/thumb/17"),
	      "film: %s '%s' %d %ld", it.id, it.title, it.year, it.at_ms);
	{
		const char *ep = "{\"ratingKey\":\"700\",\"type\":\"episode\",\"title\":\"Pilot\",\"grandparentTitle\":\"Show\",\"index\":8,"
		                 "\"parentIndex\":52,\"viewOffset\":10,\"viewCount\":1,\"thumb\":\"/e\",\"grandparentThumb\":\"/s\",\"duration\":5}";

		CHECK(vp_plex_item(J(ep), false, &it) && it.kind == VK_EPISODE && it.season == 52 && it.episode == 8 &&
		      !strcmp(it.show, "Show") && !strcmp(it.thumb, "/e") && it.watched, "episode");
		CHECK(vp_plex_item(J(ep), true, &it) && !strcmp(it.thumb, "/s"), "its show's poster: %s", it.thumb);
	}
	CHECK(vp_plex_item(J("{\"ratingKey\":9,\"type\":\"show\",\"title\":\"S\",\"leafCount\":8,\"viewedLeafCount\":8,\"duration\":99}"),
	                   false, &it) && it.kind == VK_SHOW && it.count == 8 && it.watched && !it.dur_ms && !strcmp(it.id, "9"), "show");
	CHECK(vp_plex_item(J("{\"ratingKey\":\"10\",\"type\":\"season\",\"title\":\"Season 2\",\"parentTitle\":\"S\",\"index\":2,"
	                     "\"leafCount\":15,\"viewedLeafCount\":3}"), false, &it) && it.season == 2 && it.count == 15 && !it.watched &&
	      !strcmp(it.show, "S"), "season");
	CHECK(!vp_plex_item(J("{\"key\":\"/library/metadata/9/allLeaves\",\"title\":\"All episodes\"}"), false, &it), "no key");
	CHECK(!vp_plex_item(J("{\"ratingKey\":\"3\",\"type\":\"artist\"}"), false, &it), "an artist");
}

static void jf_items(void)
{
	vid_item it;
	const char *ep = "{\"Name\":\"Pilot\",\"Id\":\"e1\",\"Type\":\"Episode\",\"RunTimeTicks\":600640000,\"IndexNumber\":2,"
	                 "\"ParentIndexNumber\":0,\"SeriesName\":\"Show\",\"SeriesId\":\"s1\",\"SeriesPrimaryImageTag\":\"st\","
	                 "\"UserData\":{\"PlaybackPositionTicks\":250000000,\"Played\":false},\"ImageTags\":{\"Primary\":\"et\"},"
	                 "\"LocationType\":\"FileSystem\"}";

	CHECK(vp_jf_item(J(ep), false, &it) && it.kind == VK_EPISODE && it.dur_ms == 60064 && it.at_ms == 25000 && it.season == 0 &&
	      it.episode == 2 && !strcmp(it.thumb, "e1/et"), "episode %ld %ld %s", it.dur_ms, it.at_ms, it.thumb);
	CHECK(vp_jf_item(J(ep), true, &it) && !strcmp(it.thumb, "s1/st"), "its show's poster: %s", it.thumb);
	CHECK(vp_jf_item(J("{\"Name\":\"M\",\"Id\":\"m1\",\"Type\":\"Movie\",\"ProductionYear\":2001,\"UserData\":{\"Played\":true},"
	                   "\"ImageTags\":{}}"), false, &it) && it.kind == VK_MOVIE && it.watched && it.year == 2001 && !it.thumb[0], "film");
	CHECK(!vp_jf_item(J("{\"Name\":\"Gone\",\"Id\":\"e2\",\"Type\":\"Episode\",\"LocationType\":\"Virtual\"}"), false, &it), "a missing episode");
	CHECK(vp_jf_item(J("{\"Name\":\"Season 1\",\"Id\":\"x\",\"Type\":\"Season\",\"IndexNumber\":1,\"ChildCount\":6,\"SeriesId\":\"s1\",\"LocationType\":\"Virtual\","
	                   "\"SeriesName\":\"Show\",\"SeriesPrimaryImageTag\":\"st\"}"), false, &it) && it.season == 1 && it.count == 6 &&
	      !strcmp(it.thumb, "s1/st"), "season without its own art or folder");
	CHECK(!vp_jf_item(J("{\"Name\":\"Season 9\",\"Id\":\"y\",\"Type\":\"Season\",\"IndexNumber\":9,\"ChildCount\":0,"
	                    "\"LocationType\":\"Virtual\"}"), false, &it), "a season with nothing in it");
}

static void rows(void)
{
	vid_item a = { .kind = VK_EPISODE, .id = "77", .title = "T", .show = "", .thumb = "/t", .year = 1, .season = 2,
	               .episode = 3, .count = 4, .dur_ms = 5, .at_ms = 6, .added = 7, .watched = true }, b;
	char buf[600];
	FILE *f = fmemopen(buf, sizeof buf, "w");

	vp_row_write(f, &a);
	fclose(f);
	CHECK(vp_row_read(buf, &b) && !memcmp(&a, &b, sizeof a), "a row and back");
	f = fmemopen(buf, sizeof buf, "w");
	vp_row_write(f, &a);
	fclose(f);
	buf[strlen(buf) - 3] = '\0';
	CHECK(!vp_row_read(buf, &b), "a line cut short");
	snprintf(buf, sizeof buf, "0\t9\tOld\t\t/t\t1999\t0\t0\t0\t5\t6\t1\t.\n");
	CHECK(vp_row_read(buf, &b) && b.watched && !b.added && b.year == 1999, "a line from before there was a date");
	CHECK(vp_iso("2026-12-21T17:04:00.1234567Z") == 1797872640, "date %ld", vp_iso("2026-12-21T17:04:00.1234567Z"));
	CHECK(vp_iso("") == 0, "no date");
}

static const vid_caps_t CAPS = { 640, 480, 1500, 1080, 720, 12000, 5000, 0, 0, 0, 0, 0 };

/* A season's listing: no Stream in it. */
static void listed(void)
{
	static vp_media m[VP_MEDIA];
	bool heavy;
	int n = vp_plex_media(J("{\"Media\":[{\"width\":1920,\"height\":1080,\"videoCodec\":\"hevc\",\"videoProfile\":\"main 10\",\"videoFrameRate\":\"24p\","
	                        "\"container\":\"mkv\",\"bitrate\":4000,\"Part\":[{\"key\":\"/p\",\"size\":7000000000}]}]}"), m, VP_MEDIA);

	CHECK(n == 1 && m[0].depth == 10 && m[0].fps == 24 && m[0].size == 7000000000LL, "%d: %d bits, %g fps", n, m[0].depth, m[0].fps);
	CHECK(vp_original(m, n, &CAPS, &heavy) == 0 && heavy, "over the limits");
	n = vp_plex_media(J("{\"Media\":[{\"width\":1280,\"height\":720,\"videoCodec\":\"h264\",\"videoProfile\":\"high\",\"videoFrameRate\":\"PAL\","
	                    "\"container\":\"mkv\",\"bitrate\":3000,\"Part\":[{\"key\":\"/p\",\"size\":5}]}]}"), m, VP_MEDIA);
	CHECK(vp_original(m, n, &CAPS, &heavy) == 0 && !heavy && m[0].depth == 8, "within them");
}

static void media(void)
{
	static vp_media m[VP_MEDIA];
	bool direct;
	int n = vp_plex_media(J(
		"{\"Media\":[{\"width\":3840,\"height\":1600,\"videoCodec\":\"hevc\",\"container\":\"mkv\",\"bitrate\":18000,\"duration\":100,"
		"\"Part\":[{\"key\":\"/library/parts/1/1/file.mkv\",\"size\":7865779769,\"container\":\"mkv\",\"Stream\":["
		"{\"id\":1,\"streamType\":1,\"bitDepth\":10,\"frameRate\":23.976,\"colorTrc\":\"smpte2084\"}]}]},"
		"{\"width\":1920,\"height\":800,\"videoCodec\":\"h264\",\"container\":\"mkv\",\"bitrate\":9000,\"duration\":100,"
		"\"Part\":[{\"key\":\"/library/parts/2/1/file.mkv\",\"size\":5,\"Stream\":["
		"{\"id\":2,\"streamType\":1,\"bitDepth\":8,\"frameRate\":23.976},{\"id\":3,\"streamType\":2,\"languageCode\":\"eng\",\"displayTitle\":\"English\",\"selected\":true},"
		"{\"id\":4,\"streamType\":3,\"codec\":\"pgs\",\"displayTitle\":\"English\",\"selected\":true},"
		"{\"id\":5,\"streamType\":3,\"codec\":\"srt\",\"key\":\"/library/streams/5\",\"extendedDisplayTitle\":\"Dansk\"}]}]}]}"), m, VP_MEDIA);

	CHECK(n == 2 && m[0].hdr && m[0].depth == 10 && m[0].size == 7865779769LL, "two versions, HDR");
	CHECK(m[1].nsub == 2 && m[1].sub[0].chosen && !m[1].sub[0].external && !m[1].sub[0].ext[0], "the disc's own subtitle");
	CHECK(m[1].naud == 1 && m[1].aud[0].chosen && !strcmp(m[1].aud[0].id, "3") && !strcmp(m[1].aud[0].lang, "eng"), "its sound");
	CHECK(m[1].sub[1].external && !strcmp(m[1].sub[1].ext, "srt") && !strcmp(m[1].sub[1].key, "/library/streams/5"), "the file beside it");
	CHECK(vp_pick(m, n, &CAPS, &direct) == 1 && direct, "the version that plays is taken");
	CHECK(vp_pick(m, 1, &CAPS, &direct) == 0 && !direct, "HDR alone is converted");

	n = vp_jf_media(J("{\"MediaSources\":[{\"Id\":\"v1\",\"Protocol\":\"File\",\"VideoType\":\"VideoFile\",\"Container\":\"mov,mp4,m4a\","
		"\"Size\":10,\"Bitrate\":4000000,\"RunTimeTicks\":3000000000,\"DefaultSubtitleStreamIndex\":0,\"DefaultAudioStreamIndex\":3,\"MediaStreams\":["
		"{\"Type\":\"Audio\",\"Index\":2,\"Language\":\"eng\",\"DisplayTitle\":\"English\"},{\"Type\":\"Audio\",\"Index\":3,\"Language\":\"spa\"},"
		"{\"Type\":\"Subtitle\",\"Index\":0,\"Codec\":\"subrip\",\"IsExternal\":true,\"DisplayTitle\":\"Eng\"},"
		"{\"Type\":\"Video\",\"Index\":1,\"Codec\":\"h264\",\"Width\":1920,\"Height\":1080,\"BitDepth\":8,\"RealFrameRate\":23.976,"
		"\"VideoRange\":\"SDR\",\"IsInterlaced\":false},{\"Type\":\"Video\",\"Codec\":\"mjpeg\",\"Width\":1,\"Height\":1}]}]}"), m, VP_MEDIA);
	CHECK(n == 1 && !strcmp(m[0].container, "mov") && !strcmp(m[0].vcodec, "h264") && m[0].kbps == 4000 && m[0].dur_ms == 300000,
	      "jellyfin: %s %s %d %ld", m[0].container, m[0].vcodec, m[0].kbps, m[0].dur_ms);
	CHECK(m[0].nsub == 1 && m[0].sub[0].chosen && m[0].sub[0].external, "its subtitle");
	CHECK(m[0].naud == 2 && !m[0].aud[0].chosen && m[0].aud[1].chosen && !strcmp(m[0].aud[1].id, "3") && !strcmp(m[0].aud[0].lang, "eng"), "its sound");
	CHECK(vp_direct(&m[0], &CAPS), "plays as it is");
	{
		vid_caps_t less = CAPS;

		less.h264_h = less.hevc_h = 0;           /* Convert Videos: Always */
		CHECK(!vp_direct(&m[0], &less), "converted for less traffic");
	}
}

static void decision(void)
{
	const struct { const char *what; vp_media m; bool yes, never; } T[] = {
		{ "1080p h264", { .container = "mkv", .vcodec = "h264", .w = 1920, .h = 1080, .depth = 8, .fps = 24, .parts = 1 }, true, true },
		{ "1088 lines", { .container = "mkv", .vcodec = "h264", .w = 1920, .h = 1088, .depth = 8, .fps = 24, .parts = 1 }, true, true },
		{ "1080p60 h264", { .container = "mkv", .vcodec = "h264", .w = 1920, .h = 1080, .depth = 8, .fps = 60, .parts = 1 }, false, true },
		{ "10-bit h264", { .container = "mkv", .vcodec = "h264", .w = 640, .h = 360, .depth = 10, .fps = 24, .parts = 1 }, false, true },
		{ "720p hevc", { .container = "mp4", .vcodec = "hevc", .w = 1280, .h = 720, .depth = 8, .fps = 24, .parts = 1 }, true, true },
		{ "720p 10-bit hevc", { .container = "mp4", .vcodec = "hevc", .w = 1280, .h = 720, .depth = 10, .fps = 24, .parts = 1 }, false, true },
		{ "480p 10-bit hevc", { .container = "mp4", .vcodec = "hevc", .w = 852, .h = 480, .depth = 10, .fps = 24, .parts = 1 }, true, true },
		{ "a wide 1080p hevc", { .container = "mkv", .vcodec = "hevc", .w = 1920, .h = 700, .depth = 8, .fps = 24, .parts = 1 }, false, true },
		{ "av1", { .container = "mkv", .vcodec = "av1", .w = 640, .h = 360, .depth = 8, .fps = 24, .parts = 1 }, false, true },
		{ "a dvd's folder", { .container = "", .vcodec = "mpeg2video", .w = 720, .h = 480, .depth = 8, .fps = 30, .parts = 1 }, false, false },
		{ "interlaced", { .container = "ts", .vcodec = "h264", .w = 1920, .h = 1080, .depth = 8, .fps = 25, .parts = 1, .interlaced = true }, false, true },
		{ "in two files", { .container = "avi", .vcodec = "mpeg4", .w = 640, .h = 360, .depth = 8, .fps = 24, .parts = 2 }, false, false },
		{ "720p60 h264", { .container = "mkv", .vcodec = "h264", .w = 1280, .h = 720, .depth = 8, .fps = 59.94, .parts = 1 }, true, true },
		{ "720p hevc of 6 Mbit/s", { .container = "mkv", .vcodec = "hevc", .w = 1280, .h = 720, .depth = 8, .fps = 24, .kbps = 6000, .parts = 1 }, false, true },
		{ "a disc's bit rate", { .container = "mkv", .vcodec = "h264", .w = 1920, .h = 1080, .depth = 8, .fps = 24, .kbps = 32000, .parts = 1 }, false, true },
		{ "vp8", { .container = "webm", .vcodec = "vp8", .w = 640, .h = 360, .depth = 8, .fps = 24, .parts = 1 }, false, false },
		{ "a wmv", { .container = "asf", .vcodec = "mpeg4", .w = 640, .h = 360, .depth = 8, .fps = 24, .parts = 1 }, false, false },
		{ "4K HDR", { .container = "mkv", .vcodec = "hevc", .w = 3840, .h = 2160, .depth = 10, .fps = 24, .kbps = 70000, .parts = 1, .hdr = true }, false, true },
		{ "size unknown", { .container = "mkv", .vcodec = "h264", .depth = 8, .parts = 1 }, false, true },
	};

	vid_caps_t any = CAPS;

	any.h264_h = any.hevc_h = VN_NO_LIMIT;        /* Convert Videos: Never */
	for (size_t i = 0; i < sizeof T / sizeof T[0]; i++) CHECK(vp_direct(&T[i].m, &CAPS) == T[i].yes, "%s", T[i].what);
	for (size_t i = 0; i < sizeof T / sizeof T[0]; i++) CHECK(vp_direct(&T[i].m, &any) == T[i].never, "never: %s", T[i].what);
	{
		vid_caps_t sixty = CAPS;
		vp_media m = T[2].m;

		sixty.h264_60_h = 1080;               /* the A133P's */
		sixty.h264_60_kbps = 20000;           /* for a card: not over Wi-Fi */
		CHECK(vp_direct(&m, &sixty), "1080p60 as it is, where the player holds it");
		m.kbps = sixty.h264_kbps + 1;
		CHECK(!vp_direct(&m, &sixty), "not over the bit rate");
		m.kbps = 0; snprintf(m.vcodec, sizeof m.vcodec, "hevc"); m.h = 720; m.w = 1280;
		CHECK(vp_direct(&m, &sixty), "720p60 hevc as before");
		sixty.hw_kbps = sixty.hw60_kbps = 25000;             /* the video engine */
		m.w = 1920; m.h = 1080; m.kbps = 12000;
		CHECK(vp_direct(&m, &sixty), "1080p60 hevc in the video engine");
		m.kbps = 12001;
		CHECK(!vp_direct(&m, &sixty), "but no more than Wi-Fi is trusted with");
		sixty.h264_h = sixty.hevc_h = sixty.hw_kbps = sixty.hw60_kbps = 0;
		m = T[2].m;
		CHECK(!vp_direct(&m, &sixty), "Convert Videos: Always");
	}
	CHECK(vp_level(1280, 720) == 31 && vp_level(1024, 768) == 31 && vp_level(1920, 1080) == 40 && vp_level(1600, 1440) == 50, "levels");
}

/* Download Original, and a play with Convert Videos on Never. */
static void original(void)
{
	const vp_media hd = { .container = "mkv", .vcodec = "h264", .w = 1280, .h = 720, .depth = 8, .fps = 24, .parts = 1 };
	const vp_media uhd = { .container = "mkv", .vcodec = "hevc", .w = 3840, .h = 2160, .depth = 10, .fps = 24, .kbps = 70000, .parts = 1, .hdr = true };
	const vp_media wmv = { .container = "asf", .vcodec = "wmv3", .w = 640, .h = 360, .depth = 8, .fps = 24, .parts = 1 };
	const vp_media both[] = { uhd, wmv, hd }, over[] = { wmv, uhd };
	bool heavy;

	CHECK(vp_original(&hd, 1, &CAPS, &heavy) == 0 && !heavy, "within the limits");
	CHECK(vp_original(&uhd, 1, &CAPS, &heavy) == 0 && heavy, "over them: asked about, and had");
	CHECK(vp_original(&wmv, 1, &CAPS, &heavy) == -1, "nothing the player opens");
	CHECK(vp_original(both, 3, &CAPS, &heavy) == 2 && !heavy, "the version that plays before the tallest");
	CHECK(vp_original(over, 2, &CAPS, &heavy) == 1 && heavy, "the one it opens");
}

static void hls(void)
{
	const char *master = "#EXTM3U\r\n#EXT-X-STREAM-INF:BANDWIDTH=576000,RESOLUTION=638x340\r\nsession/a/base/index.m3u8\r\n";
	const char *list = "#EXTM3U\n#EXT-X-TARGETDURATION:8\n#EXTINF:8, nodesc\n00000.ts\n#EXTINF:8, nodesc\n00001.ts\n#EXTINF:4.5,\n00002.ts\n#EXT-X-ENDLIST\n";
	char u[200];
	long ms = -1;

	CHECK(vp_hls_variant(master, u, sizeof u) && !strcmp(u, "session/a/base/index.m3u8"), "variant '%s'", u);
	CHECK(!vp_hls_variant(list, u, sizeof u), "a media playlist has none");
	CHECK(vp_hls_segment(list, 2, u, sizeof u, &ms) == 3 && !strcmp(u, "00002.ts") && ms == 16000, "segment %s at %ld", u, ms);
	CHECK(vp_hls_at(list, 0) == 0 && vp_hls_at(list, 8000) == 1 && vp_hls_at(list, 15999) == 1 && vp_hls_at(list, 99999) == 2, "a time's segment");
	vp_url_join("http://h:1/v/t/start.m3u8?a=/x/y", "session/a/i.m3u8", u, sizeof u);
	CHECK(!strcmp(u, "http://h:1/v/t/session/a/i.m3u8"), "beside: %s", u);
	vp_url_join("http://h:1/v/t/start.m3u8", "/abs?u=http://o/", u, sizeof u);
	CHECK(!strcmp(u, "http://h:1/abs?u=http://o/"), "from the root: %s", u);
	vp_url_join("http://h:1/v", "https://o/x", u, sizeof u);
	CHECK(!strcmp(u, "https://o/x"), "elsewhere: %s", u);
}

static void names(void)
{
	vid_item m = { .kind = VK_MOVIE, .title = "What? A/B: \"C\".", .year = 2004 };
	vid_item e = { .kind = VK_EPISODE, .title = "..Pilot", .show = "The Show", .season = 2, .episode = 5 };
	char p[400], s[8];

	vp_dest(&m, p, sizeof p);
	CHECK(!strcmp(p, "Videos/Movies/What_ A_B_ _C_ (2004)"), "%s", p);
	vp_dest(&e, p, sizeof p);
	CHECK(!strcmp(p, "Videos/TV Shows/The Show/Season 2/The Show - S02E05 - Pilot"), "%s", p);
	e.season = 0;
	vp_dest(&e, p, sizeof p);
	CHECK(!strcmp(p, "Videos/TV Shows/The Show/Specials/The Show - S00E05 - Pilot"), "%s", p);
	memset(m.title, 'x', sizeof m.title - 1);
	memset(e.show, 'y', sizeof e.show - 1);
	memset(e.title, 'z', sizeof e.title - 1);
	vp_dest(&e, p, sizeof p);
	CHECK(strlen(strrchr(p, '/')) < 240 && strlen(p) < sizeof p - 1, "a long name fits: %zu", strlen(p));
	vp_safe_name("abcde\xc3\xa9", s, 7);            /* the cut falls inside the last letter */
	CHECK(!strcmp(s, "abcde"), "cut whole: '%s'", s);
	vp_safe_name("abcd\xc3\xa9", s, 7);
	CHECK(!strcmp(s, "abcd\xc3\xa9"), "kept whole: '%s'", s);
	vp_safe_name(" ..", s, sizeof s);
	CHECK(!strcmp(s, "_"), "nothing left: '%s'", s);
}

static void journal(void)
{
	const char *t = "h 38\n4 1000 32000\n8 2000 64000\n12 3000 96000\n";
	int n, k;
	long long len;
	long ms;

	CHECK(vp_journal(t, 5000, &n, &k, &len, &ms) && n == 38 && k == 12 && len == 3000 && ms == 96000, "the last stretch");
	CHECK(vp_journal(t, 2999, &n, &k, &len, &ms) && k == 8 && len == 2000 && ms == 64000, "a file shorter than the journal says");
	CHECK(!vp_journal(t, 10, &n, &k, &len, &ms) && k == 0 && len == 0, "nothing of it left");
	CHECK(vp_journal("h 38\n4 1000 32000\n8 20", 5000, &n, &k, &len, &ms) && k == 4, "a line cut short");
	CHECK(vp_journal("h 38 854x480 2000\n4 1000 32000\n", 5000, &n, &k, &len, &ms) && n == 38 && k == 4, "with its quality");
	CHECK(!vp_journal("o /library/parts/1 55\n", 5000, &n, &k, &len, &ms), "another kind of download's");
	CHECK(!vp_journal("", 0, &n, &k, &len, &ms), "empty");
}

int main(void)
{
	plex_items();
	jf_items();
	rows();
	media();
	listed();
	decision();
	original();
	hls();
	names();
	journal();
	printf(fails ? "%d failed\n" : "vid: replies, play decision, playlists, names and journal ok\n", fails);
	return fails != 0;
}
