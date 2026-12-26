/* SPDX-License-Identifier: MIT */
/* Jellyfin's films and shows (plorpos-b94k.5): the requests behind vidsrv.c,
 * over Muse's sign-in (jellyfin.h). Written against 12.4.0. */
#if !defined(PLATFORM_MIYOO)
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "jellyfin.h"
#include "jfparse.h"
#include "net.h"
#include "vidsrv.h"

static vsrv *V;

#define ART "&enableImageTypes=Primary&imageTypeLimit=1"

static void field(jsv o, const char *k, char *out, size_t n)
{
	jsv v;

	out[0] = '\0';
	if (js_member(o, k, &v)) js_str(v, out, n);
}

static bool get(const char *path, char **b, jsv *root, int *code, int timeout_s)
{
	size_t len;

	*code = jellyfin_call("GET", path, NULL, b, &len, timeout_s);
	if (*code != 200) return false;
	if (!*b) { *code = -1; return false; }
	*root = js_root(*b, len);
	return true;
}

static int listing(const char *path, bool mixed, vid_item **rows, int *made, int *got, int *total)
{
	char *b = NULL;
	jsv root, items, v;
	int code;

	if (get(path, &b, &root, &code, 60)) {
		if (js_member(root, "TotalRecordCount", &v)) *total = (int)js_int(v);
		if (js_member(root, "Items", &items)) *made = vsrv_rows(items, vp_jf_item, mixed, rows, got);
	}
	free(b);
	return code;
}

/* In progress, then what comes next of shows not in progress: Plex's one list
 * is two here. */
static int cont(vid_item **rows, int *made, int *got)
{
	char path[300];
	vid_item *nx = NULL, *r;
	int code, n2 = 0, g2 = 0, tot = 0, i, k;

	snprintf(path, sizeof path, "/UserItems/Resume?userId=%s&mediaTypes=Video&limit=40" ART, jellyfin_user_id());
	if ((code = listing(path, true, rows, made, got, &tot)) != 200) return code;
	snprintf(path, sizeof path, "/Shows/NextUp?userId=%s&limit=40&enableResumable=false" ART, jellyfin_user_id());
	if ((code = listing(path, true, &nx, &n2, &g2, &tot)) == 200 && n2 && (r = realloc(*rows, sizeof *r * (size_t)(*made + n2)))) {
		int had = *made;

		*rows = r;
		for (i = 0; i < n2; i++) {
			for (k = 0; k < had && strcmp(r[k].id, nx[i].id); k++) {}
			if (k == had) r[(*made)++] = nx[i];
		}
		*got += g2;
	}
	free(nx);
	return code;
}

static int page(vid_list_kind k, const char *parent, vid_sort by, int start, int n, vid_item **rows, int *made, int *got, int *total)
{
	static const char *const BY[VSO_COUNT] = {
		"SortName,ProductionYear&sortOrder=Ascending",
		"ProductionYear,SortName&sortOrder=Descending,Ascending",
		"DateCreated,SortName&sortOrder=Descending,Ascending",
	};
	char path[600];
	const char *u = jellyfin_user_id();

	switch (k) {
	case VL_CONTINUE:
		if (start) return 200;
		return cont(rows, made, got);
	/* No parentId: the libraries of the server as one sorted list. The count
	 * is asked for once, it costs a pass over the library. */
	case VL_MOVIES: case VL_SHOWS:
		snprintf(path, sizeof path, "/Items?userId=%s&includeItemTypes=%s&recursive=true&sortBy=%s&fields=DateCreated"
		         "&startIndex=%d&limit=%d&enableTotalRecordCount=%s" ART,
		         u, k == VL_MOVIES ? "Movie" : "Series", BY[by], start, n, start ? "false" : "true");
		break;
	case VL_SEASONS:
		if (start) return 200;
		snprintf(path, sizeof path, "/Shows/%s/Seasons?userId=%s&fields=ChildCount" ART, parent, u);
		break;
	default:
		if (start) return 200;
		/* A season's id alone is enough: it is its episodes' folder. */
		snprintf(path, sizeof path, "/Shows/%s/Episodes?userId=%s&seasonId=%s" ART, parent, u, parent);
		break;
	}
	return listing(path, false, rows, made, got, total);
}

static int items(const vid_item *want, int n, vid_item **rows, int *made)
{
	char path[2000];
	int i, got = 0, total = 0;
	size_t o = (size_t)snprintf(path, sizeof path, "/Items?userId=%s&fields=DateCreated,ChildCount" ART "&ids=", jellyfin_user_id());

	for (i = 0; i < n && o + sizeof want->id < sizeof path; i++)
		o += (size_t)snprintf(path + o, sizeof path - o, "%s%s", i ? "," : "", want[i].id);
	return listing(path, true, rows, made, &got, &total);
}

