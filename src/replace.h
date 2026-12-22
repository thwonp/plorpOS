/* SPDX-License-Identifier: MIT */
#ifndef PLORPOS_REPLACE_H
#define PLORPOS_REPLACE_H

/* rename(tmp, path) over a file that exists, without losing its space on the card
 * (plorpos-7ny.48). The same file in plorpOS and Diatom: change both.
 *
 * The exFAT driver in the H700's kernel, 4.9.170, never frees a file that a
 * rename replaced: every state and settings write cost the card the old one's
 * size, for good. It does free what is unlinked. So there, and only there, the
 * old file goes aside first. Measured clean, and left alone: exFAT on 4.9.191
 * (Brick Pro), 6.1 (GKD) and 7.2 (RG DS); vfat on the H700.
 *
 *   1. path -> <card>/.plorpos-aside/<path, / as %2F>   the old one, aside
 *   2. tmp  -> path                                     the new one, in
 *   3. sync (not in replace_file), then unlink the aside
 *
 * A stop after 1 leaves no file at path, so replace_restore() runs at the start
 * of both programs, before anything looks for a save, and in the launcher after
 * a killed Diatom: an aside whose path is missing goes back, any other is
 * dropped. The two renames, a drop and a restore each hold a lock on the folder,
 * which a killed process lets go of, so no one meets another's half-done one.
 * One folder at the card's root, so no game list, art scan, sync share or
 * Delete Game ever meets an aside. Whatever cannot be done (a name too long, no
 * folder, another mount, no lock in a second) is the plain rename it was. */

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>
#if defined(__linux__)
#include <sys/statfs.h>
#include <sys/utsname.h>
#endif

#define REPLACE_DIR "/.plorpos-aside"

#ifdef REPLACE_TEST            /* tools/replace-check.c: the detour on any filesystem, cut off after a step */
static const char *replace_test_root;
static int replace_test_stop;
#define REPLACE_STEP(n) do { if (replace_test_stop == (n)) _exit(0); } while (0)
#else
#define REPLACE_STEP(n) do { } while (0)
#endif

/* The card's root as path spells it, when the detour is needed there. */
static inline bool replace_root(const char *path, char *root, size_t n)
{
#ifdef REPLACE_TEST
	return snprintf(root, n, "%s", replace_test_root) < (int)n && !strncmp(path, root, strlen(root));
#elif defined(__linux__)
	struct utsname u;
	struct statfs fs;
	struct stat st, up;
	char *sl;

	if (path[0] != '/' || uname(&u) != 0 || strncmp(u.release, "4.9.170", 7) != 0) return false;
	if (snprintf(root, n, "%s", path) >= (int)n) return false;
	*strrchr(root, '/') = '\0';
	if (!root[0] || statfs(root, &fs) != 0 || (unsigned long)fs.f_type != 0x2011BAB0ul || stat(root, &st) != 0) return false;
	while ((sl = strrchr(root, '/')) && sl != root) {
		*sl = '\0';
		if (stat(root, &up) != 0 || up.st_dev != st.st_dev) { *sl = '/'; break; }
	}
	return true;
#else
	(void)path; (void)root; (void)n;
	return false;
#endif
}

/* Where path's old file goes; false when its name would be too long. */
static inline bool replace_aside(const char *root, const char *path, char *out, size_t n)
{
	size_t k = (size_t)snprintf(out, n, "%s" REPLACE_DIR "/", root), from = k;
	const char *p = path + strlen(root) + 1;

	for (; *p && k + 4 < n; p++) {
		if (*p == '/' || *p == '%') k += (size_t)sprintf(out + k, "%%%02X", (unsigned char)*p);
		else out[k++] = *p;
	}
	out[k] = '\0';
	return !*p && k - from <= 250;
}

/* The folder, locked; close() lets go. -1: not there, or held for a second. */
static inline int replace_lock(const char *root, bool make)
{
	char dir[1700];
	int fd, i;

	snprintf(dir, sizeof dir, "%s" REPLACE_DIR, root);
	if (make) mkdir(dir, 0755);
	if ((fd = open(dir, O_RDONLY | O_DIRECTORY | O_CLOEXEC)) < 0) return -1;
	for (i = 0; i < 100; i++) {
		if (flock(fd, LOCK_EX | LOCK_NB) == 0) return fd;
		usleep(10000);
	}
	close(fd);
	return -1;
}

/* The old file, set aside; path is "" when nothing was. Which file it is, for a
 * later replacement may have put another one there. */
typedef struct { char path[1600]; ino_t ino; off_t size; time_t mtime; } replace_old;

/* Step 3, the new file being on the card. Does nothing when nothing was set aside. */
static inline void replace_drop(const replace_old *old)
{
	char root[1600];
	struct stat st;
	int fd;

	if (!old->path[0]) return;
	snprintf(root, sizeof root, "%s", old->path);
	*strstr(root, REPLACE_DIR "/") = '\0';
	if ((fd = replace_lock(root, false)) < 0) return;   /* the next start does it */
	if (stat(old->path, &st) == 0 && st.st_ino == old->ino && st.st_size == old->size && st.st_mtime == old->mtime)
		unlink(old->path);
	close(fd);
}

