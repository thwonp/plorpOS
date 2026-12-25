/* SPDX-License-Identifier: MIT */
/* See vidparse.h. */
#if !defined(PLATFORM_MIYOO)
#include "vidparse.h"

#include "vidname.h"

#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>

/* A field sent as a number or, on Plex, sometimes as a string. */
static double num(jsv o, const char *k)
{
	jsv v;
	char s[32];

	if (!js_member(o, k, &v)) return 0;
	if (js_str(v, s, sizeof s)) return atof(s);
	return js_num(v);
}

static void str(jsv o, const char *k, char *out, size_t n)
{
	jsv v;

	out[0] = '\0';
	if (js_member(o, k, &v)) js_str(v, out, n);
}

static bool yes(jsv o, const char *k)
{
	jsv v;
	char s[8];

	if (!js_member(o, k, &v)) return false;
	if (js_str(v, s, sizeof s)) return !strcmp(s, "1") || !strcmp(s, "true");
	return js_is_true(v) || js_num(v) == 1;
}

static void clean(char *s)
{
	for (; *s; s++) if (*s == '\t' || *s == '\n' || *s == '\r') *s = ' ';
}

static void item_clean(vid_item *it) { clean(it->id); clean(it->title); clean(it->show); clean(it->thumb); }

/* ---- items ---- */

bool vp_plex_item(jsv o, bool mixed, vid_item *it)
{
	char type[16];

	memset(it, 0, sizeof *it);
	str(o, "type", type, sizeof type);
	str(o, "ratingKey", it->id, sizeof it->id);
	if (!it->id[0]) {
		long k = (long)num(o, "ratingKey");

		if (k <= 0) return false;
		snprintf(it->id, sizeof it->id, "%ld", k);
	}
	if (!strcmp(type, "movie")) it->kind = VK_MOVIE;
	else if (!strcmp(type, "show")) it->kind = VK_SHOW;
	else if (!strcmp(type, "season")) it->kind = VK_SEASON;
	else if (!strcmp(type, "episode")) it->kind = VK_EPISODE;
	else return false;
	str(o, "title", it->title, sizeof it->title);
	str(o, "thumb", it->thumb, sizeof it->thumb);
	it->year = (int)num(o, "year");
	it->dur_ms = (long)num(o, "duration");
	it->at_ms = (long)num(o, "viewOffset");
	it->watched = num(o, "viewCount") > 0;
	it->added = (long)num(o, "addedAt");
	switch (it->kind) {
	case VK_EPISODE:
		str(o, "grandparentTitle", it->show, sizeof it->show);
		if (mixed) str(o, "grandparentThumb", it->thumb, sizeof it->thumb);
		it->season = (int)num(o, "parentIndex");
		it->episode = (int)num(o, "index");
		break;
	case VK_SEASON:
		str(o, "parentTitle", it->show, sizeof it->show);
		it->season = (int)num(o, "index");
		/* fall through */
	case VK_SHOW:
		it->count = (int)num(o, "leafCount");
		it->watched = it->count > 0 && num(o, "viewedLeafCount") >= it->count;
		it->dur_ms = 0;                        /* a typical episode's: not the row's own */
		break;
	default: break;
	}
	item_clean(it);
	return true;
}

/* "<item id>/<tag>" of a picture, "" without one. */
static void jf_thumb(const char *id, const char *tag, char *out, size_t n)
{
	if (!id[0] || !tag[0] || snprintf(out, n, "%s/%s", id, tag) >= (int)n) out[0] = '\0';
}

