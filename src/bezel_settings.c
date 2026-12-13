/* SPDX-License-Identifier: MIT */
#include "bezel_settings.h"
#include <stdio.h>
#include <string.h>

static bool setting_key(char *out, size_t cap, const char *tag, const char *file)
{
	const char *base = file ? strrchr(file, '/') : NULL;
	int n;
	if (!tag || !*tag) return false;
	if (file) {
		base = base ? base + 1 : file;
		if (!*base) return false;
		n = snprintf(out, cap, "bezel.%s.%s", tag, base);
	} else n = snprintf(out, cap, "bezel.%s", tag);
	return n >= 0 && (size_t)n < cap;
}

int bz_setting(const bz_list *list, db *store, const char *tag, const char *file)
{
	char key[BZ_PATH + 128], name[BZ_NAME];
	if (!setting_key(key, sizeof key, tag, file)) return 0;
	if (db_get_str(store, key, name, sizeof name, NULL)) return bz_find(list, name);
	return file ? bz_setting(list, store, tag, NULL) : 0;
}

bool bz_save(const bz_list *list, db *store, const char *tag, const char *file, int choice)
{
	char key[BZ_PATH + 128];
	if (!setting_key(key, sizeof key, tag, file)) return false;
	if (choice == -1 && file) return db_del(store, key);
	if (choice < 0 || choice >= list->count) return false;
	return db_set_str(store, key, list->e[choice].name);
}

int bz_current(const bz_list *list, db *store, const char *tag, const char *file, int temporary)
{
	return temporary >= 0 && temporary < list->count ? temporary : bz_setting(list, store, tag, file);
}

bool bz_commit(const bz_list *list, db *store, const char *tag, const char *file,
               int choice, bool persist, int *temporary)
{
	if (!file || choice < 0 || choice >= list->count) return false;
	*temporary = choice;
	if (!persist) return true;
	if (!bz_save(list, store, tag, file, choice)) return false;
	*temporary = -1;
	return true;
}