static int item(const char *id, vid_item *it, char *show, size_t sn, vp_media *m, int max, int *nm)
{
	char path[200], sid[48], tag[80], *b = NULL;
	jsv e;
	int code;

	*nm = 0;
	show[0] = '\0';
	snprintf(path, sizeof path, "/Items/%s?userId=%s", id, jellyfin_user_id());
	if (get(path, &b, &e, &code, 20)) {
		if (!vp_jf_item(e, false, it)) code = 404;
		else {
			field(e, "SeriesId", sid, sizeof sid);
			field(e, "SeriesPrimaryImageTag", tag, sizeof tag);
			if (sid[0] && tag[0]) snprintf(show, sn, "%s/%s", sid, tag);
			*nm = vp_jf_media(e, m, max);
		}
	}
	free(b);
	return code;
}

static int season(const char *id, vsrv_each_fn each, void *arg)
{
	char path[300], *b = NULL;
	jsv root, items;
	int code;

	snprintf(path, sizeof path, "/Shows/%s/Episodes?userId=%s&seasonId=%s&fields=MediaSources" ART, id, jellyfin_user_id(), id);
	if (get(path, &b, &root, &code, 60) && js_member(root, "Items", &items)) vsrv_each(items, vp_jf_item, vp_jf_media, each, arg);
	free(b);
	return code;
}

static bool address(const char *path, char *url, size_t n)
{
	char base[256];

	return jellyfin_where(base, sizeof base) && snprintf(url, n, "%s%s", base, path) < (int)n;
}

static int hdr(char *out, size_t n) { jellyfin_auth(out, n); return 1; }

/* thumb: "<item id>/<tag>". */
static int poster(const char *thumb, const char *dest)
{
	char path[400], url[700], h[512];
	const char *hs[1] = { h }, *tag = strchr(thumb, '/');
	int code, rc;

	if (!tag) return 404;
	snprintf(path, sizeof path, "/Items/%.*s/Images/Primary?fillWidth=240&fillHeight=360&quality=85&format=Jpg&tag=%s",
	         (int)(tag - thumb), thumb, tag + 1);
	if (!address(path, url, sizeof url)) return 0;
	jellyfin_auth(h, sizeof h);
	code = net_fetch_from(url, hs, 1, dest, 0, &rc, 5, 30, NULL, NULL, NULL);
	return code == 200 && rc != 0 ? 0 : code;
}

static bool direct(const char *id, const vp_media *m, const char *sid, char *url, size_t n)
{
	char path[500];

	snprintf(path, sizeof path, "/Videos/%s/stream?static=true&mediaSourceId=%s&playSessionId=%s&ApiKey=%s",
	         id, m->id, sid, jellyfin_token());
	return address(path, url, n);
}

/* A version's file by the version's own id: the item's is its first. */
static bool file(const char *id, const vp_media *m, char *url, size_t n)
{
	char path[200];

	(void)id;
	snprintf(path, sizeof path, "/Items/%s/Download", m->id);
	return address(path, url, n);
}

static bool sub(const char *id, const vp_media *m, const vp_sub *u, char *url, size_t n)
{
	char path[300];

	snprintf(path, sizeof path, "/Videos/%s/%s/Subtitles/%s/0/Stream.%s", id, m->id, u->id, u->ext);
	return address(path, url, n);
}

static bool slow(void) { return false; }

/* Every subtitle burned in, by its index; MediaSourceId always, or the server
 * uses the first track whatever was asked. Asked for here a track is not kept:
 * the server saves the ones that a report names, so ours name none. */
