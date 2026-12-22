/* SPDX-License-Identifier: MIT */
/* The Android apps installed beside plorpDroid, for the Apps shelf. The app
 * writes PD_FILES/apps/apps.tsv - component, label, icon file, system app 0/1 -
 * and pd_apps_generation() says when it did. Android only. */
#ifndef TORTOS_APPS_H
#define TORTOS_APPS_H
#include <stdbool.h>

typedef struct {
	char component[256];   /* package/activity: what a favorite and a launch name */
	char label[128];
	char icon[256];        /* a PNG */
	bool system;
} app_row;

/* Reads the list again, by label; how many. */
int apps_load(const char *tsv);
int apps_count(void);
const app_row *apps_at(int i);
const app_row *apps_find(const char *component);   /* NULL: not installed */
#endif
