/* SPDX-License-Identifier: MIT */
/* Plex's films and shows (plorpos-b94k.4): the requests behind vidsrv.c, over
 * Muse's sign-in (plex.h). What to ask for, and what Plex does with it, was
 * measured on 1.43.6: ~/projects/misc/coding-team/plorpos-video/server.
 *
 * A conversion has the audio track and the subtitles saved on the server for the
 * item: one named in its address is not looked at (1.43.6, plorpos-b94k.35). So
 * a track the user picks is saved there first, as Plex's own apps do (choose);
 * nothing else changes what is saved. */
#if !defined(PLATFORM_MIYOO)
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "net.h"
#include "plex.h"
#include "vidsrv.h"

static vsrv *V;

/* Left out of listings: two thirds of a row's bytes. */
#define SLIM "excludeElements=Media,Genre,Country,Director,Writer,Role,Image,UltraBlurColors&excludeFields=summary,tagline"

/* H.264 level 3.1 with stereo AAC in MPEG-TS, whatever the source: without
 * the audio line Plex sends MP3. */
#define PROFILE \
	"add-transcode-target(type=videoProfile&context=streaming&protocol=hls&container=mpegts" \
	"&videoCodec=h264&audioCodec=aac&replace=true)" \
	"+add-limitation(scope=videoCodec&scopeName=h264&type=upperBound&name=video.level&value=%d&replace=true)" \
	"+add-limitation(scope=videoAudioCodec&scopeName=aac&type=upperBound&name=audio.channels&value=2" \
	"&onlyTranscodes=true&replace=true)"

static bool container(const char *b, size_t len, jsv *mc)
{
	return js_member(js_root(b, len), "MediaContainer", mc);
}

static long field(jsv o, const char *k)
{
	jsv v;
	char s[32];

	if (!js_member(o, k, &v)) return 0;
	return js_str(v, s, sizeof s) ? atol(s) : js_int(v);
}

/* An id is a number, and goes into addresses as one. */
static long key(const char *id) { return atol(id); }

/* The rows of a listing, all or a part of it. */
static int listing(const char *path, bool mixed, vid_item **rows, int *made, int *got, int *total)
{
	char *b;
	size_t len;
	jsv mc, md;
	int code = plex_call(path, &b, &len, 40);

	if (code == 200) {
		if (!b || !container(b, len, &mc)) code = -1;
		else {
			*total = (int)field(mc, "totalSize");
			if (js_member(mc, "Metadata", &md)) *made = vsrv_rows(md, vp_plex_item, mixed, rows, got);
		}
	}
	free(b);
	return code;
}

/* A server's films or shows: with one library of them its own listing, ten
 * times as quick as the one of everything (0.06 s a page against 0.6, 1,884
 * films); with more, /library/all, which sorts them together. */
static int whole(bool shows, char *out, size_t n)
{
	char *b, type[16];
	size_t len;
	jsv mc, ds, it = { 0 }, d, v;
	int code = plex_call("/library/sections", &b, &len, 15), libs = 0;
	long id = 0;

	if (code == 200 && b && container(b, len, &mc) && js_member(mc, "Directory", &ds))
		while (js_next(ds, &it, &d)) {
			type[0] = '\0';
			if (js_member(d, "type", &v)) js_str(v, type, sizeof type);
			if (!strcmp(type, shows ? "show" : "movie")) { libs++; id = field(d, "key"); }
		}
	free(b);
	if (libs == 1) snprintf(out, n, "/library/sections/%ld/all", id);
	else snprintf(out, n, libs ? "/library/all" : "");
	return code;
}

static int page(vid_list_kind k, const char *parent, vid_sort by, int start, int n, vid_item **rows, int *made, int *got, int *total)
{
	/* Which listing, kept from a list's first page to its last: by the thread
	 * reading it, as two lists can be on their way at once. */
	static _Thread_local char from[80];
	static const char *const BY[VSO_COUNT] = { "titleSort", "year:desc,titleSort", "addedAt:desc,titleSort" };
	char path[500], what[140];
	int code;

	switch (k) {
	case VL_MOVIES: case VL_SHOWS:
		if (!start && (code = whole(k == VL_SHOWS, from, sizeof from)) != 200) return code;
		if (!from[0]) return 200;                  /* no such library: an empty list */
		snprintf(what, sizeof what, "%s?type=%d&sort=%s&", from, k == VL_MOVIES ? 1 : 2, BY[by]);
		break;
	case VL_CONTINUE: snprintf(what, sizeof what, "/hubs/home/continueWatching?"); break;
	default:          snprintf(what, sizeof what, "/library/metadata/%ld/children?", key(parent)); break;
	}
	snprintf(path, sizeof path, "%s" SLIM "&X-Plex-Container-Start=%d&X-Plex-Container-Size=%d", what, start, n);
	return listing(path, k == VL_CONTINUE, rows, made, got, total);
}

