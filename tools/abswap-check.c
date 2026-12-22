/* SPDX-License-Identifier: MIT */
/* Swap A and B in Menus (plorpos-ip8t, src/abswap.h).
 *
 *     make check-abswap
 *
 * What a press counts as, what the texts say, and - reading the launcher's
 * own sources - that no text names A or B without going through ab_text: one
 * that does not would tell a swapped player the wrong button.
 */
#include <stdio.h>
#include <string.h>

#include "../src/abswap.h"

static int fails;

static void ck(int cond, const char *what)
{
	if (!cond) { printf("  FAIL %s\n", what); fails++; }
}

static int says(const char *in, const char *want)
{
	const char *got = ab_text(in);

	if (!strcmp(got, want)) return 1;
	printf("  \"%s\" gave \"%s\"\n", in, got);
	return 0;
}

/* A literal at s (past its quote) that names A or B as a button: the letter
 * first or after a space, then ": ", " to ", " for ", " Play" or the end of a
 * chip. "A-Z", "A screenful" and a system's own button names are not. */
static int names_button(const char *s)
{
	static const char *const after[] = { ": ", " to ", " for ", " Play " };
	const char *p;
	size_t i;

	for (p = s; *p && *p != '"'; p++) {
		if ((*p != 'A' && *p != 'B') || (p > s && p[-1] != ' ')) continue;
		for (i = 0; i < sizeof after / sizeof after[0]; i++)
			if (!strncmp(p + 1, after[i], strlen(after[i]))) return 1;
	}
	return 0;
}

/* The literal at s as the compiler has it, near enough: \xNN is a byte. */
static void literal(const char *s, char *out, size_t cap)
{
	size_t n = 0;

	for (; *s && *s != '"' && n + 1 < cap; s++) {
		if (s[0] == '\\' && s[1] == 'x' && s[2] && s[3]) { out[n++] = '\xC2'; s += 3; continue; }
		out[n++] = *s;
	}
	out[n] = '\0';
}

static void sources(int argc, char **argv)
{
	char line[4096], text[4096];
	const char *first = ab_text("A: the first text");
	int i, seen = 0;

	for (i = 1; i < argc; i++) {
		FILE *f = fopen(argv[i], "r");
		int no = 0, in = 0;      /* in: an ab_text( still open from a line above */

		if (!f) { printf("  FAIL cannot read %s\n", argv[i]); fails++; continue; }
		while (fgets(line, sizeof line, f)) {
			const char *q, *say = strstr(line, "ab_text(");

			no++;
			for (q = strchr(line, '"'); q; q = strchr(q + 1, '"')) {
				if (!names_button(q + 1)) continue;
				seen++;
				/* ab_text hands back one it has no room for as it is. */
				literal(q + 1, text, sizeof text);
				if (!strcmp(ab_text(text), text)) {
					printf("  FAIL %s:%d is too long for ab_text: \"%s\"\n", argv[i], no, text);
					fails++;
				}
				/* PL_MOVE_HELP is a name for its text, and the hints'
				 * table is said where it is drawn. */
				if (say || in || strstr(line, "#define PL_MOVE_HELP") ||
				    strstr(line, "{ \"A Play\", IN_ACCEPT }")) continue;
				printf("  FAIL %s:%d names a button without ab_text\n", argv[i], no);
				fails++;
			}
			in = say && !strchr(say, ';');
		}
		fclose(f);
	}
	ck(seen >= 20, "the texts are found at all");
	/* More than it holds, and the oldest is lost under a screen still up. */
	ck(ab_text("A: the first text") == first, "ab_text has room for every text");
	printf("%d texts name A or B\n", seen);
}

int main(int argc, char **argv)
{
	const char *s = "A: set    X: clear";

	/* Off: today's buttons, and the very same text. */
	ck(!ab_swapped(), "off until set");
	ck(ab_press(0, true) == 0 && ab_press(0, false) == 0, "off: A is A");
	ck(ab_press(1, true) == 1 && ab_press(1, false) == 1, "off: B is B");
	ck(ab_text(s) == s, "off: a text is itself");

	/* A sets it, and is still A when it comes up; the next press is not. */
	ab_press(0, true);
	ab_swap_set(true);
	ck(ab_press(0, false) == 0, "the press that set it is let go as it went down");
	ck(ab_press(0, true) == 1 && ab_press(0, false) == 1, "on: A goes back");
	ck(ab_press(1, true) == 0, "on: B confirms");
	ab_swap_set(false);              /* B's press unset it */
	ck(ab_press(1, false) == 0, "and the same on the way off");
	ck(ab_press(1, true) == 1 && ab_press(1, false) == 1, "off again: B is B");

	ab_swap_set(true);
	ck(says(s, "B: set    X: clear"), "a note");
	ck(says("Up/Down: move   A: place   B: cancel", "Up/Down: move   B: place   A: cancel"), "both in one");
	ck(says("X: turn off   B: back", "X: turn off   A: back"), "B alone");
	ck(says("A Play   \xC2\xB7   X Remove", "B Play   \xC2\xB7   X Remove"), "the switcher's");
	ck(says("A", "B") && says("B", "A"), "a chip");
	ck(says("L/R", "L/R") && says("MENU", "MENU") && says("Bluetooth", "Bluetooth") && says("", ""),
	   "nothing else moves");
	ck(ab_text(s) == ab_text("A: set    X: clear"), "a row keeps its text between frames");
	sources(argc, argv);
	ab_swap_set(false);
	ck(says("A: set    X: clear", "A: set    X: clear"), "off again: as written");
	if (fails) { printf("%d failed\n", fails); return 1; }
	printf("ok\n");
	return 0;
}
