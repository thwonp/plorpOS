/* SPDX-License-Identifier: MIT */
/* Where the bezel art is on the card (res/bezels, mk/plorpos-files.sh plorpos_bezels). Diatom picks and draws the file;
 * the launcher only says which folder, and whether a Bezel row means anything on this panel. Apart from main.c
 * so tools/bezel-check.c can run it. */
#ifndef PLORPOS_BEZEL_H
#define PLORPOS_BEZEL_H

#include <stdbool.h>
#include <stddef.h>

/* <root>/bezels/<tag in lower case>, the folder Diatom is given. */
void bezel_dir(char *out, size_t cap, const char *root, const char *tag);

/* Whether that folder has art for a w x h panel, in the panel's own pixels: a "<w>x<h>-<picture>.bez". */
bool bezel_art(const char *dir, int w, int h);

#endif
