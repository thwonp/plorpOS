#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Draw res/cards/classic/PSP.png, the classic card for the PSP shelf
(plorpos-0spp.20).

Built the way gendscard.py builds NDS: the set's measurements (640x820, card
stock (28,31,42), a 12px accent rule at y=587) and one flat mark, no strokes.
The mark is a PSP-1000 seen from the front, drawn to the console's own
proportions (plorpos-202 card refresh): a body 2.3 times as wide as tall with
the top corners notched, a 16:9-ish screen taking 58 % of its width and 80 % of
its height, the d-pad and nub on the left, the four face buttons on a diamond
on the right, and the Home/volume/logo/Select/Start strip along the bottom.
By default the body is the accent with everything knocked out to the card
stock; --dark draws a dark body with an accent rim instead. The label is
drawn by tools/relabel-cards.py, run after this.

The accent is a deep royal blue (owner: gold or blue, 2026-12-16). Its
neighbours: the DS's silver and Ports' orange in Year order, the PlayStation's
light blue and PICO-8's pink in Maker order, Ports and the Saturn's magenta in
A-Z - darker and more saturated than the PlayStation's, the one blue beside it.
The accent comes from config/systems-rotate.cfg, the PSP row's home
(tools/recolor-cards.py keeps the rule in step with it after a change).
"""
import os
import sys

from PIL import Image

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import cardlib as L

args = [a for a in sys.argv[1:] if not a.startswith("--")]
DARK = "--dark" in sys.argv
OUT = args[0] if args else os.path.join(L.ROOT, "res", "cards", "classic", "PSP.png")

# Reference space: a 720x520 front view, body x 11..706, y 110..411. Everything
# below is in those units and mapped to the card by K, the body centred at
# (320, 290).
K = 0.80
CX, CY = 359, 260


def T(pts):
    return L.xform(pts, K, 320, 298, CX, CY)


def main():
    acc = L.accent("systems-rotate.cfg", "PSP")
    c = L.Card(acc)
    stock = L.STOCK
    # Half widths of the body by row, right side, top to bottom; the corners
    # are the PSP-1000's: flat top, long shoulder, fat sides, tucked bottom.
    right = [(CX + 120, 110), (CX + 214, 112), (CX + 262, 128), (CX + 316, 160),
             (CX + 343, 205), (CX + 347, 260), (CX + 340, 320), (CX + 322, 365),
             (CX + 292, 396), (CX + 235, 410), (CX + 120, 412)]
    outline = L.smooth(T(L.mirror(right, CX)), 10)

    if DARK:
        rim, body, face, hole = acc, (46, 50, 66), L.mix(acc, (255, 255, 255), 0.55), stock
        btn = (84, 90, 112)
        c.poly(outline, rim)
        inset = [(CX + (x - CX) * 0.975, CY + (y - CY) * 0.93) for x, y in L.mirror(right, CX)]
        c.poly(L.smooth(T(inset), 10), body)
        glyph = rim
    else:
        body = acc
        face = L.mix(acc, (255, 255, 255), 0.5)
        hole = btn = stock
        c.poly(outline, body)
        glyph = acc
    # The two pale pieces at the top corners, the notch of the real body.
    for sx in (-1, 1):
        c.poly(T([(CX + sx * 218, 112), (CX + sx * 270, 130), (CX + sx * 310, 152),
                  (CX + sx * 292, 160), (CX + sx * 240, 140), (CX + sx * 205, 125)]), face)

    # Screen: x 160..563, y 122..364.
    c.rrect(*T([(160, 122), (563, 364)])[0], *T([(160, 122), (563, 364)])[1], 4, hole)

    def circ(x, y, r, fill):
        (px, py), = T([(x, y)])
        c.circle(px, py, r * K, fill)

    # Left: d-pad cross at (84,243), the nub below it.
    lx, ly = T([(84, 243)])[0]
    arm, t = 44 * K, 18 * K
    c.d.rectangle([(lx - t) * L.SS, (ly - arm) * L.SS, (lx + t) * L.SS, (ly + arm) * L.SS], fill=btn + (255,))
    c.d.rectangle([(lx - arm) * L.SS, (ly - t) * L.SS, (lx + arm) * L.SS, (ly + t) * L.SS], fill=btn + (255,))
    circ(93, 340, 23, btn)
    # Right: triangle top, circle right, cross bottom, square left.
    fx, fy, g, r = 630, 243, 42, 19
    for dx, dy in ((0, -g), (g, 0), (0, g), (-g, 0)):
        circ(fx + dx, fy + dy, r, btn)
    # Their glyphs, in the body colour, drawn by hand at the 0.8 scale.
    (gx, gy), = T([(fx, fy - g)])
    s = 8.5 * K * 1.3
    c.poly([(gx, gy - s), (gx + s, gy + s * 0.8), (gx - s, gy + s * 0.8)], glyph)
    c.poly([(gx, gy - s * 0.45), (gx + s * 0.45, gy + s * 0.55), (gx - s * 0.45, gy + s * 0.55)], btn)
    (gx, gy), = T([(fx + g, fy)])
    c.circle(gx, gy, 8.5 * K * 1.2, glyph)
    c.circle(gx, gy, 5.2 * K * 1.2, btn)
    (gx, gy), = T([(fx, fy + g)])
    q, w = 8 * K * 1.2, 2.6 * K * 1.2
    c.poly([(gx - q, gy - q + w), (gx - q + w, gy - q), (gx + q, gy + q - w), (gx + q - w, gy + q)], glyph)
    c.poly([(gx + q, gy - q + w), (gx + q - w, gy - q), (gx - q, gy + q - w), (gx - q + w, gy + q)], glyph)
    (gx, gy), = T([(fx - g, fy)])
    q, w = 7 * K * 1.2, 2.4 * K * 1.2
    c.rrect(gx - q, gy - q, gx + q, gy + q, 1, glyph)
    c.rrect(gx - q + w, gy - q + w, gx + q - w, gy + q - w, 0, btn)
    # The bottom strip: Home, volume, the logo bar, Select, Start.
    for x0, x1 in ((148, 182), (208, 236), (244, 272), (318, 404), (492, 530), (540, 574)):
        (ax, ay), (bx, by) = T([(x0, 384), (x1, 397)])
        c.rrect(ax, ay, bx, by, (by - ay) / 2, btn)

    c.im.resize((L.W, L.H), Image.LANCZOS).save(OUT)
    print(OUT, os.path.getsize(OUT), "bytes")


if __name__ == "__main__":
    main()
