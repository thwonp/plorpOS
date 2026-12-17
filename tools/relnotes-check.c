/* SPDX-License-Identifier: MIT */
/* Release notes: the device filter, the cap and the id (plorpos-mjqs). */
#include "../src/relnotes.h"
#include <stdio.h>
#include <string.h>

static int fails;
static void ck(int c, const char *w) { if (!c) { printf("  FAIL %s\n", w); fails++; } }

int main(void)
{
	char o[RN_MAX], big[4000];
	size_t n, i;
	const char *raw = "# comment\r\n  First note.  \r\n\r\n@rotate Rotate only.\n@brick Brick only.\n@rotate\nLast\n";

	n = rn_filter(raw, "rotate", o, sizeof o);
	ck(!strcmp(o, "First note.\nRotate only.\nLast\n") && n == strlen(o), "rotate keeps its line, CRLF/blank/comment dropped");
	rn_filter(raw, "brick", o, sizeof o);
	ck(!strcmp(o, "First note.\nBrick only.\nLast\n"), "brick keeps only its own");
	rn_filter(raw, "rot", o, sizeof o);
	ck(!strstr(o, "Rotate"), "a name is matched whole");
	rn_filter("A\n@!flip B\n@brick,h700 C\n@!rotate,flip D\n@flip E\n", "flip", o, sizeof o);
	ck(!strcmp(o, "A\nE\n"), "@!flip skips flip; lists; @name");
	rn_filter("A\n@!flip B\n@brick,h700 C\n@!rotate,flip D\n@flip E\n", "h700", o, sizeof o);
	ck(!strcmp(o, "A\nB\nC\nD\n"), "h700: not-flip, in list, not-rotate/flip");
	rn_filter("@!flip B\n@brick,h700 C\n", "rotate", o, sizeof o);
	ck(!strcmp(o, "B\n"), "list excludes unlisted");
	{
		int nl[4] = { 4, 3, 5, 1 }, st[8], pg;
		pg = rn_pages(nl, 4, 6, st, 8);
		ck(pg == 3 && st[0] == 0 && st[1] == 4 && st[2] == 7, "whole notes per page");
		nl[0] = 9;
		pg = rn_pages(nl, 1, 6, st, 8);
		ck(pg == 2 && st[1] == 6, "a note longer than a page splits");
	}
	rn_filter("no newline at end", NULL, o, sizeof o);
	ck(!strcmp(o, "no newline at end\n"), "last line without newline");
	ck(rn_filter("", "x", o, sizeof o) == 0 && !o[0], "empty");
	ck(rn_load("/nonexistent/notes", "x", o, sizeof o) == 0 && !o[0], "missing file");

	for (i = 0, big[0] = 0; i < 100; i++) strcat(big, "0123456789 0123456789 0123456789\n");
	n = rn_filter(big, "x", o, 100);
	ck(n < 100 && n % 33 == 0 && o[n] == 0, "output capped at whole lines");

	ck(rn_id("a") != rn_id("b") && rn_id("a") == rn_id("a") && rn_id("") != 0, "id stable, differs, nonzero");
	if (fails) { printf("%d failed\n", fails); return 1; }
	printf("relnotes: ok\n");
	return 0;
}
