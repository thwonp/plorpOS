/* SPDX-License-Identifier: MIT */
/* src/replace.h: whatever step a stop falls on, the old file or the new one is
 * back at its name after replace_restore(), and nothing is left over. The same
 * file in plorpOS (tools/replace-check.c) and Diatom (test/replace_test.c). */
#define _GNU_SOURCE
#define REPLACE_TEST
#include <signal.h>
#include <stdlib.h>
#include <sys/wait.h>
#include "replace.h"

static int bad;
static char root[256];

static void ck(bool ok, const char *what, int step)
{
	if (!ok) { printf("  FAIL  %s (stop after step %d)\n", what, step); bad++; }
}

static void put(const char *p, const char *s)
{
	FILE *f = fopen(p, "w");
	if (!f || fputs(s, f) == EOF || fclose(f) != 0) { perror(p); exit(1); }
}

static bool has(const char *p, const char *s)
{
	char b[64] = "";
	FILE *f = fopen(p, "r");
	if (!f) return false;
	if (!fgets(b, sizeof b, f)) b[0] = '\0';
	fclose(f);
	return !strcmp(b, s);
}

static int files(const char *dir)
{
	int n = 0;
	struct dirent *e;
	DIR *d = opendir(dir);
	if (!d) return 0;
	while ((e = readdir(d))) n += e->d_name[0] != '.';
	closedir(d);
	return n;
}

static const char *aside_of(const char *root, const char *path)
{
	static char a[1600];

	replace_aside(root, path, a, sizeof a);
	return a;
}

