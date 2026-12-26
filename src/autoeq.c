/* SPDX-License-Identifier: MIT */
/* AutoEq profiles on the device (plorpos-ne0j). See autoeq.h. */
#include "autoeq.h"

#include <ctype.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#ifndef AUTOEQ_NO_NET
#include "net.h"
#include "replace.h"
#endif

#define RESULTS   "https://raw.githubusercontent.com/jaakkopasanen/AutoEq/refs/heads/master/results"
#define INDEX_AGE (30L * 24 * 3600)      /* a month: new measurements are added slowly */

bool autoeq_parse_line(const char *line, ae_hit *out)
{
	const char *n, *ne, *p, *pe, *by;
	int depth = 1;

	if (strncmp(line, "- [", 3)) return false;
	n = line + 3;
	if (!(ne = strstr(n, "](./"))) return false;
	p = ne + 4;
	/* The path ends at the parenthesis that closes the link's own: a name
	 * like "1MORE Aero (ANC Off)" is in it whole. */
	for (pe = p; *pe && depth; pe++) {
		if (*pe == '(') depth++;
		else if (*pe == ')') depth--;
	}
	if (depth || (size_t)(ne - n) >= sizeof out->name || (size_t)(pe - 1 - p) >= sizeof out->path)
		return false;
	snprintf(out->name, sizeof out->name, "%.*s", (int)(ne - n), n);
	snprintf(out->path, sizeof out->path, "%.*s", (int)(pe - 1 - p), p);
	out->source[0] = '\0';
	if ((by = strstr(pe, " by "))) {
		const char *s = by + 4;
		const char *on = strstr(s, " on ");
		size_t len = on ? (size_t)(on - s) : strcspn(s, "\r\n");

		snprintf(out->source, sizeof out->source, "%.*s", (int)len, s);
	}
	return out->name[0] && out->path[0];
}

/* Every space-separated word of `term` in `s`, any case. */
static bool has_words(const char *s, const char *term)
{
	char w[64];

	while (*term) {
		size_t len;

		while (*term == ' ') term++;
		len = strcspn(term, " ");
		if (!len) break;
		snprintf(w, sizeof w, "%.*s", (int)(len < sizeof w ? len : sizeof w - 1), term);
		if (!strcasestr(s, w)) return false;
		term += len;
	}
	return true;
}

int autoeq_search(const char *index, const char *term, ae_hit *out, int max)
{
	char line[1024];
	ae_hit h;
	int n = 0;
	FILE *f = fopen(index, "r");

	if (!f) return -1;
	while (n < max && fgets(line, sizeof line, f))
		if (autoeq_parse_line(line, &h) && has_words(h.name, term)) out[n++] = h;
	fclose(f);
	return n;
}

void autoeq_file_name(const ae_hit *h, bool twin, char *out, size_t n)
{
	char raw[180];
	size_t o = 0, i, max = n < 56 ? n : 56;    /* the Equalizer keeps 63 */

	if (twin && h->source[0]) snprintf(raw, sizeof raw, "%s (%s)", h->name, h->source);
	else snprintf(raw, sizeof raw, "%s", h->name);
	for (i = 0; raw[i] && o + 1 < max; i++) {
		unsigned char c = (unsigned char)raw[i];

		out[o++] = (c < 32 || strchr("/\\:*?\"<>|", c)) ? '_' : (char)c;
	}
	while (o > 0 && ((unsigned char)out[o - 1] & 0xC0) == 0x80) o--;     /* not mid-character */
	if (o > 0 && ((unsigned char)out[o - 1] & 0xC0) == 0xC0) o--;
	while (o > 0 && (out[o - 1] == ' ' || out[o - 1] == '.')) o--;
	out[o] = '\0';
}

/* ---- the job ---------------------------------------------------------------------- */

static volatile int g_state = 1;            /* 0 working, 1 done, -1 failed */

#ifndef AUTOEQ_NO_NET
static pthread_mutex_t g_mu = PTHREAD_MUTEX_INITIALIZER;
static char g_url[700], g_dest[512];
static bool g_index;                        /* the job is the index's */

/* A URL path segment: what is not plain becomes %XX, parentheses kept as
 * INDEX.md keeps them. */
static void enc(const char *s, char *out, size_t n)
{
	size_t o = 0;

	for (; *s && o + 4 < n; s++) {
		unsigned char c = (unsigned char)*s;

		if (isalnum(c) || strchr("-_.~()", c)) out[o++] = (char)c;
		else o += (size_t)snprintf(out + o, n - o, "%%%02X", c);
	}
	out[o] = '\0';
}

static void *job_main(void *arg)
{
	char part[540];
	int code;
	bool ok;

	(void)arg;
	pthread_mutex_lock(&g_mu);
	snprintf(part, sizeof part, "%s.part", g_dest);
	pthread_mutex_unlock(&g_mu);
	code = net_fetch(g_url, "GET", NULL, 0, part, 10, g_index ? 120 : 30, NULL);
	ok = code == 200 && replace_file(part, g_dest) == 0;
	if (!ok) unlink(part);
	/* An index that could not be fetched again: the old one still serves. */
	if (!ok && g_index && access(g_dest, R_OK) == 0) ok = true;
	if (!ok) fprintf(stderr, "autoeq: %s: http %d\n", g_index ? "index" : "profile", code);
	g_state = ok ? 1 : -1;
	return NULL;
}

static void job(const char *url, const char *dest, bool index)
{
	pthread_t th;

	if (g_state == 0) return;
	pthread_mutex_lock(&g_mu);
	snprintf(g_url, sizeof g_url, "%s", url);
	snprintf(g_dest, sizeof g_dest, "%s", dest);
	g_index = index;
	pthread_mutex_unlock(&g_mu);
	g_state = 0;
	if (pthread_create(&th, NULL, job_main, NULL) != 0) { g_state = -1; return; }
	pthread_detach(th);
}

void autoeq_index_start(const char *index)
{
	struct stat st;

	if (stat(index, &st) == 0 && st.st_size > 0 && time(NULL) - st.st_mtime < INDEX_AGE) {
		g_state = 1;
		return;
	}
	job(RESULTS "/INDEX.md", index, true);
}

void autoeq_fetch_start(const ae_hit *h, const char *dest)
{
	char url[700], name[300];
	const char *p = h->path;

	if (!strncmp(p, "./", 2)) p += 2;
	enc(h->name, name, sizeof name);
	snprintf(url, sizeof url, RESULTS "/%s/%s%%20ParametricEQ.txt", p, name);
	job(url, dest, false);
}
#endif

int autoeq_poll(void) { return g_state; }
