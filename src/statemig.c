/* SPDX-License-Identifier: MIT */
#include "statemig.h"

#include <dirent.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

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
