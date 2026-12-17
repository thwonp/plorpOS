/* SPDX-License-Identifier: MIT */
/* How many coreopt.* rows this port can hold at worst (plorpos-0spp.19): the rows db.c seeds plus every Game
 * Menu core setting's key that is not already one of them (a player who changes each writes a row). Built once
 * per port with its PLATFORM_ defines by `make check-coreopt`; fails if the total passes PLAT_COREOPT_MAX,
 * which is where platform.c starts dropping rows. */
#include "../src/db.h"
#include "../src/game_menu.h"
#include "../src/platform.h"
#include <stdio.h>
#include <string.h>

int main(int argc, char **argv)
{
	static const char *const TAGS[] = { "DC", "N64", "PSP", "GBA", "GB", "SFC", "NDS", "PS" };
	size_t n, i, seeded = 0, extra = 0;
	const db_default *d = db_defaults(DB_LIBRARY, &n);
	unsigned t;

	for (i = 0; i < n; i++) if (!strncmp(d[i].key, "coreopt.", 8)) seeded++;
	for (t = 0; t < sizeof TAGS / sizeof *TAGS; t++) {
		const core_setting *cs;
		int k;
		for (k = 0; (cs = core_setting_for(TAGS[t], k)); k++) {
			int found = 0;
			for (i = 0; i < n; i++) if (!strcmp(d[i].key, cs->key)) found = 1;
			if (!found) extra++;
		}
	}
	printf("%-10s seeded %2zu + settings %zu = %2zu of %d%s\n", argc > 1 ? argv[1] : "?", seeded, extra,
	       seeded + extra, PLAT_COREOPT_MAX, seeded + extra > PLAT_COREOPT_MAX ? "  FAIL" : "");
	return seeded + extra > PLAT_COREOPT_MAX;
}
