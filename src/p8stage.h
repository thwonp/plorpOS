/* SPDX-License-Identifier: MIT */
#ifndef PLORPOS_P8STAGE_H
#define PLORPOS_P8STAGE_H

/* Android does not run code from shared storage, where the player's Bios folder
 * is: PICO-8 is started from a copy in the app's own files (pdroid-0v3.4). In a
 * header for tools/p8stage-check.c. */

#include <fcntl.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

/* to = from, whole or not at all, with from's time: the next start compares it. */
static bool p8_copy(int in, const struct stat *st, const char *to)
{
	struct timespec tm[2] = { st->st_mtim, st->st_mtim };
	char tmp[1024], buf[65536];
	off_t left = st->st_size;
	ssize_t n = 0;
	bool ok;
	int out;

	if (snprintf(tmp, sizeof tmp, "%s.new", to) >= (int)sizeof tmp) return false;
	if ((out = open(tmp, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0700)) < 0) return false;
	while (left > 0 && (n = read(in, buf, sizeof buf)) > 0 && write(out, buf, (size_t)n) == n) left -= n;
	ok = left == 0 && futimens(out, tm) == 0 && fsync(out) == 0;
	ok = close(out) == 0 && ok;
	if (ok && rename(tmp, to) == 0) return true;
	unlink(tmp);
	return false;
}

/* <bios>/pico8_64 as <dir>/pico8_64, copied when it is not the same file any
 * more. NULL when PICO-8 can start, else what to tell the player. */
static const char *p8_stage(const char *bios, const char *dir)
{
	const char *why = NULL;
	char p[1024], to[1024];
	unsigned char h[20];
	struct stat st, had;
	int in;

	snprintf(p, sizeof p, "%s/pico8_64", bios);
	if ((in = open(p, O_RDONLY | O_CLOEXEC)) < 0) return "needs Bios/pico8_64";
	snprintf(p, sizeof p, "%s/pico8.dat", bios);
	snprintf(to, sizeof to, "%s/pico8_64", dir);
	if (access(p, R_OK) != 0) why = "needs Bios/pico8.dat";
	/* ELF, 64-bit, AArch64: the Raspberry Pi zip has 32-bit ones beside it. */
	else if (fstat(in, &st) != 0 || pread(in, h, sizeof h, 0) != (ssize_t)sizeof h ||
	         memcmp(h, "\177ELF\2", 5) || h[18] != 183 || h[19] != 0)
		why = "Bios/pico8_64 is not the 64-bit Raspberry Pi version";
	else if (stat(to, &had) != 0 || had.st_size != st.st_size || had.st_mtime != st.st_mtime) {
		mkdir(dir, 0700);
		if (!p8_copy(in, &st, to)) why = "No space to start PICO-8";
	}
	close(in);
	return why;
}

#endif
