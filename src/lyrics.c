/* SPDX-License-Identifier: MIT */
/* Lyrics (plorpos-au1t). See lyrics.h. */
#include "lyrics.h"

#include <ctype.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#ifndef LYRICS_NO_NET
#include "net.h"
#include "rajson.h"
#include "replace.h"
#endif

static int cmp_t(const void *x, const void *y)
{
	const lyr_line *a = x, *b = y;

	return (a->t > b->t) - (a->t < b->t);
}

/* A "[mm:ss.xx]" at p: its seconds and the length of the tag, or 0. */
static size_t time_tag(const char *p, double *t)
{
	int m = 0, i = 1, d = 0;
	double s = 0, f = 0.1;

	if (p[0] != '[' || !isdigit((unsigned char)p[1])) return 0;
	while (isdigit((unsigned char)p[i])) m = m * 10 + (p[i++] - '0');
	if (p[i++] != ':' || !isdigit((unsigned char)p[i])) return 0;
	while (isdigit((unsigned char)p[i])) { s = s * 10 + (p[i++] - '0'); d++; }
	if (p[i] == '.' || p[i] == ':') {
		i++;
		while (isdigit((unsigned char)p[i])) { s += (p[i++] - '0') * f; f /= 10; }
	}
	if (p[i] != ']' || !d) return 0;
	*t = m * 60 + s;
	return (size_t)i + 1;
}

bool lyrics_parse(const char *text, lyrics *out)
{
	char *p, *line;
	int cap = 0, timed = 0, plain = 0, i, j;
	double offset = 0;

	memset(out, 0, sizeof *out);
	if (!(out->buf = strdup(text))) return false;
	/* Two passes over the lines in place: times first (a line can carry
	 * several), the plain lines kept apart in case nothing is timed. */
	for (line = out->buf; line; line = p) {
		double t;
		size_t k;
		const char *s = line;

		if ((p = strchr(line, '\n'))) *p++ = '\0';
		line[strcspn(line, "\r")] = '\0';
		if (!strncmp(line, "[offset:", 8)) { offset = atof(line + 8) / 1000.0; continue; }
		k = time_tag(s, &t);
		if (!k && s[0] == '[' && strchr(s, ']') && !strchr(s, ']')[1]) continue;   /* [ar:...] */
		do {
			if (out->n == cap) {
				lyr_line *nl = realloc(out->l, sizeof *nl * (size_t)(cap = cap ? cap * 2 : 64));

				if (!nl) { lyrics_free(out); return false; }
				out->l = nl;
			}
			out->l[out->n].t = k ? t : -1;
			if (k) { s += k; timed++; } else plain++;
			out->l[out->n++].text = NULL;
			if (!k) break;
		} while ((k = time_tag(s, &t)));
		/* The text after the last tag, for each line this one made. */
		for (i = out->n - 1; i >= 0 && !out->l[i].text; i--) {
			while (*s == ' ') s++;
			out->l[i].text = s;
		}
	}
	if (timed) {                                  /* the timed lines, in order */
		for (i = j = 0; i < out->n; i++)
			if (out->l[i].t >= 0) { out->l[j] = out->l[i]; out->l[j++].t -= offset; }
		out->n = j;
		qsort(out->l, (size_t)out->n, sizeof *out->l, cmp_t);
		out->synced = true;
	} else {                                      /* plain: no blank lines at the ends */
		while (out->n > 0 && !out->l[out->n - 1].text[0]) out->n--;
		for (i = 0; i < out->n && !out->l[i].text[0]; i++) ;
		if (i) memmove(out->l, out->l + i, sizeof *out->l * (size_t)(out->n -= i));
	}
	(void)plain;
	return true;
}

void lyrics_free(lyrics *ly)
{
	free(ly->l);
	free(ly->buf);
	memset(ly, 0, sizeof *ly);
}

int lyrics_at(const lyrics *ly, double t)
{
	int lo = 0, hi = ly->n - 1, at = -1;

	if (!ly->synced) return -1;
	while (lo <= hi) {
		int mid = (lo + hi) / 2;

		if (ly->l[mid].t <= t) { at = mid; lo = mid + 1; }
		else hi = mid - 1;
	}
	return at;
}

/* ---- LRCLIB ------------------------------------------------------------------------ */

static volatile int g_state = 1;

#ifndef LYRICS_NO_NET
static char g_url[1400], g_dest[600];

static void enc(const char *s, char *out, size_t n)
{
	size_t o = 0;

	for (; *s && o + 4 < n; s++) {
		unsigned char c = (unsigned char)*s;

		if (isalnum(c) || strchr("-_.~", c)) out[o++] = (char)c;
		else o += (size_t)snprintf(out + o, n - o, "%%%02X", c);
	}
	out[o] = '\0';
}

static void *fetch_main(void *arg)
{
	/* LRCLIB asks clients to say who they are; no more than the name. */
	static const char *const H[] = { "User-Agent: plorpOS", "Accept: application/json" };
	char tmp[640], *body = NULL, *text = NULL;
	FILE *f;
	long len = 0;
	int code;

	(void)arg;
	snprintf(tmp, sizeof tmp, "%s.part", g_dest);
	code = net_fetch(g_url, "GET", H, 2, tmp, 10, 20, NULL);
	if (code == 200 && (f = fopen(tmp, "rb"))) {
		fseek(f, 0, SEEK_END);
		len = ftell(f);
		fseek(f, 0, SEEK_SET);
		if (len > 0 && len < 512 * 1024 && (body = malloc((size_t)len + 1)) &&
		    fread(body, 1, (size_t)len, f) == (size_t)len)
			body[len] = '\0';
		else { free(body); body = NULL; }
		fclose(f);
	}
	unlink(tmp);
	if (code == 200 && body) {
		jsv root = js_root(body, (size_t)len), v;

		if ((text = malloc((size_t)len + 1))) {
			text[0] = '\0';
			if (!(js_member(root, "syncedLyrics", &v) && js_str(v, text, (size_t)len + 1) && text[0]))
				if (!(js_member(root, "plainLyrics", &v) && js_str(v, text, (size_t)len + 1)))
					text[0] = '\0';
		}
	}
	/* Found, or known not to be there (404): written, empty for none. */
	if ((code == 200 && text) || code == 404) {
		snprintf(tmp, sizeof tmp, "%s.part", g_dest);
		if ((f = fopen(tmp, "w"))) {
			if (text) fputs(text, f);
			if (fclose(f) == 0 && replace_file(tmp, g_dest) == 0) g_state = 1;
			else { unlink(tmp); g_state = -1; }
		} else
			g_state = -1;
	} else {
		fprintf(stderr, "lyrics: lrclib http %d\n", code);
		g_state = -1;
	}
	free(body);
	free(text);
	return NULL;
}

void lyrics_fetch_start(const char *artist, const char *title, const char *album, double len,
                        const char *dest)
{
	char a[300], t[300], al[300];
	pthread_t th;

	if (g_state == 0) return;
	enc(artist, a, sizeof a);
	enc(title, t, sizeof t);
	enc(album, al, sizeof al);
	snprintf(g_url, sizeof g_url, "https://lrclib.net/api/get?artist_name=%s&track_name=%s%s%s&duration=%d",
	         a, t, album[0] ? "&album_name=" : "", al, (int)(len + 0.5));
	snprintf(g_dest, sizeof g_dest, "%s", dest);
	g_state = 0;
	if (pthread_create(&th, NULL, fetch_main, NULL) != 0) { g_state = -1; return; }
	pthread_detach(th);
}
#endif

int lyrics_poll(void) { return g_state; }
