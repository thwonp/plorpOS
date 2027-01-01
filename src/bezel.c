/* SPDX-License-Identifier: MIT */
#include "bezel.h"
#include <ctype.h>
#include <dirent.h>
#include <stdio.h>
#include <string.h>

void bezel_dir(char *out, size_t cap, const char *root, const char *tag)
{
	int n = snprintf(out, cap, "%s/bezels/", root);

	for (; n >= 0 && (size_t)n + 1 < cap && *tag; tag++) out[n++] = (char)tolower((unsigned char)*tag);
	if (n >= 0 && (size_t)n < cap) out[n] = '\0';
}

bool bezel_art(const char *dir, int w, int h)
{
	char want[32];
	size_t n = (size_t)snprintf(want, sizeof want, "%dx%d-", w, h);
	struct dirent *e;
	bool found = false;
	DIR *d = opendir(dir);

	if (!d) return false;
	while (!found && (e = readdir(d))) {
		size_t len = strlen(e->d_name);

		found = !strncmp(e->d_name, want, n) && len > n + 4 && !strcmp(e->d_name + len - 4, ".bez");
	}
	closedir(d);
	return found;
}