static int open_conv(const char *id, const vp_media *m, int mi, const vid_caps_t *c, const char *sub,
                     vsrv_sess *s, char *url, size_t n, char *why, size_t wn)
{
	char path[160], body[2000], base[256], err[48], aud[48] = "", *turl = NULL, *b = NULL;
	long bps = c->kbps * 1000L;
	int code = -1;
	size_t len;
	jsv root, ms, it = { 0 }, e;

	(void)mi;
	snprintf(path, sizeof path, "/Items/%s/PlaybackInfo?userId=%s", id, jellyfin_user_id());
	if (m->ask_aud[0]) snprintf(aud, sizeof aud, "\"AudioStreamIndex\":%d,", atoi(m->ask_aud));
	snprintf(body, sizeof body,
	         "{\"UserId\":\"%s\",\"MediaSourceId\":\"%s\",\"MaxStreamingBitrate\":%ld,%s"
	         "\"SubtitleStreamIndex\":%d,\"EnableDirectPlay\":false,\"EnableDirectStream\":false,"
	         "\"AllowVideoStreamCopy\":false,\"AllowAudioStreamCopy\":false,"
	         "\"DeviceProfile\":{\"MaxStreamingBitrate\":%ld,\"DirectPlayProfiles\":[],"
	         "\"TranscodingProfiles\":[{\"Type\":\"Video\",\"Container\":\"ts\",\"Protocol\":\"hls\",\"VideoCodec\":\"h264\","
	         "\"AudioCodec\":\"aac\",\"MaxAudioChannels\":\"2\",\"Context\":\"Streaming\"}],"
	         "\"CodecProfiles\":[{\"Type\":\"Video\",\"Codec\":\"h264\",\"Conditions\":["
	         "{\"Condition\":\"LessThanEqual\",\"Property\":\"Width\",\"Value\":\"%d\"},"
	         "{\"Condition\":\"LessThanEqual\",\"Property\":\"Height\",\"Value\":\"%d\"},"
	         "{\"Condition\":\"LessThanEqual\",\"Property\":\"VideoLevel\",\"Value\":\"%d\"}]}],"
	         "\"SubtitleProfiles\":[{\"Format\":\"srt\",\"Method\":\"Encode\"},{\"Format\":\"subrip\",\"Method\":\"Encode\"},"
	         "{\"Format\":\"ass\",\"Method\":\"Encode\"},{\"Format\":\"ssa\",\"Method\":\"Encode\"},"
	         "{\"Format\":\"vtt\",\"Method\":\"Encode\"},{\"Format\":\"pgssub\",\"Method\":\"Encode\"},"
	         "{\"Format\":\"dvdsub\",\"Method\":\"Encode\"}]}}",
	         jellyfin_user_id(), m->id, bps, aud, sub && sub[0] ? atoi(sub) : -1, bps, c->w, c->h, vp_level(c->w, c->h));
	code = jellyfin_call("POST", path, body, &b, &len, 30);
	if (code != 200) goto out;
	code = -1;
	if (!b || !(turl = malloc(4096))) goto out;
	root = js_root(b, len);
	field(root, "ErrorCode", err, sizeof err);
	field(root, "PlaySessionId", s->sid, sizeof s->sid);
	turl[0] = '\0';
	if (js_member(root, "MediaSources", &ms) && js_next(ms, &it, &e)) field(e, "TranscodingUrl", turl, 4096);
	if (err[0] || !turl[0] || !s->sid[0]) {
		snprintf(why, wn, "%s", !strcmp(err, "NotAllowed") ? "This account may not play this" : "The server cannot convert this");
		goto out;
	}
	if (!jellyfin_where(base, sizeof base)) { code = 0; goto out; }
	code = snprintf(url, n, "%s%s", base, turl) < (int)n ? 200 : -1;
out:
	free(b);
	if (turl) memset(turl, 0, 4096);
	free(turl);
	return code;
}

static int close_conv(const char *sid)
{
	char path[260];

	snprintf(path, sizeof path, "/Videos/ActiveEncodings?deviceId=%s&playSessionId=%s", jellyfin_device(), sid);
	return jellyfin_call("DELETE", path, NULL, NULL, NULL, 8);
}

static int report(const vsrv_report *r)
{
	static const char *const WHERE[] = {
		[VR_START] = "", [VR_PLAYING] = "/Progress", [VR_PAUSED] = "/Progress", [VR_STOPPED] = "/Stopped"
	};
	char path[60], body[600], more[240] = "";

	snprintf(path, sizeof path, "/Sessions/Playing%s", WHERE[r->what]);
	if (r->sid[0]) snprintf(more, sizeof more, ",\"PlaySessionId\":\"%s\"", r->sid);
	snprintf(body, sizeof body, "{\"ItemId\":\"%s\",\"MediaSourceId\":\"%s\",\"PositionTicks\":%lld,\"IsPaused\":%s,"
	         "\"CanSeek\":true,\"PlayMethod\":\"%s\"%s}", r->id, r->src[0] ? r->src : r->id, (long long)r->at_ms * 10000,
	         r->what == VR_PAUSED ? "true" : "false", r->conv ? "Transcode" : "DirectPlay", more);
	return jellyfin_call("POST", path, body, NULL, NULL, 6);
}

