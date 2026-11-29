/* SPDX-License-Identifier: MIT */
/* autoeq-check: AutoEq's INDEX.md lines parse (a path's own parentheses
 * included), a search finds every word in any case, and a saved file's name
 * is safe and says the source only for a twin (plorpos-ne0j). */
#include "../src/autoeq.h"

#include <stdio.h>
#include <string.h>

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

int main(void)
{
	ae_hit h, hits[8];
	char fn[64];
	int n;

	CHECK(autoeq_parse_line("- [1MORE Aero (ANC Off)](./HypetheSonics/GRAS%20RA0045%20in-ear/1MORE%20Aero%20(ANC%20Off)) by HypetheSonics on GRAS RA0045\n", &h), "nested parse");
	CHECK(!strcmp(h.name, "1MORE Aero (ANC Off)"), "name %s", h.name);
	CHECK(!strcmp(h.path, "HypetheSonics/GRAS%20RA0045%20in-ear/1MORE%20Aero%20(ANC%20Off)"), "path %s", h.path);
	CHECK(!strcmp(h.source, "HypetheSonics"), "source %s", h.source);
	CHECK(autoeq_parse_line("- [Sennheiser HD 600](./oratory1990/over-ear/Sennheiser%20HD%20600) by oratory1990\n", &h), "plain parse");
	CHECK(!strcmp(h.source, "oratory1990"), "source %s", h.source);
	CHECK(!autoeq_parse_line("# Index\n", &h), "heading is no profile");
	CHECK(!autoeq_parse_line("- [Broken](./a/(b) by x\n", &h), "unbalanced");

	n = autoeq_search("tools/fixtures/autoeq-index.md", "hd 600", hits, 8);
	CHECK(n == 2, "hd 600: %d", n);
	n = autoeq_search("tools/fixtures/autoeq-index.md", "SENNHEISER", hits, 8);
	CHECK(n == 3, "sennheiser: %d", n);
	n = autoeq_search("tools/fixtures/autoeq-index.md", "sennheiser", hits, 2);
	CHECK(n == 2, "max: %d", n);
	n = autoeq_search("tools/fixtures/autoeq-index.md", "zzz", hits, 8);
	CHECK(n == 0, "none: %d", n);
	CHECK(autoeq_search("tools/fixtures/nope.md", "x", hits, 8) == -1, "missing index");

	autoeq_parse_line("- [Sennheiser HD 600](./oratory1990/over-ear/Sennheiser%20HD%20600) by oratory1990\n", &h);
	autoeq_file_name(&h, false, fn, sizeof fn);
	CHECK(!strcmp(fn, "Sennheiser HD 600"), "fn %s", fn);
	autoeq_file_name(&h, true, fn, sizeof fn);
	CHECK(!strcmp(fn, "Sennheiser HD 600 (oratory1990)"), "twin fn %s", fn);
	snprintf(h.name, sizeof h.name, "AKG K/371: \"BT\"");
	autoeq_file_name(&h, false, fn, sizeof fn);
	CHECK(!strcmp(fn, "AKG K_371_ _BT_"), "safe fn %s", fn);
	memset(h.name, 'x', sizeof h.name - 1); h.name[sizeof h.name - 1] = '\0';
	autoeq_file_name(&h, false, fn, sizeof fn);
	CHECK(strlen(fn) <= 55, "short fn %zu", strlen(fn));

	if (fails) { printf("autoeq-check: %d failed\n", fails); return 1; }
	printf("autoeq-check: ok\n");
	return 0;
}
