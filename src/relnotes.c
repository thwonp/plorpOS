/* SPDX-License-Identifier: MIT */
#include "relnotes.h"

#include <stdio.h>
#include <string.h>

/* "name,name" or "!name,name" (k bytes at t): is `plat` on the list, or, with '!', off it. */
static int tag_match(const char *t, size_t k, const char *plat)
{
	int neg = k && *t == '!', hit = 0;
	size_t pl = plat ? strlen(plat) : 0;
	const char *end = t + k;

	t += neg;
	while (t < end) {
		size_t n = strcspn(t, ",");
		if (t + n > end) n = (size_t)(end - t);
		if (n == pl && pl && !strncmp(t, plat, n)) hit = 1;
		t += n + 1;
	}
	return neg ? !hit : hit;
}

size_t rn_filter(const char *raw, const char *plat, char *out, size_t n)
{
	size_t o = 0;

	if (!n) return 0;
	while (*raw) {
		const char *e = raw + strcspn(raw, "\r\n"), *s = raw;
		size_t len;

		raw = e + (*e == '\r' && e[1] == '\n' ? 2 : *e ? 1 : 0);
		while (s < e && (*s == ' ' || *s == '\t')) s++;
		while (e > s && (e[-1] == ' ' || e[-1] == '\t')) e--;
		if (s == e || *s == '#') continue;
		if (*s == '@') {
			size_t k = strcspn(s + 1, " \t");
			if (!tag_match(s + 1, k, plat)) continue;
			s += 1 + k;
			while (s < e && (*s == ' ' || *s == '\t')) s++;
			if (s == e) continue;
		}
		len = (size_t)(e - s);
		if (o + len + 1 >= n) break;       /* whole lines only */
		memcpy(out + o, s, len);
		o += len;
		out[o++] = '\n';
	}
	out[o] = '\0';
	return o;
}

size_t rn_load(const char *path, const char *plat, char *out, size_t n)
{
	char raw[RN_MAX * 2];
	size_t got;
	FILE *f = fopen(path, "r");

	if (!f) { if (n) out[0] = '\0'; return 0; }
	got = fread(raw, 1, sizeof raw - 1, f);
	fclose(f);
	raw[got] = '\0';
	return rn_filter(raw, plat, out, n < RN_MAX ? n : RN_MAX);
}

int rn_id(const char *text)
{
	unsigned h = 2166136261u;

	for (; *text; text++) h = (h ^ (unsigned char)*text) * 16777619u;
	return (int)(h ? h : 1);
}

int rn_pages(const int *note_lines, int nnotes, int per, int *starts, int max)
{
	int pages = 0, fill = 0, row = 0, i, l;

	if (per < 1) per = 1;
	for (i = 0; i < nnotes; i++) {
		if (fill && fill + note_lines[i] > per && note_lines[i] <= per) fill = per;   /* whole on the next page */
		for (l = 0; l < note_lines[i]; l++, row++) {
			if (!pages || fill >= per) {
				if (pages < max) starts[pages] = row;
				pages++;
				fill = 0;
			}
			fill++;
		}
	}
	return pages < max ? pages : max;
}
