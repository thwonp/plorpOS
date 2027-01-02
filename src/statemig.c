/* SPDX-License-Identifier: MIT */
#include "statemig.h"

#include <dirent.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <utime.h>

int statemig_fold(const char *from, const char *to)
{
	DIR *d = opendir(from);
	struct dirent *e;
	int moved = 0;

	if (!d) return -1;
	while ((e = readdir(d))) {
		char src[1024], dst[1024], bak[1040];
		struct stat ss, ds;

		if (e->d_name[0] == '.') continue;
		if (snprintf(src, sizeof src, "%s/%s", from, e->d_name) >= (int)sizeof src ||
		    snprintf(dst, sizeof dst, "%s/%s", to, e->d_name) >= (int)sizeof dst) continue;
		if (stat(src, &ss) || !S_ISREG(ss.st_mode)) continue;
		if (!stat(dst, &ds)) {
			if (ss.st_mtime <= ds.st_mtime) continue;
			snprintf(bak, sizeof bak, "%s.old", dst);
			if (!access(bak, F_OK) || rename(dst, bak)) continue;
		}
		if (!rename(src, dst)) moved++;
	}
	closedir(d);
	rmdir(from);   /* only succeeds when empty */
	return moved;
}

/* Copy, never move: the source stays. The copy keeps the source's times, which Load picks its slot by and the slot
 * strip shows (plorpos-lxzb.37); where they cannot be set the copy stands without them. A copy is written under a dot name and renamed in, so a power cut leaves no
 * half-file under a real name (a short .state would be read as one). */
static int copy_file(const char *src, const char *dst)
{
	char tmp[1040], buf[16384];
	FILE *in = fopen(src, "rb"), *out;
	struct stat ss;
	size_t n;
	int ok = 1;

	if (!in) return 0;
	snprintf(tmp, sizeof tmp, "%s.part", dst);
	if (!(out = fopen(tmp, "wb"))) { fclose(in); return 0; }
	while (ok && (n = fread(buf, 1, sizeof buf, in)) > 0)
		if (fwrite(buf, 1, n, out) != n) ok = 0;
	if (ferror(in)) ok = 0;
	int timed = !fstat(fileno(in), &ss);
	fclose(in);
	if (fclose(out)) ok = 0;
	if (ok && timed) utime(tmp, &(struct utimbuf){ .actime = ss.st_atime, .modtime = ss.st_mtime });
	if (ok && !rename(tmp, dst)) return 1;
	unlink(tmp);
	return 0;
}

int statemig_copy_once(const char *from, const char *to, const char *marker)
{
	DIR *d;
	struct dirent *e;
	char mk[1024];
	int copied = 0;

	if (snprintf(mk, sizeof mk, "%s/%s", to, marker) >= (int)sizeof mk) return -1;
	if (!access(mk, F_OK)) return -1;
	if (!(d = opendir(from))) return -1;
	mkdir(to, 0755);
	while ((e = readdir(d))) {
		char src[1024], dst[1024];
		struct stat ss;
		size_t l = strlen(e->d_name);

		if (e->d_name[0] == '.') continue;
		if (l > 5 && !strcmp(e->d_name + l - 5, ".part")) continue;
		if (snprintf(src, sizeof src, "%s/%s", from, e->d_name) >= (int)sizeof src ||
		    snprintf(dst, sizeof dst, "%s/%s", to, e->d_name) >= (int)sizeof dst) continue;
		if (stat(src, &ss) || !S_ISREG(ss.st_mode)) continue;
		if (!access(dst, F_OK)) continue;
		if (copy_file(src, dst)) copied++;
	}
	closedir(d);
	{	FILE *f = fopen(mk, "w");   /* even when nothing was there to copy: once is once */
		if (f) fclose(f);
	}
	return copied;
}