int main(void)
{
	char dir[512], aside[512], path[700], tmp[720], longn[1200];
	int st;

	snprintf(root, sizeof root, "%s/replace-XXXXXX", getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp");
	if (!mkdtemp(root)) { perror(root); return 1; }
	replace_test_root = root;
	snprintf(dir, sizeof dir, "%s/Saves", root);   mkdir(dir, 0755);
	snprintf(dir, sizeof dir, "%s/Saves/Nintendo 64", root); mkdir(dir, 0755);
	snprintf(aside, sizeof aside, "%s" REPLACE_DIR, root);
	snprintf(path, sizeof path, "%s/100%% %%2F Game.auto.state", dir);
	snprintf(tmp, sizeof tmp, "%s.tmp", path);

	for (int wait = 0; wait < 2; wait++)
		for (int step = 0; step <= 3; step++) {
			if (!wait && step == 3) continue;
			put(path, "old"); put(tmp, "new");
			fflush(stdout);
			if (fork() == 0) {
				replace_test_stop = step;
				if ((wait ? replace_file_sync : replace_file)(tmp, path) != 0) _exit(1);
				_exit(0);
			}
			wait4(-1, &st, 0, NULL);
			ck(WIFEXITED(st) && WEXITSTATUS(st) == 0, "the replacement itself", step);
			ck((access(path, F_OK) != 0) == (step == 1), "the name is missing only after step 1", step);
			replace_restore(dir);
			ck(has(path, step == 1 ? "old" : "new"), "a whole file is back at the name", step);
			ck(files(aside) == 0, "no aside is left", step);
			if (step == 1) { ck(has(tmp, "new"), "the new one is still beside it", step); unlink(tmp); }
			ck(files(dir) == 1, "nothing else is left in the folder", step);
		}

	/* An aside from an earlier replacement does not come back over a newer file. */
	{
		char a[1600];
		replace_aside(root, path, a, sizeof a);
		put(a, "older"); put(path, "old"); put(tmp, "new");
		ck(replace_file_sync(tmp, path) == 0 && has(path, "new") && files(aside) == 0, "over a stale aside", 0);
	}
	unlink(path); put(tmp, "first");
	ck(replace_file_sync(tmp, path) == 0 && has(path, "first") && files(aside) == 0, "a file that was not there", 0);
	ck(replace_file_sync(tmp, path) == -1 && has(path, "first") && files(aside) == 0, "no new file: the old one stays", 0);
	/* A name too long to set aside is replaced as before. */
	snprintf(longn, sizeof longn, "%s/%0240d", dir, 7); put(longn, "old"); put(tmp, "new");
	ck(replace_file_sync(tmp, longn) == 0 && has(longn, "new") && files(aside) == 0, "a very long name", 0);

	/* Not ASCII. */
	{
		char u[900];
		snprintf(u, sizeof u, "%s/Pok\u00e9mon \u8d64 100%%.auto.state", dir);
		put(u, "old"); put(tmp, "new"); fflush(stdout);
		if (fork() == 0) { replace_test_stop = 1; replace_file_sync(tmp, u); _exit(0); }
		wait(NULL);
		ck(access(u, F_OK) != 0, "not ASCII: set aside", 1);
		replace_restore(dir);
		ck(has(u, "old") && files(aside) == 0, "not ASCII: back at its name", 1);
		unlink(u); unlink(tmp);
	}
	/* Another process between its two renames: a restore waits, and leaves its aside alone. */
	{
		int fd = replace_lock(root, true);
		char a[1600];
		put(path, "old"); put(tmp, "new");
		replace_aside(root, path, a, sizeof a);
		fflush(stdout);
		if (fork() == 0) { close(fd); replace_restore(dir); _exit(0); }
		rename(path, a); usleep(200000); 
		ck(access(path, F_OK) != 0 && has(a, "old"), "a restore waits for a swap under way", 1);
		rename(tmp, path); close(fd); wait(NULL);
		ck(has(path, "new") && files(aside) == 0, "then drops the old one", 2);
		/* Held for good (a frozen holder): replaced all the same. */
		fd = replace_lock(root, true); put(tmp, "newer");
		ck(replace_file_sync(tmp, path) == 0 && has(path, "newer") && files(aside) == 0, "no lock: a plain rename", 0);
		close(fd);
	}
	/* Killed while it holds the lock: the next one gets it. */
	{
		int p[2]; char c; pid_t pid;
		put(path, "old");
		if (pipe(p)) return 1;
		fflush(stdout);
		if ((pid = fork()) == 0) {
			char a[1600];
			replace_lock(root, true); replace_aside(root, path, a, sizeof a); rename(path, a);
			if (write(p[1], "x", 1) != 1) _exit(1);
			pause(); _exit(0);
		}
		ck(read(p[0], &c, 1) == 1 && access(path, F_OK) != 0, "set aside, then killed", 1);
		kill(pid, SIGKILL); wait(NULL); close(p[0]); close(p[1]);
		replace_restore(dir);
		ck(has(path, "old") && files(aside) == 0, "back after a SIGKILL", 1);
	}
	/* The upload's and the shrinker's way: cut off after the sync, before the drop. */
	for (int behind = 0; behind < 2; behind++) {
		put(path, "old"); put(tmp, "new"); fflush(stdout);
		if (fork() == 0) {
			replace_test_stop = 3;
			if ((behind ? replace_file_behind : replace_file_keep)(tmp, path) != 0) _exit(1);
			pause(); _exit(1);           /* the thread ends the process */
		}
		wait4(-1, &st, 0, NULL);
		ck(WIFEXITED(st) && WEXITSTATUS(st) == 0, "ended between swap and drop", behind);
		ck(has(path, "new") && files(aside) == 1, "the new one is in, the old one still aside", behind);
		replace_restore(dir);
		ck(has(path, "new") && files(aside) == 0, "the new one stays, the aside goes", behind);
	}
	/* The same name again while the first drop is pending: that drop leaves the second's aside alone. */
	{
		replace_old one, two;
		put(path, "0"); put(tmp, "1");
		ck(replace_swap(tmp, path, &one, true) == 0 && one.path[0], "first upload", 0);
		put(tmp, "2");
		ck(replace_swap(tmp, path, &two, true) == 0 && two.path[0], "second upload", 0);
		replace_drop(&one);
		ck(has(path, "2") && has(aside_of(root, path), "1"), "the first drop leaves the second's aside", 0);
		replace_drop(&two);
		ck(has(path, "2") && files(aside) == 0, "the second drop takes it", 0);
	}
	/* Twenty uploads of one name in a row, threads and all. */
	{
		char v[8]; int i;
		for (i = 0; i < 20; i++) {
			snprintf(v, sizeof v, "v%d", i); put(tmp, v);
			ck(replace_file_behind(tmp, path) == 0 && has(path, v), "an upload is in at once", i);
		}
		for (i = 0; i < 500 && files(aside); i++) usleep(20000);
		ck(has(path, v) && files(aside) == 0, "the last one stays, no aside is left", 0);
	}
	/* Nothing there before: no aside, no thread. */
	unlink(path); put(tmp, "first");
	ck(replace_file_behind(tmp, path) == 0 && has(path, "first") && files(aside) == 0, "a new file", 1);
	/* No aside folder to be had, or on another mount: a plain rename. */
	rmdir(aside); put(aside, "a file"); put(tmp, "new");
	ck(replace_file_sync(tmp, path) == 0 && has(path, "new"), "a file where the folder goes", 0);
	unlink(aside);
	{
		char shm[] = "/dev/shm/replace-XXXXXX"; struct stat a, b;
		if (mkdtemp(shm)) {
			if (stat(shm, &a) == 0 && stat(root, &b) == 0 && a.st_dev != b.st_dev && symlink(shm, aside) == 0) {
				put(tmp, "newer");
				ck(replace_file_sync(tmp, path) == 0 && has(path, "newer") && files(shm) == 0, "an aside folder on another mount", 0);
				unlink(aside);
			} else printf("  note: no second filesystem here; the other-mount case did not run\n");
			rmdir(shm);
		}
	}
	/* A folder that cannot be written: the old one stays, and the saver hears of it. */
	if (geteuid() != 0) {
		put(tmp, "never"); chmod(dir, 0555);
		ck(replace_file_sync(tmp, path) == -1 && has(path, "newer") && files(aside) == 0, "a read-only folder", 0);
		chmod(dir, 0755); unlink(tmp);
	}

	unlink(longn); unlink(path); rmdir(aside); rmdir(dir);
	snprintf(dir, sizeof dir, "%s/Saves", root); rmdir(dir);
	ck(rmdir(root) == 0, "the test folder is empty again", 0);
	if (bad) return 1;
	printf("ok: a file replaced on the old exFAT driver survives a stop at every step\n");
	return 0;
}
