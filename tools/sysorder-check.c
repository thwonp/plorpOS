/* SPDX-License-Identifier: MIT */
/* Does System Order put the shipped systems.cfg in the orders it names?
 *
 *     make check-sysorder
 *
 * Reads config/systems.cfg itself, so a row added without a maker, or a
 * maker missing from the makers| line, fails here rather than landing at the
 * end of the Maker shelf on a device (plorpos-xpt.9).
 *
 * No SDL, no device: the shelf is just the config sorted by cfg_order_cmp.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/config.h"

static int failures;

#define CHECK(cond, ...)                                                      \
	do {                                                                      \
		if (!(cond)) {                                                        \
			printf("  FAIL: ");                                               \
			printf(__VA_ARGS__);                                              \
			printf("\n        at %s:%d: %s\n", __FILE__, __LINE__, #cond);    \
			failures++;                                                       \
		}                                                                     \
	} while (0)

static systems_cfg g_cfg;
static sys_order g_o;

static int cmp(const void *x, const void *y)
{
	return cfg_order_cmp(x, y, g_o);
}

/* The tags in order o, space-separated */
static void tags(sys_order o, char *out, size_t n)
{
	static systems_cfg c;

	c = g_cfg;
	g_o = o;
	qsort(c.systems, (size_t)c.count, sizeof c.systems[0], cmp);
	out[0] = '\0';
	for (int i = 0; i < c.count; i++)
		snprintf(out + strlen(out), n - strlen(out), "%s%s", i ? " " : "", c.systems[i].tag);
}

int main(void)
{
	char got[1024];

	if (!cfg_load_systems("config/systems.cfg", &g_cfg)) {
		printf("  FAIL: cannot read config/systems.cfg\n");
		return 1;
	}

	tags(SYS_ORDER_YEAR, got, sizeof got);
	CHECK(!strcmp(got, "PICO8 ARCADE A2600 NES A7800 SMS GB MD PCE GG NEOGEO SFC SEGACD 32X SATURN PS N64 NGP GBC NGPC DC GBA"),
	      "Year is the file's order: %s", got);
	tags(SYS_ORDER_AZ, got, sizeof got);
	CHECK(!strcmp(got, "ARCADE A2600 A7800 DC GB GBA GBC GG MD SMS NEOGEO NGP NGPC NES N64 PICO8 PS SATURN 32X SEGACD SFC PCE"),
	      "A-Z is by display name, case ignored: %s", got);
	tags(SYS_ORDER_MAKER, got, sizeof got);
	CHECK(!strcmp(got, "ARCADE A2600 A7800 NES GB SFC N64 GBC GBA SMS MD GG SEGACD 32X SATURN DC PCE NEOGEO NGP NGPC PS PICO8"),
	      "Maker groups by the makers line, release order inside: %s", got);

	/* Every row's maker is on the line: the eight named there rank 0-7, and
	 * one that is not ranks past them. */
	for (int i = 0; i < g_cfg.count; i++)
		CHECK(g_cfg.systems[i].maker < 8, "%s has a maker on the makers line",
		      g_cfg.systems[i].tag);

	/* Other firmwares' folders (cfg_romdir) */
	{
		const system_cfg *s = NULL;
		char al[CFG_STR];

		for (int i = 0; i < g_cfg.count; i++) {
			if (!strcmp(g_cfg.systems[i].tag, "A2600")) s = &g_cfg.systems[i];
			if (!strcmp(g_cfg.systems[i].tag, "NES"))
				CHECK(!cfg_alias(&g_cfg.systems[i], 0, al, sizeof al), "NES has no other folder");
		}
		CHECK(s && cfg_alias(s, 0, al, sizeof al) && !strcmp(al, "atari2600") &&
		      cfg_alias(s, 2, al, sizeof al) && !strcmp(al, "Atari 2600 (A2600)") &&
		      cfg_alias(s, 3, al, sizeof al) && !strcmp(al, "ATARI") && !cfg_alias(s, 4, al, sizeof al),
		      "the 2600's four other folders, in order");
		CHECK(!strcmp(cfg_romdir("Atari 2600"), "Atari 2600"), "a shelf's folder is its own");
		cfg_romdir_set("Atari 2600", "atari2600");
		CHECK(!strcmp(cfg_romdir("Atari 2600"), "atari2600") && !strcmp(cfg_romdir("NES"), "NES"),
		      "until its games are found in another");
		cfg_romdir_set("Atari 2600", "Atari 2600");
		CHECK(!strcmp(cfg_romdir("Atari 2600"), "Atari 2600"), "and its own again after that");
	}

	CHECK(cfg_order_index("maker") == SYS_ORDER_MAKER, "maker reads back");
	CHECK(cfg_order_index("bogus") == SYS_ORDER_YEAR, "an unknown id is Year");
	CHECK(cfg_order_index(NULL) == SYS_ORDER_YEAR, "no id is Year");

	if (failures) { printf("\n%d check(s) failed\n", failures); return 1; }
	printf("\nok: every check passed\n");
	return 0;
}
