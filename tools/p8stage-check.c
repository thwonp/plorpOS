/* SPDX-License-Identifier: MIT */
/* src/p8stage.h (pdroid-0v3.4): what the player is told about the PICO-8 files, and when the copy is made again. */
#include <stdlib.h>

#include "../src/p8stage.h"

static int bad;
static char d[200], bios[240], own[240], src[300], dat[300], copy[300];

static void put(const char *f, const unsigned char *head, size_t n, size_t size, time_t when)
{
	struct timespec tm[2] = { { .tv_sec = when }, { .tv_sec = when } };
	FILE *o = fopen(f, "wb");

	if (!o || fwrite(head, 1, n, o) != n) { perror(f); exit(1); }
	while (n++ < size) fputc((int)(n & 255), o);
	if (fclose(o) != 0 || utimensat(AT_FDCWD, f, tm, 0) != 0) { perror(f); exit(1); }
}

static void one(const char *what, const char *want)
{
	const char *got = p8_stage(bios, own);

	if (want ? !got || strcmp(got, want) : got != NULL) {
		printf("FAIL: %s: %s\n", what, got ? got : "starts");
		bad = 1;
	}
}

static void blame(const char *what, const char *want)
{
	const char *got = p8_blame(bios);

	if (strcmp(got, want)) { printf("FAIL: %s: %s\n", what, got); bad = 1; }
}

static void same(const char *what)
{
	char cmd[1000];

	snprintf(cmd, sizeof cmd, "cmp -s %s %s && [ -z \"$(ls %s | grep -v '^pico8_64$')\" ]", src, copy, own);
	if (system(cmd) != 0) { printf("FAIL: %s: the copy is not the file\n", what); bad = 1; }
}

int main(void)
{
	static const char *const pi = "Bios/pico8_64 is not the 64-bit Raspberry Pi version";
	unsigned char h[20] = "\177ELF\2\1\1";
	struct stat a, b;
	char cmd[320];

	snprintf(d, sizeof d, "/tmp/p8stage-XXXXXX");
	if (!mkdtemp(d)) { perror(d); return 1; }
	snprintf(bios, sizeof bios, "%s/Bios", d);
	snprintf(own, sizeof own, "%s/own", d);
	snprintf(src, sizeof src, "%s/pico8_64", bios);
	snprintf(dat, sizeof dat, "%s/pico8.dat", bios);
	snprintf(copy, sizeof copy, "%s/pico8_64", own);
	mkdir(bios, 0755);
	h[16] = 3; h[18] = 183;

	one("no files", "needs Bios/pico8_64");
	put(src, h, sizeof h, 200000, 1000);
	one("no pico8.dat", "needs Bios/pico8.dat");
	put(dat, h, 1, 1, 1000);

	h[4] = 1; h[18] = 40;
	put(src, h, sizeof h, 200000, 1000);
	one("the 32-bit one", pi);
	h[4] = 2; h[18] = 62;
	put(src, h, sizeof h, 200000, 1000);
	one("a PC's", pi);
	put(src, h, 10, 10, 1000);
	one("a stub of a file", pi);
	if (access(own, F_OK) == 0) { printf("FAIL: something was copied\n"); bad = 1; }

	h[18] = 183;
	put(src, h, sizeof h, 200000, 1000);
	one("the right one", NULL);
	same("first start");
	stat(copy, &a);
	one("again", NULL);
	stat(copy, &b);
	if (a.st_ino != b.st_ino) { printf("FAIL: copied again for nothing\n"); bad = 1; }
	put(src, h, sizeof h, 200000, 2000);
	h[7] = 1;
	put(src, h, sizeof h, 200000, 2000);
	one("replaced, the same size", NULL);
	same("another time");
	put(src, h, sizeof h, 300000, 2000);
	one("replaced, the same time", NULL);
	same("another size");

	/* No room: the old copy stays as it is, and nothing half-written beside it. */
	put(src, h, sizeof h, 200000, 3000);
	snprintf(cmd, sizeof cmd, "%s.new", copy);
	mkdir(cmd, 0755);
	one("the copy fails", "No space to start PICO-8");
	stat(copy, &b);
	if (b.st_size != 300000) { printf("FAIL: the old copy is gone\n"); bad = 1; }
	rmdir(cmd);

	/* Which file is named after a start that failed. */
	{
		static const char *const bin = "Bios/pico8_64 is damaged: copy it again";
		static const char *const pod = "Bios/pico8.dat is damaged: copy it again";
		static const char *const both = "Bios/pico8_64 or pico8.dat may be damaged";
		unsigned char e[64] = "\177ELF\2\1\1", c[76 + 76 + 300 + 76 + 5] = "CPOD";

		e[41] = 0x10; e[58] = 64; e[60] = 2;                  /* 2 sections of 64 bytes at 4096 */
		memcpy(c + 76, "CFIL", 4); c[84] = 300 & 255; c[85] = 1;
		memcpy(c + 452, "CFIL", 4); c[460] = 5;
		put(src, e, sizeof e, 4096 + 128, 1000);
		put(dat, c, sizeof c, sizeof c, 1000);
		blame("both whole", both);
		put(dat, c, sizeof c - 1, sizeof c - 1, 1000);
		blame("pico8.dat cut in a file", pod);
		put(dat, c, 452, 452, 1000);
		blame("pico8.dat cut between two files", both);
		put(dat, c, 0, 0, 1000);
		blame("pico8.dat empty", pod);
		put(dat, e, sizeof e, 5000, 1000);
		blame("another file as pico8.dat", pod);
		put(src, e, sizeof e, 4096 + 127, 1000);
		blame("pico8_64 cut by a byte", bin);
		put(src, e, sizeof e, 2000, 1000);
		blame("pico8_64 cut", bin);
		e[47] = 255;
		put(src, e, sizeof e, 5000, 1000);
		blame("a wild section table", bin);
	}

	snprintf(cmd, sizeof cmd, "rm -r %s", d);
	if (system(cmd) != 0) bad = 1;
	printf(bad ? "p8stage: FAILED\n" : "p8stage: ok\n");
	return bad;
}
