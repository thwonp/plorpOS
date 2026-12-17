/* SPDX-License-Identifier: MIT */
#include "relnotes.h"

#include <stdio.h>
#include <string.h>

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
			if (!plat || strlen(plat) != k || strncmp(s + 1, plat, k)) continue;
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
