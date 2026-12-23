/* SPDX-License-Identifier: MIT */
/* See atomic.h. No SDL and no platform header, deliberately: the two files
 * that most need this are cheevos.c, which is kept SDL-free so its checks can
 * link without a window, and rafetch.c, which is checked the same way. */
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#include "atomic.h"
#include "replace.h"

/* Beside the target, not in /tmp: rename cannot cross filesystems, and on this
 * device /tmp is a RAM overlay while everything here is on the card. */
static void tmp_path(const char *path, char *out, size_t n)
{
	snprintf(out, n, "%s.new", path);
}

FILE *atomic_open(const char *path, int mode)
{
	char tmp[1024];
	FILE *f;
	int fd;

	if (!path || !*path) return NULL;
	tmp_path(path, tmp, sizeof tmp);

	/* O_CREAT with the mode rather than chmod after: a file created readable
	 * and tightened afterwards has a window where it is not. */
	fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC, (mode_t)mode);
	if (fd < 0) return NULL;
	f = fdopen(fd, "w");
	if (!f) { close(fd); unlink(tmp); return NULL; }
	return f;
}

bool atomic_commit(FILE *f, const char *path)
{
	char tmp[1024];
	bool ok;

	if (!f) return false;
	tmp_path(path, tmp, sizeof tmp);

	/* Flush before renaming. Without this the rename can land while the
	 * contents are still in a buffer, which is the same lost-data window in a
	 * different place. */
	ok = fflush(f) == 0;
	if (ok) ok = fsync(fileno(f)) == 0;
	if (fclose(f) != 0) ok = false;

	if (!ok || replace_file_sync(tmp, path) != 0) {
		unlink(tmp);
		return false;
	}
	/* Without the sync in it the rename reaches the card only with writeback, up to
	 * 30 s later, and a hard power-off inside that window brings back the
	 * previous file. It likely also narrows the window in which a reset
	 * mid-writeback can leave exFAT's bitmap and directory disagreeing, the
	 * suspected cause of cross-linked files (TortOS-pq0). About 25 ms on the
	 * card. */
	return true;
}

/* The commit above is two to three hundred milliseconds on this card when
 * nothing else is dirty and over a second when something is - fsync, then a
 * whole-card sync() - and a launch made three of them before the game was
 * sent. Measured on the RG35XX H, 2026-10-27: 255-1819 ms in the two
 * bookmarks alone. So this one renames at once, which is all a reader needs,
 * and has the sync done behind it: the same durability a moment later, with
 * nobody waiting. For files a lost write costs a stale bookmark, never
 * settings or saves. */
static void *sync_behind(void *arg)
{
	(void)arg;
	sync();
	return NULL;
}

bool atomic_commit_lazy(FILE *f, const char *path)
{
	char tmp[1024];
	pthread_t t;
	bool ok;

	if (!f) return false;
	tmp_path(path, tmp, sizeof tmp);
	ok = fflush(f) == 0;
	if (fclose(f) != 0) ok = false;
	if (!ok || replace_file(tmp, path) != 0) {
		unlink(tmp);
		return false;
	}
	if (pthread_create(&t, NULL, sync_behind, NULL) == 0) pthread_detach(t);
	return true;
}

static bool same_bytes(const char *a, const char *b)
{
	FILE *x = fopen(a, "rb"), *y = x ? fopen(b, "rb") : NULL;
	char p[4096], q[4096];
	bool same = y != NULL;
	size_t n;

	while (same) {
		n = fread(p, 1, sizeof p, x);
		same = fread(q, 1, sizeof q, y) == n && !memcmp(p, q, n) && !ferror(x) && !ferror(y);
		if (n < sizeof p) break;
	}
	if (x) fclose(x);
	if (y) fclose(y);
	return same;
}

int rename_changed(const char *tmp, const char *path)
{
	if (!same_bytes(tmp, path)) return rename(tmp, path);
	unlink(tmp);
	return 0;
}

void atomic_abort(FILE *f, const char *path)
{
	char tmp[1024];

	if (f) fclose(f);
	tmp_path(path, tmp, sizeof tmp);
	unlink(tmp);
}
