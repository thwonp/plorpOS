/* SPDX-License-Identifier: MIT */
/* See abswap.h. No SDL, for tools/abswap-check.c. */
#include "abswap.h"

#include <stdio.h>
#include <string.h>

static bool swapped;
static int  held_as[2] = { 0, 1 };

void ab_swap_set(bool on) { swapped = on; }
bool ab_swapped(void)     { return swapped; }

int ab_press(int printed, bool down)
{
	printed = printed != 0;
	if (down) held_as[printed] = swapped ? !printed : printed;
	return held_as[printed];
}

static bool word(char c)
{
	return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9');
}

const char *ab_text(const char *s)
{
	static struct { char from[64], to[64]; } said[48];   /* more than there are such texts */
	static unsigned next;
	size_t i, n;

	if (!swapped || !s || (n = strlen(s)) >= sizeof said[0].from) return s;
	for (i = 0; i < sizeof said / sizeof said[0]; i++)
		if (n && !strcmp(said[i].from, s)) return said[i].to;
	i = next++ % (sizeof said / sizeof said[0]);
	memcpy(said[i].from, s, n + 1);
	memcpy(said[i].to, s, n + 1);
	for (size_t k = 0; k < n; k++)
		if ((s[k] == 'A' || s[k] == 'B') && !(k && word(s[k - 1])) && !word(s[k + 1]))
			said[i].to[k] = s[k] == 'A' ? 'B' : 'A';
	return said[i].to;
}
