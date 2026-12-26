/* SPDX-License-Identifier: MIT */
/* What a system's folder lists (src/library.c lib_scan, plorpos-tcx9): games
 * one folder down, disc sets as one game, genre folders as their games, and a
 * game copied into a subfolder found although the cache was written before. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <utime.h>

#include "../src/library.h"

static int failures;
static char root[256];

#define CHECK(cond, what) do { if (cond) printf("ok   %s\n", what); \
	else { printf("FAIL %s\n", what); failures++; } } while (0)

static void touch(const char *rel)
{
	char p[1024], *s;
	FILE *f;

	snprintf(p, sizeof p, "%s/%s", root, rel);
	for (s = p + strlen(root) + 1; (s = strchr(s, '/')); s++) { *s = '\0'; mkdir(p, 0755); *s = '/'; }
	if ((f = fopen(p, "w"))) fclose(f);
}

static const game_entry *find(const game_list *l, const char *name)
{
	for (int i = 0; i < l->count; i++)
		if (!strcmp(l->items[i].name, name)) return &l->items[i];
	return NULL;
}

static int has(const game_list *l, const char *name, const char *file)
{
	const game_entry *g = find(l, name);

	return g && !strcmp(g->file, file);
}

int main(void)
{
	game_list l = { 0 };
	char roms[300], cache[300], sub[600], cmd[400];
	struct utimbuf t = { 1000000000, 1000000000 };

	snprintf(root, sizeof root, "/tmp/libscan-check.%d", (int)getpid());
	snprintf(roms, sizeof roms, "%s/Roms", root);
	snprintf(cache, sizeof cache, "%s/cache", root);
	mkdir(root, 0755);
	touch("Roms/SNES/Top.sfc");
	touch("Roms/SNES/RPG/Chrono Trigger (USA).sfc");
	touch("Roms/SNES/RPG/Secret of Mana.sfc");
	touch("Roms/SNES/RPG/readme.txt");
	touch("Roms/SNES/Deeper/Sub/Hidden.sfc");
	touch("Roms/SNES/Top/Other.sfc");
	touch("Roms/SNES/Dupes/Top.sfc");
	lib_scan(roms, "SNES", "sfc,smc", &l);
	CHECK(l.count == 3, "SNES: Top + 2 RPG games + nothing else (3)");
	CHECK(has(&l, "Chrono Trigger (USA)", "RPG/Chrono Trigger (USA).sfc"), "a game one folder down, named by its file");
	CHECK(find(&l, "Chrono Trigger (USA)") && !strcmp(find(&l, "Chrono Trigger (USA)")->title, "Chrono Trigger"),
	      "its title cut like any other");
	CHECK(has(&l, "Secret of Mana", "RPG/Secret of Mana.sfc"), "and its neighbour");
	CHECK(!find(&l, "readme") && !find(&l, "Hidden") && !find(&l, "Other"),
	      "no stray file, nothing two down, a folder shadowed by a file left alone");
	CHECK(has(&l, "Top", "Top.sfc"), "a name already listed is not listed twice");
	lib_free(&l);

	touch("Roms/PS1/FF7/FF7 (Disc 1).chd");
	touch("Roms/PS1/FF7/FF7 (Disc 2).chd");
	touch("Roms/PS1/FF7/FF7 (Disc 3).chd");
	touch("Roms/PS1/RPG/Xenogears (Disc 1).chd");
	touch("Roms/PS1/RPG/Xenogears (Disc 2).chd");
	touch("Roms/PS1/RPG/Legend of Dragoon.chd");
	touch("Roms/PS1/Ape/Ape Escape.cue");
	touch("Roms/PS1/Ape/Ape Escape.bin");
	touch("Roms/PS1/Multi/Game A.cue");
	touch("Roms/PS1/Multi/Game A.bin");
	touch("Roms/PS1/Multi/Game B.cue");
	touch("Roms/PS1/Multi/Game B (Track 2).bin");
	touch("Roms/PS1/Set/Set.m3u");
	touch("Roms/PS1/Set/Set (Disc 1).chd");
	touch("Roms/PS1/Set/Other Game.chd");
	touch("Roms/PS1/Single/Only.chd");
	lib_scan(roms, "PS1", "chd,cue,m3u,pbp,bin,iso", &l);
	CHECK(has(&l, "FF7", "FF7/FF7 (Disc 1).chd"), "discs differing by (Disc N): one game, Disc 1");
	CHECK(has(&l, "Xenogears (Disc 1)", "RPG/Xenogears (Disc 1).chd") &&
	      has(&l, "Legend of Dragoon", "RPG/Legend of Dragoon.chd"), "a genre folder of discs: each file");
	CHECK(has(&l, "Ape", "Ape/Ape Escape.cue"), "one cue and its bin: one game, the cue");
	CHECK(has(&l, "Game A", "Multi/Game A.cue") && has(&l, "Game B", "Multi/Game B.cue") &&
	      !find(&l, "Game B (Track 2)"), "several cues: each cue, their bins not listed");
	CHECK(has(&l, "Set", "Set/Set.m3u") && !find(&l, "Other Game"), "an .m3u: the folder is one game");
	CHECK(has(&l, "Only", "Single/Only.chd") || has(&l, "Single", "Single/Only.chd"), "a lone disc: one game");
	CHECK(has(&l, "Single", "Single/Only.chd"), "...named after its folder, as before");
	CHECK(l.count == 9, "PS1: 9 games");
	lib_free(&l);

	{	/* A DS file cut short (plorpos-0spp.47): header 0x80 = 0x300 bytes used. */
		unsigned char rom[0x400] = { 0 };
		char p[600];
		static const struct { size_t len; unsigned char hi; bool cut; const char *what; } N[] = {
			{ 0x400, 0x03, false, "DS: a full file" },
			{ 0x300, 0x03, false, "DS: trimmed to the used size" },
			{ 0x2ff, 0x03, true,  "DS: one byte short of it: cut" },
			{ 0x40,  0x03, false, "DS: no whole header: not judged" },
			{ 0x400, 0xff, false, "DS: a size no card has: not judged" },
		};

		snprintf(p, sizeof p, "%s/cut.nds", root);
		for (unsigned k = 0; k < sizeof N / sizeof N[0]; k++) {
			FILE *f = fopen(p, "wb");

			rom[0x81] = N[k].hi;
			rom[0x83] = N[k].hi == 0xff ? 0xff : 0;
			fwrite(rom, 1, N[k].len, f);
			fclose(f);
			CHECK(lib_nds_cut(p) == N[k].cut, N[k].what);
		}
		CHECK(!lib_nds_cut("/nonexistent"), "DS: no file: not judged");
	}

	/* A disc set and its .m3u in a folder of its own, discs named without
	 * parentheses; the .m3u beside a hidden .multi/; and both at once
	 * (plorpos-0spp.45). */
	touch("Roms/PSX/Xenogears/Xenogears.m3u");
	touch("Roms/PSX/Xenogears/Xenogears - Disc 1.chd");
	touch("Roms/PSX/Xenogears/Xenogears - Disc 2.chd");
	touch("Roms/PSX/Dracula.m3u");
	touch("Roms/PSX/.multi/Dracula/Dracula - Disc 1.chd");
	touch("Roms/PSX/.multi/Dracula/Dracula - Disc 2.chd");
	touch("Roms/PSX/FF8.m3u");
	touch("Roms/PSX/FF8/FF8.m3u");
	touch("Roms/PSX/FF8/FF8 - Disc 1.chd");
	lib_scan(roms, "PSX", "chd,cue,m3u,pbp,iso,img", &l);
	CHECK(has(&l, "Xenogears", "Xenogears/Xenogears.m3u"), "an .m3u and its discs in their own folder: one game, the .m3u");
	CHECK(has(&l, "Dracula", "Dracula.m3u"), "an .m3u beside .multi/: one game");
	CHECK(has(&l, "FF8", "FF8.m3u"), "an .m3u beside its folder and one inside: the one beside it");
	CHECK(l.count == 3, "PSX: 3 games, no disc on its own");
	lib_free(&l);

	/* The cache: written, trusted, then a game copied into RPG/ is found. */
	lib_cache_dir(cache);
	lib_cache_use(true);
	snprintf(sub, sizeof sub, "%s/SNES/RPG", roms);
	utime(sub, &t);
	lib_scan(roms, "SNES", "sfc,smc", &l);
	CHECK(l.count == 3, "cache written (3)");
	lib_free(&l);
	lib_scan(roms, "SNES", "sfc,smc", &l);
	CHECK(l.count == 3, "cache read (3)");
	lib_free(&l);
	touch("Roms/SNES/RPG/Terranigma.sfc");     /* the subfolder's mtime moves; the top's does not */
	lib_scan(roms, "SNES", "sfc,smc", &l);
	CHECK(l.count == 4 && find(&l, "Terranigma"), "a game copied into a subfolder is found");
	lib_free(&l);

	/* A folder cached as empty is read again although its mtime is the same: a
	 * PC copies into a FAT folder without touching it (plorpos-qf26). */
	snprintf(sub, sizeof sub, "%s/NES", roms);
	mkdir(sub, 0755);
	utime(sub, &t);
	lib_scan(roms, "NES", "nes", &l);
	CHECK(l.count == 0, "an empty folder: no games");
	lib_free(&l);
	touch("Roms/NES/Game.nes");
	utime(sub, &t);
	lib_scan(roms, "NES", "nes", &l);
	CHECK(l.count == 1, "a game copied into it, its mtime unchanged, is found");
	lib_free(&l);

	snprintf(cmd, sizeof cmd, "rm -rf '%s'", root);
	if (system(cmd) != 0) { }
	printf(failures ? "\n%d FAILED\n" : "\nall passed\n", failures);
	return failures != 0;
}
