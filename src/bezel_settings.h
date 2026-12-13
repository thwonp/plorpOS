/* SPDX-License-Identifier: MIT */
#ifndef TORTOS_BEZEL_SETTINGS_H
#define TORTOS_BEZEL_SETTINGS_H
#include "bezel.h"
#include "db.h"

/* file == NULL addresses the console default; otherwise its basename addresses
 * the game's override. No setting means Off, a missing game row inherits, and
 * an unavailable saved style resolves to Off. Names, not list indices, persist. */
int bz_setting(const bz_list *list, db *store, const char *tag, const char *file);
/* -1 deletes a game override (Shelf Default); it cannot delete a default. */
bool bz_save(const bz_list *list, db *store, const char *tag, const char *file, int choice);
int bz_current(const bz_list *list, db *store, const char *tag, const char *file, int temporary);
/* Called only after the runtime acknowledges a choice. A failed store write
 * retains the active choice for this session, without changing the default. */
bool bz_commit(const bz_list *list, db *store, const char *tag, const char *file,
               int choice, bool persist, int *temporary);
#endif
