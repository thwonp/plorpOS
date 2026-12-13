/* SPDX-License-Identifier: MIT */
#include "bezel_settings.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

int main(void)
{
	bz_list list = { .count = 3, .e = {{.name="Off"},{.name="Classic"},{.name="Classic SP"}} };
	db *store = db_open(":memory:", DB_DEVICE);
	int temporary = -1;
	assert(store);
	assert(bz_setting(&list, store, "GBA", NULL) == 0);
	assert(bz_save(&list, store, "GBA", NULL, 2));
	assert(bz_setting(&list, store, "GBA", "/roms/first.gba") == 2);
	assert(bz_save(&list, store, "GBA", "/roms/first.gba", 0));
	assert(bz_setting(&list, store, "GBA", "first.gba") == 0);
	assert(bz_setting(&list, store, "GBA", "second.gba") == 2);
	assert(bz_setting(&list, store, "GB", "first.gba") == 0);
	assert(bz_setting(&list, store, "GBC", "first.gba") == 0);
	assert(bz_commit(&list, store, "GBA", "first.gba", 1, false, &temporary));
	assert(bz_current(&list, store, "GBA", "first.gba", temporary) == 1);
	assert(bz_setting(&list, store, "GBA", "first.gba") == 0);
	temporary = -1; /* a new launch discards the temporary choice */
	assert(bz_current(&list, store, "GBA", "first.gba", temporary) == 0);
	assert(bz_commit(&list, store, "GBA", "first.gba", 2, true, &temporary));
	assert(temporary == -1 && bz_setting(&list, store, "GBA", "first.gba") == 2);
	assert(bz_save(&list, store, "GBA", "first.gba", -1));
	assert(!db_has(store, "bezel.GBA.first.gba"));
	assert(bz_setting(&list, store, "GBA", "first.gba") == 2);
	assert(bz_save(&list, store, "GB", NULL, 1));
	assert(bz_setting(&list, store, "GBC", NULL) == 0);
	assert(bz_setting(&list, store, "GBA", NULL) == 2);
	assert(!bz_commit(&list, store, "GBA", "first.gba", 99, true, &temporary));
	assert(temporary == -1);
	assert(!bz_save(&list, store, "GBA", NULL, -1));
	assert(!bz_save(&list, store, "GBA", "/", 1));
	char longfile[BZ_PATH + 200]; memset(longfile, 'a', sizeof longfile - 1); longfile[sizeof longfile - 1] = 0;
	assert(!bz_save(&list, store, "GBA", longfile, 1));
	assert(db_set_str(store, "bezel.GBA.first.gba", "removed style"));
	assert(bz_setting(&list, store, "GBA", "first.gba") == 0);
	assert(db_set_str(store, "shader.GBA.first.gba", "Scanlines"));
	assert(db_del_prefix(store, "bezel.GBA."));
	assert(bz_setting(&list, store, "GBA", "first.gba") == 2);
	assert(db_has(store, "shader.GBA.first.gba") && db_has(store, "bezel.GB"));
	assert(!bz_commit(&list, NULL, "GBA", "first.gba", 1, true, &temporary));
	assert(temporary == 1); /* failed persistence still reports the active choice */
	db_close(store);
	puts("bezel settings: default Off, inheritance, explicit Off, console/game isolation, temporary/persisted choices, invalid input and reset prefix passed");
	return 0;
}
