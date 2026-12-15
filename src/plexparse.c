/* SPDX-License-Identifier: MIT */
/* See plexparse.h. */
#include "plexparse.h"

#include <stdlib.h>
#include <string.h>

long plex_jnum(jsv o, const char *k)
{
	jsv v;
	char s[32];

	if (!js_member(o, k, &v)) return 0;
	if (js_str(v, s, sizeof s)) return atol(s);
	return js_int(v);
}

void plex_jstr(jsv o, const char *k, char *out, size_t n)
{
	jsv v;

	out[0] = '\0';
	if (js_member(o, k, &v)) js_str(v, out, n);
}

/* msrv_dupc's, here so the check needs no msrv.c: a tab or a newline is the
 * index's structure. */
static char *dupc(const char *s)
{
	char *d = strdup(s ? s : ""), *p;

	for (p = d; p && *p; p++) if (*p == '\t' || *p == '\n' || *p == '\r') *p = ' ';
	return d;
}

static void rec_free(msrv_rec *x)
{
	free(x->title); free(x->tartist); free(x->album_t);
	free(x->artist_t); free(x->thumb); free(x->part);
	memset(x, 0, sizeof *x);
}

bool plex_track_rec(jsv t, msrv_rec *x, long *updated)
{
	char ti[512], ta[256], at[256], alt[256], th[256], pk[320];
	jsv media, mi = { 0 }, m0, parts, pi = { 0 }, p0;

	memset(x, 0, sizeof *x);
	*updated = plex_jnum(t, "updatedAt");
	pk[0] = '\0';
	if (js_member(t, "Media", &media) && js_next(media, &mi, &m0) &&
	    js_member(m0, "Part", &parts) && js_next(parts, &pi, &p0))
		plex_jstr(p0, "key", pk, sizeof pk);
	if (!pk[0]) return false;
	plex_jstr(t, "title", ti, sizeof ti);
	plex_jstr(t, "originalTitle", ta, sizeof ta);
	plex_jstr(t, "grandparentTitle", at, sizeof at);
	plex_jstr(t, "parentTitle", alt, sizeof alt);
	plex_jstr(t, "parentThumb", th, sizeof th);
	*x = (msrv_rec){
		.key = (int)plex_jnum(t, "ratingKey"),
		.album = (int)plex_jnum(t, "parentRatingKey"),
		.artist = (int)plex_jnum(t, "grandparentRatingKey"),
		.year = (int)plex_jnum(t, "parentYear"),
		.disc = (int)plex_jnum(t, "parentIndex"),
		.idx = (int)plex_jnum(t, "index"),
		.dur = (int)plex_jnum(t, "duration"),
		.title = dupc(ti), .tartist = dupc(strcmp(ta, at) ? ta : ""),
		.album_t = dupc(alt[0] ? alt : "Unknown Album"),
		.artist_t = dupc(at[0] ? at : "Unknown Artist"),
		.thumb = dupc(th), .part = dupc(pk),
	};
	if (!x->key || !x->album || !x->artist || !x->title || !x->tartist || !x->album_t ||
	    !x->artist_t || !x->thumb || !x->part) {
		rec_free(x);
		return false;
	}
	return true;
}

int plex_tracks_parse(const char *body, size_t len, msrv_set *out)
{
	jsv mc, md, it = { 0 }, t;
	int n = 0;

	if (!js_member(js_root(body, len), "MediaContainer", &mc)) return -1;
	if (!js_member(mc, "Metadata", &md)) return 0;
	while (js_next(md, &it, &t)) {
		msrv_rec x;
		long u;

		if (!plex_track_rec(t, &x, &u)) continue;
		if (out->n == out->cap) {
			int cap = out->cap ? out->cap * 2 : 256;
			msrv_rec *r = realloc(out->r, sizeof *r * (size_t)cap);

			if (!r) { rec_free(&x); return -1; }
			out->r = r;
			out->cap = cap;
		}
		out->r[out->n++] = x;
		if (u > out->since) out->since = u;
		n++;
	}
	return n;
}