/* Steps 1 and 2. 0 or -1 as rename. sure: an aside still there waits for the card before it goes. */
static inline int replace_swap(const char *tmp, const char *path, replace_old *old, bool sure)
{
	char root[1200];
	struct stat st;
	int e, fd;

	old->path[0] = '\0';
	if (stat(path, &st) != 0 || !replace_root(path, root, sizeof root) ||
	    !replace_aside(root, path, old->path, sizeof old->path) || (fd = replace_lock(root, true)) < 0) {
		old->path[0] = '\0';
		return rename(tmp, path);
	}
	if (access(old->path, F_OK) == 0) {  /* the last replacement's, not dropped yet */
		if (sure) sync();            /* path on the card first */
		unlink(old->path);
	}
	if (rename(path, old->path) != 0 || stat(old->path, &st) != 0) {
		old->path[0] = '\0';
		e = rename(tmp, path);
		close(fd);
		return e;
	}
	REPLACE_STEP(1);
	if (rename(tmp, path) != 0) {
		e = errno;
		rename(old->path, path);
		old->path[0] = '\0';
		close(fd);
		errno = e;
		return -1;
	}
	old->ino = st.st_ino;
	old->size = st.st_size;
	old->mtime = st.st_mtime;
	REPLACE_STEP(2);
	close(fd);
	return 0;
}

/* Replaced, and on the card when it returns, on every device. */
static inline int replace_file_sync(const char *tmp, const char *path)
{
	replace_old old;

	if (replace_swap(tmp, path, &old, true) != 0) return -1;
	sync();
	REPLACE_STEP(3);
	replace_drop(&old);
	return 0;
}

/* The old one goes only once the new one is on the card; no sync where nothing was
 * set aside, so a plain rename on every other device. replace_file_keep() waits for
 * that; replace_file_behind() leaves it to a thread, or without one to the next start. */
static inline int replace_file_keep(const char *tmp, const char *path)
{
	replace_old old;

	if (replace_swap(tmp, path, &old, true) != 0) return -1;
	if (old.path[0]) sync();
	REPLACE_STEP(3);
	replace_drop(&old);
	return 0;
}

static inline void *replace_behind(void *old)
{
	sync();
	REPLACE_STEP(3);
	replace_drop(old);
	free(old);
	return NULL;
}

static inline int replace_file_behind(const char *tmp, const char *path)
{
	replace_old old, *own;
	pthread_t t;

	if (replace_swap(tmp, path, &old, true) != 0) return -1;
	if (!old.path[0] || !(own = malloc(sizeof *own))) return 0;
	*own = old;
	if (pthread_create(&t, NULL, replace_behind, own) == 0) pthread_detach(t);
	else free(own);
	return 0;
}

/* Nobody waits for the card: no sync. So a power cut in the seconds after it can
 * leave the name on space already given back, as a rename does on any driver
 * that frees; this one's plain rename does not. Only for what is made again or
 * hardly matters: scan and server lists, fetched covers, screenshots,
 * downloads, the music queue, the active achievements. A state or a save
 * takes replace_file_sync(); a shrunk cover, which may be the player's own,
 * replace_file_keep(); a file sent over Wi-Fi, replace_file_behind(). What a
 * player made (playlists, favorites, bookmarks, listening history, sign-ins,
 * subscriptions), and boot.env, which the boot script sources, stay with
 * rename(): it leaks a cluster an edit, and is safe. */
static inline int replace_file(const char *tmp, const char *path)
{
	replace_old old;

	if (replace_swap(tmp, path, &old, false) != 0) return -1;
	replace_drop(&old);
	return 0;
}

/* Before anything looks for a file; on is any folder on the card. */
static inline void replace_restore(const char *on)
{
	char root[1200], probe[1200], dir[1300];
	bool synced = false;
	struct dirent *e;
	DIR *d;
	int fd;

	if (snprintf(probe, sizeof probe, "%s/x", on) >= (int)sizeof probe || !replace_root(probe, root, sizeof root)) return;
	snprintf(dir, sizeof dir, "%s" REPLACE_DIR, root);
	if ((fd = replace_lock(root, false)) < 0) return;
	if (!(d = opendir(dir))) { close(fd); return; }
	while ((e = readdir(d))) {
		char from[1600], to[2000];
		size_t k;
		unsigned c;

		if (e->d_name[0] == '.' && (!e->d_name[1] || !strcmp(e->d_name, ".."))) continue;
		snprintf(from, sizeof from, "%s/%s", dir, e->d_name);
		k = (size_t)snprintf(to, sizeof to, "%s/", root);
		for (const char *p = e->d_name; *p && k + 1 < sizeof to; p++) {
			if (*p == '%' && sscanf(p + 1, "%2X", &c) == 1) { to[k++] = (char)c; p += 2; }
			else to[k++] = *p;
		}
		to[k] = '\0';
		if (access(to, F_OK) == 0) {
			if (!synced) sync();     /* the newer one may be in memory only */
			synced = true;
			unlink(from);
		}
		else if (rename(from, to) == 0) fprintf(stderr, "replace: %s put back\n", to);
	}
	closedir(d);
	close(fd);
}

#endif
