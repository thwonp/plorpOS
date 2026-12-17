#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Draw res/cards/classic/PSP.png, the classic card for the PSP shelf
(plorpos-0spp.20).

The set's measurements (640x820, card stock (28,31,42), a 12px accent rule at
y=587) and one flat mark, no strokes: a PSP-3000 seen from the front in the
accent, with the screen, the round d-pad with its four keys, the nub and the
four face buttons cut out back to the card stock. The label is drawn by
tools/relabel-cards.py, run after this.

Shape. OUTLINE is the silhouette of a product photo (576x282, black PSP-3000),
taken as a mask only: the body's non-background pixels, symmetrised about the
vertical axis, smoothed, Douglas-Peucker simplified (0.4 px of 470) and
normalised to the body's bounding box (u across, v down, 0..1; right half, from
the top centre clockwise to the bottom centre). Body 470x195 px = aspect 2.41.
Everything else is in the same units, measured on the same photo: screen
u .213-.787, v .067-.851 (57 % x 78 % of the body, thin bezel above, thick
below); d-pad disc centre (.115,.431) r .0736 of the width, keys at .048 of the
width from its centre; nub (.115,.752) r .034; face buttons on a diamond
centred (.896,.431), spacing .0574, r .025. The bottom strip's buttons are left
out. The accent comes from config/systems-rotate.cfg, the PSP row's home
(tools/recolor-cards.py keeps the rule in step with it after a change).
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import cardlib as L

OUT = sys.argv[1] if len(sys.argv) > 1 else os.path.join(L.ROOT, "res", "cards", "classic", "PSP.png")

OUTLINE = [(0.5, -0.0023), (0.8207, -0.0017), (0.8336, 0.0073), (0.8538, 0.0561),
           (0.8654, 0.0706), (0.8779, 0.0756), (0.9286, 0.0829), (0.9424, 0.0908),
           (0.9503, 0.105), (0.9572, 0.1313), (0.9719, 0.1952), (0.9815, 0.2534),
           (0.9896, 0.3131), (0.9966, 0.3953), (0.9999, 0.4895), (0.9959, 0.6046),
           (0.9886, 0.6865), (0.9833, 0.7264), (0.9738, 0.7847), (0.9599, 0.8494),
           (0.9505, 0.8845), (0.9426, 0.8986), (0.928, 0.9059), (0.8765, 0.9133),
           (0.8643, 0.9186), (0.8561, 0.9279), (0.8342, 0.9839), (0.8272, 0.9927),
           (0.8174, 0.9965), (0.5, 0.9971)]

ASPECT = 470 / 195
BW = 560
BH = BW / ASPECT
X0, Y0 = 320 - BW / 2, 298 - BH / 2


def P(u, v):
    return (X0 + u * BW, Y0 + v * BH)


def corner(pts):
    """One Chaikin pass: the simplified polygon's corners lose their facets."""
    out = []
    n = len(pts)
    for i in range(n):
        a, b = pts[i], pts[(i + 1) % n]
        out += [(0.75 * a[0] + 0.25 * b[0], 0.75 * a[1] + 0.25 * b[1]),
                (0.25 * a[0] + 0.75 * b[0], 0.25 * a[1] + 0.75 * b[1])]
    return out


def main():
    acc = L.accent("systems-rotate.cfg", "PSP")
    c = L.Card(acc)
    stock = L.STOCK
    half = [(u, v) for u, v in OUTLINE]
    full = half + [(1 - u, v) for u, v in reversed(half[1:-1])]
    c.poly([P(u, v) for u, v in corner(corner(full))], acc)

    # Screen.
    (ax, ay), (bx, by) = P(.213, .067), P(.787, .851)
    c.rrect(ax, ay, bx, by, 2, stock)

    def disc(u, v, r, fill):
        x, y = P(u, v)
        c.circle(x, y, r * BW, fill)

    # D-pad: a dark disc, four separate keys (blue) inside it, an arrow on each.
    du, dv = .115, .431
    disc(du, dv, .0736, stock)
    k, hw, hh = .048, .0205, .0225
    for dx, dy in ((0, -1), (-1, 0), (1, 0), (0, 1)):
        x, y = P(du + dx * k, dv + dy * k * BW / BH)
        w, h = (hh, hw) if dx else (hw, hh)
        c.rrect(x - w * BW, y - h * BW, x + w * BW, y + h * BW, 0.009 * BW, acc)
        s = .0085 * BW
        if dy == -1:
            tri = [(x, y - s), (x + s, y + s * .7), (x - s, y + s * .7)]
        elif dy == 1:
            tri = [(x, y + s), (x + s, y - s * .7), (x - s, y - s * .7)]
        elif dx == -1:
            tri = [(x - s, y), (x + s * .7, y - s), (x + s * .7, y + s)]
        else:
            tri = [(x + s, y), (x - s * .7, y - s), (x - s * .7, y + s)]
        c.poly(tri, stock)
    # The nub.
    disc(.115, .752, .034, stock)

    # Face buttons: each a dark disc with its own thin ring and its symbol.
    fu, fv, g, r = .896, .431, .0574, .025
    for dx, dy in ((0, -1), (1, 0), (0, 1), (-1, 0)):
        x, y = P(fu + dx * g, fv + dy * g * BW / BH)
        c.circle(x, y, r * BW, stock)
        c.circle(x, y, r * BW * .84, acc)
        c.circle(x, y, r * BW * .76, stock)
        s = r * BW * .42
        if dy == -1:
            c.poly([(x, y - s * 1.1), (x + s, y + s * .8), (x - s, y + s * .8)], acc)
            c.poly([(x, y - s * .45), (x + s * .5, y + s * .5), (x - s * .5, y + s * .5)], stock)
        elif dx == 1:
            c.circle(x, y, s, acc)
            c.circle(x, y, s * .62, stock)
        elif dy == 1:
            q, w = s * .9, s * .32
            c.poly([(x - q, y - q + w), (x - q + w, y - q), (x + q, y + q - w), (x + q - w, y + q)], acc)
            c.poly([(x + q, y - q + w), (x + q - w, y - q), (x - q, y + q - w), (x - q + w, y + q)], acc)
        else:
            q, w = s * .82, s * .3
            c.rrect(x - q, y - q, x + q, y + q, 1, acc)
            c.rrect(x - q + w, y - q + w, x + q - w, y + q - w, 0, stock)

    c.save(OUT)


if __name__ == "__main__":
    main()