bool vp_jf_item(jsv o, bool mixed, vid_item *it)
{
	char type[24], tag[80] = "", loc[24], sid[48], stag[80];
	jsv v;

	memset(it, 0, sizeof *it);
	str(o, "Type", type, sizeof type);
	str(o, "Id", it->id, sizeof it->id);
	str(o, "LocationType", loc, sizeof loc);
	if (!it->id[0]) return false;
	if (!strcmp(type, "Movie")) it->kind = VK_MOVIE;
	else if (!strcmp(type, "Series")) it->kind = VK_SHOW;
	else if (!strcmp(type, "Season")) it->kind = VK_SEASON;
	else if (!strcmp(type, "Episode")) it->kind = VK_EPISODE;
	else return false;
	/* An episode or film known but not there. A season is "virtual" merely
	 * for having no folder of its own: it stays unless it is empty. */
	if (!strcmp(loc, "Virtual") && (it->kind != VK_SEASON || num(o, "ChildCount") <= 0)) return false;
	str(o, "Name", it->title, sizeof it->title);
	it->year = (int)num(o, "ProductionYear");
	str(o, "DateCreated", tag, sizeof tag);
	it->added = vp_iso(tag);
	tag[0] = '\0';
	it->dur_ms = (long)(num(o, "RunTimeTicks") / 10000);
	if (js_member(o, "ImageTags", &v)) str(v, "Primary", tag, sizeof tag);
	jf_thumb(it->id, tag, it->thumb, sizeof it->thumb);
	if (js_member(o, "UserData", &v)) {
		it->at_ms = (long)(num(v, "PlaybackPositionTicks") / 10000);
		it->watched = yes(v, "Played");
	}
	if (it->kind == VK_EPISODE || it->kind == VK_SEASON) {
		str(o, "SeriesName", it->show, sizeof it->show);
		str(o, "SeriesId", sid, sizeof sid);
		str(o, "SeriesPrimaryImageTag", stag, sizeof stag);
		if (stag[0] && ((mixed && it->kind == VK_EPISODE) || !it->thumb[0]))
			jf_thumb(sid, stag, it->thumb, sizeof it->thumb);
	}
	if (it->kind == VK_EPISODE) {
		it->season = (int)num(o, "ParentIndexNumber");
		it->episode = (int)num(o, "IndexNumber");
	} else if (it->kind == VK_SEASON) {
		it->season = (int)num(o, "IndexNumber");
		it->count = (int)num(o, "ChildCount");
	}
	if (it->kind == VK_SEASON || it->kind == VK_SHOW) it->dur_ms = 0;
	item_clean(it);
	return true;
}

void vp_row_write(FILE *f, const vid_item *it)
{
	fprintf(f, "%d\t%s\t%s\t%s\t%s\t%d\t%d\t%d\t%d\t%ld\t%ld\t%d\t%ld\t.\n", (int)it->kind, it->id, it->title,
	        it->show, it->thumb, it->year, it->season, it->episode, it->count, it->dur_ms, it->at_ms, it->watched, it->added);
}

bool vp_row_read(char *line, vid_item *it)
{
	char *f[VP_ROW_FIELDS];
	int n = 0;

	memset(it, 0, sizeof *it);
	line[strcspn(line, "\r\n")] = '\0';
	for (f[n++] = line; n < VP_ROW_FIELDS && (line = strchr(line, '\t')); f[n++] = line) *line++ = '\0';
	/* The last field is a mark: a line cut short by a power-off has none. */
	if (n < VP_ROW_FIELDS - 1 || strcmp(f[n - 1], ".") || !f[1][0]) return false;
	it->kind = (vid_kind)atoi(f[0]);
	if ((int)it->kind < VK_MOVIE || it->kind > VK_EPISODE) return false;
	snprintf(it->id, sizeof it->id, "%s", f[1]);
	snprintf(it->title, sizeof it->title, "%s", f[2]);
	snprintf(it->show, sizeof it->show, "%s", f[3]);
	snprintf(it->thumb, sizeof it->thumb, "%s", f[4]);
	it->year = atoi(f[5]);
	it->season = atoi(f[6]);
	it->episode = atoi(f[7]);
	it->count = atoi(f[8]);
	it->dur_ms = atol(f[9]);
	it->at_ms = atol(f[10]);
	it->watched = atoi(f[11]) != 0;
	if (n == VP_ROW_FIELDS) it->added = atol(f[12]);
	return true;
}

long vp_iso(const char *s)
{
	struct tm t = { 0 };

	if (sscanf(s, "%d-%d-%dT%d:%d:%d", &t.tm_year, &t.tm_mon, &t.tm_mday, &t.tm_hour, &t.tm_min, &t.tm_sec) != 6)
		return 0;
	t.tm_year -= 1900;
	t.tm_mon -= 1;
	return (long)timegm(&t);
}

