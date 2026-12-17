#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Draw res/cards/classic/SATURN.png, the classic card for the Saturn shelf
(plorpos-0spp.16).

Built the way gendscard.py builds NDS: the set's measurements (640x820, card
stock (28,31,42), a 12px accent rule at y=587, the label's baseline at y=727)
and one flat mark, no strokes. The mark is the Saturn pad's six face buttons:
A, B and C large on a gentle rise, X, Y and Z small above them, as on the pad.
In the pad's own colours: A green, B yellow, C blue, X Y Z grey (sampled from
a photo; the dark green and blue lifted for the card). The accent rule is the
pad's magenta.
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


def hexc(h):
    v = int(h, 16)
    return (v >> 16 & 255, v >> 8 & 255, v & 255)


def lift(c, want=3.0):
    """c as photographed, mixed toward white only as far as needed for a
    WCAG contrast of `want` against the card stock (the pad's dark blues and
    greens vanish on the dark card otherwise)."""
    def lum(v):
        f = [(x / 255 / 12.92) if x / 255 <= 0.03928 else (((x / 255) + 0.055) / 1.055) ** 2.4 for x in v]
        return 0.2126 * f[0] + 0.7152 * f[1] + 0.0722 * f[2]
    k = 0.0
    while k < 1.0 and (lum(tuple(round(a + (255 - a) * k) for a in c)) + 0.05) / (lum(STOCK) + 0.05) < want:
        k += 0.02
    return tuple(round(a + (255 - a) * k) for a in c)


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
    big_cols = (lift(hexc("196139")), hexc("F2B72F"), lift(hexc("1A3493")))   # A green, B yellow, C blue
    small_col = hexc("6F7072")                                                  # X Y Z grey
    big = ((200, 400), (320, 362), (440, 324))
    small = ((178, 266), (282, 232), (386, 198))
    for (x, y), t in zip(big, big_cols):
        dot(x, y, 52, t)
    for x, y in small:
        dot(x, y, 30, small_col)

    im = im.resize((W, H), Image.LANCZOS)
    im.save(OUT)
    print(OUT, os.path.getsize(OUT), "bytes")


if __name__ == "__main__":
    main()
