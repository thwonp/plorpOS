/* SPDX-License-Identifier: MIT */
#ifndef PLORPOS_P8STAGE_H
#define PLORPOS_P8STAGE_H

/* Android does not run code from shared storage, where the player's Bios folder
 * is: PICO-8 is started from a copy in the app's own files (pdroid-0v3.4). In a
 * header for tools/p8stage-check.c. */

#include <fcntl.h>
#include <stdbool.h>
#include <stdint.h>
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

/* n bytes at b, the lowest first. */
static uint64_t p8_num(const unsigned char *b, int n)
{
	uint64_t v = 0;

	while (n-- > 0) v = v << 8 | b[n];
	return v;
}

/* An ELF file ends with its section table, so a copy cut short does not reach it. */
static bool p8_bin_whole(int fd, uint64_t size)
{
	unsigned char h[64];
	uint64_t at;

	if (pread(fd, h, sizeof h, 0) != (ssize_t)sizeof h) return false;
	at = p8_num(h + 40, 8);
	return at <= size && (at == 0 || p8_num(h + 58, 2) * p8_num(h + 60, 2) <= size - at);
}

/* pico8.dat is "CPOD" and more, 76 bytes, then its files: "CFIL", 0, the size, a name
 * of 64 bytes, the data. It ends where the last one does. */
static bool p8_dat_whole(int fd, uint64_t size)
{
	unsigned char h[12];
	uint64_t at = 76;

	if (pread(fd, h, 4, 0) != 4 || memcmp(h, "CPOD", 4)) return false;
	while (at < size) {
		if (pread(fd, h, sizeof h, (off_t)at) != (ssize_t)sizeof h || memcmp(h, "CFIL", 4)) return false;
		at += 76 + p8_num(h + 8, 4);
	}
	return at == size;
}

/* p8_stage() let PICO-8 start, and it did not: what to tell the player. Only then,
 * so that a later PICO-8 with another kind of pico8.dat is not refused. */
static const char *p8_blame(const char *bios)
{
	static const struct { const char *name, *bad; bool (*whole)(int, uint64_t); } f[2] = {
		{ "pico8_64", "Bios/pico8_64 is damaged: copy it again", p8_bin_whole },
		{ "pico8.dat", "Bios/pico8.dat is damaged: copy it again", p8_dat_whole },
	};
	char p[1024];

	for (int i = 0; i < 2; i++) {
		struct stat st;
		bool bad;
		int fd;

		snprintf(p, sizeof p, "%s/%s", bios, f[i].name);
		if ((fd = open(p, O_RDONLY | O_CLOEXEC)) < 0) continue;
		bad = fstat(fd, &st) == 0 && !f[i].whole(fd, (uint64_t)st.st_size);
		close(fd);
		if (bad) return f[i].bad;
	}
	return "Bios/pico8_64 or pico8.dat may be damaged";
}

#endif
