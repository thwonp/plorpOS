/* SPDX-License-Identifier: MIT */
#ifndef TORTOS_AUTOEQ_H
#define TORTOS_AUTOEQ_H

/* AutoEq's headphone profiles on the device (plorpos-ne0j): its results
 * index (results/INDEX.md, ~850 KB, ~8800 profiles) kept on the card and
 * searched by name, and a profile's ParametricEQ.txt fetched into plorpOS/EQ,
 * where Playback Settings > Equalizer lists it. One job at a time, on its own
 * thread; the screen polls. */

#include <stdbool.h>
#include <stddef.h>

typedef struct {
	char name[96];      /* "Sennheiser HD 600" */
	char source[64];    /* who measured it: "oratory1990" */
	char path[256];     /* its folder under results/, as INDEX.md has it (URL-encoded) */
} ae_hit;

/* One INDEX.md line - "- [Name](./path) by source[ on rig]" - or false.
 * The path may hold parentheses of its own: "(ANC Off)". */
bool autoeq_parse_line(const char *line, ae_hit *out);

/* Up to `max` profiles whose names hold every word of `term` (any case),
 * from the index file at `index`, in its order. -1 when it cannot be read. */
int autoeq_search(const char *index, const char *term, ae_hit *out, int max);

/* The file name a profile is saved as, without ".txt": its name, and its
 * source too when `twin` (another profile has the same name), made safe for
 * exFAT and short enough for the Equalizer's list. */
void autoeq_file_name(const ae_hit *h, bool twin, char *out, size_t n);

/* Jobs. index: the index into `index` when it is missing or a month old (an
 * older copy is kept if the fetch fails). fetch: h's profile into `dest`.
 * poll: 0 working, 1 done, -1 failed (no network, no answer, not found). */
void autoeq_index_start(const char *index);
void autoeq_fetch_start(const ae_hit *h, const char *dest);
int  autoeq_poll(void);

#endif
