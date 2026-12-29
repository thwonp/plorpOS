/* SPDX-License-Identifier: MIT */
/* mf_run: games and saves to another plorp folder. /tmp and /dev/shm are two filesystems, so both ways are run. */
#include "../src/movefiles.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int fails;
static char from[128], to[128];
static mf_job j;

static void ck(int c, const char *w) { if (!c) { printf("  FAIL %s\n", w); fails++; } }

static void sh(const char *fmt, const char *dir)
{
	char c[1024];

	snprintf(c, sizeof c, fmt, dir);
	if (system(c)) ck(0, c);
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

static int there(const char *dir, const char *name)
{
	char p[600];

	snprintf(p, sizeof p, "%s/%s", dir, name);
	return !access(p, F_OK);
}

static void fresh(const char *other)
{
	snprintf(from, sizeof from, "/tmp/movefiles-check-%d/a", (int)getpid());
	snprintf(to, sizeof to, "%s/movefiles-check-%d/b", other, (int)getpid());
	sh("rm -rf '%s'", from); sh("rm -rf '%s'", to);
	sh("mkdir -p '%s'", from); sh("mkdir -p '%s'", to);
	sh("cd '%s' && mkdir -p Roms/NES/.media Roms/SNES Bios/dc/vmu Saves/NES Music Roms/Empty && printf one > Roms/NES/1.nes &&"
	   " printf art > Roms/NES/.media/1.png && printf two > Roms/SNES/2.sfc && printf bios > Bios/b.bin && printf vmu > Bios/dc/vmu/v.bin &&"
	   " printf sav > Saves/NES/1.srm && printf song > Music/m.mp3 && : > Roms/NES/empty.nes && head -c 5000000 /dev/urandom > Roms/SNES/big.sfc &&"
	   " touch -d '2020-01-02 03:04:05' Saves/NES/1.srm", from);
	memset(&j, 0, sizeof j);
	strcpy(j.from, from); strcpy(j.to, to);
	strcpy(j.root[0], "Roms"); strcpy(j.root[1], "Bios"); j.nroot = 2;
	strcpy(j.skip, "Bios/dc/vmu");
}

static void *canceller(void *p)
{
	(void)p;
	while (j.done < 1000000 && j.phase < MF_DONE) usleep(20);
	j.cancel = true;
	return NULL;
}

static void both(const char *other)
{
	struct stat st;
	char p[600];

	printf("movefiles: /tmp to %s\n", other);
	fresh(other);
	ck(mf_any(from, "Roms") && mf_any(from, "Bios") && !mf_any(from, "Roms/Empty") && !mf_any(from, "Nope"), "mf_any");
	sh("cp -r '%s/Roms/SNES/big.sfc' /tmp/movefiles-check.big", from);
	mf_run(&j);
	ck(j.phase == MF_DONE && j.files == 6 && j.moved == 6 && !j.kept && !j.failed && !j.big, "all six moved");
	ck(j.done == j.total && j.total == 5000013, "the bytes add up");
	ck(has(to, "Roms/NES/1.nes", "one") && has(to, "Roms/NES/.media/1.png", "art") && there(to, "Roms/NES/empty.nes"), "games, art, an empty file");
	sh("cmp '%s/Roms/SNES/big.sfc' /tmp/movefiles-check.big", to);
	ck(!there(from, "Roms"), "the emptied folder goes");
	ck(has(from, "Bios/dc/vmu/v.bin", "vmu") && !there(to, "Bios/dc/vmu"), "the skipped folder stays");
	ck(has(from, "Saves/NES/1.srm", "sav") && has(from, "Music/m.mp3", "song"), "nothing else moves");
	strcpy(j.root[0], "Saves"); strcpy(j.root[1], "Bios/dc/vmu"); j.skip[0] = 0;
	mf_run(&j);
	ck(j.moved == 2 && has(to, "Saves/NES/1.srm", "sav") && has(to, "Bios/dc/vmu/v.bin", "vmu"), "then the saves");
	snprintf(p, sizeof p, "%s/Saves/NES/1.srm", to);
	ck(!stat(p, &st) && st.st_mtime < 1600000000, "with their date");
	mf_run(&j);
	ck(j.phase == MF_DONE && !j.files && !j.moved && !j.failed, "again: nothing to do");

	fresh(other);
	sh("cd '%s' && mkdir -p Roms/NES Roms/SNES && printf other > Roms/NES/1.nes && printf two > Roms/SNES/2.sfc && printf junk > Roms/SNES/.plorp-move.part", to);
	mf_run(&j);
	ck(j.kept == 1 && has(to, "Roms/NES/1.nes", "other") && has(from, "Roms/NES/1.nes", "one"), "a name that is taken: both stay");
	ck(!there(from, "Roms/SNES/2.sfc") && has(to, "Roms/SNES/2.sfc", "two"), "the same file twice: ours goes");
	ck(!strcmp(other, "/tmp") || !there(to, "Roms/SNES/.plorp-move.part"), "a part left by a cut goes");

	if (strcmp(other, "/tmp")) {
		pthread_t t;

		fresh(other);
		sh("head -c 60000000 /dev/urandom > '%s/Roms/SNES/big.sfc'", from);
		sh("cp '%s/Roms/SNES/big.sfc' /tmp/movefiles-check.big", from);
		pthread_create(&t, NULL, canceller, NULL);
		mf_run(&j);
		pthread_join(t, NULL);
		ck(j.phase == MF_CANCELLED, "cancelled");
		sh("cmp '%s/Roms/SNES/big.sfc' /tmp/movefiles-check.big", from);
		ck(!there(to, "Roms/SNES/big.sfc") && !there(to, "Roms/SNES/.plorp-move.part"), "no half file");
		j.cancel = false;
		mf_run(&j);
		ck(j.phase == MF_DONE && !there(from, "Roms"), "and the same move again carries on");
		sh("cmp '%s/Roms/SNES/big.sfc' /tmp/movefiles-check.big", to);
	}
}

int main(void)
{
	both("/tmp");
	if (!access("/dev/shm", W_OK)) both("/dev/shm");
	fresh("/tmp");
	ck(!mf_overlaps(&j), "two folders side by side");
	snprintf(j.to, sizeof j.to, "%s/roms/x", from);
	ck(mf_overlaps(&j), "into a folder that moves");
	strcpy(j.to, "/tmp"); snprintf(j.from, sizeof j.from, "/tmp/Roms/y");
	ck(mf_overlaps(&j), "and out of one");
	strcpy(j.from, "/tmp/Roms2");
	ck(!mf_overlaps(&j), "a longer name is another folder");
	snprintf(from, sizeof from, "movefiles-check-%d", (int)getpid());
	sh("rm -rf /tmp/%s", from);
	if (!access("/dev/shm", W_OK)) sh("rm -rf /dev/shm/%s", from);
	unlink("/tmp/movefiles-check.big");
	printf(fails ? "movefiles: %d FAILED\n" : "movefiles: ok\n", fails);
	return fails != 0;
}
