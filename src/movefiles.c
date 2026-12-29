/* SPDX-License-Identifier: MIT */
#include "movefiles.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

#define PATH_N 2048
#define PART   ".plorp-move.part"
#define BUF    (1 << 20)
#define SPARE  (32ll << 20)     /* left free at the end */
#define FAT_MAX 0xffffffffll

typedef struct {
	mf_job *j;
	bool counting, same_fs, fat;
	unsigned char *buf, *buf2;
} walk;

static void make_dirs(const char *path)
{
	char p[PATH_N];

	snprintf(p, sizeof p, "%s", path);
	for (char *s = p + 1; *s; s++)
		if (*s == '/') { *s = '\0'; mkdir(p, 0755); *s = '/'; }
	mkdir(p, 0755);
}

static bool inside(const char *path, const char *dir)
{
	size_t n = strlen(dir);

	return !strncasecmp(path, dir, n) && (path[n] == '\0' || path[n] == '/');
}

bool mf_overlaps(const mf_job *j)
{
	char a[PATH_N], b[PATH_N];

	for (int i = 0; i < j->nroot; i++) {
		snprintf(a, sizeof a, "%s/%s", j->from, j->root[i]);
		snprintf(b, sizeof b, "%s/%s", j->to, j->root[i]);
		if (inside(j->to, a) || inside(j->from, b)) return true;
	}
	return false;
}

bool mf_any(const char *dir, const char *root)
{
	char p[PATH_N];
	struct dirent *e;
	bool any = false;
	DIR *d;

	if (snprintf(p, sizeof p, "%s/%s", dir, root) >= (int)sizeof p || !(d = opendir(p))) return false;
	while (!any && (e = readdir(d))) {
		char q[PATH_N];
		struct stat st;

		if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..") || !strcmp(e->d_name, PART)) continue;
		if (snprintf(q, sizeof q, "%s/%s", p, e->d_name) >= (int)sizeof q || lstat(q, &st)) continue;
		any = S_ISREG(st.st_mode) || (S_ISDIR(st.st_mode) && mf_any(p, e->d_name));
	}
	closedir(d);
	return any;
}

/* A FAT card holds no file of 4 GB. Android mounts a card at /mnt/media_rw/<name> and shows it as /storage/<name>. */
static bool on_fat(const char *path)
{
	char line[1024], dev[256], at[256], type[32], want[256];
	FILE *f;
	bool fat = false;

	if (sscanf(path, "/storage/%200[^/]", at) != 1 || !(f = fopen("/proc/self/mounts", "r"))) return false;
	snprintf(want, sizeof want, "/mnt/media_rw/%.200s", at);
	while (!fat && fgets(line, sizeof line, f))
		fat = sscanf(line, "%255s %255s %31s", dev, at, type) == 3 && !strcmp(at, want) && !strcmp(type, "vfat");
	fclose(f);
	return fat;
}

static ssize_t read_full(int fd, unsigned char *b, size_t n)
{
	size_t at = 0;

	while (at < n) {
		ssize_t r = read(fd, b + at, n - at);

		if (r < 0 && errno == EINTR) continue;
		if (r < 0) return -1;
		if (!r) break;
		at += (size_t)r;
	}
	return (ssize_t)at;
}

/* 1 the same to the byte, 0 not, -1 stopped. `count`: this is half of the file's share of the progress. */
static int same(walk *w, const char *a, const char *b, bool count)
{
	int fa = open(a, O_RDONLY | O_CLOEXEC), fb = open(b, O_RDONLY | O_CLOEXEC), r = fa >= 0 && fb >= 0;

	while (r == 1) {
		ssize_t n, m;

		if (w->j->cancel) { r = -1; break; }
		n = read_full(fa, w->buf, BUF);
		m = read_full(fb, w->buf2, BUF);
		if (n < 0 || n != m || memcmp(w->buf, w->buf2, (size_t)n)) r = 0;
		if (r != 1 || n == 0) break;
		if (count) w->j->done += n / 2;
	}
	if (fa >= 0) close(fa);
	if (fb >= 0) close(fb);
	return r;
}

