#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Draw res/cards/classic/SATURN.png, the classic card for the Saturn shelf
(plorpos-0spp.16).

Built the way gendscard.py builds NDS: the set's measurements (640x820, card
stock (28,31,42), a 12px accent rule at y=587, the label's baseline at y=727)
and one flat mark, no strokes. The mark is the Saturn pad's six face buttons:
A, B and C large on a gentle rise, X, Y and Z small above them, as on the pad.
Accent and two darker steps of it, the way the Sega CD card shades its discs.
The label is drawn by tools/relabel-cards.py, run after this.

The accent comes from config/systems.cfg (tools/recolor-cards.py keeps the rule
in step with it after a change).
"""
import os
import sys

from PIL import Image, ImageDraw

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, "res", "cards", "classic", "SATURN.png")

W, H = 640, 820
STOCK = (28, 31, 42)
RULE_Y, RULE_H = 587, 12
RADIUS = 28
SS = 4


def accent():
    with open(os.path.join(ROOT, "config", "systems.cfg")) as f:
        for line in f:
            fld = line.split("|")
            if fld[0] == "sys" and fld[4].strip() == "SATURN":
                v = int(fld[6], 16)
                return (v >> 16 & 255, v >> 8 & 255, v & 255)
    raise SystemExit("no SATURN row in config/systems.cfg")


def mix(c, k):
    """c toward the card stock: k=1 is c, k=0 the stock."""
    return tuple(round(s + (a - s) * k) for a, s in zip(c, STOCK))


def main():
    acc = accent()
    im = Image.new("RGBA", (W * SS, H * SS), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    d.rounded_rectangle([0, 0, W * SS - 1, H * SS - 1], radius=RADIUS * SS, fill=STOCK + (255,))
    d.rectangle([0, RULE_Y * SS, W * SS - 1, (RULE_Y + RULE_H) * SS - 1], fill=acc + (255,))

    def dot(x, y, r, fill):
        d.ellipse([(x - r) * SS, (y - r) * SS, (x + r) * SS, (y + r) * SS], fill=fill + (255,))

    # A B C rise left to right; X Y Z sit above and a little left of each.
    # Three tones from left to right, the brightest on C, so the cluster reads
    # as one gesture at the 62 % a side card is drawn at.
    tones = (mix(acc, 0.55), mix(acc, 0.78), acc)
    big = ((200, 400), (320, 362), (440, 324))
    small = ((178, 266), (282, 232), (386, 198))
    for (x, y), t in zip(big, tones):
        dot(x, y, 52, t)
    for (x, y), t in zip(small, tones):
        dot(x, y, 30, t)

    im = im.resize((W, H), Image.LANCZOS)
    im.save(OUT)
    print(OUT, os.path.getsize(OUT), "bytes")


if __name__ == "__main__":
    main()
