/* SPDX-License-Identifier: MIT */
/* Bezels (plorpos-nxyf): the choices a system has, and a player's PNG made into the file Diatom reads. Diatom fits the
 * art to the picture and draws it; the launcher only names a folder. Apart from main.c so tools/bezel-check.c can run
 * it. */
#ifndef PLORPOS_BEZEL_H
#define PLORPOS_BEZEL_H

#include <stdbool.h>
#include <stddef.h>

/* What the settings store: BEZEL_OFF, BEZEL_BUILTIN or a PNG's file name, which always ends in .png. */
#define BEZEL_OFF     "off"
#define BEZEL_BUILTIN "builtin"
#define BEZEL_NAME    256

typedef struct { char *file, *label; } bezel_png;   /* "Wood.png", "Wood" */

/* Choice 0 is Off, then Built-in where the card has art, then the PNGs by name. */
typedef struct {
	bool       builtin;
	int        n;       /* of PNGs */
	bezel_png *png;
} bezel_list;

/* <root>/bezels/<tag in lower case>: the art that ships. */
void bezel_dir(char *out, size_t cap, const char *root, const char *tag);

/* Reads the two folders, not the files in them. `l` is zeroed or from an earlier scan. */
void bezel_scan(bezel_list *l, const char *builtin_dir, const char *png_dir);
int  bezel_count(const bezel_list *l);
const char *bezel_value(const bezel_list *l, int i);   /* as stored */
const char *bezel_label(const bezel_list *l, int i);   /* as shown */
int  bezel_find(const bezel_list *l, const char *value);   /* 0, Off, for one that is gone */

/* False where a system's picture fills a w x h panel in Aspect and in Integer, so there are never bars. */
bool bezel_bars(const char *tag, int w, int h);

/* Makes <dir>/art.bez from a PNG unless it is there already and the PNG has not changed since. False, with a line in
 * the log, for a PNG that cannot be used. */
bool bezel_convert(const char *png, const char *dir);

/* Gives a paused game `dir`, "" for none, through `send`. None first: Diatom does not read a folder again that it has,
 * and a PNG that changed is converted into the folder it was in. */
void bezel_switch(const char *dir, void (*send)(const char *dir));

#endif
