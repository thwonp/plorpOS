/* SPDX-License-Identifier: MIT */
/* Does what Muse keeps under a name follow a rename?
 *
 *     make check-musemove
 *
 * A small card in /tmp with something in every store musemove.h lists, a book
 * and an album tidied on it, and every store read back. The numbers in the
 * Timeline and the bookmarks are the part that fails silently: they count a
 * folder's files by name, and new names can sort differently.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "../src/db.h"
#include "../src/musemove.h"
#include "../src/muselib.h"

static int failures;

#define CHECK(cond, ...)                                                      \
	do {                                                                      \
		if (!(cond)) {                                                        \
			printf("  FAIL: ");                                               \
			printf(__VA_ARGS__);                                              \
			printf("\n        at %s:%d: %s\n", __FILE__, __LINE__, #cond);    \
			failures++;                                                       \
		}                                                                     \
	} while (0)

static char root[128];

static const char *at(const char *rel)
{
	static char p[4][512];
	static int i;

	i = (i + 1) % 4;
	snprintf(p[i], sizeof p[i], "%s/%s", root, rel);
	return p[i];
}

static void put(const char *rel, const char *text)
{
	char p[512];
	FILE *f;

	snprintf(p, sizeof p, "%s", at(rel));
	for (char *s = p + strlen(root) + 1; (s = strchr(s, '/')); *s++ = '/') { *s = '\0'; mkdir(p, 0755); }
	if ((f = fopen(p, "w"))) { fputs(text, f); fclose(f); }
	else { perror(p); failures++; }
}

static void holds(const char *rel, const char *want)
{
	char got[4096] = "";
	FILE *f = fopen(at(rel), "r");

	if (f) { got[fread(got, 1, sizeof got - 1, f)] = '\0'; fclose(f); }
	CHECK(!strcmp(got, want), "%s holds\n%s        and not\n%s", rel, got, want);
}

static void row(db *d, const char *key, const char *want)
{
	char v[512];

	db_get_str(d, key, v, sizeof v, "(none)");
	CHECK(!strcmp(v, want), "%s is \"%s\" and not \"%s\"", key, v, want);
}

/* Made on the card as the page makes them, then followed. */
static void moved(const mm_move *mv, int n)
{
	for (int i = 0; i < n; i++)
		CHECK(rename(at(mv[i].from), at(mv[i].to)) == 0, "%s could not be renamed", mv[i].from);
	mm_follow(root, at("user"), mv, n);
}

