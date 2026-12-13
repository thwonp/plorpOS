/* SPDX-License-Identifier: MIT */
#include "bezel.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static void touch(const char *root, const char *name)
{
	char path[512];
	snprintf(path, sizeof path, "%s/%s", root, name);
	FILE *f = fopen(path, "wb");
	assert(f);
	for (int i = 0; i < 28; i++) fputc(0, f);
	assert(!fclose(f));
}
int main(void)
{
	char root[] = "/tmp/plorpos-bezel-list-XXXXXX", path[512];
	bz_list list;
	assert(mkdtemp(root));
	bz_load(&list, root, "GBA");
	assert(list.count == 1 && !strcmp(list.e[0].name, "Off"));
	snprintf(path, sizeof path, "%s/bezels", root); assert(!mkdir(path, 0700));
	touch(root, "bezels/gba.dtbz");
	snprintf(path, sizeof path, "%s/bezels/gba", root); assert(!mkdir(path, 0700));
	touch(root, "bezels/gba/LCD Grid.dtbz");
	touch(root, "bezels/gba/Amber.dtbz");
	touch(root, "bezels/gba/Off.dtbz");
	touch(root, "bezels/gba/Classic.dtbz");
	touch(root, "bezels/gba/bad\tname.dtbz");
	snprintf(path, sizeof path, "%s/bezels/gba/Directory.dtbz", root); assert(!mkdir(path, 0700));
	bz_load(&list, root, "GBA");
	assert(list.count == 4);
	assert(!strcmp(list.e[1].name, "Amber"));
	assert(!strcmp(list.e[2].name, "Classic"));
	assert(!strcmp(list.e[3].name, "LCD Grid"));
	assert(bz_find(&list, "LCD Grid") == 3 && bz_find(&list, "missing") == 0);
	assert(strstr(list.e[2].path, "/bezels/gba.dtbz"));
	touch(root, "bezels/gb.dtbz"); touch(root, "bezels/gbc.dtbz");
	bz_load(&list, root, "GB");
	assert(list.count == 2 && strstr(list.e[1].path, "/bezels/gb.dtbz"));
	bz_load(&list, root, "GBC");
	assert(list.count == 2 && strstr(list.e[1].path, "/bezels/gbc.dtbz"));
	bz_load(&list, root, "../gba"); assert(list.count == 1);
	bz_load(&list, root, "NES"); assert(list.count == 1);
	touch(root, "bezels/WSWAN.dtbz"); /* lower-case paths remain the convention */
	touch(root, "bezels/wswan.dtbz");
	bz_load(&list, root, "WSWAN");
	assert(list.count == 2 && strstr(list.e[1].path, "/bezels/wswan.dtbz"));
	bz_catalog *catalog = NULL;
	const bz_list *gb = bz_catalog_get(&catalog, root, "GB");
	const bz_list *gba = bz_catalog_get(&catalog, root, "GBA");
	assert(gb != gba && gb == bz_catalog_get(&catalog, root, "GB"));
	assert(strstr(gb->e[1].path, "/gb.dtbz"));
	assert(bz_catalog_get(&catalog, root, "../gba")->count == 1);
	bz_catalog_free(catalog);
	/* Reverse creation order deliberately differs from the menu's order. */
	for (int i = 40; i >= 0; i--) {
		char file[80]; snprintf(file, sizeof file, "bezels/gba/Pack-%02d.dtbz", i);
		touch(root, file);
	}
	bz_load(&list, root, "GBA"); assert(list.count == BZ_MAX);
	for (int i = 2; i < list.count; i++) assert(strcmp(list.e[i-1].name, list.e[i].name) < 0);
	assert(!strcmp(list.e[BZ_MAX-1].name, "Pack-19"));
	puts("bezel list: Off, legacy pack, sorted styles, missing preference and unsafe names passed");
	return 0;
}
