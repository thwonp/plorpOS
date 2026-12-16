#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Draw res/cards/classic/PSP.png, the classic card for the PSP shelf
(plorpos-0spp.20).

Built the way gendscard.py builds NDS: the set's measurements (640x820, card
stock (28,31,42), a 12px accent rule at y=587) and one flat mark, no strokes.
The mark is a PSP-1000 seen from the front, its body in the accent with the
screen, d-pad, nub and face buttons knocked out back to the card stock. The
label is drawn by tools/relabel-cards.py, run after this.

The accent is a deep royal blue (owner: gold or blue, 2026-12-16). Its
neighbours: the DS's silver and Ports' orange in Year order, the PlayStation's
light blue and PICO-8's pink in Maker order, Ports and the Saturn's purple in
A-Z - darker and more saturated than the PlayStation's, the one blue beside it.
The accent comes from config/systems-rotate.cfg, the PSP row's home
(tools/recolor-cards.py keeps the rule in step with it after a change).
"""
import os
import sys

from PIL import Image, ImageDraw

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, "res", "cards", "classic", "PSP.png")

W, H = 640, 820
STOCK = (28, 31, 42)
RULE_Y, RULE_H = 587, 12
RADIUS = 28
SS = 4


def accent():
    with open(os.path.join(ROOT, "config", "systems-rotate.cfg")) as f:
        for line in f:
            fld = line.split("|")
            if fld[0] == "sys" and fld[4].strip() == "PSP":
                v = int(fld[6], 16)
                return (v >> 16 & 255, v >> 8 & 255, v & 255)
    raise SystemExit("no PSP row in config/systems-rotate.cfg")


def s(*v):
    return [x * SS for x in v]


def main():
    acc = accent()
    im = Image.new("RGBA", (W * SS, H * SS), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    d.rounded_rectangle(s(0, 0, W - 1, H - 1), radius=RADIUS * SS, fill=STOCK + (255,))
    d.rectangle(s(0, RULE_Y, W - 1, RULE_Y + RULE_H - 1), fill=acc + (255,))

    cut = STOCK + (255,)
    # The body: a long pill, 16:9 screen in the middle (the PSP-1000's 480x272
    # sits in a 4.3" panel; its body is about 2.4 times as wide as tall).
    cx, cy, bw, bh = 320, 300, 500, 206
    d.rounded_rectangle(s(cx - bw // 2, cy - bh // 2, cx + bw // 2, cy + bh // 2),
                        radius=bh // 2 * SS, fill=acc + (255,))
    sw, sh = 236, 134
    d.rectangle(s(cx - sw // 2, cy - sh // 2, cx + sw // 2, cy + sh // 2), fill=cut)
    # Left: the d-pad's four arrows as a cross, the nub below it.
    lx, ly, arm, t = 140, 278, 30, 16
    d.rectangle(s(lx - t, ly - arm, lx + t, ly + arm), fill=cut)
    d.rectangle(s(lx - arm, ly - t, lx + arm, ly + t), fill=cut)
    d.ellipse(s(lx - 6 - 14, ly + 60 - 14, lx - 6 + 14, ly + 60 + 14), fill=cut)
    # Right: the four face buttons in a diamond.
    rx, ry, gap, r = 500, 278, 26, 13
    for dx, dy in ((0, -gap), (gap, 0), (0, gap), (-gap, 0)):
        d.ellipse(s(rx + dx - r, ry + dy - r, rx + dx + r, ry + dy + r), fill=cut)

    im = im.resize((W, H), Image.LANCZOS)
    im.save(OUT)
    print(OUT, os.path.getsize(OUT), "bytes")


if __name__ == "__main__":
    main()
