#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Draw res/cards/classic/SATURN.png, the classic card for the Saturn shelf
(plorpos-0spp.16; redrawn plorpos-202 card refresh).

The set's measurements (640x820, card stock (28,31,42), a 12px accent rule at
y=587, the label's baseline at y=727) and one flat mark, no strokes: a Saturn
pad, light grey, with the two shoulder triggers and Start in the pad's own
magenta (9D2751, sampled from the owner's reference photo), the d-pad on the
left, X Y Z small and grey in the upper row and A green, B yellow, C blue in
the lower row. No SEGA text. The accent rule is that magenta too, from
config/systems.cfg (tools/recolor-cards.py keeps the rule in step with it
after a change). The label is drawn by tools/relabel-cards.py, run after this.
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import cardlib as L

OUT = sys.argv[1] if len(sys.argv) > 1 else os.path.join(L.ROOT, "res", "cards", "classic", "SATURN.png")

BODY = L.hexc("C8C8C6")
PLATE = L.hexc("D8D8D6")
DARK = L.hexc("2A2C2E")
GREY = L.hexc("80848A")
GREEN, YELLOW, BLUE = L.hexc("1E7A40"), L.hexc("F2B21E"), L.hexc("2A47B5")

# Own space: 800x400, scaled 0.72 about its centre.
K = 0.72
OX, OY = 320, 300
CX0, CY0 = 400, 200


def T(pts):
    return L.xform(pts, K, OX, OY, CX0, CY0)


def P(x, y):
    return T([(x, y)])[0]


def main():
    acc = L.accent("systems.cfg", "SATURN")
    c = L.Card(acc)
    mag = acc

    # Triggers sit on the top corners, behind the body.
    c.poly(L.smooth(T([(70, 105), (60, 62), (95, 38), (205, 18), (262, 30),
                       (270, 62), (150, 112)]), 10), mag)
    c.poly(L.smooth(T([(730, 105), (740, 62), (705, 38), (595, 18), (538, 30),
                       (530, 62), (650, 112)]), 10), mag)
    # Body: a wide bean, two lobes below, a dip between the shoulders on top.
    right = [(400, 82), (478, 62), (570, 48), (680, 62), (752, 120), (790, 220),
             (772, 322), (710, 385), (632, 396), (545, 372), (470, 340), (400, 332)]
    pts = right + [(800 - x, y) for x, y in reversed(right[1:-1])]
    c.poly(L.smooth(T(pts), 12), BODY)

    def dot(x, y, r, fill):
        px, py = P(x, y)
        c.circle(px, py, r * K, fill)

    # Logo plate, left blank.
    (ax, ay), (bx, by) = T([(322, 118), (478, 188)])
    c.rrect(ax, ay, bx, by, 12 * K, PLATE)
    # D-pad: a dark disc with a lighter cross.
    dot(170, 205, 82, DARK)
    for (x0, y0, x1, y1) in ((150, 160, 190, 250), (125, 185, 215, 225)):
        (ax, ay), (bx, by) = T([(x0, y0), (x1, y1)])
        c.rrect(ax, ay, bx, by, 6 * K, L.mix(DARK, BODY, 0.18))
    # Home/Select, Start.
    dot(292, 238, 17, GREY)
    dot(335, 262, 17, GREY)
    c.poly(L.smooth(T([(298, 300), (322, 289), (356, 283), (378, 288), (380, 304),
                       (352, 318), (318, 328), (298, 320)]), 8), mag)
    # X Y Z small, A B C larger below.
    for x, y in ((478, 222), (562, 204), (646, 212)):
        dot(x, y, 29, GREY)
    dot(508, 305, 37, GREEN)
    dot(600, 290, 37, YELLOW)
    dot(692, 294, 37, BLUE)

    c.save(OUT)


if __name__ == "__main__":
    main()
