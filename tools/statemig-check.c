/* SPDX-License-Identifier: MIT */
/* statemig_fold: the old <shelf>/dsperate states folder into the shelf's own (plorpos-0spp.42). */
#include "../src/statemig.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>

static int fails;
static char root[256], from[320], to[300];

static void ck(int c, const char *w) { if (!c) { printf("  FAIL %s\n", w); fails++; } }

static void put(const char *dir, const char *name, const char *text, long mtime)
{
	char p[600];
	FILE *f;
	struct timeval tv[2] = { { mtime, 0 }, { mtime, 0 } };

	snprintf(p, sizeof p, "%s/%s", dir, name);
	f = fopen(p, "w"); fputs(text, f); fclose(f);
	utimes(p, tv);
}

static int has(const char *dir, const char *name, const char *text)
{
	char p[600], b[64] = "";
	FILE *f;

	snprintf(p, sizeof p, "%s/%s", dir, name);
	if (!(f = fopen(p, "r"))) return 0;
	if (!fgets(b, sizeof b, f)) b[0] = 0;
	fclose(f);
	return !strcmp(b, text);
}

static long when(const char *dir, const char *name)
{
	char p[600];
	struct stat st;

	snprintf(p, sizeof p, "%s/%s", dir, name);
	return stat(p, &st) ? -1 : (long)st.st_mtime;
}

static void fresh(void)
{
	char cmd[700];

	snprintf(cmd, sizeof cmd, "rm -rf '%s'", root); system(cmd);
	mkdir(root, 0755); mkdir(to, 0755); mkdir(from, 0755);
}

int main(void)
{
	snprintf(root, sizeof root, "/tmp/statemig-check-%d", (int)getpid());
	snprintf(to, sizeof to, "%s/Nintendo DS", root);
	snprintf(from, sizeof from, "%s/dsperate", to);

	printf("a folder that is not there:\n");
	fresh(); rmdir(from);
	ck(statemig_fold(from, to) == -1, "reports -1");

	printf("plain move:\n");
	fresh();
	put(from, "a.nds.auto.state", "A", 100); put(from, "a.nds.auto.bmp", "B", 100); put(from, "a.nds.1.state", "1", 100);
	ck(statemig_fold(from, to) == 3, "three files moved");
	ck(has(to, "a.nds.auto.state", "A") && has(to, "a.nds.auto.bmp", "B") && has(to, "a.nds.1.state", "1"), "all in the shelf folder");
	ck(access(from, F_OK) != 0, "the emptied folder is gone");
	ck(statemig_fold(from, to) == -1, "second run: nothing to do");

	printf("a file of the same name, old one newer:\n");
	fresh();
	put(to, "g.auto.state", "melon", 100); put(from, "g.auto.state", "dsp", 200);
	ck(statemig_fold(from, to) == 1, "moved");
	ck(has(to, "g.auto.state", "dsp"), "the newer state is the shelf's");
	ck(has(to, "g.auto.state.old", "melon"), "the one it replaced is kept as .old");

	printf("a file of the same name, shelf one newer:\n");
	fresh();
	put(to, "g.auto.state", "new", 300); put(from, "g.auto.state", "dsp", 200);
	ck(statemig_fold(from, to) == 0, "nothing moved");
	ck(has(to, "g.auto.state", "new") && has(from, "g.auto.state", "dsp"), "both untouched");
	ck(access(from, F_OK) == 0, "the old folder stays while it holds something");
	ck(statemig_fold(from, to) == 0, "and the next run changes nothing");

	printf(".old already taken:\n");
	fresh();
	put(to, "g.auto.state", "melon", 100); put(to, "g.auto.state.old", "first", 50); put(from, "g.auto.state", "dsp", 200);
	ck(statemig_fold(from, to) == 0, "nothing moves");
	ck(has(to, "g.auto.state", "melon") && has(to, "g.auto.state.old", "first") && has(from, "g.auto.state", "dsp"), "nothing lost");

	printf("copy once (armGBA 1.6 -> arqGBA):\n");
	fresh(); rmdir(to);   /* to does not exist yet */
	snprintf(from, sizeof from, "%s/armgba", root); mkdir(root, 0755); mkdir(from, 0755);
	snprintf(to, sizeof to, "%s/arqgba", root);
	put(from, "g.gba.auto.state", "S", 100); put(from, "g.gba.auto.bmp", "B", 100); put(from, "g.gba.1.state", "1", 200);
	ck(statemig_copy_once("/nonexistent", to, ".m") == -1, "no source: -1");
	ck(statemig_copy_once(from, to, ".m") == 3, "three copied");
	ck(has(to, "g.gba.auto.state", "S") && has(to, "g.gba.auto.bmp", "B"), "arrived");
	ck(has(from, "g.gba.auto.state", "S") && has(from, "g.gba.1.state", "1"), "source untouched");
	ck(when(to, "g.gba.auto.state") == 100 && when(to, "g.gba.1.state") == 200, "with their times");
	ck(statemig_copy_once(from, to, ".m") == -1, "second run: marked, nothing");
	{ char p[700]; snprintf(p, sizeof p, "%s/g.gba.1.state", to); unlink(p); }
	ck(statemig_copy_once(from, to, ".m") == -1 && access(to, F_OK) == 0, "a deleted state does not come back");
		fresh(); rmdir(to);
	snprintf(from, sizeof from, "%s/armgba", root); mkdir(from, 0755);
	put(from, "a.state", "OLD", 100); mkdir(to, 0755); put(to, "a.state", "NEW", 50);
	ck(statemig_copy_once(from, to, ".m") == 0 && has(to, "a.state", "NEW"), "never overwrites");

	{ char cmd[700]; snprintf(cmd, sizeof cmd, "rm -rf '%s'", root); system(cmd); }
	printf(fails ? "%d FAILED\n" : "ok\n", fails);
	return fails != 0;
}
