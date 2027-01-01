/* SPDX-License-Identifier: MIT */
/* bezel-check ROOT W H: the systems that have a Bezel row on a W x H panel with ROOT's art, as src/bezel.c finds them,
 * and every file in ROOT whole (the format: tools/bezels.py). tools/bezel-check.sh runs it per device. */
#include "bezel.h"
#include <dirent.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The runs fill the named panel exactly. */
static bool whole(const char *path, const char *name)
{
	uint32_t h[2], run;
	char magic[4];
	unsigned w, ht;
	uint64_t px = 0;
	FILE *f = fopen(path, "rb");
	bool ok = f && sscanf(name, "%ux%u-", &w, &ht) == 2 && fread(magic, 4, 1, f) == 1 && !memcmp(magic, "BEZ1", 4) &&
	          fread(h, 4, 2, f) == 2 && h[0] == w && h[1] == ht;

	while (ok && fread(&run, 4, 1, f) == 1) px += (run >> 24) + 1;
	if (f) fclose(f);
	return ok && px == (uint64_t)w * ht;
}

int main(int argc, char **argv)
{
	static const char *const tag[] = { "GB", "GBC", "GBA", "SNES" };
	int rc = 0;

	if (argc != 4) return 2;
	for (size_t i = 0; i < sizeof tag / sizeof *tag; i++) {
		char dir[512], path[1024];
		struct dirent *e;
		DIR *d;

		bezel_dir(dir, sizeof dir, argv[1], tag[i]);
		if (bezel_art(dir, atoi(argv[2]), atoi(argv[3]))) printf("%s ", tag[i]);
		if (!(d = opendir(dir))) continue;
		while ((e = readdir(d))) {
			if (e->d_name[0] == '.') continue;
			snprintf(path, sizeof path, "%s/%s", dir, e->d_name);
			if (!whole(path, e->d_name)) { fprintf(stderr, "bad file %s\n", path); rc = 1; }
		}
		closedir(d);
	}
	return rc;
}
