/* SPDX-License-Identifier: MIT */
/* The pre-update warning parser: good, bad, oversized and missing input (plorpos-lmh.4). */
#include "../src/otawarn.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails;
static void ck(int c, const char *w) { if (!c) { printf("  FAIL %s\n", w); fails++; } }

static size_t f(const char *body, char *o, size_t n) { return otawarn_find(body, o, n); }

int main(void)
{
	char o[OTAWARN_MAX + 1], big[2000], *b;
	size_t n, i;

	n = f("<!-- plorpos-warn: Save states change. -->\n\n## Notes\nstuff", o, sizeof o);
	ck(n == strlen(o) && !strcmp(o, "Save states change."), "plain line");
	ck(f("## Notes\r\n<!--plorpos-warn:   spaced\t out  -->\r\n", o, sizeof o) && !strcmp(o, "spaced out"), "no space after <!--, runs collapse, CRLF");
	ck(f("<!-- plorpos-warn: line one\r\nline two\n\tthree -->", o, sizeof o) && !strcmp(o, "line one line two three"), "multi-line becomes one");
	ck(f("<!-- other: x -->\n<!-- plorpos-warn: second comment -->", o, sizeof o) && !strcmp(o, "second comment"), "skips other comments");
	ck(f("<!-- plorpos-warn: -->\n<!-- plorpos-warn: later -->", o, sizeof o) && !strcmp(o, "later"), "empty one skipped");
	ck(f("<!-- plorpos-warn: a -->b<!-- plorpos-warn: c -->", o, sizeof o) && !strcmp(o, "a"), "first wins");

	/* Missing / malformed: none, o left empty */
	ck(f(NULL, o, sizeof o) == 0 && !o[0], "NULL body");
	ck(f("", o, sizeof o) == 0, "empty body");
	ck(f("just notes, plorpos-warn: not in a comment", o, sizeof o) == 0, "not in a comment");
	ck(f("<!-- plorpos-warn: never closed", o, sizeof o) == 0 && !o[0], "unclosed");
	ck(f("<!-- plorpos-warn: x --", o, sizeof o) == 0, "half a close");
	ck(f("<!-- plorpos-warn: \x01\x02\x7f -->", o, sizeof o) == 0, "only control chars");
	ck(f("<!-- PLORPOS-WARN: x -->", o, sizeof o) == 0, "case sensitive");
	ck(f("<!-- plorpos-warn: x -->", NULL, 10) == 0, "NULL out");
	ck(f("<!-- plorpos-warn: x -->", o, 1) == 0, "tiny out");

	/* Control chars and bad UTF-8 */
	f("<!-- plorpos-warn: a\x01" "b\x1b[31mc\x7f" "d -->", o, sizeof o);
	ck(!strcmp(o, "a b [31mc d") || !strcmp(o, "a b [31mc d"), "controls to spaces");
	f("<!-- plorpos-warn: ok\xff\xfe\xc0\xaf end -->", o, sizeof o);
	ck(!strcmp(o, "okend") || !strcmp(o, "ok end"), "invalid UTF-8 bytes dropped");
	f("<!-- plorpos-warn: \xed\xa0\x80x\xf4\x90\x80\x80y\xe0\x80\x80z -->", o, sizeof o);
	ck(!strcmp(o, "xyz"), "surrogate, >10FFFF and overlong dropped");
	f("<!-- plorpos-warn: caf\xc3\xa9 \xe2\x9c\x93 \xf0\x9f\x8e\xae -->", o, sizeof o);
	ck(!strcmp(o, "caf\xc3\xa9 \xe2\x9c\x93 \xf0\x9f\x8e\xae"), "valid UTF-8 kept");
	f("<!-- plorpos-warn: a\xc2\x85" "b -->", o, sizeof o);
	ck(!strcmp(o, "a b"), "C1 control to space");
	f("<!-- plorpos-warn: trunc\xe2\x9c -->", o, sizeof o);
	ck(!strcmp(o, "trunc"), "truncated sequence at the end dropped");

	/* Oversized: cap, on a character boundary, and always terminated */
	b = malloc(8000);
	strcpy(b, "<!-- plorpos-warn: ");
	for (i = 0; i < 1000; i++) strcat(b, "word ");
	strcat(b, "-->");
	n = f(b, o, sizeof o);
	ck(n <= OTAWARN_MAX && n > OTAWARN_MAX - 8 && n == strlen(o) && o[n - 1] != ' ', "ASCII capped at OTAWARN_MAX");
	free(b);
	b = malloc(4000);
	strcpy(b, "<!-- plorpos-warn: ");
	for (i = 0; i < 400; i++) strcat(b, "\xe2\x9c\x93");     /* 3 bytes each */
	strcat(b, "-->");
	n = f(b, o, sizeof o);
	ck(n == 300 && n == strlen(o), "multibyte cap lands on a boundary (100 chars)");
	for (i = 0; i < n; i += 3) if (memcmp(o + i, "\xe2\x9c\x93", 3)) break;
	ck(i == n, "no split character");
	strcpy(b, "<!-- plorpos-warn: ");
	for (i = 0; i < 400; i++) strcat(b, "\xc3\xa9");
	strcat(b, "-->");
	n = f(b, o, sizeof o);
	ck(n == 300 && n == strlen(o), "2-byte cap");
	free(b);
	/* A small out buffer is honoured too */
	n = f("<!-- plorpos-warn: 0123456789 -->", big, 6);
	ck(n == 5 && !strcmp(big, "01234"), "small buffer cut");
	/* A huge body without a marker, and a marker deep inside */
	memset(big, 'x', sizeof big - 1); big[sizeof big - 1] = '\0';
	ck(f(big, o, sizeof o) == 0, "no marker in a big body");
	/* The line wins whatever surrounds it */
	ck(f("# v2.0.3\n<!--plorpos-warn:Old saves won't load-->\n- thing <!-- note -->", o, sizeof o) && !strcmp(o, "Old saves won't load"), "typical release body");

	if (fails) { printf("otawarn-check: %d FAILED\n", fails); return 1; }
	printf("otawarn-check: ok\n");
	return 0;
}
