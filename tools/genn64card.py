#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Draw res/cards/classic/N64.png, the classic card for the Nintendo 64 shelf
(plorpos-0spp.12.1.3.1; redrawn plorpos-202 card refresh).

The set's measurements (640x820, card stock (28,31,42), a 12px accent rule at
y=587, the label's baseline at y=727) and one flat mark, no strokes: the N64
controller, three-pronged, in the pad's jungle green. The body colour is the
median of the green in the owner's reference photo (0C8F3F); the buttons are
the pad's own: dark grey d-pad, red Start, green B, blue A, four yellow C. The
logo recess on the top bar is left blank. The card's accent rule stays the
teal in config/systems.cfg (owner-approved); only the art changed.
The label is drawn by tools/relabel-cards.py, run after this.
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import cardlib as L

OUT = sys.argv[1] if len(sys.argv) > 1 else os.path.join(L.ROOT, "res", "cards", "classic", "N64.png")

GREEN = L.hexc("0C8F3F")
DEEP = L.hexc("097A35")      # recesses: the d-pad bed, the logo plate, the C bed
GREY = L.hexc("3A3E4E")      # d-pad
BASE = L.hexc("23262F")      # the stick's octagon
CAP = L.hexc("C4C8D2")
RED, BGREEN, BLUE, YELLOW = L.hexc("E0403F"), L.hexc("1FAE52"), L.hexc("1C30C4"), L.hexc("F7CE12")

# Reference space: the photo's 1600x1276, symmetric about x=815. Scale 0.40.
K = 0.40
CX0, CY0 = 815, 670
OX, OY = 320, 300


def T(pts):
    return L.xform(pts, K, OX, OY, CX0, CY0)


def P(x, y):
    return T([(x, y)])[0]


def main():
    acc = L.accent("systems.cfg", "N64")
    c = L.Card(acc)

    # Right half of the outline, top centre to the prong's tip.
    right = [(815, 92), (1000, 96), (1058, 135), (1130, 200), (1250, 250),
             (1350, 330), (1398, 450), (1400, 600), (1378, 800), (1352, 960),
             (1318, 1050), (1250, 1085), (1195, 1040), (1168, 900), (1150, 760), (1130, 715),
             (1060, 700), (985, 735), (968, 860), (950, 1060), (905, 1195),
             (815, 1250)]
    # Mirror without repeating the two on-axis points.
    pts = right + [(1630 - x, y) for x, y in reversed(right[1:-1])]
    c.poly(L.smooth(T(pts), 12), GREEN)

    def dot(x, y, r, fill):
        px, py = P(x, y)
        c.circle(px, py, r * K, fill)

    # Logo recess: left blank.
    (ax, ay), (bx, by) = T([(690, 150), (940, 218)])
    c.rrect(ax, ay, bx, by, 30 * K, DEEP)
    # D-pad and the bed it sits in.
    dot(420, 430, 150, DEEP)
    for (x0, y0, x1, y1) in ((420 - 38, 430 - 105, 420 + 38, 430 + 105),
                             (420 - 105, 430 - 38, 420 + 105, 430 + 38)):
        (ax, ay), (bx, by) = T([(x0, y0), (x1, y1)])
        c.rrect(ax, ay, bx, by, 4, GREY)
    # Start.
    dot(815, 445, 40, RED)
    # B, A, and the C diamond with its bed.
    dot(1240, 372, 112, DEEP)
    dot(1055, 440, 50, BGREEN)
    dot(1145, 540, 52, BLUE)
    for x, y in ((1237, 300), (1160, 362), (1312, 368), (1238, 445)):
        dot(x, y, 42, YELLOW)
    # Stick: octagon base, grey cap.
    import math
    oct_ = [(820 + 140 * math.cos(math.radians(22.5 + 45 * i)),
             640 + 140 * math.sin(math.radians(22.5 + 45 * i))) for i in range(8)]
    c.poly(T(oct_), BASE)
    dot(820, 640, 78, CAP)
    dot(820, 640, 44, L.mix(CAP, (255, 255, 255), 0.35))
    dot(820, 640, 16, L.mix(CAP, BASE, 0.4))

    c.save(OUT)


if __name__ == "__main__":
    main()