static int items(const vid_item *want, int n, vid_item **rows, int *made)
{
	char path[2000];
	int i, got = 0, total = 0;
	size_t o = (size_t)snprintf(path, sizeof path, "/library/metadata/");

	for (i = 0; i < n && o < 1500; i++) o += (size_t)snprintf(path + o, sizeof path - o, "%s%ld", i ? "," : "", key(want[i].id));
	snprintf(path + o, sizeof path - o, "?" SLIM);
	return listing(path, true, rows, made, &got, &total);
}

/* /library/metadata/<id>, its one element. */
static int metadata(long id, char **b, jsv *e)
{
	char path[80];
	size_t len;
	jsv mc, md, it = { 0 };
	int code;

	snprintf(path, sizeof path, "/library/metadata/%ld", id);
	code = plex_call(path, b, &len, 20);
	if (code == 200 && !(*b && container(*b, len, &mc) && js_member(mc, "Metadata", &md) && js_next(md, &it, e)))
		code = -1;
	return code;
}

static int item(const char *id, vid_item *it, char *show, size_t sn, vp_media *m, int max, int *nm)
{
	char *b;
	jsv e, v;
	int code = metadata(key(id), &b, &e);

	*nm = 0;
	show[0] = '\0';
	if (code == 200) {
		if (!vp_plex_item(e, false, it)) code = -1;
		else {
			if (js_member(e, "grandparentThumb", &v)) js_str(v, show, sn);
			*nm = vp_plex_media(e, m, max);
		}
	}
	free(b);
	return code;
}

/* With Media, unlike a listing for the screen: its sizes are why this is asked. */
static int season(const char *id, vsrv_each_fn each, void *arg)
{
	char path[200], *b;
	size_t len;
	jsv mc, md;
	int code;

	snprintf(path, sizeof path, "/library/metadata/%ld/children?excludeElements=Genre,Country,Director,Writer,Role,Image,"
	         "UltraBlurColors&excludeFields=summary,tagline", key(id));
	code = plex_call(path, &b, &len, 40);
	if (code == 200) {
		if (!b || !container(b, len, &mc)) code = -1;
		else if (js_member(mc, "Metadata", &md)) vsrv_each(md, vp_plex_item, vp_plex_media, each, arg);
	}
	free(b);
	return code;
}

/* Where the server is, and a path of its own there. False with no answer. */
static bool address(const char *path, char *url, size_t n)
{
	char base[256];
	bool local, relay;

	return plex_where(base, sizeof base, &local, &relay) &&
	       snprintf(url, n, "%s%s", base, path) < (int)n;
}

static int hdr(char *out, size_t n) { plex_auth(out, n); return 1; }

static int poster(const char *thumb, const char *dest)
{
	char enc[700], path[900], url[1200], h[200];
	const char *hs[1] = { h };
	int code, rc;

	net_urlencode(thumb, enc, sizeof enc);
	snprintf(path, sizeof path, "/photo/:/transcode?width=240&height=360&minSize=1&upscale=0&format=jpeg&url=%s", enc);
	if (!address(path, url, sizeof url)) return 0;
	plex_auth(h, sizeof h);
	code = net_fetch_from(url, hs, 1, dest, 0, &rc, 5, 30, NULL, NULL, NULL);
	return code == 200 && rc != 0 ? 0 : code;
}

/* With the token: the file's own address takes nothing less. */
static bool direct(const char *id, const vp_media *m, const char *sid, char *url, size_t n)
{
	char h[200], path[600];

	(void)id; (void)sid;
	plex_auth(h, sizeof h);
	snprintf(path, sizeof path, "%s?X-Plex-Token=%s", m->part, h + strlen("X-Plex-Token: "));
	return address(path, url, n);
}

static bool file(const char *id, const vp_media *m, char *url, size_t n)
{
	char path[400];

	(void)id;
	snprintf(path, sizeof path, "%s?download=1", m->part);
	return address(path, url, n);
}

static bool sub(const char *id, const vp_media *m, const vp_sub *u, char *url, size_t n)
{
	(void)id; (void)m;
	return u->key[0] && address(u->key, url, n);
}

