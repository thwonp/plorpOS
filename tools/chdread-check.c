/* SPDX-License-Identifier: MIT */
/* Does each kind of CHD hash the way RetroAchievements hashes that disc?
 *
 *     make check-chdread
 *
 * It writes small discs of its own - uncompressed v5 CHDs, laid out and tagged
 * as chdman does, with made-up files - so it needs no game and runs anywhere.
 * What each hash should be is RetroAchievements' rule for that console, worked
 * out here from the made-up files. (plorpos-kvzz) */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "../src/rahash.h"

static int failures;
static char path[128];

static void be(uint8_t *p, uint64_t v, int n)
{
	while (n--) { p[n] = (uint8_t)v; v >>= 8; }
}

/* ------------------------------------------------------------- the CHD ---- */

static FILE    *g_f;
static uint32_t g_unit, g_hunk, g_nhunks, g_next;   /* g_next: first free hunk in the file */
static uint64_t g_map;

/* An uncompressed v5 CHD of nothing but zeroes: a map entry of 0 is a hunk the
 * file does not hold. `meta` is one tag's text per line. */
static void chd_begin(uint32_t unit, uint32_t hunk, uint32_t units, const char *tag,
                      const char *meta)
{
	uint8_t h[124] = { 0 }, zero[4] = { 0 };
	uint64_t at = sizeof h;

	g_f = fopen(path, "w+b");
	if (!g_f) { perror(path); exit(1); }
	g_unit = unit;
	g_hunk = hunk;
	g_nhunks = (units * unit + hunk - 1) / hunk;
	fwrite(h, 1, sizeof h, g_f);
	while (*meta) {
		const size_t n = strcspn(meta, "\n");
		const bool last = !meta[n] || !meta[n + 1];
		uint8_t m[16];

		memcpy(m, tag, 4);
		be(m + 4, n + 1, 4);
		m[4] = 1;                                  /* the checksum flag */
		at += sizeof m + n + 1;
		be(m + 8, last ? 0 : at, 8);
		fwrite(m, 1, sizeof m, g_f);
		fwrite(meta, 1, n, g_f);
		fputc(0, g_f);
		meta += n + (meta[n] ? 1 : 0);
	}
	g_map = at;
	for (uint32_t i = 0; i < g_nhunks; i++) fwrite(zero, 1, 4, g_f);
	g_next = (uint32_t)((g_map + 4 * g_nhunks + hunk - 1) / hunk);

	memcpy(h, "MComprHD", 8);
	be(h + 8, sizeof h, 4);
	be(h + 12, 5, 4);
	be(h + 32, (uint64_t)g_nhunks * hunk, 8);
	be(h + 40, g_map, 8);
	be(h + 48, sizeof h, 8);
	be(h + 56, hunk, 4);
	be(h + 60, unit, 4);
	h[64] = h[84] = 1;                             /* checksums: present, not checked */
	fseek(g_f, 0, SEEK_SET);
	fwrite(h, 1, sizeof h, g_f);
}

/* n bytes into a frame, `off` bytes in, giving its hunk a place in the file. */
static void chd_put(uint32_t frame, uint32_t off, const void *data, size_t n)
{
	const uint32_t hunk = frame / (g_hunk / g_unit);
	uint8_t e[4];
	uint32_t at;

	fseek(g_f, (long)(g_map + 4 * hunk), SEEK_SET);
	if (fread(e, 1, 4, g_f) != 4) exit(1);
	at = (uint32_t)e[0] << 24 | e[1] << 16 | e[2] << 8 | e[3];
	if (!at) {
		void *blank = calloc(1, g_hunk);

		at = g_next++;
		be(e, at, 4);
		fseek(g_f, (long)(g_map + 4 * hunk), SEEK_SET);
		fwrite(e, 1, 4, g_f);
		fseek(g_f, (long)at * g_hunk, SEEK_SET);
		fwrite(blank, 1, g_hunk, g_f);
		free(blank);
	}
	fseek(g_f, (long)at * g_hunk + (frame % (g_hunk / g_unit)) * g_unit + off, SEEK_SET);
	fwrite(data, 1, n, g_f);
}

/* ------------------------------------------------- what goes on the disc -- */

/* Where a sector of the disc is in the CHD, and where in the frame its data
 * starts: 16 for a raw sector, 0 for a bare one. */
static int      g_shift;     /* CHD frame minus disc sector */
static uint32_t g_header;

