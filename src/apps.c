/* SPDX-License-Identifier: MIT */
#include "apps.h"

#if defined(PLATFORM_ANDROID) || defined(ANDROID_HOST_CHECK)
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

static app_row *g_apps;
static int      g_napps;

static int by_label(const void *x, const void *y)
{
	const app_row *a = x, *b = y;
	int c = strcasecmp(a->label, b->label);

	return c ? c : strcmp(a->component, b->component);
}

int apps_load(const char *tsv)
{
	char line[1024];
	FILE *f = fopen(tsv, "r");
	int cap = 0;

	free(g_apps);
	g_apps = NULL;
	g_napps = 0;
	if (!f) return 0;
	while (fgets(line, sizeof line, f)) {
		char *fld[4], *p = line;
		int n = 0;

		line[strcspn(line, "\r\n")] = '\0';
		while (n < 4) {
			fld[n++] = p;
			if (!(p = strchr(p, '\t'))) break;
			*p++ = '\0';
		}
		if (n < 3 || !strchr(fld[0], '/') || strlen(fld[0]) >= sizeof g_apps->component) continue;
		if (g_napps == cap) {
			app_row *r = realloc(g_apps, (size_t)(cap + 64) * sizeof *r);

			if (!r) break;
			g_apps = r;
			cap += 64;
		}
		app_row *a = &g_apps[g_napps++];

		snprintf(a->component, sizeof a->component, "%s", fld[0]);
		snprintf(a->label, sizeof a->label, "%s", fld[1][0] ? fld[1] : fld[0]);
		snprintf(a->icon, sizeof a->icon, "%s", fld[2]);
		a->system = n > 3 && fld[3][0] == '1';
	}
	fclose(f);
	if (g_napps) qsort(g_apps, (size_t)g_napps, sizeof *g_apps, by_label);
	return g_napps;
}

int apps_count(void) { return g_napps; }
const app_row *apps_at(int i) { return i >= 0 && i < g_napps ? &g_apps[i] : NULL; }

const app_row *apps_find(const char *component)
{
	for (int i = 0; i < g_napps; i++)
		if (!strcmp(g_apps[i].component, component)) return &g_apps[i];
	return NULL;
}
#else
typedef int apps_unused;   /* an empty file is no ISO C */
#endif