static bool slow(void)
{
	char base[256];
	bool local, relay;

	return plex_where(base, sizeof base, &local, &relay) && relay;
}

/* Saved for the item, unless it is already. The same request with an id the
 * file does not have answers 400. */
static int choose(const vp_media *m, const char *sub)
{
	static const char PARTS[] = "/library/parts/";
	const char *aud = m->ask_aud, *on = "";
	char path[160];
	int i, n;

	for (i = 0; i < m->naud; i++) if (m->aud[i].chosen && !strcmp(m->aud[i].id, aud)) aud = "";
	for (i = 0; i < m->nsub; i++) if (m->sub[i].chosen) on = m->sub[i].id;
	if (sub && !strcmp(sub, on)) sub = NULL;
	if (!aud[0] && !sub) return 200;
	if (strncmp(m->part, PARTS, sizeof PARTS - 1)) return -1;
	n = snprintf(path, sizeof path, "%s%ld?allParts=1", PARTS, atol(m->part + sizeof PARTS - 1));
	if (aud[0]) n += snprintf(path + n, sizeof path - (size_t)n, "&audioStreamID=%s", aud);
	if (sub) snprintf(path + n, sizeof path - (size_t)n, "&subtitleStreamID=%s", sub[0] ? sub : "0");
	return plex_put(path, 10);
}

/* The decision first, always, with the very parameters of the start: without
 * it the start answers 400 as often as not. The playlist's segments need no
 * token, only the session's name, so the player is given none. */
static int open_conv(const char *id, const vp_media *m, int mi, const vid_caps_t *c, const char *sub,
                     vsrv_sess *s, char *url, size_t n, char *why, size_t wn)
{
	char base[256], ask[600], prof[1400], *q = malloc(3000), *path = malloc(3100), *b = NULL;
	bool local, relay;
	size_t len;
	int code = -1;
	jsv mc;

	(void)m;
	if (!q || !path) goto out;
	if (!plex_where(base, sizeof base, &local, &relay)) { code = 0; goto out; }
	vsrv_new_sid(s->sid, sizeof s->sid);
	snprintf(ask, sizeof ask, PROFILE, vp_level(c->w, c->h));
	net_urlencode(ask, prof, sizeof prof);
	snprintf(q, 3000, "hasMDE=1&path=%%2Flibrary%%2Fmetadata%%2F%ld&mediaIndex=%d&partIndex=0&protocol=hls&fastSeek=1"
	         "&directPlay=0&directStream=1&directStreamAudio=1&videoResolution=%dx%d&maxVideoBitrate=%d"
	         "&videoQuality=100&subtitles=%s&audioBoost=100&location=%s&offset=0"
	         "&session=%s&X-Plex-Session-Identifier=%s&X-Plex-Client-Identifier=%s&X-Plex-Product=plorpOS"
	         "&X-Plex-Platform=Chrome&X-Plex-Client-Profile-Extra=%s",
	         key(id), mi, c->w, c->h, c->kbps, sub && !sub[0] ? "none" : "burn", local ? "lan" : "wan",
	         s->sid, s->sid, plex_client(), prof);
	snprintf(path, 3100, "/video/:/transcode/universal/decision?%s", q);
	code = plex_call(path, &b, &len, 30);
	if (code == 200 && b && container(b, len, &mc)) {
		long d = field(mc, "generalDecisionCode");

		/* 1xxx: it can. Else its own words: the one place that says that a
		 * pass is needed away from home. */
		if (d >= 2000) {
			jsv v;

			if (js_member(mc, "generalDecisionText", &v)) js_str(v, why, wn);
			if (!why[0]) snprintf(why, wn, "The server cannot convert this");
			code = 403;
		}
	}
	if (code == 200 && snprintf(url, n, "%s/video/:/transcode/universal/start.m3u8?%s", base, q) >= (int)n) code = -1;
out:
	free(b); free(q); free(path);
	return code;
}

static int close_conv(const char *sid)
{
	char path[160];

	snprintf(path, sizeof path, "/video/:/transcode/universal/stop?session=%s", sid);
	return plex_call(path, NULL, NULL, 8);
}

static int timeline(const char *id, const char *state, long at_ms, long len_ms, const char *sid, const char *more)
{
	char path[500];

	snprintf(path, sizeof path, "/:/timeline?ratingKey=%ld&key=%%2Flibrary%%2Fmetadata%%2F%ld&state=%s&time=%ld&duration=%ld"
	         "&identifier=com.plexapp.plugins.library%s%s%s", key(id), key(id), state, at_ms, len_ms,
	         sid[0] ? "&X-Plex-Session-Identifier=" : "", sid, more);
	return plex_call(path, NULL, NULL, 6);
}