static void sector(uint32_t lba, const void *data, size_t n)
{
	if (g_header) chd_put((uint32_t)((int)lba + g_shift), 15, "\x01", 1);   /* mode 1 */
	chd_put((uint32_t)((int)lba + g_shift), g_header, data, n);
}

static void file(uint32_t lba, const uint8_t *data, size_t n)
{
	for (size_t i = 0; i < n; i += 2048)
		sector(lba++, data + i, n - i < 2048 ? n - i : 2048);
}

/* The volume descriptor, 16 sectors into a filesystem, naming its root. */
static void volume(uint32_t base, uint32_t root)
{
	uint8_t s[2048] = "\x01" "CD001\x01";

	s[128 + 1] = 2048 >> 8;
	s[156] = 34;
	s[156 + 2] = (uint8_t)root;
	s[156 + 3] = (uint8_t)(root >> 8);
	s[156 + 4] = (uint8_t)(root >> 16);
	s[156 + 11] = 2048 >> 8;
	sector(base + 16, s, sizeof s);
}

/* A directory of one or two entries. */
static size_t entry(uint8_t *p, const char *name, uint32_t lba, uint32_t size)
{
	const size_t n = strlen(name);

	p[0] = (uint8_t)((33 + n + 1) & ~1u);
	for (int i = 0; i < 4; i++) {
		p[2 + i]  = (uint8_t)(lba >> (8 * i));
		p[10 + i] = (uint8_t)(size >> (8 * i));
	}
	p[32] = (uint8_t)n;
	memcpy(p + 33, name, n);
	return p[0];
}

static void fill(uint8_t *p, size_t n, unsigned seed)
{
	while (n--) *p++ = (uint8_t)((seed = seed * 1103515245u + 12345u) >> 16);
}

static void check(const char *what, const char *tag, const uint8_t *a, size_t na,
                  const uint8_t *b, size_t nb)
{
	uint8_t *both = malloc(na + nb);
	char want[33], got[33] = "";

	fclose(g_f);
	memcpy(both, a, na);
	memcpy(both + na, b, nb);
	ra_md5_hex(both, na + nb, want);
	free(both);
	ra_hash_rom(path, tag, got);
	if (strcmp(want, got)) {
		printf("  FAIL %s: %s, expected %s\n", what, got[0] ? got : "no hash", want);
		failures++;
	} else {
		printf("  ok   %s\n", what);
	}
}

/* --------------------------------------------------------------- discs ---- */

static uint8_t exe[5000], ip[256];

/* `exe_shift`: the frame shift of the track the boot file is in. */
static void dreamcast(uint32_t exe_lba, int exe_shift)
{
	uint8_t dir[2048] = { 0 };

	memset(ip, ' ', sizeof ip);
	memcpy(ip, "SEGA SEGAKATANA ", 16);
	memcpy(ip + 96, "1ST_READ.BIN", 12);
	fill(exe, sizeof exe, 1);
	g_header = 16;
	sector(45000, ip, sizeof ip);
	volume(45000, 45020);
	entry(dir + entry(dir, "OTHER.BIN;1", 45100, 10), "1ST_READ.BIN;1", exe_lba, sizeof exe);
	sector(45020, dir, sizeof dir);
	g_shift = exe_shift;
	file(exe_lba, exe, sizeof exe);
}

/* The usual one: everything in track 3, as chdman writes it from a .gdi. */
static void gdrom_3(void)
{
	chd_begin(2448, 19584, 46000, "CHGD",
	          "TRACK:1 TYPE:MODE1_RAW SUBTYPE:NONE FRAMES:450 PAD:150 PREGAP:0 PGTYPE:MODE1 PGSUB:NONE POSTGAP:0\n"
	          "TRACK:2 TYPE:AUDIO SUBTYPE:NONE FRAMES:44550 PAD:44024 PREGAP:0 PGTYPE:MODE1 PGSUB:NONE POSTGAP:0\n"
	          "TRACK:3 TYPE:MODE1_RAW SUBTYPE:NONE FRAMES:1000 PAD:0 PREGAP:0 PGTYPE:MODE1 PGSUB:NONE POSTGAP:0\n");
	/* 450 and 44550 frames, each stored as a multiple of 4: 452 + 44552. */
	g_shift = 4;
	dreamcast(45200, 4);
	check("GD-ROM, boot file in track 3", "DC", ip, sizeof ip, exe, sizeof exe);
}

/* CD audio after track 3, and the boot file in the last track. That one keeps
 * its pregap in the CHD, as from a Redump .cue. */
