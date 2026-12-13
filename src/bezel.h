/* SPDX-License-Identifier: MIT */
#ifndef PLORPOS_BEZEL_H
#define PLORPOS_BEZEL_H
#include <stdbool.h>

#define BZ_MAX 24
#define BZ_NAME 64
#define BZ_PATH 1024
typedef struct { char name[BZ_NAME], path[BZ_PATH]; } bz_entry;
typedef struct { int count; bz_entry e[BZ_MAX]; } bz_list;
/* Off first, optional legacy Classic, then sorted prepared per-console pack files. */
/* A catalog owns lazily loaded lists by console tag, independent of shelf order.
 * List pointers remain valid until bz_catalog_free. Failure yields Off only. */
typedef struct bz_catalog bz_catalog;
const bz_list *bz_catalog_get(bz_catalog **catalog, const char *root, const char *tag);
void bz_catalog_free(bz_catalog *catalog);
void bz_load(bz_list *list, const char *root, const char *tag);
int bz_find(const bz_list *list, const char *name);
#endif