/* 1 copied and compared, 0 failed, -1 stopped, -2 too big for the card. */
static int copy(walk *w, const char *src, const char *part, const struct stat *st)
{
	int in = open(src, O_RDONLY | O_CLOEXEC), out, r = 1;
	struct timespec tm[2] = { st->st_atim, st->st_mtim };

	if (in < 0) return 0;
	out = open(part, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
	if (out < 0) { close(in); return 0; }
	while (r == 1) {
		ssize_t n = read_full(in, w->buf, BUF);

		if (n < 0) r = 0;
		if (n <= 0) break;
		for (ssize_t at = 0; r == 1 && at < n; ) {
			ssize_t k = write(out, w->buf + at, (size_t)(n - at));

			if (k < 0 && errno == EINTR) continue;
			if (k <= 0) r = k < 0 && errno == EFBIG ? -2 : 0;
			else at += k;
		}
		w->j->done += n - n / 2;
		if (w->j->cancel) r = -1;
	}
	if (r == 1 && fsync(out)) r = 0;
	/* So that the compare reads the card. */
	posix_fadvise(out, 0, 0, POSIX_FADV_DONTNEED);
	futimens(out, tm);          /* a card may refuse */
	if (close(out) && r == 1) r = 0;
	close(in);
	return r == 1 ? same(w, src, part, true) : r;
}

static void dir_sync(const char *dir)
{
	int fd = open(dir, O_RDONLY | O_DIRECTORY | O_CLOEXEC);

	if (fd >= 0) { fsync(fd); close(fd); }
}

static void one_file(walk *w, const char *src, const char *dstdir, const char *name, const struct stat *st)
{
	char dst[PATH_N], part[PATH_N];
	struct stat ds;
	mf_job *j = w->j;
	bool taken;
	long long before = j->done;
	int r;

	if (snprintf(dst, sizeof dst, "%s/%s", dstdir, name) >= (int)sizeof dst ||
	    snprintf(part, sizeof part, "%s/" PART, dstdir) >= (int)sizeof part) { if (!w->counting) j->failed++; return; }
	taken = lstat(dst, &ds) == 0;
	if (w->counting) {
		if (taken || (w->fat && st->st_size > FAT_MAX)) return;
		j->files++;
		j->total += st->st_size;
		return;
	}
	if (taken) {
		if (S_ISREG(ds.st_mode) && ds.st_size == st->st_size && !(ds.st_ino == st->st_ino && ds.st_dev == st->st_dev) &&
		    same(w, src, dst, false) == 1 && !unlink(src)) return;
		if (!j->cancel) j->kept++;
		return;
	}
	if (w->fat && st->st_size > FAT_MAX) { j->big++; return; }
	make_dirs(dstdir);
	if (w->same_fs) {
		r = !rename(src, dst);
	} else {
		r = copy(w, src, part, st);
		if (r == 1 && rename(part, dst)) r = 0;
		if (r != 1) unlink(part);
		else {
			dir_sync(dstdir);
			if (unlink(src)) r = 0;
		}
	}
	if (r == -1) { j->done = before; return; }
	j->done = before + st->st_size;
	if (r == 1) j->moved++;
	else if (r == -2) j->big++;
	else {
		j->failed++;
		fprintf(stderr, "move: failed %s: %s\n", src, strerror(errno));
	}
}

static void tree(walk *w, const char *rel)
{
	char src[PATH_N], dst[PATH_N];
	struct dirent *e;
	char **names = NULL;
	size_t n = 0, cap = 0;
	DIR *d;

	if (w->j->skip[0] && !strcasecmp(rel, w->j->skip)) return;
	if (snprintf(src, sizeof src, "%s/%s", w->j->from, rel) >= (int)sizeof src ||
	    snprintf(dst, sizeof dst, "%s/%s", w->j->to, rel) >= (int)sizeof dst || !(d = opendir(src))) return;
	/* All names first: what a readdir gives while its folder empties is anyone's guess. */
	while ((e = readdir(d))) {
		if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..") || !strcmp(e->d_name, PART)) continue;
		if (n == cap) {
			char **p = realloc(names, (cap = cap ? cap * 2 : 64) * sizeof *names);

			if (!p) { w->j->failed++; break; }
			names = p;
		}
		if (!(names[n] = strdup(e->d_name))) { w->j->failed++; break; }
		n++;
	}
	closedir(d);
	for (size_t i = 0; i < n; i++) {
		char p[PATH_N], r[PATH_N];
		struct stat st;

		if (!w->j->cancel && snprintf(p, sizeof p, "%s/%s", src, names[i]) < (int)sizeof p &&
		    snprintf(r, sizeof r, "%s/%s", rel, names[i]) < (int)sizeof r && !lstat(p, &st)) {
			if (S_ISDIR(st.st_mode)) tree(w, r);
			else if (S_ISREG(st.st_mode)) one_file(w, p, dst, names[i], &st);
		}
		free(names[i]);
	}
	free(names);
	if (!w->counting) rmdir(src);   /* only when empty */
}

void mf_run(mf_job *j)
{
	walk w = { .j = j, .counting = true };
	struct stat a, b;
	struct statvfs v;

	j->total = j->done = 0;
	j->files = j->moved = j->kept = j->big = j->failed = 0;
	j->phase = MF_COUNT;
	make_dirs(j->to);
	w.buf = malloc(BUF);
	w.buf2 = malloc(BUF);
	if (!w.buf || !w.buf2 || stat(j->from, &a) || stat(j->to, &b)) {
		j->failed++;
		j->phase = MF_DONE;
		goto out;
	}
	w.same_fs = a.st_dev == b.st_dev;
	w.fat = !w.same_fs && on_fat(j->to);
	for (int i = 0; i < j->nroot; i++) tree(&w, j->root[i]);
	if (!j->cancel && !w.same_fs && !statvfs(j->to, &v)) {
		j->need = j->total + SPARE;
		j->room = (long long)v.f_bavail * (long long)v.f_frsize;
		if (j->need > j->room) { j->phase = MF_NOROOM; goto out; }
	}
	w.counting = false;
	j->phase = MF_MOVE;
	for (int i = 0; i < j->nroot && !j->cancel; i++) tree(&w, j->root[i]);
	j->phase = j->cancel ? MF_CANCELLED : MF_DONE;
out:
	free(w.buf);
	free(w.buf2);
}