static int watched(const char *id, bool on)
{
	char path[200];

	snprintf(path, sizeof path, "/UserPlayedItems/%s?userId=%s", id, jellyfin_user_id());
	return jellyfin_call(on ? "POST" : "DELETE", path, NULL, NULL, NULL, 10);
}

static int late(const char *id, vsrv_late what, long at_ms, long len_ms, long when)
{
	char path[200], body[200], iso[48], *b = NULL;
	jsv e, ud;
	int code;
	bool newer = false;

	(void)len_ms;
	snprintf(path, sizeof path, "/Items/%s?userId=%s", id, jellyfin_user_id());
	if (get(path, &b, &e, &code, 15) && js_member(e, "UserData", &ud)) {
		field(ud, "LastPlayedDate", iso, sizeof iso);
		newer = vp_iso(iso) > when;
	}
	free(b);
	if (code != 200 || newer) return code;
	if (what != VT_PLACE) return watched(id, what == VT_WATCHED);
	jf_iso(when, iso, sizeof iso);
	snprintf(path, sizeof path, "/UserItems/%s/UserData?userId=%s", id, jellyfin_user_id());
	snprintf(body, sizeof body, "{\"PlaybackPositionTicks\":%lld,\"LastPlayedDate\":\"%s\"}", (long long)at_ms * 10000, iso);
	return jellyfin_call("POST", path, body, NULL, NULL, 10);
}

/* The show's episodes from this one on, in its order over all its seasons.
 * Nothing follows the specials. */
static int next(const char *id, vid_item *out)
{
	char path[400], show[48] = "", season[48] = "", *b = NULL;
	vid_item me, *r = NULL;
	jsv e;
	int code, made = 0, got = 0, total = 0, i, n;

	snprintf(path, sizeof path, "/Items/%s?userId=%s", id, jellyfin_user_id());
	if (get(path, &b, &e, &code, 15)) {
		field(e, "SeriesId", show, sizeof show);
		field(e, "SeasonId", season, sizeof season);
		if (!vp_jf_item(e, false, &me) || !show[0]) code = 404;
	}
	free(b);
	if (code != 200) return code;
	/* Its own season first: a server with a large library took 2.8 s over a
	 * whole show and 0.1 s over a season. The show is asked at a season's end. */
	for (int whole = 0; whole < 2; whole++) {
		if (!whole && !season[0]) continue;
		n = snprintf(path, sizeof path, "/Shows/%s/Episodes?userId=%s&startItemId=%s&limit=12" ART, show, jellyfin_user_id(), id);
		if (!whole) snprintf(path + n, sizeof path - n, "&seasonId=%s", season);
		code = listing(path, false, &r, &made, &got, &total);
		for (i = 0; code == 200 && i < made; i++) {
			if (!strcmp(r[i].id, id) || (!me.season) != (!r[i].season)) continue;
			*out = r[i];
			free(r);
			return 200;
		}
		free(r);
		r = NULL;
		made = got = total = 0;
		if (code != 200) return code;
	}
	return 404;
}

static bool downloads(void)
{
	char *b = NULL;
	jsv root, p, v;
	int code;
	bool may = true;

	if (get("/Users/Me", &b, &root, &code, 10) && js_member(root, "Policy", &p) &&
	    js_member(p, "EnableContentDownloading", &v)) may = js_is_true(v);
	free(b);
	return may;
}

static void identity(char *out, size_t n) { snprintf(out, n, "%s/%s", jellyfin_server_id(), jellyfin_user_id()); }
static bool poster_cb(const char *thumb, const char *base) { return vsrv_poster_fetch(V, thumb, base); }

static const vsrv_ops OPS = {
	.name = "Jellyfin", .tag = "jellyfin", .dir = "jellyfin", .muse = jellyfin_src, .ready = jellyfin_has_server,
	.identity = identity, .poster_cb = poster_cb, .burns = true, .page = page, .items = items, .item = item, .poster = poster,
	.direct = direct, .file = file, .slow = slow, .open = open_conv, .close = close_conv, .sub = sub, .hdr = hdr,
	.no_answer = jellyfin_no_answer, .downloads = downloads, .report = report, .watched = watched, .late = late,
	.next = next, .season = season,
};

VSRV_SRC(V, "Jellyfin");

void vid_jellyfin_init(const char *card, const char *shared) { V = vsrv_new(&OPS, card, shared); }
const vid_src *vid_jellyfin(void) { return &SRC; }
bool vid_jellyfin_owns(const char *path, vid_item *out) { return V && vsrv_owns_file(V, path, out); }

#endif
