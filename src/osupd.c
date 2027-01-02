/* SPDX-License-Identifier: MIT */
/* See osupd.h. */
#include "osupd.h"

#include <stdio.h>
#include <string.h>

#define DIGITS    "0123456789"
#define TAG_CHARS DIGITS "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ._-"

bool osupd_tag(const char *body, const char *os, char out[OSUPD_TAG_MAX])
{
	static const char key[] = "plorpos-os:";
	const char *p = body, *end;
	bool found = false;

	out[0] = '\0';
	for (;;) {
		if (!p || !(p = strstr(p, "<!--"))) return false;
		p += 4;
		p += strspn(p, " \t");
		if (!strncmp(p, key, sizeof key - 1)) break;
	}
	p += sizeof key - 1;
	if (!(end = strstr(p, "-->"))) return false;
	while (p += strspn(p, " \t"), p < end) {
		size_t k = strspn(p, TAG_CHARS), t;

		if (k == 0 || p[k] != '=') break;
		t = strspn(p + k + 1, TAG_CHARS);
		/* "v1-->": the comment's own dashes are not the tag's. */
		if (p + k + 1 + t > end) t = (size_t)(end - (p + k + 1));
		if (t == 0 || t >= OSUPD_TAG_MAX) break;
		if (!found && k == strlen(os) && !strncmp(p, os, k)) {
			memcpy(out, p + k + 1, t);
			out[t] = '\0';
			found = true;
		}
		p += k + 1 + t;
		if (p < end && *p != ' ' && *p != '\t') break;
	}
	if (p < end) out[0] = '\0';        /* something else in the line: none of it */
	return out[0] != '\0';
}

/* A release's name without its v, or NULL: v<dotted numbers>, then at most one
 * -suffix of [a-z0-9.]. `git describe` past a tag has more dashes. */
static const char *release_name(const char *tag)
{
	const char *s;
	size_t n;

	if (tag[0] != 'v' || !strchr(DIGITS, tag[1]) || !tag[1]) return NULL;
	s = tag + 1 + strspn(tag + 1, DIGITS ".");
	if (*s == '\0') return tag + 1;
	if (*s != '-' || !strcmp(s + 1, "dirty")) return NULL;
	n = strspn(s + 1, DIGITS "abcdefghijklmnopqrstuvwxyz.");
	return n > 0 && s[1 + n] == '\0' ? tag + 1 : NULL;
}

/* One dotted field each: numbers as numbers, anything else as words; a missing
 * one counts as `none` (NULL: it comes first). Steps both past it. */
static int field_cmp(const char **a, const char **b, const char *stop, const char *none)
{
	size_t na = strcspn(*a, stop), nb = strcspn(*b, stop), la = na, lb = nb;
	const char *x = *a, *y = *b;
	int c;

	*a += na + (x[na] == '.');
	*b += nb + (y[nb] == '.');
	if (!na && none) { x = none; la = strlen(none); }
	if (!nb && none) { y = none; lb = strlen(none); }
	if (!la || !lb) return (la > 0) - (lb > 0);
	if (strspn(x, DIGITS) >= la && strspn(y, DIGITS) >= lb) {
		while (la > 1 && *x == '0') { x++; la--; }
		while (lb > 1 && *y == '0') { y++; lb--; }
		if (la != lb) return la < lb ? -1 : 1;
	}
	c = strncmp(x, y, la < lb ? la : lb);
	return c ? c : (la > lb) - (la < lb);
}

static int numbers_cmp(const char *a, const char *b)
{
	int c = 0;

	while (!c && ((*a && *a != '-') || (*b && *b != '-'))) c = field_cmp(&a, &b, ".-", "0");
	return c;
}

static int release_cmp(const char *a, const char *b)
{
	int c = numbers_cmp(a, b);

	if (c) return c;
	a = strchr(a, '-');
	b = strchr(b, '-');
	if (!a || !b) return (b != NULL) - (a != NULL);    /* a pre-release is the older */
	a++;
	b++;
	while (!c && (*a || *b)) c = field_cmp(&a, &b, ".", NULL);
	return c;
}

bool osupd_newer(const char *tag, const char *build, const char *oldest)
{
	const char *t = release_name(tag), *b = release_name(build);

	return t && b && numbers_cmp(b, oldest) >= 0 && release_cmp(t, b) > 0;
}

int osupd_pick(jsv release, const char *repo, const char *tag, const char *os,
               const char *target, const char *ext, osupd_file *out)
{
	const char *ver = release_name(tag);
	char full[96], plain[96], base[256], name[96], digest[80];
	jsv assets, it = {0}, as, v;
	int n;

	memset(out, 0, sizeof *out);
	if (!ver || !target[0] || target[strspn(target, TAG_CHARS)]) return 0;
	snprintf(full, sizeof full, "%s-%s-%s.%s", os, target, ver, ext);
	snprintf(plain, sizeof plain, "%s-%s-%.*s.%s", os, target, (int)strcspn(ver, "-"), ver, ext);
	n = snprintf(base, sizeof base, "https://github.com/%s/releases/download/%s/", repo, tag);
	if (!js_member(release, "assets", &assets)) return -1;       /* not a release */
	while (js_next(assets, &it, &as)) {
		if (!js_member(as, "name", &v) || !js_str(v, name, sizeof name)) continue;
		if (strcmp(name, full) && strcmp(name, plain)) continue;
		snprintf(out->name, sizeof out->name, "%s", name);
		out->size = js_member(as, "size", &v) ? js_int(v) : 0;
		if (out->size <= 0
		    || !js_member(as, "browser_download_url", &v) || !js_str(v, out->url, sizeof out->url)
		    || strncmp(out->url, base, (size_t)n) || strcmp(out->url + n, name)
		    || !js_member(as, "digest", &v) || !js_str(v, digest, sizeof digest)
		    || strncmp(digest, "sha256:", 7) || strlen(digest) != 7 + 64
		    || strspn(digest + 7, DIGITS "abcdef") != 64)
			return -1;
		memcpy(out->sum, digest + 7, sizeof out->sum);
		return 1;
	}
	return 0;
}
