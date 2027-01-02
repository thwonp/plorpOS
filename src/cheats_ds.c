/* SPDX-License-Identifier: MIT */
/* Action Replay DS codes, checked. See cheats_ds.h. */
#include <ctype.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "cheats_ds.h"

/* Lines and words copied a frame. The largest real cheat of the database (all
 * of Animal Crossing's map) needs 184,000, the broken ones 2 million and up. */
#define STEPS_MAX 0x40000u

/* Main memory and its mirrors. */
static bool in_ram(uint64_t at, uint64_t len)
{
	return at >= 0x02000000 && at + len <= 0x03000000;
}

static bool works(const uint32_t *w, size_t n)
{
	uint64_t steps = 0, body = 0, left = 0;   /* body, left: of the open loop */
	uint32_t offset = 0;
	bool known = true, writes = false;        /* known: no address read from the game is in `offset` */
	size_t i = 0;

	while (i < n) {
		uint32_t a = w[i], b = w[i + 1], at = (a & 0x0FFFFFFF) + offset, len = 0, cost = 1;
		bool fixed = known;

		i += 2;
		switch (a >> 28) {
		case 0x0:
			if (!a && !b && known && !offset) break;   /* padding */
			len = 4;
			break;
		case 0x1: len = 2; break;
		case 0x2: len = 1; break;
		case 0x3: case 0x4: case 0x5: case 0x6: case 0x7: case 0x8: case 0x9: case 0xA: break;
		case 0xB: known = false; break;
		case 0xC:
			switch (a >> 24) {
			case 0xC0:
				/* One inside another ends it, unless a condition skips the
				 * inner: count the longer. */
				if (!left) body = 0;
				if (b > left) left = b;
				break;
			case 0xC5: break;
			case 0xC6: at = b; len = 4; fixed = true; break;
			default: return false;
			}
			break;
		case 0xD:
			at = b + offset;
			switch (a >> 24) {
			case 0xD0: case 0xD5: case 0xD9: case 0xDA: case 0xDB: break;
			case 0xD1: case 0xD2:
				steps += left * (body + 1);
				left = 0;
				if (a >> 24 == 0xD2) { offset = 0; known = true; }
				break;
			case 0xD3: offset = b; known = true; break;
			case 0xD4: if ((a & 0xFF) > 8) return false; break;
			case 0xD6: len = 4; offset += 4; break;
			case 0xD7: len = 2; offset += 2; break;
			case 0xD8: len = 1; offset += 1; break;
			case 0xDC: offset += b; break;
			default: return false;
			}
			break;
		case 0xE: {
			uint64_t words = ((uint64_t)b + 7) / 8 * 2;

			if (words > n - i) return false;
			i += (size_t)words;
			len = b;
			cost += b / 4;
			break;
		}
		case 0xF:
			at = a & 0x0FFFFFFF;
			fixed = true;
			len = b;
			cost += b / 4;
			break;
		}
		if (len && fixed && !in_ram(at, len)) return false;
		if (len) writes = true;
		steps += cost;
		body += cost;
		if (steps > STEPS_MAX) return false;
	}
	return writes;
}

char *cheats_ds_code(const char *code)
{
	static const char between[] = "+;,:- \t\r\n", hex[] = "0123456789ABCDEF";
	size_t cap = strlen(code) / 8 + 1, n = 0, i;
	uint32_t *w = malloc(cap * sizeof *w);
	char *out = NULL, *p;

	if (!w) return NULL;
	while (*(code += strspn(code, between))) {
		uint32_t v = 0;

		for (i = 0; i < 8 && isxdigit((unsigned char)code[i]); i++)
			v = v << 4 | (uint32_t)(strchr(hex, toupper((unsigned char)code[i])) - hex);
		if (i < 8) goto done;
		w[n++] = v;
		code += 8;
	}
	if (n % 2 || !works(w, n) || !(out = malloc(n * 9))) goto done;
	for (i = 0, p = out; i < n; i++) {
		int bit;

		for (bit = 28; bit >= 0; bit -= 4) *p++ = hex[w[i] >> bit & 15];
		*p++ = '+';
	}
	p[-1] = '\0';
done:
	free(w);
	return out;
}