/* ---- media ---- */

/* A text subtitle's codec as a file extension, "" for a picture one. */
static const char *sub_ext(const char *codec)
{
	if (!strcasecmp(codec, "srt") || !strcasecmp(codec, "subrip")) return "srt";
	if (!strcasecmp(codec, "ass") || !strcasecmp(codec, "ssa")) return "ass";
	if (!strcasecmp(codec, "vtt") || !strcasecmp(codec, "webvtt")) return "vtt";
	return "";
}

static void first_token(const char *s, char *out, size_t n)
{
	size_t l = strcspn(s, ",");

	snprintf(out, n, "%.*s", (int)(l < n ? l : n - 1), s);
}

static void plex_track(jsv s, vp_sub *u)
{
	snprintf(u->id, sizeof u->id, "%ld", (long)num(s, "id"));
	str(s, "extendedDisplayTitle", u->label, sizeof u->label);
	if (!u->label[0]) str(s, "displayTitle", u->label, sizeof u->label);
	str(s, "languageCode", u->lang, sizeof u->lang);
	u->chosen = yes(s, "selected");
}

static void jf_track(jsv s, long chosen, vp_sub *u)
{
	long ix = (long)num(s, "Index");

	snprintf(u->id, sizeof u->id, "%ld", ix);
	str(s, "DisplayTitle", u->label, sizeof u->label);
	str(s, "Language", u->lang, sizeof u->lang);
	u->chosen = chosen >= 0 && ix == chosen;
}

int vp_plex_media(jsv item, vp_media *out, int max)
{
	jsv media, mi = { 0 }, me;
	int n = 0;

	if (!js_member(item, "Media", &media)) return 0;
	while (n < max && js_next(media, &mi, &me)) {
		vp_media *m = &out[n];
		jsv parts, pi = { 0 }, p, part = { 0 }, st, si = { 0 }, s;
		char cont[64], prof[24];

		memset(m, 0, sizeof *m);
		str(me, "container", cont, sizeof cont);
		first_token(cont, m->container, sizeof m->container);
		str(me, "videoCodec", m->vcodec, sizeof m->vcodec);
		m->w = (int)num(me, "width");
		m->h = (int)num(me, "height");
		m->kbps = (int)num(me, "bitrate");
		m->dur_ms = (long)num(me, "duration");
		/* A listing has no Streams, which know better: "main 10", "60p". */
		str(me, "videoProfile", prof, sizeof prof);
		m->depth = strstr(prof, "10") ? 10 : 8;
		str(me, "videoFrameRate", prof, sizeof prof);
		m->fps = atoi(prof);
		if (!js_member(me, "Part", &parts)) continue;
		while (js_next(parts, &pi, &p)) if (!m->parts++) part = p;
		if (!m->parts) continue;
		str(part, "key", m->part, sizeof m->part);
		if (!m->part[0]) continue;
		m->size = (long long)num(part, "size");
		if (js_member(part, "Stream", &st))
			while (js_next(st, &si, &s)) {
				int type = (int)num(s, "streamType");

				if (type == 1) {
					char trc[24], scan[16];

					m->depth = num(s, "bitDepth") > 0 ? (int)num(s, "bitDepth") : 8;
					m->fps = num(s, "frameRate");
					str(s, "colorTrc", trc, sizeof trc);
					str(s, "scanType", scan, sizeof scan);
					m->hdr = !strcmp(trc, "smpte2084") || !strcmp(trc, "arib-std-b67") || yes(s, "DOVIPresent");
					m->interlaced = !strcmp(scan, "interlaced");
				} else if (type == 2 && m->naud < VP_AUDS) {
					plex_track(s, &m->aud[m->naud++]);
				} else if (type == 3 && m->nsub < VP_SUBS) {
					vp_sub *u = &m->sub[m->nsub];
					char codec[16];

					plex_track(s, u);
					str(s, "codec", codec, sizeof codec);
					snprintf(u->ext, sizeof u->ext, "%s", sub_ext(codec));
					str(s, "key", u->key, sizeof u->key);
					u->external = u->key[0] != '\0';
					m->nsub++;
				}
			}
		n++;
	}
	return n;
}