static int report(const vsrv_report *r)
{
	return timeline(r->id, r->what == VR_STOPPED ? "stopped" : r->what == VR_PAUSED ? "paused" : "playing",
	                r->at_ms, r->len_ms, r->sid, "");
}

static int scrobble(const char *id, bool on)
{
	char path[160];

	snprintf(path, sizeof path, "/:/%s?identifier=com.plexapp.plugins.library&key=%ld", on ? "scrobble" : "unscrobble", key(id));
	return plex_call(path, NULL, NULL, 10);
}

/* The timeline of a play that passes 90 % has counted it already: marked again
 * it would be two views. No place left and a view says so. */
static int watched(const char *id, bool on)
{
	char *b = NULL;
	jsv e;
	bool has = on && metadata(key(id), &b, &e) == 200 && field(e, "viewCount") > 0 && !field(e, "viewOffset");

	free(b);
	return has ? 200 : scrobble(id, on);
}

static int late(const char *id, vsrv_late what, long at_ms, long len_ms, long when)
{
	char *b, more[60];
	jsv e;
	int code = metadata(key(id), &b, &e);
	bool newer = code == 200 && field(e, "lastViewedAt") > when;

	free(b);
	if (code != 200 || newer) return code;
	if (what != VT_PLACE) return scrobble(id, what == VT_WATCHED);
	snprintf(more, sizeof more, "&offline=1&updated=%ld", when);
	return timeline(id, "stopped", at_ms, len_ms, "", more);
}

/* The first row of a folder that comes after `after` (its index). */
static int later(long folder, vid_kind kind, int after, vid_item *out)
{
	char path[300];
	vid_item *r = NULL;
	int made = 0, got = 0, total = 0, i, best = -1, code;

	snprintf(path, sizeof path, "/library/metadata/%ld/children?" SLIM, folder);
	code = listing(path, false, &r, &made, &got, &total);
	for (i = 0; code == 200 && i < made; i++) {
		int x = kind == VK_SEASON ? r[i].season : r[i].episode;

		if (r[i].kind == kind && x > after && (best < 0 || x < (kind == VK_SEASON ? r[best].season : r[best].episode))) best = i;
	}
	if (best >= 0) *out = r[best];
	free(r);
	return code != 200 ? code : best >= 0 ? 200 : 404;
}

/* The next of its season, else the first of the next season that has one.
 * Nothing follows the specials. */
static int next(const char *id, vid_item *out)
{
	char *b;
	jsv e;
	long season, show;
	int ep, sn, code = metadata(key(id), &b, &e);

	if (code != 200) { free(b); return code; }
	season = field(e, "parentRatingKey");
	show = field(e, "grandparentRatingKey");
	ep = (int)field(e, "index");
	sn = (int)field(e, "parentIndex");
	free(b);
	if ((code = later(season, VK_EPISODE, ep, out)) != 404 || !sn) return code;
	for (;;) {
		vid_item s;

		if ((code = later(show, VK_SEASON, sn, &s)) != 200) return code;
		if ((code = later(key(s.id), VK_EPISODE, -1, out)) != 404) return code;
		sn = s.season;
	}
}

static bool downloads(void) { return plex_allow_sync() != 0; }
static bool poster_cb(const char *thumb, const char *base) { return vsrv_poster_fetch(V, thumb, base); }

static const vsrv_ops OPS = {
	.name = "Plex", .tag = "plex", .dir = "plex", .muse = plex_src, .ready = plex_has_server, .identity = plex_identity,
	.poster_cb = poster_cb, .page = page, .items = items, .item = item, .poster = poster, .direct = direct, .file = file, .slow = slow,
	.choose = choose, .open = open_conv, .close = close_conv, .sub = sub, .hdr = hdr, .no_answer = plex_no_answer, .downloads = downloads,
	.report = report, .watched = watched, .late = late, .next = next, .season = season,
};

VSRV_SRC(V, "Plex");

void vid_plex_init(const char *card, const char *shared) { V = vsrv_new(&OPS, card, shared); }
const vid_src *vid_plex(void) { return &SRC; }

const vid_src *vid_server_of(const char *path, vid_item *out)
{
	if (V && vsrv_owns_file(V, path, out)) return &SRC;
	return vid_jellyfin_owns(path, out) ? vid_jellyfin() : NULL;
}

#endif
