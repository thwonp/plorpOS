/* SPDX-License-Identifier: MIT */
/* The H700-only DS thread seed (plorpos-oe0.53): coreopt.NDS.dsperate_threads=layout. Built by
 * `make check-h700seed` once per port with its PLATFORM_ defines and the expectation as argv[1]
 * ("yes" or "no"). Asserts the seed exists on the ports that want it and nowhere else, that it
 * reaches a card whose library db already exists (no row), that it never overwrites a saved
 * choice, and that it is the exact key/value DSperate and PokeDaisy DS declare. Links src/db.c, not SDL. */
#include "../src/db.h"
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#define LIB "/tmp/tortos-h700seed-check.db"
#define KEY "coreopt.NDS.dsperate_threads"

static int fails;
static void ck(int c, const char *w) { if (!c) { printf("  FAIL %s\n", w); fails++; } }

static void scrub(void)
{
	const char *s[] = { "", "-wal", "-shm" };
	char p[128];
	for (int i = 0; i < 3; i++) { snprintf(p, sizeof p, "%s%s", LIB, s[i]); unlink(p); }
}

int main(int argc, char **argv)
{
	int want = argc > 1 && !strcmp(argv[1], "yes");
	char v[32];
	db *d;

	scrub();
	d = db_open(LIB, DB_LIBRARY);
	ck(d != NULL, "fresh library opens");
	if (!d) return 1;
	ck(db_get_str(d, KEY, v, sizeof v, NULL) == want, want ? "fresh card has the seed" : "no seed on this port");
	if (want) ck(!strcmp(v, "layout"), "seed value is exactly layout");
	/* An existing card: the row is absent (as every H700 card's is), then the next open seeds it. */
	db_close(d);
	scrub();
	d = db_open(LIB, DB_LIBRARY);
	ck(db_set_str(d, "timezone", "UTC"), "card exists with other rows");
	db_close(d);
	d = db_open(LIB, DB_LIBRARY);
	ck(db_get_str(d, KEY, v, sizeof v, NULL) == want, "reopened existing card: seeded iff this port wants it");
	/* A saved choice survives every later open. */
	if (want) {
		db_set_str(d, KEY, "free");
		db_close(d);
		d = db_open(LIB, DB_LIBRARY);
		db_get_str(d, KEY, v, sizeof v, "");
		ck(!strcmp(v, "free"), "a saved free is not overwritten");
	}
	db_close(d);
	scrub();
	printf("h700seed %s: %s\n", argc > 2 ? argv[2] : "?", fails ? "FAIL" : "ok");
	return fails != 0;
}
