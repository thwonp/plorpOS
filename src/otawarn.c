/* SPDX-License-Identifier: MIT */
/* See otawarn.h. */
#include "otawarn.h"

#include <string.h>

/* Length of the valid UTF-8 character at s (end at e), 0 if it is not one:
 * no overlong forms, no surrogates, nothing past U+10FFFF. */
static int u8_len(const unsigned char *s, const unsigned char *e)
{
	int n;
	unsigned cp;

	if (s[0] < 0x80) return 1;
	if (s[0] >= 0xC2 && s[0] <= 0xDF) { n = 2; cp = s[0] & 0x1F; }
	else if (s[0] >= 0xE0 && s[0] <= 0xEF) { n = 3; cp = s[0] & 0x0F; }
	else if (s[0] >= 0xF0 && s[0] <= 0xF4) { n = 4; cp = s[0] & 0x07; }
	else return 0;
	if (e - s < n) return 0;
	for (int i = 1; i < n; i++) {
		if ((s[i] & 0xC0) != 0x80) return 0;
		cp = cp << 6 | (s[i] & 0x3F);
	}
	if ((n == 3 && cp < 0x800) || (n == 4 && cp < 0x10000)) return 0;
	if ((cp >= 0xD800 && cp <= 0xDFFF) || cp > 0x10FFFF) return 0;
	return n;
}

/* [s, e) cleaned into out. */
static size_t clean(const char *s, const char *e, char *out, size_t n)
{
	const unsigned char *p = (const unsigned char *)s, *end = (const unsigned char *)e;
	size_t o = 0;
	int space = 1;                 /* swallows leading and doubled spaces */
	size_t cap = n - 1 < OTAWARN_MAX ? n - 1 : OTAWARN_MAX;

	while (p < end) {
		int l = u8_len(p, end);

		if (l == 0) { p++; continue; }
		if ((l == 1 && (*p <= ' ' || *p == 0x7F)) || (l == 2 && p[0] == 0xC2 && p[1] < 0xA0)) {
			/* ASCII and C1 controls, line breaks: one space */
			if (!space) { if (o + 1 > cap) break; out[o++] = ' '; space = 1; }
		} else {
			if (o + (size_t)l > cap) break;
			memcpy(out + o, p, (size_t)l);
			o += (size_t)l;
			space = 0;
		}
		p += l;
	}
	while (o > 0 && out[o - 1] == ' ') o--;
	out[o] = '\0';
	return o;
}

size_t otawarn_find(const char *body, char *out, size_t n)
{
	static const char key[] = "plorpos-warn:";
	const char *p = body;

	if (!out || n < 2) return 0;
	out[0] = '\0';
	while (p && (p = strstr(p, "<!--"))) {
		const char *s = p + 4, *end;
		size_t len;

		p = s;
		while (*s == ' ' || *s == '\t') s++;
		if (strncmp(s, key, sizeof key - 1) != 0) continue;
		s += sizeof key - 1;
		if (!(end = strstr(s, "-->"))) return 0;        /* never closed: ignore the rest */
		len = clean(s, end, out, n);
		if (len) return len;
		p = end + 3;
	}
	return 0;
}
