#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Draw res/cards/classic/N64.png, the classic card for the Nintendo 64 shelf
(plorpos-0spp.12.1.3.1).

Built the way gensatcard.py builds SATURN: the set's measurements (640x820, card
stock (28,31,42), a 12px accent rule at y=587, the label's baseline at y=727)
and one flat mark, no strokes. The mark is the N64 pad's right hand: A large,
B above and left of it, and the four C buttons in their diamond above and
right, as on the pad. In the pad's own colours: A blue, B green, the C buttons yellow (sampled from
a photo, lifted only where too dark for the card).
The label is drawn by tools/relabel-cards.py, run after this.

The accent comes from config/systems.cfg (tools/recolor-cards.py keeps the rule
in step with it after a change).
"""
import os
import sys

from PIL import Image, ImageDraw

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, "res", "cards", "classic", "N64.png")

W, H = 640, 820
STOCK = (28, 31, 42)
RULE_Y, RULE_H = 587, 12
RADIUS = 28
SS = 4


def accent():
    with open(os.path.join(ROOT, "config", "systems.cfg")) as f:
        for line in f:
            fld = line.split("|")
            if fld[0] == "sys" and fld[4].strip() == "N64":
                v = int(fld[6], 16)
                return (v >> 16 & 255, v >> 8 & 255, v & 255)
    raise SystemExit("no N64 row in config/systems.cfg")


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

    # A low and large, the brightest; B up and left of it; the C diamond up
    # and right, darkest, so the cluster reads as one hand at a side card's 62 %.
    dot(300, 410, 66, lift(hexc("1524BB")))   # A, blue
    dot(178, 300, 52, lift(hexc("199F57")))   # B, green
    cx, cy, r, s = 420, 236, 30, 62
    for x, y in ((cx, cy - s), (cx - s, cy), (cx + s, cy), (cx, cy + s)):
        dot(x, y, r, lift(hexc("FCD40B")))    # C-Up, C-Left, C-Right, C-Down, yellow

    im = im.resize((W, H), Image.LANCZOS)
    im.save(OUT)
    print(OUT, os.path.getsize(OUT), "bytes")


if __name__ == "__main__":
    main()