static void gdrom_5(void)
{
	chd_begin(2448, 19584, 48200, "CHGD",
	          "TRACK:1 TYPE:MODE1_RAW SUBTYPE:NONE FRAMES:600 PAD:0 PREGAP:0 PGTYPE:MODE1 PGSUB:NONE POSTGAP:0\n"
	          "TRACK:2 TYPE:AUDIO SUBTYPE:NONE FRAMES:44400 PAD:43000 PREGAP:0 PGTYPE:MODE1 PGSUB:NONE POSTGAP:0\n"
	          "TRACK:3 TYPE:MODE1_RAW SUBTYPE:NONE FRAMES:1001 PAD:0 PREGAP:0 PGTYPE:MODE1 PGSUB:NONE POSTGAP:0\n"
	          "TRACK:4 TYPE:AUDIO SUBTYPE:NONE FRAMES:1002 PAD:0 PREGAP:0 PGTYPE:MODE1 PGSUB:NONE POSTGAP:0\n"
	          "TRACK:5 TYPE:MODE1_RAW SUBTYPE:NONE FRAMES:1100 PAD:0 PREGAP:225 PGTYPE:VMODE1_RAW PGSUB:NONE POSTGAP:0\n");
	/* Track 5 is at sector 47003, frame 45000 + 1004 + 1004 = 47008. */
	g_shift = 0;
	dreamcast(47003 + 225 + 40, 5);
	check("GD-ROM, boot file in the last track", "DC", ip, sizeof ip, exe, sizeof exe);
}

static void dvd(void)
{
	static uint8_t sfo[700], eboot[9000];
	uint8_t d[2048];

	fill(sfo, sizeof sfo, 2);
	fill(eboot, sizeof eboot, 3);
	chd_begin(2048, 2048, 200, "DVD ", " ");
	g_shift = 0;
	g_header = 0;
	volume(0, 20);
	memset(d, 0, sizeof d); entry(d, "PSP_GAME", 21, 2048); sector(20, d, sizeof d);
	memset(d, 0, sizeof d);
	entry(d + entry(d, "PARAM.SFO", 30, sizeof sfo), "SYSDIR", 22, 2048);
	sector(21, d, sizeof d);
	memset(d, 0, sizeof d); entry(d, "EBOOT.BIN", 40, sizeof eboot); sector(22, d, sizeof d);
	file(30, sfo, sizeof sfo);
	file(40, eboot, sizeof eboot);
	check("DVD, a PSP disc", "PSP", sfo, sizeof sfo, eboot, sizeof eboot);
}

/* A CD whose data track is its second, with and without the pregap stored. */
static void cd(bool stored)
{
	uint8_t boot[128] = { 0, 0, 4, 3 };            /* 3 sectors, from the 4th */
	static uint8_t prog[3 * 2048];

	fill(prog, sizeof prog, 4);
	memcpy(boot + 32, "PC Engine CD-ROM SYSTEM", 23);
	memcpy(boot + 106, "A DISC OF NO GAME     ", 22);
	chd_begin(2448, 19584, 1000, "CHT2", stored ?
	          "TRACK:1 TYPE:AUDIO SUBTYPE:NONE FRAMES:301 PREGAP:0 PGTYPE:MODE1 PGSUB:NONE POSTGAP:0\n"
	          "TRACK:2 TYPE:MODE1_RAW SUBTYPE:NONE FRAMES:600 PREGAP:225 PGTYPE:VMODE1_RAW PGSUB:NONE POSTGAP:0\n" :
	          "TRACK:1 TYPE:AUDIO SUBTYPE:NONE FRAMES:301 PREGAP:0 PGTYPE:MODE1 PGSUB:NONE POSTGAP:0\n"
	          "TRACK:2 TYPE:MODE1_RAW SUBTYPE:NONE FRAMES:600 PREGAP:225 PGTYPE:MODE1 PGSUB:NONE POSTGAP:0\n");
	g_shift = 304 + (stored ? 225 : 0);
	g_header = 16;
	sector(1, boot, sizeof boot);
	file(4, prog, sizeof prog);
	check(stored ? "CD, stored pregap" : "CD, pregap left out", "PCE",
	      boot + 106, 22, prog, sizeof prog);
}

int main(void)
{
	snprintf(path, sizeof path, "/tmp/chdread-check-%ld.chd", (long)getpid());
	gdrom_3();
	gdrom_5();
	dvd();
	cd(true);
	cd(false);
	unlink(path);
	if (failures) { printf("%d FAILED\n", failures); return 1; }
	printf("ok: every kind of CHD hashes\n");
	return 0;
}