int main(void)
{
	char cmd[300], dev[256], lib[256];
	char out[512];

	if (!db_available()) { printf("musemove: no libsqlite3\n"); return 77; }
	snprintf(root, sizeof root, "/tmp/musemove-check.XXXXXX");
	if (!mkdtemp(root)) { perror("mkdtemp"); return 1; }
	printf("musemove: what Muse keeps, after a rename\n");

	/* By name: "10.Ten", "2.Two", "a_b", "a.c". Tidied they are "10 Ten",
	 * "2 Two", "a b", "a c": the last two change places. */
	put("Audiobooks/Ann.Lee/Big_Book/10.Ten.Bells.mp3", "ten");
	put("Audiobooks/Ann.Lee/Big_Book/2.Two.Bells.mp3", "two");
	put("Audiobooks/Ann.Lee/Big_Book/End_One.mp3", "one");
	put("Audiobooks/Ann.Lee/Big_Book/End.Two.mp3", "endtwo");
	put("Audiobooks/Ann.Lee/.media/Big_Book.jpg", "cover");
	put("Music/Los.Lobos/Kiko/01.Dream.In.Blue.mp3", "x");
	put("Music/Los.Lobos/Kiko/01.Dream.In.Blue.lrc", "words");
	put("Music/Los.Lobos/Kiko 2/01.Other.One.mp3", "x");
	put("Music/.media/Los.Lobos.png", "cover");
	put("Music/Playlists/Mix.m3u",
	    "#EXTM3U\n#EXTINF:3,A song\n../Los.Lobos/Kiko/01.Dream.In.Blue.mp3\n"
	    "../los.lobos/Kiko 2/01.Other.One.mp3\n../Else/a.mp3\n");
	put("Music/Playlists/Other.m3u", "../Else/a.mp3\r\n");
	put("user/muse-timeline.tsv",
	    "Audiobooks/Ann.Lee/Big_Book\t100\t2\t5.0\tP\n"
	    "Audiobooks/Ann.Lee/Big_Book\t101\t3\t6.0\tS\n"
	    "Audiobooks/Ann.Lee/Big_Book\t102\t0\t7.0\tP\n"
	    "Audiobooks/Ann.Lee/Big_Book 2\t103\t2\t7.0\tP\n"
	    "abs:li_1\t104\t2\t8.0\tP\n");
	put("user/muse-bookmarks.tsv", "Audiobooks/Ann.Lee/Big_Book\t100\t3\t5.0\n");
	put("user/muse-plays.tsv",
	    "k:los.lobos/kiko/dream.in.blue\t5\nk:los.lobos/kiko 2/other.one\t6\n"
	    "Music/Los.Lobos/Kiko/01.Dream.In.Blue.mp3\t7\nk:else/a\t8\n"
	    "k:x/night.drive.mp3/slow.tide\t9\n");
	put("Music/X/Night.Drive.MP3/02.Slow.Tide.mp3", "x");
	put("user/muse-queue.txt", "v1\t0\t1\nMusic/Los.Lobos/Kiko/01.Dream.In.Blue.mp3\nMusic/Else/a.mp3\n");
	snprintf(dev, sizeof dev, "%s", at("dev.db"));
	snprintf(lib, sizeof lib, "%s", at("lib.db"));
	if (!db_init(dev, lib, NULL)) { printf("  FAIL: no databases\n"); return 1; }
	db_set_str(db_dev(), "book.Audiobooks/Ann.Lee/Big_Book", "61.5\tEnd_One.mp3");
	db_set_str(db_dev(), "bookspeed.Audiobooks/Ann.Lee/Big_Book", "125");
	db_set_str(db_dev(), "bookdone.Audiobooks/Ann.Lee/Big_Book", "9");
	db_set_str(db_dev(), "booklast.Audiobooks/Ann.Lee/Big_Book", "8");
	db_set_str(db_dev(), "bookdone.abs:li_1", "7");
	db_set_str(db_lib(), "mfav.Music/Los.Lobos/Kiko", "1");
	db_set_str(db_lib(), "mfav.Music/Los.Lobos/Kiko 2", "2");
	db_set_str(db_lib(), "museart.Music/Los.Lobos/Kiko", "none");
	db_set_str(db_lib(), "muse.year.Music/Los.Lobos/Kiko", "1992");

	/* A book: its files, then its folder. */
	moved((mm_move[]){
		{ "Audiobooks/Ann.Lee/Big_Book/10.Ten.Bells.mp3", "Audiobooks/Ann.Lee/Big_Book/10 Ten Bells.mp3" },
		{ "Audiobooks/Ann.Lee/Big_Book/2.Two.Bells.mp3", "Audiobooks/Ann.Lee/Big_Book/2 Two Bells.mp3" },
		{ "Audiobooks/Ann.Lee/Big_Book/End.Two.mp3", "Audiobooks/Ann.Lee/Big_Book/End Two.mp3" },
		{ "Audiobooks/Ann.Lee/Big_Book/End_One.mp3", "Audiobooks/Ann.Lee/Big_Book/End One.mp3" },
		{ "Audiobooks/Ann.Lee/Big_Book", "Audiobooks/Ann.Lee/Big Book" },
	}, 5);
	/* "End.Two" was number 2 and "End_One" 3; now they are 3 and 2. */
	holds("user/muse-timeline.tsv",
	    "Audiobooks/Ann.Lee/Big Book\t100\t3\t5.0\tP\n"
	    "Audiobooks/Ann.Lee/Big Book\t101\t2\t6.0\tS\n"
	    "Audiobooks/Ann.Lee/Big Book\t102\t0\t7.0\tP\n"
	    "Audiobooks/Ann.Lee/Big_Book 2\t103\t2\t7.0\tP\n"
	    "abs:li_1\t104\t2\t8.0\tP\n");
	holds("user/muse-bookmarks.tsv", "Audiobooks/Ann.Lee/Big Book\t100\t2\t5.0\n");
	holds("Audiobooks/Ann.Lee/.media/Big Book.jpg", "cover");
	row(db_dev(), "book.Audiobooks/Ann.Lee/Big Book", "61.5\tEnd One.mp3");
	row(db_dev(), "book.Audiobooks/Ann.Lee/Big_Book", "(none)");
	row(db_dev(), "bookspeed.Audiobooks/Ann.Lee/Big Book", "125");
	row(db_dev(), "bookdone.Audiobooks/Ann.Lee/Big Book", "9");
	row(db_dev(), "booklast.Audiobooks/Ann.Lee/Big Book", "8");
	row(db_dev(), "bookdone.abs:li_1", "7");

	/* One file by hand, to the front of its book: every number moves. */
	moved((mm_move[]){ { "Audiobooks/Ann.Lee/Big Book/End Two.mp3", "Audiobooks/Ann.Lee/Big Book/00.mp3" } }, 1);
	holds("user/muse-bookmarks.tsv", "Audiobooks/Ann.Lee/Big Book\t100\t3\t5.0\n");

	/* The author: the book under it goes too. */
	moved((mm_move[]){ { "Audiobooks/Ann.Lee", "Audiobooks/Ann Lee" } }, 1);
	holds("user/muse-bookmarks.tsv", "Audiobooks/Ann Lee/Big Book\t100\t3\t5.0\n");
	holds("Audiobooks/Ann Lee/.media/Big Book.jpg", "cover");
	row(db_dev(), "book.Audiobooks/Ann Lee/Big Book", "61.5\tEnd One.mp3");

	/* A track, then its artist. "Kiko 2" is not in "Kiko". */
	moved((mm_move[]){
		{ "Music/Los.Lobos/Kiko/01.Dream.In.Blue.mp3", "Music/Los.Lobos/Kiko/01 Dream In Blue.mp3" },
	}, 1);
	holds("Music/Los.Lobos/Kiko/01 Dream In Blue.lrc", "words");
	moved((mm_move[]){ { "Music/Los.Lobos", "Music/Los Lobos" } }, 1);
	/* A folder named as a file is. */
	moved((mm_move[]){
		{ "Music/X/Night.Drive.MP3/02.Slow.Tide.mp3", "Music/X/Night.Drive.MP3/02 Slow Tide.mp3" },
		{ "Music/X/Night.Drive.MP3", "Music/X/Night Drive" },
	}, 2);
	holds("Music/.media/Los Lobos.png", "cover");
	holds("Music/Playlists/Mix.m3u",
	    "#EXTM3U\n#EXTINF:3,A song\n../Los Lobos/Kiko/01 Dream In Blue.mp3\n"
	    "../Los Lobos/Kiko 2/01.Other.One.mp3\n../Else/a.mp3\n");
	holds("Music/Playlists/Other.m3u", "../Else/a.mp3\r\n");
	holds("user/muse-plays.tsv",
	    "k:los lobos/kiko/dream in blue\t5\nk:los lobos/kiko 2/other.one\t6\n"
	    "Music/Los Lobos/Kiko/01 Dream In Blue.mp3\t7\nk:else/a\t8\n"
	    "k:x/night drive/slow tide\t9\n");
	holds("user/muse-queue.txt", "v1\t0\t1\nMusic/Los Lobos/Kiko/01 Dream In Blue.mp3\nMusic/Else/a.mp3\n");
	row(db_lib(), "mfav.Music/Los Lobos/Kiko", "1");
	row(db_lib(), "mfav.Music/Los Lobos/Kiko 2", "2");
	row(db_lib(), "mfav.Music/Los.Lobos/Kiko", "(none)");
	row(db_lib(), "museart.Music/Los Lobos/Kiko", "none");
	row(db_lib(), "muse.year.Music/Los Lobos/Kiko", "1992");

	/* A change of case alone: the row must not be written and then deleted. */
	moved((mm_move[]){ { "Music/Los Lobos/Kiko", "Music/Los Lobos/KIKO" } }, 1);
	row(db_lib(), "mfav.Music/Los Lobos/KIKO", "1");
	CHECK(!mm_path(&(mm_move){ "Music/A", "Music/B" }, 1, "Music/AB/c.mp3", out, sizeof out),
	      "a longer name is another folder");

	db_shutdown();
	snprintf(cmd, sizeof cmd, "rm -rf '%s'", root);
	if (system(cmd) != 0) { }
	if (failures) { printf("\n%d failure%s\n", failures, failures == 1 ? "" : "s"); return 1; }
	printf("ok\n");
	return 0;
}
