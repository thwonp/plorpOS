#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Draw res/cards/classic/PSP.png, the classic card for the PSP shelf
(plorpos-0spp.20).

Built the way gendscard.py builds NDS: the set's measurements (640x820, card
stock (28,31,42), a 12px accent rule at y=587) and one flat mark, no strokes.
The mark is a PSP-1000 seen from the front, drawn to proportions measured on
two product photos (plorpos-202 card refresh): a body 2.36 times as wide as
tall with the top corners notched, a screen taking 58 % of its width and 79 %
of its height, the d-pad and nub on the left, the four face buttons on a diamond
on the right, 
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

# The body is drawn from fractions measured on two product photos (a green
# 563x355 and a red 800x633 PSP-3000 front view, which agree to 0.01): u is the
# fraction of the body's width from its left edge, v the fraction of its height
# from the top. Body aspect 2.36; screen u .211-.789, v .070-.856 (58 % x 79 %,
# aspect 1.74, centred sideways, nearer the top); d-pad (.115,.45) 15 % wide;
# nub (.12,.74); face diamond (.891,.45) 17.5 % wide. The photos' bottom strip
# (PS, volume, logo, Select, Start) is left out: plain body.
BW = 560
# The photos' body ends .144 of its height below the screen, the strip row
# included. Without the strip that band is dead weight, so the body ends at
# v .931 of the photo's height (a .075 band, as at the top): aspect 2.54.
SQ = .931
BH = BW / 2.36 * SQ
X0, Y0 = 320 - BW / 2, 298 - BH / 2


def P(u, v):
    return (X0 + u * BW, Y0 + v * BH)


def main():
    acc = L.accent("systems-rotate.cfg", "PSP")
    c = L.Card(acc)
    stock = L.STOCK
    # Side inset (fraction of width) by row (fraction of height): the corners.
    # Measured on all three photos (they agree to .003): the silhouette is the
    # same at the top and the bottom. inset = side inset as a fraction of the
    # width at a distance d from the nearest edge (fraction of the height).
    T = [(0, .105), (.02, .083), (.04, .073), (.06, .066), (.1, .053), (.15, .039),
         (.2, .028), (.3, .012), (.5, 0)]
    inset = T + [(1 - d, i) for d, i in reversed(T[:-1])]

    def side(sign):
        pts = [(i, v) for v, i in inset]
        pts = [pts[0]] + pts + [pts[-1]]          # pad the ends for the open spline
        sm = L.smooth(pts, 10, closed=False)
        return [P(i if sign < 0 else 1 - i, v) for i, v in sm[10:-10]]
    right = side(1)
    left = list(reversed(side(-1)))
    outline = right + left
    outline = [(x, y) for x, y in outline]

    if DARK:
        rim, body = acc, (46, 50, 66)
        face, hole, btn, glyph = L.mix(acc, (255, 255, 255), 0.55), stock, (84, 90, 112), acc
        c.poly(outline, rim)
        cx, cy = P(.5, .5)
        c.poly(L.smooth([(cx + (x - cx) * .975, cy + (y - cy) * .92) for x, y in right + left], 8), body)
    else:
        body = acc
        face = L.mix(acc, (255, 255, 255), 0.5)
        hole = btn = stock
        glyph = acc
        c.poly(outline, body)
    # L1/R1: thin caps over the top shoulders, a little proud of the top edge,
    # following the corner curve and fading out at the screen's edge.
    cap = L.mix(acc, (205, 214, 232), 0.62)
    for sx in (0, 1):
        pts = [(.215, -.012), (.16, -.02), (.115, -.018), (.085, .015), (.062, .06),
               (.05, .1), (.072, .095), (.092, .055), (.125, .02), (.17, .004), (.215, 0)]
        for flip in (0, 1):
            c.poly(L.smooth([P(u if sx == 0 else 1 - u, 1 - v if flip else v) for u, v in pts], 6), cap)

    # Screen.
    (ax, ay), (bx, by) = P(.211, .075), P(.789, .919)
    c.rrect(ax, ay, bx, by, 2, hole)

    # D-pad (cross, 15 % of the width) and nub (r 3.7 %).
    lx, ly = P(.115, .483)
    arm, t = .0745 * BW, .026 * BW
    c.d.rectangle([(lx - t) * L.SS, (ly - arm) * L.SS, (lx + t) * L.SS, (ly + arm) * L.SS], fill=btn + (255,))
    c.d.rectangle([(lx - arm) * L.SS, (ly - t) * L.SS, (lx + arm) * L.SS, (ly + t) * L.SS], fill=btn + (255,))
    nx, ny = P(.12, .795)
    c.circle(nx, ny, .034 * BW, btn)
    # Face buttons: spacing 6.4 % of the width, radius 3.1 %.
    fx, fy = P(.891, .483)
    g, r = .064 * BW, .031 * BW
    for dx, dy in ((0, -g), (g, 0), (0, g), (-g, 0)):
        c.circle(fx + dx, fy + dy, r, btn)
    # Glyphs: triangle top, circle right, cross bottom, square left.
    s = r * .5
    gx, gy = fx, fy - g
    c.poly([(gx, gy - s * 1.1), (gx + s, gy + s * .8), (gx - s, gy + s * .8)], glyph)
    c.poly([(gx, gy - s * .45), (gx + s * .45, gy + s * .5), (gx - s * .45, gy + s * .5)], btn)
    gx, gy = fx + g, fy
    c.circle(gx, gy, s, glyph)
    c.circle(gx, gy, s * .62, btn)
    gx, gy = fx, fy + g
    q, w = s * .9, s * .32
    c.poly([(gx - q, gy - q + w), (gx - q + w, gy - q), (gx + q, gy + q - w), (gx + q - w, gy + q)], glyph)
    c.poly([(gx + q, gy - q + w), (gx + q - w, gy - q), (gx - q, gy + q - w), (gx - q + w, gy + q)], glyph)
    gx, gy = fx - g, fy
    q, w = s * .82, s * .3
    c.rrect(gx - q, gy - q, gx + q, gy + q, 1, glyph)
    c.rrect(gx - q + w, gy - q + w, gx + q - w, gy + q - w, 0, btn)

    c.im.resize((L.W, L.H), Image.LANCZOS).save(OUT)
    print(OUT, os.path.getsize(OUT), "bytes")


if __name__ == "__main__":
    main()