int vp_jf_media(jsv item, vp_media *out, int max)
{
	jsv media, mi = { 0 }, me;
	int n = 0;

	if (!js_member(item, "MediaSources", &media)) return 0;
	while (n < max && js_next(media, &mi, &me)) {
		vp_media *m = &out[n];
		jsv st, si = { 0 }, s, v;
		char cont[64], vt[16], proto[16];
		long def = -1, defa = -1;
		bool strm;

		memset(m, 0, sizeof *m);
		str(me, "Id", m->id, sizeof m->id);
		if (!m->id[0]) continue;
		str(me, "Container", cont, sizeof cont);
		first_token(cont, m->container, sizeof m->container);
		str(me, "VideoType", vt, sizeof vt);
		str(me, "Protocol", proto, sizeof proto);
		strm = proto[0] && strcmp(proto, "File");
		m->parts = (vt[0] && strcmp(vt, "VideoFile")) || strm ? 2 : 1;      /* a disc's folder, a link: not one file */
		m->size = (long long)num(me, "Size");
		m->kbps = (int)(num(me, "Bitrate") / 1000);
		m->dur_ms = (long)(num(me, "RunTimeTicks") / 10000);
		m->depth = 8;
		if (js_member(me, "DefaultSubtitleStreamIndex", &v)) def = js_int(v);
		if (js_member(me, "DefaultAudioStreamIndex", &v)) defa = js_int(v);
		if (js_member(me, "MediaStreams", &st))
			while (js_next(st, &si, &s)) {
				char type[16];

				str(s, "Type", type, sizeof type);
				if (!strcmp(type, "Video") && !m->vcodec[0]) {
					char range[16];

					str(s, "Codec", m->vcodec, sizeof m->vcodec);
					m->w = (int)num(s, "Width");
					m->h = (int)num(s, "Height");
					if (num(s, "BitDepth") > 0) m->depth = (int)num(s, "BitDepth");
					m->fps = num(s, "RealFrameRate");
					if (m->fps <= 0) m->fps = num(s, "AverageFrameRate");
					str(s, "VideoRange", range, sizeof range);
					m->hdr = !strcmp(range, "HDR");
					m->interlaced = yes(s, "IsInterlaced");
				} else if (!strcmp(type, "Audio") && m->naud < VP_AUDS) {
					jf_track(s, defa, &m->aud[m->naud++]);
				} else if (!strcmp(type, "Subtitle") && m->nsub < VP_SUBS) {
					vp_sub *u = &m->sub[m->nsub++];
					char codec[16];

					jf_track(s, def, u);
					str(s, "Codec", codec, sizeof codec);
					snprintf(u->ext, sizeof u->ext, "%s", sub_ext(codec));
					u->external = yes(s, "IsExternal");
				}
			}
		n++;
	}
	return n;
}

const char *vp_ext(const char *c)
{
	static const struct { const char *c, *e; } K[] = {
		{ "mkv", "mkv" }, { "matroska", "mkv" }, { "mp4", "mp4" }, { "m4v", "m4v" }, { "mov", "mp4" },
		{ "avi", "avi" }, { "mpegts", "ts" }, { "ts", "ts" }, { "m2ts", "m2ts" }, { "webm", "webm" },
		{ "mpeg", "mpg" }, { "mpg", "mpg" }, { "wmv", "wmv" }, { "asf", "wmv" }, { "flv", "flv" }, { "ogv", "ogv" },
	};

	for (size_t i = 0; i < sizeof K / sizeof K[0]; i++) if (!strcasecmp(c, K[i].c)) return K[i].e;
	return "";
}

/* The device's limits are vn_heavy's, the same for a file on the card. What it
 * lets pass as unknown is converted here, and so is what the player has no
 * decoder or container for (mk/build-video-libs.sh). What no device was tried
 * with - VP9 and AV1, 10-bit H.264, HDR, interlaced - is converted too, unless
 * the user wants the original whatever it is (VN_NO_LIMIT). */
