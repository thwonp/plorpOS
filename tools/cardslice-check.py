#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Fail if a classic card's slice columns are not flat.

Portrait devices widen a 640x820 card by stretching texel columns x=55 and
x=584 (sys_layout's p_slice_l/p_slice_r in src/main.c, coverflow.c
draw_card_v). That only works if those two columns are the plain card
background: any art there smears sideways. Each column is compared row by row
with a column known to be clear of art (x=30 on the left, x=610 on the right,
both outside the corner radius); more than MAXBAD rows that differ fails.
Run from the repo root: python3 tools/cardslice-check.py
"""
import glob
import os
import sys

from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
COLS = ((55, 30), (584, 610))
MAXBAD = 20
TOL = 12


def bad_rows(px, h, col, ref):
    return sum(1 for y in range(h)
               if sum(abs(a - b) for a, b in zip(px[col, y][:3], px[ref, y][:3])) > TOL)


def main():
    fail = 0
    for path in sorted(glob.glob(os.path.join(ROOT, "res", "cards", "classic", "*.png"))):
        im = Image.open(path).convert("RGBA")
        px = im.load()
        res = [bad_rows(px, im.height, c, r) for c, r in COLS]
        ok = max(res) <= MAXBAD
        print("  %-4s %-14s x55: %3d rows  x584: %3d rows" % ("ok" if ok else "FAIL", os.path.basename(path), *res))
        fail |= not ok
    if fail:
        print("a card draws art on its slice columns (x=55 / x=584): portrait widening would smear it")
    return 1 if fail else 0


if __name__ == "__main__":
    sys.exit(main())
