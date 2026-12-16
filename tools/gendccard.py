#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Draw res/cards/classic/DC.png, the classic card for the Dreamcast shelf
(plorpos-0spp.11).

Built the way gensatcard.py builds SATURN: the set's measurements (640x820,
card stock (28,31,42), a 12px accent rule at y=587, the label's baseline at
y=727) and one flat mark, no strokes. The mark is the Dreamcast pad's left
half and right half: the analog stick on the left, the four face buttons in
their diamond on the right. Accent and two darker steps of it.
The label is drawn by tools/relabel-cards.py, run after this.

The accent comes from config/systems.cfg.
"""
import os
import sys

from PIL import Image, ImageDraw

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, "res", "cards", "classic", "DC.png")

W, H = 640, 820
STOCK = (28, 31, 42)
RULE_Y, RULE_H = 587, 12
RADIUS = 28
SS = 4


def accent():
    with open(os.path.join(ROOT, "config", "systems.cfg")) as f:
        for line in f:
            fld = line.split("|")
            if fld[0] == "sys" and fld[4].strip() == "DC":
                v = int(fld[6], 16)
                return (v >> 16 & 255, v >> 8 & 255, v & 255)
    raise SystemExit("no DC row in config/systems.cfg")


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

    # The stick: a well and its cap.
    dot(196, 300, 92, mix(acc, 0.40))
    dot(196, 300, 56, mix(acc, 0.75))
    # A B X Y: bottom, right, left, top, the brightest on A as on the pad's own hierarchy.
    cx, cy, r, s = 438, 300, 40, 80
    dot(cx, cy - s, r, mix(acc, 0.55))   # Y
    dot(cx - s, cy, r, mix(acc, 0.78))   # X
    dot(cx + s, cy, r, mix(acc, 0.78))   # B
    dot(cx, cy + s, r, acc)              # A

    im = im.resize((W, H), Image.LANCZOS)
    im.save(OUT)
    print(OUT, os.path.getsize(OUT), "bytes")


if __name__ == "__main__":
    main()
