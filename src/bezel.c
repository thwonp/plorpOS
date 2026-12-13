/* SPDX-License-Identifier: MIT */
#include "bezel.h"
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

int bz_find(const bz_list *list, const char *name)
{
	for (int i = 0; name && i < list->count; i++)
		if (!strcmp(list->e[i].name, name)) return i;
	return 0;
}
static int usable(const char *path)
{
	struct stat st;
	return !lstat(path, &st) && S_ISREG(st.st_mode) && st.st_size >= 28;
}
/* A tag becomes a single safe directory component, never a caller path. */
static bool slug_from_tag(const char *tag, char *slug, size_t cap)
{
	size_t i;
	if (!tag || !*tag) return false;
	for (i = 0; tag[i]; i++) {
		unsigned char c = (unsigned char)tag[i];
		if (i + 1 >= cap || !((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
		                     (c >= '0' && c <= '9') || c == '_' || c == '-')) return false;
		slug[i] = c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c;
	}
	slug[i] = '\0';
	return true;
}
void bz_load(bz_list *list, const char *root, const char *tag)
{
	char dir[BZ_PATH], slug[64];
	DIR *d;
	struct dirent *entry;
	memset(list, 0, sizeof *list);
	list->count = 1;
	snprintf(list->e[0].name, BZ_NAME, "Off");
	if (!slug_from_tag(tag, slug, sizeof slug)) return;
	if (snprintf(list->e[1].path, BZ_PATH, "%s/bezels/%s.dtbz", root, slug) >= BZ_PATH) return;
	if (usable(list->e[1].path)) {
		snprintf(list->e[1].name, BZ_NAME, "Classic");
		list->count++;
	}
	if (snprintf(dir, sizeof dir, "%s/bezels/%s", root, slug) >= (int)sizeof dir) return;
	if (!(d = opendir(dir))) return;
	while ((entry = readdir(d))) {
		size_t n = strlen(entry->d_name);
		bz_entry next = {0};
		if (entry->d_name[0] == '.' || n <= 5 || n - 5 >= BZ_NAME ||
		    strcmp(entry->d_name + n - 5, ".dtbz") || strpbrk(entry->d_name, "\t\r\n")) continue;
		memcpy(next.name, entry->d_name, n - 5);
		if (!strcmp(next.name, "Off") || bz_find(list, next.name)) continue;
		if (snprintf(next.path, sizeof next.path, "%s/%s", dir, entry->d_name) >= (int)sizeof next.path ||
		    !usable(next.path)) continue;
		/* Keep the first names in sort order even when the directory has
		 * more packs than the menu limit. readdir order must not choose them. */
		int at = list->count < BZ_MAX ? list->count++ : BZ_MAX - 1;
		if (at == BZ_MAX - 1 && list->e[at].name[0] &&
		    strcmp(next.name, list->e[at].name) >= 0) continue;
		while (at > 1 && strcmp(next.name, list->e[at - 1].name) < 0) {
			list->e[at] = list->e[at - 1];
			at--;
		}
		list->e[at] = next;
	}
	closedir(d);
}

struct bz_catalog {
	char tag[64];
	bz_list *list; /* empty consoles share the immutable Off list */
	struct bz_catalog *next;
};

const bz_list *bz_catalog_get(bz_catalog **catalog, const char *root, const char *tag)
{
	static const bz_list off = { .count = 1, .e = {{ .name = "Off" }} };
	char slug[64];
	bz_catalog *entry;
	if (!slug_from_tag(tag, slug, sizeof slug)) return &off;
	for (entry = *catalog; entry; entry = entry->next)
		if (!strcmp(entry->tag, tag)) return entry->list ? entry->list : &off;
	entry = calloc(1, sizeof *entry);
	if (!entry) return &off;
	snprintf(entry->tag, sizeof entry->tag, "%s", tag);
	entry->list = malloc(sizeof *entry->list);
	if (entry->list) {
		bz_load(entry->list, root, tag);
		if (entry->list->count == 1) { free(entry->list); entry->list = NULL; }
	}
	entry->next = *catalog;
	*catalog = entry;
	return entry->list ? entry->list : &off;
}

void bz_catalog_free(bz_catalog *catalog)
{
	while (catalog) {
		bz_catalog *next = catalog->next;
		free(catalog->list);
		free(catalog);
		catalog = next;
	}
}