static bool opens(const vp_media *m)
{
	static const char *const K[] = { "h264", "hevc", "h265", "vp9", "av1" };
	const char *ext = vp_ext(m->container);
	bool codec = !strncasecmp(m->vcodec, "mpeg", 4);

	for (size_t i = 0; i < sizeof K / sizeof *K; i++) codec |= !strcasecmp(m->vcodec, K[i]);
	return codec && m->parts == 1 && ext[0] && strcmp(ext, "wmv") && strcmp(ext, "flv");
}

bool vp_direct(const vp_media *m, const vid_caps_t *c)
{
	bool hevc = !strcasecmp(m->vcodec, "hevc") || !strcasecmp(m->vcodec, "h265");
	bool h264 = !strcasecmp(m->vcodec, "h264");
	bool vp9 = !strcasecmp(m->vcodec, "vp9"), av1 = !strcasecmp(m->vcodec, "av1");
	vn_probe_t p = { .w = m->w, .h = m->h, .codec = hevc ? VC_HEVC : h264 ? VC_H264 : vp9 ? VC_VP9 : av1 ? VC_AV1 : VC_OTHER,
	                 .fps = (int)(m->fps + 0.5), .ten = m->depth > 8 };

	if (!opens(m)) return false;
	if (c->h264_h >= VN_NO_LIMIT) return true;
	if (m->w <= 0 || m->h <= 0 || vp9 || av1 || m->hdr || m->interlaced || m->depth > 10 || (m->depth > 8 && !hevc)) return false;
	/* What a card gives, Wi-Fi may not. */
	if ((h264 || c->hw_kbps) && m->kbps > c->h264_kbps) return false;
	return !vn_heavy(&p, m->kbps, c);
}

int vp_pick(const vp_media *m, int n, const vid_caps_t *c, bool *direct)
{
	int i, best = -1;

	for (i = 0; i < n; i++)
		if (vp_direct(&m[i], c) && (best < 0 || m[i].h > m[best].h)) best = i;
	*direct = best >= 0;
	return best >= 0 ? best : 0;
}

int vp_original(const vp_media *m, int n, const vid_caps_t *device, bool *heavy)
{
	vid_caps_t any = { .h264_h = VN_NO_LIMIT };
	bool ok;
	int i = vp_pick(m, n, device, &ok);

	*heavy = !ok;
	if (!ok) i = vp_pick(m, n, &any, &ok);
	return ok ? i : -1;
}

int vp_small(const vp_media *m, int n, const vid_caps_t *c)
{
	int best = -1;

	for (int i = 0; i < n; i++)
		if (!vn_tall(m[i].w, m[i].h) && vp_direct(&m[i], c) && (best < 0 || m[i].h > m[best].h)) best = i;
	return best;
}

int vp_level(int w, int h)
{
	int blocks = ((w + 15) / 16) * ((h + 15) / 16);

	return blocks <= 3600 ? 31 : blocks <= 8192 ? 40 : 50;
}

/* ---- HLS ---- */

/* The line at *p, copied; *p moves past it. False at the end. */
static bool line(const char **p, char *out, size_t n)
{
	size_t l = strcspn(*p, "\n"), k = l;

	if (!**p) return false;
	if (k && (*p)[k - 1] == '\r') k--;
	snprintf(out, n, "%.*s", (int)(k < n ? k : n - 1), *p);
	*p += l + ((*p)[l] == '\n');
	return true;
}

bool vp_hls_variant(const char *text, char *uri, size_t n)
{
	char l[2400];
	bool inf = false;

	uri[0] = '\0';
	while (line(&text, l, sizeof l)) {
		if (!strncmp(l, "#EXTINF", 7)) return false;
		if (!strncmp(l, "#EXT-X-STREAM-INF", 17)) inf = true;
		else if (inf && l[0] && l[0] != '#') { snprintf(uri, n, "%s", l); return true; }
	}
	return false;
}

int vp_hls_segment(const char *text, int want, char *uri, size_t n, long *start_ms)
{
	char l[2400];
	double at = 0, dur = 0;
	int k = 0;

	if (uri) uri[0] = '\0';
	while (line(&text, l, sizeof l)) {
		if (!strncmp(l, "#EXTINF:", 8)) dur = atof(l + 8);
		else if (l[0] && l[0] != '#') {
			if (k == want) {
				if (uri) snprintf(uri, n, "%s", l);
				if (start_ms) *start_ms = (long)(at * 1000 + 0.5);
			}
			at += dur;
			dur = 0;
			k++;
		}
	}
	return k;
}

int vp_hls_at(const char *text, long at_ms)
{
	char l[2400];
	double end = 0;
	int k = 0;

	while (line(&text, l, sizeof l)) {
		if (!strncmp(l, "#EXTINF:", 8)) end += atof(l + 8) * 1000;
		else if (l[0] && l[0] != '#') {
			if (at_ms < end - 0.5) return k;
			k++;
		}
	}
	return k ? k - 1 : 0;
}

void vp_url_join(const char *base, const char *ref, char *out, size_t n)
{
	const char *host = strstr(base, "://"), *slash, *q;
	size_t keep;

	if (strstr(ref, "://") && strcspn(ref, "/?") > 0 && ref[strcspn(ref, "/?") - 1] == ':') {
		snprintf(out, n, "%s", ref);
		return;
	}
	host = host ? host + 3 : base;
	slash = strchr(host, '/');
	if (ref[0] == '/') keep = slash ? (size_t)(slash - base) : strlen(base);
	else {
		q = strchr(base, '?');
		keep = q ? (size_t)(q - base) : strlen(base);
		while (keep > (size_t)(host - base) && base[keep - 1] != '/') keep--;
	}
	snprintf(out, n, "%.*s%s", (int)keep, base, ref);
}

/* ---- downloads ---- */

void vp_safe_name(const char *in, char *out, size_t max)
{
	size_t o = 0;

	while (*in == '.' || *in == ' ') in++;
	for (; *in && o + 1 < max; in++) {
		unsigned char c = (unsigned char)*in;

		out[o++] = (c < 32 || strchr("/\\:*?\"<>|", c)) ? '_' : (char)c;
	}
	if (*in) {                                   /* cut: not inside a character */
		while (o > 0 && ((unsigned char)*in & 0xC0) == 0x80 && ((unsigned char)out[o - 1] & 0xC0) == 0x80) o--;
		if (o > 0 && ((unsigned char)*in & 0xC0) == 0x80 && (unsigned char)out[o - 1] >= 0xC0) o--;
	}
	while (o > 0 && (out[o - 1] == '.' || out[o - 1] == ' ')) o--;
	out[o] = '\0';
	if (!o) snprintf(out, max, "_");
}

void vp_dest(const vid_item *it, char *out, size_t n)
{
	char t[140], s[110], f[80];               /* a name stays under exFAT's 255 */

	vp_safe_name(it->title, t, sizeof t);
	if (it->kind != VK_EPISODE) {
		char y[16];

		snprintf(y, sizeof y, " (%d)", it->year);
		if (it->year > 0 && !strstr(t, y)) snprintf(out, n, "Videos/Movies/%s%s", t, y);
		else snprintf(out, n, "Videos/Movies/%s", t);
		return;
	}
	vp_safe_name(it->show[0] ? it->show : "Unknown Show", s, sizeof s);
	vp_safe_name(s, f, sizeof f);
	if (it->season > 0)
		snprintf(out, n, "Videos/TV Shows/%s/Season %d/%s - S%02dE%02d - %s", s, it->season, f,
		         it->season, it->episode, t);
	else
		snprintf(out, n, "Videos/TV Shows/%s/Specials/%s - S00E%02d - %s", s, f, it->episode, t);
}

bool vp_journal(const char *text, long long have, int *nseg, int *next, long long *len, long *start_ms)
{
	char l[80];
	bool ok = false;

	*nseg = *next = 0;
	*len = 0;
	*start_ms = 0;
	if (sscanf(text, "h %d", nseg) != 1 || *nseg <= 0) return false;
	line(&text, l, sizeof l);
	while (strchr(text, '\n') && line(&text, l, sizeof l)) {      /* a line with no end was cut short */
		int k;
		long long b;
		long ms;

		if (sscanf(l, "%d %lld %ld", &k, &b, &ms) != 3 || k <= *next || k > *nseg || b <= *len || b > have) continue;
		*next = k; *len = b; *start_ms = ms;
		ok = true;
	}
	return ok;
}

#endif
